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
#include <cstddef>
#include <vector>
#include <cstdint>
#include <string>
#include <set>
#include <unordered_map>
#include <utility>
#include <memory>
#include "actor.h"
#include "map.h"
#include "events.h"
#include "game_auto.h"
#include "gamesfx.h"
#include "bossdata.h"

class CGameStats;
class CMapArch;
class ISound;
class CBoss;
class Random;
class IFile;
class CAnimator;

struct TileDef;
enum Event;

struct MapReport
{
    int fruits;
    int bonuses;
    int secrets;
};

struct bulletData_t
{
    uint8_t sound;
    uint16_t fxID; // g_fxData id (legacy sfx host); ttl comes from the table
};

struct scan_t
{
    bool isWater;
    bool isSolid;
    bool isDeadly;
    bool isSticky;
};

class CGame
{
public:
    enum GameMode : uint8_t
    {
        MODE_LEVEL_INTRO,
        MODE_PLAY,
        MODE_RESTART,
        MODE_GAMEOVER,
        MODE_CLICKSTART,
        MODE_HISCORES,
        MODE_IDLE,
        MODE_HELP,
        MODE_TITLE,
        MODE_TIMEOUT,
        MODE_OPTIONS,
        MODE_USERSELECT,
        MODE_LEVEL_SUMMARY,
        MODE_SKLLSELECT,
        MODE_NEW_INPUTNAME,
        MODE_CHUTE,
        MODE_TEST,
        MODE_SPLASH,
    };

    enum : uint32_t
    {
        MAX_SUGAR_RUSH_LEVEL = 5,
        MAX_KEYS = 6,
        MAX_KEY_STATE = 5,
    };

    enum Hurt
    {
        HurtNone,
        HurtFaz,
        HurtInv,
        HurtFlash,
        HurtStart = HurtFlash
    };

    struct userKeys_t
    {
        uint8_t tiles[MAX_KEYS];
        uint8_t indicators[MAX_KEYS];
    };

    ~CGame();
    bool loadLevel(const GameMode mode);
    // maintainer ruling 2026-11-18: hostile map files must not smuggle cell
    // values that index out of bounds into getTileDef()/g_layerdata();
    // CMap/CLayer are untouched, the engine gates its own map after every ingest
    size_t sanitiseMapTiles();
    bool move(const JoyAim dir);
    void manageMonsters(const uint32_t ticks);
    // actor freeze mechanic (M1, docs/plans/actor_freeze_concept.md):
    // hub freezes one type-gated mob + snapshots its held anim frame;
    // freezeTile is the ICE_SPIKES landing trigger mirroring burnTile
    void freezeActor(CActor &actor, const int ticks);
    void freezeTile(const Pos &pos);
    void manageBosses(const uint32_t ticks);
    void manageSpawns(const uint32_t ticks);
    uint8_t managePlayer(const uint8_t *joystate);
    static Pos translate(const Pos &p, const int aim);
    void consume();
    static bool hasKey(const uint8_t c);
    // the key matching a door is its adjacent tile id (door + 1: TILES_KEYnn
    // follows TILES_DOORnn). Single source for CActor::canMove and the
    // locked-door bump trigger (docs/plans/feedback-cues-phase1-plan.md A2)
    static uint8_t doorKeyTile(const uint16_t doorTile)
    {
        return static_cast<uint8_t>(doorTile + 1);
    }
    void addKey(const uint8_t c);
    int goalCount() const;
    static CMap &getMap();
    void nextLevel();
    void restartLevel();
    void restartGame();
    void setMode(const GameMode mode);
    GameMode mode() const;
    bool isPlayerDead();
    void killPlayer();
    bool isGameOver() const;
    CActor &player();
    const CActor &playerConst() const;
    int score() const;
    int lives() const;
    int health() const;
    // public so tests can observe damage (see t_game_ai)
    // returns true when damage actually landed (past the closure/god-mode/
    // i-frame gate) — lets callers cue the attacker, see monster contact
    // ignoreShield: skip the S_SHIELD mitigation (poison drains, spec P8)
    bool addHealth(const int hp, const bool silent = false, const bool hitRing = true,
                   const bool ignoreShield = false);
    void addPoison(const int amount); // adds to the S_POISON drain pool (see docs/plans/poison-damage-plan.md)
    bool isPoisoned() const;
    int sugar() const;
    bool hasExtraSpeed() const;
    void setMapArch(CMapArch *arch);
    void setLevel(const int levelId);
    int level() const;
    bool isGodMode() const;
    bool isRageMode() const;
    int playerSpeed() const;
    static userKeys_t &keys();
    std::vector<CActor> &getMonsters();
    CActor &getMonster(int i);       // contract (2026-11-18 ruling): caller owns bounds checking against getMonsters().size()
    std::vector<CBoss> &getBosses(); // public so tests can inject bosses (see t_game_ai)
    void rebuildMonsterGrid();       // public so tests can sync the grid after getMonsters() injection
    void playSound(const int id) const;
    void playTileSound(const int tileID) const;
    void setLives(const int lives);
    void attach(const std::shared_ptr<ISound> &s);
    void setSkill(const uint8_t v);
    uint8_t skill() const;
    int size() const;
    void resetStats();
    void decTimers();
    void parseHints(const char *data);
    int getEvent();
    void clearEvents();
    std::vector<fx_t> &getFx();
    int spawnFx(const int effectID, const int tileX, const int tileY);
    int spawnFxPx(const int effectID, const int px, const int py);
    // delayed fx strike (fx-boss-skills): warn the tile first (renderer
    // paints the red telegraph placeholder from pendingFx() for `ticks` =
    // the skill row's telegraphTtl), the fx spawns when the countdown
    // expires in tickFx(). Saved since boss-phases plan M2: a save
    // mid-cast restores the pending strikes/tells.
    struct pendingFx_t
    {
        int16_t effectId; // -1 = tell-only entry (telegraph/glow, no strike spawns)
        // -2 = teleport tell (boss-phases plan M4 + M4b addendum): AI-side
        // sentinel, glowCaster = boss-list index; tickFx counts it down but
        // only CGame::manageBosses fires and removes it (the destination
        // pick needs the tick-seeded rng of that loop). Two phases: while
        // tileX < 0 it is the caster glow tell; on expiry manageBosses
        // locks a destination into tileX/tileY and re-arms ticks for the
        // red/yellow flashing silhouette window, then jumps on that expiry.
        // Saved like any other pending entry.
        int16_t tileX;    // -1 = no target tile (boss bullet muzzle tell)
        int16_t tileY;
        int16_t ticks;
        uint8_t glowColor = TELEGRAPH_NONE;  // combat-cues B3: caster charge glow
        int16_t glowCaster = -1;             // boss-list index while glowing; -1 = tile tell
    };
    static constexpr int16_t TELEPORT_TELL = -2;
    void scheduleFx(const int effectID, const int tileX, const int tileY, const int ticks,
                    const uint8_t telegraphColor = TELEGRAPH_RED, const int glowCaster = -1);
    // tell-only pending entry: telegraph tile and/or caster glow, no fx spawn
    void scheduleTell(const int tileX, const int tileY, const int ticks,
                      const uint8_t telegraphColor, const int glowCaster);
    // boss-phases plan M4 + M4b addendum: pickTeleportTarget rolls a free
    // tile adjacent to the player (NORMAL-mode hitbox footprint; no
    // candidate = no jump); manageBosses calls it at tell expiry to lock
    // the silhouette window, and teleportBossTo fires the jump on window
    // expiry, re-validating the landing spot (player tile excepted).
    bool pickTeleportTarget(CBoss &boss, Pos &out);
    bool teleportBossTo(CBoss &boss, const Pos &tile);
    const std::vector<pendingFx_t> &pendingFx() const { return m_pendingFx; }
    // pending told-lunge due ticks; public so tests can inject/inspect
    // (same convention as getBosses())
    std::vector<uint32_t> &bossLungeDue() { return m_bossLungeDue; }
    void tickFx();
    // B2 secret hint cadence (docs/plans/secret-hint-cadence-plan.md,
    // ruling 2026-12-09): when any cell of a secret attr (0x40-4f) group
    // enters the view tile rect, the whole unopened group pulses once with
    // in-phase FX_KEY_GLOW motes; the cue lasts at most 1 s (the motes'
    // own ttl) and then stays silent for a random 5-25 s. The hint ends
    // when the attr is removed (opened secrets clearAttr() themselves).
    // @param ticks caller-owned gameplay tick clock (cooldowns decrement
    // per call; the value itself is unused)
    // @param viewTiles current view tile rect (left/top inclusive,
    // right/bottom exclusive)
    void manageSecretShimmer(const uint32_t ticks, const fxView_t &viewTiles);
    void getFxToDraw(const fxView_t &view, const bool front,
                     std::vector<fxDraw_t> &out) const;
    static CGame *getGame();
    static void destroy();
    bool isClosure() const;
    bool isLevelCompleted() const;
    int closusureTimer() const;
    void checkClosure();
    void decClosure();
    bool isFrozen() const;
    int maxHealth() const;
    int getUserID() const;
    void setUserID(const int userID) const;
    static MapReport generateMapReport(CMap &map);
    MapReport currentMapReport();
    const MapReport &originalMapReport();
    int timeTaken();
    void incTimeTaken();
    void resetStatsUponDeath();
    void decKeyIndicators();
    int defaultLives();
    void setDefaultLives(int lives);
    bool read(IFile &sfile);
    bool write(IFile &tfile);
    const std::vector<CBoss> &bosses();
    int findMonsterAt(const int x, const int y) const;
    // D26/P2: plural bucket accessor (key -> actor indices). The pointer
    // is valid until the next grid mutation; nullptr when the cell is empty.
    const std::vector<int> *findMonstersAt(const int x, const int y) const;
    // pressure pads: player cell or a live monster occupies the tile cell
    bool spriteAt(const int x, const int y) const;
    void deleteMonster(const int i);
    static Random &getRandom();
    static bool validateSignature(const char *signature, const uint32_t version);
    static bool countWithinBudget(uint32_t count, long remainingBytes, uint32_t minRecordBytes);
    bool isMonsterType(const uint8_t typeID) const;
    static bool isFruit(const uint8_t tileID);
    static bool isBonusItem(const uint8_t tileID);
    static bool isBulletType(const uint8_t typeID);
    static bool isMoveableType(const uint8_t typeID);
    static bool isOneTimeItem(const uint8_t tileID);
    static bool isPushable(const uint8_t typeID);

    bool shadowActorMove(CActor &actor, const JoyAim aim);
    // P3 pixel transit (D30 R3): presentation-only move animation.
    // transitN = the mover's commit cadence (ticks per committed tile);
    // stepActorTransits() advances every transit exactly once per tick.
    static uint8_t transitN(const CActor &actor);
    void stepActorTransits();
    // player commit point: m_player.move + transit start at playerSpeed()
    void playerMove(const JoyAim aim);
    scan_t scanPos(const Pos &pos, const uint8_t aim) const;
    bool isGranularSolidFromPos(const Pos &pos, const uint8_t aim) const;
    CAnimator *getAnimator() { return m_animator.get(); }
    CGameStats &stats(); // public so tests can observe stats (see t_game)
    std::vector<automator_t> &automators() { return m_automators; }

    enum
    {
        INVALID = -1,
    };

private:
    Pos m_chuteTarget = {};
    // serialized after gameStats since the 0x0011 save-format bump
    // (S_CHUTE flag itself lives in gameStats)
    int m_lives = 0;
    int m_health = 0;
    int m_level = 0;
    int m_score = 0;
    int m_nextLife; // set in ctor (SCORE_LIFE is not visible in this header)
    int m_diamonds = 0;
    inline static userKeys_t m_keys;
    GameMode m_mode = MODE_TITLE;
    int m_introHint = 0;
    bool m_exitAnnounced = false; // EVENT_EXIT_OPENED fires once per level
    std::vector<Event> m_events;
    std::vector<CActor> m_monsters;
    std::vector<CBoss> m_bosses;
    std::vector<fx_t> m_fx;
    std::vector<pendingFx_t> m_pendingFx; // telegraph countdowns; saved (plan M2)
    // SPECIAL1 lunge telegraph (docs/plans/special1-lunge-telegraph-plan.md
    // S1): pending told lunges keyed by boss-list index; due tick, 0 =
    // none. Cleared on level reset; saved since boss-phases plan M2.
    uint32_t &lungeDue(const size_t i)
    {
        if (m_bossLungeDue.size() <= i)
            m_bossLungeDue.resize(i + 1, 0);
        return m_bossLungeDue[i];
    }
    std::vector<uint32_t> m_bossLungeDue;
    std::vector<std::pair<uint8_t, int16_t>>
        m_secretHints; // secret hint cooldowns (attr, ticks); not saved
    uint32_t m_fxTick = 0;                // free-running fx clock (poison aura); not saved
    CActor m_player;
    CMapArch *m_mapArch = nullptr;
    std::shared_ptr<ISound> m_sound;
    std::vector<std::string> m_hints;
    std::unique_ptr<CGameStats> m_gameStats;
    std::vector<Pos> m_usedItems;
    // D26/P2 buckets: key -> list of occupant indices; add/remove ops
    // replace the old single-index overwrite (which made displaced
    // actors invisible to findMonsterAt).
    std::unordered_map<uint16_t, std::vector<int>> m_monsterGrid;
    void removeFromGrid(const int x, const int y, const int monsterIndex);
    MapReport m_report = {};
    std::unique_ptr<CAnimator> m_animator;
    std::vector<automator_t> m_automators;
    std::vector<spawn_t> m_spawns;

    int m_defaultLives;
    bool m_quiet = false;
    void resetKeys();
    void clearKeyIndicators();
    void setQuiet(bool state);
    void updateMonsterGrid(const CActor &actor, const int index);
    void manageTrigger(const int x, const int y, const uint8_t attr);
    // freeze mechanic: CActor freeze timer + shatter cue (actor freeze M2);
    // shared by the ATTR_FREEZE_TRAP trigger (which adds its own
    // EVENT_FREEZE banner) and the ICE_SPIKE skill's silent landing hit
    void freezePlayer();

    CGame();
    int clearAttr(const uint8_t attr);
    bool spawnMonsters();
    void addPoints(const int points);
    void addLife();
    int calcScoreLife() const;
    const char *getHintText();
    const CGameStats &statsConst() const;

    // regular monsters (mob)
    void handleMonsterV3(CActor &actor, const TileDef &def, const uint32_t ticks);
    void handleDrone(CActor &actor, const TileDef &def);
    void handleVamPlant(CActor &actor, const TileDef &def, std::vector<CActor> &newMonsters,
                        const std::set<int, std::greater<int>> &deletedMonsters);
    void handleCrusher(CActor &actor, const bool speeds[]);
    void handleIceCube(CActor &actor);
    void handleBullet(CActor &actor, const TileDef &def, const int i, const bulletData_t &bullet, std::set<int, std::greater<int>> &deletedMonsters);
    void handleBarrel(CActor &actor, const TileDef &def, const int i, std::set<int, std::greater<int>> &deletedMonsters);
    void handleEgg(CActor &actor, const TileDef &def);
    bool pushChain(const int x, const int y, const JoyAim aim);
    bool fuseBarrel(const Pos &pos);
    void blastRadius(const Pos &pos, const size_t radius, const int damage, std::set<int, std::greater<int>> &deletedMonsters);
    // boss-phases plan M5: single-tile burn at a fire-column strike landing
    // (monsters/bosses only; player damage rides the fx hitbox pass)
    void burnTile(const Pos &pos);
    bool queueRespawn(const CActor &actor);
    bool queueRespawn(const int actorIndex);

    // boss
    CActor *spawnBullet(int x, int y, JoyAim aim, uint8_t tile);
    void handleBossPath(CBoss &boss);
    bool handleBossBullet(CBoss &boss, const bulletSpec_t &spec);
    void handleBossHitboxContact(CBoss &boss, uint32_t ticks);

    inline static CMap m_map;
    friend class CGameMixin;
    friend class CRuntime;
    friend class Engine;
    friend class EngineHW;
    friend class EngineSW;
};
