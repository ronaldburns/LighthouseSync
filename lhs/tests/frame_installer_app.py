"""Uses the Steam Frame's installer app (lhs/frame-installer) as a person would, on GitHub's arm64 Linux.

  python3 tests/frame_installer_app.py out/LighthouseSync-frame-installer.flatpak <folder for pictures>

It installs the Flatpak, makes this machine look like a Steam Frame (SteamVR's vrpathreg and a service named like it), and
then runs itself again inside the app: there it opens the window, presses Install and Remove, and looks at what's left on
the machine. The release it installs is the real latest one. It changes the machine it runs on, so it only does on GitHub.
"""
import os
import subprocess
import sys
import time

FAILED = []


def check(ok, what):
    print(("ok     " if ok else "FAILED ") + what, flush=True)
    if not ok:
        FAILED.append(what)
    return ok


def outside(bundle, pictures):
    if os.environ.get("GITHUB_ACTIONS") != "true":
        sys.exit("this installs things and pretends to be a Steam Frame, so it only runs on GitHub")
    home, steamvr = os.path.expanduser("~"), "/opt/steamvr/bin/linuxarm64"
    subprocess.run(["sudo", "mkdir", "-p", steamvr], check=True)
    subprocess.run(["sudo", "tee", f"{steamvr}/vrpathreg"], check=True, stdout=subprocess.DEVNULL, input=b'''#!/bin/sh
echo "$@" >> "$HOME/vrpathreg.txt"
''')
    subprocess.run(["sudo", "chmod", "755", f"{steamvr}/vrpathreg"], check=True)
    units = f"{home}/.config/systemd/user"
    os.makedirs(units, exist_ok=True)
    with open(f"{units}/steamvr.service", "w") as f:
        f.write("[Service]\nExecStart=/bin/sleep infinity\n")
    subprocess.run(["systemctl", "--user", "daemon-reload"], check=True)
    subprocess.run(["systemctl", "--user", "start", "steamvr.service"], check=True)

    flatpak = ["flatpak", "--user"]
    subprocess.run(["flatpak", "remote-add", "--user", "--if-not-exists", "flathub", "https://dl.flathub.org/repo/flathub.flatpakrepo"], check=True)
    for tries in range(3):  # GNOME's runtime comes from Flathub
        if subprocess.run(["flatpak", "install", "--user", "-y", "--noninteractive", bundle]).returncode == 0:
            break
        time.sleep(20)
    app = subprocess.run(["flatpak", "list", "--user", "--app", "--columns=application"], capture_output=True, text=True).stdout.split()[-1]
    subprocess.run(["flatpak", "info", "--user", app])
    permissions = subprocess.run(["flatpak", "info", "--user", "--show-permissions", app], capture_output=True, text=True).stdout
    check("filesystems" not in permissions and "org.freedesktop.Flatpak=talk" in permissions, "the app can't see files, and may start things on the headset")
    os.makedirs(pictures, exist_ok=True)
    tests = os.path.dirname(os.path.abspath(__file__))
    r = subprocess.run(["xvfb-run", "-a", "-s", "-screen 0 1280x800x24", "flatpak", "run", "--user", "--env=GSK_RENDERER=cairo", f"--filesystem={tests}:ro",
                        f"--filesystem={os.path.abspath(pictures)}", "--command=python3", app, os.path.abspath(__file__), "--inside", os.path.abspath(pictures)])
    check(r.returncode == 0, "the app does what it should")
    # the way it's normally started: through its launcher, on its own
    p = subprocess.Popen(["xvfb-run", "-a", "flatpak", "run", "--user", "--env=GSK_RENDERER=cairo", app])
    time.sleep(12)
    check(p.poll() is None, "it starts from its launcher")
    subprocess.run(["flatpak", "kill", app])
    p.wait()


def inside(pictures):
    sys.path.insert(0, "/app/share/lighthousesync-installer")
    import headset
    import window
    from window import Adw, GLib, Gtk
    machine = headset.Headset()

    def wait(what, seconds):
        until, context = time.time() + seconds, GLib.MainContext.default()
        while not what() and time.time() < until:
            context.iteration(False) or time.sleep(0.02)
        return what()

    def picture(name):
        wait(lambda: False, 1)
        paper = Gtk.Snapshot()
        Gtk.WidgetPaintable.new(w).snapshot(paper, w.get_width(), w.get_height())
        w.get_native().get_renderer().render_texture(paper.to_node(), None).save_to_png(os.path.join(pictures, f"{name}.png"))

    def title():
        return w.title_label.get_label()

    def there(command):
        return machine.run("sh", "-c", command).returncode == 0

    def log():
        text = w.log.get_buffer()
        return text.get_text(text.get_start_iter(), text.get_end_iter(), False)

    app = Adw.Application(application_id=headset.APP_ID)
    app.register(None)
    app.get_style_manager().set_color_scheme(Adw.ColorScheme.PREFER_DARK)
    w = window.Window(app)
    w.present()
    lhsync, ours, units = "$HOME/.local/share/lhsync", "$HOME/.local/share/lighthousesync", "$HOME/.config/systemd/user"

    check(wait(lambda: title().startswith("Install LighthouseSync "), 60), f"it offers to install: \"{title()}\"")
    check(not w.remove.get_visible(), "...and not to remove what isn't there")
    picture("install")
    steamvr = machine.run("systemctl", "--user", "show", "-P", "MainPID", "steamvr.service").stdout.strip()
    tag = w.tag
    w.button.emit("clicked")
    check(wait(lambda: title() == "Installing", 5) and not w.button.get_visible(), "pressed: it says so, and can't be pressed twice")
    wait(lambda: "Downloading" in log(), 20)
    picture("installing")
    check(wait(lambda: not w.busy, 180) and title() == "Installed", f"then: \"{title()}\", {w.text_label.get_label()}")
    picture("installed")
    print(log())
    check(there(f"[ \"$(cat {ours}/version)\" = {tag} ]"), f"{tag} is on the headset")
    check(there(f"[ -x {lhsync}/lhsyncd ] && [ -x {ours}/lighthousesync-panel ]"), "...with its programs")
    # one at a time: is-enabled is happy when any of them is
    services = ("lhsync.service", "lighthousesync-panel.service", "lighthousesync-update.timer", "lighthousesync-apply.service")
    check(all(there(f"systemctl --user is-enabled {s}") for s in services), "...which start by themselves, and keep up to date")
    check(there(f"grep -q 'adddriver .*/lhsync_frame' $HOME/vrpathreg.txt"), "...and SteamVR knows its driver")
    check(there(f"sleep 2; [ \"$(systemctl --user show -P MainPID steamvr.service)\" != {steamvr} ] && systemctl --user is-active steamvr.service"), "SteamVR was restarted")

    machine.run("sh", "-c", "systemctl --user disable --now lighthousesync-update.timer")
    w.look()
    check(wait(lambda: title() == f"LighthouseSync {tag[1:]} is installed", 60) and "off" in w.text_label.get_label(), f"opened again: \"{title()}\", {w.text_label.get_label()}")
    check(w.remove.get_visible(), "...and it can be removed")
    picture("up-to-date")
    w.button.emit("clicked")
    check(wait(lambda: not w.busy, 180) and title() == "Installed", "installed again over it")
    check(not there("systemctl --user is-enabled lighthousesync-update.timer") and there(f"[ -f {units}/lighthousesync-update.service ]"), "...automatic updates stayed off")

    w.ask_remove()
    picture("remove")
    question = w.get_visible_dialog()
    question.emit("response", "remove")
    question.force_close()
    check(wait(lambda: not w.busy and title() == "Removed", 60), f"removed: \"{title()}\"")
    check(not there(f"[ -e {lhsync} ] || [ -e {ours} ]") and not there(f"ls {units} | grep -E 'lhsync|lighthousesync'"), "...nothing of it is left on the headset")
    check(there("grep -q 'removedriver .*/lhsync_frame' $HOME/vrpathreg.txt"), "...and SteamVR forgot its driver")

    # when something goes wrong: a release that isn't there
    w.tag = "v0.0.0"
    w.button.set_label("Install")
    w.pressed()
    check(wait(lambda: not w.busy, 60) and title() == "It couldn't be installed", f"a release that isn't there: \"{title()}\", {w.text_label.get_label()}")
    picture("failed")
    s = w.scrolled
    check(w.details.get_expanded() and "Not Found" in log() and s.get_page_size() > 100 and s.get_value() > s.get_upper() - s.get_page_size() - 2, "...with the details open, at the newest line")
    machine.run("sh", "-c", "mkdir -p $HOME/away && sudo mv /opt/steamvr /opt/steamvr-away")
    w.look()
    check(wait(lambda: title() == "This isn't a Steam Frame", 30) and not w.button.get_visible(), "somewhere else: it says that, and has no button")
    picture("elsewhere")


if __name__ == "__main__":
    if sys.argv[1] == "--inside":
        inside(sys.argv[2])
    else:
        outside(os.path.abspath(sys.argv[1]), sys.argv[2])
    sys.exit(1 if FAILED else 0)
