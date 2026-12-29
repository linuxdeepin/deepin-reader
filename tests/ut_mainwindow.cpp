// Copyright (C) 2019 ~ 2020 Uniontech Software Technology Co.,Ltd.
// SPDX-FileCopyrightText: 2023 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "MainWindow.h"
#include "DocSheet.h"
#include "Application.h"
#include "SheetRenderer.h"
#include "Central.h"
#include "CentralDocPage.h"
#include "TitleWidget.h"

#include <DGuiApplicationHelper>

#include <QTimer>
#include <QCloseEvent>
#include <QHoverEvent>
#include <QResizeEvent>

#include "stub.h"
#include "ut_compat.h"
#include <gtest/gtest.h>

static void openFileAsync_stub(const QString &, const QString &, const QString &, const QString &, int, DocSheet *)
{
    return;
}

class TestMainWindow : public ::testing::Test
{
public:
    TestMainWindow(): m_tester(nullptr), m_tester1(nullptr) {}

public:
    virtual void SetUp()
    {
        Stub stub;
        stub.set(ADDR(SheetRenderer, openFileAsync), openFileAsync_stub);

        m_tester = new MainWindow(QStringList());

        QString strPath = UTSOURCEDIR;
        strPath += "/files/1.pdf";
        m_tester1 = new MainWindow(QStringList() << strPath);
    }

    virtual void TearDown()
    {
        delete m_tester;
        delete m_tester1;
    }

protected:
    MainWindow *m_tester;
    MainWindow *m_tester1;
};

TEST_F(TestMainWindow, initTest)
{

}

TEST_F(TestMainWindow, testaddSheet)
{
    QString strPath = UTSOURCEDIR;
    strPath += "/files/1.pdf";
    DocSheet *sheet = new DocSheet(Dr::PDF, strPath, nullptr);
    m_tester->addSheet(sheet);
    delete sheet;
}

TEST_F(TestMainWindow, testhasSheet)
{
    QString strPath = UTSOURCEDIR;
    strPath += "/files/1.pdf";
    DocSheet *sheet = new DocSheet(Dr::PDF, strPath, m_tester);
    m_tester->hasSheet(sheet);
}

TEST_F(TestMainWindow, testactivateSheet)
{
    QString strPath = UTSOURCEDIR;
    strPath += "/files/1.pdf";
    DocSheet *sheet = new DocSheet(Dr::PDF, strPath, m_tester);
    m_tester->activateSheet(sheet);
}

TEST_F(TestMainWindow, testhandleClose)
{
    m_tester->handleClose(false);
    m_tester->handleClose(true);
}

TEST_F(TestMainWindow, testaddFile)
{
    m_tester->addFile("");
}

TEST_F(TestMainWindow, testcloseEvent)
{
    QCloseEvent *event = new QCloseEvent;
    m_tester->closeEvent(event);
    delete event;
}

TEST_F(TestMainWindow, testeventFilter)
{
    QHoverEvent *mouseEvent = createHoverEvent(QEvent::HoverMove, QPointF(100, 100), QPointF(0, 0));
    m_tester->eventFilter(m_tester, mouseEvent);
    delete mouseEvent;

    QEvent *pEvent = new QEvent(QEvent::WindowStateChange);
    m_tester->eventFilter(m_tester, pEvent);
    delete pEvent;

    QResizeEvent *pResizeEvent = new QResizeEvent(QSize(200, 200), QSize(500, 500));
    m_tester->eventFilter(m_tester, pResizeEvent);
    delete pResizeEvent;
}

TEST_F(TestMainWindow, testsetDocTabBarWidget)
{
    m_tester->setDocTabBarWidget(nullptr);
}

TEST_F(TestMainWindow, testonTitleAniFinished)
{
    m_tester->setDocTabBarWidget(nullptr);
    m_tester->onTitleAniFinished();
}

TEST_F(TestMainWindow, testonMainWindowFull)
{
    m_tester->m_lastWindowState = Qt::WindowNoState;

    m_tester->handleMainWindowFull();
    EXPECT_FALSE(m_tester->m_lastWindowState == Qt::WindowFullScreen);

    m_tester->setDocTabBarWidget(new QWidget(m_tester));
    m_tester->handleMainWindowFull();
    EXPECT_TRUE(m_tester->m_lastWindowState == Qt::WindowFullScreen);
}

TEST_F(TestMainWindow, testonMainWindowExitFull)
{
    m_tester1->setDocTabBarWidget(nullptr);
    m_tester1->m_lastWindowState = Qt::WindowFullScreen;
    m_tester1->handleMainWindowExitFull();
    EXPECT_FALSE(m_tester->m_lastWindowState == Qt::WindowFullScreen);
}

TEST_F(TestMainWindow, testresizeFullTitleWidget)
{
    m_tester1->resizeFullTitleWidget();

    m_tester->setDocTabBarWidget(new QWidget(m_tester));
    m_tester1->resizeFullTitleWidget();
}

TEST_F(TestMainWindow, testwindowContainSheet)
{
    MainWindow *pMainwindow = new MainWindow(QStringList());
    QString strPath = UTSOURCEDIR;
    strPath += "/files/1.pdf";
    DocSheet *sheet = new DocSheet(Dr::PDF, strPath, nullptr);
    m_tester->windowContainSheet(sheet);
    delete sheet;
    delete pMainwindow;
}

TEST_F(TestMainWindow, testallowCreateWindow)
{
    m_tester->allowCreateWindow();
}

TEST_F(TestMainWindow, testactivateSheetIfExist)
{
    QString strPath = UTSOURCEDIR;
    strPath += "/files/1.pdf";
    m_tester->activateSheetIfExist("");
    m_tester->activateSheetIfExist(strPath);
}

TEST_F(TestMainWindow, testcreateWindow)
{
    MainWindow *pMainwindow1 = new MainWindow(QStringList());
    MainWindow *pMainwindow2 = m_tester->createWindow(QStringList());

    delete pMainwindow1;
    delete pMainwindow2;
}

TEST_F(TestMainWindow, testcreateWindow1)
{
    QString strPath = UTSOURCEDIR;
    strPath += "/files/1.pdf";
    DocSheet *sheet = new DocSheet(Dr::PDF, strPath, nullptr);

    MainWindow *mw = m_tester->createWindow(sheet);

    delete sheet;
    delete mw;
}

TEST_F(TestMainWindow, testshowDefaultSize)
{
    m_tester->showDefaultSize();
}

TEST_F(TestMainWindow, testonDelayInit)
{
    m_tester->onDelayInit();
}

TEST_F(TestMainWindow, testonUpdateTitleLabelRect)
{
    m_tester->onUpdateTitleLabelRect();
}

TEST_F(TestMainWindow, testonUpdateTitleLabelRectIgnoresTitleWidgetWidth)
{
    Central *central = qobject_cast<Central *>(m_tester1->centralWidget());
    ASSERT_NE(central, nullptr);
    ASSERT_NE(central->titleWidget(), nullptr);

    QWidget *titleLabel = central->docPage()->getTitleLabel();
    ASSERT_NE(titleLabel, nullptr);

    m_tester1->onUpdateTitleLabelRect();
    int width = titleLabel->minimumWidth();
    ASSERT_GT(width, 0);

    // titleWidget 当前宽度是标题栏布局的结果,标题宽度若随之变化,会与 setFixedWidth 互相触发形成死循环
    central->titleWidget()->resize(central->titleWidget()->width() + 100, central->titleWidget()->height());
    m_tester1->onUpdateTitleLabelRect();

    EXPECT_EQ(titleLabel->minimumWidth(), width);
}

TEST_F(TestMainWindow, testupdateOrderWidgets)
{
    m_tester->updateOrderWidgets(QList<QWidget *>());
}

TEST_F(TestMainWindow, testinitDynamicLibPath)
{
    m_tester->initDynamicLibPath();
}

TEST_F(TestMainWindow, testlibPath)
{
    QString result = m_tester->libPath("libzpdcallback.so");
    EXPECT_TRUE(result.isEmpty() || result.contains("libzpdcallback"));

    QString resultEmpty = m_tester->libPath("nonexistent_lib_xyz.so");
    EXPECT_TRUE(resultEmpty.isEmpty());
}

TEST_F(TestMainWindow, testCentralDocPageFullScreen)
{
    // Access CentralDocPage through MainWindow to test isFullScreen/openFullScreen
    // which require a 3-level parent hierarchy (CentralDocPage -> Central -> ... -> MainWindow)
    if (m_tester->m_central) {
        CentralDocPage *docPage = m_tester->m_central->docPage();
        if (docPage) {
            // isFullScreen will return false since window is not shown as fullscreen
            EXPECT_FALSE(docPage->isFullScreen());

            // openFullScreen - this would actually set fullscreen state
            // We call it but immediately quit fullscreen to avoid leaving state
            docPage->openFullScreen();
            // Restore by calling quitFullScreen if it was set
            if (m_tester->isFullScreen()) {
                docPage->quitFullScreen(true);
            }
        }
    }
    SUCCEED();
}

TEST_F(TestMainWindow, testInitUILambdaSizeMode)
{
    // Trigger sizeModeChanged lambda registered in MainWindow::initUI
    DGuiApplicationHelper *helper = DGuiApplicationHelper::instance();
    emit helper->sizeModeChanged(DGuiApplicationHelper::CompactMode);
    emit helper->sizeModeChanged(DGuiApplicationHelper::NormalMode);
    SUCCEED();
}

TEST_F(TestMainWindow, UT_MainWindow_setInitialActiveFile_001)
{
    m_tester->setInitialActiveFile(QString());
    m_tester->setInitialActiveFile("/tmp/ut_not_exist_active_file.pdf");
    SUCCEED();
}
