// What LighthouseSync 1.28 and older knew about each headset: how old its camera pictures are when they arrive, which can
// take many sessions to learn, and where it last saw each base station. LHSync keeps its data in another folder, next to
// the old one, and starts from nothing. This brings the two over, once for each headset. The old files stay.
#pragma once
#include <filesystem>
#include <string>

#include "core/engine/headset_state.h"
#include "core/util/device_id.h"
#include "core/util/files.h"
#include "core/util/json.h"

namespace lhs {

// data_dir: LHSync's. Gives how many headsets came along
inline int TakeOldHeadsets(const std::string &data_dir) {
  namespace fs = std::filesystem;
  const fs::path folder = fs::u8path(data_dir), old = folder.parent_path() / "QuestLHSync" / "headsets";
  std::error_code ec;
  int taken = 0;
  for (const auto &headset : fs::directory_iterator(old, ec)) {  // the folder's name is made the same way in both
    const fs::path to = folder / "headsets" / headset.path().filename() / "state.json";
    std::string text;
    lhsync::JVal was;
    if (fs::exists(to, ec) || !lhsync::ReadFile((headset.path() / "state.json").u8string(), text) || !lhsync::JParse(text, was)) continue;
    lhsync::HeadsetState now;
    if (const lhsync::JVal *stations = was.get("quest_stations"))
      for (const auto &s : stations->o)
        if (const auto p = s.second.nums(); p.size() >= 3) now.stations[lhsync::DeviceId(s.first)] = {p[0], p[1], p[2]};
    if (const lhsync::JVal *timing = was.get("pose_timing"))
      for (const auto &t : timing->o)
        if (t.second.t == lhsync::JVal::Num) now.pose_delay_s[t.first] = t.second.n;
    if (!now.stations.empty() || !now.pose_delay_s.empty()) taken += lhsync::SaveHeadsetState(to.u8string(), now, false);
  }
  return taken;
}

}  // namespace lhs
