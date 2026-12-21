#include "generated/default/enchantedarmsrecomp_init.h"
#include <rex/hook.h>
#include <bit>
#include <cstring>

#if defined(_WIN32)
namespace {
// Only regular virtual RAM. Keep physical aliases, guarded device ranges,
// small operations and overlapping copies on the guest implementation.
constexpr bool BulkRam(uint32_t address, uint32_t size) {
  return size >= 256 && address >= 0x10000 && address < 0x80000000u &&
         size <= 0x80000000u - address;
}
static_assert(BulkRam(0x40000000, 4096) && !BulkRam(0x7ffffff0, 4096) &&
              !BulkRam(0xa0000000, 4096) && !BulkRam(0x10000, 0xffffffff));
}  // namespace

REX_HOOK_RAW(sub_826120B0) {
  const auto dst = ctx.r3.u32, src = ctx.r4.u32, size = ctx.r5.u32;
  if (BulkRam(dst, size) && BulkRam(src, size) &&
      (dst + size <= src || src + size <= dst)) {
    REX_STORE_U64(ctx.r1.u32 - 8, ctx.r3.u64);
    std::memcpy(REX_RAW_ADDR(dst), REX_RAW_ADDR(src), size);
    return;
  }
  __imp__sub_826120B0(ctx, base);
}

REX_HOOK_RAW(sub_82612580) {
  const auto dst = ctx.r3.u32, size = ctx.r5.u32;
  if (BulkRam(dst, size)) {
    std::memset(REX_RAW_ADDR(dst), ctx.r4.u32 & 255, size);
    return;
  }
  __imp__sub_82612580(ctx, base);
}
#endif

// Exact translation of 0x821867B8..0x821867D4. ReXGlue 0.10.0 recognizes
// the function-pointer table as a switch but emits case 0 against the loaded
// absolute address. Preserve the guest's register writes and indirect tail call.
// default.xex SHA256: 79e95ea830119123c2fd9c7b08fb890c4cf40cc6b8422b3568a820b6b3779f22
REX_HOOK_RAW(sub_821867B8) {
  ctx.r10.u64 = REX_LOAD_U8(ctx.r3.u32 + 224);
  ctx.r11.s64 = -2106392576;
  ctx.r10.s64 = ctx.r10.s8;
  ctx.r11.s64 += -28868;
  ctx.r10.u64 = std::rotl(ctx.r10.u32, 2) & 0xFFFFFFFCu;
  ctx.r11.u64 = REX_LOAD_U32(ctx.r10.u32 + ctx.r11.u32);
  ctx.ctr.u64 = ctx.r11.u64;
  static thread_local uint32_t previous = 0;
  static thread_local unsigned changes = 0;
  if (previous != ctx.ctr.u32 && changes < 128) {
    REXLOG_INFO("Scene dispatch: table=82728F3C, index={}, target={:08X}",
                ctx.r10.u32 / 4, ctx.ctr.u32);
    previous = ctx.ctr.u32;
    ++changes;
  }
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// 0x82127130 passes the map triple and entrance in r4..r7. Flush before
// dispatch so a crash during a transition leaves a useful last location.
REX_HOOK_RAW(sub_820EEF00) {
  REXLOG_INFO("EA map request: map={}/{}/{}, entrance={}, caller={:08X}", ctx.r4.s32,
              ctx.r5.s32, ctx.r6.s32, ctx.r7.s32, ctx.lr);
  rex::FlushLogging();
  __imp__sub_820EEF00(ctx, base);
}

// A special attack can reach the delayed battle callback after its target
// was cleared. 8218DAB8 dereferences it unconditionally. Consume the stale
// request just as the normal epilogue at 8218DCA4 does, without decrementing
// a missing owner's counter or spawning effects with an invalid target.
REX_HOOK_RAW(sub_8218DA88) {
  const uint32_t action = ctx.r3.u32;
  const uint32_t target = REX_LOAD_U32(action + 0x3ecc);
  if (!target || !REX_LOAD_U32(target + 0x124)) {
    REX_STORE_U32(action + 0x3ecc, 0);
    REX_STORE_U32(action + 0x3ed0, 0);
    static thread_local unsigned logged = 0;
    if (logged++ < 8)
      REXLOG_WARN("EA skipped expired battle callback: target_missing={}, caller={:08X}",
                  !target, ctx.lr);
    return;
  }
  __imp__sub_8218DA88(ctx, base);
}

// Only the character-variant loader uses this hook. Its two inputs are exact
// integer conversions. Leave every multi-palette shader coordinate untouched.
void EACharacterPalette(PPCRegister& index, PPCRegister& divisor) {
  if (index.f64 == 0.0 && divisor.f64 == 0.0) {
    divisor.f64 = 1.0;
    static thread_local bool reported = false;
    if (!reported) {
      reported = true;
      REXLOG_INFO("EA character palette: normalized single-entry variant");
    }
  }
}
