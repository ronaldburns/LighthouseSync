# Headsets

- [What works](#what-works)
- [Pico 4, 4 Pro and 4 Enterprise](#pico-4-4-pro-and-4-enterprise)
- [Pico 4 Ultra](#pico-4-ultra)
- [Quest](#quest)
- [Galaxy XR](#galaxy-xr)
- [Any other headset](#any-other-headset)

LighthouseSync needs a small program on the headset that says where its tracking cameras see bright spots. That program
is different for each kind of headset, and most headsets only allow it once they're rooted.

## What works

| Headset | Root | Headset part | How well it's tested |
| --- | --- | --- | --- |
| **Steam Frame** | No | LighthouseSync's | With LighthouseSync, on real hardware |
| **Quest Pro** | Yes | LighthouseSync's | By QuestLHSync's users, not with LighthouseSync |
| **Quest 3 and 3S** | Yes | LighthouseSync's | The same, with fewer reports |
| **Quest 2** | Yes | LighthouseSync's | One QuestLHSync user reports it works |
| **Quest 1** | Yes | LighthouseSync's | By two people, with the version this comes from |
| **Pico 4, 4 Pro, 4 Enterprise** | Yes | LighthouseSync's | By at least three people, with the version this comes from |
| **Pico 4 Ultra** | No | [PicoLHSync](https://github.com/orzkwsk/QuestLHSync-Pico4Ultra), by orzkwsk | By its author, with their own driver |
| **Galaxy XR** | Yes | [stearnsbq's module](https://github.com/booinspace/galaxyxr-modules/blob/main/modules/questlhsync/README.md), kept up by booinspace | By stearnsbq, with QuestLHSync. booinspace's version still needs testing |

**Only the Steam Frame has been tried with LighthouseSync itself.** For the others, its tests run the same code on a
made-up headset of each kind: its cameras, its lenses, and how it takes pictures. That finds mistakes in the code, but not
surprises on the real thing. If you have one of these, please
[say how it goes](https://github.com/ronaldburns/LighthouseSync/issues/new/choose), also when it just works.

Rooting can break a headset or void its warranty, and running code inside its system services is at your own risk.

## Pico 4, 4 Pro and 4 Enterprise

All three are the same model inside, the A8110. The headset has to be rooted with
[Magisk](https://github.com/topjohnwu/Magisk).

1. On the PC, [install LighthouseSync](guide.md#pc).
2. Download `LighthouseSync-pico-module-<version>.zip` from the
   [latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest), install it in the Magisk app
   (**Modules > Install from storage**) and reboot. If you have UbootVRC's module, this replaces it.
3. Stream with Pico Connect, Virtual Desktop, Steam Link or ALVR, and look around at each base station. The first time
   can take a few minutes, because it's still learning how your streaming app times the headset.

Good to know:

- Strong lamps can be taken for base stations. If it locks onto a wrong place, turn them off while it finds the room.
- Reading the cameras takes about a third of one processor core on the headset.
- The Pico doesn't say where its cameras are compared to your eyes, so that's worked out from how they're laid out. If
  everything is a little off in the same direction, these settings under `driver_questlhsync` in SteamVR's
  `steamvr.vrsettings` correct it. Close SteamVR before you edit that file.

| Setting | Normally | What it does |
| --- | --- | --- |
| `picoPitch` | `0` | Degrees the head is tilted up (+) or down (-) against the cameras |
| `picoEyeDepth` | `0.06` | Metres from the cameras back to between your eyes |
| `picoFlip` | `false` | `true` turns up and down around. Only if it never locks at all |
| `autoReset` | `true` | `false` keeps the PC from restarting the headset's camera reader when a camera stops |

The Pico 4 support is [UbootVRC](https://github.com/UbootVRC/QuestLHSync)'s work.

## Pico 4 Ultra

Its app, **PicoLHSync**, isn't ours, needs no root, and works with LighthouseSync's driver on the PC. We haven't tried it.
It's new, and made for one version of the headset's software, build `1786140970`.

1. On the PC, [install LighthouseSync](guide.md#pc), not the driver from PicoLHSync's page.
2. Follow [PicoLHSync's instructions](https://github.com/orzkwsk/QuestLHSync-Pico4Ultra#pico-4-ultra) for the headset.

The first time, the app records about four seconds of camera pictures on the headset to read the calibration from, and
deletes them after. According to its author, they don't leave the headset.

## Quest

A Quest Pro, 3, 3S, 2 or 1 has to be rooted with [Magisk](https://github.com/topjohnwu/Magisk). Whether that's possible
depends on the headset and its software version.

1. On the PC, [install LighthouseSync](guide.md#pc).
2. Download `LighthouseSync-quest-module-<version>.zip` from the
   [latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest), install it in the Magisk app
   (**Modules > Install from storage**) and reboot. It's the same file for every Quest.

Since 1.28.5, two problems on a Quest Pro are fixed. With newer headset software it could find no base stations at all,
and with ALVR the Touch Pro controllers lost their button clicks. Both fixes are
[Ryan6-VRC](https://github.com/Ryan6-VRC)'s. The Quest 1 support is [SkyeCA](https://github.com/SkyeCA)'s.

## Galaxy XR

The headset part isn't ours, and we haven't tried it. stearnsbq made it, and
[booinspace keeps a version of it](https://github.com/booinspace/galaxyxr-modules/blob/main/modules/questlhsync/README.md)
for one version of the headset's software. That page says how to install it. On the PC,
[install LighthouseSync](guide.md#pc), not another driver. Some versions of Steam Link don't tell SteamVR what the
headset is. LighthouseSync then looks for a Galaxy XR on the network, which is
[booinspace](https://github.com/booinspace)'s work.

## Any other headset

If someone made a headset part for yours that speaks to QuestLHSync, turn on **Any headset** in Settings.

Headsets on a cable that find their own way with cameras, like a Reverb G2 or a Rift S, don't work: there's no way to get
at what their cameras see. An Index or a Vive doesn't need LighthouseSync, because it's tracked by the base stations
itself.
