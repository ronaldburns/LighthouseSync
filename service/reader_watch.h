// A headset part's camera reader can get stuck with one camera: the others go on sending frames, that one is silent. "R"
// asks lhsyncd to start the reader again. A camera counts once it has sent for kSettleS, and a stream may be stuck
// kResets times before it's left alone.
#pragma once
#include <map>

namespace lhsync {

class ReaderWatch {
 public:
  static constexpr double kSettleS = 60, kLiveS = 2, kSilentS = 10;  // s
  static constexpr int kResets = 3;

  // A new connection, or the part reads other cameras from now on.
  void Clear() {
    cams_.clear();
    resets_ = 0;
  }
  void Frame(int cam, double now) {
    auto it = cams_.find(cam);
    if (it == cams_.end() || (it->second.reset && now - it->second.last > kLiveS)) cams_[cam] = Cam{now, now, false};
    else it->second.last = now;
  }
  // The camera to start the reader again for, or -1. Called often.
  int Stuck(double now) {
    if (resets_ >= kResets) return -1;
    bool live = false;
    for (const auto &c : cams_) live |= now - c.second.last < kLiveS && now - c.second.first > kSettleS;
    if (!live) return -1;  // off, asleep or just back
    for (const auto &c : cams_)
      if (!c.second.reset && c.second.last - c.second.first > kSettleS && now - c.second.last > kSilentS) {
        resets_++;
        const int cam = c.first;
        for (auto &k : cams_) k.second = Cam{now, k.second.last, true};
        return cam;
      }
    return -1;
  }

 private:
  struct Cam {
    double first = 0, last = 0;
    bool reset = false;  // the reader was started again: it counts afresh from its next frame
  };
  std::map<int, Cam> cams_;
  int resets_ = 0;
};

}  // namespace lhsync
