// Thresholds of the head pose history (core/track/pose_history.h).
#pragma once

namespace lhsync {

constexpr int kPosesKept = 1 << 17;  // head poses in the ring.
constexpr double kBreakSettle = 0.2;   // s. A jump of the pose stream is decided this long after it.
constexpr double kBreakSpan = 0.12;    // s. Head motion is measured this long before and after a jump.
constexpr double kBreakSlack = 0.05;   // s. A pose back near one of this long before a jump makes it a glitch.
constexpr double kBreakStall = 0.05;   // s. A gap between poses longer than this before a jump is a stall.
constexpr double kBreakBefore = 0.15;  // s. Stalls are looked for this long before a jump.

// A shift of the headset space in a steady stream: a step kShiftFar or kShiftTurn off what the kShiftPoses steps either
// side of it say, and kShiftNoise times what they miss each other by, with no step over kShiftStep. (A Steam Frame
// recording of 26000 poses, walking and turning fast: the most any step was off is 0.5 mm and 0.45 deg.)
constexpr int kShiftPoses = 6;
constexpr double kShiftFar = 0.005;  // m
constexpr double kShiftTurn = 0.4;   // deg
constexpr double kShiftNoise = 8;
constexpr double kShiftStep = 0.03;  // s

}  // namespace lhsync
