// Headset modules: rig parsers and manifests.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/util/headset_manifest.h"
#include "core/util/json.h"

namespace lhsync {

struct CameraRig;

struct RigTraits {
  bool exact_time = false;              // frame times are exposure times
  std::vector<double> grid_periods_s;   // s, periods the short-frame grid can have; empty: learned
  bool dim_dots = false;                // spots under the bright threshold always count
  int blob_px_max = 400;                // px, larger blobs are not spots
  bool every_frame = false;             // every short frame comes with all its spots: lamps are told by how often they are lit
  bool steady_poses = false;            // the head poses come at a steady rate: a jump of a few mm shows in them
};

struct RigParser {
  const char *id;  // the directory name
  bool (*accepts)(const JVal &payload);
  bool (*parse)(const JVal &payload, CameraRig &rig, RigTraits &traits, std::string *error);
};

// The rig parsers in directory-name order; *count entries, then nullptr.
const RigParser *const *RigParsers(size_t *count);

}  // namespace lhsync
