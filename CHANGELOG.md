# Changelog

What LighthouseSync changed, newest first. The first two numbers of a version are the QuestLHSync version it's built on, so 1.28.3 is QuestLHSync 1.28 with LighthouseSync's own changes. QuestLHSync's changes are in [its releases](https://github.com/CreoleVR/QuestLHSync/releases).

## 1.28.3 (2026-12-22)

- **Trackers stay put.** SteamVR corrects its base stations' places while you play, and every tracker used to jump with them for up to a second. That's now corrected in about 2 ms.
- **A new Devices page.** Battery, dongle, firmware and every tracking dropout of each tracker and controller, and which base stations are used, or why not.
- **OpenHouse works.** That's the open replacement for SteamVR's lighthouse driver, which runs several trackers from one dongle.
- **Better on a Steam Frame.** The alignment survives a jump of the headset's own tracking, lamps are left out more reliably, and there's a warning about a SteamOS problem with color cameras.
- **Updates from any fork you choose,** with a way back.
- **New docs:** a guide, troubleshooting, how it works, and measurements.

Everything in detail: [release notes for 1.28.3](docs/releases/1.28.3.md).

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
