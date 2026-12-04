/*
 * The photo mode's Face tab: the player character's expression (EBOOT 1.01).
 *
 * Two parts. The mesh's own Wink/Blink morph target, whose weight is handed
 * to the engine through UMorphNodeBase::GetActiveMorphs. And the face's
 * bones, moved by mixing FaceFX face poses -- a smile, a frown, a blink --
 * into the bone transforms UAnimNode::GetBoneAtoms returns, then turned by
 * the head sliders.
 *
 * The poses are the ones Access Games made for Zero's cutscene face. They
 * are read from the player's own installed game the first time the photo
 * mode is used (src/photomode/facefx_reader.cpp, about a millisecond); the
 * repository holds only their names, below. Without the file, or with one
 * the reader does not know, the tab says why and the rest of the photo mode
 * works on.
 *
 * Both engine functions are virtuals, replaced in the function table only
 * while the photo mode is on.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "input/freecam.h"
#include "photomode/facefx_reader.h"
#include "photomode/internal.h"
#include "photomode/photomode.h"
#include "util.h"

extern "C" {
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
}

namespace {

using namespace dod3photo;

/* ---- the face poses the tab mixes ----
 *
 * Only their names are here: the node names in the game's FaceFX face
 * asset. The poses themselves -- which bones move, and how far -- are read
 * from the player's own copy of the game by facefx_reader.cpp, which finds
 * each pose by its name. FXPOSE_BLINK_RIGHT is Blink_Left mirrored (each left
 * bone's move given to its right twin). */
enum FaceFxPoseId : int {
    FXPOSE_SMILE_ALL1,
    FXPOSE_SMILE_ALL2,
    FXPOSE_LAUGH_ALL1,
    FXPOSE_SAD_ALL1,
    FXPOSE_SHOUT_ALL1,
    FXPOSE_EYE_ANGRY,
    FXPOSE_EYE_DISGUST,
    FXPOSE_EYE_SAD,
    FXPOSE_EYE_SURPRISE,
    FXPOSE_EYE_HAPPY,
    FXPOSE_BLINK_LEFT,
    FXPOSE_BLINK_RIGHT,
    FXPOSE_MOUTH_SMILE1,
    FXPOSE_MOUTH_SMILE2,
    FXPOSE_MOUTH_SMILE3,
    FXPOSE_MOUTH_LAUGH1,
    FXPOSE_MOUTH_LAUGH2,
    FXPOSE_MOUTH_SHOUT,
    FXPOSE_MOUTH_CLENCH,
    FXPOSE_MOUTH_DISGUST,
    FXPOSE_JAW_OPEN,
    FXPOSE_SMILE_L,
    FXPOSE_SMILE_R,
    FXPOSE_FROWN_L,
    FXPOSE_FROWN_R,
    FXPOSE_BROW_UP_L,
    FXPOSE_BROW_UP_R,
    FXPOSE_BROW_DN_L,
    FXPOSE_BROW_DN_R,
    FXPOSE_BROW_TWEAK_DN_L,
    FXPOSE_BROW_TWEAK_DN_R,
    FXPOSE_BROW_IN_UP_L,
    FXPOSE_BROW_IN_UP_R,
    FXPOSE_GAZE_UP,
    FXPOSE_GAZE_DOWN,
    FXPOSE_GAZE_RIGHT,
    FXPOSE_GAZE_LEFT,
    FXPOSE_COUNT
};
const FaceFxPoseRequest kFacePoseNames[FXPOSE_COUNT] = {
    { "Smile_All1", false },
    { "Smile_All2", false },
    { "Laugh_All1", false },
    { "Sad_All1", false },
    { "Shout_All1", false },
    { "Eye_Angry", false },
    { "Eye_Disgust", false },
    { "Eye_Sad", false },
    { "Eye_Surprise", false },
    { "Eye_Happy", false },
    { "Blink_Left", false },
    { "Blink_Left", true },
    { "Mouth_Smile1", false },
    { "Mouth_Smile2", false },
    { "Mouth_Smile3", false },
    { "Mouth_Laugh1", false },
    { "Mouth_Laugh2", false },
    { "Mouth_Shout", false },
    { "Mouth_Clench", false },
    { "Mouth_Disgust", false },
    { "AU26_JawOpen", false },
    { "AU12_Lip_Corner_Up_Left", false },
    { "AU12_Lip_Corner_Up_Right", false },
    { "AU15_Lip_Corner_Down_Left", false },
    { "AU15_Lip_Corner_Down_Right", false },
    { "Eyebrow_Up_Left", false },
    { "Eyebrow_Up_Right", false },
    { "Eyebrow_Down_Left", false },
    { "Eyebrow_Down_Right", false },
    { "AU4_EyeBrow_Tweak_Down_Left", false },
    { "AU4_EyeBrow_Tweak_Down_Right", false },
    { "AU1_EyeBrow_Inner_Up_Left", false },
    { "AU1_EyeBrow_Inner_Up_Right", false },
    { "Eye_Up_Down_Up", false },
    { "Eye_Up_Down_Down", false },
    { "Eye_Right_Left_Right", false },
    { "Eye_Right_Left_Left", false },
};

/* The poses as read, once (the game thread writes them before any reader). */
FaceFxPoses s_poses;
bool s_poses_tried = false;
bool s_poses_ok = false;
std::string s_poses_why;

void read_poses()
{
    if (s_poses_tried) return;
    s_poses_tried = true;
    const char* root = getenv("PS3_VFS_ROOT");
    const uint64_t t0 = dod3_now_us();
    s_poses_ok = root && *root &&
                 facefx_read_poses(std::filesystem::u8path(root), kFacePoseNames, FXPOSE_COUNT, &s_poses, &s_poses_why);
    if (!root || !*root) s_poses_why = "the game's folder is not known (PS3_VFS_ROOT)";
    if (s_poses_ok && (int)s_poses.bone_names.size() > kFaceFxMaxBones) {
        s_poses_ok = false;
        s_poses_why = "the face asset has more bones than the Face tab knows";
    }
    if (s_poses_ok)
        fprintf(stderr, "[photomode] face poses: %d, over %zu bones, from %s (%.1f ms)\n", (int)FXPOSE_COUNT,
                s_poses.bone_names.size(), dod3::utf8(s_poses.source.package).c_str(),
                (double)(dod3_now_us() - t0) / 1000.0);
    else
        fprintf(stderr, "[photomode] no face poses: %s\n", s_poses_why.c_str());
}

constexpr uint32_t kMeshSkeletalMesh = 0x1E4;         /* USkeletalMeshComponent::SkeletalMesh (USkeletalMesh*) */
constexpr uint32_t kMeshAnimations = 0x1F0; /* USkeletalMeshComponent::Animations (UAnimNode* / UAnimTree*) */
constexpr uint32_t kMeshMorphSetsData = 0x2C4; /* USkeletalMeshComponent::MorphSets.Data */
constexpr uint32_t kMeshMorphSetsNum = 0x2C8; /* USkeletalMeshComponent::MorphSets.ArrayNum */
constexpr uint32_t kSkelMeshRefSkelData = 0xAC; /* USkeletalMesh::RefSkeleton.Data (FMeshBone, stride 0x50) */
constexpr uint32_t kSkelMeshRefSkelNum = 0xB0; /* USkeletalMesh::RefSkeleton.ArrayNum */
constexpr uint32_t kAnimTreeMorphNodesData = 0x100; /* UAnimTree::RootMorphNodes.Data */
constexpr uint32_t kAnimTreeMorphNodesNum = 0x104; /* UAnimTree::RootMorphNodes.ArrayNum */
constexpr uint32_t kMorphSetTargetsData = 0x3C; /* UMorphTargetSet::Targets.Data */
constexpr uint32_t kMorphSetTargetsNum = 0x40; /* UMorphTargetSet::Targets.ArrayNum */
constexpr uint32_t kMorphNodeGetActiveVtable = 0x138; /* UMorphNodeBase::GetActiveMorphs(TArray<FActiveMorph>&) */
constexpr uint32_t kAnimNodeGetBoneAtomsVtable = 0x170; /* UAnimNode::GetBoneAtoms(FBoneAtomArray&, ...) */

struct FaceCmd {
    bool has_params = false;
    Dod3FaceParams req_params{};
    bool req_restore = false;
    bool req_refresh = false;
};

struct FaceRigBones {
    bool valid = false;
    int head = -1;
    int l_eye = -1, r_eye = -1;
    int c_ulip = -1, jaw = -1;
    int l_brow2 = -1, r_brow2 = -1;
    int fx_bones[kFaceFxMaxBones]; /* the skeleton's index of each of the face asset's bones */
    FaceRigBones()
    {
        for (int i = 0; i < kFaceFxMaxBones; i++) fx_bones[i] = -1;
    }
};

struct FaceVec3 {
    float x, y, z;
};
struct FaceQuat {
    float x, y, z, w;
};

FaceVec3 fv_add(FaceVec3 a, FaceVec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
FaceVec3 fv_sub(FaceVec3 a, FaceVec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
FaceVec3 fv_mul(FaceVec3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
float fv_dot(FaceVec3 a, FaceVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
FaceVec3 fv_cross(FaceVec3 a, FaceVec3 b)
{ return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
float fv_len(FaceVec3 a) { return sqrtf(fv_dot(a, a)); }
FaceVec3 fv_norm(FaceVec3 a, FaceVec3 fallback)
{
    const float l = fv_len(a);
    return (l > 1e-5f) ? fv_mul(a, 1.0f / l) : fallback;
}

FaceQuat fq_axis_angle(FaceVec3 axis, float rad)
{
    const float half = rad * 0.5f;
    const float s = sinf(half);
    return { axis.x * s, axis.y * s, axis.z * s, cosf(half) };
}

FaceQuat fq_mul(FaceQuat a, FaceQuat b)
{
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

FaceQuat fq_norm(FaceQuat q)
{
    const float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l <= 1e-6f) return { 0.0f, 0.0f, 0.0f, 1.0f };
    const float inv = 1.0f / l;
    return { q.x * inv, q.y * inv, q.z * inv, q.w * inv };
}

std::mutex s_face_mu;
Dod3FaceState s_face_state{};
FaceCmd s_face_cmd{};
Dod3FaceParams s_face_params{};
FaceRigBones s_face_bones{};
std::vector<uint32_t> s_face_wink_targets;
std::atomic<bool> s_face_active{ false };
std::atomic<bool> s_face_dirty{ false };
uint32_t s_face_root_morph_node = 0;
uint32_t s_face_anim_tree = 0;
uint64_t s_face_catalog_sig = 0;
bool s_hooks_on = false; /* the morph and bone hooks are in the function table */

bool face_params_is_active(const Dod3FaceParams& p)
{
    if ((p.preset != DOD3_FACE_NEUTRAL || p.eye_pose != DOD3_EYE_FROM_PRESET ||
         p.mouth_pose != DOD3_MOUTH_FROM_PRESET) &&
        p.intensity > 0.001f)
        return true;
    if (p.wink > 0.001f || p.mouth_open > 0.001f) return true;
    if (fabsf(p.smile) > 0.001f || fabsf(p.brow) > 0.001f) return true;
    if (fabsf(p.eye_yaw) > 0.001f || fabsf(p.eye_pitch) > 0.001f) return true;
    if (fabsf(p.head_yaw) > 0.05f || fabsf(p.head_pitch) > 0.05f || fabsf(p.head_roll) > 0.05f) return true;
    return false;
}

void publish_face_state()
{
    std::lock_guard<std::mutex> lk(s_face_mu);
#ifdef DOD3_A_GNAMES
    s_face_state.supported = true;
#else
    s_face_state.supported = false;
#endif
    /* without the face poses from the game's files the whole tab is "not available" */
    s_face_state.has_wink = s_poses_ok && !s_face_wink_targets.empty();
    s_face_state.has_bones = s_poses_ok && s_face_bones.valid;
    s_face_state.available = s_face_state.has_wink || s_face_state.has_bones;
    s_face_state.active = s_face_active.load(std::memory_order_relaxed);
    s_face_state.params = s_face_params;
    snprintf(s_face_state.why, sizeof s_face_state.why, "%s",
             !s_poses_tried ? ""
             : !s_poses_ok  ? s_poses_why.c_str()
                            : "no face rig on this character");
}

void face_clear_state_unlocked()
{
    s_face_active.store(false, std::memory_order_relaxed);
    s_face_params = Dod3FaceParams{};
}

void face_inject_active_morphs(ppu_context* ctx, uint32_t out_morphs)
{
#ifdef DOD3_FN_APP_REALLOC
    if (!out_morphs || !readable(out_morphs, 12)) return;
    Dod3FaceParams p{};
    std::vector<uint32_t> wink_targets;
    {
        std::lock_guard<std::mutex> lk(s_face_mu);
        p = s_face_params;
        wink_targets = s_face_wink_targets;
    }
    float eff_wink = p.wink;
    if (p.preset == DOD3_FACE_SERENE) eff_wink = std::max(eff_wink, p.intensity * 0.95f);
    if (eff_wink <= 0.001f || wink_targets.empty()) return;

    const int count = (int)std::min<size_t>(wink_targets.size(), 16);
    uint32_t data = vm_read32(out_morphs);
    const int32_t old_max = (int32_t)vm_read32(out_morphs + 8u);
    if (!data || count > old_max) {
        GuestCallSavedRegs saved(ctx);
        ctx->gpr[3] = data;
        ctx->gpr[4] = (uint64_t)(count * 8);
        ctx->gpr[5] = 8;
        DOD3_FN_APP_REALLOC(ctx);
        dod3_drain(ctx);
        data = (uint32_t)ctx->gpr[3];
        saved.restore(ctx);
        if (!data) return;
        vm_write32(out_morphs, data);
        vm_write32(out_morphs + 8u, (uint32_t)count);
    }
    vm_write32(out_morphs + 4u, (uint32_t)count);
    for (int i = 0; i < count; i++) {
        vm_write32(data + (uint32_t)i * 8u, wink_targets[(size_t)i]);
        set_guest_float(data + (uint32_t)i * 8u + 4u, eff_wink);
    }
#else
    (void)ctx;
    (void)out_morphs;
#endif
}

void face_apply_bone_atoms(uint32_t atoms_ea)
{
    if (!atoms_ea || !readable(atoms_ea, 8)) return;
    const uint32_t data = vm_read32(atoms_ea);
    const int32_t num = (int32_t)vm_read32(atoms_ea + 4u);
    if (!data || num <= 0 || num > 512 || !readable(data, (uint32_t)num * 32u)) return;

    Dod3FaceParams p{};
    FaceRigBones b{};
    {
        std::lock_guard<std::mutex> lk(s_face_mu);
        p = s_face_params;
        b = s_face_bones;
    }
    if (!b.valid || b.head >= num || b.l_eye >= num || b.r_eye >= num || b.jaw >= num) return;

    auto read_pos = [&](int idx) -> FaceVec3 {
        const uint32_t ea = data + (uint32_t)idx * 32u + 0x10u;
        return { guest_float(ea), guest_float(ea + 4u), guest_float(ea + 8u) };
    };
    auto write_pos = [&](int idx, FaceVec3 v) {
        const uint32_t ea = data + (uint32_t)idx * 32u + 0x10u;
        set_guest_float(ea, v.x);
        set_guest_float(ea + 4u, v.y);
        set_guest_float(ea + 8u, v.z);
    };
    auto read_rot = [&](int idx) -> FaceQuat {
        const uint32_t ea = data + (uint32_t)idx * 32u;
        return { guest_float(ea), guest_float(ea + 4u), guest_float(ea + 8u), guest_float(ea + 12u) };
    };
    auto write_rot = [&](int idx, FaceQuat q) {
        const uint32_t ea = data + (uint32_t)idx * 32u;
        set_guest_float(ea, q.x);
        set_guest_float(ea + 4u, q.y);
        set_guest_float(ea + 8u, q.z);
        set_guest_float(ea + 12u, q.w);
    };

    /* The face poses' bone moves, added up by their weights (the poses as
     * read from the game's files at the first use: s_poses). */
    FaceVec3 accum_dp[kFaceFxMaxBones] = {};
    FaceVec3 accum_rv[kFaceFxMaxBones] = {};
    const int nbones = (int)s_poses.bone_names.size();
    auto add_pose = [&](FaceFxPoseId id, float weight) {
        if (!s_poses_ok || fabsf(weight) < 1e-4f || id < 0 || id >= (int)s_poses.ranges.size()) return;
        const FaceFxPoseRange& r = s_poses.ranges[(size_t)id];
        for (uint16_t i = 0; i < r.count && (size_t)r.offset + i < s_poses.deltas.size(); i++) {
            const FaceFxBoneDelta& d = s_poses.deltas[(size_t)r.offset + i];
            if (d.bone >= nbones) continue;
            accum_dp[d.bone].x += d.dp[0] * weight;
            accum_dp[d.bone].y += d.dp[1] * weight;
            accum_dp[d.bone].z += d.dp[2] * weight;
            accum_rv[d.bone].x += d.rv[0] * weight;
            accum_rv[d.bone].y += d.rv[1] * weight;
            accum_rv[d.bone].z += d.rv[2] * weight;
        }
    };

    const float w = p.intensity;
    const bool has_eye_override = (p.eye_pose > DOD3_EYE_FROM_PRESET && p.eye_pose < DOD3_EYE_POSE_COUNT);
    const bool has_mouth_override = (p.mouth_pose > DOD3_MOUTH_FROM_PRESET && p.mouth_pose < DOD3_MOUTH_POSE_COUNT);

    if (w > 0.001f) {
        if (!has_eye_override && !has_mouth_override) {
            /* Full-face authored presets. */
            switch (p.preset) {
            case DOD3_FACE_SMILE1: add_pose(FXPOSE_SMILE_ALL1, w); break;
            case DOD3_FACE_SMILE2: add_pose(FXPOSE_SMILE_ALL2, w); break;
            case DOD3_FACE_LAUGH: add_pose(FXPOSE_LAUGH_ALL1, w); break;
            case DOD3_FACE_ANGRY:
                add_pose(FXPOSE_EYE_ANGRY, w);
                add_pose(FXPOSE_MOUTH_CLENCH, w);
                break;
            case DOD3_FACE_SAD: add_pose(FXPOSE_SAD_ALL1, w); break;
            case DOD3_FACE_SURPRISED:
                add_pose(FXPOSE_EYE_SURPRISE, w);
                add_pose(FXPOSE_JAW_OPEN, 0.45f * w);
                break;
            case DOD3_FACE_DISGUSTED:
                add_pose(FXPOSE_EYE_DISGUST, w);
                add_pose(FXPOSE_MOUTH_DISGUST, w);
                break;
            case DOD3_FACE_SHOUT: add_pose(FXPOSE_SHOUT_ALL1, w); break;
            case DOD3_FACE_SERENE:
                add_pose(FXPOSE_EYE_HAPPY, w);
                add_pose(FXPOSE_MOUTH_SMILE1, 0.70f * w);
                break;
            default: break;
            }
        } else {
            /* Mix-and-match Eye + Mouth poses. */
            static constexpr FaceFxPoseId kMouthMap[DOD3_MOUTH_POSE_COUNT] = {
                FXPOSE_COUNT,        FXPOSE_MOUTH_SMILE1, FXPOSE_MOUTH_SMILE2,
                FXPOSE_MOUTH_SMILE3, FXPOSE_MOUTH_LAUGH1, FXPOSE_MOUTH_LAUGH2,
                FXPOSE_MOUTH_SHOUT,  FXPOSE_MOUTH_CLENCH, FXPOSE_MOUTH_DISGUST,
            };
            if (has_eye_override) {
                switch (p.eye_pose) {
                case DOD3_EYE_ANGRY: add_pose(FXPOSE_EYE_ANGRY, w); break;
                case DOD3_EYE_DISGUST: add_pose(FXPOSE_EYE_DISGUST, w); break;
                case DOD3_EYE_SAD: add_pose(FXPOSE_EYE_SAD, w); break;
                case DOD3_EYE_SURPRISE: add_pose(FXPOSE_EYE_SURPRISE, w); break;
                case DOD3_EYE_HAPPY: add_pose(FXPOSE_EYE_HAPPY, w); break;
                case DOD3_EYE_BLINK_BOTH:
                    add_pose(FXPOSE_BLINK_LEFT, w);
                    add_pose(FXPOSE_BLINK_RIGHT, w);
                    break;
                case DOD3_EYE_WINK_LEFT: add_pose(FXPOSE_BLINK_LEFT, w); break;
                case DOD3_EYE_WINK_RIGHT: add_pose(FXPOSE_BLINK_RIGHT, w); break;
                default: break;
                }
            } else {
                switch (p.preset) {
                case DOD3_FACE_SMILE1:
                case DOD3_FACE_SMILE2:
                case DOD3_FACE_LAUGH:
                case DOD3_FACE_SERENE: add_pose(FXPOSE_EYE_HAPPY, w); break;
                case DOD3_FACE_ANGRY:
                case DOD3_FACE_SHOUT: add_pose(FXPOSE_EYE_ANGRY, w); break;
                case DOD3_FACE_SAD: add_pose(FXPOSE_EYE_SAD, w); break;
                case DOD3_FACE_SURPRISED: add_pose(FXPOSE_EYE_SURPRISE, w); break;
                case DOD3_FACE_DISGUSTED: add_pose(FXPOSE_EYE_DISGUST, w); break;
                default: break;
                }
            }
            if (has_mouth_override) {
                add_pose(kMouthMap[p.mouth_pose], w);
            } else {
                switch (p.preset) {
                case DOD3_FACE_SMILE1:
                case DOD3_FACE_SERENE: add_pose(FXPOSE_MOUTH_SMILE1, w); break;
                case DOD3_FACE_SMILE2: add_pose(FXPOSE_MOUTH_SMILE2, w); break;
                case DOD3_FACE_LAUGH: add_pose(FXPOSE_MOUTH_LAUGH1, w); break;
                case DOD3_FACE_ANGRY: add_pose(FXPOSE_MOUTH_CLENCH, w); break;
                case DOD3_FACE_SAD:
                    add_pose(FXPOSE_FROWN_L, 0.75f * w);
                    add_pose(FXPOSE_FROWN_R, 0.75f * w);
                    break;
                case DOD3_FACE_SURPRISED: add_pose(FXPOSE_JAW_OPEN, 0.45f * w); break;
                case DOD3_FACE_DISGUSTED: add_pose(FXPOSE_MOUTH_DISGUST, w); break;
                case DOD3_FACE_SHOUT: add_pose(FXPOSE_MOUTH_SHOUT, w); break;
                default: break;
                }
            }
        }
    }

    /* Fine controls: authentic FACS Action Units & Gaze poses from FaceFX. */
    if (p.mouth_open > 0.001f) add_pose(FXPOSE_JAW_OPEN, p.mouth_open);
    if (p.smile > 0.001f) {
        add_pose(FXPOSE_SMILE_L, p.smile);
        add_pose(FXPOSE_SMILE_R, p.smile);
    } else if (p.smile < -0.001f) {
        add_pose(FXPOSE_FROWN_L, -p.smile);
        add_pose(FXPOSE_FROWN_R, -p.smile);
    }
    if (p.brow > 0.001f) {
        add_pose(FXPOSE_BROW_UP_L, p.brow);
        add_pose(FXPOSE_BROW_UP_R, p.brow);
        add_pose(FXPOSE_BROW_IN_UP_L, 0.45f * p.brow);
        add_pose(FXPOSE_BROW_IN_UP_R, 0.45f * p.brow);
    } else if (p.brow < -0.001f) {
        const float f = -p.brow;
        add_pose(FXPOSE_BROW_DN_L, f);
        add_pose(FXPOSE_BROW_DN_R, f);
        add_pose(FXPOSE_BROW_TWEAK_DN_L, 0.65f * f);
        add_pose(FXPOSE_BROW_TWEAK_DN_R, 0.65f * f);
    }
    if (p.eye_yaw > 0.001f)
        add_pose(FXPOSE_GAZE_RIGHT, p.eye_yaw);
    else if (p.eye_yaw < -0.001f)
        add_pose(FXPOSE_GAZE_LEFT, -p.eye_yaw);
    if (p.eye_pitch > 0.001f)
        add_pose(FXPOSE_GAZE_UP, p.eye_pitch);
    else if (p.eye_pitch < -0.001f)
        add_pose(FXPOSE_GAZE_DOWN, -p.eye_pitch);

    /* Apply accumulated FaceFX translation & rotation deltas to LocalAtoms. */
    for (int k = 0; k < nbones; k++) {
        const int bi = b.fx_bones[k];
        if (bi < 0 || bi >= num) continue;
        const FaceVec3& dp = accum_dp[k];
        const FaceVec3& rv = accum_rv[k];
        if (fabsf(dp.x) > 1e-5f || fabsf(dp.y) > 1e-5f || fabsf(dp.z) > 1e-5f) {
            write_pos(bi, fv_add(read_pos(bi), dp));
        }
        const float ang = fv_len(rv);
        if (ang > 1e-5f) {
            const FaceVec3 ax = fv_mul(rv, 1.0f / ang);
            const FaceQuat dq = fq_axis_angle(ax, ang);
            write_rot(bi, fq_norm(fq_mul(dq, read_rot(bi))));
        }
    }

    /* Head turn / pitch / tilt (right-multiply in HEAD-local space). */
    if (fabsf(p.head_yaw) > 0.05f || fabsf(p.head_pitch) > 0.05f || fabsf(p.head_roll) > 0.05f) {
        const FaceVec3 p_leye = read_pos(b.l_eye);
        const FaceVec3 p_reye = read_pos(b.r_eye);
        const FaceVec3 eye_mid = fv_mul(fv_add(p_leye, p_reye), 0.5f);
        const FaceVec3 right = fv_norm(fv_sub(p_reye, p_leye), { -1.0f, 0.0f, 0.0f });
        FaceVec3 up_top = eye_mid;
        if (b.l_brow2 >= 0 && b.l_brow2 < num && b.r_brow2 >= 0 && b.r_brow2 < num)
            up_top = fv_mul(fv_add(read_pos(b.l_brow2), read_pos(b.r_brow2)), 0.5f);
        const FaceVec3 up_bot = (b.c_ulip >= 0 && b.c_ulip < num) ? read_pos(b.c_ulip) : read_pos(b.jaw);
        const FaceVec3 up_ref = fv_sub(up_top, up_bot);
        const FaceVec3 up = fv_norm(fv_sub(up_ref, fv_mul(right, fv_dot(up_ref, right))), { 0.0f, -1.0f, 0.0f });
        FaceVec3 fwd = fv_norm(fv_cross(up, right), { 0.0f, 0.0f, 1.0f });
        if (fv_dot(fwd, eye_mid) < 0.0f) fwd = fv_mul(fwd, -1.0f);
        const float rh = (fv_dot(fv_cross(right, up), fwd) >= 0.0f) ? 1.0f : -1.0f;

        FaceQuat qh = { 0.0f, 0.0f, 0.0f, 1.0f };
        if (fabsf(p.head_yaw) >= 0.05f) qh = fq_mul(qh, fq_axis_angle(up, -p.head_yaw * kRadian * rh));
        if (fabsf(p.head_pitch) >= 0.05f) qh = fq_mul(qh, fq_axis_angle(right, -p.head_pitch * kRadian * rh));
        if (fabsf(p.head_roll) >= 0.05f) qh = fq_mul(qh, fq_axis_angle(fwd, -p.head_roll * kRadian * rh));
        write_rot(b.head, fq_norm(fq_mul(read_rot(b.head), qh)));
    }
}

using PpuFn = void (*)(ppu_context*);

/* Dynamic UMorphNodeBase::GetActiveMorphs hook (vtable +0x138). */
constexpr int kMaxMorphHooks = 4;
uint32_t s_morph_hook_addr[kMaxMorphHooks];
PpuFn s_morph_hook_orig[kMaxMorphHooks];
int s_morph_hook_count = 0;

template <int N> void hook_morph_get_active_n(ppu_context* ctx)
{
    const uint32_t node = (uint32_t)ctx->gpr[3];
    const uint32_t out_morphs = (uint32_t)ctx->gpr[4];
    if (dod3_photomode_active() && s_face_active.load(std::memory_order_relaxed) && node &&
        node == s_face_root_morph_node) {
        face_inject_active_morphs(ctx, out_morphs);
        return;
    }
    s_morph_hook_orig[N](ctx);
    dod3_drain(ctx);
}
const PpuFn kMorphHooks[kMaxMorphHooks] = { hook_morph_get_active_n<0>, hook_morph_get_active_n<1>,
                                            hook_morph_get_active_n<2>, hook_morph_get_active_n<3> };

void ensure_morph_node_hooked(uint32_t morph_node)
{
    if (!morph_node || s_morph_hook_count >= kMaxMorphHooks || !readable(morph_node, 4)) return;
    const uint32_t vt = vm_read32(morph_node);
    if (!vt || !readable(vt + kMorphNodeGetActiveVtable, 4)) return;
    const uint32_t opd = vm_read32(vt + kMorphNodeGetActiveVtable);
    if (!opd || !readable(opd, 4)) return;
    const uint32_t fn_addr = vm_read32(opd);
    if (!fn_addr) return;
    for (int i = 0; i < s_morph_hook_count; i++)
        if (s_morph_hook_addr[i] == fn_addr) return;
    PpuFn orig = nullptr;
    for (uint64_t i = 0; i < function_table_count; i++) {
        if (function_table[i].addr == fn_addr) {
            orig = function_table[i].func;
            break;
        }
    }
    if (!orig) return;
    const int slot = s_morph_hook_count++;
    s_morph_hook_addr[slot] = fn_addr;
    s_morph_hook_orig[slot] = orig;
    if (s_hooks_on) ppu_register_function(fn_addr, kMorphHooks[slot]);
}

/* Dynamic UAnimNode::GetBoneAtoms hook (vtable +0x170). */
constexpr int kMaxAnimTreeHooks = 4;
uint32_t s_animtree_hook_addr[kMaxAnimTreeHooks];
PpuFn s_animtree_hook_orig[kMaxAnimTreeHooks];
int s_animtree_hook_count = 0;

template <int N> void hook_anim_get_bone_atoms_n(ppu_context* ctx)
{
    const uint32_t node = (uint32_t)ctx->gpr[3];
    const uint32_t atoms_ea = (uint32_t)ctx->gpr[4];
    s_animtree_hook_orig[N](ctx);
    dod3_drain(ctx);
    if (dod3_photomode_active() && s_face_active.load(std::memory_order_relaxed) && node && node == s_face_anim_tree) {
        face_apply_bone_atoms(atoms_ea);
    }
}
const PpuFn kAnimTreeHooks[kMaxAnimTreeHooks] = { hook_anim_get_bone_atoms_n<0>, hook_anim_get_bone_atoms_n<1>,
                                                  hook_anim_get_bone_atoms_n<2>, hook_anim_get_bone_atoms_n<3> };

void ensure_anim_tree_hooked(uint32_t anim_tree)
{
    if (!anim_tree || s_animtree_hook_count >= kMaxAnimTreeHooks || !readable(anim_tree, 4)) return;
    const uint32_t vt = vm_read32(anim_tree);
    if (!vt || !readable(vt + kAnimNodeGetBoneAtomsVtable, 4)) return;
    const uint32_t opd = vm_read32(vt + kAnimNodeGetBoneAtomsVtable);
    if (!opd || !readable(opd, 4)) return;
    const uint32_t fn_addr = vm_read32(opd);
    if (!fn_addr) return;
    for (int i = 0; i < s_animtree_hook_count; i++)
        if (s_animtree_hook_addr[i] == fn_addr) return;
    PpuFn orig = nullptr;
    for (uint64_t i = 0; i < function_table_count; i++) {
        if (function_table[i].addr == fn_addr) {
            orig = function_table[i].func;
            break;
        }
    }
    if (!orig) return;
    const int slot = s_animtree_hook_count++;
    s_animtree_hook_addr[slot] = fn_addr;
    s_animtree_hook_orig[slot] = orig;
    if (s_hooks_on) ppu_register_function(fn_addr, kAnimTreeHooks[slot]);
}

/* The two virtuals go through the hooks only while the photo mode is on. */
void face_hooks(bool on)
{
    if (on == s_hooks_on) return;
    s_hooks_on = on;
    for (int i = 0; i < s_morph_hook_count; i++)
        ppu_register_function(s_morph_hook_addr[i], on ? kMorphHooks[i] : s_morph_hook_orig[i]);
    for (int i = 0; i < s_animtree_hook_count; i++)
        ppu_register_function(s_animtree_hook_addr[i], on ? kAnimTreeHooks[i] : s_animtree_hook_orig[i]);
}

void face_scan_catalog(bool force)
{
#ifdef DOD3_A_GNAMES
    const uint32_t pawn = dod3_freecam_current_pawn();
    uint32_t mesh = 0;
    uint32_t skel_mesh = 0;
    uint32_t anim_root = 0;
    uint32_t root_morph = 0;
    if (pawn && readable(pawn + kPawnMesh, 4)) mesh = vm_read32(pawn + kPawnMesh);
    if (mesh && readable(mesh + kMeshSkeletalMesh, 4)) skel_mesh = vm_read32(mesh + kMeshSkeletalMesh);
    if (mesh && readable(mesh + kMeshAnimations, 4)) anim_root = vm_read32(mesh + kMeshAnimations);
    if (anim_root && readable(anim_root, kAnimTreeMorphNodesNum + 4u)) {
        char cls[64] = {};
        read_obj_class_name(anim_root, cls, sizeof(cls));
        if (str_icontains(cls, "AnimTree")) {
            const uint32_t mn_data = vm_read32(anim_root + kAnimTreeMorphNodesData);
            const int32_t mn_num = (int32_t)vm_read32(anim_root + kAnimTreeMorphNodesNum);
            if (mn_data && mn_num > 0 && mn_num <= 64 && readable(mn_data, 4)) root_morph = vm_read32(mn_data);
        }
    }

    if (!mesh || !anim_root || !readable(mesh, kMeshMorphSetsNum + 4u)) {
        if (s_face_catalog_sig != 0 || force) {
            s_face_catalog_sig = 0;
            s_face_root_morph_node = 0;
            s_face_anim_tree = 0;
            face_clear_state_unlocked();
            {
                std::lock_guard<std::mutex> lk(s_face_mu);
                s_face_bones = FaceRigBones{};
                s_face_wink_targets.clear();
            }
            publish_face_state();
        }
        return;
    }

    if (root_morph) ensure_morph_node_hooked(root_morph);
    ensure_anim_tree_hooked(anim_root);
    s_face_root_morph_node = root_morph;
    s_face_anim_tree = anim_root;

    const uint32_t ms_data = vm_read32(mesh + kMeshMorphSetsData);
    const int32_t raw_ms_num = (int32_t)vm_read32(mesh + kMeshMorphSetsNum);
    const uint32_t ms_num = (raw_ms_num > 0 && raw_ms_num <= 64) ? (uint32_t)raw_ms_num : 0u;

    uint64_t sig = ((uint64_t)pawn << 32) ^ (uint64_t)mesh ^ ((uint64_t)skel_mesh << 11) ^ ((uint64_t)anim_root << 5) ^
                   ((uint64_t)root_morph << 3);
    if (!sig) sig = 1;
    if (!force && sig == s_face_catalog_sig) {
        publish_face_state();
        return;
    }
    s_face_catalog_sig = sig;

    /* 1. Discover native Wink morph targets from Mesh->MorphSets. */
    std::vector<uint32_t> wink_targets;
    std::unordered_set<uint32_t> seen_targets;
    if (ms_data && ms_num > 0 && readable(ms_data, ms_num * 4u)) {
        for (uint32_t i = 0; i < ms_num; i++) {
            const uint32_t mset = vm_read32(ms_data + i * 4u);
            if (!mset || !readable(mset, kMorphSetTargetsNum + 4u)) continue;
            const uint32_t t_data = vm_read32(mset + kMorphSetTargetsData);
            const int32_t raw_t_num = (int32_t)vm_read32(mset + kMorphSetTargetsNum);
            if (!t_data || raw_t_num <= 0 || raw_t_num > 256) continue;
            const uint32_t t_num = (uint32_t)raw_t_num;
            if (!readable(t_data, t_num * 4u)) continue;
            for (uint32_t ti = 0; ti < t_num; ti++) {
                const uint32_t mt = vm_read32(t_data + ti * 4u);
                if (!mt || !seen_targets.insert(mt).second) continue;
                char tname[96] = {};
                read_obj_name(mt, tname, sizeof(tname));
                if (str_icontains(tname, "wink")) wink_targets.push_back(mt);
            }
        }
    }

    /* 2. Resolve facial & head bone indices from USkeletalMesh::RefSkeleton. */
    FaceRigBones bones{};
    if (skel_mesh && readable(skel_mesh + kSkelMeshRefSkelData, 8)) {
        const uint32_t b_data = vm_read32(skel_mesh + kSkelMeshRefSkelData);
        const int32_t raw_b_num = (int32_t)vm_read32(skel_mesh + kSkelMeshRefSkelNum);
        const uint32_t b_num = (raw_b_num > 0 && raw_b_num <= 512) ? (uint32_t)raw_b_num : 0u;
        if (b_data && b_num > 0 && readable(b_data, b_num * 0x50u)) {
            for (uint32_t bi = 0; bi < b_num; bi++) {
                const uint32_t ea = b_data + bi * 0x50u;
                char bn[64] = {};
                read_fname(vm_read32(ea), vm_read32(ea + 4u), bn, sizeof(bn));
                if (!bn[0]) continue;
                const int idx = (int)bi;
                if (str_ieq(bn, "HEAD"))
                    bones.head = idx;
                else if (str_ieq(bn, "JAW"))
                    bones.jaw = idx;
                else if (str_ieq(bn, "l_eye"))
                    bones.l_eye = idx;
                else if (str_ieq(bn, "r_eye"))
                    bones.r_eye = idx;
                else if (str_ieq(bn, "C_ULIP1"))
                    bones.c_ulip = idx;
                else if (str_ieq(bn, "L_BROW2"))
                    bones.l_brow2 = idx;
                else if (str_ieq(bn, "R_BROW2"))
                    bones.r_brow2 = idx;
                for (int k = 0; s_poses_ok && k < (int)s_poses.bone_names.size(); k++) {
                    if (str_ieq(bn, s_poses.bone_names[(size_t)k].c_str())) {
                        bones.fx_bones[k] = idx;
                        break;
                    }
                }
            }
            bones.valid = (bones.head >= 0 && bones.l_eye >= 0 && bones.r_eye >= 0 && bones.jaw >= 0);
        }
    }

    {
        std::lock_guard<std::mutex> lk(s_face_mu);
        s_face_bones = bones;
        s_face_wink_targets = std::move(wink_targets);
    }
    publish_face_state();
#else
    (void)force;
#endif
}

void face_apply_cmds()
{
    FaceCmd cmd{};
    {
        std::lock_guard<std::mutex> lk(s_face_mu);
        cmd = s_face_cmd;
        s_face_cmd = FaceCmd{};
    }
    if (cmd.req_refresh) face_scan_catalog(true);
    bool changed = false;
    if (cmd.req_restore) {
        const bool was_active = s_face_active.load(std::memory_order_relaxed);
        face_clear_state_unlocked();
        if (was_active) changed = true;
    } else if (cmd.has_params) {
        Dod3FaceParams p = cmd.req_params;
        if (p.preset < 0 || p.preset >= DOD3_FACE_PRESET_COUNT) p.preset = DOD3_FACE_NEUTRAL;
        if (p.eye_pose < 0 || p.eye_pose >= DOD3_EYE_POSE_COUNT) p.eye_pose = DOD3_EYE_FROM_PRESET;
        if (p.mouth_pose < 0 || p.mouth_pose >= DOD3_MOUTH_POSE_COUNT) p.mouth_pose = DOD3_MOUTH_FROM_PRESET;
        p.intensity = clampf(p.intensity, 0.0f, 1.0f);
        p.wink = clampf(p.wink, 0.0f, 1.0f);
        p.mouth_open = clampf(p.mouth_open, 0.0f, 1.0f);
        p.smile = clampf(p.smile, -1.0f, 1.0f);
        p.brow = clampf(p.brow, -1.0f, 1.0f);
        p.eye_yaw = clampf(p.eye_yaw, -1.0f, 1.0f);
        p.eye_pitch = clampf(p.eye_pitch, -1.0f, 1.0f);
        p.head_yaw = clampf(p.head_yaw, -60.0f, 60.0f);
        p.head_pitch = clampf(p.head_pitch, -40.0f, 40.0f);
        p.head_roll = clampf(p.head_roll, -35.0f, 35.0f);
        {
            std::lock_guard<std::mutex> lk(s_face_mu);
            s_face_params = p;
        }
        s_face_active.store(face_params_is_active(p), std::memory_order_relaxed);
        changed = true;
    }
    if (changed) {
        s_face_dirty.store(true, std::memory_order_relaxed);
        publish_face_state();
    }
}

}  // namespace

namespace dod3photo {

void face_init() { publish_face_state(); }

void face_on_enter()
{
    read_poses(); /* the first time only */
    face_hooks(true);
    face_scan_catalog(true);
}

void face_on_exit(bool level_gone)
{
    face_hooks(false); /* the engine's own morphs and bones from here on */
    if (s_face_active.load(std::memory_order_relaxed)) {
        face_clear_state_unlocked();
        s_face_dirty.store(true, std::memory_order_relaxed);
    }
    if (level_gone) { /* the mesh and its nodes went with the level */
        s_face_catalog_sig = 0;
        s_face_root_morph_node = 0;
        s_face_anim_tree = 0;
    }
    publish_face_state();
    std::lock_guard<std::mutex> lk(s_face_mu);
    s_face_cmd = FaceCmd{};
}

void face_tick()
{
    face_scan_catalog(false);
    face_apply_cmds();
}

}  // namespace dod3photo

bool dod3_photomode_face_consume_dirty() { return s_face_dirty.exchange(false, std::memory_order_relaxed); }

bool dod3_photomode_get_face_state(Dod3FaceState* out)
{
    if (!dod3_photomode_enabled() || !out) return false;
    std::lock_guard<std::mutex> lk(s_face_mu);
    *out = s_face_state;
    return true;
}

void dod3_photomode_set_face_params(const Dod3FaceParams& in)
{
    std::lock_guard<std::mutex> lk(s_face_mu);
    s_face_cmd.has_params = true;
    s_face_cmd.req_params = in;
    s_face_cmd.req_restore = false;
}

void dod3_photomode_face_apply_preset(int preset_id)
{
    std::lock_guard<std::mutex> lk(s_face_mu);
    Dod3FaceParams p = s_face_cmd.has_params ? s_face_cmd.req_params : s_face_params;
    p.preset = (preset_id >= 0 && preset_id < DOD3_FACE_PRESET_COUNT) ? preset_id : DOD3_FACE_NEUTRAL;
    p.eye_pose = DOD3_EYE_FROM_PRESET;
    p.mouth_pose = DOD3_MOUTH_FROM_PRESET;
    if (p.preset == DOD3_FACE_NEUTRAL) {
        p.mouth_open = 0.0f;
        p.smile = 0.0f;
        p.brow = 0.0f;
        p.wink = 0.0f;
    } else if (p.intensity < 0.05f) {
        p.intensity = 1.0f;
    }
    s_face_cmd.has_params = true;
    s_face_cmd.req_params = p;
    s_face_cmd.req_restore = false;
}

void dod3_photomode_face_restore()
{
    std::lock_guard<std::mutex> lk(s_face_mu);
    s_face_cmd.req_restore = true;
}

void dod3_photomode_face_refresh()
{
    std::lock_guard<std::mutex> lk(s_face_mu);
    s_face_cmd.req_refresh = true;
}
