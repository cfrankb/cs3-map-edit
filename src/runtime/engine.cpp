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
#include "engine.h"
#include <algorithm>
#include <cstdio>
#include "menu.h"
#include "map.h"
#include "game.h"
#include "gamesfx.h"
#include "gamestats.h"
#include "statedata.h"
#include "attr.h"
#include "strhelper.h"
#include "states.h"
#include "menumanager.h"
#include "chars.h"
#include <cstring>
#include "gamemixin.h"
#include "joyaim.h"
#include "theme.h"
#include "tilesdata.h"
#include "boss.h"
#include "randomz.h"

namespace Engine_Private
{
    constexpr const int FONT_SIZE = 8;
}

using namespace Engine_Private;

// P5a player record core (identity_reconciliation.md §2.2): the state
// priority chain of the D17 enumeration — the order is load-bearing for the
// bit-exact port of the twin EngineSW/EngineHW branch chains.
Engine::PlayerState Engine::playerAnimState(const CGame &game) const
{
    if (!game.health())
        return PLAYER_STATE_DEAD;
    if (!game.goalCount() && game.isClosure())
        return PLAYER_STATE_TRAPPED;
    if (game.playerConst().getAim() == AIM_DOWN &&
        game.m_gameStats->get(S_IDLE_TIME) > IDLE_ACTIVATION)
        return PLAYER_STATE_IDLE;
    if (game.m_gameStats->get(S_BOAT) != 0 &&
        game.playerConst().getPU() == TILES_SWAMP)
        return PLAYER_STATE_BOAT;
    return PLAYER_STATE_WALK;
}

// resolveFrame for the hand-authored player record: seq select over the
// D17 slot map (walk rows aim*8, dead row INDEX_PLAYER_DEAD, idle
// PLAYER_IDLE_BASE, boat PLAYER_BOAT_FRAME). The phase arrives already
// wrapped by advancePlayerPhase; IDLE derives its frame from the
// S_IDLE_TIME stat verbatim (P5 ruling 2 default: bit-exact legacy blink).
uint16_t Engine::resolvePlayerFrame(const CGame &game, const int phase) const
{
    switch (playerAnimState(game))
    {
    case PLAYER_STATE_DEAD:
        return static_cast<uint16_t>(INDEX_PLAYER_DEAD * PLAYER_FRAMES + phase);
    case PLAYER_STATE_TRAPPED:
        return static_cast<uint16_t>(static_cast<int>(AIM_DOWN) * PLAYER_FRAMES + phase); // pins AIM_DOWN (ruling 3)
    case PLAYER_STATE_IDLE: {
        const int idleTime = game.m_gameStats->get(S_IDLE_TIME);
        return static_cast<uint16_t>(idleTime & 0x08 ? PLAYER_IDLE_BASE + ((idleTime >> 4) & 3)
                                                     : PLAYER_DOWN_INDEX);
    }
    case PLAYER_STATE_BOAT:
        return PLAYER_BOAT_FRAME;
    default: // PLAYER_STATE_WALK (STAND is the phase parked at 0)
        return static_cast<uint16_t>(static_cast<int>(game.playerConst().getAim()) * PLAYER_FRAMES +
                                     phase);
    }
}

// §2.2 gather() (identity_reconciliation.md), boss dialect: the aims-3
// mirror anchor, world/screen rects and overlap cull that both backends'
// drawBossses were duplicating. Frame resolution already single-homes in
// CBoss::currentFrame() (resolveFrame dialect); sheet store lookup, frame
// bounds handling and the hpRatio guard stay backend-specific.
Engine::bossDraw_t Engine::planBossDraw(const CBoss &boss, const int frameW, const int frameH,
                                        const int mx, const int my, const int sx, const int sy)
{
    constexpr int GRID_SIZE = 8; // 8x8 overlay grid on the regular 16x16 grid
    constexpr int MAX_HP_GAUGE = 64;
    constexpr int HP_BAR_HEIGHT = 8;
    constexpr int HP_BAR_SPACING = 2;

    auto between = [](const int a1, const int a2, const int b1, const int b2) {
        return a1 < b2 && a2 > b1;
    };
    auto betweenRect = [&between](const rect_t &r1, const rect_t &r2) {
        return between(r1.x, r1.x + r1.width, r2.x, r2.x + r2.width) &&
               between(r1.y, r1.y + r1.height, r2.y, r2.y + r2.height);
    };

    bossDraw_t plan;
    // anchor = declared hitbox, or the static walkbox in the walkbox-only
    // case; x/y keep the sprite cell at one position across frames and
    // mirror flips
    const hitbox_t &hitbox = boss.data()->anchorBox();
    plan.mirrored = boss.isMirrored();
    // the aims-3 mirrored aim draws the shared frame flipped about the
    // anchor-box CENTRE (the anchor rect spans [boss, boss+width) in boss
    // space; centred art sits there, plan §7 warn condition), so the flip
    // never displaces the sprite (boss-aims3-mirror §3/§4)
    const int bLeft = GRID_SIZE * (boss.x() - hitbox.x);
    plan.bRect = rect_t{
        plan.mirrored ? GRID_SIZE * (2 * boss.x() + hitbox.width) - bLeft - frameW
                      : bLeft,
        GRID_SIZE * (boss.y() - hitbox.y),
        frameW,
        frameH};
    plan.sRect = rect_t{GRID_SIZE * mx, GRID_SIZE * my, GRID_SIZE * sx, GRID_SIZE * sy};
    // healthbar/name block shifted by the bosses.ini healthbar_offset
    // (boss-healthbar-offset plan §3)
    plan.hRect = rect_t{
        plan.bRect.x + boss.data()->hpbar_off_x,
        plan.bRect.y - HP_BAR_HEIGHT - HP_BAR_SPACING + boss.data()->hpbar_off_y,
        MAX_HP_GAUGE,
        HP_BAR_HEIGHT};
    // top-edge pin (boss-healthbar-top-pin plan): keep the details block
    // under the score line when the boss rides the top of the camera
    // window; the score row occupies sRect.y + [Y_STATUS,
    // Y_STATUS + FONT_SIZE) and the name sits one FONT_SIZE above
    // hRect.y, so flooring at the sum keeps name + bar on screen
    const int hFloor = plan.sRect.y + Y_STATUS + 2 * FONT_SIZE;
    plan.hRect.y = std::max(plan.hRect.y, hFloor);
    plan.visible = betweenRect(plan.bRect, plan.sRect);
    // the details block (bar + name) rides the sprite: an off-screen boss
    // keeps its gauge hidden (the top-pin above used to leave a floating
    // bar for bosses that walked out of the camera window)
    plan.hpVisible = boss.data()->show_details && plan.visible &&
                     betweenRect(plan.hRect, plan.sRect);
    // draw_walkbox debug overlay (bosses.ini): the CBoss::canMove probe box
    // in the same 8px boss-grid space as bRect; mirrors canMove's mode
    // switch, keep the two in sync. The anchor box spans [boss, boss+w);
    // walkbox-only STATIC anchors the rect at m_x/m_y (no x/y shift).
    const bossData_t &bd = *boss.data();
    int wx = boss.x();
    int wy = boss.y();
    int ww = hitbox.width;
    int wh = hitbox.height;
    switch (bd.walkboxMode)
    {
    case BossData::WALKBOX_STATIC:
        ww = bd.walkbox.width;
        wh = bd.walkbox.height;
        if (bd.hitbox.width || bd.hitbox.height)
        {
            wx += bd.walkbox.x;
            wy += bd.walkbox.y;
        }
        break;
    case BossData::WALKBOX_COMBINED:
    case BossData::WALKBOX_CUSTOM:
    {
        const BossData::walkQuad_t *q = boss.walkQuadFor(boss.getAim());
        if (q != nullptr)
        {
            int left = q->left;
            int right = q->right;
            if (plan.mirrored)
                std::swap(left, right);
            wx -= left;
            wy -= q->top;
            ww += left + right;
            wh += q->top + q->bottom;
        }
        break;
    }
    default: // WALKBOX_NORMAL: the anchor box is the probe
        break;
    }
    plan.wbRect = rect_t{GRID_SIZE * wx, GRID_SIZE * wy, GRID_SIZE * ww, GRID_SIZE * wh};
    plan.wbVisible = bd.showWalkbox && betweenRect(plan.wbRect, plan.sRect);
    return plan;
}

////////////////////////////////////////////////////////////////////

CGameUI *Engine::virtualKeyboard()
{
    if (!m_virtualKeyboard)
    {
        m_virtualKeyboard = std::make_unique<CGameUI>();
        initVirtualKeyboard();
    }
    return m_virtualKeyboard.get();
}

void Engine::drawPreScreen()
{
    const char t[] = "CLICK TO START";
    const int x = (getWidth() - strlen(t) * FONT_SIZE) / 2;
    const int y = (getHeight() - FONT_SIZE) / 2;
    drawFont(x, y, t, WHITE, 1, 1);
}

void Engine::drawLevelIntro()
{
    const int mode = m_game->mode();
    char t[32];
    switch (mode)
    {
    case CGame::MODE_LEVEL_INTRO:
        snprintf(t, sizeof(t), "LEVEL %.2d", m_game->level() + 1);
        break;
    case CGame::MODE_RESTART:
        if (m_game->lives() > 1)
        {
            snprintf(t, sizeof(t), "LIVES LEFT %.2d", m_game->lives());
        }
        else
        {
            strncpy(t, "LAST LIFE !", sizeof(t));
        }
        break;
    case CGame::MODE_GAMEOVER:
        strncpy(t, "GAME OVER", sizeof(t));
        break;
    case CGame::MODE_TIMEOUT:
        strncpy(t, "OUT OF TIME", sizeof(t));
        break;
    case CGame::MODE_CHUTE:
        snprintf(t, sizeof(t), "DROP TO LEVEL %.2d", m_game->level() + 1);
        break;
    default:
        t[0] = '\0';
    };

    const int x = (getWidth() - strlen(t) * 2 * FONT_SIZE) / 2;
    const int y = (getHeight() - FONT_SIZE * 2) / 2;
    drawFont(x, y, t, YELLOW, 2, 2);

    if (mode == CGame::MODE_LEVEL_INTRO || mode == CGame::MODE_CHUTE)
    {
        const char *t = m_game->getMap().title();
        const int x = (getWidth() - strlen(t) * FONT_SIZE) / 2;
        drawFont(x, y + 3 * FONT_SIZE, t, WHITE);
    }

    if (mode != CGame::MODE_GAMEOVER && getWidth() >= MIN_WIDTH_FULL)
    {
        const char *hint = m_game->getHintText();
        const int x = (getWidth() - strlen(hint) * FONT_SIZE) / 2;
        const int y = getHeight() - FONT_SIZE * 4;
        drawFont(x, y, hint, CYAN);
    }

    // TODO: revisit
    // m_currentEvent = EVENT_NONE;
    // m_timer = TICK_RATE;
}

void Engine::drawTest()
{
    drawFont(16, 16, "COMING SOON 2026", YELLOW, 2, 2);
}

void Engine::drawSkillMenu()
{
    const int baseY = (getHeight() - m_menus->get(MENUID_USERS)->height()) / 2;
    const char *t = "GAME DIFFICULTY";
    int x = (getWidth() - strlen(t) * FONT_SIZE * 2) / 2;
    drawFont(x, baseY - 32, t, GRAY, 2, 2);
    drawMenu(*m_menus->get(MENUID_SKILLS), -1, baseY);
}

/**
 * @brief Draw Post Level Summary
 */
void Engine::drawLevelSummary()
{
    struct Text
    {
        std::string text;
        Color color;
        int scaleX;
        int scaleY;
    };
    std::vector<Text> listStr;
    char tmp[128];
    snprintf(tmp, sizeof(tmp), "LEVEL %.2d COMPLETED", m_game->level() + 1);
    if (getWidth() < MIN_WIDTH_FULL)
        listStr.emplace_back(Text{tmp, YELLOW, 1, 2});
    else
        listStr.emplace_back(Text{tmp, YELLOW, 2, 2});

    // staged reveal: header first, then each line counts to its value in
    // 10 % steps (time line in tenths of its total, capped at 99:59), one
    // SUMMARY_STEP_TICKS slot per step after a header dwell. Line slots are
    // reserved (empty text) until their stage starts so nothing shifts.
    const int fruitsStart = 0;
    const int bonusesStart = fruitsStart + summarySteps10(m_summary.ppFruits);
    const int secretsStart = bonusesStart + summarySteps10(m_summary.ppBonuses);
    const int timeStart = secretsStart + summarySteps10(m_summary.ppSecrets);
    const int totalSteps = timeStart + summaryTimeSteps();
    const uint64_t elapsed = m_ticks - m_summaryBase;
    int step = elapsed > SUMMARY_HEADER_DWELL
                   ? static_cast<int>((elapsed - SUMMARY_HEADER_DWELL) / SUMMARY_STEP_TICKS)
                   : 0;
    // revealed: all lines at their final values; animDone adds the settle
    // pause after TIME TAKEN before the continue prompt may show
    const bool revealed = summaryStepsDone();
    if (revealed)
        step = totalSteps;
    // header-only pause: "LEVEL nn COMPLETED" dwells alone before the lines
    // start counting (a skip reveals them immediately)
    const bool started = revealed || elapsed >= SUMMARY_HEADER_DWELL;
    if (started && step != m_summaryLastStep && !revealed)
        summarySoundFx(false); // placeholder: ticker per increment
    m_summaryLastStep = step;
    if (revealed && !m_summaryJingled)
    {
        m_summaryJingled = true;
        summarySoundFx(true); // placeholder: win jingle on final reveal
    }

    if (started && step >= fruitsStart)
        snprintf(tmp, sizeof(tmp), "Fruits Collected: %d %%",
                 std::min(m_summary.ppFruits, (step - fruitsStart) * 10));
    else
        tmp[0] = '\0';
    listStr.emplace_back(Text{tmp, PINK, 1, 2});
    if (started && step >= bonusesStart)
        snprintf(tmp, sizeof(tmp), "Treasures Collected: %d %%",
                 std::min(m_summary.ppBonuses, (step - bonusesStart) * 10));
    else
        tmp[0] = '\0';
    listStr.emplace_back(Text{tmp, ORANGE, 1, 2});
    if (started && step >= secretsStart)
        snprintf(tmp, sizeof(tmp), "Secrets: %d %%",
                 std::min(m_summary.ppSecrets, (step - secretsStart) * 10));
    else
        tmp[0] = '\0';
    listStr.emplace_back(Text{tmp, GREEN, 1, 2});
    if (started && step >= timeStart)
    {
        const int t = std::min({m_summary.timeTaken,
                                (step - timeStart) * summaryTimeStep(),
                                99 * 60 + 59});
        snprintf(tmp, sizeof(tmp), "Time Taken: %.2d:%.2d", t / 60, t % 60);
    }
    else
        tmp[0] = '\0';
    listStr.emplace_back(Text{tmp, CYAN, 1, 2});

    if (m_state.m_countdown == 0 && summaryAnimDone() && ((m_ticks >> 3) & 1))
    {
        listStr.emplace_back(Text{"", BLACK, 1, 2});
        listStr.emplace_back(Text{"PRESS SPACE TO CONTINUE", LIGHTGRAY, 1, 2});
    }
    else
    {
        listStr.emplace_back(Text{"", BLACK, 1, 2});
        listStr.emplace_back(Text{"", BLACK, 1, 2});
    }

    int height = 0;
    for (const auto &item : listStr)
    {
        height += FONT_SIZE * item.scaleY + FONT_SIZE;
    }

    int y = (getHeight() - height) / 2;
    for (const auto &item : listStr)
    {
        const auto &str = item.text;
        const int x = (getWidth() - str.length() * FONT_SIZE * item.scaleX) / 2;
        drawFont(x, y, str.c_str(), item.color, item.scaleX, item.scaleY);
        y += FONT_SIZE * item.scaleY + FONT_SIZE;
    }
}

/**
 * @brief Initialize Post Level Summary Screen Data
 *
 */
void Engine::initLevelSummary()
{
    CGame &game = *m_game;
    const MapReport &report0 = game.originalMapReport();
    const MapReport report1 = game.currentMapReport();
    m_summary.ppFruits = report0.fruits ? 100 * (report0.fruits - report1.fruits) / report0.fruits : 100;
    m_summary.ppBonuses = report0.bonuses ? 100 * (report0.bonuses - report1.bonuses) / report0.bonuses : 100;
    m_summary.ppSecrets = report0.secrets ? 100 * (report0.secrets - report1.secrets) / report0.secrets : 100;
    m_summary.timeTaken = game.timeTaken();

    // restart the staged reveal clock
    m_summaryBase = m_ticks;
    m_summarySkipped = false;
    m_summaryLastStep = -1;
    m_summaryJingled = false;
}

int Engine::summarySteps10(const int value)
{
    return value > 0 ? (value + 9) / 10 : 0;
}

int Engine::summaryTimeStep() const
{
    // larger of 10 % of the final time or a flat 10 s per step
    return std::max(m_summary.timeTaken / 10, 10);
}

int Engine::summaryTimeSteps() const
{
    const int t = m_summary.timeTaken;
    if (t <= 0)
        return 0;
    const int inc = summaryTimeStep();
    return (t + inc - 1) / inc;
}

int Engine::summaryTotalSteps() const
{
    return summarySteps10(m_summary.ppFruits) +
           summarySteps10(m_summary.ppBonuses) +
           summarySteps10(m_summary.ppSecrets) +
           summaryTimeSteps();
}

bool Engine::summaryStepsDone() const
{
    if (m_summarySkipped)
        return true;
    const uint64_t elapsed = m_ticks - m_summaryBase;
    const uint64_t span = static_cast<uint64_t>(SUMMARY_HEADER_DWELL) +
                          static_cast<uint64_t>(summaryTotalSteps()) * SUMMARY_STEP_TICKS;
    return elapsed >= span;
}

bool Engine::summaryAnimDone() const
{
    if (m_summarySkipped)
        return true;
    const uint64_t elapsed = m_ticks - m_summaryBase;
    return elapsed >= static_cast<uint64_t>(SUMMARY_DONE_PAUSE) +
                          static_cast<uint64_t>(SUMMARY_HEADER_DWELL) +
                          static_cast<uint64_t>(summaryTotalSteps()) * SUMMARY_STEP_TICKS;
}

// placeholder call sites for level-summary sounds (enable later): a ticker
// per 10 % increment, a win jingle on the final reveal.
void Engine::summarySoundFx(const bool finalReveal) const
{
    // m_game->playSound(finalReveal ? SOUND_BELLS1 : SOUND_TICKER);
    (void)finalReveal;
}

/**
 * @brief Draw User Selection Screen
 *
 * @param bitmap
 */
void Engine::drawUserMenu()
{
    int baseY = (getHeight() - m_menus->get(MENUID_USERS)->height()) / 2;
    drawFont(32, baseY - 32, "SELECT DIAMOND HUNTER", GRAY, 1, 2);
    drawMenu(*m_menus->get(MENUID_USERS), 48, baseY);
}

void Engine::drawScores()
{
    int scaleX = 2;
    int scaleY = 2;

    int fullWidth = SCALE2X * getWidth();
    if (fullWidth > 900)
    {
        scaleX = 4;
    }
    else if (fullWidth > 640)
    {
        scaleX = 3;
    }

    scaleY = 2;
    char t[50];
    int y = 1;

    const bool is4_3 = (getWidth() * 3 == getHeight() * 4);
    const int headerScaleX = is4_3 ? scaleX : scaleX / 2;
    const int headerScaleY = is4_3 ? scaleY : scaleY / 2;

    snprintf(t, sizeof(t), "HALL OF HEROES");
    int x = (getWidth() - strlen(t) * headerScaleX * FONT_SIZE) / 2;
    drawFont(x, y * FONT_SIZE, t, WHITE, headerScaleX, headerScaleY);
    y += headerScaleY;
    snprintf(t, sizeof(t), "%s", std::string(strlen(t), '=').c_str());
    x = (getWidth() - strlen(t) * headerScaleX * FONT_SIZE) / 2;
    drawFont(x, y * FONT_SIZE, t, WHITE, headerScaleX, headerScaleY);
    y += headerScaleY + 1;

    // At non-4:3, use smaller scale for scores too
    const int scoreScaleX = is4_3 ? scaleX / 2 : std::max(1, scaleX / 4);
    const int scoreScaleY = is4_3 ? scaleY / 2 : std::max(1, scaleY / 4);

    CGameMixin *mixin = m_gameMixin;
    for (int i = 0; i < static_cast<int>(MAX_SCORES); ++i)
    {
        Color color = i & INTERLINES ? LIGHTGRAY : DARKGRAY;
        if (mixin->recordScore() && mixin->scoreRank() == i)
        {
            color = YELLOW;
        }
        else if (mixin->scoreRank() == i)
        {
            color = CYAN;
        }

        const auto &hiScore = mixin->getHiScoreAtIndex(i);
        bool showCaret = (color == YELLOW) && (m_ticks & CARET_SPEED);
        snprintf(t, sizeof(t), " %.8d %.2d %.16s%c",
                 hiScore.score,
                 hiScore.level,
                 hiScore.name,
                 showCaret ? CHARS_CARET - CHARS_CUSTOM + CHARS_CUSTOM_BASE + ' ' : '\0');
        drawFont(1, y * FONT_SIZE, t, color, scoreScaleX, scoreScaleY);
        y += scoreScaleY;
    }

    y += scoreScaleY;
    if (mixin->scoreRank() == INVALID)
    {
        snprintf(t, sizeof(t), " SORRY, YOU DIDN'T QUALIFY.");
        drawFont(0, y * FONT_SIZE, t, YELLOW, scoreScaleX, scoreScaleY);
    }
    else if (mixin->recordScore())
    {
        snprintf(t, sizeof(t), "PLEASE TYPE YOUR NAME AND PRESS ENTER.");
        x = (getWidth() - strlen(t) * FONT_SIZE) / 2;
        drawFont(x, y++ * FONT_SIZE, t, YELLOW, scoreScaleX, scoreScaleY);
    }
}

void Engine::drawHelpScreen()
{
    auto &helpText = m_gameMixin->helptext();
    int y = 0;
    for (size_t i = 0; i < helpText.size(); ++i)
    {
        const char *p = helpText[i].c_str();
        int x = 0;
        Color color = WHITE;
        if (p[0] == '~')
        {
            ++p;
            color = YELLOW;
        }
        else if (p[0] == '!')
        {
            ++p;
            x = (getWidth() - strlen(p) * FONT_SIZE) / 2;
        }
        drawFont(x, y * FONT_SIZE, p, color);
        ++y;
    }
}

/**
 * @brief Draw Ootion Menu
 */
void Engine::drawOptions()
{
    CMenu &menu = *m_menus->get(MENUID_OPTIONMENU);
    const int menuBaseY = 32;
    drawMenu(menu, 48, menuBaseY);
}

//////////////////////////////////////////////////////////////////////////

void Engine::resizeGameMenu()
{
    CMenu &menu = *m_menus->get(MENUID_GAMEMENU);

    int width = getWidth() * SCALE2X;
    if (width > 1024)
    {
        menu.setScaleX(4);
        menu.setScaleY(3);
    }
    else if (width > 800)
    {
        menu.setScaleX(3);
        menu.setScaleY(3);
    }
    else if (width >= static_cast<int>(MIN_WIDTH_FULL) * static_cast<int>(SCALE2X))
    {
        menu.setScaleX(2);
        menu.setScaleY(2);
    }
    else
    {
        menu.setScaleX(1);
        menu.setScaleY(2);
    }
}

bool Engine::s_cameraSimulDiagonal = false;

// level transition fx switch + knobs (level-transition-fx-plan Step 1);
// defaults per plan Step 5 (24 Hz ticks)
Engine::ScreenFx Engine::s_screenFx = Engine::FX_NONE;
int Engine::s_shutterOpen = 8;
int Engine::s_shutterClose = 8;
int Engine::s_shutterSlats = 6;
int Engine::s_dissolveReveal = 20;
int Engine::s_dissolveCover = 20;
int Engine::s_dissolveChurn = 12;
bool Engine::s_churnAnim = false; // cover-tile stand-in off by default

void Engine::setScreenFxShutter(const int openTicks, const int closeTicks, const int slats)
{
    s_shutterOpen = openTicks > 0 ? openTicks : 1;
    s_shutterClose = closeTicks > 0 ? closeTicks : 1;
    s_shutterSlats = slats > 0 ? slats : 1;
}

void Engine::setScreenFxDissolve(const int revealTicks, const int coverTicks, const int churnTicks)
{
    s_dissolveReveal = revealTicks > 0 ? revealTicks : 1;
    s_dissolveCover = coverTicks > 0 ? coverTicks : 1;
    s_dissolveChurn = churnTicks > 0 ? churnTicks : 1;
}

int Engine::screenFxTicks(const bool opening)
{
    switch (s_screenFx)
    {
    case FX_SHUTTER:
        return opening ? s_shutterOpen : s_shutterClose;
    case FX_DISSOLVE:
        return opening ? s_dissolveReveal : s_dissolveCover + s_dissolveChurn;
    default:
        return 0;
    }
}

// per-row Fisher-Yates permutation of column indices, emitted inverted as
// the pass index each cell is touched on (see buildFxPermutations decl)
void Engine::buildFxPermutations(const int rows, const int cols, const uint32_t seed,
                                 std::vector<uint16_t> &coverPass, std::vector<uint16_t> &revealPass)
{
    if (rows <= 0 || cols <= 0)
    {
        coverPass.clear();
        revealPass.clear();
        return;
    }
    coverPass.assign((size_t)rows * cols, 0);
    revealPass.assign((size_t)rows * cols, 0);
    Random rng(seed);
    std::vector<uint16_t> perm((size_t)cols);
    std::vector<uint16_t> pos((size_t)cols);
    for (int row = 0; row < rows; ++row)
    {
        for (int which = 0; which < 2; ++which)
        {
            for (int i = 0; i < cols; ++i)
                perm[i] = (uint16_t)i;
            for (int i = cols - 1; i > 0; --i)
            {
                const int j = rng.range(0, i + 1);
                const uint16_t t = perm[i];
                perm[i] = perm[j];
                perm[j] = t;
            }
            for (int p = 0; p < cols; ++p)
                pos[perm[p]] = (uint16_t)p; // inverted: cell -> pass
            uint16_t *dst = (which ? revealPass : coverPass).data() + (size_t)row * cols;
            for (int c = 0; c < cols; ++c)
                dst[c] = pos[c];
        }
    }
}

Engine::viewGeometry_t Engine::calcViewGeometry(const int cx, const int cy,
                                                const int viewWidth, const int viewHeight,
                                                const int mapWidth, const int mapHeight)
{
    viewGeometry_t g;
    g.maxRows = viewHeight / TILE_SIZE;
    g.maxCols = viewWidth / TILE_SIZE;
    g.rows = std::min(g.maxRows, mapHeight);
    g.cols = std::min(g.maxCols, mapWidth);
    g.mx = cx / CAMERA_SCALE;
    g.ox = cx & 1; // parity bit = the half-tile offset
    g.my = cy / CAMERA_SCALE;
    g.oy = cy & 1;
    g.viewRows = g.rows + g.oy;
    g.viewCols = g.cols + g.ox;
    // fx view origin: the world left/top edge on screen, same as the tile
    // loop (column mx drawn at -halfOffset when odd) -- spec R2
    g.fxLeft = g.mx * TILE_SIZE + (g.ox ? g.halfOffset : 0);
    g.fxTop = g.my * TILE_SIZE + (g.oy ? g.halfOffset : 0);
    return g;
}

// §2.2 gather(), actor dialect (identity_reconciliation.md P5c): the one
// monster-gather body the backends share. Bounds come from the caller's
// viewGeometry (the mixin's own m_cx/m_cy on the SW path, the mirrored
// m_state on HW); game is passed in — EngineSW shadows Engine::m_game
// with a reference to the mixin's pointer (same rule as
// resolvePlayerFrame). Classic sfx no longer rides this pipeline (C6/P4).
void Engine::gatherActors(std::vector<sprite_t> &sprites, CGame &game, const CMap &map,
                          const int cols, const int rows, const cameraContext_t &context)
{
    const int &mx = context.mx;
    const int &ox = context.ox;
    const int &my = context.my;
    const int &oy = context.oy;
    const std::vector<CActor> &monsters = game.getMonsters();
    for (const auto &monster : monsters)
    {
        // identity travels with the actor (P0); every visible monster is
        // gathered and the backends split plain vs special-case draw passes
        const uint16_t tileID = monster.tileID();
        // P3 (D30 R3): gathered position is the world-px draw position; a
        // transiting actor's px can reach the view while its committed cell
        // is still one outside, so gather on either cell.
        const int drawCX = monster.pxDrawX() >> 4;
        const int drawCY = monster.pxDrawY() >> 4;
        if (tileID != TILES_BLANK &&
            (monster.isWithin(mx, my, mx + cols + ox, my + rows + oy) ||
             (drawCX >= mx && drawCX <= mx + cols + ox &&
              drawCY >= my && drawCY <= my + rows + oy)))
        {
            const Pos pos = monster.pos();
            const uint8_t attr = map.getAttr(pos.x, pos.y);
            sprites.emplace_back(
                sprite_t{
                    .x = static_cast<int16_t>(monster.pxDrawX()),
                    .y = static_cast<int16_t>(monster.pxDrawY()),
                    .tileID = tileID,
                    .aim = monster.getAim(),
                    .attr = attr,
                    .frame = monster.frame(),
                    .frozen = monster.isFrozen(),
                    .heldAnim = monster.heldAnim(),
                });
        }
    }
}

Engine::message_t Engine::getEventText(const int baseY)
{
    if (m_state.m_currentEvent == EVENT_SECRET)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = CYAN,
            .lines{"SECRET !"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_PASSAGE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = LIGHTGRAY,
            .lines{"PASSAGE"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_EXTRA_LIFE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = GREEN,
            .lines{"EXTRA LIFE"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_SUGAR_RUSH)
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
    else if (m_state.m_currentEvent == EVENT_GOD_MODE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = BLACK,
            .lines{"GOD MODE!"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_SUGAR)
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
    else if (RANGE(m_state.m_currentEvent, MSG0, MSGF))
    {
        const std::string tmp = m_game->getMap().states().getS(m_state.m_currentEvent);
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
    else if (m_state.m_currentEvent == EVENT_RAGE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = DARKORANGE,
            .lines{"RAGE !!!"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_FREEZE)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = WHITE,
            .lines{"FREEZE TRAP"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_TRAP)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = RED,
            .lines{"TRAP"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_EXIT_OPENED)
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
    else if (m_state.m_currentEvent == EVENT_SHIELD)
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
    else if (m_state.m_currentEvent == EVENT_BOAT)
    {
        return {
            .scaleX = 2,
            .scaleY = 1,
            .baseY = baseY,
            .color = BROWN,
            .lines{"BOAT FOUND"},
        };
    }
    else if (m_state.m_currentEvent == EVENT_POISON)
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
        LOGW("unhandled event type: 0x%.2x", m_state.m_currentEvent);
        return message_t{};
    }
}

void Engine::drawVirtualKeyboard(const std::string &title, std::string &buffer)
{
    const int scaleX = 2;
    const int scaleY = 2;
    CGameUI &ui = *virtualKeyboard();
    const char end = (m_ticks >> 4) & 1 ? (char)CHARS_CARET : ' ';
    drawUI(ui);
    std::string t = title;
    int x = (getWidth() - t.length() * FONT_SIZE * scaleX) / 2;
    drawFont(x, FONT_SIZE, t.c_str(), LIGHTGRAY, scaleX, scaleY);
    t = buffer + end;
    x = (getWidth() - t.length() * FONT_SIZE * scaleX) / 2;
    drawFont(x, 48, t.c_str(), YELLOW, scaleX, scaleY);
}

void Engine::drawUI(CGameUI &ui)
{
    const int baseX = getWidth() - ui.width() - ui.margin();
    const int baseY = getWidth() - ui.height() - ui.margin();
    for (const auto &btn : ui.buttons())
    {
        int x = baseX + btn.x;
        int y = baseY + btn.y;
        drawRect(rect_t{.x = baseX + btn.x, .y = baseY + btn.y, .width = btn.width, .height = btn.height}, static_cast<Color>(btn.color), true);
        drawFont(x, y, btn.text.c_str(), BLACK, 2, 2);
        drawRect(rect_t{.x = baseX + btn.x, .y = baseY + btn.y, .width = btn.width, .height = btn.height}, RED, false);
    }
}

void Engine::initVirtualKeyboard()
{
    const int BTN_SIZE = 16;
    const int BTN_PADDING = 4;
    const int rowSize = 12;
    CGameUI &ui = *m_virtualKeyboard;
    ui.setMargin(FONT_SIZE);
    const char chars[]{
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "0123456789"
        ".,/@$%^&*!"};

    int i = 0;
    for (const char &c : chars)
    {
        if (c == '\0')
            break;
        char t[2];
        t[0] = c;
        t[1] = '\0';
        const int row = i / rowSize;
        const int col = i % rowSize;
        button_t button{
            c,
            col * (BTN_SIZE + BTN_PADDING),
            row * (BTN_SIZE + BTN_PADDING),
            BTN_SIZE,
            BTN_SIZE,
            t,
            WHITE,
        };
        ui.addButton(button);
        ++i;
    }
    std::vector<const char *> keys = {
        "SPACE", "BKSP", "ENTER"};
    const char id[] = {VK_SPACE, VK_BACKSPACE, VK_ENTER};
    int x = 0;
    const int y = ui.height() + BTN_PADDING * 2;
    i = 0;
    for (const auto &key : keys)
    {
        int width = FONT_SIZE * 2 * strlen(key);
        button_t button{
            id[i],
            x,
            y,
            width,
            BTN_SIZE,
            key,
            WHITE};
        x += width + BTN_PADDING;
        ui.addButton(button);
        ++i;
    }
}

/**
 * @brief Draw titlescreen
 *
 * @param bitmap
 */
void Engine::drawTitleScreen(const char *scroll)
{
    const int offsetY = 12;
    int _ = drawTitlePix(offsetY);
    // const int baseY = 2 * offsetY + titleHeigth;
    if (m_menus->isMenuActive(MENUID_MAINMENU))
    {
        fazeScreen(128);
        CMenu &menu = *m_menus->get(MENUID_MAINMENU);
        int menuBaseY = 100 - 8;
        if (getWidth() * 2 > 800)
        {
            menuBaseY += 32;
        }
        drawMenu(menu, -1, menuBaseY);
    }
    drawFont(0 + 2, getHeight() - FONT_SIZE * 2 + 2, scroll, BLACK);
    drawFont(0, getHeight() - FONT_SIZE * 2, scroll, MENU_COLOR_ITEM_SELECTED);
}