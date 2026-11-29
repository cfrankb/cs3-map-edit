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
#pragma once
#include <cstdint>
#include "map.h"
#include "joyaim.h"
#include "isprite.h"
#include "ai_path.h"

class IFile;
class IPath;
class CPath;

class CActor : public ISprite
{

public:
    enum
    {
        NoTTL = -1
    };

    CActor(const uint8_t x = 0, const uint8_t y = 0, const uint8_t type = 0, const JoyAim aim = AIM_UP);
    CActor(const Pos &pos, uint8_t type = 0, JoyAim aim = AIM_UP);

    CActor(CActor &&other) noexcept;
    CActor &operator=(CActor &&other) noexcept;

    CActor(const CActor &) = delete;
    CActor &operator=(const CActor &) = delete;

    ~CActor();

    bool canMove(const JoyAim aim) const override;
    void move(const JoyAim aim) override;
    inline int16_t x() const override
    {
        return static_cast<int16_t>(m_x);
    }
    inline int16_t y() const override
    {
        return static_cast<int16_t>(m_y);
    }
    inline uint8_t type() const override
    {
        return m_type;
    }
    inline uint8_t attr() const
    {
        return m_attr;
    }
    inline void setAttr(const uint8_t attr)
    {
        m_attr = attr;
    }
    uint16_t getPU() const;
    void setPU(const uint16_t c);
    // actor's own tile identity (exploration plan P0: identity detaches
    // from the map stamp into the actor). Populated at spawn/load; the
    // wire record carries it (ENGINE_VERSION 0x02000013).
    inline uint16_t tileID() const
    {
        return m_tileID;
    }
    inline void setTileID(const uint16_t tileID)
    {
        m_tileID = tileID;
    }
    /**
     * @brief Move the actor only -- does NOT touch the map
     *
     * Deliberate use case, distinct from move(): reposition where cells
     * must stay put. Callers needing move()-style map/`m_pu` bookkeeping
     * perform the cell swap themselves.
     */
    void setPos(const Pos &pos);
    JoyAim getAim() const override;
    void setAim(const JoyAim aim) override;
    JoyAim findNextDir(const bool reverse = false) const;
    bool isPlayerThere(JoyAim aim) const;
    uint16_t tileAt(JoyAim aim) const;
    void setType(const uint8_t type);
    bool isWithin(const int x1, const int y1, const int x2, const int y2) const;
    bool read(IFile &file);
    bool write(IFile &tfile) const;
    void reverveDir();
    const Pos pos() const override;
    int distance(const CActor &actor) const override;
    void move(const int16_t x, const int16_t y) override;
    void move(const Pos pos) override;
    inline int16_t getGranularFactor() const override { return ACTOR_GRANULAR_FACTOR; };
    CPath::Result followPath(const Pos &playerPos);
    bool startPath(const Pos &playerPos, const uint8_t algo, const int timeout);
    bool isFollowingPath();
    void clearPath()
    {
        m_path = nullptr;
    }
    bool isBoss() const override
    {
        return false;
    }
    const CPath *path() const
    {
        return m_path.get();
    };
    int getTTL() const override
    {
        return m_ttl;
    };
    void setTTL(int ttl)
    {
        m_ttl = ttl;
    };
    int decTTL()
    {
        if (m_ttl > 0)
            --m_ttl;
        return m_ttl;
    }
    uint8_t algo() const
    {
        return m_algo;
    }
    uint8_t frame() const
    {
        return m_frame;
    }
    void setFrame(const uint8_t frame)
    {
        m_frame = frame;
    }
    void setAlgo(const uint8_t algo)
    {
        m_algo = algo;
    }
    void setOrigin(const Pos &origin)
    {
        m_origin = origin;
    }
    Pos origin() const
    {
        return m_origin;
    }

private:
    uint8_t m_x = 0;
    uint8_t m_y = 0;
    uint8_t m_type = 0;
    // was a uint16_t union shared with m_algo: startPath() clobbered the
    // rendered frame index with the path-algo id (actor.cpp startPath).
    // Split changed the actor wire record (both fields now serialized
    // separately); ENGINE_VERSION bumped to 0x0200000f.
    uint16_t m_frame = 0;
    uint16_t m_algo = 0;
    JoyAim m_aim = AIM_NONE;
    // tileID widened to uint16_t (matches uint16_t layer tiles; maintainer
    // ruling 2026-11-18). Wire record widened; ENGINE_VERSION bumped.
    // m_pu is the tile UNDER the actor (cell content that move() restores
    // to the vacated cell) -- NOT the actor's own tile. The actor's tile
    // is the map tile at map.at(m_x, m_y) while it stands (tile-swap
    // model, see move()). Never derive actor identity (TileDef, AI flags)
    // from m_pu.
    uint16_t m_pu = 0;
    // the actor's own tile identity (P0 identity detach); 0 until a spawn
    // site supplies it. Distinct from m_pu (ground under the actor).
    uint16_t m_tileID = 0;
    uint8_t m_attr = 0;
    int32_t m_ttl = 0;
    Pos m_origin = {};
    template <typename ReadFunc>
    bool readCommon(ReadFunc readfile);
    template <typename WriteFunc>
    bool writeCommon(WriteFunc writefile) const;
    friend class CGame;
    friend class CBoss;
    enum : uint16_t
    {
        ACTOR_GRANULAR_FACTOR = 1
    };
    std::unique_ptr<CPath> m_path;
    bool readPath(IFile &sfile);
    bool writePath(IFile &tfile) const;
};
