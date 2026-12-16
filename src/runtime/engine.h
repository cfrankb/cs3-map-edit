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
class CBoss;
class CMap;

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
        SUMMARY_STEP_TICKS = 3,             // ~125 ms per level-summary 10 % step
        SUMMARY_HEADER_DWELL = TICK_RATE,   // header-only pause before counting
        SUMMARY_DONE_PAUSE = 2 * TICK_RATE, // settle pause after the time line
        TILE_SIZE = 16,
        CAMERA_SCALE = 2, // half-tile fixed-point scale of m_cx/m_cy camera coords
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
    // true while the level-transition hide window is armed (closing over
    // the completed level); false while the reveal window opens
    bool m_fxClosing = false;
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

    // staged level-summary reveal (see drawLevelSummary): true once the time
    // line is fully shown and the settle pause elapsed; the input side polls
    // it and can reveal everything at once with one fresh press
    bool summaryAnimDone() const;
    void skipLevelSummaryAnim()
    {
        m_summarySkipped = true;
    }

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
    static constexpr auto ANIMZ_INSECT1_FRAMES = EngineConst::ANIMZ_INSECT1_FRAMES;
    static constexpr auto BUTTON_PRESSED = EngineConst::BUTTON_PRESSED;
    static constexpr auto BUTTON_RELEASED = EngineConst::BUTTON_RELEASED;
    static constexpr auto CAMERA_SCALE = EngineConst::CAMERA_SCALE;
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
    static constexpr auto SUMMARY_DONE_PAUSE = EngineConst::SUMMARY_DONE_PAUSE;
    static constexpr auto SUMMARY_HEADER_DWELL = EngineConst::SUMMARY_HEADER_DWELL;
    static constexpr auto SUMMARY_STEP_TICKS = EngineConst::SUMMARY_STEP_TICKS;
    static constexpr auto TICK_RATE = EngineConst::TICK_RATE;
    static constexpr auto TILE_SIZE = EngineConst::TILE_SIZE;
    static constexpr auto TRAP_MSG_COUNTDOWN_DELAY = EngineConst::TRAP_MSG_COUNTDOWN_DELAY;
    static constexpr auto Y_STATUS = EngineConst::Y_STATUS;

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
        // P3 (D30 R3): world-px draw position (CActor::pxDraw*), no longer
        // a tile index; tile-space consumers (attr lookups) use the actor
        int16_t x = 0;
        int16_t y = 0;
        uint16_t tileID = 0;
        uint8_t aim = 0;
        uint8_t attr = 0;
        uint8_t frame = 0;
        // actor freeze mechanic (M1): frozen = grey the sprite; heldAnim =
        // animation frame to draw instead of the live lookup (0xffff ==
        // CAnimator::NO_ANIMZ: keep live animation, grey only)
        bool frozen = false;
        uint16_t heldAnim = 0xffff;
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

    // Dynamic viewport camera geometry (dynamic viewport plan Step 1):
    // single home of the half-tile parity math both viewport passes and
    // the camera used to recompute. Origin semantics pinned by
    // docs/spec/gamespec/extended-fx.md R2. cx/cy are half-tile fixed
    // point (m_cx/m_cy); viewWidth/Height are the backend's own logical
    // view size (each backend passes the source it already used).
    struct viewGeometry_t
    {
        int mx = 0;
        int ox = 0;
        int my = 0;
        int oy = 0;
        int maxRows = 0;
        int maxCols = 0;
        int rows = 0; // min(maxRows, mapHeight)
        int cols = 0; // min(maxCols, mapWidth)
        int halfOffset = TILE_SIZE / 2;
        int viewRows = 0; // rows + oy (draw extents)
        int viewCols = 0; // cols + ox
        int fxLeft = 0;   // spec R2 view origin
        int fxTop = 0;
    };

    // shared (public static like calcViewGeometry: CGameMixin is not a
    // derived class but calls these)
    // §2.2 gather(), actor dialect (P5c): the one monster-gather body the
    // backends share; bounds come from the caller's viewGeometry.
    static void gatherActors(std::vector<sprite_t> &sprites, CGame &game, const CMap &map,
                             int cols, int rows, const cameraContext_t &context);

    static viewGeometry_t calcViewGeometry(const int cx, const int cy,
                                           const int viewWidth, const int viewHeight,
                                           const int mapWidth, const int mapHeight);

    // screen shake (feedback-cues G1; hw-sw cue parity gap 1): deterministic
    // viewport offset from camera-clock parity -- no RNG, recorder/ctest
    // determinism preserved (follows the SW shiftLEFT precedent). Single home
    // for both viewport passes; callers feed the S_SHAKE_*/S_TIME_TAKEN stats.
    static void calcShake(const int magnitude, const int timer, const int clock,
                          int &sx, int &sy)
    {
        sx = 0;
        sy = 0;
        if (!timer || !magnitude)
            return;
        sx = magnitude * ((clock & 1) ? 1 : -1);
        sy = magnitude * ((clock & 2) ? 1 : -1);
    }

    // P3 pixel transit (D30 R3): screen origin for a mover's world-px draw
    // position (CActor::pxDraw*). Applies the same half-tile parity rule as
    // the tile loop's viewportEdgeRect/spriteOrigin on the sprite's CURRENT
    // cell, so a non-transiting actor's pixels are identical to the old
    // cell-based placement. Micro-diff (accepted, P3 notes): mid-transit an
    // actor entering the first visible cell at odd parity steps by the
    // parity half-tile like any tile-locked sprite did.
    static void spritePxOrigin(const viewGeometry_t &g, const int worldX, const int worldY,
                               int &sx, int &sy)
    {
        const int cx = (worldX >> 4) - g.mx;
        sx = cx * TILE_SIZE + (worldX & 15);
        if (cx && g.ox)
            sx -= g.halfOffset;
        const int cy = (worldY >> 4) - g.my;
        sy = cy * TILE_SIZE + (worldY & 15);
        if (cy && g.oy)
            sy -= g.halfOffset;
    }

    // camera scroll model toggle (camera plan Step 4): off (default) =
    // faithful single-axis Y-priority staircase; on = X and Y step
    // simultaneously when the player moves diagonally
    static void setCameraSimulDiagonal(const bool on) { s_cameraSimulDiagonal = on; }
    static bool cameraSimulDiagonal() { return s_cameraSimulDiagonal; }

    // Level transition effects (docs/plans/level-transition-fx-plan.md):
    // tri-state switch for the playfield window that opens a level
    // (reveal, armed at MODE_PLAY entry) and closes it (hide, armed at
    // level completion). Default FX_NONE = today's behavior.
    enum ScreenFx : uint8_t
    {
        FX_NONE,
        FX_SHUTTER,
        FX_DISSOLVE,
    };
    static void setScreenFx(const ScreenFx fx) { s_screenFx = fx; }
    static ScreenFx screenFx() { return s_screenFx; }

    // calibration knobs, ticks of TICK_RATE (spec 50 Hz counts converted
    // once at config parse; see plan Step 5). Clamped to >= 1 so an armed
    // window can never be zero-length.
    static void setScreenFxShutter(const int openTicks, const int closeTicks, const int slats);
    static void setScreenFxDissolve(const int revealTicks, const int coverTicks, const int churnTicks);
    // armed window length for the direction: opening = reveal, closing = hide
    static int screenFxTicks(const bool opening);
    // dissolve closing window: ticks spent scattering cover before the churn hold
    static int screenFxDissolveCoverTicks() { return s_dissolveCover; }
    static int screenFxSlats() { return s_shutterSlats; }
    // churn hold animation (cover-tile stand-in: scrolling dark rows);
    // off by default — the stand-in reads as stray lines without real
    // cover tiles
    static void setScreenFxChurnAnim(const bool on) { s_churnAnim = on; }
    static bool screenFxChurnAnim() { return s_churnAnim; }

    // scatter pattern for the dissolve: per-row pass index (0..cols-1) at
    // which each cell is painted (cover) or uncovered (reveal); each row
    // is a permutation, so the field is fully covered after cols steps
    // with no cell twice (scatter, never a wipe). Seeded RNG is fx-local,
    // never g_randomz (gameplay determinism untouched).
    static void buildFxPermutations(int rows, int cols, uint32_t seed,
                                    std::vector<uint16_t> &coverPass,
                                    std::vector<uint16_t> &revealPass);

    // single camera bound rule (camera plan Step 2), shared by
    // centerCamera/moveCamera: dimTiles/viewTiles are tile counts,
    // pos is a half-tile camera coordinate clamped to [0, cameraMaxPos]
    static int cameraMaxPos(const int dimTiles, const int viewTiles)
    {
        const int scale = CAMERA_SCALE;
        const int hi = (dimTiles - viewTiles) * scale;
        return hi > 0 ? hi : 0;
    }
    static int clampCamera(const int pos, const int dimTiles, const int viewTiles)
    {
        const int hi = cameraMaxPos(dimTiles, viewTiles);
        return pos < 0 ? 0 : (pos > hi ? hi : pos);
    }

protected:
    // P5a player record core (identity_reconciliation.md §2.2): the state
    // axis of the hand-authored player seq records — the D17 slot map, one
    // 45-frame stride per user. STAND and FROZEN are phase-clock gates on
    // the mixin's advancePlayerPhase(), not states; the hurt/frozen/
    // colormap masks stay renderer overlays in each backend (D17, C8a).
    enum PlayerState : uint8_t
    {
        PLAYER_STATE_WALK = 0, // aim axis (AIM_UP..AIM_RIGHT) selects the row
        PLAYER_STATE_DEAD,     // INDEX_PLAYER_DEAD row
        PLAYER_STATE_TRAPPED,  // goal-less closure; art pins AIM_DOWN (D17)
        PLAYER_STATE_IDLE,     // phase derives from S_IDLE_TIME, not a count
        PLAYER_STATE_BOAT      // static frame (PLAYER_BOAT_FRAME)
    };

    // resolveFrame(record, state, aim, phase) — §2.2 function 2, player
    // dialect: the D17 state priority chain (order load-bearing) plus the
    // seq select. Returns the frame slot inside the user stride; the caller
    // adds PLAYER_TOTAL_FRAMES * userID. phase is the backend's mirrored
    // m_playerFrameOffset (P5 ruling 4 default: the serialized field stays).
    // game is passed in: EngineSW aliases the mixin's CGame pointer and the
    // Engine base copy only tracks the HW backend (engine_hw.cpp ctor).
    PlayerState playerAnimState(const CGame &game) const;
    uint16_t resolvePlayerFrame(const CGame &game, int phase) const;

    // §2.2 gather(), boss dialect: the per-frame draw plan shared by both
    // backends — aims-3 mirror anchor + camera cull + healthbar block. The
    // boss resolveFrame is already single-homed in
    // CBoss::currentFrame()/getCurrentSeq() (state -> boss_seq_t select,
    // aim-slot, phase); frameW/frameH are the resolved frame's pixel size
    // from the backend's sheet store (SW CFrame, HW Tile).
    struct bossDraw_t
    {
        bool mirrored;  // aims-3 twin: renderer flips horizontally
        bool visible;   // bRect overlaps sRect
        bool hpVisible; // show_details, sprite visible and hRect overlaps sRect
        rect_t bRect;   // sprite rect in the 8px boss-grid space
        rect_t sRect;   // camera window in the same space
        rect_t hRect;   // healthbar/name block (bosses.ini offsets)
        rect_t wbRect;  // walkbox probe rect (bosses.ini draw_walkbox)
        bool wbVisible; // wbRect overlaps sRect and the data asks for it
    };
    static bossDraw_t planBossDraw(const CBoss &boss, int frameW, int frameH,
                                   int mx, int my, int sx, int sy);

    static bool s_cameraSimulDiagonal; // see setCameraSimulDiagonal
    // level transition fx switch + knobs (see setScreenFx)
    static ScreenFx s_screenFx;
    static int s_shutterOpen;
    static int s_shutterClose;
    static int s_shutterSlats;
    static int s_dissolveReveal;
    static int s_dissolveCover;
    static int s_dissolveChurn;
    static bool s_churnAnim; // see setScreenFxChurnAnim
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
    // staged summary reveal state (see initLevelSummary/drawLevelSummary)
    uint64_t m_summaryBase = 0; // tick captured at reveal start
    bool m_summarySkipped = false;
    int m_summaryLastStep = -1;
    bool m_summaryJingled = false;
    static int summarySteps10(int value);
    int summaryTimeStep() const;
    int summaryTimeSteps() const;
    int summaryTotalSteps() const;
    bool summaryStepsDone() const; // ramp done, settle pause may remain
    void summarySoundFx(bool finalReveal) const;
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
    void resizeGameMenu();
    message_t getEventText(const int baseY);
};
