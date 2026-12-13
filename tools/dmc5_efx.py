"""Reader for DMC5 (RE Engine) effect files (.efx.1769672), summarised to JSON.

    python dmc5_efx.py <out.json> <efx> [<efx> ...] [--natives <natives\\x64 folder>]

With --natives, the .uvs (UV sequence) files the effects name are read too (their texture paths and frame
rectangles), when they're present under that folder.

Layout from "Darkness"'s 010 template DMC5_EFX.bt (version 3), checked against Vergil's files (all 173 read to
their last byte):
- header (36 bytes): 'efxr', u32 version (1), u32 node count, u32 name buffer size, u32 linked / embedded efx
  count, u32 MSK4 count, u32 count of 24-byte records, u32 count of final records, u32 (the final records' total
  size in Vergil's files).
- name buffer: NUL-terminated UTF-8 names: the nodes' and the final records' (and others, e.g. "Field0").
  A node's / final record's name is found by hash: murmur3 x86 32 of the UTF-8 name, seed 0xFFFFFFFF (every node
  of Vergil's 173 files resolves).
- the 24-byte records, the linked efx (a path, or an embedded 'efxr' file), the MSK4 records (32 + 12 bytes and an
  optional UTF-16 path).
- nodes: u32, u32 name hash, u32, u32 attribute count, then the attributes. Each attribute is u32 type, then a
  body whose size the type decides (the template's table, `BODY_READERS`). The first body word is a running
  number in Vergil's files (`serial`).
- final records ("groups" in the output): u32, u32 name hash, u32 count, u32 node index x count. In Vergil's files
  their names are variants such as "人_新技_集中0" (human / new move / concentration 0) listing the nodes of that
  variant; which of them plays is up to the game (the provider elements' extern / group-name parameters are the
  likely link, not checked).

Attribute type names: `via::effect::graph::ItemType` from the game's enum dump (REFramework's Enums_Internal.hpp in
the DMC5 folder). They match the template's contents (7 Transform3D = position / rotation / scale, 11 ParentOptions
= a bone name, 17 TypeMesh = mesh / mdf paths, 46 UVSequence = a .uvs path, 61 RenderTarget = an .rtex path, 92
PtColorClip = colour keys, 95 MeshEmitter = mesh paths), which is the evidence for the mapping.

What isn't decoded: almost every body is the template's "ukn" words. They're written raw (`words`) with a float
reading of each word where it looks like one (`floats`). Named values come only from the template (colours, paths,
transform, clip keys, the PtBehavior script variables). The output's "summary" lists per node what it draws, its
textures (through the .uvs), colours and the raw words of the attributes that carry the main numbers.
"""
import json
import math
import os
import re
import struct
import sys

EFX_MAGIC = b"efxr"
UVS_EXTENSION = ".7"
MDF_EXTENSION = ".10"

ITEM_TYPES = [
    "Unknown", "Spawn", "SpawnExpression", "Transform2D", "Transform2DModifier", "Transform2DClip",
    "Transform2DExpression", "Transform3D", "Transform3DModifier", "Transform3DClip", "Transform3DExpression",
    "ParentOptions", "FixRandomGenerator", "TypeBillboard2D", "TypeBillboard2DExpression", "TypeBillboard3D",
    "TypeBillboard3DExpression", "TypeMesh", "TypeMeshClip", "TypeMeshExpression", "TypeRibbonFollow",
    "TypeRibbonLength", "TypeRibbonChain", "TypeRibbonFixEnd", "TypeRibbonLightweight", "TypeRibbonFollowExpression",
    "TypeRibbonLengthExpression", "TypeRibbonChainExpression", "TypeRibbonFixEndExpression", "TypePolygon",
    "TypePolygonClip", "TypePolygonExpression", "TypeRibbonTrail", "TypePolygonTrail", "TypeNoDraw",
    "TypeNoDrawExpression", "Velocity2D", "Velocity2DExpression", "Velocity3D", "Velocity3DExpression", "RotateAnim",
    "RotateAnimExpression", "ScaleAnim", "ScaleAnimExpression", "Life", "LifeExpression", "UVSequence",
    "UVSequenceExpression", "UVScroll", "TextureUnit", "EmitterShape2D", "EmitterShape2DExpression",
    "EmitterShape3D", "EmitterShape3DExpression", "AlphaCorrection", "TypeStrainRibbon", "TypeStrainRibbonExpression",
    "TypeLightning3D", "ShaderSettings", "ShaderSettingsExpression", "Distortion", "RenderTarget", "PtLife",
    "PtBehavior", "PtBehaviorClip", "PlayEfx", "FadeByAngle", "FadeByAngleExpression", "FadeByEmitterAngle",
    "FadeByDepth", "FadeByDepthExpression", "FadeByOcclusion", "FadeByOcclusionExpression", "FakeDoF",
    "LuminanceBleed", "TypeNodeBillboard", "TypeNodeBillboardExpression", "UnitCulling", "FluidEmitter2D",
    "FluidSimulator2D", "PlayEmitter", "PtTransform3D", "PtTransform3DClip", "PtTransform2D", "PtTransform2DClip",
    "PtVelocity3D", "PtVelocity3DClip", "PtVelocity2D", "PtVelocity2DClip", "PtColliderAction", "PtCollision",
    "PtColor", "PtColorClip", "PtUvSequence", "PtUvSequenceClip", "MeshEmitter", "MeshEmitterClip",
    "MeshEmitterExpression", "VectorFieldParameter", "VectorFieldParameterClip", "VectorFieldParameterExpression",
    "DepthOperator", "ShapeOperator", "ShapeOperatorExpression", "WindInfluence3D", "TypeGpuBillboard",
    "TypeGpuBillboardExpression", "TypeGpuRibbonFollow", "EmitterPriority", "DrawOverlay", "VectorField",
    "VolumeField", "AngularVelocity3D", "PtAngularVelocity3D", "PtAngularVelocity3DExpression", "AngularVelocity2D",
    "PtAngularVelocity2D", "PtAngularVelocity2DExpression", "IgnorePlayerColor", "ProceduralDistortion",
    "ProceduralDistortionClip",
]

# Attribute types that decide what a node draws (via::effect::detail::EmitterContextType has the same list).
DRAW_TYPES = {name for name in ITEM_TYPES if name.startswith("Type") and not name.endswith(("Expression", "Clip"))}

# Engine enums that may matter when reading the raw words (from the same enum dump); not placed by the template.
ENGINE_ENUMS = {
    "via::effect::detail::BlendType": {0: "AlphaBlend", 1: "Physical", 2: "AddContrast", 3: "EdgeBlend"},
    "via::effect::detail::DistortionType": {0: "Blur", 1: "Refract", 2: "BlurTexture"},
    "via::effect::detail::Shape3DType": {0: "Box", 1: "Sphere", 2: "Cylinder"},
    "via::effect::detail::RotationOrder": {0: "XYZ", 1: "XZY", 2: "YXZ", 3: "YZX", 4: "ZXY", 5: "ZYX"},
}


def murmur3_32(data, seed=0xFFFFFFFF):
    """MurmurHash3 x86 32-bit. A node's hash is this of its UTF-8 name with seed 0xFFFFFFFF (checked: "Root")."""
    constant_one, constant_two = 0xCC9E2D51, 0x1B873593
    hash_value = seed
    block_end = len(data) - len(data) % 4
    for block_start in range(0, block_end, 4):
        block = struct.unpack_from("<I", data, block_start)[0]
        block = (block * constant_one) & 0xFFFFFFFF
        block = ((block << 15) | (block >> 17)) & 0xFFFFFFFF
        block = (block * constant_two) & 0xFFFFFFFF
        hash_value ^= block
        hash_value = ((hash_value << 13) | (hash_value >> 19)) & 0xFFFFFFFF
        hash_value = (hash_value * 5 + 0xE6546B64) & 0xFFFFFFFF
    tail = data[block_end:]
    tail_value = 0
    for tail_index, tail_byte in enumerate(tail):
        tail_value |= tail_byte << (8 * tail_index)
    if tail:
        tail_value = (tail_value * constant_one) & 0xFFFFFFFF
        tail_value = ((tail_value << 15) | (tail_value >> 17)) & 0xFFFFFFFF
        tail_value = (tail_value * constant_two) & 0xFFFFFFFF
        hash_value ^= tail_value
    hash_value ^= len(data)
    hash_value ^= hash_value >> 16
    hash_value = (hash_value * 0x85EBCA6B) & 0xFFFFFFFF
    hash_value ^= hash_value >> 13
    hash_value = (hash_value * 0xC2B2AE35) & 0xFFFFFFFF
    hash_value ^= hash_value >> 16
    return hash_value


def compact_float(value):
    packed = struct.pack("<f", value)
    for digits in range(6, 10):
        text = "%.*g" % (digits, value)
        if struct.pack("<f", float(text)) == packed:
            return float(text)
    return value


def plausible_float(word):
    """The word read as a float when it looks like one (a normal float of modest size, or 0), else None."""
    if word == 0:
        return 0.0
    value = struct.unpack("<f", struct.pack("<I", word))[0]
    if math.isnan(value) or math.isinf(value):
        return None
    magnitude = abs(value)
    if magnitude < 1e-6 or magnitude > 1e7:
        return None
    return compact_float(value)


class Reader:
    def __init__(self, data, position=0):
        self.data = data
        self.position = position

    def u32(self):
        value = struct.unpack_from("<I", self.data, self.position)[0]
        self.position += 4
        return value

    def u32s(self, count):
        values = list(struct.unpack_from("<%dI" % count, self.data, self.position))
        self.position += 4 * count
        return values

    def f32s(self, count):
        values = [compact_float(value) for value in struct.unpack_from("<%df" % count, self.data, self.position)]
        self.position += 4 * count
        return values

    def raw(self, size):
        value = self.data[self.position:self.position + size]
        if len(value) != size:
            raise ValueError("read past the end at 0x%X" % self.position)
        self.position += size
        return value

    def wide(self, char_count):
        text = self.raw(2 * char_count).decode("utf-16-le", errors="replace")
        return text.split("\0")[0]


def words_entry(words):
    return {"words": words, "floats": [plausible_float(word) for word in words]}


def color_bytes(raw):
    return list(raw)


def mid_color(reader):
    """The template's 'Medium Color Code': two RGBA byte colours and a float ('might be brightness')."""
    first = color_bytes(reader.raw(4))
    second = color_bytes(reader.raw(4))
    return {"color_a_rgba": first, "color_b_rgba": second, "float": reader.f32s(1)[0]}


def large_color(reader):
    colors = [color_bytes(reader.raw(4)) for _color in range(3)]
    return {"colors_rgba": colors, "float": reader.f32s(1)[0]}


def blob_parts(reader, sizes):
    parts = []
    for size in sizes:
        blob = reader.raw(size)
        part = {"size": size}
        if size % 4 == 0 and size:
            part.update(words_entry(list(struct.unpack("<%dI" % (size // 4), blob))))
        elif size:
            part["hex"] = blob.hex()
        parts.append(part)
    return parts


# --- attribute bodies (after the u32 type). Each returns a dict.

def fixed_body(size):
    def read(reader):
        blob = reader.raw(size)
        if size % 4 == 0:
            return words_entry(list(struct.unpack("<%dI" % (size // 4), blob)))
        whole = size // 4
        entry = words_entry(list(struct.unpack_from("<%dI" % whole, blob))) if whole else {}
        entry["tail_hex"] = blob[4 * whole:].hex()
        return entry
    return read


def words_then_sized_parts(word_count, size_count, size_unit=1):
    """u32 x word_count, u32 x size_count sizes, then the parts (sizes in bytes x size_unit)."""
    def read(reader):
        words = reader.u32s(word_count)
        sizes = reader.u32s(size_count)
        entry = words_entry(words)
        entry["part_sizes"] = sizes
        entry["parts"] = blob_parts(reader, [size * size_unit for size in sizes])
        return entry
    return read


def body_transform3d(reader):
    first = reader.u32()
    position = reader.f32s(3)
    rotation = reader.f32s(3)
    scale = reader.f32s(3)
    last = reader.u32()
    return {"words": [first, last], "position": position, "rotation": rotation, "scale": scale}


def body_color_words(before, after, large_after=None, tail=0):
    """u32 x before, mid colour, u32 x after [, large colour, u32 x tail]."""
    def read(reader):
        entry = words_entry(reader.u32s(before))
        entry["color"] = mid_color(reader)
        entry["after"] = words_entry(reader.u32s(after))
        if large_after is not None:
            entry["large_color"] = large_color(reader)
            entry["tail"] = words_entry(reader.u32s(tail))
        return entry
    return read


def body_uv_sequence(reader):
    entry = words_entry(reader.u32s(8))
    char_count = reader.u32()
    entry["uvs"] = reader.wide(char_count) if char_count else ""
    return entry


def body_script(reader):
    entry = words_entry(reader.u32s(2))
    script_size = reader.u32()
    variable_count = reader.u32()
    entry["script"] = reader.raw(script_size).split(b"\0")[0].decode("utf-8", errors="replace")
    variables = []
    for _variable in range(variable_count):
        variable_size = reader.u32()
        body = reader.raw(variable_size)
        variable_type, value_count, value_size = struct.unpack_from("<3I", body, 0)
        value = body[12:12 + value_size]
        name = body[12 + value_size:].split(b"\0")[0].decode("utf-8", errors="replace")
        variable = {"name": name, "type": variable_type, "count": value_count, "value_hex": value.hex()}
        if value_size == 4:
            variable["as_float"] = compact_float(struct.unpack("<f", value)[0])
            variable["as_u32"] = struct.unpack("<I", value)[0]
            variable["as_rgba"] = list(value)
        variables.append(variable)
    entry["variables"] = variables
    return entry


def body_mesh(reader):
    entry = words_entry(reader.u32s(2))
    override_count = reader.u32()
    entry["color"] = mid_color(reader)
    entry["after"] = words_entry(reader.u32s(25))
    mesh_chars, mdf_chars, texture_chars = reader.u32s(3)
    overrides = []
    for _override in range(override_count):
        property_hash = reader.u32()
        parameter_count, second_count = struct.unpack("<HH", reader.raw(4))
        unknown = reader.u32()
        values = reader.f32s(4)
        overrides.append({"hash": "%08x" % property_hash, "parameter_count": parameter_count,
                          "second_count": second_count, "unknown": unknown, "values": values[:max(parameter_count, 1)],
                          "values_all": values})
    entry["material_overrides"] = overrides
    entry["mesh"] = reader.wide(mesh_chars) if mesh_chars else ""
    entry["mdf"] = reader.wide(mdf_chars) if mdf_chars else ""
    entry["texture"] = reader.wide(texture_chars) if texture_chars else ""
    return entry


def body_bone(reader):
    entry = words_entry(reader.u32s(11))
    byte_count = reader.u32()
    entry["bone"] = reader.raw(byte_count).decode("utf-16-le", errors="replace").split("\0")[0]
    return entry


def body_strain_ribbon(reader):
    entry = words_entry(reader.u32s(2))
    entry["color"] = mid_color(reader)
    entry["after"] = words_entry(reader.u32s(36))
    byte_count = reader.u32()
    entry["bone"] = reader.raw(byte_count).decode("utf-16-le", errors="replace").split("\0")[0]
    return entry


def body_ribbon_parts(reader):
    words_before = reader.u32s(2)
    line_count = reader.u32()
    words_middle = reader.u32s(5)
    sizes = reader.u32s(3)
    entry = words_entry(words_before + [line_count] + words_middle)
    entry["line_count"] = line_count
    entry["part_sizes"] = [line_count * 16] + sizes
    entry["parts"] = blob_parts(reader, [line_count * 16] + sizes)
    return entry


def body_mesh_emitter(reader):
    entry = words_entry(reader.u32s(21))
    sizes = reader.u32s(4)
    entry["map"], entry["mesh"], entry["mdf"], entry["msk"] = [reader.wide(size) if size else "" for size in sizes]
    return entry


def body_render_target(reader):
    entry = words_entry(reader.u32s(2))
    char_count = reader.u32()
    entry["rtex"] = reader.wide(char_count) if char_count else ""
    return entry


def body_texture_paths_bytes(word_count, path_count):
    def read(reader):
        entry = words_entry(reader.u32s(word_count))
        sizes = reader.u32s(path_count)
        entry["paths"] = [reader.raw(size).decode("utf-16-le", errors="replace").split("\0")[0] if size else ""
                          for size in sizes]
        return entry
    return read


def body_texture_paths_chars(word_count, path_count):
    def read(reader):
        entry = words_entry(reader.u32s(word_count))
        sizes = reader.u32s(path_count)
        entry["paths"] = [reader.wide(size) if size else "" for size in sizes]
        return entry
    return read


def body_clip(reader):
    """Clip layout (the template's 'Cycling Colors' for PtColorClip; the other *Clip types share the header):
    u32, u32 channel mask, u32, u32 loop (0xFFFFFFFF loop / 2 not), f32 duration, u32 x3, three chunk sizes;
    chunk 1 = (key count, int) per channel, chunk 2 = 12-byte keys (f32 frame, u32, 4-byte value)."""
    first = reader.u32()
    channel_mask = reader.u32()
    second = reader.u32()
    loop = reader.u32()
    duration = reader.f32s(1)[0]
    more = reader.u32s(3)
    first_size, second_size, third_size = reader.u32s(3)
    entry = {"words": [first, second] + more, "channel_mask": channel_mask, "loop_word": "%08x" % loop,
             "duration": duration, "chunk_sizes": [first_size, second_size, third_size]}
    chunk_one = list(struct.unpack("<%dI" % (first_size // 4), reader.raw(first_size))) if first_size else []
    channels = [{"key_count": chunk_one[index], "second": chunk_one[index + 1]}
                for index in range(0, len(chunk_one) - 1, 2)]
    chunk_two = reader.raw(second_size)
    keys = []
    for key_offset in range(0, len(chunk_two) - 11, 12):
        frame, key_word, value = struct.unpack_from("<fI4s", chunk_two, key_offset)
        keys.append({"frame": compact_float(frame), "word": key_word, "value_byte": value[0],
                     "value_float": compact_float(struct.unpack("<f", value)[0]), "value_hex": value.hex()})
    position = 0
    for channel in channels:
        channel["keys"] = keys[position:position + channel["key_count"]]
        position += channel["key_count"]
    entry["channels"] = channels
    if position != len(keys):
        entry["keys_not_in_channels"] = keys[position:]
    if third_size:
        entry["chunk_three"] = words_entry(list(struct.unpack("<%dI" % (third_size // 4), reader.raw(third_size))))
    return entry


BODY_READERS = {
    0x01: fixed_body(0x28), 0x2A: fixed_body(0x44), 0x2C: fixed_body(0x28), 0x3A: fixed_body(0x50),
    0x26: fixed_body(0x64), 0x08: fixed_body(0xE0), 0x3E: fixed_body(0x10), 0x36: fixed_body(0x14),
    0x3C: fixed_body(0x0C), 0x0C: fixed_body(0x18), 0x45: fixed_body(0x14), 0x4D: fixed_body(0x2C),
    0x59: fixed_body(0x14), 0x51: fixed_body(0x28), 0x17: fixed_body(0x78), 0x24: fixed_body(0x38),
    0x32: fixed_body(0x24), 0x03: fixed_body(0x18), 0x0D: fixed_body(0x44), 0x42: fixed_body(0x20),
    0x47: fixed_body(0x14), 0x5D: fixed_body(0x14), 0x62: fixed_body(0x48), 0x65: fixed_body(0x10),
    0x70: fixed_body(0x54), 0x76: fixed_body(0x04), 0x77: fixed_body(0x1C), 0x44: fixed_body(0x1C),
    0x4A: fixed_body(0x1C), 0x55: fixed_body(0x14), 0x18: fixed_body(0x34), 0x6C: fixed_body(0x04),
    0x20: fixed_body(0x30), 0x39: fixed_body(246), 0x49: fixed_body(0x18), 0x4B: fixed_body(0xF4),
    0x4E: fixed_body(0x24), 0x53: fixed_body(0x18), 0x6D: fixed_body(0x10), 0x73: fixed_body(0x40),
    0x34: fixed_body(0x4C),
    0x07: body_transform3d,
    0x1D: body_color_words(2, 18),
    0x22: body_color_words(2, 12),
    0x0F: body_color_words(2, 14),
    0x14: body_color_words(2, 12, large_after=True, tail=6),
    0x15: body_color_words(2, 22, large_after=True, tail=6),
    0x21: body_color_words(2, 11, large_after=True, tail=1),
    0x16: body_color_words(2, 47),
    0x6B: body_color_words(5, 6),
    0x69: body_color_words(3, 7),
    0x28: fixed_body(0x38),
    0x5A: fixed_body(0x3C),
    0x5B: fixed_body(0x10),
    0x2E: body_uv_sequence,
    0x0A: words_then_sized_parts(11, 1),
    0x3F: body_script,
    0x11: body_mesh,
    0x0B: body_bone,
    0x37: body_strain_ribbon,
    0x02: words_then_sized_parts(6, 1),
    0x12: body_ribbon_parts,
    0x35: words_then_sized_parts(9, 1),
    0x09: body_clip,
    0x10: words_then_sized_parts(10, 1),
    0x19: words_then_sized_parts(9, 1),
    0x1A: words_then_sized_parts(9, 1),
    0x1E: words_then_sized_parts(7, 4),
    0x27: words_then_sized_parts(14, 1),
    0x29: words_then_sized_parts(14, 1),
    0x2B: words_then_sized_parts(4, 1),
    0x2D: words_then_sized_parts(5, 1),
    0x38: words_then_sized_parts(15, 1),
    0x46: words_then_sized_parts(6, 1),
    0x5F: body_mesh_emitter,
    0x61: words_then_sized_parts(18, 1),
    0x63: words_then_sized_parts(8, 3),
    0x6A: words_then_sized_parts(9, 1),
    0x3D: body_render_target,
    0x3B: words_then_sized_parts(3, 1),
    0x5E: words_then_sized_parts(8, 3),
    0x23: words_then_sized_parts(16, 1),
    0x60: words_then_sized_parts(8, 3),
    0x1F: words_then_sized_parts(20, 1),
    0x2F: words_then_sized_parts(8, 1),
    0x52: words_then_sized_parts(8, 3),
    0x56: words_then_sized_parts(8, 3),
    0x4F: body_texture_paths_bytes(47, 6),
    0x43: words_then_sized_parts(4, 1),
    0x31: body_texture_paths_chars(119, 3),
    0x64: words_then_sized_parts(13, 1),
    0x4C: words_then_sized_parts(45, 1),
    0x5C: body_clip,
}

def item_type_name(type_id):
    return ITEM_TYPES[type_id] if type_id < len(ITEM_TYPES) else "type_%d" % type_id


def read_efx(data, position=0, depth=0):
    """Returns (efx dict, end position)."""
    reader = Reader(data, position)
    if reader.raw(4) != EFX_MAGIC:
        raise ValueError("not an efxr block at 0x%X" % position)
    (version, node_count, name_buffer_size, linked_count, msk4_count, record24_count, final_count,
     final_word) = reader.u32s(8)
    header = {"version": version, "node_count": node_count, "name_buffer_size": name_buffer_size,
              "linked_efx_count": linked_count, "msk4_count": msk4_count, "record24_count": record24_count,
              "final_record_count": final_count, "last_header_word": final_word}
    names = reader.raw(name_buffer_size).split(b"\0")
    if names and names[-1] == b"":
        names = names[:-1]
    names_by_hash = {murmur3_32(name): name.decode("utf-8", errors="replace") for name in names}
    names = [name.decode("utf-8", errors="replace") for name in names]
    efx = {"header": header, "names": names}
    efx["records24"] = [words_entry(reader.u32s(6)) for _record in range(record24_count)]
    linked = []
    for _linked in range(linked_count):
        words = reader.u32s(5)
        size = reader.u32()
        if data[reader.position:reader.position + 4] == EFX_MAGIC:
            embedded, end = read_efx(data, reader.position, depth + 1)
            linked.append({"words": words, "size": size, "embedded": embedded})
            reader.position = end
        else:
            linked.append({"words": words, "size": size, "path": reader.wide(size)})
    efx["linked_efx"] = linked
    msk4 = []
    for _mask in range(msk4_count):
        mask_id = struct.unpack_from("<I", data, reader.position + 12)[0]
        words = reader.u32s(8)
        floats = reader.f32s(3)
        record = {"words": words, "floats": floats}
        if mask_id != 0x6F:
            char_count = reader.u32()
            record["path"] = reader.wide(char_count) if char_count else ""
        msk4.append(record)
    efx["msk4"] = msk4
    nodes = []
    for node_index in range(node_count):
        node_start = reader.position
        first, name_hash, third, attribute_count = reader.u32s(4)
        node = {"index": node_index, "name": names_by_hash.get(name_hash),
                "offset": node_start, "words": [first, third], "hash": "%08x" % name_hash, "attributes": []}
        for _attribute in range(attribute_count):
            attribute_start = reader.position
            type_id = reader.u32()
            body_reader = BODY_READERS.get(type_id)
            if body_reader is None:
                raise ValueError("node %d (%s): attribute type 0x%X (%s) at 0x%X isn't in the template" % (
                    node_index, node["name"], type_id, item_type_name(type_id), attribute_start))
            body = body_reader(reader)
            attribute = {"type": type_id, "type_name": item_type_name(type_id), "offset": attribute_start,
                         "size": reader.position - attribute_start}
            words = body.get("words")
            if words:
                attribute["serial"] = words[0]
            attribute.update(body)
            node["attributes"].append(attribute)
        nodes.append(node)
    efx["nodes"] = nodes
    finals = []
    for _final in range(final_count):
        words = reader.u32s(2)
        count = reader.u32()
        node_indices = reader.u32s(count)
        # Word 1 is the murmur3 of a name in the buffer (e.g. "人_新技_集中0"); the values are node indices.
        finals.append({"words": words, "name": names_by_hash.get(words[1]), "node_indices": node_indices,
                       "node_names": [nodes[index]["name"] if index < len(nodes) else None
                                      for index in node_indices]})
    efx["final_records"] = finals
    return efx, reader.position


# --- .uvs (UV sequence) files

def read_uvs(data):
    """RE Engine .uvs (file version 7), laid out from Vergil's effect textures (no template was available):
    '.SVU', u32 texture count, u32 sequence count, u32 pattern count, u32 (1 when extra per-pattern data follows
    the patterns), u32, then u64 offsets of the texture records, sequences, patterns and UTF-16 strings.
    Texture record (40 bytes): u64 words; non -1 ones are read as character offsets into the strings (offset 0 =
    the first path). Sequence (8 bytes): u32 pattern count, u32 first pattern. Pattern (32 bytes): u32, u32,
    f32 left, top, right, bottom (UV 0..1), u32 texture index, s32 (-1 = none: an index into the extra data)."""
    (magic, texture_count, sequence_count, pattern_count, extra_flag, header_word, texture_offset, sequence_offset,
     pattern_offset, string_offset) = struct.unpack_from("<4s5I4Q", data, 0)
    if magic != b".SVU":
        return {"error": "not a .uvs file (magic %r)" % magic}
    record_size = (sequence_offset - texture_offset) // texture_count if texture_count else 0

    def string_at(char_offset):
        start = string_offset + 2 * char_offset
        end = start
        while end + 1 < len(data) and data[end:end + 2] != b"\0\0":
            end += 2
        return data[start:end].decode("utf-16-le", errors="replace")

    textures = []
    for texture_index in range(texture_count):
        record_words = list(struct.unpack_from("<%dQ" % (record_size // 8), data,
                                               texture_offset + record_size * texture_index))
        offsets = sorted({word for word in record_words if word != 0xFFFFFFFFFFFFFFFF})
        textures.append({"record_u64": ["%x" % word for word in record_words],
                         "paths": [string_at(offset) for offset in offsets]})
    sequences = []
    for sequence_index in range(sequence_count):
        count, first = struct.unpack_from("<2I", data, sequence_offset + 8 * sequence_index)
        sequences.append({"pattern_count": count, "first_pattern": first})
    patterns = []
    for pattern_index in range(pattern_count):
        (first_word, second_word, left, top, right, bottom, texture_index,
         extra_index) = struct.unpack_from("<2I4fIi", data, pattern_offset + 32 * pattern_index)
        patterns.append({"words": [first_word, second_word],
                         "rect_ltrb": [compact_float(left), compact_float(top), compact_float(right),
                                       compact_float(bottom)],
                         "texture": texture_index, "extra_index": extra_index})
    extra_size = string_offset - (pattern_offset + 32 * pattern_count)
    return {"texture_count": texture_count, "sequence_count": sequence_count, "pattern_count": pattern_count,
            "extra_flag": extra_flag, "header_word": header_word, "textures": textures, "sequences": sequences,
            "patterns": patterns, "extra_bytes_after_patterns": extra_size}


# Attributes whose raw words the summary repeats (the serial left out), to read the main numbers at a glance.
SUMMARY_RAW = ("Spawn", "Life", "ScaleAnim", "RotateAnim", "Velocity3D", "EmitterShape3D", "ShaderSettings",
               "Distortion", "AlphaCorrection", "FadeByDepth", "UVScroll", "TextureUnit")


def summarise_node(node, uvs_files):
    attribute_names = [attribute["type_name"] for attribute in node["attributes"]]
    draw = [name for name in attribute_names if name in DRAW_TYPES]
    summary = {"index": node["index"], "name": node["name"], "draws": draw or None, "attributes": attribute_names}
    for attribute in node["attributes"]:
        type_name = attribute["type_name"]
        if type_name == "Transform3D":
            summary["transform"] = {key: attribute[key] for key in ("position", "rotation", "scale")}
        elif type_name == "ParentOptions" and attribute.get("bone"):
            summary["bone"] = attribute["bone"]
        elif type_name in DRAW_TYPES and "color" in attribute:
            summary["draw_color"] = attribute["color"]
            summary["draw_words"] = {"first": attribute.get("words", [None, None])[1:],
                                     "after": attribute["after"]["floats"]}
            if "large_color" in attribute:
                summary["draw_large_color"] = attribute["large_color"]
        if type_name in SUMMARY_RAW and "words" in attribute:
            summary.setdefault("raw", {})[type_name] = {"words": attribute["words"][1:],
                                                        "floats": attribute["floats"][1:]}
        if attribute.get("uvs"):
            uvs_path = attribute["uvs"]
            uvs_entry = {"uvs": uvs_path, "words": attribute["words"][1:], "floats": attribute["floats"][1:]}
            uvs_file = uvs_files.get(uvs_path)
            if uvs_file and "patterns" in uvs_file:
                uvs_entry["textures"] = [path for texture in uvs_file["textures"] for path in texture["paths"]]
                uvs_entry["frames"] = uvs_file["pattern_count"]
                uvs_entry["first_frame_rect_ltrb"] = uvs_file["patterns"][0]["rect_ltrb"] if uvs_file["patterns"] \
                    else None
            summary.setdefault("uv_sequences", []).append(uvs_entry)
        for key in ("mesh", "mdf", "texture", "map", "msk", "rtex"):
            if attribute.get(key):
                summary.setdefault(key, []).append(attribute[key])
        if type_name == "TypeMesh" and attribute.get("material_overrides"):
            summary["mesh_material_overrides"] = attribute["material_overrides"]
        if attribute.get("paths"):
            summary.setdefault("paths", []).extend(path for path in attribute["paths"] if path)
        if type_name == "PtBehavior":
            summary["behavior_script"] = {"script": attribute["script"],
                                          "variables": {variable["name"]: variable.get("as_float")
                                                        for variable in attribute["variables"]}}
        if type_name.endswith("Clip") and "channels" in attribute:
            summary.setdefault("clips", {})[type_name] = {
                "channel_mask": attribute["channel_mask"], "duration": attribute["duration"],
                "loop_word": attribute["loop_word"],
                "channels": [[(key["frame"], key["value_byte"], key["value_float"]) for key in channel["keys"]]
                             for channel in attribute["channels"]]}
    return summary


def resource_disk_path(natives_root, game_path, extension):
    for candidate in (game_path, game_path.lower()):
        disk_path = os.path.join(natives_root, *(candidate + extension).split("/"))
        if os.path.isfile(disk_path):
            return disk_path
    return None


def uvs_disk_path(natives_root, uvs_path):
    return resource_disk_path(natives_root, uvs_path, UVS_EXTENSION)


def mdf_strings(mdf_bytes):
    """The UTF-16 strings of an .mdf2 (parameter names, texture paths): enough to name TypeMesh overrides, whose
    hash is the murmur3 of the UTF-8 parameter name (checked: RefractiveIndex, VolumeBlend, ...)."""
    return sorted({match.group().decode("utf-16-le")
                   for match in re.finditer(rb"(?:[\x20-\x7e]\x00){3,}", mdf_bytes)})


def name_mesh_overrides(efx, natives_root):
    efx["mdf_files"] = {}
    for node in efx["nodes"]:
        for attribute in node["attributes"]:
            mdf_path = attribute.get("mdf")
            if not mdf_path:
                continue
            if mdf_path not in efx["mdf_files"]:
                disk_path = resource_disk_path(natives_root, mdf_path, MDF_EXTENSION) if natives_root else None
                if disk_path:
                    with open(disk_path, "rb") as mdf_stream:
                        strings = mdf_strings(mdf_stream.read())
                    efx["mdf_files"][mdf_path] = {
                        "textures": [text for text in strings if text.lower().endswith(".tex")],
                        "shaders": [text for text in strings if text.lower().endswith(".mmtr")],
                        "strings": strings}
                else:
                    efx["mdf_files"][mdf_path] = {"missing": True}
            names_by_hash = {murmur3_32(text.encode("utf-8")): text
                             for text in efx["mdf_files"][mdf_path].get("strings", [])}
            for override in attribute.get("material_overrides", []):
                override["name"] = names_by_hash.get(int(override["hash"], 16))


def main(arguments):
    natives_root = None
    if "--natives" in arguments:
        flag_index = arguments.index("--natives")
        natives_root = arguments[flag_index + 1]
        arguments = arguments[:flag_index] + arguments[flag_index + 2:]
    if len(arguments) < 2:
        print(__doc__)
        return 2
    output_path, efx_paths = arguments[0], arguments[1:]
    result = {"item_types": {index: name for index, name in enumerate(ITEM_TYPES)}, "engine_enums": ENGINE_ENUMS,
              "files": {}}
    failures = 0
    for efx_path in efx_paths:
        with open(efx_path, "rb") as efx_stream:
            data = efx_stream.read()
        try:
            efx, end = read_efx(data)
        except (ValueError, struct.error, IndexError) as error:
            failures += 1
            result["files"][os.path.basename(efx_path)] = {"source": efx_path, "error": str(error)}
            print("%s: FAILED %s" % (os.path.basename(efx_path), error))
            continue
        efx["source"] = efx_path
        efx["read_to"] = end
        efx["file_size"] = len(data)
        efx["fully_read"] = end == len(data)
        efx["nodes_without_name"] = [node["index"] for node in efx["nodes"] if node["name"] is None]
        uvs_paths = []
        for node in efx["nodes"]:
            for attribute in node["attributes"]:
                if attribute.get("uvs") and attribute["uvs"] not in uvs_paths:
                    uvs_paths.append(attribute["uvs"])
        efx["uvs_files"] = {}
        for uvs_path in uvs_paths:
            disk_path = uvs_disk_path(natives_root, uvs_path) if natives_root else None
            if disk_path:
                with open(disk_path, "rb") as uvs_stream:
                    efx["uvs_files"][uvs_path] = read_uvs(uvs_stream.read())
            else:
                efx["uvs_files"][uvs_path] = {"missing": True}
        name_mesh_overrides(efx, natives_root)
        efx["summary"] = [summarise_node(node, efx["uvs_files"]) for node in efx["nodes"]]
        efx["groups"] = [{"name": final["name"], "nodes": final["node_names"]} for final in efx["final_records"]]
        result["files"][os.path.basename(efx_path)] = efx
        print("%s: %d nodes, fully read %s, nodes without a name %d" % (
            os.path.basename(efx_path), len(efx["nodes"]), efx["fully_read"], len(efx["nodes_without_name"])))
    with open(output_path, "w", encoding="utf-8", newline="\n") as output_stream:
        json.dump(result, output_stream, ensure_ascii=False, indent=1)
    print("%d files, %d failed -> %s" % (len(efx_paths), failures, output_path))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
