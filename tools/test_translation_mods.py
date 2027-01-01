"""Run with python tools/test_translation_mods.py <path-to-dod3>.

Use the installer's --scan command on synthetic ZIP and debug PKG mods.
The fake assets contain no game data. --scan returns 1 without a disc.
"""
import hashlib
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile


def debug_pkg(path, name, data, cid=b"UP0082-BLUS31197_00-TEST000000000000"):
    # A one-entry homebrew package with a zero QA digest (install/pkg.cpp).
    name = name.encode()
    plain = struct.pack(">IIQQII", 32, len(name), 32 + len(name), len(data), 1, 0) + name + data
    header = bytearray(128)
    struct.pack_into(">IHH", header, 0, 0x7F504B47, 0, 1)
    struct.pack_into(">IQQQ", header, 20, 1, 128 + len(plain) + 32, 128, len(plain))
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
