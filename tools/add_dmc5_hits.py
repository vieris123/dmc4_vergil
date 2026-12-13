"""Vergil's DMC5 moves' hits (Void Slash, Aerial Cleave) as DX9 attack data: new pl030.atk entries, pl030.col groups and
pl030.idx rows, appended after Albam's conversion (and patch_atk.py). Shapes and damage come from DMC5's request sets
(collision\\charactercollider\\player\\pl0800.rcol.10, read by dmc5_rcol.py into pl0800_rcol.json); the reactions are
DX9's, picked per hit below. Notes: E:\\DMC mod stuffs\\Vibed\\Vergil\\dmc5_moves.md.

Each hit is an entry named "DMC5-..." with its own .col group and .idx row; shell hits (the plugin's shells) are
pl030Shl.atk entries on existing pl030Shl.col groups. Running it again replaces them in place
(same indices), so the LMT events that name the rows stay valid. Prints the rows for the LMT events.

    python add_dmc5_hits.py <src nativePC> <out nativePC> [<pl0800_rcol.json>]

DMC5 -> DX9:
- DMC5 shapes are in metres on a joint (Y up, +Z forward, as DX9): R_WeaponHand -> joint 150 (Yamato's grip, the same
  frame: Albam-side's retarget, 2026-12-13); root / Null_Offset / none -> -1 (model space). x 100 to cm.
- The Concentration level 2 request sets (集中2): the port keeps level 2's values.
- Damage as DMC5's (its values are within ~20 % of SE's on the moves both have).
"""
import json
import os
import sys

DMC4XML = r"E:\DMC mod stuffs\blender_addon\addons\albam\albam_vendor"
RCOL_JSON = r"E:\DMC mod stuffs\dmc5_vergil\dump\pl0800_rcol.json"
JOINTS = {"R_WeaponHand": 150, "root": -1, "Null_Offset": -1, "": -1}
MODEL_SPACE = 0xFFFFFFFF
ATTACK_FLAG = 0x1        # .col group flag: attack

# name: (DMC5 request set, template pl030.atk entry, overrides); the template gives the fields DMC5 has no
# counterpart for (hit sound, stylish, hit stop, attack level ...)
HITS = [
    # Void Slash: the cut on the blade and DMC5's "insurance" area in front (frames 40 / 41-46). DMC5 adds 120
    # frames of hit stop (the time stop): SE's slow at rate 0 for 120 frames (sdk/HitSlow).
    ("DMC5-VS-blade", 591, 25, dict(damage_type_b=2, attack_lv_b=0, slow_rate=0.0, slow_timer=120)),
    ("DMC5-VS-area", 594, 25, dict(damage_type_b=2, attack_lv_b=0, slow_rate=0.0, slow_timer=120)),
    # spare (the LMT's first pull, a knockback toward him; the user, 2026-12-13: no knockback): no event uses its row
    # now (the rift shell pulls, SHELL_HITS below); kept so the rows after it keep their indices
    ("DMC5-VS-pull", 597, 22, dict(damage_type_b=2, attack_lv_b=0, blown_angle_type=0, slow_rate=1.0, slow_timer=0)),
    # Aerial Cleave: the hover's small hit (Start 5-8), the dive dragging enemies down (Loop), the landing slam
    # bouncing them (Finish 1-4: a launch kept low by sdk/BlownRate, height x rate^2: 0.6 = 36 %; the user: "raise the
    # bounce", 2026-12-13, from 0.4)
    ("DMC5-AC-hover", 584, 28, dict(damage_type_b=2, attack_lv_b=0, slow_rate=1.0, slow_timer=0)),
    ("DMC5-AC-dive", 585, 32, dict(damage=10.0, damage_type_b=5, attack_lv_b=2)),
    ("DMC5-AC-slam", 586, 138, dict(damage_type_b=4, attack_lv_b=2, blown_spd_y_rate=0.6)),   # 0.4 -> 0.6: the user
]


# pl030Shl.atk entries (the owner's <shells> files: the plugin's shells hit with them): name, DMC5 request set,
# template entry, overrides. Void Slash's rift (the plugin's dmc5.cpp) collapses at the sheathe with this hit (DMC5's
# suction set: 200 damage) on pl030Shl group 14 (Round Trip's 5 m pull sphere): a normal hit whose slow timer 0 ends
# the time stop; the pull itself is the plugin's (the struck enemy's velocity, CustomProjectile's black-hole force).
SHELL_HITS = [
    # no reaction at all (interrupt, blown level and damage type B 0: CustomProjectile's black-hole entry
    # Collision\vieris is the same): the enemy stays in its own state, which moves it by the velocity the pull sets;
    # a flinch ignores it (the first try, 2026-12-13: the velocity was set, the Scarecrow didn't move)
    ("DMC5-VS-pull", 597, 31, dict(damage_type_b=0, attack_lv_b=0, attack_lv_i=0, blown_angle_type=0, slow_rate=1.0,
                                   slow_timer=0)),
    # the pulses after it (the black hole's re-hits): light damage, no reaction
    ("DMC5-VS-pulse", 597, 31, dict(damage=10.0, damage_type_b=0, attack_lv_b=0, attack_lv_i=0, blown_angle_type=0,
                                    slow_rate=1.0, slow_timer=0)),
]


def request_set(rcol, request_id):
    entry = rcol["request_sets"][str(request_id)]
    class_name, fields = next(iter(entry["user_data"].items()))
    if "AttackUserData" not in class_name:
        raise SystemExit("request set %d isn't an attack (%s)" % (request_id, class_name))
    return entry, fields


def shapes_of(entry):
    from dmc4xml import col
    shapes = []
    for shape in entry["shapes"]:
        if shape["kind"] not in ("sphere", "continuous_sphere"):
            raise SystemExit("request set %s: shape kind %s not handled" % (entry["id"], shape["kind"]))
        joint = JOINTS.get(shape["joint"])
        if joint is None:
            raise SystemExit("request set %s: joint %s has no DX9 joint" % (entry["id"], shape["joint"]))
        center_cm = tuple(value * 100.0 for value in shape["center"])
        shapes.append(col.Shape(type=col.SPHERE, bone0=MODEL_SPACE if joint < 0 else joint, bone1=0,
                                radius=shape["radius"] * 100.0, pos0=center_cm + (0.0,)))
    return shapes


def read_idx(path):
    lines = open(path, "rb").read().decode("ascii").replace("\r", "").split("\n")
    count = int(lines[0])
    rows = [[int(field) for field in line.split("\t") if field != ""] for line in lines[1:1 + count]]
    return rows


def write_idx(path, rows):
    text = "%d\r\n" % len(rows) + "".join("\t".join(str(field) for field in row) + "\t\r\n" for row in rows) + "$End\r\n"
    open(path, "wb").write(text.encode("ascii"))


def main(src_root, dst_root, rcol_path=RCOL_JSON):
    sys.path.insert(0, DMC4XML)
    from dmc4xml import atk, col
    rcol = json.load(open(rcol_path, encoding="utf-8"))
    source = lambda name: os.path.join(src_root, "Collision", name)
    attack_data = atk.read(open(source("pl030.atk"), "rb").read())
    shape_data = col.read(open(source("pl030.col"), "rb").read())
    rows = read_idx(source("pl030.idx"))
    entries = attack_data.entries
    names = [entry.name for entry in entries]
    print("row  entry group  hit")
    for name, request_id, template_index, overrides in HITS:
        request, fields = request_set(rcol, request_id)
        template = entries[template_index]
        if name in names:
            entry_index = names.index(name)
        else:
            entry_index = len(entries)
            entries.append(template.copy())
            names.append(name)
        entry = entries[entry_index]
        entry.words = list(template.words)
        entry.ext_raw = template.ext_raw
        entry.name_raw = name.encode("ascii").ljust(len(template.name_raw), b"\0")
        entry.damage = fields["DamageValue"]
        for field, value in overrides.items():
            setattr(entry, field, value)
        group = col.Group(kind=0, flags=ATTACK_FLAG, shapes=shapes_of(request))
        row_index = next((index for index, row in enumerate(rows) if row[2] == entry_index), None)
        if row_index is None:
            shape_data.groups.append(group)
            group_index = len(shape_data.groups) - 1
            rows.append([0, group_index, entry_index, -1, 0])
            row_index = len(rows) - 1
        else:
            group_index = rows[row_index][1]
            shape_data.groups[group_index] = group
        print("%3d  %5d %5d  %-14s DMC5 %d %s: %.0f damage, type B %d, blown lv %d, %d shapes" % (
            row_index, entry_index, group_index, name, request_id, request["name"], entry.damage,
            entry.damage_type_b, entry.attack_lv_b, len(group.shapes)))
    shell_data = atk.read(open(source("pl030Shl.atk"), "rb").read())
    shell_names = [entry.name for entry in shell_data.entries]
    for name, request_id, template_index, overrides in SHELL_HITS:
        request, fields = request_set(rcol, request_id)
        template = shell_data.entries[template_index]
        if name in shell_names:
            entry_index = shell_names.index(name)
        else:
            entry_index = len(shell_data.entries)
            shell_data.entries.append(template.copy())
            shell_names.append(name)
        entry = shell_data.entries[entry_index]
        entry.words = list(template.words)
        entry.ext_raw = template.ext_raw
        entry.name_raw = name.encode("ascii").ljust(len(template.name_raw), b"\0")
        entry.damage = fields["DamageValue"]
        for field, value in overrides.items():
            setattr(entry, field, value)
        print("shell entry %d  %-14s DMC5 %d: %.0f damage, type B %d" % (
            entry_index, name, request_id, entry.damage, entry.damage_type_b))
    if any(row[1] >= len(shape_data.groups) or row[2] >= len(entries) for row in rows):
        raise SystemExit("an .idx row names a missing .col group or .atk entry")
    out = lambda name: os.path.join(dst_root, "Collision", name)
    os.makedirs(os.path.dirname(out("pl030.atk")), exist_ok=True)
    written_atk = atk.write(attack_data)
    atk.read(written_atk)
    written_col = col.write(shape_data)
    col.read(written_col)
    written_shell = atk.write(shell_data)
    atk.read(written_shell)
    open(out("pl030Shl.atk"), "wb").write(written_shell)
    open(out("pl030.atk"), "wb").write(written_atk)
    open(out("pl030.col"), "wb").write(written_col)
    write_idx(out("pl030.idx"), rows)
    print("wrote", out("pl030.atk"), out("pl030.col"), out("pl030.idx"))


if __name__ == "__main__":
    main(*sys.argv[1:])
