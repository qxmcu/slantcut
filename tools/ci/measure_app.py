"""Measures the packaged app with 10,000 saved tickets and fails when it breaks a limit of PLAN.md.

    python measure_app.py --app <program> --package <file or folder> --data <folder>

--package is what the user downloads and --app is the program inside it. --data is a folder made
by make-saved-tickets. Each first launch gets a new copy of the package and of the data. On Linux
and macOS these files are not in memory yet. Windows has no way to ask for that. A launch ends
when the list and the open ticket are both on the screen.
"""
import argparse
import collections
import ctypes
import os
import pathlib
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import threading
import time

RUNS = 5
SETTLE = 8
SYSTEM = platform.system()
LIMITS = {"Repeat launch": (300, 500, "ms"), "First launch": (800, None, "ms"),
          "Memory the system shows": (90, 120, "MB"), "Memory only the app uses": (90, 120, "MB"),
          "All memory, shared files too": (90, 120, "MB"),
          "CPU when idle": (1, 1, "%")}

if SYSTEM == "Darwin":
    # A real Mac has to start the app within 500 ms. The Macs of CI are slow virtual machines, so
    # there the limit is the slowest median of 13 or more of them and a quarter more.
    slowest = {"arm64": 800, "x86_64": 1750}[platform.machine()] if "CI" in os.environ else 500
    LIMITS["Repeat launch"] = (500, slowest, "ms")


class Usage:
    """The memory and processor time of the app and everything it started.

    read() returns the processor time in seconds and three amounts of memory in MB:
    "shown" is what the task manager of the system shows, which each system counts in its own way.
    "own" is what only this app uses, also when the system has compressed it or moved it to disk.
    "all" is everything of the app that is in memory, with every shared library counted in full.
    """

    def __init__(self, process):
        self.process = process

    if SYSTEM == "Darwin":
        # What Activity Monitor shows as "Memory".
        def read(self):
            info = (ctypes.c_uint64 * 40)()
            library = ctypes.CDLL("/usr/lib/libproc.dylib")
            if library.proc_pid_rusage(self.process.pid, 2, ctypes.byref(info)) != 0:
                raise RuntimeError("Could not read the memory of the app")
            # 16 bytes of identity come first, then numbers of 8 bytes: user time, system time,
            # and the footprint as the ninth.
            values = info[2:]
            timebase = (ctypes.c_uint32 * 2)()
            ctypes.CDLL("/usr/lib/libSystem.dylib").mach_timebase_info(ctypes.byref(timebase))
            ticks = timebase[0] / timebase[1]
            memory = {"shown": values[7] / 2**20, "own": values[7] / 2**20,
                      "all": values[6] / 2**20}
            return memory, (values[0] + values[1]) * ticks / 1e9
    elif SYSTEM == "Linux":
        # Memory shared between programs is divided among them. The AppImage runs a second program
        # that reads its files, which counts too.
        def read(self):
            kilobytes, seconds = collections.Counter(), 0
            for folder in pathlib.Path("/proc").iterdir():
                if not folder.name.isdigit():
                    continue
                try:
                    values = (folder / "stat").read_text().rsplit(")", 1)[1].split()
                    if int(values[3]) != self.process.pid:
                        continue
                    for line in (folder / "smaps_rollup").read_text().splitlines():
                        name, amount, *_ = line.split()
                        if amount.isdigit():
                            kilobytes[name] += int(amount)
                except (OSError, IndexError):
                    continue
                seconds += (int(values[11]) + int(values[12])) / os.sysconf("SC_CLK_TCK")
            memory = {"shown": kilobytes["Pss:"], "all": kilobytes["Rss:"],
                      "own": kilobytes["Private_Clean:"] + kilobytes["Private_Dirty:"] +
                             kilobytes["Swap:"]}
            return {name: amount / 1024 for name, amount in memory.items()}, seconds
    else:
        # What Task Manager shows as "Memory".
        def read(self):
            command = ("$p = Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "
                       f"'IDProcess={self.process.pid}'; $q = Get-Process -Id {self.process.pid}; "
                       "\"$($p.WorkingSetPrivate) $($q.PrivateMemorySize64) $($q.WorkingSet64) "
                       "$($q.TotalProcessorTime.Ticks)\"")
            answer = subprocess.run(["powershell", "-NoProfile", "-Command", command],
                                    capture_output=True, text=True, check=True).stdout.split()
            memory = {name: int(amount) / 2**20
                      for name, amount in zip(("shown", "own", "all"), answer)}
            return memory, int(answer[3]) / 1e7


def empty_window(program):
    """How long macOS needs for a window with nothing in it."""
    start = time.time() * 1000
    answer = subprocess.run([str(program)], capture_output=True, text=True, check=True, timeout=60)
    return int(answer.stdout) - start


def launch(app, data, watch=0):
    """Starts the app once. Returns milliseconds to each part, memory in MB and idle CPU in %."""
    environment = {**os.environ, "QT_LOGGING_RULES": "slantcut.start.debug=true",
                   "QT_FORCE_STDERR_LOGGING": "1"}
    start = time.time() * 1000
    process = subprocess.Popen([str(app), "--data-folder", str(data)], stderr=subprocess.PIPE,
                               text=True, env=environment, start_new_session=True)
    parts, words = {}, []

    def listen():
        for line in process.stderr:
            words.append(line)
            part = line.split()
            if len(part) == 3 and part[0] == "slantcut.start:":
                parts[part[1]] = int(part[2]) - start

    listener = threading.Thread(target=listen, daemon=True)
    listener.start()
    try:
        deadline = time.time() + 30
        while "ticket" not in parts or "tickets" not in parts:
            if time.time() > deadline or process.poll() is not None:
                sys.exit("The app did not show its tickets. It wrote:\n" + "".join(words))
            time.sleep(0.01)
        # The whole list follows the first tickets, and Qt lets go of what only the start needed.
        time.sleep(2)
        usage = Usage(process)
        memory, before = usage.read()
        idle = None
        if watch:
            # The system still finishes the start for a few seconds, which is not idle time.
            early = []
            for _ in range(SETTLE):
                used = usage.read()[1]
                time.sleep(1)
                early.append((usage.read()[1] - used) * 100)
            parts["after the start"] = early
            before = usage.read()[1]
            seconds = [before]
            began = time.time()
            for _ in range(watch):
                time.sleep(1)
                seconds.append(usage.read()[1])
            idle = (seconds[-1] - before) / (time.time() - began) * 100
            parts["each second"] = [(late - early) * 100
                                    for early, late in zip(seconds, seconds[1:])]
        return max(parts["ticket"], parts["tickets"]), parts, memory, idle
    finally:
        process.terminate()
        process.wait()
        if SYSTEM == "Linux":
            # The program that reads the files of the AppImage ends a moment later.
            time.sleep(0.3)


def forget(path):
    """Takes a file out of the memory the system keeps files in."""
    if SYSTEM == "Linux":
        for file in [path] if path.is_file() else (f for f in path.rglob("*") if f.is_file()):
            with open(file, "rb+") as handle:
                os.fsync(handle.fileno())
                os.posix_fadvise(handle.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)


def copy(source, target):
    if SYSTEM == "Darwin":
        # Without this the copy would share its blocks, and its place in memory, with the original.
        subprocess.run(["ditto", "--noclone", "--nocache", source, target], check=True)
    elif source.is_file():
        shutil.copy(source, target)
    else:
        shutil.copytree(source, target, symlinks=True)
    forget(target)


def main():
    parser = argparse.ArgumentParser()
    for name in ("--app", "--package", "--data"):
        parser.add_argument(name, required=True, type=lambda path: pathlib.Path(path).resolve())
    options = parser.parse_args()
    work = pathlib.Path(tempfile.mkdtemp(prefix="slantcut-"))
    try:
        copy(options.data, work / "data")
        first, restart, empty = [], [], []
        for number in range(RUNS):
            folder = work / f"new{number}"
            folder.mkdir()
            copy(options.package, folder / options.package.name)
            copy(work / "data", folder / "data")
            inside = options.app.relative_to(options.package) if options.app != options.package else ""
            first.append(launch(folder / options.package.name / inside, folder / "data"))
            if SYSTEM == "Darwin" and "CI" in os.environ:
                # Empties the memory macOS keeps files in, its own included, like a restart does.
                subprocess.run(["sudo", "-n", "purge"], check=True)
                restart.append(launch(folder / options.package.name / inside, folder / "data"))
            shutil.rmtree(folder, ignore_errors=True)
        launch(options.app, work / "data")
        if SYSTEM == "Darwin":
            window = work / "empty-window"
            subprocess.run(["clang++", "-std=c++20", "-framework", "Cocoa", "-o", window,
                            pathlib.Path(__file__).with_name("empty-macos-window.mm")], check=True)
            empty_window(window)
        repeat = []
        for number in range(RUNS):
            repeat.append(launch(options.app, work / "data", 5 if number else 15))
            if SYSTEM == "Darwin":
                empty.append(empty_window(window))
    finally:
        shutil.rmtree(work, ignore_errors=True)

    results = {"Repeat launch": [run[0] for run in repeat], "First launch": [run[0] for run in first],
               
               "Memory the system shows": [run[2]["shown"] for run in repeat],
               "Memory only the app uses": [run[2]["own"] for run in repeat],
               "All memory, shared files too": [run[2]["all"] for run in repeat],
               "CPU when idle": [run[3] for run in repeat]}
    lines = [f"### {SYSTEM} {platform.machine()}, 10,000 saved tickets, {RUNS} runs", "",
             "| What | Median | Slowest or highest | Goal | Limit |", "|---|---|---|---|---|"]
    broken = []
    for name, values in results.items():
        goal, limit, unit = LIMITS[name]
        digits = 2 if unit == "%" else 0
        median = statistics.median(values)
        lines.append(f"| {name} | {median:.{digits}f} {unit} | {max(values):.{digits}f} {unit} | "
                     f"{goal} {unit} | {f'{limit} {unit}' if limit else 'none'} |")
        if limit and median > limit:
            broken.append(f"{name} took {median:.{digits}f} {unit}. The limit is {limit} {unit}.")
    if empty:
        lines.append(f"\nAn empty window of macOS itself on this machine: "
                     f"{statistics.median(empty):.0f} ms, slowest {max(empty):.0f} ms")
    if restart:
        times = [run[0] for run in restart]
        lines.append(f"\nFirst launch after a restart, with nothing in memory: "
                     f"{statistics.median(times):.0f} ms, slowest {max(times):.0f} ms")
    lines.append(f"\nCPU in the first {SETTLE} seconds after the start, not counted as idle: " +
                 " ".join(f"{share:.1f}" for share in repeat[0][1]["after the start"]) + " %")
    lines.append("\nCPU in each second after that: " +
                 " ".join(f"{share:.1f}" for share in repeat[0][1]["each second"]) + " %")
    for name, runs in (("repeat", repeat), ("first", first)):
        parts = ", ".join(f"{part} {statistics.median(run[1][part] for run in runs):.0f} ms"
                          for part in ("window", "tickets", "ticket"))
        lines.append(f"\nOn the way in a {name} launch: {parts}")
    report = "\n".join(lines)
    print(report)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
            summary.write(report + "\n\n")
    if any(run[0] > 1000 for run in first):
        print("Warning: a first launch took over 1 second")
    sys.exit("\n".join(broken) if broken else 0)


main()
