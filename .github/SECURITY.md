# Security and privacy

## What it sends, and to whom

- **Camera images never leave the headset.** The headset part finds light spots in the tracking
  cameras' pictures and sends only their positions, size and brightness.
- **On your own network,** the headset part also sends the cameras' calibration and the headset's
  serial number, model and firmware.
- **To the internet,** it only asks GitHub for new versions, and downloads them. On the PC that's
  **Check for updates automatically** on the Updates page, on the Steam Frame **Automatic updates**
  on the headset's page. Both can be turned off.
- There's no account, no telemetry and no crash reporting. Logs and recordings stay in the PC's
  data folder until you share them.
- To wake base stations or put them to sleep, the PC talks to them over Bluetooth.

## Who can connect

The headset part answers **anyone on your local network**, without a password. That comes from
LHSync. Use it on a network you trust, not on public Wi-Fi.

| Port on the headset | What for |
| --- | --- |
| UDP 47281 | Finding the headset |
| TCP 47280 | The light spots, and what's listed above. It can also start the camera reader again, and on a Steam Frame ask it to install LighthouseSync's latest release |
| TCP 47282 (Steam Frame) | The PC's Updates page: the headset's version, checking for an update and installing it. Only for a PC that's connected to TCP 47280 |

Where the headset gets its updates from can only be changed on the headset itself.

## Downloads and updates

- Everything is downloaded from GitHub over HTTPS. The installers, the PC's dashboard and the headset
  check each download's SHA-256 before installing it.
- Every release file has a build provenance attestation. It proves that this repository's Release
  workflow built the file, and from which commit:

  ```sh
  gh attestation verify LighthouseSync-steamvr-2.0.1.zip --repo ronaldburns/LighthouseSync
  ```

- Releases are built only from `master`, on GitHub's runners, without caches. Every action is pinned
  to a commit, and Zig, Ninja and Frida are checked against hashes in the repository. Pull requests get no
  secrets and can't publish.
- If you change the update source to another repository, you trust its owner with your PC. A matching
  hash only shows that the download arrived whole.

## Supported versions

Only the [latest release](https://github.com/ronaldburns/LighthouseSync/releases/latest) gets fixes.

## Reporting a vulnerability

Please [report it privately](https://github.com/ronaldburns/LighthouseSync/security/advisories/new)
instead of in a public issue, so it can be fixed before everybody knows about it. For a problem that's in LHSync too, tell
[its authors](https://github.com/LHSync/LHSync) as well.
