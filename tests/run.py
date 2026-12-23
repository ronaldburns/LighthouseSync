"""Builds the tests and runs them, as many at a time as the PC has cores for.

  python tests/run.py                       everything
  python tests/run.py driver recording      the ones whose names have one of these in them
  python tests/run.py --list                their names
  python tests/run.py -v poses              with everything they print

SteamVR, the dashboard and OpenHouse can keep running: the tests use none of them, and don't touch them. What each test
printed is in build/tests/logs. Exits with 1 if a test fails.
"""
import argparse
import os
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "tests"
EXE = OUT / "lhs_tests.exe"
TIMEOUT = 300  # s, for one test
# tests that aren't in lhs_tests.exe
SCRIPTS = {"reader/buffers": ["node", str(ROOT / "tests" / "reader_buffers.js")],
           "installer/steam-frame": [sys.executable, str(ROOT / "tests" / "frame_installer_test.py")]}
LOW = subprocess.BELOW_NORMAL_PRIORITY_CLASS  # so a PC that's in use stays usable


def newest(folders):
    return max(f.stat().st_mtime for d in folders for f in (ROOT / d).rglob("*") if f.is_file())


def build():
    if EXE.exists() and EXE.stat().st_mtime > newest(["src", "tests", "magisk/src", "third_party/minhook", "third_party/openvr"]):
        return True
    started = time.time()
    print("building ...", flush=True)
    EXE.unlink(missing_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)

    def part(name):
        r = subprocess.run(["cmd", "/c", str(ROOT / "tests" / "build.bat"), name], capture_output=True, text=True,
                           errors="replace", creationflags=LOW)
        return r.returncode, r.stdout + r.stderr

    with ThreadPoolExecutor() as pool:
        results = list(pool.map(part, ["alignment", "driver", "dashboard", "tests"]))
    if not any(code for code, _ in results):
        results.append(part("link"))
    for code, text in results:
        lines = [line for line in text.splitlines() if code or "warning" in line]
        if lines:
            print("\n".join(lines))
    if any(code for code, _ in results):
        return False
    print(f"built in {time.time() - started:.0f} s", flush=True)
    return True


def run(name):
    folder = OUT / "data" / name.replace("/", "-")
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    started = time.time()
    try:
        r = subprocess.run(SCRIPTS.get(name) or [str(EXE), name, str(folder)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                           errors="replace", timeout=TIMEOUT, creationflags=LOW)
        code, text = r.returncode, r.stdout
    except subprocess.TimeoutExpired as e:
        code, text = -1, (e.stdout or b"").decode(errors="replace") + f"\nFAILED still running after {TIMEOUT} s\n"
    if code not in (0, 1, -1):
        text += f"\nFAILED it crashed ({code & 0xFFFFFFFF:#x})\n"
    log = OUT / "logs" / (name.replace("/", "-") + ".txt")
    log.parent.mkdir(exist_ok=True)
    log.write_text(text, encoding="utf-8")
    return name, code == 0, text, time.time() - started


def lines(text, *tags):
    return [line for line in text.splitlines() if line.split(" ", 1)[0] in tags]


def summary(results):
    """The table on GitHub's page of the run"""
    rows = ["| Test | | Time |", "| --- | --- | --- |"]
    for name, ok, text, secs in sorted(results):
        notes = "".join(f"<br>{line}" for line in lines(text, "FAILED", "limit", "works"))
        rows.append(f"| `{name}` | {'passed' if ok else '**failed**'}{notes} | {secs:.0f} s |")
    return "\n".join(rows) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("-v", "--verbose", action="store_true")
    parser.add_argument("-j", "--jobs", type=int, default=max(2, (os.cpu_count() or 4) * 3 // 4))
    args = parser.parse_args()
    if not build():
        return 1
    names = subprocess.run([str(EXE), "--list"], capture_output=True, text=True, check=True).stdout.split()
    for name, command in SCRIPTS.items():
        if shutil.which(command[0]):
            names.append(name)
        else:
            print(f"{command[0]} isn't installed, so {name} is left out")
    names = [n for n in names if not args.names or any(part in n for part in args.names)]
    if args.list or not names:
        print("\n".join(names) or "no test has a name like that")
        return 0 if names else 1
    # the ones in real time first: they take the longest
    names.sort(key=lambda n: not n.startswith("poses/"))
    started, results = time.time(), []
    with ThreadPoolExecutor(args.jobs) as pool:
        for job in as_completed([pool.submit(run, n) for n in names]):
            results.append(job.result())
            name, ok, text, secs = results[-1]
            print(f"{'passed' if ok else 'FAILED'}  {name}  ({secs:.0f} s)", flush=True)
            shown = text.splitlines() if args.verbose else lines(text, "FAILED", "limit", "works")
            for line in shown:
                print("        " + line, flush=True)
    failed = [r for r in results if not r[1]]
    limits = sum(len(lines(r[2], "limit")) for r in results)
    print(f"\n{len(results) - len(failed)} of {len(results)} tests passed in {time.time() - started:.0f} s"
          + (f", with {limits} known limits" if limits else ""))
    if page := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(page, "a", encoding="utf-8") as f:
            f.write(summary(results))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
