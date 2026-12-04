# Vergil for DMC4 (dmc4_hook plugin)

Special Edition Vergil as a playable character in the DX9 game: a player class in a dmc4_hook plugin DLL, with his
files converted from SE by Albam. The plan and the reasons are in `E:\DMC mod stuffs\Vibed\Vergil\README.md` (phases
V0-V7); the reverse-engineering notes are in `Vibed\RE` (`vergil_se.md`, `character_assumptions*.md`,
`player_setup_resources.md`).

The plugin uses dmc4_hook's public plugin API only (`plugin_sdk\include\dmc4_plugin.h`, API 10 or later). Anything it
would have to reach around the API for is a gap in the hook's groundwork and gets fixed there.

## State

V2: the class "Vergil" (file prefix pl030) is a copy of Dante's class with no slot replaced, so he plays exactly as
Dante, plus 256 bytes of his own memory. "Play as Vergil" makes him player 1 of every room built from then on; it's off
by default. His character file (`nativePC\character\vergil.xml`) makes Dante's setup load his body, head, hair, coat,
coat collision and coat chains (Albam's SE conversion) instead of Dante's; his motions, moves, collision, tables and
sounds are still Dante's.

## Build and install

- `build.bat` (Visual Studio 2022, x86) builds `build\vergil.dll`. It needs a dmc4_hook checkout for the plugin header
  and ImGui: `DMC4_HOOK`, or `..\dmc4_hook` by default.
- Copy `build\vergil.dll` into the game folder's `plugins\`, and `nativePC\character\vergil.xml` plus his converted
  files (`model\game\pl030\...`, from Albam's `scripts\convert_se_arcs.py`) into its `nativePC\`.
- Turn it on with the plugin's "Play as Vergil" checkbox (saved as `plugin.vergil.play` in dmc4_hook.cfg), or start the
  game with the environment variable `DMC4_VERGIL_PLAYER1=1` (test runs).

## Layout

- `src\vergil_plugin.cpp`: registration, the class's create / destroy, the panel.
- `nativePC\character\vergil.xml`: his character file (format: `Vibed\CustomCharacter\manifest.md`).
