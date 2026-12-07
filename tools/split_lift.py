#!/usr/bin/env python3
"""split_lift.py <out dir> <parts> <lifted file> ...: each lifted file compiled as <parts> translation units.

The lifter cuts its C++ every 600,000 lines (ppu_lifter.py --chunk-lines): for this game 14 files of 35 to 50 MB,
each of which takes one to three minutes and several GB of memory to compile, so a build can only run a few at a
time. This cuts each file again, between two functions, into <parts> pieces of about the same size, which compile
in parallel with less memory each. CMake runs it at configure time on the lift it builds (DOD3_LIFT_PARTS).

  <out dir>/<k>/<name>   piece k (from 0) of the lifted file <name>: the file's preamble (the includes and the
                         static inline helpers before its first function, which every piece needs; the lifter
                         writes the same preamble into each of its own files for the same reason) and its share of
                         the functions. Piece 0 is the file's own beginning; the last piece keeps what follows the
                         last function (in the lift's last file, the function table).

The pieces hold the file's functions once each, in the file's order; the script checks that they put together
give the file back. A piece is written only when its text changed, so after gen.py has renamed a few hooked
functions (a new native body) the other pieces keep their times and ninja compiles only the changed ones. Files of
an earlier run that are not pieces of this one are deleted. Line endings are kept as the lift has them."""
import os
import re
import sys

# a lifted function's first line (ppu_lifter.py, _function_def_lines): "void func_XXXXXXXX(ppu_context* ctx) {",
# with _lifted for a hooked one, a prefix for another image, __attribute__((weak)) in a weak lift
RX_DEF = re.compile(rb"^void [^\r\n(]*\(ppu_context\* ctx\) \{", re.M)


def pieces(text, parts):
    """The pieces of one lifted file: [text of piece 0, text of piece 1, ...]."""
    defs = list(RX_DEF.finditer(text))
    if not defs:
        return [text]
    pre = defs[0].start()
    # where function i's lines begin: just after the closing line of function i-1 (any comment or declaration
    # the lifter writes before a function goes with it)
    starts = [pre]
    for prev, cur in zip(defs, defs[1:]):
        close = text.rfind(b"\n}", prev.end(), cur.start())
        if close < 0:
            sys.exit("split_lift: no closing brace between two functions at byte %d" % cur.start())
        starts.append(text.index(b"\n", close + 2) + 1)
    body = len(text) - pre
    cuts = []
    i = 1
    for k in range(1, parts):
        want = pre + body * k // parts
        while i < len(starts) and starts[i] < want:
            i += 1
        if i >= len(starts):
            break
        if not cuts or starts[i] > cuts[-1]:
            cuts.append(starts[i])
    preamble = text[:pre]
    bounds = [0] + cuts + [len(text)]
    out = [text[bounds[0]:bounds[1]]]
    out += [preamble + text[a:b] for a, b in zip(bounds[1:], bounds[2:])]
    if out[0] + b"".join(p[pre:] for p in out[1:]) != text:
        sys.exit("split_lift: the pieces do not give the file back")
    return out


def write_if_changed(path, data):
    try:
        with open(path, "rb") as f:
            if f.read() == data:
                return False
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)
    return True


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    out_dir = os.path.abspath(sys.argv[1])
    parts = int(sys.argv[2])
    if parts < 2:
        sys.exit("split_lift: parts must be 2 or more")
    keep = set()
    written = n_pieces = 0
    names = set()
    for src in sys.argv[3:]:
        name = os.path.basename(src)
        if name in names:
            sys.exit("split_lift: two lifted files named %s" % name)
        names.add(name)
        with open(src, "rb") as f:
            text = f.read()
        for k, piece in enumerate(pieces(text, parts)):
            path = os.path.join(out_dir, str(k), name)
            keep.add(os.path.normcase(path))
            written += write_if_changed(path, piece)
            n_pieces += 1
    removed = 0
    for root, dirs, files in os.walk(out_dir, topdown=False):
        for f in files:
            p = os.path.join(root, f)
            if os.path.normcase(p) not in keep:
                os.remove(p)
                removed += 1
        if root != out_dir and not os.listdir(root):
            os.rmdir(root)
    print("split_lift: %d lifted file(s) into %d piece(s) in %s; %d written, %d unchanged, %d removed"
          % (len(names), n_pieces, out_dir, written, n_pieces - written, removed))


if __name__ == "__main__":
    main()
