#ifndef DLGTEST_H
#define DLGTEST_H

#include <QTimer>
#include <QDialog>
#include <memory>
#include "runtime/engine_sw.h"
#include "runtime/gamemixin.h"

class CMapFile;

namespace Ui
{
    class CDlgTest;
}

class CDlgTest : public QDialog, public CGameMixin
{
    Q_OBJECT

public:
    explicit CDlgTest(QWidget *parent = nullptr);
    void init(CMapArch *mapfile, const int level) override;
    virtual ~CDlgTest();

protected slots:
    void mainLoop() override;
    void changeZoom();
    void preloadAssets() override;

private:
    QTimer m_timer;
    Ui::CDlgTest *ui;
    std::unique_ptr<EngineSW> m_scene; // renderer split Step 6
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *) override;
    void exitGame();
    void loadColorMaps();
    void sanityTest() override;
    void setZoom(bool zoom) override;
    bool loadScores() override { return true; }
    bool saveScores() override { return true; }
    void stopMusic() override {}
    void startMusic() override {}
    void openMusicForLevel(int) override {}
    void setupTitleScreen() override {}
    void takeScreenshot() override {}
    void toggleFullscreen() override {}
    void manageTitleScreen() override {}
    void toggleGameMenu() override {}
    bool manageGameMenu() override {return false;}
    void manageSplash() override {}
    void manageOptionScreen() override {}
    void load() override {}
    void save() override {}
    void manageUserMenu() override {}
    void manageLevelSummary() override {}
    void initLevelSummary() override {}
    void changeMoodMusic(CGame::GameMode) override {}
    void manageSkillMenu() override {}
};

#endif // DLGTEST_H
