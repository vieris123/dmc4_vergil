"""Reader for DMC5 (RE Engine) request-set collider files (.rcol.10), dumped to JSON.

    python dmc5_rcol.py <rcol> <rszdmc5.json> <out.json>

Layout from alphaZomega's 010 template RE_RSZ.bt (the RCOL branch, DMC5 = not "RT"), checked against pl0800.rcol.10:

- header (0x40): 'RCOL', s32 group count, s32 shape count, s32 user-data count, s32 request-set count,
  u32 max request-set id, u32 user-data (RSZ block) size, u32 status, u64 group table, u64 RSZ block offset,
  u64 request-set table. Every offset is from the file start; strings are u64 offsets to UTF-16 text.
- group (80 bytes): GUID, name, u32 name hash, s32 user-data index, s32 shape count, s32 mask GUID count,
  u64 shape table, s32 layer index, u32 mask bits, u64 mask GUID table, layer GUID.
- shape (160 bytes): GUID, name, u32 name hash, s32 user-data index, s32 layer index, s32 attribute,
  u32 skip-id bits, u32 ignore-tag bits, primary / secondary joint name, their u32 hashes, u32 shape type,
  4 bytes padding, then 20 floats of shape parameters (read by type below).
- request set (48 bytes): u32 id, s32 group index, s32 shape offset, u32 status, name, u32 name hash, 4 bytes,
  key name, u32 key hash, 4 bytes.
- RSZ block (magic 'RSZ\\0', version 8): object table (s32 instance indices), instance infos (u32 class hash,
  u32 crc), instance data in instance order, each field aligned by the type database's `align`.

User data (checked on pl0800: every object-table entry a request set reaches is reached exactly once):
- request set n's own user data = object table[n] (n = its position in the request-set table, not its id);
- shape k of the request set's group: object table[shape k's user-data index + the request set's shape offset].
  Several request sets share a group with different shape offsets (different attack data on the same shapes).
  The shape's own index (offset 0) is what `groups[].shapes[].user_data` shows.

Instance fields are read through the type database (class hash -> fields with type / size / align / array).
Object-typed fields hold an instance index and are written inline as {class: {field: value}} with "_instance".
Values are raw: enums as integers (the database names the enum type, not its values; see "classes").
"""
import json
import struct
import sys
import uuid

RCOL_MAGIC = b"RCOL"
RSZ_MAGIC = b"RSZ\0"
HEADER_FORMAT = "<4s5iII3Q"
GROUP_SIZE = 80
SHAPE_SIZE = 160
REQUEST_SET_SIZE = 48

SHAPE_TYPES = {
    0x0: "aabb", 0x1: "sphere", 0x2: "continuous_sphere", 0x3: "capsule", 0x4: "continuous_capsule", 0x5: "box",
    0x6: "mesh", 0x7: "height_field", 0x8: "static_compound", 0x9: "area", 0xA: "triangle", 0xB: "skinning_mesh",
    0xC: "cylinder", 0xD: "deformable_mesh", 0xE: "invalid",
}

# Fixed-size RSZ types: struct format of the value (the rest are read as hex bytes of the field's size).
SCALAR_FORMATS = {
    "Bool": "<?", "S8": "<b", "U8": "<B", "UByte": "<B", "S16": "<h", "U16": "<H", "S32": "<i", "U32": "<I",
    "S64": "<q", "U64": "<Q", "F32": "<f", "F64": "<d", "Object": "<i", "UserData": "<i", "Resource": None,
}
FLOAT_VECTOR_COUNTS = {
    "Vec2": 2, "Vec3": 3, "Vec4": 4, "Quaternion": 4, "Float2": 2, "Float3": 3, "Float4": 4, "Range": 2,
    "Mat4": 16, "Sphere": 4, "Capsule": 12, "AABB": 8, "Line": 8, "LineSegment": 20, "Size": 4, "Point": 2,
    "PlaneXZ": 2, "Segment": 2,
}
INT_VECTOR_COUNTS = {"Int2": ("<2i", 2), "Int3": ("<3i", 3), "Uint2": ("<2I", 2), "Uint3": ("<3I", 3)}


def compact_float(value):
    """The shortest decimal that reads back as the same float32."""
    packed = struct.pack("<f", value)
    for digits in range(6, 10):
        text = "%.*g" % (digits, value)
        if struct.pack("<f", float(text)) == packed:
            return float(text)
    return value


def align_up(position, alignment):
    return (position + alignment - 1) // alignment * alignment


class RcolFile:
    def __init__(self, file_bytes, type_database):
        self.file_bytes = file_bytes
        self.type_database = type_database
        self.unknown_class_hashes = set()
        self.unread_field_types = set()
        self.read_header()
        self.read_rsz()
        self.read_groups()
        self.read_request_sets()

    # --- primitives

    def u32(self, offset):
        return struct.unpack_from("<I", self.file_bytes, offset)[0]

    def wide_string(self, offset):
        if not offset:
            return ""
        end = offset
        while end + 1 < len(self.file_bytes) and self.file_bytes[end:end + 2] != b"\0\0":
            end += 2
        return self.file_bytes[offset:end].decode("utf-16-le", errors="replace")

    def guid(self, offset):
        return str(uuid.UUID(bytes_le=bytes(self.file_bytes[offset:offset + 16])))

    def floats(self, offset, count):
        return [compact_float(value) for value in struct.unpack_from("<%df" % count, self.file_bytes, offset)]

    # --- header

    def read_header(self):
        (magic, self.group_count, self.shape_count, self.user_data_count, self.request_set_count,
         self.max_request_set_id, self.user_data_size, self.status, self.group_table, self.rsz_offset,
         self.request_set_table) = struct.unpack_from(HEADER_FORMAT, self.file_bytes, 0)
        if magic != RCOL_MAGIC:
            raise ValueError("not an RCOL file (magic %r)" % magic)

    # --- RSZ block

    def read_rsz(self):
        base = self.rsz_offset
        (magic, self.rsz_version, object_count, instance_count, rsz_user_data_count, _reserved, instance_offset,
         data_offset, user_data_offset) = struct.unpack_from("<4s5i3Q", self.file_bytes, base)
        if magic != RSZ_MAGIC:
            raise ValueError("no RSZ block at 0x%X" % base)
        self.rsz_user_data_count = rsz_user_data_count
        self.object_table = list(struct.unpack_from("<%di" % object_count, self.file_bytes, base + 0x30))
        self.instance_classes = []
        self.crc_mismatches = []
        for instance_index in range(instance_count):
            class_hash, class_crc = struct.unpack_from("<II", self.file_bytes, base + instance_offset + 8 * instance_index)
            self.instance_classes.append(class_hash)
            entry = self.type_database.get("%x" % class_hash)
            if instance_index and entry is not None and int(entry["crc"], 16) != class_crc:
                self.crc_mismatches.append(instance_index)
        # Instances follow one another from the data offset; read them all in order.
        self.instance_values = [None]
        self.instance_offsets = [None]
        position = base + data_offset
        for instance_index in range(1, instance_count):
            self.instance_offsets.append(position)
            values, position = self.read_instance(self.instance_classes[instance_index], position)
            self.instance_values.append(values)
        self.rsz_end = position
        self.rsz_expected_end = base + self.user_data_size

    def class_name(self, class_hash):
        entry = self.type_database.get("%x" % class_hash)
        if entry is None:
            self.unknown_class_hashes.add(class_hash)
            return "unknown_%08x" % class_hash
        return entry["name"]

    def read_instance(self, class_hash, position):
        entry = self.type_database.get("%x" % class_hash)
        if entry is None:
            self.unknown_class_hashes.add(class_hash)
            raise ValueError("class hash %08x not in the type database: can't size its instance" % class_hash)
        values = {}
        for field in entry["fields"]:
            if field["array"]:
                position = align_up(position, 4)
                element_count = struct.unpack_from("<i", self.file_bytes, position)[0]
                position += 4
                elements = []
                for _element in range(element_count):
                    element_value, position = self.read_value(field, position)
                    elements.append(element_value)
                values[field["name"]] = elements
            else:
                values[field["name"]], position = self.read_value(field, position)
        return values, position

    def read_value(self, field, position):
        field_type = field["type"]
        if field_type in ("String", "Resource"):
            position = align_up(position, 4)
            char_count = struct.unpack_from("<i", self.file_bytes, position)[0]
            position += 4
            text = self.file_bytes[position:position + 2 * char_count].decode("utf-16-le", errors="replace")
            return text.rstrip("\0"), position + 2 * char_count
        position = align_up(position, field["align"])
        field_size = field["size"]
        raw = self.file_bytes[position:position + field_size]
        end = position + field_size
        if field_type in SCALAR_FORMATS and SCALAR_FORMATS[field_type]:
            value = struct.unpack(SCALAR_FORMATS[field_type], raw)[0]
            if field_type == "F32":
                value = compact_float(value)
            elif field_type == "Object":
                value = ("object", value)
            return value, end
        if field_type == "Data" and field_size in (1, 2, 4, 8):
            return struct.unpack({1: "<B", 2: "<H", 4: "<I", 8: "<Q"}[field_size], raw)[0], end
        if field_type in FLOAT_VECTOR_COUNTS and field_size >= 4 * FLOAT_VECTOR_COUNTS[field_type]:
            return [compact_float(value) for value in
                    struct.unpack_from("<%df" % FLOAT_VECTOR_COUNTS[field_type], raw)], end
        if field_type in INT_VECTOR_COUNTS:
            return list(struct.unpack_from(INT_VECTOR_COUNTS[field_type][0], raw)), end
        if field_type == "Guid":
            return str(uuid.UUID(bytes_le=bytes(raw))), end
        if field_type == "Color":
            return list(raw), end
        self.unread_field_types.add(field_type)
        return {"raw_hex": raw.hex()}, end

    def resolve_instance(self, instance_index, seen=()):
        """An instance as {class name: {field: value}}, Object fields resolved inline."""
        if instance_index <= 0 or instance_index >= len(self.instance_values):
            return None
        class_name = self.class_name(self.instance_classes[instance_index])
        fields = {"_instance": instance_index}
        for field_name, value in self.instance_values[instance_index].items():
            fields[field_name] = self.resolve_value(value, seen + (instance_index,))
        return {class_name: fields}

    def resolve_value(self, value, seen):
        if isinstance(value, tuple) and value[0] == "object":
            if value[1] in seen:
                return {"_instance_cycle": value[1]}
            return self.resolve_instance(value[1], seen)
        if isinstance(value, list):
            return [self.resolve_value(element, seen) for element in value]
        return value

    def object_user_data(self, object_index):
        if object_index < 0 or object_index >= len(self.object_table):
            return None
        return self.resolve_instance(self.object_table[object_index])

    # --- groups and shapes

    def read_groups(self):
        self.groups = []
        for group_index in range(self.group_count):
            offset = self.group_table + GROUP_SIZE * group_index
            (name_offset, name_hash, user_data_index, shape_count, mask_guid_count, shape_table, layer_index,
             mask_bits, mask_guid_table) = struct.unpack_from("<QIiiiQiIQ", self.file_bytes, offset + 16)
            group = {
                "index": group_index,
                "name": self.wide_string(name_offset),
                "name_hash": "%08x" % name_hash,
                "guid": self.guid(offset),
                "layer_guid": self.guid(offset + 64),
                "layer_index": layer_index,
                "mask_bits": mask_bits,
                "mask_guids": [self.guid(mask_guid_table + 16 * mask_index) for mask_index in range(mask_guid_count)],
                "user_data_index": user_data_index,
                "shapes": [self.read_shape(shape_table + SHAPE_SIZE * shape_index, shape_index)
                           for shape_index in range(shape_count)],
            }
            self.groups.append(group)

    def read_shape(self, offset, shape_index):
        (name_offset, name_hash, user_data_index, layer_index, attribute, skip_id_bits, ignore_tag_bits,
         primary_joint_offset, secondary_joint_offset, primary_joint_hash, secondary_joint_hash, shape_type,
         padding) = struct.unpack_from("<QIiiiIIQQIIII", self.file_bytes, offset + 16)
        parameters = self.floats(offset + 80, 20)
        shape = {
            "index_in_group": shape_index,
            "name": self.wide_string(name_offset),
            "name_hash": "%08x" % name_hash,
            "guid": self.guid(offset),
            "kind": SHAPE_TYPES.get(shape_type, "type_%d" % shape_type),
            "joint": self.wide_string(primary_joint_offset),
            "joint_hash": "%08x" % primary_joint_hash,
            "joint2": self.wide_string(secondary_joint_offset),
            "joint2_hash": "%08x" % secondary_joint_hash,
            "layer_index": layer_index,
            "attribute": attribute,
            "skip_id_bits": skip_id_bits,
            "ignore_tag_bits": ignore_tag_bits,
            "user_data_index": user_data_index,
        }
        if padding:
            shape["padding_after_type"] = padding
        shape.update(self.shape_geometry(shape_type, parameters))
        shape["parameters_raw"] = parameters
        return shape

    @staticmethod
    def shape_geometry(shape_type, parameters):
        # via.Sphere = (centre xyz, radius); via.Capsule = p0 (vec3 in 16 bytes), p1 (vec3 in 16 bytes), radius
        # (the file repeats the radius in the 4 floats after p1). Units are the engine's (metres).
        if shape_type in (0x1, 0x2):
            return {"center": parameters[0:3], "radius": parameters[3]}
        if shape_type in (0x3, 0x4):
            geometry = {"p0": parameters[0:3], "p1": parameters[4:7], "radius": parameters[8]}
            if parameters[8:12] != [parameters[8]] * 4:
                geometry["radius_floats"] = parameters[8:12]
            return geometry
        return {}

    # --- request sets

    def read_request_sets(self):
        self.request_sets = []
        for request_index in range(self.request_set_count):
            offset = self.request_set_table + REQUEST_SET_SIZE * request_index
            (request_id, group_index, shape_offset, status, name_offset, name_hash, padding_a, key_name_offset,
             key_hash, padding_b) = struct.unpack_from("<IiiIQIIQII", self.file_bytes, offset)
            self.request_sets.append({
                "index": request_index,
                "id": request_id,
                "name": self.wide_string(name_offset),
                "name_hash": "%08x" % name_hash,
                "key_name": self.wide_string(key_name_offset),
                "key_hash": "%08x" % key_hash,
                "status": status,
                "group_index": group_index,
                "shape_offset": shape_offset,
                "padding": [padding_a, padding_b],
            })

    # --- output

    def classes_used(self):
        classes = {}
        for class_hash in sorted(set(self.instance_classes[1:])):
            entry = self.type_database.get("%x" % class_hash)
            if entry is None:
                continue
            classes[entry["name"]] = {
                "hash": "%08x" % class_hash,
                "instances": sum(1 for instance_hash in self.instance_classes[1:] if instance_hash == class_hash),
                "fields": [{"name": field["name"], "type": field["type"], "original_type": field["original_type"],
                            "size": field["size"], "align": field["align"], "array": field["array"],
                            "native": field["native"]} for field in entry["fields"]],
            }
        return classes

    def to_json(self, source_path):
        object_reached = [0] * len(self.object_table)
        groups_out = []
        for group in self.groups:
            group_out = dict(group)
            group_out["shapes"] = []
            for shape in group["shapes"]:
                shape_out = dict(shape)
                shape_out["user_data"] = self.object_user_data(shape["user_data_index"])
                group_out["shapes"].append(shape_out)
            group_out["request_set_ids"] = []
            groups_out.append(group_out)

        request_sets_out = {}
        duplicate_ids = []
        for request_set in self.request_sets:
            object_reached[request_set["index"]] += 1
            group = self.groups[request_set["group_index"]] if 0 <= request_set["group_index"] < len(self.groups) else None
            request_out = dict(request_set)
            request_out["group_name"] = group["name"] if group else None
            request_out["user_data"] = self.object_user_data(request_set["index"])
            request_out["shapes"] = []
            if group:
                groups_out[group["index"]]["request_set_ids"].append(request_set["id"])
                for shape in group["shapes"]:
                    object_index = shape["user_data_index"] + request_set["shape_offset"]
                    if 0 <= object_index < len(object_reached):
                        object_reached[object_index] += 1
                    shape_out = {key: value for key, value in shape.items() if key != "parameters_raw"}
                    shape_out["user_data_object_index"] = object_index
                    shape_out["user_data"] = self.object_user_data(object_index)
                    request_out["shapes"].append(shape_out)
            key = str(request_set["id"])
            if key in request_sets_out:
                duplicate_ids.append(request_set["id"])
                key = "%s#%d" % (key, request_set["index"])
            request_sets_out[key] = request_out

        shape_object_indices = {shape["user_data_index"] for group in self.groups for shape in group["shapes"]}
        return {
            "source": source_path,
            "header": {
                "group_count": self.group_count, "shape_count": self.shape_count,
                "user_data_count": self.user_data_count, "request_set_count": self.request_set_count,
                "max_request_set_id": self.max_request_set_id, "user_data_size": self.user_data_size,
                "status": self.status, "rsz_version": self.rsz_version,
                "rsz_object_count": len(self.object_table), "rsz_instance_count": len(self.instance_classes),
                "rsz_user_data_count": self.rsz_user_data_count,
            },
            "checks": {
                "rsz_data_read_to": self.rsz_end, "rsz_data_expected_end": self.rsz_expected_end,
                "rsz_data_fully_read": self.rsz_end == self.rsz_expected_end,
                "crc_mismatch_instances": self.crc_mismatches,
                "unknown_class_hashes": ["%08x" % class_hash for class_hash in sorted(self.unknown_class_hashes)],
                "field_types_read_as_hex": sorted(self.unread_field_types),
                "duplicate_request_set_ids": duplicate_ids,
                "objects_reached_more_than_once": [index for index, count in enumerate(object_reached) if count > 1],
                "objects_not_reached_by_request_sets": [index for index, count in enumerate(object_reached)
                                                        if count == 0],
                "objects_not_reached_by_anything": [index for index, count in enumerate(object_reached)
                                                    if count == 0 and index not in shape_object_indices],
            },
            "classes": self.classes_used(),
            "groups": groups_out,
            "request_sets": dict(sorted(request_sets_out.items(),
                                        key=lambda item: (int(item[0].split("#")[0]), item[0]))),
        }


def main(arguments):
    if len(arguments) != 3:
        print(__doc__)
        return 2
    rcol_path, database_path, output_path = arguments
    with open(rcol_path, "rb") as rcol_stream:
        file_bytes = rcol_stream.read()
    with open(database_path, encoding="utf-8") as database_stream:
        type_database = json.load(database_stream)
    rcol = RcolFile(file_bytes, type_database)
    result = rcol.to_json(rcol_path)
    with open(output_path, "w", encoding="utf-8", newline="\n") as output_stream:
        json.dump(result, output_stream, ensure_ascii=False, indent=1)
    checks = result["checks"]
    print("%d groups, %d shapes, %d request sets, %d objects, %d instances -> %s" % (
        rcol.group_count, sum(len(group["shapes"]) for group in rcol.groups), rcol.request_set_count,
        len(rcol.object_table), len(rcol.instance_classes), output_path))
    print("RSZ fully read: %s; crc mismatches %d; unknown classes %d; hex types %s; duplicate ids %d; "
          "objects reached twice %d; objects reached by nothing %d" % (
              checks["rsz_data_fully_read"], len(checks["crc_mismatch_instances"]),
              len(checks["unknown_class_hashes"]), checks["field_types_read_as_hex"],
              len(checks["duplicate_request_set_ids"]), len(checks["objects_reached_more_than_once"]),
              len(checks["objects_not_reached_by_anything"])))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
