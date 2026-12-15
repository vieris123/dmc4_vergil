"""Vergil's cancel scripts (rCharTbl, nativePC\\chartbl\\pl030.bin): Dante's pl006.ctn with the slots of the motions
Vergil plays outside MoveDef pointed at scripts that fit.

SE Vergil has no .ctn (SE derives its windows from LMT events), so he runs Dante's: a motion's script is the .ctn's
(bank, slot) of its number. MoveDef moves install their own scripts; the motions shared code or the plugin plays by
number need one that fits:
- USE: his lock-on stance (SE poseMotionTblRockon, bank 2: 0x202 0x209 0x210 0x217 0x221 0x228) landed on Dante's
  bank-2 attack scripts or on empty slots (an empty slot is a hang risk, Vibed\\RE\\chartbl_ctn_hang.md), so no lock-on
  jump, roll or back flip could start: they get Dante's idle script (motion 0: every cancel open at frame 0).
- SE_WINDOWS: the motions of the plugin's coded moves (Judgement Cut, tricks) get scripts built from SE's own cancel
  windows (LMT event group 2 bits 0-15: category c's buffer = bit 2c, open = bit 2c + 1, categories C_NORM0 C_NORM1
  C_NORM2 C_COMMAND C_JUMP C_CHOUHATSU C_GUN C_ALL), from Albam's convert_se_events.json. A new motion starts with every
  window shut (uPlayer::initMotCancel), so a script is the changes by frame: wait(frame), then one set-1 contact
  command (byte 0 = a normal in the low nibble, bytes 1-5 = C_COMMAND .. C_ALL; high nibble 1 open, 2 close, 3 buffer;
  one normal per command). The scripts are appended to the file; slot offsets wrap at 2^32 like the game's.

Layout (chartbl_ctn_hang.md): ".CTN", then from top = file + 4: u32 bank_offset[] (relative to top), per bank u32
slot_offset[] relative to that bank's table.

    python make_chartbl.py <Dante's pl006.ctn> <convert_se_events.json> <out pl030.bin>
"""
import json
import struct
import sys

# motion -> the motion whose (Dante) script it runs
USE = {0x202: 0x000, 0x209: 0x000, 0x210: 0x000, 0x217: 0x000, 0x221: 0x000, 0x228: 0x000}

# motions whose script is built from SE's windows: Judgement Cut (bank 1, pl030_10), the tricks (bank 5, pl030_02) and
# Force Edge's coded moves (bank 4, pl030_03: Helm Breaker 0x45F-0x461, High Time 0x40B / jump 0x40D, Stinger
# 0x40E-0x410 / DT 0x415-0x417, air Stinger 0x454-0x456 / DT 0x458-0x45A; the air ones are past Dante's scripts and
# crashed cCharTblMgr::update, 2026-12-05)
FORCE_EDGE = [0x40B, 0x40D, 0x40E, 0x40F, 0x410, 0x415, 0x416, 0x417, 0x454, 0x455, 0x456, 0x458, 0x459, 0x45A,
              0x45F, 0x460, 0x461,
              0x40C, 0x457,                  # Round Trip, ground / air (roundtrip.cpp)
              0x439, 0x43A, 0x43B, 0x43D,    # Drive's wind-up / charge / release, Over Drive (drive.cpp)
              0x408]                         # Million Stab out of Stinger (forceedge.cpp)
# Beowulf's coded moves (bank 3, pl030_04: every attack block from 0x303; beowulf.cpp)
BEOWULF = list(range(0x303, 0x363))
# Judgement Cut End's two motions (bank 1, pl030_10; jce.cpp)
JCE = [0x121, 0x122]
SE_WINDOWS = [0x114, 0x115, 0x116, 0x117, 0x118, 0x119, 0x126, 0x127] + list(range(0x500, 0x510)) + FORCE_EDGE + BEOWULF + JCE
BANK_FILES = {0: "pl030_01", 1: "pl030_10", 2: "pl030_06", 3: "pl030_04", 4: "pl030_03", 5: "pl030_02"}
# blocks in his LMTs (pl030_01 / 10 / 06 / 04 / 03 / 02): every bank's table is grown to them up front
BANK_BLOCKS = {0: 178, 1: 48, 2: 74, 3: 99, 4: 98, 5: 74}
MODE = {0: 0x20, 1: 0x30, 2: 0x10}   # SE state (0 shut, 1 buffer, 2 open) -> .ctn mode nibble

# Ours, not SE's: windows the user changed, as group-2 runs (value = SE's bits, frames). Categories 0 C_NORM0 ... 7 C_ALL;
# buffer = bit 2c, open = bit 2c + 1.
def _bits(**states):
    cats = {"norm0": 0, "norm1": 1, "norm2": 2, "command": 3, "jump": 4, "taunt": 5, "gun": 6, "all": 7}
    v = 0
    for name, s in states.items():
        v |= (2 if s == "open" else 1) << (2 * cats[name])
    return v
_ALL_OPEN = _bits(norm0="open", command="open", jump="open", taunt="open", gun="open", all="open")
_WARP_BUFFER = _bits(norm0="buffer", command="buffer", jump="buffer", all="buffer")
OVERRIDES = {
    # Trick Down (the user, 2026-12-04: its cancel came "too late"): SE's landing 0x506 buffers from frame 0 and opens at
    # 10; ours opens everything at its frame 0 (until 51 as SE). The warps 0x504 / 0x505 (SE: shut) buffer melee,
    # command, jump and C_ALL so a press during the warp comes out on landing (not the trick button: C_GUN would start a
    # trick at once, cutting the warp).
    0x506: {"runs": [[_ALL_OPEN, 51], [0, 1]]},
    # The neutral trick's wind-up and warp 0x500 (also the Grim Trick's and the side / forward tricks' start; SE: shut)
    # buffer the same way (the user, 2026-12-15: reversals out of the neutral trick, "attacks need normal attack
    # buffering so reversal holds"): a press anywhere in the trick comes out as the arrival 0x501 / 0x502 opens, at its
    # frame 0. The air trick clears the buffer on its first tick (tricks.cpp), and a cut out of 0x500-0x502 needs melee
    # held 15 ticks (cut.cpp trick_key), so a tap stays the attack's (a tap had released a cut there, 2026-12-15)
    0x500: {"runs": [[_WARP_BUFFER, 999]]},
    0x504: {"runs": [[_WARP_BUFFER, 999]]},
    0x505: {"runs": [[_WARP_BUFFER, 999]]},
    # The air Judgement Cuts (the user, 2026-12-15: "extend the air jdc's window for buffering another move"): SE shuts
    # melee and command through the normal cut's wind-up 0x117 and cut 0x118 (only the trick is open), and the just cut
    # 0x127 buffers them only from frame 40 of 64. Ours: buffered from frame 0 (the trick as SE's), so a move pressed
    # during the cut comes out where SE opens it (0x119's frame 4, 0x127's 60). A plain melee press still charges the
    # next cut while the chain is possible (slots.cpp check_atck_sub), so in practice the directional moves buffer; a jump
    # can't buffer across 0x118 -> 0x119 (a new motion clears C_JUMP's reserve), so only 0x127 buffers it
    0x117: {"runs": [[_bits(norm0="buffer", command="buffer", gun="open"), 5], [_bits(norm0="buffer", command="buffer"), 1]]},
    0x118: {"runs": [[_bits(norm0="buffer", command="buffer", gun="buffer"), 10],
                     [_bits(norm0="buffer", command="buffer", gun="open"), 11], [_bits(norm0="buffer", command="buffer"), 1]]},
    0x127: {"runs": [[_bits(norm0="buffer", command="buffer", jump="buffer", gun="open"), 59],
                     [_bits(norm0="buffer", command="open", jump="buffer", gun="open"), 1],
                     [_bits(norm0="open", command="open", jump="open", gun="open"), 4], [0, 1]]},
    # The air Judgement Cut's end 0x119 (the user, 2026-12-05: "weird cancel window that doesn't let you act out of it
    # quickly"): SE only buffers until frame 16 and shuts the trick (C_GUN), which the cut before it (0x118 from frame
    # 10, the just cut 0x127) had open, so the trick went open -> shut -> open. Ours = the ground end 0x116's windows:
    # buffer melee / command / jump / taunt / C_ALL with the trick open for frames 0-3, all open from 4 (42 frames).
    0x119: {"runs": [[_bits(norm0="buffer", command="buffer", jump="buffer", taunt="buffer", gun="open", all="buffer"), 4],
                     [_ALL_OPEN, 38], [0, 1]]},
    # Starfall's dive 0x30C (the user, 2026-12-05: "starfall can't be cancelled by trick"): SE's trick window (C_GUN) is
    # open on frames 0-24, but every motion's runs end with a shut frame, and the dive starts at frame 20 and holds the
    # motion's last frame (25) until he lands, so the trick only worked in the dive's first 5 frames. Ours: SE's windows,
    # then the trick stays open through the dive (jump shut again after 25, as SE).
    0x30C: {"runs": [[_bits(gun="open"), 14], [_bits(jump="buffer", gun="open"), 7], [_bits(jump="open", gun="open"), 4],
                     [_bits(gun="open"), 1]]},
    # Judgement Cut End's wind-up 0x121 (the user, 2026-12-06: "can't cancel jdce wind up with trick though, it's crucial
    # for a tech"): SE only buffers the trick (C_GUN) on frames 0-24, which never opens, so the press never came out.
    # Ours: open there; the jump window as SE (open 0-59). Then (the user, same day: "still can't trick down during the
    # wind up"): the trick stays open through the whole wind-up, until the dash starts at frame 80 (Trick Down's back +
    # style came after frame 25)
    0x121: {"runs": [[_bits(jump="open", gun="open"), 60], [_bits(gun="open"), 20], [0, 1]]},
}


# Ours, not SE's (the user, 2026-12-05, after "cancel windows just feel off": SE drops a press made before a window's
# buffer opens, e.g. A2's melee before frame ~28; "from the hit"): melee (C_NORM0) and directional (C_COMMAND) presses
# buffer from the frame the motion's attack hitbox comes out, when the category is shut there and its next window is
# later. The hit = the first frame LMT event table 1 turns on a slot k whose events_params_01[k] is an attack group of
# pl030.col (the converted SE data). Motions without one keep SE's windows. The MoveDef moves get the same rule from
# Albam's se_movedef.py.
# not C_NORM1 / 2: they are the pause branches (Right Body -> pause -> Hyakuretsu opens N1 at 34), and their rows come
# before the plain ones, so an early buffered press would take the pause branch
EARLY_CATS = (0, 3)
EARLY_MAX = 15
# not the Judgement Cut motions: a melee press during a cut charges the next one (the JDC chain), it isn't a combo press
NO_EARLY = {0x114, 0x115, 0x116, 0x117, 0x118, 0x119, 0x126, 0x127}
ALBAM = "E:/DMC mod stuffs/blender_addon/addons/albam"
SE_CONVERT = "E:/DMC mod stuffs/se_convert/vergil"


# Ours (the user, 2026-12-15: a directional move input near a trick's end, "drops into neutral fall"): SE shuts every
# window on the trick arrivals' last frame (0x501 at 52, 0x502 at 42) and the air trick falls only at the motion's end
# (tricks.cpp), so a tick could pass with everything shut: checkAtck from the trick (not an attack, no ActLimit 0x400)
# needs a window (checkAtckCancel), so a press there was dropped and he fell. These keep their windows to the end; the
# next action's motion resets them
KEEP_OPEN_AT_END = {0x501, 0x502}


def hit_frames():
    """{motion: the first frame of an attack .col group}"""
    import importlib.util
    import io
    sys.path.insert(0, ALBAM + "/albam_vendor")
    from kaitaistruct import KaitaiStream
    from dmc4xml import col
    spec = importlib.util.spec_from_file_location("lmt", ALBAM + "/engines/mtfw/structs/lmt.py")
    lmt_mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(lmt_mod)
    shapes = col.read(open(SE_CONVERT + "/Collision/pl030.col", "rb").read())
    attack = {i for i, g in enumerate(shapes.groups) if g.flags & col.FLAG_ATTACK}
    out = {}
    for bank, name in BANK_FILES.items():
        lmt = lmt_mod.Lmt(KaitaiStream(io.BytesIO(open(SE_CONVERT + "/motion/pl030/%s.lmt" % name, "rb").read())))
        lmt._read()
        for i, bo in enumerate(lmt.block_offsets):
            if not bo.offset:
                continue
            h = bo.block_header
            params = list(h.events_params_01)
            frame = 0
            for ev in h.events_01:
                if any(ev.group_id >> k & 1 and k < len(params) and params[k] in attack for k in range(8)):
                    out[(bank << 8) | i] = frame
                    break
                frame += ev.frame
    return out


def buffer_from_hit(group2, hit):
    """group-2 runs with EARLY_CATS buffering from `hit` where they are shut there and open (buffer or open) later"""
    values = []
    for value, frames in group2["runs"]:
        values += [value] * frames
    if hit >= len(values):
        return group2, []
    changed = []
    for c in EARLY_CATS:
        mask = 3 << (2 * c)
        if values[hit] & mask:
            continue
        t = next((f for f in range(hit + 1, len(values)) if values[f] & mask), None)
        if t is None:
            continue
        # at most EARLY_MAX frames before the window opens (the user, 2026-12-05: "the buffer window is too long now";
        # A2 kept a press from 7 to 39, Rapid Slash's slide from 0 to ~117): SE's own buffer when it's longer
        o = next((f for f in range(t, len(values)) if values[f] >> (2 * c + 1) & 1), t)
        start = max(hit, o - EARLY_MAX)
        if start >= t:
            continue
        for f in range(start, t):
            values[f] |= 1 << (2 * c)
        changed.append("%d %d->%d" % (c, t, start))
    runs = []
    for v in values:
        if runs and runs[-1][0] == v:
            runs[-1][1] += 1
        else:
            runs.append([v, 1])
    return {"runs": runs}, changed


def se_script(group2):
    """the .ctn bytes of one motion's SE cancel windows, and a one-line summary"""
    out = bytearray()
    state = [0] * 8
    frame = 0
    summary = []
    for value, frames in group2["runs"]:
        changes = []
        for c in range(8):
            s = 2 if value >> (2 * c + 1) & 1 else (1 if value >> (2 * c) & 1 else 0)
            if s != state[c]:
                changes.append((c, s))
                state[c] = s
        if changes:
            out += struct.pack("<BBBBf", 0x00, 0, 0, 0, float(frame))
            info = [0] * 6
            normals = []
            for c, s in changes:
                if c <= 2:
                    normals.append((c, s))
                else:
                    info[c - 2] = MODE[s]
            first = True
            for c, s in normals or [(None, None)]:
                cmd = list(info) if first else [0] * 6
                if c is not None:
                    cmd[0] = MODE[s] | c
                out += bytes([0x01, 0x01] + cmd)
                first = False
            summary.append("%d:%s" % (frame, ",".join("%d%s" % (c, "xbo"[s]) for c, s in changes)))
        frame += frames
    out += b"\xFF"
    return bytes(out), " ".join(summary)


def main(src, events, dst):
    data = bytearray(open(src, "rb").read())
    if data[:4] != b".CTN":
        sys.exit("not a .ctn: %s" % src)
    top = 4
    files = json.load(open(events, encoding="utf-8"))["files"]

    def u32(off):
        return struct.unpack_from("<I", data, top + off)[0]

    banks = []
    while u32(4 * len(banks)) != 0xFFFFFFFF:
        banks.append(u32(4 * len(banks)))

    def slots(bank):
        n = 0
        while u32(banks[bank] + 4 * n) != 0xFFFFFFFF:
            n += 1
        return n

    empty = []   # one shared script that opens nothing (0xFF = end), appended on the first grow

    def grow(bank, count):
        """a bank's slot table with `count` slots, moved to the end of the file: Dante's tables are shorter than Vergil's
        banks (bank 4: pl030_03 has 98 blocks), and the game reads past a table's end without a check (a slot past it
        crashed cCharTblMgr::update 0x42B8F3, 2026-12-05). Slot offsets are relative to their table, so the old ones are
        re-based; the new ones run a script that opens nothing (as reading past Dante's table happened to): the game
        reloads a slot's script when a motion loops, after MoveDef's own was installed, and motion 0's (every window
        open) let the mash during Force Edge's combo B loop (0x45C) start combo A, 2026-12-05."""
        old = slots(bank)
        if not empty:
            empty.append(len(data) - top)
            data.append(0xFF)
        while len(data) % 4:
            data.append(0)
        table = len(data) - top
        for i in range(count):
            target = (banks[bank] + u32(banks[bank] + 4 * i)) & 0xFFFFFFFF if i < old else empty[0]
            data.extend(struct.pack("<I", (target - table) & 0xFFFFFFFF))
        data.extend(struct.pack("<I", 0xFFFFFFFF))
        struct.pack_into("<I", data, top + 4 * bank, table)
        banks[bank] = table
        print("bank %d: table grown from %d to %d slots" % (bank, old, count))

    def point(motion, script_off):   # script_off relative to top
        bank, slot = motion >> 8, motion & 0xFF
        if slot >= slots(bank):
            grow(bank, max(slot + 1, BANK_BLOCKS.get(bank, 0)))
        struct.pack_into("<I", data, top + banks[bank] + 4 * slot, (script_off - banks[bank]) & 0xFFFFFFFF)

    for bank, count in sorted(BANK_BLOCKS.items()):
        if bank < len(banks) and slots(bank) < count:
            grow(bank, count)

    for motion, use in sorted(USE.items()):
        script = (banks[use >> 8] + u32(banks[use >> 8] + 4 * (use & 0xFF))) & 0xFFFFFFFF
        point(motion, script)
        print("%#05x -> script of %#05x" % (motion, use))

    hits = hit_frames()
    for motion in SE_WINDOWS:
        blocks = None
        for path, b in files.items():
            if path.replace("\\", "/").split("/")[-1].split(".")[0] == BANK_FILES[motion >> 8]:
                blocks = b
        g = OVERRIDES.get(motion) or (blocks or {}).get(str(motion & 0xFF), {}).get("2")
        if not g:
            print("%#05x: no SE events, left as it is" % motion)
            continue
        if motion in KEEP_OPEN_AT_END and g["runs"] and g["runs"][-1][0] == 0:
            g = {"runs": g["runs"][:-1]}
        early = []
        if motion not in OVERRIDES and motion not in NO_EARLY and motion in hits:
            g, early = buffer_from_hit(g, hits[motion])
        script, summary = se_script(g)
        if early:
            print("%#05x: buffer from the hit (frame %d): %s" % (motion, hits[motion], ", ".join(early)))
        while len(data) % 4:
            data.append(0)
        off = len(data) - top
        data += script
        point(motion, off)
        print("%#05x: SE windows %s" % (motion, summary or "(none: every window stays shut)"))
    open(dst, "wb").write(data)


if __name__ == "__main__":
    main(*sys.argv[1:4])
