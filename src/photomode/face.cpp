/* Photomode Face / Expression: native Wink morph + 34-bone facial rig (EBOOT 1.01). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_set>
#include <vector>
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "input/freecam.h"
#include "photomode/internal.h"
#include "photomode/photomode.h"

extern "C" {
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
}

namespace {

using namespace dod3photo;

constexpr uint32_t kMeshSkeletalMesh = 0x1E4;         /* USkeletalMeshComponent::SkeletalMesh (USkeletalMesh*) */
constexpr uint32_t kMeshAnimations = 0x1F0;           /* USkeletalMeshComponent::Animations (UAnimNode* / UAnimTree*) */
constexpr uint32_t kMeshMorphSetsData = 0x2C4;        /* USkeletalMeshComponent::MorphSets.Data */
constexpr uint32_t kMeshMorphSetsNum = 0x2C8;         /* USkeletalMeshComponent::MorphSets.ArrayNum */
constexpr uint32_t kSkelMeshRefSkelData = 0xAC;       /* USkeletalMesh::RefSkeleton.Data (FMeshBone, stride 0x50) */
constexpr uint32_t kSkelMeshRefSkelNum = 0xB0;        /* USkeletalMesh::RefSkeleton.ArrayNum */
constexpr uint32_t kAnimTreeMorphNodesData = 0x100;   /* UAnimTree::RootMorphNodes.Data */
constexpr uint32_t kAnimTreeMorphNodesNum = 0x104;    /* UAnimTree::RootMorphNodes.ArrayNum */
constexpr uint32_t kMorphSetTargetsData = 0x3C;       /* UMorphTargetSet::Targets.Data */
constexpr uint32_t kMorphSetTargetsNum = 0x40;        /* UMorphTargetSet::Targets.ArrayNum */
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
    int head = -1, neck = -1, jaw = -1;
    int l_eye = -1, r_eye = -1;
    int l_elid = -1, r_elid = -1, l_llid = -1, r_llid = -1;
    int l_brow[3] = { -1, -1, -1 };
    int r_brow[3] = { -1, -1, -1 };
    int l_mouth = -1, r_mouth = -1;
    int c_ulip = -1, l_ulip1 = -1, l_ulip2 = -1, r_ulip1 = -1, r_ulip2 = -1;
    int l_cheek1 = -1, l_cheek2 = -1, r_cheek1 = -1, r_cheek2 = -1;
    int l_nose = -1, r_nose = -1;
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
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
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

bool face_params_is_active(const Dod3FaceParams& p)
{
    if (p.preset != DOD3_FACE_NEUTRAL && p.intensity > 0.001f) return true;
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
    s_face_state.has_wink = !s_face_wink_targets.empty();
    s_face_state.has_bones = s_face_bones.valid;
    s_face_state.available = s_face_state.has_wink || s_face_state.has_bones;
    s_face_state.active = s_face_active.load(std::memory_order_relaxed);
    s_face_state.params = s_face_params;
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

    /* Self-calibrate HEAD-local (Right, Up, Forward) basis from front-of-face bones
     * (l_eye, r_eye, L/R_BROW2, C_ULIP1). Using C_ULIP1 instead of JAW avoids the ~51 deg
     * pitch tilt caused by JAW's pivot sitting near the back of the head. */
    const FaceVec3 p_leye = read_pos(b.l_eye);
    const FaceVec3 p_reye = read_pos(b.r_eye);
    const FaceVec3 p_jaw = read_pos(b.jaw);
    const FaceVec3 eye_mid = fv_mul(fv_add(p_leye, p_reye), 0.5f);
    const float raw_ed = fv_len(fv_sub(p_reye, p_leye));
    const float ed = (raw_ed > 0.5f && raw_ed < 50.0f) ? raw_ed : 6.11f;
    const FaceVec3 right = fv_norm(fv_sub(p_reye, p_leye), { -1.0f, 0.0f, 0.0f });

    FaceVec3 up_top = eye_mid;
    if (b.l_brow[1] >= 0 && b.l_brow[1] < num && b.r_brow[1] >= 0 && b.r_brow[1] < num)
        up_top = fv_mul(fv_add(read_pos(b.l_brow[1]), read_pos(b.r_brow[1])), 0.5f);
    const FaceVec3 up_bot = (b.c_ulip >= 0 && b.c_ulip < num) ? read_pos(b.c_ulip) : p_jaw;
    const FaceVec3 up_ref = fv_sub(up_top, up_bot);
    const FaceVec3 up = fv_norm(fv_sub(up_ref, fv_mul(right, fv_dot(up_ref, right))), { 0.0f, -1.0f, 0.0f });
    FaceVec3 fwd = fv_norm(fv_cross(up, right), { 0.0f, 0.0f, 1.0f });
    if (fv_dot(fwd, eye_mid) < 0.0f) fwd = fv_mul(fwd, -1.0f);
    const float rh = (fv_dot(fv_cross(right, up), fwd) >= 0.0f) ? 1.0f : -1.0f;

    /* Helper: translate a HEAD-child bone in HEAD-space (Right, Up, Forward) units of eye_dist. */
    auto shift_bone = [&](int idx, float dr, float du, float df) {
        if (idx < 0 || idx >= num) return;
        if (fabsf(dr) < 1e-5f && fabsf(du) < 1e-5f && fabsf(df) < 1e-5f) return;
        FaceVec3 pos = read_pos(idx);
        pos = fv_add(pos, fv_mul(right, dr * ed));
        pos = fv_add(pos, fv_mul(up, du * ed));
        pos = fv_add(pos, fv_mul(fwd, df * ed));
        write_pos(idx, pos);
    };
    /* Helper: rotate a HEAD-child bone around HEAD-space axes (left-multiply). */
    auto rot_child = [&](int idx, float pitch_down_deg, float yaw_right_deg, float roll_right_deg) {
        if (idx < 0 || idx >= num) return;
        if (fabsf(pitch_down_deg) < 0.01f && fabsf(yaw_right_deg) < 0.01f && fabsf(roll_right_deg) < 0.01f) return;
        FaceQuat qd = { 0.0f, 0.0f, 0.0f, 1.0f };
        if (fabsf(yaw_right_deg) >= 0.01f)
            qd = fq_mul(qd, fq_axis_angle(up, -yaw_right_deg * kRadian * rh));
        if (fabsf(pitch_down_deg) >= 0.01f)
            qd = fq_mul(qd, fq_axis_angle(right, +pitch_down_deg * kRadian * rh));
        if (fabsf(roll_right_deg) >= 0.01f)
            qd = fq_mul(qd, fq_axis_angle(fwd, -roll_right_deg * kRadian * rh));
        write_rot(idx, fq_norm(fq_mul(qd, read_rot(idx))));
    };

    /* Compute combined expression weights from preset * intensity + manual sliders. */
    const float w = (p.preset != DOD3_FACE_NEUTRAL) ? p.intensity : 0.0f;
    float smile_l = p.smile, smile_r = p.smile;
    float jaw_open = p.mouth_open;
    float brow_in = p.brow;   /* -1 down (angry), +1 up (sad/surprised) */
    float brow_mid = p.brow;
    float brow_out = p.brow;
    float brow_pinch = (p.brow < 0.0f) ? -p.brow : 0.0f;
    float squint = 0.0f;      /* -1 wide open, +1 squinted */
    float cheek_lift = (p.smile > 0.0f) ? p.smile * 0.55f : 0.0f;
    float nose_scrunch = 0.0f;
    float ulip_raise = 0.0f;

    switch (p.preset) {
    case DOD3_FACE_SMILE:
        smile_l += 0.75f * w;
        smile_r += 0.75f * w;
        cheek_lift += 0.65f * w;
        squint += 0.25f * w;
        brow_mid += 0.15f * w;
        break;
    case DOD3_FACE_SMIRK:
        smile_r += 0.90f * w;
        smile_l -= 0.15f * w;
        cheek_lift += 0.40f * w;
        brow_out += 0.45f * w;
        brow_in -= 0.20f * w;
        squint += 0.25f * w;
        break;
    case DOD3_FACE_HAPPY:
        smile_l += 1.0f * w;
        smile_r += 1.0f * w;
        jaw_open += 0.40f * w;
        cheek_lift += 0.90f * w;
        squint += 0.45f * w;
        brow_in += 0.20f * w;
        brow_mid += 0.30f * w;
        brow_out += 0.20f * w;
        break;
    case DOD3_FACE_ANGRY:
        brow_in -= 1.0f * w;
        brow_mid -= 0.75f * w;
        brow_out += 0.15f * w;
        brow_pinch += 0.90f * w;
        squint += 0.55f * w;
        smile_l -= 0.75f * w;
        smile_r -= 0.75f * w;
        nose_scrunch += 0.40f * w;
        break;
    case DOD3_FACE_SAD:
        brow_in += 0.80f * w;
        brow_mid += 0.15f * w;
        brow_out -= 0.75f * w;
        brow_pinch += 0.35f * w;
        smile_l -= 0.80f * w;
        smile_r -= 0.80f * w;
        break;
    case DOD3_FACE_SURPRISED:
        brow_in += 0.95f * w;
        brow_mid += 1.0f * w;
        brow_out += 0.85f * w;
        squint -= 0.85f * w;
        jaw_open += 0.65f * w;
        break;
    case DOD3_FACE_DISGUSTED:
        nose_scrunch += 1.0f * w;
        ulip_raise += 0.85f * w;
        cheek_lift += 0.65f * w;
        brow_in -= 0.80f * w;
        brow_mid -= 0.50f * w;
        brow_pinch += 0.70f * w;
        squint += 0.65f * w;
        smile_l -= 0.55f * w;
        smile_r -= 0.55f * w;
        break;
    case DOD3_FACE_SHOUT:
        jaw_open += 1.0f * w;
        brow_in -= 0.95f * w;
        brow_mid -= 0.65f * w;
        brow_pinch += 0.85f * w;
        squint += 0.35f * w;
        smile_l -= 0.45f * w;
        smile_r -= 0.45f * w;
        ulip_raise += 0.45f * w;
        break;
    case DOD3_FACE_SERENE:
        smile_l += 0.50f * w;
        smile_r += 0.50f * w;
        cheek_lift += 0.30f * w;
        brow_mid += 0.10f * w;
        break;
    default:
        break;
    }

    smile_l = clampf(smile_l, -1.2f, 1.2f);
    smile_r = clampf(smile_r, -1.2f, 1.2f);
    jaw_open = clampf(jaw_open, 0.0f, 1.2f);
    brow_in = clampf(brow_in, -1.2f, 1.2f);
    brow_mid = clampf(brow_mid, -1.2f, 1.2f);
    brow_out = clampf(brow_out, -1.2f, 1.2f);
    brow_pinch = clampf(brow_pinch, 0.0f, 1.2f);
    squint = clampf(squint, -1.0f, 1.0f);
    cheek_lift = clampf(cheek_lift, 0.0f, 1.2f);
    nose_scrunch = clampf(nose_scrunch, 0.0f, 1.2f);
    ulip_raise = clampf(ulip_raise, 0.0f, 1.2f);

    /* 1. Jaw open (cutscenes use 0..15 deg for speech, up to 18 deg for shout) */
    if (jaw_open > 0.001f) rot_child(b.jaw, jaw_open * 16.0f, 0.0f, 0.0f);

    /* 2. Mouth corners & upper lip (calibrated to BG00_10_M0010_E0030_SP ranges) */
    shift_bone(b.l_mouth, -smile_l * 0.045f, smile_l * 0.060f, -smile_l * 0.035f);
    shift_bone(b.r_mouth, +smile_r * 0.045f, smile_r * 0.060f, -smile_r * 0.035f);
    shift_bone(b.l_ulip2, -smile_l * 0.050f, smile_l * 0.055f + ulip_raise * 0.035f, -smile_l * 0.030f);
    shift_bone(b.r_ulip2, +smile_r * 0.050f, smile_r * 0.055f + ulip_raise * 0.035f, -smile_r * 0.030f);
    shift_bone(b.l_ulip1, 0.0f, smile_l * 0.025f + ulip_raise * 0.055f, ulip_raise * 0.030f);
    shift_bone(b.r_ulip1, 0.0f, smile_r * 0.025f + ulip_raise * 0.055f, ulip_raise * 0.030f);
    shift_bone(b.c_ulip, 0.0f, ulip_raise * 0.045f + jaw_open * 0.020f, ulip_raise * 0.035f);
    if (ulip_raise > 0.001f || jaw_open > 0.001f)
        rot_child(b.c_ulip, -(ulip_raise * 12.0f + jaw_open * 6.0f), 0.0f, 0.0f);

    /* 3. Cheeks & Nose (cutscenes: L/R_CHEEK1 dUp up to +0.058, dRight +-0.021) */
    shift_bone(b.l_cheek1, -cheek_lift * 0.020f, cheek_lift * 0.058f, cheek_lift * 0.008f);
    shift_bone(b.r_cheek1, +cheek_lift * 0.020f, cheek_lift * 0.058f, cheek_lift * 0.008f);
    shift_bone(b.l_cheek2, -cheek_lift * 0.012f, cheek_lift * 0.020f, cheek_lift * 0.005f);
    shift_bone(b.r_cheek2, +cheek_lift * 0.012f, cheek_lift * 0.020f, cheek_lift * 0.005f);
    shift_bone(b.l_nose, +nose_scrunch * 0.010f, nose_scrunch * 0.030f, 0.0f);
    shift_bone(b.r_nose, -nose_scrunch * 0.010f, nose_scrunch * 0.030f, 0.0f);

    /* 4. Eyebrows (cutscenes: dUp down to -0.123, dFwd -0.014..-0.035, BROW2 rot ~7 deg) */
    shift_bone(b.l_brow[0], +brow_pinch * 0.030f, brow_in * 0.095f, -brow_pinch * 0.012f);
    shift_bone(b.r_brow[0], -brow_pinch * 0.030f, brow_in * 0.095f, -brow_pinch * 0.012f);
    shift_bone(b.l_brow[1], +brow_pinch * 0.010f, brow_mid * 0.115f, -brow_pinch * 0.014f);
    shift_bone(b.r_brow[1], -brow_pinch * 0.010f, brow_mid * 0.115f, -brow_pinch * 0.014f);
    shift_bone(b.l_brow[2], 0.0f, brow_out * 0.100f, -brow_pinch * 0.020f);
    shift_bone(b.r_brow[2], 0.0f, brow_out * 0.100f, -brow_pinch * 0.020f);

    /* 5. Eyelids (cutscenes: ELID dUp [-0.161,+0.056] + pitch, LLID dUp +0.056) */
    if (fabsf(squint) > 0.001f) {
        if (squint > 0.0f) {
            shift_bone(b.l_elid, 0.0f, -squint * 0.080f, -squint * 0.020f);
            shift_bone(b.r_elid, 0.0f, -squint * 0.080f, -squint * 0.020f);
            rot_child(b.l_elid, +squint * 18.0f, 0.0f, 0.0f);
            rot_child(b.r_elid, +squint * 18.0f, 0.0f, 0.0f);
            shift_bone(b.l_llid, 0.0f, +squint * 0.055f, +squint * 0.025f);
            shift_bone(b.r_llid, 0.0f, +squint * 0.055f, +squint * 0.025f);
        } else {
            const float wide = -squint;
            shift_bone(b.l_elid, 0.0f, +wide * 0.055f, +wide * 0.006f);
            shift_bone(b.r_elid, 0.0f, +wide * 0.055f, +wide * 0.006f);
            rot_child(b.l_elid, -wide * 12.0f, 0.0f, 0.0f);
            rot_child(b.r_elid, -wide * 12.0f, 0.0f, 0.0f);
        }
    }

    /* 6. Eye gaze (cutscenes: up to ~15.5 deg; cap at 16 deg H / 12 deg V) */
    if (fabsf(p.eye_yaw) > 0.001f || fabsf(p.eye_pitch) > 0.001f) {
        const float ey = p.eye_yaw * 16.0f;
        const float ep = -p.eye_pitch * 12.0f; /* +eye_pitch = look up -> negative pitch_down */
        rot_child(b.l_eye, ep, ey, 0.0f);
        rot_child(b.r_eye, ep, ey, 0.0f);
    }

    /* 7. Head turn / pitch / tilt (right-multiply in HEAD-local space) */
    if (fabsf(p.head_yaw) > 0.05f || fabsf(p.head_pitch) > 0.05f || fabsf(p.head_roll) > 0.05f) {
        FaceQuat qh = { 0.0f, 0.0f, 0.0f, 1.0f };
        if (fabsf(p.head_yaw) >= 0.05f)
            qh = fq_mul(qh, fq_axis_angle(up, -p.head_yaw * kRadian * rh));
        if (fabsf(p.head_pitch) >= 0.05f)
            qh = fq_mul(qh, fq_axis_angle(right, -p.head_pitch * kRadian * rh));
        if (fabsf(p.head_roll) >= 0.05f)
            qh = fq_mul(qh, fq_axis_angle(fwd, -p.head_roll * kRadian * rh));
        write_rot(b.head, fq_norm(fq_mul(read_rot(b.head), qh)));
    }
}

using PpuFn = void (*)(ppu_context*);

/* Dynamic UMorphNodeBase::GetActiveMorphs hook (vtable +0x138). */
constexpr int kMaxMorphHooks = 4;
uint32_t s_morph_hook_addr[kMaxMorphHooks];
PpuFn s_morph_hook_orig[kMaxMorphHooks];
int s_morph_hook_count = 0;

template <int N>
void hook_morph_get_active_n(ppu_context* ctx)
{
    const uint32_t node = (uint32_t)ctx->gpr[3];
    const uint32_t out_morphs = (uint32_t)ctx->gpr[4];
    if (dod3_photomode_active() && s_face_active.load(std::memory_order_relaxed) &&
        node && node == s_face_root_morph_node) {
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
    ppu_register_function(fn_addr, kMorphHooks[slot]);
    fprintf(stderr, "[photomode] hooked MorphNode::GetActiveMorphs at 0x%08X (slot %d)\n", fn_addr, slot);
}

/* Dynamic UAnimNode::GetBoneAtoms hook (vtable +0x170). */
constexpr int kMaxAnimTreeHooks = 4;
uint32_t s_animtree_hook_addr[kMaxAnimTreeHooks];
PpuFn s_animtree_hook_orig[kMaxAnimTreeHooks];
int s_animtree_hook_count = 0;

template <int N>
void hook_anim_get_bone_atoms_n(ppu_context* ctx)
{
    const uint32_t node = (uint32_t)ctx->gpr[3];
    const uint32_t atoms_ea = (uint32_t)ctx->gpr[4];
    s_animtree_hook_orig[N](ctx);
    dod3_drain(ctx);
    if (dod3_photomode_active() && s_face_active.load(std::memory_order_relaxed) &&
        node && node == s_face_anim_tree) {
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
    ppu_register_function(fn_addr, kAnimTreeHooks[slot]);
    fprintf(stderr, "[photomode] hooked AnimTree::GetBoneAtoms at 0x%08X (slot %d)\n", fn_addr, slot);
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
            if (mn_data && mn_num > 0 && mn_num <= 64 && readable(mn_data, 4))
                root_morph = vm_read32(mn_data);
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

    uint64_t sig = ((uint64_t)pawn << 32) ^ (uint64_t)mesh ^ ((uint64_t)skel_mesh << 11) ^
                   ((uint64_t)anim_root << 5) ^ ((uint64_t)root_morph << 3);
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
                if (str_ieq(bn, "HEAD")) bones.head = idx;
                else if (str_ieq(bn, "NECK")) bones.neck = idx;
                else if (str_ieq(bn, "JAW")) bones.jaw = idx;
                else if (str_ieq(bn, "l_eye")) bones.l_eye = idx;
                else if (str_ieq(bn, "r_eye")) bones.r_eye = idx;
                else if (str_ieq(bn, "L_ELID")) bones.l_elid = idx;
                else if (str_ieq(bn, "R_ELID")) bones.r_elid = idx;
                else if (str_ieq(bn, "L_LLID")) bones.l_llid = idx;
                else if (str_ieq(bn, "R_LLID")) bones.r_llid = idx;
                else if (str_ieq(bn, "L_BROW1")) bones.l_brow[0] = idx;
                else if (str_ieq(bn, "L_BROW2")) bones.l_brow[1] = idx;
                else if (str_ieq(bn, "L_BROW3")) bones.l_brow[2] = idx;
                else if (str_ieq(bn, "R_BROW1")) bones.r_brow[0] = idx;
                else if (str_ieq(bn, "R_BROW2")) bones.r_brow[1] = idx;
                else if (str_ieq(bn, "R_BROW3")) bones.r_brow[2] = idx;
                else if (str_ieq(bn, "L_MOUTH1")) bones.l_mouth = idx;
                else if (str_ieq(bn, "R_MOUTH1")) bones.r_mouth = idx;
                else if (str_ieq(bn, "C_ULIP1")) bones.c_ulip = idx;
                else if (str_ieq(bn, "L_ULIP1")) bones.l_ulip1 = idx;
                else if (str_ieq(bn, "L_ULIP2")) bones.l_ulip2 = idx;
                else if (str_ieq(bn, "R_ULIP1")) bones.r_ulip1 = idx;
                else if (str_ieq(bn, "R_ULIP2")) bones.r_ulip2 = idx;
                else if (str_ieq(bn, "L_CHEEK1")) bones.l_cheek1 = idx;
                else if (str_ieq(bn, "L_CHEEK2")) bones.l_cheek2 = idx;
                else if (str_ieq(bn, "R_CHEEK1")) bones.r_cheek1 = idx;
                else if (str_ieq(bn, "R_CHEEK2")) bones.r_cheek2 = idx;
                else if (str_ieq(bn, "L_NOSE")) bones.l_nose = idx;
                else if (str_ieq(bn, "R_NOSE")) bones.r_nose = idx;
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
void face_on_enter() { face_scan_catalog(true); }

void face_on_exit()
{
    if (s_face_active.load(std::memory_order_relaxed)) {
        face_clear_state_unlocked();
        s_face_dirty.store(true, std::memory_order_relaxed);
        publish_face_state();
    }
    std::lock_guard<std::mutex> lk(s_face_mu);
    s_face_cmd = FaceCmd{};
}

void face_tick()
{
    face_scan_catalog(false);
    face_apply_cmds();
}

}  // namespace dod3photo

bool dod3_photomode_face_consume_dirty()
{
    return s_face_dirty.exchange(false, std::memory_order_relaxed);
}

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
