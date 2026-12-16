/*
    cs3-runtime-sdl
    Copyright (C) 2025 Francois Blanchette

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
#pragma once
// @enum
enum SoundFx
{
    SOUND_NONE,
    SOUND_GRUUP,
    SOUND_KEY,
    SOUND_0009,
    SOUND_COIN1,
    SOUND_OUCHFAST,
    SOUND_POUF,
    SOUND_POW,
    SOUND_POWERUP,
    SOUND_POWERUP2,
    SOUND_POWERUP3,
    SOUND_BONUS,
    SOUND_BEEP,
    SOUND_GOLD3,
    SOUND_SPRING05,
    SOUND_EXPLOSION1,
    SOUND_EXIT,
    SOUND_DEATH,
    SOUND_BELLS1,
    SOUND_HIT2,
    SOUND_SHOOT3,
    SOUND_SPLASH01,
    SOUND_DINOSAUR3,
    SOUND_DOOR_BUMP,      // locked door bump (bfh1_wood_hit_02.ogg, CC0 rubberduck)
    SOUND_DOOR_UNLOCK,    // door unlocked with key (UnlockDoor.ogg, CC0 per maintainer)
    SOUND_CRUSHER_IMPACT, // crusher end-of-stroke knock (bfh1_rock_hit_01.ogg, CC0 rubberduck)
    SOUND_LEVER_PULL,     // lever pulled (slam_01.ogg, CC0 rubberduck — hash-verified)
    SOUND_TRAP_SNAP,      // plain trap jaw (bfh1_wood_breaking_02.ogg, CC0 rubberduck)
    SOUND_FREEZE_SHATTER, // freeze trap shatter (bfh1_glass_breaking_01.ogg, CC0 rubberduck)
    SOUND_WATER_TICK,     // swamp step plop (plop_01.ogg, CC0 rubberduck)
    SOUND_PASSAGE_RUMBLE, // passage/secret opening rubble (bfh1_rock_falling_01.ogg, CC0 rubberduck)
    SOUND_SPAWN_TING,     // respawn appearance ting (bell_02.ogg, CC0 rubberduck)
    SOUND_TIME_STOP,      // time-freeze bell reverb (gong_01.ogg, CC0 rubberduck)
    SOUND_PUSH_GRIND,     // boulder/ice push grind (impact.ogg, CC0 rubberduck)
    SOUND_VINE_HISS,      // vamplant lash swish (swosh-09.ogg, qubodup public domain)
    SOUND_MONSTER_WAKE,   // egg wake growl (monster_11.ogg, Starninjas CC0; NOT dinosaur3 = B0 attack_sound)
    SOUND_MONSTER_WAKE2,  // non-egg idle-monster wake growl (monster.6.ogg, Starninjas CC0)
    SOUND_WEIRD_04,       // water/swamp wade step A (weird_04.ogg, CC0 rubberduck; parity alt. with WEIRD_05)
    SOUND_WEIRD_05,       // water/swamp wade step B (weird_05.ogg, CC0 rubberduck)
    SOUND_INSECT_ATTACK,  // insect1 attack chirp (bug_02.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_TEDDY_ATTACK,   // teddy93 attack nom (eat_04.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_OCTOPUS_ATTACK, // octopus attack alien call (alien_02.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_MUSH_ATTACK,    // mushroom attack chirp (bug_04.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_EGG_HATCH,      // egg->babydragon hatch burble (burble_02.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_MON_DIE_SM,     // small mob blast death squeak (cute_03.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_MON_DIE_MD,     // medium mob blast death growl (mon_die_md.ogg <- monster.13, Starninjas CC0)
    SOUND_MON_DIE_HV,     // heavy mob blast death thud (bfh1_hit_07.ogg, CC0 rubberduck)
    SOUND_BOSS_HURT,      // boss pain ouch (boss_hurt.ogg <- monster.15, Starninjas CC0; b1 exempt)
    SOUND_BOSS_DIE,       // boss death fanfare (boss_die.ogg, Breviceps 466830 + slam_03, CC0; b1 exempt)
    SOUND_BOSS_BEHOLDER_RAY, // beholder special ray (laser9.ogg, kenney Digital Audio CC0)
    // harpy/beholder picks awaiting maintainer confirmation
    // (docs/plans/combat-cues-implementation-plan.md approval ledger)
    SOUND_SCREAM_01,      // harpy death voice (scream_01.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_SCREAM_02,      // harpy attack shriek (scream_02.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_WEIRD_01_CR,    // harpy attack alt, volley-safe (weird_01_cr.ogg, CC0 rubberduck
                          // 80-CC0-creature; _cr = creatures pack, names collide with 100-CC0-SFX)
    SOUND_WEIRD_03_CR,    // harpy attack alt, shortest (weird_03_cr.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_ALIEN_03,       // beholder pain voice (alien_03.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_ALIEN_04,       // beholder death alt candidate (alien_04.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_MONSTER_01,     // beholder pain alt candidate (monster_01.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_MONSTER_07,     // harpy pain voice (monster_07.ogg, CC0 rubberduck 80-CC0-creature)
    SOUND_BOSS_ARACHINE_HISS,     // arachine lunge hiss (bug_13.ogg, CC0 rubberduck 80-CC0-creature-2)
    SOUND_BOSS_ARACHINE_HISS_ALT, // arachine hiss alt (bug_12.ogg, CC0 rubberduck 80-CC0-creature-2)
    SOUND_BOSS_TELEPORT,    // boss teleport cast placeholder (boss_teleport.ogg <- Glitchedtones freesound 375972, CC0)
    SOUND_COUNT,            // total number of sounds
};
