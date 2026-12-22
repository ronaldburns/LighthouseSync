# LighthouseSync

Lighthouse trackers, controllers and base stations lined up with a rooted
Quest's or a Steam Frame's own tracking, with nothing mounted on the headset.
The headset's tracking cameras see your SteamVR base stations, and that keeps
the lighthouse space aligned with the headset's while you play.

LighthouseSync is a fork of [QuestLHSync](https://github.com/CreoleVR/QuestLHSync)
by CreoleVR. The alignment comes from QuestLHSync, and the fork follows its
updates. It adds a full dashboard, base stations on the floor, OpenHouse, base
station power, one-line installs and automatic updates.

![The Overview page: the headset, the alignment, the base stations and recent activity](../docs/lighthousesync/overview.png)

**[Install](#install)** ·
**[Why this one](#why-use-this-instead-of-questlhsync)** ·
**[A look around](#a-look-around)** ·
**[OpenHouse](#openhouse)** ·
**[Updates](#updates)** ·
**[Changelog](../CHANGELOG.md)** ·
**[Latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest)**

## Why use this instead of QuestLHSync?

Both use the same method to line your trackers up with your headset.
LighthouseSync is for you if:

- **You want to know why tracking went wrong.** See which tracker dropped out and
  when, its battery, which dongle it's on, and which lamp or window is confusing
  the cameras.
- **Some of your base stations are on the floor or a shelf.** On a Steam Frame, all
  four tracking cameras look for them instead of only the upper two.
- **Your room has lamps, windows or shiny floors.** Lights that don't blink like a
  2.0 base station are left out.
- **Your base stations get bumped or moved.** A moved one is picked up at its new
  place, without the alignment starting over again and again.
- **You use OpenHouse, or want to.** It works with that or with SteamVR's own driver,
  and notices by itself which one is running.
- **You want your base stations to sleep when you stop playing.** 2.0 ones can wake
  and sleep with SteamVR.
- **You'd rather not keep up with new versions.** The Steam Frame updates itself, and
  the PC offers new versions with what changed.
- **You don't want to edit settings files.** Everything is in the dashboard, on the
  desktop and in VR.

QuestLHSync is the original, and the better pick if you want the smaller program and
its author's own support. CreoleVR doesn't support LighthouseSync, so please don't
report its problems there.

Trying it is easy to undo. It installs in place of QuestLHSync and keeps your saved
base stations and settings. To go back, [uninstall](#uninstall) it and install
QuestLHSync again.

### Side by side

Compared with QuestLHSync 1.28:

| | QuestLHSync | LighthouseSync |
| --- | --- | --- |
| **Dashboard** | One status page | Six pages, and three more for developers, on the desktop and in SteamVR |
| **Trackers and controllers** | Not shown | Tracking over the last five minutes, battery, dongle, firmware and hardware |
| **Dongles** | Not shown | Every one plugged in, whether it's working, and which devices use it |
| **What the cameras see** | Not shown | Each light spot, what it's taken for, and where base stations should be |
| **Low base stations on a Steam Frame** | Only its two upper cameras are used | All four are, so base stations on the floor or a shelf count too |
| **Lamps and glints** | Told apart by size and brightness | Told apart by rhythm as well: a 2.0 base station blinks, a lamp doesn't |
| **Base station power** | No | Wake, standby and sleep for 2.0 base stations, by hand or with SteamVR |
| **[OpenHouse](#openhouse)** | Dedicated support is in an [open pull request](https://github.com/CreoleVR/QuestLHSync/pull/83) | Works with it or with SteamVR's own driver |
| **Settings** | Edited in SteamVR's settings file | Changed in the dashboard |
| **On the Steam Frame** | No page | [A page of its own](#the-steam-frames-page) in the headset's SteamVR dashboard |
| **Installing** | An installer for each device, or by hand | One line for the PC, one for the Steam Frame |
| **Updating** | The PC's installer offers new versions, and each headset is updated by hand | The PC's dashboard, the Steam Frame by itself, and Magisk on a Quest |

It also has tracking fixes of its own:

- A base station that was moved is placed where SteamVR now measures it. It used
  to be put back at its old place again and again, which reset the alignment.
- A bad first measurement between two base stations no longer sticks. It could
  leave trackers a foot or two off after a fresh install.

What changed in each version is in the [changelog](../CHANGELOG.md).

## A look around

The screenshots show sample data.

### Devices

What was detected, and what's in use:

- **The lighthouse driver** that's running, SteamVR's or OpenHouse, and where
  the base stations' places come from.
- **Base stations:** 1.0 or 2.0, channel, when the cameras last saw each one,
  and whether the alignment uses it, or why not.
- **Trackers and controllers:** battery, dongle, and a bar of the last five
  minutes that shows every time tracking was lost.
- **Dongles:** each one plugged in, whether it's working, and what's connected.

With OpenHouse there's more: each device's signal and lost radio reports, how
many base stations it sees, and which dongle is a repeater for which.

![The Devices page with OpenHouse: the driver, base stations, trackers and dongles](../docs/lighthousesync/devices.png)

Below that is each device's model, firmware and hardware revision, and whether
its driver has newer firmware for it. The page sends your dongles and devices
nothing: it reads Windows' list of devices and what the driver already knows.

![Model, firmware, radio firmware and hardware revision of each device](../docs/lighthousesync/firmware.png)

### Cameras

Every light spot the headset's cameras report, live, and what the driver takes
it for: a base station, another light, a dim one, a small lamp or glint, or a lamp or window. Brackets
show where each base station should be, so it's easy to see what's blocking one
or which lamp is in the way.

| Each camera | Around you |
| --- | --- |
| ![Each camera's light spots](../docs/lighthousesync/cameras.png) | ![Light spots around the headset](../docs/lighthousesync/cameras-around.png) |

The Steam Frame's two lower cameras see low base stations, and also most of the
glints on the floor and the lights in your controllers. A 2.0 base station's
lasers reach a camera only at certain moments of each turn of its rotor, while a
lamp or its glint is there in every picture. So a light that stays lit when it
shouldn't is left out, and so is a tight cluster of lights. A laser's own
reflection in glass or a glossy floor blinks like the base station does; it's
told apart by where it is, once the alignment is found. The lower cameras count
only when a 2.0 base station's channel is known: 1.0 base stations flash too
evenly to tell from lamps this way.

With color cameras plugged into a Steam Frame, some SteamOS versions send the same
picture for both upper cameras (seen on 20261106, 20261201 and 20261214, not on 20261022).
LighthouseSync notices, leaves the copy out and says so on the Overview page.
To get the other camera back, unplug the color cameras and restart the headset.

Camera images never leave the headset. Only the spots' positions, size and
brightness do. This page and two more, Diagnostics and Log, show up after
turning on **Developer pages** in Settings.

### Base stations

Wake 2.0 base stations up, or put them in standby or to sleep, over the PC's
Bluetooth. They can also wake when SteamVR starts, and sleep when it quits.

![The Base stations page with power controls](../docs/lighthousesync/base-stations.png)

### Tracking view

Where everything is in your play space, live, from above or from the front.

![The Tracking view from above](../docs/lighthousesync/tracking-view.png)

## Install

You need what QuestLHSync needs (see its
[requirements](../README.md#requirements)): a Quest Pro, Quest 3 or Quest 3S
rooted with Magisk, or a Steam Frame; SteamVR base stations; Windows with
SteamVR; the PC and the headset on the same network; and at least one lighthouse
device switched on.

**PC:** run this in PowerShell.

```powershell
irm https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install.ps1 | iex
```

It installs the driver into `%LOCALAPPDATA%\QuestLHSync\questlhsync`, registers
it with SteamVR and turns on SteamVR's `activateMultipleDrivers` setting if it
isn't on yet (it asks to close SteamVR for that). Otherwise SteamVR can stay
open, and the new version loads the next time it starts.

**Steam Frame:** run this in a terminal in desktop mode, or over ssh.

```sh
curl -fsSL https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install-frame.sh | bash
```

SteamVR on the headset restarts once to load its driver. To install without
automatic updates, end the command with `bash -s -- --no-auto-update` instead.
It also installs the headset's [LighthouseSync page](#the-steam-frames-page).

**Quest:** download `LighthouseSync-quest-module-<version>.zip` from the
[latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest),
install it in the Magisk app (**Modules > Install from storage**) and reboot.

Then turn off SpaceCalibrator, OpenVR-SpaceSync or anything else that moves
lighthouse devices. Two tools correcting the same devices fight each other.

[Use](../README.md#use), [settings](../README.md#settings) and
[troubleshooting](../README.md#troubleshooting) are as in QuestLHSync.

## OpenHouse

[OpenHouse](https://github.com/YusufOzmen01/openhouse) replaces SteamVR's own
lighthouse driver. With its Doorman firmware, one dongle runs up to ten trackers
and controllers. LighthouseSync works with either driver and notices by itself
which one is running, so there's nothing to set.

- **The room:** the base stations' places come from the room OpenHouse builds.
  While it still works out where they are or which way is level, the alignment
  waits, and it leaves out a base station OpenHouse isn't sure of. In a new room
  that can take two minutes with a tracker or controller moving. If a base
  station is bumped or the room is reset, the alignment catches up by itself.
- **Several dongles:** OpenHouse can run more than one, and turns a spare one
  into a repeater by itself. The Devices page shows each dongle's status and
  which one each device is on.
- **1.0 and 2.0 base stations together:** OpenHouse has an experimental setting
  for this, **Mixed basestations**, which SteamVR's own driver can't do. The
  devices have to work with 2.0 base stations, and more than two 1.0 base
  stations need OpenHouse's firmware on them. LighthouseSync aligns a room with
  both kinds, and the Devices page says so when both are on but the setting
  isn't.

Mixed rooms and OpenHouse's radio details are tested with simulated rooms and
data so far, not yet with real hardware.

OpenHouse support is based on
[CreoleVR/QuestLHSync#83](https://github.com/CreoleVR/QuestLHSync/pull/83) by
YusufOzmen01.

## The Steam Frame's page

On a Steam Frame, LighthouseSync has its own page in the headset's SteamVR
dashboard, with its icon next to SteamVR's own pages. It starts with SteamVR on
the headset, and picking **LighthouseSync** under **Launch program** (+) in the
dashboard opens it.

The page runs entirely on the headset and shows what the headset knows:

- whether it's synced with a PC, and which one
- whether lhsyncd (the part that sends what the headset's cameras see of the
  base stations to the PC) is running, with a **Restart** button, and its
  recent log
- the headset's updates, with **Check now** and **Install it now**
- **Automatic updates**, on or off

The PC's tracking, base stations and settings stay on the PC. To see the PC's
LighthouseSync from the headset, open its window with SteamVR's own desktop
view.

The PC's dashboard also connects to the page, on TCP port 47282 of the headset
it's synced with, so its Updates page can show and update the headset's
release. The page only accepts a PC that has a connection to the headset's
lhsyncd.

## Updates

- **PC:** the dashboard looks for a new release when SteamVR starts and every
  6 hours, and the Updates page shows what's new and installs it. Nothing
  installs until you choose to.
- **Steam Frame:** a systemd user timer looks for a new release every 6 hours,
  downloads it and checks it, and the new version installs the next time the
  headset starts, before its SteamVR does. The headset's
  [LighthouseSync page](#the-steam-frames-page) shows it and can install it
  right away, which restarts SteamVR on the headset, and so does running the
  install command again. Its **Automatic updates** setting turns the timer off
  and on. `systemctl --user list-timers lighthousesync-update.timer` shows the
  next check.
- **Quest:** open Magisk, go to **Modules** and tap **Update** on LighthouseSync.

### Following somebody's fork

Each copy of LighthouseSync gets its updates from the repository that built it.
To follow another one:

- **PC:** type its name into **Update source** on the Updates page, as
  `owner/name`. The dashboard then offers that repository's latest release, even
  if its version number is lower than yours. A button there takes you back.
- **Steam Frame:** run the install command from the other repository. The Updates
  page has it ready to copy when the PC and the headset follow different ones.
  The PC can't change it, so nobody else on your network can either.
- **Quest:** install the Magisk module from the other repository's release.

A release is a program that runs on your PC and headset. LighthouseSync checks
that a download arrived whole, but it can't tell whether it's safe, so follow
only people you trust.

## Uninstall

- **PC** (keeps your saved base stations and settings in
  `%LOCALAPPDATA%\QuestLHSync`):

  ```powershell
  & ([scriptblock]::Create((irm https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install.ps1))) -Uninstall
  ```

- **Steam Frame:**

  ```sh
  curl -fsSL https://github.com/ronaldburns/LighthouseSync/releases/latest/download/install-frame.sh | bash -s -- --uninstall
  ```

- **Quest:** remove the module in the Magisk app and reboot.

## Checking the downloads

Every release has a `SHA256SUMS` file, and the installers and the dashboard
check what they download against the SHA-256 GitHub publishes for each file, or
against `SHA256SUMS`. Every file also has a build provenance attestation, which
proves this repository's Release workflow built it from the commit it names:

```sh
gh attestation verify LighthouseSync-steamvr-1.26.1.zip --repo ronaldburns/LighthouseSync
```

## How the fork works

- **Releases:** every push to `master` that changes more than documentation runs
  the Release workflow, which builds everything on GitHub's runners and
  publishes `v<QuestLHSync version>.<n>`: v1.26.1, v1.26.2 and so on, then
  v1.27.1 after QuestLHSync 1.27 is merged.
- **Pull requests** run the Build workflow. Its artifacts have a development
  build (which doesn't update itself) and PNGs of every dashboard page.
- **Release notes** start with the version's part of [CHANGELOG.md](../CHANGELOG.md),
  so add one before merging. Each paragraph there is one line, because GitHub keeps
  line breaks in release notes.
- **Upstream Sync** checks QuestLHSync every day and opens a pull request with
  its new commits, built. Merge it with **Create a merge commit**, so the next
  sync doesn't conflict with rewritten commits. The pull request follows
  QuestLHSync's branch, so read what's in it when you merge.
- **What can reach a release:** only commits on `master`. A pull request's build
  gets a read-only token and no secrets. The builds restore no caches, and what
  they download (Zig and Frida) is checked against a hash in this repository.
  Every action is pinned to a commit.
- QuestLHSync's internal names stay: the `questlhsync` folders, the DLL and exe
  names, the data folder, the Frame's `questlhsync.service` and the Magisk
  module's id. That keeps merges from QuestLHSync clean and lets installs
  upgrade in place.

### Making your own fork

A fork builds and publishes its own releases, and copies installed from them
update from your fork:

1. Fork the repository, then open its **Actions** tab and turn workflows on.
   GitHub keeps them off in new forks.
2. Push a change to `master`, or run the **Release** workflow by hand. The
   version continues from the tags your fork has.
3. In your README, change `ronaldburns/LighthouseSync` in the install commands to
   your fork's name.

Your releases never touch this repository, and this one's never reach your
users. To be sent new commits as pull requests, enable the **Upstream Sync**
workflow and allow GitHub Actions to create pull requests (**Settings > Actions >
General**). It follows QuestLHSync. To follow LighthouseSync instead, add a
repository variable named `UPSTREAM_REPO` with the value
`ronaldburns/LighthouseSync`.

Please keep `LICENSE` and the third-party notices in what you publish.
`lhs/package.py` puts them and every license's full text into each package.

### Code signing

The Build workflow signs the driver and the dashboard with
[Azure Artifact Signing](https://learn.microsoft.com/azure/artifact-signing/)
when the repository has these secrets:

| Secret | What it is |
| --- | --- |
| `AZURE_TENANT_ID`, `AZURE_CLIENT_ID`, `AZURE_CLIENT_SECRET` | An app registration with the Certificate Profile Signer role on the signing account |
| `AZURE_SIGNING_ENDPOINT` | The signing account's region endpoint, like `https://eus.codesigning.azure.net/` |
| `AZURE_SIGNING_ACCOUNT` | The signing account's name |
| `AZURE_CERTIFICATE_PROFILE` | The certificate profile's name |

Without them, releases aren't signed and work the same.

## Building

As in QuestLHSync (see [Building](../README.md#building)), plus:

```
python lhs\stamp.py v1.26.3 [owner/name]    stamp a version into the builds; --clear for a local build again
QuestLHSync.exe --preview <dir> [kind] [width height scale]   PNGs of the dashboard pages, sample data; the kinds
                                            are locked, acquiring, searching, stale, headset, othersource, openhouse,
                                            openhouse-settling
QuestLHSync.exe --selftest <file>           checks the dashboard without showing a window or changing SteamVR
python lhs\build_panel.py                   the Steam Frame's page, into build\panel\ (Zig, as frame\build.py)
lighthousesync-panel --probe                on the headset: whether its SteamVR has the page, changing nothing
lighthousesync-panel --page <file>          on the headset: the page as RGBA pixels, and how long it takes to draw
python lhs\package.py v1.26.3 owner/name    the release files, into out\lhs-release\
python lhs\make_icon.py                     lhs\icon.ico from the dashboard's own drawing
```

`lhs/package.py` needs the headset builds made with the same version and
repository, from the `LHS_VERSION` and `LHS_REPO` environment variables, as the
Build workflow does. A build that isn't stamped calls itself a development
build and doesn't update itself.

The dashboard and the headset's page use [Dear ImGui](https://github.com/ocornut/imgui)
and fonts made from [IBM Plex](https://github.com/IBM/plex), and the page is built against the
[Vulkan headers](https://github.com/KhronosGroup/Vulkan-Headers), all in
`third_party/`. Their notices are in
[lhs/THIRD_PARTY_NOTICES.md](../lhs/THIRD_PARTY_NOTICES.md).

## License

MIT, like QuestLHSync: see [LICENSE](../LICENSE). What it uses from others is listed
in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) and
[lhs/THIRD_PARTY_NOTICES.md](../lhs/THIRD_PARTY_NOTICES.md), and every release package
has the full license texts in its `licenses` folder.

Thanks to [CreoleVR](https://github.com/CreoleVR) for QuestLHSync,
[NotZoeyDev](https://github.com/NotZoeyDev) for its Steam Frame support,
[YusufOzmen01](https://github.com/YusufOzmen01) for OpenHouse and its support here, and
[libsurvive](https://github.com/cntools/libsurvive)'s authors for working out how the
hardware talks.

LighthouseSync is not affiliated with CreoleVR, Meta or Valve. Meta Quest is a
trademark of Meta Platforms, Inc.; Steam Frame and SteamVR are trademarks of
Valve Corporation. Rooting a headset and running code inside its system
services is at your own risk.
