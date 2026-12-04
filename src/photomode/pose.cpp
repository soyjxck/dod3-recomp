/* Photomode Pose: player character animation switcher (EBOOT 1.01). */
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "input/freecam.h"
#include "photomode/internal.h"
#include "photomode/photomode.h"
#include "util.h"

extern "C" {
void ps3_indirect_call(ppu_context* ctx);
}

namespace {

using namespace dod3photo;

/* UE3 animation offsets on EBOOT 1.01 (verified from ASqex03GamePawn::func_00932F38 /
 * func_00933C98, USkeletalMeshComponent::FindAnimSequence func_0053DE0C,
 * UAnimSet::FindAnimSequence func_0053DC28, UAnimNodeSequence func_0035D9D4 / func_0035E6B0). */
constexpr uint32_t kPawnAnimBlend = 0x600;            /* ASqex03GamePawn::m_AnimBlend (UAnimNodeBlend*) */
constexpr uint32_t kPawnAnimNodeSeq0 = 0x604;         /* ASqex03GamePawn::m_AnimNodeSeq[0] (UAnimNodeSequence*) */
constexpr uint32_t kPawnAnimNodeSeq1 = 0x608;         /* ASqex03GamePawn::m_AnimNodeSeq[1] (UAnimNodeSequence*) */
constexpr uint32_t kPawnAnimNodeIdx = 0x60C;          /* ASqex03GamePawn::m_AnimNodeIdx (0 or 1) */
constexpr uint32_t kMeshAnimSetsData = 0x2AC;         /* USkeletalMeshComponent::AnimSets.Data */
constexpr uint32_t kMeshAnimSetsNum = 0x2B0;          /* USkeletalMeshComponent::AnimSets.ArrayNum */
constexpr uint32_t kAnimSetSeqsData = 0x4C;           /* UAnimSet::Sequences.Data */
constexpr uint32_t kAnimSetSeqsNum = 0x50;            /* UAnimSet::Sequences.ArrayNum */
constexpr uint32_t kAnimSeqName = 0x3C;               /* UAnimSequence::SequenceName (FName) */
constexpr uint32_t kAnimSeqLength = 0x68;             /* UAnimSequence::SequenceLength (float) */
constexpr uint32_t kAnimNodeSkelComp = 0x3C;          /* UAnimNode::SkelComponent */
constexpr uint32_t kAnimNodeSeqName = 0xB4;           /* UAnimNodeSequence::AnimSeqName (FName) */
constexpr uint32_t kAnimNodeSeqRate = 0xBC;           /* UAnimNodeSequence::Rate (float) */
constexpr uint32_t kAnimNodeSeqFlags = 0xC0;          /* UAnimNodeSequence::bPlaying / bLooping bitfield */
constexpr uint32_t kAnimNodeSeqTime = 0xC4;           /* UAnimNodeSequence::CurrentTime (float) */
constexpr uint32_t kAnimNodeSeqPtr = 0xD0;            /* UAnimNodeSequence::AnimSeq (UAnimSequence*) */
constexpr uint32_t kAnimNodeStopVtable = 0x13C;       /* UAnimNodeSequence::StopAnim() */
constexpr uint32_t kAnimNodeSetAnimVtable = 0x190;    /* UAnimNodeSequence::SetAnim(FName) */
constexpr uint32_t kAnimNodeSetPosVtable = 0x194;     /* UAnimNodeSequence::SetPosition(float, UBOOL) */
constexpr uint32_t kAnimBlendSetTargetVtable = 0x1F0; /* UAnimNodeBlend::SetBlendTarget(float, float) */

struct PoseCmd {
    bool has_select = false;
    int req_select = -1;
    bool has_playing = false;
    bool req_playing = true;
    bool has_looping = false;
    bool req_looping = true;
    bool has_time = false;
    float req_time = 0.0f;
    bool has_speed = false;
    float req_speed = 1.0f;
    bool req_restore = false;
    bool req_refresh = false;
};

struct PoseSavedNodes {
    bool valid = false;
    uint32_t pawn = 0;
    uint32_t mesh = 0;
    uint32_t saved_idx = 0;
    uint32_t seq_fname_idx[2] = {};
    uint32_t seq_fname_num[2] = {};
    float seq_rate[2] = { 1.0f, 1.0f };
    uint32_t seq_flags[2] = {};
    float seq_time[2] = {};
};

std::mutex s_pose_mu;
Dod3PoseCatalog s_pose_catalog{};
Dod3PoseState s_pose_state{};
PoseCmd s_pose_cmd{};
std::atomic<bool> s_pose_active{ false };
std::atomic<bool> s_pose_pending_select{ false };
std::atomic<bool> s_pose_pending_restore{ false };
PoseSavedNodes s_pose_saved{};
uint32_t s_pose_target_fname_idx = 0;
uint32_t s_pose_target_fname_num = 0;
int s_pose_selected_idx = -1;
bool s_pose_playing = true;
bool s_pose_looping = true;
float s_pose_time = 0.0f;
float s_pose_duration = 0.0f;
float s_pose_speed = 1.0f;
bool s_pose_time_dirty = false;
float s_pose_req_time = 0.0f;
uint64_t s_pose_last_tick_us = 0;
uint64_t s_pose_catalog_sig = 0;
char s_pose_cur_name[96] = {};

bool pawn_has_anim_nodes(uint32_t pawn, uint32_t* out_mesh, uint32_t* out_blend, uint32_t* out_seq0, uint32_t* out_seq1)
{
#ifdef DOD3_A_GNAMES
    if (!pawn || !readable(pawn + kPawnMesh, 4) || !readable(pawn + kPawnAnimBlend, 16)) return false;
    const uint32_t mesh = vm_read32(pawn + kPawnMesh);
    const uint32_t blend = vm_read32(pawn + kPawnAnimBlend);
    const uint32_t seq0 = vm_read32(pawn + kPawnAnimNodeSeq0);
    const uint32_t seq1 = vm_read32(pawn + kPawnAnimNodeSeq1);
    if (!mesh || !blend || !seq0 || !seq1) return false;
    if (!readable(mesh, kMeshAnimSetsNum + 4u)) return false;
    if (!readable(blend, 0x44u) || !readable(seq0, 0xDCu) || !readable(seq1, 0xDCu)) return false;
    if (vm_read32(blend + kAnimNodeSkelComp) != mesh) return false;
    if (vm_read32(seq0 + kAnimNodeSkelComp) != mesh) return false;
    if (vm_read32(seq1 + kAnimNodeSkelComp) != mesh) return false;
    if (!vtable_opd_readable(blend, kAnimBlendSetTargetVtable, nullptr, nullptr)) return false;
    if (!vtable_opd_readable(seq0, kAnimNodeStopVtable, nullptr, nullptr)) return false;
    if (!vtable_opd_readable(seq0, kAnimNodeSetAnimVtable, nullptr, nullptr)) return false;
    if (!vtable_opd_readable(seq0, kAnimNodeSetPosVtable, nullptr, nullptr)) return false;
    if (!vtable_opd_readable(seq1, kAnimNodeStopVtable, nullptr, nullptr)) return false;
    if (!vtable_opd_readable(seq1, kAnimNodeSetAnimVtable, nullptr, nullptr)) return false;
    if (!vtable_opd_readable(seq1, kAnimNodeSetPosVtable, nullptr, nullptr)) return false;
    if (out_mesh) *out_mesh = mesh;
    if (out_blend) *out_blend = blend;
    if (out_seq0) *out_seq0 = seq0;
    if (out_seq1) *out_seq1 = seq1;
    return true;
#else
    (void)pawn;
    (void)out_mesh;
    (void)out_blend;
    (void)out_seq0;
    (void)out_seq1;
    return false;
#endif
}

void call_guest_set_anim(ppu_context* ctx, uint32_t node, uint32_t fname_idx, uint32_t fname_num)
{
    uint32_t code = 0, toc = 0;
    if (!vtable_opd_readable(node, kAnimNodeSetAnimVtable, &code, &toc)) return;
    GuestCallSavedRegs saved(ctx);
    ctx->gpr[2] = toc;
    ctx->gpr[3] = node;
    ctx->gpr[4] = ((uint64_t)fname_idx << 32) | (uint64_t)fname_num;
    ctx->ctr = code;
    ps3_indirect_call(ctx);
    dod3_drain(ctx);
    saved.restore(ctx);
}

void call_guest_stop_anim(ppu_context* ctx, uint32_t node)
{
    uint32_t code = 0, toc = 0;
    if (!vtable_opd_readable(node, kAnimNodeStopVtable, &code, &toc)) return;
    GuestCallSavedRegs saved(ctx);
    ctx->gpr[2] = toc;
    ctx->gpr[3] = node;
    ctx->ctr = code;
    ps3_indirect_call(ctx);
    dod3_drain(ctx);
    saved.restore(ctx);
}

void call_guest_set_position(ppu_context* ctx, uint32_t node, float seconds, uint32_t fire_notifies)
{
    uint32_t code = 0, toc = 0;
    if (!vtable_opd_readable(node, kAnimNodeSetPosVtable, &code, &toc)) return;
    GuestCallSavedRegs saved(ctx);
    ctx->gpr[2] = toc;
    ctx->gpr[3] = node;
    ctx->fpr[1] = (double)seconds;
    ctx->gpr[5] = fire_notifies;
    ctx->ctr = code;
    ps3_indirect_call(ctx);
    dod3_drain(ctx);
    saved.restore(ctx);
}

void call_guest_set_blend_target(ppu_context* ctx, uint32_t blend, float target, float blend_time)
{
    uint32_t code = 0, toc = 0;
    if (!vtable_opd_readable(blend, kAnimBlendSetTargetVtable, &code, &toc)) return;
    GuestCallSavedRegs saved(ctx);
    ctx->gpr[2] = toc;
    ctx->gpr[3] = blend;
    ctx->fpr[1] = (double)target;
    ctx->fpr[2] = (double)blend_time;
    ctx->ctr = code;
    ps3_indirect_call(ctx);
    dod3_drain(ctx);
    saved.restore(ctx);
}

void publish_pose_state()
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
#ifdef DOD3_A_GNAMES
    s_pose_state.supported = true;
#else
    s_pose_state.supported = false;
#endif
    s_pose_state.available = s_pose_catalog.available;
    s_pose_state.active = s_pose_active.load(std::memory_order_relaxed);
    s_pose_state.playing = s_pose_playing;
    s_pose_state.looping = s_pose_looping;
    s_pose_state.selected_index = s_pose_selected_idx;
    s_pose_state.time = s_pose_time;
    s_pose_state.duration = s_pose_duration;
    s_pose_state.speed = s_pose_speed;
    snprintf(s_pose_state.current_name, sizeof(s_pose_state.current_name), "%s", s_pose_cur_name);
    s_pose_state.catalog_generation = s_pose_catalog.generation;
}

void pose_clear_state_unlocked()
{
    s_pose_active.store(false, std::memory_order_relaxed);
    s_pose_pending_select.store(false, std::memory_order_relaxed);
    s_pose_pending_restore.store(false, std::memory_order_relaxed);
    s_pose_saved = PoseSavedNodes{};
    s_pose_selected_idx = -1;
    s_pose_time = 0.0f;
    s_pose_duration = 0.0f;
    s_pose_time_dirty = false;
    s_pose_cur_name[0] = '\0';
}

void pose_scan_catalog(bool force)
{
#ifdef DOD3_A_GNAMES
    const uint32_t pawn = dod3_freecam_current_pawn();
    uint32_t mesh = 0, blend = 0, seq0 = 0, seq1 = 0;
    if (!pawn_has_anim_nodes(pawn, &mesh, &blend, &seq0, &seq1)) {
        if (s_pose_catalog_sig != 0 || force) {
            s_pose_catalog_sig = 0;
            pose_clear_state_unlocked();
            {
                std::lock_guard<std::mutex> lk(s_pose_mu);
                s_pose_catalog.available = false;
                s_pose_catalog.sets.clear();
                s_pose_catalog.anims.clear();
                s_pose_catalog.generation++;
            }
            publish_pose_state();
        }
        return;
    }

    /* Track currently active animation name even when Pose is not active. */
    if (!s_pose_active.load(std::memory_order_relaxed)) {
        const uint32_t cur_idx = vm_read32(pawn + kPawnAnimNodeIdx) & 1u;
        const uint32_t cur_node = cur_idx ? seq1 : seq0;
        const uint32_t fn_i = vm_read32(cur_node + kAnimNodeSeqName);
        const uint32_t fn_n = vm_read32(cur_node + kAnimNodeSeqName + 4u);
        if (!read_fname(fn_i, fn_n, s_pose_cur_name, sizeof(s_pose_cur_name))) s_pose_cur_name[0] = '\0';
    }

    const uint32_t sets_data = vm_read32(mesh + kMeshAnimSetsData);
    const int32_t raw_sets_num = (int32_t)vm_read32(mesh + kMeshAnimSetsNum);
    const uint32_t sets_num = (raw_sets_num > 0 && raw_sets_num <= 64) ? (uint32_t)raw_sets_num : 0u;

    uint64_t sig = ((uint64_t)pawn << 32) ^ (uint64_t)mesh ^ ((uint64_t)sets_data << 13) ^ ((uint64_t)sets_num << 7);
    if (sets_data && sets_num > 0 && readable(sets_data, sets_num * 4u)) {
        for (uint32_t i = 0; i < sets_num; i++) {
            const uint32_t set_ea = vm_read32(sets_data + i * 4u);
            sig = sig * 1315423911ull ^ (uint64_t)set_ea;
            if (set_ea && readable(set_ea + kAnimSetSeqsData, 8))
                sig ^= (uint64_t)vm_read32(set_ea + kAnimSetSeqsNum) * (i + 17u);
        }
    }
    if (!sig) sig = 1;
    if (!force && sig == s_pose_catalog_sig) {
        publish_pose_state();
        return;
    }

    /* If pawn or mesh changed while Pose was active, drop stale saved pointers safely. */
    if (s_pose_saved.valid && (s_pose_saved.pawn != pawn || s_pose_saved.mesh != mesh)) { pose_clear_state_unlocked(); }

    s_pose_catalog_sig = sig;
    std::vector<std::string> sets;
    std::vector<Dod3PoseAnimEntry> anims;
    std::unordered_set<uint64_t> seen;

    if (sets_data && sets_num > 0 && readable(sets_data, sets_num * 4u)) {
        /* Walk highest-priority AnimSet first so duplicate FNames keep the one
         * USkeletalMeshComponent::FindAnimSequence will actually resolve. */
        sets.reserve(sets_num);
        for (int32_t si = (int32_t)sets_num - 1; si >= 0; si--) {
            const uint32_t set_ea = vm_read32(sets_data + (uint32_t)si * 4u);
            if (!set_ea || !readable(set_ea, kAnimSetSeqsNum + 4u)) continue;
            char set_name[96] = {};
            if (!read_fname(vm_read32(set_ea + kObjName), vm_read32(set_ea + kObjName + 4u), set_name,
                            sizeof(set_name))) {
                snprintf(set_name, sizeof(set_name), "AnimSet_%d", si);
            }
            const int set_idx = (int)sets.size();
            sets.emplace_back(set_name);

            const uint32_t seqs_data = vm_read32(set_ea + kAnimSetSeqsData);
            const int32_t raw_seqs_num = (int32_t)vm_read32(set_ea + kAnimSetSeqsNum);
            if (!seqs_data || raw_seqs_num <= 0 || raw_seqs_num > 2048) continue;
            const uint32_t seqs_num = (uint32_t)raw_seqs_num;
            if (!readable(seqs_data, seqs_num * 4u)) continue;

            for (uint32_t j = 0; j < seqs_num && anims.size() < 4096; j++) {
                const uint32_t seq_ea = vm_read32(seqs_data + j * 4u);
                if (!seq_ea || !readable(seq_ea, kAnimSeqLength + 4u)) continue;
                const uint32_t fn_idx = vm_read32(seq_ea + kAnimSeqName);
                const uint32_t fn_num = vm_read32(seq_ea + kAnimSeqName + 4u);
                if (!fn_idx) continue;
                const uint64_t key = ((uint64_t)fn_idx << 32) | (uint64_t)fn_num;
                if (!seen.insert(key).second) continue;

                Dod3PoseAnimEntry e{};
                if (!read_fname(fn_idx, fn_num, e.name, sizeof(e.name))) continue;
                const float dur = guest_float(seq_ea + kAnimSeqLength);
                e.fname_index = fn_idx;
                e.fname_number = fn_num;
                e.duration = (isfinite(dur) && dur >= 0.0f && dur < 3600.0f) ? dur : 0.0f;
                e.set_index = set_idx;
                anims.push_back(e);
            }
        }
    }

    std::sort(anims.begin(), anims.end(), [](const Dod3PoseAnimEntry& a, const Dod3PoseAnimEntry& b) {
        const char* p = a.name;
        const char* q = b.name;
        while (*p && *q) {
            const int ca = tolower((unsigned char)*p++);
            const int cb = tolower((unsigned char)*q++);
            if (ca != cb) return ca < cb;
        }
        return tolower((unsigned char)*p) < tolower((unsigned char)*q);
    });

    /* Re-match selected_index if Pose is currently active. */
    if (s_pose_active.load(std::memory_order_relaxed)) {
        s_pose_selected_idx = -1;
        for (int i = 0; i < (int)anims.size(); i++) {
            if (anims[i].fname_index == s_pose_target_fname_idx && anims[i].fname_number == s_pose_target_fname_num) {
                s_pose_selected_idx = i;
                break;
            }
        }
    }

    {
        std::lock_guard<std::mutex> lk(s_pose_mu);
        s_pose_catalog.available = !anims.empty();
        s_pose_catalog.sets = std::move(sets);
        s_pose_catalog.anims = std::move(anims);
        s_pose_catalog.generation++;
    }
    publish_pose_state();
#else
    (void)force;
#endif
}

void pose_apply_cmds()
{
    PoseCmd cmd{};
    {
        std::lock_guard<std::mutex> lk(s_pose_mu);
        cmd = s_pose_cmd;
        s_pose_cmd = PoseCmd{};
    }
    if (cmd.req_refresh) pose_scan_catalog(true);
    if (cmd.req_restore) {
        if (s_pose_active.load(std::memory_order_relaxed) || s_pose_pending_select.load(std::memory_order_relaxed)) {
            s_pose_pending_select.store(false, std::memory_order_relaxed);
            s_pose_pending_restore.store(true, std::memory_order_relaxed);
        }
        return;
    }
    if (cmd.has_looping) s_pose_looping = cmd.req_looping;
    if (cmd.has_speed) s_pose_speed = clampf(cmd.req_speed, 0.05f, 2.0f);
    if (cmd.has_playing) {
        s_pose_playing = cmd.req_playing;
        if (s_pose_playing && s_pose_duration > 0.0001f && s_pose_time >= s_pose_duration - 0.001f) {
            s_pose_req_time = 0.0f;
            s_pose_time_dirty = true;
        }
        s_pose_last_tick_us = dod3_now_us();
    }
    if (cmd.has_time) {
        s_pose_req_time = clampf(cmd.req_time, 0.0f, s_pose_duration > 0.0f ? s_pose_duration : 0.0f);
        s_pose_time_dirty = true;
    }
    if (cmd.has_select) {
        Dod3PoseAnimEntry chosen{};
        bool ok = false;
        {
            std::lock_guard<std::mutex> lk(s_pose_mu);
            if (cmd.req_select >= 0 && cmd.req_select < (int)s_pose_catalog.anims.size()) {
                chosen = s_pose_catalog.anims[cmd.req_select];
                ok = true;
            }
        }
        if (ok) {
            /* Disable Player Control so game AI/input doesn't fight the selected pose. */
            if (dod3_freecam_player_control()) dod3_freecam_set_player_control(false);
            s_pose_selected_idx = cmd.req_select;
            s_pose_target_fname_idx = chosen.fname_index;
            s_pose_target_fname_num = chosen.fname_number;
            s_pose_duration = chosen.duration;
            s_pose_time = 0.0f;
            s_pose_time_dirty = false;
            snprintf(s_pose_cur_name, sizeof(s_pose_cur_name), "%s", chosen.name);
            s_pose_pending_restore.store(false, std::memory_order_relaxed);
            s_pose_pending_select.store(true, std::memory_order_relaxed);
            s_pose_last_tick_us = dod3_now_us();
        }
    }
}

}  // namespace

namespace dod3photo {

void pose_init() { publish_pose_state(); }
void pose_on_enter() { pose_scan_catalog(true); }

void pose_on_exit(bool level_gone)
{
    if (level_gone) {
        /* the pawn and its animation nodes went with the level: nothing to put back */
        pose_clear_state_unlocked();
        s_pose_catalog_sig = 0;
        publish_pose_state();
    } else if (s_pose_active.load(std::memory_order_relaxed) || s_pose_pending_select.load(std::memory_order_relaxed)) {
        s_pose_pending_select.store(false, std::memory_order_relaxed);
        s_pose_pending_restore.store(true, std::memory_order_relaxed);   /* at the mesh's next Tick */
    }
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd = PoseCmd{};
}

void pose_tick()
{
    pose_scan_catalog(false);
    pose_apply_cmds();
}

void pose_on_pawn_changed(uint32_t new_pawn)
{
    if (s_pose_pending_restore.load(std::memory_order_relaxed) && s_pose_saved.pawn != new_pawn) {
        pose_clear_state_unlocked();
        publish_pose_state();
    }
}

void pose_on_player_control()
{
    if (s_pose_active.load(std::memory_order_relaxed) || s_pose_pending_select.load(std::memory_order_relaxed)) {
        s_pose_pending_select.store(false, std::memory_order_relaxed);
        s_pose_pending_restore.store(true, std::memory_order_relaxed);
    }
}

}  // namespace dod3photo

bool dod3_photomode_pose_busy()
{
    return s_pose_pending_restore.load(std::memory_order_relaxed) || s_pose_active.load(std::memory_order_relaxed) ||
           s_pose_pending_select.load(std::memory_order_relaxed);
}

bool dod3_photomode_pose_holding_pawn()
{
    if (!dod3_photomode_active() || dod3_freecam_player_control()) return false;
    return s_pose_active.load(std::memory_order_relaxed) || s_pose_pending_select.load(std::memory_order_relaxed);
}

bool dod3_photomode_pose_on_skel_tick(ppu_context* ctx, uint32_t mesh, void (*orig_tick)(ppu_context*))
{
    const bool pose_busy = s_pose_pending_restore.load(std::memory_order_relaxed) ||
                           s_pose_active.load(std::memory_order_relaxed) ||
                           s_pose_pending_select.load(std::memory_order_relaxed);
    if (!pose_busy) return false;

    const uint32_t pawn = dod3_freecam_current_pawn();
    uint32_t cur_mesh = 0, blend = 0, seq0 = 0, seq1 = 0;
    const bool nodes_ok = pawn_has_anim_nodes(pawn, &cur_mesh, &blend, &seq0, &seq1) && (cur_mesh == mesh);
    const bool frozen = dod3_freecam_frozen();

    if (s_pose_pending_restore.load(std::memory_order_relaxed)) {
        s_pose_pending_restore.store(false, std::memory_order_relaxed);
        if (nodes_ok && s_pose_saved.valid && s_pose_saved.pawn == pawn && s_pose_saved.mesh == mesh) {
            const uint32_t seqs[2] = { seq0, seq1 };
            for (int i = 0; i < 2; i++) {
                if (s_pose_saved.seq_fname_idx[i])
                    call_guest_set_anim(ctx, seqs[i], s_pose_saved.seq_fname_idx[i], s_pose_saved.seq_fname_num[i]);
                set_guest_float(seqs[i] + kAnimNodeSeqRate, s_pose_saved.seq_rate[i]);
                vm_write32(seqs[i] + kAnimNodeSeqFlags, s_pose_saved.seq_flags[i]);
                call_guest_set_position(ctx, seqs[i], s_pose_saved.seq_time[i], 0);
            }
            vm_write32(pawn + kPawnAnimNodeIdx, s_pose_saved.saved_idx);
            call_guest_set_blend_target(ctx, blend, (float)s_pose_saved.saved_idx, 0.0f);
            fprintf(stderr, "[photomode] pose restored to game animation\n");
        }
        pose_clear_state_unlocked();
        publish_pose_state();
        /* Tick once with 0 dt if frozen so the restored pose renders immediately. */
        const double saved_dt = ctx->fpr[1];
        if (frozen) ctx->fpr[1] = 0.0;
        orig_tick(ctx);
        dod3_drain(ctx);
        ctx->fpr[1] = saved_dt;
        return true;
    }

    if (!nodes_ok) {
        pose_clear_state_unlocked();
        publish_pose_state();
        if (!frozen) {
            orig_tick(ctx);
            dod3_drain(ctx);
        }
        return true;
    }

    /* Snapshot the game's original animation nodes the first time Pose activates. */
    if (!s_pose_saved.valid) {
        s_pose_saved.valid = true;
        s_pose_saved.pawn = pawn;
        s_pose_saved.mesh = mesh;
        s_pose_saved.saved_idx = vm_read32(pawn + kPawnAnimNodeIdx) & 1u;
        const uint32_t seqs[2] = { seq0, seq1 };
        for (int i = 0; i < 2; i++) {
            s_pose_saved.seq_fname_idx[i] = vm_read32(seqs[i] + kAnimNodeSeqName);
            s_pose_saved.seq_fname_num[i] = vm_read32(seqs[i] + kAnimNodeSeqName + 4u);
            s_pose_saved.seq_rate[i] = guest_float(seqs[i] + kAnimNodeSeqRate);
            s_pose_saved.seq_flags[i] = vm_read32(seqs[i] + kAnimNodeSeqFlags);
            s_pose_saved.seq_time[i] = guest_float(seqs[i] + kAnimNodeSeqTime);
        }
    }

    const uint32_t active_idx = vm_read32(pawn + kPawnAnimNodeIdx) & 1u;
    const uint32_t active_node = active_idx ? seq1 : seq0;
    const uint32_t other_node = active_idx ? seq0 : seq1;
    const uint64_t now = dod3_now_us();

    if (s_pose_pending_select.load(std::memory_order_relaxed)) {
        s_pose_pending_select.store(false, std::memory_order_relaxed);
        call_guest_stop_anim(ctx, other_node);
        call_guest_set_blend_target(ctx, blend, (float)active_idx, 0.0f);
        call_guest_set_anim(ctx, active_node, s_pose_target_fname_idx, s_pose_target_fname_num);
        call_guest_stop_anim(ctx, active_node);
        const uint32_t seq_ptr = vm_read32(active_node + kAnimNodeSeqPtr);
        if (seq_ptr && readable(seq_ptr + kAnimSeqLength, 4)) {
            const float len = guest_float(seq_ptr + kAnimSeqLength);
            if (isfinite(len) && len >= 0.0f && len < 3600.0f) s_pose_duration = len;
        }
        s_pose_time = 0.0f;
        s_pose_time_dirty = false;
        call_guest_set_position(ctx, active_node, 0.0f, 0);
        s_pose_active.store(true, std::memory_order_relaxed);
        s_pose_last_tick_us = now;
        fprintf(stderr, "[photomode] pose playing '%s' (%.2fs)\n", s_pose_cur_name, (double)s_pose_duration);
    } else if (s_pose_active.load(std::memory_order_relaxed)) {
        float dt = s_pose_last_tick_us ? (float)(now - s_pose_last_tick_us) / 1e6f : 0.0f;
        s_pose_last_tick_us = now;
        if (dt < 0.0f) dt = 0.0f;
        if (dt > 0.1f) dt = 0.1f;

        if (s_pose_time_dirty) {
            s_pose_time = clampf(s_pose_req_time, 0.0f, s_pose_duration > 0.0f ? s_pose_duration : 0.0f);
            s_pose_time_dirty = false;
        } else if (s_pose_playing && s_pose_duration > 0.0001f) {
            s_pose_time += dt * s_pose_speed;
            if (s_pose_looping) {
                s_pose_time = fmodf(s_pose_time, s_pose_duration);
                if (s_pose_time < 0.0f) s_pose_time += s_pose_duration;
            } else if (s_pose_time >= s_pose_duration) {
                s_pose_time = s_pose_duration;
                s_pose_playing = false;
            }
        }
        call_guest_set_blend_target(ctx, blend, (float)active_idx, 0.0f);
        call_guest_stop_anim(ctx, active_node);
        call_guest_set_position(ctx, active_node, s_pose_time, 0);
    }

    publish_pose_state();
    orig_tick(ctx);
    dod3_drain(ctx);
    return true;
}

bool dod3_photomode_get_pose_state(Dod3PoseState* out)
{
    if (!out) return false;
    std::lock_guard<std::mutex> lk(s_pose_mu);
    *out = s_pose_state;
    return true;
}

bool dod3_photomode_get_pose_catalog(Dod3PoseCatalog* out, uint32_t known_generation)
{
    if (!out) return false;
    std::lock_guard<std::mutex> lk(s_pose_mu);
    if (s_pose_catalog.generation == known_generation) return false;
    *out = s_pose_catalog;
    return true;
}

void dod3_photomode_pose_select(int anim_index)
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.has_select = true;
    s_pose_cmd.req_select = anim_index;
}

void dod3_photomode_pose_set_playing(bool playing)
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.has_playing = true;
    s_pose_cmd.req_playing = playing;
}

void dod3_photomode_pose_set_looping(bool looping)
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.has_looping = true;
    s_pose_cmd.req_looping = looping;
}

void dod3_photomode_pose_set_time(float seconds)
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.has_time = true;
    s_pose_cmd.req_time = seconds;
}

void dod3_photomode_pose_set_speed(float speed)
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.has_speed = true;
    s_pose_cmd.req_speed = speed;
}

void dod3_photomode_pose_restore()
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.req_restore = true;
}

void dod3_photomode_pose_refresh()
{
    std::lock_guard<std::mutex> lk(s_pose_mu);
    s_pose_cmd.req_refresh = true;
}
