#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include "engine_sw.h"
#include "tilesdata.h"
#include "shared/FrameSet.h"
#include "shared/Frame.h"
#include "shared/FileWrap.h"
#include "map.h"
#include "game.h"
#include "maparch.h"
#include "animator.h"
#include "chars.h"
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
#include "filemacros.h"
#include "defaults.h"
#include "boss.h"
#include "gamesfx.h"
#include "sfx_private.h" // telegraph marker sheet rows (combat-cues Track V)
#include "tilesdefs.h"
#include "layerdata.h"
#include "animzdata.h"

// SDL stays quarantined in the present seam; the Qt host (cs3-map-edit)
// vendors this file without SDL in its include path.
#if !defined(SDL_NOT_WANTED) && __has_include(<SDL3/SDL.h>)
#include <SDL3/SDL.h>
#define ENGINE_SW_SDL 1
#endif

EngineSW::EngineSW(CGameMixin &ctx)
    : m_ctx(ctx),
      m_currentEvent(ctx.m_currentEvent),
      m_cx(ctx.m_cx),
      m_cy(ctx.m_cy),
      m_fontData(ctx.m_fontData),
      m_fxSheet(ctx.m_fxSheet),
      m_game(ctx.m_game),
      m_healthBar(ctx.m_healthBar),
      m_helptext(ctx.m_helptext),
      m_hiscores(ctx.m_hiscores),
      m_layerTiles(ctx.m_layerTiles),
      m_musicMuted(ctx.m_musicMuted),
      m_paused(ctx.m_paused),
      m_prompt(ctx.m_prompt),
      m_recordScore(ctx.m_recordScore),
      m_recorder(ctx.m_recorder),
      m_scoreRank(ctx.m_scoreRank),
      m_sheet0(ctx.m_sheet0),
      m_sheet1(ctx.m_sheet1),
      m_sheet2(ctx.m_sheet2),
      m_ticks(ctx.m_ticks),
      m_tiles(ctx.m_tiles),
      m_timer(ctx.m_timer),
      m_ui(ctx.m_ui),
      m_uisheet(ctx.m_uisheet),
      m_visualStates(ctx.m_visualStates)
{
}

EngineSW::~EngineSW()
{
#ifdef ENGINE_SW_SDL
    if (m_texture)
        SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(m_texture));
#endif
}

void EngineSW::setSDLRenderer(void *renderer)
{
    m_sdlRenderer = renderer;
#ifdef ENGINE_SW_SDL
    if (m_texture)
    {
        SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(m_texture));
        m_texture = nullptr;
    }
#endif
}

void EngineSW::resize(int width, int height)
{
    Engine::resize(width, height);
    m_frame = CFrame(width, height);
#ifdef ENGINE_SW_SDL
    if (m_texture)
    {
        SDL_DestroyTexture(reinterpret_cast<SDL_Texture *>(m_texture));
        m_texture = nullptr;
    }
#endif
}

void EngineSW::updateColorMaps(const ColorMaps &colormaps)
{
    // The mixin's colormaps are the live shared state; nothing to cache.
    (void)colormaps;
}

void EngineSW::drawMenu(CMenu &, const int, const int)
{
    // Stub allowance (renderer split Step 3): menus render blank under software.
}

void EngineSW::presentFrame()
{
#ifdef ENGINE_SW_SDL
    if (!m_sdlRenderer || m_frame.width() <= 0 || m_frame.height() <= 0)
        return;
    auto renderer = reinterpret_cast<SDL_Renderer *>(m_sdlRenderer);
    if (!m_texture)
        m_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XBGR8888, SDL_TEXTUREACCESS_STREAMING, m_frame.width(), m_frame.height());
    if (!m_texture)
        return;
    SDL_UpdateTexture(reinterpret_cast<SDL_Texture *>(m_texture), nullptr, m_frame.getRGB().data(), m_frame.width() * sizeof(uint32_t));
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(SDL_GetRenderWindow(renderer), &width, &height);
    const SDL_FRect dest{0, 0, static_cast<float>(width), static_cast<float>(height)};
    SDL_RenderTexture(renderer, reinterpret_cast<SDL_Texture *>(m_texture), nullptr, &dest);
    SDL_RenderPresent(renderer);
#endif
}

void EngineSW::drawFont(CFrame &frame, int x, int y, const char *text, const Color color, const Color bgcolor, const int scaleX, const int scaleY)
{
    uint32_t *rgba = frame.getRGB().data();
    const int rowPixels = frame.width();
    const int frameHeight = frame.height();
    const int fontSize = FONT_SIZE;
    const int fontOffset = fontSize;
    const int textSize = strlen(text);
    if (m_fontData.empty()) // no glyphs preloaded: data() is null (audit 111-116)
        return;
    for (int i = 0; i < textSize; ++i)
    {
        uint8_t c = static_cast<uint8_t>(text[i]);
        // control bytes must not negative-index the glyph atlas (audit 111-116)
        if (c < ' ')
            c = ' ';
        // const uint8_t *font = c >= CHARS_CUSTOM ? getCustomChars() + (c - CHARS_CUSTOM) * fontOffset
        //                                       : m_fontData.data() + (c - ' ') * fontOffset;

        const uint8_t *font = c >= CHARS_CUSTOM ? m_fontData.data() + (c - CHARS_CUSTOM + CHARS_CUSTOM_BASE) * fontOffset
                                                : m_fontData.data() + (c - ' ') * fontOffset;

        for (int yy = 0; yy < fontSize; ++yy)
        {
            for (int xx = 0; xx < fontSize; ++xx)
            {
                const uint8_t bitFilter = 1 << xx;
                const uint32_t &pixColor = font[yy] & bitFilter ? color : bgcolor;
                for (int stepY = 0; stepY < scaleY; ++stepY)
                {
                    const int py = yy * scaleY + y + stepY;
                    if (py < 0 || py >= frameHeight)
                        continue;
                    for (int stepX = 0; stepX < scaleX; ++stepX)
                    {
                        const int px = xx * scaleX + x + stepX;
                        if (px < 0 || px >= rowPixels)
                            continue;
                        if (pixColor)
                            rgba[py * rowPixels + px] = pixColor;
                    }
                }
            }
        }
        x += fontSize * scaleX;
    }
}

void EngineSW::drawFont6x6(CFrame &bitmap, int x, int y, const char *text, const Color color, const Color bgcolor)
{
    constexpr int fontSize = 6;
    constexpr int fontOffset = FONT_SIZE;
    const int textSize = strlen(text);
    if (m_fontData.empty()) // no glyphs preloaded: data() is null (audit 111-116)
        return;
    constexpr int rowIndex[] = {0, 2, 3, 4, 5, 6};
    constexpr int colIndex[] = {0, 2, 3, 4, 5, 6};
    enum
    {
        SKIP,
        CONTINUE,
        STOP
    };

    auto boundCheck = [&bitmap](int rx, int ry) {
        if (rx >= bitmap.width() || ry >= bitmap.height())
            return STOP;
        else if (rx < 0 || ry < 0)
            return SKIP;
        else
            return CONTINUE;
    };

    for (int i = 0; i < textSize; ++i)
    {
        uint8_t c = static_cast<uint8_t>(text[i]);
        // control bytes must not negative-index the glyph atlas (audit 170-175)
        if (c < ' ')
            c = ' ';
        //   const uint8_t *font = c >= CHARS_CUSTOM ? getCustomChars() + (c - CHARS_CUSTOM) * fontOffset
        //                                         : m_fontData.data() + (c - ' ') * fontOffset;

        const uint8_t *font = c >= CHARS_CUSTOM ? m_fontData.data() + (c - CHARS_CUSTOM + CHARS_CUSTOM_BASE) * fontOffset
                                                : m_fontData.data() + (c - ' ') * fontOffset;

        for (int row = 0; row < fontSize; ++row)
        {
            const uint8_t &fbits = font[rowIndex[row]];
            const int rx = x + i * fontSize;
            const int ry = y + row;
            const int result = boundCheck(rx, ry);
            if (result == STOP)
                break;
            else if (result == SKIP)
                continue;

            uint32_t *dest = &bitmap.at(rx, ry);
            for (int col = 0; col < fontSize; ++col)
            {
                const int result = boundCheck(rx + col, ry);
                if (result == STOP)
                    break;
                else if (result == SKIP)
                    continue;

                const uint8_t bitmask = 1 << colIndex[col];
                if (fbits & bitmask)
                {
                    dest[col] = color;
                }
                else if (bgcolor != CLEAR)
                {
                    dest[col] = bgcolor;
                }
            }
        }
    }
}

void EngineSW::drawRect(CFrame &frame, const rect_t &rect, const Color color, bool fill)
{
    uint32_t *rgba = frame.getRGB().data();
    const int rowPixels = frame.width();
    const int y0 = std::max(0, rect.y);
    const int y1 = std::min(frame.height(), rect.y + rect.height);
    const int x0 = std::max(0, rect.x);
    const int x1 = std::min(rowPixels, rect.x + rect.width);
    if (fill)
    {
        for (int y = y0; y < y1; y++)
        {
            for (int x = x0; x < x1; x++)
            {
                rgba[y * rowPixels + x] = color;
            }
        }
    }
    else
    {
        for (int y = y0; y < y1; y++)
        {
            for (int x = x0; x < x1; x++)
            {
                if (y == rect.y || y == rect.y + rect.height - 1 || x == rect.x || x == rect.x + rect.width - 1)
                {
                    rgba[y * rowPixels + x] = color;
                }
            }
        }
    }
}

void EngineSW::drawTile(CFrame &bitmap, const int x, const int y, CFrame &tile, const rect_t &rect, const ColorMask colorMask, std::unordered_map<uint32_t, uint32_t> *colorMap, bool flipX)
{
    const int width = bitmap.width();
    uint32_t *dest = bitmap.getRGB().data() + x + y * width;
    if (!colorMask && !colorMap)
    {
        for (int row = 0; row < rect.height; ++row)
        {
            for (int col = 0; col < rect.width; ++col)
            {
                // flipX mirrors about the FULL tile width (aims-3 boss
                // blits, plan boss-aims3-mirror §4), so a clipped rect
                // still samples the mirrored frame pixels
                const int srcX = flipX ? tile.width() - 1 - (rect.x + col) : rect.x + col;
                auto color = tile.at(srcX, row + rect.y);
                if (!(color & ALPHA))
                    continue;
                dest[col] = color;
            }
            dest += width;
        }
    }
    else
    {
        const uint32_t colorFilter = fazFilter(FAZ_INV_BITSHIFT);
        for (int row = 0; row < rect.height; ++row)
        {
            for (int col = 0; col < rect.width; ++col)
            {
                const int srcX = flipX ? tile.width() - 1 - (rect.x + col) : rect.x + col;
                uint32_t color = tile.at(srcX, row + rect.y);
                if (!(color & ALPHA))
                    continue;
                if (colorMap && colorMap->count(color))
                {
                    color = (*colorMap)[color];
                }
                if (colorMask == COLOR_FADE)
                {
                    color = ((color >> FAZ_INV_BITSHIFT) & colorFilter) | ALPHA;
                }
                else if (colorMask == COLOR_INVERTED)
                {
                    color ^= 0x00ffffff;
                }
                else if (colorMask == COLOR_GRAYSCALE)
                {
                    uint8_t *c = reinterpret_cast<uint8_t *>(&color);
                    const uint16_t avg = (c[0] + c[1] + c[2]) / 3;
                    c[0] = c[1] = c[2] = avg;
                }
                else if (colorMask == COLOR_ALL_WHITE)
                {
                    color = WHITE;
                }
                dest[col] = color;
            }
            dest += width;
        }
    }
}

void EngineSW::drawTile(CFrame &bitmap, const int x, const int y, const CFrame &tile, const bool alpha, const ColorMask colorMask, std::unordered_map<uint32_t, uint32_t> *colorMap)
{
    const int width = bitmap.width();
    const uint32_t *tileData = tile.getPixelsConst().data();
    uint32_t *dest = bitmap.getRGB().data() + x + y * width;
    if (alpha || colorMask || colorMap)
    {
        const uint32_t colorFilter = fazFilter(FAZ_INV_BITSHIFT);
        for (uint32_t row = 0; row < TILE_SIZE; ++row)
        {
            for (uint32_t col = 0; col < TILE_SIZE; ++col)
            {
                uint32_t color = tileData[col];
                if (!color)
                    continue;
                if (colorMap && colorMap->count(color))
                {
                    color = (*colorMap)[color];
                }
                if (colorMask == COLOR_FADE)
                {
                    color = ((color >> FAZ_INV_BITSHIFT) & colorFilter) | ALPHA;
                }
                else if (colorMask == COLOR_INVERTED)
                {
                    color ^= 0x00ffffff;
                }
                else if (colorMask == COLOR_GRAYSCALE)
                {
                    uint8_t *c = reinterpret_cast<uint8_t *>(&color);
                    const uint16_t avg = (c[0] + c[1] + c[2]) / 3;
                    c[0] = c[1] = c[2] = avg;
                }
                else if (colorMask == COLOR_ALL_WHITE)
                {
                    color = WHITE;
                }
                dest[col] = color;
            }
            dest += width;
            tileData += TILE_SIZE;
        }
    }
    else
    {

#ifdef ENVIRONMENT64
        uint64_t *d64 = reinterpret_cast<uint64_t *>(dest);
        const uint64_t *s64 = reinterpret_cast<const uint64_t *>(tileData);
        for (uint32_t row = 0; row < TILE_SIZE; ++row)
        {
            int i = 0;
            d64[i++] = *(s64++);
            d64[i++] = *(s64++);
            d64[i++] = *(s64++);
            d64[i++] = *(s64++);

            d64[i++] = *(s64++);
            d64[i++] = *(s64++);
            d64[i++] = *(s64++);
            d64[i++] = *(s64++);
            d64 += width / 2;
        }
#else
        for (uint32_t row = 0; row < TILE_SIZE; ++row)
        {
            int i = 0;

            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);

            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);

            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);

            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest[i++] = *(tileData++);
            dest += width;
        }
#endif
    }
}

void EngineSW::drawTileFaz(CFrame &bitmap, const int x, const int y, CFrame &tile, int fazBitShift, const ColorMask colorMask)
{
    const int width = bitmap.width();
    const uint32_t *tileData = tile.getRGB().data();
    uint32_t *dest = bitmap.getRGB().data() + x + y * width;
    const uint32_t colorFilter = fazBitShift ? fazFilter(fazBitShift) : 0;
    for (uint32_t row = 0; row < TILE_SIZE; ++row)
    {
        for (uint32_t col = 0; col < TILE_SIZE; ++col)
        {
            uint32_t color = tileData[col];
            if (!color)
                continue;
            if (fazBitShift)
                color = ((color >> fazBitShift) & colorFilter) | ALPHA;
            if (colorMask == COLOR_INVERTED)
            {
                color ^= 0x00ffffff;
            }
            else if (colorMask == COLOR_GRAYSCALE)
            {
                uint8_t *c = reinterpret_cast<uint8_t *>(&color);
                const uint16_t avg = (c[0] + c[1] + c[2]) / 3;
                c[0] = c[1] = c[2] = avg;
            }
            else if (colorMask == COLOR_ALL_WHITE)
            {
                color = WHITE;
            }
            dest[col] = color;
        }
        dest += width;
        tileData += TILE_SIZE;
    }
}

void EngineSW::drawKeys(CFrame &bitmap)
{
    CGame &game = *m_game;
    CFrameSet &tiles = *m_tiles;
    const int y = getHeight() - TILE_SIZE;
    int x = getWidth() - TILE_SIZE;
    const CGame::userKeys_t &keys = game.keys();
    for (size_t i = 0; i < CGame::MAX_KEYS; ++i)
    {
        if (x < 0) // narrow window: remaining keys would draw off-screen (audit)
            break;
        const uint8_t &k = keys.tiles[i];
        const uint8_t &u = keys.indicators[i];
        if (k)
        {
            // add visual sfx for key pickup
            if (u == CGame::MAX_KEY_STATE)
                drawTileFaz(bitmap, x, y, *tiles[k], 0, COLOR_ALL_WHITE);
            else
                drawTileFaz(bitmap, x, y, *tiles[k], u);
            x -= TILE_SIZE;
        }
    }
    if ((m_ticks >> 1) & 1)
        game.decKeyIndicators();
}

void EngineSW::flashScreen(CFrame &bitmap)
{
    uint32_t *px = bitmap.getRGB().data();
    const int n = bitmap.width() * bitmap.height();
    for (int i = 0; i < n; ++i)
        if (px[i] & 0xffffff)
            px[i] |= 0xffffff;
}

void EngineSW::plotLine(CFrame &bitmap, int x0, int y0, const int x1, const int y1, const Color color)
{
    auto dx = abs(x1 - x0);
    auto sx = x0 < x1 ? 1 : -1;
    auto dy = -abs(y1 - y0);
    auto sy = y0 < y1 ? 1 : -1;
    auto error = dx + dy;
    while (true)
    {
        bitmap.at(x0, y0) = color;
        auto e2 = 2 * error;
        if (e2 >= dy)
        {
            if (x0 == x1)
                break;
            error += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            if (y0 == y1)
                break;
            error += dx;
            y0 += sy;
        }
    }
}

void EngineSW::drawScreen(CFrame &bitmap)
{
    const CGame &game = *m_game;

    // draw viewport
    drawViewPortDynamic(bitmap);

    const int flash = game.statsConst().at(S_FLASH);
    if (flash)
        flashScreen(bitmap);

    const int hurtStage = game.statsConst().at(S_PLAYER_HURT);
    const bool isPlayerHurt = hurtStage != CGame::HurtNone;
    if (isPlayerHurt)
        for (int i = 0; i < SCREEN_SHAKES; ++i)
            bitmap.shiftLEFT(false);

    // Low-health pulse (feedback-cues, parity gap 4; mirrors EngineHW::drawScreen):
    // a dim red breath over the world while health is at or below a quarter of
    // max, so danger reads without watching the heart row. Draw-time only: the
    // phase comes from the wall clock, gameplay/save/replay state is untouched.
    // God mode and death opt out.
    const int lowHp = game.health();
    const int lowHpMax = game.maxHealth();
    if (!game.isGodMode() && lowHp > 0 && lowHpMax > 0 && lowHp * 4 <= lowHpMax)
    {
#ifdef ENGINE_SW_SDL
        const uint32_t beat = SDL_GetTicks() / 500; // ~1 Hz breath
#else
        const uint32_t beat = static_cast<uint32_t>(m_ticks) >> 5; // Qt host: no SDL clock
#endif
        blendTint(bitmap, 0, 0, getWidth(), getHeight(), 0xc80000,
                  beat % 2 ? 55 : 25, 255);
    }

    // visual cues
    const visualCues_t visualcues{
        .diamondShimmer = game.goalCount() < m_visualStates.rGoalCount,
        .livesShimmer = game.lives() > m_visualStates.rLives,
    };
    m_visualStates.rGoalCount = game.goalCount();
    m_visualStates.rLives = game.lives();

    // draw game status
    drawGameStatus(bitmap, visualcues);

    // draw bottom rect
    const bool isFullWidth = getWidth() >= MIN_WIDTH_FULL;

    if (m_currentEvent >= MSG0)
    {
        drawScroll(bitmap);
    }
    else if (m_currentEvent == EVENT_SUGAR)
    {
        const Color rectBG = DARKGRAY; // m_currentEvent < MSG0 inside this branch (audit 525-527)
        const Color rectBorder = isPlayerHurt              ? PINK
                                 : visualcues.livesShimmer ? GREEN
                                                           : LIGHTGRAY;
        drawRect(bitmap, rect_t{0, bitmap.height() - 16, getWidth(), TILE_SIZE}, rectBG, true);
        drawRect(bitmap, rect_t{0, bitmap.height() - 16, getWidth(), TILE_SIZE}, rectBorder, false);
    }

    // draw current event text
    drawEventText(bitmap);

    if (!isFullWidth || m_currentEvent < MSG0)
    {
        // draw Healthbar
        drawHealthBar(bitmap, isPlayerHurt);

        // draw keys
        drawKeys(bitmap);
    }

    // drawButtons
    if (m_ui.isVisible())
        drawUI(bitmap, m_ui);

    // draw timeout
    drawTimeout(bitmap);
}

void EngineSW::drawScroll(CFrame &bitmap)
{
    const CFrameSet &sheet = *m_uisheet;
    constexpr int SCROLL_LEFT = 0;
    constexpr int SCROLL_MID = 1;
    constexpr int SCROLL_RIGHT = 2;
    constexpr int scrollHeight = 48;
    constexpr int partWidth = 16;
    const int y = bitmap.height() - scrollHeight;
    constexpr rect_t rect{0, 0, partWidth, scrollHeight};
    drawTile(bitmap, 0, y, *sheet[SCROLL_LEFT], rect);
    for (int x = partWidth; x < bitmap.width() - partWidth; x += partWidth)
        drawTile(bitmap, x, y, *sheet[SCROLL_MID], rect);
    drawTile(bitmap, bitmap.width() - partWidth, y, *sheet[SCROLL_RIGHT], rect);
}

void EngineSW::drawTimeout(CFrame &bitmap)
{
    const CMap *map = &m_game->getMap();
    const CStates &states = map->statesConst();
    const uint16_t timeout = states.getU(TIMEOUT);
    if (timeout)
    {
        char tmp[16];
        snprintf(tmp, sizeof(tmp), "%.2d", timeout - 1);
        const bool lowTime = timeout <= 15;
        const bool urgent = timeout <= 5; // F4: red flash under five seconds
        const int scaleX = !lowTime ? 3 : 5;
        const int scaleY = !lowTime ? 4 : 5;
        const int x = getWidth() - scaleX * FONT_SIZE * strlen(tmp) - FONT_SIZE;
        const int y = 2 * FONT_SIZE;
        Color color = lowTime && (m_ticks >> 3) & 1 ? ORANGE : YELLOW;
        if (urgent && (m_ticks >> 2) & 1)
            color = RED;
        drawFont(bitmap, x, y, tmp, color, CLEAR, scaleX, scaleY);
    }
}

// blend opaque pixels in the rect num/den toward tint (0xRRGGBB): the SW
// stand-in for hw's alpha-blended fills (parity gap 4). Shared by the
// telegraph hint tint (1/4 severity), the low-health red breath and the
// locked-door deny blink (hw RED_BUMP). Clipped to the view by the helper.
void EngineSW::blendTint(CFrame &bitmap, int x, int y, int w, int h,
                         const uint32_t tint, const int num, const int den)
{
    if (x < 0)
    {
        w += x;
        x = 0;
    }
    if (y < 0)
    {
        h += y;
        y = 0;
    }
    w = std::min(w, getWidth() - x);
    h = std::min(h, getHeight() - y);
    const uint32_t tr = (tint >> 16) & 0xff;
    const uint32_t tg = (tint >> 8) & 0xff;
    const uint32_t tb = tint & 0xff;
    for (int py = y; py < y + h; ++py)
    {
        for (int px = x; px < x + w; ++px)
        {
            const uint32_t p = bitmap.at(px, py);
            if ((p & 0xff000000) == 0)
                continue; // keep transparent pixels clean
            const uint32_t r = (((p >> 16) & 0xff) * (den - num) + tr * num) / den;
            const uint32_t g = (((p >> 8) & 0xff) * (den - num) + tg * num) / den;
            const uint32_t b = ((p & 0xff) * (den - num) + tb * num) / den;
            bitmap.at(px, py) = (p & 0xff000000) | (r << 16) | (g << 8) | b;
        }
    }
}

// telegraph hint placeholder (no marker art yet): 25% severity-color tint
// (RED/YELLOW) on the target tile, drawn under the fx frame
void EngineSW::tintTelegraphTile(CFrame &bitmap, const int tx, const int ty,
                                 const int viewLeft, const int viewTop, const uint8_t color)
{
    blendTint(bitmap, tx * TILE_SIZE - viewLeft, ty * TILE_SIZE - viewTop,
              TILE_SIZE, TILE_SIZE,
              color == TELEGRAPH_YELLOW ? 0xffff00 : 0xff0000, 1, 4);
}

// combat-cues B3: pendingFx charge-glow lookups (parity gap 6, mirrors
// EngineHW). pendingFx holds only the handful of live windups, so a linear
// scan per sprite is fine.
// ponytail: bucket by tile if windups ever get numerous.
static const CGame::pendingFx_t *glowAtTile(const std::vector<CGame::pendingFx_t> &pending,
                                            const int tx, const int ty)
{
    for (const CGame::pendingFx_t &p : pending)
        if (p.glowColor != TELEGRAPH_NONE && p.glowCaster < 0 && p.tileX == tx && p.tileY == ty)
            return &p;
    return nullptr;
}

static const CGame::pendingFx_t *glowForBoss(const std::vector<CGame::pendingFx_t> &pending,
                                             const int idx)
{
    for (const CGame::pendingFx_t &p : pending)
        if (p.glowColor != TELEGRAPH_NONE && p.glowCaster == idx)
            return &p;
    return nullptr;
}

// boss-phases M4b addendum: locked teleport tell (tileX >= 0) whose
// silhouette window is showing at the landing tile
static const CGame::pendingFx_t *silhouetteForBoss(
    const std::vector<CGame::pendingFx_t> &pending, const int idx)
{
    for (const CGame::pendingFx_t &p : pending)
        if (p.effectId == CGame::TELEPORT_TELL && p.tileX >= 0 && p.glowCaster == idx)
            return &p;
    return nullptr;
}

// charge glow (combat-cues B3, parity gap 6): additive re-blit of the
// actor's own pixels onto the viewport (hw drawGlowBlit). The severity
// colours mirror hw's texture colour mods: yellow (255,255,0) keeps R+G,
// red (255,64,64) keeps R plus ~1/4 G/B. Blink period = remaining windup
// ticks, so the pulse accelerates as the strike lands (hw alpha 0x80/0x30).
void EngineSW::addGlowBlit(CFrame &bitmap, CFrame &sprite, const int x, const int y,
                           const uint8_t color, const int ttl, const bool flipX)
{
    // addendum 2026-12-13: YELLOW = the emphasized bullet/special1 caster
    // flash (see EngineHW::drawGlowBlit): gold-white tint, hard 2-tick beat,
    // on-phase at 0xF0 vs the red ramp's 0x80/0x30.
    const bool yellow = (color == TELEGRAPH_YELLOW);
    const uint32_t blink = yellow ? (((m_ticks >> 1) & 1) ? 0xF0 : 0x50)
                                  : ((m_ticks / std::max(ttl, 1)) & 1 ? 0x80 : 0x30);
    const int x0 = std::max(x, 0);
    const int y0 = std::max(y, 0);
    const int x1 = std::min(x + sprite.width(), getWidth());
    const int y1 = std::min(y + sprite.height(), getHeight());
    for (int py = y0; py < y1; ++py)
    {
        for (int px = x0; px < x1; ++px)
        {
            const uint32_t d = bitmap.at(px, py);
            if ((d & 0xff000000) == 0)
                continue; // keep transparent pixels clean
            const int sxp = flipX ? x + sprite.width() - 1 - px : px - x;
            const uint32_t s = sprite.at(sxp, py - y);
            const uint32_t k = ((s >> 24) * blink) / 255; // source alpha x blink
            if (!k)
                continue; // transparent sprite pixels add nothing
            const uint32_t addG = yellow ? (((s >> 8) & 0xff) * 236) / 255 : (((s >> 8) & 0xff) >> 2);
            const uint32_t addB = yellow ? ((s & 0xff) * 150) / 255 : ((s & 0xff) >> 2);
            const uint32_t r = std::min<uint32_t>(255, ((d >> 16) & 0xff) + (((s >> 16) & 0xff) * k) / 255);
            const uint32_t g = std::min<uint32_t>(255, ((d >> 8) & 0xff) + (addG * k) / 255);
            const uint32_t b = std::min<uint32_t>(255, (d & 0xff) + (addB * k) / 255);
            bitmap.at(px, py) = (d & 0xff000000) | (r << 16) | (g << 8) | b;
        }
    }
}

void EngineSW::drawFx(CFrame &bitmap, const bool front, const int viewLeft, const int viewTop)
{
    if (!m_fxSheet && !m_ctx.m_animz)
        return;
    const fxView_t view{viewLeft, viewTop, viewLeft + getWidth(), viewTop + getHeight()};
    std::vector<fxDraw_t> draws;
    m_game->getFxToDraw(view, front, draws);
    for (const auto &draw : draws)
    {
        CFrame *frame = nullptr;
        const bool telegraph = draw.telegraphColor != TELEGRAPH_NONE;
        if (telegraph)
        {
            // telegraph marker (combat-cues Track V): severity-tinted pvfx
            // target-mark loop centred on the target tile (the generic blit
            // below anchors on draw.x/y, which the emit sets to tile centre)
            const uint16_t base = draw.telegraphColor == TELEGRAPH_YELLOW
                                      ? FX_TARGET_MARK_YELLOW_BASEID
                                      : FX_TARGET_MARK_RED_BASEID;
            if (m_fxSheet)
                frame = (*m_fxSheet)[static_cast<uint16_t>(
                    base + ((m_ticks >> 2) % FX_TARGET_MARK_RED_FRAMES))];
            if (!frame)
            {
                // sheet predates the marker bake: 25% severity-colour rect
                tintTelegraphTile(bitmap, draw.ox, draw.oy, viewLeft, viewTop,
                                  draw.telegraphColor);
                continue; // hint-only entry: no fx frame yet
            }
        }
        // classic sfx hosts index the animz frameset (FxSheet); everything
        // else the sfx.png sheet
        else if (draw.sheet == FX_SHEET_ANIMZ)
        {
            if (m_ctx.m_animz)
                frame = (*m_ctx.m_animz)[draw.frameID];
        }
        else if (m_fxSheet)
            frame = (*m_fxSheet)[draw.frameID];
        if (!frame)
            continue;
        // anchor = frame center; frames exceed TILE_SIZE and may hang off
        // the view (spec R3), so clip here -- the tile blits assume
        // in-bounds TILE_SIZE sources
        int x = draw.x - frame->width() / 2 - viewLeft;
        int y = draw.y - frame->height() / 2 - viewTop;
        rect_t rect{.x = 0, .y = 0, .width = frame->width(), .height = frame->height()};
        if (x < 0)
        {
            rect.x = -x;
            rect.width += x;
            x = 0;
        }
        if (y < 0)
        {
            rect.y = -y;
            rect.height += y;
            y = 0;
        }
        if (x + rect.width > getWidth())
            rect.width = getWidth() - x;
        if (y + rect.height > getHeight())
            rect.height = getHeight() - y;
        if (rect.width <= 0 || rect.height <= 0)
            continue;
        drawTile(bitmap, x, y, *frame, rect);
    }
}

// main-layer tile routing: blank tiles, stripped Annie tiles (the player
// draws from the actor list via player2Frame, P0) and special cases skip;
// everything else is plain or animated via the animator
CFrame *EngineSW::tile2Frame(const uint16_t tileID)
{
    CFrame *tile;
    if (tileID == TILES_STOP || tileID == TILES_BLANK || tileID == TILES_ANNIE2 ||
        m_ctx.m_animator->isSpecialCase(tileID))
    {
        // skip blank tiles, stripped player stamps and special cases
        tile = nullptr;
    }
    else
    {
        const uint16_t j = m_ctx.m_animator->at(tileID);
        if (j == CAnimator::NO_ANIMZ)
        {
            const CFrameSet &tiles = *m_tiles;
            tile = tiles[tileID];
        }
        else
        {
            const CFrameSet &animz = *m_ctx.m_animz;
            tile = animz[j];
        }
    }
    return tile;
}

// the player's frame selection and hurt/mode tints (was the TILES_ANNIE2
// branch of tile2Frame; the player is an actor now, P0 identity detach)
CFrame *EngineSW::player2Frame(ColorMask &colorMask, std::unordered_map<uint32_t, uint32_t> *&colorMap)
{
    const CGame &game = *m_game;
    CFrame *tile;
    {
        const uint8_t userID = game.getUserID();
        const uint32_t userBaseFrame = PLAYER_TOTAL_FRAMES * userID;
        const CFrameSet &annie = *m_ctx.m_users;
        // state chain + seq select: Engine::resolvePlayerFrame (P5a core)
        tile = annie[resolvePlayerFrame(game, m_ctx.m_playerFrameOffset) + userBaseFrame];

        const int hurtStage = game.statsConst().at(S_PLAYER_HURT);
        if (hurtStage == CGame::HurtFlash)
            colorMask = COLOR_ALL_WHITE;
        else if (hurtStage == CGame::HurtInv)
            colorMask = COLOR_INVERTED;
        else if (hurtStage == CGame::HurtFaz)
            colorMask = COLOR_FADE;
        else
            colorMask = COLOR_NOCHANGE;

        if (m_game->isFrozen() || game.statsConst().at(S_TIME_FREEZE_TIMER))
        {
            // F3: time-stop (bell) rides the freeze grey-out
            colorMask = COLOR_GRAYSCALE;
        }
        else if (m_game->hasExtraSpeed())
        {
            colorMap = &m_ctx.m_colormaps.sugarRush;
        }
        else if (m_game->isGodMode())
        {
            colorMap = &m_ctx.m_colormaps.godMode;
        }
        else if (m_game->isRageMode())
        {
            colorMap = &m_ctx.m_colormaps.rage;
        }
        else if (m_game->isPoisoned())
        {
            colorMap = &m_ctx.m_colormaps.poison;
        }
    }
    return tile;
}

bool EngineSW::viewportEdgeRect(const viewGeometry_t &g, const int x, const int y,
                                rect_t &rect, int &dx, int &dy) const
{
    const bool firstX = g.ox && x == 0;
    const bool lastX = g.ox && x == g.cols;
    const bool firstY = g.oy && y == 0;
    const bool lastY = g.oy && y == g.rows;
    const int tileSize = TILE_SIZE;
    rect.x = firstX ? g.halfOffset : 0;
    rect.y = firstY ? g.halfOffset : 0;
    rect.width = (firstX || lastX) ? g.halfOffset : tileSize;
    rect.height = (firstY || lastY) ? g.halfOffset : tileSize;
    // dest: first column/row clips into screen edge at 0, interior columns
    // sit on the half-tile shifted grid (-8 + n*16 at odd parity)
    dx = x > 0 ? x * TILE_SIZE - (g.ox ? g.halfOffset : 0) : 0;
    dy = y > 0 ? y * TILE_SIZE - (g.oy ? g.halfOffset : 0) : 0;
    return firstX || lastX || firstY || lastY;
}

void EngineSW::drawViewPortDynamic(CFrame &bitmap)
{
    const CMap *map = &m_game->getMap();
    const viewGeometry_t g = m_ctx.viewGeometry();

    // screen shake (feedback-cues G1, parity gap 1; mirrors EngineHW): hw
    // clips the offset viewport via the GPU, the SW passes clip explicitly
    int shakeX = 0;
    int shakeY = 0;
    calcShake(m_game->statsConst().at(S_SHAKE_MAGNITUDE),
              m_game->statsConst().at(S_SHAKE_TIMER),
              m_game->statsConst().at(S_TIME_TAKEN), shakeX, shakeY);
    m_viewShakeX = shakeX;
    m_viewShakeY = shakeY;

    // foreground layer tiles deferred to after actors (old static viewport)
    struct overlay_t
    {
        CFrame *tile;
        int x;
        int y;
        rect_t rect;
        bool clipped;
    };
    std::vector<overlay_t> overlays;

    bitmap.fill(BLACK);
    const int layerCount = (int)map->layerCount();
    for (int i = layerCount - 1; i >= 0; --i)
    {
        const CLayer *layer = map->getLayer(i);
        if (!layer)
            continue;
        const bool mainLayer = layer->baseID() == 0;
        // per-layer visible extents (dynamic viewport plan Step 3): replaces
        // the per-row edge breaks
        const int visCols = std::min(g.viewCols, layer->width() - g.mx);
        const int visRows = std::min(g.viewRows, layer->height() - g.my);
        for (int y = 0; y < visRows; ++y)
        {
            for (int x = 0; x < visCols; ++x)
            {
                const uint16_t tileID = layer->at(x + g.mx, y + g.my);
                ColorMask colorMask = COLOR_NOCHANGE;
                std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr;
                CFrame *tile = nullptr;
                bool foreground = false;
                if (mainLayer)
                {
                    tile = tile2Frame(tileID);
                }
                else if (tileID)
                {
                    const uint16_t refID = m_ctx.m_animator->getLayerTile(tileID);
                    tile = (*m_layerTiles)[refID];
                    foreground = tile && getLayerTileDef(refID).tileType == LayerTileType::Foreground;
                }
                if (tile)
                {
                    rect_t rect;
                    int dx = 0;
                    int dy = 0;
                    bool clipped = viewportEdgeRect(g, x, y, rect, dx, dy);
                    // shake spill off the view edges is clipped here (hw: GPU)
                    dx += shakeX;
                    dy += shakeY;
                    if (dx < 0)
                    {
                        rect.x -= dx;
                        rect.width += dx;
                        dx = 0;
                    }
                    if (dy < 0)
                    {
                        rect.y -= dy;
                        rect.height += dy;
                        dy = 0;
                    }
                    if (dx + rect.width > getWidth())
                        rect.width = getWidth() - dx;
                    if (dy + rect.height > getHeight())
                        rect.height = getHeight() - dy;
                    clipped = clipped || shakeX || shakeY;
                    if (rect.width <= 0 || rect.height <= 0)
                        continue; // fully shaken out of the view
                    if (clipped)
                        drawTile(bitmap, dx, dy, *tile, rect, colorMask, colorMap);
                    else
                        drawTile(bitmap, dx, dy, *tile, true, colorMask, colorMap);
                    if (foreground)
                        overlays.push_back(overlay_t{tile, dx, dy, rect, clipped});
                }
            }
        }
    }
    /////////////////////////////////////////////////////////////////////////////
    // player and plain-tile actors (crushers, boulders, bullets, ghosts,
    // vamps, barrels...) are no longer stamped in the main layer (P0): they
    // draw here, holding the old tile-pass slot below fx-back; special-case
    // mobs and sfx keep the overlay slot below.

    std::vector<sprite_t> sprites;
    gatherActors(sprites, *m_game, m_game->getMap(), g.cols, g.rows,
                 {.mx = g.mx, .ox = g.ox, .my = g.my, .oy = g.oy});

    const CActor &player = m_game->playerConst();
    // P3: gather/draw on the world-px draw position (transit may trail the
    // committed cell one tile, same rule as gatherActors)
    const bool playerInView =
        player.isWithin(g.mx, g.my, g.mx + g.cols + g.ox, g.my + g.rows + g.oy) ||
        ((player.pxDrawX() >> 4) >= g.mx && (player.pxDrawX() >> 4) <= g.mx + g.cols + g.ox &&
         (player.pxDrawY() >> 4) >= g.my && (player.pxDrawY() >> 4) <= g.my + g.rows + g.oy);
    if (playerInView)
    {
        ColorMask colorMask = COLOR_NOCHANGE;
        std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr;
        CFrame *tile = player2Frame(colorMask, colorMap);
        if (tile)
            drawActorSprite(bitmap, g, tile, player.pxDrawX(), player.pxDrawY(), colorMask, colorMap, shakeX, shakeY);
    }

    for (const auto &sprite : sprites)
    {
        if (m_ctx.m_animator->isSpecialCase(sprite.tileID))
            continue; // special cases draw after fx-back below
        // actor freeze mechanic (M1): hold the frame on screen, grey it out
        const ColorMask mask = sprite.frozen ? COLOR_GRAYSCALE : COLOR_NOCHANGE;
        const uint16_t j = sprite.heldAnim != 0xffff
                               ? sprite.heldAnim
                               : m_ctx.m_animator->at(sprite.tileID);
        CFrame *tile = j == CAnimator::NO_ANIMZ ? (*m_tiles)[sprite.tileID] : (*m_ctx.m_animz)[j];
        if (!tile)
            continue; // BUG-C8 guard mirrors the tile pass
        drawActorSprite(bitmap, g, tile, sprite.x, sprite.y, mask, nullptr, shakeX, shakeY);
        // charge glow (combat-cues B3, parity gap 6): windup tells pulse the
        // shooter sprite (hw drawGlowBlit mirror); addGlowBlit clips itself
        if (const CGame::pendingFx_t *glow =
                glowAtTile(m_game->pendingFx(), sprite.x >> 4, sprite.y >> 4))
        {
            int px, py;
            spritePxOrigin(g, sprite.x, sprite.y, px, py);
            addGlowBlit(bitmap, *tile, px + shakeX, py + shakeY, glow->glowColor, glow->ticks);
        }
    }

    // fx view origin g.fxLeft/g.fxTop: spec R2, see calcViewGeometry
    // (shake: the origin is subtracted in drawFx, so shifting it by -s
    // moves the content by +s; covers the scheduled red-tile telegraph)
    drawFx(bitmap, false, g.fxLeft - shakeX, g.fxTop - shakeY);

    for (const auto &sprite : sprites)
    {
        // special case animations
        if (!m_ctx.m_animator->isSpecialCase(sprite.tileID))
            continue; // plain actors drew above fx-back
        CFrame *tile = calcSpecialFrame(sprite);
        if (tile == nullptr)
            continue; // BUG-C8: bad animz/tile index; skip like base tiles
        // actor freeze mechanic (M1): held frame picked in calcSpecialFrame
        drawActorSprite(bitmap, g, tile, sprite.x, sprite.y,
                        sprite.frozen ? COLOR_GRAYSCALE : COLOR_NOCHANGE, nullptr, shakeX, shakeY);
        // charge glow (combat-cues B3, parity gap 6): special-case actors too
        if (const CGame::pendingFx_t *glow =
                glowAtTile(m_game->pendingFx(), sprite.x >> 4, sprite.y >> 4))
        {
            int px, py;
            spritePxOrigin(g, sprite.x, sprite.y, px, py);
            addGlowBlit(bitmap, *tile, px + shakeX, py + shakeY, glow->glowColor, glow->ticks);
        }
    }

    drawFx(bitmap, true, g.fxLeft - shakeX, g.fxTop - shakeY);

    for (const auto &o : overlays)
    {
        if (o.clipped)
            drawTile(bitmap, o.x, o.y, *o.tile, o.rect);
        else
            drawTile(bitmap, o.x, o.y, *o.tile, true);
    }

    // draw Bosses
    drawBossses(bitmap, m_cx, m_cy, g.maxCols * CBoss::BOSS_GRANULAR_FACTOR, g.maxRows * CBoss::BOSS_GRANULAR_FACTOR);
    m_viewShakeX = 0;
    m_viewShakeY = 0;

    // locked-door bump flash (feedback-cues phase 1, A2; parity gap 5):
    // parity-tick blink (6-tick timer -> ~3 visible paints), glued to the
    // shaking viewport (hw's RED_BUMP alpha blend = 120/255 toward red)
    if (m_game->statsConst().at(S_BUMP_TIMER) && (m_ticks & 1))
    {
        const int bx = m_game->statsConst().at(S_BUMP_X);
        const int by = m_game->statsConst().at(S_BUMP_Y);
        if (bx >= g.mx && bx < g.mx + g.viewCols &&
            by >= g.my && by < g.my + g.viewRows)
        {
            const int px = (bx - g.mx) * TILE_SIZE + (g.ox ? -g.halfOffset : 0) + shakeX;
            const int py = (by - g.my) * TILE_SIZE + (g.oy ? -g.halfOffset : 0) + shakeY;
            blendTint(bitmap, px, py, TILE_SIZE, TILE_SIZE, 0xff0000, 120, 255);
        }
    }
}

void EngineSW::drawBossses(CFrame &bitmap, const int mx, const int my, const int sx, const int sy)
{
    auto calcSize = [](const auto _x, const auto _wu, const auto _sx) {
        if (_x < 0)
            return _wu + _x;
        else if (_x + _wu > _sx)
            return _sx - _x;
        return _wu;
    };

    constexpr int MAX_HP_GAUGE = 64;
    constexpr int GRID_SIZE = 8;

    // bosses are drawn on a 8x8 grid overlayed on top of the regular 16x16
    // grid; index iteration: the boss-list index keys charge-glow entries
    const std::vector<CBoss> &bosses = m_game->bosses();
    for (size_t bi = 0; bi < bosses.size(); ++bi)
    {
        const CBoss &boss = bosses[bi];
        // don't process completed bosses
        if (boss.isDone())
            continue;

        const std::vector<CFrame *> *frames = nullptr;
        if (boss.data()->sheet == 0)
        {
            frames = &(m_sheet0.get())->frames();
        }
        else if (boss.data()->sheet == 1)
        {
            frames = &(m_sheet1.get())->frames();
        }
        else if (boss.data()->sheet == 2)
        {
            if (!m_sheet2) // optional asset: manifests without ASSET_SHEET2
                continue;
            frames = &(m_sheet2.get())->frames();
        }
        else
        {
            LOGE("invalid sheet: %d", boss.data()->sheet);
            continue;
        }

        const int num = boss.currentFrame();
        // BUG-C8: currentFrame() is data-driven (aims/base/lenght); out of
        // range means operator[] yields nullptr — skip the boss, not the level
        if (num < 0 || num >= static_cast<int>(frames->size()) || (*frames)[num] == nullptr)
        {
            LOGW("boss 0x%.2x frame %d outside sheet %d (%zu frames)",
                 boss.data()->type, num, boss.data()->sheet, frames->size());
            continue;
        }
        CFrame &frame = *(*frames)[num];

        // shared draw plan: aims-3 mirror anchor + rects + cull
        // (Engine::planBossDraw, identity_reconciliation.md §2.2 gather)
        const bossDraw_t draw = planBossDraw(boss, frame.width(), frame.height(), mx, my, sx, sy);

        if (draw.visible)
        {
            if (draw.mirrored)
                boss.warnAsymAnchor(frame.width(), GRID_SIZE);
            // shake mirrors hw (sprites + glow move, HUD-style hp bar/name below
            // stay stable); the existing calcSize/rect math clips the shifted blit
            const int x = draw.bRect.x - draw.sRect.x + m_viewShakeX;
            const int y = draw.bRect.y - draw.sRect.y + m_viewShakeY;
            const rect_t rect{
                .x = x < 0 ? std::abs(x) : 0,
                .y = y < 0 ? std::abs(y) : 0,
                .width = calcSize(x, draw.bRect.width, draw.sRect.width),
                .height = calcSize(y, draw.bRect.height, draw.sRect.height),
            };
            // draw boss
            drawTile(bitmap,
                     x > 0 ? x : 0,
                     y > 0 ? y : 0,
                     frame,
                     rect,
                     COLOR_NOCHANGE,
                     nullptr,
                     draw.mirrored);
            // charge glow (combat-cues B3, parity gap 6): skill windup /
            // bullet muzzle cast (hw drawGlowBlit mirror, flip-respecting;
            // addGlowBlit clips to the view itself)
            if (const CGame::pendingFx_t *glow =
                    glowForBoss(m_game->pendingFx(), static_cast<int>(bi)))
                addGlowBlit(bitmap, frame, x, y, glow->glowColor, glow->ticks, draw.mirrored);
        }

        // boss-phases M4b addendum: teleport-arrival silhouette (mirror of
        // the hw pass; a locked teleport tell previews the boss at the
        // landing tile flashing red/yellow; addGlowBlit self-clips)
        if (const CGame::pendingFx_t *sil =
                silhouetteForBoss(m_game->pendingFx(), static_cast<int>(bi)))
        {
            const hitbox_t &hb = boss.data()->anchorBox();
            const int gran = boss.getGranularFactor();
            const int bx = sil->tileX * gran;
            const int by = sil->tileY * gran;
            const int bLeft = GRID_SIZE * (bx - hb.x);
            const int silX = (draw.mirrored ? GRID_SIZE * (2 * bx + hb.width) - bLeft
                                            : bLeft) -
                             static_cast<int>(draw.sRect.x) + m_viewShakeX;
            const int silY = GRID_SIZE * (by - hb.y) - static_cast<int>(draw.sRect.y) +
                             m_viewShakeY;
            addGlowBlit(bitmap, frame, silX, silY,
                        ((sil->ticks >> 1) & 1) ? TELEGRAPH_YELLOW : TELEGRAPH_RED, sil->ticks,
                        draw.mirrored);
        }

        // draw_walkbox debug overlay (bosses.ini): green outline of the
        // canMove probe box, clipped like the healthbar block
        if (draw.wbVisible)
        {
            const int wx = draw.wbRect.x - draw.sRect.x;
            const int wy = draw.wbRect.y - draw.sRect.y;
            const rect_t wbRect{
                .x = std::max(0, wx),
                .y = std::max(0, wy),
                .width = calcSize(wx, draw.wbRect.width, draw.sRect.width),
                .height = calcSize(wy, draw.wbRect.height, draw.sRect.height),
            };
            drawRect(bitmap, wbRect, GREEN, false);
        }

        // skip drawing the healthbar and name
        if (!boss.data()->show_details)
            continue;

        // Hp Rect
        // data with maxHp == 0 would make the bar width hp()/0.0f (audit 1016)
        const float hpRatio = boss.maxHp() > 0 ? (float)boss.maxHp() / MAX_HP_GAUGE : 1.0f;
        if (draw.hpVisible)
        {
            const int x = draw.hRect.x - draw.sRect.x;
            const int y = draw.hRect.y - draw.sRect.y;
            const rect_t rectFullHp{
                .x = std::max(0, x),
                .y = std::max(0, y),
                .width = calcSize(x, draw.hRect.width, draw.sRect.width),
                .height = calcSize(y, draw.hRect.height, draw.sRect.height),
            };
            const rect_t rectHp{
                .x = std::max(0, x),
                .y = std::max(0, y),
                .width = calcSize(x, static_cast<int>(boss.hp() / hpRatio), draw.sRect.width),
                .height = calcSize(y, draw.hRect.height, draw.sRect.height),
            };
            // draw healthbar
            drawRect(bitmap, rectFullHp, BLACK, true);             // black background
            drawRect(bitmap, rectHp, boss.data()->color_hp, true); // orange hp bar
            drawRect(bitmap, rectFullHp, WHITE, false);            // white outline

            // draw Boss Name
            drawFont6x6(bitmap, x, y - FONT_SIZE, boss.name(),
                        boss.data()->color_name, CLEAR);
        }
    }
}

void EngineSW::drawLevelIntro(CFrame &bitmap)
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
    bitmap.fill(BLACK);
    drawFont(bitmap, x, y, t, YELLOW, BLACK, 2, 2);

    if (mode == CGame::MODE_LEVEL_INTRO || mode == CGame::MODE_CHUTE)
    {
        const char *t = m_game->getMap().title();
        const int x = (getWidth() - strlen(t) * FONT_SIZE) / 2;
        drawFont(bitmap, x, y + 3 * FONT_SIZE, t, WHITE);
    }

    if (mode != CGame::MODE_GAMEOVER && getWidth() >= MIN_WIDTH_FULL)
    {
        const char *hint = m_game->getHintText();
        const int x = (getWidth() - strlen(hint) * FONT_SIZE) / 2;
        const int y = getHeight() - FONT_SIZE * 4;
        drawFont(bitmap, x, y, hint, CYAN);
    }
    m_currentEvent = EVENT_NONE;
    m_timer = TICK_RATE;
}

void EngineSW::drawHelpScreen(CFrame &bitmap)
{
    bitmap.fill(BLACK);
    int y = 0;
    for (size_t i = 0; i < m_helptext.size(); ++i)
    {
        const char *p = m_helptext[i].c_str();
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
        drawFont(bitmap, x, y * FONT_SIZE, p, color);
        ++y;
    }
}

void EngineSW::drawPreScreen(CFrame &bitmap)
{
    const char t[] = "CLICK TO START";
    const int x = (getWidth() - strlen(t) * FONT_SIZE) / 2;
    const int y = (getHeight() - FONT_SIZE) / 2;
    bitmap.fill(BLACK);
    drawFont(bitmap, x, y, t, WHITE);
}

void EngineSW::fazeScreen(CFrame &bitmap, const int bitShift)
{
    const uint32_t colorFilter = fazFilter(bitShift);
    // flat row-major buffer, same direct access as CFrame::hline; the old
    // per-pixel at() did two vector calls + bounds checks each way (audit)
    uint32_t *px = bitmap.getRGB().data();
    const int n = bitmap.width() * bitmap.height();
    for (int i = 0; i < n; ++i)
        px[i] = ((px[i] >> bitShift) & colorFilter) | ALPHA;
}

void EngineSW::drawScores(CFrame &bitmap)
{
    int scaleX = 2;
    int scaleY = 2;
    if (getWidth() > 450)
    {
        scaleX = 4;
    }
    else if (getWidth() > 350)
    {
        scaleX = 3;
    }
    if (getHeight() >= 450)
    {
        scaleY = 3;
    }
    if (getHeight() >= 350)
    {
        scaleY = 3;
    }
    else if (getHeight() >= 300)
    {
        scaleY = 2;
    }

    bitmap.fill(BLACK);
    char t[50];
    int y = 1;
    strncpy(t, "HALL OF HEROES", sizeof(t));
    int x = (getWidth() - strlen(t) * scaleX * FONT_SIZE) / 2;
    drawFont(bitmap, x, y * FONT_SIZE, t, WHITE, BLACK, scaleX, scaleY);
    y += scaleX;
    strncpy(t, std::string(strlen(t), '=').c_str(), sizeof(t) - 1);
    x = (getWidth() - strlen(t) * scaleX * FONT_SIZE) / 2;
    drawFont(bitmap, x, y * FONT_SIZE, t, WHITE, BLACK, scaleX, scaleY);
    y += scaleX;

    for (int i = 0; i < static_cast<int>(MAX_SCORES); ++i)
    {
        Color color = i & INTERLINES ? LIGHTGRAY : DARKGRAY;
        if (m_recordScore && m_scoreRank == i)
        {
            color = YELLOW;
        }
        else if (m_scoreRank == i)
        {
            color = CYAN;
        }
        bool showCaret = (color == YELLOW) && (m_ticks & CARET_SPEED);
        snprintf(t, sizeof(t), " %.8d %.2d %.16s%c",
                 m_hiscores[i].score,
                 m_hiscores[i].level,
                 m_hiscores[i].name,
                 showCaret ? CHARS_CARET : '\0');
        drawFont(bitmap, 1, y * FONT_SIZE, t, color, BLACK, scaleX / 2, scaleY / 2);
        y += scaleX / 2;
    }

    y += scaleX / 2;
    if (m_scoreRank == INVALID)
    {
        strncpy(t, " SORRY, YOU DIDN'T QUALIFY.", sizeof(t));
        drawFont(bitmap, 0, y * FONT_SIZE, t, YELLOW, BLACK, scaleX / 2, scaleY / 2);
    }
    else if (m_recordScore)
    {
        strncpy(t, "PLEASE TYPE YOUR NAME AND PRESS ENTER.", sizeof(t));
        x = (getWidth() - strlen(t) * FONT_SIZE) / 2;
        drawFont(bitmap, x, y++ * FONT_SIZE, t, YELLOW, BLACK, scaleX / 2, scaleY / 2);
    }
}

void EngineSW::drawEventText(CFrame &bitmap)
{
    if (m_currentEvent != EVENT_NONE)
    {
        const int baseY = bitmap.height() - 4;
        const message_t message = getEventText(baseY);
        const size_t maxLines = sizeof(message.lines) / sizeof(message.lines[0]);
        for (size_t i = 0; i < maxLines; ++i)
        {
            const auto &line = message.lines[i];
            if (line.size() == 0)
                break;
            const int x = (getWidth() - line.size() * FONT_SIZE * message.scaleX) / 2;
            const int y = message.baseY - FONT_SIZE * message.scaleY + i * 10;
            drawFont(bitmap, x, y, line.c_str(), message.color, CLEAR, message.scaleX, message.scaleY);
        }
    }
}

void EngineSW::drawSugarMeter(CFrame &bitmap, const int bx)
{
    constexpr const Color sugarColors[] = {
        RED,
        DEEPPINK,
        HOTPINK,
        ORANGE,
        PINK,
        BLACK,
        BLACK,
        YELLOW,
    };
    const bool updateNow = ((m_ticks >> 1) & 1);
    const int MAX_FX_COLOR = sizeof(sugarColors) / sizeof(sugarColors[0]) - 1;
    CGame &game = *m_game;
    const int sugar = game.sugar();
    if ((sugar > m_visualStates.rSugar || game.hasExtraSpeed()) &&
        !m_visualStates.sugarFx)
    {
        if (sugar > 0)
            m_visualStates.sugarCubes[(sugar < SUGAR_CUBES ? sugar : SUGAR_CUBES) - 1] =
                MAX_FX_COLOR; // clamp: crafted saves can push S_SUGAR past SUGAR_CUBES
        m_visualStates.sugarFx = MAX_FX_COLOR;
    }
    else if (m_visualStates.sugarFx && updateNow)
    {
        --m_visualStates.sugarFx;
    }
    m_visualStates.rSugar = sugar;
    for (int i = 0; i < (int)CGame::MAX_SUGAR_RUSH_LEVEL; ++i)
    {
        const rect_t rect{
            .x = bx * (int)FONT_SIZE + i * 5,
            .y = Y_STATUS + 2,
            .width = 4,
            .height = 4};
        if (static_cast<int>(i) < sugar || game.hasExtraSpeed())
        {
            if (sugar < SUGAR_CUBES && !game.hasExtraSpeed())
            {
                const uint8_t &idx = m_visualStates.sugarCubes[i];
                drawRect(bitmap, rect, sugarColors[idx], true);
            }
            else
            {
                drawRect(bitmap, rect, sugarColors[m_visualStates.sugarFx], true);
            }
        }
        else
        {
            drawRect(bitmap, rect, WHITE, false);
        }
    }

    // indicate sugar level
    const int x = bx * (int)FONT_SIZE;
    const int y = Y_STATUS + 2 + (int)FONT_SIZE;
    char tmp[20];
    snprintf(tmp, sizeof(tmp), "Lvl %d", m_game->stats().get(S_SUGAR_LEVEL) + 1);
    drawFont6x6(bitmap, x, y, tmp, WHITE, CLEAR);

    if (updateNow)
    {
        for (int i = 0; i < SUGAR_CUBES; ++i)
        {
            if (m_visualStates.sugarCubes[i])
                --m_visualStates.sugarCubes[i];
        }
    }
}

void EngineSW::drawHealthBar(CFrame &bitmap, const bool isPlayerHurt)
{
    // poison green (docs/plans/poison-damage-plan.md phase 5): lowest
    // priority, mirrors the player tint chain; LIME stays the classic
    // bar's healthy color, GREEN marks the poisoned state
    const uint32_t color = m_game->isGodMode()
                               ? WHITE
                           : isPlayerHurt         ? PINK
                           : m_game->isPoisoned() ? GREEN
                                                  : RED;
    // typed params, not auto: generic lambda triggers a GCC-11 ICE (tsubst_copy)
    auto drawHearth = [&bitmap, color, this](int bx, int by, int health) {
        if (m_fontData.empty()) // audit glyph-loop guard: hearts use their own path
            return;
        // const uint8_t *heart = getCustomChars() + (CHARS_HEART - CHARS_CUSTOM) * FONT_SIZE;
        const uint8_t *heart = m_fontData.data() + (CHARS_CUSTOM_BASE + CHARS_HEART - CHARS_CUSTOM) * FONT_SIZE;
        for (uint32_t y = 0; y < FONT_SIZE; ++y)
        {
            for (uint32_t x = 0; x < FONT_SIZE; ++x)
            {
                const uint8_t bit = heart[y] & (1 << x);
                if (bit)
                    bitmap.at(bx + x, by + y) = x < (uint32_t)health ? color : BLACK;
            }
        }
    };

    // draw health bar
    CGame &game = *m_game;
    if (m_healthBar == HEALTHBAR_HEARTHS)
    {
        int step = FONT_SIZE;
        int maxHealth = game.maxHealth() / 2 / FONT_SIZE;
        int health = game.health() / 2;
        int bx = 2;
        int by = bitmap.height() - 12;
        // bitmap.at() throws beyond the frame; cap hearts to the bitmap width
        const int room = (bitmap.width() - bx) / FONT_SIZE;
        if (maxHealth > room)
            maxHealth = room;
        for (int i = 0; i < maxHealth; ++i)
        {
            drawHearth(bx, by, health > 0 ? health : 0);
            bx += FONT_SIZE;
            health -= step;
        }
    }
    else if (m_healthBar == HEALTHBAR_CLASSIC)
    {
        const Color hpColor = game.isGodMode() ? WHITE : isPlayerHurt ? PINK
                                                                      : LIME;
        const int hpWidth = std::min(game.health() / 2, bitmap.width() - 4);
        drawRect(bitmap, rect_t{4, bitmap.height() - 12, hpWidth, 8},
                 hpColor, true);
        drawRect(bitmap, rect_t{4, bitmap.height() - 12, hpWidth, 8},
                 WHITE, false);
    }
}

void EngineSW::drawGameStatus(CFrame &bitmap, const visualCues_t &visualcues)
{
    CGame &game = *m_game;
    char tmp[32];
    if (m_paused)
    {
        drawFont(bitmap, 0, Y_STATUS, "PRESS [F4] TO RESUME PLAYING...", LIGHTGRAY);
    }
    else if (m_prompt == PROMPT_ERASE_SCORES)
    {
        drawFont(bitmap, 0, Y_STATUS, "ERASE HIGH SCORES, CONFIRM (Y/N)?", LIGHTGRAY);
    }
    else if (m_prompt == PROMPT_RESTART_GAME)
    {
        drawFont(bitmap, 0, Y_STATUS, "RESTART GAME, CONFIRM (Y/N)?", LIGHTGRAY);
    }
    else if (m_prompt == PROMPT_LOAD)
    {
        drawFont(bitmap, 0, Y_STATUS, "LOAD PREVIOUS SAVEGAME, CONFIRM (Y/N)?", LIGHTGRAY);
    }
    else if (m_prompt == PROMPT_SAVE)
    {
        drawFont(bitmap, 0, Y_STATUS, "SAVE GAME, CONFIRM (Y/N)?", LIGHTGRAY);
    }
    else if (m_prompt == PROMPT_HARDCORE)
    {
        drawFont(bitmap, 0, Y_STATUS, "HARDCORE MODE, CONFIRM (Y/N)?", LIGHTGRAY);
    }
    else if (m_prompt == PROMPT_TOGGLE_MUSIC)
    {
        drawFont(bitmap, 0, Y_STATUS,
                 m_musicMuted ? "PLAY MUSIC, CONFIRM (Y/N)?"
                              : "MUTE MUSIC, CONFIRM (Y/N)?",
                 LIGHTGRAY);
    }
    else
    {
        int tx;
        int bx = 0;
        tx = snprintf(tmp, sizeof(tmp), "%.8d ", game.score());
        drawFont(bitmap, 0, Y_STATUS, tmp, WHITE);
        bx += tx;
        tx = snprintf(tmp, sizeof(tmp), "DIAMONDS %.2d ", game.goalCount());
        drawFont(bitmap, bx * FONT_SIZE, Y_STATUS, tmp, visualcues.diamondShimmer ? DEEPSKYBLUE : YELLOW);
        bx += tx;
        tx = snprintf(tmp, sizeof(tmp), "LIVES %.2d ", game.lives());
        drawFont(bitmap, bx * FONT_SIZE, Y_STATUS, tmp, visualcues.livesShimmer ? GREEN : PURPLE);
        bx += tx;
        if (m_recorder->isRecording())
        {
            drawFont(bitmap, bx * FONT_SIZE, Y_STATUS, "REC!", WHITE, RED);
        }
        else if (m_recorder->isReading())
        {
            drawFont(bitmap, bx * FONT_SIZE, Y_STATUS, "PLAY", WHITE, DARKGREEN);
        }
        if (getWidth() >= MIN_WIDTH_FULL)
            drawSugarMeter(bitmap, bx);
    }
}

void EngineSW::drawUI(CFrame &bitmap, CGameUI &ui)
{
    const int baseX = getWidth() - ui.width() - ui.margin();
    const int baseY = getHeight() - ui.height() - ui.margin();
    for (const auto &btn : ui.buttons())
    {
        int x = baseX + btn.x;
        int y = baseY + btn.y;
        drawRect(bitmap, rect_t{.x = baseX + btn.x, .y = baseY + btn.y, .width = btn.width, .height = btn.height}, static_cast<Color>(btn.color), true);
        drawFont(bitmap, x, y, btn.text.c_str(), BLACK, CLEAR, 2, 2);
        drawRect(bitmap, rect_t{.x = baseX + btn.x, .y = baseY + btn.y, .width = btn.width, .height = btn.height}, RED, false);
    }
}
