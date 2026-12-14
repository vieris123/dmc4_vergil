"""Vergil's attack data with the plugin's changes (nativePC\\Collision\\pl030.atk and pl030Shl.atk), from Albam's
conversion. Each edit sets fields, so running it on an already patched file changes nothing.

- pl030.atk 37 / 38 (YAMATO-sissou-A / -B, the human Rapid Slash's dash and end hits): blown level 2 -> 0 and damage
  type B 5 -> 0, a normal hit (the interrupt gauge's flinch, as combo A's entries). SE's 2 / 5 knock a Scarecrow down
  on the first hit (its blown limit at level 2 is 1). The user (2026-12-13): "should change from knock down to normal
  hit"; damage type B 0 alone still went through the blown reaction ("knocked back"), so the blown level goes too.
- pl030Shl.atk 17 (SE's unused "nouse"): the human-form Rapid Slash marks' impact (ours; the DT marks use entry 6,
  which launches). Entry 49 (the DT sprint's mark entry, 50 damage) with no blown level and damage type 0. The user
  (2026-12-13): "no embedded blade + launch in human mode, just attacks". The plugin's cb::kHumanImpactAtk.
- pl030.atk 87 (BEO-流星脚2f, Starfall's landing hit): blown level 2 -> 3 and damage type B 4 -> 8, Nero's Shuffle
  (pl000.atk RED-Surren_00 / _01: blown level 3, type B 8), so the landing knocks the enemy away instead of launching it.
  The user (2026-12-14): "gotta change starfall land hit reaction to that of shuffle", "right now it just launches up".
- pl030Shl.atk 18 (SE's "nouse"): the Starfall bounce's hit (ours, the user 2026-12-14: "it still has no hitbox"):
  pl030.atk 86's values (BEO-流星脚2, Starfall's landing hit: 130 damage), named BEO-SF-reflect, as a normal hit (blown
  level 0, damage type B 0, as the human Rapid Slash's) with a high flinch (interrupt level 3): "should use normal hits
  with high flinch" (the user, 2026-12-14). The plugin's StarfallReflect shell carries it on pl030Shl group 0, a new group
  every few ticks (beowulf.cpp kReflectAtk).
- pl030Shl.atk 0-5 (Judgement Cut Lv1-3 and their finishers): interrupt level (the flinch) 1 -> 2 on the cut hits,
  2 -> 3 on the finishers, so a cut stops enemies that shrug off SE's level 1 (Frosts). Blown level and damage type B
  stay SE's. The user (2026-12-13): "jdc needs more stopping power, it's failing to hover even frosts", "I meant
  raising the flinch value" (not lift).

- pl030Shl.atk 24 (SE's "nouse"): the air taunt's thrown summoned swords (ours, the user 2026-12-14: "make it pull the
  enemy like luci air throw"): the single sword's level-3 entry 34 with dmc4_hook's Lucifer air throw's hit (its pin
  flags 8 | 0x10, mods/PinProperties.cpp: interrupt level 2, blown level 2, damage type B 8, knock direction 2), named
  SS-taunt-pull. Knock direction 2 is dmc4_hook's own (mods/PullKnockback, sdk/KnockDirection): toward player 1.
  The plugin's kThrowAtk (slots.cpp).

Run it again after Albam re-converts either file (the game folder copy is overwritten by both).

    python patch_atk.py <game nativePC> <out nativePC>
"""
import os
import sys

DMC4XML = r"E:\DMC mod stuffs\blender_addon\addons\albam\albam_vendor"
RAPID_SLASH_ENTRIES = (37, 38)
STARFALL_LANDING_ENTRY = 87
REFLECT_ENTRY, REFLECT_SOURCE = 18, 86   # pl030Shl.atk 18 <- pl030.atk 86
REFLECT_NAME = b"BEO-SF-reflect"
REFLECT_BLOWN_LEVEL, REFLECT_DAMAGE_TYPE_B, REFLECT_INTERRUPT = 0, 0, 3
REFLECT_HIT_STOP = 2   # a multi hit: Starfall's landing's 7 froze him on every hit
SHUFFLE_BLOWN_LEVEL, SHUFFLE_DAMAGE_TYPE_B = 3, 8   # Nero's RED-Surren_00 / _01
HUMAN_MARK_ENTRY, HUMAN_MARK_SOURCE = 17, 49
HUMAN_MARK_NAME = b"YAMATO-iai-hum"
TAUNT_ENTRY, TAUNT_SOURCE = 24, 34
TAUNT_NAME = b"SS-taunt-pull"
LUCI_PULL = {"attack_lv_i": 2, "attack_lv_b": 2, "damage_type_b": 8, "blown_angle_type": 2}   # PinProperties detour5
JUDGEMENT_CUT_INTERRUPT = {0: 2, 1: 2, 2: 2, 3: 3, 4: 3, 5: 3}   # entry -> interrupt level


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
    REFLECT_SOURCE_ENTRY[:] = [entries[REFLECT_SOURCE]]
    entry = entries[STARFALL_LANDING_ENTRY]
    print("  pl030 %d: blown level %d -> %d, damage type B %d -> %d (Shuffle's)" % (
        STARFALL_LANDING_ENTRY, entry.attack_lv_b, SHUFFLE_BLOWN_LEVEL, entry.damage_type_b, SHUFFLE_DAMAGE_TYPE_B))
    entry.attack_lv_b = SHUFFLE_BLOWN_LEVEL
    entry.damage_type_b = SHUFFLE_DAMAGE_TYPE_B


REFLECT_SOURCE_ENTRY = []   # pl030.atk 86, read by body_edits


def shell_edits(entries):
    if REFLECT_SOURCE_ENTRY:
        source, target = REFLECT_SOURCE_ENTRY[0], entries[REFLECT_ENTRY]
        target.name_raw = REFLECT_NAME.ljust(len(target.name_raw), b"\0")
        target.words = list(source.words)
        target.ext_raw = source.ext_raw
        target.attack_lv_b = REFLECT_BLOWN_LEVEL
        target.damage_type_b = REFLECT_DAMAGE_TYPE_B
        target.attack_lv_i = REFLECT_INTERRUPT
        target.hit_stop = REFLECT_HIT_STOP
        print("  pl030Shl %d: pl030 %d's values (damage %.0f, blown level %d, damage type B %d, interrupt level %d)" % (
            REFLECT_ENTRY, REFLECT_SOURCE, target.damage, target.attack_lv_b, target.damage_type_b, target.attack_lv_i))
    source, target = entries[HUMAN_MARK_SOURCE], entries[HUMAN_MARK_ENTRY]
    target.name_raw = HUMAN_MARK_NAME.ljust(len(source.name_raw), b"\0")
    target.words = list(source.words)
    target.ext_raw = source.ext_raw
    target.attack_lv_b = 0
    target.damage_type_b = 0
    print("  pl030Shl %d: entry %d's values, blown level 0, damage type B 0 (damage %.0f, interrupt level %d)" % (
        HUMAN_MARK_ENTRY, HUMAN_MARK_SOURCE, target.damage, target.attack_lv_i))
    source, target = entries[TAUNT_SOURCE], entries[TAUNT_ENTRY]
    target.name_raw = TAUNT_NAME.ljust(len(source.name_raw), b"\0")
    target.words = list(source.words)
    target.ext_raw = source.ext_raw
    for field, value in LUCI_PULL.items():
        setattr(target, field, value)
    print("  pl030Shl %d: entry %d's values (damage %.0f) with the Lucifer air throw's pull %s" % (
        TAUNT_ENTRY, TAUNT_SOURCE, target.damage, LUCI_PULL))
    for index, interrupt_level in JUDGEMENT_CUT_INTERRUPT.items():
        entry = entries[index]
        print("  pl030Shl %d: interrupt level %d -> %d" % (index, entry.attack_lv_i, interrupt_level))
        entry.attack_lv_i = interrupt_level


def main(src_root, dst_root):
    sys.path.insert(0, DMC4XML)
    patch_file(src_root, dst_root, "pl030.atk", body_edits)
    patch_file(src_root, dst_root, "pl030Shl.atk", shell_edits)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
