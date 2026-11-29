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
    using EngineConst::ANIMZ_INSECT1_FRAMES;
    using EngineConst::BUTTON_PRESSED;
    using EngineConst::BUTTON_RELEASED;
    using EngineConst::CARET_SPEED;
    using EngineConst::COUNTDOWN_INTRO;
    using EngineConst::COUNTDOWN_RESTART;
    using EngineConst::EVENT_COUNTDOWN_DELAY;
    using EngineConst::FAZ_INV_BITSHIFT;
    using EngineConst::FONT_SIZE;
    using EngineConst::GAME_MENU_COOLDOWN;
    using EngineConst::HEALTHBAR_CLASSIC;
    using EngineConst::HEALTHBAR_HEARTHS;
    using EngineConst::HISCORE_DELAY;
    using EngineConst::IDLE_ACTIVATION;
    using EngineConst::INDEX_PLAYER_DEAD;
    using EngineConst::INSECT1_MAX_OFFSET;
    using EngineConst::INTERLINES;
    using EngineConst::INTRO_DELAY;
    using EngineConst::INVALID;
    using EngineConst::KEY_NO_REPETE;
    using EngineConst::KEY_PRESSED;
    using EngineConst::KEY_RELEASED;
    using EngineConst::KEY_REPETE_DELAY;
    using EngineConst::MAX_IDLE_CYCLES;
    using EngineConst::MAX_SCORES;
    using EngineConst::MIN_WIDTH_FULL;
    using EngineConst::MSG_COUNTDOWN_DELAY;
    using EngineConst::PLAYER_BOAT_FRAME;
    using EngineConst::PLAYER_DOWN_INDEX;
    using EngineConst::PLAYER_FRAMES;
    using EngineConst::PLAYER_IDLE_BASE;
    using EngineConst::PLAYER_TOTAL_FRAMES;
    using EngineConst::SAVENAME_PTR_OFFSET;
    using EngineConst::SCREEN_SHAKES;
    using EngineConst::SUGAR_CUBES;
    using EngineConst::TICK_RATE;
    using EngineConst::TILE_SIZE;
    using EngineConst::TRAP_MSG_COUNTDOWN_DELAY;
    using EngineConst::Y_STATUS;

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

    struct cameraContext_t
    {
        int mx;
        int ox;
        int my;
        int oy;
    };

    struct sprite_t
    {
        int16_t x;
        int16_t y;
        uint16_t tileID;
        uint8_t aim;
        uint8_t attr;
        uint8_t frame;
    };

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
    int _WIDTH = 0;
    int _HEIGHT = 0;
    ColorMaps m_colormaps;
    visualStates_t m_visualStates;
    CGameUI m_ui;
    CFileWrap m_recorderFile;
    bool m_quiet = false;
    std::mutex m_mutex;

    // drawing helpers that stayed in the mixin (helper membership rule)
    void flashScreen(CFrame &bitmap);
    void tintTelegraphTile(CFrame &bitmap, int tx, int ty, int viewLeft, int viewTop);
    void plotLine(CFrame &frame, int x0, int y0, const int x1, const int y1, const Color color);
    CFrame *tile2Frame(const uint16_t tileID, ColorMask &colorMask, std::unordered_map<uint32_t, uint32_t> *&colorMap);
    CFrame *calcSpecialFrame(const sprite_t &sprite);
    void nextLevel();
    void restartLevel();
    void restartGame();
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
    void handleFunctionKeys();
    void handleFunctionKeys_Game(int k);
    void handleFunctionKeys_General(int k);
    bool handlePrompts();
    void centerCamera();
    void moveCamera();
    int cameraSpeed() const;
    void gatherSprites(std::vector<sprite_t> &sprites, const cameraContext_t &context);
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
