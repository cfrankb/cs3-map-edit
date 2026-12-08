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
    SOUND_COUNT,          // total number of sounds
};
