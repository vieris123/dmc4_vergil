// wallrun.cpp: his own wall run (ours, the user 2026-12-14: "should give him native wallrun, rather than going through
// the hook mod"). dmc4_hook's WallRun mod skips plugin characters; this is its run for him, with its detection,
// steering and numbers (dmc4_hook mods/WallRun.cpp), as one coded attack: a jump press in the air near a wall starts
// it, he runs along the wall (or climbs it when heading into it) while jump is held, and letting go (or losing the
// wall) kicks him off it with the jump-out. It costs no air hike or wall jump.
// His animation: motion\pl030\pl030_wallrun.lmt (+ the coat's), WallRun's cycles with his grip on the sheathed Yamato
// (Albam-side): blocks 0 run right, 1 run left, 2 climb, 3 jump-out after a right-hand wall, 4 after a left-hand one.
// Melee on the wall: the Flying Swallow (ours, the user 2026-12-14: "give him a wall run attack, like ryu's flying
// swallow from NG, reuse the dash during rapid slash for it, give it an undercurve trajectory"): Rapid Slash's dash
// motion (0x11D, its hit from its own events) off the wall toward the held lock-on target (else out from the wall and
// along the run) at the dash's speed, along a curve dipping kSwoopDepth below the straight line halfway and coming back
// up to the target's height; then the fall, rising out of the curve. A hit with melee held since it started goes on
// into Rising Star (Rasen Tensho, 30), as Rapid Slash's dash does ("wall run attack follows into rising star").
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
constexpr float kDegrees = 0.017453292f;
constexpr int kMotionDash = 0x11D;            // Rapid Slash's dash (bank 1, pl030_10's 0x1D; MoveDef 0x82)
constexpr float kSwoopSpeed = 81.818f;        // ... its speed, cm a tick (SE SprintIAI Range / Time)
constexpr float kSwoopMin = 6.0f, kSwoopMax = 14.0f;   // its length in ticks (6 = the dash's own), by the distance
constexpr float kSwoopNoTarget = 8.0f;
constexpr float kSwoopDepth = 150.0f;         // cm below the straight line at its middle, at most ...
constexpr float kSwoopClearance = 40.0f;      // ... keeping its lowest point this far above the floor under him
constexpr uint32_t kGroundFilter = 0x80800;   // the ground, as the game's floor casts
constexpr float kSwoopOut = 0.5f;             // without a target: this much out from the wall, the rest along the run
constexpr uint32_t kIdRisingStar = 30;
constexpr float kSwoopAfterimageTicks = 2.0f; // an afterimage this often along the dive (NG's Flying Swallow; the user:
                                              // "should give it after images too to complete the NG nod")        // Rasen Tensho (MoveDef vergil_030_yamato_rasentensho)

enum Phase : int { kEnter = 0, kRun = 1, kJumpOut = 2, kSwoop = 3 };

int g_motion_set = 0;   // api->players->motion_set_add's handle, 0 = none (an older hook)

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

// the Flying Swallow's start: its direction and length, the dash motion
void swoop(void* pl, VergilFields* fields) {
    const Vec3 position = vec(unit_pos(pl));
    float target[3];
    Vec3 flat;
    float climb = 0.0f, ticks = kSwoopNoTarget;
    if (api->players->lockon_current(pl, target)) {
        const Vec3 to_target = sub(vec(target), position);
        flat = {to_target.x, 0.0f, to_target.z};
        ticks = std::fmin(std::fmax(length(flat) / kSwoopSpeed, kSwoopMin), kSwoopMax);
        climb = to_target.y;
    } else {
        flat = add(scale(vec(fields->wr_normal), kSwoopOut), scale(vec(fields->wr_dir), 1.0f - kSwoopOut));
        flat.y = 0.0f;
    }
    if (length(flat) < 1e-3f) flat = vec(fields->wr_normal);
    flat = normalized(flat);
    store(fields->wr_dir, flat);
    fields->wr_swoop_time = 0.0f;
    fields->wr_swoop_length = ticks;
    // the dip, shallow enough that its middle (the straight line's halfway height, less the dip) stays off the floor
    float depth = kSwoopDepth;
    float from[3], down[3], floor_hit[3];
    store(from, position);
    store(down, sub(position, scale(kUp, 5000.0f)));
    if (api->players->line_cast(from, down, kGroundFilter, floor_hit)) {
        const float room = position.y + climb * 0.5f - floor_hit[1] - kSwoopClearance;
        depth = std::fmax(0.0f, std::fmin(depth, room));
    }
    fields->wr_swoop_dip = 4.0f * depth / ticks;   // vy(t) = -dip + 2 dip t / T: down kSwoopDepth at T / 2, back by T
    fields->wr_swoop_climb = climb / ticks;
    fields->wr_swoop_melee = 1;
    fields->bw_hit = 0;   // its own hits from here (hit_message, slots.cpp)
    face(pl, yaw_of(flat));
    play(pl, kMotionDash, kAttrNoRootTravel, 0.0f, 0.0f);
    fields->wr_block = -1;
    at<int>(pl, pf::kPhase) = kSwoop;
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
        if (pressed(pl, kBtnMelee)) { swoop(pl, fields); break; }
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
        if (api->players->is_land(pl)) api->players->set_action_land(pl);
        break;
    }
    case kSwoop: {
        const float time = fields->wr_swoop_time;
        const float down = -fields->wr_swoop_dip + 2.0f * fields->wr_swoop_dip * time / fields->wr_swoop_length;
        Vec3 velocity = scale(vec(fields->wr_dir), kSwoopSpeed);
        velocity.y = down + fields->wr_swoop_climb;
        set_velocity(pl, velocity);
        at<float>(pl, pf::kMoveVel) = kSwoopSpeed;   // the dash's speed, which Rising Star carries in (its stop="vel")
        at<float>(pl, pf::kMoveAngle) = yaw_of(vec(fields->wr_dir));
        if (std::floor(time / kSwoopAfterimageTicks) != std::floor((time + delta(pl)) / kSwoopAfterimageTicks) || time == 0.0f)
            api->players->afterimage(pl);
        fields->wr_swoop_time = time + delta(pl);
        if (!(at<uint32_t>(pl, pf::kBtnOn) & kBtnMelee)) fields->wr_swoop_melee = 0;
        if (fields->bw_hit && fields->wr_swoop_melee) { api->players->set_action_atck(pl, kIdRisingStar); break; }
        if (landed(pl)) { api->players->set_action_land(pl); break; }
        if (fields->wr_swoop_time >= fields->wr_swoop_length) {
            at<float>(pl, pf::kMoveVel) = 0.0f;   // the fall keeps none of the dash's speed: he rises out and drops
            fall_after_move(pl, vel_y(pl));
        }
        break;
    }
    case kJumpOut:
        if (vel_y(pl) < -kJumpOutMaxFall) vel_y(pl) = -kJumpOutMaxFall;
        if (frame(pl) >= kJumpOutRecovery) open_all_cancels(pl);
        if (landed(pl)) { api->players->set_action_land(pl); break; }
        if (motion_end(pl)) fall_after_move(pl, vel_y(pl));
        break;
    }
    end_tick(pl, fields);
}

constexpr int kCancelJump = 4;   // mMotCncl[C_JUMP]

} // namespace

// each tick before his action (slots.cpp): a jump press in the air with a wall at his hip starts the run (WallRun's
// entry: the game's checkWallJumpBegin with a longer reach), from a jump, a fall, or a move whose jump window is open
void wall_run_update(void* pl, VergilFields*) {
    if (!pressed(pl, kBtnJump) || api->players->is_land(pl)) return;
    const int action = at<int>(pl, pf::kAction);
    if (action == kActAttack && at<uint32_t>(pl, pf::kAtckId) == kIdWallRun) return;
    const bool airborne_idle = action == kActJump || action == kActJumpAir || action == kActFall || action == kActSideJump ||
                               action == kActEnemyStep || action == kActBwJump || action == kActBwJumpAir;
    const bool jump_window = at<int>(pl, pf::kMotCncl + kCancelJump * 0x2C + 4) == 2;
    if (!airborne_idle && !(action == kActAttack && jump_window)) return;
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
