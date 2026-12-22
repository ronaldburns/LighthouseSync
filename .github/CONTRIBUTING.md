# Contributing

Thanks for wanting to help. Small fixes are welcome as pull requests right away. For something bigger, please
[open an issue](https://github.com/ronaldburns/LighthouseSync/issues/new/choose) before you build it.

## Where it belongs

LighthouseSync is a fork of [QuestLHSync](https://github.com/CreoleVR/QuestLHSync), and it takes over its updates.

- A bug that QuestLHSync has too is best fixed there, so everybody gets it.
- The dashboard, the Devices and Cameras pages, OpenHouse, base station power, the installers and the updates are
  LighthouseSync's own.

Please don't report LighthouseSync's problems to CreoleVR.

## Before you open a pull request

- Say what was wrong or missing, and how you checked that it works now.
- For a change to the alignment, compare it with the version before on the same recording. See
  [testing](../docs/development.md#testing).
- For a change to the dashboard, add a picture of the page. `QuestLHSync.exe --preview` makes them.
- Add a line to the newest part of [CHANGELOG.md](../CHANGELOG.md) that says what changes for the people using it.
- Don't include recordings, logs or pictures with real serial numbers.
- Camera pictures stay on the headset. Changes that send them anywhere won't be merged.
- If you add something from others, add its license to `third_party` and to
  [lhs/THIRD_PARTY_NOTICES.md](../lhs/THIRD_PARTY_NOTICES.md).

How to build, how releases are made and how to run your own fork is in [development](../docs/development.md). What you
contribute is under this repository's [MIT license](../LICENSE).

## Reporting a problem

[Troubleshooting](../docs/troubleshooting.md) has what to try first, and what helps to find a problem. Then
[open an issue](https://github.com/ronaldburns/LighthouseSync/issues/new/choose). Security problems go
[through a private report](SECURITY.md#reporting-a-vulnerability) instead.
