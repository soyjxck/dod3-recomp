#!/usr/bin/env python3
"""A player's dod3.log on one screen: what a report needs first.

    python tools/log_summary.py dod3.log [--windows N]

Prints the release, the machine ([system]), the GPU and driver, the renderer
and its resolution, every setting the file gave ([settings]), the maps in the
order they were opened ([level]) with the frame rate while each was played,
the slowest [frametime] windows (and whether pipelines were being made in
them), pipeline stalls ([pipe-slow], [pipe-wait]), pipelines the release
lacks ([shaders] new pipeline), the run's summary ([session]), a crash
([crash]) and how the run ended. docs/DEBUGGING.md, "A player's log", says
what each line is. Works on logs of older releases too (with what they have).
"""
import argparse
import re
import sys

FT = re.compile(r"\[frametime\] t=(\d+)s ([\d.]+) fps, mean ([\d.]+) ms, worst ([\d.]+) ms, (\d+) of (\d+) frames over 34 ms(.*)$")
LEVEL = re.compile(r"\[level\] (\S+) at (\d+) s")
PIPES = re.compile(r"(\d+) pipelines first drawn(?: \((\d+) not in the release's list\))?, (\d+) ms making them, opaque draws waited (\d+) ms")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("log")
    ap.add_argument("--windows", type=int, default=5, help="how many of the slowest 5 s windows to list")
    a = ap.parse_args()
    lines = open(a.log, encoding="utf-8", errors="replace").read().splitlines()

    def first(prefixes):
        return [ln for ln in lines if ln.startswith(prefixes)]

    out = []
    head = [ln for ln in lines if ln.startswith("=== Drakengard 3 Recompiled")]
    out.append(head[0] if head else "(no version line)")
    out += first(("[system]",))
    out += first(("[rsx engine/d3d12] adapter", "[rsx engine/vulkan] device", "[rsx engine/vulkan] driver",
                  "[RSX vulkan]", "[RSX d3d12]", "[rsx engine/vulkan] HDR", "[upscale", "[decomp]",
                  "[shaders] ", "[fps]"))
    out += [ln for ln in lines if ln.startswith("[rsx] ") and ("renderer" in ln or "backend init" in ln)]
    out = [ln for ln in out if not ln.startswith("[shaders] new pipeline")]
    sets = first(("[settings]",))
    if sets:
        out.append("")
        out += sets

    # frame times, by window and by map
    ft = []
    for ln in lines:
        m = FT.search(ln)
        if m:
            t, fps, mean, worst, slow, n, rest = m.groups()
            p = PIPES.search(rest)
            ft.append((int(t), float(fps), float(worst), int(slow), int(n),
                       tuple(int(x or 0) for x in p.groups()) if p else None))
    levels = [(m.group(1), int(m.group(2))) for m in map(LEVEL.search, lines) if m]
    # a level streams in several map packages within seconds: one entry each
    groups = []
    for name, t in levels:
        if groups and t - groups[-1][1][-1] <= 10:
            groups[-1][0].append(name)
            groups[-1][1].append(t)
        else:
            groups.append(([name], [t]))
    if groups:
        out.append("")
        out.append("levels (seconds since the first frame; fps over the windows until the next):")
        for i, (names, ts) in enumerate(groups):
            t = ts[0]
            end = groups[i + 1][1][0] if i + 1 < len(groups) else 1 << 30
            w = [x for x in ft if t <= x[0] < end + 5]
            label = names[0] + (f" (+{len(names) - 1} parts)" if len(names) > 1 else "")
            if w:
                fps = sum(x[1] for x in w) / len(w)
                out.append(f"  {t:>6} s  {label:<40} {fps:6.1f} fps average, lowest window {min(x[1] for x in w):.1f}, "
                           f"worst frame {max(x[2] for x in w):.0f} ms")
            else:
                out.append(f"  {t:>6} s  {label}")
    if ft:
        out.append("")
        total_slow = sum(x[3] for x in ft)
        total_n = sum(x[4] for x in ft)
        out.append(f"frame time: {len(ft)} windows of 5 s, {total_slow} of {total_n} frames over 34 ms")
        out.append(f"slowest {a.windows} windows:")
        for t, fps, worst, slow, n, p in sorted(ft, key=lambda x: x[1])[:a.windows]:
            where = ""
            for names, ts in groups:
                if ts[0] <= t:
                    where = names[0]
            what = ""
            if p:
                what = f"; {p[0]} pipelines first drawn" + (f" ({p[1]} not in the release's list)" if p[1] else "") + \
                       f", {p[2]} ms making them, {p[3]} ms waited"
            out.append(f"  t={t:>5}s {fps:5.1f} fps, worst {worst:.0f} ms, {slow}/{n} over 34 ms"
                       f"{' in ' + where if where else ''}{what}")

    slow_pipes = [ln for ln in lines if ln.startswith("[pipe-slow] frame")]
    waits = [float(m.group(1)) for m in (re.search(r"waited ([\d.]+) ms", ln) for ln in lines
                                         if ln.startswith("[pipe-wait]")) if m]
    new = [ln for ln in lines if "[shaders] new pipeline " in ln]
    out.append("")
    out.append(f"pipelines: {len(slow_pipes)} took 20 ms or more to make; opaque draws waited {len(waits)} times, "
               f"{sum(waits):.0f} ms in all; {len(new)} not in the release's list"
               + (" (ask for cache/dxbc/guest_programs.bin; tools/shader_cache.py new)" if new else ""))
    hle = sum(1 for ln in lines if ln.startswith("[hle] UNRESOLVED"))
    if hle:
        out.append(f"{hle} unresolved import lines ([hle] UNRESOLVED)")
    fails = [ln for ln in lines if re.search(r"FAILED|failed:|\[RSX vulkan\] no |device lost|DEVICE_LOST", ln)]
    if fails:
        out.append("")
        out.append(f"failures ({len(fails)}; the first 10):")
        out += ["  " + ln[:200] for ln in fails[:10]]
    sess = first(("[session]",))
    crash = [ln for ln in lines if ln.startswith("[crash]")]
    if sess or crash:
        out.append("")
        out += sess
        out += crash[:40]
    tail = [ln for ln in lines if ln.strip()][-3:]
    out.append("")
    out.append("the log's last lines:")
    out += ["  " + ln[:200] for ln in tail]
    print("\n".join(out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
