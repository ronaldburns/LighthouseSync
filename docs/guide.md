# Guide

- [What you need](#what-you-need)
- [Installing](#installing)
- [The first start](#the-first-start)
- [The dashboard's pages](#the-dashboards-pages)
- [Settings](#settings)
- [The Steam Frame's page](#the-steam-frames-page)
- [Updates](#updates)
- [Uninstall](#uninstall)

## What you need

- A **Steam Frame**, which needs no root, or a **Quest** or **Pico 4** rooted with
  [Magisk](https://github.com/topjohnwu/Magisk). A Pico 4 Ultra and a Galaxy XR work with a headset part from somebody
  else. [Headsets](headsets.md) says which ones are tested, and how.
- **SteamVR base stations,** 1.0 or 2.0. Using both kinds at once takes [OpenHouse](openhouse.md).
- **Windows with SteamVR,** with the headset streamed by Steam Link, Air Link, Virtual Desktop, ALVR,
  Pico Connect or anything else.
- The PC and the headset on the **same local network.**
- At least **one tracker or controller switched on.** SteamVR only shows base stations while one is.

## Installing

### PC

Run this in PowerShell:

```powershell
irm https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install.ps1 | iex
```

It installs the driver into `%LOCALAPPDATA%\QuestLHSync\questlhsync` and registers it with SteamVR.
The folder's name is from QuestLHSync, which LighthouseSync began as. If you have QuestLHSync or LHSync, it's
taken out of SteamVR, and its files stay. SteamVR can stay
open, and the new version loads the next time it starts. Only if SteamVR's
`activateMultipleDrivers` setting still has to be turned on does the installer ask to close it.

### Steam Frame

**With the installer app:**

1. In desktop mode on the headset, download
   [LighthouseSync-frame-installer.flatpak](https://github.com/ronaldburns/LighthouseSync/releases/latest/download/LighthouseSync-frame-installer.flatpak).
2. Open the file. Discover shows it, and installs it like any other app. The first time that downloads about 435 MB,
   because the app needs a shared package from Flathub.
3. Start **LighthouseSync Installer** and press **Install**. SteamVR on the headset restarts once.

You can remove the app after that. LighthouseSync stays, and keeps itself up to date.

![The installer app, before installing](lighthousesync/frame-installer.png)

**Or with one line,** in a terminal in desktop mode or over ssh. It does the same, without the big download:

```sh
curl -fsSL https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install-frame.sh | bash
```

SteamVR on the headset restarts once to load its driver. To install without automatic updates, end the
command with `bash -s -- --no-auto-update` instead of `bash`.

### Quest or Pico 4

Download `LighthouseSync-quest-module-<version>.zip` or `LighthouseSync-pico-module-<version>.zip` from the
[latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest), install it in the
Magisk app (**Modules > Install from storage**) and reboot. An older module, or QuestLHSync's, is removed at that
reboot. [Headsets](headsets.md) has more on each one, and on the
Pico 4 Ultra and the Galaxy XR.

### Then

Turn off SpaceCalibrator, OpenVR-SpaceSync or anything else that moves lighthouse devices. Two tools
correcting the same devices fight each other.

## The first start

1. Switch on your base stations and at least one tracker or controller, and start SteamVR.
2. Put the headset on and look around the room, so its cameras catch at least two base stations. On a
   Steam Frame only the upper two cameras matter, so look towards the base stations, not at the floor.
3. Wear a tracker or hold a controller while you do. When two base stations could be either way round,
   the devices on you decide.
4. If you have three or more base stations, look at the others too. Three are enough to level the room
   with the headset. With two, the sensors in your trackers and controllers level it over time.

The Overview page says **Locked** when it's done, usually within half a minute. From then on it starts from
the saved alignment. Each headset has its own.

## The dashboard's pages

LighthouseSync is a page in SteamVR's dashboard and a window on the desktop, and both show the same. The
screenshots show sample data.

### Overview

Whether everything is lined up, how well, and what happened last. Two buttons:

- **Pause corrections** holds your trackers and controllers where they are until you resume.
- **Recalibrate** forgets this headset's alignment and finds the base stations again. You rarely need it.
  Use it when the alignment sits wrong and doesn't fix itself.

![The Overview page](lighthousesync/overview.png)

### Base stations

Wake 2.0 base stations, or put them in standby or to sleep, over the PC's Bluetooth. They can also wake
when SteamVR starts, and go to standby or sleep when it quits. Standby wakes faster, sleep saves the most
power. 1.0 base stations can't be controlled from here.

![The Base stations page](lighthousesync/base-stations.png)

### Devices

What was detected, and what's in use:

- **The lighthouse driver** that's running, SteamVR's or OpenHouse, and where the base stations' places
  come from.
- **Base stations:** 1.0 or 2.0, channel, when the cameras last saw each one, how far away it is, and
  whether the alignment uses it, or why not.
- **Trackers and controllers:** battery, dongle, and a bar of the last five minutes that shows every time
  tracking was lost.
- **Dongles:** each one plugged in, whether it's working, and what's connected to it.
- **Firmware and hardware:** each device's model, firmware and hardware revision, and whether its driver
  has something newer.

With [OpenHouse](openhouse.md) there's also signal, lost radio reports, how many base stations each device
sees, and which dongle is a repeater for which.

The page sends your dongles and devices nothing. It reads Windows' list of devices and what the driver
already knows.

![The Devices page](lighthousesync/devices.png)

![Model, firmware, radio firmware and hardware revision of each device](lighthousesync/firmware.png)

### Tracking view

Your play space in 3D, live: where the headset, base stations, trackers and controllers are, and which way they
point. Drag to turn it, scroll to zoom to what's under the pointer, and double-click to go back to the start. In
SteamVR, use the laser pointer and the thumbstick.

A line goes from each device down to the floor. The ring there is green while the device tracks. When it doesn't,
the ring is gray and the device is see-through.

The devices look as they do in SteamVR, because their 3D models come from your SteamVR. One that has no model there
gets a plain shape. In a view of the whole room they're drawn larger than they are, and close up in their real size.

**Above and front** shows the room in two flat pictures instead, both at the same scale.

![The Tracking view](lighthousesync/tracking-view.png)

### Cameras, Diagnostics and Log

These show up after you turn on **Developer pages** in Settings.

- **Cameras** shows every light spot the headset's cameras report, live, and what it's taken for: a base
  station, another light, a dim one, or a lamp or window. Brackets show where each base station should be,
  so you can see what's blocking one or which lamp is in the way. A second view shows it all around you.
- **Diagnostics** shows the link to the headset, how many spots were used and why others weren't, and can
  record a session for a bug report.
- **Log** shows what the driver wrote down, and copies it.

| Each camera | Around you |
| --- | --- |
| ![Each camera's light spots](lighthousesync/cameras.png) | ![Light spots around the headset](lighthousesync/cameras-around.png) |

## Settings

| Setting | What it does |
| --- | --- |
| **Headset address** | The headset's IP address, for networks where it isn't found by itself |
| **Headset** | Which one to use when several answer |
| **Align lighthouse devices** | Off, trackers and controllers stay where SteamVR's own lighthouse tracking puts them. On by default |
| **Gravity levelling** | Levels the room with the trackers' and controllers' own sensors while they rest. On by default |
| **Hide devices until aligned** | Trackers and controllers only show up once LighthouseSync knows where they are |
| **Wake base stations with SteamVR** | Turns 2.0 base stations on when SteamVR starts |
| **When SteamVR quits** | Leaves base stations on, or puts them in standby or to sleep |
| **Record every session** | Saves what the driver receives to a file, for bug reports |
| **Developer pages** | Shows Cameras, Diagnostics and Log |
| **Interface size** | How large text and controls are |
| **Open this window with SteamVR** | Shows the desktop window each time SteamVR starts |

With a wired headset, like an Index or a Vive, LighthouseSync switches itself off.

Logs, recordings and saved alignments are in `%LOCALAPPDATA%\LHSync`. The Settings page has a button
that opens it. The dashboard's own settings are in `%LOCALAPPDATA%\QuestLHSync`, where everything was before 2.0.1.

## The Steam Frame's page

On a Steam Frame, LighthouseSync also has a page in the headset's own SteamVR dashboard. It starts with
SteamVR on the headset, and picking **LighthouseSync** under **Launch program** (+) opens it.

It runs entirely on the headset and shows what the headset knows:

- whether it's synced with a PC, and which one
- whether the headset part (`lhsyncd`) is running, with a **Restart** button and its recent log
- the headset's updates, with **Check now** and **Install it now**
- **Automatic updates,** on or off

The PC's tracking, base stations and settings stay on the PC. To see them from the headset, open the PC's
window with SteamVR's desktop view.

## Updates

- **PC:** the dashboard looks for a new release when SteamVR starts and every 6 hours. The Updates page
  shows what's new and installs it. Nothing installs until you choose to.
- **Steam Frame:** the headset looks for a new release every 6 hours, downloads and checks it, and installs
  it the next time the headset starts, before SteamVR does. To install it right away, use the headset's
  LighthouseSync page or the PC's Updates page, or run the install command again. That restarts SteamVR on
  the headset.
- **Quest or Pico 4:** open Magisk, go to **Modules** and tap **Update** on LighthouseSync.

### Following somebody's fork

Each copy of LighthouseSync gets its updates from the repository that built it. To follow another one:

- **PC:** type its name into **Update source** on the Updates page, as `owner/name`. The dashboard then
  offers that repository's latest release, even if its version number is lower than yours. A button there
  takes you back.
- **Steam Frame:** run the install command or the installer app from the other repository. The Updates page has it ready to copy
  when the PC and the headset follow different ones. The PC can't change it, so nobody else on your network
  can either.
- **Quest or Pico 4:** install the Magisk module from the other repository's release.

A release is a program that runs on your PC and headset. LighthouseSync checks that a download arrived whole,
but it can't tell whether it's safe, so follow only people you trust.

## Uninstall

- **PC.** This keeps your saved base stations and settings in `%LOCALAPPDATA%\LHSync` and `%LOCALAPPDATA%\QuestLHSync`:

  ```powershell
  & ([scriptblock]::Create((irm https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install.ps1))) -Uninstall
  ```

- **Steam Frame:** press **Remove** in the installer app, or run this:

  ```sh
  curl -fsSL https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install-frame.sh | bash -s -- --uninstall
  ```

- **Quest or Pico 4:** remove the module in the Magisk app and reboot.
