#!/usr/bin/env python3
"""The Steam Frame's installer app: one window with one button. headset.py does the work."""
import os
import sys
import threading

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, GLib, Gtk  # noqa: E402

import headset  # noqa: E402

# seen by the headset under the same path: in a Flatpak that's ~/.var/app/<id>/cache/lighthousesync
FOLDER = os.path.join(GLib.get_user_cache_dir(), "lighthousesync")
GUIDE = f"https://github.com/{headset.REPO}/blob/master/docs/guide.md"


class Window(Adw.ApplicationWindow):
    def __init__(self, app, machine=None):
        super().__init__(application=app, title="LighthouseSync", default_width=600, default_height=660)
        self.machine = machine or headset.Headset()
        self.status, self.tag, self.problem, self.busy = None, "", "", False

        self.title_label = Gtk.Label(wrap=True, justify=Gtk.Justification.CENTER, css_classes=["title-1"])
        self.text_label = Gtk.Label(wrap=True, justify=Gtk.Justification.CENTER, css_classes=["dim-label"])
        self.button = Gtk.Button(halign=Gtk.Align.CENTER, margin_top=12)
        self.button.connect("clicked", lambda _: self.pressed())
        self.progress = Gtk.ProgressBar(margin_top=18, margin_start=48, margin_end=48, visible=False)
        icon = Gtk.Image(icon_name=headset.APP_ID, pixel_size=96, margin_bottom=6)

        self.log = Gtk.TextView(editable=False, cursor_visible=False, monospace=True, wrap_mode=Gtk.WrapMode.WORD_CHAR,
                                top_margin=12, bottom_margin=12, left_margin=12, right_margin=12)
        self.log.update_property([Gtk.AccessibleProperty.LABEL], ["What the installer did"])
        self.details = Adw.ExpanderRow(title="Details", visible=False)
        scroller = Gtk.ScrolledWindow(child=self.log, min_content_height=180)
        self.details.add_row(scroller)
        # to the newest line, whenever there's a new one or it's opened
        self.scrolled = scroller.get_vadjustment()
        self.scrolled.connect("changed", lambda s: s.set_value(s.get_upper() - s.get_page_size()))
        self.pc = Adw.ActionRow(title="On the PC", subtitle="LighthouseSync has to be there too, with SteamVR",
                                activatable=True)
        self.pc.add_suffix(Gtk.Image(icon_name="adw-external-link-symbolic"))
        self.pc.connect("activated", lambda _: Gtk.UriLauncher(uri=GUIDE + "#pc").launch(self, None, None))
        self.remove = Adw.ActionRow(title="Remove it from this headset", subtitle="Your PC stays as it is", visible=False)
        self.remove_button = Gtk.Button(label="Remove", valign=Gtk.Align.CENTER, css_classes=["destructive-action"])
        self.remove_button.connect("clicked", lambda _: self.ask_remove())
        self.remove.add_suffix(self.remove_button)
        rows = Adw.PreferencesGroup(margin_top=30)
        for row in (self.pc, self.remove, self.details):
            rows.add(row)

        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12, margin_top=30, margin_bottom=30, margin_start=18,
                      margin_end=18)
        for part in (icon, self.title_label, self.text_label, self.button, self.progress, rows):
            box.append(part)
        page = Adw.ToolbarView(content=Gtk.ScrolledWindow(child=Adw.Clamp(child=box, maximum_size=560),
                                                          hscrollbar_policy=Gtk.PolicyType.NEVER))
        page.add_top_bar(Adw.HeaderBar(show_title=False))
        self.set_content(page)
        self.look()

    # ------------------------------------------------------------ what it shows

    def show_view(self, v, main=True):
        self.title_label.set_label(v.title)
        self.text_label.set_label(v.text)
        self.button.set_label(v.button or " ")
        self.button.set_visible(bool(v.button))
        self.button.set_css_classes(["pill"] if v.again else ["pill", "suggested-action"])
        self.remove.set_visible(v.remove)

    def show_state(self):
        if not self.busy:
            self.show_view(headset.view(self.status, self.tag, self.problem))

    def say(self, line):
        def add():
            text = self.log.get_buffer()
            text.insert(text.get_end_iter(), line + "\n")
            self.details.set_visible(True)
        self.later(add)

    @staticmethod
    def later(what, *arguments):
        """from a thread, on the window's own"""
        def once():
            what(*arguments)
            return GLib.SOURCE_REMOVE
        GLib.idle_add(once)

    # ------------------------------------------------------------ what it does

    def look(self):
        self.status, self.tag, self.problem = None, "", ""
        self.show_state()

        def work():
            status, tag, problem = None, "", ""
            try:
                status = self.machine.status()
                self.later(self.found, status, "", "")
                tag = headset.latest()
            except headset.Failure as e:
                problem = str(e)
            self.later(self.found, status or headset.Status(), tag, problem)
        threading.Thread(target=work, daemon=True).start()

    def found(self, status, tag, problem):
        self.status, self.tag, self.problem = status, tag, problem
        self.show_state()

    def pressed(self):
        if not self.tag:
            self.look()
            return
        self.work("Installing", "This takes about a minute. SteamVR on the headset restarts once.",
                  lambda: headset.install(self.machine, self.tag, FOLDER, self.say),
                  "Installed", "Now start SteamVR on the PC and look around the room.", "It couldn't be installed")

    def ask_remove(self):
        dialog = Adw.AlertDialog(heading="Remove LighthouseSync from this headset?",
                                 body="Your trackers won't line up with this headset any more. The PC's part stays.")
        dialog.add_response("cancel", "Cancel")
        dialog.add_response("remove", "Remove")
        dialog.set_response_appearance("remove", Adw.ResponseAppearance.DESTRUCTIVE)
        dialog.set_close_response("cancel")
        dialog.connect("response", lambda _, answer: answer == "remove" and self.remove_it())
        dialog.present(self)

    def remove_it(self):
        self.work("Removing", "Just a moment.", lambda: headset.uninstall(self.machine, FOLDER, self.say),
                  "Removed", "It's completely gone once SteamVR on the headset has restarted.", "It couldn't be removed")

    def work(self, title, text, what, done, then, failed):
        if self.busy:
            return
        self.busy = True
        self.show_view(headset.View(title, text))
        self.progress.set_visible(True)
        pulse = GLib.timeout_add(80, lambda: self.progress.pulse() or GLib.SOURCE_CONTINUE)

        def finish(problem, status):
            GLib.source_remove(pulse)
            self.progress.set_visible(False)
            self.busy = False
            if status:
                self.status = status
            v = headset.view(self.status, self.tag, self.problem)
            if problem:
                self.details.set_expanded(True)
                self.show_view(headset.View(failed, problem[:1].upper() + problem[1:].rstrip(".") + ".", "Try again", remove=v.remove))
            else:
                self.show_view(headset.View(done, then, remove=v.remove))

        def go():
            problem, status = "", None
            try:
                what()
            except headset.Failure as e:
                problem = str(e)
            except Exception as e:  # a bug, but a window that never comes back is worse
                problem = f"{type(e).__name__}: {e}"
            try:
                status = self.machine.status()
            except headset.Failure:
                pass
            if problem:
                self.say(problem)
            self.later(finish, problem, status)
        threading.Thread(target=go, daemon=True).start()


def main():
    app = Adw.Application(application_id=headset.APP_ID, flags=Gio.ApplicationFlags.DEFAULT_FLAGS)
    # SteamOS is dark, but doesn't say so in a way libadwaita understands
    app.connect("startup", lambda a: a.get_style_manager().set_color_scheme(Adw.ColorScheme.PREFER_DARK))
    app.connect("activate", lambda a: (a.get_active_window() or Window(a)).present())
    return app.run(sys.argv)


if __name__ == "__main__":
    sys.exit(main())
