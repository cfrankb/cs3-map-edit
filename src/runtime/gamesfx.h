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
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>
#include "sfx_public.h"

class CGame;

// classic sfx dialect hosts (plan identity_reconciliation §2, C6/P4): the
// seven tile-space effects now live in g_fxData past the sheet-generated
// Fx ids. Their sequences ride the animz frameset (FX_SHEET_ANIMZ) and
// advance in animator lockstep (FX_GLOBAL_PHASE), so they stay bit-exact
// with the retired sfx_t/Sfx pipeline. Timeouts became table ttl values.
enum FxSfx : uint16_t
{
    FX_SFX_SPARKLE = MAX_FX, // secret-passage / item sparkle
    FX_SFX_EXPLOSION1,       // fireball explosion
    FX_SFX_EXPLOSION5,       // barrel explosion
    FX_SFX_EXPLOSION6,       // icecube melting
    FX_SFX_EXPLOSION7,       // thunderbolt destruction (yellow)
    FX_SFX_EXPLOSION0,       // placeholder for mob death
    FX_SFX_FLAME,            // barrel flame
    MAX_FX_ALL
};

// frame rect in sheet-pixel space; tables are obsolete, rects now
// arrive from the sheet png's private obLT chunk (tileset loadFx)
struct tileinfo_t
{
    float x;
    float y;
    float w;
    float h;
};

// ---------------------------------------------------------------------------
// extended fx (spec docs/spec/gamespec/extended-fx.md)
// pixel coordinates, multi-frame, up to two layers, owned by CGame.
// frame sequences come from cs3-data-private/pixels/sfx.idx (imageID runs).
// ---------------------------------------------------------------------------

// new id space, independent of Sfx (MIN_SFX = 0xf0); fx never travels
// the sprite_t/tileID pipeline
/*
enum Fx : uint16_t
{
    FX_BLUE_LIGHTNING = 0,
    FX_FIRE_COLUMN,
    FX_MUSHROOM_EXPLOSION,
    FX_ICE_SPIKES,
    FX_SMOKE_BOMB,
    FX_EXPLOSION,      // two-layer: back 34..39 + front 40..45
    FX_BOMB_FUSE_LIT,  // dungeon_gathering: front 46..56
    FX_BOMB_EXPLOSION, // dungeon_gathering: front 57..64
    MAX_FX
};
*/

enum FxFlags : uint8_t
{
    FX_ONESHOT = 0x01,      // plays once, ends at frames * speed (spec I1)
    FX_REPEATABLE = 0x02,   // loops (modulo), ends at ttl (spec I1)
    FX_GLOBAL_PHASE = 0x04, // frame phase comes from the animator's global
                            // offset, not the instance timer (legacy sfx
                            // lockstep, D19; plan identity_reconciliation C6)
};

// frameset a record's layer.base/count index into (fxData_t.sheet);
// D16 keeps the sheet id on the record for the multi-source renderers
enum FxSheet : uint8_t
{
    FX_SHEET_FX = 0,   // sfx.png sheet (g_fxSheet_data / m_tileset_fx)
    FX_SHEET_ANIMZ = 1 // tileset animz frameset (classic sfx sequences)
};

// tile-spawn anchor modes (plan fx-boss-skills §6): how the tile is turned
// into the frame-center anchor. Drawing/culling/hitboxes always use the
// center anchor, so only spawnFx's tile->px conversion consults this.
enum FxAlign : uint8_t
{
    FX_ALIGN_CENTER, // anchor at tile center (explosions, auras, smoke)
    FX_ALIGN_BOTTOM, // tall skyfalls: horizontally centered, frame bottom on the tile bottom
};

// per-instance wire record: pure POD, raw-serialized, 12 bytes
struct fx_t
{
    int16_t x; // world px, anchor = frame center
    int16_t y;
    int16_t ox; // origin tile coords; -1 = not available (px spawn)
    int16_t oy;
    int16_t effectID; // index into g_fxData
    uint16_t timer;   // ticks alive, counts up from 0

    bool isWithin(const int x1, const int y1, const int x2, const int y2) const
    {
        return (x >= x1) && (x < x2) && (y >= y1) && (y < y2);
    }
};

// one layer's sequence on the fx sheet
struct fx_layer_t
{
    uint16_t base;  // sheet-relative first frameID
    uint16_t count; // 0 = layer unused
};

// reserved mechanics provision (spec 1.4): declared, no consumer yet
struct fx_hitbox_t
{
    int16_t dx;
    int16_t dy;
    uint16_t w;
    uint16_t h;
    int type; // mirrors BossData::HitBoxType
};

using FxEndFn = std::function<void(CGame &, const fx_t &)>;

// static definition table entry (g_fxData); never serialized
struct fxData_t
{
    uint16_t id;                           // Fx enum value
    uint16_t sheet;                        // FxSheet: frameset base/count indexes into
    uint8_t speed;                         // ticks per frame (boss speed_anime style)
    uint8_t flags;                         // FxFlags
    uint16_t ttl;                          // lifetime (ticks) for FX_REPEATABLE
    uint16_t w, h;                         // max frame extents, culling only
    uint8_t align = FX_ALIGN_CENTER;       // FxAlign: tile-spawn anchor mode
    fx_layer_t back;                       // drawn before actors
    fx_layer_t front;                      // drawn after actors
    int16_t damage = 0;                    // reserved, unused
    uint8_t splashRadius = 0;              // reserved, unused
    const fx_hitbox_t *hitboxes = nullptr; // reserved, unused
    uint8_t hitboxCount = 0;               // reserved, unused
    FxEndFn onEnd;                         // fired by tickFx; per-effect, table-owned
};

// world-px view bounds for the culling query (spec S2)
struct fxView_t
{
    int left;
    int top;
    int right;
    int bottom;
};

// telegraph severity colors (combat-cues plan B1, ruling 2026-12-09):
// bullet attacks tell YELLOW, heavy skills (damage >= threshold) tell RED
enum TelegraphColor : uint8_t
{
    TELEGRAPH_NONE,
    TELEGRAPH_RED,
    TELEGRAPH_YELLOW,
};

constexpr int TELEGRAPH_RED_DAMAGE = 12;

inline uint8_t telegraphColorFor(const int damage)
{
    return damage >= TELEGRAPH_RED_DAMAGE ? TELEGRAPH_RED : TELEGRAPH_YELLOW;
}

// renderer-facing draw entry (never serialized); frameID is fx-sheet-relative
struct fxDraw_t
{
    int16_t x;
    int16_t y;
    uint16_t frameID;
    int16_t ox; // origin tile (fx_t.ox/oy; -1 = unavailable)
    int16_t oy;
    uint8_t telegraphColor = TELEGRAPH_NONE; // front pass only: skill fx in
    // its lead-in frames -> renderer paints the severity-colored target-tile
    // hint placeholder (RED/YELLOW; NONE = no hint, draw the fx frame)
    uint8_t sheet = FX_SHEET_FX; // FxSheet: frameset frameID indexes into
};

extern std::vector<fxData_t> g_fxData;
// frame rects in imageID order; filled at load from the sfx.png obLT
// metadata chunk, not hardcoded
extern std::vector<tileinfo_t> g_fxSheet_data;

// bounds-checked table lookup; nullptr for unknown id
const fxData_t *fxDataAt(int effectID);

// derived frame index (spec I4): one-shot clamps at count-1, repeatable
// wraps modulo; FX_GLOBAL_PHASE records take the index from globalOffset
// (animator offset) instead of the timer; returns layer.base + sequence index
uint16_t fxFrameIndex(const fx_t &fx, const fxData_t &def, const fx_layer_t &layer,
                      uint16_t globalOffset = 0);

// decode the private obLT chunk payload carried inside sfx.png:
// u32 reserved, u32 version (2), u32 count, then count * {u16 x, y, w, h}
// little-endian; records appended in imageID order
bool parseFxSheetMeta(const uint8_t *data, size_t size, std::vector<tileinfo_t> &out);
