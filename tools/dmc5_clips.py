"""Clip (sequence track) reader for DMC5 RE Engine motlists (.motlist.85, mot version 65).

Each motion ("mot") in a motlist has, besides its bone keys, one or more clips: trees of track nodes
(app.SequenceTracks.ColliderReqTracks, app.ShellTrack, app.PlayerVergilPLTrack, Wwise triggers, ...) whose
properties carry keys (frame, interpolation, value). This dumps them to JSON.

    python dmc5_clips.py <motlist> <out.json> [<clip name> ...]     (no names = every mot)

Layout from alphaZomega's 010 template RE_Engine_motlist.bt (version 85 = DMC5), checked against the data:
- motlist: u64 pointer table at +0x10, u32 count at +0x30; each pointer is a mot (u32 version 65, 'mot ').
- mot: +0x30 u64 clip offset table (relative to the mot), +0x50 u64 name offset (UTF-16), +0x58 f32 frames,
  +0x6C u8 clip count. Every offset below is relative to the mot's start.
- clip entry: 0x40-byte wrapper (+0x08 offset of the CLIP header), then 'CLIP', version, f32 frames, node /
  property / key counts, GUID, then u64 offsets: nodes, properties, keys, names, names2, names_extra[4], UTF-16
  names, end structs[2]. UTF-8 strings are at names_extra[1] + offset, UTF-16 strings at UTF-16 names + 2 x offset.
- node (96 bytes): u32 child node count, u32 property count, f32 start / end frame, 2 GUIDs, u64 hash at +0x38,
  u64 name offsets at +0x40 / +0x48, u64 first child node index at +0x50, u64 first property index at +0x58.
- property (112 bytes): f32 start / end frame at +4 / +8, u8 data type at +0x14, u64 name offsets at +0x20 / +0x28,
  u64 child start / count at +0x48 / +0x50: for compound types (vectors, classes, structs, arrays) children are
  properties, for the rest they are keys.
- key (40 bytes): f32 frame, f32 rate, u8 interpolation (bit 8 of that word = instance value), value at +0x10
  (by the property's type; strings as offsets; F32 is stored as a double, as the template reads it), then for
  Hermite keys a u64 index into the 4-float entries stored between the names and names_extra[1] offsets
  (`hermite_index` / `hermite_floats`; what the 4 floats mean isn't known). Other non-zero bytes are written raw.
"""
import json
import struct
import sys

MOT_MAGIC = b"mot "
CLIP_MAGIC = b"CLIP"
NODE_SIZE = 96
PROPERTY_SIZE = 112
KEY_SIZE = 40

INTERPOLATIONS = {
    0x0: "Unknown", 0x1: "Discrete", 0x2: "Linear", 0x3: "Event", 0x4: "Slerp", 0x5: "Hermite",
    0x6: "AutoHermite", 0x7: "Bezier", 0x8: "AutoBezier", 0x9: "OffsetFrame", 0xA: "OffsetSec",
    0xB: "PassEvent", 0xC: "Bezier3D", 0xD: "Range", 0xE: "DiscreteToEnd",
}

PROPERTY_TYPES = [
    "Unknown", "Bool", "S8", "U8", "S16", "U16", "S32", "U32", "S64", "U64", "F32", "F64", "Str8", "Str16",
    "Enum", "Quaternion", "Array", "NativeArray", "Class", "NativeClass", "Struct", "Vec2", "Vec3", "Vec4",
    "Color", "Range", "Float2", "Float3", "Float4", "RangeI", "Point", "Size", "Asset", "Action", "Guid",
    "Uint2", "Uint3", "Uint4", "Int2", "Int3", "Int4", "OBB", "Mat4", "Rect", "PathPoint3D", "Plane", "Sphere",
    "Capsule", "AABB", "Nullable", "Sfix", "Sfix2", "Sfix3", "Sfix4", "AnimationCurve", "KeyFrame",
    "GameObjectRef",
]

# Types whose children are properties, not keys (the template's list).
COMPOUND_TYPES = {
    "NativeArray", "Nullable", "NativeClass", "Range", "RangeI", "Vec4", "Vec3", "Vec2", "Float4", "Quaternion",
    "OBB", "Mat4", "Class", "Array", "Struct", "Color", "Float2", "Float3", "Point",
}

# Hermite keys hold an index (u64 at key +0x18) into 16-byte entries (4 floats) stored from the clip's names offset
# up to names_extra[1] (the template's "Unknown_Floats"); the entry count equals the clip's Hermite key count.
HERMITE_CODES = {0x5}
HERMITE_ENTRY_SIZE = 16

INTEGER_FORMATS = {
    "S8": "<b", "U8": "<B", "S16": "<h", "U16": "<H", "S32": "<i", "U32": "<I", "S64": "<q", "U64": "<Q",
}


class Reader:
    def __init__(self, file_bytes):
        self.file_bytes = file_bytes

    def unpack(self, layout, offset):
        return struct.unpack_from(layout, self.file_bytes, offset)

    def u8(self, offset):
        return self.file_bytes[offset]

    def u32(self, offset):
        return self.unpack("<I", offset)[0]

    def u64(self, offset):
        return self.unpack("<Q", offset)[0]

    def f32(self, offset):
        return self.unpack("<f", offset)[0]

    def utf8(self, offset):
        end = self.file_bytes.index(b"\0", offset)
        return self.file_bytes[offset:end].decode("utf-8", "replace")

    def utf16(self, offset):
        end = offset
        while self.file_bytes[end:end + 2] != b"\0\0":
            end += 2
        return self.file_bytes[offset:end].decode("utf-16-le", "replace")


def clean_float(value):
    """f32 values as the shortest decimal that reads back to the same float."""
    packed = struct.pack("<f", value)
    for digits in range(6, 10):
        rounded = float("%.*g" % (digits, value))
        if struct.pack("<f", rounded) == packed:
            return rounded
    return value


class Clip:
    def __init__(self, reader, mot_start, entry_start, entry_index):
        self.reader = reader
        self.mot_start = mot_start
        self.entry_index = entry_index
        header = mot_start + reader.u64(entry_start + 8)
        if reader.file_bytes[header:header + 4] != CLIP_MAGIC:
            raise ValueError("no CLIP header at 0x%X" % header)
        self.version = reader.u32(header + 4)
        self.frames = reader.f32(header + 8)
        self.node_count, self.property_count, self.key_count = reader.unpack("<3I", header + 12)
        offsets = reader.unpack("<12Q", header + 40)
        (self.nodes_offset, self.properties_offset, self.keys_offset, names_offset, _names2, _extra0, names_extra1,
         _extra2, _extra3, unicode_names, _end0, _end1) = offsets
        self.utf8_base = mot_start + names_extra1
        self.hermite_base = mot_start + names_offset
        self.utf16_base = mot_start + unicode_names

    def utf8_name(self, offset):
        return self.reader.utf8(self.utf8_base + offset)

    def utf16_name(self, offset):
        return self.reader.utf16(self.utf16_base + 2 * offset)

    def node(self, node_index):
        reader = self.reader
        start = self.mot_start + self.nodes_offset + NODE_SIZE * node_index
        child_count, property_count = reader.unpack("<2I", start)
        start_frame, end_frame = reader.unpack("<2f", start + 8)
        node_hash = reader.u64(start + 0x38)
        name_offset = reader.u64(start + 0x40)
        first_child = reader.u64(start + 0x50)
        first_property = reader.u64(start + 0x58)
        properties = [first_property + offset for offset in range(property_count)]
        nested = set()
        for property_index in properties:
            nested.update(self.child_properties(property_index))
        result = {
            "name": self.utf8_name(name_offset),
            "start_frame": clean_float(start_frame),
            "end_frame": clean_float(end_frame),
            "hash": node_hash,
            "properties": [self.property(index) for index in properties if index not in nested],
        }
        if child_count:
            result["nodes"] = [self.node(first_child + offset) for offset in range(child_count)]
        return result

    def property_header(self, property_index):
        reader = self.reader
        start = self.mot_start + self.properties_offset + PROPERTY_SIZE * property_index
        type_code = reader.u8(start + 0x14)
        type_name = PROPERTY_TYPES[type_code] if type_code < len(PROPERTY_TYPES) else "Type%d" % type_code
        child_start, child_count = reader.unpack("<2Q", start + 0x48)
        return start, type_name, child_start, child_count

    def child_properties(self, property_index):
        """Every property nested below property_index (all levels)."""
        _start, type_name, child_start, child_count = self.property_header(property_index)
        if type_name not in COMPOUND_TYPES:
            return []
        found = []
        for child_index in range(child_start, child_start + child_count):
            found.append(child_index)
            found.extend(self.child_properties(child_index))
        return found

    def property(self, property_index):
        reader = self.reader
        start, type_name, child_start, child_count = self.property_header(property_index)
        value_start, value_end = reader.unpack("<2f", start + 4)
        name = self.utf8_name(reader.u64(start + 0x20))
        result = {
            "name": name,
            "type": type_name,
            "start_frame": clean_float(value_start),
            "end_frame": clean_float(value_end),
            "keys": [],
            "children": [],
        }
        wide_offset = reader.u64(start + 0x28)
        if wide_offset:
            wide_name = self.utf16_name(wide_offset)
            if wide_name != name:
                result["wide_name"] = wide_name
        if type_name in COMPOUND_TYPES:
            result["children"] = [self.property(child_start + offset) for offset in range(child_count)]
        else:
            result["keys"] = [self.key(child_start + offset, type_name) for offset in range(child_count)]
        return result

    def key(self, key_index, type_name):
        reader = self.reader
        start = self.mot_start + self.keys_offset + KEY_SIZE * key_index
        frame, rate = reader.unpack("<2f", start)
        flags_word = reader.u32(start + 8)
        interpolation_code = flags_word & 0xFF
        interpolation = INTERPOLATIONS.get(interpolation_code, "Interpolation%d" % interpolation_code)
        value = self.key_value(start + 16, type_name)
        key = [clean_float(frame), interpolation, value]
        extras = {}
        if rate:
            extras["rate"] = clean_float(rate)
        if flags_word >> 8 & 1:
            extras["instance_value"] = 1
        if flags_word >> 9 or reader.u32(start + 12):
            extras["flag_bits"] = "%08X %08X" % (flags_word, reader.u32(start + 12))
        tail = reader.file_bytes[start + 24:start + KEY_SIZE]
        if interpolation_code in HERMITE_CODES:
            hermite_index = reader.u64(start + 24)
            extras["hermite_index"] = hermite_index
            hermite_floats = self.hermite_floats(hermite_index)
            if hermite_floats is not None:
                extras["hermite_floats"] = hermite_floats
            tail = tail[8:]
        if any(tail):
            extras["tail_hex"] = tail.hex()
        if extras:
            key.append(extras)
        return key

    def hermite_floats(self, hermite_index):
        """The 4 floats at the hermite index in the area between the names and names_extra[1] offsets."""
        entry = self.hermite_base + HERMITE_ENTRY_SIZE * hermite_index
        if entry + HERMITE_ENTRY_SIZE > self.utf8_base:
            return None
        return [clean_float(value) for value in self.reader.unpack("<4f", entry)]

    def key_value(self, offset, type_name):
        reader = self.reader
        raw = reader.file_bytes[offset:offset + 8]
        if type_name == "Bool":
            return raw[0]
        if type_name in INTEGER_FORMATS:
            return struct.unpack_from(INTEGER_FORMATS[type_name], raw)[0]
        if type_name in ("F32", "F64"):
            # The template reads a double for both; a float in the low half would show as a denormal double.
            as_double = struct.unpack_from("<d", raw)[0]
            if type_name == "F32" and raw[4:] == b"\0\0\0\0" and any(raw[:4]):
                return {"f32": clean_float(struct.unpack_from("<f", raw)[0]), "raw_hex": raw.hex()}
            return as_double
        if type_name in ("Str8", "Enum"):
            string_offset = struct.unpack_from("<Q", raw)[0]
            return {"offset": string_offset, "string": self.utf8_name(string_offset)}
        if type_name in ("Str16", "Guid", "Asset"):
            string_offset = struct.unpack_from("<Q", raw)[0]
            return {"offset": string_offset, "string": self.utf16_name(string_offset)}
        return {"raw_hex": raw.hex()}

    def dump(self):
        root = self.node(0)
        return {
            "clip_entry": self.entry_index,
            "clip_version": self.version,
            "frames": clean_float(self.frames),
            "root": root["name"],
            "tracks": root.get("nodes", []),
            "root_properties": root["properties"],
        }


def read_motlist(file_bytes, wanted_names):
    reader = Reader(file_bytes)
    pointers_offset = reader.u64(0x10)
    pointer_count = reader.u32(0x30)
    seen_addresses = set()
    result = {}
    for pointer_index in range(pointer_count):
        mot_start = reader.u64(pointers_offset + 8 * pointer_index)
        if not mot_start or mot_start in seen_addresses:
            continue
        seen_addresses.add(mot_start)
        if file_bytes[mot_start + 4:mot_start + 8] != MOT_MAGIC:
            continue
        mot_name = reader.utf16(mot_start + reader.u64(mot_start + 0x50))
        if wanted_names and mot_name not in wanted_names:
            continue
        clip_table = reader.u64(mot_start + 0x30)
        clip_count = reader.u8(mot_start + 0x6C)
        clips = []
        if clip_table and clip_count:
            for entry_index in range(clip_count):
                entry_start = mot_start + reader.u64(mot_start + clip_table + 8 * entry_index)
                clips.append(Clip(reader, mot_start, entry_start, entry_index).dump())
        tracks = []
        for clip in clips:
            for track in clip["tracks"]:
                tracks.append(dict(track, clip_entry=clip["clip_entry"]))
        result[mot_name] = {
            "frames": clean_float(reader.f32(mot_start + 0x58)),
            "mot_index": pointer_index,
            "clip_entries": [{"clip_entry": clip["clip_entry"], "frames": clip["frames"], "root": clip["root"],
                              "root_properties": clip["root_properties"]} for clip in clips],
            "tracks": tracks,
        }
    missing = [name for name in wanted_names if name not in result]
    if missing:
        raise SystemExit("not in the motlist: %s" % ", ".join(missing))
    return result


def main(arguments):
    if len(arguments) < 2:
        raise SystemExit(__doc__)
    motlist_path, out_path = arguments[0], arguments[1]
    wanted_names = arguments[2:]
    with open(motlist_path, "rb") as motlist_file:
        file_bytes = motlist_file.read()
    if file_bytes[4:8] != b"mlst":
        raise SystemExit("not a motlist: %s" % motlist_path)
    result = read_motlist(file_bytes, wanted_names)
    with open(out_path, "w", encoding="utf-8", newline="\n") as out_file:
        json.dump(result, out_file, indent=1, ensure_ascii=False)
    print("%d clips -> %s" % (len(result), out_path))


if __name__ == "__main__":
    main(sys.argv[1:])
