#pragma once

#include <memory>
#include "engine.h"
#include "gamemixin.h"
#include "shared/Frame.h"

// Software backend of the renderer split (docs/plans/renderer_split_plan.md
// Step 3). Renders the scene into CFrame bitmaps only; SDL is quarantined
// inside the presentFrame() seam so the Qt host (CDlgTest) can use it
// without an SDL app. The context is the CGameMixin it serves: game, asset
// and camera state is read live through shadow references bound in the
// ctor (EngineSW is a friend of CGameMixin), and the drawing helpers that
// stayed in the mixin are reached through the wrappers below.
class EngineSW : public Engine
{
public:
    // reuse the served mixin's nested types verbatim (they hide Engine's
    // parallel copies inside this class scope; values are identical)
    using cameraContext_t = CGameMixin::cameraContext_t;
    using hiscore_t = CGameMixin::hiscore_t;
    using message_t = CGameMixin::message_t;
    using Prompt = CGameMixin::Prompt;
    using sprite_t = CGameMixin::sprite_t;
    using visualCues_t = CGameMixin::visualCues_t;
    using visualStates_t = CGameMixin::visualStates_t;

    // hide Engine's parallel Prompt enumerators; bodies compare against
    // the served mixin's Prompt (identical values)
    static constexpr int PROMPT_ERASE_SCORES = CGameMixin::PROMPT_ERASE_SCORES;
    static constexpr int PROMPT_HARDCORE = CGameMixin::PROMPT_HARDCORE;
    static constexpr int PROMPT_LOAD = CGameMixin::PROMPT_LOAD;
    static constexpr int PROMPT_RESTART_GAME = CGameMixin::PROMPT_RESTART_GAME;
    static constexpr int PROMPT_SAVE = CGameMixin::PROMPT_SAVE;
    static constexpr int PROMPT_TOGGLE_MUSIC = CGameMixin::PROMPT_TOGGLE_MUSIC;

    explicit EngineSW(CGameMixin &ctx);
    ~EngineSW() override;

    // Qt-hostable scene entry points (see renderer_split_cdlgtest_notes.md):
    // render into the host's CFrame instead of our own m_frame.
    void setSceneTarget(CFrame *target)
    {
        m_sceneTarget = target;
    }
    void renderScene(CFrame &bitmap)
    {
        setSceneTarget(&bitmap);
        drawScreen();
    }
    void renderLevelIntro(CFrame &bitmap)
    {
        setSceneTarget(&bitmap);
        drawLevelIntro();
    }
    const CFrame &frame() const { return m_frame; }

    // Engine interface
    void resize(int width, int height) override;
    void drawScreen() override { drawScreen(target()); }
    void updateColorMaps(const ColorMaps &colormaps) override;
    void drawMenu(CMenu &menu, const int baseX, const int baseY) override;
    void drawRect(const rect_t &rect, const Color &color, const bool fill) override
    {
        drawRect(target(), rect, color, fill);
    }
    void drawFont(const int x, const int y, const char *text, const Color color = WHITE, const int scaleX = 1, const int scaleY = 1, const Color bgcolor = BLACK) override
    {
        drawFont(target(), x, y, text, color, bgcolor, scaleX, scaleY);
    }
    int drawTitlePix(int) override
    {
        // Stub allowance (renderer split Step 3): title renders blank.
        return 0;
    }
    void drawSplash() override
    {
        // Stub allowance (renderer split Step 3): splash renders blank.
    }
    void fazeScreen(int str) override { fazeScreen(target(), str); }
    void presentFrame() override;

    // Base-body interface members: feed the stashed target to the SW twins.
    void drawPreScreen() override { drawPreScreen(target()); }
    void drawLevelIntro() override { drawLevelIntro(target()); }
    void drawScores() override { drawScores(target()); }
    void drawHelpScreen() override { drawHelpScreen(target()); }
    void drawUI(CGameUI &ui) override { drawUI(target(), ui); }

    // Backend scene members (renderer re-cut: host-driven interface, the
    // scene set is NOT on Engine). Feed the stashed target to the software
    // members moved verbatim in Step 3.
    void drawViewPortDynamic() { drawViewPortDynamic(target()); }
    void drawFx(const bool front, const int viewLeft, const int viewTop)
    {
        drawFx(target(), front, viewLeft, viewTop);
    }
    void drawBossses(const int mx, const int my, const int sx, const int sy)
    {
        drawBossses(target(), mx, my, sx, sy);
    }
    void drawScroll() { drawScroll(target()); }
    void drawEventText() { drawEventText(target()); }
    void drawTimeout() { drawTimeout(target()); }
    void drawKeys() { drawKeys(target()); }
    void drawSugarMeter(const int bx) { drawSugarMeter(target(), bx); }
    void drawHealthBar(const bool isPlayerHurt) { drawHealthBar(target(), isPlayerHurt); }
    void drawGameStatus(const visualCues_t &visualcues) { drawGameStatus(target(), visualcues); }
    void drawFont6x6(int x, int y, const char *text, const Color color = WHITE, const Color bgcolor = BLACK)
    {
        drawFont6x6(target(), x, y, text, color, bgcolor);
    }
    void drawTile(int x, int y, const CFrame &tile, const bool alpha, const ColorMask colorMask = COLOR_NOCHANGE, std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr)
    {
        drawTile(target(), x, y, tile, alpha, colorMask, colorMap);
    }
    void drawTile(int x, int y, CFrame &tile, const rect_t &rect, const ColorMask colorMask = COLOR_NOCHANGE, std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr, bool flipX = false)
    {
        drawTile(target(), x, y, tile, rect, colorMask, colorMap, flipX);
    }
    void drawTileFaz(int x, int y, CFrame &tile, const int fazBitShift = 0, const ColorMask colorMask = COLOR_NOCHANGE)
    {
        drawTileFaz(target(), x, y, tile, fazBitShift, colorMask);
    }

    // Opaque SDL_Renderer* seam: keeps SDL types out of this header; wired
    // by CRuntime when config renderer=software (plan Step 4).
    void setSDLRenderer(void *renderer);

    // Scene drawing moved verbatim from CGameMixin (Step 3); the mixin
    // members remain as one-line forwarders to these.
    void drawPreScreen(CFrame &bitmap);
    void drawScreen(CFrame &bitmap);
    void fazeScreen(CFrame &bitmap, const int bitShift);
    void drawViewPortDynamic(CFrame &bitmap);
    void drawFx(CFrame &bitmap, const bool front, const int viewLeft, const int viewTop);
    void drawBossses(CFrame &bitmap, const int mx, const int my, const int sx, const int sy);
    void drawLevelIntro(CFrame &bitmap);
    void drawFont(CFrame &frame, int x, int y, const char *text, Color color = WHITE, Color bgcolor = BLACK, const int scaleX = 1, const int scaleY = 1);
    void drawFont6x6(CFrame &bitmap, int x, int y, const char *text, const Color color = WHITE, const Color bgcolor = BLACK);
    void drawRect(CFrame &frame, const rect_t &rect, const Color color = GREEN, bool fill = true);
    void drawTimeout(CFrame &bitmap);
    void drawKeys(CFrame &bitmap);
    void drawSugarMeter(CFrame &bitmap, const int bx);
    void drawTile(CFrame &bitmap, const int x, const int y, const CFrame &tile, const bool alpha, const ColorMask colorMask = COLOR_NOCHANGE, std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr);
    void drawTile(CFrame &bitmap, const int x, const int y, CFrame &tile, const rect_t &rect, const ColorMask colorMask = COLOR_NOCHANGE, std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr, bool flipX = false);
    void drawTileFaz(CFrame &bitmap, const int x, const int y, CFrame &tile, int fazBitShift = 0, const ColorMask colorMask = COLOR_NOCHANGE);
    void drawHealthBar(CFrame &bitmap, const bool isPlayerHurt);
    void drawGameStatus(CFrame &bitmap, const visualCues_t &visualcues);
    void drawScroll(CFrame &bitmap);
    void drawScores(CFrame &bitmap);
    void drawEventText(CFrame &bitmap);
    void drawUI(CFrame &bitmap, CGameUI &ui);
    void drawHelpScreen(CFrame &bitmap);

    // pixel helpers moved from CGameMixin (they render; the mixin keeps no
    // forwarders: their only callers live here and in the test oracles).
    void flashScreen(CFrame &bitmap);
    void plotLine(CFrame &bitmap, int x0, int y0, const int x1, const int y1, const Color color);
    void tintTelegraphTile(CFrame &bitmap, const int tx, const int ty, const int viewLeft, const int viewTop,
                           const uint8_t color);
    // blend opaque pixels in the rect num/den toward tint (0xRRGGBB): the SW
    // stand-in for hw's alpha-blended fills (parity gap 4); shared by the
    // telegraph hint tint, the low-health breath and the door-deny blink.
    void blendTint(CFrame &bitmap, int x, int y, int w, int h,
                   const uint32_t tint, const int num, const int den);
    // charge-glow additive re-blit (parity gap 6, mirrors EngineHW::drawGlowBlit)
    void addGlowBlit(CFrame &bitmap, CFrame &sprite, const int x, const int y,
                     const uint8_t color, const int ttl, const bool flipX = false);
    CFrame *tile2Frame(const uint16_t tileID);
    // player frame + tints, drawn from the player actor (P0 identity detach)
    CFrame *player2Frame(ColorMask &colorMask, std::unordered_map<uint32_t, uint32_t> *&colorMap);

protected:
    // the host-stashed CFrame (setSceneTarget) or our own frame
    CFrame &target()
    {
        return m_sceneTarget ? *m_sceneTarget : m_frame;
    }

    // single edge-clip rule for the dynamic viewport tile and sprite loops
    // (dynamic viewport plan Step 2): fills the half-tile source rect and
    // draw dest for the tile at viewport coords (x, y); true = clipped draw
    bool viewportEdgeRect(const viewGeometry_t &g, const int x, const int y,
                          rect_t &rect, int &dx, int &dy) const;

    // live state of the served mixin (bound in the ctor)
    CGameMixin &m_ctx;
    int &m_currentEvent;
    int &m_cx;
    int &m_cy;
    std::vector<uint8_t> &m_fontData;
    std::unique_ptr<CFrameSet> &m_fxSheet;
    CGame *&m_game;
    int &m_healthBar;
    std::vector<std::string> &m_helptext;
    hiscore_t (&m_hiscores)[MAX_SCORES];
    std::unique_ptr<CFrameSet> &m_layerTiles;
    int &m_musicMuted;
    bool &m_paused;
    Prompt &m_prompt;
    bool &m_recordScore;
    std::unique_ptr<CRecorder> &m_recorder;
    int &m_scoreRank;
    std::unique_ptr<CFrameSet> &m_sheet0;
    std::unique_ptr<CFrameSet> &m_sheet1;
    std::unique_ptr<CFrameSet> &m_sheet2;
    uint32_t &m_ticks;
    std::unique_ptr<CFrameSet> &m_tiles;
    int &m_timer;
    CGameUI &m_ui;
    std::unique_ptr<CFrameSet> &m_uisheet;
    visualStates_t &m_visualStates;
    ;

    // drawing helpers that stayed in the mixin (helper membership rule)
    CFrame *calcSpecialFrame(const sprite_t &sprite)
    {
        return m_ctx.calcSpecialFrame(sprite);
    }
    // P3 (D30 R3): blit a mover sprite at its world-px draw position with
    // viewport-edge clipping (the old cell path clipped via
    // viewportEdgeRect; transit offsets need the general edge clip)
    void drawActorSprite(CFrame &bitmap, const viewGeometry_t &g, CFrame *tile,
                         int worldX, int worldY,
                         ColorMask colorMask = COLOR_NOCHANGE,
                         std::unordered_map<uint32_t, uint32_t> *colorMap = nullptr,
                         const int shakeX = 0, const int shakeY = 0)
    {
        int px = 0;
        int py = 0;
        spritePxOrigin(g, worldX, worldY, px, py);
        px += shakeX;
        py += shakeY;
        rect_t rect{.x = 0, .y = 0, .width = tile->width(), .height = tile->height()};
        if (px < 0)
        {
            rect.x = -px;
            rect.width += px;
            px = 0;
        }
        if (py < 0)
        {
            rect.y = -py;
            rect.height += py;
            py = 0;
        }
        rect.width = std::min(rect.width, getWidth() - px);
        rect.height = std::min(rect.height, getHeight() - py);
        if (rect.width <= 0 || rect.height <= 0)
            return;
        drawTile(bitmap, px, py, *tile, rect, colorMask, colorMap);
    }
    message_t getEventText(const int baseY)
    {
        return m_ctx.getEventText(baseY);
    }
    uint32_t fazFilter(const int bitShift) const
    {
        return m_ctx.fazFilter(bitShift);
    }

    // view size must come from the mixin, not Engine::m_width (H2 base)
    int getWidth() const { return m_ctx.getWidth(); }
    int getHeight() const { return m_ctx.getHeight(); }

    CFrame m_frame;
    CFrame *m_sceneTarget = nullptr;
    // viewport shake offset (parity gap 1, mirrors EngineHW::m_viewShake*):
    // set in drawViewPortDynamic, read by the boss pass, zeroed after
    int m_viewShakeX = 0;
    int m_viewShakeY = 0;
    void *m_sdlRenderer = nullptr;
    void *m_texture = nullptr;
};
