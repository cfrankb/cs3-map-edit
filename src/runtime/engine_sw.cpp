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
        const int scaleX = !lowTime ? 3 : 5;
        const int scaleY = !lowTime ? 4 : 5;
        const int x = getWidth() - scaleX * FONT_SIZE * strlen(tmp) - FONT_SIZE;
        const int y = 2 * FONT_SIZE;
        const Color color = lowTime && (m_ticks >> 3) & 1 ? ORANGE : YELLOW;
        drawFont(bitmap, x, y, tmp, color, CLEAR, scaleX, scaleY);
    }
}

// telegraph hint placeholder (no marker art yet): 25% red tint on the
// target tile, drawn under the fx frame
void EngineSW::tintTelegraphTile(CFrame &bitmap, const int tx, const int ty,
                                 const int viewLeft, const int viewTop)
{
    int x = tx * TILE_SIZE - viewLeft;
    int y = ty * TILE_SIZE - viewTop;
    int w = TILE_SIZE;
    int h = TILE_SIZE;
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
    for (int py = y; py < y + h; ++py)
    {
        for (int px = x; px < x + w; ++px)
        {
            const uint32_t p = bitmap.at(px, py);
            if ((p & 0xff000000) == 0)
                continue; // keep transparent pixels clean
            const uint32_t r = (((p >> 16) & 0xff) * 3 + 255) / 4;
            const uint32_t g = (((p >> 8) & 0xff) * 3) / 4;
            const uint32_t b = ((p & 0xff) * 3) / 4;
            bitmap.at(px, py) = (p & 0xff000000) | (r << 16) | (g << 8) | b;
        }
    }
}

void EngineSW::drawFx(CFrame &bitmap, const bool front, const int viewLeft, const int viewTop)
{
    if (!m_fxSheet)
        return;
    const fxView_t view{viewLeft, viewTop, viewLeft + getWidth(), viewTop + getHeight()};
    std::vector<fxDraw_t> draws;
    m_game->getFxToDraw(view, front, draws);
    for (const auto &draw : draws)
    {
        if (draw.telegraph)
        {
            tintTelegraphTile(bitmap, draw.ox, draw.oy, viewLeft, viewTop);
            continue; // hint-only entry: no fx frame yet
        }
        CFrame *frame = (*m_fxSheet)[draw.frameID];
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

// main-layer tile routing: blank/special cases skip, TILES_ANNIE2 selects a
// player frame (and applies hurt/mode tints), everything else is plain or
// animated via the animator
CFrame *EngineSW::tile2Frame(const uint16_t tileID, ColorMask &colorMask, std::unordered_map<uint32_t, uint32_t> *&colorMap)
{
    const CGame &game = *m_game;
    CFrame *tile;
    if (tileID == TILES_STOP || tileID == TILES_BLANK || m_ctx.m_animator->isSpecialCase(tileID))
    {
        // skip blank tiles and special cases
        tile = nullptr;
    }
    else if (tileID == TILES_ANNIE2)
    {
        const uint8_t userID = game.getUserID();
        const uint32_t userBaseFrame = PLAYER_TOTAL_FRAMES * userID;
        const int aim = game.playerConst().getAim();
        const CFrameSet &annie = *m_ctx.m_users;
        if (!game.health())
        {
            tile = annie[INDEX_PLAYER_DEAD * PLAYER_FRAMES + m_ctx.m_playerFrameOffset + userBaseFrame];
        }
        else if (!game.goalCount() && game.isClosure())
        {
            tile = annie[static_cast<uint16_t>(AIM_DOWN) * PLAYER_FRAMES + m_ctx.m_playerFrameOffset + userBaseFrame];
        }
        else if (aim == AIM_DOWN && game.m_gameStats->get(S_IDLE_TIME) > IDLE_ACTIVATION)
        {
            const int idleTime = game.m_gameStats->get(S_IDLE_TIME);
            const int idleFrame = PLAYER_IDLE_BASE + ((idleTime >> 4) & 3);
            const int frame = idleTime & 0x08 ? idleFrame : static_cast<int>(PLAYER_DOWN_INDEX);
            tile = annie[frame + userBaseFrame];
        }
        else if (game.m_gameStats->get(S_BOAT) != 0 && game.playerConst().getPU() == TILES_SWAMP)
        {
            tile = annie[PLAYER_BOAT_FRAME + userBaseFrame];
        }
        else
        {
            tile = annie[aim * PLAYER_FRAMES + m_ctx.m_playerFrameOffset + userBaseFrame];
        }

        const int hurtStage = game.statsConst().at(S_PLAYER_HURT);
        if (hurtStage == CGame::HurtFlash)
            colorMask = COLOR_ALL_WHITE;
        else if (hurtStage == CGame::HurtInv)
            colorMask = COLOR_INVERTED;
        else if (hurtStage == CGame::HurtFaz)
            colorMask = COLOR_FADE;
        else
            colorMask = COLOR_NOCHANGE;

        if (m_game->isFrozen())
        {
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

void EngineSW::drawViewPortDynamic(CFrame &bitmap)
{
    const CMap *map = &m_game->getMap();
    const int maxRows = getHeight() / TILE_SIZE;
    const int maxCols = getWidth() / TILE_SIZE;
    const int rows = std::min(maxRows, map->height());
    const int cols = std::min(maxCols, map->width());
    const int mx = m_cx / 2;
    const int ox = m_cx & 1;
    const int my = m_cy / 2;
    const int oy = m_cy & 1;
    const int halfOffset = TILE_SIZE / 2;
    const int tileSize = TILE_SIZE;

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
        int py = oy ? -halfOffset : 0;
        for (int y = 0; y < rows + oy; ++y)
        {
            bool firstY = oy && y == 0;
            bool lastY = oy && y == rows;
            int px = ox ? -halfOffset : 0;
            for (int x = 0; x < cols + ox; ++x)
            {
                if (x + mx >= layer->width())
                    break;
                if (y + my >= layer->height())
                    break;
                bool firstX = ox && x == 0;
                bool lastX = ox && x == cols;
                const uint16_t tileID = layer->at(x + mx, y + my);
                ColorMask colorMask = COLOR_NOCHANGE;
                std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr;
                CFrame *tile = nullptr;
                bool foreground = false;
                if (mainLayer)
                {
                    tile = tile2Frame(tileID, colorMask, colorMap);
                }
                else if (tileID)
                {
                    const uint16_t refID = m_ctx.m_animator->getLayerTile(tileID);
                    tile = (*m_layerTiles)[refID];
                    foreground = tile && getLayerTileDef(refID).tileType == LayerTileType::Foreground;
                }
                if (tile)
                {
                    const bool clipped = firstX || firstY || lastX || lastY;
                    const rect_t rect{
                        .x = !firstX ? 0 : halfOffset,
                        .y = !firstY ? 0 : halfOffset,
                        .width = !(firstX || lastX) ? tileSize : halfOffset,
                        .height = !(firstY || lastY) ? tileSize : halfOffset,
                    };
                    const int dx = !firstX ? px : 0;
                    const int dy = !firstY ? py : 0;
                    if (clipped)
                        drawTile(bitmap, dx, dy, *tile, rect, colorMask, colorMap);
                    else
                        drawTile(bitmap, px, py, *tile, true, colorMask, colorMap);
                    if (foreground)
                        overlays.push_back(overlay_t{tile, dx, dy, rect, clipped});
                }
                px += TILE_SIZE;
            }
            py += TILE_SIZE;
        }
    }
    /////////////////////////////////////////////////////////////////////////////
    // overlay special case monsters and sfx

    // fx view origin: the world left/top edge on screen, same as the tile
    // loop (column mx drawn at -halfOffset when odd) -- spec R2
    const int fxLeft = mx * TILE_SIZE + (ox ? halfOffset : 0);
    const int fxTop = my * TILE_SIZE + (oy ? halfOffset : 0);
    drawFx(bitmap, false, fxLeft, fxTop);

    std::vector<sprite_t> sprites;
    gatherSprites(sprites, {.mx = mx, .ox = ox, .my = my, .oy = oy});
    for (const auto &sprite : sprites)
    {
        // special case animations
        const int x = sprite.x - mx;
        const int y = sprite.y - my;
        CFrame *tile = calcSpecialFrame(sprite);
        if (tile == nullptr)
            continue; // BUG-C8: bad animz/tile index; skip like base tiles
        bool firstY = oy && y == 0;
        bool lastY = oy && y == rows;
        bool firstX = ox && x == 0;
        bool lastX = ox && x == cols;
        int px = x * TILE_SIZE;
        int py = y * TILE_SIZE;
        if (x && ox)
            px -= halfOffset;
        if (y && oy)
            py -= halfOffset;

        if (firstX || firstY || lastX || lastY)
        {
            rect_t rect{
                .x = !firstX ? 0 : halfOffset,
                .y = !firstY ? 0 : halfOffset,
                .width = !(firstX || lastX) ? tileSize : halfOffset,
                .height = !(firstY || lastY) ? tileSize : halfOffset,
            };
            drawTile(bitmap, px, py, *tile, rect);
        }
        else
        {
            drawTile(bitmap, px, py, *tile, true);
        }
    }

    drawFx(bitmap, true, fxLeft, fxTop);

    for (const auto &o : overlays)
    {
        if (o.clipped)
            drawTile(bitmap, o.x, o.y, *o.tile, o.rect);
        else
            drawTile(bitmap, o.x, o.y, *o.tile, true);
    }

    // draw Bosses
    drawBossses(bitmap, m_cx, m_cy, maxCols * CBoss::BOSS_GRANULAR_FACTOR, maxRows * CBoss::BOSS_GRANULAR_FACTOR);
}

void EngineSW::drawBossses(CFrame &bitmap, const int mx, const int my, const int sx, const int sy)
{
    auto between = [](int a1, int a2, int b1, int b2) {
        return a1 < b2 && a2 > b1;
    };

    auto betweenRect = [&between](const rect_t &bRect, const rect_t &sRect) {
        return between(bRect.x, bRect.x + bRect.width, sRect.x, sRect.x + sRect.width) &&
               between(bRect.y, bRect.y + bRect.height, sRect.y, sRect.y + sRect.height);
    };

    auto calcSize = [](const auto _x, const auto _wu, const auto _sx) {
        if (_x < 0)
            return _wu + _x;
        else if (_x + _wu > _sx)
            return _sx - _x;
        return _wu;
    };

    constexpr int MAX_HP_GAUGE = 64;
    constexpr int GRID_SIZE = 8;
    constexpr int HP_BAR_HEIGHT = 8;
    constexpr int HP_BAR_SPACING = 2;

    // bosses are drawn on a 8x8 grid overlayed on top of the regular 16x16 grid
    for (const auto &boss : m_game->bosses())
    {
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
        const hitbox_t &hitbox = boss.hitbox();

        // Logical coordonates comverted to screen positions
        // (using GRID_SIZE)

        // Boss Rect; an aims-3 mirrored aim draws the shared frame
        // flipped, its anchor mirrored about the boss centre (plan
        // docs/plans/boss-aims3-mirror-plan.md §4)
        const bool mirrored = boss.isMirrored();
        const rect_t bRect{
            mirrored ? GRID_SIZE * (boss.x() + hitbox.x) - frame.width()
                     : GRID_SIZE * (boss.x() - hitbox.x),
            GRID_SIZE * (boss.y() - hitbox.y),
            frame.width(),
            frame.height(),
        };

        // Screen Rect
        const rect_t sRect{
            .x = GRID_SIZE * mx,
            .y = GRID_SIZE * my,
            .width = GRID_SIZE * sx,
            .height = GRID_SIZE * sy,
        };

        if (betweenRect(bRect, sRect))
        {
            if (mirrored)
                boss.warnAsymAnchor(frame.width(), GRID_SIZE);
            const int x = bRect.x - sRect.x;
            const int y = bRect.y - sRect.y;
            const rect_t rect{
                .x = x < 0 ? std::abs(x) : 0,
                .y = y < 0 ? std::abs(y) : 0,
                .width = calcSize(x, bRect.width, sRect.width),
                .height = calcSize(y, bRect.height, sRect.height),
            };
            // draw boss
            drawTile(bitmap,
                     x > 0 ? x : 0,
                     y > 0 ? y : 0,
                     frame,
                     rect,
                     COLOR_NOCHANGE,
                     nullptr,
                     mirrored);
        }

        // skip drawing the healthbar and name
        if (!boss.data()->show_details)
            continue;

        // Hp Rect
        // data with maxHp == 0 would make the bar width hp()/0.0f (audit 1016)
        const float hpRatio = boss.maxHp() > 0 ? (float)boss.maxHp() / MAX_HP_GAUGE : 1.0f;
        // healthbar/name block shifted by the bosses.ini healthbar_offset
        // (plan docs/plans/boss-healthbar-offset-plan.md §3)
        const rect_t hRect{
            .x = bRect.x + boss.data()->hpbar_off_x,
            .y = bRect.y - HP_BAR_HEIGHT - HP_BAR_SPACING + boss.data()->hpbar_off_y,
            .width = MAX_HP_GAUGE, // boss.maxHp(),
            .height = HP_BAR_HEIGHT,
        };
        if (betweenRect(hRect, sRect))
        {
            const int x = hRect.x - sRect.x;
            const int y = hRect.y - sRect.y;
            const rect_t rectFullHp{
                .x = std::max(0, x),
                .y = std::max(0, y),
                .width = calcSize(x, hRect.width, sRect.width),
                .height = calcSize(y, hRect.height, sRect.height),
            };
            const rect_t rectHp{
                .x = std::max(0, x),
                .y = std::max(0, y),
                .width = calcSize(x, static_cast<int>(boss.hp() / hpRatio), sRect.width),
                .height = calcSize(y, hRect.height, sRect.height),
            };
            // draw healthbar
            drawRect(bitmap, rectFullHp, BLACK, true);             // black background
            drawRect(bitmap, rectHp, boss.data()->color_hp, true); // orange hp bar
            drawRect(bitmap, rectFullHp, WHITE, false);            // white outline
        }

        // draw Boss Name
        const int x = hRect.x - sRect.x;
        const int y = hRect.y - sRect.y - FONT_SIZE;
        drawFont6x6(bitmap, x, y, boss.name(), boss.data()->color_name, CLEAR);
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
    auto drawHearth = [&bitmap, color, this](auto bx, auto by, auto health) {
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
