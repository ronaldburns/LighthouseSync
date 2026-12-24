# LighthouseSync

[![Latest release](https://img.shields.io/github/v/release/ronaldburns/LighthouseSync?label=release)](https://github.com/ronaldburns/LighthouseSync/releases/latest)
[![Release workflow](https://github.com/ronaldburns/LighthouseSync/actions/workflows/release.yml/badge.svg)](https://github.com/ronaldburns/LighthouseSync/actions/workflows/release.yml)
[![MIT license](https://img.shields.io/badge/license-MIT-blue)](../LICENSE)

Use Vive trackers, Index controllers and other lighthouse devices with a Steam Frame
or a rooted Quest, lined up with the headset's own tracking. Nothing is mounted on the
headset and there's nothing to calibrate by hand: the headset's tracking cameras see
your SteamVR base stations, and that keeps the two lined up while you play.

LighthouseSync is built on [LHSync](https://github.com/LHSync/LHSync) by CreoleVR and
NotZoeyDev, the successor of QuestLHSync, which came up with the method. It follows LHSync's
updates, and adds a full dashboard, steadier trackers, base station power, more headsets,
one-line installs and automatic updates.

![The Overview page: the headset, the alignment, the base stations and recent activity](../docs/lighthousesync/overview.png)

**[Install](#install)** ·
**[Why this one](#why-use-this-instead-of-lhsync)** ·
**[A look around](#a-look-around)** ·
**[Questions](#questions)** ·
**[Guide](../docs/guide.md)** ·
**[Troubleshooting](../docs/troubleshooting.md)** ·
**[What's new in 2.0.1](../docs/releases/2.0.1.md)**

## What it does

- **Lines everything up by itself.** Look around the room once. After that it starts
  from the saved alignment and keeps correcting it while you play.
- **Works with your streaming app:** Steam Link, Air Link, Virtual Desktop, ALVR and others.
- **Works with 1.0 and 2.0 base stations,** and with SteamVR's own lighthouse driver or
  [OpenHouse](#openhouse).
- **Shows what's going on:** every tracker's battery, dongle, firmware and dropouts, every
  base station, and every light the cameras see.
- **Looks after your base stations:** wakes 2.0 ones with SteamVR and puts them to sleep
  after.
- **Keeps up with new versions:** the Steam Frame updates itself, and the PC offers them.
- **Keeps your room private.** Camera images never leave the headset, only the positions,
  size and brightness of light spots.

## Why use this instead of LHSync?

The part that lines your trackers up with your headset is LHSync's, with some changes of ours.
LighthouseSync is for you if:

- **You want to know why tracking went wrong.** See which tracker dropped out and when, its
  battery, which dongle it's on, and which lamp or window is confusing the cameras.
- **Your trackers hop now and then.** SteamVR corrects its base stations' places while you
  play, and every tracker jumps with them. LighthouseSync takes that out in about 2 ms.
- **Your room has lamps or shiny floors.** On a Steam Frame with 2.0 base stations, lights
  that are always on are left out.
- **You have a Pico 4, Pico 4 Ultra, Galaxy XR or Quest 1.** LHSync's list doesn't have them.
- **You want your base stations to sleep when you stop playing.**
- **You'd rather not keep up with new versions.** The Steam Frame updates itself, and the PC
  offers new versions with what changed.
- **You want it in VR.** The dashboard is a page in SteamVR as well as a window on the desktop.

LHSync is the original, and the better pick if you want the smaller program, its authors' own
support, or **Linux**: it runs there with SteamVR, Monado and WiVRn, and LighthouseSync only runs
on Windows. LHSync can also use the PC's Index controllers in a Steam Frame's own dashboard, which
LighthouseSync can't set up yet. LHSync's authors don't support LighthouseSync, so please report
its problems [here](https://github.com/ronaldburns/LighthouseSync/issues/new/choose), not there.

Use one or the other, not both. LighthouseSync's installer takes QuestLHSync or LHSync out of
SteamVR, and leaves its files. To go back, [uninstall](../docs/guide.md#uninstall) LighthouseSync
and install LHSync again.

### Side by side

Compared with LHSync 2.0.0:

| | LHSync | LighthouseSync |
| --- | --- | --- |
| **When SteamVR moves a base station** | Trackers can be off for up to a second | Corrected in about 2 ms |
| **When a Steam Frame's own tracking jumps** | The alignment follows jumps of 5 cm or more | It follows the small ones too |
| **Lamps** | Told apart by size | By size, and on a Steam Frame with 2.0 base stations also by how often they're lit |
| **Dashboard** | A window with four tabs | Six pages, and three more for developers, in a window and in SteamVR |
| **Trackers and controllers** | Not shown | Tracking over the last five minutes, battery, dongle, firmware and hardware |
| **Dongles** | Not shown | Every one plugged in, whether it's working, and which devices use it |
| **What the cameras see** | Only which base stations | Each light spot, what it's taken for, and where base stations should be |
| **Base station power** | No | Wake, standby and sleep for 2.0 base stations, by hand or with SteamVR |
| **Headsets** | Steam Frame, Quest Pro, 3, 3S and 2 | Those, and Quest 1, Pico 4, Pico 4 Ultra and Galaxy XR ([details](../docs/headsets.md)) |
| **[OpenHouse](#openhouse)** | Works with it | Works with it, and shows its dongles, signal and firmware |
| **PC** | Windows and Linux | Windows |
| **On the Steam Frame** | No page | [A page of its own](../docs/guide.md#the-steam-frames-page) in the headset's SteamVR dashboard |
| **Installing** | An installer for the PC, which also installs the headset's part | One line for the PC, and an app or one line for the Steam Frame |
| **Updating** | The PC's app offers new versions, and updates a Steam Frame when you ask | The PC's dashboard, the Steam Frame by itself, and Magisk on a Quest or Pico |

### Measured, not guessed

Changes to the tracking are tested on recordings from a real Steam Frame, with a tracker
fixed to the headset to show where it really was. [112 tests](../lhs/tests/README.md) of ours, mostly in
simulated rooms, and LHSync's own run before every release, and you can run them too.

| | |
| --- | --- |
| How far the alignment is off, with SteamVR's driver | 1.9 cm in the middle case, 4.9 cm or less 95% of the time |
| The same with OpenHouse | 2.6 cm, 7.8 cm or less |
| First alignment, looking around | About 24 seconds |
| Trackers off after SteamVR moves its base stations | About 2 ms, from 0.3 to 0.8 s before |
| Simulated rooms full of lamps with a wrong alignment at some point | None of 16, from 12 |

LHSync by itself is just as accurate on those recordings. What LighthouseSync does better is cope
when something changes. [How it works](../docs/how-it-works.md) explains the numbers and what
they don't cover.

## A look around

The screenshots show sample data. The [guide](../docs/guide.md) goes through every page.

### Devices

Every tracker, controller, dongle and base station: battery, signal, the last five minutes
of tracking, and whether the alignment uses it, or why not. Below that are models, firmware
and hardware revisions.

![The Devices page with OpenHouse: the driver, base stations, trackers and dongles](../docs/lighthousesync/devices.png)

### Cameras

Every light spot the headset's cameras report, live, and what it's taken for: a base station,
another light, a dim one, or a lamp or window. Brackets show where each base station should be,
so it's easy to see what's blocking one or which lamp is in the way.

| Each camera | Around you |
| --- | --- |
| ![Each camera's light spots](../docs/lighthousesync/cameras.png) | ![Light spots around the headset](../docs/lighthousesync/cameras-around.png) |

### Base stations

Wake 2.0 base stations, or put them in standby or to sleep, over the PC's Bluetooth. They can
also wake when SteamVR starts and sleep when it quits.

![The Base stations page with power controls](../docs/lighthousesync/base-stations.png)

### Tracking view

Where everything is in your play space, live, from above or from the front.

![The Tracking view from above](../docs/lighthousesync/tracking-view.png)

## Install

You need:

- a **Steam Frame** (no root needed), or a rooted **Quest** or **Pico 4**. The Pico 4 Ultra and the
  Galaxy XR work with a headset part from somebody else. [What works and how it's tested](../docs/headsets.md)
- **SteamVR base stations**, and at least one tracker or controller for them switched on
- **Windows with SteamVR**, on the same network as the headset

**1. PC:** run this in PowerShell.

```powershell
irm https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install.ps1 | iex
```

**2. Steam Frame:** in desktop mode, download the
[installer app](https://github.com/ronaldburns/LighthouseSync/releases/latest/download/LighthouseSync-frame-installer.flatpak),
open it with Discover, start it and press **Install**. Or run this in a terminal or over ssh, which
[downloads less](../docs/guide.md#steam-frame). SteamVR on the headset restarts once.

```sh
curl -fsSL https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install-frame.sh | bash
```

**Or a Quest or Pico 4:** download `LighthouseSync-quest-module-<version>.zip` or
`LighthouseSync-pico-module-<version>.zip` from the
[latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest), install it in
the Magisk app (**Modules > Install from storage**) and reboot.

**3. Turn off** SpaceCalibrator, OpenVR-SpaceSync or anything else that moves lighthouse devices.
Two tools correcting the same devices fight each other.

**4. Start SteamVR and look around the room,** so the cameras catch your base stations. Wear a
tracker or hold a controller meanwhile. It locks within about half a minute.

The [guide](../docs/guide.md) has the details, settings, updates and uninstalling.

## OpenHouse

[OpenHouse](https://github.com/YusufOzmen01/openhouse) is an open replacement for SteamVR's own
lighthouse driver. With its Doorman firmware, one dongle runs up to ten trackers and controllers,
and it can use 1.0 and 2.0 base stations in one room. LighthouseSync works with either driver, so
there's nothing to set. It's tested on real hardware with 2.0 base stations. Mixed rooms are only
tested with simulated data so far. More in the [OpenHouse guide](../docs/openhouse.md).

## Questions

**Does it move my view?** No. It only moves lighthouse devices to where the headset sees them. Your
view and the headset's tracking stay as they are.

**Do I still need SpaceCalibrator or a tracker on my head?** No, and turn SpaceCalibrator off.

**Do base stations on the floor work?** Yes, as long as the headset's cameras get to see them. On a
Steam Frame that's the upper two cameras.

**Does it send anything to the internet?** It asks GitHub for new versions, and you can turn that off.
Everything else stays on your own network. See [security and privacy](SECURITY.md).

**Can I plug color cameras into my Steam Frame?** Yes. Some SteamOS versions then send the same
picture for both upper tracking cameras. The headset part corrects that since 2.0.1, and the
Overview page says so if it still happens. See [troubleshooting](../docs/troubleshooting.md#color-cameras-on-a-steam-frame).

**Does it work with my headset?** See [Headsets](../docs/headsets.md). It covers the Steam Frame, every
Quest, the Pico 4 and the Galaxy XR. So far, only the Steam Frame has been tried with LighthouseSync
itself.

**Can I follow somebody's fork?** Yes, from the Updates page. See
[following somebody's fork](../docs/guide.md#following-somebodys-fork).

## More

| | |
| --- | --- |
| [Guide](../docs/guide.md) | Installing, every page, settings, updates, uninstalling |
| [Headsets](../docs/headsets.md) | Which ones work, how to install each, and how well it's tested |
| [Troubleshooting](../docs/troubleshooting.md) | What each status means, and what to do about it |
| [Report a problem or an idea](https://github.com/ronaldburns/LighthouseSync/issues/new/choose) | When troubleshooting didn't help, or something is missing |
| [OpenHouse](../docs/openhouse.md) | Several trackers on one dongle, and mixed base stations |
| [How it works](../docs/how-it-works.md) | The method, the measurements and the limits |
| [Release notes](../docs/releases/2.0.1.md) and [changelog](../CHANGELOG.md) | What changed in each version |
| [Security and privacy](SECURITY.md) | What it sends, who can connect, and checking downloads |
| [Contributing](CONTRIBUTING.md) and [development](../docs/development.md) | Building it, how releases are made, and making your own fork |

## License

MIT, like LHSync: see [LICENSE](../LICENSE). What it uses from others is listed in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) and
[lhs/THIRD_PARTY_NOTICES.md](../lhs/THIRD_PARTY_NOTICES.md), and every release package has the full
license texts in its `licenses` folder.

Thanks to [CreoleVR](https://github.com/CreoleVR) and [NotZoeyDev](https://github.com/NotZoeyDev)
for LHSync and QuestLHSync,
[YusufOzmen01](https://github.com/YusufOzmen01) for OpenHouse and its support here,
[UbootVRC](https://github.com/UbootVRC), [SkyeCA](https://github.com/SkyeCA),
[Ryan6-VRC](https://github.com/Ryan6-VRC), [booinspace](https://github.com/booinspace),
[orzkwsk](https://github.com/orzkwsk) and [stearnsbq](https://github.com/stearnsbq) for
[more headsets](../docs/headsets.md), and
[libsurvive](https://github.com/cntools/libsurvive)'s authors for working out how the hardware
talks.

LighthouseSync is not affiliated with LHSync's authors, Meta, Pico, Samsung or Valve. Meta Quest is a trademark
of Meta Platforms, Inc.; Steam Frame and SteamVR are trademarks of Valve Corporation. Rooting a headset and
running code inside its system services is at your own risk.
