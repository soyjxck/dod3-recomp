"""Run with python tools/test_translation_mods.py <path-to-dod3> [--launcher].

Use the installer's --scan command on synthetic ZIP and debug PKG mods.
The fake assets contain no game data. --scan returns 1 without a disc.
With a desktop display, --launcher also exercises the translation switches
against an isolated temporary install.
"""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile


def debug_pkg(path, name, data, cid=b"UP0082-BLUS31197_00-TEST000000000000", extra=()):
    # A homebrew package with a zero QA digest (install/pkg.cpp).
    files = [(name, data), *extra]
    plain = bytearray(32 * len(files))
    for i, (filename, payload) in enumerate(files):
        encoded = filename.encode()
        struct.pack_into(">IIQQII", plain, 32 * i, len(plain), len(encoded),
                         len(plain) + len(encoded), len(payload), 1, 0)
        plain.extend(encoded)
        plain.extend(payload)
    header = bytearray(128)
    struct.pack_into(">IHH", header, 0, 0x7F504B47, 0, 1)
    struct.pack_into(">IQQQ", header, 20, len(files), 128 + len(plain) + 32, 128, len(plain))
    header[48:48 + len(cid)] = cid
    mask = b"".join(hashlib.sha1(bytes(56) + struct.pack(">Q", i)).digest()[:16]
                    for i in range((len(plain) + 15) // 16))
    package = header + bytes(a ^ b for a, b in zip(plain, mask))
    path.write_bytes(package + hashlib.sha1(package).digest() + bytes(12))


def strings(text, wide=False):
    word = text + b"\0"
    if wide:
        return (struct.pack(">i", -len(word)) + word.decode("latin1").encode("utf-16-be")) * 4
    return (struct.pack(">i", len(word)) + word) * 4


def check_switches(exe):
    exe = Path(exe).resolve()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        game = root / "game"
        patch = game / "disc/game/BLES00000/USRDIR/PATCH/SQEX03GAME/COOKEDPS3"
        base_file = patch / "ALLMESSAGE_SF.XXX"
        dlc_path = "USRDIR/DLC/ADDSCENARIO01/RESULT_DLC.XXX"
        dlc_file = game / "mods/game/NPUB31251" / dlc_path
        # Minimal markers for installed(). No game code is run.
        for path in (root / "elf/EBOOT_101.ELF", game / "disc/PS3_GAME/PARAM.SFO",
                     game / "disc/PS3_GAME/USRDIR/SQEX03GAME/PS3TOC.TXT",
                     patch / "COALESCED_INT.BIN", base_file):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"original")
        debug_pkg(root / "base.pkg", "USRDIR/PATCH/SQEX03GAME/COOKEDPS3/ALLMESSAGE_SF.XXX",
                  b"game", b"UP0082-BLUS31197_00-UKRPROTO00000001")
        debug_pkg(root / "dlc.pkg", dlc_path, b"uk", b"UP0082-NPUB31251_00-UKRPROTO00000001",
                  extra=[("USRDIR/DLC/ADDSCENARIO02/RESULT_DLC.XXX", b"second")])
        debug_pkg(root / "other-RU.pkg", dlc_path, b"ru", b"UP0082-NPUB31251_00-TEST000000000000")
        env = dict(os.environ, DOD3_INSTALL_BASE=folder, DOD3_UPDATE_CHECK="0", DOD3_LAUNCHER="1",
                   DOD3_LAUNCHER_OPEN="mods", DOD3_LAUNCHER_AUTO="quit", DOD3_UI_LANGUAGE="en",
                   DOD3_LOG_STDERR="1")

        def install(name):
            subprocess.run([exe, "--install", root / name], cwd=root, env=env,
                           check=True, timeout=30, capture_output=True)

        def switch(action, error=None):
            # The launcher's Quit action returns 1 on Linux.
            result = subprocess.run([exe], env=dict(env, DOD3_LAUNCHER_SWITCH=action),
                                    cwd=root, capture_output=True, timeout=30)
            assert result.returncode in (0, 1), result
            if sys.platform.startswith("linux"):
                assert b"[launcher]" in result.stderr, result
                if error:
                    assert error in result.stderr, result

        def off(part):
            return (game / "modfiles" / (part + ".off")).is_file()

        install("base.pkg")
        switch("ukrainian:off")
        assert off("UK-GAME") and base_file.read_bytes() == b"original"
        install("dlc.pkg")
        assert off("UK-GAME") and off("UK-DLC") and not dlc_file.exists(), "new DLC ignored the disabled card"
        install("other-RU.pkg")
        switch("ukrainian:on", b"both replace")
        assert off("UK-GAME") and off("UK-DLC"), "DLC conflict left only part of the group enabled"
        assert base_file.read_bytes() == b"original" and dlc_file.read_bytes() == b"ru"
        switch("russian:off")
        # Use the actual traversal order. Block the second DLC move after
        # both the base package and the first DLC file have moved.
        entries = (game / "modfiles/UK-DLC.txt").read_text().splitlines()
        assert len(entries) == 2 and all(entry.startswith("tree/") for entry in entries)
        live = [game / "mods" / entry[5:] for entry in entries]
        aside = [game / "modfiles/UK-DLC/off" / entry for entry in entries]

        def fail_second_move(action, sources, destinations):
            contents = [path.read_bytes() for path in sources]
            blocker = destinations[1].parent
            blocker.parent.mkdir(parents=True, exist_ok=True)
            blocker.write_bytes(b"block")
            switch(action, b"could not move")
            assert not destinations[0].exists(), "first DLC file was not rolled back"
            assert [path.read_bytes() for path in sources] == contents
            blocker.unlink()

        fail_second_move("ukrainian:on", aside, live)
        assert off("UK-GAME") and off("UK-DLC") and base_file.read_bytes() == b"original"
        switch("ukrainian:on")
        assert not off("UK-GAME") and not off("UK-DLC")
        assert base_file.read_bytes() == b"game" and dlc_file.read_bytes() == b"uk"
        fail_second_move("ukrainian:off", live, aside)
        assert not off("UK-GAME") and not off("UK-DLC") and base_file.read_bytes() == b"game"
        # A marker write can fail after the original update file has
        # already been restored. Both moves must be undone in reverse.
        blocked_marker = game / "modfiles/UK-GAME.off.tmp"
        blocked_marker.mkdir()
        switch("ukrainian:off", b"could not write")
        assert not off("UK-GAME") and not off("UK-DLC") and base_file.read_bytes() == b"game"
        blocked_marker.rmdir()
        # Mixed installations created by older versions must still switch off.
        switch("UK-DLC:off")
        assert not off("UK-GAME") and off("UK-DLC")
        # An interrupted activation left one file live despite UK-DLC.off.
        contents = [path.read_bytes() for path in aside]
        live[0].parent.mkdir(parents=True, exist_ok=True)
        aside[0].rename(live[0])
        switch("ukrainian:off")
        assert off("UK-GAME") and off("UK-DLC") and base_file.read_bytes() == b"original"
        assert not any(path.exists() for path in live), "disabled DLC still has a live file"
        assert [path.read_bytes() for path in aside] == contents
        # A failed switch must leave a previously disabled base off.
        switch("UK-DLC:on")
        fail_second_move("ukrainian:off", live, aside)
        assert off("UK-GAME") and not off("UK-DLC") and base_file.read_bytes() == b"original"
        # The reverse interruption left one file aside without UK-DLC.off.
        aside[0].parent.mkdir(parents=True, exist_ok=True)
        live[0].rename(aside[0])
        switch("ukrainian:on")
        assert not off("UK-GAME") and not off("UK-DLC") and base_file.read_bytes() == b"game"
        assert [path.read_bytes() for path in live] == contents
        switch("ukrainian:off")
        install("dlc.pkg")
        assert off("UK-GAME") and off("UK-DLC"), "replacing a disabled part turned it on"
        assert base_file.read_bytes() == b"original" and not dlc_file.exists()
        print("Passed translation switch and conflict checks")


def main(exe):
    tr = strings("ÇÖÜçöü".encode("cp1254"))
    ru = "Привет".encode("cp1251")
    pixels = (ru.decode("latin1").encode("utf-16-be") + b"\0\0") * 10
    with tempfile.TemporaryDirectory() as folder:
        expected = {}
        for stem, leaf, payload, part in [
                ("DOD3-TR-BASE", "ALLMESSAGE_SF", tr, "TR-GAME"),
                ("Turkish-menus", "TITLE", strings(ru), "TR-GAME"),
                ("DOD3-TR-DLC", "RESULT_DLC", tr, "TR-DLC"),
                ("DOD3-PT-BR", "ALLMESSAGE_SF", strings(ru), "PT-GAME"),
                ("Yokoverso", "MISSIONMESSAGE_SF", tr, "PT-GAME"),
                ("PT_BR", "RESULT_DLC", tr, "PT-DLC"),
                ("PTBR", "TITLE", tr, "PT-GAME"),
                ("NOTPTBR", "TITLE", tr, None),
                ("neutral", "TITLE", tr, None),
                ("texture", "HUD_TITLE", pixels, None),
                ("neutral-ru1", "ALLMESSAGE_SF", strings(ru), "RU-GAME"),
                ("neutral-ru2", "TITLE", strings(ru, True), "RU-DATA"),
                ("explicit-RU", "TITLE", b"", "RU-DATA")]:
            name = "USRDIR/PATCH/SQEX03GAME/COOKEDPS3/" + leaf + ".XXX"
            data = bytes.fromhex("9e2a83c1") + bytes(96) + payload + bytes(65536)
            base = Path(folder) / stem
            with zipfile.ZipFile(base.with_suffix(".zip"), "w") as archive:
                archive.writestr(name, data)
            debug_pkg(base.with_suffix(".pkg"), name, data)
            for ext in (".pkg", ".zip"):
                expected[stem + ext] = part or ext[1:].upper() + "-"
        for i, (catalog, leaf, part) in enumerate([("pt-BR", "ALLMESSAGE_SF", "PT-GAME"), ("pt", "RESULT_DLC", "PT-DLC")]):
            filename = f"catalog{i}.zip"
            with zipfile.ZipFile(Path(folder) / filename, "w") as archive:
                archive.writestr(f"USRDIR/PATCH/SQEX03GAME/COOKEDPS3/{leaf}.XXX", bytes.fromhex("9e2a83c1") + bytes(96) + tr + bytes(65536))
                archive.writestr(f"USRDIR/PATCH/DOD3RECOMP/{catalog}.po", b"# test")
            expected[filename] = part
        # Marengen's packages can look Russian to the text heuristic. Content
        # IDs survive renaming and take precedence over a misleading filename.
        uk_base = b"UP0082-BLUS31197_00-UKRPROTO00000001"
        uk_dlc = b"UP0082-NPUB31251_00-UKRPROTO00000001"
        other = b"UP0082-BLUS31197_00-TEST000000000000"
        for filename, cid, part in [
                ("renamed.pkg", uk_base, "UK-GAME"),
                ("renamed-dlc.pkg", uk_dlc, "UK-DLC"),
                ("Drakengard3_UKR_test_Base.pkg", uk_dlc, "UK-DLC"),
                ("Drakengard3_UKR_v1_Base.pkg", other, "UK-GAME"),
                ("drakengard3_ukr_v1_dlc.pkg", b"UP0082-NPUB31251_00-TEST000000000000", "UK-DLC"),
                ("Drakengard3_UK_v1_Base.pkg", other, "RU-GAME"),
                ("other_UKR_v1_Base.pkg", other, "RU-GAME")]:
            name = ("USRDIR/DLC/ADDSCENARIO01/RESULT_DLC.XXX" if part == "UK-DLC" else
                    "USRDIR/PATCH/SQEX03GAME/COOKEDPS3/ALLMESSAGE_SF.XXX")
            data = bytes.fromhex("9e2a83c1") + bytes(96) + strings(ru) + bytes(65536)
            debug_pkg(Path(folder) / filename, name, data, cid)
            expected[filename] = part
        result = subprocess.run([exe, "--scan", folder], capture_output=True, text=True, errors="replace", timeout=60)
        for filename, part in expected.items():
            lines = [line for line in result.stdout.splitlines() if str(Path(folder) / filename) in line]
            assert len(lines) == 1 and " id=" + part in lines[0], (filename, part, result)
        print(f"Passed {len(expected)} translation mod cases")


if __name__ == "__main__":
    main(sys.argv[1])
    if "--launcher" in sys.argv[2:]:
        check_switches(sys.argv[1])
