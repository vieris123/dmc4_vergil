"""Starfall's dive glow for the Starfall bounce: effect\\efl\\pl030\\ec130_13v0 with every record on joint 0 (the hips: the
white streaks, the glow and its haze) moved onto his kicking foot (FOOT, at its centre: "make it align with his foot", the
user 2026-12-14; pitching them on the hips pointed them past him) and turned away from the enemy (ENEMY_IN_FOOT), and every record's
WaitFrame less WAIT_SHIFT (Starfall spawns it at the start of its 19-frame hang,
so the glow waited out the bounce's whole flight), written as ec130_13v0_up.efl. The bounce (beowulf.cpp, kReflectTrailPath) spawns it following him as
Starfall spawns the original. The user (2026-12-14): "reuse the starfall trail ? just angle it upwards", "I mean the
white glow".

    python make_bounce_trail.py <game nativePC> [<more nativePC folders to copy it to> ...]
"""
import math
import os
import sys

ALBAM_MTFW = r"E:\DMC mod stuffs\blender_addon\addons\albam\engines\mtfw"
SOURCE = r"effect\efl\pl030\ec130_13v0.efl"
TARGET = r"effect\efl\pl030\ec130_13v0_up.efl"
JOINT = 0
FOOT = 16              # foot_r: Starfall's own leg records are on the right leg (14 / 15)
# Measured in the game at the bounce's held frame (25), the enemy he flies at (its position + 80 cm) is ENEMY_IN_FOOT in
# the foot's frame. Every moved record gets the same turn before its own (so they keep their places to each other), the
# one taking the sticks (Polyline LENGTH, drawn along their LineRot axis, generator -z = STICK; the LineDirAxisType 4
# ones too: their particles don't move, so they keep that axis) straight away from the enemy, a jet behind the kick.
# The user 2026-12-14: "point it toward the enemy" (it then ran through the enemy), "whole thing should be flipped 180";
# a separate turn for the LineDirAxisType 4 sticks (generator +y, Albam's preview) put them 90 degrees out.
ENEMY_IN_FOOT = (-0.148, -0.989, 0.01)
STICK = (0.0, 0.0, -1.0)
WAIT_SHIFT = 19        # frames of Starfall's hang the records wait out


def quat_multiply(first, second):   # x y z w, first * second
    first_x, first_y, first_z, first_w = first
    second_x, second_y, second_z, second_w = second
    return [first_w * second_x + first_x * second_w + first_y * second_z - first_z * second_y,
            first_w * second_y - first_x * second_z + first_y * second_w + first_z * second_x,
            first_w * second_z + first_x * second_y - first_y * second_x + first_z * second_w,
            first_w * second_w - first_x * second_x - first_y * second_y - first_z * second_z]


def quat_rotate(quat, vector):   # x y z w
    quat_x, quat_y, quat_z, quat_w = quat
    vector_x, vector_y, vector_z = vector
    twice_x = 2 * (quat_y * vector_z - quat_z * vector_y)
    twice_y = 2 * (quat_z * vector_x - quat_x * vector_z)
    twice_z = 2 * (quat_x * vector_y - quat_y * vector_x)
    return [vector_x + quat_w * twice_x + quat_y * twice_z - quat_z * twice_y,
            vector_y + quat_w * twice_y + quat_z * twice_x - quat_x * twice_z,
            vector_z + quat_w * twice_z + quat_x * twice_y - quat_y * twice_x]


def unit(vector):
    length = math.sqrt(sum(component * component for component in vector))
    return [component / length for component in vector]


def shortest_arc(start, end):   # x y z w turning direction start onto end
    start, end = unit(start), unit(end)
    cross = [start[1] * end[2] - start[2] * end[1], start[2] * end[0] - start[0] * end[2],
             start[0] * end[1] - start[1] * end[0]]
    return unit(cross + [1.0 + sum(first * second for first, second in zip(start, end))])


def main(game_root, *copies):
    sys.path.insert(0, ALBAM_MTFW)
    from efl import edit, model
    effect = model.EffectList.from_bytes(open(os.path.join(game_root, SOURCE), "rb").read())
    reference = next(edit.block_props(record.gen)["Quat"] for record in effect.records
                     if record.gen is not None and record.ptcl is not None and record.ptcl.type == 1
                     and edit.block_props(record.gen).get("ParentNo") == JOINT
                     and edit.block_props(record.ptcl).get("LineDirAxisType") == 6)
    turn = shortest_arc(quat_rotate(reference, STICK), [-component for component in ENEMY_IN_FOOT])
    done = set()
    turned = 0
    for record in effect.records:
        generator = record.gen
        if generator is None or id(generator) in done:
            continue
        done.add(id(generator))
        props = edit.block_props(generator)
        wait = list(props["WaitFrame"])
        wait[0] = max(0, wait[0] - WAIT_SHIFT)
        props["WaitFrame"] = wait
        if props.get("ParentNo") != JOINT:
            changes, problems = edit.apply_props(generator, props)
            if problems:
                raise SystemExit("generator: %s" % problems)
            continue
        props["ParentNo"] = FOOT
        props["Pos"] = [0.0, 0.0, 0.0] + list(props["Pos"][3:])
        props["Quat"] = quat_multiply(turn, list(props["Quat"]))
        changes, problems = edit.apply_props(generator, props)
        if problems:
            raise SystemExit("generator: %s" % problems)
        turned += 1
    data = effect.to_bytes()
    model.EffectList.from_bytes(data)   # reads back
    for root in (game_root,) + copies:
        out = os.path.join(root, TARGET)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        open(out, "wb").write(data)
        print("wrote", out)
    print("moved %d generators onto joint %d" % (turned, FOOT))


if __name__ == "__main__":
    main(*sys.argv[1:])
