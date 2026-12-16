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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include "gamemixin.h"
#include "tilesdata.h"
#include "shared/FrameSet.h"
#include "shared/Frame.h"
#include "shared/FileWrap.h"
#include "map.h"
#include "game.h"
#include "maparch.h"
#include "animator.h"
#include "recorder.h"
#include "events.h"
#include "states.h"
#include "statedata.h"
#include "sounds.h"
#include "sprtypes.h"
#include "gamestats.h"
#include "attr.h"
#include "logger.h"
#include "strhelper.h"
#include "valstore.h"
#include "filemacros.h"
#include "defaults.h"
#include "boss.h"
#include "gamesfx.h"
#include "tilesdefs.h"
#include "animzdata.h"

// Check windows
#ifdef _WIN64
#define ENVIRONMENT64
#else
#ifdef _WIN32
#define ENVIRONMENT32
#endif
#endif

// Check GCC
#if __GNUC__
#if __x86_64__ || __ppc64__
#define ENVIRONMENT64
#else
#define ENVIRONMENT32
#endif
#endif

CGameMixin::CGameMixin()
{
    m_game = CGame::getGame();
    m_animator = m_game->getAnimator();
    m_prompt = PROMPT_NONE;
    clearJoyStates();
    clearScores();
    clearKeyStates();
    clearButtonStates();
    m_recorder = std::make_unique<CRecorder>();
    m_eventCountdown = 0;
    m_currentEvent = EVENT_NONE;
    initUI();
    _WIDTH = DEFAULT_WIDTH;
    _HEIGHT = DEFAULT_HEIGHT;
}

CGameMixin::~CGameMixin()
{
    // finalize/close an open recording and release m_recorderFile's IFile*
    // before member teardown (audit 85-87); safe when already stopped
    stopRecorder();
}

CGameMixin::viewGeometry_t CGameMixin::viewGeometry() const
{
    const CMap &map = m_game->getMap();
    return Engine::calcViewGeometry(m_cx, m_cy, getWidth(), getHeight(),
                                    map.width(), map.height());
}

// telegraph hint tint and the main-layer tile routing moved to EngineSW
// (they render into the backend's bitmap).

void CGameMixin::centerCamera()
{
    const CMap *map = &m_game->getMap();
    const CGame &game = *m_game;
    const viewGeometry_t g = viewGeometry();
    const int scale = EngineConst::CAMERA_SCALE;
    m_cx = Engine::clampCamera((game.playerConst().x() - g.cols / 2) * scale, map->width(), g.cols);
    m_cy = Engine::clampCamera((game.playerConst().y() - g.rows / 2) * scale, map->height(), g.rows);
    // (audit 1066: per-re-center LOGI spam removed)
}

void CGameMixin::mainLoop()
{
    CGame &game = *m_game;
    handleFunctionKeys();
    ++m_ticks;
    if (game.mode() != CGame::MODE_CLICKSTART &&
        game.mode() != CGame::MODE_TITLE &&
        m_countdown > 0)
    {
        --m_countdown;
    }

    switch (game.mode())
    {
    case CGame::MODE_HISCORES:
        if (m_recordScore && inputPlayerName())
        {
            m_recordScore = false;
            saveScores();
        }
        [[fallthrough]];
    case CGame::MODE_LEVEL_INTRO:
        [[fallthrough]];
    case CGame::MODE_RESTART:
        [[fallthrough]];
    case CGame::MODE_GAMEOVER:
        [[fallthrough]];
    case CGame::MODE_CHUTE:
        [[fallthrough]];
    case CGame::MODE_TIMEOUT:
        if (m_countdown)
        {
            return;
        }
        if (game.mode() == CGame::MODE_GAMEOVER)
        {
            if (!m_hiscoreEnabled)
            {
                restartGame();
                return;
            }
            if (!m_scoresLoaded)
            {
                m_scoresLoaded = loadScores();
            }
            m_scoreRank = rankUserScore();
            m_recordScore = m_scoreRank != INVALID;
            m_countdown = getValStore(ID_HISCORE_DELAY);
            game.setMode(CGame::MODE_HISCORES);
#if defined(__ANDROID__)
            if (m_recordScore)
            {
                game.setMode(CGame::MODE_NEW_INPUTNAME);
            }
#endif
            return;
        }
        else if (game.mode() == CGame::MODE_HISCORES)
        {
            if (!m_recordScore)
            {
                restartGame();
            }
            return;
        }
        else
        {
            game.setMode(CGame::MODE_PLAY);
            m_timer = TICK_RATE;
            // level transition fx: open the level behind a reveal window
            // (input/logic frozen while m_countdown drains, see the
            // MODE_PLAY dispatch below)
            if (Engine::screenFx() != Engine::FX_NONE)
            {
                m_countdown = Engine::screenFxTicks(/*opening*/ true);
            }
        }
        break;
    case CGame::MODE_IDLE:
    case CGame::MODE_CLICKSTART:
        return;
    case CGame::MODE_HELP:
        if (!m_keyStates[Key_F1])
        {
            // keyup
            m_keyRepeters[Key_F1] = 0;
        }
        else if (m_keyRepeters[Key_F1])
        {
            // avoid keys repeating
            return;
        }
        else
        {
            m_game->setMode(CGame::MODE_PLAY);
            m_keyRepeters[Key_F1] = 1;
        }
        return;
    case CGame::MODE_TITLE:
        manageTitleScreen();
        return;
    case CGame::MODE_OPTIONS:
        manageOptionScreen();
        return;
    case CGame::MODE_USERSELECT:
        manageUserMenu();
        return;
    case CGame::MODE_PLAY:
        // level transition fx windows: the hide window (pending switch
        // armed) and the reveal window freeze all gameplay logic and
        // input while m_countdown drains; the backend paints the overlay.
        if (m_pendingSwitch != PENDING_NONE)
        {
            if (m_countdown > 0)
                return;
            runPendingSwitch();
            return;
        }
        if (m_countdown > 0 && Engine::screenFx() != Engine::FX_NONE)
            return;
        manageGamePlay();
        return;
    case CGame::MODE_LEVEL_SUMMARY:
        manageLevelSummary();
        return;
    case CGame::MODE_SKLLSELECT:
        manageSkillMenu();
        return;
    case CGame::MODE_NEW_INPUTNAME:
        return;
    case CGame::MODE_SPLASH:
        manageSplash();
        return;
    case CGame::MODE_TEST:
        return;
    }
}

void CGameMixin::moveCamera()
{
    const CMap &map = CGame::getMap();
    const viewGeometry_t g = viewGeometry();

    const int x = m_game->player().x() - g.mx;
    const int y = m_game->player().y() - g.my;

    const int hDeadZone = g.cols / 2 - 1;
    const int vDeadZone = g.rows / 2 - 1;

    bool movedY = false;
    if (m_cy > 0 && y < vDeadZone)
    {
        --m_cy;
        movedY = true;
    }
    else if (m_cy < Engine::cameraMaxPos(map.height(), g.rows) &&
             y > g.rows - vDeadZone)
    {
        ++m_cy;
        movedY = true;
    }
    // off (default): X only steps when Y did not (faithful staircase);
    // on: both axes step (Engine::setCameraSimulDiagonal)
    if (!movedY || Engine::cameraSimulDiagonal())
    {
        if (m_cx > 0 && x < hDeadZone)
            --m_cx;
        else if (m_cx < Engine::cameraMaxPos(map.width(), g.cols) &&
                 x > g.cols - hDeadZone)
            ++m_cx;
    }
}

// P5a core advance() (identity_reconciliation.md §2.2): the player phase
// clock and the hurt/health bookkeeping fused with it — pure move out of
// manageGamePlay(). STAND (no input) parks the phase at 0, closure always
// advances, FROZEN gates (D17: gates, not states). The phase stays the
// serialized m_playerFrameOffset (P5 ruling 4 default: no wire change).
void CGameMixin::advancePlayerPhase(const uint8_t *joyState)
{
    CGame &game = *m_game;
    if (!game.isFrozen() && m_ticks % 3 == 0)
    {
        if (!game.isClosure())
        {
            const int hurtStage = game.stats().get(S_PLAYER_HURT);
            if (game.health() < m_healthRef && hurtStage == CGame::HurtNone)
            {
                game.stats().set(S_PLAYER_HURT, CGame::HurtStart);
            }
            else if (joyState[0] | joyState[1] | joyState[2] | joyState[3])
            {
                m_playerFrameOffset = (m_playerFrameOffset + 1) & (PLAYER_FRAMES - 1);
            }
            else
            {
                m_playerFrameOffset = 0;
            }

            if (game.health() >= m_healthRef)
                game.stats().dec(S_PLAYER_HURT);
            m_healthRef = game.health();
        }
        else
        {
            m_playerFrameOffset = (m_playerFrameOffset + 1) & (PLAYER_FRAMES - 1);
        }
    }
}

void CGameMixin::manageGamePlay()
{
    uint8_t joyState[JOY_AIMS];
    // merge joystick and virtual joystick
    for (size_t i = 0; i < sizeof(joyState); ++i)
    {
        joyState[i] = m_joyState[i] | m_vjoyState[i];
    }

    if (m_recorder->isRecording())
    {
        m_recorder->append(joyState);
    }
    else if (m_recorder->isReading())
    {
        if (!m_recorder->get(joyState))
        {
            stopRecorder();
        }
    }
    if (m_gameMenuCooldown)
    {
        --m_gameMenuCooldown;
    }
    else if (m_keyStates[Key_Escape] ||
             m_buttonState[BUTTON_START])
    {
        stopRecorder();
        m_gameMenuCooldown = GAME_MENU_COOLDOWN;
        m_prompt = PROMPT_NONE;
        m_paused = false;
        m_keyRepeters[Key_Escape] = 0;
        toggleGameMenu();
        return;
    }

    // if (m_gameMenuActive)
    // disable loop while menu is active
    if (manageGameMenu())
        return;

    if (!m_paused && handlePrompts())
    {
        stopRecorder();
        return;
    }

    if (m_paused)
    {
        stopRecorder();
        return;
    }

    stepGamePlay(joyState);
}

// One MODE_PLAY simulation tick, moved verbatim out of manageGamePlay()
// (determinism_harness.md §3.1): the single authoritative tick sequence
// for the live loop and the t_trace golden harness alike. joyState is the
// caller-merged (and recorder-overwritten) aim array; m_ticks is the
// caller-owned tick clock, already incremented for this tick.
void CGameMixin::stepGamePlay(const uint8_t *joyState)
{
    CGame &game = *m_game;
    manageCurrentEvent();
    manageTimer();
    game.decTimers();
    if (m_ticks % game.playerSpeed() == 0 && game.closusureTimer())
    {
        // decrease closure timer
        game.decClosure();
    }
    else if (m_ticks % game.playerSpeed() == 0 &&
             !game.isPlayerDead() &&
             !game.isFrozen())
    {
        if (game.managePlayer(joyState) != AIM_NONE)
        {
            game.stats().set(S_IDLE_TIME, 0);
        }
        else
        {
            int &idleTime = game.stats().inc(S_IDLE_TIME);
            if (idleTime >= MAX_IDLE_CYCLES)
                idleTime = 0;
        }
    }

    if (m_ticks % cameraSpeed() == 0)
    {
        moveCamera();
    }

    // player phase clock: §2.2 advance() for the player record family
    advancePlayerPhase(joyState);

    const bool timeFrozen = (bool)m_game->stats().get(S_TIME_FREEZE_TIMER);
    if (!timeFrozen)
    {
        if (m_ticks % 3 == 0)
            m_animator->animate();
        game.manageMonsters(m_ticks);
        game.manageBosses(m_ticks);
        game.manageSpawns(m_ticks);
        // B2 hint cadence: the mixin's own camera gives the tile rect, so
        // HW and SW paths get the identical game-side trigger.
        const viewGeometry_t vg = viewGeometry();
        game.manageSecretShimmer(
            m_ticks, fxView_t{vg.mx, vg.my, vg.mx + vg.viewCols, vg.my + vg.viewRows});
        game.tickFx();
        // P3 pixel transit (D30 R3): one visual step per tick, after the
        // manage* commits so a tick-T commit draws pxAt(1) in tick T.
        game.stepActorTransits();
    }
    const uint16_t exitKey = m_game->getMap().states().getU(POS_EXIT);
    if (game.isClosure())
    {
        stopRecorder();
        if (game.closusureTimer() != 0)
        {
            return;
        }

        if (game.isPlayerDead())
        {
            game.killPlayer();
            if (!game.isGameOver())
            {
                restartLevel();
            }
            else
            {
                startCountdown(COUNTDOWN_INTRO);
                game.setMode(CGame::MODE_GAMEOVER);
                changeMoodMusic(CGame::MODE_GAMEOVER);
            }
        }

        const bool isChute = m_game->stats().get(S_CHUTE) != 0;
        if (isChute)
        {
            clearButtonStates();
            clearJoyStates();
            armExitTransition(PENDING_CHUTE);
            return;
        }

        if (!game.isGameOver() && !game.goalCount())
        {
            if (exitKey == 0 || m_game->player().pos() == CMap::toPos(exitKey))
            {
                if (m_summaryEnabled)
                {
                    clearButtonStates();
                    clearJoyStates();
                    armExitTransition(PENDING_SUMMARY);
                }
                else
                {
                    armExitTransition(PENDING_NEXT);
                }
            }
        }
    }
    else if (game.goalCount() == 0 && exitKey != 0)
    {
        game.checkClosure();
    }
}

void CGameMixin::armExitTransition(const int action)
{
    if (Engine::screenFx() == Engine::FX_NONE)
    {
        m_pendingSwitch = action;
        runPendingSwitch();
        return;
    }
    m_pendingSwitch = action;
    m_countdown = Engine::screenFxTicks(/*opening*/ false);
}

void CGameMixin::runPendingSwitch()
{
    const int action = m_pendingSwitch;
    m_pendingSwitch = PENDING_NONE;
    switch (action)
    {
    case PENDING_CHUTE:
        nextLevel();
        m_game->setMode(CGame::MODE_CHUTE);
        startCountdown(1 * COUNTDOWN_INTRO);
        break;
    case PENDING_SUMMARY:
        initLevelSummary();
        m_game->setMode(CGame::MODE_LEVEL_SUMMARY);
        m_summaryKeyReleased = false; // ignore keys held from level exit
        startCountdown(1 * COUNTDOWN_INTRO);
        break;
    case PENDING_NEXT:
        nextLevel();
        break;
    default:
        break;
    }
}

void CGameMixin::nextLevel()
{
    m_currentEvent = EVENT_NONE;
    m_game->clearEvents();
    stopRecorder();
    m_healthRef = 0;
    m_game->nextLevel();
    sanityTest();
    beginLevelIntro(CGame::MODE_LEVEL_INTRO);
    openMusicForLevel(m_game->level());
}

void CGameMixin::restartLevel()
{
    m_currentEvent = EVENT_NONE;
    m_game->clearEvents();
    m_game->restartLevel();
    beginLevelIntro(CGame::MODE_RESTART);
    changeMoodMusic(CGame::MODE_RESTART);
}

void CGameMixin::restartGame()
{
    m_currentEvent = EVENT_NONE;
    m_game->clearEvents();
    m_paused = false;
    m_game->restartGame();
    sanityTest();
    beginLevelIntro(CGame::MODE_LEVEL_INTRO);
    setupTitleScreen();
}

void CGameMixin::startCountdown(int f)
{
    m_countdown = f * static_cast<int>(getValStore(ID_INTRO_DELAY));
}

void CGameMixin::init(CMapArch *maparch, const int index)
{
    if (!m_assetPreloaded)
    {
        preloadAssets();
        m_assetPreloaded = true;
    }
    m_maparch = maparch;
    m_game->setMapArch(maparch);
    m_game->setLevel(index);
    sanityTest();
    beginLevelIntro(CGame::MODE_LEVEL_INTRO);
}

void CGameMixin::changeZoom()
{
    setZoom(!m_zoom);
}

void CGameMixin::setZoom(bool zoom)
{
    m_zoom = zoom;
}

bool CGameMixin::isWithin(int val, int min, int max)
{
    return val >= min && val <= max;
}

int CGameMixin::rankUserScore()
{
    const int score = m_game->score();
    if (score <= m_hiscores[MAX_SCORES - 1].score)
    {
        return INVALID;
    }

    int32_t i;
    for (i = 0; i < static_cast<int32_t>(MAX_SCORES); ++i)
    {
        if (score > m_hiscores[i].score)
        {
            break;
        }
    }

    for (int32_t j = static_cast<int32_t>(MAX_SCORES - 2); j >= i; --j)
    {
        m_hiscores[j + 1] = m_hiscores[j];
    }

    m_hiscores[i].score = m_game->score();
    m_hiscores[i].level = m_game->level() + 1;
    memset(m_hiscores[i].name, 0, sizeof(m_hiscores[i].name));
    return i;
}

bool CGameMixin::handlePrompts()
{
    auto result = m_prompt != PROMPT_NONE;
    if (m_prompt != PROMPT_NONE && m_keyStates[Key_N])
    {
        m_prompt = PROMPT_NONE;
    }
    else if (m_keyStates[Key_Y])
    {
        if (m_prompt == PROMPT_ERASE_SCORES)
        {
            clearScores();
            saveScores();
        }
        else if (m_prompt == PROMPT_RESTART_GAME)
        {
            restartGame();
        }
        else if (m_prompt == PROMPT_LOAD)
        {
            load();
        }
        else if (m_prompt == PROMPT_SAVE)
        {
            save();
        }
        else if (m_prompt == PROMPT_HARDCORE)
        {
            m_game->setLives(1);
        }
        else if (m_prompt == PROMPT_TOGGLE_MUSIC)
        {
            m_musicMuted ? startMusic() : stopMusic();
            m_musicMuted = !m_musicMuted;
        }
        m_prompt = PROMPT_NONE;
    }
    return result;
}

void CGameMixin::handleFunctionKeys()
{
    for (int k = Key_F1; k <= Key_F12; ++k)
    {
        if (!m_keyStates[k])
        {
            // keyup
            m_keyRepeters[k] = 0;
            continue;
        }
        else if (m_keyRepeters[k])
        {
            // avoid keys repeating
            continue;
        }
        if (m_paused && k != Key_F4)
        {
            // don't handle any other
            // hotkeys while paused
            continue;
        }

        if (m_game->mode() == CGame::MODE_PLAY)
        {
            handleFunctionKeys_Game(k);
        }
        else
        {
            handleFunctionKeys_General(k);
        }
    }
}

void CGameMixin::handleFunctionKeys_Game(int k)
{
    switch (k)
    {
    case Key_F1:
        m_game->setMode(CGame::MODE_HELP);
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;
    case Key_F2: // restart game
        m_prompt = PROMPT_RESTART_GAME;
        break;
    case Key_F3: // erase scores
        m_prompt = PROMPT_ERASE_SCORES;
        break;
    case Key_F4:
        m_paused = !m_paused;
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;

#ifndef __EMSCRIPTEN__
    case Key_F5:
        toggleFullscreen();
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;
    case Key_F6:
        playbackGame();
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;
    case Key_F7:
        recordGame();
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;
    case Key_F8:
        takeScreenshot();
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;
#endif
    case Key_F9:
        m_prompt = PROMPT_LOAD;
        break;
    case Key_F10:
        m_prompt = PROMPT_SAVE;
        break;
    case Key_F11:
        m_prompt = PROMPT_TOGGLE_MUSIC;
        break;
    case Key_F12:
        m_prompt = PROMPT_HARDCORE;
    }
}

void CGameMixin::handleFunctionKeys_General(int k)
{
#ifdef __EMSCRIPTEN__
    (void)k;
#else
    switch (k)
    {
    case Key_F8:
        takeScreenshot();
        m_keyRepeters[k] = KEY_NO_REPETE;
        break;
    }
#endif
}

bool CGameMixin::handleInputString(char *inputDest, const size_t limit)
{
    auto range = [](uint16_t keyCode, uint16_t start, uint16_t end) {
        return keyCode >= start && keyCode <= end;
    };

    for (int k = 0; k < Key_Count; ++k)
    {
        if (m_keyRepeters[k])
            --m_keyRepeters[k];
    }

    for (int k = 0; k < Key_Count; ++k)
    {
        if (!m_keyStates[k])
        {
            m_keyRepeters[k] = 0;
            continue;
        }
        else if (m_keyRepeters[k])
        {
            continue;
        }
        char c = 0;
        if (range(k, Key_0, Key_9))
        {
            c = k + '0' - Key_0;
        }
        else if (range(k, Key_A, Key_Z))
        {
            c = k + 'A' - Key_A;
        }
        else if (k == Key_Space)
        {
            c = ' ';
        }
        else if (k == Key_Period)
        {
            c = '.';
        }
        else if (k == Key_BackSpace)
        {
            m_keyRepeters[k] = KEY_REPETE_DELAY;
            int i = strlen(inputDest);
            if (i > 0)
            {
                inputDest[i - 1] = '\0';
            }
            continue;
        }
        else if (k == Key_Enter)
        {
            return true;
        }
        else
        {
            // don't handle any other keys
            m_keyRepeters[k] = 0;
            continue;
        }
        if (strlen(inputDest) == limit - 1)
        {
            // already at maxlenght
            continue;
        }
        m_keyRepeters[k] = KEY_REPETE_DELAY;
        char s[2] = {c, 0};
        strncat(inputDest, s, limit);
    }
    return false;
}

bool CGameMixin::inputPlayerName()
{
    const int j = m_scoreRank;
    if (j < 0 || j >= static_cast<int>(MAX_SCORES)) // INVALID/out-of-range rank: nothing to edit (audit bounds)
        return false;
    return handleInputString(m_hiscores[j].name,
                             sizeof(m_hiscores[j].name));
}

void CGameMixin::enableHiScore()
{
    m_hiscoreEnabled = true;
}

void CGameMixin::clearScores()
{
    memset(m_hiscores, 0, sizeof(m_hiscores));
}

void CGameMixin::clearKeyStates()
{
    memset(m_keyStates, 0, sizeof(m_keyStates));
    memset(m_keyRepeters, 0, sizeof(m_keyRepeters));
}

void CGameMixin::clearJoyStates()
{
    memset(m_joyState, 0, sizeof(m_joyState));
    memset(m_vjoyState, 0, sizeof(m_vjoyState));
}

bool CGameMixin::read(IFile &sfile, std::string &name)
{
    LOGI("Reading savegame");
    auto readfile = [&sfile](auto ptr, auto size) {
        return sfile.read(ptr, size) == 1;
    };
    if (!m_game->read(sfile))
    {
        return false;
    }

    LOGI("game reading completed");

    clearButtonStates();
    clearJoyStates();
    clearKeyStates();
    clearVisualStates();
    m_paused = false;
    m_prompt = PROMPT_NONE;
    _R(&m_ticks, sizeof(m_ticks));
    _R(&m_playerFrameOffset, sizeof(m_playerFrameOffset));
    _R(&m_healthRef, sizeof(m_healthRef));
    _R(&m_countdown, sizeof(m_countdown));
    // m_pendingSwitch is deliberately not on the wire: a save taken
    // mid-hide-window restores with the window draining to plain play,
    // then the still-true closure re-arms it (self-heal, plan Step 2)
    m_pendingSwitch = PENDING_NONE;

    uint32_t ptr = 0;
    sfile.seek(SAVENAME_PTR_OFFSET);
    // fseek(sfile, SAVENAME_PTR_OFFSET, SEEK_SET);
    _R(&ptr, sizeof(uint32_t));
    sfile.seek(ptr);
    // fseek(sfile, ptr, SEEK_SET);
    uint16_t size = 0;
    _R(&size, sizeof(uint16_t));
    std::vector<char> tmp(size + 1, 0); // NUL-terminated: name = tmp.data()
    _R(tmp.data(), size);
    name = tmp.data();
    return true;
}

bool CGameMixin::write(IFile &tfile, const std::string &name)
{
    auto writefile = [&tfile](auto ptr, auto size) {
        return tfile.write(ptr, size) == 1;
    };
    m_game->write(tfile);
    _W(&m_ticks, sizeof(m_ticks));
    _W(&m_playerFrameOffset, sizeof(m_playerFrameOffset));
    _W(&m_healthRef, sizeof(m_healthRef));
    _W(&m_countdown, sizeof(m_countdown));

    // save name must fit the uint16 wire length
    const std::string trimmed = name.substr(0, 65535);
    const uint32_t ptr = static_cast<uint32_t>(tfile.tell());
    const uint16_t size = static_cast<uint16_t>(trimmed.size());
    _W(&size, sizeof(uint16_t));
    _W(trimmed.data(), trimmed.size());
    // save EOF offset
    auto offset = tfile.tell();
    tfile.seek(SAVENAME_PTR_OFFSET);
    // fseek(tfile, SAVENAME_PTR_OFFSET, SEEK_SET);
    _W(&ptr, sizeof(uint32_t));
    // return offset to EOF
    tfile.seek(offset);
    return true;
}

void CGameMixin::setSkill(uint8_t skill)
{
    m_game->setSkill(skill);
}

void CGameMixin::clearButtonStates()
{
    memset(m_buttonState, 0, sizeof(m_buttonState));
}

void CGameMixin::stopRecorder()
{
    if (!m_recorder->isStopped())
    {
        m_recorder->stop();
    }
}

void CGameMixin::recordGame()
{
    if (m_recorder->isRecording())
        return;
    m_recorder->stop();
    const std::string name = "test";
    const std::string path = "test.rec";
    if (!m_recorderFile.open(path.c_str(), "wb"))
    {
        LOGE("cannot create: %s", path.c_str());
        return;
    }
    if (!write(m_recorderFile, name)) // audit 2013: don't start on a failed header
    {
        LOGE("cannot write recorder header for %s", path.c_str());
        m_recorderFile.close();
        return;
    }
    m_recorder->start(&m_recorderFile, true);
}

void CGameMixin::playbackGame()
{
    m_recorder->stop();
    std::string name;
    const std::string path = "test.rec";
    if (!m_recorderFile.open(path.c_str()))
    {
        LOGE("cannot read: %s", path.c_str());
        return;
    }
    if (!read(m_recorderFile, name)) // audit 2027: don't play a headerless file
    {
        LOGE("cannot read recorder header for %s", path.c_str());
        m_recorderFile.close();
        return;
    }
    openMusicForLevel(m_game->level());
    m_recorder->start(&m_recorderFile, false);
}

int CGameMixin::cameraSpeed() const
{
    return std::max(m_game->playerSpeed() - 1, 1);
}

CGameMixin::message_t CGameMixin::getEventText(const int baseY)
{
    if (m_currentEvent == EVENT_SECRET)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = CYAN,
            .lines{"SECRET !"},
        };
    }
    else if (m_currentEvent == EVENT_PASSAGE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = LIGHTGRAY,
            .lines{"PASSAGE"},
        };
    }
    else if (m_currentEvent == EVENT_EXTRA_LIFE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = GREEN,
            .lines{"EXTRA LIFE"},
        };
    }
    else if (m_currentEvent == EVENT_SUGAR_RUSH)
    {
        Color color;
        if ((m_ticks >> 3) & 1)
            color = LIME;
        else
            color = ORANGE;
        return {
            .scaleX = 2,
            .scaleY = 2,
            .baseY = baseY,
            .color = color,
            .lines{"SUGAR RUSH"},
        };
    }
    else if (m_currentEvent == EVENT_GOD_MODE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = BLACK,
            .lines{"GOD MODE!"},
        };
    }
    else if (m_currentEvent == EVENT_SUGAR)
    {
        char tmp[40];
        // const auto sugarLevel = m_game->stats().get(S_SUGAR_LEVEL);
        snprintf(tmp, sizeof(tmp), "YUMMY %d/%d", m_game->sugar(), CGame::MAX_SUGAR_RUSH_LEVEL);
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = PURPLE,
            .lines{tmp},
        };
    }
    else if (RANGE(m_currentEvent, MSG0, MSGF))
    {
        const std::string tmp = m_game->getMap().states().getS(m_currentEvent);
        const auto list = split(tmp, '\n');
        const std::string &line1 = list.size() > 0 ? list[0] : "";
        const std::string &line2 = list.size() > 1 ? list[1] : "";
        const std::string &line3 = list.size() > 2 ? list[2] : "";
        const int y = list.size() == 0 ? baseY - 14 : baseY + -8 * (std::min(list.size(), (size_t)3));
        return {
            .scaleX = 1,
            .scaleY = 1,
            .baseY = y,
            .color = DARKGRAY,
            .lines{line1, line2, line3},
        };
    }
    else if (m_currentEvent == EVENT_RAGE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = DARKORANGE,
            .lines{"RAGE !!!"},
        };
    }
    else if (m_currentEvent == EVENT_FREEZE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = WHITE,
            .lines{"FREEZE TRAP"},
        };
    }
    else if (m_currentEvent == EVENT_TRAP)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = RED,
            .lines{"TRAP"},
        };
    }
    else if (m_currentEvent == EVENT_EXIT_OPENED)
    {
        const char *text = (m_ticks >> 3) & 1 ? "EXIT DOOR IS OPENED" : "";
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY - (int)TILE_SIZE,
            .color = SEAGREEN,
            .lines{text},
        };
    }
    else if (m_currentEvent == EVENT_SHIELD)
    {
        char tmp[40];
        snprintf(tmp, sizeof(tmp), "SHIELD %d%%", 25 * m_game->stats().get(S_SHIELD));
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = LIME,
            .lines{tmp},
        };
    }
    else if (m_currentEvent == EVENT_BOAT)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = BROWN,
            .lines{"BOAT FOUND"},
        };
    }
    else if (m_currentEvent == EVENT_POISON)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = BLUEVIOLET,
            .lines{"POISON TRAP"},
        };
    }
    else
    {
        LOGW("unhandled event: 0x%.2x", m_currentEvent);
        return message_t{};
    }
}

int CGameMixin::tickRate()
{
    return TICK_RATE;
}

void CGameMixin::manageCurrentEvent()
{
    if (m_eventCountdown > 0)
    {
        --m_eventCountdown;
    }
    else if (m_currentEvent == EVENT_NONE)
    {
        m_currentEvent = m_game->getEvent();
        if (m_currentEvent >= MSG0)
        {
            m_eventCountdown = getValStore(ID_MSG_COUNTDOWN_DELAY);
        }
        else if (m_currentEvent == EVENT_TRAP || m_currentEvent == EVENT_FREEZE)
        {
            m_eventCountdown = getValStore(ID_TRAP_MSG_COUNTDOWN_DELAY);
        }
        else if (m_currentEvent)
        {
            m_eventCountdown = getValStore(ID_EVENT_COUNTDOWN_DELAY);
        }
    }
    else
    {
        m_currentEvent = EVENT_NONE;
    }
}

void CGameMixin::manageTimer()
{
    CGame &game = *m_game;
    if (m_timer)
    {
        --m_timer;
    }
    else
    {
        // F4: double-beat cadence under five seconds left; the half-beat
        // slot only beeps and re-arms without advancing the countdown
        const uint16_t pending = game.getMap().statesConst().getU(TIMEOUT);
        if (!m_timeHalfTick && pending > 1 && pending <= 5)
        {
            m_timeHalfTick = true;
            m_timer = TICK_RATE / 2;
            game.playSound(SOUND_BEEP);
            return;
        }
        m_timeHalfTick = false;
        game.incTimeTaken();
        m_timer = TICK_RATE;
        CStates &states = game.getMap().states();
        uint16_t timeout = states.getU(TIMEOUT);
        if (timeout == 1)
        {
            game.killPlayer();
            if (game.isGameOver())
            {
                game.setMode(CGame::MODE_GAMEOVER);
                changeMoodMusic(CGame::MODE_GAMEOVER);
            }
            else
            {
                beginLevelIntro(CGame::MODE_TIMEOUT);
                m_timer = TICK_RATE;
            }
        }
        else if (timeout > 0)
        {
            if (timeout <= 15)
            {
                game.playSound(SOUND_BEEP);
            }
            states.setU(TIMEOUT, timeout - 1);
        }
    }
}

/**
 * @brief Calculate Special Frame for Special Case Animations (Sprites)
 *
 * @param sprite
 * @return CFrame*
 */
CFrame *CGameMixin::calcSpecialFrame(const sprite_t &sprite)
{
    if (RANGE(sprite.attr, ATTR_IDLE_MIN, ATTR_IDLE_MAX))
    {
        CFrameSet &tiles = *m_tiles;
        return tiles[sprite.tileID];
    }
    int saim = 0;
    if (sprite.tileID < TILES_TOTAL_COUNT)
    {
        // safeguard
        saim = sprite.aim;
        const TileDef &def = getTileDef(sprite.tileID);
        if (def.type == TYPE_DRONE)
        {
            saim &= 1;
        }
    }
    CFrameSet &animz = *m_animz;
    // actor freeze mechanic (M1): held frame replaces the live animz math
    if (sprite.heldAnim != 0xffff)
    {
        return animz[sprite.heldAnim];
    }
    if (sprite.tileID == TILES_EGG_WHOLE)
    {
        return animz[ANIMZ_EGG_HATCH + sprite.frame];
    }
    else
    {
        const animzInfo_t info = m_animator->getSpecialInfo(sprite.tileID);
        return animz[saim * info.frames + info.base + info.offset];
    }
}

/**
 * @brief Set Texture Width
 *
 * @param w
 */
void CGameMixin::setWidth(int w)
{
    _WIDTH = w;
}

/**
 * @brief Set Texture Height
 *
 * @param h
 */
void CGameMixin::setHeight(int h)
{
    _HEIGHT = h;
}

/**
 * @brief Start Level Intro
 *
 * @param mode  MODE_INTRO, MODE_RESTART or MODE_TIMEOUT
 */
void CGameMixin::beginLevelIntro(CGame::GameMode mode)
{
    LOGI("beginLevelIntro: %d", mode);
    {
        std::lock_guard<std::mutex> guard(m_mutex);
        // No event state survives a level (re)load: timeout restarts and
        // menu-driven new games reach here without the nextLevel()/
        // restartLevel()/restartGame() clears (BUG 2026-12-05,
        // docs/bugs/event-queue-level-switch-2026-12-05.md).
        m_currentEvent = EVENT_NONE;
        m_eventCountdown = 0;
        // a stale deferred completion (e.g. fx toggled off mid-window)
        // must not ride into the freshly loaded level
        m_pendingSwitch = PENDING_NONE;
        startCountdown(COUNTDOWN_INTRO);
        m_game->loadLevel(mode);
    }
    centerCamera();
    clearVisualStates();
}

/**
 * @brief Clear Visual Cue Indicators reset all to zero
 *
 */
void CGameMixin::clearVisualStates()
{
    m_visualStates.rGoalCount = 0;
    m_visualStates.rLives = 0;
    m_visualStates.rSugar = 0;
    m_visualStates.sugarFx = 0;
    memset(m_visualStates.sugarCubes, '\0', sizeof(m_visualStates.sugarCubes));
}

void CGameMixin::initUI()
{
    const int BTN_SIZE = 32;
    m_ui.setMargin(FONT_SIZE);
    std::vector<button_t> buttons{
        {.id = AIM_UP, .x = BTN_SIZE, .y = 0, .width = BTN_SIZE, .height = BTN_SIZE, .text = "", .color = WHITE},
        {.id = AIM_LEFT, .x = 0, .y = BTN_SIZE, .width = BTN_SIZE, .height = BTN_SIZE, .text = "", .color = WHITE},
        {.id = AIM_DOWN, .x = BTN_SIZE, .y = BTN_SIZE, .width = BTN_SIZE, .height = BTN_SIZE, .text = "", .color = WHITE},
        {.id = AIM_RIGHT, .x = BTN_SIZE * 2, .y = BTN_SIZE, .width = BTN_SIZE, .height = BTN_SIZE, .text = "", .color = WHITE},
    };
    for (const auto &btn : buttons)
    {
        m_ui.addButton(btn);
    }
}

int CGameMixin::whichButton(CGameUI &ui, int x, int y)
{
    const int baseX = getWidth() - ui.width() - ui.margin();
    const int baseY = getHeight() - ui.height() - ui.margin();
    for (const auto &btn : ui.buttons())
    {
        if (RANGE(x, baseX + btn.x, baseX + btn.x + btn.width) &&
            RANGE(y, baseY + btn.y, baseY + btn.y + btn.height))
        {
            return btn.id;
        }
    }
    return INVALID;
}

void CGameMixin::setQuiet(bool state)
{
    m_quiet = state;
    CGame::getGame()->setQuiet(state);
}