"""Packs a LighthouseSync release into out/lhs-release/ from what was built before: the driver folder out/questlhsync (the
"lighthousesync" preset), LHSync's headset parts in build/headsets/out (tools/build_headsets.py) and the headset's panel
in build/panel (lhs/build_panel.py). Stamp the version before building any of them (lhs/stamp.py).

  LighthouseSync-steamvr-<version>.zip         the SteamVR driver folder questlhsync/ (driver, dashboard, openvr_api.dll)
  LighthouseSync-quest-module-<version>.zip    the Quest's Magisk module
  LighthouseSync-pico-module-<version>.zip     the Pico 4's
  LighthouseSync-frame-<version>.tar.gz        the Steam Frame's: LHSync's own package (LHSync-frame/), LighthouseSync's
                                               panel and installer (lighthousesync/), and a way in for the updater of
                                               1.28 and older (QuestLHSync-frame/)
  install.ps1, install-frame.sh                the one-line installers, pointed at the repository
  quest-update.json, pico-update.json          Magisk's update feeds for the modules
  SHA256SUMS                                   all of the above

  python lhs/package.py <version> <owner/name>

Each package has LICENSE, the third-party notices and, in licenses/, the full text of every license they name. Refuses
when a build is missing or has another version, so a release never ships stale binaries.
"""
import hashlib
import io
import json
import os
import re
import shutil
import sys
import tarfile
import time
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DRIVER = os.path.join(ROOT, "out", "questlhsync")
DRIVER_FILES = ("driver.vrdrivermanifest", "resources/settings/default.vrsettings", "bin/win64/driver_questlhsync.dll",
                "bin/win64/QuestLHSync.exe", "bin/win64/openvr_api.dll")
PARTS = os.path.join(ROOT, "build", "headsets", "out")
PANEL = os.path.join(ROOT, "build", "panel", "lighthousesync-panel")
DEST = os.path.join(ROOT, "out", "lhs-release")
NOTICES = (("LICENSE", "LICENSE"), ("THIRD_PARTY_NOTICES.md", "THIRD_PARTY_NOTICES.md"),
           ("lhs/THIRD_PARTY_NOTICES.md", "THIRD_PARTY_NOTICES-LighthouseSync.md")) + tuple(
    # the texts both notices point at
    ("third_party/" + path, "licenses/" + name) for path, name in (
        ("openvr/LICENSE", "openvr.txt"), ("minhook/LICENSE.txt", "minhook.txt"), ("frida/COPYING", "frida.txt"),
        ("imgui/LICENSE.txt", "imgui.txt"), ("imgui/PROGGY.txt", "proggy-fonts.txt"), ("fonts/OFL.txt", "fonts-OFL.txt"),
        ("vulkan/LICENSE", "vulkan-headers.txt"), ("openhouse/LICENSE", "openhouse.txt"),
        ("musl/COPYRIGHT", "musl.txt")))
TEXT = (".sh", ".service", ".desktop", ".md", ".txt", "LICENSE", "version")


def read(path):
    with open(os.path.join(ROOT, path), "rb") as f:
        data = f.read()
    return data.replace(b"\r\n", b"\n") if path.endswith(TEXT) else data


def notices():
    for source, name in NOTICES:
        yield name, read(source)


def script(name, repo):
    text = read(os.path.join("lhs", name)).decode("utf-8").replace("\r\n", "\n")
    if "@REPO@" not in text:
        sys.exit(f"lhs/{name} has no @REPO@ to fill in")
    text = text.replace("@REPO@", repo)
    return (text.replace("\n", "\r\n") if name.endswith(".ps1") else text).encode("utf-8")


def steamvr_zip(out, version):
    for name in DRIVER_FILES:
        if not os.path.isfile(os.path.join(DRIVER, name)):
            sys.exit(f"out/questlhsync/{name} is missing: build with the lighthousesync preset")
    with open(os.path.join(DRIVER, "bin", "win64", "driver_questlhsync.dll"), "rb") as f:
        if version.encode() + b"\0" not in f.read():
            sys.exit(f"the driver in out/questlhsync isn't version {version}: stamp it and build it again")
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for name in DRIVER_FILES:
            z.write(os.path.join(DRIVER, name), "questlhsync/" + name)
        for name, data in notices():
            z.writestr(name, data)


def version_code(version):
    """What Magisk compares. It has to stay above 1.28's (1028006), whose module takes its updates from the same feed"""
    n = [int(x) for x in version.split(".")] + [0, 0]
    return n[0] * 1000000 + n[1] * 1000 + n[2]


def module_zip(kind, out, version, repo):
    """LHSync's module, with LighthouseSync's name, and its updates from this repository's releases"""
    path = os.path.join(PARTS, f"LHSync-{kind}.zip")
    if not os.path.isfile(path):
        sys.exit(f"LHSync-{kind}.zip is missing: run tools/build_headsets.py")
    with zipfile.ZipFile(path) as source, zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for info in source.infolist():
            data = source.read(info)
            if info.filename == "module.prop":
                prop = data.decode("utf-8")
                if f"version=v{version}" not in prop.splitlines():
                    sys.exit(f"LHSync-{kind}.zip isn't version {version}: stamp it and build it again")
                prop = re.sub(r"(?m)^name=LHSync", "name=LighthouseSync", prop)
                prop = re.sub(r"(?m)^versionCode=.*$", f"versionCode={version_code(version)}", prop)
                prop = prop.rstrip("\n") + f"\nupdateJson=https://github.com/{repo}/releases/latest/download/{kind}-update.json\n"
                data = prop.encode("utf-8")
            z.writestr(info, data)
        for name, data in notices():
            if name not in z.namelist():
                z.writestr(name, data)


def frame_tar(out, version, repo):
    path = os.path.join(PARTS, "LHSync-frame.tar.gz")
    for needed, how in ((path, "tools/build_headsets.py"), (PANEL, "lhs/build_panel.py")):
        if not os.path.isfile(needed):
            sys.exit(f"{os.path.relpath(needed, ROOT)} is missing: run {how}")
    ours = [("LHSync-frame/update.sh", read("lhs/frame/update.sh"), 0o755),
            ("QuestLHSync-frame/install.sh", read("lhs/frame/questlhsync-install.sh"), 0o755),
            ("QuestLHSync-frame/uninstall.sh", read("lhs/frame/questlhsync-uninstall.sh"), 0o755),
            ("lighthousesync/version", f"v{version}\n".encode(), 0o644),
            ("lighthousesync/install-frame.sh", script("install-frame.sh", repo), 0o755),
            ("lighthousesync/lighthousesync-panel", read(PANEL), 0o755)]
    ours += [(f"lighthousesync/{name}", read(f"lhs/panel/{name}"), 0o644)
             for name in ("lighthousesync-panel.service", "lighthousesync.desktop")]
    ours += [(f"lighthousesync/icons/lighthousesync-{n}.png", read(f"lhs/panel/icons/lighthousesync-{n}.png"), 0o644)
             for n in (48, 128, 256)]
    ours += [("lighthousesync/" + name, data, 0o644) for name, data in notices()]
    with tarfile.open(path, "r:gz") as source, tarfile.open(out, "w:gz") as t:
        if source.extractfile("LHSync-frame/VERSION").read().decode().strip() != version:
            sys.exit(f"LHSync-frame.tar.gz isn't version {version}: stamp it and build it again")
        for m in source.getmembers():
            if m.name not in [name for name, _, _ in ours]:
                t.addfile(m, source.extractfile(m) if m.isfile() else None)
        for name, data, mode in ours:
            info = tarfile.TarInfo(name)
            info.size, info.mode, info.mtime = len(data), mode, int(time.time())
            t.addfile(info, io.BytesIO(data))


def main():
    if len(sys.argv) != 3 or not re.fullmatch(r"v?\d+\.\d+\.\d+", sys.argv[1]) or not re.fullmatch(r"[\w.-]+/[\w.-]+", sys.argv[2]):
        sys.exit(__doc__)
    version, repo = sys.argv[1].lstrip("v"), sys.argv[2]
    tag = "v" + version
    shutil.rmtree(DEST, ignore_errors=True)
    os.makedirs(DEST)

    def dest(name):
        return os.path.join(DEST, name)

    steamvr_zip(dest(f"LighthouseSync-steamvr-{version}.zip"), version)
    frame_tar(dest(f"LighthouseSync-frame-{version}.tar.gz"), version, repo)
    for kind in ("quest", "pico"):
        name = f"LighthouseSync-{kind}-module-{version}.zip"
        module_zip(kind, dest(name), version, repo)
        with open(dest(f"{kind}-update.json"), "w", newline="\n") as f:
            json.dump({"version": tag, "versionCode": version_code(version),
                       "zipUrl": f"https://github.com/{repo}/releases/download/{tag}/{name}",
                       "changelog": f"https://github.com/{repo}/releases/download/{tag}/changelog.md"}, f, indent=2)
            f.write("\n")
    for name in ("install.ps1", "install-frame.sh"):
        with open(dest(name), "wb") as f:
            f.write(script(name, repo))
    with open(dest("changelog.md"), "w", newline="\n") as f:  # what Magisk shows; the workflow fills it in
        f.write(f"## LighthouseSync {tag}\n\nSee https://github.com/{repo}/releases/tag/{tag}\n")

    lines = []
    for name in sorted(os.listdir(DEST)):
        with open(dest(name), "rb") as f:
            lines.append(f"{hashlib.sha256(f.read()).hexdigest()}  {name}\n")
    with open(dest("SHA256SUMS"), "w", newline="\n") as f:
        f.writelines(lines)
    for name in sorted(os.listdir(DEST)):
        print(f"  {name}  ({os.path.getsize(dest(name)) / 1e6:.2f} MB)")
    print(f"packed {tag} from {repo} into {DEST}")


if __name__ == "__main__":
    main()
