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

#include "valstore.h"
#include <nlohmann/json.hpp>
#include <unordered_map>
#include "logger.h"
#include "shared/helper.h"

namespace
{
    struct ValEntry
    {
        uint16_t id;
        const char *name;
        uint16_t def;
    };

    // defaults mirror the engine constants catalogued in
    // docs/plans/round_up_scattered_settings.md and data/valstore.json
    const ValEntry g_valDefs[] = {
        {ID_FREEZE_TIMER, "ID_FREEZE_TIMER", 80},
        {ID_TIME_FREEZE_DELAY, "ID_TIME_FREEZE_DELAY", 120},
        {ID_TIME_STOP_REVERB, "ID_TIME_STOP_REVERB", 40},
        {ID_GOD_MODE_TIMER, "ID_GOD_MODE_TIMER", 100},
        {ID_RAGE_TIMER, "ID_RAGE_TIMER", 150},
        {ID_SUGAR_RUSH_BASE_DELAY, "ID_SUGAR_RUSH_BASE_DELAY", 200},
        {ID_POISON_DRAIN, "ID_POISON_DRAIN", 2},
        {ID_POISON_INTERVAL, "ID_POISON_INTERVAL", 6},
        {ID_POISON_DEFAULT, "ID_POISON_DEFAULT", 32},
        {ID_POISON_TRAP_DAMAGE, "ID_POISON_TRAP_DAMAGE", 16},
        {ID_TRAP_DAMAGE, "ID_TRAP_DAMAGE", static_cast<uint16_t>(-16)},
        {ID_CLOSURE_TIMER, "ID_CLOSURE_TIMER", 7},
        {ID_RESPAWN_DELAY, "ID_RESPAWN_DELAY", 30},
        {ID_MAX_SUGAR_RUSH_LEVEL, "ID_MAX_SUGAR_RUSH_LEVEL", 5},
        {ID_HINT_SILENCE_MIN, "ID_HINT_SILENCE_MIN", 120},
        {ID_HINT_SILENCE_MAX, "ID_HINT_SILENCE_MAX", 600},
        {ID_EVENT_COUNTDOWN_DELAY, "ID_EVENT_COUNTDOWN_DELAY", 24},
        {ID_MSG_COUNTDOWN_DELAY, "ID_MSG_COUNTDOWN_DELAY", 144},
        {ID_TRAP_MSG_COUNTDOWN_DELAY, "ID_TRAP_MSG_COUNTDOWN_DELAY", 48},
        {ID_INTRO_DELAY, "ID_INTRO_DELAY", 72},
        {ID_HISCORE_DELAY, "ID_HISCORE_DELAY", 120},
        {ID_MONSTER_TELL_LEAD, "ID_MONSTER_TELL_LEAD", 8},
        {ID_CAST_TELL_TTL, "ID_CAST_TELL_TTL", 6},
        {ID_TELEGRAPH_TTL, "ID_TELEGRAPH_TTL", 18},
        {ID_DEFAULT_PLAYER_SPEED, "ID_DEFAULT_PLAYER_SPEED", 3},
        {ID_FAST_PLAYER_SPEED, "ID_FAST_PLAYER_SPEED", 2},
        {ID_MAX_SHIELDS, "ID_MAX_SHIELDS", 2},
        {ID_MAX_FACTOR, "ID_MAX_FACTOR", 4},
        {ID_BARREL_TTL, "ID_BARREL_TTL", 20},
        {ID_ICE_CUBE_DAMAGE, "ID_ICE_CUBE_DAMAGE", 16},
        {ID_MAX_HEALTH, "ID_MAX_HEALTH", 200},
        {ID_DEFAULT_HEALTH, "ID_DEFAULT_HEALTH", 64},
        {ID_DEFAULT_LIVES, "ID_DEFAULT_LIVES", 5},
        {ID_LEVEL_BONUS, "ID_LEVEL_BONUS", 500},
        {ID_SCORE_LIFE, "ID_SCORE_LIFE", 5000},
        {ID_MAX_LIVES, "ID_MAX_LIVES", 99},
    };

    std::unordered_map<uint16_t, uint16_t> g_valStore = [] {
        std::unordered_map<uint16_t, uint16_t> store;
        for (const auto &entry : g_valDefs)
            store[entry.id] = entry.def;
        return store;
    }();
} // namespace

bool loadValStore(const std::string &jsonData)
{
    nlohmann::json root = nlohmann::json::parse(jsonData, nullptr, false);
    if (root.is_discarded() || !root.is_object())
    {
        LOGE("valstore: json parse error");
        return false;
    }
    for (auto it = root.begin(); it != root.end(); ++it)
    {
        const ValEntry *def = nullptr;
        for (const auto &entry : g_valDefs)
        {
            if (it.key() == entry.name)
            {
                def = &entry;
                break;
            }
        }
        if (def == nullptr)
        {
            LOGW("valstore: unknown setting '%s'; skipped", it.key().c_str());
            continue;
        }
        const nlohmann::json &item = it.value();
        if (!item.is_object() || !item.contains("value") || !item["value"].is_number_integer())
        {
            LOGW("valstore: setting '%s' has no integer value; skipped", it.key().c_str());
            continue;
        }
        const long long value = item["value"].get<long long>();
        if (value < -32768 || value > 65535)
        {
            LOGW("valstore: setting '%s' value %lld out of range; skipped",
                 it.key().c_str(), value);
            continue;
        }
        g_valStore[def->id] = static_cast<uint16_t>(value);
    }
    // every catalogued constant should appear in the file; absent ones keep
    // their compiled default (warned so the ledger drifts visibly)
    for (const auto &entry : g_valDefs)
    {
        if (!root.contains(entry.name))
            LOGW("valstore: constant '%s' missing from json; keeping default %u",
                 entry.name, entry.def);
    }
    return true;
}

bool loadValStoreFromFile(const std::string &filepathJson)
{
    const std::vector<uint8_t> data = readFile(filepathJson.c_str());
    if (data.empty())
    {
        LOGE("valstore: cannot read %s", filepathJson.c_str());
        return false;
    }
    return loadValStore(std::string(data.begin(), data.end()));
}

uint16_t getValStore(uint16_t id)
{
    const auto found = g_valStore.find(id);
    if (found == g_valStore.end())
    {
        LOGW("valstore: no value for id %u", id);
        return 0;
    }
    return found->second;
}
