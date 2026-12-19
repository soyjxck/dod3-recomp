#!/usr/bin/env python3
"""Generate the Graphics / System Settings (and skip-intro) patch for SQEX03GAME.XXX.

menu_patch.py [<overlay dir>] [--header=src/patches/menu_patch_data.h] [--show] [--eboot=101]
              [--past=<an older header> ...]

The overlay is for testing (PS3_VFS_OVERLAY=<dir> and DOD3_SHA_OVERRIDE from
<dir>/sha1.txt); the header is what dod3 applies to the player's own copy.
--eboot=101 patches the 1.01 update's package instead (its PATCH folder,
game/disc/game/BLES00000/USRDIR/PATCH; header src/patches/menu_patch_data_101.h).

The header also has what it takes to put the functions into a mod's script
package (src/patches/script_package.cpp): the functions in groups, what each
one is in the original, and the SHA-1s of the bodies earlier versions of this
patch gave it -- a mod may be made on one of those. A header written over
leaves its own bodies' hashes in the new one; --past adds an older header's.

Settings root: PAGES more entries, "Graphics" and "System Settings", from
the empty row between Audio Settings and Restore Defaults down (Restore
Defaults moves below them). Both open the title's unused Display page
(Sqex03GameHUDOptionDisplay, layout HUD_Pause.menu.select_option_display),
rewritten as a list of rows whose count, text and values come from the port
-- the root tells it which page:

  GetString(MAGIC + k)            text the port supplies (see below)
  m_xOption.UpdateDisplayParam(cmd, a, b) -> int
                                  the port's settings bridge (the native's
                                  only caller was this page)
The layout places seven rows (MAX_ROWS): its sprites, and the positions of
each row's label, value, arrows and cursor, are there for seven. A page
shows up to the port's count of rows at once (bridge 25), the ones past the
seventh drawn with the seventh's sprites a row lower each, and scrolls: the
port keeps the first row shown and says, for the selected row, which of the
shown ones it is (bridge 24). A page can have any number of rows.
Text: MAGIC+2p/+2p+1 page p's root label and description (0 Graphics,
1 System), MAGIC+100+k the label of the row shown k-th, MAGIC+200+k its
value, MAGIC+300+row a row's description.
Bridge: 0 begin (pending = current), 1 change(row, dir), 2 is-default(the
row shown k-th), 3 reset (pending = defaults), 4 apply, 5 changed?, 6 skip
the intro?,
7 open(root entry: 3 + page, or 3 + PAGES = Restore Defaults = every page),
8 the open page's row count, 9 the camera's field of view, 10 leave out
the pause screen's dimming and frost? (the port says no unless
DOD3_MENU_SEE_THROUGH=1; then while Graphics or Visual Settings is on
screen, so what a setting changes can be seen behind it),
11 the frame's fDelta (and: is the pawn the dragon?), 12 is the mouse
turning the camera?, 13 the camera
stick's value (axis, the title's own) -> the one to use, 14 the view's
rotation, 15 the camera's aspect ratio (and: is the view constrained to
it?) -> the one to use, 16 the view's FOV -> the one to use, 17 the HUD's
drawing (1 begin, with its canvas; 0 end; 2 and 3 around a full-screen
rectangle; 4 and 5 around the radar; 7 and 8 around the pause screen),
18 (1.01) entering a DLC mission: keep the Japanese voices?, 19 quit the
game (Yes to the title menu's or the Select menu's question), 20 the free
camera: the view's POV (and: is it the gameplay camera's? the view's pawn)
-> does the free camera have the view?, 21 to 23 the free camera's
location, rotation (an axis each) and FOV, 24 the selected row (scrolls the
page to it) -> the place it is shown at, 25 the rows shown at once, 26 to 32
the port's rows on the title's Visual Settings page (below): their count,
begin, reset, apply, changed?, change(row, dir), is-default(row), 33 the
Select menu's Photo Mode (0: is it there? 1: chosen), 34 a speaker's name (a
string variable, which the port may write the English name into:
speaker_names below).

Also: the title's own Visual Settings page (Sqex03GameHUDOptionBrightness:
Brightness, Gamma, Blood Splatter) gets the port's rows after its own three
(visual_page below): text MAGIC+400+row label, MAGIC+500+row value,
MAGIC+600+row description.

Also: Sqex03GameCamera.UpdateViewTarget hands every view's final FOV to the
port (bridge(9, FOV, the gameplay camera made it)) and takes back the one to
use -- the Field of View setting, applied to the gameplay camera only. Then
it hands the port the whole POV (bridge 20), and while the free camera has
the view (src/input/freecam.cpp) writes the free camera's location,
rotation and FOV into it, before the engine fills its camera cache.

Also: Sqex03GameCamera.DoUpdateCamera hands the port the camera's aspect
ratio, whether the view is constrained to it, and the view's FOV before it
fills the camera cache, and takes back the ones to use (bridge 15, 16) --
the Aspect Ratio setting: the engine letterboxes a constrained view to its
ratio and makes the projection for it, and the FOV is widened to keep the
view's height. Sqex03GameHUD.DrawHUD tells the port when the HUD is drawn
(bridge 17), which fits the HUD's 16:9 layout into such a view; every
full-screen rectangle of the HUD's (DrawRect(1280, 720), DrawTile(none,
1280, 1280, ...)) is marked, and the port has it cover the whole view.

Also: Sqex03GamePlayerController's camera stick -- GetCameraMoveX,
GetCameraMoveY, CheckCameraMoveKey -- goes through the port on its way to
the pawn (bridge 11 to 13: the stick scaled for the frame rate, the mouse
added), and UpdateViewTarget reports the view's rotation (bridge 14).

Also: the title's boot chain (Sqex03GameHUDTitle's pages Install,
VersionCheck, Rogo -- the company, middleware and UE3 logos -- Moive -- the
opening movie -- then Top, "Press START") goes from VersionCheck straight to
Top when the bridge says to skip (DOD3_SKIP_INTRO, on unless 0).

Also: a last entry on the title menu and on the Select menu's root, Quit
Game (quit_entries below). Each asks first, in the title's Yes/No
window, and Yes ends the game through the port (bridge 19).

Also: Change Outfits/Music (Sqex03GameHUDDLCTop) leaves out Purchase Content,
which opens the PlayStation Store (no_purchase below).

Also (1.01): entering a DLC mission from the book, a player who chose
Japanese voices is switched to English (Sqex03GameHUDBook.UpdateFadeOut;
the official voice pack has no lines for the DLC chapters) and back to
Japanese on the way out. With the DLC chapters' Japanese voices installed
the port says so (bridge 18, 1) and the mission is entered as any other, the
Japanese voices kept -- as 1.00 did.

Also: a speaker's name, before the script compares it with the names it
knows its speakers by (speaker_names below), goes through the port, which
gives back the English one when a translation names the speaker otherwise.

Also: the menus' common cursor (Sqex03GameHUDCommon.DrawCursor: the selected
entry's place and the cursor bar's length) goes to the port (bridge 36), each
of its callers saying first which menu it is and how its cursor moves (bridge
35), the Settings pages' value arrows, drawn beside the selected row's
value, their places (bridge 37), and the pause screen what it shows -- the
pause menu, a tutorial, an item's window, the Select menu -- every frame
(bridge 38: in play, those take the mouse from the camera): the mouse in the
menus (menu_cursor below). In most menus the port sets the selected entry
itself: the menu's own index variable is handed over before the cursor is
placed and replaced by the entry the pointer is on (bridges 39, 40), with the
places of the other entries asked of the menu's layout one a frame (41-43);
elsewhere the port presses the D-pad, and meanwhile the cursor is not drawn
(bridge 36's answer) and the cursor's sound is held back (44, 45).
"""
import sys, os, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ue3 import upk, script as ue3script, dis as disasm, pkgpatch
from ue3.build import Pkg, clone, subst, remove, findnode, inner_call
from ue3.script import Node

MAGIC = 900000
MAX_ROWS = 7     # the rows the layout places (HUD_Pause.menu.select_option_display)
ROW_H = 40.0     # their spacing; a row past them is drawn with the last one's sprites, this much lower each
PAGES = 2        # our root entries: Graphics, System
VISUAL_ROWS = 3  # the title's own rows on its Visual Settings page (Brightness, Gamma, Blood Splatter)
VISUAL_ROW_H = 36.0
CMD_BEGIN, CMD_CHANGE, CMD_ISDEF, CMD_RESET, CMD_APPLY, CMD_CHANGED, CMD_SKIPINTRO, CMD_OPEN, CMD_ROWS, CMD_FOV, \
    CMD_GRAPHICS_SHOWN, CMD_CAM_DT, CMD_CAM_ACTIVE, CMD_CAM_AXIS, CMD_CAM_VIEW, \
    CMD_ASPECT, CMD_ASPECT_FOV, CMD_HUD, CMD_DLC_JPVOICE, CMD_QUIT, \
    CMD_FREECAM_POV, CMD_FREECAM_LOC, CMD_FREECAM_ROT, CMD_FREECAM_FOV, \
    CMD_SCROLL, CMD_SHOWN, CMD_V_ROWS, CMD_V_BEGIN, CMD_V_RESET, CMD_V_APPLY, CMD_V_CHANGED, CMD_V_CHANGE, \
    CMD_V_ISDEF, CMD_PHOTOMODE, CMD_SPEAKER, CMD_MENU_ID, CMD_MENU_CURSOR, CMD_MENU_ARROW, CMD_MENU_OPEN, \
    CMD_MENU_WANT, CMD_MENU_WANTED, CMD_MENU_SURVEY, CMD_MENU_SURVEY_K, CMD_MENU_SURVEY_AT, \
    CMD_SOUND_MUTED, CMD_SOUND_NOW, CMD_PAUSE_PAGE, CMD_HOVER_SOUND = range(48)

# The functions that go into a mod's package (one that replaces the game's)
# together: a key, what it is for the log, whether it goes in whole or not at
# all (else each function by itself), and the group it is of no use without.
GROUPS = (
    ('menu', "the Settings pages", True, None),
    ('hud', "the Aspect Ratio setting's wider view", True, None),
    ('full', "the full-screen layers in a wider view", False, 'hud'),
    ('fov', "the Field of View setting", False, None),
    ('stick', "the mouse on the camera, and the stick's speed at any frame rate", True, None),
    ('intro', "Skip Intro", False, None),
    ('behind', "the view left clear behind the Graphics page", False, None),
    ('dlc', "the DLC chapters' Japanese voices", False, None),
    ('ask', "the question before quitting", False, None),
    ('title', "Quit Game on the title menu", True, 'ask'),
    ('select', "Quit Game and Photo Mode on the Select menu", True, 'ask'),
    ('outfits', "Back instead of Purchase Content in an empty Change Outfits/Music menu", True, None),
    ('speaker', "the portraits and the talk of speakers a translation renames", False, None),
    ('mouse', "the mouse in the menus", False, None),
)
# Each function's group, by its name or its class's. The rest are 'full':
# functions with a full-screen rectangle (FULL in main) and nothing else.
GROUP_OF = {
    'Sqex03GameHUDOption': 'menu', 'Sqex03GameHUDOptionRoot': 'menu', 'Sqex03GameHUDOptionDisplay': 'menu',
    'Sqex03GameHUDOptionBrightness': 'menu',
    'Sqex03GameCamera.DoUpdateCamera': 'hud', 'Sqex03GameHUD.DrawHUD': 'hud', 'Sqex03GameHUDMap.Draw': 'hud',
    'Sqex03GameCamera.UpdateViewTarget': 'fov',
    'Sqex03GamePlayerController': 'stick',
    'Sqex03GameHUDTitleVersionCheck.Initialize': 'intro',
    'Sqex03GameHUDSelectMenu.Draw': 'behind',
    'Sqex03GameHUDBook.UpdateFadeOut': 'dlc',
    'Sqex03GameHUDCommonSelect.DrawYesNo': 'ask',
    'Sqex03GameHUDTitleMenu': 'title',
    'Sqex03GameHUDSelectMenu_Root': 'select',
    'Sqex03GameHUDDLCTop.SetIn': 'outfits',
    'Sqex03GameHUDDLCTop.UpdateDraw': 'outfits',
    'Sqex03GameHUDDLCTop.DrawChoiceName': 'outfits',
    'Sqex03GameHUDDLCTop.DrawInputHelp': 'outfits',
    'Sqex03GameHUDTalk.Open': 'speaker', 'Sqex03GameHUDTalk.NextMessage': 'speaker',
    'Sqex03GameHUDGroupMessage.DrawFaceIcon': 'speaker',
    'Sqex03GameHUDCommon.DrawCursor': 'mouse',
    'Sqex03GameHUDBase.PlayHUDSound': 'mouse',
}

GAME = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'game', 'disc')
ROOT = os.path.join(GAME, 'PS3_GAME', 'USRDIR', 'SQEX03GAME')
SRC = ROOT + '/COOKEDPS3/SQEX03GAME.XXX'
ORIG_SHA1 = '70e1e44a648eaf8dee338eaf439c69c97d1c0d71'   # the EBOOT's table entry
# 1.01: the update's package, which its EBOOT's table names
ROOT_101 = os.path.join(GAME, 'game', 'BLES00000', 'USRDIR', 'PATCH', 'SQEX03GAME')
ORIG_SHA1_101 = 'ac297f7cd33faee49708fbf7f5b1bb4f8a2031d8'

def main():
    args = [x for x in sys.argv[1:] if not x.startswith('--')]
    out = args[0] if args else None
    show = '--show' in sys.argv
    header = None
    for x in sys.argv[1:]:
        if x.startswith('--header='): header = x[9:]
    global ROOT, SRC, ORIG_SHA1
    v101 = '--eboot=101' in sys.argv
    if v101:
        ROOT, ORIG_SHA1 = ROOT_101, ORIG_SHA1_101
        SRC = ROOT + '/COOKEDPS3/SQEX03GAME.XXX'
    disasm.load_natives([ROOT + '/COOKEDPS3/' + n for n in ('CORE.XXX', 'ENGINE.XXX', 'GAMEFRAMEWORK.XXX', 'SQEX03GAME.XXX')])
    u = upk.decompress(SRC)
    if hashlib.sha1(u).hexdigest() != ORIG_SHA1:
        sys.exit('%s is not the BLUS31197 %s script package' % (SRC, '1.01' if v101 else '1.00'))
    pk = Pkg(u)
    new = {}

    OPT, ROOTC, DISP = 'Sqex03GameHUDOption', 'Sqex03GameHUDOptionRoot', 'Sqex03GameHUDOptionDisplay'
    bridge = graphics_page(pk, new, show)

    def bridge_via(gi, cmd, a=None, b=None, *extra):
        # the bridge reached through `gi`: the function's own way to the GameInfo
        c = bridge(cmd, a, b, *extra)
        subst(c, lambda n: pk.text(n) == 'self.m_xGameInfo', lambda n: clone(gi))
        return c

    # ---- in play, the pause screen's dimming (a black rectangle) and frost
    # (HUD_Pause's pause_bg) are left out while Graphics or Visual
    # Settings is on screen, so what a setting changes can be seen behind it ----
    def unless_graphics(cls, fn, text):
        f = pk.func(cls, fn); st = pk.parse(f)
        i = pk.find(st, text)
        skip = Node(0x07, [('jmp', st[i + 1].mem),
                           ('e', pk.native('EqualEqual_IntInt', bridge(CMD_GRAPHICS_SHOWN), pk.int_(0)))],
                    st[i].mem)   # the test takes the draw's place: jumps to the draw land on it
        st.insert(i, skip)
        new[f] = st
    unless_graphics('Sqex03GameHUDCommon', 'DrawPause_Battle', 'self.m_xHUD.self.Canvas.DrawRect(1280f, 720f, <empty>)')
    unless_graphics('Sqex03GameHUDSelectMenu', 'Draw', 'self.m_xMenu.DrawAll(self.m_xHUD.self.Canvas, <empty>, <empty>, <empty>, <empty>)')

    # ---- Sqex03GameHUDOption.Initialize: a fifth child, the Display page ----
    f = pk.func(OPT, 'Initialize'); st = pk.parse(f)
    i = pk.find(st, 'self.m_xChild.Add(4)')
    subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 4)], lambda n: pk.int_(5))
    i = pk.find(st, 'self.m_xChild[3] = new(nothing, nothing, nothing, obj(Sqex03GameHUDOptionSound), nothing)')
    s4 = clone(st[i])
    subst(s4, lambda n: n.op == 0x2C and n.parts == [('u8', 3)], lambda n: pk.int_(4))
    disp_cls = pk.export(DISP, 'None', 'None')   # a UClass export has no class index
    subst(s4, lambda n: n.op == 0x20, lambda n: Node(0x20, [('obj', disp_cls)]))
    st.insert(i + 1, s4)
    new[f] = st

    # ---- Sqex03GameHUDOption.Update: the reset request moves from 4 to 7 ----
    f = pk.func(OPT, 'Update'); st = pk.parse(f)
    i = pk.find(st, 'if !(EqualEqual_IntInt(self.m_iNextType, 4)) goto 0x01c1')
    subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 4)], lambda n: pk.int_(7))
    new[f] = st

    # ---- Sqex03GameHUDOption.Draw: the root's rows; 3 .. 3+PAGES-1 are ours ----
    # The layout's empty row is one row high (Audio at y 286, Restore at 358)
    # but its own sprites (11, 12, text 50) are a narrower, indented bar from
    # some earlier design; our rows are drawn with Audio's (9, 10, text 49)
    # one, two, ... rows (36 px each) lower instead -- Sqex03Menu.Draw takes
    # an offset -- and Restore Defaults below the last of them.
    f = pk.func(OPT, 'Draw'); st = pk.parse(f)
    I = pk.local(f, 'I')
    i = pk.find(st, 'if !(Less_IntInt(I, 4)) goto 0x03ce')
    subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 4)], lambda n: pk.int_(4 + PAGES))
    i_lt3 = pk.find(st, 'if !(Less_IntInt(I, 3)) goto 0x0250')
    d0 = pk.find(st, 'self.m_xMenu.Draw(Add_IntInt(5, Multiply_IntInt(2, I)), self.m_xHUD.self.Canvas, <empty>, <empty>, <empty>, <empty>, <empty>, <empty>)')
    gp = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(Add_IntInt(47, I), <empty>)')
    fa = pk.find(st, 'fAlpha = Divide_FloatFloat(cast60(xParam.m_bColA), 255f)', 2)[0]
    tx = pk.find(st, 'sText = self.m_MessageData.GetString(Add_IntInt(72, I))')
    jd = pk.find(st, 'goto 0x0360')
    ds = pk.find(st, 'DrawString(sText, xParam.m_fPosX, xParam.m_fPosY, <empty>, <empty>, false, fAlpha, b0, 14f, <empty>, <empty>)')
    posy = findnode(st[ds], 'xParam.m_fPosY')
    def offset(n, off, k=None):
        """Draw(k, Canvas, <empty>, off, ...): the sprite `off` lower."""
        c = inner_call(n)
        args = [x for x in c.parts if x[0] == 'e']
        if k is not None: args[0] = ('e', pk.int_(k))
        args[3] = ('e', pk.float_(off))
        c.parts = c.parts[:1] + args + [('u8', 0x16)]
        return n
    def row(k, nxt, off, text):
        g_if = Node(0x07, [('jmp', nxt), ('e', pk.native('EqualEqual_IntInt', clone(I), pk.int_(k)))])
        g_if.label = ['row%d' % k]
        g_gp = clone(st[gp]); subst(g_gp, lambda n: pk.text(n) == 'Add_IntInt(47, I)', lambda n: pk.int_(49))
        g_y = pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), pk.float_(off)))
        g_tx = clone(st[tx]); subst(g_tx, lambda n: pk.text(n) == 'Add_IntInt(72, I)', lambda n: pk.int_(text))
        return [g_if, offset(clone(st[d0]), off, 9), offset(clone(st[d0]), off, 10), g_gp, g_y,
                clone(st[fa]), g_tx, clone(st[jd])]
    # Restore Defaults (the statement the `I < 3` test jumped to), below ours
    else_at = ds - 5
    assert pk.text(st[else_at]).startswith('self.m_xMenu.Draw(13,'), pk.text(st[else_at])
    roff = 36.0 * (PAGES - 1)
    offset(st[else_at], roff); offset(st[else_at + 1], roff)
    rp = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(51, <empty>)')
    st.insert(rp + 1, pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), pk.float_(roff))))
    rows = []
    for j in range(PAGES):
        nxt = 'row%d' % (4 + j) if j + 1 < PAGES else st[else_at].mem
        rows += row(3 + j, nxt, 36.0 * (j + 1), MAGIC + 2 * j)
    st[else_at:else_at] = rows
    st[i_lt3].parts[0] = ('jmp', 'row3')
    new[f] = st

    # ---- Root.UpdateSelect: 4 + PAGES entries; Restore Defaults is the last ----
    # An entry opens child 1 + index; ours all open the same page (child 4),
    # and the port is told which before it does.
    f = pk.func(ROOTC, 'UpdateSelect'); st = pk.parse(f)
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')
    def lt(k): return pk.native('Less_IntInt', clone(sel), pk.int_(k))
    for t in ('self.m_iSelect = AddValueLimit(self.m_iSelect, -1, 4, <empty>)',
              'self.m_iSelect = AddValueLimit(self.m_iSelect, 1, 4, <empty>)'):
        i = pk.find(st, t)
        subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 4)], lambda n: pk.int_(4 + PAGES))
    i = pk.find(st, 'self.m_xParent.self.m_iNextType = Add_IntInt(1, self.m_iSelect)')
    subst(st[i], lambda n: pk.text(n) == 'Add_IntInt(1, self.m_iSelect)',
          lambda n: pk.cond(lt(3), n, pk.cond(lt(3 + PAGES), pk.int_(4), clone(n))))
    i = pk.find(st, 'if !(NotEqual_IntInt(self.m_iSelect, 3)) goto 0x0230')
    subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 3)], lambda n: pk.int_(3 + PAGES))
    st.insert(i, bridge(CMD_OPEN, clone(sel)))
    i = pk.find(st, 'self.m_xParent.self.m_iNextType = 4')
    subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 4)], lambda n: pk.int_(7))
    new[f] = st

    # ---- Root.Draw: the cursor (params 40 + index): ours at Audio's position
    # (42) one, two, ... rows lower, Restore Defaults at its own (44) below
    # them ----
    f = pk.func(ROOTC, 'Draw'); st = pk.parse(f)
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')
    def is_(k): return pk.native('EqualEqual_IntInt', clone(sel), pk.int_(k))
    def lt(k): return pk.native('Less_IntInt', clone(sel), pk.int_(k))
    i = pk.find(st, 'iAdjust = (Less_IntInt(self.m_iSelect, 3) ? 0 : 1)')
    st[i].parts[1] = ('e', pk.cond(lt(3), pk.int_(0),
                                   pk.cond(lt(3 + PAGES), pk.native('Subtract_IntInt', pk.int_(2), clone(sel)),
                                           pk.int_(1 - PAGES))))
    dc = pk.find(st, 'self.m_xHUD.self.m_Common.DrawCursor(xParam.m_fPosX, xParam.m_fPosY, <empty>)')
    posy = findnode(st[dc], 'xParam.m_fPosY')
    down = pk.float_(36.0 * (PAGES - 1))             # Restore Defaults
    for j in reversed(range(PAGES)):
        down = pk.cond(is_(3 + j), pk.float_(36.0 * (j + 1)), down)
    st[dc:dc] = [Node(0x07, [('jmp', st[dc].mem), ('e', pk.native('GreaterEqual_IntInt', clone(sel), pk.int_(3)))]),
                 pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), down))]
    new[f] = st

    # ---- Root.DrawDetail: descriptions (78 + index, Restore's 83); ours from the port ----
    f = pk.func(ROOTC, 'DrawDetail'); st = pk.parse(f)
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')
    i = pk.find(st, 'iAdjust = (Less_IntInt(self.m_iSelect, 3) ? 0 : 2)')
    st[i].parts[1] = ('e', pk.cond(pk.native('EqualEqual_IntInt', clone(sel), pk.int_(3 + PAGES)),
                                   pk.int_(2 - PAGES), pk.int_(0)))
    i = pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(Add_IntInt(Add_IntInt(78, self.m_iSelect), iAdjust))')
    def desc(n):
        for j in reversed(range(PAGES)):
            n = pk.cond(pk.native('EqualEqual_IntInt', clone(sel), pk.int_(3 + j)), pk.int_(MAGIC + 1 + 2 * j), n)
        return n
    subst(st[i], lambda n: pk.text(n) == 'Add_IntInt(Add_IntInt(78, self.m_iSelect), iAdjust)', desc)
    new[f] = st

    # ---- the boot logos and the opening movie ----
    # VersionCheck names its next page Rogo (2); Rogo names Moive (3), and
    # Moive Top (4). Straight to Top when the port says to skip.
    f = pk.func('Sqex03GameHUDTitleVersionCheck', 'Initialize'); st = pk.parse(f)
    i = pk.find(st, 'self.m_eNexStateId = b2')
    st[i].parts[1] = ('e', pk.cond(pk.native('NotEqual_IntInt', bridge(CMD_SKIPINTRO), pk.int_(0)),
                                   pk.byte_(4), pk.byte_(2)))
    new[f] = st

    # ---- the field of view: the gameplay camera's, through the port ----
    # UpdateViewTarget ends every view with `OutVT.POV.FOV =
    # AdjustFOVForViewport(...)`. After it the port gets the FOV (float bits)
    # and whether the gameplay camera made it -- CurrentCamera ==
    # ThirdPersonCam; a cutscene's CameraActor gets FixedCam
    # (FindBestCameraType) -- and returns the FOV to use. The camera is no
    # HUD: the bridge is reached through the GameInfo as the function itself
    # reaches it.
    f = pk.func('Sqex03GameCamera', 'UpdateViewTarget'); st = pk.parse(f)
    i = pk.find(st, 'out OutVT.POV.FOV = AdjustFOVForViewport(out OutVT.POV.FOV, P)')
    fov = st[i].parts[0][1]
    gi = findnode(st[pk.find(st, 'xGamePawn = Sqex03GameInfo(obj(WorldInfo).static.GetWorldInfo().self.Game).GetPlayerPawn()')],
                  'Sqex03GameInfo(obj(WorldInfo).static.GetWorldInfo().self.Game)')
    third = st[pk.find(st, 'if !(EqualEqual_ObjectObject(self.CurrentCamera, self.ThirdPersonCam)) goto 0x04aa')].parts[1][1]
    call = bridge_via(gi, CMD_FOV, clone(fov), clone(third))
    st.insert(i + 1, pk.let(clone(fov), call))
    # ... and the view's rotation (a Rotator: the port reads Pitch and Yaw),
    # which the mouse's vertical gain goes by and DOD3_CAM_LOG prints.
    rot = st[pk.find(st, 'self.m_rMatineeInterpRotation = out OutVT.POV.Rotation')].parts[1][1]
    view = bridge_via(gi, CMD_CAM_VIEW, clone(rot), clone(third))
    st.insert(i + 2, view)
    # ... and the free camera (src/input/freecam.cpp): the port gets the
    # view's POV and pawn (bridge 20); while the free camera has the view,
    # its location, rotation and FOV go into OutVT.POV (21 to 23), before the
    # rest of the function and the engine's camera cache use it.
    pov = st[pk.find(st, 'out OutVT.POV = self.m_xBfrOutVT.POV')].parts[0][1]
    loc_lhs = st[pk.find(st, 'out OutVT.POV.Location = self.m_vDebugCameraLocation')].parts[0][1]
    rot_lhs = st[pk.find(st, 'out OutVT.POV.Rotation = self.m_rDebugCameraRotation')].parts[0][1]
    def struct_imp(sname):
        hits = [-k for k, imp in enumerate(pk.imps, 1) if imp[3] == sname and imp[1] == 'ScriptStruct']
        assert len(hits) == 1, (sname, hits)
        return hits[0]
    def field_imp(sname, fname):
        hits = [-k for k, imp in enumerate(pk.imps, 1) if imp[3] == fname and pk.oname(imp[2]) == sname]
        assert len(hits) == 1, (sname, fname, hits)
        return hits[0]
    def member(base_lhs, sidx, fidx):   # base.field, written to
        return Node(0x35, [('obj', fidx), ('obj', sidx), ('u8', 0), ('u8', 1), ('e', clone(base_lhs))])
    vec_s, rot_s = struct_imp('Vector'), struct_imp('Rotator')
    fc_call = bridge_via(gi, CMD_FREECAM_POV, clone(third), clone(pov), pk.local(f, 'xGamePawn'))
    fc = [Node(0x07, [('jmp', st[i + 3].mem), ('e', pk.native('NotEqual_IntInt', fc_call, pk.int_(0)))])]
    for axis, name in enumerate(('X', 'Y', 'Z')):
        fc.append(pk.let(member(loc_lhs, vec_s, field_imp('Vector', name)),
                         bridge_via(gi, CMD_FREECAM_LOC, pk.int_(axis))))
    for axis, name in enumerate(('Pitch', 'Yaw', 'Roll')):
        fc.append(pk.let(member(rot_lhs, rot_s, field_imp('Rotator', name)),
                         bridge_via(gi, CMD_FREECAM_ROT, pk.int_(axis))))
    fc.append(pk.let(clone(fov), bridge_via(gi, CMD_FREECAM_FOV)))
    st[i + 3:i + 3] = fc
    new[f] = st

    # ---- the aspect ratio: through the port ----
    # DoUpdateCamera ends with FillCameraCache(NewPOV), the view the engine
    # renders. With bConstrainAspectRatio -- set in play (the GameInfo's
    # AppMode is not 0), not at the title -- the engine letterboxes the view
    # to ConstrainedAspectRatio and makes its projection for that ratio.
    # Before FillCameraCache the port gets the ratio and whether the view is
    # constrained (bridge 15) and returns the ratio to use, then NewPOV.FOV
    # (16), widened so that the view keeps its height at the new ratio. Only
    # with the GameInfo there (its bridge); otherwise each value stays.
    fov_node = fov                     # OutVT.POV.FOV: FOV of TPOV
    f = pk.func('Sqex03GameCamera', 'DoUpdateCamera'); st = pk.parse(f)
    i = pk.find(st, 'FillCameraCache(NewPOV)')
    gi_cam = pk.local(f, 'xGameInfo')
    def cam_bridge(cmd, a=None, b=None):
        return bridge_via(gi_cam, cmd, a, b)
    has_gi = lambda: pk.native('NotEqual_ObjectObject', clone(gi_cam), Node(0x2A, []))
    ar = st[pk.find(st, 'self.ConstrainedAspectRatio = self.ViewTarget.AspectRatio')].parts[0][1]
    on = st[pk.find(st, 'self.bConstrainAspectRatio = true')].parts[0][1]
    def pov_fov(lhs):   # NewPOV.FOV; a let's left side is flagged as changing the struct
        return Node(0x35, fov_node.parts[:2] + [('u8', 0), ('u8', 1 if lhs else 0), ('e', pk.local(f, 'NewPOV'))])
    s_ar = pk.let(clone(ar), pk.cond(has_gi(), cam_bridge(CMD_ASPECT, clone(ar), clone(on)), clone(ar)))
    s_fov = pk.let(pov_fov(True), pk.cond(has_gi(), cam_bridge(CMD_ASPECT_FOV, pov_fov(False)), pov_fov(False)))
    s_ar.mem = st[i].mem               # the jumps to FillCameraCache land on these, before it
    st[i:i] = [s_ar, s_fov]
    new[f] = st

    # ---- the HUD in a view of another shape: through the port ----
    # The HUD's canvas is the view's: moved to the view's corner, as big as
    # the view. The HUD lays itself out on 1280x720 whatever the canvas, so
    # in a letterboxed view it ran off the bottom; its markers (enemy
    # gauges, lock-on, talk icons) are placed on the view itself, through
    # Canvas.Project and the native CalcTransformPosition. DrawHUD hands the
    # port its canvas first (bridge 17, 1) and says when it is done (17, 0):
    # in between, src/patches/hud_aspect.cpp has the canvas draw the 1280x720
    # layout as big as fits in the view, centred, and maps the markers back
    # onto the view. A full-screen layer -- a fade, a dimming, a filter:
    # DrawRect(1280, 720), DrawTile(none, 1280, 1280, ...); the dying
    # overlay; the four parts of the screen-split effect -- is drawn over the
    # whole view instead (17, 2 before it, 17, 3 after). The GameInfo, for
    # the bridge, through WorldInfo: any class can reach it so.
    def gi_bridge(cmd, a=None, b=None):
        return bridge_via(gi, cmd, a, b)
    f = pk.func('Sqex03GameHUD', 'DrawHUD'); st = pk.parse(f)
    canvas = findnode(st[pk.find(st, 'self.m_xOverlayImg.Draw(self.Canvas)')], 'self.Canvas')
    i = pk.find(st, 'return nothing')
    s_end = gi_bridge(CMD_HUD, pk.int_(0))
    s_end.mem = st[i].mem              # the jumps to the return land on this
    st.insert(i, s_end)
    st.insert(0, gi_bridge(CMD_HUD, pk.int_(1), clone(canvas)))
    # The pause screen parks a ring and an arrow just outside the HUD's 16:9
    # on its pages (off the screen at 16:9): clipped to the HUD's sides there
    # (17, 7 before DrawPause, 17, 8 after), the view having no markers then.
    i = pk.find(st, 'DrawPause()')
    on = gi_bridge(CMD_HUD, pk.int_(7))
    on.mem = st[i].mem
    st[i:i + 1] = [on, st[i], gi_bridge(CMD_HUD, pk.int_(8))]
    new[f] = st
    FULL = ('.Canvas.DrawRect(1280f, 720f, <empty>)',
            '.Canvas.DrawTile(none, 1280f, 1280f, 0f, 0f, 1280f, 1280f, <empty>, <empty>, <empty>)',
            '.Canvas.DrawTile(self.m_xTex, Multiply_FloatFloat(1280f, self.m_xHUD.self.m_vWindowRate.X), '
            'Multiply_FloatFloat(1280f, self.m_xHUD.self.m_vWindowRate.X), 0f, 0f, 1280f, 1280f, <empty>, <empty>, <empty>)')
    FULL_IN = ("'_pack.M_ScreenSpilit_",)
    nfull = 0
    full = set()
    for f in range(1, len(pk.exps) + 1):
        if pk.cls(f) != 'Function' or b'\x1e\x44\xa0\x00\x00' not in pk.body(f):   # FloatConst 1280f
            continue
        st = new[f] if f in new else pk.parse(f)
        hits = [k for k, s in enumerate(st)
                if pk.text(s).endswith(FULL) or ('DrawMaterialTile(' in pk.text(s) and any(x in pk.text(s) for x in FULL_IN))]
        for k in reversed(hits):
            before = gi_bridge(CMD_HUD, pk.int_(2))
            before.mem = st[k].mem     # the jumps to the draw land on this
            st[k:k + 1] = [before, st[k], gi_bridge(CMD_HUD, pk.int_(3))]
        if hits:
            new[f] = st
            full.add(f)
            nfull += len(hits)
    assert nfull >= 30, nfull
    # The radar's map and icons mask themselves to a circle at a fixed place
    # on the screen: it is drawn as the 16:9 HUD has it, and moved by the
    # renderer (17, 4 before it, 17, 5 after).
    f = pk.func('Sqex03GameHUDMap', 'Draw'); st = pk.parse(f)
    i = pk.find(st, 'return nothing')
    s_end = gi_bridge(CMD_HUD, pk.int_(5))
    s_end.mem = st[i].mem
    st.insert(i, s_end)
    st.insert(0, gi_bridge(CMD_HUD, pk.int_(4)))
    new[f] = st

    # ---- the camera's stick: through the port ----
    # Sqex03GamePlayerController.SendOrder hands the pawn's native code the
    # camera stick as GetCameraMoveX() and GetCameraMoveY() (floats, the
    # right stick's GetAxis unless the sticks are swapped), with
    # CheckCameraMoveKey() saying whether it is off its centre. The port
    # gets each value on its way (src/input/camera.cpp): it scales the
    # stick's X for the frame rate -- the native code turns the view left
    # and right by value x fDelta squared -- keeps the pitch on the course
    # the Y asks for, and adds the mouse's motion. So it is told
    # the frame's fDelta first, where SendOrder asks CheckCameraMoveKey, and
    # whether the pawn is the dragon (whose camera has not been measured:
    # its stick is left as it is).
    PC = 'Sqex03GamePlayerController'
    f = pk.func(PC, 'GetCameraMoveX'); st = pk.parse(f)
    lock = pk.find(st, 'if !(OrOr_BoolBool(self.m_xGamePawn.GetAnimSequence().self.m_bLockCamX, self.m_xGamePawn.self.m_xGameInfo.self.m_bToggleCamMove)) goto 0x0077')
    gi_pc = findnode(st[lock], 'self.m_xGamePawn.self.m_xGameInfo')
    def pc_bridge(cmd, a=None, b=None):
        return bridge_via(gi_pc, cmd, a, b)
    for fn, axis, texts in (('GetCameraMoveX', 0, ('return self.m_xGameInput.GetAxis(b0)', 'return self.m_xGameInput.GetAxis(b2)')),
                            ('GetCameraMoveY', 1, ('return self.m_xGameInput.GetAxis(b1)', 'return self.m_xGameInput.GetAxis(b3)'))):
        f = pk.func(PC, fn); st = pk.parse(f)
        for t in texts:
            r = st[pk.find(st, t)]
            r.parts[0] = ('e', pc_bridge(CMD_CAM_AXIS, pk.int_(axis), r.parts[0][1]))
        new[f] = st
    f = pk.func(PC, 'CheckCameraMoveKey'); st = pk.parse(f)
    for i in pk.find(st, 'return false', 2):
        st[i].parts[0] = ('e', pk.native('NotEqual_IntInt', pc_bridge(CMD_CAM_ACTIVE), pk.int_(0)))
    new[f] = st
    f = pk.func(PC, 'SendOrder'); st = pk.parse(f)
    i = pk.find(st, 'if !(CheckCameraMoveKey()) goto 0x06d7')
    dragon = st[pk.find(st, 'if !(self.m_xGamePawn.IsPlayerDragon()) goto 0x0d2c')].parts[1][1]
    dt = pc_bridge(CMD_CAM_DT, pk.local(f, 'fDelta'), clone(dragon))
    dt.mem = st[i].mem        # the jumps to the test land on this, before it
    st.insert(i, dt)
    new[f] = st

    # ---- 1.01: the DLC chapters keep the Japanese voices when the port has
    # them for the DLC (bridge 18): the test that sends a DLC mission down the
    # switch to English reads false then, and the mission goes the way of any
    # other (which switches back only if a switch was made) ----
    if v101:
        f = pk.func('Sqex03GameHUDBook', 'UpdateFadeOut'); st = pk.parse(f)
        i = pk.find(st, 'if !(self.m_xGameInfo.self.m_xMissionMng.IsDLCMissionFromNo(self.m_iEntryMissionNo)) goto 0x014b')
        gi_book = findnode(st[i], 'self.m_xGameInfo')
        keep = bridge_via(gi_book, CMD_DLC_JPVOICE)
        dlc = st[i].parts[1][1]
        # keep != 0 ? false : IsDLCMissionFromNo(...)   (0x28: EX_False)
        st[i].parts[1] = ('e', pk.cond(pk.native('NotEqual_IntInt', keep, pk.int_(0)), Node(0x28, []), dlc))
        new[f] = st

    quit_entries(pk, new, bridge)
    visual_page(pk, new, bridge)
    no_purchase(pk, new)
    speaker_names(pk, new, gi_bridge)
    menu_cursor(pk, new, bridge)

    if show:
        for f, st in new.items():
            print('\n== %s.%s' % (pk.outer(f), pk.exps[f - 1]['name']))
            pk.show(st)

    # ---- write ----
    u2 = u
    bodies = []
    exps = [dict(e) for e in pk.exps]
    for f in sorted(new):
        old = pk.body(f)
        body = pk.rebuild(f, new[f])
        bodies.append((f, old, body))
        u2 = pkgpatch.replace_export(u2, exps, f, body)
    sha = hashlib.sha1(u2).hexdigest()
    if out and v101:
        ov = out + '/game/BLES00000/USRDIR/PATCH/SQEX03GAME'   # patch files have no TOC
        pkgpatch.save_full(u2, ov + '/COOKEDPS3/SQEX03GAME.XXX', pkgpatch.block_size_of(SRC))
        open(out + '/sha1.txt', 'w').write(sha)
    elif out:
        ov = out + '/PS3_GAME/USRDIR/SQEX03GAME'
        csize = pkgpatch.save_full(u2, ov + '/COOKEDPS3/SQEX03GAME.XXX', pkgpatch.block_size_of(SRC))
        n = pkgpatch.toc_set(ROOT + '/PS3TOC.TXT', ov + '/PS3TOC.TXT', 'Sqex03Game.xxx', csize, len(u2))
        assert n == 2
        pkgpatch.mirror_fios(out, 'SQEX03GAME.XXX')
        open(out + '/sha1.txt', 'w').write(sha)
    if header:
        past = [x[7:] for x in sys.argv[1:] if x.startswith('--past=')]
        write_header(header, pk, bodies, len(u2), sha, full, past)
    print('patched %d functions; %d bytes, sha1 %s' % (len(new), len(u2), sha))


# Every call of the menus' common cursor (Sqex03GameHUDCommon.DrawCursor): the
# function it is in, and how the menu's cursor moves -- 1 up and down, 2 left
# and right, 0 it does not (a lone button); + 4 the menu shows the buttons'
# uses in play (the controller settings: its prompts stay the play keys). A
# menu's number for the port is its place here, from 1. A function already in
# a group stays in it; the rest join 'mouse'.
MOUSE_MENUS = (
    ('Sqex03GameHUDCommonSelect', 'DrawYesNo', 2),
    ('Sqex03GameHUDCommonSelect', 'DrawOK', 0),
    ('Sqex03GameHUDTitleMenu', 'DrawSelectMenu', 1),
    ('Sqex03GameHUDTitleLoad', 'DrawMain', 1),
    ('Sqex03GameHUDOptionRoot', 'Draw', 1),
    ('Sqex03GameHUDOptionBrightness', 'Draw', 1),
    ('Sqex03GameHUDOptionCamera', 'Draw', 1),
    ('Sqex03GameHUDOptionConfig', 'Draw', 1 + 4),
    ('Sqex03GameHUDOptionDisplay', 'Draw', 1),
    ('Sqex03GameHUDOptionSound', 'Draw', 1),
    ('Sqex03GameHUDOptionSystem', 'Draw', 1),
    ('Sqex03GameHUDSelectMenu_Root', 'Draw', 1),
    ('Sqex03GameHUDSelectMenu_Bgm', 'Draw', 1),
    ('Sqex03GameHUDBookTop', 'Draw', 1),
    ('Sqex03GameHUDBookSelectQuest', 'DrawBookCursor', 1),
    ('Sqex03GameHUDQuestFailed', 'DrawSelectMenu', 1),
    ('Sqex03GameHUDQuestFailed', 'DrawConfirmationChickPoint', 1),
    ('Sqex03GameHUDContinue', 'DrawSelectMenu', 1),
    ('Sqex03GameHUDContinue', 'DrawConfirmationChickPoint', 1),
    ('Sqex03GameHUDDLCTop', 'DrawCursor', 1),
    ('Sqex03GameHUDDLCZero', 'DrawCursor', 1),
    ('Sqex03GameHUDDLCVoice', 'Draw', 1),
    ('Sqex03GameHUDPauseMenu_CompAbility', 'Draw', 1),
    ('Sqex03GameHUDPauseMenu_CompItem', 'Draw', 1),
    ('Sqex03GameHUDPreparation_Root', 'DrawList', 1),
    ('Sqex03GameHUDPreparation_Companion', 'DrawSelect', 1),
    ('Sqex03GameHUDPreparation_Companion', 'DrawList', 1),
    ('Sqex03GameHUDPreparation_Story', 'DrawSelect', 1),
    ('Sqex03GameHUDPreparation_Story', 'DrawList', 1),
    ('Sqex03GameHUDPreparation_Weapon', 'DrawSelect', 1),
    ('Sqex03GameHUDPreparation_Weapon', 'DrawList', 1),
    ('Sqex03GameHUDPreparation_Shop_Root', 'Draw', 1),
    ('Sqex03GameHUDPreparation_Shop_Kind', 'Draw', 1),
    ('Sqex03GameHUDPreparation_Shop_Buy_Item', 'Draw', 1),
    ('Sqex03GameHUDPreparation_Shop_Buy_Weapon', 'Draw', 1),
    ('Sqex03GameHUDPreparation_Shop_Buy_Weapon', 'DrawDecision', 2),
    ('Sqex03GameHUDPreparation_Shop_Enhance', 'Draw', 1),
    ('Sqex03GameHUDPreparation_Shop_Enhance', 'DrawDecision', 2),
    ('Sqex03GameHUDPreparation_Shop_Enhance', 'DrawGold', 0),
    ('Sqex03GameHUDResultExpSum', 'DrawCursor', 0),
    ('Sqex03GameHUDResultBonusGoldSum', 'DrawCursor', 0),
    ('Sqex03GameHUDTitleDataBaseRoot', 'Draw', 1),
    ('Sqex03GameHUDTitleDataBaseCharacter', 'Draw', 1),
    ('Sqex03GameHUDTitleDataBaseDemo', 'Draw', 1),
    ('Sqex03GameHUDTitleDataBaseWeaponStory', 'DrawSelect', 1),
    ('Sqex03GameHUDTitleDataBaseWeaponStory', 'DrawList', 1),
)
# The menus whose selection the port sets itself, by the function that moves its index
# variable (each move there only the D-pad's AddValueLimit or LoopValue and the cursor's
# sound: nothing else depends on it) and, where the cursor is placed by more than the
# layout's entry for the index (the port's own rows past the layout's), the spacing of the
# entries; + 1 << 12: the port's Graphics and System pages, which scroll (any row on
# screen is pointed at, and the wheel scrolls the page). The rest -- lists that scroll by
# logic of their own, a selection kept by a manager -- get the D-pad's steps.
MOUSE_DIRECT = {
    ('Sqex03GameHUDCommonSelect', 'DrawYesNo'): ('Update', 0),
    ('Sqex03GameHUDTitleMenu', 'DrawSelectMenu'): ('CheckInput', 0),
    ('Sqex03GameHUDTitleLoad', 'DrawMain'): ('UpdateMain', 0),
    ('Sqex03GameHUDOptionRoot', 'Draw'): ('UpdateSelect', 36),
    ('Sqex03GameHUDOptionBrightness', 'Draw'): ('UpdateSelect', 36),
    ('Sqex03GameHUDOptionCamera', 'Draw'): ('UpdateSelect', 0),
    ('Sqex03GameHUDOptionConfig', 'Draw'): ('UpdateSelect', 0),
    ('Sqex03GameHUDOptionDisplay', 'Draw'): ('UpdateSelect', 40 + (1 << 12)),
    ('Sqex03GameHUDOptionSound', 'Draw'): ('UpdateSelect', 0),
    ('Sqex03GameHUDSelectMenu_Root', 'Draw'): ('UpdateSelect', 36),
    ('Sqex03GameHUDSelectMenu_Bgm', 'Draw'): ('UpdateSelect', 0),
    ('Sqex03GameHUDBookTop', 'Draw'): ('SelectMenu', 0),
    ('Sqex03GameHUDDLCTop', 'DrawCursor'): ('UpdateDraw', 0),
    ('Sqex03GameHUDPreparation_Story', 'DrawSelect'): ('UpdateSelect', 0),
    ('Sqex03GameHUDPreparation_Shop_Root', 'Draw'): ('UpdateSelect', 0),
    ('Sqex03GameHUDPreparation_Shop_Kind', 'Draw'): ('UpdateSelect', 0),
    ('Sqex03GameHUDPreparation_Shop_Buy_Weapon', 'DrawDecision'): ('UpdateDecision', 0),
    ('Sqex03GameHUDPreparation_Shop_Enhance', 'DrawDecision'): ('UpdateDecision', 0),
    ('Sqex03GameHUDTitleDataBaseWeaponStory', 'DrawSelect'): ('UpdateSelect', 0),
}

# The Settings pages' value arrows (the selected row's: a click on one steps the value).
MOUSE_ARROWS = (
    ('Sqex03GameHUDOptionBrightness', 'DrawArrow'), ('Sqex03GameHUDOptionBrightness', 'DrawGauge'),
    ('Sqex03GameHUDOptionCamera', 'DrawArrow'), ('Sqex03GameHUDOptionCamera', 'DrawGauge'),
    ('Sqex03GameHUDOptionConfig', 'DrawArrow'), ('Sqex03GameHUDOptionConfig', 'DrawGauge'),
    ('Sqex03GameHUDOptionDisplay', 'DrawArrow'),
    ('Sqex03GameHUDOptionSound', 'DrawGauge'),
    ('Sqex03GameHUDDLCVoice', 'DrawArrow'),
)
# The pause menu's pages, with their numbers there (m_xChild): each says, as it is drawn,
# which it is and how far it has slid (m_vPauseOffset), so that the mouse clicks on what
# the one at rest shows. The game makes no others (Sqex03GameHUDPauseMenu.Initialize).
MOUSE_PAGES = (
    ('Sqex03GameHUDPauseMenu_Root', 'Draw', 0),
    ('Sqex03GameHUDPauseMenu_Combo', 'Draw', 3),
    ('Sqex03GameHUDPauseMenu_Item', 'Draw', 12),
)
for _c, _f, *_a in MOUSE_MENUS + MOUSE_ARROWS + MOUSE_PAGES:
    if _c not in GROUP_OF and '%s.%s' % (_c, _f) not in GROUP_OF:
        GROUP_OF['%s.%s' % (_c, _f)] = 'mouse'


def menu_cursor(pk, new, bridge):
    """The menus' common cursor through the port, for the mouse (src/input/menu_mouse.cpp).

    Nearly every menu draws its selection with Sqex03GameHUDCommon.DrawCursor:
    the selected entry's place (its middle, from the menu's layout) and the
    length of the cursor's bar. That function hands both to the port first
    (bridge 36), and each call of it in a menu is preceded by the menu's
    number and how its cursor moves (bridge 35, MOUSE_MENUS)."""
    def stmts(f):
        return new[f] if f in new else pk.parse(f)
    snd = pk.parse(pk.func('Sqex03GameHUDOptionRoot', 'UpdateSelect'))
    cursol = snd[pk.find(snd, 'PlayHUDSound(obj(Cursol01))', 2)[0]]   # the cursor's sound, to clone
    def ne0(e):
        return pk.native('NotEqual_IntInt', e, pk.int_(0))
    # DrawCursor: the sound the port asks for (a move made by the D-pad's steps, now
    # done: one sound for all of them), then the cursor to the port, which may say
    # not to draw it (while those steps are under way)
    f = pk.func('Sqex03GameHUDCommon', 'DrawCursor'); st = stmts(f)
    i = 0
    while st[i].op == 0x0B or pk.text(st[i]).startswith('defparm('):   # the optional parameter's default first
        i += 1
    call_i = pk.find(st, 'Sqex03GameHUDCommonCursor1(self.m_xChild[4]).DrawCursor(fPosX, fPosY, cast58(eType))')
    etype = findnode(st[call_i], 'cast58(eType)', pk)
    ret_i = pk.find(st, 'return nothing')
    c = bridge(CMD_MENU_CURSOR, pk.local(f, 'fPosX'), pk.local(f, 'fPosY'), clone(etype))
    first = st[i]
    first.label = (first.label or []) + ['mm_dc_cursor']
    block = [Node(0x07, [('jmp', 'mm_dc_cursor'), ('e', ne0(bridge(CMD_SOUND_NOW)))], first.mem),
             clone(cursol)]
    hide = Node(0x07, [('jmp', st[ret_i].mem), ('e', pk.native('EqualEqual_IntInt', c, pk.int_(0)))])
    hide.label = ['mm_dc_cursor']
    first.label.remove('mm_dc_cursor')
    st[call_i:call_i] = [hide]
    st[i:i] = block
    new[f] = st
    # PlayHUDSound: held back while the port says so (the D-pad's steps of a move)
    f = pk.func('Sqex03GameHUDBase', 'PlayHUDSound'); st = stmts(f)
    ret_none = clone(st[pk.find(st, 'return none')])
    st[0].label = (st[0].label or []) + ['mm_snd_go']
    st[0:0] = [Node(0x07, [('jmp', 'mm_snd_go'), ('e', ne0(bridge(CMD_SOUND_MUTED)))]), ret_none]
    new[f] = st
    for n, (cls, fn, axis) in enumerate(MOUSE_MENUS):
        f = pk.func(cls, fn); st = stmts(f)
        hits = [k for k, x in enumerate(st) if pk.text(x).startswith('self.m_xHUD.self.m_Common.DrawCursor(')]
        assert hits, (cls, fn)
        hint = MOUSE_DIRECT.get((cls, fn), (None, 0))[1]
        for k in reversed(hits):
            b = bridge(CMD_MENU_ID, pk.int_(n + 1), pk.int_(axis + 16 * hint))
            b.mem = st[k].mem   # a jump to the cursor's call lands on this, before it
            st.insert(k, b)
        if (cls, fn) in MOUSE_DIRECT:
            direct(pk, f, st, n + 1, cls, MOUSE_DIRECT[(cls, fn)], bridge, cursol, stmts)
        new[f] = st
    # the pause screen's kind (0 none; the pause menu, a tutorial, an item's window,
    # the Select menu...), every frame of play: while it is not 0 the mouse is the menus'
    f = pk.func('Sqex03GameHUDCommon', 'DrawPause_Battle'); st = stmts(f)
    kind = findnode(st[0], 'self.m_xHUD.self.m_ePauseDrawType', pk)
    b = bridge(CMD_MENU_OPEN, clone(kind))
    b.mem = st[0].mem
    st.insert(0, b)
    new[f] = st
    # the pause menu's pages: which is drawn, slid how far (0, 0 at rest)
    for cls, fn, page in MOUSE_PAGES:
        f = pk.func(cls, fn); st = stmts(f)
        off = {}
        for x in st:
            for axis in ('X', 'Y'):
                if axis not in off:
                    try:
                        off[axis] = clone(findnode(x, 'self.m_vPauseOffset.' + axis, pk))
                    except KeyError:
                        pass
        assert len(off) == 2, (cls, fn)
        b = bridge(CMD_PAUSE_PAGE, pk.int_(page), off['X'], off['Y'])
        b.mem = st[0].mem
        st.insert(0, b)
        new[f] = st
    # the value arrows: the left one is the gauge menu's sprite 0, the right one 1,
    # each placed in xParam just before it is drawn (the selected row's alone)
    for cls, fn in MOUSE_ARROWS:
        f = pk.func(cls, fn); st = stmts(f)
        def member(name):
            for x in st:
                try:
                    return clone(findnode(x, 'xParam.' + name, pk))
                except KeyError:
                    pass
            raise KeyError((cls, fn, name))
        for side in (0, 1):
            k = [i for i, x in enumerate(st) if pk.text(x).startswith('self.m_xMenuGauge.DrawLast(%d, xParam,' % side)]
            assert len(k) == 1, (cls, fn, side, k)
            k = k[0]
            b = bridge(CMD_MENU_ARROW, pk.int_(side), member('m_fPosX'), member('m_fPosY'))
            b.mem = st[k].mem   # a jump to the arrow's draw lands on this, before it
            st.insert(k, b)
        new[f] = st


def direct(pk, f, st, menu, cls, how, bridge, cursol, stmts):
    """The port sets this menu's selection: before the cursor's place is worked out, the
    menu's index variable goes to the port with the entries' count, and if the port wants
    another entry (the pointer is on it) the variable is set to it and the cursor's sound
    played (bridges 39, 40). Where the cursor is placed by the layout's entry for the index
    alone, the port also asks for one other entry's place a frame (41-43)."""
    import re
    upd_fn, hint = how
    k_draw = [k for k, x in enumerate(st) if pk.text(x).startswith('self.m_xHUD.self.m_Common.DrawCursor(')][0]
    a = k_draw - 1
    while not pk.text(st[a]).startswith('xParam = '):
        a -= 1
    # the index variable and the count, from the function that moves it
    upd = stmts(pk.func(cls, upd_fn))
    var = count = None
    for x in upd:
        t = pk.text(x)
        m = re.match(r'(self\.m_i\w+) = (AddValueLimit|LoopValue)\(\1, 1, ', t)
        if m and re.search(re.escape(m.group(1)) + r'(?!\w)', pk.text(st[a])):
            var = x.parts[0][1]
            call = x.parts[1][1]
            args = [v for kk, v in call.parts if kk == 'e']
            if m.group(2) == 'AddValueLimit':
                count = clone(args[2])
            else:   # LoopValue(v, 1, 0, max): max + 1 of them
                assert pk.text(args[2]) == '0', t
                count = pk.native('Add_IntInt', clone(args[3]), pk.int_(1))
            break
    if var is None and cls == 'Sqex03GameHUDCommonSelect':   # Yes and No: the toggle, two of them
        var = pk.inst(cls, 'm_iSelect')
        count = pk.int_(2)
    assert var is not None, (cls, upd_fn)
    vt = pk.text(var)
    # where the block goes: before the statements that lead to the cursor and read the variable
    reads = re.compile(re.escape(vt) + r'(?!\w)')   # the variable itself, not m_iSelectState
    start = a
    while start > 0 and reads.search(pk.text(st[start - 1])):
        start -= 1
    first = st[start]
    lbl = 'mm_direct_%d' % menu
    first.label = (first.label or []) + [lbl]
    want = Node(0x07, [('jmp', lbl), ('e', pk.native('NotEqual_IntInt', bridge(CMD_MENU_WANT, pk.int_(menu), clone(var),
                                                                                  clone(count)), clone(var)))],
                first.mem)
    block = [want, pk.let(clone(var), bridge(CMD_MENU_WANTED)),
             Node(0x07, [('jmp', lbl), ('e', pk.native('NotEqual_IntInt', bridge(CMD_HOVER_SOUND), pk.int_(0)))]),
             clone(cursol)]
    # the survey: only where the cursor is the layout's entry for the index (the place's
    # statement right before the cursor's call, but for a local it reads that the statement
    # before it sets: OptionConfig's iAdjust), and the call's arguments read that place alone
    between = [pk.text(x) for x in st[a + 1:k_draw] if 'UpdateDisplayParam(35,' not in pk.text(x)]
    args = [v for kk, v in inner_call(st[k_draw]).parts if kk == 'e']
    simple = not hint and not between and all(not reads.search(pk.text(x)) for x in args[:2])
    if simple:
        idx_stmt = clone(st[a])
        survey_k = bridge(CMD_MENU_SURVEY_K)
        locals_ = {}
        for x in st[start:a]:   # a local set on the way (iAdjust = ...): its expression, the index in it
            t = pk.text(x)
            if x.op == 0x0F and x.parts[0][1].op == 0x00:
                locals_[pk.text(x.parts[0][1])] = clone(x.parts[1][1])
        for name, e in locals_.items():
            subst(idx_stmt, lambda nd, name=name: pk.text(nd) == name, lambda nd, e=e: clone(e))
        subst(idx_stmt, lambda nd: pk.text(nd) == vt, lambda nd: clone(survey_k))
        # first, so that the jump past the setting (no entry wanted) does not skip it
        lbl2 = 'mm_want_%d' % menu
        want.label = [lbl2]
        survey = Node(0x07, [('jmp', lbl2), ('e', pk.native('GreaterEqual_IntInt',
                                                            bridge(CMD_MENU_SURVEY, pk.int_(menu), clone(count)),
                                                            pk.int_(0)))], want.mem)
        want.mem = None
        block = [survey, idx_stmt, bridge(CMD_MENU_SURVEY_AT, clone(args[0]), clone(args[1]))] + block
    st[start:start] = block


def speaker_names(pk, new, gi_bridge):
    """A speaker's name through the port (bridge 34) before the script compares it.

    The message data's speaker name (m_Name, by GetNameString) is both what
    is shown and what the script tells its speakers by: it compares it with
    the names it knows (Japanese, English, Chinese, a few French) to pick the
    portrait (Sqex03GameHUDTalk.NextMessage, Sqex03GameHUDGroupMessage.
    DrawFaceIcon, which then asks the native GetFaceIcon), the speaker's talk
    animation and look (NextMessage), and the dragon's (Sqex03GameHUDTalk.
    Open). A translation that renames a speaker lost all of them (#57). The
    name each of these keeps for itself (a local variable, or DrawFaceIcon's
    own copy of it) goes to the port first, which writes the English name into
    it when the game's language's catalogue (a mod's) names the speaker so:
    `msgctxt "speaker"`, the English as the msgid. What is shown is read
    apart from these (Sqex03GameHUDTalk.DrawFaceIcon, GroupMessage.Draw), and
    stays the translation's."""
    sites = (('Sqex03GameHUDTalk', 'Open', 'strName = self.m_xMessage.self.m_xData.GetNameString('
              'self.m_xMessage.self.m_xData.GetMessageData(I).m_iName)', 'strName'),
             ('Sqex03GameHUDTalk', 'NextMessage', 'sName = self.m_xMessage.self.m_xData.GetNameString(xMesData.m_iName)',
              'sName'))
    for cls, fn, text, var in sites:
        f = pk.func(cls, fn); st = pk.parse(f)
        i = pk.find(st, text)
        st.insert(i + 1, gi_bridge(CMD_SPEAKER, pk.local(f, var)))
        new[f] = st
    # DrawFaceIcon(sName, ...): after the optional parameters' entries (EX_Nothing
    # each) that open the function, before the first comparison
    f = pk.func('Sqex03GameHUDGroupMessage', 'DrawFaceIcon'); st = pk.parse(f)
    i = 0
    while st[i].op == 0x0B:
        i += 1
    assert pk.text(st[i]).startswith("if !(OrOr_BoolBool(OrOr_BoolBool(EqualEqual_StrStr(sName, u'"), pk.text(st[i])
    s = gi_bridge(CMD_SPEAKER, pk.local(f, 'sName'))
    s.mem = st[i].mem   # a jump to the first comparison lands on this, before it
    st.insert(i, s)
    new[f] = st


def sha1(b):
    return hashlib.sha1(b).hexdigest()


def header_bodies(text, pk):
    """The new bodies a header (its text) holds, made from the package `pk`:
    {export: body}; none if the header is for the other version's package."""
    import re, struct
    if re.search(r'k_menu_patch_orig_sha1\[\] = "(\w+)"', text).group(1) != sha1(pk.u):
        return {}
    d = text[text.index('k_menu_patch_ops[]'):]
    d = bytes(int(x, 16) for x in re.findall(r'\b0x([0-9a-f]{2})\b', d[:d.index('};')]))
    out, p = {}, 0
    while p < len(d):
        f, olds, news, nops = struct.unpack_from('<IIII', d, p); p += 16
        old, body = pk.body(f), b''
        assert len(old) == olds
        for _ in range(nops):
            if d[p] == 0:
                at, n = struct.unpack_from('<II', d, p + 1); p += 9
                body += old[at:at + n]
            else:
                n = struct.unpack_from('<I', d, p + 1)[0]; p += 5
                body += d[p:p + n]; p += n
        assert len(body) == news
        out[f] = body
    return out


def past_bodies(path, pk, past, names, now):
    """The SHA-1s of the bodies earlier versions gave each function now
    patched: {export: [sha1 ...]}, of the header at `path` (its own list, and
    the bodies it holds) and the `past` ones."""
    import re
    got = {f: [] for f in names}
    by_name = {n: f for f, n in names.items()}
    def add(f, h):
        if f in got and h not in got[f] and h not in now[f]:
            got[f].append(h)
    for p in past + [path]:
        if not os.path.exists(p):
            continue
        text = open(p, encoding='utf-8').read()
        for f, body in header_bodies(text, pk).items():
            add(f, sha1(body))
        if p == path:
            for n, h in re.findall(r'\{ /\* (\S+) \*/ \d+, "(\w{40})" \}', text):
                add(by_name.get(n), h)
    return got


def tables_sha1(u):
    """SHA-1 of what the numbers in a function's body mean in a package: the
    version, the names, the imports, and each export's class, super, outer,
    name and archetype. (script_package.cpp makes the same of a mod's.)"""
    import struct
    s = upk.summary(u)
    h = hashlib.sha1(u[4:8])
    p = s['name_off']
    for _ in range(s['name_n']):
        n = struct.unpack_from('>i', u, p)[0]
        n = 4 + (n if n >= 0 else -2 * n)
        h.update(u[p:p + n])
        p += n + 8          # the name's flags
    h.update(u[s['imp_off']:s['imp_off'] + 28 * s['imp_n']])
    p = s['exp_off']
    for _ in range(s['exp_n']):
        h.update(u[p:p + 24])
        p += 48 + 4 * struct.unpack_from('>I', u, p + 44)[0] + 20
    return h.hexdigest()


def props_sha1(pk):
    """SHA-1 of every property and struct (its size, then its body), and the
    import numbers of their classes."""
    import struct
    classes = sorted({e['cls'] for e in pk.exps if e['cls'] < 0 and
                      (pk.oname(e['cls']).endswith('Property') or pk.oname(e['cls']) == 'ScriptStruct')})
    h = hashlib.sha1()
    for i, e in enumerate(pk.exps):
        if e['cls'] in classes:
            h.update(struct.pack('>I', e['size']) + pk.body(i + 1))
    return classes, h.hexdigest()


def write_header(path, pk, bodies, size, sha, full, past):
    """The patch as src/patches/script_package.cpp applies it to the player's
    own package: per function, its export index and its new body as copies
    from the original body plus the bytes that are new -- none of the title's
    bytecode is in the file, only offsets into it. And for a mod's package:
    the functions in groups, their original and earlier bodies' SHA-1s, and
    the package's tables'."""
    import difflib, struct
    stream = bytearray()
    for f, old, new in bodies:
        ops = bytearray()
        nops = 0
        for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(None, old, new, autojunk=False).get_opcodes():
            if tag == 'equal':
                ops += struct.pack('<BII', 0, i1, i2 - i1)
            elif j2 > j1:
                ops += struct.pack('<BI', 1, j2 - j1) + new[j1:j2]
            else:
                continue
            nops += 1
        stream += struct.pack('<IIII', f, len(old), len(new), nops) + ops
    ver = sha1(bytes(stream))[:16]
    def arr(b):
        return ',\n'.join('    ' + ','.join('0x%02x' % x for x in b[i:i + 16]) for i in range(0, len(b), 16))

    # ---- for a mod's package ----
    names = {f: '%s.%s' % (pk.outer(f), pk.exps[f - 1]['name']) for f, _, _ in bodies}
    keys = [g[0] for g in GROUPS]
    group = {}
    for f, n in names.items():
        g = GROUP_OF.get(n) or GROUP_OF.get(n.split('.')[0])
        assert (g is None) == (f in full and g is None), n
        assert g or f in full, '%s is in no group' % n
        group[f] = g or 'full'
    off = {f: pk.exps[f - 1]['off'] for f in names}
    now = {f: (sha1(old), sha1(new)) for f, old, new in bodies}
    older = past_bodies(path, pk, past, names, now)
    s = pk.s
    classes, psha = props_sha1(pk)
    mods = ''
    mods += '/* For a mod\'s package (src/patches/script_package.cpp). What it has to have in\n'
    mods += ' * common with the original for the functions\' numbers to mean the same in it: the\n'
    mods += ' * first names, imports and exports, so many of each; and the properties and structs\n'
    mods += ' * (the exports of these classes). */\n'
    mods += 'static const unsigned k_menu_patch_tables[3] = { %d, %d, %d };\n' % (s['name_n'], s['imp_n'], s['exp_n'])
    mods += 'static const char k_menu_patch_tables_sha1[] = "%s";\n' % tables_sha1(pk.u)
    mods += 'static const int k_menu_patch_props[] = { %s };\n' % ', '.join('%d' % c for c in classes)
    mods += 'static const char k_menu_patch_props_sha1[] = "%s";\n' % psha
    mods += '/* the groups: what each is; in whole or not at all; the group it is of no use without (or -1) */\n'
    mods += 'static const struct {\n    const char* what;\n    bool whole;\n    int needs;\n} k_menu_patch_groups[] = {\n'
    for k, what, whole, needs in GROUPS:
        mods += '    { "%s", %s, %d },\n' % (what, 'true' if whole else 'false', keys.index(needs) if needs else -1)
    mods += '};\n'
    mods += 'static const int k_menu_patch_menu_group = %d;   /* the Settings pages */\n' % keys.index('menu')
    mods += '/* per function, as the ops have them: its name, its group, where its body is in the\n'
    mods += ' * original, and the SHA-1s of that body and of the new one */\n'
    mods += 'static const struct {\n    const char* name;\n    int group;\n    unsigned at;\n'
    mods += '    const char* orig;\n    const char* now;\n} k_menu_patch_fns[] = {\n'
    for f, _, _ in bodies:
        mods += '    { "%s", %d, %d,\n      "%s", "%s" },\n' % (names[f], keys.index(group[f]), off[f], *now[f])
    mods += '};\n'
    mods += '/* the bodies earlier versions of the patch gave a function: its place above, the SHA-1 */\n'
    mods += 'static const struct {\n    int fn;\n    const char* sha1;\n} k_menu_patch_past[] = {\n'
    for i, (f, _, _) in enumerate(bodies):
        for h in older[f]:
            mods += '    { /* %s */ %d, "%s" },\n' % (names[f], i, h)
    mods += '};\n'
    mods += 'static const char k_menu_patch_mods[] = "%s";   /* the version of the above */\n' % sha1(mods.encode())[:16]

    with open(path, 'w', newline='\n') as h:
        h.write('/* Generated by tools/menu_patch.py -- do not edit. The Graphics Settings\n'
                ' * patch to SQEX03GAME.XXX (see src/patches/menu_patch.cpp). */\n')
        h.write('static const char k_menu_patch_version[] = "%s";\n' % ver)
        h.write('static const char k_menu_patch_orig_sha1[] = "%s";\n' % ORIG_SHA1)
        h.write('static const char k_menu_patch_eboot[] = "%s";\n' % ('1.01' if ORIG_SHA1 == ORIG_SHA1_101 else '1.00'))
        h.write('static const char k_menu_patch_sha1[] = "%s";\n' % sha)
        h.write('static const unsigned k_menu_patch_size = %d;\n' % size)
        h.write('static const unsigned k_menu_patch_count = %d;\n' % len(bodies))
        h.write('/* per function: u32 export, old size, new size, op count (LE); ops: 0 copy(off, len) | 1 insert(len, bytes) */\n')
        h.write('static const unsigned char k_menu_patch_ops[] = {\n%s\n};\n' % arr(stream))
        h.write(mods)
    print('wrote %s (%d bytes of ops, version %s; %d earlier bodies known)'
          % (path, len(stream), ver, sum(len(x) for x in older.values())))


def quit_entries(pk, new, bridge):
    """Quit Game on the title menu, Quit Game and Photo Mode on the Select menu.

    The Quit entries ask first, in the title's own Yes/No window with No under
    the cursor, and Yes tells the port (bridge CMD_QUIT), which ends the game
    once no save is being written. Text: MAGIC+20 the title menu's entry and
    MAGIC+29 its description (the menu looks nine entries on), MAGIC+21 and
    +22 the Select menu's, MAGIC+23 and +24 the questions.

    Photo Mode (entry 4, between Abandon Mission and Quit Game) is there
    when the port says the photo mode can start (bridge CMD_PHOTOMODE, 0, as
    the menu opens); chosen, it tells the port (CMD_PHOTOMODE, 1) and the menu
    closes as Back closes it. The photo mode starts with the next frame of
    play. Text: MAGIC+25 its label, +26 its description."""
    T_LABEL, S_LABEL, S_DESC, T_ASK, S_ASK = MAGIC + 20, MAGIC + 21, MAGIC + 22, MAGIC + 23, MAGIC + 24
    P_LABEL, P_DESC = MAGIC + 25, MAGIC + 26
    def swap_int(node, old, new_):
        hits = []
        def pred(n):
            if (n.op, n.parts) == (old.op, old.parts):
                hits.append(n)
                return True
            return False
        subst(node, pred, lambda n: new_)
        assert len(hits) == 1, (pk.text(node), len(hits))
        return node
    def unless(cond, target):
        return Node(0x07, [('jmp', target), ('e', cond)])
    def label(s, name):
        s.label = (s.label or []) + [name]
        return name
    def ask(open_stmt, old_index, index):
        """The Yes/No window opened on our question, with No under the cursor."""
        s = swap_int(clone(open_stmt), pk.int_(old_index), pk.int_(index))
        c = inner_call(s)
        args = [x for x in c.parts if x[0] == 'e']
        assert len(args) == 7, pk.text(s)
        args[6] = ('e', pk.byte_(1))       # eDefault: No
        c.parts = c.parts[:1] + args + [('u8', 0x16)]
        return s

    # ---- the Yes/No window draws its question with DrawMessage, which reads
    # the message data's own table; a question of ours (an index from MAGIC
    # up) is drawn as the window draws "Yes": GetString, which the port
    # answers ----
    f = pk.func('Sqex03GameHUDCommonSelect', 'DrawYesNo'); st = pk.parse(f)
    i = pk.find(st, 'DrawMessage(self.m_xMessage, self.m_iMesIndex, xParam.m_fPosX, xParam.m_fPosY, 14f, b1)')
    msg = findnode(st[i], 'self.m_xMessage')
    idx = findnode(st[i], 'self.m_iMesIndex')
    yes = [s for s in st if pk.text(s).startswith('DrawString(self.m_xHUD.self.m_MessageData[84].GetString(0),')]
    assert len(yes) == 1
    ds = clone(yes[0])
    txt = findnode(ds, 'self.m_xHUD.self.m_MessageData[84].GetString(0)')
    subst(txt, lambda n: pk.text(n) == 'self.m_xHUD.self.m_MessageData[84]', lambda n: clone(msg))
    swap_int(txt, pk.int_(0), clone(idx))
    assert pk.text(txt) == 'self.m_xMessage.GetString(self.m_iMesIndex)', pk.text(txt)
    ret = pk.find(st, 'return nothing')
    ours = unless(pk.native('GreaterEqual_IntInt', clone(idx), pk.int_(MAGIC)), label(st[i], 'title_msg'))
    skip = Node(0x06, [('jmp', st[ret].mem)])
    st[i:i] = [ours, ds, skip]
    new[f] = st

    # ---- the title menu: a last entry ----
    TM = 'Sqex03GameHUDTitleMenu'
    for fn in ('Initialize', 'SetIn'):
        f = pk.func(TM, fn); st = pk.parse(f)
        for i in reversed(pk.find(st, 'self.m_iSelectList.AddItem(4)', 2)):
            st.insert(i + 1, swap_int(clone(st[i]), pk.int_(4), pk.int_(T_LABEL)))
        new[f] = st
    st = pk.parse(pk.func(TM, 'CursorAnim'))
    picked = st[pk.find(st, 'self.m_iPreSelect = self.m_iSelectList[self.m_iSelect]')].parts[1][1]
    f = pk.func(TM, 'CheckInput'); st = pk.parse(f)
    state = findnode(st[pk.find(st, 'self.m_iState = 1')], 'self.m_iState')
    def set_state(v):
        return pk.let(clone(state), pk.int_(v))
    def state_is(v):
        return pk.native('EqualEqual_IntInt', clone(state), pk.int_(v))
    i = pk.find(st, 'self.m_xHUD.self.m_Common.SetCommonCursorMode(b1)')
    click = clone(st[pk.find(st, 'PlayHUDSound(obj(Click01))')])
    open_ = st[pk.find(st, 'self.m_xHUD.OpenCommonSelectWindow(self.m_xHUD.self.m_MessageData[100], 17, none, b0, '
                           '<empty>, <empty>, <empty>)')]
    out = clone(st[pk.find(st, 'goto 0x0188', 3)[0]])
    st[i:i] = [unless(pk.native('EqualEqual_IntInt', clone(picked), pk.int_(T_LABEL)), label(st[i], 'enter')),
               click, ask(open_, 17, T_ASK), set_state(2), out]
    new[f] = st
    # state 2, the question asked: its answer is read where the title's own
    # question's is (CheckMessage), and nothing else runs that frame
    f = pk.func(TM, 'UpdataDraw'); st = pk.parse(f)
    i = pk.find(st, 'switch(self.m_iState)')
    ret = pk.find(st, 'return nothing')
    st[i:i] = [unless(state_is(2), label(st[i], 'states')), clone(st[pk.find(st, 'CheckMessage()')]),
               Node(0x06, [('jmp', st[ret].mem)])]
    new[f] = st
    f = pk.func(TM, 'CheckMessage'); st = pk.parse(f)
    i = pk.find(st, 'if !(EqualEqual_IntInt(iResult, 0)) goto 0x00a7')
    no = clone(st[i])                      # not Yes: on to the title's own "No", which goes back to state 0
    ret = pk.find(st, 'return nothing')
    st[i:i] = [unless(state_is(2), label(st[i], 'back')), no, bridge(CMD_QUIT), set_state(3),
               Node(0x06, [('jmp', st[ret].mem)])]
    new[f] = st

    # ---- the Select menu's root: a last entry, 3 ----
    # The layout has two rows and a third added for the DLC's music (its own
    # sprites 33 and 34, text 36, cursor 35). An entry from the third on is
    # drawn with the third's, a row lower each (ROW px).
    SR = 'Sqex03GameHUDSelectMenu_Root'
    ROW = 36.0
    f = pk.func(SR, 'SetIn'); st = pk.parse(f)
    i = pk.find(st, 'self.m_xList.AddItem(2)')
    quit_item = swap_int(clone(st[i]), pk.int_(2), pk.int_(3))
    photo_item = swap_int(clone(st[i]), pk.int_(2), pk.int_(4))
    st[i + 1:i + 1] = [unless(pk.native('NotEqual_IntInt', bridge(CMD_PHOTOMODE), pk.int_(0)),
                              label(quit_item, 'no_photo')),
                       photo_item, quit_item]
    new[f] = st

    f = pk.func(SR, 'UpdateSelect'); st = pk.parse(f)
    sstate = findnode(st[pk.find(st, 'self.m_iSelectState = 1')], 'self.m_iSelectState')
    def set_sstate(v):
        return pk.let(clone(sstate), pk.int_(v))
    retire = pk.find(st, 'if !(EqualEqual_IntInt(self.m_xList[self.m_iSelect], 2)) goto 0x028c')
    entry = findnode(st[retire], 'self.m_xList[self.m_iSelect]')
    open_ = st[pk.find(st, 'self.m_xHUD.OpenCommonSelectWindow(self.m_xParent.self.m_MessageData, 4, none, b0, '
                           '<empty>, <empty>, <empty>)')]
    other = pk.find(st, 'self.m_xParent.self.m_iNextType = Add_IntInt(1, self.m_xList[self.m_iSelect])')
    out = clone(st[pk.find(st, 'goto 0x02cd')])
    cursor = clone(st[pk.find(st, 'self.m_xHUD.self.m_Common.SetCommonCursorMode(b0)', 2)[0]])
    # Back's own way out of the menu (state 0): the parent told 5, the page let go
    close = [clone(st[pk.find(st, 'self.m_xParent.self.m_iNextType = 5', 2)[0]]),
             clone(st[pk.find(st, 'self.m_bActive = false', 2)[0]]),
             clone(st[pk.find(st, 'self.m_eHudState = b3', 3)[0]])]
    quit_ = unless(pk.native('EqualEqual_IntInt', clone(entry), pk.int_(3)), label(st[other], 'child'))
    photo = unless(pk.native('EqualEqual_IntInt', clone(entry), pk.int_(4)), label(quit_, 'quit_test'))
    photo.mem = st[other].mem              # the jump past the Retire entry lands on these tests
    st[other:other] = [photo, bridge(CMD_PHOTOMODE, pk.int_(1)), clone(cursor), set_sstate(0)] + close + [clone(out),
                       quit_, ask(open_, 4, S_ASK), set_sstate(4), out]
    # state 4, the question asked; 5, Yes: nothing more happens
    res = clone(st[pk.find(st, 'iResult = self.m_xHUD.GetCommonSelectWindowResult()')])
    result = res.parts[0][1]
    ret_mem = st[pk.find(st, 'return nothing')].mem
    def leave():
        return Node(0x06, [('jmp', ret_mem)])
    def result_is(v):
        return pk.native('EqualEqual_IntInt', clone(result), pk.int_(v))
    sw = pk.find(st, 'switch(self.m_iSelectState)')
    assert sw == 0
    not_yes = unless(result_is(1), ret_mem)
    not_yes.label = ['not_yes']
    st[0:0] = [unless(pk.native('EqualEqual_IntInt', clone(sstate), pk.int_(4)), label(st[0], 'states')),
               res,
               unless(result_is(0), 'not_yes'), bridge(CMD_QUIT), set_sstate(5), leave(),
               not_yes, cursor, set_sstate(0), leave()]
    new[f] = st

    f = pk.func(SR, 'Draw'); st = pk.parse(f)
    I = pk.local(f, 'I')
    sel = findnode(st[pk.find(st, 'if !(Less_IntInt(self.m_iSelect, 2)) goto 0x0718')], 'self.m_iSelect')
    lst = lambda at: findnode(st[pk.find(st, 'switch(self.m_xList[%s])' % at)],  # noqa: E731
                              'self.m_xList[%s]' % at)
    row_entry, sel_entry = lst('I'), lst('self.m_iSelect')
    label_of = st[pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(1)')]
    def text(index):
        return swap_int(clone(label_of), pk.int_(1), pk.int_(index))
    # the row's text, after the switch that finds the title's own
    i = pk.find(st, 'if !(Less_IntInt(I, 2)) goto 0x0344')
    t = unless(pk.native('EqualEqual_IntInt', clone(row_entry), pk.int_(3)), label(st[i], 'row_text'))
    t4 = unless(pk.native('EqualEqual_IntInt', clone(row_entry), pk.int_(4)), label(t, 'row_text_quit'))
    t4.mem = st[i].mem
    st[i:i] = [t4, text(P_LABEL), t, text(S_LABEL)]
    # the rows from the third on: a row lower each
    down = lambda n: pk.native('Multiply_FloatFloat', pk.float_(ROW),  # noqa: E731
                               Node(0x38, [('u8', 0x3F), ('e', pk.native('Subtract_IntInt', n, pk.int_(2)))]))
    def offset(n, off):
        c = inner_call(n)
        args = [x for x in c.parts if x[0] == 'e']
        args[3] = ('e', off)
        c.parts = c.parts[:1] + args + [('u8', 0x16)]
    for k in (33, 34):
        offset(st[pk.find(st, 'self.m_xMenu.Draw(%d, self.m_xHUD.self.Canvas, <empty>, <empty>, <empty>, <empty>, '
                              '<empty>, <empty>)' % k)], down(clone(I)))
    gp = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(36, <empty>)')
    ds = pk.find(st, 'self.m_xParent.DrawString(sText, xParam.m_fPosX, xParam.m_fPosY, <empty>, <empty>, false, fAlpha, '
                     'b0, 14f, <empty>, <empty>)', 3)
    posy = findnode(st[ds[0]], 'xParam.m_fPosY')
    def lower(by):
        return pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), by))
    st.insert(gp + 1, lower(down(clone(I))))
    # the cursor
    gp = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(35, <empty>)')
    st.insert(gp + 1, lower(down(clone(sel))))
    # the selected entry's description, after the switch that finds the title's own
    i = pk.find(st, 'self.m_xParent.DrawString(sText, xParam.m_fPosX, xParam.m_fPosY, <empty>, <empty>, false, fAlpha, '
                    'b0, 14f, <empty>, <empty>)', 3)[2]
    t = unless(pk.native('EqualEqual_IntInt', clone(sel_entry), pk.int_(3)), label(st[i], 'desc_text'))
    t4 = unless(pk.native('EqualEqual_IntInt', clone(sel_entry), pk.int_(4)), label(t, 'desc_text_quit'))
    t4.mem = st[i].mem
    st[i:i] = [t4, text(P_DESC), t, text(S_DESC)]
    new[f] = st


def find_prefix(pk, st, prefix):
    """The one statement whose text starts so."""
    hits = [i for i, s in enumerate(st) if pk.text(s).startswith(prefix)]
    assert len(hits) == 1, (prefix, hits)
    return hits[0]


def to_float(n):
    """IntToFloat(n)"""
    return Node(0x38, [('u8', 0x3F), ('e', n)])


def call_args(call, change):
    """A function call's arguments, changed by change(list of ('e', node)) in place."""
    assert call.op in (0x1B, 0x1C), call.op
    args = [x for x in call.parts if x[0] == 'e']
    change(args)
    call.parts = call.parts[:1] + args + [('u8', 0x16)]
    return call


def scrolling(pk, st, f, bridge):
    """The Display page's Draw, as graphics_page leaves it (a loop over the page's rows), made to show as many
    rows as the port says (bridge 25) from the port's first shown one on: the row shown k-th is drawn at the
    layout's row k, or past its last (MAX_ROWS) with the last one's sprites, ROW_H lower each, and its text and
    is-default are asked for by k. The port moves the first shown row so that the selected one is shown (bridge
    24, first thing), and says where it is: there go its arrows and the cursor."""
    I = pk.local(f, 'I')
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')
    last = MAX_ROWS - 1

    def place(n):     # the layout's row a row shown n-th is drawn with
        return pk.native('Min', clone(n), pk.int_(last))

    def past(n):      # how many rows past the layout's last it is
        return pk.native('Max', pk.int_(0), pk.native('Subtract_IntInt', clone(n), pk.int_(last)))

    def lower(n):     # that, in pixels
        return pk.native('Multiply_FloatFloat', pk.float_(ROW_H), to_float(past(n)))

    def shown_at():   # the selected row's place among the shown ones
        return bridge(CMD_SCROLL, clone(sel))

    loop = find_prefix(pk, st, 'if !(Less_IntInt(I, ')
    st[loop].parts[1] = ('e', pk.native('Less_IntInt', clone(I), bridge(CMD_SHOWN)))
    for k in (0, 9):  # the row's bar and icon
        c = inner_call(st[pk.find(st, 'self.m_xMenu.Draw(Add_IntInt(%d, I), self.m_xHUD.self.Canvas, <empty>, <empty>, '
                                      '<empty>, <empty>, <empty>, <empty>)' % k)])

        def put(args, k=k):
            args[0] = ('e', pk.native('Add_IntInt', pk.int_(k), place(I)))
            args[3] = ('e', lower(I))
        call_args(c, put)
    posy = findnode(st[find_prefix(pk, st, 'DrawString(sText, xParam.m_fPosX, xParam.m_fPosY, <empty>, <empty>,')],
                    'xParam.m_fPosY')
    for base in (25, 32):   # the label's and the value's place
        i = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(Add_IntInt(%d, I), <empty>)' % base)
        subst(st[i], lambda n, base=base: pk.text(n) == 'Add_IntInt(%d, I)' % base,
              lambda n, base=base: pk.native('Add_IntInt', pk.int_(base), place(I)))
        st.insert(i + 1, pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), lower(I))))

    def arrows(args):       # DrawArrow(100 x past + 32 + place, sText, the selected row is shown here)
        args[0] = ('e', pk.native('Add_IntInt', pk.native('Multiply_IntInt', pk.int_(100), past(I)),
                                  pk.native('Add_IntInt', pk.int_(32), place(I))))
        args[2] = ('e', pk.native('EqualEqual_IntInt', shown_at(), clone(I)))
    call_args(st[find_prefix(pk, st, 'DrawArrow(Add_IntInt(32, I), sText, ')], arrows)
    # the cursor
    i = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(Add_IntInt(16, self.m_iSelect), <empty>)')
    subst(st[i], lambda n: pk.text(n) == 'Add_IntInt(16, self.m_iSelect)',
          lambda n: pk.native('Add_IntInt', pk.int_(16), place(shown_at())))
    st.insert(i + 1, pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), lower(shown_at()))))
    # first of all: the port follows the selected row
    st.insert(0, shown_at())


def arrow_rows(pk, st, f, row_h):
    """A page's DrawArrow(iIndex, ...): an iIndex of 100 x k + n draws the arrows at layout param n's place, k
    rows (row_h pixels each) lower. The title's own calls (n alone) draw where they did."""
    idx = pk.local(f, 'iIndex')
    i = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(iIndex, <empty>)')
    subst(st[i], lambda n: pk.text(n) == 'iIndex', lambda n: pk.native('Percent_IntInt', clone(idx), pk.int_(100)))
    j = pk.find(st, 'fY = xParam.m_fPosY')
    st[j].parts[1] = ('e', pk.native('Add_FloatFloat', st[j].parts[1][1],
                                     pk.native('Multiply_FloatFloat', pk.float_(row_h),
                                               to_float(pk.native('Divide_IntInt', clone(idx), pk.int_(100))))))


def visual_page(pk, new, bridge):
    """The title's Visual Settings page (Sqex03GameHUDOptionBrightness: Brightness, Gamma and Blood
    Splatter) gets the port's rows after its own three (bridge 26 to 32; Blood on Screen and the HDR
    rows), each drawn with the third row's sprites VISUAL_ROW_H lower than the one before. Text:
    MAGIC+400+row label, MAGIC+500+row value, MAGIC+600+row description. Up and down go over all of
    them; left and right change ours through the port; the page's begin, reset, apply and changed?
    take ours along."""
    VIS = 'Sqex03GameHUDOptionBrightness'
    N = VISUAL_ROWS
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')

    def rows():
        return pk.native('Add_IntInt', pk.int_(N), bridge(CMD_V_ROWS))

    def unless(cond, target):
        return Node(0x07, [('jmp', target), ('e', cond)])

    def label(s, name):
        s.label = (s.label or []) + [name]
        return name

    def is3(n):
        return n.op == 0x2C and n.parts == [('u8', N)]

    # UpdateSelect: up and down over every row; left and right on ours too
    f = pk.func(VIS, 'UpdateSelect'); st = pk.parse(f)
    for t in ('self.m_iSelect = AddValueLimit(self.m_iSelect, -1, 3, <empty>)',
              'self.m_iSelect = AddValueLimit(self.m_iSelect, 1, 3, <empty>)'):
        subst(st[pk.find(st, t)], is3, lambda n: rows())
    hits = [i for i, s in enumerate(st) if pk.text(s).startswith('if !(Less_IntInt(self.m_iSelect, 3)) goto')]
    assert len(hits) == 2, hits
    for i in hits:
        subst(st[i], is3, lambda n: rows())
    new[f] = st

    # OperateValue(iSelect, iValue): a row of ours is changed by the port; the arrows flash as for the others
    f = pk.func(VIS, 'OperateValue'); st = pk.parse(f)
    isel, ival = pk.local(f, 'iSelect'), pk.local(f, 'iValue')
    assert pk.text(st[0]).startswith('switch(iSelect)'), pk.text(st[0])
    lft = clone(st[pk.find(st, 'bLeftChange = Less_IntInt(iValue, 0)')])
    rgt = clone(st[pk.find(st, 'bRightChange = Greater_IntInt(iValue, 0)')])
    flash = pk.find(st, 'if !(bLeftChange) goto 0x020d')
    st[0:0] = [unless(pk.native('GreaterEqual_IntInt', clone(isel), pk.int_(N)), label(st[0], 'theirs')),
               lft, rgt, bridge(CMD_V_CHANGE, pk.native('Subtract_IntInt', clone(isel), pk.int_(N)), clone(ival)),
               Node(0x06, [('jmp', label(st[flash], 'flash'))])]
    new[f] = st

    # InitValue, ResetValue, ReflectValue: ours too
    for fn, cmd in (('InitValue', CMD_V_BEGIN), ('ResetValue', CMD_V_RESET), ('ReflectValue', CMD_V_APPLY)):
        f = pk.func(VIS, fn); st = pk.parse(f)
        i = pk.find(st, 'return nothing')
        s = bridge(cmd)
        s.mem = st[i].mem
        st.insert(i, s)
        new[f] = st

    # IsChangeValue: the title's own changed ? true : ours changed
    f = pk.func(VIS, 'IsChangeValue'); st = pk.parse(f)
    assert pk.text(st[0]).startswith('return OrOr_BoolBool('), pk.text(st[0])
    st[0].parts[0] = ('e', pk.cond(st[0].parts[0][1], Node(0x27, []),
                                   pk.native('NotEqual_IntInt', bridge(CMD_V_CHANGED), pk.int_(0))))
    new[f] = st

    # Draw: our rows after the title's, then the cursor on the selected one
    f = pk.func(VIS, 'Draw'); st = pk.parse(f)
    I = pk.local(f, 'I')
    ia = pk.find(st, 'DrawArrow(33, sText, EqualEqual_IntInt(self.m_iSelect, 2))')
    cursor = st[ia + 1]
    assert pk.text(cursor).startswith('if !(AndAnd_BoolBool(EqualEqual_IntInt(cast58(self.m_eHudState)'), pk.text(cursor)
    bar = st[pk.find(st, 'self.m_xMenu.Draw(Add_IntInt(0, I), self.m_xHUD.self.Canvas, <empty>, <empty>, <empty>, '
                         '<empty>, <empty>, <empty>)')]
    icon = st[pk.find(st, 'self.m_xMenu.Draw(Add_IntInt(5, I), self.m_xHUD.self.Canvas, <empty>, <empty>, <empty>, '
                          '<empty>, <empty>, <empty>)')]
    at_label = st[pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(iNull, <empty>)')]
    alpha = st[pk.find(st, 'fAlpha = Divide_FloatFloat(cast60(xParam.m_bColA), 255f)', 2)[0]]
    text = st[pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(21)')]
    show_label = st[pk.find(st, 'DrawString(sText, xParam.m_fPosX, xParam.m_fPosY, <empty>, <empty>, false, fAlpha, b0, '
                                '14f, <empty>, <empty>)')]
    at_value = st[pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(33, <empty>)')]
    show_value = st[pk.find(st, 'DrawString(sText, xParam.m_fPosX, xParam.m_fPosY, <empty>, <empty>, false, fAlpha, b1, '
                                '14f, <empty>, <empty>)')]
    posy = findnode(show_label, 'xParam.m_fPosY')

    def lower(n):     # our row n: n + 1 rows below the title's third
        return pk.native('Multiply_FloatFloat', pk.float_(VISUAL_ROW_H), to_float(n))

    def ours():
        return pk.native('Add_IntInt', clone(I), pk.int_(1))

    def lowered():
        return pk.let(clone(posy), pk.native('Add_FloatFloat', clone(posy), lower(ours())))

    def sprite(tpl, k):
        s = clone(tpl)

        def put(args):
            args[0] = ('e', pk.int_(k))
            args[3] = ('e', lower(ours()))
        call_args(inner_call(s), put)
        return s

    def text_of(base):
        s = clone(text)
        subst(s, lambda n: n.op == 0x2C and n.parts == [('u8', 21)],
              lambda n: pk.native('Add_IntInt', pk.int_(MAGIC + base), clone(I)))
        return s

    def value():
        s = clone(show_value)

        def put(args):   # not at its default: the colour the port's other rows have then
            args[3] = ('e', pk.cond(pk.native('EqualEqual_IntInt', bridge(CMD_V_ISDEF, clone(I)), pk.int_(0)),
                                    pk.byte_(6), pk.byte_(0)))
        return call_args(s, put)

    def arrow():
        s = clone(st[ia])

        def put(args):
            args[0] = ('e', pk.native('Add_IntInt', pk.int_(33), pk.native('Multiply_IntInt', pk.int_(100), ours())))
            args[2] = ('e', pk.native('EqualEqual_IntInt', clone(sel),
                                      pk.native('Add_IntInt', clone(I), pk.int_(N))))
        return call_args(s, put)
    start = pk.let(clone(I), pk.int_(0))
    start.mem = cursor.mem            # (a jump to the cursor's block would pass our rows by)
    test = unless(pk.native('Less_IntInt', clone(I), bridge(CMD_V_ROWS)), label(cursor, 'cursor'))
    test.label = ['ours']
    at = clone(at_label)
    subst(at, lambda n: pk.text(n) == 'iNull', lambda n: pk.int_(38))   # the third row's label
    loop = [start, test, sprite(bar, N - 1), sprite(icon, 5 + N - 1),
            at, lowered(), clone(alpha), text_of(400), clone(show_label),
            clone(at_value), lowered(), clone(alpha), text_of(500), value(), arrow(),
            clone(st[pk.find(st, 'AddAdd_PreInt(I)', 2)[0]]), Node(0x06, [('jmp', 'ours')])]
    st[ia + 1:ia + 1] = loop
    i = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(Add_IntInt(28, self.m_iSelect), <empty>)')
    subst(st[i], lambda n: pk.text(n) == 'Add_IntInt(28, self.m_iSelect)',
          lambda n: pk.native('Add_IntInt', pk.int_(28), pk.native('Min', clone(sel), pk.int_(N - 1))))
    st.insert(i + 1, pk.let(clone(posy), pk.native(
        'Add_FloatFloat', clone(posy),
        lower(pk.native('Max', pk.int_(0), pk.native('Subtract_IntInt', clone(sel), pk.int_(N - 1)))))))
    new[f] = st

    # DrawArrow: the arrows on a row of ours (index 100 x k + 33)
    f = pk.func(VIS, 'DrawArrow'); st = pk.parse(f)
    arrow_rows(pk, st, f, VISUAL_ROW_H)
    new[f] = st

    # DrawDetail: a row of ours has the port's description
    f = pk.func(VIS, 'DrawDetail'); st = pk.parse(f)
    sw = pk.find(st, 'switch(self.m_iSelect)')
    shown = next(k for k in range(sw, len(st)) if pk.text(st[k]).startswith('DrawString(sText,'))
    desc = clone(st[pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(15)')])
    subst(desc, lambda n: n.op == 0x2C and n.parts == [('u8', 15)],
          lambda n: pk.native('Add_IntInt', pk.int_(MAGIC + 600), pk.native('Subtract_IntInt', clone(sel), pk.int_(N))))
    test = unless(pk.native('GreaterEqual_IntInt', clone(sel), pk.int_(N)), label(st[sw], 'theirs'))
    test.mem = st[sw].mem             # the jump past the fading-in text lands on this
    st[sw:sw] = [test, desc, Node(0x06, [('jmp', label(st[shown], 'shown'))])]
    new[f] = st


def no_purchase(pk, new):
    """Change Outfits/Music (Sqex03GameHUDDLCTop) without Purchase Content. SetIn makes the menu's list
    of entries -- 0 Purchase Content (a sign-in to the PlayStation Network, then the Store's page,
    Sqex03GameHUDDLCBuy), then 1 outfits, 2 the dragon, 3 music and 4 voices, each if there is
    something for it -- and the menu draws, moves over and opens the list's entries by their number,
    so one left out of the list is gone from all of that. An otherwise empty list keeps slot zero as Back. Confirm uses the
    same fade and return path as Cancel, without reaching the sign-in code."""
    TOP = 'Sqex03GameHUDDLCTop'
    f = pk.func(TOP, 'SetIn'); st = pk.parse(f)
    i = pk.find(st, 'self.m_xList.AddItem(0)')
    purchase = clone(st[i])
    remove(st, i, i + 1)
    j = pk.find(st, 'self.m_xHUD.self.m_Common.SetCommonCursorMode(b0)')
    st2 = pk.parse(pk.func(TOP, 'UpdateDraw'))
    length = findnode(st2[pk.find(st2, 'self.m_iSelectValue = AddValueLimit(self.m_iSelectValue, -1, '
                                       'self.m_xList.Length, <empty>)')], 'self.m_xList.Length')
    test = Node(0x07, [('jmp', 'cursor'), ('e', pk.native('EqualEqual_IntInt', clone(length), pk.int_(0)))])
    test.mem = st[j].mem              # the jump past the voices' entry lands on this
    st[j].label = (st[j].label or []) + ['cursor']
    st[j:j] = [test, purchase]
    new[f] = st

    # After Enter, jump straight to the existing Cancel handler for slot zero.
    f = pk.func(TOP, 'UpdateDraw')
    cancel = pk.find(st2, 'PlayHUDSound(obj(Cancel01))')
    enter = pk.find(st2, 'if !(IsToggle(GetEnterKey())) goto 0x017b')
    entry = findnode(st2[enter + 1], 'self.m_xList[self.m_iSelectValue]')
    st2.insert(enter + 1, Node(0x07, [('jmp', st2[cancel].mem),
                              ('e', pk.native('NotEqual_IntInt', clone(entry), pk.int_(0)))]))
    new[f] = st2
    for fn, param, msg, replacement in [('DrawChoiceName', 'xParam', 8, 27),
                                         ('DrawInputHelp', 'xMsgPrm', 9, 28)]:
        f = pk.func(TOP, fn)
        st = pk.parse(f)
        i = pk.find(st, 'DLC_DrawMsgData(%s, 94, %d, <empty>)' % (param, msg))
        subst(st[i], lambda n: pk.text(n) == str(msg), lambda n: pk.int_(MAGIC + replacement))
        new[f] = st


def graphics_page(pk, new, show):
    """Sqex03GameHUDOptionDisplay -> the Graphics and System pages."""
    DISP = 'Sqex03GameHUDOptionDisplay'

    # the bridge call, from ReflectValue's `self.m_xGameInfo.self.m_xOption.UpdateDisplayParam()`
    f = pk.func(DISP, 'ReflectValue'); st = pk.parse(f)
    i = pk.find(st, 'self.m_xGameInfo.self.m_xOption.UpdateDisplayParam()')
    call_tpl = st[i]
    ret = st[-2:]      # return nothing; <end>
    def bridge(cmd, a=None, b=None, *extra):
        n = clone(call_tpl)
        c = inner_call(n)   # the innermost call node: its arguments go in
        args = [pk.int_(cmd), a if a is not None else pk.int_(0), b if b is not None else pk.int_(0)] + list(extra)
        c.parts = c.parts[:1] + [('e', x) for x in args] + [('u8', 0x16)]
        return n

    def body(fn, stmts):
        f = pk.func(DISP, fn)
        new[f] = stmts + [clone(x) for x in ret]
        return f

    body('InitValue', [bridge(CMD_BEGIN)])
    body('ResetValue', [bridge(CMD_RESET)])
    body('ReflectValue', [bridge(CMD_APPLY)])

    # IsChangeValue: return bridge(changed) != 0
    f = pk.func(DISP, 'IsChangeValue'); st = pk.parse(f)
    st[0].parts = [('e', pk.native('NotEqual_IntInt', bridge(CMD_CHANGED), pk.int_(0)))]
    new[f] = st

    # OperateValue(iSelect, iValue): the bridge changes the row; the arrows flash as before
    f = pk.func(DISP, 'OperateValue'); st = pk.parse(f)
    i = pk.find(st, 'if !(bLeftChange) goto 0x00ee')
    lft = clone(st[pk.find(st, 'bLeftChange = Less_IntInt(iValue, 0)', 2)[0]])
    rgt = clone(st[pk.find(st, 'bRightChange = Greater_IntInt(iValue, 0)', 2)[0]])
    remove(st, 0, i)
    st[0:0] = [lft, rgt, bridge(CMD_CHANGE, pk.local(f, 'iSelect'), pk.local(f, 'iValue'))]
    new[f] = st

    # UpdateSelect: the page's rows (the bridge's count); left/right on every row
    f = pk.func(DISP, 'UpdateSelect'); st = pk.parse(f)
    for t in ('self.m_iSelect = AddValueLimit(self.m_iSelect, -1, 2, <empty>)',
              'self.m_iSelect = AddValueLimit(self.m_iSelect, 1, 2, <empty>)'):
        i = pk.find(st, t)
        subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 2)], lambda n: bridge(CMD_ROWS))
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')
    for t in ('if !(LessEqual_IntInt(self.m_iSelect, 1)) goto 0x011e',
              'if !(LessEqual_IntInt(self.m_iSelect, 1)) goto 0x0164'):
        i = pk.find(st, t)
        st[i].parts[1] = ('e', pk.native('Less_IntInt', clone(sel), bridge(CMD_ROWS)))
    new[f] = st

    # Draw: every row in the loop -- bar, icon, label, value, arrows
    f = pk.func(DISP, 'Draw'); st = pk.parse(f)
    I = pk.local(f, 'I')
    loop = pk.find(st, 'if !(LessEqual_IntInt(I, 1)) goto 0x021f')
    st[loop].parts[1] = ('e', pk.native('Less_IntInt', clone(I), bridge(CMD_ROWS)))
    # label: GetString(I == 0 ? 119 : 122) is spelled as an if/else; replace both with MAGIC+100+I
    i0 = pk.find(st, 'if !(EqualEqual_IntInt(I, 0)) goto 0x0171')
    i1 = pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(119)')
    i2 = pk.find(st, 'goto 0x01b1')
    i3 = pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(122)')
    lbl = clone(st[i3])
    subst(lbl, lambda n: n.op == 0x2C and n.parts == [('u8', 122)],
          lambda n: pk.native('Add_IntInt', pk.int_(MAGIC + 100), clone(I)))
    st[i3] = lbl
    remove(st, i0, i3)
    # the row-0 value block (statements from the param-32 lookup to its DrawArrow) as the loop's value code
    v0 = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(32, <empty>)')
    v1 = pk.find(st, 'DrawArrow(32, sText, EqualEqual_IntInt(self.m_iSelect, 0))')
    w0 = pk.find(st, 'xParam = self.m_xMenu.GetFrameAnimParam(33, <empty>)')
    w1 = pk.find(st, 'DrawArrow(33, sText, EqualEqual_IntInt(self.m_iSelect, 1))')
    block = [clone(x) for x in st[v0:v1 + 1]]
    for x in block:
        subst(x, lambda n: n.op == 0x2C and n.parts == [('u8', 32)],
              lambda n: pk.native('Add_IntInt', pk.int_(32), clone(I)))
    # value text: GetString(MAGIC+200+I); colour: the bridge's is-default
    t = pk.find(block, 'sText = self.m_xParent.self.m_MessageData.GetString(Add_IntInt(68, Subtract_IntInt(1, self.m_iTmpDispSpurtBlood)))')
    subst(block[t], lambda n: pk.text(n) == 'Add_IntInt(68, Subtract_IntInt(1, self.m_iTmpDispSpurtBlood))',
          lambda n: pk.native('Add_IntInt', pk.int_(MAGIC + 200), clone(I)))
    t = pk.find(block, 'eColor = (NotEqual_IntInt(self.m_iTmpDispSpurtBlood, self.m_iDefDispSpurtBlood) ? b6 : b0)')
    subst(block[t], lambda n: pk.text(n) == 'NotEqual_IntInt(self.m_iTmpDispSpurtBlood, self.m_iDefDispSpurtBlood)',
          lambda n: pk.native('EqualEqual_IntInt', bridge(CMD_ISDEF, clone(I)), pk.int_(0)))
    t = pk.find(block, 'DrawArrow(Add_IntInt(32, I), sText, EqualEqual_IntInt(self.m_iSelect, 0))')
    subst(block[t], lambda n: n.op == 0x25, lambda n: clone(I))
    # splice: the loop body ends with `AddAdd_PreInt(I)`; the value code goes before it, the
    # unrolled blocks after the loop go
    inc = pk.find(st, 'AddAdd_PreInt(I)')
    st[inc:inc] = block
    v0 += len(block); w0 += len(block); v1 += len(block); w1 += len(block)
    remove(st, w0, w1 + 1)
    remove(st, v0, v1 + 1)
    scrolling(pk, st, f, bridge)
    new[f] = st

    # DrawArrow(index, ...): an index of 100 x k + n is param n's place k rows lower
    # (a row past the layout's, drawn with its last row's sprites)
    f = pk.func(DISP, 'DrawArrow'); st = pk.parse(f)
    arrow_rows(pk, st, f, ROW_H)
    new[f] = st

    # DrawDetail: the description of the selected row
    f = pk.func(DISP, 'DrawDetail'); st = pk.parse(f)
    i = pk.find(st, 'sText = self.m_xParent.self.m_MessageData.GetString(82)')
    sel = pk.inst('Sqex03GameHUDOptionBase', 'm_iSelect')
    subst(st[i], lambda n: n.op == 0x2C and n.parts == [('u8', 82)],
          lambda n: pk.native('Add_IntInt', pk.int_(MAGIC + 300), sel))
    new[f] = st
    return bridge


if __name__ == '__main__':
    main()
