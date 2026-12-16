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
#include <unordered_map>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdarg.h>
#include <string>
#include <vector>
#include <algorithm>
#include <memory>
#include <array>
#include "game.h"
#include "map.h"
#include "actor.h"
#include "sprtypes.h"
#include "tilesdata.h"
#include "maparch.h"
#include "shared/IFile.h"
#include "shared/interfaces/ISound.h"
#include "skills.h"
#include "events.h"
#include "sounds.h"
#include "states.h"
#include "statedata.h"
#include "gamestats.h"
#include "attr.h"
#include "logger.h"
#include "strhelper.h"
#include "bossdata.h"
#include "randomz.h"
#include "filemacros.h"
#include "gamesfx.h"
#include "boss.h"
#include "tilesdefs.h"
#include "layerdata.h"
#include "animator.h"
#include "shared/ISerial.h"
#include "valstore.h"

namespace GamePrivate
{
    // Actor wire format changed (m_frame serialized separately from m_algo
    // after the union split, see actor.h); old saves are rejected.
    // extended fx section added (m_fx save block after the sfx block);
    // old saves are rejected by the version gate (spec N3).
    // P1 (D30 R2): CActor wire coords widened to uint16_t px anchors.
    // C6/P4: classic sfx save section deleted (fx list carries the ported
    // hosts); old saves are rejected either way.
    // 0x02010002: P3 pixel transit adds the {n, e, dx, dy} move-animation
    // fields to the CActor wire record (D30 R3)
    // 0x02010003: feedback-cues sheet pass inserts fx ids 9..15 ahead of the
    // FX_SFX_* block; saved fx_t.effectID values shift, old saves rejected
    // 0x02010004: FX_VINE_LASH sheet entry shifts the FX_SFX_* ids by one more
    // 0x02010005: FX_KEY_GLOW sheet entry shifts the FX_SFX_* ids by one more
    // 0x02010006: combat-cues Track V FX_TARGET_MARK sheet entry shifts the
    // FX_SFX_* ids by one more (marker row is renderer-only, never spawned)
    // 0x02010009: boss-phases plan M2 — CBoss wire gains initialHp (before
    // the path block); save gets pendingFx + boss lunge-due sections after
    // the fx block; old saves are rejected
    // 0x0201000a: actor freeze mechanic M1 — CActor wire gains freezeTimer
    // + heldAnim at the end of the common record; old saves are rejected
    constexpr uint32_t ENGINE_VERSION = 0x0201000a;
    constexpr const char GAME_SIGNATURE[]{'C', 'S', '3', 'b'};
    // Minimum on-disk bytes of one saved monster/boss record: the fixed
    // serialized fields plus at least one path-tag byte (CActor common
    // section is 11 fields >= 1 byte each; CBoss is 15 fixed bytes).
    constexpr uint32_t MIN_ACTOR_RECORD = 12;
    constexpr uint32_t MIN_BOSS_RECORD = 15;
    Random g_randomz(12345, 0);

    // tile size for the spawnFx tile->pixel conversion (spec S1);
    // engine.h / gamemixin.h own their own copies
    constexpr int FX_TILE_SIZE = 16;

    enum
    {
        // player/economy values moved to the valstore central authority
        // (docs/plans/round_up_scattered_settings.md)
        AUTOKILL = -1024,
    };
}

using namespace GamePrivate;

/**
 * @brief Construct a new CGame::CGame object
 *
 */
CGame::CGame()
{
    LOGI("starting up engine: 0x%.8x", ENGINE_VERSION);
    m_health = 0;
    m_level = 0;
    m_score = 0;
    m_gameStats = std::make_unique<CGameStats>();
    m_gameStats->set(S_SKILL, SKILL_EASY);
    m_defaultLives = getValStore(ID_DEFAULT_LIVES);
    m_nextLife = getValStore(ID_SCORE_LIFE);
    m_lives = defaultLives();
    m_animator = std::make_unique<CAnimator>();
}

/**
 * @brief Destroy the CGame::CGame object
 *
 */
CGame::~CGame()
{
    m_sound.reset();
}

/**
 * @brief returns the current map
 *
 * @return CMap&
 */
CMap &CGame::getMap()
{
    return m_map;
}

/**
 * @brief return a player instance
 *
 * @return const CActor&
 */
CActor &CGame::player()
{
    return m_player;
}

/**
 * @brief return a player instance that cannot be modified
 *
 * @return const CActor&
 */
const CActor &CGame::playerConst() const
{
    return m_player;
}

bool CGame::fuseBarrel(const Pos &pos)
{
    const int i = findMonsterAt(pos.x, pos.y);
    if (i != INVALID)
    {
        // arm the fuse
        CActor &barrel = m_monsters[i];
        if (barrel.getTTL() == CActor::NoTTL)
        {
            barrel.setTTL(getValStore(ID_BARREL_TTL));
            if (pos.y > 0)
                spawnFx(FX_SFX_FLAME, pos.x, pos.y - 1);
        }
        return true;
    }
    return false;
}

/**
 * @brief move player in a give direction
 *
 * @param aim
 * @return true
 * @return false
 */
bool CGame::move(const JoyAim aim)
{
    if (m_player.canMove(aim))
    {
        // feedback cues (docs/plans/feedback-cues-phase2-plan.md): player-only
        // (monster AI never routes through move()), event-driven, no RNG
        const Pos dest = CGame::translate(m_player.pos(), aim);
        if (getTileDef(m_player.tileAt(aim)).type == TYPE_DOOR)
        {
            // A1: canMove already gated the key; chime + sparkle on the door
            playSound(SOUND_DOOR_UNLOCK);
            spawnFx(FX_SFX_SPARKLE, dest.x, dest.y);
        }
        else if (!m_gameStats->get(S_BOAT) && scanPos(dest, aim).isWater)
        {
            // C3: wet step per tile-to-tile motion — two uncanny rubberduck
            // textures alternating on destination-cell parity ((x+y)&1):
            // pseudo-random per step, deterministic (no RNG; the recorder
            // replays identical positions). Swamp damage lands per step in
            // consume(), so one sound per damage event.
            playSound(((dest.x + dest.y) & 1) ? SOUND_WEIRD_04 : SOUND_WEIRD_05);
            // splash burst on the first entry step, rising bubbles while wading
            if (scanPos(m_player.pos(), JoyAim::AIM_NONE).isWater)
                spawnFx(FX_WATER_BUBBLES, dest.x, dest.y);
            else
                spawnFx(FX_WATER_SPLASH, dest.x, dest.y);
        }
        playerMove(aim);
        consume();
        return true;
    }

    const Pos pos = CGame::translate(m_player.pos(), aim);
    if (pos == m_player.pos())
        return false;
    const uint16_t tileID = m_player.tileAt(aim);
    const TileDef &def = getTileDef(tileID); // ground def only (P0)
    // locked-door bump feedback (docs/plans/feedback-cues-phase1-plan.md A2):
    // player-only denial path; canMove stays the side-effect-free AI query
    if (def.type == TYPE_DOOR && !hasKey(doorKeyTile(tileID)))
    {
        m_gameStats->set(S_BUMP_X, pos.x);
        m_gameStats->set(S_BUMP_Y, pos.y);
        // 6 ticks = ~3 visible paints (24Hz ticks, paint every other one;
        // see the S_FLASH comment in handleBarrel)
        m_gameStats->set(S_BUMP_TIMER, 6);
        playSound(SOUND_DOOR_BUMP);
        // A2: dim key-glow mote over the locked door ("this needs a key")
        spawnFx(FX_KEY_GLOW, pos.x, pos.y);
    }
    // push/fuse targets come from the actor grid, not from a cell stamp
    const int occupant = findMonsterAt(pos.x, pos.y);
    const uint8_t occupantType = occupant == INVALID ? 0 : m_monsters[occupant].type();
    if (isPushable(occupantType))
    {
        if (pushChain(pos.x, pos.y, aim))
        {
            // D1: one grind per committed player push (outer call of the
            // chain: a multi-boulder push shares the single cue)
            playSound(SOUND_PUSH_GRIND);
            playerMove(aim);
            return true;
        }
    }
    else if (occupantType == TYPE_BARREL)
    {
        fuseBarrel(pos);
    }
    else if (def.type == TYPE_BELL)
    {
        if (!m_gameStats->get(S_TIME_FREEZE_TIMER))
        {
            const uint8_t attr = m_map.getAttr(pos.x, pos.y);
            const uint16_t lenght = (1 + (attr & 0xf)) * getValStore(ID_TIME_FREEZE_DELAY);
            m_gameStats->set(S_TIME_FREEZE_TIMER, lenght);
            // F3: the toll was only a log line; grey-out rides the freeze
            // tint in EngineHW::player2Frame
            playSound(SOUND_BELLS1);
            spawnFx(FX_TIME_STOP, pos.x, pos.y);
            LOGI("Bong");
        }
    }
    else if (def.type == TYPE_SWITCH)
    {
        LOGI("switch");
        const uint8_t attr = m_map.getAttr(pos.x, pos.y);
        const uint16_t switchTile = m_map.get(pos.x, pos.y);
        m_map.set(pos.x, pos.y, switchTile + 1); // lever flip visual
        // A3: dedicated pull sound + grit puff (sheet pass 2026-12-06)
        playSound(SOUND_LEVER_PULL);
        spawnFx(FX_DUST_PUFF, pos.x, pos.y);
        manageTrigger(pos.x, pos.y, attr);
    }
    else if (def.type == TYPE_PUSHOVER &&
             aim == JoyAim::AIM_DOWN)
    {
        m_map.set(pos.x, pos.y, tileID + 1);
        const Pos pu = translate(pos, aim);
        if (m_map.at(pu.x, pu.y) == TILES_BLANK)
            m_map.set(pu.x, pu.y, tileID + 2);
    }
    return false;
}

/**
 * @brief player consumes tile at current position
 *
 */
void CGame::consume()
{
    const uint16_t pu = m_player.getPU();
    const TileDef &def = getTileDef(pu);
    const auto &result = scanPos(m_player.pos(), JoyAim::AIM_NONE);
    const bool isWater = result.isWater || def.type == TYPE_SWAMP;
    if (def.type == TYPE_PICKUP)
    {
        addPoints(def.score);
        m_map.set(m_player.x(), m_player.y(), TILES_BLANK); // consumed ground
        addHealth(def.health);
        playTileSound(pu);
    }
    else if (def.type == TYPE_KEY)
    {
        addPoints(def.score);
        m_map.set(m_player.x(), m_player.y(), TILES_BLANK); // consumed ground
        addKey(pu);
        addHealth(def.health);
        playSound(SOUND_KEY);
    }
    else if (def.type == TYPE_DIAMOND)
    {
        addPoints(def.score);
        m_map.set(m_player.x(), m_player.y(), TILES_BLANK); // consumed ground
        --m_diamonds;
        checkClosure();
        addHealth(def.health);
        playTileSound(pu);
    }
    else if (isWater && m_gameStats->get(S_BOAT) == 0)
    {
        // apply swamp damage if no boat (no hit ring: wading has its own
        // splash/bubble cues)
        addHealth(def.health, /*silent=*/false, /*hitRing=*/false);
    }
    else if (def.type == TYPE_CHUTE)
    {
        // E1: spring whoosh + shaft vortex on the drop-in (the arrival faze
        // already exists)
        playSound(SOUND_SPRING05);
        spawnFx(FX_WHIRLPOOL, m_player.x(), m_player.y());
        m_gameStats->set(S_CHUTE, 1);
        checkClosure();
    }
    else if (def.type == TYPE_FIRE)
    {
        // C5: flame pop on each burn step (the ouch comes from addHealth)
        spawnFx(FX_SFX_FLAME, m_player.x(), m_player.y());
        addHealth(def.health);
    }

    if (result.isDeadly)
    {
        addHealth(AUTOKILL);
    }

    if (isFruit(pu))
    {
        auto &sugar = m_gameStats->get(S_SUGAR);
        ++sugar;
        if (sugar != MAX_SUGAR_RUSH_LEVEL)
            m_events.emplace_back(EVENT_SUGAR);
    }

    if (pu == TILES_SHIELD)
    {
        if (m_gameStats->get(S_SHIELD) < static_cast<int>(getValStore(ID_MAX_SHIELDS)))
            m_gameStats->inc(S_SHIELD);
        m_events.emplace_back(EVENT_SHIELD);
    }

    if (pu == TILES_BOAT)
    {
        m_gameStats->set(S_BOAT, 1);
        m_events.emplace_back(EVENT_BOAT);
    }

    if (isOneTimeItem(pu))
        m_usedItems.push_back(m_player.pos());

    // apply flags
    if (def.flags & FLAG_EXTRA_LIFE)
    {
        m_events.emplace_back(EVENT_EXTRA_LIFE);
        addLife();
    }

    if (def.flags & FLAG_GODMODE)
    {
        if (!m_gameStats->get(S_GOD_MODE_TIMER))
            playSound(SOUND_POWERUP3);
        m_gameStats->set(S_GOD_MODE_TIMER, getValStore(ID_GOD_MODE_TIMER));
        m_events.emplace_back(EVENT_GOD_MODE);
    }
    else if (def.flags & FLAG_EXTRA_SPEED || m_gameStats->get(S_SUGAR) == MAX_SUGAR_RUSH_LEVEL)
    {
        if (!m_gameStats->get(S_EXTRA_SPEED_TIMER))
            playSound(SOUND_POWERUP2);
        const int sugarLevel = std::min(m_gameStats->inc(S_SUGAR_LEVEL), (int)MAX_SUGAR_RUSH_LEVEL);
        m_gameStats->set(S_EXTRA_SPEED_TIMER,
                         static_cast<int>(getValStore(ID_SUGAR_RUSH_BASE_DELAY)) * 1.5 * sugarLevel);
        m_events.emplace_back(EVENT_SUGAR_RUSH);
        m_gameStats->set(S_SUGAR, 0);
    }
    else if (def.flags & FLAG_RAGE)
    {
        if (!m_gameStats->get(S_RAGE_TIMER))
            playSound(SOUND_POWERUP3);
        m_gameStats->set(S_RAGE_TIMER, getValStore(ID_RAGE_TIMER));
        m_events.emplace_back(EVENT_RAGE);
    }

    // poison flags are not exclusive with the powerup chain above
    if (def.flags & FLAG_POISON)
        addPoison(getValStore(ID_POISON_DEFAULT));
    if (def.flags & FLAG_ANTIPOISON)
    {
        m_gameStats->set(S_POISON, 0);
        m_gameStats->set(S_POISON_NEXT, 0);
    }

    // trigger key
    const int x = m_player.x();
    const int y = m_player.y();
    const uint8_t attr = m_map.getAttr(x, y);
    manageTrigger(x, y, attr); // clears the cell attr
}

// The freeze mechanic: the player is locked out of the input/phase clocks and
// greyed out for ID_FREEZE_TIMER ticks. Shared by the ATTR_FREEZE_TRAP
// trigger and the ICE_SPIKE boss skill (docs/plans/archive/new_boss_skill_ice_spike.md).
// The EVENT_FREEZE banner is the trap's own dialect (docs/bugs/resolved/bug_ice_spike.md):
// the skill freezes silently, so the caller emits it.
// Actor freeze M2 (docs/plans/actor_freeze_concept.md): the countdown now
// rides the player's own CActor timer, the same clock the mobs freeze on;
// decTimers decays it at the old S_FREEZE_TIMER slot.
void CGame::freezePlayer()
{
    m_player.freeze(getValStore(ID_FREEZE_TIMER));
    playSound(SOUND_FREEZE_SHATTER);
}

void CGame::manageTrigger(const int x, const int y, const uint8_t attr)
{
    m_map.setAttr(x, y, 0);
    if (attr == ATTR_FREEZE_TRAP)
    {
        // C2: freeze-shatter (sound rides freezePlayer) + spikes (fx stays
        // the per-design ice-cube dialect); the banner is the trap's own
        // dialect (bug_ice_spike: the boss skill must not claim it)
        freezePlayer();
        m_events.emplace_back(EVENT_FREEZE);
        spawnFx(FX_ICE_SPIKES, x, y);
    }
    else if (attr == ATTR_TRAP)
    {
        m_events.emplace_back(EVENT_TRAP);
        addHealth(static_cast<int16_t>(getValStore(ID_TRAP_DAMAGE)));
        // C2: trap snap + smoke (sound supplied 2026-12-06; smoke fx stays
        // per-design)
        playSound(SOUND_TRAP_SNAP);
        spawnFx(FX_SMOKE_BOMB, x, y);
    }
    else if (attr == ATTR_POISON_TRAP)
    {
        // poison trap (docs/plans/archive/poison-damage-plan.md): one-shot
        // like its neighbours; addPoison queues EVENT_POISON itself
        addPoison(getValStore(ID_POISON_TRAP_DAMAGE));
    }
    else if (RANGE(attr, PASSAGE_ATTR_MIN, PASSAGE_ATTR_MAX))
    {
        if (clearAttr(attr))
        {
            playSound(SOUND_PASSAGE_RUMBLE); // B1: rubble replaces the menu
                                             // 0009 for passage/secret
            if (RANGE(attr, SECRET_ATTR_MIN, SECRET_ATTR_MAX))
                m_events.emplace_back(EVENT_SECRET);
            else
                m_events.emplace_back(EVENT_PASSAGE);
        }
    }
    else if (RANGE(attr, ATTR_AUTO_MIN, ATTR_AUTO_MAX))
    {
        if (clearAttr(attr))
        {
            playSound(SOUND_0009);
        }
        // activate automators
        for (auto &a : automators())
        {
            if (a.attr == attr)
                a.active = true;
        }
    }
    else if (attr >= MSG0 && m_map.states().hasS(attr))
    {
        // Messsage Event (scrolls, books etc)
        m_events.emplace_back(static_cast<Event>(attr));
    }
}

/**
 * @brief Load Level from disk and set the game mode
 *
 * @param mode - MODE_INTRO_LEVEL, MODE_RESTART, MODE_TIMEOUT
 * @return true - upon success
 * @return false
 */
/**
 * @brief Replace tile IDs outside the table each layer feeds
 *
 * Maintainer ruling 2026-11-18: run at the engine's map ingest points
 * (loadLevel, savegame read). CMap/CLayer stay untouched. baseID==0 layers
 * feed tileDefs (limit TILES_TOTAL_COUNT); the rest feed the animator
 * tables and g_layerdata (limit TOTAL_TILE_COUNT). Invalid cells become
 * TILES_BLANK/no-sprite (0); a single warning carries the total count.
 *
 * @return number of replaced cells
 */
size_t CGame::sanitiseMapTiles()
{
    size_t replaced = 0;
    for (size_t i = 0; i < m_map.layerCount(); ++i)
    {
        CLayer *layer = m_map.getLayer(i);
        if (layer == nullptr)
            continue;
        // baseID==0 == main layer on the primary tileset: cells index
        // tileDefs (TILES_TOTAL_COUNT, tilesdata.h); other layers index
        // the animator tables and g_layerdata (TOTAL_TILE_COUNT,
        // layerdata.h). See docs/spec/gamespec/tile-table-limits.md.
        const uint16_t limit = layer->baseID() == 0 ? static_cast<uint16_t>(TILES_TOTAL_COUNT)
                                                    : static_cast<uint16_t>(TOTAL_TILE_COUNT);
        for (int y = 0; y < layer->height(); ++y)
        {
            for (int x = 0; x < layer->width(); ++x)
            {
                if (layer->at(x, y) >= limit)
                {
                    layer->set(x, y, 0); // TILES_BLANK / no-sprite
                    ++replaced;
                }
            }
        }
    }
    if (replaced != 0)
        LOGW("map: %zu invalid tile IDs replaced with TILES_BLANK", replaced);
    return replaced;
}

bool CGame::loadLevel(const GameMode mode)
{
    if (!m_quiet)
        LOGI("loading level: %d ...", m_level + 1);

    // extract level from MapArch (BUG-C7: at() yields nullptr out of range;
    // m_level can come from a save or setLevel unchecked). Checked before any
    // state mutation so a bogus level leaves the game untouched.
    if (m_mapArch == nullptr)
    {
        LOGE("loadLevel: no map archive set");
        return false;
    }
    CMap *levelMap = m_mapArch->at(m_level);
    if (levelMap == nullptr)
    {
        LOGE("loadLevel: level %d outside archive (%zu maps)", m_level, m_mapArch->size());
        return false;
    }

    setMode(mode);

    // clear used items list when entering a new level
    if (mode == MODE_CHUTE || mode == MODE_LEVEL_INTRO)
        m_usedItems.clear();

    m_map = *levelMap;
    sanitiseMapTiles();

    // remove used item
    for (const auto &pos : m_usedItems)
        m_map.set(pos.x, pos.y, TILES_BLANK);

    if (!m_quiet)
        LOGI("level loaded");

    if (m_hints.size() == 0)
        LOGW("hints not loaded -- not available???");

    m_introHint = m_hints.size() ? getRandom().range(0, static_cast<int>(m_hints.size())) : 0;

    // clear event list
    clearEvents();
    m_exitAnnounced = false;

    // Use origin pos if available
    CStates &states = m_map.states();
    const uint16_t origin = states.getU(POS_ORIGIN);
    Pos pos;
    if (m_gameStats->get(S_CHUTE) != 0)
    {
        pos = m_chuteTarget;
        if (!m_map.isValid(pos.x, pos.y))
        {
            pos = m_map.findFirst(TILES_ANNIE2);
        }
    }
    else if (origin != 0)
    {
        pos = CMap::toPos(origin);
    }
    else
    {
        pos = m_map.findFirst(TILES_ANNIE2);
    }
    // Player identity detaches from the stamp (P0): the authored Annie cell
    // is only a spawn marker, so every Annie tile is stripped once the spawn
    // position is resolved (stray Annie tiles draw nothing anymore).
    m_map.replaceTile(TILES_ANNIE2, TILES_BLANK);
    if (!m_quiet)
        LOGI("Player at: %d %d", pos.x, pos.y);
    m_player = CActor(pos, TYPE_PLAYER, AIM_DOWN);
    m_player.setTileID(TILES_ANNIE2); // player identity detaches from the stamp (P0)
    m_diamonds = states.hasU(MAP_GOAL) ? states.getU(MAP_GOAL) : m_map.count(TILES_DIAMOND);
    resetKeys();
    m_health = getValStore(ID_DEFAULT_HEALTH);
    spawnMonsters();
    m_fx.clear();
    m_pendingFx.clear();    // dropped on level reset, like m_fx (but saved)
    m_bossLungeDue.clear(); // ditto
    resetStats();
    m_report = currentMapReport();

    return true;
}

/**
 * @brief Increase Level by 1. Wraps back to 0.
 *
 */
void CGame::nextLevel()
{
    addPoints(getValStore(ID_LEVEL_BONUS) + m_health);
    addPoints(m_map.states().getU(TIMEOUT) * 2);
    if (m_level != static_cast<int>(m_mapArch->size()) - 1)
    {
        ++m_level;
    }
    else
    {
        m_level = 0;
    }
}

/**
 * @brief restarts level and clears player that are reset upon death
 *
 */
void CGame::restartLevel()
{
    clearEvents();
    resetStats();
    resetStatsUponDeath();
}

/**
 * @brief restart game and reset player state
 *
 */
void CGame::restartGame()
{
    resetStats();
    clearEvents(); // match restartLevel()/loadLevel(): no events survive a reset
    m_level = 0;
    m_nextLife = calcScoreLife();
    m_score = 0;
    m_lives = defaultLives();
    resetStatsUponDeath();
}

/**
 * @brief Reset SugarMeter to 0.
 *
 */
void CGame::resetStatsUponDeath()
{
    m_gameStats->set(S_SUGAR, 0);
    m_gameStats->set(S_SUGAR_LEVEL, 0);
    m_gameStats->set(S_SHIELD, 0);
    m_gameStats->set(S_BOAT, 0);
}

/**
 * @brief Decrenent Powerup timers
 *
 */
void CGame::decTimers()
{
    ++m_fxTick; // free-running clock for derived fx draws (poison aura)
    constexpr const GameStat stats[] = {
        S_GOD_MODE_TIMER,
        S_EXTRA_SPEED_TIMER,
        S_RAGE_TIMER,
        S_FLASH,
        S_TIME_FREEZE_TIMER,
        S_SHAKE_TIMER,
        S_BUMP_TIMER};
    for (const auto &stat : stats)
    {
        m_gameStats->dec(stat);
    }
    // actor freeze M2: decTimers owns the decay of every CActor's freeze
    // clock (player + all monsters/bullets; decFreeze is a no-op when the
    // timer is already 0) — the AI gates only gate on it
    m_player.decFreeze();
    for (auto &actor : m_monsters)
        actor.decFreeze();

    // F3: while time is stopped, a bell reverb rings on a fixed cadence
    // keyed to the freeze timer (deterministic: timer-derived, no RNG)
    const int timeFrozen = m_gameStats->get(S_TIME_FREEZE_TIMER);
    const int reverbCadence = static_cast<int16_t>(getValStore(ID_TIME_STOP_REVERB));
    if (timeFrozen && reverbCadence > 0 && timeFrozen % reverbCadence == 0)
        playSound(SOUND_TIME_STOP);

    // poison drain (docs/plans/poison-damage-plan.md D1): the pool is
    // always deducted; damage swallowed by god mode / i-frames is forfeited
    int &poison = m_gameStats->get(S_POISON);
    if (poison > 0 && !m_gameStats->dec(S_POISON_NEXT))
    {
        const int drain = std::min<int>(static_cast<int16_t>(getValStore(ID_POISON_DRAIN)), poison);
        poison -= drain;
        addHealth(-drain, /*silent=*/true, /*hitRing=*/false, /*ignoreShield=*/true);
        if (poison)
            m_gameStats->set(S_POISON_NEXT, getValStore(ID_POISON_INTERVAL));
    }
}

/**
 * @brief reset player stats - called to clear stats when the level is loaded
 *
 */
void CGame::resetStats()
{
    constexpr const GameStat stats[] = {
        S_GOD_MODE_TIMER,
        S_EXTRA_SPEED_TIMER,
        S_RAGE_TIMER,
        S_CLOSURE,
        S_CLOSURE_TIMER,
        S_REVEAL_EXIT,
        S_IDLE_TIME,
        S_TIME_TAKEN,
        S_CHUTE,
        S_FLASH,
        S_TIME_FREEZE_TIMER,
        S_PLAYER_HURT,
        S_BOAT,
        S_POISON,
        S_POISON_NEXT,
        S_SHAKE_TIMER,
        S_SHAKE_MAGNITUDE,
        S_BUMP_X,
        S_BUMP_Y,
        S_BUMP_TIMER};
    for (const auto &stat : stats)
    {
        m_gameStats->set(stat, 0);
    }
    m_player.freeze(0); // actor freeze M2: level load thaws the player
}

/**
 * @brief set current level
 *
 * @param levelId
 */
void CGame::setLevel(int levelId)
{
    // maintainer ruling 2026-11-18: clamp out-of-range early with LOGW.
    // Only clamped when an archive is present; the archive can be set after
    // setLevel(), and loadLevel() (L476-486) remains the authoritative guard.
    if (m_mapArch && m_mapArch->size() != 0 && m_mapArch->at(levelId) == nullptr)
    {
        const int clamped = std::clamp(levelId, 0, static_cast<int>(m_mapArch->size()) - 1);
        LOGW("setLevel: %d out of range (archive has %zu maps); using %d",
             levelId, m_mapArch->size(), clamped);
        levelId = clamped;
    }
    m_level = levelId;
}

/**
 * @brief  Returns current level
 *
 * @return int
 */
int CGame::level() const
{
    return m_level;
}

/**
 * @brief Set Map Arch
 *
 * @param arch - the wrapper for the mapz file
 */
void CGame::setMapArch(CMapArch *arch)
{
    m_mapArch = arch;
}

bool CGame::isMonsterType(const uint8_t typeID) const
{
    static constexpr std::array<uint8_t, 11> monsterTypes = {
        TYPE_MONSTER,
        TYPE_VAMPLANT,
        TYPE_DRONE,
        TYPE_ICECUBE,
        TYPE_BOULDER,
        TYPE_FIREBALL,
        TYPE_LIGHTNING_BOLT,
        TYPE_BARREL,
        TYPE_EGG,
        TYPE_MONSTERV3,
        TYPE_GHOST,
    };

    for (size_t i = 0; i < monsterTypes.size(); ++i)
        if (monsterTypes[i] == typeID)
            return true;
    return false;
}

/**
 * @brief Create a list of monster contained on the level
 *
 * @return true
 * @return false
 */
bool CGame::spawnMonsters()
{
    m_automators.clear();
    m_monsters.clear();
    m_bosses.clear();
    m_spawns.clear();
    for (int y = 0; y < m_map.height(); ++y)
    {
        for (int x = 0; x < m_map.width(); ++x)
        {
            uint8_t c = m_map.at(x, y);
            const TileDef &def = getTileDef(c);
            if (isMonsterType(def.type))
            {
                uint8_t attr = m_map.getAttr(x, y);
                CActor &actor = isPushable(def.type) ? m_monsters.emplace_back(CActor(x, y, def.type, JoyAim::AIM_NONE))
                                                     : m_monsters.emplace_back(CActor(x, y, def.type));
                actor.setAttr(attr);
                actor.setTileID(c); // identity detaches from the stamp (P0)
                // the cell keeps ground only: strip the stamp (matches the
                // m_pu=BLANK vacate the old move() produced on first step)
                m_map.set(x, y, TILES_BLANK);
            }
        }
    }

    std::vector<Pos> removed;
    for (const auto &[key, attr] : m_map.attrs())
    {
        const Pos &pos = CMap::toPos(key);
        if (RANGE(attr, ATTR_CRUSHER_MIN, ATTR_CRUSHER_MAX))
        {
            const JoyAim aim = attr < ATTR_CRUSHERH_MIN ? AIM_UP : AIM_LEFT;
            m_monsters.emplace_back(CActor(pos, attr, aim));
            // crusher identity travels with the actor now (P0), captured
            // from the authored cell before it is stripped to ground
            m_monsters.back().setTileID(m_map.at(pos.x, pos.y));
            m_map.set(pos.x, pos.y, TILES_BLANK);
            removed.emplace_back(pos);
        }
        else if (RANGE(attr, ATTR_BOSS_MIN, ATTR_BOSS_MAX))
        {
            const bossData_t *bossData = getBossData(attr);
            if (bossData)
            {
                CBoss boss(
                    static_cast<int16_t>(pos.x) * CBoss::BOSS_GRANULAR_FACTOR,
                    static_cast<int16_t>(pos.y) * CBoss::BOSS_GRANULAR_FACTOR,
                    bossData);
                LOGI("boss 0x%.2x speed=%d", attr, bossData->speed);
                m_bosses.emplace_back(std::move(boss));
            }
            else
            {
                LOGW("ignored spawn point for unhandled boss type: 0x%.2x", attr);
            }
            removed.emplace_back(pos);
        }
        else if (RANGE(attr, ATTR_AUTO_MIN, ATTR_AUTO_MAX))
        {
            // maintainer ruling 2026-12-12: a pressure pad cell keeps its
            // attr unstripped — the ATTR_AUTO value is the link key pairing
            // the pad with its flip-flop group; the pad scan below captures
            // the pad automator itself.
            bool padCell = false;
            for (size_t layerID = 0; layerID < m_map.layers().size(); ++layerID)
            {
                const CLayer *layer = m_map.getLayer(layerID);
                const uint16_t t = layer ? layer->at(pos.x, pos.y) : 0;
                if (t && (g_layerdata[t].flags & TILE_FLAG_PRESSURE_PAD))
                {
                    padCell = true;
                    break;
                }
            }
            if (padCell)
                continue;
            // skip main layer
            for (size_t layerID = 1; layerID < m_map.layers().size(); ++layerID)
            {
                const CLayer *layer = m_map.getLayer(layerID);
                if (!layer)
                    continue;
                const uint16_t tileID = layer->at(pos.x, pos.y);
                if (!tileID)
                    continue;
                const layerdata_t &ld = g_layerdata[tileID];
                if (ld.flags & TILE_FLAG_MANUAL)
                {
                    // find a tile that can be autmated
                    m_automators.push_back(
                        automator_t{.tileID = tileID,
                                    .x = pos.x,
                                    .y = pos.y,
                                    .layerID = (uint16_t)layerID,
                                    .ttl = ld.animeSpeed,
                                    .attr = attr,
                                    // flip-flop followers are born active:
                                    // they mirror their pad forever; plain
                                    // one-shots still wait for the touch
                                    .active = static_cast<uint8_t>((ld.flags & TILE_FLAG_FLIP_FLOP) ? 1 : 0),
                                    .is_reverse = (uint8_t)(ld.nextTile == 0 &&
                                                            ld.backTile != 0),
                                    .is_reverse_origin = (uint8_t)(ld.nextTile == 0 &&
                                                                   ld.backTile != 0)});
                    removed.emplace_back(pos);
                    break;
                }
            }
        }
    }

    for (const auto &pos : removed)
    {
        m_map.setAttr(pos.x, pos.y, 0);
    }

    // pressure pads: born-active automators whose step direction is
    // elected per advance from cell occupancy (CGame::spriteAt); no attr
    // trigger, so attr = 0 never matches the touch-activation band.
    // Unlike the attr gather this DOES scan the main layer (0): floor
    // buttons ride layer0 (maintainer asset ruling 2026-12-12).
    size_t pads = 0;
    for (size_t layerID = 0; layerID < m_map.layers().size(); ++layerID)
    {
        const CLayer *layer = m_map.getLayer(layerID);
        if (!layer)
            continue;
        for (int y = 0; y < m_map.height(); ++y)
        {
            for (int x = 0; x < m_map.width(); ++x)
            {
                const uint16_t tileID = layer->at(x, y);
                if (!tileID)
                    continue;
                const layerdata_t &ld = g_layerdata[tileID];
                if ((ld.flags & (TILE_FLAG_MANUAL | TILE_FLAG_PRESSURE_PAD)) !=
                    (TILE_FLAG_MANUAL | TILE_FLAG_PRESSURE_PAD))
                    continue;
                // the attr gather never captures or strips a pad cell, so
                // an ATTR_AUTO value here survives to boot and is stored on
                // the automator as the link key for its flip-flop group
                const uint8_t cellAttr = m_map.getAttr(static_cast<uint8_t>(x),
                                                       static_cast<uint8_t>(y));
                m_automators.push_back(automator_t{.tileID = tileID,
                                                   .x = static_cast<int16_t>(x),
                                                   .y = static_cast<int16_t>(y),
                                                   .layerID = static_cast<uint16_t>(layerID),
                                                   .ttl = ld.animeSpeed,
                                                   .attr = static_cast<uint16_t>(
                                                       RANGE(cellAttr, ATTR_AUTO_MIN,
                                                             ATTR_AUTO_MAX)
                                                           ? cellAttr
                                                           : 0),
                                                   .active = 1,
                                                   .is_reverse = 0,
                                                   .is_reverse_origin =
                                                       (uint8_t)(ld.nextTile == 0 &&
                                                                 ld.backTile != 0)});
                ++pads;
                // every chain tile must carry the flag or the pad degrades
                // to one-way stepping; hop-capped so cyclic assets can't hang
                for (int dir = 0; dir < 2; ++dir)
                {
                    uint16_t t = dir ? ld.backTile : ld.nextTile;
                    for (int hops = 0; t && hops < TOTAL_TILE_COUNT;
                         ++hops, t = dir ? g_layerdata[t].backTile : g_layerdata[t].nextTile)
                    {
                        if (!(g_layerdata[t].flags & TILE_FLAG_PRESSURE_PAD))
                        {
                            LOGW("pressure pad 0x%x: chain tile 0x%x missing flag",
                                 tileID, t);
                            break;
                        }
                    }
                }
            }
        }
    }
    if (!m_quiet)
        LOGI("%zu pressure pads found.", pads);

    // flip-flop followers are useless without a pad on the same attr slot
    for (const auto &a : m_automators)
    {
        if (!(g_layerdata[a.tileID].flags & TILE_FLAG_FLIP_FLOP))
            continue;
        const bool linked = std::any_of(m_automators.begin(), m_automators.end(),
                                        [&a](const automator_t &o) {
                                            return o.attr && o.attr == a.attr &&
                                                   (g_layerdata[o.tileID].flags &
                                                    TILE_FLAG_PRESSURE_PAD);
                                        });
        if (!linked)
            LOGW("flip-flop 0x%x at (%d,%d): no pad on attr 0x%.2x", a.tileID,
                 a.x, a.y, a.attr);
    }

    // create a map of all monsters
    rebuildMonsterGrid();

    if (!m_quiet)
    {
        LOGI("%zu actors found.", m_monsters.size());
        LOGI("%zu bosses found.", m_bosses.size());
        LOGI("%zu automators found.", m_automators.size());
    }
    return true;
}

/**
 * @brief Find MonsterId at given pos(x,y)
 *
 * @param x position X
 * @param y position Y
 * @return int actorID, INVALID if not found
 */
int CGame::findMonsterAt(const int x, const int y) const
{
    // first occupant of the D26 bucket; the grid still holds at most one
    // actor per cell (every move/spawn refusal enforces it), so this is
    // verdict-identical to the old single-index lookup.
    // Out-of-range coords are rejected before toKey: uint8 key packing
    // would alias them onto valid cells.
    if (!m_map.isValid(x, y))
        return INVALID;
    const auto *bucket = findMonstersAt(x, y);
    return (bucket && !bucket->empty()) ? bucket->front() : INVALID;
}

const std::vector<int> *CGame::findMonstersAt(const int x, const int y) const
{
    if (!m_map.isValid(x, y))
        return nullptr;
    auto it = m_monsterGrid.find(CMap::toKey(x, y));
    return it != m_monsterGrid.end() ? &it->second : nullptr;
}

bool CGame::spriteAt(const int x, const int y) const
{
    if (m_player.pos() == Pos{static_cast<int16_t>(x), static_cast<int16_t>(y)})
        return true;
    const auto *bucket = findMonstersAt(x, y);
    return bucket && !bucket->empty();
}

void CGame::removeFromGrid(const int x, const int y, const int monsterIndex)
{
    if (!m_map.isValid(x, y))
        return;
    auto it = m_monsterGrid.find(CMap::toKey(x, y));
    if (it == m_monsterGrid.end())
        return;
    auto &bucket = it->second;
    bucket.erase(std::remove(bucket.begin(), bucket.end(), monsterIndex), bucket.end());
    if (bucket.empty())
        m_monsterGrid.erase(it);
}

/**
 * @brief Manage player
 *
 * @param joystate
 * @return uint8_t
 */
uint8_t CGame::managePlayer(const uint8_t *joystate)
{
    auto const pu = m_player.getPU();
    const TileDef &def = getTileDef(pu);
    const auto &result = scanPos(m_player.pos(), JoyAim::AIM_NONE);
    const bool isWater = result.isWater || def.type == TYPE_SWAMP;
    if (result.isDeadly)
    {
        addHealth(AUTOKILL);
    }
    else if (isWater && m_gameStats->get(S_BOAT) == 0)
    {
        // apply health damage (no hit ring: wading has its own
        // splash/bubble cues)
        addHealth(def.health, /*silent=*/false, /*hitRing=*/false);
    }
    else if (pu == TILES_FLAME || def.type == TYPE_FIRE)
    {
        // apply health damage
        addHealth(def.health);
    }
    else if (result.isSticky)
    {
        return AIM_NONE;
    }

    const JoyAim aims[] = {AIM_UP, AIM_DOWN, AIM_LEFT, AIM_RIGHT};
    for (const JoyAim &aim : aims)
    {
        if (joystate[aim] && move(aim))
        {
            return aim;
        }
    }
    return AIM_NONE;
}

/**
 * @brief Alter the position to reflect a move in a given direct
 *
 * @param p original positon
 * @param aim direct UP,DOWN,LEFT or RIGHT
 * @return Pos new position
 */
Pos CGame::translate(const Pos &p, const int aim)
{
    Pos t = p;

    switch (aim)
    {
    case AIM_UP:
        if (t.y > 0)
        {
            --t.y;
        }
        break;
    case AIM_DOWN:
        if (t.y < m_map.height() - 1)
        {
            ++t.y;
        }
        break;
    case AIM_LEFT:
        if (t.x > 0)
        {
            --t.x;
        }
        break;
    case AIM_RIGHT:
        if (t.x < m_map.width() - 1)
        {
            ++t.x;
        }
    }

    return t;
}

/**
 * @brief checks if the player has a given key
 *
 * @param c tileID
 * @return true
 * @return false
 */
bool CGame::hasKey(const uint8_t c)
{
    for (uint32_t i = 0; i < MAX_KEYS; ++i)
    {
        if (m_keys.tiles[i] == c)
        {
            return true;
        }
    }
    return false;
}

/**
 * @brief add key to player inventory
 *
 * @param c tileID
 */
void CGame::addKey(const uint8_t c)
{
    for (uint32_t i = 0; i < MAX_KEYS; ++i)
    {
        if (m_keys.tiles[i] == c)
        {
            return;
        }
        if (m_keys.tiles[i] == '\0')
        {
            m_keys.tiles[i] = c;
            m_keys.indicators[i] = MAX_KEY_STATE;
            return;
        }
    }
    LOGW("key inventory full, dropping key '%c'", c);
}

/**
 * @brief Current diamond count on map
 *
 * @return int
 */
int CGame::goalCount() const
{
    return m_diamonds;
}

/**
 * @brief clear all instance of a given attribute on the map
 *        allows for secret passages
 *
 * @param attr
 * @return int
 */
int CGame::clearAttr(const uint8_t attr)
{
    std::vector<uint16_t> keys;
    int count = 0;
    for (const auto &[key, tileAttr] : m_map.attrs())
    {
        if (tileAttr == attr)
            keys.emplace_back(key);
    }

    for (const auto &key : keys)
    {
        const Pos pos = CMap::toPos(key);
        const uint8_t x = pos.x;
        const uint8_t y = pos.y;
        ++count;
        const uint8_t tile = m_map.at(x, y);
        const TileDef &def = getTileDef(tile);
        if (def.type == TYPE_DIAMOND)
        {
            --m_diamonds;
            checkClosure();
        }
        m_map.set(x, y, TILES_BLANK);
        m_map.setAttr(x, y, 0);
        // B1: distance-staggered sparkle ripple out from the player
        // instead of a simultaneous pop on every cleared cell
        const int dx = static_cast<int>(x) - static_cast<int>(m_player.x());
        const int dy = static_cast<int>(y) - static_cast<int>(m_player.y());
        scheduleFx(FX_SFX_SPARKLE, x, y, std::min((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy), 6) / 2);
    }
    return count;
}

/**
 * @brief Add health to player
 *
 * @param hp negative value will be deducted. total hp will be constrained.
 * @param silent skip the hurt sound (poison drains, see decTimers)
 * @param ignoreShield skip the S_SHIELD mitigation (poison drains, spec P8)
 * @return true if the damage landed (past the closure/god-mode/i-frame gate)
 */
bool CGame::addHealth(const int hp, const bool silent, const bool hitRing, const bool ignoreShield)
{
    if (isClosure())
        return false;
    const int hurtStage = m_gameStats->get(S_PLAYER_HURT); // provides invincibility frames
    const auto skill = m_gameStats->get(S_SKILL);
    if (hp > 0)
    {
        const int hpToken = hp / (1 + 1 * skill);
        m_health = std::min(m_health + hpToken, maxHealth());
    }
    else if (hp < 0 &&
             !m_gameStats->get(S_GOD_MODE_TIMER) &&
             hurtStage == HurtNone)
    {
        // shields mitigate normal hits only; poison bypasses them (spec P8)
        const int shields = ignoreShield ? 0
                                         : std::min(m_gameStats->get(S_SHIELD),
                                                    static_cast<int>(getValStore(ID_MAX_SHIELDS)));
        // integer math: a float factor truncated with (int) cast the factor
        // itself to 0 for 1 or 2 shields, which made shields total immunity
        const int maxFactor = std::max(static_cast<int>(getValStore(ID_MAX_FACTOR)),
                                       static_cast<int>(getValStore(ID_MAX_SHIELDS)) + 1);
        const int hpToken = hp * (maxFactor - shields) * (1 + skill) / maxFactor;
        m_health = std::max(m_health + hpToken, 0);
        // A frozen player's i-frame latch is parked too: advancePlayerPhase
        // skips its hurt-stage bookkeeping while isFrozen(), so without this
        // the stage stays HurtNone and every overlapping hit (boss hitbox,
        // monster contact, ICE_SPIKE follow-ups) lands unchecked until thaw.
        // Latch here: stage advance resumes at thaw, so one freeze instance
        // costs exactly one landed hit.
        if (isFrozen())
            m_gameStats->set(S_PLAYER_HURT, HurtStart);
        if (!silent)
        {
            playSound(SOUND_OUCHFAST);
            // feedback cues: impact ring on every landed hit (monster
            // contact, trap, crusher, fire) — same HurtNone gate as the
            // ouch, so once per i-frame window, no new ids. Water/swamp
            // hits opt out: they already own splash/bubble cues.
            if (hitRing)
                spawnFx(FX_IMPACT_RING, m_player.x(), m_player.y());
        }
        checkClosure();
        return true;
    }
    checkClosure();
    return false;
}

/**
 * @brief Add poison damage to the player's drain pool
 *
 * The pool is drained POISON_DRAIN HP every POISON_INTERVAL ticks
 * (see decTimers). Re-application stacks onto the remaining pool.
 *
 * @param amount HP of poison damage to queue
 */
void CGame::addPoison(const int amount)
{
    if (amount <= 0)
        return;
    m_gameStats->get(S_POISON) += amount;
    if (!m_gameStats->get(S_POISON_NEXT))
        m_gameStats->set(S_POISON_NEXT, getValStore(ID_POISON_INTERVAL));
    m_events.emplace_back(EVENT_POISON);
}

bool CGame::isLevelCompleted() const
{
    // check state of all bosses (if isGoal)
    for (const auto &boss : m_bosses)
    {
        if (boss.isGoal() && !boss.isDone())
            return false;
    }
    return !m_diamonds; // check goal count
}

/**
 * @brief Check if level closure conditions are meet
 *
 */
void CGame::checkClosure()
{
    bool doClosure = false;
    if (!isClosure() && !m_health) // player died
    {
        doClosure = true;
    }
    else if (!isClosure() && isLevelCompleted()) // !m_diamonds
    {
        const uint16_t exitKey = m_map.states().getU(POS_EXIT);
        if (exitKey != 0)
        {
            // Exit Notification Message -- maintainer ruling 2026-11-18:
            // announce once per level (checkClosure re-runs on every hit)
            if (!m_exitAnnounced)
            {
                m_events.emplace_back(EVENT_EXIT_OPENED);
                m_exitAnnounced = true;
            }
            const bool revealExit = m_gameStats->get(S_REVEAL_EXIT) != 0;
            const Pos exitPos = CMap::toPos(exitKey);
            if (!revealExit)
            {
                m_map.set(exitPos.x, exitPos.y, TILES_DOORS_LEAF);
                m_gameStats->set(S_REVEAL_EXIT, 1);
                playSound(SOUND_BELLS1);
            }
            doClosure = m_player.pos() == exitPos;
        }
        else
        {
            doClosure = true;
        }
    }
    else if (!isClosure() && m_gameStats->get(S_CHUTE) != 0)
    {
        // fallen down a chute
        // save player position
        m_chuteTarget = m_player.pos();
        doClosure = true;
    }

    if (doClosure)
    {
        if (m_health)
            playSound(SOUND_EXIT);
        else
            playSound(SOUND_DEATH);
        m_gameStats->set(S_CLOSURE, 1);
        m_gameStats->set(S_CLOSURE_TIMER, getValStore(ID_CLOSURE_TIMER));
    }
}

/**
 * @brief Set Game mode
 *
 * @param mode
 *        possible values: MODE_LEVEL_INTRO, MODE_PLAY, MODE_GAME_OVER etc.
 */
void CGame::setMode(const GameMode mode)
{
    LOGI("set game mode: %d", mode);
    m_mode = mode;
}

/**
 * @brief return game mode
 *
 * @return int
 *         possible values: MODE_LEVEL_INTRO, MODE_PLAY, MODE_GAME_OVER etc.
 */
CGame::GameMode CGame::mode() const
{
    return m_mode;
}

/**
 * @brief check if the player hp is 0
 *
 * @return true
 * @return false
 */
bool CGame::isPlayerDead()
{
    return m_health == 0;
}

/**
 * @brief Reduce Player Life Count by 1
 *
 */
void CGame::killPlayer()
{
    m_lives = m_lives ? m_lives - 1 : 0;
}

/**
 * @brief Return true if lives is set to 0
 *
 * @return true
 * @return false
 */
bool CGame::isGameOver() const
{
    return m_lives == 0;
}

/**
 * @brief returns the score
 *
 * @return int
 */
int CGame::score() const
{
    return m_score;
}

/**
 * @brief Returns player live count
 *
 * @return int
 */
int CGame::lives() const
{
    return m_lives;
}

/**
 * @brief return player hp count
 *
 * @return int
 */
int CGame::health() const
{
    return m_health;
}

/**
 * @brief return player list of keys
 *
 * @return userKeys_t& tileID for each key
 */
CGame::userKeys_t &CGame::keys()
{
    return m_keys;
}

/**
 * @brief add points to score. automatically add bonus lives
 *
 * @param points
 */
void CGame::addPoints(const int points)
{
    m_score += points;
    if (m_score >= m_nextLife)
    {
        m_nextLife += calcScoreLife();
        addLife();
    }
}

/**
 * @brief add a new life to the player
 *
 */
void CGame::addLife()
{
    m_lives = std::min(m_lives + 1, static_cast<int>(getValStore(ID_MAX_LIVES)));
    playSound(SOUND_POWERUP);
}

/**
 * @brief Is player in God Mode
 *
 * @return true
 * @return false
 */
bool CGame::isGodMode() const
{
    return m_gameStats->get(S_GOD_MODE_TIMER) != 0;
}

/**
 * @brief Current player speed
 *
 * @return time slice
 */

int CGame::playerSpeed() const
{
    return m_gameStats->get(S_EXTRA_SPEED_TIMER) ? static_cast<int>(getValStore(ID_FAST_PLAYER_SPEED))
                                                 : static_cast<int>(getValStore(ID_DEFAULT_PLAYER_SPEED));
}

/**
 * @brief Player has ExtraSpeed?
 *
 * @return true
 * @return false
 */
bool CGame::hasExtraSpeed() const
{
    return m_gameStats->get(S_EXTRA_SPEED_TIMER) != 0;
}

/**
 * @brief  get monster list
 *
 * @param monsters list of monsters
 * @param count count of monsters
 */
std::vector<CActor> &CGame::getMonsters()
{
    return m_monsters;
}

std::vector<CBoss> &CGame::getBosses()
{
    return m_bosses;
}

/**
 * @brief get a specific Monster
 *
 * @param i index
 * @return CActor&
 */
CActor &CGame::getMonster(int i)
{
    return m_monsters[i];
}

bool CGame::countWithinBudget(uint32_t count, long remainingBytes, uint32_t minRecordBytes)
{
    // Corrupt save counts must be rejected, not turned into an allocation
    // storm: every declared record has to consume at least
    // minRecordBytes of the remaining stream.
    return remainingBytes >= 0 &&
           static_cast<uint64_t>(count) * minRecordBytes <= static_cast<uint64_t>(remainingBytes);
}

bool CGame::validateSignature(const char *signature, const uint32_t version)
{
    if (memcmp(signature, GAME_SIGNATURE, sizeof(GAME_SIGNATURE)) != 0)
    {
        char tmp[sizeof(GAME_SIGNATURE) + 1];
        memcpy(tmp, signature, sizeof(GAME_SIGNATURE));
        tmp[sizeof(GAME_SIGNATURE)] = '\0';

        char gameSig[sizeof(GAME_SIGNATURE) + 1];
        memcpy(gameSig, GAME_SIGNATURE, sizeof(GAME_SIGNATURE));
        gameSig[sizeof(GAME_SIGNATURE)] = '\0';

        LOGW("savefile signature mismatch: `%s` -- expecting `%s`", tmp, gameSig);
        return false;
    }
    if (version != ENGINE_VERSION)
    {
        LOGW("savegame version mismatched: 0x%.8x -- expecting 0x%.8x", version, ENGINE_VERSION);
        return false;
    }
    return true;
}

/**
 * @brief Deserializes the game state from disk
 *
 * @param sfile file handle
 * @return true
 * @return false
 */
bool CGame::read(IFile &sfile)
{
    auto readfile = [&sfile](auto ptr, auto size) {
        return sfile.read(ptr, size) == 1;
    };

    // NOTE (audit 2026-11-18): the _R/_W raw-POD reads below make the save
    // format little-endian- and sizeof-dependent by design; cross-platform
    // saves would need the ISerial per-field helpers instead.
    // check signature/version
    uint32_t signature = 0;
    _R(&signature, sizeof(signature));
    uint32_t version = 0;
    _R(&version, sizeof(version));
    if (!validateSignature(reinterpret_cast<char *>(&signature), version))
        return false;

    // ptr
    uint32_t indexPtr = 0;
    _R(&indexPtr, sizeof(indexPtr));

    // general information
    _R(&m_lives, sizeof(m_lives));
    _R(&m_health, sizeof(m_health));
    _R(&m_level, sizeof(m_level));
    // BUG-C7: a corrupt save must not smuggle an out-of-range level past the
    // loadLevel gate. Validated whenever an archive is loaded (headless runs
    // without one rely on the loadLevel check instead).
    if (m_mapArch != nullptr && (m_level < 0 || m_level >= static_cast<int>(m_mapArch->size())))
    {
        LOGE("save refers to level %d outside the loaded archive", m_level);
        return false;
    }
    _R(&m_nextLife, sizeof(m_nextLife));
    _R(&m_diamonds, sizeof(m_diamonds));
    _R(m_keys.tiles, sizeof(m_keys.tiles));
    clearKeyIndicators();
    _R(&m_score, sizeof(m_score));
    if (!m_player.read(sfile))
    {
        LOGE("failed to read player object");
        return false;
    };
    if (!m_gameStats->read(sfile))
    {
        LOGE("failed to read gamestats");
        return false;
    };
    // BUG-H18: chute landing position (S_CHUTE flag itself is in gameStats)
    if (!m_chuteTarget.read(sfile))
    {
        LOGE("failed to read chute target");
        return false;
    }

    // reading map
    CMap &map = getMap();
    if (!map.read(sfile))
    {
        LOGE("failed to read map");
        return false;
    }
    sanitiseMapTiles();

    // monsters
    uint32_t actorCount = 0;
    _R(&actorCount, sizeof(uint32_t));
    if (!countWithinBudget(actorCount, sfile.getSize() - sfile.tell(), MIN_ACTOR_RECORD))
    {
        LOGE("save declares %u monsters over %ld remaining bytes; rejected",
             actorCount, sfile.getSize() - sfile.tell());
        return false;
    }
    m_monsters.clear();
    m_monsters.resize(actorCount);
    for (size_t i = 0; i < actorCount; ++i)
    {
        if (!m_monsters[i].read(sfile))
        {
            LOGE("failed to read actor %lu of %u", i, actorCount);
            return false;
        }
    }
    rebuildMonsterGrid();

    // bosses
    uint32_t bossCount = 0;
    _R(&bossCount, sizeof(uint32_t));
    if (!countWithinBudget(bossCount, sfile.getSize() - sfile.tell(), MIN_BOSS_RECORD))
    {
        LOGE("save declares %u bosses over %ld remaining bytes; rejected",
             bossCount, sfile.getSize() - sfile.tell());
        return false;
    }
    m_bosses.clear();
    m_bosses.resize(bossCount);
    for (size_t i = 0; i < bossCount; ++i)
    {
        if (!m_bosses[i].read(sfile))
        {
            LOGE("failed to read boss %lu of %u", i, bossCount);
            return false;
        }
    }

    // used items
    m_usedItems.clear();
    uint32_t usedItemCount = 0;
    _R(&usedItemCount, sizeof(uint32_t));
    for (uint32_t i = 0; i < usedItemCount; ++i)
    {
        Pos pos;
        if (!pos.read(sfile))
        {
            LOGE("failed to read used item %u of %u", i, usedItemCount);
            return false;
        }
        m_usedItems.emplace_back(pos);
    }

    // the classic sfx save section was retired with the sfx_t dialect
    // (C6/P4): the ported hosts live in the fx list below.

    // load fx (not duplicated)
    m_fx.clear();
    uint16_t fxCount = 0;
    _R(&fxCount, sizeof(fxCount));
    for (uint16_t i = 0; i < fxCount; ++i)
    {
        fx_t fx;
        _R(&fx, sizeof(fx));
        m_fx.emplace_back(std::move(fx));
    }

    // pending strikes/tells (boss-phases plan M2): mid-cast telegraphs
    // survive save/load; a dead or bogus entry is dropped, not fatal
    m_pendingFx.clear();
    uint16_t pendingCount = 0;
    _R(&pendingCount, sizeof(pendingCount));
    if (!countWithinBudget(pendingCount, sfile.getSize() - sfile.tell(), 11))
    {
        LOGE("save declares %u pending fx over %ld remaining bytes; rejected",
             pendingCount, sfile.getSize() - sfile.tell());
        return false;
    }
    for (uint16_t i = 0; i < pendingCount; ++i)
    {
        pendingFx_t p;
        _R(&p.effectId, sizeof(p.effectId));
        _R(&p.tileX, sizeof(p.tileX));
        _R(&p.tileY, sizeof(p.tileY));
        _R(&p.ticks, sizeof(p.ticks));
        _R(&p.glowColor, sizeof(p.glowColor));
        _R(&p.glowCaster, sizeof(p.glowCaster));
        if (p.ticks <= 0)
            continue; // tickFx counts down before testing; 0 never expires
        if (p.effectId == TELEPORT_TELL)
        {
            // AI sentinel: fires by boss-list index; a caster the save
            // no longer carries means nothing to teleport -- drop it
            if (p.glowCaster < 0 || p.glowCaster >= static_cast<int16_t>(m_bosses.size()))
                continue;
            // M4b addendum: a locked silhouette destination off the (just
            // restored) map is stale; rewind to the tell phase so the
            // destination re-rolls at lock time
            if (p.tileX >= 0 && !map.isValid(p.tileX, p.tileY))
                p.tileX = p.tileY = -1;
        }
        else if (p.glowCaster < -1 || p.glowCaster >= static_cast<int16_t>(m_bosses.size()))
            p.glowCaster = -1; // caster must survive with the boss list above
        m_pendingFx.push_back(p);
    }

    // told-lunge due ticks (boss-phases plan M2), indexed like m_bosses
    m_bossLungeDue.clear();
    uint16_t lungeCount = 0;
    _R(&lungeCount, sizeof(lungeCount));
    if (!countWithinBudget(lungeCount, sfile.getSize() - sfile.tell(), 4))
    {
        LOGE("save declares %u lunge slots over %ld remaining bytes; rejected",
             lungeCount, sfile.getSize() - sfile.tell());
        return false;
    }
    m_bossLungeDue.resize(lungeCount, 0);
    for (uint16_t i = 0; i < lungeCount; ++i)
        _R(&m_bossLungeDue[i], sizeof(uint32_t));

    // clear events
    clearEvents();
    // the exit-announce flag is not serialized; on restore the level state
    // comes from the savegame, so the once-per-level gate must restart
    m_exitAnnounced = false;

    // read animation state
    if (!m_animator->read(sfile))
    {
        LOGE("Failed to read animator state");
        return false;
    }

    // read spawns
    if (!readVector(OBJECT_NAME(m_spawns), m_spawns, sfile))
    {
        LOGE("failed to read spawns");
    }

    return true;
}

/**
 * @brief Serializes the game state from disk
 *
 * @param sfile file handle
 * @return true
 * @return false
 */

bool CGame::write(IFile &tfile)
{
    auto writefile = [&tfile](auto ptr, auto size) {
        return tfile.write(ptr, size) == 1;
    };

    // writing signature/version
    _W(&GAME_SIGNATURE, sizeof(GAME_SIGNATURE));
    uint32_t version = ENGINE_VERSION;
    _W(&version, sizeof(version));

    // ptr
    uint32_t indexPtr = 0;
    _W(&indexPtr, sizeof(indexPtr));

    // write general information
    _W(&m_lives, sizeof(m_lives));
    _W(&m_health, sizeof(m_health));
    _W(&m_level, sizeof(m_level));
    _W(&m_nextLife, sizeof(m_nextLife));
    _W(&m_diamonds, sizeof(m_diamonds));
    _W(m_keys.tiles, sizeof(m_keys.tiles));
    _W(&m_score, sizeof(m_score));
    if (!m_player.write(tfile))
    {
        LOGE("failed write player object");
        return false;
    }
    if (!m_gameStats->write(tfile))
    {
        LOGE("failed write gameStats");
        return false;
    }
    // mirror of read(): chute landing position
    if (!m_chuteTarget.write(tfile))
    {
        LOGE("failed write chute target");
        return false;
    }

    // saving map
    CMap &map = getMap();
    if (!map.write(tfile))
    {
        LOGE("failed to write map");
        return false;
    }

    // monsters
    const uint32_t actorCount = static_cast<uint32_t>(m_monsters.size());
    _W(&actorCount, sizeof(uint32_t));
    for (size_t i = 0; i < m_monsters.size(); ++i)
    {
        if (!m_monsters[i].write(tfile))
        {
            LOGE("failed to write actor %lu of %u", i, actorCount);
            return false;
        }
    }

    // bosses
    const uint32_t bossCount = static_cast<uint32_t>(m_bosses.size());
    _W(&bossCount, sizeof(uint32_t));
    for (size_t i = 0; i < m_bosses.size(); ++i)
    {
        if (!m_bosses[i].write(tfile))
        {
            LOGE("failed to write boss %lu of %u", i, bossCount);
            return false;
        }
    }

    // used items
    const uint32_t usedItemCount = static_cast<uint32_t>(m_usedItems.size());
    _W(&usedItemCount, sizeof(uint32_t));
    for (const Pos &pos : m_usedItems)
        pos.write(tfile);

    // save fx (not duplicated)
    if (m_fx.size() > UINT16_MAX)
        LOGW("fx list of %zu exceeds uint16 save field; truncating", m_fx.size());
    const uint16_t fxCount = static_cast<uint16_t>(m_fx.size());
    _W(&fxCount, sizeof(fxCount));
    for (const auto &fx : m_fx)
        _W(&fx, sizeof(fx));

    // pending strikes/tells + lunge due ticks (boss-phases plan M2):
    // field-by-field (no struct padding on the wire)
    const uint16_t pendingCount = static_cast<uint16_t>(m_pendingFx.size());
    _W(&pendingCount, sizeof(pendingCount));
    for (const auto &p : m_pendingFx)
    {
        _W(&p.effectId, sizeof(p.effectId));
        _W(&p.tileX, sizeof(p.tileX));
        _W(&p.tileY, sizeof(p.tileY));
        _W(&p.ticks, sizeof(p.ticks));
        _W(&p.glowColor, sizeof(p.glowColor));
        _W(&p.glowCaster, sizeof(p.glowCaster));
    }
    const uint16_t lungeCount = static_cast<uint16_t>(m_bossLungeDue.size());
    _W(&lungeCount, sizeof(lungeCount));
    for (const uint32_t due : m_bossLungeDue)
        _W(&due, sizeof(due));

    // save animation state
    if (!m_animator->write(tfile))
        return false;

    // write spawns
    if (!writeVector(OBJECT_NAME(m_spawns), m_spawns, tfile))
    {
        LOGE("failed to write spawns");
    }

    return true;
}

/**
 * @brief set lives count for the player
 *
 * @param lives
 */
void CGame::setLives(int lives)
{
    m_lives = lives;
}

/**
 * @brief play a given sounds
 *
 * @param id must be SOUND_XXXX value
 */
void CGame::playSound(const int id) const
{
    if (id != SOUND_NONE && m_sound != nullptr)
    {
        m_sound->play(id);
    }
}

/**
 * @brief Play the sound for a given tileID
 *
 * @param tileID
 */
void CGame::playTileSound(int tileID) const
{
    // feedback cues: FLAG_TREASURE pickups (scrolls, potions, stars,
    // heart) default to SOUND_BONUS — the orphan bonus id finally owns
    // an event; explicit mappings below override the default
    const TileDef &def = getTileDef(tileID);
    int snd = (def.flags & FLAG_TREASURE) ? SOUND_BONUS : SOUND_NONE;
    if (tileID == TILES_CHEST || tileID == TILES_AMULET1)
    {
        snd = SOUND_COIN1;
    }
    else if (isFruit(tileID))
    {
        snd = SOUND_GRUUP;
    }
    else if (tileID == TILES_DIAMOND)
    {
        snd = SOUND_GOLD3;
    }
    playSound(snd);
}

/**
 * @brief attach a ISound Interface for the pupose of playing sounds
 *
 * @param s
 */
void CGame::attach(const std::shared_ptr<ISound> &s)
{
    m_sound = s;
}

/**
 * @brief  return current skill Level
 *
 * @return uint8_t SKILL_EASY, SKILL_NORMAL or SKILL_HARD
 */
uint8_t CGame::skill() const
{
    return m_gameStats->get(S_SKILL);
}

/**
 * @brief set skill level
 *
 * @param v SKILL_EASY, SKILL_NORMAL or SKILL_HARD
 */
void CGame::setSkill(const uint8_t v)
{
    m_gameStats->set(S_SKILL, v);
    m_nextLife = calcScoreLife();
}

/**
 * @brief calculate the next score threshold for a bonus life
 *
 * @return int
 */
int CGame::calcScoreLife() const
{
    const auto skill = m_gameStats->get(S_SKILL);
    return getValStore(ID_SCORE_LIFE) * (1 + skill);
}

/**
 * @brief return map count
 *
 * @return int
 */
int CGame::size() const
{
    return m_mapArch ? m_mapArch->size() : 0;
}

/**
 * @brief get text for the selected hint
 *
 * @return const char*
 */
const char *CGame::getHintText()
{
    // clamp at use: m_introHint is randomized in loadLevel() against the
    // then-current hint count
    return m_hints.empty() ? "" : m_hints[m_introHint % m_hints.size()].c_str();
}

/**
 * @brief parse text lines into hint strings
 *
 * @param data
 */
void CGame::parseHints(const char *data)
{
    m_hints.clear();
    if (!data) // maintainer ruling 2026-11-18: empty file gives data() == nullptr
        return;
    const auto lines = split(std::string(data), '\n');
    for (const auto &line : lines)
    {
        if (!line.empty())
            m_hints.emplace_back(line);
    }
}

/**
 * @brief  get first eventID
 *
 * @return int
 */
int CGame::getEvent()
{
    int event = EVENT_NONE;
    if (!m_events.empty())
    {
        event = m_events.front();
        m_events.erase(m_events.begin());
    }
    return event;
}

/**
 * @brief is this tile a fruit?
 *
 * @param tileID
 * @return true
 * @return false
 */
bool CGame::isFruit(const uint8_t tileID)
{
    return getTileDef(tileID).flags & FLAG_FRUIT;
}

/**
 * @brief is this tile a treasure
 *
 * @param tileID
 * @return true
 * @return false
 */
bool CGame::isBonusItem(const uint8_t tileID)
{
    return getTileDef(tileID).flags & FLAG_TREASURE;
}

/**
 * @brief current sugar count
 *
 * @return int
 */
int CGame::sugar() const
{
    return m_gameStats->get(S_SUGAR);
}

/**
 * @brief get a mapReport for the current map
 *
 * @return MapReport
 */
MapReport CGame::currentMapReport()
{
    return generateMapReport(m_map);
}

/**
 * @brief Generate a statistical report for the map
 *
 * @param report
 */

MapReport CGame::generateMapReport(CMap &map)
{
    MapReport report;
    std::unordered_map<uint8_t, int> tiles;
    for (int y = 0; y < map.height(); ++y)
    {
        for (int x = 0; x < map.width(); ++x)
        {
            const auto &tile = map.at(x, y);
            tiles[tile] += 1;
        }
    }

    std::unordered_map<uint8_t, int> secrets;
    const attrMap_t &attrs = map.attrs();
    for (const auto &[k, v] : attrs)
    {
        if (RANGE(v, SECRET_ATTR_MIN, SECRET_ATTR_MAX))
            ++secrets[v];
    }
    report.bonuses = 0;
    report.fruits = 0;
    report.secrets = secrets.size();
    for (const auto [tile, count] : tiles)
    {
        const TileDef &def = getTileDef(tile);
        if (def.type != TYPE_PICKUP)
            continue;
        if (isFruit(tile))
            report.fruits += count;
        if (isBonusItem(tile))
            report.bonuses += count;
    }
    return report;
}

/**
 * @brief Get extended fx list
 *
 * @return std::vector<fx_t>&
 */
std::vector<fx_t> &CGame::getFx()
{
    return m_fx;
}

/**
 * @brief Spawn an extended fx at tile coords (spec S1): converts to world
 * pixels using the table entry's FxAlign anchor mode and records the origin
 * point ox/oy.
 *
 * @return instance index, or -1 for an unknown effectID
 */
int CGame::spawnFx(const int effectID, const int tileX, const int tileY)
{
    const fxData_t *def = fxDataAt(effectID);
    if (!def)
        return -1;
    // FX_ALIGN_BOTTOM: centered horizontally, frame bottom flush with the tile bottom
    const int anchorY = def->align == FX_ALIGN_BOTTOM
                            ? (tileY + 1) * FX_TILE_SIZE - def->h / 2
                            : tileY * FX_TILE_SIZE + FX_TILE_SIZE / 2;
    m_fx.emplace_back(fx_t{
        .x = static_cast<int16_t>(tileX * FX_TILE_SIZE + FX_TILE_SIZE / 2),
        .y = static_cast<int16_t>(anchorY),
        .ox = static_cast<int16_t>(tileX),
        .oy = static_cast<int16_t>(tileY),
        .effectID = static_cast<int16_t>(effectID),
        .timer = 0});
    return static_cast<int>(m_fx.size()) - 1;
}

/**
 * @brief Spawn an extended fx at world pixels (spec S1): origin not
 * available, ox = oy = -1.
 *
 * @return instance index, or -1 for an unknown effectID
 */
void CGame::scheduleFx(const int effectID, const int tileX, const int tileY, const int ticks,
                       const uint8_t telegraphColor, const int glowCaster)
{
    if (!fxDataAt(effectID) || ticks <= 0)
        return;
    m_pendingFx.push_back(pendingFx_t{static_cast<int16_t>(effectID),
                                      static_cast<int16_t>(tileX),
                                      static_cast<int16_t>(tileY),
                                      static_cast<int16_t>(ticks),
                                      telegraphColor,
                                      static_cast<int16_t>(glowCaster)});
}

void CGame::scheduleTell(const int tileX, const int tileY, const int ticks,
                         const uint8_t telegraphColor, const int glowCaster)
{
    if (ticks <= 0 || (tileX < 0 && glowCaster < 0))
        return; // nothing to tell: no tile and no caster
    m_pendingFx.push_back(pendingFx_t{-1,
                                      static_cast<int16_t>(tileX),
                                      static_cast<int16_t>(tileY),
                                      static_cast<int16_t>(ticks),
                                      telegraphColor,
                                      static_cast<int16_t>(glowCaster)});
}

int CGame::spawnFxPx(const int effectID, const int px, const int py)
{
    if (!fxDataAt(effectID))
        return -1;
    m_fx.emplace_back(fx_t{
        .x = static_cast<int16_t>(px),
        .y = static_cast<int16_t>(py),
        .ox = -1,
        .oy = -1,
        .effectID = static_cast<int16_t>(effectID),
        .timer = 0});
    return static_cast<int>(m_fx.size()) - 1;
}

/**
 * @brief Advance fx timers and end expired instances (spec I1), firing the
 * table entry's onEnd before erase. Called every gameplay tick.
 *
 */
void CGame::tickFx()
{
    // pending strikes: count down, spawn the fx on expiry (hint ends, fx runs)
    for (size_t i = 0; i < m_pendingFx.size();)
    {
        if (m_pendingFx[i].ticks > 0)
            --m_pendingFx[i].ticks;
        if (m_pendingFx[i].ticks > 0)
        {
            ++i;
            continue;
        }
        if (m_pendingFx[i].effectId == TELEPORT_TELL)
        {
            ++i; // expired AI sentinel: manageBosses fires it (tick-seeded rng)
            continue;
        }
        if (m_pendingFx[i].effectId >= 0)
        {
            const int fid = m_pendingFx[i].effectId;
            const int fx_tx = m_pendingFx[i].tileX;
            const int fx_ty = m_pendingFx[i].tileY;
            spawnFx(fid, fx_tx, fx_ty);
            // plan M5: a landing fire column burns the monsters and bosses
            // standing on its tile (player damage rides the fx hitbox pass)
            if (fid == FX_FIRE_COLUMN)
                burnTile(Pos{static_cast<int16_t>(fx_tx), static_cast<int16_t>(fx_ty)});
            // actor freeze mechanic M1: a landing ice column freezes the mob
            // on its tile (the skill's freeze_on_hit still freezes only the
            // player)
            else if (fid == FX_ICE_SPIKES)
                freezeTile(Pos{static_cast<int16_t>(fx_tx), static_cast<int16_t>(fx_ty)});
        }
        m_pendingFx.erase(m_pendingFx.begin() + static_cast<ptrdiff_t>(i));
    }
    // Index-based iteration: addHealth (skill hitboxes below) and onEnd
    // callbacks can spawnFx() into m_fx; emplace_back would invalidate
    // iterators (same hazard as spawnBullet into m_monsters, game_ai.cpp)
    for (size_t i = 0; i < m_fx.size(); ++i)
    {
        const fxData_t *def = fxDataAt(m_fx[i].effectID);
        if (!def)
        {
            // dangling effectID (table shrank since save): end at once
            m_fx.erase(m_fx.begin() + static_cast<ptrdiff_t>(i));
            --i;
            continue;
        }
        m_fx[i].timer++;
        // skill hitbox damage (plan fx-boss-skills §4): the current frame's
        // boxes placed at the fx anchor; overlap registers addHealth, whose
        // invincibility window throttles repeat hits
        if (const bossSkillDef_t *skill = skillForFx(m_fx[i].effectID))
        {
            const fx_layer_t &layer = def->front.count ? def->front : def->back;
            const uint16_t frameID = fxFrameIndex(m_fx[i], *def, layer);
            const Pos ppos = m_player.pos();
            const int px1 = ppos.x * FX_TILE_SIZE;
            const int py1 = ppos.y * FX_TILE_SIZE;
            const int px2 = px1 + FX_TILE_SIZE;
            const int py2 = py1 + FX_TILE_SIZE;
            for (const sprite_hitbox_t &frame : skill->frames)
            {
                if (frame.spriteID != static_cast<int>(frameID))
                    continue;
                for (int b = 0; b < frame.count; ++b)
                {
                    const hitbox_t &box = frame.hitboxes[b];
                    const int bx1 = m_fx[i].x + box.x;
                    const int by1 = m_fx[i].y + box.y;
                    if (bx1 < px2 && bx1 + box.width > px1 &&
                        by1 < py2 && by1 + box.height > py1)
                    {
                        if (skill->damage)
                            addHealth(-skill->damage);
                        // landing hit only: the ICE_SPIKE strike runs the freeze
                        // trap mechanic and nothing else (dodged strikes never
                        // freeze). isFrozen() is the repeat throttle: the boxes
                        // overlap for the rest of the run
                        if (skill->freeze_on_hit && !isFrozen())
                            freezePlayer();
                        break;
                    }
                }
                break;
            }
        }
        bool ended = false;
        if (def->flags & FX_REPEATABLE)
            ended = m_fx[i].timer >= def->ttl;
        else
        {
            const uint16_t frames = std::max(def->back.count, def->front.count);
            ended = m_fx[i].timer >= static_cast<uint32_t>(frames) * def->speed;
        }
        if (ended)
        {
            if (def->onEnd)
                def->onEnd(*this, m_fx[i]);
            m_fx.erase(m_fx.begin() + static_cast<ptrdiff_t>(i));
            --i;
        }
    }
}

/**
 * @brief B2 secret/passage hint cadence (docs/plans/secret-hint-cadence-plan.md)
 *
 * Maintainer ruling 2026-12-09: the hint pulses when a secret attr group
 * (0x40-4f) scrolls into view, lasts at most 1 s (the FX_KEY_GLOW mote's
 * own ttl) and does not repeat for a random 5-25 s. The hint ends when the
 * attr is removed. Every unopened cell sharing the attr value pulses
 * in-phase: the shared attr value IS the trigger-to-passage link. The
 * cooldown table (m_secretHints) is runtime-only like m_pendingFx -- not
 * saved, no ENGINE_VERSION impact; silence lengths come from the
 * replay-safe gameplay rng.
 *
 * @param ticks caller-owned gameplay tick clock (unused: cooldowns
 * decrement once per call)
 * @param viewTiles current view tile rect (left/top inclusive,
 * right/bottom exclusive)
 */
void CGame::manageSecretShimmer(const uint32_t /*ticks*/, const fxView_t &viewTiles)
{
    const fxData_t *glow = fxDataAt(FX_KEY_GLOW);
    if (!glow || glow->ttl == 0)
        return;
    // silence window from the valstore (5 s .. 25 s at 24 Hz; range() exclusive)
    const int silenceMin = std::max(1, static_cast<int>(getValStore(ID_HINT_SILENCE_MIN)));
    const int silenceMax = std::max(silenceMin + 1, static_cast<int>(getValStore(ID_HINT_SILENCE_MAX)));
    const attrMap_t &attrs = m_map.attrs();

    // maintenance: decrement cooldowns; an entry whose attr has no cells
    // left in attrs (opened secrets clearAttr()) dies with it
    for (size_t i = m_secretHints.size(); i-- > 0;)
    {
        const uint8_t attr = m_secretHints[i].first;
        const bool cooled = --m_secretHints[i].second > 0;
        const bool alive = std::any_of(attrs.begin(), attrs.end(),
                                       [attr](const attrMap_t::value_type &e) { return e.second == attr; });
        if (!cooled || !alive)
            m_secretHints.erase(m_secretHints.begin() + static_cast<ptrdiff_t>(i));
    }
    // a hint dies with its attr even mid-pulse: erase tile-placed KEY_GLOW
    // motes whose cell no longer holds a secret attr. Motes on door cells
    // are the A2 denial cue (cadence ruling out of scope), left to ttl.
    for (size_t i = m_fx.size(); i-- > 0;)
    {
        const fx_t &fx = m_fx[i];
        if (fx.effectID != FX_KEY_GLOW || fx.ox < 0 ||
            RANGE(m_map.getAttr(static_cast<uint8_t>(fx.ox),
                                static_cast<uint8_t>(fx.oy)),
                  SECRET_ATTR_MIN, SECRET_ATTR_MAX))
            continue;
        if (getTileDef(m_map.at(fx.ox, fx.oy)).type == TYPE_DOOR)
            continue;
        m_fx.erase(m_fx.begin() + static_cast<ptrdiff_t>(i));
    }

    // trigger: a group pulses when a cell lands in the view tile rect and
    // no cooldown entry gates it; cooldown (>=120) outlives the cue (ttl
    // 24), so no per-cell "live" keep-alive refresh is needed
    std::vector<uint8_t> pulse;
    for (const auto &entry : attrs)
    {
        const uint8_t attr = entry.second;
        if (!RANGE(attr, SECRET_ATTR_MIN, SECRET_ATTR_MAX))
            continue;
        if (std::find_if(m_secretHints.begin(), m_secretHints.end(),
                         [attr](const std::pair<uint8_t, int16_t> &c) { return c.first == attr; }) != m_secretHints.end())
            continue;
        if (std::find(pulse.begin(), pulse.end(), attr) != pulse.end())
            continue;
        const Pos c = CMap::toPos(entry.first);
        if (c.x >= viewTiles.left && c.x < viewTiles.right &&
            c.y >= viewTiles.top && c.y < viewTiles.bottom)
            pulse.push_back(attr);
    }
    for (const uint8_t attr : pulse)
    {
        // whole group spawned in this same pass so the motes are in phase
        for (const auto &entry : attrs)
        {
            if (entry.second != attr)
                continue;
            const Pos c = CMap::toPos(entry.first);
            spawnFx(FX_KEY_GLOW, c.x, c.y);
        }
        m_secretHints.emplace_back(
            attr, static_cast<int16_t>(
                      getRandom().range(silenceMin, silenceMax)));
    }
}

/**
 * @brief Collect visible fx draw entries for one layer side (spec S2/S3):
 * center inside the view rect inflated by the table w/2, h/2.
 *
 */
void CGame::getFxToDraw(const fxView_t &view, const bool front,
                        std::vector<fxDraw_t> &out) const
{
    // FX_GLOBAL_PHASE records (classic sfx hosts) take their sequence index
    // from the animator's global offset: the same clock the retired
    // calcSpecialFrame/getSpecialFrame path consulted (D19 lockstep)
    const uint16_t phase = m_animator ? m_animator->offset() : 0;
    for (const auto &fx : m_fx)
    {
        const fxData_t *def = fxDataAt(fx.effectID);
        if (!def)
            continue;
        const fx_layer_t &layer = front ? def->front : def->back;
        if (layer.count == 0)
            continue;
        if (!fx.isWithin(view.left - def->w / 2, view.top - def->h / 2,
                         view.right + def->w / 2, view.bottom + def->h / 2))
            continue;
        const uint16_t frameID = fxFrameIndex(fx, *def, layer, phase);
        out.emplace_back(fxDraw_t{fx.x, fx.y, frameID, fx.ox, fx.oy, TELEGRAPH_NONE,
                                  static_cast<uint8_t>(def->sheet)});
    }

    // telegraph hints: pending strikes warn their target tile (severity-colored
    // rect placeholder until Track V marker art lands); front pass only,
    // hint-only entries (the renderers skip the frame blit when a color is set).
    // Addendum 2026-12-13: only RED earns the tile marker (meteor / lightning);
    // YELLOW entries flash the caster instead (drawGlowBlit / addGlowBlit).
    if (front)
    {
        for (const pendingFx_t &p : m_pendingFx)
        {
            if (p.tileX < 0 || p.glowColor != TELEGRAPH_RED)
                continue; // caster-glow-only entry (bullet/special1 yellow)
            const int x = p.tileX * FX_TILE_SIZE + FX_TILE_SIZE / 2;
            const int y = p.tileY * FX_TILE_SIZE + FX_TILE_SIZE / 2;
            if (x < view.left || x > view.right || y < view.top || y > view.bottom)
                continue;
            out.emplace_back(
                fxDraw_t{static_cast<int16_t>(x), static_cast<int16_t>(y), 0,
                         p.tileX, p.tileY, p.glowColor});
        }
    }

    // poison aura (docs/plans/poison-damage-plan.md D7): a derived draw
    // entry emitted while the pool is non-zero, centred on the player --
    // not a fx_t instance. Its frames ride the sfx sheet tail, so suppress
    // until g_fxSheet_data covers them (private assets land separately).
    if (isPoisoned())
    {
        const fxData_t *def = fxDataAt(FX_POISON_AURA);
        if (def && static_cast<size_t>(def->front.base) + def->front.count <= g_fxSheet_data.size() &&
            static_cast<size_t>(def->back.base) + def->back.count <= g_fxSheet_data.size())
        {
            const fx_layer_t &layer = front ? def->front : def->back;
            const int x = m_player.x() * FX_TILE_SIZE + def->w / 2;
            const int y = m_player.y() * FX_TILE_SIZE + def->h / 2;
            if (layer.count && x >= view.left - def->w / 2 && x <= view.right + def->w / 2 &&
                y >= view.top - def->h / 2 && y <= view.bottom + def->h / 2)
            {
                const uint16_t frame =
                    layer.base + static_cast<uint16_t>(m_fxTick / def->speed) % layer.count;
                out.emplace_back(fxDraw_t{static_cast<int16_t>(x), static_cast<int16_t>(y), frame,
                                          -1, -1, TELEGRAPH_NONE});
            }
        }
    }
}

CGameStats &CGame::stats()
{
    return *m_gameStats;
}

const CGameStats &CGame::statsConst() const
{
    return *m_gameStats;
}

bool CGame::isRageMode() const
{
    return m_gameStats->get(S_RAGE_TIMER) != 0;
}

bool CGame::isPoisoned() const
{
    return m_gameStats->get(S_POISON) != 0;
}

static std::unique_ptr<CGame> s_instance;

CGame *CGame::getGame()
{
    // lazy: CGameMixin's ctor runs before static init in some builds
    if (s_instance == nullptr)
        s_instance = std::unique_ptr<CGame>(new CGame);
    return s_instance.get();
}

/**
 * @brief Determines if the level closure is initiated
 *
 * @return true
 * @return false
 */
bool CGame::isClosure() const
{
    return m_gameStats->get(S_CLOSURE) != 0;
}

/**
 * @brief Raw Closure Timer for the current level
 *
 * @return int
 */
int CGame::closusureTimer() const
{
    return m_gameStats->get(S_CLOSURE_TIMER);
}

/**
 * @brief Decrement Closure Timer
 *
 */
void CGame::decClosure()
{
    m_gameStats->dec(S_CLOSURE_TIMER);
}

/**
 * @brief Determines if the player is frozen
 *
 * Actor freeze M2: reads the player's own CActor freeze timer (was
 * S_FREEZE_TIMER); every consumer (phase clock, input lockout, grey-out
 * draw passes) goes through this one door.
 *
 * @return true
 * @return false
 */
bool CGame::isFrozen() const
{
    return m_player.isFrozen();
}

/**
 * @brief Destroy Game Singleton
 *
 */
void CGame::destroy()
{
    s_instance.reset();
}

/**
 * @brief Calculate MaxHealth for the current Skill Context
 *
 * @return int
 */
int CGame::maxHealth() const
{
    const auto skill = m_gameStats->get(S_SKILL);
    return static_cast<int>(getValStore(ID_MAX_HEALTH)) / (1 + 1 * skill);
}

/**
 * @brief return userID associated with player sprite character
 *
 * @return int
 */

int CGame::getUserID() const
{
    return m_gameStats->get(S_USER);
}

/**
 * @brief Set the UserID for the player sprite
 *
 * @param userID
 */
void CGame::setUserID(const int userID) const
{
    m_gameStats->set(S_USER, userID);
}

/**
 * @brief Retrieve Map Original state report
 *        (this is generated when the map is loaded)
 *
 * @return const MapReport&
 */
const MapReport &CGame::originalMapReport()
{
    return m_report;
}

/**
 * @brief retrieve level time counter (time taken)
 *
 * @return int
 */
int CGame::timeTaken()
{
    return m_gameStats->get(S_TIME_TAKEN);
}

/**
 * @brief Increase the level time counter (time taken)
 *
 */
void CGame::incTimeTaken()
{
    m_gameStats->inc(S_TIME_TAKEN);
}

void CGame::resetKeys()
{
    memset(&m_keys, '\0', sizeof(m_keys));
}

void CGame::decKeyIndicators()
{
    for (auto &u : m_keys.indicators)
        if (u)
            --u;
}

void CGame::clearKeyIndicators()
{
    memset(m_keys.indicators, '\0', sizeof(m_keys.indicators));
}

int CGame::defaultLives()
{
    return m_defaultLives;
}

void CGame::setDefaultLives(int lives)
{
    m_defaultLives = lives;
    m_lives = lives;
}

void CGame::setQuiet(bool state)
{
    m_quiet = state;
}

const std::vector<CBoss> &CGame::bosses()
{
    return m_bosses;
}

void CGame::deleteMonster(const int i)
{
    if (i < 0 || i >= (int)m_monsters.size())
        return;

    // Remove from vector
    m_monsters.erase(m_monsters.begin() + i);

    // Rebuild indices
    rebuildMonsterGrid();
}

Random &CGame::getRandom()
{
    return g_randomz;
}

bool CGame::isBulletType(const uint8_t typeID)
{
    return typeID == TYPE_FIREBALL || typeID == TYPE_LIGHTNING_BOLT;
}

bool CGame::isMoveableType(const uint8_t typeID)
{
    return typeID == TYPE_BOULDER || typeID == TYPE_ICECUBE;
}

bool CGame::isOneTimeItem(const uint8_t tileID)
{
    return getTileDef(tileID).flags & FLAG_ONE_TIME;
}

bool CGame::shadowActorMove(CActor &actor, const JoyAim aim)
{
    // A grid actor must never occupy the player's cell; the crusher range
    // is the designed exception (crush kill). TYPE_MONSTERV3, TYPE_GHOST
    // and bullets may target the cell for pathfinding goal reachability
    // (CActor::canMove), so they must be refused here; handleBullet
    // detonates the bullet against the refused cell.
    if (!RANGE(actor.type(), ATTR_CRUSHER_MIN, ATTR_CRUSHER_MAX))
    {
        const Pos dest = CGame::translate(actor.pos(), aim);
        if (dest == m_player.pos())
            return false;
    }

    // D26: the moving actor's OWN grid index (the old code adopted
    // whatever the old key held -- single-occupant only, and it erased
    // the whole bucket).
    int monsterIndex = INVALID;
    for (size_t i = 0; i < m_monsters.size(); ++i)
    {
        if (&m_monsters[i] == &actor)
        {
            monsterIndex = static_cast<int>(i);
            break;
        }
    }
    // ponytail: linear scan to find the actor's index; give CActor a
    // grid-slot back-pointer if move volume ever matters
    if (monsterIndex == INVALID)
        return false;

    // the actor must be registered at its own cell (the old code refused
    // to move when the old key held no entry for it)
    const Pos oldPos = actor.pos();
    const auto *oldBucket = findMonstersAt(oldPos.x, oldPos.y);
    if (!oldBucket || std::find(oldBucket->begin(), oldBucket->end(), monsterIndex) == oldBucket->end())
        return false;

    const Pos newPos = CGame::translate(actor.pos(), aim);
    if (!m_map.isValid(newPos.x, newPos.y))
        return false; // entry untouched; actor keeps its grid slot
    removeFromGrid(oldPos.x, oldPos.y, monsterIndex);
    m_monsterGrid[CMap::toKey(newPos.x, newPos.y)].push_back(monsterIndex);
    actor.move(aim);
    // P3 (D30 R3): the commit above is the logical arrival; start the
    // visual slide over the mover's own commit cadence. N<=1 lands on the
    // tick of commit -- today's snap, unchanged.
    const uint8_t n = transitN(actor);
    if (n > 1)
        actor.beginTransit(n,
                           static_cast<int8_t>(newPos.x - oldPos.x),
                           static_cast<int8_t>(newPos.y - oldPos.y));
    return true;
}

void CGame::stepActorTransits()
{
    m_player.stepTransit();
    for (auto &actor : m_monsters)
        actor.stepTransit();
}

void CGame::playerMove(const JoyAim aim)
{
    const Pos oldPos = m_player.pos();
    m_player.move(aim);
    const int n = playerSpeed();
    if (n > 1)
        m_player.beginTransit(static_cast<uint8_t>(n),
                              static_cast<int8_t>(m_player.x() - oldPos.x),
                              static_cast<int8_t>(m_player.y() - oldPos.y));
}

void CGame::rebuildMonsterGrid()
{
    m_monsterGrid.clear();
    for (size_t i = 0; i < m_monsters.size(); ++i)
    {
        const CActor &m = m_monsters[i];
        if (m_map.isValid(m.x(), m.y()))
            updateMonsterGrid(m, i);
    }
}

void CGame::updateMonsterGrid(const CActor &actor, const int monsterIndex)
{
    const Pos pos = actor.pos();
    if (monsterIndex == INVALID || !m_map.isValid(pos.x, pos.y))
        return;
    // D26 add-op: insert, never overwrite (the old [key]=idx clobber made
    // a displaced occupant invisible to findMonsterAt).
    auto &bucket = m_monsterGrid[CMap::toKey(pos.x, pos.y)];
    if (std::find(bucket.begin(), bucket.end(), monsterIndex) == bucket.end())
        bucket.push_back(monsterIndex);
}

scan_t CGame::scanPos(const Pos &pos, const uint8_t aim) const
{
    auto testGranular = [](const uint8_t &gr, const uint8_t &g1, const uint8_t &g2) {
        return (gr & g1) && (gr & g2);
    };
    scan_t result{false, false, false, false};
    const CMap &map = getMap();
    const int layerCount = (int)map.layerCount();
    for (int i = layerCount - 1; i >= 0; --i)
    {
        const CLayer *layer = map.getLayer(i);
        if (!layer)
            continue;

        const uint16_t tileID = layer->at(pos.x, pos.y);
        if (layer->baseID() == 0)
        {
            const TileDef &def = getTileDef(tileID);
            if (def.type == TileType::TYPE_SWAMP)
                result.isWater = true;
        }
        else
        {
            const auto curr = m_animator->getLayerTile(tileID);
            const layerdata_t &data = getLayerTileDef(curr);
            const uint8_t &gr = data.granular;
            if (data.tileType == LayerTileType::Deadly)
                result.isDeadly = true;
            else if (data.tileType == LayerTileType::Solid)
                result.isSolid = true;
            else if (data.tileType == LayerTileType::Water)
                result.isWater = true;
            else if (data.tileType == LayerTileType::Sticky)
                result.isSticky = true;
            else if (gr)
            {
                if (aim == JoyAim::AIM_UP && testGranular(gr, GranualarDL, GranualarDR))
                    result.isSolid = true;
                else if (aim == JoyAim::AIM_DOWN && testGranular(gr, GranualarUL, GranualarUR))
                    result.isSolid = true;
                else if (aim == JoyAim::AIM_LEFT && testGranular(gr, GranualarUR, GranualarDR))
                    result.isSolid = true;
                else if (aim == JoyAim::AIM_RIGHT && testGranular(gr, GranualarUL, GranualarDL))
                    result.isSolid = true;
            }
        }
    }
    return result;
}

bool CGame::isGranularSolidFromPos(const Pos &pos, const uint8_t aim) const
{
    auto testGranular = [](const uint8_t &gr, const uint8_t &g1, const uint8_t &g2) {
        bool result = (gr & g1) && (gr & g2);
        // LOGI("gr:%.2x g1: %.2x g2: %.2x => %d", gr, g1, g2, result);
        return result;
    };

    const CMap &map = getMap();
    const int layerCount = (int)map.layerCount();
    for (int i = layerCount - 1; i >= 0; --i)
    {
        const CLayer *layer = map.getLayer(i);
        if (!layer || layer->baseID() == 0)
            continue;

        const uint16_t tileID = layer->at(pos.x, pos.y);
        const auto curr = m_animator->getLayerTile(tileID);
        const layerdata_t &data = getLayerTileDef(curr);
        const uint8_t &granular = data.granular;
        if (granular)
        {
            if (aim == JoyAim::AIM_UP && testGranular(granular, GranualarUL, GranualarUR))
                return true;
            else if (aim == JoyAim::AIM_DOWN && testGranular(granular, GranualarDL, GranualarDR))
                return true;
            else if (aim == JoyAim::AIM_LEFT && testGranular(granular, GranualarUL, GranualarDL))
                return true;
            else if (aim == JoyAim::AIM_RIGHT && testGranular(granular, GranualarUR, GranualarDR))
                return true;
        }
    }
    return false;
}

void CGame::clearEvents()
{
    m_events.clear();
}
