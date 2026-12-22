# Changelog

What LighthouseSync changed, newest first. The first two numbers of a version are the QuestLHSync version it's built on, so 1.28.3 is QuestLHSync 1.28 with LighthouseSync's own changes. QuestLHSync's changes are in [its releases](https://github.com/CreoleVR/QuestLHSync/releases).

## 1.28.3

**New**

- **Trackers no longer hop when SteamVR moves a base station.** SteamVR corrects its base stations' places now and then, and every tracker jumps with them: 11 cm in one recording, for up to a second. That's now corrected within a few milliseconds.
- **The alignment survives a jump of the headset's own tracking (Steam Frame).** If the headset's space suddenly moves, the trackers move with it right away. The alignment used to start over, which could leave trackers off for 10 seconds or more. If the headset had only lost its place for a moment, LighthouseSync notices and leaves the alignment alone. Tested with jumps added to a real recording.
- **Lamps are left out more reliably (Steam Frame, 2.0 base stations).** A base station is lit in only some of a camera's pictures. A light that's in nearly every one is a lamp or its reflection. In simulated rooms full of lamps, wrong alignments went from more than half of the runs to none.
- **A Devices page.** Battery, dongle, firmware and the last five minutes of tracking for each tracker and controller, the status of each dongle, and whether each base station is used, or why not.
- **OpenHouse works.** LighthouseSync notices by itself whether SteamVR's own lighthouse driver or OpenHouse is running. With OpenHouse it also shows signal, lost reports, repeaters and more than one dongle. Based on YusufOzmen01's work.
- **1.0 and 2.0 base stations in one room, with OpenHouse.** Tested with simulated rooms so far, not with real hardware.
- **A warning about a SteamOS problem.** With color cameras plugged into a Steam Frame, some SteamOS versions send one upper camera's picture twice. LighthouseSync notices, leaves the copy out and tells you how to get the other camera back.
- **Follow somebody's fork.** Changing the update source on the Updates page now offers that repository's latest release whatever its number, says what that means for your PC, and has a button to go back. The headset's source is shown too.

**Fixed**

- Installing a build from another repository no longer leaves the PC following the old one.
- Checking for updates after installing one still says that SteamVR has to restart.

**Behind the scenes**

- Every download includes the full license texts of everything it uses.
- Release builds restore no caches, and every build step's version is fixed, so nothing left over from another build can end up in a release.

## 1.28.2 (2026-12-19)

- **A new Cameras page.** It says what every light spot is taken for: a base station, another light, a dim one, or a lamp or window. Brackets show where each base station should be, and a second view shows everything around the headset. It used to be white dots on black.

## 1.28.1 (2026-11-02)

- Built on QuestLHSync 1.28, which tells lamps from base stations by the size of the light. It includes QuestLHSync 1.27.

## 1.26.5 (2026-10-24)

- **A base station that was moved stays where it is now.** It used to be put back at its old place again and again, and the alignment started over each time.
- **Recalibrate** also forgets the saved measurements between base stations.
- "Last seen" keeps its time when the alignment starts over.

## 1.26.4 (2026-10-24)

- **A bad first measurement between two base stations no longer sticks.** On a fresh install it could tilt the room and leave trackers a foot or two off.
- **The Steam Frame's page runs on the headset itself**, so it reacts right away. It used to be drawn on the PC and sent over the network.
- Installing an update from the headset's page no longer leaves the screen black.
- The Tracking view moves smoothly.

## 1.26.3 (2026-10-24)

- **A LighthouseSync page in the Steam Frame's own SteamVR dashboard**, with the headset's status and updates.

## 1.26.2 (2026-10-23)

- The PC installer no longer says the dashboard installs updates by itself. It offers them, and you choose.

## 1.26.1 (2026-10-23)

The first release, built on QuestLHSync 1.26.

- **A full dashboard**, as a window on the desktop and a page in SteamVR: overview, base stations, tracking view, settings and updates, with Cameras, Diagnostics and Log pages for developers.
- **Base station power:** wake, standby and sleep for 2.0 base stations over Bluetooth, by hand or together with SteamVR.
- **Settings in the dashboard** instead of SteamVR's settings file.
- **One-line installers** for the PC and the Steam Frame.
- **Updates:** the PC's dashboard offers new versions, the Steam Frame updates itself, and Magisk offers them on a Quest. Every download is checked.
