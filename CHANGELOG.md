# Changelog

What LighthouseSync changed, newest first. The first two numbers of a version are the version of [LHSync](https://github.com/LHSync/LHSync/releases) it's built on, so 2.0.1 is LHSync 2.0 with LighthouseSync's own changes. Up to 1.28 that was [QuestLHSync](https://github.com/CreoleVR/QuestLHSync/releases), which LHSync replaced. The downloads and pull requests from then are in [LighthouseSync-old](https://github.com/ronaldburns/LighthouseSync-old/releases).

## 2.0.4 (2026-12-29)

- **Trackers come back faster after your headset loses its place.** That's when it finds itself again somewhere else while its cameras can't see a base station. In recordings trackers were back in place within 12 seconds. It used to take up to 23.
- **Built on LHSync 2.0.2.**

Everything in detail: [release notes for 2.0.4](docs/releases/2.0.4.md).

## 2.0.3 (2026-12-27)

- **Base stations can be moved.** After you put them up somewhere else, trackers could stay meters off for good. LighthouseSync now notices that what it saved doesn't fit anymore and lines everything up again.
- **Rooms that are tilted in SteamVR line up too.** Moving a base station can tilt OpenHouse's whole room. LighthouseSync corrected up to 10 degrees and gave up beyond that. Now it's 30, and in a room tilted that far the headset's cameras help to find the level.

Everything in detail: [release notes for 2.0.3](docs/releases/2.0.3.md).

## 2.0.2 (2026-12-27)

- **Trackers stay in place much better when you take the headset off,** leave the room and come back, or cover the cameras. They could be 25 cm off for up to a minute after that.
- **The Tracking view shows the room in 3D.** Drag to turn it, scroll to zoom. The devices look as they do in SteamVR. **Above and front** shows both flat views at once.
- **Less work for your PC while you play.** The graphics card draws the window and the page in SteamVR, next to a game only 10 times a second. LighthouseSync searches over Bluetooth only when needed.
- **Built on LHSync 2.0.1,** which fixes Steam Frames that lost one of their two upper cameras.
- **One reason fixed for a Steam Frame's cameras not being found** until the headset is restarted.
- **More time to put base stations to sleep when SteamVR quits.** With more than four, the last ones could stay on.

Everything in detail: [release notes for 2.0.2](docs/releases/2.0.2.md).

## 2.0.1 (2026-12-24)

- **Built on LHSync 2.0,** the successor of QuestLHSync, which has ended. The dashboard, the tracking fixes, the extra headsets and the updates are all still here.
- **Color cameras on a Steam Frame.** LHSync's new headset part corrects the SteamOS bug that made both upper tracking cameras send the same picture.
- **Faster start with OpenHouse.** LighthouseSync no longer waits minutes for OpenHouse to call its room settled.
- **Fewer wrong first matches.** Trackers could first show up a meter or more from where they belong, for ten seconds or longer. This was in 1.28 too.
- **New settings:** hide trackers and controllers until they're lined up, and turn the alignment off.
- **Gone:** the settings **Any headset** and **Steady base stations**, and the ones for how a Pico 4's cameras sit.
- What 1.28 learned about your headset and your base stations comes along.

Everything in detail: [release notes for 2.0.1](docs/releases/2.0.1.md).

## 1.28.6 (2026-12-23)

- **An installer app for the Steam Frame.** Download it on the headset, open it and press Install. It also updates LighthouseSync and removes it. The one-line command still works.

Everything in detail: [release notes for 1.28.6](docs/releases/1.28.6.md).

## 1.28.5 (2026-12-23)

- **More headsets.** Rooted Pico 4, 4 Pro and 4 Enterprise, Quest 1 and Quest 2, and the Pico 4 Ultra and the Galaxy XR with a headset part from somebody else. [Which ones, and how well they're tested](docs/headsets.md).
- **Two Quest Pro problems fixed.** With newer headset software it could find no base stations, and with ALVR the Touch Pro controllers lost their button clicks.
- **The Devices page no longer loses your dongles.** On PCs set to use UTF-8 for all programs, the list of USB dongles could be missing.
- **LighthouseSync comes with its tests.** They run its own code in simulated rooms, on every pull request and before every release. [What they cover](lhs/tests/README.md), and how to measure the accuracy in your own room.

Everything in detail: [release notes for 1.28.5](docs/releases/1.28.5.md).

## 1.28.4 (2026-12-22)

- **The room no longer tips by mistake.** With three or more base stations, LighthouseSync works out which way is level from what the headset's cameras see. After the headset's tracking slipped, or you came back into the room, it could judge that from a few seconds and be about 1° wrong for a while. That moved trackers by up to 2 cm for every metre from the main base station. Now it takes half a minute's worth of sightings, or a difference too big to be a mistake.
- **OpenHouse is tested on real hardware,** with one dongle, 2.0 base stations and a Steam Frame. The trackers line up about as well as with SteamVR's own driver.
- **Corrected accuracy numbers.** The ones published with 1.28.3 were calculated with the wrong camera timing. [How it works](docs/how-it-works.md#how-well-it-works) has the right ones.

Everything in detail: [release notes for 1.28.4](docs/releases/1.28.4.md).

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
