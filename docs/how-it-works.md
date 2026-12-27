# How it works

- [The problem](#the-problem)
- [The method](#the-method)
- [When something changes](#when-something-changes)
- [How well it works](#how-well-it-works)
- [What it can't do](#what-it-cant-do)

The method and most of the code for it are [LHSync](https://github.com/LHSync/LHSync)'s, the successor of
QuestLHSync. LighthouseSync mainly changes what happens when a base station, the headset's tracking or the light in the
room changes.

## The problem

A Steam Frame, a Quest or a Pico works out where it is with its own cameras. Vive trackers and Index controllers do it with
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

The spots from the last three seconds before the jump tell which it was: were they where they belong, or where they'd be
if the headset had slid away? If the headset knew its place, the alignment moves along. If it didn't, or if there were no
spots, as on the way back from another room, it stays as it is. LighthouseSync keeps the other possibility in mind, and the
first few spots after the jump that fit only one of them decide. If the headset jumps again before that, all of them stay
open. Jumps of less than 2 cm are always followed, since they hardly matter.

Jumps of a few millimeters to centimeters are harder to see, because a head moves that much by itself. LighthouseSync
compares each step with the ones just before and after it, and takes one that doesn't fit the movement for a jump.
Several small ones within half a second are something else: when you take the headset off, its tracking can slide away and
be pulled back by a centimeter, 30 times a second. Its space hasn't moved then, so the alignment stays.

**Which way is level.** With three or more base stations, the cameras also show whether the base stations' space is tilted
against the headset's. That takes a while to tell: from half a minute of sightings it's right within about 0.4°, but from
a few seconds it can be 1° wrong. So a short look only counts if there's no level yet, or if it's off by more than such a
mistake.

**Lamps and reflections.** A lamp is a bright spot too. Most are told apart by size, since a base station's light comes
from a tiny opening. On a Steam Frame with only 2.0 base stations there's a second test: a base station is lit in only
some of a camera's pictures, and a light that's in nearly every one is a lamp or its reflection.

**SteamOS sends one camera's picture twice.** That happens with color cameras plugged into some versions. Half of the
spots would then point the wrong way. LighthouseSync notices that two cameras report the same spots, and leaves one
out.

## How well it works

Measured in December 2026, in one room with four 2.0 base stations and a Steam Frame, on two walks around it: two and a
half minutes with SteamVR's own lighthouse driver, and one and a half with OpenHouse. Both include looking at odd angles,
and leaving the room and coming back. A tracker was fixed to the headset, so where the lighthouse driver had the tracker
shows where the headset really was. The recordings run through the same alignment code as the release.

| On the recordings | SteamVR's driver | OpenHouse |
| --- | --- | --- |
| How far the alignment is off, middle case | 1.9 cm | 2.6 cm |
| How far it's off, 95% of the time | 4.9 cm or less | 7.8 cm or less |
| The same, starting from a saved alignment | 2.2 cm, 5.1 cm or less | 2.1 to 3.2 cm, 6.7 to 8.4 cm or less |
| First alignment, without a saved one | After 24 seconds | After 23 seconds |

That's one walk each, so it doesn't say which driver is better. The numbers include the errors of the lighthouse driver's
tracking and of the headset's, so the alignment alone is probably better than this.

**The camera timing has to be learned first.** Those numbers are with how old this headset's pictures really are when they
arrive, 5 to 7 ms, which LighthouseSync had learned in earlier sessions. With the 15 ms a new installation starts from, the
first walk was 3.5 cm off in the middle case and up to 15.9 cm 95% of the time, and the second 2.3 and 7.8 cm. Updating
from 1.28 keeps what was learned.

Version 1.28.6 and LHSync 2.0.0 by itself give the same numbers on these walks, within a few millimeters. When 1.28.6
started from a saved alignment, the second walk was 1.7 cm off, because it had kept a slightly different level from the
walk before.

**A third walk, with 2.0.1 itself,** in the same room with OpenHouse on 24 December 2026: 1.5 cm off in the middle case and
2.4 cm or less 95% of the time, over two and a half minutes. The number for that walk is from the session as it was played.
It also showed that LighthouseSync waited far too long for OpenHouse's room, which is fixed since.

| When something changes | Without LighthouseSync's changes | With them |
| --- | --- | --- |
| SteamVR's space turns by 1.8°: how long trackers are off | 0.3 to 0.8 s, by up to 12 cm | About 2 ms |
| The headset's space jumps by 1.6 cm | Off by that until new sightings correct it | Corrected within 0.2 s |
| OpenHouse's room takes long to settle: first alignment, on that third walk | 188 seconds after the first base station | 48 seconds |
| 16 simulated rooms full of lamps: a wrong alignment at some point | In 12 | In none |

The first two rows are the whole driver running under a stand-in for SteamVR. The third is the recording of that walk,
played through both. The last is simulated, in rooms that
LighthouseSync was tuned on and LHSync wasn't.

**Taking the headset off, and coming back.** That's what 2.0.2 is about. We took three of the recorded walks and added
interruptions to them at eleven moments. The first kind is modelled on a real headset that was being taken off:

| Added to the walks | 2.0.1 | 2.0.2 |
| --- | --- | --- |
| The headset is taken off and its tracking slides: how long trackers are off, by about 26 cm | 20 to 59 s | Not at all |
| ...and it's asleep for 20 seconds after that | 9 to 51 s | Not at all in 8 of 11, up to 18 s in the others |
| Its cameras are covered for 4 seconds, and it finds its place again | 1 to 37 s | Not at all in 10 of 11, 16 s in the other |
| 30 seconds in another room, and the headset finds its place again | 2 to 31 s | Not at all in 8 of 11, up to 20 s in the others |
| The headset's space really moves, by half a meter | Not at all | Not at all in 9 of 11, up to 5 s in the others |
| ...or twice in half a second | Not at all in 10 of 11, 48 s in the other | Not at all in 10 of 11, 4 s in the other |
| ...or once, while no base station is in sight | Not at all in 8 of 11, up to 21 s in the others | 1 to 23 s |

That last one is the price for the others: LighthouseSync no longer believes every jump at once.

Simulated rooms go further. There the headset gets 24 of these interruptions one after the other, picked at random. In 24
such rooms with a Steam Frame, trackers were off for 92 minutes in all with 2.0.1 and for 4 minutes with 2.0.2, and never
for more than 8 seconds at a time. With only two base stations it was 101 minutes and 23 minutes, and up to 26 seconds at a
time: the fewer base stations the cameras see, the longer it takes to tell.

**Read these with care:** it's one room, one headset and one set of base stations. Yours can do better or worse. Rooms with
both 1.0 and 2.0 base stations haven't been tested on real hardware, and following the headset's own jumps hasn't been
measured on it.

## What it can't do

- It needs to see base stations. If the headset's space moved while its cameras saw none, trackers are off until they've
  seen some again. That was up to 26 seconds in our tests.
- If SteamVR's space is tilted by 1.5° or more against the headset's, the first alignment can be wrong, and can stay so for
  minutes. That's from the [simulated rooms](../lhs/tests/README.md). Two real walks with up to 2.1° aligned right.
- It can't make the base stations or the headset track better than they do. If a tracker is covered, it's covered.
- It doesn't correct your view, only trackers, controllers and other lighthouse devices.
- It doesn't replace SteamVR's lighthouse driver. For more trackers per dongle, see [OpenHouse](openhouse.md).
