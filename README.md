# Vergil for DMC4 (dmc4_hook plugin)

Special Edition Vergil as a playable character in the DX9 game: a player class in a dmc4_hook plugin DLL, with his
files converted from SE by Albam. The plan and the reasons are in `E:\DMC mod stuffs\Vibed\Vergil\README.md` (phases
V0-V7); the reverse-engineering notes are in `Vibed\RE` (`vergil_se.md`, `own_player_class.md`,
`player_move_pipeline.md`, ...). Departures from SE are the user's, listed in the plan.

The plugin uses dmc4_hook's public plugin API only (`plugin_sdk\include\dmc4_plugin.h`, version 27: it ships with the
hook it was built against). Anything it would have to reach around the API for is a gap in the hook and gets fixed
there; what's left are reads and writes of the game's player fields by named offset (`pf::` in `src\vergil.hpp`).

## State

His own class on his own object (DMC4_CLASS_OWN_OBJECT): his models, motions, moves (MoveDef files from Albam's
`scripts\se_movedef.py` and the coded moves here), Yamato / Beowulf / Force Edge as weapon objects, the summoned swords
and their formations, tricks, Judgement Cut and Judgement Cut End, Devil Trigger in SE's two forms, a Doppelganger with
DMC5's delays, his SE HUD and his sounds. Concentration is dropped (the user). From DMC5: Void Slash and Aerial Cleave
(plan and status `Vibed\Vergil\dmc5_moves.md`).

## Build and install

- `build.bat` (Visual Studio 2022, x86) builds `build\vergil.dll`. It needs a dmc4_hook checkout for the plugin header
  and ImGui: `DMC4_HOOK`, or `..\dmc4_hook` by default.
- Copy `build\vergil.dll` into the game folder's `plugins\`, and this repo's `nativePC\` plus his converted files (Albam's
  `scripts\convert_se_arcs.py` output) into its `nativePC\`.
- After a re-conversion of his collision, patch the converted files: `tools\make_shl_col.py <game nativePC> <out
  nativePC>` (Round Trip's blade group in `pl030Shl.col`) and `tools\patch_atk.py <game nativePC> <out nativePC>` (the
  human Rapid Slash's normal hits and marks in `pl030.atk` / `pl030Shl.atk`), then `tools\add_dmc5_hits.py <game
  nativePC> <out nativePC>` (the DMC5 moves' entries, groups and rows). All are idempotent.
- **Release package:** `python tools\make_package.py <out folder> [--build] [--zip] [--compare <a nativePC>]` rebuilds
  everything above from its sources (Albam's conversion and HUD, se_movedef.py's MoveDef files, this repo's nativePC,
  the cancel scripts, the collision patches, the DLL) into `<out>\nativePC` + `<out>\plugins\vergil.dll`, with a
  README.txt, a manifest (md5 per file) and with `--zip` a zip beside it. Unused converted files (SE's costumes,
  shared collision, jump table) are left out. Check it against the test package with `--compare`.
- Pick him for player 1 on the game's character prompt or in dmc4_hook's Plugins panel ("Player 1", saved as
  `character_p1` in dmc4_hook.cfg; dmc4_hook sdk/CharacterSelect), or start the game with `DMC4_PLAYER1=Vergil`
  (`DMC4_VERGIL_PLAYER1=1` still works; test runs, not saved).

## Layout

`src\vergil.hpp` is what the modules share: his fields (`VergilFields`, kept in the player object so a rollback rewinds
them), the named game fields / buttons / actions / effect ids, each module's constants and functions.

| File | What |
|---|---|
| `plugin.cpp` | registration, create / destroy, the panel |
| `slots.cpp` | his vtable slots, the trick / sword / formation rows, SE's hit slot rules |
| `helpers.cpp` | shared helpers: fields, motion and window reads (`begin_tick` / `window_crossed` / `end_tick`), turns, falls, lock-on, sounds, seeds |
| `se_events.cpp` (+ `.inc`) | SE's LMT event windows per motion (tools\make_se_events.py) and ours |
| `tricks.cpp` | the air trick, Trick Up / Down / Side / Forward |
| `cut.cpp`, `jce.cpp` | Judgement Cut (the charge, the cuts and their shells), Judgement Cut End |
| `swords.cpp`, `formations.cpp` | the single summoned sword and the gun commands; Circle / Gale / Assault / Rain |
| `combob.cpp` | Combo B's and Rapid Slash's marks |
| `weapons.cpp` | his weapon objects, the weapon changes, the body's parts |
| `forceedge.cpp`, `roundtrip.cpp`, `drive.cpp` | Force Edge's coded moves, Round Trip, Drive / Over Drive and the same-time pushes |
| `beowulf.cpp` | Beowulf's charge and coded moves, the Beowulf jump |
| `devil.cpp`, `doppel.cpp` | Devil Trigger (SE's forms and table), the Doppelganger |
| `effects.cpp` (+ `se_fx.inc`, `se_mef.inc`, `se_efl39.inc`) | SE's motion effects and effect list 0x39 (tools\make_se_fx.py, make_se_mef.py) |
| `hud.cpp` (+ `hud_data.inc`) | his SE HUD on Dante's cockpit |
| `dmc5.cpp` | DMC5's Void Slash (the rift shell, its pull, collapse and sounds) and Aerial Cleave: windows and effects |

`nativePC\`: his character file (`character\vergil.xml`, format `Vibed\CustomCharacter\manifest.md`), his cancel scripts
(`chartbl\pl030.bin`, tools\make_chartbl.py), the patched `Collision\pl030Shl.col`, the sheath copies of the cut's charge
effects (tools\make_sheath_fx.py), the Yamato's ModelExtension list, the HUD's label font and the DMC5 moves' MoveDef files
(`movedef\vergil_dmc5_*.xml`). The DMC5 readers (`tools\dmc5_clips.py`, `dmc5_rcol.py`, `dmc5_epv.py`, `dmc5_efx.py`)
dump the extracted DMC5 data the moves were built from.
