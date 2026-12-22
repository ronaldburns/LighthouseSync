# How it works

- [The problem](#the-problem)
- [The method](#the-method)
- [When something changes](#when-something-changes)
- [How well it works](#how-well-it-works)
- [What it can't do](#what-it-cant-do)

The method is [QuestLHSync](https://github.com/CreoleVR/QuestLHSync)'s. LighthouseSync mainly changes what
happens when a base station, the headset's tracking or the light in the room changes.

## The problem

A Steam Frame or a Quest works out where it is with its own cameras. Vive trackers and Index controllers do it with
SteamVR's base stations. Both work well, but each has its own idea of where your room is and which way it faces, and
the headset's drifts a little over time. Without something that connects the two, your trackers end up next to your body.

The usual fix is to calibrate by hand, or to strap a tracker to the headset. LighthouseSync uses something the headset
has already: its tracking cameras can see base stations.

## The method

1. **Seeing.** A base station sweeps the room with infrared laser light. When it crosses one of the headset's tracking
   cameras, the camera sees a small bright spot. A program on the headset finds these spots and sends their position,
   size and brightness to the PC. The pictures themselves never leave the headset.
2. **Matching.** Each spot is a direction, as seen from the headset at that moment. SteamVR or OpenHouse knows where
   the base stations are. LighthouseSync looks for the turn and the shift between the two spaces that puts the spots on
   the base stations. Both agree on which way is down, so that's one turn and three distances. It also learns how old a
   camera picture is by the time it arrives.
3. **Correcting.** Every pose of a tracker or controller is moved by that turn and shift. Your view and the headset's
   tracking aren't touched.

It keeps doing this while you play, so slow drift is taken out as it happens. The alignment and the base stations'
places are saved, so the next start doesn't begin from nothing.

On a Steam Frame, only the two upper tracking cameras are used. In a test recording they caught a base station that was
in view in 9 to 25% of their pictures, and the lower two in less than 1%.

## When something changes

**SteamVR moves a base station.** SteamVR keeps improving its measurement of where its base stations are. When it
applies one, everything it tracks jumps with it. LighthouseSync notices the change the moment SteamVR reports it and
corrects the next poses for it.

**A base station is really moved.** The alignment follows to the place SteamVR now measures. It isn't put back at its
old place, which would start the alignment over again and again.

**The headset's own tracking jumps (Steam Frame).** The headset can suddenly decide that it's somewhere else, for
example after it was recentered or lost its place. LighthouseSync measures the jump. Then it has to know which of two
things happened:

- The headset's whole space moved. The alignment has to move with it.
- The headset had lost its place, and the jump brought it back. The alignment was right all along.

The spots from just before the jump tell which it was. If they can't, the alignment stays as it is. Either way, the
spots that come after can still overrule it.

**Lamps and reflections.** A lamp is a bright spot too. Most are told apart by size, since a base station's light comes
from a tiny opening. On a Steam Frame with only 2.0 base stations there's a second test: a base station is lit in only
some of a camera's pictures, and a light that's in nearly every one is a lamp or its reflection.

**SteamOS sends one camera's picture twice.** That happens with color cameras plugged into some versions. Half of the
spots would then point the wrong way. LighthouseSync notices that two cameras report the same spots, and leaves one
out.

## How well it works

Measured in December 2026, in one room with four 2.0 base stations and a Steam Frame, over two and a half
minutes of walking around. That includes looking at odd angles, and leaving the room and coming back. A tracker was fixed
to the headset, so where SteamVR had the tracker shows where the headset really was. The recording runs through the same
code as the release.

| On the recording | |
| --- | --- |
| How far the alignment is off, middle case | 2.4 cm |
| How far it's off, 95% of the time | 7.5 cm or less |
| First alignment, without a saved one | After 18 to 24 seconds |
| Light spots clearly from other lights | 745, of which the lamp test left out 280 |
| Spots within a degree of a base station | 2,589, of which the lamp test left out none |

The accuracy is the same as in 1.28.2. It includes the errors of SteamVR's own tracking and of the headset's, so the
alignment alone is probably better than this.

| When something changes | Before 1.28.3 | Now |
| --- | --- | --- |
| SteamVR's space turns by 1.8°: how long trackers are off | 0.3 to 0.8 s, by up to 12 cm | About 2 ms |
| The headset's space jumps by 12 cm and 6°: trackers in the 14 seconds after | 9 to 17 cm off | As accurate as before the jump |
| 22 simulated rooms full of lamps: a wrong alignment at some point | In 12 | In none |

The first row is the whole driver running under a stand-in for SteamVR. For the second, jumps were added to the real
recording. The third is simulated.

**Read these with care:** it's one room, one headset and one set of base stations. Yours can do better or worse. OpenHouse,
rooms with 1.0 and 2.0 base stations, and the headset's own jumps haven't been tested on real hardware.

## What it can't do

- It needs to see base stations. If the cameras saw none in the three seconds before the headset's tracking jumped, it
  can take 15 seconds or more to recover.
- It can't make the base stations or the headset track better than they do. If a tracker is covered, it's covered.
- It doesn't correct your view, only trackers, controllers and other lighthouse devices.
- It doesn't replace SteamVR's lighthouse driver. For more trackers per dongle, see [OpenHouse](openhouse.md).
