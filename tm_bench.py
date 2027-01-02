#!/usr/bin/env python3
"""Build, flash and log Thread-Metric on a Pico 2 (RISC-V) for several -O levels.

Install:  pip install pyserial openpyxl
Example:  python tm_bench.py --port COM3
          python tm_bench.py --port COM3 --levels O2 --runs 1

Every run is appended to bench_results/data.csv, and bench_results/results.xlsx
is rebuilt from that file (upload it to Google Sheets).
"""
import argparse, csv, datetime, json, os, re, shutil, subprocess, sys, time
from pathlib import Path

import serial
from openpyxl import Workbook
from openpyxl.styles import Alignment, Font, PatternFill

APP = "pico2_freertos_app"
FIELDS = ["session", "run", "level", "test", "total", "status", "duration",
          "core", "compiler"]
KEEP = ["PICO_BOARD", "PICO_SDK_PATH", "FREERTOS_KERNEL_PATH", "PICO_TOOLCHAIN_PATH"]
HEADER = re.compile(r"Thread-Metric (.+?) Test\s*\*+\s*Relative Time:\s*(\d+)")
TOTAL = re.compile(r"Time Period Total:\s*(\d+)")
ERROR = re.compile(r"\bERROR\b|\*\*\* ?PANIC|HardFault", re.I)


def find_pico_tools():
    """Find the tools installed by the Raspberry Pi Pico VS Code extension."""
    root = Path.home() / ".pico-sdk"
    exe = ".exe" if os.name == "nt" else ""
    dirs, scripts = [], None
    for name in ("cmake", "ninja", "arm-none-eabi-gcc", "openocd", "picotool"):
        hits = sorted(root.glob(
            f"{'toolchain' if name == 'arm-none-eabi-gcc' else name}/**/{name}{exe}"))
        if hits:
            dirs.append(str(hits[-1].parent))
            if name == "openocd":
                found = sorted((root / "openocd").glob("**/target/rp2350-riscv.cfg"))
                scripts = str(found[-1].parents[1]) if found else None
    # Tools already on PATH win over the extension's copies
    os.environ["PATH"] = os.pathsep.join([os.environ["PATH"], *dirs])
    return scripts


def run(cmd, log):
    with open(log, "a", encoding="utf-8") as f:
        f.write("\n$ " + " ".join(map(str, cmd)) + "\n")
        f.flush()
        if subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT).returncode:
            raise RuntimeError(f"{Path(cmd[0]).name} failed, see {log}")


def read_cache(bdir):
    path = bdir / "CMakeCache.txt"
    if not path.exists():
        return {}
    return dict(re.findall(r"^([A-Za-z_]\w*):\w+=(.*)$", path.read_text(), re.M))


def build(args, level, log):
    bdir = args.project / f"build-{level}"
    shutil.rmtree(bdir, ignore_errors=True)  # no stale objects or cache
    # Reuse the settings of your normal build/ folder (SDK, toolchain, board)
    old = read_cache(args.project / "build")
    defs = {k: old[k] for k in KEEP if old.get(k)}
    compiler = old.get("CMAKE_C_COMPILER", "")
    if "riscv" in Path(compiler).name and "PICO_TOOLCHAIN_PATH" not in defs:
        defs["PICO_TOOLCHAIN_PATH"] = Path(compiler).parents[1].as_posix()
    run(["cmake", "-S", args.project, "-B", bdir, "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release",
         "-DPICO_PLATFORM=rp2350-riscv",
         *[f"-D{k}={v}" for k, v in defs.items()],
         "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
         f"-DTM_OPT_LEVEL={level}",
         f"-DTM_TEST_OPT_LEVEL={args.test_opt}",
         f"-DTM_TEST_DURATION={args.duration}",
         *args.cmake_arg], log)
    run(["cmake", "--build", bdir], log)

    # Make sure the kernel and everything else got their own -O level
    entries = json.loads((bdir / "compile_commands.json").read_text())
    files = [Path(e["file"]).as_posix() for e in entries]
    kernel = next((f[:-len("tasks.c")] for f in files if f.endswith("/tasks.c")), None)
    if not kernel:
        raise RuntimeError("FreeRTOS tasks.c not found in compile_commands.json")
    for name, entry in zip(files, entries):
        command = entry.get("command") or " ".join(entry["arguments"])
        used = re.findall(r"(?<!\S)-O\S*", command)
        in_kernel = (name.startswith(kernel)
                     or name.endswith("/tm_porting_layer_freertos.c"))
        want = f"-{level if in_kernel else args.test_opt}"
        if name.endswith(".c") and (not used or used[-1] != want):
            raise RuntimeError(f"{name} not built with {want}, check CMakeLists.txt")

    elf = bdir / f"{APP}.elf"
    sizes = [None] * 3
    gcc = read_cache(bdir).get("CMAKE_C_COMPILER", "")
    tool = re.sub(r"gcc(\.exe)?$", r"size\1", gcc)
    if tool != gcc:
        out = subprocess.run([tool, elf], capture_output=True, text=True)
        if out.returncode == 0:
            sizes = [int(n) for n in out.stdout.split("\n")[1].split()[:3]]
    return elf, sizes


def flash(args, elf, port, log):
    if args.flash == "openocd":
        base = ["openocd"]
        if args.openocd_scripts:
            base += ["-s", args.openocd_scripts]
        base += ["-f", "interface/cmsis-dap.cfg", "-f", "target/rp2350-riscv.cfg",
                 "-c", "adapter speed 5000"]
        # Program first, clear old serial data, then start the new firmware
        run(base + ["-c", f"program {{{elf.as_posix()}}} verify; shutdown"], log)
        port.reset_input_buffer()
        # Zero watchdog scratch[0] (main.c's test index) so we start at test 1
        run(base + ["-c", "init; reset halt; mww 0x400d800c 0; reset run; shutdown"], log)
    else:
        input("  Hold BOOTSEL while replugging the Pico, then press Enter...")
        port.reset_input_buffer()
        run(["picotool", "load", "-v", "-x", elf.with_suffix(".uf2")], log)


def capture(args, port, raw_log):
    """Read one pass through all tests. Returns rows and the banner info."""
    rows, info = [], {"core": "", "compiler": ""}
    test, bad = None, ""
    idle_limit = args.duration * 2 + 30
    start = last = time.time()
    max_time = args.tests * args.duration * 1.5 + 120
    with open(raw_log, "w", encoding="utf-8") as f:
        while True:
            line = port.readline().decode("utf-8", "replace").strip()
            now = time.time()
            if now - last > idle_limit or now - start > max_time:
                print("  Board went quiet or took too long, moving on")
                break
            if not line:
                continue
            last = now
            f.write(line + "\n")
            f.flush()
            print("  |", line)
            if m := re.match(r"Core: (.+?) Optimization:", line):
                info["core"] = m[1]
            if m := re.match(r"Compiler: (.+)", line):
                info["compiler"] = m[1]
            if m := HEADER.search(line):
                test, bad = m[1].strip(), ""
            if ERROR.search(line):
                bad = line
            if (m := TOTAL.search(line)) and test:
                rows.append({"test": test, "total": int(m[1]), "status": bad or "OK"})
                test, bad = None, ""
            # Wait for this line: the last watchdog reboot happens after the last result
            if "all Thread-Metric tests done" in line:
                break
    return rows, info


def style(ws):
    ws.freeze_panes = "B2"
    for row in ws.iter_rows():
        for c in row:
            c.font = Font(name="Arial", bold=c.row == 1)
            if c.row == 1:
                c.fill = PatternFill("solid", fgColor="D9E1F2")
            if isinstance(c.value, int) or str(c.value).startswith("="):
                c.number_format = "#,##0"
    for col in ws.columns:
        width = max((len(str(c.value or "")) for c in col
                     if not str(c.value).startswith("=")), default=10)
        ws.column_dimensions[col[0].column_letter].width = min(max(width + 2, 12), 50)


def save_excel(path, data, sizes):
    """One sheet per level (Run 1..N, Average), a Summary, and all raw data."""
    wb = Workbook()
    summary = wb.active
    summary.title = "Summary"
    # Only average runs with the same duration, core and test level as the newest
    def setup(d):
        return str(d["duration"]), d["core"], d["compiler"]
    good = [d for d in data if setup(d) == setup(data[-1])]
    levels = list(dict.fromkeys(d["level"] for d in good))
    tests = list(dict.fromkeys(d["test"] for d in good))
    summary.append(["Test (average total)", *levels])
    for t in tests:
        summary.append([t])

    for j, level in enumerate(levels, start=2):
        mine = [d for d in good if d["level"] == level]
        ids = list(dict.fromkeys((d["session"], str(d["run"])) for d in mine))
        values = {(d["session"], str(d["run"]), d["test"]): int(d["total"])
                  for d in mine if d["status"] == "OK"}
        ws = wb.create_sheet(level)
        ws.append(["Test", *[f"Run {i}" for i in range(1, len(ids) + 1)], "Average"])
        last = ws.cell(1, len(ids) + 1).column_letter
        for i, t in enumerate(tests, start=2):
            ws.append([t, *[values.get((*key, t)) for key in ids],
                       f'=IFERROR(AVERAGE(B{i}:{last}{i}),"-")'])
            summary.cell(i, j, f"='{level}'!{ws.cell(i, len(ids) + 2).coordinate}")

    raw = wb.create_sheet("Data")
    raw.append(FIELDS)
    for d in data:
        raw.append([int(d[k]) if k in ("run", "total", "duration") else d[k]
                    for k in FIELDS])
    sz = wb.create_sheet("Size")
    sz.append(["Level", "text (B)", "data (B)", "bss (B)"])
    for level, nums in sizes.items():
        sz.append([level, *nums])
    for ws in wb.worksheets:
        style(ws)
    try:
        wb.save(path)
    except PermissionError:
        alt = path.with_stem(f"{path.stem}_{int(time.time())}")
        wb.save(alt)
        print(f"  {path.name} is locked, saved to {alt.name}")


def main():
    scripts = find_pico_tools()
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", required=True, help="UART port, e.g. COM3")
    p.add_argument("--project", type=Path, default=Path("."), help="folder with the top-level CMakeLists.txt")
    p.add_argument("--levels", nargs="+", default=["O0", "O2", "O3", "Os", "Og"])
    p.add_argument("--test-opt", default="O0", help="level for everything except the kernel")
    p.add_argument("--runs", type=int, default=3, help="times to repeat every level")
    p.add_argument("--duration", type=int, default=30, help="seconds per test")
    p.add_argument("--tests", type=int, default=8)
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--flash", choices=["openocd", "picotool"], default="openocd")
    p.add_argument("--openocd-scripts", default=scripts)
    p.add_argument("--cmake-arg", action="append", default=[], help="extra -D..., repeatable")
    args = p.parse_args()
    args.project = args.project.resolve()

    base = args.project / "bench_results"
    session = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    logs = base / session
    logs.mkdir(parents=True)
    store = base / "data.csv"
    data = []
    if store.exists():
        with open(store, newline="", encoding="utf-8") as f:
            data = list(csv.DictReader(f))

    # Build everything first, so build errors show up right away
    elfs, sizes = {}, {}
    for level in args.levels:
        print(f"Building {level}...")
        try:
            elfs[level], sizes[level] = build(args, level, logs / f"{level}_build.log")
        except (RuntimeError, OSError) as e:
            print("  " + str(e))

    with serial.Serial(args.port, args.baud, timeout=1) as port:
        for n in range(1, args.runs + 1):
            for level, elf in elfs.items():
                print(f"\n=== run {n}/{args.runs}, {level} ===")
                try:
                    flash(args, elf, port, logs / f"{level}_flash.log")
                    rows, info = capture(args, port, logs / f"{level}_run{n}_serial.log")
                except (RuntimeError, OSError) as e:
                    print("  " + str(e))
                    continue
                if len(rows) < args.tests:
                    print(f"  WARNING: only {len(rows)}/{args.tests} results")
                new = [{"session": session, "run": n, "level": level,
                        "duration": args.duration, **info, **r,
                        "compiler": f"{info['compiler']}, tests {args.test_opt}"} for r in rows]
                if not new:
                    continue
                fresh = not store.exists()
                with open(store, "a", newline="", encoding="utf-8") as f:
                    w = csv.DictWriter(f, FIELDS)
                    if fresh:
                        w.writeheader()
                    w.writerows(new)
                data += new
                save_excel(base / "results.xlsx", data, sizes)
    print(f"\nDone: {base / 'results.xlsx'}")


if __name__ == "__main__":
    sys.exit(main())
