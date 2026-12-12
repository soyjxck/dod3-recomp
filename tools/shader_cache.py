#!/usr/bin/env python3
"""The Direct3D 12 shader cache a release ships (cache/dxbc): its bytecode and its
pipeline list.

    python tools/shader_cache.py build <cache-dir> <dump-dir or run dir>... [--check DIR] [--jobs N]
    python tools/shader_cache.py list <pipelines.bin>... [--cache DIR] [--merge OUT]
    python tools/shader_cache.py remap <cache-dir>
    python tools/shader_cache.py keys <guest_keys.txt>... [--out shaders/known_pipelines.inc]
    python tools/shader_cache.py new <dod3.log>... --guest DIR [--programs guest_programs.bin]... [--dry-run]

After a change to the shader decompilers, the cache is made again from what the
game itself sent, without playing: the engine records every pipeline's guest
programs and inputs in the cache directory (guest_pipelines.txt,
guest_programs.bin), and a start with RSX_GUEST_REBUILD=1 runs them through the
current decompilers and pipeline code -- new bytecode, new pipeline states --
then exits, writing guest_remap.txt (old and new HLSL hashes of each pipeline
that now translates differently). remap then carries the rest of the old list
over: the states the engine adds in play (multisampled builds, snapshot copies)
are rewritten from the old programs to the new ones.

build: every program in the shader dumps (PS3RECOMP_SHADER_DUMP's
<vp|fp>_<text hash>.hlsl; a directory holding an hlsl/ folder is looked into)
compiled the way the engine compiles it (rsx_d3d12_engine.c eng_compile:
D3DCompile, entry "main", vs_5_0 / ps_5_0, OPTIMIZATION_LEVEL3 |
IEEE_STRICTNESS, source name "<vp|fp> <hash>") and written under the engine's
file name (eng_shader: <vp|fp>_<fnv1a64("dxbc-v1", hash ^ (stage + 1) *
0x9E3779B97F4A7C15)>.dxbc). The bytecode is the same for every GPU: the cache
saves the HLSL compile (a fragment program 40 ms, a vertex program up to 2 s)
on any machine. --check compares each blob with another cache's file of the
same name. Windows only (d3dcompiler_47.dll).

list: what a pipeline list (cache/dxbc/pipelines.bin, written by the engine as
it builds pipeline states and built ahead at start-up) holds: how many states,
how many of them also multisampled, the programs they name. --cache says which
of those programs the cache directory lacks (a state naming one is skipped at
start-up). --merge writes the lists' states into one, each once, in the order
first met, the flags of its copies combined.

keys: the table of the pipelines a release's caches were made from
(shaders/known_pipelines.inc, built into the game), out of the guest_keys.txt
a RSX_GUEST_REBUILD run writes: each listed pipeline's key as that build
makes it. Made again whenever the caches are. A pipeline the game meets that
is not in the table is logged once a run as "[shaders] new pipeline <n>:
<its guest list line>".

new: those log lines into a guest list (the folder of guest_pipelines.txt and
guest_programs.bin a rebuild reads), each pipeline once. A line whose vertex or
fragment program the list does not hold takes it from --programs (the player's
own cache/dxbc/guest_programs.bin, where the game keeps every program it met),
else is left out and named. The next rebuild then makes those pipelines'
shaders for every platform.
"""
import argparse
import concurrent.futures as cf
import os
import re
import struct
import sys
import time

M = (1 << 64) - 1
PSO_MAGIC = b"RSXPSO\x00\x01"
PSO_WORDS = 184          # rsx_d3d12_engine.c PSO_REC_WORDS
PSO_MSAA = 1             # PSO_REC_MSAA


def fnv1a64(data, h):
    for b in data:
        h ^= b
        h = (h * 1099511628211) & M
    return h


def cache_name(dump_name):
    what, hx = dump_name[:-5].split("_", 1)
    stage = 0 if what == "vp" else 1
    seed = int(hx, 16) ^ (((stage + 1) * 0x9E3779B97F4A7C15) & M)
    return f"{what}_{fnv1a64(b'dxbc-v1', seed):016x}.dxbc"


# ---- build -----------------------------------------------------------------

def compiler():
    import ctypes
    d3dc = ctypes.WinDLL("d3dcompiler_47.dll")
    d3dc.D3DCompile.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_void_p,
                                ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint,
                                ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_void_p)]
    d3dc.D3DCompile.restype = ctypes.c_long
    get_ptr = ctypes.WINFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p)
    get_size = ctypes.WINFUNCTYPE(ctypes.c_size_t, ctypes.c_void_p)
    release = ctypes.WINFUNCTYPE(ctypes.c_ulong, ctypes.c_void_p)

    def blob_bytes(p):   # ID3DBlob: QueryInterface, AddRef, Release, GetBufferPointer, GetBufferSize
        vt = ctypes.cast(ctypes.cast(p, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
        data = ctypes.string_at(get_ptr(vt[3])(p), get_size(vt[4])(p))
        release(vt[2])(p)
        return data

    flags = (1 << 15) | (1 << 13)   # D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_IEEE_STRICTNESS

    def compile_one(path):
        name = os.path.basename(path)
        what, hx = name[:-5].split("_", 1)
        src = open(path, "rb").read()
        code, err = ctypes.c_void_p(), ctypes.c_void_p()
        t0 = time.perf_counter()
        hr = d3dc.D3DCompile(src, len(src), f"{what} {hx}".encode(), None, None, b"main",
                             b"vs_5_0" if what == "vp" else b"ps_5_0", flags, 0, ctypes.byref(code), ctypes.byref(err))
        ms = (time.perf_counter() - t0) * 1000.0
        msg = blob_bytes(err.value) if err.value else b""
        if hr < 0 or not code.value:
            return name, None, ms, msg
        return name, blob_bytes(code.value), ms, b""

    return compile_one


def cmd_build(a):
    dumps = {}
    for s in a.sources:
        d = os.path.join(s, "hlsl") if os.path.isdir(os.path.join(s, "hlsl")) else s
        if not os.path.isdir(d):
            continue
        for n in os.listdir(d):
            if n.endswith(".hlsl") and n[:3] in ("vp_", "fp_"):
                dumps.setdefault(n, os.path.join(d, n))
    os.makedirs(a.cache, exist_ok=True)
    print(f"{len(dumps)} programs; compiling with {a.jobs} threads")
    compile_one = compiler()
    times = {"vp": [], "fp": []}
    fails, same, differ, absent = [], 0, 0, 0
    t0 = time.perf_counter()
    with cf.ThreadPoolExecutor(a.jobs) as ex:
        for name, data, ms, msg in ex.map(compile_one, sorted(dumps.values())):
            times[name[:2]].append(ms)
            if data is None:
                fails.append((name, msg))
                continue
            out = cache_name(name)
            with open(os.path.join(a.cache, out), "wb") as f:
                f.write(data)
            if a.check:
                p = os.path.join(a.check, out)
                if not os.path.exists(p):
                    absent += 1
                elif open(p, "rb").read() == data:
                    same += 1
                else:
                    differ += 1
    for k, v in times.items():
        if v:
            v.sort()
            print(f"{k}: {len(v)} programs, compile ms median {v[len(v) // 2]:.0f}, p90 {v[len(v) * 9 // 10]:.0f}, "
                  f"max {v[-1]:.0f}, {sum(v) / 1000:.1f} s in all")
    print(f"{time.perf_counter() - t0:.1f} s; {len(fails)} failed")
    for n, m in fails[:10]:
        print("  FAILED", n, m.decode("latin-1", "replace").strip()[:200])
    if a.check:
        print(f"against {a.check}: {same} identical, {differ} different, {absent} not there")
    return 1 if fails or differ else 0


# ---- list ------------------------------------------------------------------

def read_list(path):
    """The records of a pipelines.bin, as tuples of words, in file order."""
    data = open(path, "rb").read()
    if len(data) < 16 or data[:8] != PSO_MAGIC or struct.unpack_from("<I", data, 8)[0] != PSO_WORDS:
        sys.exit(f"{path}: not a pipeline list of this layout")
    size = PSO_WORDS * 4
    recs, off = [], 16
    while off + size <= len(data):
        if data[off:off + 8] == PSO_MAGIC:   # a second header (an early build wrote one a session)
            off += 16
            continue
        recs.append(struct.unpack_from(f"<{PSO_WORDS}I", data, off))
        off += size
    return recs


def dxbc_ids(cache):
    """The checksum (header bytes 4..20) of every .dxbc in a cache directory."""
    ids = set()
    for n in os.listdir(cache):
        if n.endswith(".dxbc"):
            with open(os.path.join(cache, n), "rb") as f:
                h = f.read(20)
            if len(h) == 20 and h[:4] == b"DXBC":
                ids.add(h[4:20])
    return ids


def cmd_list(a):
    merged, order = {}, []
    lines = 0
    for p in a.lists:
        recs = read_list(p)
        lines += len(recs)
        for r in recs:
            key = r[1:]
            if key in merged:
                merged[key] |= r[0]
            else:
                merged[key] = r[0]
                order.append(key)
    msaa = sum(1 for k in order if merged[k] & PSO_MSAA)
    progs = {}
    for k in order:
        for off, what in ((0, "vs"), (4, "ps")):
            progs.setdefault(struct.pack("<4I", *k[off:off + 4]), what)
    print(f"{len(order)} pipeline states ({lines} lines), {msaa} of them also multisampled; "
          f"{sum(1 for w in progs.values() if w == 'vs')} vertex and {sum(1 for w in progs.values() if w == 'ps')} "
          f"pixel programs named")
    if a.cache:
        have = dxbc_ids(a.cache)
        lack = [i for i in progs if i not in have]
        hit = sum(1 for k in order if struct.pack("<4I", *k[0:4]) in have and struct.pack("<4I", *k[4:8]) in have)
        print(f"{a.cache}: {len(have)} programs; {len(lack)} named programs missing; "
              f"{hit} of {len(order)} states can be built ahead")
    if a.merge:
        with open(a.merge, "wb") as f:
            f.write(PSO_MAGIC + struct.pack("<II", PSO_WORDS, 0))
            for k in order:
                f.write(struct.pack(f"<{PSO_WORDS}I", merged[k], *k))
        print(f"wrote {a.merge}")
    return 0


def dxbc_id(cache, what, text_hash):
    """The checksum of the cache file for a program's HLSL hash, or None."""
    p = os.path.join(cache, cache_name(f"{what}_{text_hash:016x}.hlsl"))
    try:
        with open(p, "rb") as f:
            h = f.read(20)
    except OSError:
        return None
    return h[4:20] if len(h) == 20 and h[:4] == b"DXBC" else None


def cmd_remap(a):
    """Old pipeline states onto the programs a guest rebuild made of the same pipelines."""
    pairs = {}
    path = os.path.join(a.cache, "guest_remap.txt")
    for line in open(path):
        f = line.split()
        if len(f) != 4:
            continue
        ovs, nvs, ops, nps = (int(x, 16) for x in f)
        for what, o, n in (("vp", ovs, nvs), ("fp", ops, nps)):
            if o == n:
                continue
            oid, nid = dxbc_id(a.cache, what, o), dxbc_id(a.cache, what, n)
            if oid and nid and oid != nid:
                pairs[oid] = nid
    lst = os.path.join(a.cache, "pipelines.bin")
    recs = read_list(lst)
    have = {r[1:] for r in recs}
    added = []
    for r in recs:
        vs, ps = struct.pack("<4I", *r[1:5]), struct.pack("<4I", *r[5:9])
        if vs not in pairs and ps not in pairs:
            continue
        nv, np_ = pairs.get(vs, vs), pairs.get(ps, ps)
        new = (r[0],) + struct.unpack("<4I", nv) + struct.unpack("<4I", np_) + r[9:]
        if new[1:] not in have:
            have.add(new[1:])
            added.append(new)
    with open(lst, "ab") as f:
        for r in added:
            f.write(struct.pack(f"<{PSO_WORDS}I", *r))
    print(f"{len(pairs)} programs changed; {len(added)} states carried over onto them ({len(recs)} were listed)")
    return 0


def cmd_keys(a):
    """The keys a guest rebuild wrote, as the table the game is built with."""
    keys = set()
    for path in a.keys:
        for line in open(path):
            line = line.strip()
            if line:
                keys.add(int(line, 16))
    keys.discard(0)
    with open(a.out, "w", newline="\n") as f:
        f.write("/* The guest pipelines the shipped shader caches were made from, by the draw\n"
                " * engine's key (an RSX_GUEST_REBUILD run's guest_keys.txt, through\n"
                " * tools/shader_cache.py keys). Any other the game meets is logged as a\n"
                " * \"[shaders] new pipeline\" line. Made again with the caches. */\n")
        for k in sorted(keys):
            f.write(f"0x{k:016x}ull,\n")
    print(f"{len(keys)} keys -> {a.out}")
    return 0


NEW_LINE = re.compile(r"\[shaders\] new pipeline \d+: (P [0-9a-f]{16} .*)$")


def read_programs(path):
    """guest_programs.bin's records: {(kind, hash): record bytes}."""
    out = {}
    if not os.path.exists(path):
        return out
    data = open(path, "rb").read()
    o = 0
    while o + 16 <= len(data):
        magic, ks, lo, hi = struct.unpack_from("<4I", data, o)
        if magic != 0x47505247:
            break
        n = ks & 0xFFFFFF
        out[(chr(ks >> 24), hi << 32 | lo)] = data[o:o + 16 + n]
        o += 16 + n
    return out


def cmd_new(a):
    """A player's "[shaders] new pipeline" lines into a guest list, with their programs."""
    lines_path = os.path.join(a.guest, "guest_pipelines.txt")
    progs_path = os.path.join(a.guest, "guest_programs.bin")
    have = set()
    if os.path.exists(lines_path):
        for line in open(lines_path):
            if line.startswith("P "):
                have.add(int(line.split()[1], 16))
    # the guest list's keys as the build that logged the lines makes them
    keys_path = os.path.join(a.guest, "guest_keys.txt")
    if os.path.exists(keys_path):
        have.update(int(k, 16) for k in open(keys_path).read().split())
    progs = read_programs(progs_path)
    theirs = {}
    for p in a.programs or []:
        theirs.update(read_programs(p))
    new, seen, missing = [], set(), []
    for log in a.logs:
        for raw in open(log, encoding="utf-8", errors="replace"):
            m = NEW_LINE.search(raw.rstrip("\r\n"))
            if not m:
                continue
            line = m.group(1)
            key = int(line.split()[1], 16)
            if key in have or key in seen:
                continue
            seen.add(key)
            vp = re.search(r" vp=([0-9a-f]{16}):", line)
            fp = re.search(r" fp=([0-9a-f]{16}):", line)
            need = [("V", int(vp.group(1), 16)), ("F", int(fp.group(1), 16))]
            lack = [k for k in need if k not in progs and k not in theirs]
            if lack:
                missing.append((line[:18], " ".join(f"{k}:{h:016x}" for k, h in lack)))
                continue
            new.append((line, [k for k in need if k not in progs]))
    if not a.dry_run:
        with open(progs_path, "ab") as f:
            for _, add in new:
                for k in add:
                    if k not in progs:
                        f.write(theirs[k])
                        progs[k] = theirs[k]
        with open(lines_path, "a", newline="\n") as f:
            for line, _ in new:
                f.write(line + "\n")
    print(f"{len(seen)} new pipelines in the logs: {len(new)} {'to add' if a.dry_run else 'added'}, "
          f"{len(missing)} with a program neither list has")
    for head, lack in missing:
        print(f"  {head}: needs {lack} (the player's cache/dxbc/guest_programs.bin)")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build", help="compile shader dumps into a bytecode cache")
    b.add_argument("cache", help="the cache directory to write")
    b.add_argument("sources", nargs="+", help="shader dump directories, or run directories holding hlsl/")
    b.add_argument("--check", help="another cache to compare each blob with")
    b.add_argument("--jobs", type=int, default=os.cpu_count() or 4, help="compile threads")
    l = sub.add_parser("list", help="summarise, check or merge pipeline lists")
    l.add_argument("lists", nargs="+", help="pipelines.bin files")
    l.add_argument("--cache", help="the bytecode cache the states' programs should be in")
    l.add_argument("--merge", help="write the states of all the lists to this file")
    m = sub.add_parser("remap", help="carry a pipeline list over to the programs a guest rebuild made")
    m.add_argument("cache", help="the cache directory (pipelines.bin, guest_remap.txt, both programs' files)")
    k = sub.add_parser("keys", help="a guest rebuild's keys as the game's table of known pipelines")
    k.add_argument("keys", nargs="+", help="guest_keys.txt files")
    k.add_argument("--out", default="shaders/known_pipelines.inc", help="the table to write")
    n = sub.add_parser("new", help="the new pipelines a game log names, into a guest list")
    n.add_argument("logs", nargs="+", help="dod3.log files")
    n.add_argument("--guest", required=True, help="the guest list's folder (guest_pipelines.txt, guest_programs.bin)")
    n.add_argument("--programs", action="append", help="a player's guest_programs.bin, for programs the list lacks")
    n.add_argument("--dry-run", action="store_true", help="say what would be added, add nothing")
    a = ap.parse_args()
    return {"build": cmd_build, "list": cmd_list, "remap": cmd_remap, "keys": cmd_keys, "new": cmd_new}[a.cmd](a)


if __name__ == "__main__":
    sys.exit(main())
