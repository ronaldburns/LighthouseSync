"""How a Steam Frame gets LighthouseSync and keeps it up to date: lhs/install-frame.sh, LHSync's install.sh and what
lhs/package.py packs, on a made-up headset. That one has a home folder, and stand-ins for systemd, SteamVR and GitHub.
It starts from LighthouseSync 1.28.6, whose own updater (support/install-frame-1.28.6.sh) has to find its way here.

  python lhs/tests/frame_update_test.py
"""
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "lhs"))
import package  # noqa: E402

REPO = "someone/LighthouseSync"
failed = 0


def check(ok, what):
    global failed
    print(("ok     " if ok else "FAILED ") + what)
    failed += not ok


def find_bash():
    if os.name != "nt":
        return "bash"
    git = shutil.which("git")  # Git's: the one in System32 is WSL's
    for up in ("..", "../..", "../../.."):
        bash = os.path.normpath(os.path.join(os.path.dirname(git or ""), up, "bin", "bash.exe"))
        if git and os.path.isfile(bash):
            return bash
    sys.exit("this needs Git's bash")


BASH = find_bash()

STAND_INS = {
    # what was asked of systemd, and the links enabling a unit makes
    "systemctl": r"""#!/bin/bash
echo "systemctl $*" >> "$BOX/log"
units=$HOME/.config/systemd/user
args=()
for a; do case $a in --user | --now | --quiet) ;; *) args+=("$a") ;; esac; done
for unit in "${args[@]:1}"; do
  case $unit in *.timer) wants=$units/timers.target.wants ;; *) wants=$units/default.target.wants ;; esac
  case ${args[0]} in
    enable) [ -f "$units/$unit" ] || exit 1; mkdir -p "$wants"; touch "$wants/$unit" ;;
    disable) rm -f "$wants/$unit" ;;
    is-active) [ -f "$BOX/steamvr-runs" ] || exit 3 ;;
  esac
done
exit 0
""",
    "systemd-run": r"""#!/bin/bash
echo "systemd-run $*" >> "$BOX/log"
while [[ $1 == --* ]]; do shift; done
"$@"
""",
    "curl": r"""#!/bin/bash
out="" url=""
while [ $# -gt 0 ]; do case $1 in -o) out=$2; shift ;; -w) shift ;; -*) ;; *) url=$1 ;; esac; shift; done
path=${url#https://github.com/someone/LighthouseSync/releases/}
case $path in
  latest) printf 'https://github.com/someone/LighthouseSync/releases/tag/%s' "$(cat "$BOX/github/latest")" ;;
  download/*) cp "$BOX/github/${path#download/}" "$out" 2>/dev/null ;;
  *) exit 1 ;;
esac
""",
    "vrpathreg": '#!/bin/bash\necho "vrpathreg $*" >> "$BOX/log"\n',
}

# QuestLHSync 1.28's part, as far as it matters here
OLD_INSTALL = r"""#!/bin/sh
set -e
dest=$HOME/.local/share/questlhsync
mkdir -p "$dest/questlhsync_frame" "$HOME/.config/systemd/user"
echo old > "$dest/lhsyncd"
echo '[Service]' > "$HOME/.config/systemd/user/questlhsync.service"
systemctl --user enable --now questlhsync.service
"""


class Box:
    def __init__(self, folder):
        self.folder = folder
        self.home = os.path.join(folder, "home")
        self.posix = subprocess.run([BASH, "-c", "pwd"], cwd=folder, capture_output=True, text=True, check=True).stdout.strip()
        for d in ("home", "bin", "github", "opt/steamvr/bin/linuxarm64"):
            os.makedirs(os.path.join(folder, d))
        for name, text in STAND_INS.items():
            where = "opt/steamvr/bin/linuxarm64" if name == "vrpathreg" else "bin"
            self.write(f"{where}/{name}", text.encode(), 0o755)

    def path(self, name):
        return os.path.join(self.folder, name)

    def write(self, name, data, mode=0o644):
        os.makedirs(os.path.dirname(self.path(name)), exist_ok=True)
        with open(self.path(name), "wb") as f:
            f.write(data)
        os.chmod(self.path(name), mode)

    def here(self, data):
        """A script, with this box's SteamVR in place of the headset's"""
        return data.replace(b"/opt/steamvr", self.posix.encode() + b"/opt/steamvr")

    def run(self, script, *arguments):
        """In the headset's bash. Gives what it printed, with its exit status in front"""
        self.write("log", b"")
        # its PATH is set in there: from outside, Git's bash puts its own in front of it
        r = subprocess.run([BASH, "-c", 'export BOX=$PWD HOME=$PWD/home PATH=$PWD/bin:$PATH; bash "$@" 2>&1', "bash", script, *arguments],
                           cwd=self.folder, capture_output=True, text=True, errors="replace")
        return f"{r.returncode} {r.stdout}{r.stderr}"

    def log(self):
        with open(self.path("log"), encoding="utf-8") as f:
            return f.read()

    def text(self, name):
        try:
            with open(os.path.join(self.home, name), encoding="utf-8") as f:
                return f.read().strip()
        except OSError:
            return None

    def has(self, name):
        return os.path.exists(os.path.join(self.home, name))

    # ---------------------------------------------------------------- GitHub
    def publish(self, tag, files):
        for name, data in files.items():
            self.write(f"github/{tag}/{name}", data)
        sums = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in files.items())
        self.write(f"github/{tag}/SHA256SUMS", sums.encode())
        self.write("github/latest", tag.encode())

    def publish_old(self, tag):
        with open(os.path.join(HERE, "support", "install-frame-1.28.6.sh"), "rb") as f:
            script = self.here(f.read().replace(b"@REPO@", REPO.encode()))
        entries = {"install.sh": OLD_INSTALL.encode(), "uninstall.sh": b"#!/bin/sh\n", "lhs/lighthousesync-panel": b"old panel"}
        for name in ("lighthousesync-panel.service", "lighthousesync.desktop"):
            entries["lhs/" + name] = b"old " + name.encode() + b" @BINARY@\n"
        for n in (48, 128, 256):
            entries[f"lhs/icons/lighthousesync-{n}.png"] = b"icon"
        self.publish(tag, {f"LighthouseSync-frame-{tag[1:]}.tar.gz": tar("QuestLHSync-frame/", entries), "install-frame.sh": script})

    def publish_new(self, tag):
        """What lhs/package.py makes of LHSync's own package, whose programs are stand-ins here"""
        version, device = tag[1:], os.path.join(ROOT, "headsets", "frame", "device")
        real = package.read
        entries = {"VERSION": version.encode() + b"\n", "lhsyncd": b"daemon " + version.encode(),
                   "lhsync_frame/bin/linuxarm64/driver_lhsync_frame.so": b"driver"}
        for name in ("install.sh", "uninstall.sh", "update.sh", "lhsync.service"):
            entries[name] = self.here(real(os.path.join(device, "package", name)))
        entries["lhsync_frame/driver.vrdrivermanifest"] = real(os.path.join(device, "driver", "driver.vrdrivermanifest"))
        for name in ("profile", "bindings"):
            entries[f"lhsync_frame/resources/input/lhsync_controller_{name}.json"] = b"{}"
        self.write("parts/LHSync-frame.tar.gz", tar("LHSync-frame/", entries))
        self.write("parts/panel", b"panel " + version.encode())
        package.PARTS, package.PANEL = self.path("parts"), self.path("parts/panel")
        package.read = lambda path: self.here(real(path))
        try:
            package.frame_tar(self.path("packed.tar.gz"), version, REPO)
            script = package.script("install-frame.sh", REPO)
        finally:
            package.read = real
        with open(self.path("packed.tar.gz"), "rb") as f:
            self.publish(tag, {f"LighthouseSync-frame-{version}.tar.gz": f.read(), "install-frame.sh": script})


def tar(prefix, entries):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w:gz") as t:
        for name, data in entries.items():
            info = tarfile.TarInfo(prefix + name)
            info.size, info.mode = len(data), 0o755 if name.endswith(".sh") else 0o644
            t.addfile(info, io.BytesIO(data))
    return out.getvalue()


SHARE, UNITS = ".local/share/", ".config/systemd/user/"
OURS, PART, OLD = SHARE + "lighthousesync/", SHARE + "lhsync/", SHARE + "questlhsync/"
TIMER = UNITS + "timers.target.wants/lighthousesync-update.timer"


def installed(box, version, what):
    check(box.text(OURS + "version") == "v" + version and box.text(PART + "VERSION") == version and
          box.text(PART + "lhsyncd") == "daemon " + version and box.text(OURS + "lighthousesync-panel") == "panel " + version, what)


def from_1_28(box):
    print("a headset with LighthouseSync 1.28.6, when a new version comes out")
    box.publish_old("v1.28.6")
    out = box.run("github/v1.28.6/install-frame.sh")
    check(out.startswith("0") and box.text(OLD + "lhs/version") == "v1.28.6" and box.has(TIMER), "1.28.6 installs, with automatic updates")
    box.publish_new("v2.0.1")
    out = box.run("home/" + OLD + "lhs/install-frame.sh", "--stage")
    check(out.startswith("0") and box.text(OLD + "lhs/staged/version") == "v2.0.1", "its updater downloads the new version")
    out = box.run("home/" + OLD + "lhs/install-frame.sh", "--apply")
    check(out.startswith("0"), "...and installs it at the next start")
    if not out.startswith("0"):
        print(out)
    installed(box, "2.0.1", "the new version is there: LHSync's part, the panel and the version")
    check(not box.has(UNITS + "questlhsync.service") and box.has(UNITS + "lhsync.service"), "one service, the new one")
    check("removedriver" in box.log() and "adddriver" in box.log(), "SteamVR has the new driver, not the old one")
    units = "".join(box.text(UNITS + "lighthousesync-" + u) or "" for u in ("update.service", "apply.service", "panel.service"))
    check("questlhsync" not in units and units.count("/lighthousesync/") >= 4, "the updates and the panel run from the new folder")
    check(box.has(TIMER), "automatic updates are still on")
    out = box.run("home/" + OURS + "install-frame.sh", "--stage")
    check("v2.0.1 is installed" in out and not box.has(OLD), "the next check finds nothing new, and clears the old folder away")


def later_updates(box):
    print("the versions after that")
    box.publish_new("v2.0.2")
    box.run("home/" + OURS + "install-frame.sh", "--stage")
    check(box.text(OURS + "staged/version") == "v2.0.2" and box.text(OURS + "version") == "v2.0.1", "a new version waits for the next start")
    out = box.run("home/" + OURS + "install-frame.sh", "--apply")
    installed(box, "2.0.2", "...and is installed then")
    check(out.startswith("0") and not box.has(OURS + "staged"), "nothing is left waiting")

    box.publish_new("v2.0.3")
    box.write("steamvr-runs", b"")
    out = box.run("home/" + PART + "update.sh", "--detach")  # as lhsyncd runs it
    installed(box, "2.0.3", "the PC can ask for an update")
    check(out.startswith("0") and "restart steamvr" not in box.log(), "...which doesn't restart SteamVR on the headset")
    check("someone/LighthouseSync" in (box.text(OURS + "install-frame.sh") or ""), "...and comes from this repository")

    box.publish_new("v2.0.4")
    with open(box.path("github/v2.0.4/LighthouseSync-frame-2.0.4.tar.gz"), "ab") as f:
        f.write(b"x")
    out = box.run("home/" + OURS + "install-frame.sh", "--stage")
    check(not out.startswith("0") and "SHA-256" in out and not box.has(OURS + "staged"), "a changed file isn't installed")


def uninstalling(box):
    print("uninstalling")
    out = box.run("home/" + OURS + "install-frame.sh", "--uninstall")
    left = [os.path.join(d, f) for d, _, files in os.walk(box.home) for f in files]
    check(out.startswith("0") and not left, "nothing is left" + "".join("\n         " + f for f in left))


def one_line(box):
    print("a headset without it")
    box.publish_new("v2.0.1")
    box.write("steamvr-runs", b"")
    out = box.run("github/v2.0.1/install-frame.sh", "--no-auto-update")
    installed(box, "2.0.1", "the one-line installer")
    check(out.startswith("0") and "restart steamvr.service" in box.log(), "...restarts SteamVR, which loads the driver")
    check(not box.has(TIMER) and box.has(UNITS + "lighthousesync-update.service"), "...without automatic updates, if asked, but the panel can look for one")
    out = box.run("github/v2.0.1/install-frame.sh")
    check(out.startswith("0") and box.has(TIMER), "installed again, it turns them on")


for test in ((from_1_28, later_updates, uninstalling), (one_line,)):
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        made_up = Box(folder)
        for step in test:
            step(made_up)
sys.exit(failed > 0)
