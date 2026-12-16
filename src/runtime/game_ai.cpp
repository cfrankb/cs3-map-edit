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

#include "game.h"
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <vector>
#include "map.h"
#include "boss.h"
#include "attr.h"
#include "tilesdata.h"
#include "sprtypes.h"
#include "logger.h"
#include "actor.h"
#include "randomz.h"
#include "ai_path.h"
#include "sounds.h"
#include "gamestats.h"
#include "tilesdefs.h"
#include "gamesfx.h"
#include "animzdata.h"
#include "animator.h"
#include "valstore.h"

namespace GamePrivate
{
    enum
    {
        CRUSHER_SPEED_MASK = 3,
        AUTOKILL = -1024,
        RESPAWN_SLICE = 7,
        // boss-phases plan M3: SKILL_FX_MULTI scatter shape
        // ponytail: literals; promote to registry row knobs if bosses want variety
        MULTI_TARGETS = 5,
        MULTI_SPREAD = 3,  // tile radius around the player
        MULTI_STAGGER = 3, // extra lead ticks per extra target
        TELEPORT_LEAD = 30, // plan M4: teleport tell length (ticks)
        TELEPORT_SIL = 6,   // M4b addendum: locked-destination silhouette
                            // window, 1/4 s at 24 Hz
        FIREWALL_TILES = 7  // plan M5: fire-column line length (tiles)
        // RESPAWN_DELAY / MONSTER_TELL_LEAD / ICE_CUBE_DAMAGE live in the valstore now
    };
}

using namespace GamePrivate;

// Species voice table (docs/plans/combat-cues-implementation-plan.md A2):
// confirmed maintainer picks only; a tile with no entry stays silent, so
// rows join independently as picks are confirmed. Linear scan is fine at
// this size. Ghost mob has no row (ruled silent 2026-12-09).
namespace
{
    struct monsterVoice_t
    {
        uint16_t tileID;
        int attack;
        int die;
    };

    constexpr monsterVoice_t g_monsterVoices[] = {
        {TILES_INSECT1, SOUND_INSECT_ATTACK, SOUND_MON_DIE_SM},
        {TILES_TEDDY93, SOUND_TEDDY_ATTACK, SOUND_MON_DIE_MD},
        {TILES_OCTOPUS, SOUND_OCTOPUS_ATTACK, SOUND_MON_DIE_MD},
        {TILES_MUSH_IDLE, SOUND_MUSH_ATTACK, SOUND_MON_DIE_SM},
    };

    monsterVoice_t monsterVoiceFor(const uint16_t tileID)
    {
        for (const auto &v : g_monsterVoices)
        {
            if (v.tileID == tileID)
                return v;
        }
        return {tileID, SOUND_NONE, SOUND_NONE};
    }
}

/////////////////////////////////////////////////////////////////////

void CGame::manageSpawns(const uint32_t ticks)
{
    if ((ticks & RESPAWN_SLICE) == 0)
    {
        for (auto &spawn : m_spawns)
        {
            if (!spawn.active)
                continue;

            // the original cell must be free before it re-spawns: no monster
            // on it and the player is not standing there (the player is not
            // in the monster grid). Hold the delay countdown while the cell
            // is occupied, otherwise it burns to zero during the wait and the
            // object pops out instantly -- a too-quick secondary respawn --
            // the moment the cell frees.
            if (findMonsterAt(spawn.x, spawn.y) != INVALID ||
                m_player.pos() == Pos{spawn.x, spawn.y})
                continue;

            if (spawn.delay)
            {
                --spawn.delay;
                continue;
            }

            --spawn.active;
            spawn.delay = getValStore(ID_RESPAWN_DELAY);

            const TileDef &def = getTileDef(spawn.tileID);
            CActor actor(spawn.x, spawn.y, def.type, JoyAim::AIM_NONE);
            actor.setTileID(spawn.tileID); // identity travels with the actor (P0)

            // the stamp used to overwrite the cell's content here (e.g. a
            // BARREL2EX explosion residue): clear the ground, the sprite
            // carries the identity
            m_map.set(spawn.x, spawn.y, TILES_BLANK);
            m_monsters.emplace_back(std::move(actor));
            int index = m_monsters.size() - 1;
            updateMonsterGrid(m_monsters[index], index);
            // F2: respawn ting alongside the sparkle
            playSound(SOUND_SPAWN_TING);
            spawnFx(FX_SFX_SPARKLE, spawn.x, spawn.y);
        }
    }
}

CActor *CGame::spawnBullet(int x, int y, JoyAim aim, uint8_t tile)
{
    if (x < 0 || y < 0 || x >= m_map.width() || y >= m_map.height())
    {
        LOGW("Cannot spawn at invalid coordinates: %d,%d", x, y);
        return nullptr;
    }
    int i = findMonsterAt(x, y);
    if (i != INVALID)
        return nullptr;
    // never spawn a bullet on the player's cell (their stamp rejected it
    // in the old model; identity is the position now, P0)
    if (m_player.pos() == Pos{static_cast<int16_t>(x), static_cast<int16_t>(y)})
        return nullptr;

    const TileDef &def = getTileDef(tile);
    CActor actor(x, y, def.type, aim);
    actor.setTileID(tile);                             // identity travels with the actor (P0)
    const TileDef &defPU = getTileDef(m_map.at(x, y)); // spawnable ground only
    if (defPU.type == TYPE_BACKGROUND || defPU.type == TYPE_STOP)
    {
        m_monsters.emplace_back(std::move(actor));
        int index = m_monsters.size() - 1;
        updateMonsterGrid(m_monsters[index], index);
        return &m_monsters[index];
    }
    return nullptr;
}

void CGame::handleBossPath(CBoss &boss)
{
    const Pos bw = boss.worldPos(); // Full-tile position (m_x/2, m_y/2)
    const int bx = bw.x;
    const int by = bw.y;
    const CActor &player = m_player;

    Pos playerPos{static_cast<int16_t>(m_player.x() * CBoss::BOSS_GRANULAR_FACTOR),
                  static_cast<int16_t>(m_player.y() * CBoss::BOSS_GRANULAR_FACTOR)};

    if (playerPos.x < 0 || playerPos.x >= m_map.width() * boss.getGranularFactor() ||
        playerPos.y < 0 || playerPos.y >= m_map.height() * boss.getGranularFactor())
    {
        LOGE("Invalid player position (%d,%d) for map bounds (%d,%d)",
             playerPos.x, playerPos.y, m_map.width() * boss.getGranularFactor(),
             m_map.height() * boss.getGranularFactor());
        return;
    }

    bool pathMoved = false;
    const uint8_t algo = boss.data()->path;
    if (algo != BossData::Path::NONE)
    {
        auto pathAI = CPath::getPathAlgo(algo);
        if (pathAI)
            pathMoved = boss.followPath(playerPos, *pathAI);
    }

    // Fallback movement: recovery only when the path AI did not move the
    // boss this tick (maintainer ruling 2026-11-18: one move per tick).
    if (pathMoved)
        return;
    if (bx < player.x() && boss.canMove(JoyAim::AIM_RIGHT))
    {
        boss.move(JoyAim::AIM_RIGHT);
    }
    else if (bx > player.x() && boss.canMove(JoyAim::AIM_LEFT))
    {
        boss.move(JoyAim::AIM_LEFT);
    }
    else if (by < player.y() && boss.canMove(JoyAim::AIM_DOWN))
    {
        boss.move(JoyAim::AIM_DOWN);
    }
    else if (by > player.y() && boss.canMove(JoyAim::AIM_UP))
    {
        boss.move(JoyAim::AIM_UP);
    }
}

bool CGame::handleBossBullet(CBoss &boss, const bulletSpec_t &spec)
{
    const Pos bw = boss.worldPos(); // Full-tile position (m_x/2, m_y/2)
    const int bx = bw.x;
    const int by = bw.y;
    const CActor &player = m_player;
    CActor *bullet = nullptr;
    const auto tileID = spec.tile;
    const auto &hitbox = boss.hitbox();

    if (player.y() < by - hitbox.height)
    {
        bullet = spawnBullet(bx, by - hitbox.height, JoyAim::AIM_UP, tileID);
    }
    else if (player.y() > by + hitbox.height)
    {
        bullet = spawnBullet(bx, by + hitbox.height, JoyAim::AIM_DOWN, tileID);
    }
    else if (player.x() < bx)
    {
        bullet = spawnBullet(bx - 1, by - 1, JoyAim::AIM_LEFT, tileID);
    }
    else if (player.x() > bx + hitbox.width)
    {
        bullet = spawnBullet(bx + hitbox.width, by - 1, JoyAim::AIM_RIGHT, tileID);
    }
    if (bullet != nullptr)
    {
        playSound(spec.sound);
        boss.setState(CBoss::BossState::Attack);
        playSound(boss.data()->attack_sound);
        // charge-glow muzzle flash (combat-cues B3): RNG-gated cast, so no
        // pre-glow — the shooter glows from the cast tick for 6 ticks.
        // Addendum 2026-12-13: bullet casts always read as the yellow
        // caster flash, never the red tile marker.
        scheduleTell(-1, -1, 6, TELEGRAPH_YELLOW,
                     static_cast<int>(&boss - m_bosses.data()));
        if (spec.algo != BossData::Path::NONE)
        {
            bullet->startPath(m_player.pos(), spec.algo, spec.ttl);
        }

        return true;
    }
    return false;
}

// first declared SKILL_SPECIAL1 slot (it parameterizes the contact hit-test
// and gates the proximity lunge, plan skill-bullet-payload retire);
// nullptr if none
static const bossSkill_t *special1Slot(const bossData_t *bd)
{
    for (uint8_t i = 0; i < bd->skillCount; ++i)
        if (g_skillDefs[bd->skills[i].skill].kind == SKILL_SPECIAL1)
            return &bd->skills[i];
    return nullptr;
}

// boss-phases plan M4 (+ M4b silhouette addendum): jump the boss onto a
// free tile adjacent to the player. Free = every tile the boss's hitbox
// footprint would cover is in-map, not solid and (at pick time only) not
// the player's own tile. No candidate = the spent tell fizzles. Smoke cue
// at both ends.
// ponytail: NORMAL-mode footprint (hitbox at anchor) only; WALKBOX_*
// margins are not re-checked at the destination.

// footprint legality, minus the player-tile exclusion: the player may
// walk into a locked silhouette and still get jumped on
static bool teleportSpotLegal(CBoss &boss, const Pos &anchor)
{
    const int tw = (boss.hitbox().width + 1) / 2;  // footprint in tiles
    const int th = (boss.hitbox().height + 1) / 2;
    for (int ty = anchor.y; ty < anchor.y + th; ++ty)
    {
        for (int tx = anchor.x; tx < anchor.x + tw; ++tx)
        {
            const Pos t{static_cast<int16_t>(tx), static_cast<int16_t>(ty)};
            if (!CGame::getMap().isValid(tx, ty) || boss.isSolid(t))
                return false;
        }
    }
    return true;
}

// M4b: the destination rolls at tell EXPIRY (tick-seeded rng) so it can
// lock in before the jump and hold the silhouette window
bool CGame::pickTeleportTarget(CBoss &boss, Pos &out)
{
    const Pos ppos = m_player.pos();
    std::vector<Pos> cands;
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            const Pos c{static_cast<int16_t>(ppos.x + dx), static_cast<int16_t>(ppos.y + dy)};
            if (!teleportSpotLegal(boss, c) || c == ppos)
                continue;
            cands.push_back(c);
        }
    }
    if (cands.empty())
        return false;
    out = cands[static_cast<size_t>(
        getRandom().range(0, static_cast<int>(cands.size())))];
    return true;
}

// jump to a locked destination; re-validates the map (a monster may have
// wandered in) but never the player tile. Returns false (boss stays) if
// the spot went solid.
bool CGame::teleportBossTo(CBoss &boss, const Pos &tile)
{
    if (!teleportSpotLegal(boss, tile))
        return false;
    const Pos old = boss.worldPos();
    const int16_t gran = boss.getGranularFactor();
    boss.move(static_cast<int16_t>(tile.x * gran), static_cast<int16_t>(tile.y * gran));
    // departure + arrival cue (renderer blue deferred: plan notes 4)
    spawnFx(FX_SMOKE_BOMB, old.x, old.y);
    spawnFx(FX_SMOKE_BOMB, tile.x, tile.y);
    return true;
}

void CGame::handleBossHitboxContact(CBoss &boss, const uint32_t ticks)
{
    int playerDamage = 0;

    // §7: a declared SKILL_SPECIAL1 slot parameterizes this hit-test —
    // SPECIAL1 contact hits only land on ticks passing rng.range(0, rate),
    // rng re-seeded to the tick like manageBosses. Slot-less bosses, and
    // MAIN/ATTACK/SPECIAL2 hits, are untouched.
    const bossSkill_t *s1 = special1Slot(boss.data());
    const int special1Rate = s1 ? s1->rate : -1;
    bool special1Ok = true;
    if (special1Rate >= 0)
    {
        auto &rng = getRandom();
        rng.setTick(ticks);
        // rate 0 = declared but never lands (rng.range degenerates at 0)
        // plan M2: outside the slot's phase mask the contact never lands
        special1Ok = special1Rate > 0 && rng.range(0, special1Rate) == 0 &&
                     (s1->phaseMask & (1u << (boss.phase() - 1))) != 0;
    }

    //  Attack hitbox: affect all tiles it overlaps that hold the player
    boss.testHitbox1(m_map, [this](const Pos &p, auto type) {
                         (void)type;
                         // the player's identity is their position (P0)
                         return m_player.pos() == p; }, [&boss, this, &playerDamage, special1Ok](const HitResult &r) {
        // lunge-telegraph plan S3 (M2): SPECIAL1 contact only lands from
        // the telegraphed Attack window — outside it no tell preceded, so
        // the damage would be unheralded. The rate gate keeps throttling
        // hits inside the window exactly as before.
        if (r.type == BossData::SPECIAL1 &&
            (boss.state() != CBoss::BossState::Attack || !special1Ok))
            return; // outside the told window or rate-gated: this tick whiffs
        playerDamage = std::max(boss.damage(r.type), playerDamage); // find player damage
    });

    if (playerDamage)
        addHealth(-playerDamage); // hurtPlayer

    const uint32_t boss_flags = boss.data()->flags;
    if (boss_flags & BOSS_FLAG_ICE_DAMAGE)
    {
        boss.testHitbox1(m_map, [](const Pos &pos, auto type) {
            (void)type;
            // the icecube is an actor now: identity comes from the grid (P0)
            CGame *game = CGame::getGame();
            const int i = game->findMonsterAt(pos.x, pos.y);
            return i != CGame::INVALID && game->getMonsters()[i].type() == TYPE_ICECUBE; }, [&boss, this](const HitResult &r) {
            const Pos &pos = r.pos;
            playSound(SOUND_SPLASH01);
            if (r.type != BossData::HitBoxType::SPECIAL1)
            {
                const bool justDied = boss.sustainDamage(getValStore(ID_ICE_CUBE_DAMAGE));
                if (justDied)
                    addPoints(boss.data()->score);
            }

            // meltIceCube
            CGame *game = CGame::getGame();
            CMap &map = CGame::getMap();
            int i = game->findMonsterAt(pos.x, pos.y);
            if (i != CGame::INVALID)
            {
                queueRespawn(i);
                game->deleteMonster(i);
                game->spawnFx(FX_SFX_EXPLOSION6, pos.x, pos.y);
                map.set(pos.x, pos.y, TILES_BLANK);
            } //
        });
    }

    // test if boss has set off barrel
    boss.testHitbox1(m_map, [](const Pos &pos, auto type) {
        if (type != BossData::HitBoxType::SPECIAL1)
            return false;
        // the barrel is an actor now: identity comes from the grid (P0)
        CGame *game = CGame::getGame();
        const int i = game->findMonsterAt(pos.x, pos.y);
        return i != CGame::INVALID && game->getMonsters()[i].type() == TYPE_BARREL; }, [&boss, this](const HitResult &r) {
        fuseBarrel(r.pos); // lit fuse for barrel
    });
}

void CGame::manageBosses(const uint32_t ticks)
{
    auto &rng = getRandom();
    rng.setTick(ticks);

    const CActor &player = m_player;
    // index iteration: the boss-list index is the stable caster handle for
    // charge-glow entries (m_bosses is never erased mid-level)
    for (size_t bi = 0; bi < m_bosses.size(); ++bi)
    {
        auto &boss = m_bosses[bi];
        // boss-phases plan M4 + M4b addendum: teleport tell/jump fire/drop.
        // Runs ahead of the Hidden/Death skips so a hiding or dying boss
        // spends its tell instead of parking the sentinel forever. Two
        // phases: the tileX < 0 glow tell expires into a locked
        // destination (tileX >= 0) with a 1/4 s silhouette window, then
        // the locked entry expires into the jump.
        for (size_t k = 0; k < m_pendingFx.size(); ++k)
        {
            if (m_pendingFx[k].effectId != TELEPORT_TELL ||
                m_pendingFx[k].glowCaster != static_cast<int16_t>(bi))
                continue;
            const bool out = boss.state() == CBoss::BossState::Hidden ||
                             boss.state() == CBoss::BossState::Death;
            pendingFx_t &tell = m_pendingFx[k];
            if (!out && tell.ticks > 0)
                break; // current phase still running
            if (!out && tell.tileX < 0)
            {
                // M4b: glow tell expired - roll and lock the destination,
                // opening the silhouette window (renderer previews the
                // boss at the landing tile, flashing red/yellow)
                Pos dest;
                if (pickTeleportTarget(boss, dest))
                {
                    tell.tileX = dest.x;
                    tell.tileY = dest.y;
                    tell.ticks = TELEPORT_SIL;
                }
                else
                    m_pendingFx.erase(m_pendingFx.begin() + static_cast<ptrdiff_t>(k));
                break;
            }
            const Pos dest{tell.tileX, tell.tileY};
            m_pendingFx.erase(m_pendingFx.begin() + static_cast<ptrdiff_t>(k));
            if (!out)
                teleportBossTo(boss, dest); // re-validates; silent fizzle
            break;
        }
        if (boss.state() == CBoss::BossState::Hidden)
            continue;

        // customize animation speed
        const int speed_anime = boss.data()->speed_anime;
        if (speed_anime == 0 || (ticks % speed_anime) == 0)
            boss.animate();

        // ignore dead bosses
        if (boss.state() == CBoss::BossState::Death)
            continue;

        // SPECIAL1 lunge telegraph plan S2: a pending tell belongs to the
        // Chase context; drop it whenever the boss is anywhere else (Hurt
        // flinch, bullet-cast Attack, Patrol retreat) so a lunge can never
        // fire off a stale, already-faded tell.
        uint32_t &due = lungeDue(bi);
        if (due != 0 && boss.state() != CBoss::BossState::Chase)
            due = 0;

        // hitbox attack (a SPECIAL1 slot rate-gates the contact hits, §7)
        handleBossHitboxContact(boss, ticks);

        if (boss.speed() != 0 && (ticks % boss.speed() != 0))
            continue;

        if (boss.state() == CBoss::BossState::Patrol)
        {
            boss.patrol();
            if (boss.distance(player) <= boss.data()->distance_chase)
            {
                boss.setState(CBoss::BossState::Chase);
            }
        }
        else if (boss.state() == CBoss::BossState::Chase)
        {
            if (boss.distance(player) > boss.data()->distance_pursuit)
            {
                boss.setState(CBoss::BossState::Patrol);
                continue;
            }

            const bossData_t *bd = boss.data();

            // Skill casting (plan §7 + skill-bullet-payload retire): per-slot
            // rng gate; the old legacy `bullet` rate gate is gone — bullet
            // attacks are SKILL_BULLET slots now. distance_pursuit already
            // holds here.
            for (uint8_t i = 0; i < bd->skillCount; ++i)
            {
                const bossSkill_t &slot = bd->skills[i];
                if (slot.rate == 0 || rng.range(0, slot.rate) != 0)
                    continue; // rate 0 = declared, never cast
                // boss-phases plan M2: the slot's phase mask must cover the
                // boss's current phase (default mask = all phases)
                if (!(slot.phaseMask & (1u << (boss.phase() - 1))))
                    continue;
                const bossSkillDef_t &sk = g_skillDefs[slot.skill];
                switch (sk.kind)
                {
                case SKILL_BULLET:
                    handleBossBullet(boss, slot.bullet); // per-slot payload (plan §3)
                    break;
                case SKILL_SPECIAL1:
                    break; // no cast spawn — rate-gates the contact hit-test instead
                case SKILL_FX:
                case SKILL_FX_MULTI:
                {
                    // warn first: severity-colored tile hint (RED damage >=
                    // TELEGRAPH_RED_DAMAGE) for the row's telegraphTtl, then
                    // the strike lands where he stands (tickFx spawns);
                    // telegraphTtl 0 = legacy immediate spawn, no warning
                    // boss-phases plan M3: MULTI scatters N rng-offset tiles
                    // around the player with staggered leads (a pattern the
                    // player walks out of, not one tile to flee)
                    const int casts = sk.kind == SKILL_FX_MULTI ? MULTI_TARGETS : 1;
                    const int color = sk.telegraphColor ? sk.telegraphColor
                                                        : telegraphColorFor(sk.damage);
                    for (int c = 0; c < casts; ++c)
                    {
                        int tx = player.x();
                        int ty = player.y();
                        if (casts > 1)
                        {
                            tx += rng.range(0, 2 * MULTI_SPREAD + 1) - MULTI_SPREAD;
                            ty += rng.range(0, 2 * MULTI_SPREAD + 1) - MULTI_SPREAD;
                            tx = std::clamp(tx, 0, m_map.width() - 1);
                            ty = std::clamp(ty, 0, m_map.height() - 1);
                        }
                        if (sk.telegraphTtl > 0)
                            scheduleFx(sk.effectId, tx, ty,
                                       sk.telegraphTtl + c * MULTI_STAGGER,
                                       color, static_cast<int>(bi));
                        else
                            spawnFx(sk.effectId, tx, ty);
                        if (sk.telegraphFx >= 0)
                            spawnFx(sk.telegraphFx, tx, ty);
                    }
                    playSound(bd->attack_sound);
                    break;
                }
                case SKILL_TELEPORT:
                {
                    // plan M4: one tell in flight per boss (no re-cast while
                    // one is pending); it fires in the loop head above,
                    // where the destination pick gets the tick-seeded rng
                    bool armed = false;
                    for (const pendingFx_t &p : m_pendingFx)
                        armed = armed || (p.effectId == TELEPORT_TELL &&
                                          p.glowCaster == static_cast<int16_t>(bi));
                    if (!armed)
                    {
                        m_pendingFx.push_back(pendingFx_t{TELEPORT_TELL, -1, -1,
                                                          TELEPORT_LEAD, TELEGRAPH_YELLOW,
                                                          static_cast<int16_t>(bi)});
                        playSound(SOUND_BOSS_TELEPORT);
                    }
                    break;
                }
                case SKILL_FIREWALL:
                {
                    // plan M5: a wall of staggered fire columns running from
                    // the boss toward the player along the dominant cardinal
                    // axis; each tile telegraphs red and strikes 3 ticks
                    // after its predecessor (the player walks out of the
                    // line, not off one tile). Landings resolve through the
                    // base METEOR row; CGame::burnTile scans each tile
                    const Pos from = boss.worldPos();
                    const int dx = player.x() - from.x;
                    const int dy = player.y() - from.y;
                    const int aim = std::abs(dx) >= std::abs(dy)
                                        ? (dx < 0 ? AIM_LEFT : AIM_RIGHT)
                                        : (dy < 0 ? AIM_UP : AIM_DOWN);
                    const int color = sk.telegraphColor ? sk.telegraphColor
                                                        : telegraphColorFor(sk.damage);
                    Pos t = from;
                    for (int c = 0; c < FIREWALL_TILES; ++c)
                    {
                        t = translate(t, aim);
                        if (!m_map.isValid(t.x, t.y))
                            break;
                        if (sk.telegraphTtl > 0)
                            scheduleFx(sk.effectId, t.x, t.y,
                                       sk.telegraphTtl + c * MULTI_STAGGER,
                                       color, static_cast<int>(bi));
                        else
                            spawnFx(sk.effectId, t.x, t.y);
                        if (sk.telegraphFx >= 0)
                            spawnFx(sk.telegraphFx, t.x, t.y);
                    }
                    playSound(bd->attack_sound);
                    break;
                }
                }
            }
            handleBossPath(boss);

            // Proximity lunge (maintainer ruling, plan skill-bullet-payload
            // retire): a declared SPECIAL1 slot implies the proximity attack
            // (the legacy flag's role); the slot's rate gates the cadence.
            // The retired `bullet` line fed that rate to the old flag-gated
            // lunge (Arachine's `bullet TILES_BLANK rate=5`), so gating on
            // the slot alone keeps Arachine/Beholder lunging. No SPECIAL1
            // slot (or rate=0) = never lunges.
            // SPECIAL1 lunge telegraph plan S2: the gate no longer lunges
            // on the spot — it shows the severity tell first and the lunge
            // fires MONSTER_TELL_LEAD ticks later, so every attack is
            // preceded by a clue.
            const bossSkill_t *s1 = special1Slot(bd);
            // plan M2: the SPECIAL1 lunge obeys the slot's phase mask too
            const bool slotArmed = s1 && s1->rate > 0 &&
                                   boss.state() != CBoss::BossState::Attack &&
                                   (s1->phaseMask & (1u << (boss.phase() - 1)));
            bool lunge = false;
            if (slotArmed && due != 0)
            {
                // tell already shown: fire on its expiry, and only while
                // the player is still in reach — else the pending entry
                // drops and the gate re-rolls later
                if (ticks >= due)
                {
                    due = 0;
                    lunge = boss.distance(player) <= bd->distance_attack;
                }
            }
            else if (slotArmed &&
                     (boss.distance(player) <= bd->distance_attack) &&
                     rng.range(0, s1->rate) == 0)
            {
                // shipped tell (addendum 2026-12-13: SPECIAL1 lunges read as
                // the emphasized yellow boss flash — no tile marker; only
                // meteor/lightning SKILL_FX strikes get the red marker)
                const int tellLead = static_cast<int>(getValStore(ID_MONSTER_TELL_LEAD));
                const Pos bw = boss.worldPos(); // Full-tile position (m_x/2, m_y/2)
                scheduleTell(bw.x, bw.y, tellLead, TELEGRAPH_YELLOW,
                             static_cast<int>(bi));
                due = ticks + static_cast<uint32_t>(tellLead);
            }
            if (lunge)
            {
                // face the player from the anchor-box centre: the
                // walkbox-only anchor is a corner, so the old worldPos()
                // delta turned Arachine away from an adjacent player
                boss.setAim(boss.facingTo(player.pos()));
                boss.setState(CBoss::BossState::Attack);
                // SPECIAL1 lunges carry no cast fx/bullet, so the ini
                // attack_sound (e.g. Beholder ray) fires on the lunge edge;
                // all other bosses keep SOUND_NONE here (their casts own it)
                playSound(bd->attack_sound);
            }
        }
    }

    // A goal boss finishing its death can complete the level, and nothing
    // else calls checkClosure() at that moment: the diamond-side calls
    // (consume/clearAttr/addHealth) all happened earlier, and the mixin's
    // per-tick poll only runs when an exit tile exists. Without this edge,
    // diamonds-before-boss levels never close. checkClosure() is a no-op
    // until isLevelCompleted() holds, so polling every tick is safe.
    for (const auto &b : m_bosses)
    {
        if (b.isDone() && b.isGoal())
        {
            checkClosure();
            break;
        }
    }
}

/**
 * @brief Handle all the monsters on the current map
 *
 * @param ticks clock ticks since start
 */

void CGame::manageMonsters(const uint32_t ticks)
{
    std::vector<CActor> newMonsters;
    std::set<int, std::greater<int>> deletedMonsters;

    auto isDeleted = [&deletedMonsters](int i) {
        return deletedMonsters.find(i) != deletedMonsters.end();
    };

    constexpr int speedCount = 9;
    bool speeds[speedCount];
    for (uint32_t i = 0; i < sizeof(speeds); ++i)
        speeds[i] = i ? (ticks % i) == 0 : true;

    for (size_t i = 0; i < m_monsters.size(); ++i)
    {
        if (isDeleted(i))
            continue;
        CActor &actor = m_monsters[i];
        // actor freeze mechanic (M2): a frozen mob is inert — no AI
        // dispatch, no movement, no contact damage. Its timer decays in
        // decTimers() like every other CActor's; thawing releases the
        // held anim frame there.
        if (actor.isFrozen())
            continue;
        const Pos pos = actor.pos();
        // AI def comes from the actor's own identity (P0), not the cell stamp
        const uint16_t tileID = actor.tileID();
        const uint8_t attr = m_map.getAttr(pos.x, pos.y);
        if (RANGE(attr, ATTR_IDLE_MIN, ATTR_IDLE_MAX))
        {
            const uint8_t distance = (attr & 0xf) + 1;
            if (actor.distance(m_player) <= distance)
            {
                // F1-lite: attr clear is the once-per-monster wake edge;
                // growl + wake breath puff. Own id: SOUND_DINOSAUR3 is
                // B0's attack_sound (bosses.ini) — sharing it made sleepers
                // toot the boss alarm (maintainer ruling 2026-12-07).
                m_map.setAttr(pos.x, pos.y, 0);
                if (actor.tileID() == TILES_EGG_WHOLE)
                    playSound(SOUND_MONSTER_WAKE);
                else
                    playSound(SOUND_MONSTER_WAKE2);
                spawnFx(FX_WAKE_PUFF, pos.x, pos.y);
            }
            continue;
        }

        const TileDef &def = getTileDef(tileID);
        // TileDef::speed is generated data; out-of-range values are not
        // throttled rather than reading past the speeds[] array
        if (def.speed < speedCount && !speeds[def.speed])
            continue;

        if (actor.type() == TYPE_MONSTER ||
            actor.type() == TYPE_MONSTERV3 ||
            actor.type() == TYPE_GHOST)
        {
            handleMonsterV3(actor, def, ticks);
        }
        else if (actor.type() == TYPE_DRONE)
        {
            handleDrone(actor, def);
        }
        else if (actor.type() == TYPE_VAMPLANT)
        {
            handleVamPlant(actor, def, newMonsters, deletedMonsters);
        }
        else if (RANGE(actor.type(), ATTR_CRUSHER_MIN, ATTR_CRUSHER_MAX))
        {
            handleCrusher(actor, speeds);
        }
        else if (actor.type() == TYPE_ICECUBE)
        {
            handleIceCube(actor);
        }
        else if (actor.type() == TYPE_FIREBALL)
        {
            handleBullet(actor, def, i, {.sound = SOUND_HIT2, .fxID = FX_SFX_EXPLOSION1}, deletedMonsters);
        }
        else if (actor.type() == TYPE_BOULDER)
        {
            // Do nothing for now
        }
        else if (actor.type() == TYPE_LIGHTNING_BOLT)
        {
            handleBullet(actor, def, i, {.sound = SOUND_HIT2, .fxID = FX_SFX_EXPLOSION7}, deletedMonsters);
        }
        else if (actor.type() == TYPE_BARREL)
        {
            handleBarrel(actor, def, i, deletedMonsters);
        }
        else if (actor.type() == TYPE_EGG)
        {
            handleEgg(actor, def);
        }
        else
        {
            LOGW("unhandled monster type: %.2x at index %lu", actor.type(), i);
        }
    }

    // moved here to avoid reallocation while using a reference
    for (auto &monster : newMonsters)
    {
        m_monsters.emplace_back(std::move(monster));
        int index = m_monsters.size() - 1;
        updateMonsterGrid(m_monsters[index], index); // Safe
    }

    // remove deleted monsters
    for (auto const &i : deletedMonsters)
    {
        m_monsters.erase(m_monsters.begin() + i);
    }

    // rebuild monster grid if needed
    if (!deletedMonsters.empty())
        rebuildMonsterGrid();
}

// AI_PATROL supplement (docs/plans/ai-patrol-plan.md): idle patrol toward
// cardinal posts anchored on CActor::origin(). Pure function of tick +
// origin: no RNG, no state, deterministic by construction.
static constexpr int PATROL_RADIUS = 6;     // cells from m_origin
static constexpr int PATROL_LEG_TICKS = 10; // post rotation cadence;
                                            // mirrors CPath's
                                            // PATH_TIMEOUT_MAX (10)

// Cardinal posts only (4-direction world), clamped to map bounds so
// LineOfSight::findPath never reaches its out-of-bounds LOGE path (it
// bounds-validates the goal, ai_path.cpp bounds contract). The
// origin-derived phase desynchronizes neighboring patrollers without
// state or RNG.
static Pos patrolPost(const Pos &origin, const uint32_t ticks,
                      const int w, const int h)
{
    static constexpr JoyAim g_posts[4] = {AIM_UP, AIM_RIGHT,
                                          AIM_DOWN, AIM_LEFT};
    const size_t phase = static_cast<size_t>(
        (ticks / PATROL_LEG_TICKS + origin.x * 3 + origin.y * 7) & 3);
    const Pos step = CGame::translate(origin, g_posts[phase]);
    Pos post{static_cast<int16_t>(origin.x + (step.x - origin.x) * PATROL_RADIUS),
             static_cast<int16_t>(origin.y + (step.y - origin.y) * PATROL_RADIUS)};
    post.x = static_cast<int16_t>(std::clamp<int>(post.x, 0, w - 1));
    post.y = static_cast<int16_t>(std::clamp<int>(post.y, 0, h - 1));
    return post;
}

void CGame::handleMonsterV3(CActor &actor, const TileDef &def, const uint32_t ticks)
{
    static constexpr JoyAim g_dirs[] = {AIM_UP, AIM_DOWN, AIM_LEFT, AIM_RIGHT};
    if (actor.isPlayerThere(actor.getAim()))
    {
        // apply health damages
        if (addHealth(def.health))
            playSound(monsterVoiceFor(actor.tileID()).attack); // Track A contact voice
        if (def.ai & AI_STICKY)
        {
            return;
        }
    }

    // DO NOT REMOVE this type guard: it is load-bearing, not dead code.
    // TYPE_MONSTER actors dispatched here must skip pathfinding/bullet
    // spawning and fall through to the legacy wander tail below.
    if (actor.type() == TYPE_MONSTERV3 ||
        actor.type() == TYPE_GHOST)
    {
        int distance = actor.distance(m_player);
        if (distance < def.range)
        {
            if (actor.isFollowingPath())
            {
                const CPath::Result result = actor.followPath(m_player.pos());
                if (result != CPath::Result::Blocked)
                {
                    const JoyAim aim = actor.getAim();
                    // pre-fire tell (combat-cues B2): rate is periodic, so
                    // pulse the shooter tile LEAD ticks ahead of the launch
                    // tick; deterministic (recorder-safe)
                    const int tellLead = static_cast<int>(getValStore(ID_MONSTER_TELL_LEAD));
                    if (def.bullet && def.rate > tellLead &&
                        ticks % def.rate == static_cast<unsigned>(def.rate - tellLead))
                        scheduleTell(actor.x(), actor.y(), tellLead,
                                     TELEGRAPH_YELLOW, -1);
                    if (!def.bullet || (def.rate && ticks % def.rate != 0))
                        return;
                    if (actor.canMove(aim))
                    {
                        Pos t = translate(actor.pos(), aim);
                        // WARNING: spawnBullet emplaces into m_monsters and may
                        // reallocate, invalidating `actor`; nothing below may
                        // touch actor after this call
                        spawnBullet(t.x, t.y, aim, def.bullet); // TILES_FIREBALL_SM);
                    }
                }
            }
            else
            {
                actor.startPath(m_player.pos(), def.path, -1); // BossData::ASTAR, -1);
            }
            return;
        }
        actor.clearPath();
    }

    if (def.ai & AI_PATROL &&
        actor.startPath(patrolPost(actor.origin(), ticks,
                                   m_map.width(), m_map.height()),
                        BossData::Path::LOS, -1))
        return; // patrol stepped this tick; otherwise the wall-hug
                // tail below runs today's code, unchanged
    bool reverse = def.ai & AI_REVERSE;
    JoyAim aim = actor.findNextDir(reverse);
    if (aim != AIM_NONE)
    {
        shadowActorMove(actor, aim);
        if (!(def.ai & AI_ROUND))
        {
            return;
        }
    }
    for (uint8_t i = 0; i < std::size(g_dirs); ++i)
    {
        if (actor.getAim() != g_dirs[i] &&
            actor.isPlayerThere(g_dirs[i]))
        {
            // apply health damages
            if (addHealth(def.health))
                playSound(monsterVoiceFor(actor.tileID()).attack); // Track A contact voice
            if (def.ai & AI_FOCUS)
            {
                actor.setAim(g_dirs[i]);
            }
            break;
        }
    }
}

void CGame::handleDrone(CActor &actor, const TileDef &def)
{
    JoyAim aim = actor.getAim();
    if (aim < AIM_LEFT)
    {
        aim = AIM_LEFT;
    }
    if (actor.isPlayerThere(actor.getAim()))
    {
        // apply health damages
        if (addHealth(def.health))
            playSound(monsterVoiceFor(actor.tileID()).attack); // Track A contact voice
        if (def.ai & AI_STICKY)
        {
            return;
        }
    }
    if (actor.canMove(aim))
    {
        shadowActorMove(actor, aim);
    }
    else if (aim == AIM_LEFT)
        aim = AIM_RIGHT;
    else
        aim = AIM_LEFT;
    actor.setAim(aim);
}

void CGame::handleVamPlant(CActor &actor, const TileDef &def, std::vector<CActor> &newMonsters,
                           const std::set<int, std::greater<int>> &deletedMonsters)
{
    static constexpr JoyAim g_dirs[] = {AIM_UP, AIM_DOWN, AIM_LEFT, AIM_RIGHT};

    for (uint8_t i = 0; i < std::size(g_dirs); ++i)
    {
        const Pos p = CGame::translate(Pos{actor.x(), actor.y()}, g_dirs[i]);
        const uint16_t ct = m_map.at(p.x, p.y);
        const TileDef &defT = getTileDef(ct); // ground def only (P0)
        if (m_player.pos() == p)
        {
            // C4 (vine lash): cue once per landed hit by mirroring
            // addHealth's own i-frame gate (HurtNone == stat 0); ungated it
            // would toot every tick a plant touches the player. Green ring
            // + swish (swosh-09.ogg, qubodup).
            if (!m_gameStats->get(S_PLAYER_HURT))
            {
                playSound(SOUND_VINE_HISS);
                spawnFx(FX_VINE_LASH, p.x, p.y);
            }
            // apply damage from config
            addHealth(def.health);
        }
        else if (defT.type == TYPE_SWAMP)
        {
            // ground under the new plant becomes BLANK: the old model hid
            // the swamp tile behind the plant's stamp (the lightning kill
            // blanked the cell anyway)
            m_map.set(p.x, p.y, TILES_BLANK);
            newMonsters.emplace_back(CActor(p.x, p.y, TYPE_VAMPLANT));
            newMonsters.back().setTileID(TILES_VAMPLANT); // identity travels with the actor (P0)
            break;
        }
        else
        {
            // conversion-target identity comes from the actor grid (P0)
            const int j = findMonsterAt(p.x, p.y);
            // a monster already killed this tick is erased at end of
            // manageMonsters; converting it here would orphan the tile
            if (j == INVALID || deletedMonsters.count(j))
                continue;
            const uint8_t targetType = m_monsters[j].type();
            if (targetType != TYPE_MONSTER &&
                targetType != TYPE_DRONE &&
                targetType != TYPE_MONSTERV3)
                continue;
            CActor &m = m_monsters[j];
            m.setType(TYPE_VAMPLANT);
            m.setTileID(TILES_VAMPLANT); // identity travels with the actor (P0)
            // capture: same lash cue as a vine hit (swish + green ring)
            playSound(SOUND_VINE_HISS);
            spawnFx(FX_VINE_LASH, p.x, p.y);
            break;
        }
    }
}

uint8_t CGame::transitN(const CActor &actor)
{
    // Mirrors this file's commit cadence (manageMonsters speeds[] gate for
    // dispatcher-driven movers, handleCrusher's speed bits): N ticks per
    // committed tile, so the P3 slide lands exactly on the next commit
    // boundary. N<=1 means every-tick commits -- today's snap, unchanged.
    if (RANGE(actor.type(), ATTR_CRUSHER_MIN, ATTR_CRUSHER_MAX))
        return static_cast<uint8_t>((actor.type() & CRUSHER_SPEED_MASK) + SPEED_VERYFAST);
    if (isMoveableType(actor.type()) || isBulletType(actor.type()))
        return 1; // pushed boulders/ice slides/bullets commit at player or per-tick pace
    const uint16_t speed = getTileDef(actor.tileID()).speed;
    return (speed >= 2 && speed < 9) ? static_cast<uint8_t>(speed) : 1;
}

void CGame::handleCrusher(CActor &actor, const bool speeds[])
{
    const uint8_t speed = (actor.type() & CRUSHER_SPEED_MASK) + SPEED_VERYFAST;
    if (!speeds[speed])
    {
        return;
    }
    JoyAim aim = actor.getAim();
    const bool isPlayerThere = actor.isPlayerThere(aim);
    if (isPlayerThere && !isGodMode())
    {
        // apply health damages
        addHealth(AUTOKILL);
    }
    if (actor.canMove(aim) && !(isPlayerThere && isGodMode()))
        shadowActorMove(actor, aim);
    else
    {
        const JoyAim oldAim = aim;
        if (aim == AIM_LEFT)
            aim = AIM_RIGHT;
        else if (aim == AIM_RIGHT)
            aim = AIM_LEFT;
        else if (aim == AIM_DOWN)
            aim = AIM_UP;
        else if (aim == AIM_UP)
            aim = AIM_DOWN;
        if (aim != oldAim)
        {
            // small thump on every stroke-end (feedback-cues phase 1, G1)
            m_gameStats->set(S_SHAKE_TIMER, 3);
            m_gameStats->set(S_SHAKE_MAGNITUDE, 1);
            // C1: crushers are 16x16 stone blocks reciprocating over
            // their whole lane (vertical or lateral), not falling bodies
            // — no fx at the reversal (grit puff ruled jarring
            // 2026-12-06). Candidate knocks (rock-fall, metal clank,
            // stone knock) all read wrong against the cycle; sound stays
            // muted until a right one is found (skip-notes §4/§5). Lane
            // telegraph also stays a deferred design call.
            // playSound(SOUND_CRUSHER_IMPACT);
        }
    }
    actor.setAim(aim);
}

void CGame::handleIceCube(CActor &actor)
{
    JoyAim aim = actor.getAim();
    if (aim == AIM_NONE)
        return;

    Pos nextPos = translate(actor.pos(), aim);
    if (!m_map.isValid(nextPos.x, nextPos.y))
    {
        actor.setAim(AIM_NONE);
        return;
    }

    // Check player
    if (actor.isPlayerThere(aim) && !isGodMode())
    {
        addHealth(AUTOKILL);
        actor.setAim(AIM_NONE);
        return;
    }

    int targetIdx = findMonsterAt(nextPos.x, nextPos.y);
    if (targetIdx != INVALID)
    {
        if (!pushChain(nextPos.x, nextPos.y, aim))
        {
            // D2: thud + shockwave ring where a sliding ice cube is arrested
            // by a monster (this engine stops the cube rather than
            // crush-killing; the cue marks the impact edge)
            playSound(SOUND_POW);
            spawnFx(FX_IMPACT_RING, nextPos.x, nextPos.y);
            actor.setAim(AIM_NONE);
            return;
        }
    }
    else if (!actor.canMove(aim))
    {
        actor.setAim(AIM_NONE);
        return;
    }

    // Move one tile
    shadowActorMove(actor, aim);
}

// boss-phases plan M5: one-shot burn when a fire-column strike lands on a
// tile. Mirrors blastRadius' per-actor branches for the single tile:
// barrels are lit, mob monsters die, icecubes melt, bosses take the base
// fire-column row's damage unless BOSS_FLAG_FIRE_IMMUNE. The player is
// left to the fx hitbox pass (addHealth's invincibility window throttles
// repeats there). Hidden/Death bosses are not skipped: sustainDamage's
// death guard already no-ops corpse hits (blastRadius ruling).
void CGame::burnTile(const Pos &pos)
{
    const bossSkillDef_t *fire = skillForFx(FX_FIRE_COLUMN);
    if (!fire)
        return;
    if (m_map.isValid(pos.x, pos.y))
    {
        const int id = findMonsterAt(pos.x, pos.y);
        if (id != INVALID)
        {
            CActor &actor = m_monsters[id];
            const bool mob = actor.type() == TYPE_MONSTER ||
                             actor.type() == TYPE_DRONE ||
                             actor.type() == TYPE_VAMPLANT ||
                             actor.type() == TYPE_MONSTERV3 ||
                             actor.type() == TYPE_GHOST ||
                             actor.type() == TYPE_EGG;
            if (actor.type() == TYPE_BARREL)
                fuseBarrel(pos); // lit fuse (blastRadius branch)
            else if (actor.type() == TYPE_ICECUBE)
            {
                spawnFx(FX_SFX_EXPLOSION6, pos.x, pos.y); // melt
                m_monsters.erase(m_monsters.begin() + id);
                rebuildMonsterGrid();
            }
            else if (mob)
            {
                playSound(monsterVoiceFor(actor.tileID()).die);
                spawnFx(FX_SFX_EXPLOSION0, pos.x, pos.y);
                m_monsters.erase(m_monsters.begin() + id);
                rebuildMonsterGrid();
            }
        }
    }
    for (auto &boss : m_bosses)
    {
        if (boss.data()->flags & BOSS_FLAG_FIRE_IMMUNE)
            continue;
        int bossDamage = 0;
        boss.testHitbox1(m_map, [&pos](const Pos &p, const auto type) {
            return type != BossData::HitBoxType::SPECIAL1 && p == pos;
        },
                         [&fire, &bossDamage](const HitResult &) {
                             bossDamage = fire->damage; //
                         });
        if (bossDamage)
            boss.sustainDamage(bossDamage);
    }
}

// Actor freeze mechanic (M1, docs/plans/actor_freeze_concept.md): the single
// entry every mob-freeze trigger routes through. Type-gated to the approved
// freeze-capable mobs (bosses are CBoss, never reached here); repeat hits
// while frozen are throttled so the held frame is snapshotted exactly once at
// the freeze edge. Snapshot mirrors the two draw paths (calcSpecialFrame's
// aim-row formula vs the animator's per-species m_tileMainLayer frame) so a
// frozen mob holds exactly the frame on screen. Frozen mobs are greyed out
// and animation-halted per maintainer ruling 2026-12-14.
void CGame::freezeActor(CActor &actor, const int ticks)
{
    const uint8_t type = actor.type();
    if (!(type == TYPE_MONSTER || type == TYPE_MONSTERV3 ||
          type == TYPE_GHOST || type == TYPE_VAMPLANT || type == TYPE_DRONE))
        return; // bosses, bullets, hazards and eggs are freeze-immune
    if (actor.isFrozen() || ticks <= 0)
        return; // throttle: never re-slave a held frame
    actor.freeze(ticks);
    playSound(SOUND_FREEZE_SHATTER);
    if (!m_animator)
        return;
    const uint16_t tileID = actor.tileID();
    if (m_animator->isSpecialCase(tileID))
    {
        const animzInfo_t info = m_animator->getSpecialInfo(tileID);
        if (info.frames)
        {
            int saim = static_cast<int>(actor.getAim());
            if (type == TYPE_DRONE)
                saim &= 1; // mirrors calcSpecialFrame
            actor.setHeldAnim(static_cast<uint16_t>(
                saim * info.frames + info.base + info.offset));
        }
    }
    else
    {
        const uint16_t j = m_animator->at(tileID);
        if (j != CAnimator::NO_ANIMZ)
            actor.setHeldAnim(j);
    }
}

// Mirrors burnTile's single-tile mob lookup: freezes the mob standing on the
// struck tile for the shared ID_FREEZE_TIMER duration. No EVENT_FREEZE
// banner (that is the trap's dialect); the shatter lives in freezeActor.
void CGame::freezeTile(const Pos &pos)
{
    if (!m_map.isValid(pos.x, pos.y))
        return;
    const int id = findMonsterAt(pos.x, pos.y);
    if (id == INVALID)
        return;
    freezeActor(m_monsters[id], getValStore(ID_FREEZE_TIMER));
}

void CGame::blastRadius(const Pos &pos, const size_t radius, const int damage, std::set<int, std::greater<int>> &deletedMonsters)
{
    // compute blast radius
    std::vector<int> index;
    index.reserve(radius * 2 + 1);
    const int r = static_cast<int>(radius);
    for (int i = 0; i < r; ++i)
        index.emplace_back(-r + i);
    index.emplace_back(0);
    for (int i = 0; i < r; ++i)
        index.emplace_back(i + 1);

    struct blastPos_t
    {
        Pos pos;
        int damage;
        const Pos &toPos() const { return pos; }
    };
    std::vector<blastPos_t> blastPositions;

    // apply blast radius
    for (size_t i = 0; i < index.size(); ++i)
    {
        const auto &ty = index[i];
        for (size_t j = 0; j < index.size(); ++j)
        {
            const auto &tx = index[j];
            const int16_t x = pos.x + tx;
            const int16_t y = pos.y + ty;
            if (m_map.isValid(x, y))
            {
                // accepted falloff (2026-11-18 ruling): full damage for
                // Manhattan <= 3, then damage / (manhattan / 2).
                // distance is non-negative by construction (tx/ty abs-ed) --
                // its abs() was dropped. radiusDamage keeps abs(): caller
                // passes def.health (NEGATIVE health deltas); the stored
                // splash damage must be positive or sustainDamage's
                // negative-heal guard (BUG-C round) turns it into healing.
                const int distance = (std::abs(tx) + std::abs(ty)) / 2;
                int radiusDamage = distance ? damage / distance : damage;
                blastPositions.emplace_back(blastPos_t{Pos{x, y}, std::abs(radiusDamage)});

                // check player for splash danage
                if (m_player.pos() == Pos{static_cast<int16_t>(x), static_cast<int16_t>(y)})
                {
                    addHealth(radiusDamage);
                    continue;
                }

                if (tx == 0 && ty == 0)
                    continue;

                // check for intersection with mob monster and other actors
                const int id = findMonsterAt(x, y);
                if (id != INVALID && !deletedMonsters.count(id))
                {
                    CActor &actor = m_monsters[id];
                    if (actor.type() == TYPE_BARREL)
                    {
                        // light other barrels
                        fuseBarrel({x, y});
                    }
                    else if (actor.type() == TYPE_MONSTER ||
                             actor.type() == TYPE_DRONE ||
                             actor.type() == TYPE_VAMPLANT ||
                             actor.type() == TYPE_MONSTERV3 ||
                             actor.type() == TYPE_GHOST ||
                             actor.type() == TYPE_EGG)
                    {
                        // kill mob monsters: the cell already holds ground
                        // (identity left the stamp with P0), nothing to restore
                        deletedMonsters.emplace(id);
                        // Track A death voice (tier by species; unvoiced
                        // species and the ghost stay silent)
                        playSound(monsterVoiceFor(actor.tileID()).die);
                        spawnFx(FX_SFX_EXPLOSION0, x, y);
                    }
                    else if (actor.type() == TYPE_ICECUBE)
                    {
                        // melt icecubes
                        deletedMonsters.emplace(id);
                        spawnFx(FX_SFX_EXPLOSION6, x, y);
                    }
                }
            }
        }
    }

    // test boss hitbox
    // Hidden/Death bosses are deliberately NOT skipped: blast damage applies
    // whether or not the boss is on screen (maintainer ruling 2026-11-18).
    // Corpse hits are already no-ops in CBoss::sustainDamage's death guard.
    for (auto &boss : m_bosses)
    {
        int bossDamage = 0;
        for (const auto &bp : blastPositions)
        {
            boss.testHitbox1(m_map, [&bp](const Pos &p, const auto type) { //
                // check if damage can occur
                return type != BossData::HitBoxType::SPECIAL1 && p == bp.toPos();
            },
                             [&bp, &bossDamage](const HitResult &) {
                                 // compute maximum damage
                                 bossDamage = std::max(bp.damage, bossDamage); //
                             });
        }
        if (bossDamage)
            boss.sustainDamage(bossDamage);
    }
}

void CGame::handleEgg(CActor &actor, const TileDef &def)
{
    (void)def;
    uint8_t frame = actor.frame();
    ++frame;
    if (frame < ANIMZ_EGG_HATCH_LEN)
    {
        actor.setFrame(frame);
    }
    else
    {
        const uint16_t tileID = def.bullet; // TILES_BABYDRAGON;
        const TileDef &td = getTileDef(tileID);
        actor.setType(td.type);
        actor.setAim(AIM_UP);
        actor.setAlgo(td.path);
        // the cracked shell becomes the ground under the dragon right away
        // (the retired swap revealed it only once the dragon stepped off);
        // micro-diff: the dragon overlay's transparent pixels show shell art
        m_map.set(actor.x(), actor.y(), TILES_EGG_CRACKED);
        actor.setTileID(tileID); // hatched identity travels with the actor (P0)
        playSound(SOUND_EGG_HATCH);
    }
}

void CGame::handleBarrel(CActor &actor, const TileDef &def, const int i, std::set<int, std::greater<int>> &deletedMonsters)
{
    if (actor.decTTL() == 0)
    {
        // if barrel is exploding
        const Pos pos = actor.pos();
        spawnFx(FX_SFX_EXPLOSION5, pos.x, pos.y);
        spawnFx(FX_SMOKE_BOMB, pos.x, pos.y);
        deletedMonsters.emplace(i);
        queueRespawn(actor);
        m_map.set(pos.x, pos.y, TILES_BARREL2EX); // ground decoration residue (P0)
        playSound(SOUND_EXPLOSION1);
        // 2 ticks, not 1: ticks run at 24Hz but paint() only every other
        // tick (main.cpp g_paintToggle), and decTimers() runs ahead of paint
        // within the tick. A value of 1 dies in decTimers() before the next
        // paint() sees it whenever the blast lands on a paint-skipped tick.
        m_gameStats->set(S_FLASH, 2);
        // viewport shake for the blast (feedback-cues phase 1, G1)
        m_gameStats->set(S_SHAKE_TIMER, 4);
        m_gameStats->set(S_SHAKE_MAGNITUDE, 2);
        blastRadius(pos, 2, def.health, deletedMonsters);
    }
}

void CGame::handleBullet(CActor &actor, const TileDef &def, const int i, const bulletData_t &bullet, std::set<int, std::greater<int>> &deletedMonsters)
{
    bool isMoving;
    JoyAim aim = actor.getAim();
    if (actor.isFollowingPath())
    {
        auto result = actor.followPath(m_player.pos());
        if (result == CPath::Result::MoveSuccesful)
            return;
        isMoving = result != CPath::Result::Blocked && actor.getTTL() != 0;
        aim = actor.getAim();
    }
    else
    {
        isMoving = actor.canMove(aim);
        if (isMoving)
            shadowActorMove(actor, aim);
    }

    // A bullet facing the player detonates on contact instead of idling
    // until its TTL runs out: CPath::followPath refuses the LOS bolt's
    // final step onto the player's stamped cell (NoValidPath) and
    // shadowActorMove refuses the straight-shot one; either way the aim
    // carries the player direction, and the delete branch below deals
    // the hit through the isPlayerThere case.
    if (actor.isPlayerThere(aim))
        isMoving = false;

    if (!isMoving || (actor.getTTL() == 0 && actor.algo() != BossData::Path::NONE))
    {
        playSound(bullet.sound);
        // remove actor/ set to be deleted: its cell already holds ground (P0)
        deletedMonsters.insert(i);
        spawnFx(bullet.fxID, actor.x(), actor.y());
        if (CGame::translate(Pos{actor.x(), actor.y()}, aim) == actor.pos())
            // aim blocked (wall/edge): the bullet did not advance onto a tile
            return;
        // victim identity comes from the actor grid, not a cell stamp (P0)
        const Pos pos = translate(actor.pos(), aim);
        const int victim = findMonsterAt(pos.x, pos.y);
        const uint8_t victimType = victim == INVALID ? 0 : m_monsters[victim].type();
        if (victimType == TYPE_ICECUBE)
        {
            playSound(SOUND_SPLASH01);
            // guard like blastRadius: a monster already killed this tick must
            // not be queued twice or have its cell clobbered
            if (!deletedMonsters.count(victim))
            {
                queueRespawn(victim);
                deletedMonsters.insert(victim);
                spawnFx(FX_SFX_EXPLOSION6, pos.x, pos.y);
                m_map.set(pos.x, pos.y, TILES_BLANK);
            }
        }
        else if (actor.isPlayerThere(aim) && !isGodMode())
        {
            addHealth(def.health);
        }
        else if (victimType == TYPE_BARREL)
        {
            fuseBarrel(pos);
        }
        else if (victimType == TYPE_VAMPLANT)
        {
            playSound(SOUND_EXPLOSION1);
            // guard like blastRadius (see icecube branch above)
            if (!deletedMonsters.count(victim))
            {
                queueRespawn(victim);
                deletedMonsters.insert(victim);
                spawnFx(FX_SFX_EXPLOSION1, pos.x, pos.y);
                m_map.set(pos.x, pos.y, TILES_BLANK);
            }
        }
    }
}

bool CGame::isPushable(const uint8_t typeID)
{
    return typeID == TYPE_BOULDER || typeID == TYPE_ICECUBE;
}

bool CGame::pushChain(const int x, const int y, const JoyAim aim)
{
    if (!m_map.isValid(x, y))
        return false;

    int i = findMonsterAt(x, y);
    if (i == INVALID)
        return true;
    if (!isPushable(m_monsters[i].type()))
        return false;

    // CRITICAL: Check canMove() BEFORE pushing
    if (!m_monsters[i].canMove(aim))
        return false;

    Pos next = translate({(int16_t)x, (int16_t)y}, aim);
    if (next.x == x && next.y == y)
        return false; // translate failed
    if (!m_map.isValid(next.x, next.y))
        return false; // out of bounds

    if (!pushChain(next.x, next.y, aim))
        return false;

    m_monsters[i].setAim(aim);
    shadowActorMove(m_monsters[i], aim);
    return true;
}

bool CGame::queueRespawn(const CActor &actor)
{
    if (RANGE(actor.attr(), ATTR_RESPAWN_MIN, ATTR_RESPAWN_MAX))
    {
        // respawn identity comes from the actor, the cell is ground (P0)
        uint8_t active = 1 + actor.attr() - ATTR_RESPAWN_MIN;
        const Pos origin = actor.origin();
        m_spawns.push_back(spawn_t{
            .tileID = actor.tileID(),
            .x = origin.x,
            .y = origin.y,
            .delay = getValStore(ID_RESPAWN_DELAY),
            .attr = actor.attr(),
            .active = active});
        LOGI("added spawn");
        return true;
    }
    return false;
}

bool CGame::queueRespawn(const int i)
{
    const size_t index = static_cast<size_t>(i);
    if (index < m_monsters.size())
        return queueRespawn(m_monsters[i]);
    LOGW("queueRespawn: monster index %d out of range", i);
    return false;
}