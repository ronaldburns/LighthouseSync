# Development

- [Where things are](#where-things-are)
- [Building](#building)
- [Testing](#testing)
- [Releases](#releases)
- [Making your own fork](#making-your-own-fork)
- [Code signing](#code-signing)

## Where things are

| Folder | What's in it |
| --- | --- |
| `src/driver` | The SteamVR driver. `sync.cpp` is the alignment, `lhs_driver.cpp` most of what only LighthouseSync has |
| `src/dashboard` | The dashboard. `ui.cpp` draws every page |
| `src/headset`, `magisk`, `pico`, `frame` | The headset part, and what's special about a Quest, a Pico 4 and a Steam Frame. The Quest and the Pico share `magisk/src/lhsight.*` |
| `src/panel`, `lhs/panel` | The Steam Frame's own page |
| `src/common` | What the parts share, like the status in shared memory |
| `lhs` | LighthouseSync's installers, packaging and release notes. `lhs/frame-installer` is the Steam Frame's installer app |
| `tests` | The tests, and [what they cover](../tests/README.md) |
| `third_party` | Libraries, with their licenses |

QuestLHSync's internal names stay: the `questlhsync` folders, the DLL and exe names, the data folder, the Frame's
`questlhsync.service` and the Magisk module's id. That keeps merges from QuestLHSync clean and lets installs upgrade
in place. The root [README](../README.md) is QuestLHSync's own.

## Building

You need what [QuestLHSync needs](../README.md#building): Visual Studio 2022 with C++, the Android NDK, Zig and
Python 3. Its commands work here too, plus:

```
python lhs\stamp.py v1.26.3 [owner/name]    stamp a version into the builds; --clear for a local build again
python pico\build_module.py                  the Pico 4's Magisk module, into out\ (Zig, as frame\build.py)
python lhs\build_panel.py                   the Steam Frame's page, into build\panel\ (Zig, as frame\build.py)
python3 lhs/frame-installer/build.py        the Steam Frame's installer app, into out/ (on Linux, with flatpak)
python lhs\package.py v1.26.3 owner/name    the release files, into out\lhs-release\
python lhs\make_icon.py                     lhs\icon.ico from the dashboard's own drawing
```

`lhs/package.py` needs the headset builds made with the same version and repository, from the `LHS_VERSION` and
`LHS_REPO` environment variables, as the Build workflow does. A build that isn't stamped calls itself a development
build and doesn't update itself.

The dashboard and the headset's page use [Dear ImGui](https://github.com/ocornut/imgui) and fonts made from
[IBM Plex](https://github.com/IBM/plex), and the page is built against the
[Vulkan headers](https://github.com/KhronosGroup/Vulkan-Headers), all in `third_party/`. Their notices are in
[lhs/THIRD_PARTY_NOTICES.md](../lhs/THIRD_PARTY_NOTICES.md).

## Testing

```
python tests\run.py                         builds and runs all tests, in about a minute; needs only Visual Studio, Python and Node.js
```

They run LighthouseSync's own code in simulated rooms, without a headset or SteamVR.
[tests/README.md](../tests/README.md) says what they cover and what they don't, and how to measure the accuracy on a
recording of your own room.

To look at single parts by hand:

```
QuestLHSync.exe --preview <dir> [kind] [width height scale]   PNGs of the dashboard pages, sample data; the kinds
                                            are locked, acquiring, searching, stale, headset, othersource, openhouse,
                                            openhouse-settling
QuestLHSync.exe --selftest <file>           checks the dashboard without showing a window or changing SteamVR
lighthousesync-panel --probe                on the headset: whether its SteamVR has the page, changing nothing
lighthousesync-panel --page <file>          on the headset: the page as RGBA pixels, and how long it takes to draw
python src\tools\fake_lhsyncd.py            a headset that isn't there, for the driver to connect to
```

`src/tools/replay.cpp` runs the alignment on a recording made with **Record session** on the Diagnostics page. Compare
the alignment before and after a change to it on the same recording. Recordings have your devices' serial numbers in
them, so don't commit them.

The Build workflow runs on pull requests. It runs the tests, and its artifacts have a development build and
a picture of every dashboard page. If a test fails, what the tests printed is there too.

## Releases

- **Every push to `master` that changes more than documentation or tests** runs the Release workflow, which builds everything on
  GitHub's runners and publishes `v<QuestLHSync version>.<n>`: v1.26.1, v1.26.2 and so on, then v1.27.1 after
  QuestLHSync 1.27 is merged.
- **Release notes** come from `docs/releases/<version>.md`, or from the version's part of
  [CHANGELOG.md](../CHANGELOG.md) when there's no such page. Write them before merging. `lhs/release_notes.sh` puts them
  together, and running it shows how they'll look:

  ```sh
  VERSION=1.28.7 bash lhs/release_notes.sh
  ```

  Start a page with a short `## TLDR` and put the rest under `## In detail`. The dashboard shows only the TLDR. Write each
  paragraph on one line, because GitHub keeps line breaks in release notes.
- **Upstream Sync** checks QuestLHSync every day and opens a pull request with its new commits, built. Merge it with
  **Create a merge commit**, so the next sync doesn't conflict with rewritten commits. The pull request follows
  QuestLHSync's branch, so read what's in it when you merge.
- **What can reach a release:** only commits on `master`. A pull request's build gets a read-only token and no secrets.
  The builds restore no caches, and what they download (Zig and Frida) is checked against a hash in this repository. The Steam
  Frame's installer app is built with Ubuntu's own packages, and only has files from this repository in it. Every
  action is pinned to a commit.

## Making your own fork

A fork builds and publishes its own releases, and copies installed from them update from your fork:

1. Fork the repository, then open its **Actions** tab and turn workflows on. GitHub keeps them off in new forks.
2. Push a change to `master`, or run the **Release** workflow by hand. The version continues from the tags your fork has.
3. In the [README](../.github/README.md) and the [guide](guide.md), change `ronaldburns/LighthouseSync` in the install
   commands to your fork's name.

Your releases never touch this repository, and this one's never reach your users. To be sent new commits as pull
requests, enable the **Upstream Sync** workflow and allow GitHub Actions to create pull requests (**Settings > Actions >
General**). It follows QuestLHSync. To follow LighthouseSync instead, add a repository variable named `UPSTREAM_REPO`
with the value `ronaldburns/LighthouseSync`.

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
