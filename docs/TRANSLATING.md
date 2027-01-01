# Translating the launcher and the setup

The launcher (Play, Mods, DLC, Settings, Trophies) and the setup that installs
the game can speak any language that is written with Latin, Cyrillic or Greek
letters. A translation is one text file, and you can try it with a release
you have downloaded: nothing has to be built.

The `lang` folder includes Russian, Spanish, French, Turkish, Brazilian
Portuguese and [Marengen's Ukrainian translation](https://github.com/soyjxck/dod3-recomp/issues/119).
The Russian has been proofread by a native speaker,
[ASODEX-Project](https://github.com/ASODEX-Project). The Spanish and the
French are first versions and have not been read by native speakers: a
correction is as welcome as a new language, and is made the same way, by
editing the file.

What this covers: every sentence of those two windows, the messages of the
install (what a file was recognised as, what went wrong) included, and the
port's own pages and rows inside the game (below). What it does not: the
game itself (its text is in the game's own files, which translation mods
replace), the release notes the Update page shows, and the log.

## Starting a translation

1. Take [`lang/dod3.pot`](../lang/dod3.pot), the list of every string, and
   save a copy named after your language's code: `ru.po`, `de.po`, `pt-BR.po`.
   It is a gettext catalogue: [Poedit](https://poedit.net) opens it (File >
   New from POT/PO file), and so does any text editor, as UTF-8.
2. In the header at the top, set `Language:` to the code and `Plural-Forms:`
   to your language's rule. Poedit fills both in; by hand, the rules are in
   [gettext's manual](https://www.gnu.org/software/gettext/manual/html_node/Plural-forms.html).
   Russian's, for example:

   ```
   "Language: ru\n"
   "Plural-Forms: nplurals=3; plural=(n%10==1 && n%100!=11 ? 0 : n%10>=2 && n%10<=4 && (n%100<10 || n%100>=20) ? 1 : 2);\n"
   ```

   With the source and Python at hand, `python tools/lang.py new ru` writes
   the file with both set.
3. Translate each `msgstr`. One left empty stays in English, so a
   translation can be tried long before it is finished.

## Trying it

Make a folder named `lang` beside `dod3.exe` (beside `dod3` on Linux; on a
Mac, in `~/Library/Application Support/Drakengard 3 Recompiled`) and put your
file in it. Start the game: your language is in the list the first start
shows, and in Settings > System > Launcher Language after that; or write
`DOD3_UI_LANGUAGE = ru` in `dod3.ini`. The file is read again at each start.
The setup uses the same language: `dod3.exe --setup` opens it on an installed
game.

A file in that folder is used instead of the one a release was built with,
under the same name.

## The entries

```
#: src/ui/launcher.cpp
msgid "Needs {1}; {2} free."
msgstr "Нужно {1}; свободно {2}."
```

- `{1}`, `{2}` ... stand for something filled in when the sentence is shown
  (a size, a name, a count). Keep each one; put them where your language
  wants them, in any order.
- An entry with `msgid_plural` depends on a count and has one `msgstr[n]` per
  plural form of your language, in the order of its `Plural-Forms` rule:

  ```
  msgid "Checking {1} file"
  msgid_plural "Checking {1} files"
  msgstr[0] "Проверяется {1} файл"
  msgstr[1] "Проверяются {1} файла"
  msgstr[2] "Проверяется {1} файлов"
  ```

- `msgctxt` tells two uses of the same English apart: `Install` is a button,
  `Install` with the context `heading` is the name of a step and of a page.
  `Custom` has a line of its own for each row a player meets it on, with
  contexts such as `Resolution value` and `in-game: Resolution value`, so
  the word can agree with your name for the row; the plain `Custom` is
  for every other row, and for a row your file leaves empty.
- The entry with the context `language` and the text `English` is not to be
  translated as a word: give your language's own name there (`Русский`,
  `Deutsch`). It is what the Launcher Language list shows.
- `#:` says which source file a string is from, `#.` is a note for you.
- An entry marked `#, fuzzy` (Poedit's "needs work") is not used: it shows in
  English until the mark is removed.
- File and folder names, and names the player types or sees elsewhere, stay
  as they are: `dod3.ini`, `PS3_GAME`, `EBOOT.BIN`, `.pkg`, the package IDs.
  Where a sentence names a button or a page ("use Game Files", "Add Folder"),
  use the words you gave that button or page.
- Text that ends with `...` or a space keeps it.

Buttons and the Settings rows grow with their text. The menu on the left, the
tabs and the small labels at the right of a card have less room: look at each
page once in the window at its smallest size, 1280x720.

## Sending it

Open a pull request that adds `lang/<code>.po`, or attach the file to an
[issue](https://github.com/soyjxck/dod3-recomp/issues). It is built into the
next release, and the language is then chosen by itself on a system set to it.

When a later release adds or changes strings, the file in the repository is
brought up to date with them (the new ones empty, the changed ones too: they
show in English until translated); an update of the translation is welcome
the same way.

## Translating the port's in-game menus

The port adds pages and rows to the game's own menus: Graphics and System
Settings, the rows after the game's own on Visual Settings, Quit Game
and its question, Photo Mode on the Select menu, a few words in the game's
notices. The game draws them,
in its own font, among its own text, so they follow the language of the
game's text, not the launcher's.

**Which strings.** The same catalogue, `lang/<code>.po`: the entries with the
context `in-game` are what the game shows (about 110). Many have the same
English as a launcher entry ("Resolution", "On"); the two are translated
apart, so the game's menus can use the words of the game's own translation
(the Spanish ones use those of the Spanish fan translation, "Ajustes ...").
An `in-game` entry left empty shows in English.

```
msgctxt "in-game"
msgid "Graphics"
msgstr "Gráficos"
```

**Which language the game's menus use**, the first that applies:

1. `DOD3_MENU_LANGUAGE = <code>` in `dod3.ini` (or the environment);
2. a translation mod that says its language: its package has a catalogue at
   `USRDIR/PATCH/DOD3RECOMP/<code>.po` (the launcher's Mods page installs it
   with the mod's other files into the update's folder, and sets it aside
   while the mod is switched off). Its entries come first, then those of the
   `lang/<code>.po` beside the executable or built in, so a mod can bring its
   own wording, or only the file's header to say the language;
3. an enabled translation with menus (Ukrainian, Brazilian Portuguese,
   Turkish, Spanish or Russian). For Ukrainian, only the base package
   (`UK-GAME`) selects the menu language.
4. the game in French (`DOD3_LANGUAGE = fr`): French;
5. another mod that is on and replaces the game's text (its message
   packages) without saying its language: the launcher's language;
6. English.

**Letters.** The game's font has the Latin letters of its English and French
text (Latin-1, including é, ñ, ü, ç, ¿, and œ). In cases 3 to 5 the port
normally checks the letters in the `in-game` entries and falls back to
English if any are missing. The Russian mod has its own Cyrillic mapping.
The Ukrainian base package, a mod's own catalogue (case 2) and a manual
selection (case 1) bypass the stock font check. For these, make sure your
mod supplies any extra letters the menus need.

**Trying it**, without building anything: put the catalogue in the `lang`
folder beside `dod3.exe` (as for the launcher), install the mod with its
font, and write `DOD3_MENU_LANGUAGE = uk` (your code) in `dod3.ini`. Open
Settings on the title menu: Graphics, System Settings and Visual Settings
show your text; the Select menu in play has Photo Mode and Quit Game. dod3.log says
which language the pages use and why (`[menu] the Settings pages in ...`);
with `DOD3_UI_LANGUAGE_LOG=1` it also lists each `in-game` string your file
has no line for. To ship it with the mod instead, put the same file in the
package at `USRDIR/PATCH/DOD3RECOMP/<code>.po`: players then need neither the
`lang` folder nor the `dod3.ini` line, and an update of the mod updates the
strings.

The value rows' numbers and names (1280x720, MSAA 4x, Direct3D 12, Xbox)
are not translated.

**Speakers' names.** The game tells its speakers apart by the name in its
message data (`m_Name` in ALLMESSAGE and MISSIONMESSAGE): it compares that
name with the ones it knows, in Japanese, English and Chinese (Zero,
Mikhail, One, Cent, Female Soldier ...), to pick the portrait, the
speaker's talk animation and where they look. A translation that renames a
speaker there loses all of these, unless its catalogue says which English
name each of its names stands for, with the context `speaker`:

```
msgctxt "speaker"
msgid "Zero"
msgstr "Зеро"
```

The msgid is the name exactly as the English game's message data has it,
the msgstr exactly as your `m_Name` has it. What the game shows stays
yours; only its comparisons get the English name. The lines are read from
the menus' catalogue (case 2 or 1 above), so a mod ships them in its
`<code>.po`; the script package itself needs no editing. dod3.log says how
many were found (`[menu] 24 speakers' names from the catalogue`). A mod
whose script package has its own names in place of the English ones keeps
working as it is: the port changes only functions that are as the game had
them.

## Writing systems

The typeface, Inter, has Latin, Cyrillic and Greek. A translation in another
script (Chinese, Japanese, Korean, Arabic, Hebrew, Thai ...) needs a typeface
added for it, and the last three need text laid out in ways the windows do not
do yet: open an issue first.

## For changes to the source

A sentence the launcher or the setup shows goes through `src/lang.h`:
`tr("...")`, `trf("... {1} ...", value)` for one with parts filled in,
`trnf(n, "{1} file", "{1} files", n)` for one that depends on a count,
`trc("context", "...")` where the same English is two things, and
`TR_NOOP("...")` in a table whose text is passed to `tr()` where it is drawn.
A sentence is one string: it is not joined from translated pieces. The game's
menus' text is looked up by `trg()` (its `in-game` entries): `TRG_NOOP("...")`
marks a string both the launcher and the game show (a Settings row),
`TRC_NOOP("in-game", "...")` one only the game shows, and
`trgc("in-game: ...", "...")` the game's own wording of one use of it.

`python tools/lang.py update` writes `lang/dod3.pot` again from those calls
and brings every `lang/*.po` in line; `python tools/lang.py check` fails when
that has not been done, or when a translation has a placeholder its English
lacks. `python tools/lang.py pseudo <folder>/lang/qps.po` writes a made-up
translation of every string for tests: with `DOD3_UI_LANGUAGE=qps`, anything
still in plain English on a page was not marked, and `DOD3_UI_LANGUAGE_LOG=1`
lists those strings in the log.
