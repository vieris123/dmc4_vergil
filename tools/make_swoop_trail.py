"""The Flying Swallow's trail: the Air Trick's streak (effect\\efl\\pl030\\ec130_40v6, the trail lines on his joints the
moving tricks spawn, motion-effect work 4006) made longer (the user, 2026-12-14: "give him the trick trail but longer"):
every line LENGTH_SCALE times as long (the chain lines' Length, the stick's LineLength) and every record's full-alpha
hold KEEP_ADD frames longer, so it lasts the dive. Written as ec130_40v6_swoop.efl; wallrun.cpp (kSwoopTrailPath)
spawns it following him as the trick spawns the original.

    python make_swoop_trail.py <game nativePC> [<more nativePC folders to copy it to> ...]
"""
import os
import sys

ALBAM_MTFW = r"E:\DMC mod stuffs\blender_addon\addons\albam\engines\mtfw"
SOURCE = r"effect\efl\pl030\ec130_40v6.efl"
TARGET = r"effect\efl\pl030\ec130_40v6_swoop.efl"
LENGTH_SCALE = 1.8
KEEP_ADD = 16


def main(game_root, *copies):
    sys.path.insert(0, ALBAM_MTFW)
    from efl import edit, model
    effect = model.EffectList.from_bytes(open(os.path.join(game_root, SOURCE), "rb").read())
    particles = lives = 0
    seen_particles, seen_lives = set(), set()
    for record in effect.records:
        particle = record.ptcl
        if particle is not None and id(particle) not in seen_particles:
            seen_particles.add(id(particle))
            props = edit.block_props(particle)
            changed = False
            for name in ("Length", "LineLength"):
                if name in props:
                    props[name] = [value * LENGTH_SCALE for value in props[name]]
                    changed = True
            if changed:
                _, problems = edit.apply_props(particle, props)
                if problems:
                    raise SystemExit("particle: %s" % problems)
                particles += 1
        life = record.life
        if life is not None and id(life) not in seen_lives:
            seen_lives.add(id(life))
            props = edit.block_props(life)
            if "KeepFrame" in props:
                keep = list(props["KeepFrame"])
                keep[0] += KEEP_ADD
                props["KeepFrame"] = keep
                _, problems = edit.apply_props(life, props)
                if problems:
                    raise SystemExit("life: %s" % problems)
                lives += 1
    data = effect.to_bytes()
    model.EffectList.from_bytes(data)   # reads back
    for root in (game_root,) + copies:
        out = os.path.join(root, TARGET)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        open(out, "wb").write(data)
        print("wrote", out)
    print("%d particle blocks longer, %d life blocks held %d frames longer" % (particles, lives, KEEP_ADD))


if __name__ == "__main__":
    main(*sys.argv[1:])
