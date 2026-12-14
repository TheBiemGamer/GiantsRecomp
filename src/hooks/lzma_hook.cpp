// sub_822BBA60 is LzmaDec_DecodeReal from the LZMA SDK 9.20; level loads spend most worker CPU in it.
// The port keeps the guest's big-endian model and state byte for byte (native_decompress_check verifies).

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(native_decompress, true, "Game",
                    "Faster loading: unpacks the game's data with native PC code instead of the "
                    "recompiled game code. The result is the same.");
REXCVAR_DEFINE_BOOL(native_decompress_check, false, "Game",
                    "For testing: runs both the native and the game's own decoder and logs any "
                    "difference. Slower loading.");

REX_EXTERN(__imp__sub_822BBA60);

namespace {

constexpr uint32_t kNumBitModelTotalBits = 11;
constexpr uint32_t kBitModelTotal = 1u << kNumBitModelTotalBits;
constexpr uint32_t kNumMoveBits = 5;
constexpr uint32_t kTopValue = 1u << 24;

constexpr uint32_t kNumPosBitsMax = 4;
constexpr uint32_t kNumPosStatesMax = 1u << kNumPosBitsMax;
constexpr uint32_t kLenNumLowBits = 3, kLenNumLowSymbols = 1u << kLenNumLowBits;
constexpr uint32_t kLenNumMidBits = 3, kLenNumMidSymbols = 1u << kLenNumMidBits;
constexpr uint32_t kLenNumHighBits = 8, kLenNumHighSymbols = 1u << kLenNumHighBits;
constexpr uint32_t LenChoice = 0, LenChoice2 = LenChoice + 1, LenLow = LenChoice2 + 1;
constexpr uint32_t LenMid = LenLow + (kNumPosStatesMax << kLenNumLowBits);
constexpr uint32_t LenHigh = LenMid + (kNumPosStatesMax << kLenNumMidBits);
constexpr uint32_t kNumLenProbs = LenHigh + kLenNumHighSymbols;
constexpr uint32_t kNumStates = 12, kNumLitStates = 7;
constexpr uint32_t kStartPosModelIndex = 4, kEndPosModelIndex = 14;
constexpr uint32_t kNumFullDistances = 1u << (kEndPosModelIndex >> 1);
constexpr uint32_t kNumPosSlotBits = 6, kNumLenToPosStates = 4;
constexpr uint32_t kNumAlignBits = 4, kAlignTableSize = 1u << kNumAlignBits;
constexpr uint32_t kMatchMinLen = 2;
constexpr uint32_t kMatchSpecLenStart = kMatchMinLen + kLenNumLowSymbols + kLenNumMidSymbols + kLenNumHighSymbols;

constexpr uint32_t IsMatch = 0, IsRep = IsMatch + (kNumStates << kNumPosBitsMax);
constexpr uint32_t IsRepG0 = IsRep + kNumStates, IsRepG1 = IsRepG0 + kNumStates;
constexpr uint32_t IsRepG2 = IsRepG1 + kNumStates, IsRep0Long = IsRepG2 + kNumStates;
constexpr uint32_t PosSlot = IsRep0Long + (kNumStates << kNumPosBitsMax);
constexpr uint32_t SpecPos = PosSlot + (kNumLenToPosStates << kNumPosSlotBits);
constexpr uint32_t Align = SpecPos + kNumFullDistances - kEndPosModelIndex;
constexpr uint32_t LenCoder = Align + kAlignTableSize, RepLenCoder = LenCoder + kNumLenProbs;
constexpr uint32_t Literal = RepLenCoder + kNumLenProbs;
static_assert(Literal == 1846, "LZMA SDK 9.20 model layout");

// CLzmaDec field offsets (all big-endian uint32 in guest memory).
enum : uint32_t {
  kLc = 0, kLp = 4, kPb = 8, kProbs = 16, kDic = 20, kBuf = 24, kRange = 28, kCode = 32,
  kDicPos = 36, kDicBufSize = 40, kProcessedPos = 44, kCheckDicSize = 48, kState = 52,
  kReps = 56, kRemainLen = 72, kStructSize = 76,
};

inline uint32_t Ld32(const uint8_t* p) { return __builtin_bswap32(*reinterpret_cast<const uint32_t*>(p)); }
inline void St32(uint8_t* p, uint32_t v) { *reinterpret_cast<uint32_t*>(p) = __builtin_bswap32(v); }

struct Prob {
  uint16_t raw;
  uint32_t get() const { return __builtin_bswap16(raw); }
  void set(uint32_t v) { raw = __builtin_bswap16(static_cast<uint16_t>(v)); }
};

// LzmaDec_DecodeReal, LZMA SDK 9.20 (public domain). Returns 0 (SZ_OK) or 1 (SZ_ERROR_DATA).
uint32_t DecodeReal(uint8_t* base, uint32_t p_addr, uint32_t limit, uint32_t buf_limit) {
  uint8_t* p = base + p_addr;
  Prob* probs = reinterpret_cast<Prob*>(base + Ld32(p + kProbs));
  uint32_t state = Ld32(p + kState);
  uint32_t rep0 = Ld32(p + kReps), rep1 = Ld32(p + kReps + 4), rep2 = Ld32(p + kReps + 8),
           rep3 = Ld32(p + kReps + 12);
  const uint32_t pbMask = (1u << Ld32(p + kPb)) - 1;
  const uint32_t lpMask = (1u << Ld32(p + kLp)) - 1;
  const uint32_t lc = Ld32(p + kLc);
  uint8_t* dic = base + Ld32(p + kDic);
  const uint32_t dicBufSize = Ld32(p + kDicBufSize);
  uint32_t dicPos = Ld32(p + kDicPos);
  uint32_t processedPos = Ld32(p + kProcessedPos);
  const uint32_t checkDicSize = Ld32(p + kCheckDicSize);
  uint32_t len = 0;
  const uint32_t buf_start = Ld32(p + kBuf);
  const uint8_t* buf = base + buf_start;
  const uint8_t* bufLimit = base + buf_limit;
  uint32_t range = Ld32(p + kRange);
  uint32_t code = Ld32(p + kCode);

#define NORMALIZE \
  if (range < kTopValue) { range <<= 8; code = (code << 8) | (*buf++); }
#define IF_BIT_0(pr) \
  ttt = (pr)->get(); NORMALIZE; bound = (range >> kNumBitModelTotalBits) * ttt; if (code < bound)
#define UPDATE_0(pr) range = bound; (pr)->set(ttt + ((kBitModelTotal - ttt) >> kNumMoveBits));
#define UPDATE_1(pr) range -= bound; code -= bound; (pr)->set(ttt - (ttt >> kNumMoveBits));
#define GET_BIT2(pr, i, A0, A1) IF_BIT_0(pr) { UPDATE_0(pr); i = (i + i); A0; } else { UPDATE_1(pr); i = (i + i) + 1; A1; }
#define GET_BIT(pr, i) GET_BIT2(pr, i, ;, ;)
#define TREE_GET_BIT(pr, i) { GET_BIT((pr) + i, i); }
#define TREE_DECODE(pr, lim, i) { i = 1; do { TREE_GET_BIT(pr, i); } while (i < lim); i -= lim; }
#define TREE_6_DECODE(pr, i) \
  { i = 1; TREE_GET_BIT(pr, i); TREE_GET_BIT(pr, i); TREE_GET_BIT(pr, i); \
    TREE_GET_BIT(pr, i); TREE_GET_BIT(pr, i); TREE_GET_BIT(pr, i); i -= 0x40; }

  do {
    Prob* prob;
    uint32_t bound;
    uint32_t ttt;
    uint32_t posState = processedPos & pbMask;

    prob = probs + IsMatch + (state << kNumPosBitsMax) + posState;
    IF_BIT_0(prob) {
      uint32_t symbol;
      UPDATE_0(prob);
      prob = probs + Literal;
      if (checkDicSize != 0 || processedPos != 0)
        prob += (0x300 * (((processedPos & lpMask) << lc) +
                          (dic[(dicPos == 0 ? dicBufSize : dicPos) - 1] >> (8 - lc))));

      if (state < kNumLitStates) {
        state -= (state < 4) ? state : 3;
        symbol = 1;
        do { GET_BIT(prob + symbol, symbol) } while (symbol < 0x100);
      } else {
        uint32_t matchByte = dic[(dicPos - rep0) + ((dicPos < rep0) ? dicBufSize : 0)];
        uint32_t offs = 0x100;
        state -= (state < 10) ? 3 : 6;
        symbol = 1;
        do {
          uint32_t bit;
          Prob* probLit;
          matchByte <<= 1;
          bit = (matchByte & offs);
          probLit = prob + offs + bit + symbol;
          GET_BIT2(probLit, symbol, offs &= ~bit, offs &= bit)
        } while (symbol < 0x100);
      }
      dic[dicPos++] = static_cast<uint8_t>(symbol);
      processedPos++;
      continue;
    } else {
      UPDATE_1(prob);
      prob = probs + IsRep + state;
      IF_BIT_0(prob) {
        UPDATE_0(prob);
        state += kNumStates;
        prob = probs + LenCoder;
      } else {
        UPDATE_1(prob);
        if (checkDicSize == 0 && processedPos == 0) return 1;
        prob = probs + IsRepG0 + state;
        IF_BIT_0(prob) {
          UPDATE_0(prob);
          prob = probs + IsRep0Long + (state << kNumPosBitsMax) + posState;
          IF_BIT_0(prob) {
            UPDATE_0(prob);
            dic[dicPos] = dic[(dicPos - rep0) + ((dicPos < rep0) ? dicBufSize : 0)];
            dicPos++;
            processedPos++;
            state = state < kNumLitStates ? 9 : 11;
            continue;
          }
          UPDATE_1(prob);
        } else {
          uint32_t distance;
          UPDATE_1(prob);
          prob = probs + IsRepG1 + state;
          IF_BIT_0(prob) {
            UPDATE_0(prob);
            distance = rep1;
          } else {
            UPDATE_1(prob);
            prob = probs + IsRepG2 + state;
            IF_BIT_0(prob) {
              UPDATE_0(prob);
              distance = rep2;
            } else {
              UPDATE_1(prob);
              distance = rep3;
              rep3 = rep2;
            }
            rep2 = rep1;
          }
          rep1 = rep0;
          rep0 = distance;
        }
        state = state < kNumLitStates ? 8 : 11;
        prob = probs + RepLenCoder;
      }
      {
        uint32_t limit2, offset;
        Prob* probLen = prob + LenChoice;
        IF_BIT_0(probLen) {
          UPDATE_0(probLen);
          probLen = prob + LenLow + (posState << kLenNumLowBits);
          offset = 0;
          limit2 = (1u << kLenNumLowBits);
        } else {
          UPDATE_1(probLen);
          probLen = prob + LenChoice2;
          IF_BIT_0(probLen) {
            UPDATE_0(probLen);
            probLen = prob + LenMid + (posState << kLenNumMidBits);
            offset = kLenNumLowSymbols;
            limit2 = (1u << kLenNumMidBits);
          } else {
            UPDATE_1(probLen);
            probLen = prob + LenHigh;
            offset = kLenNumLowSymbols + kLenNumMidSymbols;
            limit2 = (1u << kLenNumHighBits);
          }
        }
        TREE_DECODE(probLen, limit2, len);
        len += offset;
      }

      if (state >= kNumStates) {
        uint32_t distance;
        prob = probs + PosSlot + ((len < kNumLenToPosStates ? len : kNumLenToPosStates - 1) << kNumPosSlotBits);
        TREE_6_DECODE(prob, distance);
        if (distance >= kStartPosModelIndex) {
          uint32_t posSlot = distance;
          int numDirectBits = static_cast<int>(((distance >> 1) - 1));
          distance = (2 | (distance & 1));
          if (posSlot < kEndPosModelIndex) {
            distance <<= numDirectBits;
            prob = probs + SpecPos + distance - posSlot - 1;
            {
              uint32_t mask = 1;
              uint32_t i = 1;
              do {
                GET_BIT2(prob + i, i, ;, distance |= mask);
                mask <<= 1;
              } while (--numDirectBits != 0);
            }
          } else {
            numDirectBits -= kNumAlignBits;
            do {
              NORMALIZE
              range >>= 1;
              {
                uint32_t t;
                code -= range;
                t = 0u - (code >> 31);
                distance = (distance << 1) + (t + 1);
                code += range & t;
              }
            } while (--numDirectBits != 0);
            prob = probs + Align;
            distance <<= kNumAlignBits;
            {
              uint32_t i = 1;
              GET_BIT2(prob + i, i, ;, distance |= 1);
              GET_BIT2(prob + i, i, ;, distance |= 2);
              GET_BIT2(prob + i, i, ;, distance |= 4);
              GET_BIT2(prob + i, i, ;, distance |= 8);
            }
            if (distance == 0xFFFFFFFFu) {
              len += kMatchSpecLenStart;
              state -= kNumStates;
              break;
            }
          }
        }
        rep3 = rep2;
        rep2 = rep1;
        rep1 = rep0;
        rep0 = distance + 1;
        if (checkDicSize == 0) {
          if (distance >= processedPos) return 1;
        } else if (distance >= checkDicSize) {
          return 1;
        }
        state = (state < kNumStates + kNumLitStates) ? kNumLitStates : kNumLitStates + 3;
      }

      len += kMatchMinLen;

      if (limit == dicPos) return 1;
      {
        uint32_t rem = limit - dicPos;
        uint32_t curLen = ((rem < len) ? rem : len);
        uint32_t pos = (dicPos - rep0) + ((dicPos < rep0) ? dicBufSize : 0);

        processedPos += curLen;

        len -= curLen;
        if (pos + curLen <= dicBufSize) {
          uint8_t* dest = dic + dicPos;
          ptrdiff_t src = static_cast<ptrdiff_t>(pos) - static_cast<ptrdiff_t>(dicPos);
          const uint8_t* lim = dest + curLen;
          dicPos += curLen;
          do {
            *dest = *(dest + src);
          } while (++dest != lim);
        } else {
          do {
            dic[dicPos++] = dic[pos];
            if (++pos == dicBufSize) pos = 0;
          } while (--curLen != 0);
        }
      }
    }
  } while (dicPos < limit && buf < bufLimit);
  NORMALIZE;
#undef NORMALIZE
#undef IF_BIT_0
#undef UPDATE_0
#undef UPDATE_1
#undef GET_BIT2
#undef GET_BIT
#undef TREE_GET_BIT
#undef TREE_DECODE
#undef TREE_6_DECODE

  St32(p + kBuf, buf_start + static_cast<uint32_t>(buf - (base + buf_start)));
  St32(p + kRange, range);
  St32(p + kCode, code);
  St32(p + kRemainLen, len);
  St32(p + kDicPos, dicPos);
  St32(p + kProcessedPos, processedPos);
  St32(p + kReps, rep0);
  St32(p + kReps + 4, rep1);
  St32(p + kReps + 8, rep2);
  St32(p + kReps + 12, rep3);
  St32(p + kState, state);
  return 0;
}

uint32_t NumProbs(uint8_t* p) { return Literal + (0x300u << (Ld32(p + kLc) + Ld32(p + kLp))); }

std::atomic<uint64_t> g_calls{0}, g_mismatches{0}, g_guest_ns{0}, g_native_ns{0};

// Runs the guest decoder, keeps its results, restores the inputs, runs the native one and compares.
void Check(PPCContext& ctx, uint8_t* base) {
  const uint32_t p_addr = ctx.r3.u32, limit = ctx.r4.u32, buf_limit = ctx.r5.u32;
  uint8_t* p = base + p_addr;
  uint8_t* probs = base + Ld32(p + kProbs);
  const size_t probs_size = 2 * size_t(NumProbs(p));
  uint8_t* dic = base + Ld32(p + kDic);
  const uint32_t dic_pos = Ld32(p + kDicPos);
  const size_t dic_size = limit > dic_pos ? limit - dic_pos : 0;

  std::vector<uint8_t> s0(p, p + kStructSize), pr0(probs, probs + probs_size), d0(dic + dic_pos, dic + dic_pos + dic_size);
  auto t0 = std::chrono::steady_clock::now();
  __imp__sub_822BBA60(ctx, base);
  auto t1 = std::chrono::steady_clock::now();
  const uint32_t r_guest = ctx.r3.u32;
  std::vector<uint8_t> s1(p, p + kStructSize), pr1(probs, probs + probs_size), d1(dic + dic_pos, dic + dic_pos + dic_size);

  std::memcpy(p, s0.data(), s0.size());
  std::memcpy(probs, pr0.data(), pr0.size());
  std::memcpy(dic + dic_pos, d0.data(), d0.size());
  auto t2 = std::chrono::steady_clock::now();
  const uint32_t r_native = DecodeReal(base, p_addr, limit, buf_limit);
  auto t3 = std::chrono::steady_clock::now();

  const bool same = r_guest == r_native && std::memcmp(p, s1.data(), s1.size()) == 0 &&
                    std::memcmp(probs, pr1.data(), pr1.size()) == 0 &&
                    std::memcmp(dic + dic_pos, d1.data(), d1.size()) == 0;
  const uint64_t n = ++g_calls;
  g_guest_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
  g_native_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(t3 - t2).count();
  if (!same) {
    ++g_mismatches;
    REXLOG_WARN("native_decompress_check: call {} differs (return {} vs {}, struct {}, model {}, output {})", n,
                r_guest, r_native, std::memcmp(p, s1.data(), s1.size()) == 0,
                std::memcmp(probs, pr1.data(), pr1.size()) == 0, std::memcmp(dic + dic_pos, d1.data(), d1.size()) == 0);
    // Keep the guest's result, so the game goes on with what it would have had.
    std::memcpy(p, s1.data(), s1.size());
    std::memcpy(probs, pr1.data(), pr1.size());
    std::memcpy(dic + dic_pos, d1.data(), d1.size());
  }
  if ((n & 1023) == 0 || !same) {
    REXLOG_INFO("native_decompress_check: {} calls, {} differ, guest {:.1f} ms, native {:.1f} ms", n,
                g_mismatches.load(), g_guest_ns.load() / 1e6, g_native_ns.load() / 1e6);
  }
  ctx.r3.u64 = r_guest;
}

}  // namespace

REX_HOOK_RAW(sub_822BBA60) {
  if (REXCVAR_GET(native_decompress_check)) {
    Check(ctx, base);
  } else if (REXCVAR_GET(native_decompress)) {
    ctx.r3.u64 = DecodeReal(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
  } else {
    __imp__sub_822BBA60(ctx, base);
  }
}
