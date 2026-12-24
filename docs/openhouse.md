# OpenHouse

[OpenHouse](https://github.com/YusufOzmen01/openhouse) replaces SteamVR's own lighthouse
driver. With its Doorman firmware, one dongle runs up to ten trackers and controllers, where
SteamVR's own needs a dongle for each. LighthouseSync works with either driver and notices by
itself which one is running, so there's nothing to set.

LighthouseSync doesn't install OpenHouse or change your dongles. For that, follow OpenHouse's
own instructions.

> **Tested on real hardware** with OpenHouse 1.0.5, one dongle, two Vive trackers, four 2.0 base stations and a Steam
> Frame, with LighthouseSync 1.28. Rooms with both 1.0 and 2.0 base stations, and several dongles, are only tested with simulated data so far.

## What LighthouseSync does with it

- **The room.** The base stations' places come straight from the room OpenHouse builds. While
  it still works out where they are or which way is level, the alignment waits. In a new room
  that can take two minutes with a tracker or controller moving.
- **Uncertain base stations.** One that OpenHouse isn't sure of is left out until it is, without
  holding up the others. The Devices page says so.
- **Bumps and resets.** If a base station is bumped or the room is reset, the alignment catches
  up by itself.
- **Several dongles.** OpenHouse can run more than one and turns a spare one into a repeater by
  itself. The Devices page shows each dongle's status and which one each device is on.
- **More details.** For each device you also see its signal, lost radio reports and how many
  base stations it sees, and whether there's newer dongle firmware.

![The Devices page with OpenHouse](lighthousesync/devices.png)

## 1.0 and 2.0 base stations together

OpenHouse has an experimental setting for this, **Mixed basestations**. SteamVR's own driver
can't do it.

- The trackers and controllers have to work with 2.0 base stations.
- More than two 1.0 base stations need OpenHouse's firmware on them.
- LighthouseSync aligns a room with both kinds. If both are on but the setting isn't, the
  Devices page says so.
- Only 2.0 base stations can be woken and put to sleep from the Base stations page.

## If something isn't right

| The Overview page says | What to do |
| --- | --- |
| Waiting for OpenHouse's base stations | Move a tracker or controller around the room until OpenHouse has placed at least two. The Devices page shows how far it is. |
| Waiting for OpenHouse's room to settle | Wait a few seconds, or up to two minutes in a new room, with a tracker or controller moving. |

Everything else is in [troubleshooting](troubleshooting.md).

## Thanks

OpenHouse and the support for it that this began with
([CreoleVR/QuestLHSync#83](https://github.com/CreoleVR/QuestLHSync/pull/83)) are by
[YusufOzmen01](https://github.com/YusufOzmen01).
