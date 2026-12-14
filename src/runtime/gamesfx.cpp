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

#include <algorithm>

#include "gamesfx.h"
#include "animzdata.h"
#include "logger.h"
#include "sfx_private.h"

// layer base/frames from the FxLayer enum in sfx_private.h (generated
// from cs3-data-private/pixels/sfx.idx); sequences without an explicit
// EffectBack/EffectFront suffix are front-layer.
// ponytail: speed/ttl are design placeholders until per-effect tuning.
std::vector<fxData_t> g_fxData = {
    {.id = FX_BLUE_LIGHTNING, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 48,
     .align = FX_ALIGN_BOTTOM, .back = {0, 0}, .front = {FX_BLUE_LIGHTNING_BASEID, FX_BLUE_LIGHTNING_FRAMES}, .onEnd = nullptr},
    {.id = FX_FIRE_COLUMN, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 48,
     .align = FX_ALIGN_BOTTOM, .back = {0, 0}, .front = {FX_FIRE_COLUMN_BASEID, FX_FIRE_COLUMN_FRAMES}, .onEnd = nullptr},
    {.id = FX_MUSHROOM_EXPLOSION, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 48,
     .back = {0, 0}, .front = {FX_MUSHROOM_EXPLOSION_BASEID, FX_MUSHROOM_EXPLOSION_FRAMES}, .onEnd = nullptr},
    {.id = FX_ICE_SPIKES, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 48,
     .align = FX_ALIGN_BOTTOM, .back = {0, 0}, .front = {FX_ICE_SPIKES_BASEID, FX_ICE_SPIKES_FRAMES}, .onEnd = nullptr},
    {.id = FX_SMOKE_BOMB, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 32,
     .back = {0, 0}, .front = {FX_SMOKE_BOMB_BASEID, FX_SMOKE_BOMB_FRAMES}, .onEnd = nullptr},
    {.id = FX_EXPLOSION, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 48, .h = 48,
     .back = {FX_EXPLOSION_BACK_BASEID, FX_EXPLOSION_BACK_FRAMES}, .front = {FX_EXPLOSION_FRONT_BASEID, FX_EXPLOSION_FRONT_FRAMES}, .onEnd = nullptr},
    {.id = FX_BOMB_FUSE_LIT, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 48, .h = 48,
     .back = {0, 0}, .front = {FX_BOMB_FUSE_LIT_BASEID, FX_BOMB_FUSE_LIT_FRAMES}, .onEnd = nullptr},
    {.id = FX_BOMB_EXPLOSION, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 48, .h = 48,
     .back = {0, 0}, .front = {FX_BOMB_EXPLOSION_BASEID, FX_BOMB_EXPLOSION_FRAMES}, .onEnd = nullptr},
    {.id = FX_POISON_AURA, .sheet = 0, .speed = 6, .flags = 0, .ttl = 0, .w = 32, .h = 32,
     .back = {FX_POISON_AURA_BACK_BASEID, FX_POISON_AURA_BACK_FRAMES}, .front = {FX_POISON_AURA_FRONT_BASEID, FX_POISON_AURA_FRONT_FRAMES}, .onEnd = nullptr},
    // environmental feedback cues sheet pass (2026-12-06). These sheet ids
    // land ahead of the FX_SFX_* block, shifting every FX_SFX_* id by 7;
    // the fx save block persists effectID, so ENGINE_VERSION bumps too.
    // C3 swamp entry splash
    {.id = FX_WATER_SPLASH, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 32, .align = FX_ALIGN_BOTTOM, .back = {0, 0}, .front = {FX_WATER_SPLASH_BASEID, FX_WATER_SPLASH_FRAMES}, .onEnd = nullptr},
    // C3 rising bubbles while wading (loops out its ttl)
    {.id = FX_WATER_BUBBLES, .sheet = 0, .speed = 6, .flags = FX_REPEATABLE, .ttl = 60, .w = 64, .h = 64, .back = {0, 0}, .front = {FX_WATER_BUBBLES_BASEID, FX_WATER_BUBBLES_FRAMES}, .onEnd = nullptr},
    // A3 lever, C1 slam, D2 ice landing grit
    {.id = FX_DUST_PUFF, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 32, .h = 32, .align = FX_ALIGN_BOTTOM, .back = {0, 0}, .front = {FX_DUST_PUFF_BASEID, FX_DUST_PUFF_FRAMES}, .onEnd = nullptr},
    // D2 ice-cube arrest shockwave
    {.id = FX_IMPACT_RING, .sheet = 0, .speed = 4, .flags = FX_ONESHOT, .ttl = 0, .w = 48, .h = 48, .back = {0, 0}, .front = {FX_IMPACT_RING_BASEID, FX_IMPACT_RING_FRAMES}, .onEnd = nullptr},
    // F3 time-stop clock wavefront
    {.id = FX_TIME_STOP, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 64, .h = 64, .back = {0, 0}, .front = {FX_TIME_STOP_BASEID, FX_TIME_STOP_FRAMES}, .onEnd = nullptr},
    // F1 monster wake breath
    {.id = FX_WAKE_PUFF, .sheet = 0, .speed = 6, .flags = FX_ONESHOT, .ttl = 0, .w = 48, .h = 48, .back = {0, 0}, .front = {FX_WAKE_PUFF_BASEID, FX_WAKE_PUFF_FRAMES}, .onEnd = nullptr},
    // E1 drop-shaft vortex (loops out its ttl on the descent)
    {.id = FX_WHIRLPOOL, .sheet = 0, .speed = 6, .flags = FX_REPEATABLE, .ttl = 40, .w = 32, .h = 32, .back = {0, 0}, .front = {FX_WHIRLPOOL_BASEID, FX_WHIRLPOOL_FRAMES}, .onEnd = nullptr},
    // C4 vamplant lash (green symmetrical impact variant)
    {.id = FX_VINE_LASH, .sheet = 0, .speed = 4, .flags = FX_ONESHOT, .ttl = 0, .w = 48, .h = 48, .back = {0, 0}, .front = {FX_VINE_LASH_BASEID, FX_VINE_LASH_FRAMES}, .onEnd = nullptr},
    // A2 locked-door key hint (loops out its ttl on the bump)
    {.id = FX_KEY_GLOW, .sheet = 0, .speed = 6, .flags = FX_REPEATABLE, .ttl = 24, .w = 48, .h = 48, .back = {0, 0}, .front = {FX_KEY_GLOW_BASEID, FX_KEY_GLOW_FRAMES}, .onEnd = nullptr},
    // combat-cues Track V telegraph target marker (pvfx target-mark): the
    // renderers blit both color rows straight off the sheet from the
    // telegraph draw entries, so this row is never spawned -- it exists to
    // keep g_fxData parallel with the generated Fx ids (the FX_SFX_* block
    // follows at MAX_FX). YELLOW row: FX_TARGET_MARK_YELLOW_BASEID.
    {.id = FX_TARGET_MARK, .sheet = 0, .speed = 4, .flags = FX_REPEATABLE, .ttl = 18, .w = 68, .h = 68, .back = {0, 0}, .front = {FX_TARGET_MARK_RED_BASEID, FX_TARGET_MARK_RED_FRAMES}, .onEnd = nullptr},
    // classic sfx dialect hosts (C6/P4): 16px animz sequences at animator
    // global speed (animate() every 3 ticks), lockstep phase (D19), and the
    // retired SfxTimeout constants as ttl; pixel-identical to sfx_t.
    {.id = FX_SFX_SPARKLE, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 200, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_SPARKLE, ANIMZ_SPARKLE_LEN}, .onEnd = nullptr},
    {.id = FX_SFX_EXPLOSION1, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 10, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_EXPLOSION1, ANIMZ_EXPLOSION1_LEN}, .onEnd = nullptr},
    {.id = FX_SFX_EXPLOSION5, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 10, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_EXPLOSION5, ANIMZ_EXPLOSION5_LEN}, .onEnd = nullptr},
    {.id = FX_SFX_EXPLOSION6, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 10, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_EXPLOSION6, ANIMZ_EXPLOSION6_LEN}, .onEnd = nullptr},
    {.id = FX_SFX_EXPLOSION7, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 10, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_EXPLOSION7, ANIMZ_EXPLOSION7_LEN}, .onEnd = nullptr},
    {.id = FX_SFX_EXPLOSION0, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 10, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_EXPLOSION0, ANIMZ_EXPLOSION0_LEN}, .onEnd = nullptr},
    {.id = FX_SFX_FLAME, .sheet = FX_SHEET_ANIMZ, .speed = 3, .flags = FX_REPEATABLE | FX_GLOBAL_PHASE, .ttl = 20, .w = 16, .h = 16,
     .back = {0, 0}, .front = {ANIMZ_FLAME, ANIMZ_FLAME_LEN}, .onEnd = nullptr},
};

// filled by the sheet loader from the sfx.png obLT metadata (imageID order)
std::vector<tileinfo_t> g_fxSheet_data;

const fxData_t *fxDataAt(const int effectID)
{
    if (effectID < 0 || static_cast<size_t>(effectID) >= g_fxData.size())
        return nullptr;
    return &g_fxData[static_cast<size_t>(effectID)];
}

uint16_t fxFrameIndex(const fx_t &fx, const fxData_t &def, const fx_layer_t &layer,
                      const uint16_t globalOffset)
{
    if (layer.count == 0)
        return layer.base;
    if (def.flags & FX_GLOBAL_PHASE)
        // animator lockstep: every instance of the record shows the same
        // frame (legacy sfx behavior, D19)
        return static_cast<uint16_t>(layer.base + globalOffset % layer.count);
    const uint32_t step = def.speed ? def.speed : 1;
    const uint32_t seq = fx.timer / step;
    const uint32_t idx = (def.flags & FX_REPEATABLE)
                             ? seq % layer.count
                             : std::min<uint32_t>(seq, layer.count - 1);
    return static_cast<uint16_t>(layer.base + idx);
}

bool parseFxSheetMeta(const uint8_t *data, const size_t size, std::vector<tileinfo_t> &out)
{
    auto rd16 = [](const uint8_t *p)
    { return static_cast<uint16_t>(p[0] | (p[1] << 8)); };
    auto rd32 = [](const uint8_t *p)
    {
        return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    };
    if (!data || size < 12)
    {
        LOGE("fx sheet meta: too short (%zu bytes)", size);
        return false;
    }
    const uint32_t version = rd32(data + 4);
    const uint32_t count = rd32(data + 8);
    if (version != 2)
    {
        LOGE("fx sheet meta: unsupported version %u", version);
        return false;
    }
    if (size < 12 + static_cast<size_t>(count) * 8)
    {
        LOGE("fx sheet meta: %u records do not fit in %zu bytes", count, size);
        return false;
    }
    out.reserve(out.size() + count);
    for (uint32_t i = 0; i < count; ++i)
    {
        const uint8_t *p = data + 12 + static_cast<size_t>(i) * 8;
        out.push_back({static_cast<float>(rd16(p)), static_cast<float>(rd16(p + 2)),
                       static_cast<float>(rd16(p + 4)), static_cast<float>(rd16(p + 6))});
    }
    return true;
}
