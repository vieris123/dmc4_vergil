// wallrun.cpp: his own wall run (ours, the user 2026-12-14: "should give him native wallrun, rather than going through
// the hook mod"). dmc4_hook's WallRun mod skips plugin characters; this is its run for him, with its detection,
// steering and numbers (dmc4_hook mods/WallRun.cpp), as one coded attack: a jump press in the air near a wall starts
// it, he runs along the wall (or climbs it when heading into it) while jump is held, and letting go (or losing the
// wall) kicks him off it with the jump-out. It costs no air hike or wall jump.
// His animation: motion\pl030\pl030_wallrun.lmt (+ the coat's), WallRun's cycles with his grip on the sheathed Yamato
// (Albam-side): blocks 0 run right, 1 run left, 2 climb, 3 jump-out after a right-hand wall, 4 after a left-hand one.
// Melee on the wall: the Flying Swallow (ours, the user 2026-12-14: "give him a wall run attack, like ryu's flying
// swallow from NG, reuse the dash during rapid slash for it, give it an undercurve trajectory"): Rapid Slash's dash
// motion (0x11D, its hit from its own events) off the wall along the stick (or the run), a little out from the wall, and
// with lock-on held leaning toward the target within a cone and on past it (the user, 2026-12-14: "the direction it
// goes in is a bit unpredictable", then "the targetting is a bit too aggressive and it should let you slice past") at about 0.6 x the dash's speed, along a curve dipping
// kSwoopDepth below the straight line halfway and coming back up to the target's height, easing off at its end, which
// is a slash (Aerial Rave's first hit, timed to cut as he arrives); then the slash finishes as he glides on and drops,
// and the fall. A hit with melee held since it started goes on
// into Rising Star (Rasen Tensho) on a second melee press, played here from its launch (its move file starts on the ground: see kMotionRisingStar)
// 
// It needs dmc4_hook's plugin API 29 (line_cast_surface, motion_set_add / motion_set_word); without it, or until his
// file is on his models, a jump at a wall is the game's own wall jump.
#include "vergil.hpp"

#include <cmath>

namespace {

constexpr uint32_t kIdWallRun = 0x90;
constexpr int kApiVersion = 29;
constexpr const char* kBodyLmt = "motion\\pl030\\pl030_wallrun";
constexpr const char* kCoatLmt = "motion\\pl030_03\\pl030_03_wallrun";
constexpr int kBlockRight = 0, kBlockLeft = 1, kBlockClimb = 2, kBlockJumpRight = 3, kBlockJumpLeft = 4;
// block 5: Rapid Slash's dash (0x11D) without its carry hit (row 36, .atk 36 YAMATO-sissou-c: 0 damage, knock type 2,
// the box that shoves enemies ahead of him), so the Flying Swallow passes through them without pushing them (the user,
// 2026-12-14: "there's also something pushing them"); Albam-side adds it to pl030_wallrun.lmt. Without it, 0x11D
constexpr int kBlockSwoop = 5;
// the dash's cut box (row 37: spheres 120-190 cm, 1.5-3.6 m behind him: it cuts what he has just passed, as Rapid
// Slash does) is on for its frames 0-7 only; Rapid Slash repeats the dash, the dive played it once, so past frame 8
// nothing could hit (the user, 2026-12-14: "it's missing the enemy even when colliding head on"). The dive restarts it
// at kDashRestartFrame while it lasts (each start turns the box on again: a hit per pass)
constexpr float kDashRestartFrame = 8.0f;

// the cancel scripts the cycles borrow (Dante's bank 0, the wall jump's kick-offs: left 23, right 22, facing it 20)
constexpr uint32_t kCtnLeft = 23, kCtnRight = 22, kCtnClimb = 20;
constexpr uint32_t kAttrNoRootTravel = 0x1;   // A_NULL_TRANS_OFF: the run's velocity moves him, not the root track

// WallRun's values (dmc4_hook mods/WallRun.cpp)
constexpr uint32_t kWallFilter = 0x20000;     // walls, as the game's wall jump casts
constexpr float kCheckReach = 150.0f;         // the entry: a line through the hip, this far back and ahead (cm)
constexpr float kCheckHeight = 10.0f;
constexpr float kRunSpeed = 12.0f;            // cm a frame along the wall
constexpr float kStickSpeed = 2.0f;           // ... into it, so he stays on it
constexpr float kRunGravity = 0.04f;          // a sideways run's sink speed grows by this a frame ...
constexpr float kRunMaxSink = 3.0f;           // ... up to this
constexpr float kWallGap = 30.0f;             // his position is kept this far off the wall's plane
constexpr float kLoseGrace = 4.0f;            // frames he keeps running on the last wall after the casts miss
constexpr float kClimbAngle = 35.0f;          // degrees between the heading and into the wall below which he climbs
constexpr float kClimbSpeed = 10.0f;
constexpr float kAwayDeadzone = 0.3f;         // a stick leaning away from the wall: its along-wall part below this
constexpr float kCastLength = 120.0f;         // the run's two casts, from this high, this far off the heading
constexpr float kCastHeight = 80.0f;
constexpr float kCastAngle = 45.0f;
constexpr float kCornerDot = 0.5f;            // two walls whose normals are further apart than this: a corner
constexpr float kJumpOutUp = 22.0f;           // the jump-out: cm a frame up, away from the wall, along the run
constexpr float kJumpOutAway = 14.0f;
constexpr float kJumpOutAlong = 6.0f;
constexpr float kJumpOutGravity = -1.1f;
constexpr float kJumpOutMaxFall = 30.0f;
constexpr float kJumpOutRecovery = 12.0f;     // frames into the jump-out before everything may cancel it (ours)
// the first frames of the jump-out (the jump let go, or the wall lost) still take melee as the Flying Swallow off the
// wall he just left (the user, 2026-12-14: "add a grace/sticky window for releasing wall run where you can trigger
// flying swallow before the flip off takes over")
constexpr float kSwoopGrace = 8.0f;
constexpr float kDegrees = 0.017453292f;
constexpr int kMotionDash = 0x11D;            // Rapid Slash's dash (bank 1, pl030_10's 0x1D; MoveDef 0x82)
// its speed, cm a tick: about 0.6 x the dash's own (SE SprintIAI Range / Time = 81.8; at that speed the user found it
// "too fast", 2026-12-14; then "just a tiny bit slower": 44; then "still too fast": 34), easing to kSwoopEaseTo of it over the last kSwoopEaseShare of the dive, and half of what's
// left carried into the fall (kSwoopCarry), so he glides out of it ("ends too abruptly": the fall started still)
constexpr float kSwoopSpeed = 34.0f;
constexpr float kSwoopEaseShare = 0.3f, kSwoopEaseTo = 0.8f;
constexpr float kSwoopCarry = 1.0f;   // all of it into the slash's glide (0.5 before: the user, 2026-12-14, "should carry
                                       // some inertia afterwards")
constexpr float kSwoopMin = 8.0f, kSwoopMax = 24.0f;   // its length in ticks, by the distance
// with lock-on held it leans from the stick's / run's direction toward the target by at most kSwoopAimCone and flies
// kSwoopPast beyond it, slicing past (the user, 2026-12-14: "the targetting is a bit too aggressive and it should let
// you slice past the enemy": it flew straight at the target and stopped there); the climb to the target's height ends
// as he passes beside it and holds level after (spread over the whole dive, past the enemy too, he was still well above
// an enemy below him as he passed: the user, 2026-12-14, "tends to miss if the enemy is below"), up at most
// kSwoopMaxClimb, down at most kSwoopMaxDrop, never below kSwoopClearance over the floor under the target
constexpr float kSwoopAimCone = 0.78539816f;   // 45 deg (25 was "too soft of an aim", the user 2026-12-14)
constexpr float kSwoopPast = 250.0f;
constexpr float kSwoopMaxClimb = 150.0f, kSwoopMaxDrop = 500.0f;
constexpr float kSwoopNoTarget = 12.0f;
// with lock-on its top speed goes with the distance, so it takes about kSwoopTargetTicks whatever the distance (kept
// within kSwoopSpeed .. kSwoopMaxSpeed), and the dip with it (at most kSwoopDepthShare of the dive's length): at a fixed
// speed a near target made a short dive with the whole dip (vertical speeds of 35 cm a tick) and a far one a long slow
// one (the user, 2026-12-14: "slow when the enemy is far away and fast up close")
constexpr float kSwoopTargetTicks = 14.0f, kSwoopMaxSpeed = 60.0f, kSwoopDepthShare = 0.12f;
// the share of kSwoopSpeed x length the dive covers with the easing: (1 - share) + share x (1 + to) / 2
constexpr float kSwoopDistanceShare = (1.0f - kSwoopEaseShare) + kSwoopEaseShare * (1.0f + kSwoopEaseTo) * 0.5f;

// the dive's speed at `time` of `length` ticks, from its top speed
float swoop_speed(float time, float length, float top) {
    const float ease_start = length * (1.0f - kSwoopEaseShare);
    if (time <= ease_start) return top;
    const float progress = std::fmin((time - ease_start) / (length * kSwoopEaseShare), 1.0f);
    return top * (1.0f - (1.0f - kSwoopEaseTo) * progress);
}
constexpr float kSwoopDepth = 70.0f;          // cm below the straight line at its middle, at most (150 before: the user,
                                              // 2026-12-14, "give it a shallower arc") ...
constexpr float kSwoopClearance = 40.0f;      // ... keeping its lowest point this far above the floor under him
constexpr uint32_t kGroundFilter = 0x80800;   // the ground, as the game's floor casts
constexpr float kSwoopOut = 0.25f;            // without lock-on: this much out from the wall, the rest along the stick / run
// Rising Star off the Flying Swallow is played here, not as move 30: its MoveDef file starts on the ground (frames 0-12
// a <ground> stage, along the floor with the ground snap: out of the dive it pulled him down, the user 2026-12-14:
// "drop still happens when I make contact with the enemy"). Its motion from its launch frame, its launch and drift
// (vergil_030_yamato_rasentensho: rise 15, gravity -0.4, the speed he has x 0.9 a tick toward the target), its cancels
// (C_NORM0 / C_COMMAND / C_JUMP / C_ALL from 66), the fall at its end
constexpr int kMotionRisingStar = 0x120;
constexpr uint32_t kRisingStarAttr = 5;
constexpr float kRisingStarFrom = 12.0f, kRisingStarRise = 15.0f, kRisingStarGravity = -0.4f, kRisingStarDrift = 0.9f;
constexpr float kRisingStarCancels = 66.0f;
// its effects (the user: "should give it after images too to complete the NG nod", then "give it more noticeable
// effects"): an afterimage every kSwoopAfterimageTicks, and Rapid Slash's dash effects (SE rMotionEffect, motion_effect by work) for
// the whole dive, where the dash motion's own events cover only its first frames: the body trail (807) at the start,
// the slash flashes (801, 120 cm up, turned at random) every kSwoopFlashTicks
constexpr float kSwoopAfterimageTicks = 3.0f;   // every tick was too dense (the user, 2026-12-14: "maybe sparser after images")
constexpr float kSwoopFlashTicks = 2.0f;
constexpr float kRisingStarPressFrom = 3.0f;   // the swoop's frames before a melee press counts for Rising Star
constexpr uint16_t kWorkDashTrail = 807, kWorkDashFlash = 801;
// its sounds (it had none: the dash motion 0x11D has no sound events; Rapid Slash's start 0x11C plays them): msse 411
// sissou_lv1 = style request 231 (the dash) and 402 wp002 yamato woosh03 = style 222, both on the sword hand (joint
// 150), and 506 RND_vo_Sissou = core 770 (his random dash voice, SE's on Rapid Slash's end)
// its end is a slash (the user, 2026-12-14: "it doesn't quite read like a slash": the dash 0x11D is Rapid Slash's iai
// dash, the blade never out): Aerial Rave's first hit (0x10F: blade out at 6, its hit frames 7-10, its slash trail at 8,
// its whooshes at 6 / 7) from kSlashStartFrame, kSlashLead ticks before the dive ends, so the cut lands as he arrives;
// then the slash phase lets it finish (to kSlashRelease) while he glides on (kSlashGlideDecay a tick) and drops
constexpr int kMotionSlash = 0x10F;
// block 6: that slash with its hit (slot 3, row 28, .atk 28 YAMATO-arialA1: damage type B 2, a knock) swapped for the
// dash's cut (row 37, YAMATO-sissou-A: type B 0, no knock; its box behind him, where the enemy is once he has sliced
// past), so it cuts without shoving them (the user, 2026-12-14: "enemy gets a slight nudge", "might be aerial rave 1
// anim that's triggering the push box ... the hitbox I mean"); Albam-side adds it to pl030_wallrun.lmt. Without it, 0x10F
constexpr int kBlockSlash = 6;
// the dive and its slash pass through enemies (the user, 2026-12-14: "it also should pass through enemies"): no body
// pushes for kPassFrames, renewed every tick (dmc4_hook sdk/NoPush, plugin API 31); the dash's own events turn his push
// group off, the slash's turn it back on four ticks before he arrives
constexpr int kPassFrames = 2, kPassApi = 31;
constexpr float kSlashStartFrame = 3.0f, kSlashLead = 4.0f, kSlashRelease = 20.0f, kSlashOpenCancels = 14.0f;
constexpr float kSlashGlideDecay = 0.96f, kSlashGravity = -1.1f, kSlashMaxFall = 30.0f;
constexpr int kSoundDash = 231, kSoundWoosh = 222, kSoundDashVoice = 770, kSoundJoint = 150;
// the Air Trick's streak (ec130_40v6, the trail lines on his joints), longer: ec130_40v6_swoop, made by
// tools/make_swoop_trail.py (lines 1.8 x, held 16 frames longer; the user, 2026-12-14: "give him the trick trail but
// longer"), following him from the dive's start as the trick spawns the original
constexpr const char* kSwoopTrailPath = "effect\\efl\\pl030\\ec130_40v6_swoop";
// the curve ends climbing as fast as it began diving (4 x depth / length: 100 cm a tick for a 6-tick swoop); the fall
// after it keeps at most this much of that climb (cm a tick up), a small rise out of the dive. All of it sent him
// tens of metres up (the user, 2026-12-14: "the flying swallow sends him shooting to the moon")
constexpr float kSwoopExitRise = 6.0f;
// the run keeps the C_GUN window open (mMotCncl[6]: the rows of his summoned swords, formations and tricks): a gun press
// shoots a sword as he runs, a style press tricks off the wall (the user, 2026-12-14: "can't shoot or trick during wall
// run"); the borrowed kick-off scripts keep it shut, and melee / jump stay the run's own (the Flying Swallow, the jump-out)
constexpr int kCancelGun = 6, kCancelOpen = 2, kCancelSize = 0x2C;

enum Phase : int { kEnter = 0, kRun = 1, kJumpOut = 2, kSwoop = 3, kSwoopSlash = 4, kRisingStar = 5 };

int g_motion_set = 0;   // api->players->motion_set_add's handle, 0 = none (an older hook)

// the dive's dash: block 5 of the wall run's LMT, Rapid Slash's dash (kMotionDash) on an older LMT
int swoop_motion(void* pl) {
    const int word = api->players->motion_set_word(g_motion_set, pl, kBlockSwoop);
    return word >= 0 ? word : kMotionDash;
}
int slash_motion(void* pl) {
    const int word = api->players->motion_set_word(g_motion_set, pl, kBlockSlash);
    return word >= 0 ? word : kMotionSlash;
}

struct Vec3 { float x, y, z; };
Vec3 vec(const float* values) { return {values[0], values[1], values[2]}; }
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scale(Vec3 a, float factor) { return {a.x * factor, a.y * factor, a.z * factor}; }
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 normalized(Vec3 a) { const float size = length(a); return size > 1e-6f ? scale(a, 1.0f / size) : a; }
void store(float* out, Vec3 a) { out[0] = a.x; out[1] = a.y; out[2] = a.z; }
constexpr Vec3 kUp = {0.0f, 1.0f, 0.0f};

float yaw_of(Vec3 direction) { return std::atan2(direction.x, direction.z); }   // the game's yaw: (sin, 0, cos)
Vec3 facing(void* pl) { const float yaw = at<float>(pl, pf::kRotNow); return {std::sin(yaw), 0.0f, std::cos(yaw)}; }
Vec3 model_x(void* pl) { const float yaw = at<float>(pl, pf::kRotNow); return {std::cos(yaw), 0.0f, -std::sin(yaw)}; }

bool available(void* pl) {
    return g_motion_set > 0 && api->version >= kApiVersion && api->players->motion_set_word(g_motion_set, pl, 0) >= 0;
}

// the wall he runs on (his fields: rewound with him)
struct Wall { Vec3 normal, point; };

// the stick's world direction; on a wall, leaning away from it only steers by its part along the wall, and the run
// keeps its own direction while the stick is centred (WallRun::heading)
Vec3 heading(void* pl, const VergilFields* fields, bool running) {
    const Vec3 normal = vec(fields->wr_normal);
    if (at<uint32_t>(pl, pf::kStickLevel) != 0) {
        const float yaw = at<float>(pl, pf::kStickYaw);
        const Vec3 stick = {std::sin(yaw), 0.0f, std::cos(yaw)};
        if (!running || dot(stick, normal) <= 0.0f) return stick;
        const Vec3 along = sub(stick, scale(normal, dot(stick, normal)));
        if (length(along) >= kAwayDeadzone) return normalized(along);
    }
    if (running) return fields->wr_vertical ? scale(normal, -1.0f) : vec(fields->wr_dir);
    return facing(pl);
}

// two casts from the hip, kCastAngle either side of the heading: the wall they hit (a corner = none) (WallRun::detect)
bool detect(void* pl, Vec3 direction, Wall& out) {
    Vec3 forward = sub(direction, scale(kUp, dot(direction, kUp)));
    if (length(forward) < 1e-4f) forward = facing(pl);
    forward = normalized(forward);
    Vec3 side = cross(kUp, forward);
    if (dot(side, model_x(pl)) < 0.0f) side = scale(side, -1.0f);
    const Vec3 origin = add(vec(unit_pos(pl)), scale(kUp, kCastHeight));
    const float angle = kCastAngle * kDegrees;
    const Vec3 casts[2] = {normalized(sub(scale(forward, std::cos(angle)), scale(side, std::sin(angle)))),
                           normalized(add(scale(forward, std::cos(angle)), scale(side, std::sin(angle))))};
    Vec3 normals[2], nearest_point{};
    int hits = 0;
    float nearest = 1e9f;
    for (const Vec3& cast : casts) {
        float from[3], to[3], hit[3], normal[3];
        uint32_t surface = 0;
        store(from, origin);
        store(to, add(origin, scale(cast, kCastLength)));
        if (!api->players->line_cast_surface(from, to, kWallFilter, hit, normal, &surface)) continue;
        if (surface & 1) continue;                               // the wall jump refuses it too
        if (dot(vec(normal), cast) > 0.0f) continue;             // its back: the game's cast is one-sided
        normals[hits++] = vec(normal);
        const float distance = length(sub(vec(hit), origin));
        if (distance < nearest) { nearest = distance; nearest_point = vec(hit); }
    }
    if (hits == 0) return false;
    if (hits == 2 && dot(normals[0], normals[1]) < kCornerDot) return false;
    Vec3 normal = hits == 2 ? add(normals[0], normals[1]) : normals[0];
    normal = normalized(normal);
    if (length(cross(normal, kUp)) < 1e-4f) return false;        // a floor or a ceiling
    out = {normal, nearest_point};
    return true;
}

// along the wall the way the heading leans, or up it when heading into it (WallRun::steer)
void steer(void* pl, VergilFields* fields, const Wall& wall, Vec3 want) {
    store(fields->wr_normal, wall.normal);
    store(fields->wr_point, wall.point);
    const bool vertical = dot(want, scale(wall.normal, -1.0f)) > std::cos(kClimbAngle * kDegrees);
    Vec3 along = normalized(cross(wall.normal, kUp));
    if (dot(along, want) < 0.0f) along = scale(along, -1.0f);
    const Vec3 run = vertical ? normalized(sub(kUp, scale(wall.normal, dot(kUp, wall.normal)))) : along;
    store(fields->wr_dir, run);
    fields->wr_yaw = vertical ? yaw_of(scale(wall.normal, -1.0f)) : yaw_of(along);
    fields->wr_vertical = vertical;
    fields->wr_on_left = dot(wall.normal, model_x(pl)) > 0.0f;
}

void face(void* pl, float yaw) {   // a snap, as the wall jump's
    at<float>(pl, pf::kRotTarget) = yaw;
    at<float>(pl, pf::kRotNow) = yaw;
    at<uint8_t>(pl, pf::kRotIsMove) = 0;
}

void play_block(void* pl, VergilFields* fields, int block, uint32_t ctn, float interp) {
    const int word = api->players->motion_set_word(g_motion_set, pl, block);
    if (word < 0) return;
    api->game->borrow_ctn(pl, 0, ctn);   // a registry bank has no cancel scripts: the wall jump kick-off's
    play(pl, word, kAttrNoRootTravel, interp, 0.0f);
    fields->wr_block = (int8_t)block;
}

void play_run_cycle(void* pl, VergilFields* fields) {
    const int block = fields->wr_vertical ? kBlockClimb : fields->wr_on_left ? kBlockLeft : kBlockRight;
    if (block == fields->wr_block) return;
    play_block(pl, fields, block, fields->wr_vertical ? kCtnClimb : fields->wr_on_left ? kCtnLeft : kCtnRight, 6.0f);
}

// his position at least kWallGap off the wall's plane (the backstop against a root track or a push into it)
void keep_off_wall(void* pl, const VergilFields* fields) {
    float* position = &at<float>(pl, pf::kPos);
    const Vec3 normal = vec(fields->wr_normal);
    const float distance = dot(sub(vec(position), vec(fields->wr_point)), normal);
    if (distance < kWallGap) store(position, add(vec(position), scale(normal, kWallGap - distance)));
}

void set_velocity(void* pl, Vec3 velocity) {
    at<float>(pl, pf::kVelX) = velocity.x;
    vel_y(pl) = velocity.y;
    at<float>(pl, pf::kVelZ) = velocity.z;
    at<float>(pl, pf::kAccX) = 0.0f;
    acc_y(pl) = 0.0f;
    at<float>(pl, pf::kAccZ) = 0.0f;
}

void jump_out(void* pl, VergilFields* fields) {
    const Vec3 velocity = add(add(scale(vec(fields->wr_normal), kJumpOutAway), scale(vec(fields->wr_dir), kJumpOutAlong)),
                              scale(kUp, kJumpOutUp));
    if (fields->wr_vertical) {
        face(pl, yaw_of(vec(fields->wr_normal)));   // off a climb: back to the wall, as the game's wall jump
        play_block(pl, fields, kBlockJumpRight, kCtnRight, 3.0f);
    } else {
        play_block(pl, fields, fields->wr_on_left ? kBlockJumpLeft : kBlockJumpRight,
                   fields->wr_on_left ? kCtnLeft : kCtnRight, 3.0f);
    }
    set_velocity(pl, velocity);
    acc_y(pl) = kJumpOutGravity;
    // the game's own horizontal model for the fall that follows: its speed and direction
    const Vec3 flat = {velocity.x, 0.0f, velocity.z};
    at<float>(pl, pf::kMoveVel) = length(flat);
    at<float>(pl, pf::kMoveAcc) = 0.0f;
    if (length(flat) > 1e-4f) at<float>(pl, pf::kJumpAng) = yaw_of(flat);
    at<int>(pl, pf::kPhase) = kJumpOut;
}

// a wall attack's direction without a target: the stick (never into the wall), else along the run; either way a little
// out from the wall
Vec3 out_direction(void* pl, VergilFields* fields) {
    const Vec3 normal = vec(fields->wr_normal);
    Vec3 along = vec(fields->wr_dir);
    if (fields->wr_vertical || length({along.x, 0.0f, along.z}) < 1e-3f) along = normal;   // off a climb: away
    if (at<uint32_t>(pl, pf::kStickLevel) != 0) {
        const float yaw = at<float>(pl, pf::kStickYaw);
        Vec3 stick = {std::sin(yaw), 0.0f, std::cos(yaw)};
        if (dot(stick, normal) < 0.0f) stick = sub(stick, scale(normal, dot(stick, normal)));
        if (length(stick) > 0.2f) along = normalized(stick);
    }
    Vec3 flat = add(scale(normalized({along.x, 0.0f, along.z}), 1.0f - kSwoopOut), scale(normal, kSwoopOut));
    flat.y = 0.0f;
    return length(flat) < 1e-3f ? normal : normalized(flat);
}

// the Flying Swallow's start: its direction and length, the dash motion
void swoop(void* pl, VergilFields* fields) {
    const Vec3 position = vec(unit_pos(pl));
    float target[3];
    Vec3 flat;
    float climb = 0.0f, ticks = kSwoopNoTarget, top = kSwoopSpeed;
    float level_at = 0.0f;   // ticks to beside the target, where the climb ends (0: no climb)
    float floor_height = -1e30f;   // the highest floor under him or the target
    const Vec3 normal = vec(fields->wr_normal);
    flat = out_direction(pl, fields);
    if (lock_held(pl) && api->players->lockon_current(pl, target)) {
        const Vec3 to_target = sub(vec(target), position);
        Vec3 toward = {to_target.x, 0.0f, to_target.z};
        const float distance = length(toward);
        if (distance > 1.0f) {
            toward = normalized(toward);
            // lean toward it within the cone: the turn between the two, clamped, whichever way gets closer
            const float turn = std::fmin(std::acos(std::fmax(-1.0f, std::fmin(1.0f, dot(flat, toward)))), kSwoopAimCone);
            const float base = yaw_of(flat);
            const Vec3 one_way = {std::sin(base + turn), 0.0f, std::cos(base + turn)};
            const Vec3 other_way = {std::sin(base - turn), 0.0f, std::cos(base - turn)};
            const Vec3 leaned = dot(one_way, toward) >= dot(other_way, toward) ? one_way : other_way;
            flat = leaned;
            const float reach = dot(toward, flat) * distance + kSwoopPast;   // past the point beside the enemy
            top = std::fmin(std::fmax(reach / (kSwoopTargetTicks * kSwoopDistanceShare), kSwoopSpeed), kSwoopMaxSpeed);
            ticks = std::fmin(std::fmax(reach / (top * kSwoopDistanceShare), kSwoopMin), kSwoopMax);
            climb = std::fmax(-kSwoopMaxDrop, std::fmin(kSwoopMaxClimb, to_target.y));
            // the share of the dive's distance to beside the target (the easing is past it, at the end)
            const float beside = std::fmax(dot(toward, flat) * distance, 0.0f);
            level_at = std::fmax(1.0f, ticks * beside / reach);
            float from_target[3], below_target[3], target_floor[3];
            store(from_target, vec(target));
            store(below_target, sub(vec(target), scale(kUp, 5000.0f)));
            if (api->players->line_cast(from_target, below_target, kGroundFilter, target_floor)) {
                floor_height = target_floor[1];
                if (climb < 0.0f) climb = std::fmin(0.0f, std::fmax(climb, floor_height + kSwoopClearance - position.y));
            }
        }
    }
    if (length(flat) < 1e-3f) flat = normal;
    flat = normalized(flat);
    store(fields->wr_dir, flat);
    fields->wr_swoop_time = 0.0f;
    fields->wr_swoop_length = ticks;
    fields->wr_swoop_top = top;
    // the dip, shallow enough that its middle (the straight line's halfway height, less the dip) stays off the floor
    float depth = std::fmin(kSwoopDepth, top * kSwoopDistanceShare * ticks * kSwoopDepthShare);
    float from[3], down[3], floor_hit[3];
    store(from, position);
    store(down, sub(position, scale(kUp, 5000.0f)));
    if (api->players->line_cast(from, down, kGroundFilter, floor_hit)) floor_height = std::fmax(floor_height, floor_hit[1]);
    if (level_at <= 0.0f) level_at = ticks;
    if (floor_height > -1e29f) {
        const float middle = position.y + climb * std::fmin(ticks * 0.5f / level_at, 1.0f);   // the line halfway
        depth = std::fmax(0.0f, std::fmin(depth, middle - floor_height - kSwoopClearance));
    }
    fields->wr_swoop_dip = 4.0f * depth / ticks;   // vy(t) = -dip + 2 dip t / T: down kSwoopDepth at T / 2, back by T
    fields->wr_swoop_climb = climb / level_at;
    fields->wr_swoop_level = level_at;
    fields->wr_swoop_melee = 0;   // the press that started it doesn't count (see kSwoop)
    fields->wr_swoop_slash = 0;
    fields->wr_fs_fall = 0;
    fields->bw_hit = 0;   // its own hits from here (hit_message, slots.cpp)
    // the Judgement Cut: a new charge from here, kept through his taps (cut.cpp ds_trick; the release wants a hold)
    ds_post_set_action_atck(fields);
    fields->ds_tame_window = 0.0f;
    fields->ds_trick = 1;
    // the run left the cancel gate open (its C_GUN window); with it open and the ground snap on, the game's floor check
    // drops him into a fall (the user, 2026-12-14: "it also tends to get interrupted into a drop"): shut, in the air
    at<uint8_t>(pl, pf::kCancelGate) = 0;
    at<int>(pl, pf::kMotCncl + kCancelGun * kCancelSize + 4) = 0;
    set_jump_stat(pl, false);
    face(pl, yaw_of(flat));
    play(pl, swoop_motion(pl), kAttrNoRootTravel, 0.0f, 0.0f);
    fields->wr_block = -1;
    at<int>(pl, pf::kPhase) = kSwoop;
}

// its Rising Star: a second melee press in the dive or the slash, and a hit. Its Judgement Cut wants melee held (cut.cpp
// kSwoopCutHold: the press that started it, held through, or a hold without a hit); a held second press after a hit is
// Rising Star's (the user, 2026-12-14: a tap set the cut off, "rising star has no room to trigger")
bool rising_star_wanted(void*, VergilFields* fields) {
    return fields->bw_hit && fields->wr_swoop_melee;
}

// the Flying Swallow's Judgement Cut key (windows in se_events.cpp): the dive charges, the slash and the fall after it
// release. The dash and slash play the motion registry's words, which no static table can name
uint32_t jdc_key(void* pl) {
    VergilFields* fields = fields_of(pl);
    if (!fields) return 0;
    const uint32_t action = at<uint32_t>(pl, pf::kAction);
    if (action == (uint32_t)kActAttack && at<uint32_t>(pl, pf::kAtckId) == kIdWallRun) {
        const int phase = at<int>(pl, pf::kPhase);
        if (phase == kSwoop && !fields->wr_swoop_slash) return kJdcKeyDive;
        if (phase == kSwoop || phase == kSwoopSlash) return kJdcKeySlash;
        return 0;
    }
    if (action == (uint32_t)kActFall && fields->wr_fs_fall) return kJdcKeyFall;
    fields->wr_fs_fall = 0;   // anything else after it (a cut, a landing, another move) ends it
    return 0;
}

// melee on the wall (or in the jump-out's grace): the Flying Swallow with the Yamato or Force Edge, Beowulf's bounce
// kick with Beowulf (the user, 2026-12-14: "only FE and Yamato get flying swallow, maybe the bounce kick for Beowulf as
// wall attack instead"), after the lock-on's target while lock-on is held. Returns whether one started
bool wall_attack(void* pl, VergilFields* fields) {
    const int weapon = held_weapon(pl);
    if (weapon == wp::kYamato || weapon == wp::kForceEdge) { swoop(pl, fields); return true; }
    if (weapon != wp::kBeowulf) return false;
    // the bounce's clip is an upward kick (the user, 2026-12-14: "the kick looks off cause it always points upwards"):
    // it only for a target above him by kWallBounceClimb or more; otherwise Starfall's dive off the wall
    constexpr float kWallBounceClimb = 0.17632698f;   // tan 10 deg
    const Vec3 direction = out_direction(pl, fields);
    float direction_values[3], point[3];
    store(direction_values, direction);
    void* target = lock_held(pl) ? api->players->lockon_current(pl, point) : nullptr;
    face(pl, yaw_of(direction));
    if (target) {
        const Vec3 to_target = sub(vec(point), vec(unit_pos(pl)));
        const float across = length({to_target.x, 0.0f, to_target.z});
        if (to_target.y >= across * kWallBounceClimb) { wall_bounce(pl, fields, target, direction_values); return true; }
    }
    wall_dive(pl, fields, target != nullptr);
    return true;
}

// the air Rising Star (kMotionRisingStar above): from the dive or its slash, carrying the dive's speed
void rising_star(void* pl, VergilFields* fields) {
    fields->wr_swoop_glide = at<float>(pl, pf::kMoveVel);
    float yaw;
    if (lock_held(pl) && lockon_yaw(pl, &yaw)) { face(pl, yaw); store(fields->wr_dir, {std::sin(yaw), 0.0f, std::cos(yaw)}); }
    play(pl, kMotionRisingStar, kRisingStarAttr, 3.0f, kRisingStarFrom);
    set_jump_stat(pl, false);
    vel_y(pl) = kRisingStarRise;
    acc_y(pl) = 0.0f;
    fields->bw_hit = 0;
    at<int>(pl, pf::kPhase) = kRisingStar;
}

void wall_run_tick(void* pl, uint32_t) {
    VergilFields* fields = fields_of(pl);
    if (!fields) return;
    int& phase = at<int>(pl, pf::kPhase);
    begin_tick(pl, fields);
    switch (phase) {
    case kEnter: {
        fields->wr_block = -1;
        fields->wr_lost = 0.0f;
        fields->wr_sink = 0.0f;
        set_jump_stat(pl, false);
        Wall wall;
        const Vec3 want = heading(pl, fields, false);
        if (!detect(pl, want, wall) && !detect(pl, facing(pl), wall)) { fall_after_move(pl, 0.0f); break; }
        steer(pl, fields, wall, want);
        face(pl, fields->wr_yaw);
        set_velocity(pl, {0.0f, 0.0f, 0.0f});
        play_run_cycle(pl, fields);
        phase = kRun;
        break;
    }
    case kRun: {
        if (pressed(pl, kBtnMelee) && wall_attack(pl, fields)) break;
        if (!(at<uint32_t>(pl, pf::kBtnOn) & kBtnJump)) { jump_out(pl, fields); break; }
        const Vec3 want = heading(pl, fields, true);
        Wall wall{vec(fields->wr_normal), vec(fields->wr_point)};
        if (detect(pl, want, wall)) {
            fields->wr_lost = 0.0f;
        } else {
            fields->wr_lost += delta(pl);
            if (fields->wr_lost > kLoseGrace) { jump_out(pl, fields); break; }
        }
        steer(pl, fields, wall, want);
        play_run_cycle(pl, fields);
        face(pl, fields->wr_yaw);
        const float speed = fields->wr_vertical ? kClimbSpeed : kRunSpeed;
        Vec3 velocity = sub(scale(vec(fields->wr_dir), speed), scale(vec(fields->wr_normal), kStickSpeed));
        if (fields->wr_vertical) {
            fields->wr_sink = 0.0f;
        } else {
            fields->wr_sink = std::fmin(fields->wr_sink + kRunGravity * delta(pl), kRunMaxSink);
            velocity.y = -fields->wr_sink;
        }
        set_velocity(pl, velocity);
        keep_off_wall(pl, fields);
        if (api->players->is_land(pl)) { api->players->set_action_land(pl); break; }
        open_cancels(pl);
        at<int>(pl, pf::kMotCncl + kCancelGun * kCancelSize + 4) = kCancelOpen;
        break;
    }
    case kSwoop: {
        at<uint32_t>(pl, pf::kActLimit) &= ~1u;   // no ground snap in the dive (see swoop)
        if (api->version >= kPassApi) api->players->no_push(pl, kPassFrames);
        const float time = fields->wr_swoop_time;
        const float down = -fields->wr_swoop_dip + 2.0f * fields->wr_swoop_dip * time / fields->wr_swoop_length;
        const float speed = swoop_speed(time, fields->wr_swoop_length, fields->wr_swoop_top);
        Vec3 velocity = scale(vec(fields->wr_dir), speed);
        velocity.y = down + (time < fields->wr_swoop_level ? fields->wr_swoop_climb : 0.0f);
        set_velocity(pl, velocity);
        at<float>(pl, pf::kMoveVel) = speed;   // the dive's speed, which Rising Star carries in (its stop="vel")
        at<float>(pl, pf::kMoveAngle) = yaw_of(vec(fields->wr_dir));
        const float next = time + delta(pl);
        if (std::floor(time / kSwoopAfterimageTicks) != std::floor(next / kSwoopAfterimageTicks) || time == 0.0f)
            api->players->afterimage(pl);
        if (time == 0.0f) {
            motion_effect(pl, kWorkDashTrail);
            player_fx_path(pl, kSwoopTrailPath, -1);
            play_sound(pl, kBankStyle, kSoundDash, pl, kSoundJoint);
            play_sound(pl, kBankStyle, kSoundWoosh, pl, kSoundJoint);
            play_sound(pl, kBankCore, kSoundDashVoice);
        }
        if (std::floor(time / kSwoopFlashTicks) != std::floor(next / kSwoopFlashTicks) || time == 0.0f)
            motion_effect(pl, kWorkDashFlash);
        fields->wr_swoop_time = time + delta(pl);
        if (!fields->wr_swoop_slash && frame(pl) >= kDashRestartFrame) play(pl, swoop_motion(pl), kAttrNoRootTravel, 0.0f, 0.0f);
        if (!fields->wr_swoop_slash && fields->wr_swoop_length - fields->wr_swoop_time <= kSlashLead) {
            play(pl, slash_motion(pl), kAttrNoRootTravel, 2.0f, kSlashStartFrame);
            fields->wr_swoop_slash = 1;
        }
        // Rising Star takes a second melee press in the dive or its slash, before or after the hit (the user,
        // 2026-12-14: "flying swallow just defaults to rising star on hit now": melee held since the start was the
        // starting press still down when the dash's hit landed)
        // ...from its kRisingStarPressFrom-th frame (the user, 2026-12-17: a Rapid Slash away from the enemy into it
        // set Rising Star off: its mashed presses landed in the swoop's first frames)
        if (pressed(pl, kBtnMelee) && fields->wr_swoop_time >= kRisingStarPressFrom) fields->wr_swoop_melee = 1;
        if (rising_star_wanted(pl, fields)) { rising_star(pl, fields); break; }
        if (cut_begin(pl, fields)) break;
        if (landed(pl)) { api->players->set_action_land(pl); break; }
        if (fields->wr_swoop_time >= fields->wr_swoop_length) {   // arrived: the slash finishes as he glides on
            if (!fields->wr_swoop_slash) { play(pl, slash_motion(pl), kAttrNoRootTravel, 2.0f, kSlashStartFrame); fields->wr_swoop_slash = 1; }
            fields->wr_swoop_glide = swoop_speed(fields->wr_swoop_length, fields->wr_swoop_length, fields->wr_swoop_top) * kSwoopCarry;
            vel_y(pl) = std::fmin(vel_y(pl), kSwoopExitRise);
            at<int>(pl, pf::kPhase) = kSwoopSlash;
        }
        break;
    }
    case kSwoopSlash: {
        at<uint32_t>(pl, pf::kActLimit) &= ~1u;
        if (api->version >= kPassApi) api->players->no_push(pl, kPassFrames);
        fields->wr_swoop_glide *= std::pow(kSlashGlideDecay, delta(pl));
        Vec3 velocity = scale(vec(fields->wr_dir), fields->wr_swoop_glide);
        velocity.y = std::fmax(vel_y(pl) + kSlashGravity * delta(pl), -kSlashMaxFall);
        set_velocity(pl, velocity);
        at<float>(pl, pf::kMoveVel) = fields->wr_swoop_glide;
        if (pressed(pl, kBtnMelee)) fields->wr_swoop_melee = 1;
        if (rising_star_wanted(pl, fields)) { rising_star(pl, fields); break; }
        if (cut_begin(pl, fields)) break;
        if (landed(pl)) { api->players->set_action_land(pl); break; }
        if (frame(pl) >= kSlashOpenCancels) open_all_cancels(pl);
        if (frame(pl) >= kSlashRelease) {
            // the fall's own horizontal model (its speed and direction) carries what's left of the glide
            at<float>(pl, pf::kMoveVel) = fields->wr_swoop_glide;
            at<float>(pl, pf::kMoveAcc) = 0.0f;
            at<float>(pl, pf::kJumpAng) = yaw_of(vec(fields->wr_dir));
            fields->wr_fs_fall = 1;   // its Judgement Cut window stays open in the fall
            fall_after_move(pl, vel_y(pl));
        }
        break;
    }
    case kRisingStar: {
        at<uint32_t>(pl, pf::kActLimit) &= ~1u;
        fields->wr_swoop_glide *= std::pow(kRisingStarDrift, delta(pl));
        float yaw;
        if (held_lockon_yaw(pl, &yaw)) store(fields->wr_dir, {std::sin(yaw), 0.0f, std::cos(yaw)});
        Vec3 velocity = scale(vec(fields->wr_dir), fields->wr_swoop_glide);
        velocity.y = vel_y(pl) + kRisingStarGravity * delta(pl);
        set_velocity(pl, velocity);
        at<float>(pl, pf::kMoveVel) = fields->wr_swoop_glide;
        if (landed(pl)) { api->players->set_action_land(pl); break; }
        if (frame(pl) >= kRisingStarCancels) open_all_cancels(pl);
        if (motion_end(pl)) fall_after_move(pl, vel_y(pl));
        break;
    }
    case kJumpOut:
        if (frame(pl) < kSwoopGrace && pressed(pl, kBtnMelee) && wall_attack(pl, fields)) break;
        if (vel_y(pl) < -kJumpOutMaxFall) vel_y(pl) = -kJumpOutMaxFall;
        if (frame(pl) >= kJumpOutRecovery) open_all_cancels(pl);
        if (landed(pl)) { api->players->set_action_land(pl); break; }
        if (motion_end(pl)) fall_after_move(pl, vel_y(pl));
        break;
    }
    end_tick(pl, fields);
}


} // namespace

uint32_t wall_run_jdc_key(void* pl) { return jdc_key(pl); }

// each tick before his action (slots.cpp): a jump press in the air with a wall at his hip starts the run (WallRun's
// entry: the game's checkWallJumpBegin with a longer reach)
// whatever he's doing in the air (the user, 2026-12-14: "should let him wall run whenever he presses jump near a wall
// regardless of jump condition": before, only from a jump / fall / enemy step, or an attack with its jump window open),
// except while hit, down, grabbed or dead (uActor::mActorStatus)
constexpr uint32_t kNoWallRunStatus = DMC4_AS_DAMAGE | DMC4_AS_DOWN | DMC4_AS_GRAB | DMC4_AS_DEAD;
void wall_run_update(void* pl, VergilFields*) {
    if (!pressed(pl, kBtnJump) || api->players->is_land(pl)) return;
    const int action = at<int>(pl, pf::kAction);
    if (action == kActAttack && at<uint32_t>(pl, pf::kAtckId) == kIdWallRun) return;
    if (api->game->actor_status(pl) & kNoWallRunStatus) return;
    if (!available(pl)) return;
    const Vec3 forward = facing(pl);
    const Vec3 hip = add(vec(unit_pos(pl)), scale(kUp, kCheckHeight));
    float from[3], to[3], hit[3];
    uint32_t surface = 0;
    store(from, sub(hip, scale(forward, kCheckReach)));
    store(to, add(hip, scale(forward, kCheckReach)));
    if (!api->players->line_cast_surface(from, to, kWallFilter, hit, nullptr, &surface) || (surface & 1)) return;
    api->players->set_action_atck(pl, kIdWallRun);
}

void register_wall_run() {
    if (api->version < kApiVersion) {
        api->log(self, DMC4_LOG_WARN, "wall run: dmc4_hook's plugin API is older than 29, so no wall run");
        return;
    }
    g_motion_set = api->players->motion_set_add(self, "Vergil", kBodyLmt, kCoatLmt);
    api->players->add_move(self, character, kIdWallRun, &wall_run_tick);
}
