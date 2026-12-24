"""What the Steam Frame's installer app does, without its window (window.py).

It installs the way the one-line command does: it takes install-frame.sh from the latest release, checks it against the
release's SHA256SUMS, and runs it on the headset. The script does the rest, with checks of its own. In a Flatpak, what
runs on the headset itself goes through flatpak-spawn --host.
"""
import hashlib
import os
import re
import subprocess
import time
import urllib.request
from dataclasses import dataclass

# build.py fills these in: the repository the app was built from, and its name as an app
REPO = "@REPO@"
APP_ID = "@APP_ID@"
if REPO.startswith("@"):
    REPO, APP_ID = "ronaldburns/LighthouseSync", "io.github.ronaldburns.LighthouseSync.Installer"

HERE = os.path.dirname(os.path.realpath(__file__))
SCRIPT = "install-frame.sh"
UNIT = "lighthousesync-install"  # the headset page's Install button uses this name too: never two at once
GITHUB = "https://github.com"


class Failure(Exception):
    """Something the person using it can be told"""


@dataclass
class Status:
    frame: bool = False      # a headset with SteamVR where a Steam Frame has it
    version: str = ""        # LighthouseSync's, "v1.28.5"
    other: str = ""          # QuestLHSync's or LHSync's headset part, without LighthouseSync
    repo: str = ""           # where its updates come from
    updates: bool = True     # automatic updates; on for a new install


# Read in one go: starting something on the headset from inside a Flatpak takes a moment each time
STATUS = r"""
data=$HOME/.local/share units=$HOME/.config/systemd/user
[ -x /opt/steamvr/bin/linuxarm64/vrpathreg ] && echo frame=yes
echo "version=$(cat "$data/lighthousesync/version" 2>/dev/null || cat "$data/questlhsync/lhs/version" 2>/dev/null)"
[ -f "$units/questlhsync.service" ] && echo service=QuestLHSync
[ -f "$units/lhsync.service" ] && echo service=LHSync
sed -n 's/^Environment=LHS_REPO=/repo=/p' "$units/lighthousesync-update.service" 2>/dev/null
[ -e "$units/timers.target.wants/lighthousesync-update.timer" ] && echo updates=yes
exit 0
"""


def parse_status(text):
    found = dict(line.split("=", 1) for line in text.splitlines() if "=" in line)
    version = found.get("version", "").strip()
    return Status(frame="frame" in found, version=version, other="" if version else found.get("service", ""),
                  repo=found.get("repo", "").strip(), updates="updates" in found or not version)


class Headset:
    """The headset itself, from inside the app"""

    def __init__(self, spawn=None):
        if spawn is None:
            spawn = ["flatpak-spawn", "--host"] if os.path.exists("/.flatpak-info") else []
        # Desktop mode has an XDG_RUNTIME_DIR of its own, where systemctl --user finds no systemd
        self.prefix = [*spawn, "env", f"XDG_RUNTIME_DIR=/run/user/{os.getuid() if hasattr(os, 'getuid') else 0}"]

    def run(self, *argv, **options):
        return subprocess.run([*self.prefix, *argv], capture_output=True, text=True, errors="replace", **options)

    def status(self):
        r = self.run("sh", "-c", STATUS)
        if r.returncode:
            raise Failure(f"couldn't look at the headset: {r.stderr.strip() or r.returncode}")
        return parse_status(r.stdout)

    def script(self, path, arguments, log, say):
        """Runs an install-frame.sh on the headset, in a unit of its own: installing restarts SteamVR there, and what's
        left to do after that has to happen even if this app is closed with it"""
        open(log, "w").close()
        p = subprocess.Popen([*self.prefix, "systemd-run", "--user", "--collect", "--quiet", "--wait", f"--unit={UNIT}",
                              f"--property=StandardOutput=append:{log}", f"--property=StandardError=append:{log}",
                              "bash", path, *arguments], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                             errors="replace")
        with open(log, encoding="utf-8", errors="replace") as f:
            while True:
                done = p.poll() is not None
                for line in f:
                    say(line.rstrip("\n"))
                if done:
                    break
                time.sleep(0.2)
        trouble = p.stdout.read().strip()
        if p.returncode:
            if "already" in trouble:
                raise Failure("another installation is still running")
            raise Failure(trouble or last_line(log) or f"it stopped with status {p.returncode}")


def last_line(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        lines = [line.strip() for line in f if line.strip()]
    return re.sub(r"^LighthouseSync: ", "", lines[-1]) if lines else ""


def fetch(url):
    request = urllib.request.Request(url, headers={"User-Agent": APP_ID})
    return urllib.request.urlopen(request, timeout=30)


def latest():
    """The latest release's tag. GitHub answers with a redirect to its page, and that isn't limited like its API is"""
    try:
        with fetch(f"{GITHUB}/{REPO}/releases/latest") as r:
            found = re.search(r"/releases/tag/([^/?#]+)$", r.geturl())
    except OSError as e:
        raise Failure(f"couldn't reach GitHub ({getattr(e, 'reason', None) or e})") from e
    if not found:
        raise Failure(f"{REPO} has no release")
    return found.group(1)


def download(tag, name, folder):
    """One file of a release, checked against the release's SHA256SUMS"""
    base = f"{GITHUB}/{REPO}/releases/download/{tag}"
    try:
        with fetch(f"{base}/SHA256SUMS") as r:
            sums = r.read().decode()
        with fetch(f"{base}/{name}") as r:
            data = r.read()
    except OSError as e:
        raise Failure(f"couldn't download {name} from {tag} ({getattr(e, 'reason', None) or e})") from e
    wanted = [line.split()[0] for line in sums.splitlines() if line.split()[1:] in ([name], ["*" + name])]
    if wanted != [hashlib.sha256(data).hexdigest()]:
        raise Failure(f"{name} doesn't match the SHA-256 in {tag}'s SHA256SUMS")
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name)
    with open(path, "wb") as f:
        f.write(data)
    return path


def install(headset, tag, folder, say):
    before = headset.status()
    if not before.frame:
        raise Failure("this isn't a Steam Frame")
    say(f"Downloading the installer of {tag} from {REPO}")
    script = download(tag, SCRIPT, folder)
    headset.script(script, ["--version", tag], os.path.join(folder, "install.log"), say)
    if before.version and not before.updates:  # they were turned off on the headset's own page: off they stay
        headset.run("sh", "-c", "systemctl --user disable --now lighthousesync-update.timer; "
                                "systemctl --user disable lighthousesync-apply.service")
        say("Automatic updates stay off, as they were.")


def uninstall(headset, folder, say):
    # the app's own copy of the script, so this works without a network. It's copied to where the headset sees it too
    os.makedirs(folder, exist_ok=True)
    script = os.path.join(folder, SCRIPT)
    with open(os.path.join(HERE, SCRIPT), "rb") as f, open(script, "wb") as out:
        out.write(f.read())
    headset.script(script, ["--uninstall"], os.path.join(folder, "install.log"), say)


@dataclass
class View:
    """What the window shows"""
    title: str
    text: str
    button: str = ""     # "": none
    again: bool = False  # the button isn't what most people want now
    remove: bool = False


def view(status, tag, problem=""):
    """status: None while it's being read; tag: the latest release, "" while it isn't known; problem: why not"""
    if status is None:
        return View("One moment", "Looking at this headset.")
    if not status.frame:
        return View("This isn't a Steam Frame", "This app only installs LighthouseSync on a Steam Frame. For a PC or "
                                                "another headset, see the guide.")
    here, new = status.version.lstrip("v"), tag.lstrip("v")
    remove = bool(here or status.other)
    if not tag:
        if problem:
            return View(f"LighthouseSync {here} is installed" if here else "Can't look for LighthouseSync",
                        f"Couldn't find the latest version: {problem}.", "Try again", remove=remove)
        return View("One moment", "Looking for the latest version.", remove=remove)
    restart = "SteamVR on the headset restarts once."
    if status.version and status.repo and status.repo.lower() != REPO.lower():
        return View(f"LighthouseSync {here} is installed", f"It comes from {status.repo}. Installing {new} from {REPO} "
                                                           f"replaces it. {restart}", f"Install {new}", remove=remove)
    if status.version == tag:
        keeps = "It keeps itself up to date." if status.updates else "Automatic updates are off."
        return View(f"LighthouseSync {here} is installed", f"That's the latest version. {keeps}", "Install again", True, remove)
    if status.version:
        return View(f"LighthouseSync {new} is available", f"You have {here}. {restart}", f"Update to {new}", remove=remove)
    if status.other:
        return View(f"Install LighthouseSync {new}", f"It replaces {status.other} on this headset. {restart}", "Install", remove=remove)
    return View(f"Install LighthouseSync {new}", f"It takes about a minute and needs no password. {restart} "
                                                 "After that it keeps itself up to date.", "Install")
