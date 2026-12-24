"""The Steam Frame's installer app (lhs/frame-installer), without its window, a headset or a network.

  python lhs/tests/frame_installer_test.py
"""
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as xml

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "frame-installer"))
import build  # noqa: E402
import headset  # noqa: E402

failed = 0


def check(ok, what):
    global failed
    print(("ok     " if ok else "FAILED ") + what)
    failed += not ok


def fails(what, *arguments):
    try:
        what(*arguments)
    except headset.Failure as e:
        return str(e)
    return ""


def what_it_says():
    frame = dict(frame=True)
    cases = [
        ("nothing installed", headset.Status(**frame), "v1.28.5", "", "Install LighthouseSync 1.28.5", "Install", False),
        ("an older version", headset.Status(version="v1.28.4", repo=headset.REPO, **frame), "v1.28.5", "", "LighthouseSync 1.28.5 is available", "Update to 1.28.5", True),
        ("the latest", headset.Status(version="v1.28.5", repo=headset.REPO, **frame), "v1.28.5", "", "LighthouseSync 1.28.5 is installed", "Install again", True),
        ("somebody's fork", headset.Status(version="v1.28.9", repo="some/fork", **frame), "v1.28.5", "", "LighthouseSync 1.28.9 is installed", "Install 1.28.5", True),
        ("QuestLHSync", headset.Status(other="QuestLHSync", **frame), "v1.28.5", "", "Install LighthouseSync 1.28.5", "Install", True),
        ("no network", headset.Status(**frame), "", "couldn't reach GitHub", "Can't look for LighthouseSync", "Try again", False),
        ("no network, but installed", headset.Status(version="v1.28.4", **frame), "", "couldn't reach GitHub", "LighthouseSync 1.28.4 is installed", "Try again", True),
        ("not a Steam Frame", headset.Status(), "v1.28.5", "", "This isn't a Steam Frame", "", False),
    ]
    for name, status, tag, problem, title, button, remove in cases:
        v = headset.view(status, tag, problem)
        check((v.title, v.button, v.remove) == (title, button, remove), f"{name}: \"{v.title}\", [{v.button}]")
    check("off" in headset.view(headset.Status(version="v1.28.5", updates=False, **frame), "v1.28.5").text, "...and whether it keeps itself up to date")


def what_is_there():
    """The questions it asks the headset, on a made-up one"""
    sh = shutil.which("sh") or shutil.which("bash")
    if not sh:
        print("       no sh here: left out")
        return
    with tempfile.TemporaryDirectory() as home:
        def look():
            text = headset.STATUS.replace("/opt/steamvr", "$HOME/steamvr")
            r = subprocess.run([sh, "-c", text], capture_output=True, text=True, env={**os.environ, "HOME": home.replace("\\", "/")})
            return headset.parse_status(r.stdout) if r.returncode == 0 else r

        def put(path, text=""):
            path = os.path.join(home, *path.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", newline="\n") as f:
                f.write(text)
            os.chmod(path, 0o755)

        check(look() == headset.Status(), "an empty home: not a Steam Frame")
        put("steamvr/bin/linuxarm64/vrpathreg", "#!/bin/sh\n")
        check(look() == headset.Status(frame=True), "a new Steam Frame")
        put(".config/systemd/user/questlhsync.service")
        check(look() == headset.Status(frame=True, other="QuestLHSync"), "...with QuestLHSync")
        put(".local/share/questlhsync/lhs/version", "v1.28.4\n")
        put(".config/systemd/user/lighthousesync-update.service", "[Service]\nEnvironment=LHS_REPO=some/fork\n")
        check(look() == headset.Status(True, "v1.28.4", "", "some/fork", False), "...with somebody's LighthouseSync, automatic updates off")
        put(".config/systemd/user/timers.target.wants/lighthousesync-update.timer")
        check(look().updates, "...and on")
        put(".config/systemd/user/lhsync.service")
        put(".local/share/lighthousesync/version", "v2.0.1\n")
        check(look().version == "v2.0.1", "...and a newer one, in its new folder")


class Answer(io.BytesIO):
    def __init__(self, data=b"", url=""):
        super().__init__(data)
        self.url = url

    def geturl(self):
        return self.url


class FakeHeadset:
    def __init__(self, status):
        self.now, self.did = status, []

    def status(self):
        return self.now

    def script(self, path, arguments, log, say):
        with open(path, "rb") as f:
            self.did.append((f.read(), arguments))

    def run(self, *argv):
        self.did.append(argv[-1])


def installing():
    script, base = b"#!/bin/bash\necho hello\n", f"https://github.com/{headset.REPO}/releases"
    good = f"{'0' * 64}  other.zip\n{hashlib.sha256(script).hexdigest()}  install-frame.sh\n".encode()
    web = {f"{base}/latest": (b"", f"{base}/tag/v1.28.6")}
    real, here = headset.fetch, headset.HERE

    def fetch(url):
        if url not in web:
            raise OSError("no such page")
        return Answer(*web[url])
    headset.fetch = fetch
    try:
        with tempfile.TemporaryDirectory() as folder:
            check(headset.latest() == "v1.28.6", "the latest release is found")
            put = f"{base}/download/v1.28.6"
            web[f"{put}/install-frame.sh"], web[f"{put}/SHA256SUMS"] = (script,), (good,)
            frame = FakeHeadset(headset.Status(frame=True))
            headset.install(frame, "v1.28.6", folder, lambda _: None)
            check(frame.did == [(script, ["--version", "v1.28.6"])], "its script runs on the headset, for that version")
            frame = FakeHeadset(headset.Status(frame=True, version="v1.28.5", updates=False))
            headset.install(frame, "v1.28.6", folder, lambda _: None)
            check(len(frame.did) == 2 and "disable --now lighthousesync-update.timer" in frame.did[1], "automatic updates that were off stay off")
            for sums, why in ((good.replace(b"install-frame.sh", b"x"), "isn't in the checksums"), (good.replace(good[80:90], b"0123456789"), "doesn't match")):
                web[f"{put}/SHA256SUMS"] = (sums,)
                frame = FakeHeadset(headset.Status(frame=True))
                check("SHA-256" in fails(headset.install, frame, "v1.28.6", folder, print) and not frame.did, f"a script that {why} doesn't run")
            frame = FakeHeadset(headset.Status())
            check(fails(headset.install, frame, "v1.28.6", folder, print) and not frame.did, "nothing runs on something that isn't a Steam Frame")
            web.clear()
            check("couldn't reach GitHub" in fails(headset.latest), "no network: it says so")
            headset.HERE = os.path.join(build.ROOT, "lhs")  # where the app has its own copy
            headset.uninstall(frame, folder, print)
            check(frame.did[-1][1] == ["--uninstall"], "removing it works without a network")
    finally:
        headset.fetch, headset.HERE = real, here


def the_app():
    for repo, app in (("ronaldburns/LighthouseSync", headset.APP_ID), ("some-one/Lighthouse.Sync", "io.github.some_one.Lighthouse_Sync.Installer"),
                      ("4uva4ek/LighthouseSync", "io.github._4uva4ek.LighthouseSync.Installer")):
        values = build.names(repo, "1.28.6", "2026-12-23")
        parts = {path: data for path, data, _ in build.files(values)}
        text = {path: data for path, data in parts.items() if isinstance(data, str)}
        check(values["@APP_ID@"] == app, f"{repo}'s app is {app}")
        left = [path for path, data in text.items() if any(key in data for key in values)]
        check(not left and f'REPO = "{repo}"' in parts["share/lighthousesync-installer/headset.py"], f"...and installs from there {left or ''}")
        info = xml.fromstring(parts[f"share/metainfo/{app}.metainfo.xml"])
        check(info.findtext("id") == app and f"Icon={app}\n" in parts[f"share/applications/{app}.desktop"] and f"share/icons/hicolor/128x128/apps/{app}.png" in parts, "...with its own name and icon")
        check(all("\r" not in data for data in text.values()), "...and Unix line ends")


for part in (what_it_says, what_is_there, installing, the_app):
    part()
sys.exit(1 if failed else 0)
