"""Copies of the Judgement Cut charge effects for when the Yamato's sheath is in his left hand
(nativePC\\effect\\efl\\pl030\\<name>_hand.efl).

SE's charge glow (list 0x39 #0, ec130_06v0) and just-frame flash (#1, ec130_06v6) put every record on the player's joint
151, where the sheath hangs at his hip. The port moves the sheath to his left hand (joint 153) by the motion's event bit
13 (his idle and his attacks hold it there), so the glow hung at his hip and the flash's orb behind his shoulder (the
user, 2026-12-05). The sheath is a RIGID attachment on its joint (no offset), so the records' offsets fit joint 153 as
they fit 151: these copies move the records 151 -> 153, and the plugin plays the original or the copy by the joint
the sheath is on (re-spawning the glow if it moves). On 153 the records came out inverted (the user, 2026-12-05): the
sheath runs along the joint's +z (its bone 1 at z +51 cm) and the records are authored along -z, so each is also turned
180 degrees about y: Pos (-x, y, -z), Quat = qy180 * Quat. Attaching to the sheath model doesn't work: a record's joint number
is looked up on the player (joint 0 put the flash at his hips), and no joint (-1) leaves the records where they began.

    python make_sheath_fx.py <game nativePC> <out nativePC>
"""
import os
import sys

ALBAM_EFL = r"E:\DMC mod stuffs\blender_addon\addons\albam\engines\mtfw"
NAMES = ("ec130_06v0", "ec130_06v6")


def qmul(a, b):
    """Blender-order product a * b of quaternions given as (x, y, z, w)"""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return [aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz]


def main(src_root, dst_root):
    sys.path.insert(0, ALBAM_EFL)
    from efl.model import EffectList
    for name in NAMES:
        src = os.path.join(src_root, "effect", "efl", "pl030", name + ".efl")
        el = EffectList.from_bytes(open(src, "rb").read())
        moved = 0
        seen = set()
        for r in el.records:
            g = r.gen
            if g is None or id(g) in seen or not g.has("ParentNo") or g.get("ParentNo") != 151:
                continue
            seen.add(id(g))
            g.set("ParentNo", 153)
            x, y, z = g.get("Pos")[:3]
            g.set("Pos", [-x, y, -z])
            if g.has("Quat"):
                g.set("Quat", qmul([0.0, 1.0, 0.0, 0.0], list(g.get("Quat"))))
            moved += 1
        out = os.path.join(dst_root, "effect", "efl", "pl030", name + "_hand.efl")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        data = el.to_bytes()
        EffectList.from_bytes(data)   # reads back
        open(out, "wb").write(data)
        print("%s: %d generator(s) 151 -> 153 and turned, %s" % (name, moved, out))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
