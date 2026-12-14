"""Vergil's release package, rebuilt from its sources: never copied from a game folder.

    python make_package.py <out folder> [--build] [--zip] [--compare <a nativePC>] [--convert ...] [--hud ...]
                           [--albam ...] [--dante-ctn ...]

What goes in, in order (later steps write over earlier ones):
1. Albam's conversion of SE Vergil (`scripts\\convert_se_arcs.py` output, `--convert`): its game folders only
   (CONVERT_FOLDERS; not its reports, .blend files or backups, and not its movedef folder, which step 3 remakes), less
   what nothing of his uses (CONVERT_UNUSED: SE's costumes, shared collision, jump table).
2. His HUD (`--hud`, the converted SE cockpit).
3. His MoveDef files from SE's data, made now by Albam's `scripts\\se_movedef.py` (the conversion's copies go stale
   whenever se_movedef.py changes).
4. This repo's nativePC (character file, sheath effects, the bounce trail, the DMC5 moves' MoveDef files, ...), except
   the files the next steps remake (REMADE).
5. The cancel scripts, made now: tools\\make_chartbl.py over Dante's pl006.ctn (`--dante-ctn`) and the conversion's
   convert_se_events.json.
6. The collision patches, in place: tools\\make_shl_col.py, patch_atk.py, add_dmc5_hits.py (each idempotent).
7. build\\vergil.dll into plugins\\ (`--build` runs build.bat first; refused when a source file is newer than it).
Then README.txt, manifest.txt (every file with its md5) and, with `--zip`, Vergil_<plugin commit>.zip beside the
folder. `--compare` lists how the package's nativePC differs from another one (the test package, the game folder).

The output folder is replaced only when it holds an earlier package (its marker file); anything else is refused.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import zipfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(REPO, "tools")
DEFAULTS = {
    "convert": r"E:\DMC mod stuffs\se_convert\vergil",
    "hud": r"E:\DMC mod stuffs\se_convert\vergil_hud\nativePC",
    "albam": r"E:\DMC mod stuffs\blender_addon\addons\albam",
    "dante_ctn": r"E:\DMC mod stuffs\arctool\uPlayerDante-vanilla\chartbl\pl006.ctn",
}
CONVERT_FOLDERS = ("Collision", "chartbl", "effect", "id", "model", "motion", "sound")
# converted but not used by him (nothing names them: the character file, the plugin, his motions and effects)
CONVERT_UNUSED = (
    os.path.join("model", "game", "pl031"), os.path.join("model", "game", "pl034"),   # SE costumes
    os.path.join("model", "game", "pl036"), os.path.join("model", "game", "pl038"),
    os.path.join("Collision", "Dice.col"), os.path.join("Collision", "StageSetToken.col"),   # SE's shared ones
    os.path.join("Collision", "pl030clt.col"),
    os.path.join("chartbl", "pl030_jump.bin"),   # SE's jump table = Dante's DX9 one (beowulf.cpp)
)
REMADE = {os.path.join("chartbl", "pl030.bin"), os.path.join("Collision", "pl030Shl.col")}
MARKER = ".vergil_package"
SOURCE_EXTENSIONS = (".cpp", ".hpp", ".inc", ".h")


def step(message):
    print("==", message)


def copy_tree(source, destination, skip=(), prefix=""):
    """Copies every file; `skip` = paths (relative to `prefix` + the file's path under source) or their folders."""
    copied = 0
    for folder, _folders, files in os.walk(source):
        for name in files:
            full = os.path.join(folder, name)
            relative = os.path.relpath(full, source)
            named = os.path.join(prefix, relative)
            if any(named == path or named.startswith(path + os.sep) for path in skip):
                continue
            target = os.path.join(destination, relative)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            shutil.copy2(full, target)
            copied += 1
    return copied


def run(arguments, cwd=None):
    environment = dict(os.environ, PYTHONIOENCODING="utf-8")
    result = subprocess.run(arguments, cwd=cwd, env=environment, capture_output=True, text=True, encoding="utf-8",
                            errors="replace")
    if result.returncode != 0:
        sys.exit("failed: %s\n%s\n%s" % (" ".join(arguments), result.stdout[-3000:], result.stderr[-3000:]))
    return result.stdout


def git(*arguments, cwd=REPO):
    try:
        return subprocess.run(["git", *arguments], cwd=cwd, capture_output=True, text=True).stdout.strip()
    except OSError:
        return ""


def digest(path):
    with open(path, "rb") as handle:
        return hashlib.md5(handle.read()).hexdigest()


def files_under(root):
    found = {}
    for folder, _folders, files in os.walk(root):
        for name in files:
            full = os.path.join(folder, name)
            found[os.path.relpath(full, root)] = full
    return found


def prepare_output(out):
    if os.path.isdir(out) and os.listdir(out):
        if not os.path.isfile(os.path.join(out, MARKER)):
            sys.exit("refused: %s exists and isn't an earlier package (no %s)" % (out, MARKER))
        shutil.rmtree(out)
    os.makedirs(out)
    open(os.path.join(out, MARKER), "w").close()


def check_dll(dll):
    if not os.path.isfile(dll):
        sys.exit("no %s: build first (--build)" % dll)
    built = os.path.getmtime(dll)
    newer = [os.path.relpath(path, REPO) for path in files_under(os.path.join(REPO, "src")).values()
             if path.endswith(SOURCE_EXTENSIONS) and os.path.getmtime(path) > built]
    if newer:
        sys.exit("refused: %s is older than %s (--build)" % (dll, ", ".join(sorted(newer)[:5])))


def hook_commit():
    hook = os.environ.get("DMC4_HOOK", os.path.join(os.path.dirname(REPO), "dmc4_hook"))
    return git("log", "-1", "--format=%h %s", cwd=hook) if os.path.isdir(hook) else ""


def write_readme(out, plugin_version, hook_version):
    text = """Vergil for Devil May Cry 4 (DX9), a dmc4_hook plugin
====================================================

Special Edition Vergil, playable: his model, moves, weapons (Yamato, Beowulf, Force Edge), summoned swords,
Judgement Cut / Judgement Cut End, Devil Trigger, the Doppelganger, his HUD and sounds, plus moves from DMC5.

Needs dmc4_hook with plugin support (plugin API 31 or later for everything; he runs from 28, without his wall run
below 29, the Grim Trick's grip points below 30 and the Flying Swallow's pass-through below 31) and its MoveDef
mod on.

Install
-------
1. Copy this folder's nativePC\\ into the game folder's nativePC\\ (or install the folder with a mod manager).
2. Copy plugins\\vergil.dll into the game folder's plugins\\.
3. Start the game and pick Vergil on the character prompt (after Nero's entries, on every difficulty and Bloody
   Palace), or in dmc4_hook's Plugins panel.

Versions
--------
plugin   %s
built against dmc4_hook   %s
""" % (plugin_version, hook_version or "(unknown)")
    with open(os.path.join(out, "README.txt"), "w", encoding="utf-8", newline="\r\n") as handle:
        handle.write(text)


def write_manifest(out):
    lines = []
    for relative, full in sorted(files_under(out).items()):
        if relative in (MARKER, "manifest.txt"):
            continue
        lines.append("%s  %10d  %s" % (digest(full), os.path.getsize(full), relative))
    with open(os.path.join(out, "manifest.txt"), "w", encoding="utf-8", newline="\r\n") as handle:
        handle.write("\n".join(lines) + "\n")
    return len(lines)


def compare(package_native, other_native):
    mine, theirs = files_under(package_native), files_under(other_native)
    only_package = sorted(set(mine) - set(theirs))
    differ = sorted(path for path in set(mine) & set(theirs) if digest(mine[path]) != digest(theirs[path]))
    only_other = sorted(set(theirs) - set(mine))
    print("compare with %s: %d files the same, %d differ, %d only in the package, %d only there" % (
        other_native, len(set(mine) & set(theirs)) - len(differ), len(differ), len(only_package), len(only_other)))
    for label, paths in (("differs", differ), ("only in the package", only_package), ("only there", only_other)):
        for path in paths[:60]:
            print("  %-20s %s" % (label, path))
        if len(paths) > 60:
            print("  ... %d more" % (len(paths) - 60))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out")
    parser.add_argument("--build", action="store_true", help="run build.bat first")
    parser.add_argument("--zip", action="store_true", help="also write Vergil_<commit>.zip beside the folder")
    parser.add_argument("--compare", help="a nativePC folder to list the differences against")
    for key, value in DEFAULTS.items():
        parser.add_argument("--" + key.replace("_", "-"), default=value)
    options = parser.parse_args()
    out = os.path.abspath(options.out)
    native = os.path.join(out, "nativePC")

    if options.build:
        step("building the plugin")
        run(["cmd", "/c", os.path.join(REPO, "build.bat")], cwd=REPO)
    dll = os.path.join(REPO, "build", "vergil.dll")
    check_dll(dll)
    for label, path in (("conversion", options.convert), ("HUD", options.hud), ("Albam", options.albam),
                        ("Dante's .ctn", options.dante_ctn)):
        if not os.path.exists(path):
            sys.exit("no %s at %s" % (label, path))

    prepare_output(out)
    step("1. Albam's conversion: " + options.convert)
    for folder in CONVERT_FOLDERS:
        source = os.path.join(options.convert, folder)
        if os.path.isdir(source):
            copied = copy_tree(source, os.path.join(native, folder), skip=CONVERT_UNUSED, prefix=folder)
            print("   %-10s %5d files" % (folder, copied))
    step("2. the HUD: " + options.hud)
    print("   %d files" % copy_tree(options.hud, native))
    step("3. MoveDef files from se_movedef.py")
    work = os.path.join(out, "_work")
    run([sys.executable, os.path.join(options.albam, "scripts", "se_movedef.py"), work], cwd=options.albam)
    print("   %d files" % copy_tree(os.path.join(work, "movedef"), os.path.join(native, "movedef")))
    shutil.rmtree(work)
    step("4. this repo's nativePC")
    print("   %d files" % copy_tree(os.path.join(REPO, "nativePC"), native, skip=REMADE))
    step("5. the cancel scripts (make_chartbl.py)")
    os.makedirs(os.path.join(native, "chartbl"), exist_ok=True)
    run([sys.executable, os.path.join(TOOLS, "make_chartbl.py"), options.dante_ctn,
         os.path.join(options.convert, "convert_se_events.json"), os.path.join(native, "chartbl", "pl030.bin")])
    step("6. collision patches")
    for tool in ("make_shl_col.py", "patch_atk.py", "add_dmc5_hits.py"):
        run([sys.executable, os.path.join(TOOLS, tool), native, native])
        print("   " + tool)
    step("7. the plugin")
    os.makedirs(os.path.join(out, "plugins"))
    shutil.copy2(dll, os.path.join(out, "plugins", "vergil.dll"))

    plugin_version = git("describe", "--always", "--dirty")
    write_readme(out, plugin_version, hook_commit())
    count = write_manifest(out)
    print("package: %s (%d files, plugin %s)" % (out, count, plugin_version))
    if options.compare:
        compare(native, options.compare)
    if options.zip:
        archive = os.path.join(os.path.dirname(out), "Vergil_%s.zip" % plugin_version)
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as bundle:
            for relative, full in sorted(files_under(out).items()):
                if relative != MARKER:
                    bundle.write(full, relative)
        print("zip: %s (%.1f MB)" % (archive, os.path.getsize(archive) / 1e6))


if __name__ == "__main__":
    main()
