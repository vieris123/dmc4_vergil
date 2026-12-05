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

// the window of `bit` on `motion` that holds `frame` (or, with `from_frame`, any frame in (from_frame, frame])
const SeWindow* se_window(uint32_t motion, uint8_t bit, float frame, float from_frame) {
    auto in = [&](const SeWindow& w) {
        return w.motion == (motion & 0xFFFF) && w.bit == bit &&
               (from_frame < 0.0f ? frame >= w.from && frame < w.to : frame >= w.from && from_frame < w.to);
    };
    for (const SeWindow& w : kSeWindows) if (in(w)) return &w;
    for (const SeWindow& w : kCutChain) if (in(w)) return &w;
    for (const SeWindow& w : kTrickJdc) if (in(w)) return &w;
    return nullptr;
}
int se_work(uint32_t motion, uint8_t bit) {   // the bit's work value on the motion (MtSequence work[bit])
    for (const SeWindow& w : kSeWindows) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.work;
    for (const SeWindow& w : kCutChain) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.work;
    return 0;
}
float se_begin(uint32_t motion, uint8_t bit) {   // uModel::Motion::getSequenceBeginFrame, -1 = none
    for (const SeWindow& w : kSeWindows) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.from;
    for (const SeWindow& w : kCutChain) if (w.motion == (motion & 0xFFFF) && w.bit == bit) return w.from;
    return -1.0f;
}
