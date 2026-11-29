#include "dlgtest.h"
#include "ui_dlgtest.h"
#include <QShortcut>
#include <QMessageBox>
#include <QPainter>
#include <QKeyEvent>
#include "mapfile.h"
#include "runtime/game.h"
#include "runtime/tilesdata.h"
#include "runtime/shared/Frame.h"
#include "runtime/shared/FrameSet.h"
#include "runtime/statedata.h"
#include "runtime/states.h"
#include "runtime/shared/qtgui/qfilewrap.h"
#include "runtime/skills.h"
#include "runtime/logger.h"
#include "runtime/layerdata.h"
#include "runtime/animator.h"
#include "runtime/bossdata.h"

CDlgTest::CDlgTest(QWidget *parent) :
    QDialog(parent),
    CGameMixin(),
    ui(new Ui::CDlgTest)
{
    ui->setupUi(this);
    new QShortcut(QKeySequence(Qt::Key_F11), this, SLOT(changeZoom()));
    m_timer.setInterval(1000 / TICK_RATE);
    m_timer.start();
    setSkill(SKILL_NORMAL);
    m_healthBar = HEALTHBAR_HEARTHS;
    m_game->restartGame();
    // renderer split Step 6 (Step 8 contract): the dialog hosts its own
    // software backend; the mixin no longer carries draw* forwarders.
    m_scene = std::make_unique<EngineSW>(*this);
}

CDlgTest::~CDlgTest()
{
    delete ui;
}

void CDlgTest::init(CMapArch *mapfile,  const int level)
{
    qDebug("CDlgTest::init");
    setZoom(true);
    CGameMixin::init(mapfile, level);
    //m_cameraMode = CAMERA_MODE_DYNAMIC;
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(mainLoop()));
}

void CDlgTest::exitGame()
{
    reject();
}

void CDlgTest::mainLoop()
{
    CGameMixin::mainLoop();
    update();
}

void CDlgTest::changeZoom()
{
    CGameMixin::changeZoom();
}

void CDlgTest::sanityTest()
{
    CMap *map = m_maparch->at(m_game->level());
    CStates & states = map->states();
    const uint16_t startPos = states.getU(POS_ORIGIN);
    const Pos pos = startPos != 0 ? CMap::toPos(startPos) :  map->findFirst(TILES_ANNIE2);
    QStringList listIssues;

    if ((pos.x == CMap::NOT_FOUND ) && (pos.y == CMap::NOT_FOUND )) {
        listIssues.push_back(tr("No player on map"));
    }
    if (map->count(TILES_DIAMOND) == 0) {
        listIssues.push_back(tr("No diamond on map"));
    }
    if (listIssues.count() > 0) {
        QString msg = tr("Map %1 is incomplete:\n%2").arg(m_game->level() + 1).arg(listIssues.join("\n"));
        QMessageBox::warning(this, "", msg, QMessageBox::Button::Ok);
        exitGame();
    }
}

void CDlgTest::setZoom(bool zoom)
{
    CGameMixin::setZoom(zoom);
    int factor = m_zoom ? 2 : 1;
    this->setMaximumSize(QSize(getWidth() * factor, getHeight() * factor));
    this->setMinimumSize(QSize(getWidth() * factor, getHeight() * factor));
    this->resize(QSize(getWidth() * factor, getHeight() * factor));
}

void CDlgTest::paintEvent(QPaintEvent *)
{
    CFrame bitmap(getWidth(), getHeight());
    switch (m_game->mode())
    {
    case CGame::MODE_CHUTE:
    case CGame::MODE_TIMEOUT:
    case CGame::MODE_LEVEL_INTRO:
    case CGame::MODE_RESTART:
    case CGame::MODE_GAMEOVER:
        m_scene->renderLevelIntro(bitmap);
        break;
    case CGame::MODE_PLAY:
        m_scene->renderScene(bitmap);
        break;
    case CGame::MODE_CLICKSTART:
    case CGame::MODE_HELP:
    case CGame::MODE_IDLE:
    case CGame::MODE_HISCORES:
    case CGame::MODE_TITLE:
    case CGame::MODE_OPTIONS:
    case CGame::MODE_USERSELECT:
    case CGame::MODE_LEVEL_SUMMARY:
    case CGame::MODE_SKLLSELECT:
    case CGame::MODE_NEW_INPUTNAME:
    case CGame::MODE_TEST:
    case CGame::MODE_SPLASH:
        break;
    }

     // show the screen
    const QImage & img = QImage(reinterpret_cast<uint8_t*>(bitmap.getRGB().data()), bitmap.width(), bitmap.height(), QImage::Format_RGBX8888);
    const QPixmap & pixmap = QPixmap::fromImage(m_zoom ? img.scaled(QSize(getWidth() * 2, getHeight() * 2)): img);
    QPainter p(this);
    p.drawPixmap(0, 0, pixmap);
    p.end();
}

void CDlgTest::keyPressEvent(QKeyEvent *event)
{
    switch(event->key()) {
    case Qt::Key_Up:
        m_joyState[AIM_UP] = KEY_PRESSED;
        break;
    case Qt::Key_Down:
        m_joyState[AIM_DOWN] = KEY_PRESSED;
        break;
    case Qt::Key_Left:
        m_joyState[AIM_LEFT] = KEY_PRESSED;
        break;
    case Qt::Key_Right:
        m_joyState[AIM_RIGHT] = KEY_PRESSED;
        break;
    case Qt::Key_Escape:
        exitGame();
    }
}

void CDlgTest::keyReleaseEvent(QKeyEvent *event)
{
    switch(event->key()) {
    case Qt::Key_Up:
        m_joyState[AIM_UP] = KEY_RELEASED;
        break;
    case Qt::Key_Down:
        m_joyState[AIM_DOWN] = KEY_RELEASED;
        break;
    case Qt::Key_Left:
        m_joyState[AIM_LEFT] = KEY_RELEASED;
        break;
    case Qt::Key_Right:
        m_joyState[AIM_RIGHT] = KEY_RELEASED;
    }
}

void CDlgTest::preloadAssets()
{
    QFileWrap file;

    typedef struct {
        const char *filename;
        std::unique_ptr<CFrameSet> *frameset;
    } asset_t;

    asset_t assets[] = {
        {":/data/tiles.obl", &m_tiles},
        {":/data/animz.obl", &m_animz},
        {":/data/annie.obl", &m_users},
        {":/data/sheet0.obl", &m_sheet0},
        {":/data/sheet1.obl", &m_sheet1},
        {":/data/sheet2.obl", &m_sheet2},
        {":/data/uisheet.png", &m_uisheet},
        {":/data/sfx.png", &m_fxSheet}
    };

    size_t count = sizeof(assets) / sizeof(assets[0]);
    LOGI("count:%lu", count);
    for (size_t i=0; i < count; ++i) {
        asset_t & asset = assets[i];
        *(asset.frameset) =  std::make_unique<CFrameSet>();
        if (file.open(asset.filename, "rb")) {
            qDebug("reading %s", asset.filename);
            if ((*(asset.frameset))->extract(file)) {
                qDebug("extracted: %lu", (*(asset.frameset))->getSize());
            }
            file.close();
        } else {
            LOGE("failed to open %s", asset.filename);
        }
    }

    const char fontName [] = ":/data/bitfont.bin";
    int size = 0;
    if (file.open(fontName, "rb")) {
        size = file.getSize();
        m_fontData.resize(size);
        file.read(m_fontData.data(), size);
        file.close();
        qDebug("loaded font: %d bytes", size);
    } else {
        qDebug("failed to open %s", fontName);
    }

    loadColorMaps();

    m_layerTiles = std::unique_ptr<CFrameSet>(new CFrameSet);
    qDebug("m_layerTiles: %p",m_layerTiles.get());
    for (int i=0; i < LAYER_COUNT; ++i) {
        QString path = QString(":/data/layer%1.json").arg(i);
        qDebug("reading : %s", path.toStdString().c_str());
        if (!loadTileLayer(path.toStdString(), g_layerdata, LAYER_TILE_COUNT *i))
        {
            LOGE("failed to load tile data");
        }
        //const char layerTilesFilename[] = ":/data/cs3layers.png";
        path = QString(":/data/layer%1.png").arg(i);
        qDebug("reading: %s", path.toStdString().c_str() );
        CFrameSet tmp;
        if (file.open(path, "rb")) {
            if (!tmp.extract(file)) {
                qDebug("failed to read: %s", path.toStdString().c_str());
            } else {
                CFrameSet * newFrames = tmp[0]->split(TILE_SIZE,TILE_SIZE);
                m_layerTiles->frames().insert(
                    m_layerTiles->frames().end(),
                    std::make_move_iterator(newFrames->frames().begin()),
                    std::make_move_iterator(newFrames->frames().end())
                    );
                qDebug("count: %lu", m_layerTiles->size());
                newFrames->removeAll();
                delete newFrames;
            }
            file.close();
        } else {
            qDebug("failed to open: %s", path.toStdString().c_str());
        }

        LOGI("loading boss data");
        if (loadBossData(":/data/bosses", ":/data/bosses/bosses/data"))
        {
            LOGE("failed to load boss data");
        }
    }
    m_animator->reloadTileData();      
}

void CDlgTest::loadColorMaps()
{
    const char path[] = ":/data/Annie.ini";
    QFileWrap file;
    if (file.open(path, "rb"))
    {
        parseColorMaps(file, m_colormaps);
        file.close();
    }
    else
    {
        qDebug("can't read %s\n", path);
    }
}
