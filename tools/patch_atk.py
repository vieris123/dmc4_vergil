"""Vergil's attack data with the plugin's changes (nativePC\\Collision\\pl030.atk and pl030Shl.atk), from Albam's
conversion. Each edit sets fields, so running it on an already patched file changes nothing.

- pl030.atk 37 / 38 (YAMATO-sissou-A / -B, the human Rapid Slash's dash and end hits): blown level 2 -> 0 and damage
  type B 5 -> 0, a normal hit (the interrupt gauge's flinch, as combo A's entries). SE's 2 / 5 knock a Scarecrow down
  on the first hit (its blown limit at level 2 is 1). The user (2026-12-13): "should change from knock down to normal
  hit"; damage type B 0 alone still went through the blown reaction ("knocked back"), so the blown level goes too.
- pl030Shl.atk 17 (SE's unused "nouse"): the human-form Rapid Slash marks' impact (ours; the DT marks use entry 6,
  which launches). Entry 49 (the DT sprint's mark entry, 50 damage) with no blown level and damage type 0. The user
  (2026-12-13): "no embedded blade + launch in human mode, just attacks". The plugin's cb::kHumanImpactAtk.

Run it again after Albam re-converts either file (the game folder copy is overwritten by both).

    python patch_atk.py <game nativePC> <out nativePC>
"""
import os
import sys

DMC4XML = r"E:\DMC mod stuffs\blender_addon\addons\albam\albam_vendor"
RAPID_SLASH_ENTRIES = (37, 38)
HUMAN_MARK_ENTRY, HUMAN_MARK_SOURCE = 17, 49
HUMAN_MARK_NAME = b"YAMATO-iai-hum"


def patch_file(src_root, dst_root, name, edit):
    from dmc4xml import atk
    src = os.path.join(src_root, "Collision", name)
    data = atk.read(open(src, "rb").read())
    edit(data.entries)
    out = os.path.join(dst_root, "Collision", name)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    written = atk.write(data)
    atk.read(written)   # reads back
    open(out, "wb").write(written)
    print("wrote", out)


def body_edits(entries):
    for index in RAPID_SLASH_ENTRIES:
        entry = entries[index]
        print("  pl030 %d %s: blown level %d -> 0, damage type B %d -> 0" % (
            index, entry.name, entry.attack_lv_b, entry.damage_type_b))
        entry.attack_lv_b = 0
        entry.damage_type_b = 0


def shell_edits(entries):
    source, target = entries[HUMAN_MARK_SOURCE], entries[HUMAN_MARK_ENTRY]
    target.name_raw = HUMAN_MARK_NAME.ljust(len(source.name_raw), b"\0")
    target.words = list(source.words)
    target.ext_raw = source.ext_raw
    target.attack_lv_b = 0
    target.damage_type_b = 0
    print("  pl030Shl %d: entry %d's values, blown level 0, damage type B 0 (damage %.0f, interrupt level %d)" % (
        HUMAN_MARK_ENTRY, HUMAN_MARK_SOURCE, target.damage, target.attack_lv_i))


def main(src_root, dst_root):
    sys.path.insert(0, DMC4XML)
    patch_file(src_root, dst_root, "pl030.atk", body_edits)
    patch_file(src_root, dst_root, "pl030Shl.atk", shell_edits)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
