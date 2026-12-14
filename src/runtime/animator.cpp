/*
    cs3-runtime-sdl
    Copyright (C) 2024  Francois Blanchette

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
#include "animator.h"
#include "tilesdata.h"
#include "animzdata.h"
#include "gamesfx.h"
#include "layerdata.h"
#include <cstring>
#include <vector>
#include <array>
#include "shared/IFile.h"
#include "logger.h"
#include "game.h"
#include "shared/ISerial.h"

#define _U(_v) static_cast<uint32_t>(_v)

constexpr uint8_t NO_SPECIAL_ID = 0;
constexpr const size_t SEQ_COUNT = 29; // 36 - 7 sfx rows retired with sfx_t (C6/P4)

constexpr const std::array<CAnimator::animzSeq_t, SEQ_COUNT> g_animzSeq = {{
    {TILES_DIAMOND, ANIMZ_DIAMOND, ANIMZ_DIAMOND_LEN, NO_SPECIAL_ID},
    {TILES_INSECT1, ANIMZ_INSECT1_DN, ANIMZ_INSECT1_LEN, ANIMZ_INSECT1},
    {TILES_SWAMP, ANIMZ_SWAMP, ANIMZ_SWAMP_LEN, NO_SPECIAL_ID},
    {TILES_FORCEF94, ANIMZ_FORCEF94, ANIMZ_FORCEF94_LEN, NO_SPECIAL_ID},
    {TILES_VAMPLANT, ANIMZ_VAMPLANT, ANIMZ_VAMPLANT_LEN, NO_SPECIAL_ID},
    {TILES_ORB, ANIMZ_ORB, ANIMZ_ORB_LEN, NO_SPECIAL_ID},
    {TILES_TEDDY93, ANIMZ_TEDDY93, ANIMZ_TEDDY93_LEN, NO_SPECIAL_ID},
    {TILES_LUTIN, ANIMZ_LUTIN, ANIMZ_LUTIN_LEN, NO_SPECIAL_ID},
    {TILES_OCTOPUS, ANIMZ_OCTOPUS, ANIMZ_OCTOPUS_LEN, NO_SPECIAL_ID},
    {TILES_TRIFORCE, ANIMZ_TRIFORCE, ANIMZ_TRIFORCE_LEN, NO_SPECIAL_ID},
    {TILES_YAHOO, ANIMZ_YAHOO, ANIMZ_YAHOO_LEN, NO_SPECIAL_ID},
    {TILES_YIGA, ANIMZ_YIGA, ANIMZ_YIGA_LEN, NO_SPECIAL_ID},
    {TILES_GHOST, ANIMZ_GHOST, ANIMZ_GHOST_LEN, NO_SPECIAL_ID},
    {TILES_MANKA, ANIMZ_MANKA, ANIMZ_MANKA_LEN, NO_SPECIAL_ID},
    {TILES_MUSH_IDLE, ANIMZ_MUSH_DOWN, ANIMZ_MUSHROOM_LEN, ANIMZ_MUSHROOM},
    {TILES_WHTEWORM, ANIMZ_WHTEWORM, ANIMZ_WHTEWORM_LEN / 2, ANIMZ_WHTEWORM},
    {TILES_ETURTLE, ANIMZ_ETURTLE, ANIMZ_ETURTLE_LEN / 2, ANIMZ_ETURTLE},
    {TILES_DEICO, ANIMZ_DEICO, ANIMZ_DEICO_LEN, NO_SPECIAL_ID}, // deico
    //{TILES_DRAGO, ANIMZ_DRAGO, ANIMZ_DRAGO_LEN / 2, ANIMZ_DRAGO},
    {TILES_FIREBALL_SM, ANIMZ_FIREBALL_SM, ANIMZ_FIREBALL_SM_LEN, NO_SPECIAL_ID},
    {TILES_DOORS_LEAF, ANIMZ_DOORS_LEAF, ANIMZ_DOORS_LEAF_LEN, NO_SPECIAL_ID},
    {TILES_FIREBALL, ANIMZ_FIREBALL, ANIMZ_FIREBALL_LEN, NO_SPECIAL_ID},
    {TILES_FIRE, ANIMZ_FIRE, ANIMZ_FIRE_LEN, NO_SPECIAL_ID},
    {TILES_BULLETY1, ANIMZ_BULLETY1, ANIMZ_BULLETY1_LEN, NO_SPECIAL_ID},
    {TILES_FLAME, ANIMZ_FLAME, ANIMZ_FLAME_LEN, NO_SPECIAL_ID},
    // the seven SFX_* rows were retired with the sfx_t dialect (C6/P4);
    // their sequences animate via g_fxData FX_GLOBAL_PHASE records now
    {TILES_SKELETON, ANIMZ_SKELETON, ANIMZ_SKELETON_LEN, ANIMZ_SKELETON},
    {TILES_ZOMBIE, ANIMZ_ZOMBIE, ANIMZ_ZOMBIE_LEN / 4, ANIMZ_ZOMBIE},
    {TILES_BABYDRAGON, ANIMZ_BABYDRAGON, ANIMZ_BABYDRAGON_LEN, ANIMZ_BABYDRAGON}, // baby dragon animator
    {TILES_STARS_TR, ANIMZ_STARS, ANIMZ_STARS_LEN, NO_SPECIAL_ID},                // spinning star
    {TILES_HEART, ANIMZ_HEART, ANIMZ_HEART_LEN, NO_SPECIAL_ID},                   // pulsing heart
}};

CAnimator::CAnimator() : m_seqIndex(g_animzSeq.size(), 0)
{
    // sanity check
    if (_U(TILES_TOTAL_COUNT) > _U(MAX_TILES))
        LOGE("TILES_XXXX over the limit");

    for (const auto &seq : g_animzSeq)
    {
        m_seqLookUp[seq.srcTile] = animzInfo_t{
            .frames = seq.count,
            .base = seq.specialID,
            .offset = 0,
        };
    }
}

void CAnimator::reloadTileData()
{
    memset(m_tileMainLayer, NO_ANIMZ, sizeof(m_tileMainLayer));
    memset(m_tileLayer, '\0', sizeof(m_tileLayer));
    for (size_t i = 0; i < (size_t)TOTAL_TILE_COUNT; ++i)
    {
        const auto &data = g_layerdata[i];
        // if animated (save current index)
        if (data.nextTile && !(data.flags & TILE_FLAG_MANUAL))
            m_tileLayer[i] = i;
    }
}

CAnimator::~CAnimator()
{
}

void CAnimator::animate()
{
    // main layer tiles
    int i = 0;
    for (const auto &seq : g_animzSeq)
    {
        int32_t &index = m_seqIndex[i];
        m_tileMainLayer[seq.srcTile] = seq.startSeq + index;
        index = index < seq.count - 1 ? index + 1 : 0;
        ++i;
    }
    ++m_offset;

    // additional layer tiles
    for (auto &tileID : m_tileLayer)
    {
        if (!tileID)
            continue;
        if (tileID >= TOTAL_TILE_COUNT)
        {
            LOGW("out of bound layer tile: %u", tileID);
            break;
        }
        const auto &data = g_layerdata[tileID];
        if (!(data.flags & TILE_FLAG_MANUAL) &&
            data.nextTile &&
            data.animeSpeed &&
            (m_offset % data.animeSpeed == 0))
            tileID = data.nextTile;
    }

    // automators
    CGame *game = CGame::getGame();
    for (auto &a : game->automators())
    {
        if (a.active)
        {
            if (a.ttl > 0)
            {
                --a.ttl;
                continue;
            }
            CLayer *layer = game->getMap().getLayer(a.layerID);
            const uint16_t tileID = layer->at(a.x, a.y);
            const layerdata_t &ld = g_layerdata[tileID];
            const bool pressure = (ld.flags & TILE_FLAG_PRESSURE_PAD) != 0;
            const bool flipflop = (ld.flags & TILE_FLAG_FLIP_FLOP) != 0;
            uint16_t nextTile = 0;
            if (pressure)
            {
                // the boot orientation dictates the flip: a pad authored at
                // its chain head presses forward, one authored at the tail
                // presses backward into the chain
                const bool pressed = game->spriteAt(a.x, a.y);
                const bool fwd = a.is_reverse_origin ? !pressed : pressed;
                nextTile = fwd ? ld.nextTile : ld.backTile;
            }
            else if (flipflop)
            {
                // follower: mirrors the direction vote of the pad sharing
                // its ATTR_AUTO slot (automator_t::attr is the link key)
                const automator_t *pad = nullptr;
                for (const auto &o : game->automators())
                    if (o.attr && o.attr == a.attr &&
                        (g_layerdata[o.tileID].flags & TILE_FLAG_PRESSURE_PAD))
                    {
                        pad = &o;
                        break;
                    }
                const bool pressed = pad && game->spriteAt(pad->x, pad->y);
                const bool fwd = a.is_reverse_origin ? !pressed : pressed;
                nextTile = fwd ? ld.nextTile : ld.backTile;
            }
            else
                nextTile = a.is_reverse ? ld.backTile : ld.nextTile;
            if (!nextTile)
            {
                if (!pressure && !flipflop) // pads and followers park at ends
                    a.active = false;
                continue;
            }
            a.tileID = nextTile;
            a.ttl = g_layerdata[a.tileID].animeSpeed;
            layer->set(a.x, a.y, a.tileID);
        }
    }
}

uint16_t CAnimator::offset() const
{
    return m_offset;
}

animzInfo_t CAnimator::getSpecialInfo(const int tileID) const
{
    const auto &it = m_seqLookUp.find(tileID);
    if (it != m_seqLookUp.end())
    {
        return animzInfo_t{
            .frames = it->second.frames,
            .base = it->second.base,
            .offset = static_cast<uint16_t>(m_offset % it->second.frames),
        };
    }
    return animzInfo_t{};
}

bool CAnimator::read(IFile &sfile)
{
    if (sfile.read(m_tileMainLayer, sizeof(m_tileMainLayer)) != IFILE_OK)
    {
        LOGE("failed to read tileMainLayer");
        return false;
    }
    if (sfile.read(m_tileLayer, sizeof(m_tileLayer)) != IFILE_OK)
    {
        LOGE("failed to read tileLayer");
        return false;
    }
    // table entries become refIDs for getLayerTileDef (g_layerdata has
    // TOTAL_TILE_COUNT slots); restore the reloadTileData() invariant:
    // 0 (not animated) or in-table. Same ingest policy as
    // CGame::sanitiseMapTiles (maintainer ruling 2026-11-18).
    // m_tileMainLayer needs no gate: both consumers (TileSet::getTile,
    // CFrameSet::operator[]) are bounds-checked and return nullptr.
    size_t cleared = 0;
    for (auto &tileID : m_tileLayer)
    {
        if (tileID >= TOTAL_TILE_COUNT)
        {
            tileID = 0;
            ++cleared;
        }
    }
    if (cleared != 0)
        LOGW("animator: %zu out-of-table tileLayer entries cleared", cleared);

    // read automators
    auto &automators = CGame::getGame()->automators();
    if (!readVector(OBJECT_NAME(automators), automators, sfile))
    {
        LOGE("failed to read automator");
        return false;
    }

    return true;
}

bool CAnimator::write(IFile &tfile) const
{
    // write mainLayer state
    if (tfile.write(m_tileMainLayer, sizeof(m_tileMainLayer)) != IFILE_OK)
    {
        LOGE("failed to write tileMainLayer");
        return false;
    }
    // write layertile state
    if (tfile.write(m_tileLayer, sizeof(m_tileLayer)) != IFILE_OK)
    {
        LOGE("failed to write tileLayer");
        return false;
    }

    // save automators
    const auto &automators = CGame::getGame()->automators();
    if (!writeVector(OBJECT_NAME(automators), automators, tfile))
    {
        LOGE("failed to write automator");
        return false;
    }
    return true;
}
