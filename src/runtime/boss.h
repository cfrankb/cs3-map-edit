/*
    cs3-runtime-sdl
    Copyright (C) 2025  Francois Blanchette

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

#include <cinttypes>
#include <cstdlib>
#include <functional>
#include "rect.h"
#include "joyaim.h"
#include "isprite.h"
#include "bossdata.h"
#include "ai_path.h"

class IPath;
class IFile;
class CActor;
class CPath;
class CBoss;

struct HitResult
{
    Pos pos;                   // World tile (full-tile)
    BossData::HitBoxType type; // e.g., MAIN, VULNERABLE, HURTBOX
};

using hitboxTestCallback_t = std::function<bool(const Pos &, BossData::HitBoxType)>; // Return true to skip/abort this pos
using hitboxActionCallback_t = std::function<void(const HitResult &)>;               // Collect/process each hit
using BossTileCheck = bool (CBoss::*)(const Pos &) const;

class CBoss : public ISprite
{
public:
    enum BossState : uint8_t
    {
        Patrol,
        Chase,
        Attack,
        Flee,
        Hurt,
        Death,
        Hidden,
        MAX_STATES = Hidden
    };
    // BUG-C6: the 3-arg ctor derefs data (speed/maxHp/solidCheck); callers
    // must pass a live getBossData() entry. Default construction only exists
    // for the save-load path (vector resize + read() populates every field).
    CBoss() = default;
    CBoss(const int16_t x, const int16_t y, const bossData_t *data);
    virtual ~CBoss() {};
    inline int16_t x() const override { return m_x; }
    inline int16_t y() const override { return m_y; }
    inline const hitbox_t &hitbox() const { return m_bossData->hitbox; }
    uint8_t type() const override { return m_bossData->type; }
    std::vector<HitResult> testHitbox1(const CMap &map, const hitboxTestCallback_t &testCallback, const hitboxActionCallback_t &actionCallback) const;

    bool isSolid(const Pos &pos) const;
    bool isGhostBlocked(const Pos &pos) const;
    static const Pos toPos(int x, int y);
    bool canMove(const JoyAim aim) const override;
    void move(const JoyAim aim) override;
    int distance(const CActor &actor) const override;
    int speed() const { return m_speed; }
    void setSpeed(int speed) { m_speed = speed; }
    void setHP(const int hp) { m_hp = hp; }
    int hp() const { return m_hp; }
    int maxHp() const;
    // boss-phases plan M2: hp the boss spawned with (skill-scaled maxHp at
    // spawn), serialized so phase math survives save/load unchanged
    int initialHp() const { return m_initialHp; }
    // 1-based combat phase from the current hp % vs the ini
    // `phase switch at` thresholds (descending); 1 when none declared
    int phase() const;
    bool sustainDamage(const int lostHP);
    bool isHidden() const { return m_state == Hidden; }
    bool isDone() const { return m_state == Hidden; }
    bool isGoal() const { return m_bossData->is_goal; }
    Pos worldPos() const
    {
        constexpr int16_t granular = static_cast<int16_t>(BOSS_GRANULAR_FACTOR);
        return {
            static_cast<int16_t>(m_x / granular),
            static_cast<int16_t>(m_y / granular)};
    }

    inline void move(const int16_t x, const int16_t y) override
    {
        m_x = x;
        m_y = y;
    }
    void move(const Pos pos) override;
    inline BossState state() const
    {
        return m_state;
    }
    void setState(const BossState state);
    inline int16_t getGranularFactor() const override { return BOSS_GRANULAR_FACTOR; };
    inline const Pos pos() const override { return Pos{m_x, m_y}; };
    void animate();
    int currentFrame() const;
    // true when the current aim's art is the mirrored twin of the frame
    // returned by currentFrame() (aims-3 layouts; plan
    // docs/plans/boss-aims3-mirror-plan.md §2). Renderers flip
    // horizontally and per-frame hitboxes reflect when this is set.
    bool isMirrored() const
    {
        return isMirroredAim(m_aim);
    }
    // renderers of a mirrored aim call this with the drawn frame's pixel
    // width and grid size: LOGW once per boss type when the main hitbox
    // anchor is not centred in the frame (plan boss-aims3-mirror §7)
    void warnAsymAnchor(const int frameWidthPx, const int grid) const;
    int damage(const BossData::HitBoxType hbType) const;
    int sheet() const { return m_bossData->sheet; }
    int score() const { return m_bossData->score; }
    const char *name() const { return m_bossData->name; }
    const bossData_t *data() const { return m_bossData; }
    enum : int16_t
    {
        BOSS_GRANULAR_FACTOR = 2,
    };
    bool followPath(const Pos &playerPos, const IPath &astar);
    void patrol();
    bool read(IFile &file);
    bool write(IFile &file);
    void setAim(const JoyAim aim) override { m_aim = aim; };
    JoyAim getAim() const override { return m_aim; }
    bool isBoss() const override { return true; }
    int getTTL() const override { return BossData::NoTTL; };
    // cardinal aim from the anchor-box CENTRE toward a full-tile target
    // (horizontal priority, ties fall to vertical). Callers must not run
    // quadrant tests off the corner worldPos(): the walkbox-only anchor
    // sits at the rect's top-left, so an adjacent player reads as being
    // below-right of it and lunges aim away (Arachine report 2026-12-11;
    // same centre semantics as the planBossDraw mirror axis).
    JoyAim facingTo(const Pos &targetPos) const
    {
        const hitbox_t &anch = m_bossData->anchorBox();
        const int dx = targetPos.x - (m_x + anch.width / 2) / BOSS_GRANULAR_FACTOR;
        const int dy = targetPos.y - (m_y + anch.height / 2) / BOSS_GRANULAR_FACTOR;
        if (std::abs(dx) > std::abs(dy))
            return dx > 0 ? AIM_RIGHT : AIM_LEFT;
        return dy > 0 ? AIM_DOWN : AIM_UP;
    }
    // walkbox margin quad for an aim probe: current-frame entry, else
    // the aim-family aggregate, else nullptr (zero margins). Public for
    // the Engine draw_walkbox overlay (Engine::planBossDraw); canMove is
    // the authoritative probe.
    const BossData::walkQuad_t *walkQuadFor(const JoyAim aim) const;

private:
    const boss_seq_t *getCurrentSeq() const;
    // normalised aim slot in the frame layout (shared by currentFrame()
    // and the walkbox probes; plan docs/plans/arachine-hurtbox-walkbox-plan.md §4)
    int aimSlot(const JoyAim aim) const;
    // true when `aim` draws the flipped twin of the aimSlot(aim) block
    // (aims-3 layouts; see isMirrored())
    bool isMirroredAim(const JoyAim aim) const
    {
        return m_bossData != nullptr && m_bossData->aims == 3 &&
               static_cast<int>(aim) == m_bossData->mirror;
    }
    const bossData_t *m_bossData = nullptr;
    int m_framePtr = 0;
    int16_t m_x = 0;
    int16_t m_y = 0;
    int m_hp = 0;
    int m_initialHp = 0; // set at spawn/read; CBoss member = serialized-state
                         // change (ENGINE_VERSION 0x02010009, plan M2)
    BossState m_state = Patrol;
    int m_speed = 0;
    JoyAim m_aim = AIM_NONE;
    BossTileCheck m_solidCheck = nullptr;
    void setSolidOperator();
    CPath m_path;
};
