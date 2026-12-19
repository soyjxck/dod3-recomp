/*
 * The engine's own graphics switches: UE3's FSystemSettings, which the title
 * fills from [SystemSettings] in PS3-Sqex03Engine.ini (inside
 * COALESCED_INT.BIN) at start-up and the renderer reads from then on.
 *
 *   GSystemSettings                       0x01A12E08 (FSystemSettings::Initialize
 *                                         is called on it at 0x008EEDD4)
 *   its FSystemSettingsData               +4 = 0x01A12E0C, the offsets below
 *   FSystemSettingsData::LoadFromIni      0x002C62C0: the {name, &field} tables
 *                                         it reads (0x019999A8 bools,
 *                                         0x01999B48 ints, 0x01999BE0 floats)
 *                                         give each key's offset
 *   FTextureLODSettings                   data +0xA4: 28 groups of 6 ints
 *                                         {MinLODMipCount, MaxLODMipCount,
 *                                         LODBias, Filter, NumStreamedMips,
 *                                         MipGenSettings}, read by 0x002C4B00
 *
 * The Graphics page (src/ui/settings_menu.cpp) offers the ones that
 * change something worth having on this renderer (dod3_sysset_rows):
 *   DOD3_SHADOWS=high|ultra  higher shadow-map resolution caps and texel
 *       density, a finer filter, shadows kept on smaller and farther objects.
 *       Ultra (the row's Very High): ~7% of the frame in the chapter 1 battle
 *       (M1 Pro). Every shadow field is read each frame, so the row is live
 *       (a level put back to Original restores the INI's values first); the
 *       caps are min'd with the shadow buffer's size (512 from start-up), so
 *       above it the density, the fade and the filter are what change.
 *   DOD3_SHADOWS=low|verylow  the other way, for a weak GPU (the Switch's):
 *       caps below 512 and a lower texel density, and the shadows of small
 *       and far objects dropped sooner (fewer shadow passes); verylow also
 *       leaves out the whole-scene dominant shadow. The PS3's own values,
 *       which Original keeps: MaxShadowResolution 1120, the whole-scene
 *       shadow's 1344, ShadowTexelsPerPixel 1.27, MinShadowResolution 64,
 *       ShadowFadeResolution 128.
 *   DOD3_SHADOWS=off         no dynamic shadows at all (DynamicShadows and
 *       LightEnvironmentShadows off); the lightmaps' baked shadows stay.
 *   DOD3_TEXTURES=low|verylow  the texture groups' LODBias one or two steps
 *       lower (from the textures loaded next), DOD3_CHARACTER_LOD=low|verylow
 *       SkeletalMeshLODBias 1 or 2 (live), DOD3_EFFECTS=low|verylow
 *       ParticleLODBias 1 or 2 and DetailMode 1 or 0 (what is started or
 *       loaded next), DOD3_DECALS=0 no new decals: the detail section below.
 *   DOD3_MOTION_BLUR=0       off (read by the renderer every frame: live)
 *   DOD3_POSTFX=0            the post pass off: depth of field, bloom and the
 *       colour grade together (DepthOfField gates all three; live)
 *       The title writes both itself (the title's own switches, below): in
 *       play and in cutscenes DepthOfField is set back to 1 every frame
 *       (func_00A54B58, through the setter's vtable slot 0x38C), so an Off
 *       held only until the next frame; now it is kept.
 *   DOD3_DOF=0               depth of field alone off, the bloom and the colour
 *       grade kept: the blur amounts of the frame's depth-of-field proxy
 *       zeroed as it is made (below; live)
 *   DOD3_DRAW_DISTANCE=<x>   MaxDrawDistanceScale: the scene renderer
 *       multiplies every primitive's own cull distance by it, each frame
 *       (func_0061D538 squares it against MaxDrawDistanceSquared; live).
 *       Only scenery that has such a distance moves: the props, bushes and
 *       small trees of the open areas (4,000 to 30,000 units on the first
 *       chapter's coast), which otherwise appear as the player comes within
 *       it. The prologue's city has none, and looks the same at any value.
 *       The SpeedTrees have distances of their own: DOD3_TREE_LOD. Below 1
 *       (0.5, 0.75: the rows' Very Low and Low) such scenery goes sooner,
 *       which a weak GPU (the Switch's) is spared.
 *   DOD3_TREE_LOD=<x>        the distances at which a tree gives way to a
 *       flat picture of itself and then to nothing, times x (the tree detail
 *       section below; from the next level loaded); below 1 as well
 * and the title's Visual Settings page two, after the title's own rows:
 *   DOD3_SCREEN_BLOOD=border|0  blood over the screen in combat: no splashes,
 *       or no splashes and no near-death border (below; live)
 *   DOD3_COMBO_COUNTER=0     the combo's hit count not shown (below; live)
 * Tried and left out: Bloom, AmbientOcclusion, LensFlares, light shafts,
 * FogVolumes, Distortion (no visible change in play; the title sets several
 * of them itself), raising DetailMode or the LOD biases (already at their
 * highest), bAllowSeparateTranslucency (black screen) and the world texture
 * groups' LODBias 0 (the texture pool overflows: geometry renders black).
 * Read nowhere but here (so no use): bUseMaxQualityMode,
 * FloatingPointRenderTargets, AllowImageReflections, HighPrecisionGBuffers,
 * bAllowPostprocessMLAA, TessellationAdaptivePixelsPerTriangle.
 * (The addresses in this comment are 1.00's where not marked 1.01;
 * src/cpu/eboot.h has 1.01's GSystemSettings, 0x01A12D88.)
 *
 * For finding out what each switch does:
 *   DOD3_SYSSET=Name=value[,Name=value...]   applied once the INI is loaded,
 *       before the engine object exists (so before the render targets are
 *       made). Names as in the INI; TEXTUREGROUP_<group>.LODBias (or
 *       .MinLODMipCount, .MaxLODMipCount, .NumStreamedMips) for a texture group.
 *   DOD3_SYSSET_FILE=<path>   while running: each time the file changes, its
 *       lines (Name=value) are applied. TreeLOD=<x> is DOD3_TREE_LOD.
 *   DOD3_SYSSET_DUMP=1        log every value once the INI is loaded.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include <mutex>
#include <vector>
#include <string>
#include <sys/stat.h>
#include "ppu_recomp.h"
#include "cpu/eboot.h"   /* the EBOOT version's addresses */
#include "cpu/ppu.h"
#include "patches/sysset.h"
#include "photomode/photomode.h"   /* the photo mode's post-processing and blood switch */
#include "lang.h"   /* TRG_NOOP: the rows' text, for the launcher's and the game's menus' translations */
#ifdef _WIN32
#define strcasecmp _stricmp   /* the CRT's spelling */
#endif

namespace {

const uint32_t kData = DOD3_A_SYSTEM_SETTINGS_DATA;   /* GSystemSettings + 4 (1.00: 0x01A12E0C) */
const uint32_t kTexGroups = kData + 0xA4u;
const uint32_t kGEngine = DOD3_A_GENGINE;

enum Kind { B, I, F };
struct Field {
    const char* name;
    uint32_t off;
    Kind kind;
};
const Field kFields[] = {
    { "DetailMode", 0x000, I },
    { "MaxDrawDistanceScale", 0x004, F },
    { "bUseMaxQualityMode", 0x008, B },
    { "SpeedTreeLeaves", 0x00C, B },
    { "SpeedTreeFronds", 0x010, B },
    { "StaticDecals", 0x014, B },
    { "DynamicDecals", 0x018, B },
    { "UnbatchedDecals", 0x01C, B },
    { "DecalCullDistanceScale", 0x020, F },
    { "DynamicLights", 0x024, B },
    { "CompositeDynamicLights", 0x028, B },
    { "SHSecondaryLighting", 0x02C, B },
    { "DirectionalLightmaps", 0x030, B },
    { "MotionBlur", 0x034, B },
    { "MotionBlurPause", 0x038, B },
    { "DepthOfField", 0x03C, B },
    { "AmbientOcclusion", 0x040, B },
    { "Bloom", 0x044, B },
    { "bAllowLightShafts", 0x048, B },
    { "Distortion", 0x04C, B },
    { "FilteredDistortion", 0x050, B },
    { "DropParticleDistortion", 0x054, B },
    { "bAllowDownsampledTranslucency", 0x058, B },
    { "LensFlares", 0x05C, B },
    { "FogVolumes", 0x060, B },
    { "FloatingPointRenderTargets", 0x064, B },
    { "OneFrameThreadLag", 0x068, B },
    { "SkeletalMeshLODBias", 0x06C, I },
    { "ParticleLODBias", 0x070, I },
    { "AllowD3D11", 0x074, B },
    { "AllowOpenGL", 0x078, B },
    { "AllowRadialBlur", 0x07C, B },
    { "AllowSubsurfaceScattering", 0x080, B },
    { "AllowImageReflections", 0x084, B },
    { "AllowImageReflectionShadowing", 0x088, B },
    { "MotionBlurSkinning", 0x08C, I },
    { "TessellationAdaptivePixelsPerTriangle", 0x090, F },
    { "HighPrecisionGBuffers", 0x094, B },
    { "bAllowSeparateTranslucency", 0x098, B },
    { "bAllowPostprocessMLAA", 0x09C, B },
    { "bAllowHighQualityMaterials", 0x0A0, B },
    { "OnlyStreamInTextures", 0x344, B },
    { "MaxAnisotropy", 0x348, I },
    { "SceneCaptureStreamingMultiplier", 0x34C, F },
    { "UseVsync", 0x350, B },
    { "ScreenPercentage", 0x354, F },
    { "UpscaleScreenPercentage", 0x358, B },
    { "ResX", 0x35C, I },
    { "ResY", 0x360, I },
    { "Fullscreen", 0x364, B },
    { "MaxMultiSamples", 0x368, I },
    { "bAllowD3D9MSAA", 0x36C, B },
    { "bAllowTemporalAA", 0x370, B },
    { "TemporalAA_MinDepth", 0x374, F },
    { "TemporalAA_StartDepthVelocityScale", 0x378, F },
    { "DynamicShadows", 0x37C, B },
    { "LightEnvironmentShadows", 0x380, B },
    { "ShadowFilterQualityBias", 0x384, I },
    { "MinShadowResolution", 0x388, I },
    { "MinPreShadowResolution", 0x38C, I },
    { "MaxShadowResolution", 0x390, I },
    { "MaxWholeSceneDominantShadowResolution", 0x394, I },
    { "ShadowTexelsPerPixel", 0x398, F },
    { "PreShadowResolutionFactor", 0x39C, F },
    { "bEnableBranchingPCFShadows", 0x3A0, B },
    { "bAllowHardwareShadowFiltering", 0x3A4, B },
    { "bEnableForegroundShadowsOnWorld", 0x3A8, B },
    { "bEnableForegroundSelfShadowing", 0x3AC, B },
    { "bAllowWholeSceneDominantShadows", 0x3B0, B },
    { "bUseConservativeShadowBounds", 0x3B4, B },
    { "ShadowFilterRadius", 0x3B8, F },
    { "ShadowDepthBias", 0x3BC, F },
    { "PerObjectShadowTransition", 0x3C0, F },
    { "PerSceneShadowTransition", 0x3C4, F },
    { "CSMSplitPenumbraScale", 0x3C8, F },
    { "CSMSplitSoftTransitionDistanceScale", 0x3CC, F },
    { "CSMSplitDepthBiasScale", 0x3D0, F },
    { "CSMMinimumFOV", 0x3D4, F },
    { "CSMFOVRoundFactor", 0x3D8, F },
    { "UnbuiltWholeSceneDynamicShadowRadius", 0x3DC, F },
    { "UnbuiltNumWholeSceneDynamicShadowCascades", 0x3E0, I },
    { "WholeSceneShadowUnbuiltInteractionThreshold", 0x3E4, I },
    { "ShadowFadeResolution", 0x3E8, I },
    { "PreShadowFadeResolution", 0x3EC, I },
    { "ShadowFadeExponent", 0x3F0, F },
    { "bAllowFracturedDamage", 0x3F4, B },
    { "NumFracturedPartsScale", 0x3F8, F },
    { "FractureDirectSpawnChanceScale", 0x3FC, F },
    { "FractureRadialSpawnChanceScale", 0x400, F },
    { "FractureCullDistanceScale", 0x404, F },
    { "bForceCPUAccessToGPUSkinVerts", 0x408, B },
    { "bDisableSkeletalInstanceWeights", 0x40C, B },
    { "AllowSecondaryDisplays", 0x410, B },
    { "SecondaryDisplayMaximumWidth", 0x414, I },
    { "SecondaryDisplayMaximumHeight", 0x418, I },
};

const char* const kGroups[] = {
    "World",
    "WorldNormalMap",
    "WorldSpecular",
    "Character",
    "CharacterNormalMap",
    "CharacterSpecular",
    "Weapon",
    "WeaponNormalMap",
    "WeaponSpecular",
    "Vehicle",
    "VehicleNormalMap",
    "VehicleSpecular",
    "Cinematic",
    "Effects",
    "EffectsNotFiltered",
    "Skybox",
    "UI",
    "Lightmap",
    "RenderTarget",
    "MobileFlattened",
    "ProcBuilding_Face",
    "ProcBuilding_LightMap",
    "Shadowmap",
    "ColorLookupTable",
    "Terrain_Heightmap",
    "Terrain_Weightmap",
    "ImageBasedReflection",
    "Bokeh",
};
const char* const kGroupFields[] = { "MinLODMipCount", "MaxLODMipCount",  "LODBias",
                                     "Filter",         "NumStreamedMips", "MipGenSettings" };

std::string show(const Field& f)
{
    char b[48];
    const uint32_t v = vm_read32(kData + f.off);
    if (f.kind == F) {
        float x;
        memcpy(&x, &v, 4);
        snprintf(b, sizeof b, "%g", x);
    } else if (f.kind == B)
        snprintf(b, sizeof b, "%s", v ? "True" : "False");
    else
        snprintf(b, sizeof b, "%d", (int)v);
    return b;
}

void set_tree_lod(const char* v);

/* "Name=value": true if applied. */
bool apply_one(const std::string& item)
{
    const size_t eq = item.find('=');
    if (eq == std::string::npos) return false;
    std::string name = item.substr(0, eq), val = item.substr(eq + 1);
    while (!name.empty() && name.back() == ' ') name.pop_back();
    while (!val.empty() && val.front() == ' ') val.erase(0, 1);
    while (!val.empty() && (val.back() == ' ' || val.back() == '\r' || val.back() == '\n')) val.pop_back();
    if (!strcasecmp(name.c_str(), "TreeLOD")) {
        set_tree_lod(val.c_str());
        return true;
    }
    if (!strncmp(name.c_str(), "TEXTUREGROUP_", 13)) {
        const size_t dot = name.find('.');
        if (dot == std::string::npos) return false;
        const std::string g = name.substr(13, dot - 13), fld = name.substr(dot + 1);
        for (uint32_t gi = 0; gi < sizeof kGroups / sizeof *kGroups; gi++) {
            if (strcasecmp(g.c_str(), kGroups[gi])) continue;
            for (uint32_t fi = 0; fi < 6; fi++)
                if (!strcasecmp(fld.c_str(), kGroupFields[fi])) {
                    const uint32_t a = kTexGroups + gi * 24u + fi * 4u;
                    const int old = (int)vm_read32(a);
                    vm_write32(a, (uint32_t)atoi(val.c_str()));
                    fprintf(stderr, "[sysset] %s: %d -> %d\n", name.c_str(), old, (int)vm_read32(a));
                    return true;
                }
        }
        return false;
    }
    for (const Field& f : kFields) {
        if (strcasecmp(name.c_str(), f.name)) continue;
        const std::string old = show(f);
        uint32_t v;
        if (f.kind == F) {
            const float x = (float)atof(val.c_str());
            memcpy(&v, &x, 4);
        } else if (f.kind == B)
            v = (!strcasecmp(val.c_str(), "true") || atoi(val.c_str()) != 0) ? 1u : 0u;
        else
            v = (uint32_t)atoi(val.c_str());
        vm_write32(kData + f.off, v);
        fprintf(stderr, "[sysset] %s: %s -> %s\n", f.name, old.c_str(), show(f).c_str());
        return true;
    }
    return false;
}

void apply_list(const std::string& all, char sep)
{
    size_t p = 0;
    while (p < all.size()) {
        size_t q = all.find(sep, p);
        if (q == std::string::npos) q = all.size();
        const std::string item = all.substr(p, q - p);
        p = q + 1;
        if (item.find_first_not_of(" \t\r\n") == std::string::npos || item[0] == '#') continue;
        if (!apply_one(item)) fprintf(stderr, "[sysset] '%s' not applied\n", item.c_str());
    }
}

void dump()
{
    for (const Field& f : kFields) fprintf(stderr, "[sysset] %-44s %s\n", f.name, show(f).c_str());
    for (uint32_t gi = 0; gi < sizeof kGroups / sizeof *kGroups; gi++) {
        const uint32_t a = kTexGroups + gi * 24u;
        fprintf(stderr, "[sysset] TEXTUREGROUP_%-28s Min %d Max %d LODBias %d Filter %d Streamed %d MipGen %d\n",
                kGroups[gi], (int)vm_read32(a), (int)vm_read32(a + 4), (int)vm_read32(a + 8), (int)vm_read32(a + 12),
                (int)vm_read32(a + 16), (int)vm_read32(a + 20));
    }
}

/* ---- the engine's switches' rows ------------------------------------------ */

/* Every shadow setting below is read each frame (InitViews and the per-object
 * shadow set-up; 1.01: MinShadowResolution by 0x00771D88 and 7 more,
 * MaxShadowResolution by 11, each taking the smaller of it and the shadow
 * buffer's size, which start-up sets to 512), so the row applies at once.
 * Above 512 the caps change nothing; the texel density, the fade and the
 * filter do. Below it they shrink every shadow map. */
const char* const kShadows[][2] = {
    { "off", "DynamicShadows=0,LightEnvironmentShadows=0" },
    { "verylow", "MaxShadowResolution=256,MaxWholeSceneDominantShadowResolution=384,ShadowTexelsPerPixel=0.6,"
                 "MinShadowResolution=96,ShadowFadeResolution=192,PreShadowFadeResolution=24,ShadowFilterQualityBias=-1,"
                 "bAllowWholeSceneDominantShadows=0" },
    { "low", "MaxShadowResolution=384,MaxWholeSceneDominantShadowResolution=512,ShadowTexelsPerPixel=0.9,"
             "MinShadowResolution=80,ShadowFadeResolution=160,PreShadowFadeResolution=20,ShadowFilterQualityBias=-1" },
    { "high","MaxShadowResolution=1536,MaxWholeSceneDominantShadowResolution=2048,ShadowTexelsPerPixel=2,"
              "MinShadowResolution=48,ShadowFadeResolution=64,PreShadowFadeResolution=12" },
    { "ultra", "MaxShadowResolution=2048,MaxWholeSceneDominantShadowResolution=2048,ShadowTexelsPerPixel=2.5,"
               "ShadowFilterQualityBias=1,MinShadowResolution=32,ShadowFadeResolution=32,PreShadowFadeResolution=8" },
};
const char* const kShadowFields[] = { "DynamicShadows", "LightEnvironmentShadows", "MaxShadowResolution",
                                      "MaxWholeSceneDominantShadowResolution", "ShadowTexelsPerPixel",
                                      "MinShadowResolution", "ShadowFadeResolution", "PreShadowFadeResolution",
                                      "ShadowFilterQualityBias", "bAllowWholeSceneDominantShadows" };

bool s_loaded = false;   /* the INI is in: writes stick */
bool off(const char* v);

/* The INI's value of each field a row below writes, taken before its first
 * write, so a row set back to Original (live) puts the title's own back. */
const Field* field_named(const char* name)
{
    for (const Field& f : kFields)
        if (!strcasecmp(f.name, name)) return &f;
    return nullptr;
}
std::mutex s_saved_mu;
std::vector<std::pair<const Field*, uint32_t>> s_saved;
void remember(const Field* f)
{
    std::lock_guard<std::mutex> lk(s_saved_mu);
    for (const auto& s : s_saved)
        if (s.first == f) return;
    s_saved.push_back({ f, vm_read32(kData + f->off) });
}
/* "Name=value,..." written over the fields, their INI values kept first */
void apply_preset(const char* list)
{
    std::string all(list);
    size_t p = 0;
    while (p < all.size()) {
        size_t q = all.find(',', p);
        if (q == std::string::npos) q = all.size();
        const std::string item = all.substr(p, q - p);
        p = q + 1;
        const size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        if (const Field* f = field_named(item.substr(0, eq).c_str())) remember(f);
        if (!apply_one(item)) fprintf(stderr, "[sysset] '%s' not applied\n", item.c_str());
    }
}
/* the named fields back to the INI's values (those written before) */
template <size_t N> void restore_fields(const char* const (&names)[N])
{
    std::lock_guard<std::mutex> lk(s_saved_mu);
    for (const char* n : names)
        for (const auto& s : s_saved)
            if (s.first == field_named(n)) vm_write32(kData + s.first->off, s.second);
}

/* DOD3_SHADOWS: the INI's shadow values, then the level's over them. */
void set_shadows(const char* v)
{
    if (!s_loaded) return;   /* (apply_player_settings, once the INI is in) */
    restore_fields(kShadowFields);
    if (v && *v)
        for (const auto& p : kShadows)
            if (!strcmp(v, p[0])) apply_preset(p[1]);
}

/* ---- detail below the original ---------------------------------------------
 * The other fields the title reads that a weak GPU (the Switch's) gains from
 * lowering, and when (1.01's readers):
 *   SkeletalMeshLODBias  added to every skinned mesh's LOD in its
 *       UpdateLODStatus (0x0053C590), each tick: live (where a model has
 *       lower LODs).
 *   ParticleLODBias      added in SetLODLevel (0x0074E7D8): effects started
 *       from then on. DetailMode: a primitive or emitter whose detail mode is
 *       above it is not added to the scene (16 readers; at attach): what is
 *       loaded or spawned from then on. Together: DOD3_EFFECTS.
 *   StaticDecals, DynamicDecals  decals attached from then on (0x0022C4D4;
 *       the script asks ADecalManager before spawning one): DOD3_DECALS.
 *   The texture groups' LODBias  each texture's bias is worked out as it
 *       loads (0x0030A4B8, 0x0030963C): textures loaded from then on.
 *       DOD3_TEXTURES lowers the world's, characters', weapons', vehicles',
 *       cinematics', effects' and the sky's, not the interface's, lightmaps',
 *       shadow maps' or render targets'. */
int level_of(const char* v)   /* NULL/"" 0 (Original), low 1, verylow 2 */
{
    return !v || !*v ? 0 : !strcmp(v, "low") ? 1 : !strcmp(v, "verylow") ? 2 : 0;
}
void set_character_lod(const char* v)
{
    if (!s_loaded) return;
    static const char* const k[] = { "SkeletalMeshLODBias" };
    restore_fields(k);
    if (const int n = level_of(v)) apply_preset(n == 1 ? "SkeletalMeshLODBias=1" : "SkeletalMeshLODBias=2");
}
void set_effects(const char* v)
{
    if (!s_loaded) return;
    static const char* const k[] = { "ParticleLODBias", "DetailMode" };
    restore_fields(k);
    if (const int n = level_of(v)) apply_preset(n == 1 ? "ParticleLODBias=1,DetailMode=1" : "ParticleLODBias=2,DetailMode=0");
}
void set_decals(const char* v)
{
    if (!s_loaded) return;
    static const char* const k[] = { "StaticDecals", "DynamicDecals" };
    restore_fields(k);
    if (off(v)) apply_preset("StaticDecals=0,DynamicDecals=0");
}
const uint32_t kTexturesLowered[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 15 };   /* kGroups' indices */
int s_tex_lowered = 0;   /* the steps added to those groups' LODBias */
void set_textures(const char* v)
{
    if (!s_loaded) return;
    const int want = level_of(v);
    if (want == s_tex_lowered) return;
    for (uint32_t gi : kTexturesLowered) {
        const uint32_t a = kTexGroups + gi * 24u + 8u;
        vm_write32(a, (uint32_t)((int)vm_read32(a) + want - s_tex_lowered));
    }
    fprintf(stderr, "[sysset] textures %d step(s) below the original, for those loaded from here on\n", want);
    s_tex_lowered = want;
}

bool off(const char* v) { return v && v[0] == '0'; }
std::atomic<bool> s_blur_off{ false }, s_dof_off{ false };   /* the player's Off, kept (below) */
std::atomic<uint32_t> s_title_blur{ 0 };
void set_motion_blur(const char* v)
{
    const bool disable = off(v);
    if (s_blur_off.exchange(disable) == disable || !s_loaded) return;
    if (disable) s_title_blur = vm_read32(kData + 0x034);
    vm_write32(kData + 0x034, disable ? 0u : s_title_blur.load());
}
void set_postfx(const char* v)
{
    s_dof_off = off(v);
    if (s_loaded) apply_one(std::string("DepthOfField=") + (off(v) ? "0" : "1"));
}

/* The title's own switches: it sets and flips MotionBlur and DepthOfField
 * itself, through four small functions it reaches by pointer (two set the
 * switch to r4, two flip it). Seen in chapter 1's play and cutscenes:
 * DepthOfField set to 1 every frame, MotionBlur set to 0 once (func_00920D70).
 * Each runs as the title's, and a switch the player has turned off is put
 * back to off after it. DOD3_SYSSET_LOG=1 says when the title does it. */
#ifdef DOD3_FN_SET_MOTION_BLUR
void keep_off(ppu_context* ctx, void (*lifted)(ppu_context*), uint32_t field, bool hold, const char* what)
{
    const uint32_t lr = (uint32_t)ctx->lr, was = vm_read32(kData + field), arg = (uint32_t)ctx->gpr[4];
    lifted(ctx);
    dod3_drain(ctx);
    const uint32_t now = vm_read32(kData + field);
    if (field == 0x034) s_title_blur = now;
    if (hold && now) vm_write32(kData + field, 0);
    static int log = -1;
    if (log < 0) log = getenv("DOD3_SYSSET_LOG") ? 1 : 0;
    if (log)
        fprintf(stderr, "[sysset] the title set %s %u -> %u (r4 %u, from %08X)%s\n", what, was, now, arg, lr,
                hold && now ? ": kept off" : "");
}
void hook_set_motion_blur(ppu_context* ctx) { keep_off(ctx, DOD3_FN_SET_MOTION_BLUR, 0x034, s_blur_off, "MotionBlur"); }
void hook_flip_motion_blur(ppu_context* ctx) { keep_off(ctx, DOD3_FN_FLIP_MOTION_BLUR, 0x034, s_blur_off, "MotionBlur"); }
void hook_set_dof(ppu_context* ctx) { keep_off(ctx, DOD3_FN_SET_DEPTH_OF_FIELD, 0x03C, s_dof_off, "DepthOfField"); }
void hook_flip_dof(ppu_context* ctx) { keep_off(ctx, DOD3_FN_FLIP_DEPTH_OF_FIELD, 0x03C, s_dof_off, "DepthOfField"); }
#endif

/* ---- depth of field on its own --------------------------------------------
 * DepthOfField (Post-Processing above) gates the whole post pass. The blur
 * alone: every frame, the post-process chain's effect makes its scene proxy
 * from the frame's FPostProcessSettings (CreateSceneProxy, a virtual: the
 * title's UberPostProcessEffect, func_00306728, and DOFAndBloomEffect's,
 * func_001B1B64). The depth-of-field part of that proxy (constructor
 * func_001B1770) keeps MaxNearBlurAmount and MaxFarBlurAmount at +0x14 and
 * +0x1C, and zeroes both itself when the settings' bEnableDOF is clear --
 * the engine's own way to switch the blur off and leave the bloom, which
 * the same proxy computes, and the colour grade as they are. So with
 * DOD3_DOF=0 both are zeroed in the proxy the effect returns. */
std::atomic<bool> s_dof_blur_off{ false };
#ifdef DOD3_FN_UBER_CREATE_PROXY
/* A proxy just made, before the render thread has it: DOD3_DOF=0's zeroed
 * blur, then the photo mode's settings (src/photomode/postfx.cpp). */
void new_proxy(ppu_context* ctx, void (*lifted)(ppu_context*), bool is_uber)
{
    lifted(ctx);
    dod3_drain(ctx);
    const uint32_t proxy = (uint32_t)ctx->gpr[3];
    if (!proxy) return;
    if (s_dof_blur_off.load(std::memory_order_relaxed)) {
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR, 0);   /* 0.0f */
        vm_write32(proxy + DOD3_O_DOF_PROXY_BLUR_NEAR + 8u, 0);
        static bool said;
        if (!said) {
            said = true;
            fprintf(stderr, "[sysset] depth of field off: the post-process proxy's blur zeroed\n");
        }
    }
    dod3_photomode_apply_postfx(ctx, proxy, is_uber);
}
void hook_uber_create_proxy(ppu_context* ctx) { new_proxy(ctx, DOD3_FN_UBER_CREATE_PROXY, true); }
void hook_dofbloom_create_proxy(ppu_context* ctx) { new_proxy(ctx, DOD3_FN_DOFBLOOM_CREATE_PROXY, false); }
#endif
void set_dof(const char* v) { s_dof_blur_off = off(v); }

/* ---- blood on the screen ----------------------------------------------------
 * Two layers of the HUD put blood over the picture in combat:
 *   - splashes: USqex03GameHUDBlood (its e_blood_01..07 materials), given
 *     them by SetBloodSplash -> SetBlood (func_009E4558) and fading in its
 *     Update. The title has a switch for these, Sqex03GameOption.
 *     m_bScreenBlood, which SetBlood tests first, but only a debug menu sets
 *     it. Its Draw (func_009E5150, the vtable's slot 0x160) only draws the
 *     blood materials, and is skipped instead, so nothing of it reaches the
 *     player's save.
 *   - the near-death border: USqex03GameHUDDying draws pl_hinshi, blotches
 *     of blood around the edges, while the player's health is low. Its Draw
 *     is UnrealScript and draws nothing while m_fFrameColor (+0xB4) is 0;
 *     its native Update (func_009E8028, slot 0x154) sets that each frame,
 *     and the value is zeroed after it.
 * DOD3_SCREEN_BLOOD=border leaves out the splashes and keeps the border, a
 * warning; =0 leaves out both. Both take effect at once. */
std::atomic<int> s_blood_mode{ 0 };   /* 0 as the title, 1 no splashes, 2 neither */
#ifdef DOD3_FN_HUD_BLOOD_DRAW
void hook_hud_blood_draw(ppu_context* ctx)
{
    const bool setting = s_blood_mode.load(std::memory_order_relaxed) >= 1;
    if (setting || dod3_photomode_hide_blood()) {   /* void: its exec thunk has read its argument */
        static bool said;
        if (!said && setting) {
            said = true;
            fprintf(stderr, "[sysset] blood on screen: the splashes are not drawn\n");
        }
        return;
    }
    DOD3_FN_HUD_BLOOD_DRAW(ctx);
    dod3_drain(ctx);
}
void hook_hud_dying_update(ppu_context* ctx)
{
    const uint32_t self = (uint32_t)ctx->gpr[3];
    DOD3_FN_HUD_DYING_UPDATE(ctx);
    dod3_drain(ctx);
    const bool setting = s_blood_mode.load(std::memory_order_relaxed) >= 2;
    if (!self || !(setting || dod3_photomode_hide_blood())) return;
    if (setting && vm_read32(self + DOD3_O_HUD_DYING_ALPHA)) {
        static bool said;
        if (!said) {
            said = true;
            fprintf(stderr, "[sysset] blood on screen off: the near-death border is not drawn\n");
        }
    }
    vm_write32(self + DOD3_O_HUD_DYING_ALPHA, 0);   /* 0.0f */
}
#endif
void set_screen_blood(const char* v)
{
    s_blood_mode = !v || !*v ? 0 : !strcmp(v, "border") ? 1 : off(v) ? 2 : 0;
}

/* ---- the combo counter -----------------------------------------------------
 * The hit count shown while the player attacks is USqex03GameHUDChain: the
 * title's SetChainInfo gives it the count, its Update runs the fade, and its
 * Draw (func_009E5BB0, the vtable's slot 0x158, reached through the shared
 * no-argument exec thunk 0x010DE6A8) only draws. DOD3_COMBO_COUNTER=0 skips
 * that Draw: the count goes on as before (the game's own use of it is not
 * touched), it is just not shown. Takes effect at once. */
std::atomic<bool> s_combo_off{ false };
#ifdef DOD3_FN_HUD_CHAIN_DRAW
void hook_hud_chain_draw(ppu_context* ctx)
{
    if (s_combo_off.load(std::memory_order_relaxed)) {   /* void, no arguments: its exec thunk has finished */
        static bool said;
        if (!said) {
            said = true;
            fprintf(stderr, "[sysset] combo counter off: not drawn\n");
        }
        return;
    }
    DOD3_FN_HUD_CHAIN_DRAW(ctx);
    dod3_drain(ctx);
}
#endif
void set_combo_counter(const char* v) { s_combo_off = off(v); }

void set_draw_distance(const char* v)
{
    const double x = v ? atof(v) : 1.0;
    char b[48];
    snprintf(b, sizeof b, "MaxDrawDistanceScale=%g", x >= 0.25 && x <= 100.0 ? x : 1.0);
    if (s_loaded) apply_one(b);
}

/* ---- tree detail -----------------------------------------------------------
 * DOD3_TREE_LOD=<x>. A SpeedTree is drawn as its model up to a distance,
 * crosses over to a flat picture of itself (its billboard) across a stretch,
 * is the billboard from there on, and past the last distance is not drawn
 * at all: the trees of the open areas appear, and then change, as the player
 * walks up to them. The distances are each component's own
 * (USpeedTreeComponent +0x1E0: Lod3DStart, Lod3DEnd, LodBillboardStart,
 * LodBillboardEnd -- 500, 6,000, 8,000 and 12,000 to 16,000 units for most
 * trees of the first chapter's coast), copied into its scene proxy when that
 * is made (FSpeedTreeSceneProxy's constructor: proxy +0x160). The proxy's are
 * what the renderer reads, once: when the tree is added to the scene, its
 * meshes go into the draw lists with the distances between which each is
 * drawn (FSpeedTreeSceneProxy::DrawStaticElements). The scene's own
 * MaxDrawDistanceScale (DOD3_DRAW_DISTANCE) does not reach them.
 *
 * So the proxy's four are multiplied by x as it is made:
 * USpeedTreeComponent::CreateSceneProxy is a virtual and the constructor's
 * only caller, and is replaced in the function registry the call resolves
 * through. The components keep the title's values. A tree that is in the
 * scene already keeps the distances it was added with -- writing its proxy
 * afterwards changes nothing on screen -- so a new x is seen from the next
 * level, or part of a level, that is loaded.
 *
 * The first chapter's coast from its landing stage, the same view in three
 * runs: at 0.2 the woods on either side are gone; at 1 they stand, the pines
 * on the cliff as their soft billboards; at 3 those are their models, branch
 * by branch, and a tree past the far bank that was not drawn is. */
#ifdef DOD3_FN_TREE_CREATE_PROXY
std::atomic<float> s_tree_lod{ 1.0f };   /* DOD3_TREE_LOD */

void hook_tree_create_proxy(ppu_context* ctx)
{
    const uint32_t comp = (uint32_t)ctx->gpr[3];
    DOD3_FN_TREE_CREATE_PROXY(ctx);
    dod3_drain(ctx);
    const uint32_t proxy = (uint32_t)ctx->gpr[3];
    const float k = s_tree_lod.load(std::memory_order_relaxed);
    if (k == 1.0f || !proxy || vm_read32(proxy) != DOD3_A_TREE_PROXY_VTABLE || vm_read32(proxy + 0x98u) != comp) return;
    float d[4];
    for (uint32_t i = 0; i < 4; i++) {
        const uint32_t w = vm_read32(proxy + 0x160u + 4u * i);
        memcpy(&d[i], &w, 4);
        if (!(d[i] >= 1.0f && d[i] <= 1.0e6f)) return;
    }
    for (uint32_t i = 0; i < 4; i++) {
        const float x = d[i] * k;
        uint32_t w;
        memcpy(&w, &x, 4);
        vm_write32(proxy + 0x160u + 4u * i, w);
    }
}
#endif

void set_tree_lod(const char* v)
{
#ifdef DOD3_FN_TREE_CREATE_PROXY
    const double x = v ? atof(v) : 1.0;
    const float k = x >= 0.1 && x <= 20.0 ? (float)x : 1.0f;
    if (k != s_tree_lod.exchange(k, std::memory_order_relaxed))
        fprintf(stderr, "[sysset] tree detail distance x%g, for the trees loaded from here on\n", k);
#else
    (void)v;
#endif
}

void apply_player_settings()
{
    if (const char* v = getenv("DOD3_SHADOWS")) set_shadows(v);
    if (const char* v = getenv("DOD3_TEXTURES")) set_textures(v);
    if (const char* v = getenv("DOD3_CHARACTER_LOD")) set_character_lod(v);
    if (const char* v = getenv("DOD3_EFFECTS")) set_effects(v);
    if (const char* v = getenv("DOD3_DECALS")) set_decals(v);
    if (const char* v = getenv("DOD3_MOTION_BLUR")) set_motion_blur(v);
    if (const char* v = getenv("DOD3_POSTFX")) set_postfx(v);
    if (const char* v = getenv("DOD3_DOF")) set_dof(v);
    if (const char* v = getenv("DOD3_SCREEN_BLOOD")) set_screen_blood(v);
    if (const char* v = getenv("DOD3_COMBO_COUNTER")) set_combo_counter(v);
    if (const char* v = getenv("DOD3_DRAW_DISTANCE")) set_draw_distance(v);
    if (const char* v = getenv("DOD3_TREE_LOD")) set_tree_lod(v);
    if (const char* v = getenv("DOD3_HALF_RES_ALPHA"); v && *v && v[0] != '0')
        apply_preset("bAllowDownsampledTranslucency=1");
    {
        const char* v = getenv("DOD3_DROP_DISTORTION");
        const char* lr = getenv("DOD3_LOW_RAM");
        const bool drop_on = v && *v && v[0] != '0';
        const bool drop_off = v && v[0] == '0';
        const bool low_ram = lr && *lr && lr[0] != '0';
        if (drop_on || (low_ram && !drop_off))
            apply_preset("DropParticleDistortion=1");
    }
    if (const char* v = getenv("DOD3_LOW_LATENCY"); v && *v && v[0] != '0')
        apply_preset("OneFrameThreadLag=0");
    if (const char* v = getenv("DOD3_PARTICLE_CAP"); v && *v) {
        if (!strcmp(v, "med") || !strcmp(v, "1"))
            apply_preset("ParticleLODBias=1,DropParticleDistortion=1");
        else if (!strcmp(v, "low") || !strcmp(v, "2"))
            apply_preset("ParticleLODBias=2,DetailMode=0,DropParticleDistortion=1,bAllowDownsampledTranslucency=1");
    }
    if (const char* v = getenv("DOD3_DISABLE_POSTFX"); v && *v && v[0] != '0') {
        s_blur_off = true;
        s_dof_off = true;
        apply_preset("Bloom=0,DepthOfField=0,MotionBlur=0,AllowRadialBlur=0,LensFlares=0,FogVolumes=0,bAllowLightShafts=0");
    }
}

}  // namespace

/* The Quality Preset row's presets: Very Low, Low, Medium, Original, High,
 * Very High, Max. Original is every row's own default (the PS3's look); the
 * ones below it are for a weak GPU (the Switch's), shadows first, then the
 * scenery's distance, the effects and the texture memory; the ones above it
 * add the sharper shadows, the farther scenery and the smoother
 * post-processing. The anti-aliasing, the texture filtering, the resolution
 * and the effects that are a matter of taste (motion blur, depth of field,
 * blood) are left as they are. A row this build does not have is left out. */
const std::vector<Dod3PresetRow>& dod3_presets()
{
    static const std::vector<Dod3PresetRow> presets = {
        /*                       Very Low   Low        Medium   Original High    Very High Max */
        { "DOD3_TEXTURES",       { "verylow", "low",     "low",   nullptr, nullptr, nullptr, nullptr } },
        { "DOD3_SHADOWS",        { "off",     "verylow", "low",   nullptr, "high",  "ultra", "ultra" } },
        { "DOD3_DRAW_DISTANCE",  { "0.5",     "0.5",     "0.75",  nullptr, "2",     "3",     "10" } },
#ifdef DOD3_FN_TREE_CREATE_PROXY
        { "DOD3_TREE_LOD",       { "0.5",     "0.5",     "0.75",  nullptr, "2",     "3",     "10" } },
#endif
        { "DOD3_CHARACTER_LOD",  { "verylow", "low",     nullptr, nullptr, nullptr, nullptr, nullptr } },
        { "DOD3_EFFECTS",        { "verylow", "low",     "low",   nullptr, nullptr, nullptr, nullptr } },
        { "DOD3_DECALS",         { "0",       nullptr,   nullptr, nullptr, nullptr, nullptr, nullptr } },
        { "DOD3_POSTFX_QUALITY", { nullptr,   nullptr,   nullptr, nullptr, "high",  "high",  "high" } },
    };
    return presets;
}

/* The rows a player meets such a value on -- the preset after a detail row
 * is changed, a size or a rate set in dod3.ini by hand -- have a line of
 * their own, its context the row's name (the game's menus' "in-game: ..."),
 * so a translation can make the word agree with its name for the row. A
 * language with no such line, and every other row, take the plain "Custom". */
std::string dod3_custom_text(const char* key, const std::string& other, bool game)
{
    auto row = [&](const char* k) { return key && !strcmp(key, k); };
    const char* en = other.empty() ? "Custom" : "Custom ({1})";
    const char* own = nullptr;
    if (other.empty()) {
        if (row(DOD3_QUALITY_KEY))
            /* TRANSLATORS: the Quality Preset row's value when the detail rows below it match no preset. Word it to
               go with your name for the row (in some languages the word agrees with it). */
            own = !game ? dod3::trc("Quality Preset value", "Custom") : dod3::trgc("in-game: Quality Preset value", "Custom");
    } else if (row("RSX_SCALE")) {
        /* TRANSLATORS: the Resolution row's value when it is none of the row's choices, {1} the value (1600x900).
           Word it to go with your name for the row (in some languages the word agrees with it). */
        own = !game ? dod3::trc("Resolution value", "Custom ({1})") : dod3::trgc("in-game: Resolution value", "Custom ({1})");
    } else if (row("RSX_WINDOW")) {   /* (the launcher's alone) */
        /* TRANSLATORS: the Window Size row's value when it is none of the row's choices, {1} the size (1366x768).
           Word it to go with your name for the row (in some languages the word agrees with it). */
        own = !game ? dod3::trc("Window Size value", "Custom ({1})") : nullptr;
    } else if (row("DOD3_FPS")) {
        /* TRANSLATORS: the Frame Rate row's value when it is none of the row's choices, {1} the number (25).
           Word it to go with your name for the row (in some languages the word agrees with it). */
        own = !game ? dod3::trc("Frame Rate value", "Custom ({1})") : dod3::trgc("in-game: Frame Rate value", "Custom ({1})");
    }
    if (own && strcmp(own, en) != 0) return dod3::fill(own, { other });
    if (game) {
        const std::string w = dod3::trg(TRC_NOOP("in-game", "Custom"));
        return other.empty() ? w : w + " (" + other + ")";
    }
    return other.empty() ? std::string(dod3::tr("Custom")) : dod3::trf("Custom ({1})", other);
}

int dod3_choice_number(const char* text) { return text && text[0] >= '0' && text[0] <= '9' && !strchr(text, '.') ? atoi(text) : -1; }

int dod3_range_step(const std::vector<int>& num, int cur, int dir, int k, int other)
{
    const int n = (int)num.size();
    if (n == 0) return cur;
    dir = dir > 0 ? 1 : -1;
    if (cur < 0 || cur >= n) {   /* a value not among them: the next number past it that way, or that end */
        int to = dir > 0 ? n - 1 : 0;
        for (int i = 0; i < n; i++)
            if (num[i] >= 0 && (dir > 0 ? num[i] > other : num[i] < other)) {
                to = i;
                if (dir > 0) break;
            }
        return to;
    }
    int i = cur + dir;
    if (k > 1 && num[cur] >= 0) {   /* on to the next multiple of k that way, or the last number before it */
        const int want = dir > 0 ? (num[cur] / k + 1) * k : ((num[cur] + k - 1) / k - 1) * k;
        int j = cur;
        while (j + dir >= 0 && j + dir < n && num[j + dir] >= 0 && (dir > 0 ? num[j + dir] <= want : num[j + dir] >= want))
            j += dir;
        if (j != cur) i = j;
    }
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}

void dod3_sysset_rows(std::vector<Dod3RowSpec>& rows)
{
    rows.push_back({ DOD3_QUALITY_KEY,
                     TRG_NOOP("Quality Preset"),
                     TRG_NOOP("Sets the detail rows below at once. Changing one shows Custom."),
                     { { "verylow", TRG_NOOP("Very Low") },
                       { "low", TRG_NOOP("Low") },
                       { "medium", TRG_NOOP("Medium") },
                       { nullptr, TRG_NOOP("Original") },
                       { "high", TRG_NOOP("High") },
                       { "veryhigh", TRG_NOOP("Very High") },
                       { "max", TRG_NOOP("Max") } },
                     DOD3_PRESET_ORIGINAL,
                     true,
                     nullptr });
    rows.push_back({ "DOD3_SHADOWS",
                     TRG_NOOP("Shadow Quality"),
                     TRG_NOOP("How sharp shadows are, and how many objects cast one."),
                     { { "off", TRG_NOOP("Off") },
                       { "verylow", TRG_NOOP("Very Low") },
                       { "low", TRG_NOOP("Low") },
                       { nullptr, TRG_NOOP("Original") },
                       { "high", TRG_NOOP("High") },
                       { "ultra", TRG_NOOP("Very High") } },
                     3,
                     true,
                     set_shadows });
    rows.push_back({ "DOD3_TEXTURES",
                     TRG_NOOP("Texture Quality"),
                     TRG_NOOP("Lower is softer and lighter on memory. From the next area."),
                     { { "verylow", TRG_NOOP("Very Low") }, { "low", TRG_NOOP("Low") }, { nullptr, TRG_NOOP("Original") } },
                     2,
                     true,
                     set_textures });
    rows.push_back({ "DOD3_CHARACTER_LOD",
                     TRG_NOOP("Character Detail"),
                     TRG_NOOP("Simpler character models, sooner, where the game has them."),
                     { { "verylow", TRG_NOOP("Very Low") }, { "low", TRG_NOOP("Low") }, { nullptr, TRG_NOOP("Original") } },
                     2,
                     true,
                     set_character_lod });
    rows.push_back({ "DOD3_EFFECTS",
                     TRG_NOOP("Effects Detail"),
                     TRG_NOOP("Fewer particles and small details. From the next area."),
                     { { "verylow", TRG_NOOP("Very Low") }, { "low", TRG_NOOP("Low") }, { nullptr, TRG_NOOP("Original") } },
                     2,
                     true,
                     set_effects });
    rows.push_back({ "DOD3_DECALS",
                     TRG_NOOP("Decals"),
                     TRG_NOOP("Marks such as blood on the ground and walls. From the next area."),
                     { { nullptr, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     true,
                     set_decals });
    rows.push_back({ "DOD3_MOTION_BLUR",
                     TRG_NOOP("Motion Blur"),
                     TRG_NOOP("Blur on fast movement of the camera and characters."),
                     { { nullptr, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     true,
                     set_motion_blur });
    rows.push_back({ "DOD3_POSTFX",
                     TRG_NOOP("Post-Processing"),
                     TRG_NOOP("Depth of field, bloom and the game's colour grading."),
                     { { nullptr, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     true,
                     set_postfx });
#ifdef DOD3_FN_UBER_CREATE_PROXY
    rows.push_back({ "DOD3_DOF",
                     TRG_NOOP("Depth of Field"),
                     TRG_NOOP("The blur of what is near and far. Off keeps the bloom."),
                     { { nullptr, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     true,
                     set_dof });
#endif
    rows.push_back({ "DOD3_DRAW_DISTANCE",
                     TRG_NOOP("Draw Distance"),
                     TRG_NOOP("How far away props, plants and other scenery are drawn."),
                     { { "0.5", TRG_NOOP("Very Low") },
                       { "0.75", TRG_NOOP("Low") },
                       { nullptr, TRG_NOOP("Original") },
                       { "2", TRG_NOOP("High") },
                       { "3", TRG_NOOP("Very High") },
                       { "10", TRG_NOOP("Max") } },   /* 5, a choice before, shows as Custom */
                     2,
                     true,
                     set_draw_distance });
#ifdef DOD3_FN_TREE_CREATE_PROXY
    rows.push_back({ "DOD3_TREE_LOD",
                     TRG_NOOP("Tree Detail"),
                     TRG_NOOP("How far trees show and stay detailed. From the next area."),
                     { { "0.5", TRG_NOOP("Very Low") },
                       { "0.75", TRG_NOOP("Low") },
                       { nullptr, TRG_NOOP("Original") },
                       { "2", TRG_NOOP("High") },
                       { "3", TRG_NOOP("Very High") },
                       { "10", TRG_NOOP("Max") } },
                     2,
                     true,
                     set_tree_lod });
#endif
#ifdef DOD3_FN_HUD_BLOOD_DRAW
    rows.push_back({ "DOD3_SCREEN_BLOOD",
                     TRG_NOOP("Blood on Screen"),
                     TRG_NOOP("Blood splashes and the low-health border over the screen."),
                     { { nullptr, TRG_NOOP("On") }, { "border", TRG_NOOP("Border Only") }, { "0", TRG_NOOP("Off") } },
                     0,
                     true,
                     set_screen_blood,
                     PAGE_VISUAL });
#endif
#ifdef DOD3_FN_HUD_CHAIN_DRAW
    rows.push_back({ "DOD3_COMBO_COUNTER",
                     TRG_NOOP("Combo Counter"),
                     TRG_NOOP("The number of hits shown while you attack."),
                     { { nullptr, TRG_NOOP("On") }, { "0", TRG_NOOP("Off") } },
                     0,
                     true,
                     set_combo_counter,
                     PAGE_VISUAL });
#endif
}

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

void dod3_sysset_install()
{
#ifdef DOD3_FN_TREE_CREATE_PROXY
    ppu_register_function(DOD3_A_TREE_CREATE_PROXY, hook_tree_create_proxy);
#endif
#ifdef DOD3_FN_SET_MOTION_BLUR
    ppu_register_function(DOD3_A_SET_MOTION_BLUR, hook_set_motion_blur);
    ppu_register_function(DOD3_A_FLIP_MOTION_BLUR, hook_flip_motion_blur);
    ppu_register_function(DOD3_A_SET_DEPTH_OF_FIELD, hook_set_dof);
    ppu_register_function(DOD3_A_FLIP_DEPTH_OF_FIELD, hook_flip_dof);
#endif
#ifdef DOD3_FN_UBER_CREATE_PROXY
    ppu_register_function(DOD3_A_UBER_CREATE_PROXY, hook_uber_create_proxy);
    ppu_register_function(DOD3_A_DOFBLOOM_CREATE_PROXY, hook_dofbloom_create_proxy);
#endif
#ifdef DOD3_FN_HUD_BLOOD_DRAW
    ppu_register_function(DOD3_A_HUD_BLOOD_DRAW, hook_hud_blood_draw);
    ppu_register_function(DOD3_A_HUD_DYING_UPDATE, hook_hud_dying_update);
#endif
#ifdef DOD3_FN_HUD_CHAIN_DRAW
    ppu_register_function(DOD3_A_HUD_CHAIN_DRAW, hook_hud_chain_draw);
#endif
}

/* From the vblank loop (main.cpp), often. */
void dod3_sysset_poll()
{
    static int state = 0;           /* 0 waiting for the INI, 1 applied */
    static const char* file = getenv("DOD3_SYSSET_FILE");
    if (state == 0) {
        /* The INI is in once MaxShadowResolution is (the struct is zero
         * before); the engine object, which makes the render targets from
         * these values, comes later. */
        if (!vm_read32(kData + 0x390u)) return;
        static int settle = 0;
        if (settle < 50 && ++settle) return;  /* ~0.1 s for LoadFromIni to finish the floats and texture groups */
        state = 1;
        s_loaded = true;
        if (getenv("DOD3_SYSSET_DUMP")) dump();
        apply_player_settings();
        if (const char* e = getenv("DOD3_SYSSET")) apply_list(e, ',');
        if (vm_read32(kGEngine)) fprintf(stderr, "[sysset] note: applied after the engine object was made\n");
    }
    if (file && *file) {
        static long long last = 0;
        static unsigned tick = 0;
        if ((tick++ & 63) != 0) return;
        struct stat st;
        if (stat(file, &st) != 0) return;
        const long long m = (long long)st.st_mtime * 1000000000ll +
#ifdef __APPLE__
                            st.st_mtimespec.tv_nsec;
#elif defined(__linux__)
                            st.st_mtim.tv_nsec;
#else
                            0;
#endif
        if (m == last) return;
        last = m;
        FILE* fp = fopen(file, "rb");
        if (!fp) return;
        std::string all;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, fp)) > 0) all.append(buf, n);
        fclose(fp);
        apply_list(all, '\n');
        fprintf(stderr, "[sysset] file applied\n");
    }
}
