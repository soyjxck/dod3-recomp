---
name: Bug report
about: Something does not work, or plays badly (crashes, slowdowns, stutter, wrong pictures)
---

**What happened**

**What you expected**

**Where in the game** (title screen, chapter, a cutscene, a menu...)

**Does it happen every time?** Since which release? Did the release before work?

**Your setup** (the log has the system, the processor, the GPU and its driver and your settings, so a few words are enough)
- Release version (the launcher's bottom line), or the commit you built:
- Started from: dod3 itself, Steam, RecompLauncher or Quiver Launcher
- Game files: the disc as an .iso or a folder, or the PSN package; which DLC; which mods

**Log** (please always attach it)
Attach `dod3.log` from the run where it happened. It is next to dod3.exe (on
Linux: next to dod3; on a Mac: `~/Library/Application Support/Drakengard 3
Recompiled/dod3.log`; on Android: `Android/data/io.github.soyjxck.dod3recomp/files/dod3.log`;
on a PlayStation 5: `/data/homebrew/PPSA93100/dod3.log`). If you started the
game again since, that run's log is `dod3.prev.log` (on a console
`dod3.before.log`).

- If the game crashed, the `[crash]` lines at the end are the most useful part.
- For a slowdown or stutter, play to the place where it happens, stay a minute,
  then quit with Quit Game: the log then says where you were and how the
  frames went.
- If the log has lines that start with `[shaders] new pipeline`, please also
  attach `guest_programs.bin` from the `cache/dxbc` folder beside the log
  (zip it first): with it those shaders can be added to the next release.
