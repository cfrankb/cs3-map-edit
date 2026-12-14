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

#include <cstdint>
#include <string>

// Tunable engine settings ledger (docs/plans/round_up_scattered_settings.md).
// IDs mirror the keys of data/valstore.json one-to-one. Values are uint16_t;
// signed settings (ID_TRAP_DAMAGE) carry two's-complement semantics -- read
// them back through int16_t. The store is pre-seeded with the engine defaults
// current at authoring time; loadValStore()/loadValStoreFromFile() override.
enum ValStoreId : uint16_t
{
    ID_FREEZE_TIMER = 0,
    ID_TIME_FREEZE_DELAY,
    ID_TIME_STOP_REVERB,
    ID_GOD_MODE_TIMER,
    ID_RAGE_TIMER,
    ID_SUGAR_RUSH_BASE_DELAY,
    ID_POISON_DRAIN,
    ID_POISON_INTERVAL,
    ID_POISON_DEFAULT,
    ID_POISON_TRAP_DAMAGE,
    ID_TRAP_DAMAGE,
    ID_CLOSURE_TIMER,
    ID_RESPAWN_DELAY,
    ID_MAX_SUGAR_RUSH_LEVEL,
    ID_HINT_SILENCE_MIN,
    ID_HINT_SILENCE_MAX,
    ID_EVENT_COUNTDOWN_DELAY,
    ID_MSG_COUNTDOWN_DELAY,
    ID_TRAP_MSG_COUNTDOWN_DELAY,
    ID_INTRO_DELAY,
    ID_HISCORE_DELAY,
    ID_MONSTER_TELL_LEAD,
    ID_CAST_TELL_TTL,
    ID_TELEGRAPH_TTL,
    ID_DEFAULT_PLAYER_SPEED,
    ID_FAST_PLAYER_SPEED,
    ID_MAX_SHIELDS,
    ID_MAX_FACTOR,
    ID_BARREL_TTL,
    ID_ICE_CUBE_DAMAGE,
    ID_MAX_HEALTH,
    ID_DEFAULT_HEALTH,
    ID_DEFAULT_LIVES,
    ID_LEVEL_BONUS,
    ID_SCORE_LIFE,
    ID_MAX_LIVES,
    ID_VALSTORE_COUNT
};

// Parse {"ID_...": {"value": N}, ...}; overrides known IDs, warns and skips
// unknown keys or entries without a numeric "value". False on parse error.
bool loadValStore(const std::string &jsonData);

// readFile() the JSON file, then loadValStore(). False if unreadable.
bool loadValStoreFromFile(const std::string &filepathJson);

// Stored value; 0 (with a warning) for an out-of-range id.
uint16_t getValStore(uint16_t id);
