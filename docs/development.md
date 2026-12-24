# Development

- [Where things are](#where-things-are)
- [Building](#building)
- [Testing](#testing)
- [Releases](#releases)
- [Taking over a new LHSync](#taking-over-a-new-lhsync)
- [Making your own fork](#making-your-own-fork)
- [Code signing](#code-signing)

## Where things are

LighthouseSync is [LHSync](https://github.com/LHSync/LHSync) with a folder of its own, `lhs`:

| Folder | What's in it |
| --- | --- |
| `lhs/driver` | What LighthouseSync adds to the driver. `src/lhs_extension.cpp` connects LHSync's service with the dashboard |
| `lhs/dashboard` | The dashboard. `ui.cpp` draws every page |
| `lhs/panel` | The Steam Frame's own page |
| `lhs/common` | What the driver, the dashboard and the page share, like the status in shared memory |
| `lhs/frame`, `lhs/frame-installer` | What the Steam Frame's package has of ours, and its installer app |
| `lhs/tests` | The tests, and [what they cover](../lhs/tests/README.md) |
| `lhs/*.py`, `lhs/install*` | Packaging, version stamping and the one-line installers |
| `third_party` | Libraries, with their licenses |

Everything else is LHSync's: `core` is the alignment, `service` what runs it, `hosts/steamvr` the driver, `headsets` the
headset parts, and `app` LHSync's own window, which LighthouseSync doesn't ship. The root [README](../README.md) is
LHSync's too.

LighthouseSync hooks into LHSync in two places: `service/extension.h`, which the driver part implements, and
`LHSYNC_LOCAL_DIR`, LHSync's own way to build something extra into its driver. The changes to the alignment are in LHSync's
files:

| Change | Where |
| --- | --- |
| Lamps told apart by how often they're lit | `core/solve/lamps.*`, `EngineCore::FindLamps` |
| Small jumps of the headset's tracking | `PoseHistory::FindShift`, `EngineCore::CarrySpace` |
| SteamVR's base stations followed at once | `EngineCore::StationsJumped`, `Host::Wait` |
| OpenHouse's room used once it has settled | `service/stations/openhouse_room.*` |
| The level isn't tipped by lamps | `Solver::Level` |
| More headsets | `headsets/pico`, `headsets/pico_ultra`, `headsets/galaxy_xr`, and Quest 1 in `headsets/quest` |

QuestLHSync's names stay outside: the `questlhsync` driver folder, and the names of the DLL and the exe. That lets
versions from before 2.0.1 update in place, and SteamVR never has two of them.

## Building

You need Visual Studio 2022 with C++ and CMake, and Python 3. For the headset parts also the Android NDK, Ninja and Zig
(`pip install -r .github/build-tools.txt` on Linux).

```
cmake --preset lighthousesync                              the driver, the dashboard and all tests
cmake --build --preset lighthousesync --parallel           into out\questlhsync and build\windows
python tools\build_headsets.py                             LHSync's headset parts, into build\headsets\out
python lhs\build_panel.py                                  the Steam Frame's page, into build\panel (Zig)
python3 lhs/frame-installer/build.py                       the Steam Frame's installer app, into out/ (on Linux, with flatpak)
python lhs\stamp.py v2.0.1 [owner/name]                    stamp a version into the builds; --clear for a local build again
python lhs\package.py v2.0.1 owner/name                    the release files, into out\lhs-release
python lhs\make_icon.py                                    lhs\icon.ico from the dashboard's own drawing
```

Stamp before you build, and don't commit what that writes. `lhs/package.py` refuses builds of another version. A build that
isn't stamped calls itself a development build and doesn't update itself.

To try the driver, close SteamVR and run `vrpathreg adddriver <full path of out\questlhsync>`, after
`vrpathreg removedriver` for the installed one.

The dashboard and the headset's page use [Dear ImGui](https://github.com/ocornut/imgui) and fonts made from
[IBM Plex](https://github.com/IBM/plex), and the page is built against the
[Vulkan headers](https://github.com/KhronosGroup/Vulkan-Headers), all in `third_party/`. Their notices are in
[lhs/THIRD_PARTY_NOTICES.md](../lhs/THIRD_PARTY_NOTICES.md).

## Testing

```
python lhs\tests\run.py                                    builds and runs LighthouseSync's tests, in about a minute
ctest --preset lighthousesync                              LHSync's unit tests
python tools\run_scenarios.py --sim build\windows\bin\Release\lhsync_sim.exe    LHSync's simulated rooms, a few minutes
```

None of them needs a headset or SteamVR. [lhs/tests/README.md](../lhs/tests/README.md) says what ours cover and what they
don't, and how to measure the accuracy on a recording of your own room.

To look at single parts by hand:

```
QuestLHSync.exe --preview <dir> [kind] [width height scale]   PNGs of the dashboard pages, sample data; the kinds
                                            are locked, acquiring, searching, stale, headset, othersource, openhouse,
                                            openhouse-settling
QuestLHSync.exe --selftest <file>           checks the dashboard without showing a window or changing SteamVR
lighthousesync-panel --probe                on the headset: whether its SteamVR has the page, changing nothing
lighthousesync-panel --page <file>          on the headset: the page as RGBA pixels, and how long it takes to draw
lhsync_replay.exe <recording>               the alignment on a recording made with Record session on the Diagnostics page
```

Compare the alignment before and after a change to it on the same recording. Recordings have your devices' serial
numbers in them, so don't commit them.

The Build workflow runs all of the tests on pull requests, and its artifacts have a development build, packed like a
release, and a picture of every dashboard page. If a test fails, what the tests printed is there too.

## Releases

- **Every push to `master` that changes more than documentation or tests** runs the Release workflow, which builds everything on
  GitHub's runners and publishes `v<LHSync's major.minor>.<n>`: v2.0.1, v2.0.2 and so on, then v2.1.1 after LHSync 2.1 is
  merged. The first two numbers come from the `VERSION` file.
- **Release notes** come from `docs/releases/<version>.md`, or from the version's part of
  [CHANGELOG.md](../CHANGELOG.md) when there's no such page. Write them before merging. `lhs/release_notes.sh` puts them
  together, and running it shows how they'll look:

  ```sh
  VERSION=2.0.2 bash lhs/release_notes.sh
  ```

  Start a page with a short `## TLDR` and put the rest under `## In detail`. The dashboard shows only the TLDR. Write each
  paragraph on one line, because GitHub keeps line breaks in release notes.
- **What can reach a release:** only commits on `master`. A pull request's build gets a read-only token and no secrets.
  The builds restore no caches, and what they download (Zig, Ninja and Frida) is checked against a hash in this repository.
  The Steam Frame's installer app is built with Ubuntu's own packages, and only has files from this repository in it. Every
  action is pinned to a commit.

## Taking over a new LHSync

The Upstream Sync workflow looks at LHSync every day. When there's something new, it opens an issue with the commits, says
which files conflict, and has the commands to merge them. It closes the issue once they're in `master`.

It isn't a pull request, because conflicts couldn't be solved in one that comes straight from LHSync, and its tests would
run LHSync's changes before somebody has read them.

Merge with **Create a merge commit**, so the next merge doesn't conflict with rewritten commits.

Since December 24, 2026 this repository is a fork of LHSync's. The one before it was a fork of QuestLHSync, and has the pull
requests and releases up to 1.28.6: [LighthouseSync-old](https://github.com/ronaldburns/LighthouseSync-old).

## Making your own fork

A fork builds and publishes its own releases, and copies installed from them update from your fork:

1. Fork the repository, then open its **Actions** tab and turn workflows on. GitHub keeps them off in new forks.
2. Push a change to `master`, or run the **Release** workflow by hand. The version continues from the tags your fork has.
3. In the [README](../.github/README.md) and the [guide](guide.md), change `ronaldburns/LighthouseSync` in the install
   commands to your fork's name.

Your releases never touch this repository, and this one's never reach your users. To hear of new commits, enable the
**Upstream Sync** workflow, and issues in your fork's settings. It follows LHSync. To follow LighthouseSync instead, add
the repository variables `UPSTREAM_REPO` with the value `ronaldburns/LighthouseSync` and `UPSTREAM_BRANCH` with `master`.

Please keep `LICENSE` and the third-party notices in what you publish. `lhs/package.py` puts them and every license's
full text into each package.

## Code signing

The Build workflow signs the driver and the dashboard with
[Azure Artifact Signing](https://learn.microsoft.com/azure/artifact-signing/) when the repository has these secrets:

| Secret | What it is |
| --- | --- |
| `AZURE_TENANT_ID`, `AZURE_CLIENT_ID`, `AZURE_CLIENT_SECRET` | An app registration with the Certificate Profile Signer role on the signing account |
| `AZURE_SIGNING_ENDPOINT` | The signing account's region endpoint, like `https://eus.codesigning.azure.net/` |
| `AZURE_SIGNING_ACCOUNT` | The signing account's name |
| `AZURE_CERTIFICATE_PROFILE` | The certificate profile's name |

Without them, releases aren't signed and work the same.
