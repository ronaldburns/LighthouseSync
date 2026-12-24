"""Builds the Steam Frame's panel: build/panel/lighthousesync-panel (lhs/panel, with the dashboard's pages code from
lhs/dashboard and Dear ImGui). lhs/package.py adds it to the Frame package.

Compilers: c++ on an arm64 Linux, else Zig cross-compiling against the glibc of LHSync's headset parts (the ZIG
environment variable, PATH, or the Python module ziglang). lhs/stamp.py's lhs/common/lhs_build.h gives it the version.

  python lhs/build_panel.py
"""
import importlib.util
import os
import platform
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GLIBC = "2.31"  # as cmake/toolchains/linux-arm64.cmake
BUILD = os.path.join(ROOT, "build", "panel")
OUT = os.path.join(BUILD, "lighthousesync-panel")
SOURCES = [os.path.join("lhs", "panel", f) for f in ("panel_main.cpp", "panel_ui.cpp", "vk.cpp", "openvr_shim.cpp")] + \
          [os.path.join("lhs", "dashboard", f) for f in ("theme.cpp", "swr.cpp", "icon.cpp")] + \
          [os.path.join("third_party", "imgui", f) for f in ("imgui.cpp", "imgui_draw.cpp", "imgui_tables.cpp",
                                                              "imgui_widgets.cpp")]
INCLUDES = ["lhs/common", "lhs/dashboard", "third_party/imgui", "third_party/openvr/headers", "third_party/vulkan/include"]
FLAGS = ["-std=c++20", "-O2", "-Wall", "-DNDEBUG", "-DIMGUI_DISABLE_DEMO_WINDOWS", "-DIMGUI_DISABLE_DEBUG_TOOLS",
         "-ffunction-sections", "-fdata-sections"]


def compiler():
    if platform.system() == "Linux" and platform.machine() in ("aarch64", "arm64"):
        return ["c++"]
    zig = os.environ.get("ZIG") or shutil.which("zig")
    if zig:
        zig = [zig]
    elif importlib.util.find_spec("ziglang"):
        zig = [sys.executable, "-m", "ziglang"]
    else:
        sys.exit("not an arm64 Linux: install Zig (https://ziglang.org) to cross-compile, or build this on the Frame")
    return [*zig, "c++", "-target", f"aarch64-linux-gnu.{GLIBC}"]


def main():
    cxx = compiler()
    os.makedirs(BUILD, exist_ok=True)
    inc = [f"-I{os.path.join(ROOT, i)}" for i in INCLUDES]

    def compile_one(src):
        obj = os.path.join(BUILD, os.path.splitext(os.path.basename(src))[0] + ".o")
        r = subprocess.run([*cxx, *FLAGS, *inc, "-c", os.path.join(ROOT, src), "-o", obj], capture_output=True, text=True)
        return src, obj, r

    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(compile_one, SOURCES))
    failed = False
    for src, _, r in results:
        if r.stdout or r.stderr:
            print(f"{src}:\n{r.stdout}{r.stderr}", end="")
        failed |= r.returncode != 0
    if failed:
        sys.exit("the panel didn't compile")
    subprocess.run([*cxx, *[obj for _, obj, _ in results], "-Wl,--gc-sections", "-ldl", "-pthread", "-s", "-o", OUT],
                   check=True)
    print(f"built {OUT} ({os.path.getsize(OUT) / 1e3:.0f} KB)")
    return OUT


if __name__ == "__main__":
    main()
