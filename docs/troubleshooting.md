# Troubleshooting

The Overview page's title says what LighthouseSync is waiting for. Find it here.

## What the status means

| Status | What to do |
| --- | --- |
| **Driver not loaded** | In SteamVR's settings, open **Startup / Shutdown > Manage add-ons** and turn on **questlhsync**, which is LighthouseSync's driver. Then restart SteamVR. |
| **Driver not running** | Restart SteamVR. |
| **Waiting for a supported headset** | Start your streaming app, and check that your headset is one of [these](headsets.md). |
| **Looking for the headset** | Wake the headset, and check that it's on the same network as the PC. If it still isn't found, enter its IP address under **Headset address** in Settings. Some routers block the search, and guest networks often keep devices apart. |
| **Connecting** | Wait a moment. If it stays there, restart the headset. |
| **No camera frames** | Put the headset on. The cameras only run while it tracks. |
| **Waiting for base stations** | Turn on a tracker or controller. SteamVR only shows base stations while one is on. |
| **Finding the base stations** | Look around the room, and at each base station for a few seconds. |
| **Waiting for OpenHouse...** | See [OpenHouse](openhouse.md#if-something-isnt-right). |
| **Wired headset** | Nothing. LighthouseSync stays out of the way with a wired headset, like an Index or a Vive. |
| **Turned off** | Turn on **Align lighthouse devices** in Settings. |

## Tracking

### It says Locked, but my trackers are in the wrong place

1. Check that SpaceCalibrator, OpenVR-SpaceSync and similar tools are off.
2. Look at each base station for a few seconds. With three or more, make sure the cameras get to see at
   least three.
3. Turn on **Developer pages** in Settings and open **Cameras**. If a lamp or window is marked as a base
   station, cover it or turn it off.
4. If it doesn't fix itself, press **Recalibrate** on the Overview page and look around again.

### One tracker drops out

Open the **Devices** page. The bar shows when it lost tracking in the last five minutes.

- A low battery points to the tracker. If the battery is fine, move its dongle away from the PC and from
  other dongles, for example with a USB extension cable.
- Otherwise it may be covered, or out of the base stations' view. With OpenHouse, the page shows how many
  base stations it sees, and its signal.

### Trackers jump now and then

- When all of them jump at once, it's usually SteamVR correcting a base station. LighthouseSync takes that
  out since [1.28.3](releases/1.28.3.md).
- If your *view* jumps, that's the headset's own tracking. LighthouseSync never moves your view.
- If a base station wobbles or stands on something that does, fix it in place.

### It takes long to lock

The cameras need to see at least two base stations while the headset moves. Look around slowly. If it still
takes long, turn off bright lamps and close the curtains for a moment.

## Color cameras on a Steam Frame

With color cameras plugged into the headset, some SteamOS versions send the same picture for both upper
tracking cameras. Since 2.0.1 the headset part, which is LHSync's, corrects the camera setting behind that. We
haven't tried that on a headset with color cameras yet.

If it still happens, LighthouseSync notices, leaves the copy out, and says so on the Overview page. The alignment
goes on with the one that's left, which sees base stations on only one side.

| SteamOS build | Both upper cameras work with color cameras plugged in |
| --- | --- |
| 20261022 | Yes |
| 20261106, 20261201, 20261214 | No |

To get the other camera back then, unplug the color cameras and **restart the headset**. Unplugging alone isn't
enough.

## Base station power

- **No base stations on the page:** the PC needs Bluetooth, turned on and close enough to reach them. The page
  says so when it's missing. Only 2.0 base stations can be controlled.
- **They don't wake with SteamVR:** turn on **Wake base stations with SteamVR**, or press **Wake all**.

## Updates

- **The PC doesn't offer a new version:** press **Check now** on the Updates page, and check the **Update
  source** at its end.
- **It's installed, but the version is the old one:** restart SteamVR.
- **The Steam Frame still has the old version:** it installs updates when it starts, so restart it, or use
  **Install it now** on its LighthouseSync page. If **Automatic updates** is off there, turn it on.
- **To see when the headset checks next,** run `systemctl --user list-timers lighthousesync-update.timer` on it.

## Reporting a problem

If nothing here helps, [open an issue](https://github.com/ronaldburns/LighthouseSync/issues/new/choose). What helps to
find the problem:

- the version, and which headset, base stations and streaming app you use
- what the Overview page says
- the PC's log, with **Copy all** on the Log page, or `%LOCALAPPDATA%\LHSync\lhsync.log`
- the headset's log on a Steam Frame: `journalctl --user -u lhsync`
- for tracking problems, a recording: **Record session** on the Diagnostics page while it happens

Logs and recordings have no pictures in them, but they do have your devices' serial numbers and where
everything is in your room. Issues are public, so look through a log before you post it. If you have a recording, say
so instead of attaching it.

Please don't report LighthouseSync's problems to LHSync's authors. If the same thing happens with
[LHSync](https://github.com/LHSync/LHSync) itself, they will want to know.
