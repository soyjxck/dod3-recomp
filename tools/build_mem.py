#!/usr/bin/env python3
"""build_mem.py <build folder> [target ...]: the build, on a machine whose memory is short or shared with other work.

A plain `ninja` starts as many compiles as the processor has threads, whatever each takes. Most of this build's
objects take 0.1 to 0.2 GB to compile; the lifted code does not: a piece of a lifted file (DOD3_LIFT_PARTS) about
0.7 GB, a whole lifted file several GB, a lifted SPU image about 1 GB. This runs the same build in steps sized by the
memory that is available when each starts. Each step is a plain ninja call, so ninja's own records stay right, and a
run that was stopped goes on where it was.

  1. every object but the heavy ones, as many at a time as there are threads and SMALL_GB each is available
  2. the heavy objects -- the lifted PPU code (ppu_recomp_NNN, whole or in pieces; the decomp's check_NN copies:
     UNIT_BASE_GB + UNIT_GB_PER_MB per MB of source) and the larger lifted SPU images (spu_recomp.c, spu_regions.c:
     SPU_BASE_GB + SPU_GB_PER_MB per MB, when that is above SMALL_GB) -- largest first, in rounds: each round runs N = (available - RESERVE_GB) / the round's
     largest estimate at once, at most the threads (or MAX_JOBS), on the next 3N objects. Below ONE_GB available it
     waits, looking every 20 s (WAIT_MAX_MIN minutes, then exit code 3).
  3. the targets (default: dod3, the link), when LINK_GB are available

While a step runs, available memory below STOP_GB stops it -- ninja and the compilers it started, by their process
ids; what finished stays finished -- and it starts again with half as many jobs (the link: exit code 5).

The limits are read from the environment and, each time it looks, from <build folder>/build_mem.ctl when that file
is there (lines NAME=value; STOP=1 ends the run before its next step, exit code 4), so they can be changed while it
runs. One line per step in <build folder>/build_mem.log, ninja's output in build_mem_ninja.log. Exit code 0 when
the targets are built.

The estimates are the peaks measured with clang-cl 22 at /O2 (docs/BUILDING.md, "Build time and options"); another
compiler may need others. A compiler launcher that runs the compiles in a server of its own (sccache) takes them out
of ninja's process tree, where a stop does not reach them. Windows: run it inside the Visual Studio environment the folder was configured in
(vcvars64.bat), as ninja itself. Linux: the same, with available memory from /proc/meminfo."""
import json
import os
import re
import signal
import subprocess
import sys
import threading
import time

if len(sys.argv) < 2:
    sys.exit(__doc__)
bdir = os.path.abspath(sys.argv[1])
targets = sys.argv[2:] or ["dod3"]
# GB: available memory left for the rest of the machine (RESERVE), the estimate for an object of step 1 (SMALL), for a
# lifted PPU unit (UNIT_BASE + UNIT_GB_PER_MB per MB of source) and a lifted SPU image (SPU_BASE + SPU_GB_PER_MB per
# MB), the least to start a step (ONE), the level that stops a step (STOP), the link (LINK)
LIM = {"RESERVE_GB": 2.0, "SMALL_GB": 0.5, "UNIT_BASE_GB": 0.15, "UNIT_GB_PER_MB": 0.055, "SPU_BASE_GB": 0.1,
       "SPU_GB_PER_MB": 0.5, "ONE_GB": 3.0, "STOP_GB": 1.0, "LINK_GB": 3.0, "MAX_JOBS": 0.0, "WAIT_MAX_MIN": 180.0, "STOP": 0.0}
for k in LIM:
    if os.environ.get(k):
        LIM[k] = float(os.environ[k])
log_path = os.path.join(bdir, "build_mem.log")
nin_path = os.path.join(bdir, "build_mem_ninja.log")
ctl_path = os.path.join(bdir, "build_mem.ctl")
THREADS = os.cpu_count() or 4
WIN = os.name == "nt"


def say(text):
    line = "%s  %s" % (time.strftime("%H:%M:%S"), text)
    print(line, flush=True)
    with open(log_path, "a") as f:
        f.write(line + "\n")


def limits():
    try:
        for line in open(ctl_path):
            k, _, v = line.strip().partition("=")
            if k in LIM and v:
                LIM[k] = float(v)
    except (OSError, ValueError):
        pass
    if LIM["STOP"]:
        say("stopped by build_mem.ctl")
        sys.exit(4)
    return LIM


if WIN:
    import ctypes

    class MEMORYSTATUSEX(ctypes.Structure):
        _fields_ = [("dwLength", ctypes.c_ulong), ("dwMemoryLoad", ctypes.c_ulong),
                    ("ullTotalPhys", ctypes.c_ulonglong), ("ullAvailPhys", ctypes.c_ulonglong),
                    ("ullTotalPageFile", ctypes.c_ulonglong), ("ullAvailPageFile", ctypes.c_ulonglong),
                    ("ullTotalVirtual", ctypes.c_ulonglong), ("ullAvailVirtual", ctypes.c_ulonglong),
                    ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]

    def avail_gb():
        m = MEMORYSTATUSEX()
        m.dwLength = ctypes.sizeof(m)
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
        return m.ullAvailPhys / 2.0 ** 30
else:
    if not os.path.exists("/proc/meminfo"):
        sys.exit("build_mem.py: available memory is read on Windows and Linux only")

    def avail_gb():
        with open("/proc/meminfo") as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    return int(line.split()[1]) / 2.0 ** 20
        return 0.0


def max_jobs():
    return int(limits()["MAX_JOBS"]) or THREADS


def wait_for(gb_name, what):
    """Until limits()[gb_name] GB are available: at once when they are, else twice in a row, 20 s apart (after a
    shortage one reading can fall in a gap between two of another build's compiles)."""
    if avail_gb() >= limits()[gb_name]:
        return
    t0 = time.time()
    told = 0
    good = 0
    while True:
        gb = limits()[gb_name]
        a = avail_gb()
        good = good + 1 if a >= gb else 0
        if good >= 2:
            return
        if time.time() - t0 > limits()["WAIT_MAX_MIN"] * 60:
            say("%s: %.1f GB available after %.0f min of waiting for %.1f: stopping here" % (
                what, a, LIM["WAIT_MAX_MIN"], gb))
            sys.exit(3)
        if good == 0 and time.time() - told > 300:
            say("%s: %.1f GB available, waiting for %.1f" % (what, a, gb))
            told = time.time()
        time.sleep(20)


def ninja(jobs, objs):
    """ninja -j jobs objs, stopped (ninja and what it started) when available memory falls below STOP_GB. Returns
    (exit code, stopped, lowest available memory seen)."""
    with open(nin_path, "a") as out:
        out.write("\n==== ninja -j %d %s\n" % (jobs, " ".join(objs)[:300]))
        out.flush()
        p = subprocess.Popen(["ninja", "-C", bdir, "-j", str(jobs)] + objs, stdout=out, stderr=subprocess.STDOUT)
        low = [avail_gb()]
        stopped = [False]

        def watchdog():
            while p.poll() is None:
                a = avail_gb()
                low[0] = min(low[0], a)
                if a < LIM["STOP_GB"] and not stopped[0]:
                    stopped[0] = True
                    if WIN:   # ninja's process tree, ninja and the compilers it started: a ninja ended from
                        # outside leaves its compilers running
                        subprocess.run(["taskkill", "/PID", str(p.pid), "/T", "/F"], capture_output=True)
                    else:     # ninja ends its compilers itself on SIGTERM
                        p.send_signal(signal.SIGTERM)
                    return
                time.sleep(1)

        th = threading.Thread(target=watchdog, daemon=True)
        th.start()
        rc = p.wait()
        th.join()
        return rc, stopped[0], low[0]


def norm(p):
    return p.replace("\\", "/")


# what the targets are made of, and each object's source (for its size)
r = subprocess.run(["ninja", "-C", bdir, "-t", "inputs"] + targets, capture_output=True, text=True)
if r.returncode:
    say("FAIL: ninja -t inputs %s: %s" % (" ".join(targets), r.stderr.strip()[:300]))
    sys.exit(2)
objs = [norm(l.strip()) for l in r.stdout.splitlines() if re.search(r"\.(obj|o)$", l.strip())]
src_of = {}
r = subprocess.run(["ninja", "-C", bdir, "-t", "compdb"], capture_output=True, text=True)
for e in json.loads(r.stdout or "[]"):
    f = e["file"] if os.path.isabs(e["file"]) else os.path.join(e["directory"], e["file"])
    src_of[norm(e["output"])] = f
RX_PPU = re.compile(r"(ppu_recomp|check)_\d+\.(c|cpp)\.(obj|o)$")
RX_SPU = re.compile(r"/spu_(recomp|regions)\.c\.(obj|o)$")


def size_mb(o):
    try:
        return os.path.getsize(src_of[o]) / 1e6
    except (KeyError, OSError):
        return 50.0      # not known: as large as a whole lifted file


def est_gb(o):
    lim = limits()
    if RX_SPU.search(o):
        return lim["SPU_BASE_GB"] + lim["SPU_GB_PER_MB"] * size_mb(o)
    return lim["UNIT_BASE_GB"] + lim["UNIT_GB_PER_MB"] * size_mb(o)


# heavy: every lifted PPU unit, and the SPU images estimated above SMALL_GB
heavy = [o for o in objs if RX_PPU.search(o) or (RX_SPU.search(o) and est_gb(o) > LIM["SMALL_GB"])]
rest = [o for o in objs if o not in heavy]
heavy.sort(key=est_gb, reverse=True)
say("start: %d objects, %d of them heavy (%.0f MB of source, the largest %.1f MB); %.1f GB available, %d threads" % (
    len(objs), len(heavy), sum(size_mb(o) for o in heavy), max([size_mb(o) for o in heavy] or [0]), avail_gb(),
    THREADS))
if not objs:
    say("FAIL: no objects in %s" % " ".join(targets))
    sys.exit(2)
t_start = time.time()

# 1. the small ones (ninja builds only what is out of date, so a second run passes through here in a second)
B = 200
cap = max_jobs()
i = 0
while i < len(rest):
    wait_for("ONE_GB", "small objects")
    lim = limits()
    j = max(1, min(cap, max_jobs(), int((avail_gb() - lim["RESERVE_GB"]) / lim["SMALL_GB"])))
    t0 = time.time()
    rc, stopped, low = ninja(j, rest[i:i + B])
    say("small objects %d-%d of %d: ninja -j %d exit %d in %.0f s; lowest %.1f GB available%s" % (
        i + 1, min(i + B, len(rest)), len(rest), j, rc, time.time() - t0, low, "; STOPPED for memory" if stopped else ""))
    if stopped:                      # the same objects again, with half as many jobs
        cap = max(1, j // 2)
        continue
    if rc:
        sys.exit(rc)
    i += B

# 2. the heavy ones, in rounds; one that is built already costs nothing
todo = list(heavy)
cap = max_jobs()
while todo:
    wait_for("ONE_GB", "heavy objects")
    lim = limits()
    a = avail_gb()
    need = max(est_gb(o) for o in todo[:3 * max_jobs()])
    n = max(1, min(cap, max_jobs(), int((a - lim["RESERVE_GB"]) / need)))
    batch, todo = todo[:3 * n], todo[3 * n:]
    t0 = time.time()
    rc, stopped, low = ninja(n, batch)
    say("heavy, %d object(s) of %.1f-%.1f MB (est. %.1f GB each): ninja -j %d exit %d in %.0f s; %d left; "
        "%.1f GB available at the start, lowest %.1f%s" % (
            len(batch), min(size_mb(o) for o in batch), max(size_mb(o) for o in batch), need, n, rc,
            time.time() - t0, len(todo), a, low, "; STOPPED for memory" if stopped else ""))
    if stopped:
        todo = batch + todo          # done ones cost nothing the next time
        cap = max(1, n // 2)
        continue
    if rc:
        sys.exit(rc)
    cap = min(max_jobs(), cap + 1)

# 3. what is left, and the link
wait_for("LINK_GB", "link")
t0 = time.time()
rc, stopped, low = ninja(min(3, max_jobs()), targets)
say("ninja %s: exit %d in %.0f s; lowest %.1f GB available%s" % (
    " ".join(targets), rc, time.time() - t0, low, "; STOPPED for memory" if stopped else ""))
if stopped:
    sys.exit(5)
say("build: exit %d, %.1f min" % (rc, (time.time() - t_start) / 60))
for t in targets:
    for exe in (os.path.join(bdir, t + ".exe"), os.path.join(bdir, t)):
        if rc == 0 and os.path.isfile(exe):
            say("%s: %d bytes" % (os.path.basename(exe), os.path.getsize(exe)))
            break
sys.exit(rc)
