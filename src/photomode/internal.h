/* What the photo mode's parts share (src/photomode/). */
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "cpu/eboot.h"
#include "cpu/ppu.h"
#include "photomode/photomode.h"
#include "ppu_vm_page.h"

namespace dod3photo {

constexpr float kRadian = 3.14159265358979f / 180.0f;

/* Common UE3 offsets on EBOOT 1.01. */
constexpr uint32_t kPawnMesh = 0x384;   /* APawn::Mesh (USkeletalMeshComponent*) */
constexpr uint32_t kObjName = 0x2C;     /* UObject::Name (FName: Index + Number) */
constexpr uint32_t kObjClass = 0x34;    /* UObject::Class (UClass*) */

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

inline bool readable(uint32_t a, uint32_t n)
{
    if (!a || a + n < a) return false;
    for (uint32_t p = a >> 16; p <= (a + n - 1) >> 16; p++)
        if (!(__atomic_load_n(&g_ppu_vm_page[p], __ATOMIC_RELAXED) & PPU_VM_PAGE_RD)) return false;
    return true;
}

inline float guest_float(uint32_t ea)
{
    const uint32_t w = vm_read32(ea);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

inline void set_guest_float(uint32_t ea, float f)
{
    uint32_t w;
    memcpy(&w, &f, 4);
    vm_write32(ea, w);
}

inline bool read_fname(uint32_t index, uint32_t number, char* out, size_t out_sz)
{
    if (!out || out_sz < 2) return false;
    out[0] = '\0';
#ifdef DOD3_A_GNAMES
    if (!index || !readable(DOD3_A_GNAMES, 8)) return false;
    const uint32_t data = vm_read32(DOD3_A_GNAMES);
    const uint32_t num = vm_read32(DOD3_A_GNAMES + 4u);
    if (!data || index >= num || !readable(data + index * 4u, 4)) return false;
    const uint32_t entry = vm_read32(data + index * 4u);
    if (!entry || !readable(entry, 12)) return false;
    const bool is_wide = (vm_read32(entry) & 1u) != 0;
    size_t len = 0;
    const size_t max_chars = out_sz - 1;
    if (is_wide) {
        for (size_t i = 0; i < max_chars; i++) {
            const uint32_t ea = entry + 8u + (uint32_t)(i * 2);
            if (!readable(ea, 2)) break;
            const uint16_t ch = vm_read16(ea);
            if (ch == 0) break;
            out[len++] = (ch < 0x80u && ch >= 0x20u) ? (char)ch : '?';
        }
    } else {
        for (size_t i = 0; i < max_chars; i++) {
            const uint32_t ea = entry + 8u + (uint32_t)i;
            if (!readable(ea, 1)) break;
            const uint8_t ch = vm_read8(ea);
            if (ch == 0) break;
            out[len++] = (ch >= 0x20u && ch < 0x7Fu) ? (char)ch : '?';
        }
    }
    out[len] = '\0';
    if (len == 0) return false;
    if (number > 0 && len + 12 < out_sz) snprintf(out + len, out_sz - len, "_%u", number - 1u);
    return true;
#else
    (void)index;
    (void)number;
    return false;
#endif
}

inline bool vtable_opd_readable(uint32_t obj, uint32_t slot, uint32_t* out_code, uint32_t* out_toc)
{
    if (!obj || !readable(obj, 4)) return false;
    const uint32_t vt = vm_read32(obj);
    if (!vt || !readable(vt + slot, 4)) return false;
    const uint32_t opd = vm_read32(vt + slot);
    if (!opd || !readable(opd, 8)) return false;
    const uint32_t code = vm_read32(opd);
    if (!code) return false;
    if (out_code) *out_code = code;
    if (out_toc) *out_toc = vm_read32(opd + 4u);
    return true;
}

inline void read_obj_name(uint32_t obj, char* out, size_t out_sz)
{
    if (!out || out_sz < 2) return;
    out[0] = '\0';
    if (!obj || !readable(obj + kObjName, 8)) return;
    read_fname(vm_read32(obj + kObjName), vm_read32(obj + kObjName + 4u), out, out_sz);
}

inline void read_obj_class_name(uint32_t obj, char* out, size_t out_sz)
{
    if (!out || out_sz < 2) return;
    out[0] = '\0';
    if (!obj || !readable(obj + kObjClass, 4)) return;
    const uint32_t cls = vm_read32(obj + kObjClass);
    read_obj_name(cls, out, out_sz);
}

inline bool str_icontains(const char* hay, const char* needle)
{
    if (!hay || !needle || !*needle) return false;
    const size_t nlen = strlen(needle);
    for (const char* p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == nlen) return true;
    }
    return false;
}

inline bool str_ieq(const char* a, const char* b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a++) != tolower((unsigned char)*b++)) return false;
    }
    return *a == '\0' && *b == '\0';
}

struct GuestCallSavedRegs {
    uint64_t r2, r3, r4, r5, lr, ctr;
    double f1, f2;
    explicit GuestCallSavedRegs(ppu_context* ctx)
        : r2(ctx->gpr[2]), r3(ctx->gpr[3]), r4(ctx->gpr[4]), r5(ctx->gpr[5]), lr(ctx->lr), ctr(ctx->ctr),
          f1(ctx->fpr[1]), f2(ctx->fpr[2])
    {}
    void restore(ppu_context* ctx) const
    {
        ctx->gpr[2] = r2;
        ctx->gpr[3] = r3;
        ctx->gpr[4] = r4;
        ctx->gpr[5] = r5;
        ctx->lr = lr;
        ctx->ctr = ctr;
        ctx->fpr[1] = f1;
        ctx->fpr[2] = f2;
    }
};

/* The parts' comings and goings (photomode.cpp, on the game thread). With
 * `level_gone` the level is gone: the parts forget what they changed rather
 * than put it back on objects that may be freed. */
void postfx_on_exit();
void postfx_tick_autofocus(float pawn_dist);

void pose_init();
void pose_on_enter();
void pose_on_exit(bool level_gone);
void pose_tick();
void pose_on_pawn_changed(uint32_t new_pawn);
void pose_on_player_control();

void face_init();
void face_on_enter();
void face_on_exit(bool level_gone);
void face_tick();

/* DOD3_PHOTOMODE_TEST_FILE's "tab NAME": the panel's tab to show next
 * (photomode_ui.cpp takes it). */
void test_tab(const char* name);
bool take_test_tab(char* out, size_t n);

}  // namespace dod3photo
