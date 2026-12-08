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

#ifdef USE_QFILE
#include <cstddef>
#include <QTimer>
#endif
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include <unordered_map>
#include <mutex>
#include "colormap.h"
#include "engine.h"
#include "game.h"
#include "gameui.h"
#include "rect.h"
#include "color.h"
#include "colormasks.h"
#include "shared/FileWrap.h"

class CActor;
class CFrameSet;
class CFrame;
class CMapArch;
class CAnimator;
class IMusic;
class CRecorder;
class EngineSW;

class CGameMixin
{
    friend class EngineSW;

public:
    explicit CGameMixin();
    virtual ~CGameMixin();
    virtual void init(CMapArch *maparch, const int index);
    bool isWithin(int val, int min, int max);
    void enableHiScore();
    void setSkill(uint8_t skill);
    static int tickRate();
    void setWidth(int w);
    void setHeight(int h);

#ifdef USE_QFILE
protected slots:
#else
    // non-Qt build: without a label these members silently inherit the
    // preceding `public:`. Explicit here — and the divergence from the Qt
    // branch (protected slots) is load-bearing: engine.cpp calls these
    // from outside the class. See gamemixin.audit.md USE_QFILE finding.
public:
#endif
    virtual void mainLoop();
    void changeZoom();
    virtual void save() = 0;
    virtual void load() = 0;
    void setQuiet(bool state);

public:
    enum
    {
        MAX_NAME_LENGTH = 16
    };

    struct hiscore_t
    {
        int32_t score;
        int32_t level;
        char name[MAX_NAME_LENGTH];
    };

    // clamped so a bogus index can never index m_hiscores out of bounds (audit)
    hiscore_t &getHiScoreAtIndex(int i) { return m_hiscores[i < 0 ? 0 : (i >= static_cast<int>(MAX_SCORES) ? MAX_SCORES - 1 : i)]; }
    int scoreRank() { return m_scoreRank; }
    bool recordScore() { return m_recordScore; }
    std::vector<std::string> &helptext() { return m_helptext; }

protected:
    // shared constants: single home is EngineConst in engine.h (Step 2)
    static constexpr auto ANIMZ_INSECT1_FRAMES = EngineConst::ANIMZ_INSECT1_FRAMES;
    static constexpr auto BUTTON_PRESSED = EngineConst::BUTTON_PRESSED;
    static constexpr auto BUTTON_RELEASED = EngineConst::BUTTON_RELEASED;
    static constexpr auto CARET_SPEED = EngineConst::CARET_SPEED;
    static constexpr auto COUNTDOWN_INTRO = EngineConst::COUNTDOWN_INTRO;
    static constexpr auto COUNTDOWN_RESTART = EngineConst::COUNTDOWN_RESTART;
    static constexpr auto EVENT_COUNTDOWN_DELAY = EngineConst::EVENT_COUNTDOWN_DELAY;
    static constexpr auto FAZ_INV_BITSHIFT = EngineConst::FAZ_INV_BITSHIFT;
    static constexpr auto FONT_SIZE = EngineConst::FONT_SIZE;
    static constexpr auto GAME_MENU_COOLDOWN = EngineConst::GAME_MENU_COOLDOWN;
    static constexpr auto HEALTHBAR_CLASSIC = EngineConst::HEALTHBAR_CLASSIC;
    static constexpr auto HEALTHBAR_HEARTHS = EngineConst::HEALTHBAR_HEARTHS;
    static constexpr auto HISCORE_DELAY = EngineConst::HISCORE_DELAY;
    static constexpr auto IDLE_ACTIVATION = EngineConst::IDLE_ACTIVATION;
    static constexpr auto INDEX_PLAYER_DEAD = EngineConst::INDEX_PLAYER_DEAD;
    static constexpr auto INSECT1_MAX_OFFSET = EngineConst::INSECT1_MAX_OFFSET;
    static constexpr auto INTERLINES = EngineConst::INTERLINES;
    static constexpr auto INTRO_DELAY = EngineConst::INTRO_DELAY;
    static constexpr auto INVALID = EngineConst::INVALID;
    static constexpr auto KEY_NO_REPETE = EngineConst::KEY_NO_REPETE;
    static constexpr auto KEY_PRESSED = EngineConst::KEY_PRESSED;
    static constexpr auto KEY_RELEASED = EngineConst::KEY_RELEASED;
    static constexpr auto KEY_REPETE_DELAY = EngineConst::KEY_REPETE_DELAY;
    static constexpr auto MAX_IDLE_CYCLES = EngineConst::MAX_IDLE_CYCLES;
    static constexpr auto MAX_SCORES = EngineConst::MAX_SCORES;
    static constexpr auto MIN_WIDTH_FULL = EngineConst::MIN_WIDTH_FULL;
    static constexpr auto MSG_COUNTDOWN_DELAY = EngineConst::MSG_COUNTDOWN_DELAY;
    static constexpr auto PLAYER_BOAT_FRAME = EngineConst::PLAYER_BOAT_FRAME;
    static constexpr auto PLAYER_DOWN_INDEX = EngineConst::PLAYER_DOWN_INDEX;
    static constexpr auto PLAYER_FRAMES = EngineConst::PLAYER_FRAMES;
    static constexpr auto PLAYER_IDLE_BASE = EngineConst::PLAYER_IDLE_BASE;
    static constexpr auto PLAYER_TOTAL_FRAMES = EngineConst::PLAYER_TOTAL_FRAMES;
    static constexpr auto SAVENAME_PTR_OFFSET = EngineConst::SAVENAME_PTR_OFFSET;
    static constexpr auto SCREEN_SHAKES = EngineConst::SCREEN_SHAKES;
    static constexpr auto SUGAR_CUBES = EngineConst::SUGAR_CUBES;
    static constexpr auto TICK_RATE = EngineConst::TICK_RATE;
    static constexpr auto TILE_SIZE = EngineConst::TILE_SIZE;
    static constexpr auto TRAP_MSG_COUNTDOWN_DELAY = EngineConst::TRAP_MSG_COUNTDOWN_DELAY;
    static constexpr auto Y_STATUS = EngineConst::Y_STATUS;

    enum KeyCode : uint8_t
    {
        Key_A,
        Key_N = Key_A + 13,
        Key_Y = Key_A + 24,
        Key_Z = Key_A + 25,
        Key_Space,
        Key_0,
        Key_9 = Key_0 + 9,
        Key_Period,
        Key_BackSpace,
        Key_Enter,
        Key_Escape,
        Key_F1,
        Key_F2,
        Key_F3,
        Key_F4,
        Key_F5,
        Key_F6,
        Key_F7,
        Key_F8,
        Key_F9,
        Key_F10,
        Key_F11,
        Key_F12,
        Key_Count
    };

    enum Prompt
    {
        PROMPT_NONE,
        PROMPT_ERASE_SCORES,
        PROMPT_RESTART_GAME,
        PROMPT_LOAD,
        PROMPT_SAVE,
        PROMPT_HARDCORE,
        PROMPT_TOGGLE_MUSIC,
    };

    enum
    {
        JOY_AIMS = 4,
    };

    // level-transition hide window: the completion action deferred until
    // the closing overlay finishes (docs/plans/level-transition-fx-plan.md)
    enum PendingSwitch : int
    {
        PENDING_NONE = 0,
        PENDING_NEXT,
        PENDING_CHUTE,
        PENDING_SUMMARY,
    };

    enum Button
    {
        BUTTON_A = 0,
        BUTTON_B,
        BUTTON_X,
        BUTTON_Y,
        BUTTON_BACK,
        BUTTON_GUIDE,
        BUTTON_START,
        LEFTSTICK,
        RIGHTSTICK,
        LEFTSHOULDER,
        RIGHTSHOULDER,
        Button_Count,
        DPAD_UP = 12,
        DPAD_DOWN = 13,
        DPAD_LEFT = 14,
        DPAD_RIGHT = 15,
    };

    uint8_t m_keyStates[Key_Count];
    uint8_t m_keyRepeters[Key_Count];

    // level summary: only accept a press that started after the last one was
    // consumed (guards keys held over from the level-exit transition)
    bool m_summaryKeyReleased = true;

    // single-home the gather types (P5c): the mixin used to redeclare
    // mirrors of Engine::cameraContext_t / Engine::sprite_t; EngineSW's
    // using-aliases then resolve to the same types as the base.
    using cameraContext_t = Engine::cameraContext_t;

    using viewGeometry_t = Engine::viewGeometry_t;

    using sprite_t = Engine::sprite_t;

    using visualCues_t = Engine::visualCues_t;

    struct visualStates_t
    {
        int rGoalCount = 0;
        int rLives = 0;
        int rSugar = 0;
        int sugarFx = 0;
        uint8_t sugarCubes[SUGAR_CUBES] = {};
    };

    struct message_t
    {
        int scaleX = 0;
        int scaleY = 0;
        int baseY = 0;
        Color color = {};
        std::string lines[3];
    };

    hiscore_t m_hiscores[MAX_SCORES] = {};
    uint8_t m_joyState[JOY_AIMS] = {};
    uint8_t m_vjoyState[JOY_AIMS] = {};
    uint8_t m_buttonState[Button_Count] = {};
    uint32_t m_ticks = 0;
    CAnimator *m_animator;
    std::unique_ptr<CFrameSet> m_tiles;
    std::unique_ptr<CFrameSet> m_animz;
    std::unique_ptr<CFrameSet> m_users;
    std::unique_ptr<CFrameSet> m_sheet0;
    std::unique_ptr<CFrameSet> m_sheet1;
    std::unique_ptr<CFrameSet> m_sheet2;
    std::unique_ptr<CFrameSet> m_fxSheet; // extended fx; null => fx draw no-ops
    std::unique_ptr<CFrameSet> m_uisheet;
    std::unique_ptr<CFrameSet> m_layerTiles;
    std::vector<uint8_t> m_fontData;
    CGame *m_game = nullptr;
    CMapArch *m_maparch = nullptr;
    std::unique_ptr<CRecorder> m_recorder;
    std::vector<std::string> m_helptext;
    int m_playerFrameOffset = 0;
    int m_healthRef = 0;
    int m_countdown = 0;
    // deferred level-completion switch during the transition hide window;
    // deliberately NOT serialized (restore self-heals: the still-true
    // closure re-arms the window)
    int m_pendingSwitch = PENDING_NONE;
    int m_scoreRank = INVALID;
    bool m_recordScore = false;
    bool m_zoom = false;
    bool m_assetPreloaded = false;
    bool m_scoresLoaded = false;
    bool m_hiscoreEnabled = false;
    bool m_summaryEnabled = false;
    bool m_paused = false;
    int m_musicMuted = false; // Note: this has to be an int
    Prompt m_prompt = PROMPT_NONE;
    int m_optionCooldown = 0;
    // bool m_gameMenuActive = false;
    int m_gameMenuCooldown = 0;
    int m_cx = 0;
    int m_cy = 0;
    int m_healthBar = HEALTHBAR_CLASSIC;
    int m_currentEvent = 0;
    int m_eventCountdown = 0;
    int m_timer = 0;
    bool m_timeHalfTick = false; // F4 urgent-beep half-slot (runtime only)
    int _WIDTH = 0;
    int _HEIGHT = 0;
    ColorMaps m_colormaps;
    visualStates_t m_visualStates;
    CGameUI m_ui;
    CFileWrap m_recorderFile;
    bool m_quiet = false;
    std::mutex m_mutex;

    // drawing helpers that stayed in the mixin (helper membership rule);
    // flashScreen/tintTelegraphTile/plotLine/tile2Frame moved to EngineSW
    CFrame *calcSpecialFrame(const sprite_t &sprite);
    void nextLevel();
    void restartLevel();
    void restartGame();
    // level transition fx: defer/run the completion action (plan Step 2)
    void armExitTransition(int action);
    void runPendingSwitch();
    void startCountdown(int f = 1);
    int rankUserScore();
    bool inputPlayerName();
    bool handleInputString(char *inputDest, const size_t limit);
    message_t getEventText(const int baseY);
    void manageCurrentEvent();
    void manageTimer();
    void clearScores();
    void clearKeyStates();
    void clearJoyStates();
    void clearButtonStates();
    void manageGamePlay();
    void stepGamePlay(const uint8_t *joyState); // one MODE_PLAY sim tick
    void advancePlayerPhase(const uint8_t *joyState); // P5a §2.2 advance()
    void handleFunctionKeys();
    void handleFunctionKeys_Game(int k);
    void handleFunctionKeys_General(int k);
    bool handlePrompts();
    void centerCamera();
    void moveCamera();
    int cameraSpeed() const;
    // live dynamic-viewport geometry from mixin state (m_cx/m_cy,
    // _WIDTH/_HEIGHT, current map)
    viewGeometry_t viewGeometry() const;
    void beginLevelIntro(CGame::GameMode mode);
    void clearVisualStates();
    void initUI();
    int whichButton(CGameUI &ui, int x, int y);

    constexpr inline uint32_t
    fazFilter(const int bitShift) const
    {
        return (0xff >> bitShift) << 16 |
               (0xff >> bitShift) << 8 |
               0xff >> bitShift;
    }

    inline int getWidth() const
    {
        return _WIDTH;
    }
    inline int getHeight() const
    {
        return _HEIGHT;
    }

    virtual void preloadAssets() = 0;
    virtual void sanityTest() = 0;
    virtual bool loadScores() = 0;
    virtual bool saveScores() = 0;
    virtual bool read(IFile &sfile, std::string &name);
    virtual bool write(IFile &tfile, const std::string &name);
    virtual void stopMusic() = 0;
    virtual void startMusic() = 0;
    virtual void setZoom(bool zoom);
    virtual void openMusicForLevel(int i) = 0;
    virtual void setupTitleScreen() = 0;
    virtual void takeScreenshot() = 0;
    virtual void toggleFullscreen() = 0;
    virtual void manageTitleScreen() = 0;
    virtual void toggleGameMenu() = 0;
    virtual bool manageGameMenu() = 0;
    virtual void manageOptionScreen() = 0;
    virtual void manageUserMenu() = 0;
    virtual void manageLevelSummary() = 0;
    virtual void initLevelSummary() = 0;
    virtual void changeMoodMusic(CGame::GameMode mode) = 0;
    virtual void manageSkillMenu() = 0;
    virtual void manageSplash() = 0;

private:
    void stopRecorder();
    void recordGame();
    void playbackGame();
};
