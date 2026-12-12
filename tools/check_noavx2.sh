#!/bin/bash
# check_noavx2.sh <program> -- does a NoAVX2 build hold an instruction that a
# processor without AVX2 (x86-64-v2: SSE4.2 and POPCNT) does not have?
#
#   bash tools/check_noavx2.sh build-noavx2/dod3.exe     (Windows, Git Bash)
#   bash tools/check_noavx2.sh build-linux-noavx2/dod3   (Linux)
#
# The program's code is disassembled and every FMA, AVX2, BMI2, LZCNT and
# other VEX/EVEX-encoded instruction is listed. Some are allowed: on Windows
# the C++ library's vectorised algorithms (__std_find_trivial and friends)
# and the C runtime's own start-up, which ask the processor first and are
# named through the PDB beside the program; on Linux SDL3's two AVX2
# blitters (Blit8888to8888Pixel[Alpha]SwizzleAVX2, linked in with
# -DDOD3_SDL3_STATIC=ON), which SDL picks only when SDL_HasAVX2() says the
# processor has it (SDL_blit_N.c, SDL_blit_A.c). TZCNT is allowed everywhere:
# compilers write it for a BSF whose input is not zero, and a processor
# without BMI1 runs it as that BSF. The exit status is 1 when anything else
# is found; the first few are printed with their addresses.
#
# On Windows a few hits may be data the disassembler read as code (jump
# tables kept in .text): those show as VEX instructions with no function
# name and with operands no compiler writes for x86-64-v2 (an EVEX mask
# {%k1}, a register above %r15). They are counted apart and do not fail the
# check; any FMA, AVX2 or BMI2 instruction with no name does.
set -euo pipefail
prog=${1:?usage: check_noavx2.sh <program>}
case "$prog" in
  *.exe)
    llvm=${LLVM_BIN:-/c/Program Files/LLVM/bin}
    objdump=("$llvm/llvm-objdump.exe"); symbolizer=("$llvm/llvm-symbolizer.exe")
    [ -x "${objdump[0]}" ] || objdump=(llvm-objdump)
    [ -x "${symbolizer[0]}" ] || symbolizer=(llvm-symbolizer)
    pe=1;;
  *) objdump=(${OBJDUMP:-objdump}); pe=;;
esac
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

fma='^v?fn?m(add|sub)(sub|add)?[0-9a-z]*$'
avx2_only='^v(pbroadcast[bwdq]|broadcasti128|perm2i128|permd|permq|permps|permpd|inserti128|extracti128|p?gather[dq]{2}|gather[dq]p[sd]|pmaskmov[dq]|ps[lr]lv[dq]|psravd|pblendd)$'
bmi2='^(shlx|shrx|sarx|rorx|mulx|pdep|pext|bzhi)[lq]?$'
bmi1='^(andn|bextr|blsi|blsmsk|blsr)[lq]?$'
other='^(lzcnt[wlq]?|movbe[wlq]?)$'

# "address function mnemonic operands" for every instruction of interest.
# objdump names the function of an ELF program in its "<name>:" lines; a
# PE program's names come from the PDB through llvm-symbolizer below.
"${objdump[@]}" -d --no-show-raw-insn "$prog" |
  awk '
    /^[0-9a-f]+ <.*>:$/ { fn = $2; sub(/^</, "", fn); sub(/>:$/, "", fn); next }
    /^ *[0-9a-f]+:[ \t]/ {
      n++; a = $1; sub(/:$/, "", a); m = $2
      if (m ~ /^v[a-z]/ || m ~ /^(shlx|shrx|sarx|rorx|mulx|pdep|pext|bzhi|andn|bextr|blsi|blsmsk|blsr|lzcnt|movbe)/) {
        $1 = ""; $2 = ""; print a, (fn == "" ? "?" : fn), m, $0
      }
    }
    END { print n + 0 > "'"$work"'/total" }' > "$work/hits.txt"

if [ -n "$pe" ] && [ -s "$work/hits.txt" ]; then
  awk '{ print "0x" $1 }' "$work/hits.txt" |
    "${symbolizer[@]}" --obj="$prog" --functions=short --no-inlines 2>/dev/null |
    awk 'NR % 3 == 1 { gsub(/ /, "_"); print ($0 == "" || $0 == "??" ? "?" : $0) }' > "$work/names.txt"
  paste -d' ' <(cut -d' ' -f1 "$work/hits.txt") "$work/names.txt" <(cut -d' ' -f3- "$work/hits.txt") > "$work/named.txt"
  mv "$work/named.txt" "$work/hits.txt"
fi

# Allowed: code that asks the processor first (the C++ library's vectorised
# algorithms, the C runtime's processor check, SDL3's AVX2 blitters).
allowed_fn='__std_|__isa_available|__scrt_|_Traits_find|^Blit8888to8888Pixel(Alpha)?SwizzleAVX2$'
awk -v ok="$allowed_fn" '$2 !~ ok' "$work/hits.txt" > "$work/left.txt"
asks=$(( $(wc -l < "$work/hits.txt") - $(wc -l < "$work/left.txt") ))
# An EVEX-encoded instruction (a mask {%k1}, a broadcast {1to8}, a register
# above 15) with no function name is data: nothing built for x86-64-v2 or v3
# is EVEX. It goes with the other nameless data below.
evex='\{%k[0-7]\}|\{1to[0-9]+\}|%zmm|%[xy]mm(1[6-9]|2[0-9]|3[01])\b|%r(1[6-9]|2[0-9]|3[01])[dwb]?\b'
awk '$2 == "?"' "$work/left.txt" | grep -E "$evex" > "$work/evexdata.txt" || true
grep -vxFf "$work/evexdata.txt" "$work/left.txt" > "$work/left2.txt" || true
mv "$work/left2.txt" "$work/left.txt"
# NOAVX2_KNOWN=<hex address>[,<hex address>...]: nameless hits verified by
# hand as data (an MSVC jump table in .text: 4-byte RVAs pointing back into
# the function before it, read as an instruction), not counted. Each listed
# address must still be nameless; any other hit fails as before.
if [ -n "${NOAVX2_KNOWN:-}" ]; then
  : > "$work/known.txt"
  for a in ${NOAVX2_KNOWN//,/ }; do
    a=${a#0x}
    awk -v a="$a" '$1 == a && $2 == "?"' "$work/left.txt" >> "$work/known.txt"
  done
  if [ -s "$work/known.txt" ]; then
    grep -vxFf "$work/known.txt" "$work/left.txt" > "$work/left2.txt" || true
    mv "$work/left2.txt" "$work/left.txt"
    echo "  known data (NOAVX2_KNOWN, not counted): $(cut -d' ' -f1,3- "$work/known.txt" | tr '\n' ';')"
  fi
fi
echo "$prog: $(cat "$work/total") instructions, $(wc -l < "$work/hits.txt") VEX/BMI/LZCNT among them, $asks in code that asks the processor first"

bad=0
group() {   # name mnemonic-pattern
  awk -v p="$2" '$3 ~ p' "$work/left.txt" > "$work/$1.txt"
  local n; n=$(wc -l < "$work/$1.txt")
  printf '  %-10s %d\n' "$1" "$n"
  if [ "$n" -gt 0 ]; then bad=1; head -5 "$work/$1.txt" | sed 's/^/      /'; fi
}
group fma "$fma"
group avx2 "$avx2_only"
awk '$3 ~ /^vp/ && /%ymm/' "$work/left.txt" > "$work/ymmint.txt"
n=$(wc -l < "$work/ymmint.txt"); printf '  %-10s %d\n' "avx2-ymm" "$n"
if [ "$n" -gt 0 ]; then bad=1; head -5 "$work/ymmint.txt" | sed 's/^/      /'; fi
group bmi2 "$bmi2"
group bmi1 "$bmi1"
group lzcnt-movbe "$other"
# The rest of the VEX/EVEX instructions (AVX1 and up): code only when a
# function owns them; nameless ones on Windows are data read as code.
awk '$3 ~ /^v[a-z]/' "$work/left.txt" | grep -vE "$(echo "$fma" | sed 's/^\^//; s/\$$//')" > "$work/vex.txt" || true
if [ -n "$pe" ]; then
  awk '$2 != "?"' "$work/vex.txt" > "$work/vexcode.txt"
  { awk '$2 == "?"' "$work/vex.txt"; cat "$work/evexdata.txt"; } > "$work/vexdata.txt"
else
  cat "$work/vex.txt" "$work/evexdata.txt" > "$work/vexcode.txt"; : > "$work/vexdata.txt"
fi
n=$(wc -l < "$work/vexcode.txt"); printf '  %-10s %d\n' "vex" "$n"
if [ "$n" -gt 0 ]; then bad=1; head -5 "$work/vexcode.txt" | sed 's/^/      /'; fi
# The lifted code has no names either, so more than a handful is code after
# all (the normal build has millions).
n=$(wc -l < "$work/vexdata.txt")
if [ "$n" -gt 32 ]; then
  bad=1; printf '  %-10s %d without a function name: too many to be data\n' "vex" "$n"; head -5 "$work/vexdata.txt" | sed 's/^/      /'
elif [ "$n" -gt 0 ]; then
  printf '  %-10s %d (no function: data in .text, not counted)\n' "vex-data" "$n"; head -5 "$work/vexdata.txt" | sed 's/^/      /'
fi
if [ "$bad" -ne 0 ]; then
  echo "check_noavx2: $prog holds instructions a processor without AVX2 does not have"
  exit 1
fi
echo "check_noavx2: nothing a processor without AVX2 lacks, outside code that asks first"
