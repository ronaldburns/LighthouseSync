# Tests

```
python lhs\tests\run.py                  builds everything and runs every test, in about a minute
python lhs\tests\run.py driver poses     only the ones with these words in their names
python lhs\tests\run.py --list           their names
python lhs\tests\run.py -v poses         with everything they print
```

You need Visual Studio 2022 with C++, Python 3 and Node.js. No headset, base stations or SteamVR are needed. If
SteamVR, OpenHouse and the dashboard are running, they can stay on: the tests don't touch them.

What each test printed is in `build\tests\logs`. The Build workflow runs all of them on every pull request, and before
every release. If one fails, there's no release.

## What they test

They run the code of the release, LighthouseSync's and LHSync's, unchanged. LHSync has tests of its own in `tests`, which
run as well. What's made up is what goes into it: a room, a headset walking around in
it, what its cameras see, and a stand-in for SteamVR.

| Tests | What they check |
| --- | --- |
| `alignment/` | The alignment in 77 simulated rooms with lamps, reflections and controllers, and with each kind of headset. It must never be wrong, must be there within a minute, and must stay |
| `level/` | The room must not tip when the headset's own tracking jumps |
| `comeback/` | The headset is taken off, its cameras are covered, it walks to another room and comes back, or its space really moves: trackers must be right again within seconds, and mostly at once |
| `mixed/` | 24 of those one after the other, picked at random, with four base stations and with two |
| `driver/` | The driver with SteamVR's lighthouse driver and with OpenHouse, with 2.0 and mixed base stations: what it tells the dashboard about each light spot, and that OpenHouse's room is only used once it's settled |
| `headsets/` | Every headset's name, however it's spelled, and its calibration: where its cameras are, where they look, and through which lens |
| `reader/` | The program that finds bright spots on a Quest or a Pico 4, on made-up pictures: that it finds each one, tells long exposures from short ones, finds the cameras' memory, and is started again when one camera is stuck |
| `installer/` | The Steam Frame's installer app: what it says, what it runs, and that it runs nothing that doesn't match its checksum. And its updates, on a made-up headset, starting from 1.28.6's own updater |
| `poses/` | The whole driver as SteamVR loads it, in real time: where a tracker ends up when SteamVR turns its space or the headset jumps, far or a little, and that a headset tracked by base stations is left alone |
| `recording/` | A session is recorded, then replayed, and gives the right alignment. And what 1.28 had learned about a headset is taken over |
| `tracking-view/` | The room in 3D: that things are drawn where they are and the nearer one in front, that everything is in the picture, what the pointer and the wheel do, and SteamVR's 3D models: loading them, thinning them out, and doing without |
| `devices/` | What OpenHouse says about its dongles and trackers, and which USB devices are lighthouse dongles |

A **limit** in the output is something that's known not to work yet. It's shown each time and doesn't count as a failure.
There are two now. With lamps in the room, a headset other than the Steam Frame can take them for base stations for a while
(`lamps-quest-pro`). And if SteamVR's space is tilted by 1.5° or more against the headset's, the first alignment can be a
wrong one, and can stay wrong for minutes. The `tilted-too-far` tests show it.

## What they don't test

- The connection to a real headset, and most of what runs on it. A Steam Frame's camera reader isn't tested at all
- Real cameras, base stations, trackers and dongles
- Discover, and a real Steam Frame's desktop. `frame_installer_app.py` does use the whole installer app on GitHub's arm64 Linux,
  on every pull request, with a stand-in for the headset's SteamVR
- How the dashboard looks. The Build workflow keeps pictures of its pages, but nobody compares them automatically
- Installing on a PC, and updating it

A pass means the parts work together as they should in made-up rooms. It doesn't say how accurate a real room is.

## Accuracy in a real room

`accuracy.py` measures that on a recording of your own. Fix a tracker to the headset so it can't move at all, turn on
**Record session** on the Diagnostics page, and walk around for a few minutes.

```
pip install numpy scipy
python lhs\tests\accuracy.py <recording>
python lhs\tests\accuracy.py <recording> --replay old\lhsync_replay.exe --replay new\lhsync_replay.exe
python lhs\tests\accuracy.py --self-test
```

A recording from 1.28 or older also needs `--calib` and the camera calibration, which is on the headset. On a Steam Frame
it's `/persist/xrservice.json` and `/persist/device_config.json`, in this order.

The last command checks the script itself, on data with a known answer. The numbers in
[How it works](../../docs/how-it-works.md#how-well-it-works) come from this.

Recordings have your devices' serial numbers and your movements in them, so don't commit or publish them.

## Adding one

Write a function that calls `Check`, and add it to the list at the end of its file. Each test runs in a process and a
folder of its own, so it can't disturb the others. `support/room.h` has the simulated room, `support/steamvr.h` the
stand-in for SteamVR, and `support/isolate.h` is what keeps the tests away from the real one.

When you fix a bug, add a test that fails without the fix, and run it on the old code once to be sure it does.
