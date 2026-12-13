"""Reader for DMC5 (RE Engine) effect provider prefabs (.pfb.16 under VFX/EffectProvider), dumped to JSON.

    python dmc5_epv.py <pfb> <rszdmc5.json> <out.json> [--natives <natives\\x64 folder>]

With --natives, a container prefab (via.effect.script.EPVDataContainer, e.g. epv_pl0800.pfb) also has the prefabs
its settings name read and dumped inline, and every element gets the key "<setting ID>-<element ID>" that a
via.effect.script.VFXTriggerTrack StartID / EndID holds (e.g. "0-3": setting ID 0 = epvs_pl0800_yamato_mot_00,
element ID 3). That reading of the key is from the data (the setting IDs and element IDs line up with the trigger
strings); the game code that resolves it wasn't available.

Layout (DMC5 PFB, version 16, from alphaZomega's RE_RSZ.bt, checked on Vergil's 15 providers):
- header: 'PFB\\0', s32 game object count, s32 resource count, s32 game object ref count, u64 game object ref
  table, u64 resource table, u64 RSZ block offset. Game object infos (12 bytes: s32 object index, s32 parent
  object, s32 component count) follow the header at 0x28.
- resources: inline NUL-terminated UTF-16 paths at the resource table (DMC5 PFB only; other files use offsets).
- RSZ block as in dmc5_rcol.py (its reader is reused). Field alignment is from the file start, not the block start
  (the block itself is only 2-aligned in these files).

Element fields are written with the type database's names (the "Desctiption" typo is the engine's). Enum fields are
raw integers; their enum type names are listed under "enum_types". Extern parameters (EffectCustomExternParameter:
v0 name, v1..v4 untyped words) are written raw with each word also read as a float.
"""
import json
import os
import struct
import sys

import dmc5_rcol

PFB_MAGIC = b"PFB\0"
GAME_OBJECT_INFO_SIZE = 12

ELEMENT_ENUM_TYPES = {
    "RelationType": "via.effect.script.EPVDataBase.EffectRelationType",
    "RotationOrder": "via.math.RotationOrder",
    "BaseRotation": "via.effect.script.EPVDataBase.RotateBase",
    "EndType": "via.effect.script.EffectManager.EffectEndType",
    "ActionOnProviderDestroy": "via.effect.script.EffectCommonDefine.EffectActionOnProviderDestroy",
    "ActionOnParentDisappear": "via.effect.script.EffectCommonDefine.EffectActionOnParentDisappear",
}


def word_as_float(word):
    if not isinstance(word, int):
        return None
    return dmc5_rcol.compact_float(struct.unpack("<f", struct.pack("<I", word & 0xFFFFFFFF))[0])


class PrefabFile(dmc5_rcol.RcolFile):
    """A PFB: its header, resources, game objects and RSZ instances (read through dmc5_rcol's RSZ reader)."""

    def __init__(self, file_bytes, type_database):
        self.file_bytes = file_bytes
        self.type_database = type_database
        self.unknown_class_hashes = set()
        self.unread_field_types = set()
        (magic, self.game_object_count, self.resource_count, self.game_object_ref_count, self.game_object_ref_table,
         self.resource_table, self.rsz_offset) = struct.unpack_from("<4s3i3Q", file_bytes, 0)
        if magic != PFB_MAGIC:
            raise ValueError("not a PFB file (magic %r)" % magic)
        self.game_object_infos = [struct.unpack_from("<3i", file_bytes, 0x28 + GAME_OBJECT_INFO_SIZE * object_index)
                                  for object_index in range(self.game_object_count)]
        self.resources = self.read_inline_strings(self.resource_table, self.resource_count)
        # read_rsz checks the end against rsz_offset + user_data_size; a PFB's block runs to the end of the file.
        self.user_data_size = len(file_bytes) - self.rsz_offset
        self.read_rsz()

    def read_inline_strings(self, offset, count):
        strings = []
        position = offset
        for _string in range(count):
            end = position
            while self.file_bytes[end:end + 2] != b"\0\0":
                end += 2
            strings.append(self.file_bytes[position:end].decode("utf-16-le", errors="replace"))
            position = end + 2
        return strings

    def instances_of(self, class_name):
        return [instance_index for instance_index in range(1, len(self.instance_classes))
                if self.class_name(self.instance_classes[instance_index]) == class_name]

    def game_objects(self):
        game_objects = []
        for object_index, parent_index, component_count in self.game_object_infos:
            instance_index = self.object_table[object_index]
            game_object = self.instance_values[instance_index]
            components = [self.class_name(self.instance_classes[self.object_table[component_object]])
                          for component_object in range(object_index + 1, object_index + 1 + component_count)
                          if component_object < len(self.object_table)]
            game_objects.append({"object_index": object_index, "parent_object_index": parent_index,
                                 "name": game_object.get("Name"), "components": components})
        return game_objects

    # --- effect provider data

    def element_summary(self, instance_index):
        values = self.instance_values[instance_index]
        element = {"_instance": instance_index, "class": self.class_name(self.instance_classes[instance_index])}
        for field_name, value in values.items():
            if field_name == "v0":
                element["efx"] = value
            elif field_name == "ExternParameters":
                element["ExternParameters"] = [self.extern_parameter(reference[1]) for reference in value]
            elif field_name == "GroupNameParameters":
                element["GroupNameParameters"] = [self.instance_values[reference[1]] for reference in value]
            elif field_name == "LODLevels":
                element["LODLevels"] = [self.resolve_value(reference, ()) for reference in value]
            elif isinstance(value, tuple):
                element[field_name] = self.resolve_value(value, ())
            else:
                element[field_name] = value
        return element

    def extern_parameter(self, instance_index):
        values = self.instance_values[instance_index]
        return {
            "name": values.get("v0"),
            "words": [values.get("v1"), values.get("v2"), values.get("v3"), values.get("v4")],
            "words_hex": ["%08x" % word if isinstance(word, int) else word
                          for word in (values.get("v1"), values.get("v2"), values.get("v3"), values.get("v4"))],
            "words_as_float": [word_as_float(values.get(name)) for name in ("v1", "v2", "v3", "v4")],
            "ResourceIndex": values.get("ResourceIndex"),
        }

    def element_lists(self):
        """Every EPV data object with an Elements list: {class, version, elements}."""
        lists = []
        for instance_index in range(1, len(self.instance_classes)):
            values = self.instance_values[instance_index]
            if "Elements" not in values or not isinstance(values["Elements"], list):
                continue
            lists.append({
                "class": self.class_name(self.instance_classes[instance_index]),
                "_instance": instance_index,
                "version": values.get("Version"),
                "elements": [self.element_summary(reference[1]) for reference in values["Elements"]
                             if isinstance(reference, tuple)],
            })
        return lists

    def container_settings(self):
        """EPVDataContainer settings: [{kind, comment, id, prefab}] (expert settings have no ID)."""
        settings = []
        for instance_index in self.instances_of("via.effect.script.EPVDataContainer"):
            values = self.instance_values[instance_index]
            for kind, field_name in (("expert", "ExpertData"), ("standard", "StandardData")):
                for reference in values.get(field_name, []):
                    setting = self.instance_values[reference[1]]
                    prefab_reference = setting.get("Data")
                    prefab = None
                    if isinstance(prefab_reference, tuple) and prefab_reference[1] > 0:
                        prefab = self.instance_values[prefab_reference[1]].get("v1")
                    settings.append({"kind": kind, "comment": setting.get("Comment"), "id": setting.get("ID"),
                                     "prefab": prefab})
        return settings

    def checks(self):
        return {
            "rsz_data_read_to": self.rsz_end,
            "file_size": len(self.file_bytes),
            "rsz_data_fully_read": self.rsz_end == len(self.file_bytes),
            "crc_mismatch_instances": self.crc_mismatches,
            "unknown_class_hashes": ["%08x" % class_hash for class_hash in sorted(self.unknown_class_hashes)],
            "field_types_read_as_hex": sorted(self.unread_field_types),
        }


def prefab_path_on_disk(natives_root, prefab_path):
    """'VFX/.../x.pfb' -> <natives>\\vfx\\...\\x.pfb.16 (the extracted files are lower case)."""
    for candidate in (prefab_path + ".16", prefab_path.lower() + ".16"):
        full_path = os.path.join(natives_root, *candidate.split("/"))
        if os.path.isfile(full_path):
            return full_path
    return None


def dump_prefab(pfb_path, type_database, natives_root=None, depth=0):
    with open(pfb_path, "rb") as pfb_stream:
        prefab = PrefabFile(pfb_stream.read(), type_database)
    result = {
        "source": pfb_path,
        "header": {"game_object_count": prefab.game_object_count, "resource_count": prefab.resource_count,
                   "game_object_ref_count": prefab.game_object_ref_count, "rsz_offset": prefab.rsz_offset,
                   "rsz_version": prefab.rsz_version, "rsz_object_count": len(prefab.object_table),
                   "rsz_instance_count": len(prefab.instance_classes),
                   "rsz_user_data_count": prefab.rsz_user_data_count},
        "checks": prefab.checks(),
        "resources": prefab.resources,
        "game_objects": prefab.game_objects(),
        "enum_types": ELEMENT_ENUM_TYPES,
    }
    settings = prefab.container_settings()
    if settings:
        result["container_settings"] = settings
    element_lists = prefab.element_lists()
    if element_lists:
        result["element_lists"] = element_lists
    if settings and natives_root and depth == 0:
        result["children"] = {}
        result["elements_by_key"] = {}
        for setting in settings:
            if not setting["prefab"]:
                continue
            child_path = prefab_path_on_disk(natives_root, setting["prefab"])
            if child_path is None:
                result["children"][setting["prefab"]] = {"missing": True}
                continue
            child = dump_prefab(child_path, type_database, natives_root, depth + 1)
            child["setting"] = setting
            result["children"][setting["prefab"]] = child
            if setting["kind"] != "standard":
                continue
            for element_list in child.get("element_lists", []):
                for element in element_list["elements"]:
                    key = "%s-%s" % (setting["id"], element.get("ID"))
                    entry = {"setting_comment": setting["comment"], "prefab": setting["prefab"], "element": element}
                    if key in result["elements_by_key"]:
                        result["elements_by_key"].setdefault(key + "#duplicates", []).append(entry)
                    else:
                        result["elements_by_key"][key] = entry
    return result


def main(arguments):
    natives_root = None
    if "--natives" in arguments:
        flag_index = arguments.index("--natives")
        natives_root = arguments[flag_index + 1]
        arguments = arguments[:flag_index] + arguments[flag_index + 2:]
    if len(arguments) != 3:
        print(__doc__)
        return 2
    pfb_path, database_path, output_path = arguments
    with open(database_path, encoding="utf-8") as database_stream:
        type_database = json.load(database_stream)
    result = dump_prefab(pfb_path, type_database, natives_root)
    with open(output_path, "w", encoding="utf-8", newline="\n") as output_stream:
        json.dump(result, output_stream, ensure_ascii=False, indent=1)
    element_count = sum(len(element_list["elements"]) for element_list in result.get("element_lists", []))
    print("%s: %d resources, %d settings, %d elements; RSZ fully read: %s -> %s" % (
        os.path.basename(pfb_path), len(result["resources"]), len(result.get("container_settings", [])),
        element_count, result["checks"]["rsz_data_fully_read"], output_path))
    for child_path, child in result.get("children", {}).items():
        if child.get("missing"):
            print("  missing: %s" % child_path)
            continue
        child_elements = sum(len(element_list["elements"]) for element_list in child.get("element_lists", []))
        print("  %s (id %s): %d elements; RSZ fully read: %s" % (
            child_path, child["setting"]["id"], child_elements, child["checks"]["rsz_data_fully_read"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
