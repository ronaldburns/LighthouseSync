#!/usr/bin/env python3
"""Builds the Steam Frame's installer app: out/LighthouseSync-frame-installer.flatpak

  python3 lhs/frame-installer/build.py        on Linux, with flatpak and appstream-compose

It's only scripts, so it needs neither the GNOME SDK nor an arm64 PC. Installing it downloads GNOME's runtime from Flathub.
Its name as an app and where it installs from follow LHS_REPO, so a fork's app is its own (io.github.<owner>.<name>.Installer).
"""
import datetime
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.realpath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
BUILD = os.path.join(ROOT, "build", "frame-installer")
BUNDLE = os.path.join(ROOT, "out", "LighthouseSync-frame-installer.flatpak")
RUNTIME, RUNTIME_VERSION = "org.gnome.Platform", "51"
PERMISSIONS = ["--share=ipc", "--socket=wayland", "--socket=fallback-x11", "--device=dri",
               "--share=network",                       # GitHub's releases
               "--talk-name=org.freedesktop.Flatpak"]  # what it installs runs on the headset itself, not in the app


def element(name):
    """A part of an app's name: letters, digits and underscores, not starting with a digit"""
    name = re.sub(r"[^A-Za-z0-9_]", "_", name)
    return "_" + name if name[:1].isdigit() else name


def names(repo, version, date):
    owner, name = repo.split("/")
    return {"@REPO@": repo, "@OWNER@": owner, "@OWNER_ID@": element(owner).lower(), "@VERSION@": version, "@DATE@": date,
            "@APP_ID@": f"io.github.{element(owner)}.{element(name)}.Installer"}


def filled(path, values):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read().replace("\r\n", "\n")
    for key, value in values.items():
        text = text.replace(key, value)
    return text


def files(values):
    """(path in the app, contents, whether it's a program)"""
    app = values["@APP_ID@"]
    share = "share/lighthousesync-installer"
    yield f"{share}/headset.py", filled(os.path.join(HERE, "headset.py"), values), False
    yield f"{share}/window.py", filled(os.path.join(HERE, "window.py"), values), True
    yield f"{share}/install-frame.sh", filled(os.path.join(ROOT, "lhs", "install-frame.sh"), {"@REPO@": values["@REPO@"]}), True
    yield f"share/applications/{app}.desktop", filled(os.path.join(HERE, "app.desktop"), values), False
    yield f"share/metainfo/{app}.metainfo.xml", filled(os.path.join(HERE, "app.metainfo.xml"), values), False
    for size in (48, 128, 256):
        with open(os.path.join(ROOT, "lhs", "panel", "icons", f"lighthousesync-{size}.png"), "rb") as f:
            yield f"share/icons/hicolor/{size}x{size}/apps/{app}.png", f.read(), False
    for source, name in (("LICENSE", "LICENSE"), ("THIRD_PARTY_NOTICES.md", "THIRD_PARTY_NOTICES.md")):
        yield f"share/licenses/{app}/{name}", filled(os.path.join(ROOT, source), {}), False


def main():
    for tool in ("flatpak", "appstreamcli"):
        if not shutil.which(tool):
            sys.exit(f"{tool} not found: this builds on Linux, with flatpak and appstream-compose installed")
    version = os.environ.get("LHS_VERSION") or "0-dev"
    values = names(os.environ.get("LHS_REPO") or "ronaldburns/LighthouseSync", version, datetime.date.today().isoformat())
    app = values["@APP_ID@"]
    shutil.rmtree(BUILD, ignore_errors=True)
    os.makedirs(os.path.dirname(BUNDLE), exist_ok=True)
    folder, repo = os.path.join(BUILD, "app"), os.path.join(BUILD, "repo")

    def run(*argv):
        subprocess.run(argv, check=True)

    # what "flatpak build-init" writes. It only does with the GNOME SDK installed, which nothing here needs
    os.makedirs(os.path.join(folder, "var", "tmp"))
    with open(os.path.join(folder, "metadata"), "w") as f:
        f.write(f"[Application]\nname={app}\nruntime={RUNTIME}/aarch64/{RUNTIME_VERSION}\n"
                f"sdk={RUNTIME.replace('Platform', 'Sdk')}/aarch64/{RUNTIME_VERSION}\n")
    for path, data, program in files(values):
        to = os.path.join(folder, "files", *path.split("/"))
        os.makedirs(os.path.dirname(to), exist_ok=True)
        with open(to, "wb") as f:
            f.write(data if isinstance(data, bytes) else data.encode())
        os.chmod(to, 0o755 if program else 0o644)
    os.makedirs(os.path.join(folder, "files", "bin"))
    os.symlink("../share/lighthousesync-installer/window.py", os.path.join(folder, "files", "bin", "lighthousesync-installer"))
    # what Discover shows before it's installed: name, icon and description
    run("appstreamcli", "compose", "--prefix=/", f"--origin={app}", f"--components={app}", "--print-report=on-error",
        f"--result-root={folder}/files", f"--data-dir={folder}/files/share/app-info/xmls",
        f"--icons-dir={folder}/files/share/app-info/icons/flatpak", f"{folder}/files")
    run("flatpak", "build-finish", "--command=lighthousesync-installer", *PERMISSIONS, folder)
    run("flatpak", "build-export", "--arch=aarch64", f"--subject=LighthouseSync Installer {version}", repo, folder, "stable")
    run("flatpak", "build-bundle", "--arch=aarch64", "--runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo", repo, BUNDLE,
        app, "stable")
    print(f"built {BUNDLE} ({os.path.getsize(BUNDLE) / 1e3:.0f} KB): {app} {version}")


if __name__ == "__main__":
    main()
