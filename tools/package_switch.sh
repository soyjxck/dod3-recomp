#!/bin/bash
# Lay out the Nintendo Switch download: <out>/dod3-switch/ (the zip's
# contents, laid out as on the SD card) and <out>/dod3-switch.elf
#
#   bash tools/package_switch.sh [build folder] [out folder]
#
# The build folder (default build-switch) is a build of this tree with
# ps3recomp/cmake/toolchains/switch.cmake that has made the target dod3_nsp
# (docs/CONSOLES.md). What it writes:
#
#   dod3-switch/exefs.nsp                    the program (the build's dod3.nsp): Atmosphere starts it in
#                                            place of an installed game, from
#                                            /atmosphere/contents/<that game's program id>/exefs.nsp
#   dod3-switch/switch/dod3/dod3.default.ini the starting settings (src/os/console/dod3.ini)
#   dod3-switch/switch/dod3/shaders/override/ the port's own post-processing shader
#   dod3-switch/switch/dod3/photomode_logo.default.png the photo mode's placeholder logo
#   dod3-switch/switch/dod3/LICENSE*.txt, THIRD_PARTY_NOTICES.md, NOTICE-vulkan-driver.md
#   dod3-switch/README.txt                   how to put it on the console and update it
#   dod3-switch.elf                          the linked program, for a crash's addresses (not for the zip)
#
# Nothing from the game: the installed game (game/disc, elf/EBOOT_101.ELF) is
# copied into /switch/dod3/ on the SD card by its owner. Nothing the title
# writes either: no dod3.ini, no dod3.env, no saves. A new version is copied
# over the old folder, so every file here replaces the player's copy of it.
#
# Refused: a build for an emulator (DOD3_SWITCH_EMULATOR=ON: its SPU helpers
# are plain C, slower, for an emulator that lacks an instruction the console
# has), a build with firmware code in it (the console's MP3 decoder, libsre's
# queue routines), and a Vulkan driver without the notice its builder asks to
# be carried with it (the NOTICE.md beside its libvulkan.a, or
# DOD3_SWITCH_DRIVER_NOTICE=<file>).
set -euo pipefail
cd "$(dirname "$0")/.."
build=${1:-build-switch}
out=${2:-dist/switch}

cache="$build/CMakeCache.txt"
[ -f "$cache" ] || { echo "package_switch: no $cache (configure $build with ps3recomp/cmake/toolchains/switch.cmake)"; exit 1; }
value() { sed -n "s/^$1:[A-Z]*=//p" "$cache" | head -1; }
[ "$(value PS3RECOMP_CONSOLE)" = switch ] || { echo "package_switch: $build is not a Switch build"; exit 1; }
case "$(value DOD3_SWITCH_EMULATOR)" in
  ON|1|TRUE|YES) echo "package_switch: $build is the emulator's build (DOD3_SWITCH_EMULATOR=ON); configure with -DDOD3_SWITCH_EMULATOR=OFF and build again"; exit 1 ;;
esac
nsp="$build/dod3.nsp"
elf="$build/dod3.elf"
[ -f "$nsp" ] && [ -f "$elf" ] || { echo "package_switch: no $nsp or $elf (build the target dod3_nsp)"; exit 1; }
[ "$nsp" -nt "$elf" ] || [ "$(stat -c %Y "$nsp")" = "$(stat -c %Y "$elf")" ] ||
  { echo "package_switch: $nsp is older than $elf (build the target dod3_nsp)"; exit 1; }

# No firmware code in the program (as the other packaging scripts check; the
# .nsp's sections are compressed, so the linked program is searched).
if grep -qa 'spu_ovl_mp3_1A900' "$elf"; then
  echo "package_switch: this build holds the firmware's MP3 decoder; run tools/lift_spu.sh without DOD3_FW_MP3 and build again"; exit 1
fi
if grep -qaF "holds libsre's own queue routines" "$elf"; then
  echo "package_switch: this build holds libsre's queue routines; configure with -DDOD3_FW_LIBSRE=OFF and build again"; exit 1
fi

# The driver's notice: its builder asks that it go with the binary.
driver=$(value PS3RECOMP_SWITCH_VULKAN_LIB)
notice=${DOD3_SWITCH_DRIVER_NOTICE:-$(dirname "$driver")/NOTICE.md}
[ -f "$notice" ] || { echo "package_switch: no $notice (the Vulkan driver's notice; DOD3_SWITCH_DRIVER_NOTICE names it)"; exit 1; }
grep -qi "mesa" "$notice" || { echo "package_switch: $notice does not look like the driver's notice"; exit 1; }

pkg="$out/dod3-switch"
rm -rf "$pkg"
app="$pkg/switch/dod3"
mkdir -p "$app/shaders/override"
cp "$nsp" "$pkg/exefs.nsp"
cp "$elf" "$out/dod3-switch.elf"
# (dod3.ini is the player's: the title makes it from this one at its first start;
# the Switch's GPU starts at 2x texture filtering, not the other consoles' 16x)
sed 's/^RSX_ANISO = 16$/RSX_ANISO = 2/' src/os/console/dod3.ini > "$app/dod3.default.ini"
grep -q '^RSX_ANISO = 2$' "$app/dod3.default.ini" || { echo "package_switch: dod3.default.ini has no RSX_ANISO = 16 to lower"; exit 1; }
# the photo mode's placeholder logo; a photomode_logo.png of the player's own beside dod3.ini wins
cp src/res/photomode_logo.png "$app/photomode_logo.default.png"
cp shaders/override/*.hlsl "$app/shaders/override/"
cp LICENSE "$app/LICENSE.txt"
cp THIRD_PARTY_NOTICES.md "$app/THIRD_PARTY_NOTICES.md"
cp ps3recomp/LICENSE "$app/LICENSE-ps3recomp.txt"
cp ps3recomp/third_party/fsr1/LICENSE.txt "$app/LICENSE-fidelityfx-fsr.txt"
cp ps3recomp/third_party/sgsr2/LICENSE.txt "$app/LICENSE-sgsr2.txt"
cp "$notice" "$app/NOTICE-vulkan-driver.md"
# how to put it on the console and update it, in plain words (CRLF: it is
# read on a Windows computer too)
sed 's/$/\r/' > "$pkg/README.txt" << 'TXT'
Drakengard 3 Recompiled on a Nintendo Switch (homebrew)
=======================================================

EXPERIMENTAL. What you need:
- A Switch running Atmosphere, with signature patches as usual for
  homebrew.
- About 16 GB free on the SD card (FAT32 or exFAT: no file of the game is
  over 4 GB).
- Your own copy of Drakengard 3, installed on a computer with the port's
  setup (the Windows, macOS or Linux download of this release).
- One game or app installed on the Switch that can lend its home-screen
  icon (below).

What is in this download
- switch/dod3/   the port's files for the SD card: the starting settings,
                 its shader, the licences. The game goes in here too.
- exefs.nsp      the program itself.

Why an icon is borrowed
- The game needs the memory and the rights a real installed game gets,
  which a program started from the Homebrew Menu does not have.
  Atmosphere can start a program in place of a game you have installed:
  put it in /atmosphere/contents/<that game's program id>/exefs.nsp. That
  game's icon then starts Drakengard 3. The game itself, its data and its
  saves are not changed, and deleting that folder gives the icon back.
- A program id is 16 hexadecimal digits starting with 01, for example
  0100633007D48000. DBI shows it for every installed title.

Setting it up
1. Copy the "switch" folder of this download to the root of the SD card,
   merging it with the "switch" folder already there.
2. Copy your installed game into /switch/dod3/ on the SD card. From the
   folder where the setup installed it (the one with the game and elf
   folders), copy:
     game\disc\PS3_GAME          -> /switch/dod3/game/disc/PS3_GAME
     game\disc\PS3_DISC.SFB      -> /switch/dod3/game/disc/PS3_DISC.SFB
     game\disc\game\BLES00000    -> /switch/dod3/game/disc/game/BLES00000
     elf\EBOOT_101.ELF           -> /switch/dod3/elf/EBOOT_101.ELF
   and, if you have the DLC, game\disc\game\NPUB31251 the same way.
   Leave out game\disc\game\BLES00000DATA: the port does not need it on
   the Switch, and on a computer it is links to the files above.
3. Choose the game that lends its icon, find its program id, and copy
   exefs.nsp to /atmosphere/contents/<program id>/exefs.nsp (make the
   folders; the file must be called exefs.nsp).
4. Start that game from the home screen. Do NOT hold R while starting it:
   that opens the Homebrew Menu instead. The port's launcher comes up;
   choose Play.

Updating to a new version
- Copy the new download's "switch" folder over the one on the SD card,
  letting it replace the files it has, and copy its exefs.nsp over the old
  one. Do not delete /switch/dod3 first: your game files, settings
  (dod3.ini) and saves are in it, and a new version brings none of them.

Settings
- Use Settings in the launcher or in the game's title menu, or edit
  /switch/dod3/dod3.ini with the SD card in a computer. With no dod3.ini
  the game makes one from dod3.default.ini at its next start.

Giving the icon back
- Delete /atmosphere/contents/<program id>/exefs.nsp (and the folder, if
  nothing else of yours is in it).

If something goes wrong
- The log of the last start is /switch/dod3/dod3.log (it is rewritten at
  every start: copy it off before trying again). Attach it to an issue on
  GitHub (soyjxck/dod3-recomp), with what you saw and any error code the
  Switch showed.

Licence and source
- The port is MIT (LICENSE.txt); switch/dod3/THIRD_PARTY_NOTICES.md lists
  what it is built from, and NOTICE-vulkan-driver.md is the Vulkan
  driver's notice. Its source: github.com/soyjxck/dod3-recomp at this release's
  tag, with its submodules soyjxck/ps3recomp and soyjxck/dod3-decomp at
  the commits the tag names.
TXT

# Nothing the player supplies or the title writes, and no build leftovers.
for bad in EBOOT.BIN EBOOT.ELF EBOOT_101.ELF PS3_GAME PARAM.SFO flashMP3.pic keys.txt prod.keys title.keys \
           guest_programs.bin libsre.prx dod3.ini dod3.env dod3.log gamedata; do
  if find "$pkg" -iname "$bad" | grep -q .; then echo "package_switch: $bad in the download"; exit 1; fi
done

find "$pkg" -type f -printf '%12s  %P\n' | sort -k2
(cd "$pkg" && sha256sum exefs.nsp)
echo "package_switch: $pkg (zip its contents; $pkg/README.txt is how a player sets it up)"
