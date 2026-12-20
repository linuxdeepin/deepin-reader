// Copyright (C) 2019 - 2026 Uniontech Software Technology Co.,Ltd.
// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "CentralDocPage.h"
#include "DocSheet.h"
#include "DocTabBar.h"
#include "MainWindow.h"
#include "SaveDialog.h"
#include "SlideWidget.h"
#include "Application.h"
#include "DBusObject.h"
#include "SheetBrowser.h"
#include "TextEditWidget.h"
#include "ddlog.h"

#include <DDialog>
#include <DTitlebar>
#include <DFileDialog>

#include <QVBoxLayout>
#include <QStackedLayout>
#include <QDesktopServices>
#include <QScreen>
#include <QUrl>
#include <QPointer>
#include <QDesktopServices>
#include <QScrollBar>
#include <QStackedLayout>
#include <QMimeType>
#include <QMimeDatabase>
#include <QProcess>
#include <QUuid>
#include <QTimer>
#include <QDebug>
#include <QScreen>
#include <QStandardPaths>

#include <malloc.h>
extern "C" {
#include "load_libs.h"
}

/**
 * @brief pathControl,判断deepin-reader是否被禁止访问sPath。
 * @param sPath 要访问的目录
 * @return deepin-reader是否被禁止访问
 */
static bool pathControl(const QString &sPath) noexcept
{
    qCInfo(appLog) << "pathControl";
    /**
     * docPath: 文档目录
     * picPath：图片目录
     */
    QString docPath = QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation).first();
    QString picPath = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation).first();
    /**
     * 调用debus接口，获取被禁止读取的应用
     */
    QDBusMessage reply;
    QDBusInterface iface("com.deepin.FileArmor1", "/com/deepin/FileArmor1", "com.deepin.FileArmor1", QDBusConnection::systemBus());
    if (iface.isValid()) {
        qCInfo(appLog) << "iface isValid";
        if (sPath.startsWith(docPath)) {
            qCInfo(appLog) << "docPath";
            reply = iface.call("GetApps", docPath);
        } else if (sPath.startsWith(picPath)) {
            qCInfo(appLog) << "picPath";
            reply = iface.call("GetApps", picPath);
        }
        qCInfo(appLog) << "iface isValid";
    }
    if (reply.type() == QDBusMessage::ReplyMessage) {
        qCInfo(appLog) << "reply.type() == QDBusMessage::ReplyMessage";
        /**
         * lValue：被禁止读取的应用列表，deepin-reader在列表中返回true
         */
        QList<QString> lValue = reply.arguments().takeFirst().toStringList();
        QString strApp = QStandardPaths::findExecutable("deepin-reader");
        qCInfo(appLog) << "lValue :" << lValue << " strApp: " << strApp;
        if (lValue.contains(strApp)) {
            qCInfo(appLog) << "lValue.contains(strApp)";
            return true;
        }
    }
    qCInfo(appLog) << "return false";
    return false;
}

CentralDocPage::CentralDocPage(DWidget *parent)
    : BaseWidget(parent)
{
    qCDebug(appLog) << "Initializing CentralDocPage...";
    m_tabBar = new DocTabBar(this);
    connect(m_tabBar, SIGNAL(sigTabChanged(DocSheet *)), this, SLOT(onTabChanged(DocSheet *)));
    connect(m_tabBar, SIGNAL(sigTabMoveIn(DocSheet *)), this, SLOT(onTabMoveIn(DocSheet *)));
    connect(m_tabBar, SIGNAL(sigTabClosed(DocSheet *)), this, SLOT(onTabClosed(DocSheet *)));
    connect(m_tabBar, SIGNAL(sigTabMoveOut(DocSheet *)), this, SLOT(onTabMoveOut(DocSheet *)));
    connect(m_tabBar, SIGNAL(sigTabNewWindow(DocSheet *)), this, SLOT(onTabNewWindow(DocSheet *)));
    connect(m_tabBar, SIGNAL(sigNeedOpenFilesExec()), this, SIGNAL(sigNeedOpenFilesExec()));
    connect(m_tabBar, SIGNAL(sigNeedActivateWindow()), this, SIGNAL(sigNeedActivateWindow()));

    m_stackedLayout = new QStackedLayout;
    m_mainLayout = new QVBoxLayout(this);

    m_mainLayout->addWidget(m_tabBar);
    m_mainLayout->addItem(m_stackedLayout);
    m_mainLayout->setContentsMargins(0, 10, 0, 0);
    m_mainLayout->setSpacing(0);

    this->setLayout(m_mainLayout);

    m_tabLabel = new DLabel(this);
    m_tabLabel->setElideMode(Qt::ElideMiddle);
    m_tabLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Expanding);
    m_tabLabel->setAlignment(Qt::AlignCenter);
    connect(this, SIGNAL(sigSheetCountChanged(int)), this, SLOT(onSheetCountChanged(int)));

    QWidget *mainwindow = parent->parentWidget();
    if (mainwindow) {
        qCInfo(appLog) << "mainwindow";
        DIconButton *leftButton = m_tabBar->findChild<DIconButton *>("leftButton");
        DIconButton *rightButton = m_tabBar->findChild<DIconButton *>("rightButton");
        DIconButton *addButton = m_tabBar->findChild<DIconButton *>("AddButton");

        QList<QWidget *> orderlst = mainwindow->property("orderlist").value<QList<QWidget *>>();
        orderlst << leftButton;
        orderlst << rightButton;
        orderlst << addButton;
        mainwindow->setProperty("orderlist", QVariant::fromValue(orderlst));
        mainwindow->setProperty("orderWidgets", QVariant::fromValue(orderlst));
    }
}

CentralDocPage::~CentralDocPage()
{
    // qCDebug(appLog) << "Destroying CentralDocPage...";
}

bool CentralDocPage::firstThumbnail(QString filePath, QString thumbnailPath)
{
    qCInfo(appLog) << "firstThumbnail";
    int fileType = Dr::fileType(filePath);
    if (Dr::DJVU == fileType) {
        qCInfo(appLog) << "Dr::DJVU == fileType";
        QImage image = DocSheet::firstThumbnail(filePath);
        if (image.isNull())
            return false;
        return image.save(thumbnailPath, "PNG");
    }

    return false;
}

void CentralDocPage::openCurFileFolder()
{
    qCInfo(appLog) << "openCurFileFolder";
    DocSheet *sheet = getCurSheet();
    if (nullptr == sheet) {
        qCWarning(appLog) << "No current sheet to open folder for";
        return;
    }

    QString filePath = sheet->filePath();
    QUrl displayUrl = QUrl(filePath);
    qCDebug(appLog) << "在文件夹中显示当前文件: " << displayUrl;
    QDBusInterface interface(QStringLiteral("org.freedesktop.FileManager1"),
                                 QStringLiteral("/org/freedesktop/FileManager1"),
                                 QStringLiteral("org.freedesktop.FileManager1"));
    if (interface.isValid()) {
        qCInfo(appLog) << "interface isValid";
        QStringList list;
        list << displayUrl.toString();
        interface.call("ShowItems", list, "");
    }

//    bool result = QProcess::startDetached(QString("dde-file-manager \"%1\" --show-item").arg(filePath));
//    if (!result) {
//        QDesktopServices::openUrl(QUrl(QFileInfo(filePath).dir().path()));
//    }
}

void CentralDocPage::onSheetFileChanged(DocSheet *sheet)
{
    qCInfo(appLog) << "onSheetFileChanged";
    if (DocSheet::existFileChanged()) {
        DBusObject::instance()->blockShutdown();
    } else {
        DBusObject::instance()->unBlockShutdown();
    }

    if (nullptr == sheet || sheet != getCurSheet())
        return;

    emit sigCurSheetChanged(sheet);
}

void CentralDocPage::onSheetOperationChanged(DocSheet *sheet)
{
    qCInfo(appLog) << "onSheetOperationChanged";
    if (nullptr == sheet || sheet != getCurSheet())
        return;

    emit sigCurSheetChanged(sheet);
}

void CentralDocPage::addSheet(DocSheet *sheet)
{
    qCInfo(appLog) << "addSheet";
    m_tabBar->insertSheet(sheet);

    enterSheet(sheet);
}

void CentralDocPage::addFileAsync(const QString &filePath)
{
    qCDebug(appLog) << "正在打开文档: " << filePath;
    //判断在打开的文档中是否有filePath，如果有则切到相应的sheet，反之执行打开操作
    if (m_tabBar) {
        int index = m_tabBar->indexOfFilePath(filePath);
        if (index >= 0 && index < m_tabBar->count()) {
            qCInfo(appLog) << "此文档已经被打开，自动跳转到该文档界面";
            m_tabBar->setCurrentIndex(index);
            return;
        }
    }

    // 打开新文件前，保存当前 sheet 的阅读状态
    DocSheet *curSheet = getCurSheet();
    if (curSheet && curSheet->opened()) {
        curSheet->saveCurrentViewState();
    }

    Dr::FileType fileType = Dr::fileType(filePath);
    bool supported = Dr::PDF == fileType || Dr::DJVU == fileType || Dr::DOCX == fileType;
#ifdef XPS_SUPPORT_ENABLED
    supported = supported || Dr::XPS == fileType;
#endif
#ifdef OFD_SUPPORT_ENABLED
    supported = supported || Dr::OFD == fileType;
#endif
    if (!supported) {
        if (pathControl(filePath)) {
            qCInfo(appLog) << "没有权限读取该文件";
            return;
        }
        showTips(m_stackedLayout->currentWidget(), tr("The format is not supported"), 1);
        qCWarning(appLog) << "不支持该文件格式!（仅支持PDF、DJVU、DOCX、XPS、OFD）文件格式:" << fileType << "(Unknown = 0, PDF = 1, DJVU = 2, DOCX = 3, PS  = 4, DOC = 5, PPTX = 6, XPS = 7, OFD = 8)";
        return;
    }

    DocSheet *sheet = new DocSheet(fileType, filePath, this);

    connect(sheet, SIGNAL(sigFileChanged(DocSheet *)), this, SLOT(onSheetFileChanged(DocSheet *)));
    connect(sheet, SIGNAL(sigOperationChanged(DocSheet *)), this, SLOT(onSheetOperationChanged(DocSheet *)));
    connect(sheet, SIGNAL(sigFindOperation(const int &)), this, SIGNAL(sigFindOperation(const int &)));
    connect(sheet, &DocSheet::sigFileOpened, this, &CentralDocPage::onOpened);
    // 监听恢复阅读位置提示信号，转发给 Central 显示
    connect(sheet, &DocSheet::sigShowRestoreTip, this, &CentralDocPage::sigShowRestoreTip);

    m_stackedLayout->addWidget(sheet);

    m_stackedLayout->setCurrentWidget(sheet);

    m_tabBar->insertSheet(sheet);

    this->activateWindow();

    sheet->defaultFocus();

    emit sigSheetCountChanged(m_stackedLayout->count());

    emit sigCurSheetChanged(static_cast<DocSheet *>(m_stackedLayout->currentWidget()));

    sheet->openFileAsync("");
}

void CentralDocPage::onOpened(DocSheet *sheet, deepin_reader::Document::Error error)
{
    qCInfo(appLog) << "onOpened";
    if (deepin_reader::Document::FileError == error || deepin_reader::Document::FileDamaged == error || deepin_reader::Document::ConvertFailed == error) {
        qCWarning(appLog) << "Failed to open document:" << sheet->filePath() << "Error:" << error;
        sheet->closeFindWidget();

        m_stackedLayout->removeWidget(sheet);

        m_tabBar->removeSheet(sheet);

        emit sigSheetCountChanged(m_stackedLayout->count());

        emit sigCurSheetChanged(static_cast<DocSheet *>(m_stackedLayout->currentWidget()));

        sheet->deleteLater();

        if (deepin_reader::Document::FileError == error)
            showTips(nullptr, tr("Open failed"), 1);
        else if (deepin_reader::Document::FileDamaged == error)
            showTips(nullptr, tr("Please check if the file is damaged"), 1);
        else if (deepin_reader::Document::ConvertFailed == error)
            showTips(nullptr, tr("Conversion failed, please check if the file is damaged"), 1);

        return;
    }

    if (nullptr == sheet)
        return;

    this->activateWindow();

    sheet->defaultFocus();
}


void CentralDocPage::onTabChanged(DocSheet *sheet)
{
    qCInfo(appLog) << "onTabChanged";
    if (nullptr != sheet) {
        qCInfo(appLog) << "sheet is not null";

        // 离开当前 sheet 前，保存其阅读状态
        QPointer<DocSheet> prevSheet = qobject_cast<DocSheet *>(m_stackedLayout->currentWidget());
        if (prevSheet && prevSheet != sheet && prevSheet->opened()) {
            // 关闭前一个 sheet 的搜索框,防止切换标签后搜索串档
            prevSheet->closeFindWidget();
            prevSheet->saveCurrentViewState();
        }

        m_stackedLayout->setCurrentWidget(sheet);

        // 切换到新 sheet 后，恢复其已保存的阅读状态
        sheet->restoreSavedViewState();

        sheet->defaultFocus();
    }

    emit sigCurSheetChanged(sheet);
}

void CentralDocPage::onTabMoveIn(DocSheet *sheet)
{
    qCInfo(appLog) << "onTabMoveIn";
    if (nullptr == sheet)
        return;

    enterSheet(sheet);
}

void CentralDocPage::onTabClosed(DocSheet *sheet)
{
    qCDebug(appLog) << "(" << __FUNCTION__ << ") 标题栏点击，关闭当前标签页";
    closeSheet(sheet, true);
}

void CentralDocPage::onTabMoveOut(DocSheet *sheet)
{
    qCInfo(appLog) << "onTabMoveOut";
    if (nullptr == sheet)
        return;

    leaveSheet(sheet);

    if (m_stackedLayout->count() <= 0) {
        emit sigNeedClose();
        return;
    }
}

void CentralDocPage::onTabNewWindow(DocSheet *sheet)
{
    qCInfo(appLog) << "onTabNewWindow";
    leaveSheet(sheet);

    MainWindow *window = MainWindow::createWindow(sheet);

    window->move(QCursor::pos());

    window->show();
}

void CentralDocPage::onCentralMoveIn(DocSheet *sheet)
{
    qCInfo(appLog) << "onCentralMoveIn";
    addSheet(sheet);
}

void CentralDocPage::leaveSheet(DocSheet *sheet)
{
    qCInfo(appLog) << "leaveSheet";
    if (nullptr == sheet)
        return;

    m_stackedLayout->removeWidget(sheet);

    disconnect(sheet, SIGNAL(sigFileChanged(DocSheet *)), this, SLOT(onSheetFileChanged(DocSheet *)));
    disconnect(sheet, SIGNAL(sigOperationChanged(DocSheet *)), this, SLOT(onSheetOperationChanged(DocSheet *)));
    disconnect(sheet, SIGNAL(sigFindOperation(const int &)), this, SIGNAL(sigFindOperation(const int &)));

    emit sigSheetCountChanged(m_stackedLayout->count());

    emit sigCurSheetChanged(static_cast<DocSheet *>(m_stackedLayout->currentWidget()));
}

bool CentralDocPage::closeSheet(DocSheet *sheet, bool needToBeSaved)
{
    qCDebug(appLog) << "(" << __FUNCTION__ << ") 关闭当前 sheet";
    qCDebug(appLog) << "当前 sheet 数量: " <<  DocSheet::g_sheetList.size();

    if (nullptr == sheet)
        return false;

    //是否存在当前标签
    if (!DocSheet::existSheet(sheet))
        return false;

    //如果文档有变动且需要保存
    if (sheet->fileChanged() && needToBeSaved) {
        qCInfo(appLog) << "sheet->fileChanged() && needToBeSaved";
        int result = SaveDialog::showExitDialog(QFileInfo(sheet->filePath()).fileName(), this);

        if (result <= 0) {
            qCInfo(appLog) << "result <= 0";
            return false;
        }

        if (result == 2) {
            //docx的保存将会当做另存为处理
            if (Dr::DOCX == sheet->fileType()) {
                qCInfo(appLog) << "Dr::DOCX == sheet->fileType()";
                if (!saveAsSheet(sheet))
                    return false;
            } else {
                qCInfo(appLog) << "Dr::DOCX != sheet->fileType()";
                if (!sheet->saveData())
                    return false;
            }
        }
    }

    // 关闭标签前先关闭该标签的搜索框，防止 FindWidget 残留并继续访问即将销毁的 DocSheet
    sheet->closeFindWidget();

    m_stackedLayout->removeWidget(sheet);

    if (m_tabBar) {
        qCInfo(appLog) << "m_tabBar";
        m_tabBar->removeSheet(sheet);
    }

    emit sigSheetCountChanged(m_stackedLayout->count());

    emit sigCurSheetChanged(static_cast<DocSheet *>(m_stackedLayout->currentWidget()));
#if _ZPD_
    if (getLoadLibsInstance()->m_document_close) {
        qCInfo(appLog) << "调用三方库document_close " /*<< sheet->filePath()*/;
        getLoadLibsInstance()->m_document_close(sheet->filePath().toLocal8Bit().data());
    }
#endif
    delete sheet;

    qCDebug(appLog) << "现存 sheet 数量: " <<  DocSheet::g_sheetList.size();
    return true;
}

bool CentralDocPage::closeAllSheets(bool needToBeSaved)
{
    qCDebug(appLog) << "正在关闭所有 sheet ...";
    QList<DocSheet *> sheets = m_tabBar->getSheets();

    if (sheets.count() > 0) {
        for (int i = 0; i < sheets.count(); ++i) {
            showSheet(sheets[i]);
            if (!closeSheet(sheets[i], needToBeSaved))
                return false;
        }
    }

    qCDebug(appLog) << "所有 sheet 已关闭";
    return true;
}

void CentralDocPage::enterSheet(DocSheet *sheet)
{
    qCInfo(appLog) << "enterSheet";
    if (nullptr == sheet)
        return;

    sheet->setParent(this);

    connect(sheet, SIGNAL(sigFileChanged(DocSheet *)), this, SLOT(onSheetFileChanged(DocSheet *)));
    connect(sheet, SIGNAL(sigOperationChanged(DocSheet *)), this, SLOT(onSheetOperationChanged(DocSheet *)));
    connect(sheet, SIGNAL(sigFindOperation(const int &)), this, SIGNAL(sigFindOperation(const int &)));

    // 监听恢复阅读位置提示信号，转发给 Central 显示
    connect(sheet, &DocSheet::sigShowRestoreTip, this, &CentralDocPage::sigShowRestoreTip);

    m_stackedLayout->addWidget(sheet);

    m_stackedLayout->setCurrentWidget(sheet);

    sheet->defaultFocus();

    emit sigSheetCountChanged(m_stackedLayout->count());

    emit sigCurSheetChanged(static_cast<DocSheet *>(m_stackedLayout->currentWidget()));
    qCInfo(appLog) << "enterSheet end";
}

bool CentralDocPage::hasSheet(DocSheet *sheet)
{
    qCInfo(appLog) << "hasSheet";
    if (nullptr == sheet)
        return false;

    auto sheets = this->findChildren<DocSheet *>();

    for (int i = 0; i < sheets.count(); ++i) {
        if (sheets[i] == sheet && DocSheet::existSheet(sheet)) {
            return true;
        }
    }

    return false;
}

void CentralDocPage::showSheet(DocSheet *sheet)
{
    qCInfo(appLog) << "showSheet";
    if (nullptr == sheet)
        return;

    m_tabBar->showSheet(sheet);
}

QList<DocSheet *> CentralDocPage::getSheets()
{
    qCInfo(appLog) << "getSheets";
    return m_tabBar->getSheets();
}

void CentralDocPage::setActiveTabByFilePath(const QString &filePath)
{
    qCInfo(appLog) << "setActiveTabByFilePath - file:" << filePath;
    if (!m_tabBar || filePath.isEmpty())
        return;

    // 设置 m_delayIndex，使后续 onSetCurrentIndex 延时定时器激活正确的标签
    m_tabBar->setPendingActiveFile(filePath);

    int idx = m_tabBar->indexOfFilePath(filePath);
    if (idx < 0)
        return;

    if (m_tabBar->currentIndex() != idx) {
        // 标签栏索引不同，切换会触发 currentChanged → onTabChanged → 内容自动切换
        m_tabBar->setCurrentIndex(idx);
    } else {
        // 标签栏索引已正确，但内容区可能不一致
        // （addFileAsync 每次都调用 setCurrentWidget，导致内容区停留在最后一个文档）
        // 此时 setCurrentIndex(idx) 不会触发 currentChanged，需要同步触发当前标签页选中文档的渲染
        DocSheet *sheet = getSheet(filePath);
        if (sheet && m_stackedLayout->currentWidget() != sheet) {
            QPointer<DocSheet> prevSheet = qobject_cast<DocSheet *>(m_stackedLayout->currentWidget());
            if (prevSheet && prevSheet != sheet && prevSheet->opened()) {
                prevSheet->saveCurrentViewState();
            }
            m_stackedLayout->setCurrentWidget(sheet);
            sheet->restoreSavedViewState();
            sheet->defaultFocus();
            emit sigCurSheetChanged(sheet);
        }
    }
}

bool CentralDocPage::saveCurrent()
{
    qCDebug(appLog) << "Attempting to save current document";
    return saveSheet(getCurSheet());
}

bool CentralDocPage::saveSheet(DocSheet *sheet)
{
    if (nullptr == sheet) {
        qCWarning(appLog) << "No current sheet to save";
        return false;
    }

    if (!sheet->fileChanged()) {
        return false;
    }

    //docx的保存将会当做另存为处理
    if (Dr::DOCX == sheet->fileType()) {
        return saveAsSheet(sheet);
    }

    if (!sheet->saveData()) {
        showTips(sheet, tr("Save failed"), 1);
        return false;
    }

    sigCurSheetChanged(sheet);

    showTips(sheet, tr("Saved successfully"));

    qCInfo(appLog) << "saveCurrent end, return true";
    return true;
}

bool CentralDocPage::saveAsCurrent()
{
    qCDebug(appLog) << "Attempting to save current document as...";
    return saveAsSheet(getCurSheet());
}

bool CentralDocPage::saveAsSheet(DocSheet *sheet)
{
    if (nullptr == sheet)
        return false;

    //获取保存的文件路径，其中docx保存时应该以pdf后缀名称来显示
    QString showFilePath = sheet->filePath();

    if (Dr::DOCX == sheet->fileType())
        showFilePath.replace(".docx", ".pdf");

    QString saveFilePath = DFileDialog::getSaveFileName(this, tr("Save as"), showFilePath, sheet->filter());

    //被用户取消
    if (saveFilePath.isEmpty())
        return false;

    //文件名合法性判断
    if (Dr::PDF == sheet->fileType() || Dr::DOCX == sheet->fileType()) {
        qCInfo(appLog) << "Dr::PDF == sheet->fileType() || Dr::DOCX == sheet->fileType()";
        if (saveFilePath.endsWith("/.pdf")) {
            DDialog dlg("", tr("Invalid file name"));
            dlg.setIcon(QIcon::fromTheme(QString("dr_") + "exception-logo"));
            dlg.addButtons(QStringList() << tr("OK", "button"));
            QMargins mar(0, 0, 0, 30);
            dlg.setContentLayoutContentsMargins(mar);
            dlg.exec();
            return false;
        }
    } else if (Dr::DJVU == sheet->fileType()) {
        qCInfo(appLog) << "Dr::DJVU == sheet->fileType()";
        if (saveFilePath.endsWith("/.djvu")) {
            DDialog dlg("", tr("Invalid file name"));
            dlg.setIcon(QIcon::fromTheme(QString("dr_") + "exception-logo"));
            dlg.addButtons(QStringList() << tr("OK", "button"));
            QMargins mar(0, 0, 0, 30);
            dlg.setContentLayoutContentsMargins(mar);
            dlg.exec();
            return false;
        }
    }

    bool ret = false;
    // 当源文件和目标文件(非docx格式)相同时，走保存的逻辑
    if (showFilePath == saveFilePath && Dr::DOCX != sheet->fileType()) {
        qCInfo(appLog) << "showFilePath == saveFilePath && Dr::DOCX != sheet->fileType()";
        ret = saveSheet(sheet);
        handleBlockShutdown();
    } else {
        qCInfo(appLog) << "showFilePath != saveFilePath || Dr::DOCX == sheet->fileType()";
        ret = sheet->saveAsData(saveFilePath);
    }

    return ret;
}

DocSheet *CentralDocPage::getCurSheet()
{
    qCInfo(appLog) << "getCurSheet";
    if (m_stackedLayout != nullptr) {
        return dynamic_cast<DocSheet *>(m_stackedLayout->currentWidget());
    }

    return nullptr;
}

DocSheet *CentralDocPage::getSheet(const QString &filePath)
{
    qCInfo(appLog) << "getSheet";
    auto sheets = this->findChildren<DocSheet *>();
    foreach (auto sheet, sheets) {
        if (sheet->filePath() == filePath) {
            return sheet;
        }
    }

    return nullptr;
}

void CentralDocPage::handleShortcut(const QString &s)
{
    qCInfo(appLog) << "handleShortcut";
    if (s == Dr::key_esc && m_slideWidget) {
        quitSlide();
        return;
    }

    if (s == Dr::key_f11 && m_slideWidget) { //幻灯片时 f11设置为不起作    用
        qCInfo(appLog) << "s == Dr::key_f11 && m_slideWidget";
        return;
    }

    if (s == Dr::key_esc && !m_magniferSheet.isNull() && m_magniferSheet->magnifierOpened()) {
        quitMagnifer();
        qCInfo(appLog) << "quitMagnifer";
        return;
    }

    if ((s == Dr::key_esc || s == Dr::key_f11) && getCurSheet() && getCurSheet()->closeFullScreen())
        return;

    // 注释框显示时，按Esc键关闭注释框
    if ((s == Dr::key_esc)
            && getCurSheet()
            && getCurSheet()->getSheetBrowser()
            && getCurSheet()->getSheetBrowser()->getNoteEditWidget()
            && getCurSheet()->getSheetBrowser()->getNoteEditWidget()->isVisible()) {
        getCurSheet()->getSheetBrowser()->getNoteEditWidget()->close();
        return;
    }

    if (s == Dr::key_ctrl_home) {
        qCInfo(appLog) << "s == Dr::key_ctrl_home";
        auto sheet = getCurSheet();
        if (sheet) {
            sheet->dismissRestoreTip();
            sheet->jumpToFirstPage();
        }
    }
    if (s == Dr::key_ctrl_end) {
        qCInfo(appLog) << "s == Dr::key_ctrl_end";
        auto sheet = getCurSheet();
        if (sheet)
            sheet->jumpToLastPage();
    }

    if (m_slideWidget) {
        m_slideWidget->handleKeyPressEvent(s);
        return;
    }

    if (s == Dr::key_ctrl_s) {
        qCInfo(appLog) << "s == Dr::key_ctrl_s";
        saveCurrent();
        handleBlockShutdown();
    } else if (s == Dr::key_ctrl_shift_s) {
        qCInfo(appLog) << "s == Dr::key_ctrl_shift_s";
        saveAsCurrent();
    } else if (s == Dr::key_f5) {
        qCInfo(appLog) << "s == Dr::key_f5";
        openSlide();
    } else if (s == Dr::key_alt_z) {
        qCInfo(appLog) << "s == Dr::key_alt_z";
        openMagnifer();
    } else { //  以下都是需要 CurSheet 不为空的操作
        auto sheet = getCurSheet();
        if (sheet) {
            if (s == Dr::key_ctrl_p) {
                qCInfo(appLog) << "s == Dr::key_ctrl_p";
                QTimer::singleShot(1, sheet, SLOT(onPopPrintDialog()));
            } else if (s == Dr::key_alt_1) {
                qCInfo(appLog) << "s == Dr::key_alt_1";
                sheet->setMouseShape(Dr::MouseShapeNormal);
            } else if (s == Dr::key_alt_2) {
                qCInfo(appLog) << "s == Dr::key_alt_2";
                sheet->setMouseShape(Dr::MouseShapeHand);
            } else if (s == Dr::key_ctrl_1) {
                qCInfo(appLog) << "s == Dr::key_ctrl_1";
                sheet->setScaleMode(Dr::FitToPageDefaultMode);
            } else if (s == Dr::key_ctrl_m) {
                qCInfo(appLog) << "s == Dr::key_ctrl_m";
                sheet->setSidebarVisible(true);
            } else if (s == Dr::key_ctrl_2) {
                qCInfo(appLog) << "s == Dr::key_ctrl_2";
                sheet->setScaleMode(Dr::FitToPageHeightMode);
            } else if (s == Dr::key_ctrl_3) {
                qCInfo(appLog) << "s == Dr::key_ctrl_3";
                sheet->setScaleMode(Dr::FitToPageWidthMode);
            } else if (s == Dr::key_ctrl_r) {
                qCInfo(appLog) << "s == Dr::key_ctrl_r";
                sheet->rotateLeft();
            } else if (s == Dr::key_ctrl_shift_r) {
                qCInfo(appLog) << "s == Dr::key_ctrl_shift_r";
                sheet->rotateRight();
            } else if (s == Dr::key_alt_harger || s == Dr::key_ctrl_equal) {
                qCInfo(appLog) << "s == Dr::key_alt_harger || s == Dr::key_ctrl_equal";
                sheet->zoomin();
            } else if (s == Dr::key_ctrl_smaller) {
                qCInfo(appLog) << "s == Dr::key_ctrl_smaller";
                sheet->zoomout();
            } else if (s == Dr::key_ctrl_d) {
                qCInfo(appLog) << "s == Dr::key_ctrl_d";
                sheet->setBookMark(sheet->currentIndex(), true);
            } else if (s == Dr::key_ctrl_f) {
                qCInfo(appLog) << "s == Dr::key_ctrl_f";
                sheet->prepareSearch();
            } else if (s == Dr::key_ctrl_c) {
                qCInfo(appLog) << "s == Dr::key_ctrl_c";
                sheet->copySelectedText();
            } else if (s == Dr::key_alt_h) {
                qCInfo(appLog) << "s == Dr::key_alt_h";
                sheet->highlightSelectedText();
            } else if (s == Dr::key_alt_a) {
                qCInfo(appLog) << "s == Dr::key_alt_a";
                sheet->addSelectedTextHightlightAnnotation();
            } else if (s == Dr::key_down) {
                // 上下键按固定像素滚动（每次约一行）
                if (sheet->getSheetBrowser()) {
                    sheet->getSheetBrowser()->verticalScrollBar()->setValue(
                        sheet->getSheetBrowser()->verticalScrollBar()->value() + Dr::key_scroll_step_pixels);
                }
            } else if (s == Dr::key_up) {
                // 上下键按固定像素滚动（每次约一行）
                if (sheet->getSheetBrowser()) {
                    sheet->getSheetBrowser()->verticalScrollBar()->setValue(
                        sheet->getSheetBrowser()->verticalScrollBar()->value() - Dr::key_scroll_step_pixels);
                }
            }
            // 屏蔽右侧区域的切页快捷键，使用默认的滚动效果
            /*else if (s == Dr::key_left) {
                qCInfo(appLog) << "s == Dr::key_left";
                sheet->jumpToPrevPage();
            } else if (s == Dr::key_right) {
                qCInfo(appLog) << "s == Dr::key_right";
                sheet->jumpToNextPage();
            } */else if (s == Dr::key_f11) {
                qCInfo(appLog) << "s == Dr::key_f11";
                sheet->openFullScreen();
            }
        }
    }
    qCInfo(appLog) << "handleShortcut end";
}

void CentralDocPage::showTips(QWidget *parent, const QString &tips, int iconIndex)
{
    qCInfo(appLog) << "showTips";
    emit sigNeedShowTips(parent, tips, iconIndex);
}

void CentralDocPage::openMagnifer()
{
    qCDebug(appLog) << "Opening magnifier tool";
    quitMagnifer();

    m_magniferSheet = getCurSheet();

    if (!m_magniferSheet.isNull())
        m_magniferSheet->openMagnifier();
}

//  取消放大镜
void CentralDocPage::quitMagnifer()
{
    qCInfo(appLog) << "quitMagnifer";
    if (!m_magniferSheet.isNull() && m_magniferSheet->magnifierOpened()) {
        m_magniferSheet->closeMagnifier();
        m_magniferSheet = nullptr;
    }
}

void CentralDocPage::openSlide()
{
    qCDebug(appLog) << "Opening slide mode";
    DocSheet *docSheet = getCurSheet();
    if (docSheet && docSheet->opened() && m_slideWidget == nullptr) {
        m_slideWidget = new SlideWidget(getCurSheet());
        // Use QScreen instead of QDesktopWidget
        QRect screenGeometry = QGuiApplication::primaryScreen()->geometry();
        m_slideWidget->move(screenGeometry.center() - m_slideWidget->rect().center());
    }
}

void CentralDocPage::quitSlide()
{
    qCInfo(appLog) << "quitSlide";
    if (m_slideWidget) {
        qCInfo(appLog) << "m_slideWidget";
        m_slideWidget->close();
        m_slideWidget = nullptr;
    }
}

bool CentralDocPage::isSlide()
{
    // qCInfo(appLog) << "isSlide";
    return m_slideWidget != nullptr;
}

void CentralDocPage::prepareSearch()
{
    qCInfo(appLog) << "prepareSearch";
    DocSheet *docSheet = getCurSheet();

    if (docSheet)
        docSheet->prepareSearch();
}

// Walk up the fixed three-level parent chain safely: parentWidget() may
// return nullptr at any level (embedded or test environments), and calling
// parentWidget() on a null pointer crashes.
static MainWindow *parentMainWindow(CentralDocPage *page)
{
    QWidget *widget = page;
    for (int i = 0; i < 3 && widget != nullptr; ++i) {
        widget = widget->parentWidget();
    }
    return widget != nullptr ? dynamic_cast<MainWindow *>(widget) : nullptr;
}

bool CentralDocPage::isFullScreen()
{
    // qCInfo(appLog) << "isFullScreen";
    MainWindow *mainWindow = parentMainWindow(this);

    if (nullptr == mainWindow)
        return false;

    return mainWindow->isFullScreen();
}

void CentralDocPage::openFullScreen()
{
    qCInfo(appLog) << "openFullScreen";
    MainWindow *mainWindow = parentMainWindow(this);

    if (nullptr == mainWindow)
        return;

    if (!mainWindow->isFullScreen()) {
        m_mainLayout->removeWidget(m_tabBar);

        mainWindow->setDocTabBarWidget(m_tabBar);

        if (!mainWindow->windowState().testFlag(Qt::WindowFullScreen)) {
            mainWindow->setWindowState(mainWindow->windowState() | Qt::WindowFullScreen);
            mainWindow->handleMainWindowFull();
        }
    }
}

bool CentralDocPage::quitFullScreen(bool force)
{
    qCInfo(appLog) << "quitFullScreen";
    MainWindow *mainWindow = parentMainWindow(this);

    if (nullptr == mainWindow)
        return false;

    if (mainWindow->isFullScreen() || force) {
        qCInfo(appLog) << "mainWindow->isFullScreen() || force";
        m_tabBar->setParent(this);

        m_mainLayout->insertWidget(0, m_tabBar);

        m_tabBar->setVisible(m_tabBar->count() > 1);

        mainWindow->setDocTabBarWidget(nullptr);


        if (mainWindow->windowState().testFlag(Qt::WindowFullScreen)) {
            mainWindow->setWindowState(mainWindow->windowState() & ~ Qt::WindowFullScreen);
        }

        return true;
    }

    qCInfo(appLog) << "quitFullScreen end, return false";
    return false;
}

void CentralDocPage::onSheetCountChanged(int count)
{
    qCInfo(appLog) << "onSheetCountChanged";
    if (count == 0)
        return;

    if (count == 1) {
        qCInfo(appLog) << "count == 1";
        //tabText(0)可能存在还没取到值的情况，稍微延迟下做处理
        QTimer::singleShot(10, this, SLOT(onUpdateTabLabelText()));

        m_tabLabel->setVisible(true);

        m_tabBar->setVisible(false);
    } else {
        qCInfo(appLog) << "count != 1";
        m_tabLabel->setVisible(false);

        m_tabBar->setVisible(true);
    }

    MainWindow *mainWindow = parentMainWindow(this);

    if (mainWindow && mainWindow->isFullScreen()) {
        qCInfo(appLog) << "mainWindow && mainWindow->isFullScreen()";
        mainWindow->resizeFullTitleWidget();

    } else if (m_tabBar->parent() != this) {
        qCInfo(appLog) << "m_tabBar->parent() != this";
        m_tabBar->setParent(this);

        m_mainLayout->insertWidget(0, m_tabBar);

        m_tabBar->setVisible(count > 1);
    }
}

void CentralDocPage::onUpdateTabLabelText()
{
    qCInfo(appLog) << "onUpdateTabLabelText";
    if (m_tabBar->count() > 0)
        m_tabLabel->setText(m_tabBar->tabText(0));
}

QWidget *CentralDocPage::getTitleLabel()
{
    // qCInfo(appLog) << "getTitleLabel";
    return m_tabLabel;
}

void CentralDocPage::handleBlockShutdown()
{
    qCDebug(appLog) << "Checking if need to block shutdown";
    bool bBlock = false;
    QList<DocSheet *> sheets = m_tabBar->getSheets();

    // 判断是否有文档还未保存
    for (int i = 0; i < sheets.count(); ++i) {
        if (sheets[i] && sheets[i]->existFileChanged()) {
            bBlock = true;
            break;
        }
    }

    if (bBlock) {
        qCInfo(appLog) << "Blocking shutdown due to unsaved documents";
        DBusObject::instance()->blockShutdown();    // 存在未保存的文档时阻塞关机
    } else {
        qCDebug(appLog) << "No need to block shutdown";
        DBusObject::instance()->unBlockShutdown();  // 所有文档都保存的情况下不阻塞关机
    }
}

void CentralDocPage::zoomIn()
{
    qCInfo(appLog) << "zoomIn";
    if (getCurSheet()) {
        qCInfo(appLog) << "getCurSheet";
        getCurSheet()->zoomin();
    }
}

void CentralDocPage::zoomOut()
{
    qCInfo(appLog) << "zoomOut";
    if (getCurSheet()) {
        qCInfo(appLog) << "getCurSheet";
        getCurSheet()->zoomout();
    }
}
