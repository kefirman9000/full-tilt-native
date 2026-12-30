# Roadmap

## Now (sandbox builds)
- [x] Alien, Hero, Mad load and draw on the decomp engine (no original exe involved)
- [x] Generic rules (ft2_control): points per component type, kickouts/sinks re-fire, drain serves next ball, game over
- [x] Full Tilt 1 extra tables (Dragon's Keep, Skulduggery) load with the Space Cadet layout + generic rules
- [x] `--table NAME.DAT` command line option; Windows 64-bit build (llvm-mingw, UCRT, SDL2)
- [x] Hero: plunger shot goes up the wire ramp and comes back down: only a too-soft launch does that now (it rolls
      back to the plunger, as on the original); a short pull is the skill shot, a harder one plays normally
- [x] Dragon's Keep launches; Skulduggery loads and plays (launcher 1034 as plunger, blocker a_blocf raised)
- [x] Unknown FT engine object types: 1034-1038, 1042-1045 (all handled; FT1's 1036 / 1043 translated 2026-12-29)
- [x] Table picker in the game (menu), instead of launch scripts: the launcher's table library, and the game's
      "Back to table library" (winmain.cpp)
- [x] GitHub Actions release build (MSVC) + in-app updater (asks before updating) + log files

## Next
- [x] Optional **Full Tilt 1-style side panel** for FT2 tables (0.9.0: on by default, dot-matrix display, rule status;
      art = the SPLASH_BITMAP title screen read from the table's own exe at run time, see table_art.cpp) (score, ball, player, messages beside the table).
      Was planned: the FT2 title screens the user supplied (Alien Daze, Mad Scientist, Captain Hero), with the stray
      hourglass cursor painted out; table icons (Alien.bmp / Hero.bmp / Mad.bmp) as fallback. Art is NOT committed
      (copyrighted game art); it ships with the user's local package.
- [x] Debug hooks kept as developer options, read once at start-up (pb::DevDebug = FT2_DEBUG, pb::DevNoZ = FT2_NOZ)

## Later: real rules, table by table
- [x] Ghidra on Alien.exe (smallest; done without Ghidra: angr C and hand translation, ft2_alien_rules.cpp). Use Full Tilt 1 CADET.EXE as a reference: its code is what the decomp was
      written from, so matching functions mark shared engine code, and what is left in Alien.exe is the table rules.
- [x] Port each table's rules into its own control file (like control.cpp for Space Cadet)
- [x] Same for Hero, Mad, then Dragon's Keep and Skulduggery (see the one-to-one section below)

## Long term
- [x] A **library of retro decompiled pinball games**: one launcher, many tables/games, each with its own data
      folder and rules module. Keep table-specific code isolated (per-table control files, per-table flags) so new
      games can be added without touching the others.

## Status 2026-11-01 (v0.7.0)
- [x] All six Full Tilt tables play (simple rules); Space Cadet full rules
- [x] FT2 sound effects (Sound/high), table MIDI + Music folders for CD audio
- [x] Graphics: animations (1044/1045), sharp scaling, backdrop, light fades, smooth flippers, scanlines, side score panel
- [x] Launcher: library, Put game files here, high scores, updater (FullTiltUpdate.exe), one-window flow
- [~] Alien Daze real rules: rule table found in Alien.exe (63 components: name, rule function, scores);
      real point values in use (SpaceCadetPinball/ft2_scores.h). Next: port rule functions one by one
      (decompiled C via Ghidra; source path in exe: alien_src\control.cpp). Hero/Mad keep scores inside rule functions.
- [x] Magnets (1042) and light sweeps (1038) need rules (TFt1Magnet, TLightSweeps); Addiction Pinball needs its own engine

## Status 2026-11-02 (v0.8.3)
- [x] Full Tilt 1 rule tables recovered from the 16-bit NE exes (ft2/tools/ft1rules.py): CADET.EXE 88 entries (matches
      control.cpp exactly), DRAGON.EXE 75, PIRATES.EXE 74 (ft2/*_rules.txt). Real scores in use for both tables.
- [x] Dragon's Keep / Skulduggery: real ball instead of the hidden smiley (second bitmap per resolution kept as alternate)
- [x] Glow limited to lights; music on its own thread (no stall on toggle); upstream timer::kill(callback) bug fixed
- [x] Marble Drop marbles as ball styles (tables/_MarbleDrop, imported by the launcher)
- [x] Dragon's Keep: every rule function and quest handler of DRAGON.EXE segment 23 translated
      (SpaceCadetPinball/ft1_dragon.cpp, on by default; FT1_DRAGON_OLD=1 for the earlier rules);
      engine parts added for it: FT1 blockers, light sweeps (1038), holes that keep the ball, ramp events 84-86.
- [x] Dragon's Keep: the info box's own messages (0115) and timed texts (0000/00db), the picture font.
- [x] Skulduggery (PIRATES.EXE, 179 functions in segment 23) translated the same way.
- [x] Skulduggery's cannon (a_cannon, 4-frame blocker) and launcher run their translated rules (ft1_pirates.cpp); the
      launcher has no art in the data.

## Status 2026-11-03 (Captain Hero rules, first pass)
- [x] Hero rule table recovered from hero.exe (133 entries; ft2/tools/ft2rules.py, notes in ft2/hero_controls.txt).
      Hero scores straight from its rule functions through one helper (0x401a38), so the tool also lists the points
      each function passes to it. Mad Scientist's table reads the same way (53 entries in mad.exe).
- [x] Real Hero point values in use (ft2_scores.h); pops escalate 1,000..5,000; henchmen take 5 hits (10,000 x hit)
- [x] Hero skill shot (ss_trigger): soft launch that only just reaches the top, 500,000 / 1,000,000 / extra ball
- [x] Hero battles (0x43d088 1-6 = Quake, Mad Scientist, Mystman, Slime Man, Mr. Pling, Evil Twin; 7 = "Battle
      Villain"): offered at s_sink01 (0x406580, flippers choose: 0x406500/0x406528), started by 0x40787c,
      won via 0x407e08(1) (jackpot, reset to 500,000), lost on drain. Table texts from hero.exe's string table.
- [x] Hero: battle timers, Evil Twin's Krypton-@ rule and Super Jackpot, mystery award, buildings (0.12.0)
- [x] Hero: Mr. Pling's second ball out of s_sink13 (stage 7 is only a debug mode)
- [x] Hero ball saver s_sink30 shut except ball save time / forcefields (was the "endless ball")
- [x] Hero Jackpot (+0x141) and Super Jackpot (+0x149) growth and multiplier
- [x] Hero pop multiplier (0x405de8) and Super Strength/Speed/Flight (0x4061f0)
- [x] Mad Scientist: rule table + scores (points in data variables; ft2rules.py reads their starting values)

## Status 2026-11-13 (0.10.0: Alien Daze rules)
- [x] Alien Daze's rules ported from Alien.exe (SpaceCadetPinball/ft2_alien.cpp, notes in ft2/alien_rules.md):
      five missions, landing gear / landing / spacecraft lock and multiball, tractor beam, stun magnet (s_mag01,
      type 1042, done as a pull circle around the stun kickout), reserve power, multiplier, bonus hold, extra
      ball, artifact trading, jackpot, end-of-ball bonus. Texts come from the user's Alien.exe at run time.
- [x] Alien: cornfield skill shot (with its multiball) and the shoot again light
- [x] Alien and Mad: music per mission / experiment (tabe2-6, tabd2-6)
- [x] Alien: the levitation path animation, a_gate01 behind the ray gun, mission
      music, loop diverter (all in the translation: 0x42d888 / 0x42da44, 0x42d784, 0x431608)
- [x] Mad Scientist rules (ft2/mad_rules.md, SpaceCadetPinball/ft2_mad.cpp)

## Status 2026-11-15 (0.12.0: Captain Hero rules)
- [x] Captain Hero's rules from hero.exe (ft2/hero_rules.md): timed battles, Evil Twin + Super Jackpot, jackpots,
      mystery award, buildings, Be A Hero, extra ball, bumper boost, ramp combo, end-of-ball bonus.
- Decompiling without Ghidra: angr's decompiler (pip install angr) on the control code range gives C with the
  original asserts; label it with part names, texts and helpers (see hero_rules.md).
- Testing rules without aiming: FT2_DEBUG=1 FT2_HITS="part,part,..." sends one hit every 0.6 s after New Game
  ("wait", "drain", flippers allowed); every message the rules show is logged as "FT2DBG show:".
- [x] Dragon's Keep and Skulduggery rule ports (ft1lift/ft1draft)
- [ ] Per-table self-test scenarios in CI (needs game data, which CI does not have: run
      ft2/tools/selftest.sh locally)

## 2026-11-23: Skulduggery one-to-one (v0.13.2)
- Every mission state (0-17) and every rule function of PIRATES.EXE segment 23 is translated in
  SpaceCadetPinball/ft1_pirates.cpp and on by default (FT1_PIRATES_OLD=1 for the earlier recovered rules).
- s_hole19 drops a locked ball into the lock lane below (between s_oneway7 and s_oneway12); s_oneway7 counts kept
  balls rolling out.
- Left: the info box's own engine messages and timed texts, the picture font (pictures show as their letters).

## One-to-one translation of everything (started 2026-11-28)
Goal: every function of each table's rules module, and every Full Tilt 2 engine feature those rules use,
translated from the original exes (as Dragon's Keep and Skulduggery already are), not re-created.
Sources: Ghidra C of hero.exe / Alien.exe / mad.exe (/home/claude/re/out on the dev machine) plus the
disassembly folded into one-line calls (ft2/tools: annot.py -> lift32.py), names from the rule tables.

FT2 engine (common\src of the exes) still to translate:
- [x] scoreman.cpp: the HUD boxes from the DAT `boxes` group (player, ball count, score, jackpot, super jackpot,
      notify, skill shot, game over, extra ball, player 1-4 scores, multiplier, time), each with its font
      (floater_font_a / _c / _big_a) and alignment; 0x409d9c shows a text in box N for N seconds
- [x] scoreman / floater.cpp / fontman.cpp: floating texts and scores over the parts (EmitText 0x40a010 styles
      0/1/2, EmitScore 0x40a374)
- [x] cdaudio.cpp: the per-table music tracks (tabf1-8 in Hero) and track switching (0x40c928, midi::play_ft2_track)
- [x] animations (type 1044): hero.exe 0x40b5b4 messages 113-119 / 1026 and the step timer 0x40b4cc (ft2_animation)
- [x] ball tag +0x140 (engine 0x4464e8 -> sink +0xa5 -> ball), table shake 0x40b9e4, notices 0x5f / 0x60
- [x] blockers (multi-position, codes FT1 + 2), sinks (eject layer / height), gates 64/65, captive ball (1037)

Rules, function by function (rule table entries / functions in the module):
- [x] Captain Hero: hero\src\control.cpp 0x40107c-0x40943c, 245 functions, rule table 133 entries at 0x4403a0
      (ft2_hero.cpp; the default, FT2_HERO_OLD=1 the earlier rules)
- [x] Alien Daze: alien\src\control.cpp 0x42c418-0x432a6c, 127 functions, rule table 63 entries at 0x442dd8
      (ft2_alien_rules.cpp; the default, FT2_ALIEN_OLD=1 the earlier rules). FT2's light group (mad.exe
      0x40f780) numbers its messages as this engine's TLightGroup + 6 (30-53; 43 / 44 the on / light counts); the
      stun magnet s_mag01 (type 1042) is a TFt1Magnet under these rules
- [x] Mad Scientist: mad\src\control.cpp 0x42c500-0x433250, 180 functions, rule table 53 entries at 0x444004
      (ft2_mad_rules.cpp; the default, FT2_MAD_OLD=1 the earlier rules; its 65 type 1045 parts are FT2
      TAnimLight, lit one by one by the rules' light sequences; the flask kickout's FT2 69 drops the ball through
      to collision group 6, the flask)
- [x] Dragon's Keep (DRAGON.EXE segment 23), Skulduggery (PIRATES.EXE segment 23)
- [x] Dragon's Keep / Skulduggery leftovers: the credits / quotes scroller (23:0000 / 23:0012, stop 23:00db /
      23:00ed, texts read from the program's data segment), the engine's info box messages 87-110 (23:0115 /
      23:0127; this engine shows 87-103 and 107-110 itself with the same texts, 104 credits after 60 s idle, 105
      stop, 106 quotes), the keys (23:7afe / 23:9f94: 1MAX, NMAX, PB / GMAX, QUOTE; a flipper key hurries the bonus).
      Message 88 (18:0f52) redraws the box. The engine flag ds:0x1d0 the PB / GMAX cheat toggles is the ball's
      second bitmap (the smiley), read by the ball constructor 3:05af (TBall::SecondBitmap, see ft1_engine.md)
- [x] Dragon's Keep 23:1eda takes the sink's component tag (ds:25a4 a_sink1, 27d8 a_sink18, 25e0 a_sink4)

## 2026-12-29: Full Tilt 1 engine parts checked against the exes
- [x] FT1 1022 is PlayerChanged, 1024 GameOver (ft1_engine.md had them swapped): blocker, magnet, light sweeps,
      timer and Dragon's Keep's table handler (23:1fa4 case 1024: lights 40, 113-115 off at game over) fixed
- [x] Parts keep their MessageField per player on Dragon's Keep and Skulduggery (FT1 base 15:13ae)
- [x] Dragon's Keep's diverters (1043) are one-way walls the rules switch; they were two-way walls that ignored
      the rules, with only the first of their line records
- [x] Accelerators (1036) let the ball through and throw it; they were bouncing walls
- [x] The drain: FT1 1011 only stops its timer; the ball saver sets the ball-in-drain flag (no tilt meanwhile)
- [x] Player change (1022) per part checked against both engines: kickout, gate, hole, spinner, wall; the FT2
      blocker and magnet have no game over case; FT2 code maps had 1022 / 1024 swapped
- [x] FT1 kickback: 76 disarms (ball bounces, no kick) instead of switching it off; its timers as 15:4f92 - 15:5196
