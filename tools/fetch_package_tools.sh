#!/bin/bash
# Fetch and build the outside program the console packager runs
# (src/install/package_ps5.cpp, docs/CONSOLES.md): UFS2Tool, which writes the
# UFS2 image a PlayStation 5's loader mounts.
#
#   bash tools/fetch_package_tools.sh
#
# UFS2Tool (SvenGDK, BSD 2-Clause; its repository is archived) is fetched at
# one pinned revision into build-tools/UFS2Tool, which git ignores, and built
# there with the .NET SDK (8 or newer). Nothing of it is in this tree, and
# nothing is installed outside that folder. The revision is the one the
# PS5_Vulkan project pins for its own titles' images.
#
# Prints the tool's path; dod3_console_package finds it there when it is
# started from this folder, or takes it from DOD3_UFS2TOOL.
set -euo pipefail
cd "$(dirname "$0")/.."
revision=b5307a60d5b4e3a68ba680e0e33cfadf05017c77
checkout=build-tools/UFS2Tool
for command in git dotnet; do
  command -v "$command" > /dev/null || { echo "fetch_package_tools: $command is needed" >&2; exit 2; }
done
major=$(dotnet --version | cut -d. -f1)
[ "$major" -ge 8 ] 2> /dev/null || { echo "fetch_package_tools: the .NET SDK 8 or newer is needed" >&2; exit 2; }
if [ ! -d "$checkout/.git" ]; then
  mkdir -p "$checkout"
  git -C "$checkout" init --quiet
  git -C "$checkout" remote add origin https://github.com/SvenGDK/UFS2Tool.git
  git -C "$checkout" fetch --quiet --depth 1 origin "$revision"
  git -C "$checkout" checkout --quiet --detach FETCH_HEAD
fi
have=$(git -C "$checkout" rev-parse HEAD)
[ "$have" = "$revision" ] || { echo "fetch_package_tools: $checkout is at $have, not $revision; remove it" >&2; exit 2; }
git -C "$checkout" diff --quiet || { echo "fetch_package_tools: $checkout has been changed; remove it" >&2; exit 2; }
if [ ! -f "$checkout/.build/UFS2Tool.dll" ] || [ "$(cat "$checkout/.build/.revision" 2> /dev/null)" != "$revision" ]; then
  DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 dotnet build "$checkout/UFS2Tool.csproj" --configuration Release \
      --output "$checkout/.build" --nologo --verbosity quiet >&2
  printf '%s\n' "$revision" > "$checkout/.build/.revision"
fi
echo "$PWD/$checkout/.build/UFS2Tool.dll"
