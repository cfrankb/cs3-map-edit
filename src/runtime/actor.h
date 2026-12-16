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
    // P1 px anchor (D30 R2, additive seam per maintainer ruling
    // 2026-12-02): px = committed tile << 4; the wire record carries the
    // px anchor. x()/y() stay the tile-space ISprite/physics space so
    // ai_path and getGranularFactor()==1 are untouched. P3 pixel transit
    // draws from pxDraw*() (below), never by leading the anchor.
    uint16_t pxX() const
    {
        return m_px;
    }
    uint16_t pxY() const
    {
        return m_py;
    }
    Pos pxPos() const
    {
        return Pos{static_cast<int16_t>(m_px), static_cast<int16_t>(m_py)};
    }
    // P3 pixel transit (D30 R3): presentation-only transit state layered on
    // the committed tile. The anchor keeps the P1 invariant (px = tile << 4);
    // the DRAW position is derived: while a committed move counts down, the
    // sprite draws (16 - pxAt(e)) px behind the committed tile, Bresenham
    // spread pxAt(e) = (e * 16) / N (docs/plans/identity_reconciliation.md
    // §3.1). Logic never reads these fields.
    void beginTransit(const uint8_t n, const int8_t dx, const int8_t dy)
    {
        m_transitN = n;
        m_transitE = 0;
        m_transitDX = dx;
        m_transitDY = dy;
    }
    // one advance per game tick, called by CGame::stepActorTransits()
    void stepTransit()
    {
        if (m_transitN && ++m_transitE >= m_transitN)
            m_transitN = 0; // landed: pxDraw*() now return the anchor verbatim
    }
    int pxDrawX() const
    {
        if (!m_transitN)
            return m_px;
        return m_px - m_transitDX * (16 - static_cast<int>(m_transitE) * 16 / m_transitN);
    }
    int pxDrawY() const
    {
        if (!m_transitN)
            return m_py;
        return m_py - m_transitDY * (16 - static_cast<int>(m_transitE) * 16 / m_transitN);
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
    // ground tile under the actor: derived from the map cell (P0 identity
    // detach; the retired m_pu wire field, ENGINE_VERSION 0x02000014).
    uint16_t getPU() const;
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
     * @brief Reposition the actor -- does NOT touch the map
     *
     * Since the P0 identity detach, move() no longer touches the map
     * either; setPos stays for callers that also must not advance the
     * facing direction.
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
    // actor freeze mechanic (docs/plans/actor_freeze_concept.md): the
    // shared player+mob freeze clock (player since M2; see CGame's
    // freezePlayer/freezeActor). freeze() is called by
    // CGame::freezeActor (type gate + held-frame snapshot + sound live
    // there); manageMonsters() decrements and gates once per tick.
    // A frozen actor does not move, deal contact damage or animate: the
    // draw passes hold m_heldAnim (the frame captured at the freeze edge)
    // and grey it out. Thawing (decFreeze reaching 0) releases the hold.
    static constexpr uint16_t NO_HELD_ANIM = 0xffff; // mirrors CAnimator::NO_ANIMZ
    void freeze(const int ticks)
    {
        m_freezeTimer = static_cast<uint16_t>(ticks > 0 ? ticks : 0);
        if (!m_freezeTimer)
            m_heldAnim = NO_HELD_ANIM;
    }
    bool isFrozen() const
    {
        return m_freezeTimer != 0;
    }
    uint16_t freezeTimer() const
    {
        return m_freezeTimer;
    }
    void decFreeze()
    {
        if (m_freezeTimer && --m_freezeTimer == 0)
            m_heldAnim = NO_HELD_ANIM;
    }
    uint16_t heldAnim() const
    {
        return m_heldAnim;
    }
    void setHeldAnim(const uint16_t frame)
    {
        m_heldAnim = frame;
    }

private:
    uint8_t m_x = 0;
    uint8_t m_y = 0;
    // P1 px anchor (16 px per tile; D30 R2): wire + draw truth, kept in
    // lockstep with the committed tile (the P3 transit is derived on top,
    // see m_transitN). Maps are uint8-keyed
    // (<=255 tiles = <=4080 px) so uint16_t carries them losslessly.
    uint16_t m_px = 0;
    uint16_t m_py = 0;
    // single funnel: every tile-position mutation refreshes the anchor
    void setTileAnchor(int x, int y)
    {
        m_x = static_cast<uint8_t>(x);
        m_y = static_cast<uint8_t>(y);
        m_px = static_cast<uint16_t>(m_x << 4);
        m_py = static_cast<uint16_t>(m_y << 4);
        m_transitN = 0; // a teleport/reposition wins over a pending slide
    }
    // P3 pixel transit (D30 R3): ticks-per-tile N, elapsed e, and the
    // committed step direction; wire-recorded (ENGINE_VERSION 0x02010002)
    // so a save resumes mid-transition.
    uint8_t m_transitN = 0; // 0 = not in transit
    uint8_t m_transitE = 0;
    int8_t m_transitDX = 0;
    int8_t m_transitDY = 0;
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
    // m_pu (ground under the actor, tile-swap bookkeeping) retired with
    // move()'s cell rotation: the map cell is the single source for
    // ground; wire record dropped, ENGINE_VERSION 0x02000014.
    // the actor's own tile identity (P0 identity detach); 0 until a spawn
    // site supplies it.
    uint16_t m_tileID = 0;
    uint8_t m_attr = 0;
    int32_t m_ttl = 0;
    // actor freeze mechanic (docs/plans/actor_freeze_concept.md M1): the
    // freeze countdown and the animz frame held while frozen (NO_HELD_ANIM
    // = live animation). Wire record appended at the end of the record;
    // ENGINE_VERSION 0x0201000a.
    uint16_t m_freezeTimer = 0;
    uint16_t m_heldAnim = NO_HELD_ANIM;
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
