# Third-party notices for LighthouseSync's additions

These come on top of `THIRD_PARTY_NOTICES.md`, which covers what LighthouseSync shares with LHSync. Of
those, the release packages have OpenVR's `openvr_api.dll` and Frida. doctest, PlutoVG, SDL, the OpenXR and Monado headers
and what's fetched for LHSync's installers aren't in them. Release
packages have the full text of every license named in either file in their `licenses` folder.

## LHSync and QuestLHSync

LighthouseSync is built on LHSync 2.0, and was built on QuestLHSync before. Copyright (c) 2026 CreoleVR. Licensed under
the MIT License; the complete text is in `LICENSE`.

Source: https://github.com/LHSync/LHSync and https://github.com/CreoleVR/QuestLHSync

## Dear ImGui 1.92.9b

The dashboard (`QuestLHSync.exe`) and the headset panel (`lighthousesync-panel`) are built with Dear ImGui, unmodified
from tag `v1.92.9b`, in `third_party/imgui`.

Copyright (c) 2014-2026 Omar Cornut. Licensed under the MIT License; the complete text is in
`third_party/imgui/LICENSE.txt`.

Dear ImGui has two fonts built in, ProggyClean (Copyright (c) 2004, 2005 Tristan Grimmer) and ProggyForever (Copyright (c)
2026 Disco Hello, Copyright (c) 2019, 2023 Tristan Grimmer), both under the MIT License; see
`third_party/imgui/PROGGY.txt`. Its copies of stb_rect_pack, stb_textedit and stb_truetype are by Sean Barrett, under the
MIT License or in the public domain.

Source: https://github.com/ocornut/imgui

## LHS Sans and LHS Mono (modified IBM Plex)

The dashboard and the headset panel have "LHS Sans" (Regular, Medium, SemiBold) and "LHS Mono" (Regular) built in, from
`third_party/fonts`. They are IBM Plex Sans and IBM Plex Mono cut down to Latin characters and renamed, and they stay
under the same license.

Copyright (c) 2017 IBM Corp. with Reserved Font Name "Plex". Licensed under the SIL Open Font License, Version 1.1;
the complete text is in `third_party/fonts/OFL.txt`.

Source: https://github.com/IBM/plex

## Vulkan-Headers 1.4.309

The headset panel is built against the Vulkan headers from KhronosGroup/Vulkan-Headers tag `v1.4.309`, unmodified, in
`third_party/vulkan/include`. It loads the headset's own Vulkan library when it runs.

Copyright (c) 2015-2025 The Khronos Group Inc. Licensed under the Apache License 2.0; the complete text is in
`third_party/vulkan/LICENSE`.

Source: https://github.com/KhronosGroup/Vulkan-Headers

## OpenHouse

`lhs/common/openhouse_room.h` is a copy of OpenHouse's `include/lh/room_shm.h`, which describes how it shares the
positions of the base stations.

Copyright (c) 2026 YusufOzmen01. Licensed under the MIT License; the complete text is in `third_party/openhouse/LICENSE`.

Source: https://github.com/YusufOzmen01/openhouse

## Frida 17.10.0

The Quest and Pico modules ship `frida-inject` unmodified (see `THIRD_PARTY_NOTICES.md`). The complete text of its license, the
wxWindows Library Licence 3.1, is in `third_party/frida/COPYING`.

Source of this version: https://github.com/frida/frida/tree/17.10.0

## libsurvive

No code from libsurvive is in LighthouseSync. How a receiver's reports are laid out (LHSync's `core/gravity`) was
learned from its `driver_vive.c`. Thanks to Charles Lohr, J. David Berger, Michael W. Turvey and its other authors.

Source: https://github.com/cntools/libsurvive

## musl

The Pico module's `lhsyncd` is linked with [musl](https://musl.libc.org), as it comes with Zig. It's under the MIT license.
The complete text, with everyone who holds a copyright, is in `third_party/musl/COPYRIGHT`.
