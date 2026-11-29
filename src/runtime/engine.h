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
#pragma once
#include "shared/interfaces/ISound.h"
#include "color.h"
#include "colormasks.h"
#include <cstdint>
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>
#include "animator.h"
#include "colormap.h"
#include "summary.h"
#include "rect.h"

class CMenu;
class CGame;
class CGameUI;
class CFrame;
class CAnimator;
class MenuManager;
class CGameMixin;

// Single home for the constants Engine and CGameMixin used to redeclare with
// identical values (renderer split Step 2, exploration plan F3). Values must
// not change; both classes expose them via using-declarations.
namespace EngineConst
{
    // Named enums: cpptools/MSVC frontend cannot resolve qualified names of
    // enumerators of unnamed enums (IntelliSense false positive). Unscoped,
    // so the names leak into EngineConst exactly as before.
    enum U32 : uint32_t
    {
        FONT_SIZE = 8,
        TICK_RATE = 24, // 1s
        KEY_PRESSED = 1,
        KEY_RELEASED = 0,
        BUTTON_PRESSED = 1,
        BUTTON_RELEASED = 0,
        INTRO_DELAY = 3 * TICK_RATE,
        HISCORE_DELAY = 5 * TICK_RATE,
        EVENT_COUNTDOWN_DELAY = TICK_RATE,
        MSG_COUNTDOWN_DELAY = 6 * TICK_RATE,
        TRAP_MSG_COUNTDOWN_DELAY = 2 * TICK_RATE,
        TILE_SIZE = 16,
        COUNTDOWN_INTRO = 1,
        COUNTDOWN_RESTART = 2,
        GAME_MENU_COOLDOWN = 10,
        MAX_SCORES = 18,
        KEY_REPETE_DELAY = 5,
        KEY_NO_REPETE = 1,
        SAVENAME_PTR_OFFSET = 8,
        CARET_SPEED = 8,
        INTERLINES = 2,
        Y_STATUS = 2,
        PLAYER_FRAMES = 8,
        PLAYER_DOWN_INDEX = 8,
        PLAYER_TOTAL_FRAMES = 45,
        PLAYER_BOAT_FRAME = 44,
        PLAYER_IDLE_BASE = 0x28,
        ANIMZ_INSECT1_FRAMES = 8,
        INSECT1_MAX_OFFSET = 7,
        FAZ_INV_BITSHIFT = 1,
        INDEX_PLAYER_DEAD = 4,
        HEALTHBAR_CLASSIC = 0,
        HEALTHBAR_HEARTHS = 1,
    };

    enum I32 : int32_t
    {
        MAX_IDLE_CYCLES = 0x100,
        IDLE_ACTIVATION = 0x40,
        MIN_WIDTH_FULL = 320,
        SUGAR_CUBES = 5,
        SCREEN_SHAKES = 4,
        INVALID = -1,
    };
}

struct EngineState
{
    bool m_paused = false;
    int m_prompt = 0;
    int m_musicMuted = 0;
    int m_currentEvent = 0;
    int m_playerFrameOffset = 0;
    int m_cx = 0;
    int m_cy = 0;
    int m_countdown = 0;
};

class Engine
{
public:
    virtual ~Engine() {};

    virtual void resize(int width, int height)
    {
        m_width = width;
        m_height = height;
    }

    void updateEngineState(const EngineState &state)
    {
        m_state = state;
    }

    // virtual
    virtual void drawScreen() = 0;
    virtual void updateColorMaps(const ColorMaps &colormaps) = 0;
    virtual void drawMenu(CMenu &menu, const int baseX, const int baseY) = 0;
    virtual void drawRect(const rect_t &rect, const Color &color, const bool fill) = 0;
    virtual void drawFont(const int x, const int y, const char *text, const Color color = WHITE, const int scaleX = 1, const int scaleY = 1, const Color bgcolor = BLACK) = 0;
    virtual int drawTitlePix(int offsetY) = 0;
    virtual void drawSplash() = 0;
    virtual void fazeScreen(int str) = 0;

    // present the backend's accumulated frame (SDL_RenderPresent for HW,
    // CFrame blit for SW); base is a no-op.
    virtual void presentFrame() {}

    // dispatch (virtual: EngineSW overrides these to render into the
    // stashed scene target; the base bodies draw via the abstract
    // primitives, which is the shared HW scene logic)
    virtual void drawPreScreen();
    virtual void drawLevelIntro();
    void drawTest();
    void drawSkillMenu();
    void drawLevelSummary();
    void drawUserMenu();
    virtual void drawScores();
    virtual void drawHelpScreen();
    void drawOptions();
    void drawVirtualKeyboard(const std::string &title, std::string &buffer);
    virtual void drawUI(CGameUI &ui);
    void drawTitleScreen(const char *scroll);

    // helper
    void initLevelSummary();

    void setTicks(const uint64_t ticks)
    {
        m_ticks = ticks;
    }

    // lazily constructed; engine.h stays free of gameui.h for the Qt host
    CGameUI *virtualKeyboard();

    enum
    {
        SPLASH_DURATION = 60 + 12,
    };

protected:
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

    enum
    {
        MENU_ITEM_NEW_GAME = 0x100,
        MENU_ITEM_LOAD_GAME,
        MENU_ITEM_SAVE_GAME,
        MENU_ITEM_SKILL,
        MENU_ITEM_LEVEL,
        MENU_ITEM_HISCORES,
        MENU_ITEM_MUSIC,
        MENU_ITEM_MUSIC_VOLUME,
        MENU_ITEM_SND_VOLUME,
        MENU_ITEM_OPTIONS,
        MENU_ITEM_X_AXIS_SENTIVITY,
        MENU_ITEM_Y_AXIS_SENTIVITY,
        MENU_ITEM_RESOLUTION,
        MENU_ITEM_FULLSCREEN,
        MENU_ITEM_RETURN_MAIN,
        MENU_ITEM_RETURN_TO_GAME,
        MENU_ITEM_SELECT_USER,
        MENU_ITEM_MAINMENU_BAR,
        MENU_ITEM_SKILLGROUP,
        MENU_ITEM_QUIT,
        MENUBAR_OPTIONS = 0,
        MENUBAR_CREDITS,
        MENUBAR_HISCORES,
        DEFAULT_OPTION_COOLDOWN = 3,
        MAX_OPTION_COOLDOWN = 4,
        SCALE2X = 2,
        PIXEL_SCALE = 2,
#ifndef VK_SPACE // prevent symbol collision on msvc
        VK_SPACE = ' ',
#endif
        VK_ENTER = '\n',
        VK_BACKSPACE = 8,
    };

    enum : uint32_t
    {
        MAX_NAME_LENGTH = 16,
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

public:
    // shared scene vocabulary (renderer split Step 7): referenced by the
    // public scene API; CGameMixin aliases these instead of redefining.
    struct visualStates_t
    {
        int rGoalCount = 0;
        int rLives = 0;
        int rSugar = 0;
        int sugarFx = 0;
        uint8_t sugarCubes[SUGAR_CUBES] = {};
    };

    struct cameraContext_t
    {
        int mx = 0;
        int ox = 0;
        int my = 0;
        int oy = 0;
    };

    struct sprite_t
    {
        int16_t x = 0;
        int16_t y = 0;
        uint16_t tileID = 0;
        uint8_t aim = 0;
        uint8_t attr = 0;
        uint8_t frame = 0;
    };

    struct visualCues_t
    {
        bool diamondShimmer = false;
        bool livesShimmer = false;
    };

    struct message_t
    {
        int scaleX = 0;
        int scaleY = 0;
        int baseY = 0;
        Color color = {};
        std::string lines[3];
    };

    struct hiscore_t
    {
        int32_t score = 0;
        int32_t level = 0;
        char name[MAX_NAME_LENGTH] = {};
    };

protected:
    uint64_t m_ticks = 0;
    CGame *m_game = nullptr;
    visualStates_t m_visualStates;
    EngineState m_state;

    int m_width = 0;
    int m_height = 0;
    MenuManager *m_menus = nullptr;
    CAnimator *m_animator = nullptr;
    CGameMixin *m_gameMixin = nullptr;
    std::vector<std::vector<std::string>> m_assetFiles;
    Summary m_summary;
    std::unique_ptr<CGameUI> m_virtualKeyboard;

    inline int getWidth()
    {
        return m_width;
    }

    inline int getHeight()
    {
        return m_height;
    }

    void setAssetFiles(const std::vector<std::vector<std::string>> &assetFiles)
    {
        m_assetFiles = assetFiles;
    }

    // internal
    void initVirtualKeyboard();

    // shared
    void gatherSprites(std::vector<sprite_t> &sprites, const cameraContext_t &context);
    void resizeGameMenu();
    message_t getEventText(const int baseY);
};
