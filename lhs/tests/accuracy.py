"""How far off the alignment is on a recording of your own room.

Fix a tracker to the headset so that it can't move on it at all, and walk around while Record session (on the
Diagnostics page) is on. The tracker then tells where the headset really was, without the cameras. What comes out is how
far off the alignment is at the headset. Whether the room is level doesn't show well there, so this doesn't tell.

  python lhs/tests/accuracy.py <recording>
  python lhs/tests/accuracy.py <recording> --replay <old> --replay <new>
  python lhs/tests/accuracy.py --self-test      checks this script on made-up data with a known answer

The recordings are in %LOCALAPPDATA%\\LHSync\\recordings. Ones from 1.28 and older, in %LOCALAPPDATA%\\QuestLHSync, need
--calib <camera calibration> too. That's on the headset: on a Steam Frame it's /persist/xrservice.json and
/persist/device_config.json, so give both files, in this order.
lhs/tests/run.py builds lhsync_replay.exe. To compare two versions of the alignment, build each and give both. Needs numpy
and scipy, which the tests themselves don't.
Recordings have your devices' serial numbers and your room in them: don't publish them.
"""
import argparse
import json
import subprocess
import sys
import tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
from scipy.optimize import least_squares
from scipy.spatial.transform import Rotation, Slerp

REPLAY = Path(__file__).resolve().parents[2] / "build" / "windows" / "bin" / "Release" / "lhsync_replay.exe"
FIXED = 0.03  # m: a tracker that moves more than this against the headset isn't fixed to it


class Headset:
    """Where the headset was, by its own tracking"""

    def __init__(self, rows):
        rows = np.array(sorted(rows))
        rows = rows[np.r_[True, np.diff(rows[:, 0]) > 1e-5]]
        matrices = rows[:, 1:].reshape(-1, 3, 4)
        self.t, self.p = rows[:, 0], matrices[:, :, 3]
        self.turn = Slerp(self.t, Rotation.from_matrix(matrices[:, :, :3]))

    def at(self, t):
        t = np.clip(t, self.t[0], self.t[-1])
        return self.turn(t), np.stack([np.interp(t, self.t, self.p[:, i]) for i in range(3)], 1)

    def known(self, t):
        """Whether there are poses close to these times"""
        i = np.clip(np.searchsorted(self.t, t), 1, len(self.t) - 1)
        return (t > self.t[0] + 0.2) & (t < self.t[-1] - 0.2) & (self.t[i] - self.t[i - 1] < 0.05)


def load(recording):
    """The headset's poses, and the places of every tracker and controller"""
    poses, devices = [], defaultdict(list)
    with open(recording, errors="replace") as f:
        for line in f:
            time, _, rest = line.partition(" ")
            kind, values = rest[:2], rest[2:].split()
            if kind == "P " and len(values) == 13 and values[0] == "0":  # up to 1.28: a matrix
                poses.append([int(time) / 1e9, *map(float, values[1:])])
            elif kind == "P " and len(values) == 7:  # a quaternion (w x y z) and a place
                w, x, y, z, *place = map(float, values)
                turn = Rotation.from_quat([x, y, z, w]).as_matrix()
                poses.append([int(time) / 1e9, *np.c_[turn, place].ravel()])
            elif kind == "B " and len(values) >= 4:
                devices[int(values[0])].append([int(time) / 1e9, *map(float, values[1:4])])
    if len(poses) < 100:
        sys.exit(f"{recording}: there are no headset poses in it")
    return Headset(poses), {k: np.array(v) for k, v in devices.items()}


def best_turn(a, b):
    """The rotation and shift that bring the points a onto b"""
    u, _, v = np.linalg.svd((a - a.mean(0)).T @ (b - b.mean(0)))
    r = v.T @ np.diag([1, 1, np.sign(np.linalg.det(v.T @ u.T))]) @ u.T
    return Rotation.from_matrix(r), b.mean(0) - r @ a.mean(0)


def fix(headset, seen):
    """Fits a tracker to a point on the headset. Gives the median misfit in m, when it was seen, where it was by the base
    stations, and where that is by the headset's tracking"""
    seen = seen[headset.known(seen[:, 0])]
    if len(seen) < 100:
        return None

    def on_headset(x):
        turn, place = headset.at(seen[:, 0] + x[9])
        return place + turn.apply(x[6:9])

    def misfit(x):
        return (on_headset(x) - Rotation.from_rotvec(x[:3]).apply(seen[:, 1:]) - x[3:6]).ravel()

    turn, shift = best_turn(seen[:, 1:], headset.at(seen[:, 0])[1])
    x = least_squares(misfit, np.r_[turn.as_rotvec(), shift, 0, 0, 0, 0], loss="soft_l1", f_scale=0.01,
                      x_scale=np.r_[np.ones(9), 0.01]).x
    return np.median(np.linalg.norm(misfit(x).reshape(-1, 3), axis=1)), seen[:, 0], seen[:, 1:], on_headset(x)


def measure(truth, transforms):
    """transforms: rows of time (s), rotation (w x y z) and shift, as lhsync_replay --xf writes them"""
    _, t, places, wanted = truth
    if len(transforms) < 2:
        return None
    at, turns, shifts = transforms[:, 0], Rotation.from_quat(transforms[:, [2, 3, 4, 1]]), transforms[:, 5:8]
    i = np.searchsorted(at, t) - 1
    aligned = (i >= 0) & (t - at[np.maximum(i, 0)] < 1)
    if not aligned.any():
        return None
    i = i[aligned]
    off = np.linalg.norm(turns[i].apply(places[aligned]) + shifts[i] - wanted[aligned], axis=1)
    return {"first": at[0] - t[0], "share": aligned.mean(), "median": np.median(off), "most": np.percentile(off, 95),
            "worst": off.max()}


def calibration(files):
    """As the headset sends it: a Steam Frame's two files are parts of one"""
    if not files:
        return ""  # recordings since 2.0.1 have it in them
    if len(files) == 1:
        return Path(files[0]).read_text(encoding="utf-8")
    parts = [json.loads(Path(f).read_text(encoding="utf-8")) for f in files]
    return json.dumps({"kind": "steam_frame", "xrservice": parts[0], "device_config": parts[1]})


def replay(exe, recording, calib_text, runs=1):
    """The transforms the alignment gives on this recording: starting without anything saved, or with what the runs before
    saved"""
    with tempfile.TemporaryDirectory() as folder:
        calib = Path(folder) / "calibration.json"
        calib.write_text(calib_text, encoding="utf-8")
        out = Path(folder) / "transforms.txt"
        for _ in range(runs):
            r = subprocess.run([str(exe), str(recording), *(["--legacy-calib", str(calib)] if calib_text else []), "--dir",
                                folder, "--learn-timing", "--xf", str(out)], capture_output=True, text=True, errors="replace",
                               creationflags=getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0))
            if r.returncode:
                sys.exit(f"{exe} failed: {r.stderr.strip()}")
        rows = [[float(v) for v in line.split()] for line in out.read_text().splitlines()]
    rows = np.array(rows).reshape(-1, 8)
    rows[:, 0] /= 1e9
    return rows


def find_truth(headset, devices):
    fits = [f for f in (fix(headset, seen) for seen in devices.values()) if f]
    best = min(fits, key=lambda f: f[0], default=None)
    if not best or best[0] > FIXED:
        sys.exit("no tracker in this recording is fixed to the headset"
                 + (f" (the closest one moves by {best[0] * 100:.0f} cm)" if best else ""))
    return best


def self_test():
    """Four minutes of walking with a tracker on the headset, whose space drifts by 3 cm, and an alignment that's 2 cm and
    0.3 degrees off"""
    random = np.random.default_rng(3)
    t = np.arange(0, 240, 0.004)

    def wave(period, size):
        return sum(size / 4 * np.sin(2 * np.pi * (t / (period * (i + 1.3)) + random.random())) for i in range(4))

    places = np.stack([wave(9, 2.4), 1.6 + wave(11, 0.4), wave(8, 2.4)], 1)
    turns = Rotation.from_euler("yxz", np.stack([wave(7, 5), wave(6, 1.6), wave(9, 0.8)], 1))
    mount, true_turn = [0.03, 0.14, 0.05], Rotation.from_euler("yxz", [1.1, 0.05, -0.03])
    shift = np.array([0.7, 0.2, -1.1]) + np.outer(t / t[-1], [0.03, 0, 0])

    rows = [[1000 + time, *np.c_[m, p].ravel()] for time, m, p in zip(t, turns.as_matrix(), places)]
    some = np.arange(0, len(t), 25)
    worn = places[some] + turns[some].apply(mount) + random.normal(0, 0.002, (len(some), 3))
    held = places[some] + np.c_[0.3 * np.sin(t[some]), np.full(len(some), -0.8), np.full(len(some), 0.3)]
    devices = {k: np.c_[1000 + t[some], true_turn.inv().apply(p - shift[some])] for k, p in ((5, worn), (6, held))}
    truth = find_truth(Headset(rows), devices)

    bend, from_start = Rotation.from_euler("y", 0.3, degrees=True), np.arange(2500, len(t), 60)
    wrong = [[1000 + t[i], *(bend * true_turn).as_quat()[[3, 0, 1, 2]], *(bend.apply(shift[i]) + [0.02, 0, 0])]
             for i in from_start]
    got = measure(truth, np.array(wrong))
    off = np.linalg.norm(bend.apply(worn) + [0.02, 0, 0] - worn, axis=1)[t[some] > 10]

    checks = [("the worn tracker is found, not the held one", truth[0] < 0.02),
              (f"the median: {got['median'] * 100:.2f} cm, really {np.median(off) * 100:.2f}",
               abs(got["median"] - np.median(off)) < 0.003),
              (f"95%: {got['most'] * 100:.2f} cm, really {np.percentile(off, 95) * 100:.2f}",
               abs(got["most"] - np.percentile(off, 95)) < 0.005),
              (f"aligned after {got['first']:.1f} s, really 10", abs(got["first"] - 10) < 0.5)]
    for what, ok in checks:
        print("ok    " if ok else "FAILED", what)
    return 0 if all(ok for _, ok in checks) else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("recording", nargs="?")
    parser.add_argument("--calib", nargs="+", help="the headset's camera calibration: one file, or a Steam Frame's two. Only for recordings from 1.28 and older")
    parser.add_argument("--replay", action="append", help="an lhsync_replay.exe; more than one to compare them")
    parser.add_argument("--again", action="store_true", help="start from the alignment and timing a first run saved")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    if not args.recording:
        parser.error("a recording is needed")
    if args.calib and len(args.calib) > 2:
        parser.error("--calib takes one file or two")
    replays = [Path(p).resolve() for p in args.replay or [REPLAY]]
    for exe in replays:
        if not exe.exists():
            sys.exit(f"{exe} isn't there. python lhs/tests/run.py --list builds it")
    with ThreadPoolExecutor() as pool:
        runs = [pool.submit(replay, exe, args.recording, calibration(args.calib), 2 if args.again else 1) for exe in replays]
        headset, devices = load(args.recording)
        truth = find_truth(headset, devices)
        print(f"{headset.t[-1] - headset.t[0]:.0f} s of walking; the tracker on the headset fits it to {truth[0] * 1000:.0f} mm\n")
        for exe, run in zip(replays, runs):
            got = measure(truth, run.result())
            print(exe)
            print("  never aligned" if not got else
                  f"  first aligned after {got['first']:.0f} s, aligned {got['share'] * 100:.0f}% of the time\n"
                  f"  off at the headset by {got['median'] * 100:.1f} cm (median), {got['most'] * 100:.1f} cm or less 95% of "
                  f"the time, {got['worst'] * 100:.1f} cm at worst")
    return 0


if __name__ == "__main__":
    sys.exit(main())
