// se_events.cpp: SE's LMT event windows per motion (src/se_events.inc and the plugin's own windows).
#include "vergil.hpp"

// SE's LMT event windows per motion (group 2: free0 0x12, free2 0x14, motion speed 0x15 / 0x16, the Judgement Cut's
// 0x18-0x1A), which DX9 LMTs don't carry: src/se_events.inc, made by tools/make_se_events.py from Albam's dump.
static const SeWindow kSeWindows[] = {
#include "se_events.inc"
};

// Ours, not SE's (the user, 2026-12-04): Judgement Cut chains, DMC5's triple cut without its limit. Every cut motion
// gets a just frame (0x18, work = the just window, SE's DSlash_Tame_JustFrame 4) where it opens its cancels, then
// "release allowed" (0x19) and "charging allowed" (0x1A) to its end: hold melee through a cut and release on the just
// frame for a perfect (just-release) cut, later for a normal one; each cut opens the window again.
extern const SeWindow kCutChain[14] = {
    {0x116, 0x18, 4, 4, 5},   {0x116, 0x19, 0, 5, 62},   {0x115, 0x1A, 0, 0, 25},  {0x116, 0x1A, 0, 0, 62},
    {0x126, 0x18, 4, 60, 61}, {0x126, 0x19, 0, 61, 73},  {0x126, 0x1A, 0, 0, 73},
    {0x119, 0x18, 4, 17, 18}, {0x119, 0x19, 0, 18, 43},  {0x118, 0x1A, 0, 0, 22},  {0x119, 0x1A, 0, 0, 43},
    {0x127, 0x18, 4, 60, 61}, {0x127, 0x19, 0, 61, 65},  {0x127, 0x1A, 0, 0, 65},
};

// Ours (the user, 2026-12-04: "trick up, trick down and side tricks should be cancellable by jdc"): every trick motion
// allows charging and releasing a Judgement Cut over its whole length, warps included (SE: the warps none, Trick Up its
// first 10 frames, Trick Down's landing from 10, Trick Side's end 20-40, the air trick's air arrival 28-42); with
// ds_trick a press and release is enough (no 90-frame charge), as in an attack.
static const SeWindow kTrickJdc[] = {
    {0x500, 0x19, 0, 0, 999}, {0x501, 0x19, 0, 0, 999}, {0x502, 0x19, 0, 0, 999}, {0x504, 0x19, 0, 0, 999},
    {0x505, 0x19, 0, 0, 999}, {0x506, 0x19, 0, 0, 999}, {0x507, 0x19, 0, 0, 999}, {0x508, 0x19, 0, 0, 999},
    {0x509, 0x19, 0, 0, 999}, {0x50A, 0x19, 0, 0, 999}, {0x50F, 0x19, 0, 0, 999},
    {0x500, 0x1A, 0, 0, 999}, {0x501, 0x1A, 0, 0, 999}, {0x502, 0x1A, 0, 0, 999}, {0x504, 0x1A, 0, 0, 999},
    {0x505, 0x1A, 0, 0, 999}, {0x506, 0x1A, 0, 0, 999}, {0x507, 0x1A, 0, 0, 999}, {0x508, 0x1A, 0, 0, 999},
    {0x509, 0x1A, 0, 0, 999}, {0x50A, 0x1A, 0, 0, 999}, {0x50F, 0x1A, 0, 0, 999},
};

// Ours (the user, 2026-12-14: "should give FS judgement cut window"): the Flying Swallow (wallrun.cpp, keys from
// wall_run_jdc_key, which its dash and slash blocks need: their motion words are the motion registry's). The dive
// charges (the press that started it can be held through), the slash's just frame is right after its hit (frames 7-10)
// and releases count from there, through the slash and the fall that follows it (no just frame there: its motion is the
// fall's). The release wants melee held 15 ticks first (cut.cpp kSwoopCutHold: a tap is its Rising Star's)
static const SeWindow kSwoopJdc[] = {
    {kJdcKeyDive, 0x1A, 0, 0, 999},
    {kJdcKeySlash, 0x18, 4, 11, 12}, {kJdcKeySlash, 0x19, 0, 12, 999}, {kJdcKeySlash, 0x1A, 0, 0, 999},
    {kJdcKeyFall, 0x19, 0, 0, 999},  {kJdcKeyFall, 0x1A, 0, 0, 999},
};

// the first window of `bit` on `motion` (the tables in order) that overlaps the frames [since, frame]
const SeWindow* se_window_since(uint32_t motion, uint8_t bit, float frame, float since) {
    auto overlaps = [&](const SeWindow& window) {
        return window.motion == (motion & 0xFFFF) && window.bit == bit && frame >= window.from && since < window.to;
    };
    for (const SeWindow& window : kSeWindows) if (overlaps(window)) return &window;
    for (const SeWindow& window : kCutChain) if (overlaps(window)) return &window;
    for (const SeWindow& window : kTrickJdc) if (overlaps(window)) return &window;
    for (const SeWindow& window : kSwoopJdc) if (overlaps(window)) return &window;
    for (int index = 0; index < kDmc5WindowCount; ++index) if (overlaps(kDmc5Windows[index])) return &kDmc5Windows[index];
    return nullptr;
}
const SeWindow* se_window(uint32_t motion, uint8_t bit, float frame) { return se_window_since(motion, bit, frame, frame); }
int se_work(uint32_t motion, uint8_t bit) {   // the bit's work value on the motion (MtSequence work[bit])
    for (const SeWindow& window : kSeWindows) if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.work;
    for (const SeWindow& window : kCutChain) if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.work;
    for (const SeWindow& window : kSwoopJdc) if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.work;
    for (int index = 0; index < kDmc5WindowCount; ++index) {
        const SeWindow& window = kDmc5Windows[index];
        if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.work;
    }
    return 0;
}
float se_begin(uint32_t motion, uint8_t bit) {   // uModel::Motion::getSequenceBeginFrame, -1 = none
    for (const SeWindow& window : kSeWindows) if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.from;
    for (const SeWindow& window : kCutChain) if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.from;
    for (const SeWindow& window : kSwoopJdc) if (window.motion == (motion & 0xFFFF) && window.bit == bit) return window.from;
    return -1.0f;
}
