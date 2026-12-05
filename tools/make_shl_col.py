"""Vergil's shell collision with the plugin's changes (nativePC\\Collision\\pl030Shl.col), from Albam's conversion.

- Group 11 (Round Trip's blade: two spheres on bone 0 at z 0 / 100, r45 in SE): radius ROUND_TRIP_RADIUS. The user
  (2026-12-05): "the damage radius when it spins" was a bit short.

Run it again after Albam re-converts pl030Shl.col (the game folder copy is overwritten by both).

    python make_shl_col.py <game nativePC> <out nativePC>
"""
import os
import sys

DMC4XML = r"E:\DMC mod stuffs\blender_addon\addons\albam\albam_vendor"
ROUND_TRIP_GROUP = 11
ROUND_TRIP_RADIUS = 75.0


def main(src_root, dst_root):
    sys.path.insert(0, DMC4XML)
    from dmc4xml import col
    src = os.path.join(src_root, "Collision", "pl030Shl.col")
    c = col.read(open(src, "rb").read())
    g = c.groups[ROUND_TRIP_GROUP]
    before = [s.radius for s in g.shapes]
    for s in g.shapes:
        s.radius = ROUND_TRIP_RADIUS
    out = os.path.join(dst_root, "Collision", "pl030Shl.col")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    data = col.write(c)
    col.read(data)   # reads back
    open(out, "wb").write(data)
    print("group %d radii %s -> %.0f, %s" % (ROUND_TRIP_GROUP, before, ROUND_TRIP_RADIUS, out))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
