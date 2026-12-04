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

# motions whose script is built from SE's windows: Judgement Cut (bank 1, pl030_10) and the tricks (bank 5, pl030_02)
SE_WINDOWS = [0x114, 0x115, 0x116, 0x117, 0x118, 0x119, 0x126, 0x127] + list(range(0x500, 0x510))
BANK_FILES = {0: "pl030_01", 1: "pl030_10", 2: "pl030_06", 3: "pl030_04", 4: "pl030_03", 5: "pl030_02"}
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
    0x504: {"runs": [[_WARP_BUFFER, 999]]},
    0x505: {"runs": [[_WARP_BUFFER, 999]]},
}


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

    def point(motion, script_off):   # script_off relative to top
        bank, slot = motion >> 8, motion & 0xFF
        if slot >= slots(bank):
            sys.exit("%#x is past its bank's table" % motion)
        struct.pack_into("<I", data, top + banks[bank] + 4 * slot, (script_off - banks[bank]) & 0xFFFFFFFF)

    for motion, use in sorted(USE.items()):
        script = (banks[use >> 8] + u32(banks[use >> 8] + 4 * (use & 0xFF))) & 0xFFFFFFFF
        point(motion, script)
        print("%#05x -> script of %#05x" % (motion, use))

    for motion in SE_WINDOWS:
        blocks = None
        for path, b in files.items():
            if path.replace("\\", "/").split("/")[-1].split(".")[0] == BANK_FILES[motion >> 8]:
                blocks = b
        g = OVERRIDES.get(motion) or (blocks or {}).get(str(motion & 0xFF), {}).get("2")
        if not g:
            print("%#05x: no SE events, left as it is" % motion)
            continue
        script, summary = se_script(g)
        while len(data) % 4:
            data.append(0)
        off = len(data) - top
        data += script
        point(motion, off)
        print("%#05x: SE windows %s" % (motion, summary or "(none: every window stays shut)"))
    open(dst, "wb").write(data)


if __name__ == "__main__":
    main(*sys.argv[1:4])
