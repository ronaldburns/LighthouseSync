// LighthouseSync dashboard: a device's model straight from the files of an installed SteamVR, for --preview. With SteamVR
// running it comes from SteamVR itself (steamvr_models.h).
#pragma once
#include "shapes.h"

namespace lhs {

// name: as SteamVR's Prop_RenderModelName_String has it, "{htc}vr_tracker_vive_3_0". Null when there's no such model
room::MeshPtr LoadModelFiles(const std::string &name);

}  // namespace lhs
