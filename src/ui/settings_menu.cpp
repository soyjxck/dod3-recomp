/* The PC Graphics and System Settings pages in the title's own Settings menu,
 * and the port's rows on its Visual Settings page.
 *
 * tools/menu_patch.py rewrites a few script functions in SQEX03GAME.XXX (the
 * copy served through PS3_VFS_OVERLAY): the Settings root gets two more
 * entries, "PC Graphics" and "System Settings", above Restore Defaults.
 * Both open the page the title shipped unused (Sqex03GameHUDOptionDisplay,
 * with its layout HUD_Pause.menu.select_option_display), rewritten as a list
 * of rows whose count, text and values come from here; the root says which
 * page it opens. The layout places seven rows; a page shows up to kShown at
 * once, the ones past the seventh drawn with its sprites lower down, and
 * scrolls through the rest (s_top: the first one shown). The title's own
 * Visual Settings page (Sqex03GameHUDOptionBrightness) shows the port's
 * Visual rows after its Brightness, Gamma and Blood Splatter. The script
 * reaches this file through two natives:
 *
 *   Sqex03DataMessage.GetString(i)   i in [MAGIC, MAGIC + 1000): text from here
 *     MAGIC+0 / +1         PC Graphics: the root entry's label / description
 *     MAGIC+2 / +3         System Settings: the same
 *     MAGIC+20 / +29       the title menu's Quit to Desktop entry / its description
 *     MAGIC+21 / +22       the Select menu's Quit to Desktop entry / description
 *     MAGIC+23 / +24       their questions, in the title's Yes/No window
 *     MAGIC+100+k          the label of the row shown k-th (of the open page)
 *     MAGIC+200+k          its value (the one being edited)
 *     MAGIC+300+row        a row's description
 *     MAGIC+400+row        a Visual row's label; +500 its value, +600 its description
 *   Sqex03GameOption.UpdateDisplayParam(cmd, a, b) -> int
 *     the settings bridge; its only script caller was the unused page
 *     0 begin   1 change(row, dir)   2 is-default(the row shown a-th)
 *     3 reset   4 apply   5 changed?   6 skip the intro? (the title's
 *     version-check page then hands straight to "Press START": no company,
 *     middleware or UE3 logos, no opening movie; DOD3_SKIP_INTRO=0 keeps them)
 *     7 open(root entry): 3 PC Graphics, 4 System, 5 Restore Defaults (the
 *     reset and apply that follow cover every page, Visual's rows too)
 *     8 the page's rows
 *     9 the camera's FOV   10 is PC Graphics or Visual Settings on
 *     screen? (in play, the pause screen's dimming and frost are then left out)
 *     11 to 14: the camera's stick and the view's rotation, for
 *     src/input/camera.cpp
 *     15 to 17: the view's aspect ratio, its FOV and the HUD (DOD3_ASPECT)
 *     18 entering a DLC mission (1.01): keep the Japanese voices?
 *     19 quit the game
 *     20 to 23: the free camera (src/input/freecam.cpp): every view's POV,
 *     and the location, rotation and FOV to put in its place
 *     24 the selected row (the page scrolls to it) -> where it is shown
 *     25 the rows shown at once
 *     26 to 32: the Visual rows: their count, begin, reset, apply,
 *     changed?, change(row, dir), is-default(row)
 *   (tools/menu_patch.py has the same numbers, as CMD_*; Cmd below)
 *
 * A mod's script package that this version's functions could not be put
 * into may have an earlier version's pages (dod3_menu_pages() false): they
 * get the rows as 0.7.3 had them (Graphics, System, Advanced Graphics and
 * Picture Settings, seven rows at most, Quit Game's row on System) -- see
 * kOld below.
 *
 * Both natives' exec thunks are replaced in the function registry the
 * script VM calls them through. A thunk evaluates its own arguments from the
 * caller's FFrame (Object at +0x14, Code at +0x18) by running the native
 * for each opcode out of GNatives -- src/cpu/uscript.h does the same.
 *
 * The values are dod3.ini keys (build_rows lists them, and the launcher shows
 * the same list); Apply writes the open page's to dod3.ini and applies the
 * live rows at once -- the display rows too, on Direct3D 12, Vulkan and
 * Metal (LIVE_DISPLAY). The others wait for the next start, and a row whose
 * saved value differs from the running one says so.
 *
 * With the Spanish fan translation's menus installed and on, the pages speak
 * Spanish too, in its words ("Ajustes ..."), and with the game in French, in French:
 * kTexts, by the English text.
 *
 * The field of view: Sqex03GameCamera.UpdateViewTarget passes every view's
 * final FOV here (bridge 9, with whether the gameplay camera made it) and
 * uses the one returned. DOD3_FOV=+N widens the gameplay camera as a zoom
 * factor -- the tangent of the half-angle times tan((65+N)/2) / tan(65/2) --
 * so its default 65 degrees (horizontal) becomes 65+N and the game's own
 * zooms keep their proportion. Cutscene cameras are left alone. */
#include "cpu/ppu.h"
#include "cpu/eboot.h"       /* the EBOOT version's addresses */
#include "cpu/uscript.h"     /* the script VM, for the two thunks */
#include "input/camera.h"    /* bridge 11 to 14: the camera's stick and the mouse */
#include "input/freecam.h"   /* bridge 20 to 23: the free camera's view */
#include "patches/prompts.h"     /* DOD3_PROMPTS: the button prompts' glyphs */
#include "patches/sysset.h"      /* the Advanced Graphics page's rows */
#include "lang.h"                /* TR_NOOP: the rows' text, for the launcher's translations */
#include "ui/ini.h"             /* dod3.ini, edited in place */
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <chrono>
#include <iterator>
#include <string>
#include <vector>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
const char* dod3_settings_path();   /* main.cpp: the dod3.ini read at boot, or the one to create (UTF-8) */
extern "C" void rsx_present_set_screen_aspect(float aspect);    /* rsx_draw_engine.h */
extern "C" float rsx_present_window_aspect(void);
void dod3_hud_aspect(int phase, uint32_t canvas, bool on);       /* src/patches/hud_aspect.cpp */
bool dod3_menu_pages();                                           /* src/patches/menu_patch.cpp */
bool dod3_dlc_jpvoice();                                          /* src/kernel/mods.cpp */
const char* dod3_menu_language();
void dod3_quit();                                                 /* src/main.cpp */                                        /* src/kernel/mods.cpp */
void dod3_fps_reload();             /* main.cpp: DOD3_FPS again */
void dod3_unfocused_reload();       /* main.cpp: DOD3_UNFOCUSED again */
extern "C" volatile int g_rsx_display_reload;   /* rsx_draw_engine.c: the renderer re-reads its display settings */
#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
    defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
extern "C" int g_rsx_aniso;         /* the live anisotropy level: rsx_d3d12_engine.c, rsx_metal_backend.m,
                                       rsx_vulkan_engine.c (Linux) */
#endif
extern "C" int g_rsx_aa;            /* rsx_draw_engine.c: 1 = FXAA at present */

namespace {

/* the EBOOT's (src/cpu/eboot.h) */
const uint32_t THUNK_GETSTRING = DOD3_A_EXEC_GETSTRING;  /* USqex03DataMessage::execGetString */
const uint32_t THUNK_BRIDGE = DOD3_A_EXEC_BRIDGE;     /* USqex03GameOption::execUpdateDisplayParam */
const uint32_t FRAME_CODE = uscript::kFrameCode;
using uscript::eval_int;

const int MAGIC = 900000;

/* The bridge's commands (the header): tools/menu_patch.py's CMD_*, in order. */
enum Cmd {
    CMD_BEGIN,
    CMD_CHANGE,
    CMD_ISDEF,
    CMD_RESET,
    CMD_APPLY,
    CMD_CHANGED,
    CMD_SKIPINTRO,
    CMD_OPEN,
    CMD_ROWS,
    CMD_FOV,
    CMD_GRAPHICS_SHOWN,
    CMD_CAM_DT,
    CMD_CAM_ACTIVE,
    CMD_CAM_AXIS,
    CMD_CAM_VIEW,
    CMD_ASPECT,
    CMD_ASPECT_FOV,
    CMD_HUD,
    CMD_DLC_JPVOICE,
    CMD_QUIT,
    CMD_FREECAM_POV,
    CMD_FREECAM_LOC,
    CMD_FREECAM_ROT,
    CMD_FREECAM_FOV,
    CMD_SCROLL,
    CMD_SHOWN,
    CMD_V_ROWS,
    CMD_V_BEGIN,
    CMD_V_RESET,
    CMD_V_APPLY,
    CMD_V_CHANGED,
    CMD_V_CHANGE,
    CMD_V_ISDEF,
};

/* The script passes floats as their bits in an int. */
float as_float(int bits)
{
    float f;
    memcpy(&f, &bits, 4);
    return f;
}
int as_bits(float f)
{
    int b;
    memcpy(&b, &f, 4);
    return b;
}

const double kRadian = 3.14159265358979 / 180.0;   /* a degree, in radians */

uint32_t app_realloc(ppu_context* ctx, uint32_t p, uint32_t size)
{
    ctx->gpr[3] = p;
    ctx->gpr[4] = size;
    ctx->gpr[5] = 8;
    DOD3_FN_APP_REALLOC(ctx);
    dod3_drain(ctx);
    return (uint32_t)ctx->gpr[3];
}

/* UTF-8 to UTF-16 (the Basic Multilingual Plane: all the text here). */
std::u16string utf16(const std::string& s)
{
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        const int n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 1;
        uint32_t u = n == 1 ? c : n == 2 ? (c & 0x1F) : (c & 0x0F);
        for (int k = 1; k < n && i + k < s.size(); k++) u = u << 6 | ((unsigned char)s[i + k] & 0x3F);
        out += (char16_t)u;
        i += n;
    }
    return out;
}

/* *fs = text, as the thunk assigns: Data reallocated to the exact size,
 * Num = Max = characters + the terminator, UTF-16. */
void set_fstring(ppu_context* ctx, uint32_t fs, const std::u16string& t)
{
    const uint32_t n = (uint32_t)t.size() + 1;
    const uint32_t data = app_realloc(ctx, vm_read32(fs), n * 2);
    for (uint32_t i = 0; i + 1 < n; i++) vm_write16(data + 2 * i, t[i]);
    vm_write16(data + 2 * (n - 1), 0);
    vm_write32(fs, data);
    vm_write32(fs + 4, n);
    vm_write32(fs + 8, n);
}
void set_fstring(ppu_context* ctx, uint32_t fs, const std::string& text) { set_fstring(ctx, fs, utf16(text)); }

/* ---- the pages in Spanish and French ------------------------------------------ */

/* The text in the Spanish translation's words: its menu is "Ajustes", with
 * "Ajustes de mando", "Ajustes visuales" and descriptions as "Ajustes
 * relacionados con ...". And in the game's own French (the disc's second
 * language): its menu has "Réglages de la manette", "Réglages visuels" and
 * descriptions as "Modifiez ...", with Oui and Non for On and Off. Values
 * left out (1280x720, MSAA 4x, Xbox, ...) are the same in all three. */
const struct {
    const char* en;
    const char* es;
    const char* fr;
} kTexts[] = {
    /* the Settings root's entries */
    { "PC Graphics", "Gráficos de PC", "Graphismes PC" },
    { "Adjust the resolution, frame rate, picture quality and effects.",
      "Ajustes de resolución, fotogramas, calidad de imagen y efectos.",
      "Modifiez la résolution, les images par seconde, la qualité et les effets." },
    { "System Settings", "Ajustes del sistema", "Réglages système" },
    { "Adjust the start-up, focus, prompt and mouse options.",
      "Ajustes del inicio, el segundo plano, los botones y el ratón.",
      "Modifiez le démarrage, l'arrière-plan, les touches et la souris." },
    { "Close the game and return to the desktop.",
      "Cierra el juego y vuelve al escritorio.",
      "Fermez le jeu et revenez au bureau." },
    { "Quit to Desktop", "Salir al escritorio", "Retour au bureau" },
    /* an earlier version's pages, in a mod's package (kOld) */
    { "Graphics Settings", "Ajustes gráficos", "Réglages graphiques" },
    { "Adjust settings related to graphics and the display.",
      "Ajustes relacionados con los gráficos y la pantalla.",
      "Modifiez les paramètres des graphismes et de l'affichage." },
    { "Adjust the start-up, focus, prompt, mouse and renderer options.",
      "Ajustes del inicio, el segundo plano, los botones y el ratón.",
      "Modifiez le démarrage, l'arrière-plan, les touches et la souris." },
    { "Advanced Graphics", "Gráficos avanzados", "Graphismes avancés" },
    { "Adjust the engine's shadows, motion blur and post-processing.",
      "Ajustes de sombras, desenfoque de movimiento y posprocesado.",
      "Modifiez les ombres, le flou de mouvement et le post-traitement." },
    { "Picture Settings", "Ajustes de imagen", "Réglages de l'image" },
    /* Quit to Desktop (the title menu, the Select menu; an earlier version's page) */
    { "Quit the game and return to the desktop?",
      "¿Salir del juego y volver al escritorio?",
      "Quitter le jeu et revenir au bureau ?" },
    { "Quit to the desktop? Unsaved progress is lost.",
      "¿Salir al escritorio? Se pierde lo no guardado.",
      "Retour au bureau ? La progression non sauvegardée sera perdue." },
    { "Unsaved progress is lost. Choose Yes, then confirm.",
      "Se pierde lo no guardado. Elige Sí y confirma.",
      "Progression non sauvegardée perdue. Choisissez Oui et validez." },
    { "Yes", "Sí", "Oui" },
    { "No", "No", "Non" },
    { "Adjust the post-processing quality and HDR.",
      "Ajustes de la calidad del posprocesado y del HDR.",
      "Modifiez la qualité du post-traitement et le HDR." },
    /* HDR (Visual Settings) and Post-Processing Quality (PC Graphics) */
    { "On a display with HDR on in Windows. Direct3D 12.",
      "En una pantalla con el HDR activado en Windows. Direct3D 12.",
      "Sur un écran avec le HDR activé dans Windows. Direct3D 12." },
    { "HDR Brightness", "Brillo del HDR", "Luminosité HDR" },
    { "How bright white is in HDR. Auto: as Windows' SDR content.",
      "El brillo del blanco en HDR. Auto: como el contenido SDR de Windows.",
      "La luminosité du blanc en HDR. Auto : comme le contenu SDR de Windows." },
    { "How bright white is in HDR. Default: 203 nits, as in HDR games.",
      "El brillo del blanco en HDR. Predeterminado: 203 nits, como en los juegos HDR.",
      "La luminosité du blanc en HDR. Par défaut : 203 nits, comme les jeux HDR." },
    { "As Windows", "Como Windows", "Comme Windows" },
    { "HDR Peak Brightness", "Brillo máximo del HDR", "Luminosité maximale HDR" },
    { "The brightest the display shows. Auto: what the display reports.",
      "Lo más brillante que muestra la pantalla. Auto: lo que indica la pantalla.",
      "Le maximum que l'écran affiche. Auto : ce que l'écran indique." },
    { "HDR Highlight Colour", "Color de las luces del HDR", "Couleur des hautes lumières HDR" },
    { "How much colour the brightest light, such as fire, keeps.",
      "Cuánto color conservan las luces más intensas, como el fuego.",
      "La couleur que gardent les lumières vives, comme le feu." },
    { "Balanced", "Equilibrado", "Équilibrée" },
    { "Full", "Completo", "Complète" },
    { "As SDR", "Como en SDR", "Comme en SDR" },
    { "Post-Processing Quality", "Calidad del posprocesado", "Qualité du post-traitement" },
    { "High: depth of field and bloom drawn smoothly above 720p.",
      "Alta: profundidad de campo y resplandor suaves por encima de 720p.",
      "Élevée : profondeur de champ et halo plus doux au-delà de 720p." },
    /* what rows add */
    { " Applies after a restart.", " Se aplica al reiniciar.", " Appliqué au redémarrage." },
    { " (next start)", " (al reiniciar)", " (au redémarrage)" },
    { "Custom", "Personalizado", "Personnalisé" },
    /* values many rows have */
    { "On", "Sí", "Oui" },
    { "Off", "No", "Non" },
    { "Original", "Original", "D'origine" },
    { "Default", "Predeterminado", "Par défaut" },
    { "Auto", "Auto", "Auto" },
    /* PC Graphics */
    { "Resolution", "Resolución", "Résolution" },
    { "The resolution the game is drawn at.",
      "La resolución a la que se dibuja el juego.",
      "La résolution du rendu du jeu." },
    { "Display Mode", "Modo de pantalla", "Mode d'affichage" },
    { "Window, borderless window or fullscreen.",
      "Ventana, ventana sin bordes o pantalla completa.",
      "Fenêtre, fenêtre sans bordure ou plein écran." },
    { "Windowed", "Ventana", "Fenêtre" },
    { "Borderless", "Sin bordes", "Sans bordure" },
    { "Fullscreen", "Pantalla completa", "Plein écran" },
    { "Frame Rate", "Fotogramas por segundo", "Images par seconde" },
    { "The frame rate limit. 60 is recommended.",
      "El límite de fotogramas por segundo. Se recomienda 60.",
      "La limite d'images par seconde. 60 est recommandé." },
    { "30 (Original)", "30 (original)", "30 (d'origine)" },
    { "Adaptive", "Adaptativo", "Adaptatif" },
    { "Unlimited", "Sin límite", "Illimité" },
    { "V-Sync", "Sincronización vertical", "Synchro verticale" },
    { "Wait for the display's refresh.", "Espera al refresco de la pantalla.", "Attend le rafraîchissement de l'écran." },
    { "Anti-Aliasing", "Suavizado de bordes", "Anticrénelage" },
    { "Smooths jagged edges. FXAA softens the picture slightly.",
      "Suaviza los bordes dentados. FXAA suaviza algo la imagen.",
      "Lisse les bords crénelés. FXAA adoucit légèrement l'image." },
    { "Texture Filtering", "Filtrado de texturas", "Filtrage des textures" },
    { "Sharper ground and walls when seen at an angle.",
      "Suelos y paredes más nítidos vistos en ángulo.",
      "Sols et murs plus nets vus de biais." },
    { "Trilinear", "Trilineal", "Trilinéaire" },
    { "2x Anisotropic", "Anisotrópico 2x", "Anisotrope 2x" },
    { "4x Anisotropic", "Anisotrópico 4x", "Anisotrope 4x" },
    { "8x Anisotropic", "Anisotrópico 8x", "Anisotrope 8x" },
    { "16x Anisotropic", "Anisotrópico 16x", "Anisotrope 16x" },
    { "Field of View", "Campo de visión", "Champ de vision" },
    { "Widens the gameplay camera. Cutscenes keep their framing.",
      "Amplía la cámara de juego. Las cinemáticas no cambian.",
      "Élargit la caméra en jeu. Les cinématiques gardent leur cadrage." },
    /* System Settings */
    { "Skip Intro", "Saltar introducción", "Passer l'introduction" },
    { "Skip the logos and the opening movie.",
      "Salta los logotipos y el vídeo de apertura.",
      "Passe les logos et la vidéo d'ouverture." },
    { "When Unfocused", "En segundo plano", "En arrière-plan" },
    { "What the game does while its window is in the background.",
      "Qué hace el juego con su ventana en segundo plano.",
      "Ce que fait le jeu quand sa fenêtre est en arrière-plan." },
    { "Keep Running", "Seguir", "Continuer" },
    { "Mute", "Silenciar", "Couper le son" },
    { "Pause", "Pausar", "Pause" },
    { "Button Prompts", "Iconos de botones", "Icônes des touches" },
    { "The buttons the game shows. Auto follows the pad you hold.",
      "Los botones que muestra el juego. Auto sigue a tu mando.",
      "Les touches affichées par le jeu. Auto suit votre manette." },
    { "Keyboard", "Teclado", "Clavier" },
    { "Mouse Sensitivity", "Sensibilidad del ratón", "Sensibilité de la souris" },
    { "How far the mouse turns the camera.",
      "Cuánto gira la cámara con el ratón.",
      "L'ampleur de la rotation de la caméra à la souris." },
    { "Renderer", "Renderizador", "Moteur de rendu" },
    { "The graphics API the game is drawn with.",
      "La API gráfica con la que se dibuja el juego.",
      "L'API graphique utilisée pour afficher le jeu." },
    /* PC Graphics: the engine's switches (src/patches/sysset.cpp), and Blood on Screen (Visual Settings) */
    { "Aspect Ratio", "Relación de aspecto", "Format d'image" },
    { "Your screen's shape. Auto follows the window.",
      "La forma de tu pantalla. Auto sigue a la ventana.",
      "La forme de votre écran. Auto suit la fenêtre." },
    { "Shadow Quality", "Calidad de las sombras", "Qualité des ombres" },
    { "Sharper, more defined shadows.", "Sombras más nítidas y definidas.", "Des ombres plus nettes et mieux définies." },
    { "High", "Alta", "Élevée" },
    { "Ultra", "Ultra", "Ultra" },
    { "Motion Blur", "Desenfoque de movimiento", "Flou de mouvement" },
    { "Blur on fast movement of the camera and characters.",
      "Desenfoque al mover rápido la cámara y los personajes.",
      "Flou lors des mouvements rapides de la caméra et des personnages." },
    { "Post-Processing", "Posprocesado", "Post-traitement" },
    { "Depth of field, bloom and the game's colour grading.",
      "Profundidad de campo, resplandor y etalonaje del juego.",
      "Profondeur de champ, halo et étalonnage des couleurs du jeu." },
    { "Depth of Field", "Profundidad de campo", "Profondeur de champ" },
    { "The blur of what is near and far. Off keeps the bloom.",
      "Desenfoque de lo cercano y lo lejano. Sin él queda el resplandor.",
      "Le flou du proche et du lointain. Sans lui, le halo reste." },
    { "Blood on Screen", "Sangre en pantalla", "Sang à l'écran" },
    { "Blood splashes and the low-health border over the screen.",
      "Salpicaduras y borde de salud baja sobre la pantalla.",
      "Éclaboussures de sang et bordure de santé faible à l'écran." },
    { "Border Only", "Solo el borde", "Bordure seule" },
    { "Draw Distance", "Distancia de dibujado", "Distance d'affichage" },
    { "How far away props, plants and other scenery are drawn.",
      "Hasta dónde se dibujan objetos, plantas y escenario.",
      "La distance d'affichage des objets, des plantes et du décor." },
    { "Tree Detail", "Detalle de los árboles", "Détail des arbres" },
    { "How far trees show and stay detailed. From the next area.",
      "Distancia de detalle de los árboles. Desde la próxima zona.",
      "La distance de détail des arbres. Dès la prochaine zone." },
    /* HDR on a Mac */
    { "On a display with HDR (EDR) headroom, such as a MacBook Pro's.",
      "En una pantalla con margen HDR (EDR), como la de un MacBook Pro.",
      "Sur un écran avec une marge HDR (EDR), comme celui d'un MacBook Pro." },
    { "How bright white is in HDR. Auto: as the system's SDR white.",
      "El brillo del blanco en HDR. Auto: como el blanco SDR del sistema.",
      "La luminosité du blanc en HDR. Auto : comme le blanc SDR du système." },
};

enum { LANG_EN, LANG_ES, LANG_FR };
int s_lang;   /* the pages' language (init_rows) */

/* The text as the pages show it: in Spanish with the translation's menus, in French with the game
 * in French, else as it is. */
const char* page_text(const char* en)
{
    if (s_lang == LANG_EN || !en) return en;
    for (const auto& t : kTexts)
        if (!strcmp(t.en, en)) return s_lang == LANG_FR ? t.fr : t.es;
    return en;
}

/* ---- the console's name in the title's notices -------------------------------- */

/* The title's save and data-check notices end "Do not turn off your
 * PlayStation(R)3 system." (title_menu 14, 18, 21, 23 and 24; intermission
 * 46 has "Please do not turn off the ..."; the French ones "N'éteignez pas le
 * système ..." and "Ne pas éteindre le système ..."). Here what must not be
 * done is closing the game: that line, and only it, says so instead, in the
 * language the line is in. A line worded another way is a translation mod's:
 * left as it is, unless the pages are in Spanish. *fs is the string the
 * title's GetString has just returned; a line ends at character 5. */
void pc_wording(ppu_context* ctx, uint32_t fs)
{
    const uint32_t data = vm_read32(fs), num = vm_read32(fs + 4);
    if (!data || num < 16 || num > 512) return;
    std::u16string t(num - 1, u'\0');
    bool mark = false;
    for (uint32_t i = 0; i + 1 < num; i++) {
        t[i] = (char16_t)vm_read16(data + 2 * i);
        mark |= t[i] == 0x00AE;   /* the (R) */
    }
    if (!mark) return;
    const size_t at = t.find(u"PlayStation®" u"3");
    if (at == std::u16string::npos) return;
    const size_t brk = t.rfind(u'\x05', at), from = brk == std::u16string::npos ? 0 : brk + 1;
    size_t to = t.find(u'\x05', at);
    if (to == std::u16string::npos) to = t.size();
    const char16_t* with = nullptr;
    if (!t.compare(from, 6, u"Please"))
        with = u"Please do not close the game.";
    else if (!t.compare(from, 6, u"Do not"))
        with = u"Do not close the game.";
    else if (!t.compare(from, 2, u"N'") || !t.compare(from, 3, u"Ne "))
        with = u"Ne fermez pas le jeu.";
    else if (!strcmp(dod3_menu_language(), "es"))
        with = u"No cierres el juego.";
    if (!with) return;
    t.replace(from, to - from, with);
    set_fstring(ctx, fs, t);
}

/* ---- the settings ---------------------------------------------------------- */

struct Choice {
    const char* value;
    const char* text;
};
struct Row {
    const char* key;          /* dod3.ini / environment name */
    const char* label;
    const char* desc;
    std::vector<Choice> choices;   /* value NULL: the key unset */
    int def;                  /* index of the default */
    bool live;                /* applied at once (else on the next start) */
    int running, saved, pending;   /* choice indices; -1 = a value not in the list */
    std::string other;        /* that value */
    int page;                 /* PAGE_GRAPHICS, PAGE_SYSTEM, PAGE_VISUAL (an earlier version's pages: kOld) */
    void (*apply_fn)(const char* value);   /* a live row's own apply (src/patches/sysset.cpp) */
};

/* An earlier version's pages in a mod's script package (dod3_menu_pages()
 * false: this version's could not be put into it). Theirs are 0.7.3's: the
 * root's entries 3 to 7 open Graphics, System, Advanced Graphics, Picture
 * Settings and Quit Game, each page shows seven rows at most and does not
 * scroll, and the Visual Settings page is the title's alone. They get the rows
 * as 0.7.3 had them, in the order rows are made (build_rows); Quit Game's one
 * row, Yes to quit, on System Settings as 0.7.3 put it with such a package. */
enum { OLD_GRAPHICS, OLD_SYSTEM, OLD_ADVANCED, OLD_PICTURE, OLD_QUIT, OLD_PAGES };
const struct {
    const char* key;
    int page;
} kOld[] = {
    { "DOD3_ASPECT", OLD_ADVANCED },   { "DOD3_SHADOWS", OLD_ADVANCED },       { "DOD3_MOTION_BLUR", OLD_ADVANCED },
    { "DOD3_POSTFX", OLD_ADVANCED },   { "DOD3_DOF", OLD_ADVANCED },           { "DOD3_DRAW_DISTANCE", OLD_ADVANCED },
    { "DOD3_TREE_LOD", OLD_ADVANCED }, { "RSX_BACKEND", OLD_SYSTEM },          { "DOD3_SCREEN_BLOOD", OLD_SYSTEM },
    { "RSX_HDR", OLD_PICTURE },        { "RSX_HDR_WHITE", OLD_PICTURE },       { "RSX_HDR_PEAK", OLD_PICTURE },
    { "RSX_HDR_HUE", OLD_PICTURE },    { "DOD3_POSTFX_QUALITY", OLD_PICTURE },
};
const char* const kQuitKey = "DOD3_QUIT";   /* that Quit Game row: a name only, never in dod3.ini */
const size_t kOldRows = 7;                  /* their pages' rows, at most */

/* PC Graphics, most wanted first: the screen, the frame rate, the camera,
 * then how the picture is made and its effects; the renderer, which waits for
 * the next start, last. A row not listed goes after these. */
const char* const kGraphicsOrder[] = {
    "RSX_SCALE",       "RSX_DISPLAY",        "PS3_CONSOLE_MODE", "DOD3_ASPECT",         "DOD3_FPS",
    "RSX_VSYNC",       "DOD3_FOV",           "RSX_AA",           "RSX_ANISO",           "DOD3_SHADOWS",
    "DOD3_DRAW_DISTANCE", "DOD3_TREE_LOD",   "DOD3_POSTFX_QUALITY", "DOD3_MOTION_BLUR", "DOD3_DOF",
    "DOD3_POSTFX",     "RSX_BACKEND",
};

std::vector<Row> s_rows;            /* every page's */
const int NPAGES = 2;               /* the root's entries: PC Graphics, System */
const int kShown = 10;              /* a page's rows on screen at once (tools/menu_patch.py draws as many as asked) */
std::vector<int> s_page_rows[OLD_PAGES];   /* each page's, in order (PAGE_VISUAL: the Visual rows) */
int s_page;                         /* the page open; -1: every page (Restore Defaults) */
int s_top;                          /* the open page's first row on screen */
bool s_old;                         /* an earlier version's pages (kOld) */
bool s_init;
float s_fov_k = 1.0f;               /* DOD3_FOV as a zoom factor on tan(FOV/2) */
float s_aspect;                     /* DOD3_ASPECT: the screen's width over its height; 0: the title's 16:9 */
bool s_aspect_auto;                 /* DOD3_ASPECT=auto: the window's */
float s_aspect_from;                /* the ratio the view had (bridge 15); 0: not constrained, left alone */
float s_aspect_now;                 /* the one it has (0: as it was) */

void set_fov(const char* v)
{
    const double add = v ? atof(v) : 0.0;
    s_fov_k = (float)(tan((65.0 + add) * kRadian / 2) / tan(65.0 * kRadian / 2));
}

/* A screen shape the view can take: 5:4 to 8:1, and not 16:9 (the title's). */
float aspect_ok(float a)
{
    a = a < 1.25f ? 1.25f : a > 8.0f ? 8.0f : a;
    return fabsf(a / (16.0f / 9.0f) - 1.0f) < 0.01f ? 0.0f : a;
}

/* DOD3_ASPECT: W:H or a ratio, or auto (the window's); 21:9 is the 2560x1080
 * and 5120x2160 screens' 64:27. Unset: the title's 16:9. The present is told
 * the screen's shape: the frame is shown in that shape, in the middle of the
 * window, and what is 16:9 in it (the title, movies) in the middle of that. */
void set_aspect(const char* v)
{
    float w = 0.0f, h = 0.0f;
    s_aspect = 0.0f;
    s_aspect_auto = v && !strcmp(v, "auto");
    if (v && *v && !s_aspect_auto) {
        if (sscanf(v, "%f:%f", &w, &h) == 2 && h > 0.0f)
            s_aspect = (w == 21.0f && h == 9.0f) ? 64.0f / 27.0f : w / h;
        else
            s_aspect = (float)atof(v);
        s_aspect = s_aspect > 0.0f ? aspect_ok(s_aspect) : 0.0f;
    }
    rsx_present_set_screen_aspect(s_aspect_auto ? 0.0f : s_aspect > 0.0f ? s_aspect : 16.0f / 9.0f);
}

/* The rows a command covers: a page's (the open one's), or every page's (-1). */
template <class F> void each_on(int page, F f)
{
    for (Row& r : s_rows)
        if (page < 0 || r.page == page) f(r);
}
template <class F> void each(F f) { each_on(s_page, f); }

const std::vector<int>& open_rows() { return s_page_rows[s_page > 0 ? s_page : 0]; }

Row* row_at(int k)
{
    const std::vector<int>& v = open_rows();
    return k >= 0 && k < (int)v.size() ? &s_rows[v[k]] : nullptr;
}

/* The Visual rows, after the title's own on its Visual Settings page. */
Row* visual_at(int k)
{
    if (s_old) return nullptr;
    const std::vector<int>& v = s_page_rows[PAGE_VISUAL];
    return k >= 0 && k < (int)v.size() ? &s_rows[v[k]] : nullptr;
}

/* The open page's rows on screen at once. */
int shown_rows()
{
    const int n = (int)open_rows().size();
    return n < kShown ? n : kShown;
}

/* The selected row is `sel`: the first row on screen moves so that it is
 * shown, with the row beyond it when there is one. Where it is shown. */
int scroll_to(int sel)
{
    const int n = (int)open_rows().size(), shown = shown_rows();
    if (sel < 0 || sel >= n) return 0;
    const int margin = shown >= 3 ? 1 : 0;
    if (sel - margin < s_top) s_top = sel - margin;
    if (sel + margin > s_top + shown - 1) s_top = sel + margin - (shown - 1);
    if (s_top > n - shown) s_top = n - shown;
    if (s_top < 0) s_top = 0;
    return sel - s_top;
}

int find_choice(const Row& r, const char* v)
{
    for (size_t i = 0; i < r.choices.size(); i++) {
        const char* c = r.choices[i].value;
        if (!v || !*v) {
            if (!c) return (int)i;
            continue;
        }
        if (c && !strcmp(c, v)) return (int)i;
        if (c && r.key == std::string("RSX_SCALE") && atof(c) == atof(v)) return (int)i;
    }
    return -1;
}

void read_current(Row& r, int& idx)
{
    const char* v = getenv(r.key);
    idx = find_choice(r, v);
    if (idx < 0) {
        if (!v || !*v)
            idx = r.def;
        else
            r.other = v;
    }
}

/* The renderer applies RSX_DISPLAY / RSX_VSYNC / RSX_SCALE changes at its
 * next window pump (g_rsx_display_reload); the Direct3D 12, Vulkan and
 * Metal engines do. */
#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
    defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
#define LIVE_DISPLAY true
#else
#define LIVE_DISPLAY false
#endif

/* Every page's rows: what each is, not what it is set to, in the order they
 * are made (0.7.3's, which an earlier version's pages show: kOld); by_priority
 * puts PC Graphics' in its order. The launcher (src/ui/launcher.cpp) shows the
 * same list. */
void build_rows(std::vector<Dod3RowSpec>& rows)
{
    rows.push_back({ "RSX_SCALE",
                     TR_NOOP("Resolution"),
                     TR_NOOP("The resolution the game is drawn at."),
                     { { "1", "1280x720" },
                       { "1.5", "1920x1080" },
                       { "2", "2560x1440" },
                       { "3", "3840x2160" },
                       { "4", "5120x2880" } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)   /* an Android app has the whole screen */
    rows.push_back({ "RSX_DISPLAY",
                     TR_NOOP("Display Mode"),
                     TR_NOOP("Window, borderless window or fullscreen."),
                     { { "windowed", TR_NOOP("Windowed") },
                       { "borderless", TR_NOOP("Borderless") },
                       { "fullscreen", TR_NOOP("Fullscreen") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#elif defined(__PROSPERO__) || defined(PS3RECOMP_CONSOLE_HOSTTEST)
    /* A console has no window: the row is the display's mode instead (the
     * runtime's PS3_CONSOLE_MODE; a PlayStation 5's three, which the Linux
     * stand-in takes too), read when the renderer starts. */
    rows.push_back({ "PS3_CONSOLE_MODE",
                     TR_NOOP("Display Mode"),
                     "The display's resolution.",
                     { { NULL, "1920x1080" }, { "2560x1440", "2560x1440" }, { "3840x2160", "3840x2160" } },
                     0,
                     false,
                     nullptr,
                     PAGE_GRAPHICS });
#endif
    rows.push_back({ "DOD3_FPS",
                     TR_NOOP("Frame Rate"),
                     TR_NOOP("The frame rate limit. 60 is recommended."),
                     { { NULL, TR_NOOP("30 (Original)") },
                       { "60", "60" },
                       { "120", "120" },
                       { "adaptive", TR_NOOP("Adaptive") },
                       { "uncapped", TR_NOOP("Unlimited") } },
                     0,
                     true,
                     nullptr,
                     PAGE_GRAPHICS });
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)   /* a console's display, and Android's, always waits for its refresh */
    rows.push_back({ "RSX_VSYNC",
                     TR_NOOP("V-Sync"),
                     TR_NOOP("Wait for the display's refresh."),
                     { { "1", TR_NOOP("On") }, { "0", TR_NOOP("Off") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
#endif
    rows.push_back({ "RSX_AA",
                     TR_NOOP("Anti-Aliasing"),
                     TR_NOOP("Smooths jagged edges. FXAA softens the picture slightly."),
                     { { NULL, TR_NOOP("Off") },
                       { "fxaa", "FXAA" },
                       { "msaa2", "MSAA 2x" },
                       { "msaa4", "MSAA 4x" },
                       { "msaa8", "MSAA 8x" } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_GRAPHICS });
    rows.push_back({ "RSX_ANISO",
                     TR_NOOP("Texture Filtering"),
                     TR_NOOP("Sharper ground and walls when seen at an angle."),
                     { { "1", TR_NOOP("Trilinear") },
                       { "2", TR_NOOP("2x Anisotropic") },
                       { "4", TR_NOOP("4x Anisotropic") },
                       { "8", TR_NOOP("8x Anisotropic") },
                       { "16", TR_NOOP("16x Anisotropic") } },
                     4,
                     true,
                     nullptr,
                     PAGE_GRAPHICS });
    rows.push_back({ "DOD3_FOV",
                     TR_NOOP("Field of View"),
                     TR_NOOP("Widens the gameplay camera. Cutscenes keep their framing."),
                     { { NULL, TR_NOOP("Default") },
                       { "5", "+5" },
                       { "10", "+10" },
                       { "15", "+15" },
                       { "20", "+20" },
                       { "25", "+25" },
                       { "30", "+30" } },
                     0,
                     true,
                     [](const char* v) { set_fov(v); },
                     PAGE_GRAPHICS });
    rows.push_back({ "DOD3_ASPECT",
                     TR_NOOP("Aspect Ratio"),
                     TR_NOOP("Your screen's shape. Auto follows the window."),
                     { { NULL, "16:9" },
                       { "16:10", "16:10" },
                       { "21:9", "21:9" },
                       { "32:9", "32:9" },
                       { "auto", TR_NOOP("Auto") } },
                     0,
                     true,
                     [](const char* v) { set_aspect(v); },
                     PAGE_GRAPHICS });
    /* System Settings */
    rows.push_back({ "DOD3_SKIP_INTRO",
                     TR_NOOP("Skip Intro"),
                     TR_NOOP("Skip the logos and the opening movie."),
                     { { "1", TR_NOOP("On") }, { "0", TR_NOOP("Off") } },
                     0,
                     false,
                     nullptr,
                     PAGE_SYSTEM });
#ifndef PS3RECOMP_HOST_CONSOLE   /* no window to be behind another */
    rows.push_back({ "DOD3_UNFOCUSED",
                     TR_NOOP("When Unfocused"),
                     TR_NOOP("What the game does while its window is in the background."),
                     { { NULL, TR_NOOP("Keep Running") }, { "mute", TR_NOOP("Mute") }, { "pause", TR_NOOP("Pause") } },
                     0,
                     true,
                     nullptr,
                     PAGE_SYSTEM });
#endif
    rows.push_back({ "DOD3_PROMPTS",
                     TR_NOOP("Button Prompts"),
                     TR_NOOP("The buttons the game shows. Auto follows the pad you hold."),
                     { { NULL, TR_NOOP("Auto") },
                       { "ps3", "PlayStation 3" },
                       { "ps4", "PlayStation 4" },
                       { "ps5", "PlayStation 5" },
                       { "xbox", "Xbox" },
                       { "switch", "Nintendo Switch" },
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)
                       { "keyboard", TR_NOOP("Keyboard") },
#endif
                     },
                     0,
                     true,
                     [](const char*) { dod3_prompts_poll(true); },
                     PAGE_SYSTEM });
#if !defined(PS3RECOMP_HOST_CONSOLE) && !defined(__ANDROID__)   /* no mouse (none tried on Android) */
    rows.push_back({ "DOD3_MOUSE_SENS",
                     TR_NOOP("Mouse Sensitivity"),
                     TR_NOOP("How far the mouse turns the camera."),
                     { { "0.25", "1" },
                       { "0.4", "2" },
                       { "0.55", "3" },
                       { "0.75", "4" },
                       { NULL, "5" },
                       { "1.3", "6" },
                       { "1.7", "7" },
                       { "2.2", "8" },
                       { "3", "9" },
                       { "4", "10" } },
                     4,
                     true,
                     [](const char*) { dod3_camera_reload(); },
                     PAGE_SYSTEM });
#endif
#ifndef PS3RECOMP_HOST_CONSOLE   /* one renderer */
    /* (on PC Graphics; made here, where it was on System Settings, for kOld) */
    rows.push_back({ "RSX_BACKEND",
                     TR_NOOP("Renderer"),
                     TR_NOOP("The graphics API the game is drawn with."),
#ifdef _WIN32
                     { { NULL, "Direct3D 12" }, { "vulkan", "Vulkan" } },
#elif defined(__APPLE__)
                     { { NULL, "Metal" } },
#else
                     { { NULL, "Vulkan" } },
#endif
                     0,
                     false,
                     nullptr,
                     PAGE_GRAPHICS });
#endif /* !PS3RECOMP_HOST_CONSOLE */
    /* the engine's own switches (src/patches/sysset.cpp): PC Graphics, and
     * Blood on Screen on Visual Settings */
    dod3_sysset_rows(rows);
    /* HDR: on Visual Settings */
#if defined(_WIN32) || defined(__APPLE__)
    rows.push_back({ "RSX_HDR",
                     TR_NOOP("HDR"),
#ifdef __APPLE__
                     TR_NOOP("On a display with HDR (EDR) headroom, such as a MacBook Pro's."),
#else
                     TR_NOOP("On a display with HDR on in Windows. Direct3D 12."),
#endif
                     { { NULL, TR_NOOP("Off") }, { "1", TR_NOOP("On") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
    rows.push_back({ "RSX_HDR_WHITE",
                     TR_NOOP("HDR Brightness"),
#ifdef __APPLE__
                     TR_NOOP("How bright white is in HDR. Auto: as the system's SDR white."),
                     { { NULL, TR_NOOP("Auto") },
#else
                     TR_NOOP("How bright white is in HDR. Default: 203 nits, as in HDR games."),
                     { { NULL, TR_NOOP("Default") },
                       { "windows", TR_NOOP("As Windows") },
#endif
                       { "100", TR_NOOP("100 nits") },
                       { "150", TR_NOOP("150 nits") },
                       { "200", TR_NOOP("200 nits") },
                       { "250", TR_NOOP("250 nits") },
                       { "300", TR_NOOP("300 nits") },
                       { "400", TR_NOOP("400 nits") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
#endif
#ifdef _WIN32
    /* The reworked HDR's (Direct3D 12 and Vulkan): the peak the highlights
     * roll off toward, and how much of their own colour they keep. */
    rows.push_back({ "RSX_HDR_PEAK",
                     TR_NOOP("HDR Peak Brightness"),
                     TR_NOOP("The brightest the display shows. Auto: what the display reports."),
                     { { NULL, TR_NOOP("Auto") },
                       { "400", TR_NOOP("400 nits") },
                       { "600", TR_NOOP("600 nits") },
                       { "800", TR_NOOP("800 nits") },
                       { "1000", TR_NOOP("1000 nits") },
                       { "1500", TR_NOOP("1500 nits") },
                       { "2000", TR_NOOP("2000 nits") },
                       { "4000", TR_NOOP("4000 nits") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
    rows.push_back({ "RSX_HDR_HUE",
                     TR_NOOP("HDR Highlight Colour"),
                     TR_NOOP("How much colour the brightest light, such as fire, keeps."),
                     { { NULL, TR_NOOP("Balanced") }, { "1", TR_NOOP("Full") }, { "0", TR_NOOP("As SDR") } },
                     0,
                     LIVE_DISPLAY,
                     nullptr,
                     PAGE_VISUAL });
#endif
    rows.push_back({ "DOD3_POSTFX_QUALITY",
                     TR_NOOP("Post-Processing Quality"),
                     TR_NOOP("High: depth of field and bloom drawn smoothly above 720p."),
                     { { NULL, TR_NOOP("Original") }, { "high", TR_NOOP("High") } },
                     0,
                     false,
                     nullptr,
                     PAGE_GRAPHICS });
}

/* PC Graphics' rows first, in kGraphicsOrder; the others after them, in the
 * order they were made. */
void by_priority(std::vector<Dod3RowSpec>& rows)
{
    auto rank = [](const Dod3RowSpec& r) {
        size_t i = 0;
        while (i < std::size(kGraphicsOrder) && strcmp(kGraphicsOrder[i], r.key)) i++;
        return r.page == PAGE_GRAPHICS ? (int)i : (int)std::size(kGraphicsOrder) + 1;
    };
    std::stable_sort(rows.begin(), rows.end(),
                     [&](const Dod3RowSpec& a, const Dod3RowSpec& b) { return rank(a) < rank(b); });
}

void init_rows()
{
    if (s_init) return;
    s_init = true;
    set_fov(getenv("DOD3_FOV"));   /* (the aspect ratio is set at boot: dod3_settings_menu_install) */
    {
        const char* l = dod3_menu_language();
        s_lang = !strcmp(l, "fr") ? LANG_FR : !strcmp(l, "es") ? LANG_ES : LANG_EN;
    }
    s_old = !dod3_menu_pages();
    std::vector<Dod3RowSpec> specs;
    build_rows(specs);
    if (s_old) {
        /* Quit Game's row, not a setting: Yes, confirmed, ends the game (apply) */
        specs.push_back({ kQuitKey,
                          "Quit to Desktop",
                          "Unsaved progress is lost. Choose Yes, then confirm.",
                          { { NULL, "No" }, { "1", "Yes" } },
                          0,
                          true,
                          nullptr,
                          OLD_QUIT });
    } else {
        by_priority(specs);
    }
    for (const Dod3RowSpec& a : specs) {
        Row r{ a.key, a.label, a.desc, {}, a.def, a.live };
        for (const auto& c : a.choices) r.choices.push_back({ c.first, c.second });
        r.page = a.page;
        r.apply_fn = a.apply;
        if (s_old) {
            if (r.page != OLD_QUIT) r.page = r.page == PAGE_SYSTEM ? OLD_SYSTEM : OLD_GRAPHICS;
            for (const auto& o : kOld)
                if (!strcmp(o.key, r.key)) r.page = o.page;
            if (r.page == OLD_QUIT && s_page_rows[OLD_SYSTEM].size() < kOldRows) r.page = OLD_SYSTEM;
            if (s_page_rows[r.page].size() >= kOldRows) continue;   /* (none has more) */
        }
        read_current(r, r.running);
        r.saved = r.pending = r.running;
        s_page_rows[r.page].push_back((int)s_rows.size());
        s_rows.push_back(r);
    }
}

std::string value_text(const Row& r, int idx)
{
    std::string t = idx >= 0 ? page_text(r.choices[idx].text) : std::string(page_text("Custom")) + " (" + r.other + ")";
    if (!r.live && idx != r.running) t += page_text(" (next start)");
    return t;
}

/* a row's description, and that it waits for the next start if it does */
std::string desc_text(const Row& r)
{
    return std::string(page_text(r.desc)) + (r.live ? "" : page_text(" Applies after a restart."));
}

bool menu_text(int i, std::string& out)
{
    if (i < MAGIC || i >= MAGIC + 1000) return false;
    init_rows();
    const int k = i - MAGIC;
    /* the label and the value are asked for by the place the row is shown at;
     * the description of the selected row, by its number */
    const Row* r = k < 300 ? row_at(s_top + k % 100) : k < 400 ? row_at(k % 100) : visual_at(k % 100);
    static const char* const kRoot[] = {   /* the Settings root's entries: label, description */
        "PC Graphics",     "Adjust the resolution, frame rate, picture quality and effects.",
        "System Settings", "Adjust the start-up, focus, prompt and mouse options.",
    };
    static const char* const kRootOld[] = {   /* an earlier version's (kOld) */
        "Graphics Settings", "Adjust settings related to graphics and the display.",
        "System Settings",   "Adjust the start-up, focus, prompt, mouse and renderer options.",
        "Advanced Graphics", "Adjust the engine's shadows, motion blur and post-processing.",
        "Picture Settings",  "Adjust the post-processing quality and HDR.",
        "Quit to Desktop",   "Close the game and return to the desktop.",
    };
    static const char* const kQuit[] = {   /* the title menu's and the Select menu's entries, and their questions */
        "Quit to Desktop", "Quit to Desktop", "Close the game and return to the desktop.",
        "Quit the game and return to the desktop?", "Quit to the desktop? Unsaved progress is lost.",
    };
    if (!s_old && k >= 0 && k < (int)std::size(kRoot))
        out = page_text(kRoot[k]);
    else if (s_old && k >= 0 && k < (int)std::size(kRootOld))
        out = page_text(kRootOld[k]);
    else if (k >= 20 && k < 25)
        out = page_text(kQuit[k - 20]);
    else if (k == 29)   /* the title menu looks for an entry's description nine on */
        out = page_text(kQuit[2]);
    else if (k >= 100 && k < 200 && r)
        out = page_text(r->label);
    else if (k >= 200 && k < 300 && r)
        out = value_text(*r, r->pending);
    else if (k >= 300 && k < 400 && r)
        out = desc_text(*r);
    else if (k >= 400 && k < 500 && r)
        out = page_text(r->label);
    else if (k >= 500 && k < 600 && r)
        out = value_text(*r, r->pending);
    else if (k >= 600 && k < 700 && r)
        out = desc_text(*r);
    else
        out = "";
    return true;
}

/* dod3.ini, edited in place (src/ui/ini.cpp) */
void write_ini(const std::vector<std::pair<std::string, const char*>>& kv)
{
    dod3::ini_write(std::filesystem::u8path(dod3_settings_path()), kv);   /* the file main.cpp found */
}

/* A page's rows (-1: every page's) as they are being edited: to dod3.ini, and
 * the live ones applied now. */
void apply(int page)
{
    std::vector<std::pair<std::string, const char*>> kv;
    bool display = false, fps = false, unfocused = false;
    each_on(page, [&](Row& r) {
        if (r.pending == r.saved) return;
        const char* v = r.pending >= 0 ? r.choices[r.pending].value : r.other.c_str();
        if (!strcmp(r.key, kQuitKey)) {   /* Quit Game's row (kOld): Yes, and nothing to keep */
            r.pending = r.saved;
            if (v) dod3_quit();
            return;
        }
        kv.push_back({ r.key, v });
        r.saved = r.pending;
        if (r.live) {
            if (v)
                dod3_setenv(r.key, v, 1);
            else
                dod3_unsetenv(r.key);
            r.running = r.pending;
#if defined(_WIN32) || defined(__APPLE__) || defined(PS3RECOMP_VULKAN_ENGINE_SDL) || \
    defined(PS3RECOMP_VULKAN_ENGINE_CONSOLE)
            if (!strcmp(r.key, "RSX_ANISO")) g_rsx_aniso = v ? atoi(v) : 16;
#endif
            if (!strcmp(r.key, "RSX_AA")) {
                g_rsx_aa = !v                    ? 0
                           : !strcmp(v, "fxaa")  ? 1
                           : !strcmp(v, "msaa2") ? 2
                           : !strcmp(v, "msaa4") ? 4
                           : !strcmp(v, "msaa8") ? 8
                                                 : 0;
                display = true;   /* the renderer makes or drops its MSAA targets at the reload */
            }
            if (!strcmp(r.key, "RSX_DISPLAY") || !strcmp(r.key, "RSX_VSYNC") || !strcmp(r.key, "RSX_SCALE") ||
                !strcmp(r.key, "RSX_HDR") || !strcmp(r.key, "RSX_HDR_WHITE") ||
                !strcmp(r.key, "RSX_HDR_PEAK") || !strcmp(r.key, "RSX_HDR_HUE"))
                display = true;
            if (!strcmp(r.key, "DOD3_FPS")) fps = true;
            if (!strcmp(r.key, "DOD3_UNFOCUSED")) unfocused = true;
            if (r.apply_fn) r.apply_fn(v);
        }
    });
    if (display) g_rsx_display_reload = 1;
    if (fps) dod3_fps_reload();
    if (unfocused) dod3_unfocused_reload();
    if (!kv.empty()) write_ini(kv);
}

std::chrono::steady_clock::time_point s_page_drawn;     /* the page's last is-default query */
std::chrono::steady_clock::time_point s_visual_drawn;   /* Visual Settings' */

/* A row's value one step on in direction `dir`, round. */
int step(Row* r, int dir)
{
    if (!r) return 0;
    const int m = (int)r->choices.size();
    int i = r->pending < 0 ? (dir > 0 ? 0 : m - 1) : r->pending + (dir > 0 ? 1 : -1);
    if (i < 0) i = m - 1;
    if (i >= m) i = 0;
    r->pending = i;
    return 1;
}

int changed_on(int page)
{
    int changed = 0;
    each_on(page, [&](Row& r) {
        if (r.pending != r.saved) changed = 1;
    });
    return changed;
}

bool drawn_lately(std::chrono::steady_clock::time_point t)
{ return std::chrono::steady_clock::now() - t < std::chrono::milliseconds(250); }

/* The object the script's bridge call is made on: the GameInfo's
 * m_xOption, a USqex03GameOption, which holds the title's own camera
 * settings as the pawn's native code reads them. */
uint32_t s_bridge_self;

/* The title's up/down camera sensitivity, negative when up/down is inverted:
 * what the pawn's native code multiplies the camera stick's Y by
 * (func_0095DA10). 0 when it is not known. */
float camera_pitch_gain()
{
#ifdef DOD3_O_OPTION_CAMERA_SENS_Y
    if (!s_bridge_self) return 0.0f;
    const float sens = as_float((int)vm_read32(s_bridge_self + DOD3_O_OPTION_CAMERA_SENS_Y));
    if (!(sens > 0.05f && sens < 4.0f)) return 0.0f;
    return (vm_read32(s_bridge_self + DOD3_O_OPTION_CAMERA_FLAGS) & DOD3_OPTION_INVERT_Y) ? -sens : sens;
#else
    return 0.0f;
#endif
}

int bridge(int cmd, int a, int b)
{
    if ((cmd < CMD_CAM_DT || cmd > CMD_CAM_VIEW) && (cmd < CMD_FREECAM_POV || cmd > CMD_FREECAM_FOV))
        init_rows();   /* the cameras' come every frame and need no rows */
    switch (cmd) {
    case CMD_BEGIN: /* edit the saved values */ each([](Row& r) { r.pending = r.saved; }); return 0;
    case CMD_CHANGE: /* row a, a step in direction b */ return step(row_at(a), b);
    case CMD_ISDEF: { /* is the row shown a-th at its default? (asked for each every frame the page is drawn) */
        s_page_drawn = std::chrono::steady_clock::now();
        const Row* r = row_at(s_top + a);
        return (r && r->pending == r->def) ? 1 : 0;
    }
    case CMD_RESET: each([](Row& r) { r.pending = r.def; }); return 0;
    case CMD_APPLY: apply(s_page); return 0;
    case CMD_CHANGED: return changed_on(s_page);
    case CMD_SKIPINTRO: { /* skip the boot logos and the opening movie? DOD3_SKIP_INTRO, on unless 0 */
        const char* e = getenv("DOD3_SKIP_INTRO");
        return (e && e[0] == '0') ? 0 : 1;
    }
    case CMD_OPEN: { /* the root opens entry a: 3 + page, then Restore Defaults (every page) */
        const int pages = s_old ? (int)OLD_PAGES : NPAGES;
        if (a >= 3 && a < 3 + pages)
            s_page = a - 3;
        else if (a == 3 + pages)
            s_page = -1;
        s_top = 0;
        return 0;
    }
    case CMD_ROWS: /* the open page's rows */ return (int)open_rows().size();
    case CMD_SCROLL: /* the selected row a -> where it is shown (the page scrolls to it) */ return scroll_to(a);
    case CMD_SHOWN: /* the open page's rows on screen at once */ return shown_rows();
    /* the Visual rows, after the title's own on its Visual Settings page */
    case CMD_V_ROWS: return s_old ? 0 : (int)s_page_rows[PAGE_VISUAL].size();
    case CMD_V_BEGIN:
        if (!s_old) each_on(PAGE_VISUAL, [](Row& r) { r.pending = r.saved; });
        return 0;
    case CMD_V_RESET:
        if (!s_old) each_on(PAGE_VISUAL, [](Row& r) { r.pending = r.def; });
        return 0;
    case CMD_V_APPLY:
        if (!s_old) apply(PAGE_VISUAL);
        return 0;
    case CMD_V_CHANGED: return s_old ? 0 : changed_on(PAGE_VISUAL);
    case CMD_V_CHANGE: /* Visual row a, a step in direction b */ return step(visual_at(a), b);
    case CMD_V_ISDEF: { /* is Visual row a at its default? */
        s_visual_drawn = std::chrono::steady_clock::now();
        const Row* r = visual_at(a);
        return (r && r->pending == r->def) ? 1 : 0;
    }
    case CMD_FOV: { /* the camera's field of view (float bits); b: the gameplay camera's */
        float fov = as_float(a);
        if (!b || s_fov_k == 1.0f || !(fov > 0.0f && fov < 170.0f)) return a;
        fov = (float)(2.0 * atan(tan(fov * kRadian / 2) * s_fov_k) / kRadian);
        return as_bits(fov > 150.0f ? 150.0f : fov);
    }
    case CMD_GRAPHICS_SHOWN:   /* is PC Graphics or Visual Settings on screen? The pause screen's
                                * dimming and frost are left out while it is, so changes can be seen. */
        if (s_old)
            return (s_page == OLD_GRAPHICS || s_page == OLD_ADVANCED || s_page == OLD_PICTURE) &&
                   drawn_lately(s_page_drawn);
        return (s_page == PAGE_GRAPHICS && drawn_lately(s_page_drawn)) || drawn_lately(s_visual_drawn);
    /* the camera's stick on its way to the pawn (src/input/camera.cpp) */
    case CMD_CAM_DT: /* the frame's fDelta (float bits); b: the pawn is the dragon */
        dod3_camera_frame(as_float(a), b, camera_pitch_gain());
        return 0;
    case CMD_CAM_ACTIVE: /* is the mouse turning the camera? */ return dod3_camera_active();
    case CMD_CAM_AXIS: /* the stick's value on axis a (float bits) -> the one to use */
        return as_bits(dod3_camera_axis(a, as_float(b)));
    /* (CMD_CAM_VIEW takes a Rotator: hook_bridge) */
    /* the view's aspect ratio: Sqex03GameCamera.DoUpdateCamera, before it
     * fills the camera cache. A constrained view -- in play; the title's is
     * not -- is letterboxed (or pillarboxed) by the engine to its ratio, with
     * the projection made for it: it gets DOD3_ASPECT. A wider view's FOV
     * (horizontal) is widened by the ratio's change so that the view keeps
     * its height; a narrower one keeps its FOV and is taller. The HUD is
     * fitted into the view, and the present told its shape, by CMD_HUD. */
    case CMD_ASPECT: { /* the camera's ConstrainedAspectRatio (float bits); b: is the view constrained to it */
        const float ar = as_float(a);
        s_aspect_from = (b && ar > 0.5f && ar < 8.0f) ? ar : 0.0f;
        if (getenv("DOD3_ASPECT_LOG")) {
            static float last_ar = -1.0f;
            static int last_b = -1;
            if (ar != last_ar || b != last_b) fprintf(stderr, "[aspect] camera %.4f constrained %d\n", ar, b);
            last_ar = ar;
            last_b = b;
        }
        float want = s_aspect;
        if (s_aspect_auto) {
            const float wa = rsx_present_window_aspect();
            want = wa > 0.0f ? aspect_ok(wa) : 0.0f;
        }
        s_aspect_now = s_aspect_from > 0.0f ? want : 0.0f;
        return s_aspect_now > 0.0f ? as_bits(s_aspect_now) : a;
    }
    case CMD_ASPECT_FOV: { /* the view's FOV (float bits) */
        float fov = as_float(a);
        if (s_aspect_now <= s_aspect_from || !(fov > 0.0f && fov < 170.0f)) return a;
        fov = (float)(2.0 * atan(tan(fov * kRadian / 2) * s_aspect_now / s_aspect_from) / kRadian);
        return as_bits(fov > 170.0f ? 170.0f : fov);
    }
    case CMD_HUD: /* the HUD's drawing: a phase, and for the begin its UCanvas */
        dod3_hud_aspect(a, (uint32_t)b, s_aspect_now > 0.0f);
        return 0;
    case CMD_DLC_JPVOICE: /* entering a DLC mission (1.01): keep the Japanese voices? */
        return dod3_dlc_jpvoice() ? 1 : 0;
    case CMD_QUIT: /* Yes to the title menu's or the Select menu's question */
        dod3_quit();
        return 0;
    /* the free camera (src/input/freecam.cpp; CMD_FREECAM_POV takes a TPOV: hook_bridge) */
    case CMD_FREECAM_LOC: return dod3_freecam_loc(a);
    case CMD_FREECAM_ROT: return dod3_freecam_rot(a);
    case CMD_FREECAM_FOV: return dod3_freecam_fov_bits();
    }
    return 0;
}

/* ---- the two thunks ---------------------------------------------------------- */

uint32_t s_scratch;   /* guest: "IntConst <i> EndFunctionParms" for the original GetString */

void hook_getstring(ppu_context* ctx)
{
    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2];
    const uint32_t self = (uint32_t)ctx->gpr[3], stack = (uint32_t)ctx->gpr[4], result = (uint32_t)ctx->gpr[5];
    const int32_t idx = eval_int(ctx, stack);
    const uint32_t after = vm_read32(stack + FRAME_CODE);   /* at the 0x16 */
    std::string text;
    if (menu_text(idx, text)) {
        vm_write32(stack + FRAME_CODE, after + 1);
        set_fstring(ctx, result, text);
    } else {
        /* The title's own: the original thunk, fed the value already
         * evaluated (an argument is evaluated once, as it would be). */
        if (!s_scratch) s_scratch = app_realloc(ctx, 0, 16);
        vm_write8(s_scratch, uscript::kIntConst);
        vm_write32(s_scratch + 1, (uint32_t)idx);
        vm_write8(s_scratch + 5, uscript::kEndParms);
        vm_write32(stack + FRAME_CODE, s_scratch);
        ctx->gpr[2] = r2;
        ctx->gpr[3] = self;
        ctx->gpr[4] = stack;
        ctx->gpr[5] = result;
        ctx->lr = lr;
        DOD3_FN_EXEC_GETSTRING(ctx);
        dod3_drain(ctx);
        vm_write32(stack + FRAME_CODE, after + 1);
        if (result) pc_wording(ctx, result);
    }
    ctx->gpr[2] = r2;
    ctx->lr = lr;
}

void hook_bridge(ppu_context* ctx)
{
    const uint64_t lr = ctx->lr, r2 = ctx->gpr[2];
    const uint32_t stack = (uint32_t)ctx->gpr[4], result = (uint32_t)ctx->gpr[5];
    s_bridge_self = (uint32_t)ctx->gpr[3];
    if (uscript::at_end(stack)) {   /* no arguments: the title's call */
        DOD3_FN_EXEC_BRIDGE(ctx);
        dod3_drain(ctx);
        ctx->gpr[2] = r2;
        ctx->lr = lr;
        return;
    }
    int args[4] = { 0, 0, 0, 0 }, rot_yaw = 0;
    Dod3FreeCamPov pov{};
    bool have_pov = false;
    for (int k = 0; k < 4 && !uscript::at_end(stack); k++) {
        if (k == 1 && args[0] == CMD_CAM_VIEW) {   /* a Rotator -- Pitch, Yaw, Roll: the first two */
            const uint64_t sp = ctx->gpr[1];
            const uint32_t nsp = ((uint32_t)sp - 0xA0u) & ~0xFu;
            vm_write64(nsp, sp);
            ctx->gpr[1] = nsp;
            uscript::step(ctx, stack, nsp + 0x80);
            ctx->gpr[1] = sp;
            args[1] = (int)vm_read32(nsp + 0x80);
            rot_yaw = (int)vm_read32(nsp + 0x84);
            continue;
        }
        if (k == 2 && args[0] == CMD_FREECAM_POV) {   /* a TPOV -- Location, Rotation, FOV: 28 bytes */
            const uint64_t sp = ctx->gpr[1];
            const uint32_t nsp = ((uint32_t)sp - 0xC0u) & ~0xFu;
            vm_write64(nsp, sp);
            ctx->gpr[1] = nsp;
            uscript::step(ctx, stack, nsp + 0x80);
            ctx->gpr[1] = sp;
            for (uint32_t i = 0; i < 3; i++) {
                pov.location[i] = as_float((int)vm_read32(nsp + 0x80 + i * 4));
                pov.rotation[i] = (int32_t)vm_read32(nsp + 0x8C + i * 4);
            }
            pov.fov = as_float((int)vm_read32(nsp + 0x98));
            have_pov = true;
            continue;
        }
        args[k] = eval_int(ctx, stack);
    }
    while (!uscript::at_end(stack))   /* extra arguments: evaluate, drop */
        eval_int(ctx, stack);
    vm_write32(stack + FRAME_CODE, vm_read32(stack + FRAME_CODE) + 1);
    int v = 0;
    if (args[0] == CMD_CAM_VIEW)
        dod3_camera_view(args[1], rot_yaw, args[2]);   /* the view's rotation; is it the gameplay camera's */
    else if (args[0] == CMD_FREECAM_POV)               /* is it the play camera's view; its POV; its pawn */
        v = have_pov ? dod3_freecam_pov(args[1], (uint32_t)args[3], &pov) : 0;
    else
        v = bridge(args[0], args[1], args[2]);
    if (result) vm_write32(result, (uint32_t)v);
    ctx->gpr[2] = r2;
    ctx->lr = lr;
}

}  // namespace

/* Called once at boot, after the lifted function table is registered. */
void dod3_settings_menu_install()
{
    ppu_register_function(THUNK_GETSTRING, hook_getstring);
    ppu_register_function(THUNK_BRIDGE, hook_bridge);
    set_aspect(getenv("DOD3_ASPECT"));   /* the present's screen shape, before the first movie */
}

void dod3_setting_rows(std::vector<Dod3RowSpec>& rows)
{
    build_rows(rows);
    by_priority(rows);
}
