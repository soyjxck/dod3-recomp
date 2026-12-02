#!/bin/bash
# The installer's PlayStation 4 target (src/install/package_ps4.cpp), checked
# on this machine: packages made of small made-up data are read back and
# compared file by file. Nothing here is the game's.
#
#   bash tools/package_ps4_test.sh [work folder]
#
# 1. param.sfo as the writer makes it against the one PkgTool makes of the
#    same values, byte for byte.
# 2. A package of a made-up title: folders three deep, two folders of one
#    name under different parents, names with spaces, an empty file, a 64 MiB
#    file of noise, a param.sfo in the list that must not be the one used;
#    the files read from where they lie. Then
#      - the target's own read-back (the package's digests and signatures,
#        every file compared inside the package, nothing extracted);
#      - the same by another road: the package extracted and every file
#        hashed against its source, the icon and param.sfo out of the
#        package's own entries;
#      - the size the writer foretold against the package's.
# 3. A run the progress function stops: no package may be left.
# 4. A copy of the package with sixteen bytes changed: the read-back must
#    refuse it.
# 5. The installer's program, dod3_console_package ps4, on a made-up title
#    folder and a made-up installed game: it must write, read back and leave
#    a package named after the title id; then --check on that package.
#
# Needs PkgTool with the pkg_compare verb (ps3recomp/tools/ps4/build-pkgtool.sh)
# and a C++ compiler.
#   PKGTOOL    PkgTool.Core(.exe); default: build-pkgtool.sh's output in
#              $PS4_ROOT/pkgtool (ps3recomp/tools/ps4/env.sh)
#   DRIVER     tools/package_ps4_test.cpp + src/install/package_ps4.cpp, built
#   PACKAGER   dod3_console_package, built (cmake --build <dir> --target
#              dod3_console_package)
# Both programs are compiled here when they are not named (Linux); on Windows
# (Git Bash) name the ones MSVC built.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
work=${1:-build-ps4-pkgtest}
rm -rf "$work"
mkdir -p "$work/data" "$work/out" "$work/back"
work=$(cd "$work" && pwd)
if [ -n "${PKGTOOL:-}" ]; then
    pkgtool=$PKGTOOL
else
    source "$root/ps3recomp/tools/ps4/env.sh"
    pkgtool="$PS4_ROOT/pkgtool/PkgTool.Core"
fi
[ -f "$pkgtool" ] || { echo "no PkgTool at $pkgtool (ps3recomp/tools/ps4/build-pkgtool.sh builds it)" >&2; exit 1; }
export DOD3_PKGTOOL=$pkgtool
cxx=(${CXX:-c++} -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS:-})
src="$root/src/install"
driver=${DRIVER:-}
if [ -z "$driver" ]; then
    driver="$work/package_ps4_test"
    "${cxx[@]}" "$root/tools/package_ps4_test.cpp" "$src/package_ps4.cpp" -o "$driver"
fi
packager=${PACKAGER:-}
if [ -z "$packager" ]; then
    packager="$work/dod3_console_package"
    "${cxx[@]}" "$src/console_package_main.cpp" "$src/console_package.cpp" "$src/package_ps5.cpp" "$src/package_ps4.cpp" -o "$packager"
fi
# a path as the native programs take it inside a file (Git Bash only rewrites arguments)
native() { if command -v cygpath > /dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi; }

# 1. param.sfo
"$driver" sfo TEST00001 "A Test Title" 01.23 "$work/ours.sfo"
"$pkgtool" sfo_new "$work/theirs.sfo"
entry() { "$pkgtool" sfo_setentry "$work/theirs.sfo" "$1" --type "$2" --maxsize "$3" --value "$4" > /dev/null; }
entry APP_TYPE Integer 4 1;           entry APP_VER Utf8 8 01.23
entry ATTRIBUTE Integer 4 0x2;        entry CATEGORY Utf8 4 gd
entry CONTENT_ID Utf8 48 IV0000-TEST00001_00-ATESTTITLE000000
entry DOWNLOAD_DATA_SIZE Integer 4 0; entry SYSTEM_VER Integer 4 0
entry TITLE Utf8 128 "A Test Title";  entry TITLE_ID Utf8 12 TEST00001
entry VERSION Utf8 8 01.23
cmp "$work/ours.sfo" "$work/theirs.sfo" && echo "1. param.sfo: identical to PkgTool's ($(stat -c %s "$work/ours.sfo") bytes)"

# 2. a package and back
d="$work/data"
mkdir -p "$d/title/sce_sys" "$d/game/disc/PS3_GAME/USRDIR/Model" "$d/game/disc/PS3_GAME/USRDIR/Bake/Model" "$d/elf"
head -c 3000000 /dev/urandom > "$d/title/eboot.bin"
head -c 20000 /dev/urandom > "$d/title/sce_sys/icon0.png"
printf 'not the one\n' > "$d/title/sce_sys/param.sfo"
printf '[settings]\n' > "$d/title/dod3.ini"
head -c 67108864 /dev/urandom > "$d/game/disc/PS3_GAME/USRDIR/big file.bin"
head -c 70001 /dev/urandom > "$d/game/disc/PS3_GAME/USRDIR/Model/a.xxx"
head -c 65536 /dev/urandom > "$d/game/disc/PS3_GAME/USRDIR/Bake/Model/a.xxx"
: > "$d/game/disc/PS3_GAME/USRDIR/Bake/empty.bin"
head -c 1 /dev/urandom > "$d/elf/EBOOT_101.ELF"
list="$work/list.txt"
nd=$(native "$d")
{ printf 'eboot.bin\t%s\n' "$nd/title/eboot.bin"
  printf 'sce_sys/icon0.png\t%s\n' "$nd/title/sce_sys/icon0.png"
  printf 'sce_sys/param.sfo\t%s\n' "$nd/title/sce_sys/param.sfo"
  printf 'dod3.ini\t%s\n' "$nd/title/dod3.ini"
  ( cd "$d" && find game elf -type f | sort ) | while read -r f; do printf '%s\t%s\n' "$f" "$nd/$f"; done
} > "$list"
"$driver" pkg TEST00001 "A Test Title" 01.23 "$list" "$work/out" "$work/pkgwork" > "$work/driver.txt"
echo "2. steps reported: $(sed 's/^[0-9]*% //; s/ ([0-9]* s)//' "$work/driver.txt" | tr -d '\r' | uniq | tr '\n' ';')"
package="$work/out/IV0000-TEST00001_00-ATESTTITLE000000.pkg"
[ -f "$package" ] || { echo "no package under its content id's name" >&2; exit 1; }
"$driver" verify TEST00001 "A Test Title" 01.23 "$list" "$package" "$work/pkgwork" > "$work/verify.txt" ||
    { echo "the read-back refused a good package" >&2; exit 1; }
echo "   read back: $(tail -1 "$work/verify.txt" | tr -d '\r' | sed 's/^[0-9]*% //; s/ ([0-9]* s)//')"
foretold=$("$driver" size "$list" | tr -d '\r')
"$pkgtool" pkg_extract --passcode 00000000000000000000000000000000 "$package" "$work/back" > "$work/extract.log" 2>&1 ||
    { tail -5 "$work/extract.log" >&2; exit 1; }
# the files are under the folder the tool names after the package's image
back=$(dirname "$(find "$work/back" -name eboot.bin | head -1)")
# (the icon and param.sfo are not files of the package's file system but
# entries of the package itself: they are taken out by their index)
mkdir -p "$back/sce_sys"
"$pkgtool" pkg_listentries "$package" > "$work/entries.txt"
index_of() { awk -v name="$1" '{ sub(/\r$/, "") } $NF == name { print $4 }' "$work/entries.txt"; }
"$pkgtool" pkg_extractentry "$package" "$(index_of ICON0_PNG)" "$back/sce_sys/icon0.png" > /dev/null
"$pkgtool" pkg_extractentry "$package" "$(index_of PARAM_SFO)" "$work/back.sfo" > /dev/null
grep -q -a "TEST00001" "$work/back.sfo" && grep -q -a "A Test Title" "$work/back.sfo" ||
    { echo "the package's param.sfo does not carry the title" >&2; exit 1; }
bad=0; n=0
while IFS=$'\t' read -r path source; do
    [ "$path" = sce_sys/param.sfo ] && continue
    n=$((n + 1))
    if [ ! -f "$back/$path" ] || [ "$(sha256sum < "$source")" != "$(sha256sum < "$back/$path")" ]; then
        echo "differs or missing: $path" >&2; bad=$((bad + 1))
    fi
done < "$list"
size=$(stat -c %s "$package")
find "$back" -type f | sed "s|$back/||" | sort > "$work/back.txt"
cut -f1 "$list" | sort > "$work/listed.txt"
echo "   extracted: $n files, $bad differ; in the package beside the list: $(comm -23 "$work/back.txt" "$work/listed.txt" | tr '\n' ' ')"
echo "   package: $size bytes, foretold $foretold"
[ "$bad" -eq 0 ]
[ "$foretold" -ge "$size" ] && [ $((foretold - size)) -lt 8388608 ] || { echo "the foretold size is off" >&2; exit 1; }

# 3. a stopped run leaves nothing
mkdir -p "$work/out2"
if PACKAGE_PS4_TEST_CANCEL=1 "$driver" pkg TEST00001 "A Test Title" 01.23 "$list" "$work/out2/stopped.pkg" "$work/pkgwork" > "$work/stopped.txt" 2>&1; then
    echo "a stopped run reported success" >&2; exit 1
fi
[ -z "$(ls "$work/out2")" ] || { echo "a stopped run left $(ls "$work/out2")" >&2; exit 1; }
echo "3. stopped run: $(tail -1 "$work/stopped.txt" | tr -d '\r'); nothing left"

# 4. a damaged package is refused
cp "$package" "$work/out2/damaged.pkg"
printf 'sixteen bytes!!!' | dd of="$work/out2/damaged.pkg" bs=1 seek=$((size / 2)) conv=notrunc status=none
if "$driver" verify TEST00001 "A Test Title" 01.23 "$list" "$work/out2/damaged.pkg" "$work/pkgwork" > "$work/damaged.txt" 2>&1; then
    echo "the read-back passed a damaged package" >&2; exit 1
fi
echo "4. damaged package: $(tail -1 "$work/damaged.txt" | tr -d '\r' | cut -c1-150)"
rm -f "$work/out2/damaged.pkg"

# 5. the installer's program
t="$work/data/title2"; g="$work/data/base"
mkdir -p "$t/sce_sys" "$t/sce_module" "$g/game/disc/PS3_GAME/USRDIR" "$g/game/disc/game/BLES00000/USRDIR" \
         "$g/game/disc/game/NPUB31251/USRDIR" "$g/game/disc/game/BLES00000DATA/USRDIR" "$g/game/disc/cache" "$g/elf"
head -c 2000000 /dev/urandom > "$t/eboot.bin"
head -c 20000 /dev/urandom > "$t/sce_sys/icon0.png"
"$driver" sfo TEST00002 "Another Test Title" 00.07 "$t/sce_sys/param.sfo"
head -c 3000 /dev/urandom > "$t/sce_module/libc.prx"
head -c 900 /dev/urandom > "$g/game/disc/PS3_GAME/PARAM.SFO"
head -c 5000000 /dev/urandom > "$g/game/disc/PS3_GAME/USRDIR/a.bin"
head -c 100 /dev/urandom > "$g/game/disc/PS3_DISC.SFB"
head -c 300000 /dev/urandom > "$g/game/disc/game/BLES00000/USRDIR/update.bin"
head -c 400000 /dev/urandom > "$g/game/disc/game/NPUB31251/USRDIR/dlc.bin"
head -c 1000 /dev/urandom > "$g/game/disc/game/BLES00000DATA/USRDIR/left-out.bin"
head -c 1000 /dev/urandom > "$g/game/disc/cache/left-out.bin"
head -c 70000 /dev/urandom > "$g/elf/EBOOT_101.ELF"
mkdir -p "$work/cli"
"$packager" ps4 --title "$t" --game "$g" --out "$work/cli" > "$work/cli.txt" 2>&1 || { tail -5 "$work/cli.txt" >&2; exit 1; }
[ -f "$work/cli/TEST00002.pkg" ] || { echo "the installer left no TEST00002.pkg" >&2; exit 1; }
grep -q "^read back" "$work/cli.txt" || { echo "the installer did not read its package back" >&2; exit 1; }
"$packager" ps4 --title "$t" --game "$g" --out "$work/cli" --check "$work/cli/TEST00002.pkg" > "$work/cli-check.txt" 2>&1 ||
    { tail -5 "$work/cli-check.txt" >&2; exit 1; }
"$pkgtool" pkg_extract --passcode 00000000000000000000000000000000 "$work/cli/TEST00002.pkg" "$work/back2" > /dev/null 2>&1
back2=$(dirname "$(find "$work/back2" -name eboot.bin | head -1)")
[ -f "$back2/game/disc/game/NPUB31251/USRDIR/dlc.bin" ] && [ ! -e "$back2/game/disc/game/BLES00000DATA" ] && [ ! -e "$back2/game/disc/cache" ] ||
    { echo "the installer's package does not hold what it should" >&2; exit 1; }
echo "5. dod3_console_package ps4: $(head -1 "$work/cli.txt" | tr -d '\r' | cut -c1-120)"
echo "   $(grep '^read back' "$work/cli.txt" | tr -d '\r' | cut -c1-120); --check passes; $(ls "$work/cli" | tr '\n' ' ')"

# 6. more than 8,190 files: the image's table from a path to its file takes
# a second block, which the package tool once wrote in a way its own reader
# refused (ps3recomp/tools/ps4/build-pkgtool.sh, the third correction)
m="$work/data/many"
mkdir -p "$m/a" "$m/b"
( cd "$m/a" && seq -f "f%05g.bin" 1 4500 | xargs touch )
( cd "$m/b" && seq -f "f%05g.bin" 1 4500 | xargs touch )
head -c 100000 /dev/urandom > "$m/a/f00001.bin"
head -c 65537 /dev/urandom > "$m/b/f04500.bin"
nm=$(native "$m")
{ head -4 "$list"
  ( cd "$m" && find a b -type f | sort ) | while read -r f; do printf 'game/%s\t%s\n' "$f" "$nm/$f"; done
} > "$work/many.txt"
mkdir -p "$work/out3"
"$driver" pkg TEST00001 "A Test Title" 01.23 "$work/many.txt" "$work/out3/many.pkg" "$work/pkgwork" > /dev/null
"$driver" verify TEST00001 "A Test Title" 01.23 "$work/many.txt" "$work/out3/many.pkg" "$work/pkgwork" > "$work/many-verify.txt" ||
    { echo "a package of 9,000 files does not read back" >&2; exit 1; }
echo "6. 9,003 files: $(tail -1 "$work/many-verify.txt" | tr -d '\r' | sed 's/^[0-9]*% //; s/ ([0-9]* s)//')"
rm -rf "$m" "$work/out3"
echo "all passed"
