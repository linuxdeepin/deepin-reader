// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Model.h"
#ifdef XPS_SUPPORT_ENABLED
#include "XpsDocumentAdapter.h"
#endif
#ifdef OFD_SUPPORT_ENABLED
#include "OfdModel.h"
#endif
#include "PDFModel.h"
#include "DjVuModel.h"
#include "dpdfannot.h"
#include "dpdfpage.h"
#include "dpdfdoc.h"
#include "ddlog.h"

#include <QProcess>
#include <QFile>
#include <QDir>
#include <QTimer>
#include <QTemporaryFile>
#include <QLibraryInfo>
#include <QMutexLocker>
#include "Global.h"

#include <signal.h>
#include <sys/types.h>


namespace {

// DOCX conversion timeout constants (in milliseconds)
static constexpr int UNZIP_BASE_TIMEOUT = 30000;        // 30 seconds base timeout for unzip
static constexpr int UNZIP_TIMEOUT_PER_MB = 2000;       // 2 seconds per MB for unzip
static constexpr int PANDOC_BASE_TIMEOUT = 60000;       // 60 seconds base timeout for pandoc
static constexpr int PANDOC_TIMEOUT_PER_MB = 5000;      // 5 seconds per MB for pandoc
static constexpr int HTMLTOPDF_BASE_TIMEOUT = 120000;   // 120 seconds base timeout for html to pdf
static constexpr int HTMLTOPDF_TIMEOUT_PER_MB = 10000;  // 10 seconds per MB for html to pdf
static constexpr int BYTES_PER_MB = 1024 * 1024;        // Bytes in one megabyte
static constexpr int MAX_TIMEOUT_MS = 600000;           // Maximum timeout: 10 minutes

static int calculateTimeout(qint64 sizeInMB, int baseTimeout, int perMbTimeout) {
    // Ensure base timeout is returned for zero or negative size
    if (sizeInMB <= 0) {
        return baseTimeout;
    }
    
    // Check for potential overflow before multiplication
    qint64 maxSafeSize = (MAX_TIMEOUT_MS - baseTimeout) / perMbTimeout;
    if (sizeInMB > maxSafeSize) {
        qCWarning(appLog) << "File size" << sizeInMB << "MB exceeds safe calculation limit, using max timeout";
        return MAX_TIMEOUT_MS;
    }
    
    // Safe to calculate now
    qint64 calculated = sizeInMB * perMbTimeout + baseTimeout;
    int timeout = static_cast<int>(qMin(calculated, static_cast<qint64>(MAX_TIMEOUT_MS)));
    
    return qMax(baseTimeout, timeout);
}

static QString getHtmlToPdfPath() {

    // Check the actual install libdir first (multiarch-aware, e.g. lib/x86_64-linux-gnu)
    QString path = QString(INSTALL_PREFIX) + "/" + INSTALL_LIBDIR + "/deepin-reader/htmltopdf";
    if (QFile::exists(path)) {
        qCDebug(appLog) << "Found htmltopdf in INSTALL_LIBDIR: " << path;
        return path;
    }

    path = QString(INSTALL_PREFIX) + "/lib/deepin-reader/htmltopdf";
    if (QFile::exists(path)) {
        qCDebug(appLog) << "Found htmltopdf in INSTALL_PREFIX: " << path;
        return path;
    }
#if (QT_VERSION > QT_VERSION_CHECK(6, 0, 0))
    path = QLibraryInfo::path(QLibraryInfo::LibrariesPath) + "/deepin-reader/htmltopdf";
#else
    path = QLibraryInfo::location(QLibraryInfo::LibrariesPath) + "/deepin-reader/htmltopdf";
#endif

    if (QFile::exists(path)) {
        qCDebug(appLog) << "Found htmltopdf in LibrariesPath: " << path;
        return path;
    }

    qCWarning(appLog) << "Not found htmltopdf";
    return QString();
}

}
namespace deepin_reader {

ConvertProcess::ConvertProcess()
{
}

ConvertProcess::~ConvertProcess()
{
    cancel();
}

void ConvertProcess::setProcess(QProcess *process)
{
    QMutexLocker locker(&m_mutex);
    // 注意：调用方(worker 线程)在 waitForStarted 成功后设置，
    // 此时 QProcess::processId 已有效；主线程可能已提前 cancel，需要立即终止
    m_pid = process ? static_cast<qint64>(process->processId()) : 0;
    if (m_pid > 0 && m_canceled.load()) {
        killProcessLocked();
    }
}

void ConvertProcess::clearProcess()
{
    QMutexLocker locker(&m_mutex);
    m_pid = 0;
}

void ConvertProcess::cancel()
{
    m_canceled.store(true);
    QMutexLocker locker(&m_mutex);
    killProcessLocked();
}

bool ConvertProcess::isCanceled() const
{
    return m_canceled.load();
}

void ConvertProcess::killProcessLocked()
{
    if (m_pid <= 0)
        return;

    // 仅向子进程发送信号，不跨线程调用 QProcess 成员（QProcess 非线程安全）；
    // worker 线程的 waitForFinished 会在子进程退出后返回并调用 clearProcess
    kill(static_cast<__pid_t>(m_pid), SIGKILL);
}

deepin_reader::Document *deepin_reader::DocumentFactory::getDocument(const int &fileType,
                                                                     const QString &filePath,
                                                                     const QString &convertedFileDir,
                                                                     const QString &password,
                                                                     QProcess **pprocess,
                                                                     deepin_reader::Document::Error &error,
                                                                     ConvertProcess *cancelToken)
{
    qCDebug(appLog) << "Creating document handler for type:" << fileType << "file:" << filePath;

    deepin_reader::Document *document = nullptr;

    qCDebug(appLog) << "Processing document file:" << filePath;
    if (Dr::PDF == fileType) {
        qCDebug(appLog) << "Handling PDF document";
        document = deepin_reader::PDFDocument::loadDocument(filePath, password, error);
    } else if (Dr::DJVU == fileType) {
        qCDebug(appLog) << "Handling DJVU document";
        if (Dr::isNetworkPath(filePath) && !convertedFileDir.isEmpty()) {
            qCInfo(appLog) << "DJVU file is on network path, copying to local temp dir";
            QString localFilePath = convertedFileDir + "/temp.djvu";
            if (QFile::exists(localFilePath))
                QFile::remove(localFilePath);

            if (!QFile::copy(filePath, localFilePath)) {
                qCCritical(appLog) << "Failed to copy network DJVU file from" << filePath << "to" << localFilePath;
                error = deepin_reader::Document::FileError;
            } else {
                qCInfo(appLog) << "Copied network DJVU to local:" << localFilePath;
                document = deepin_reader::DjVuDocument::loadDocument(localFilePath, error, filePath);
            }
        } else {
            document = deepin_reader::DjVuDocument::loadDocument(filePath, error);
        }
#ifdef XPS_SUPPORT_ENABLED
    } else if (Dr::XPS == fileType) {
        qCDebug(appLog) << "Handling XPS document";
        document = deepin_reader::XpsDocumentAdapter::loadDocument(filePath, error);
#endif
#ifdef OFD_SUPPORT_ENABLED
    } else if (Dr::OFD == fileType) {
        qCDebug(appLog) << "Handling OFD document";
        document = deepin_reader::OfdDocument::loadDocument(filePath, error);
#endif
    } else if (Dr::DOCX == fileType) {
        qCDebug(appLog) << "Starting DOCX document conversion process";
        if (nullptr == pprocess) {
            qCCritical(appLog) << "Invalid process pointer for DOCX conversion";
            error = deepin_reader::Document::ConvertFailed;
            return nullptr;
        }
        QString targetDoc = convertedFileDir + "/temp.docx";
        QString tmpHtmlFilePath = convertedFileDir + "/word/temp.html";
        QString realFilePath = convertedFileDir + "/temp.pdf";

        QString prefix = INSTALL_PREFIX;

        // 任一阶段失败时统一清理：清空取消令牌并避免向调用方返回悬空的进程指针
        auto failConversion = [&](const QString &message) -> deepin_reader::Document * {
            qCCritical(appLog) << message;
            error = deepin_reader::Document::ConvertFailed;
            if (cancelToken)
                cancelToken->clearProcess();
            *pprocess = nullptr;
            return nullptr;
        };

        QFile file(filePath);
        if (!file.copy(targetDoc)) {
            error = deepin_reader::Document::ConvertFailed;
            *pprocess = nullptr;
            qCCritical(appLog) << "Failed to copy file from" << filePath << "to" << targetDoc;
            return nullptr;
        }

        // Calculate dynamic timeout based on file size
        qint64 fileSizeInMB = file.size() / BYTES_PER_MB;

        int unzipTimeout = calculateTimeout(fileSizeInMB, UNZIP_BASE_TIMEOUT, UNZIP_TIMEOUT_PER_MB);
        int pandocTimeout = calculateTimeout(fileSizeInMB, PANDOC_BASE_TIMEOUT, PANDOC_TIMEOUT_PER_MB);
        int htmlToPdfTimeout = calculateTimeout(fileSizeInMB, HTMLTOPDF_BASE_TIMEOUT, HTMLTOPDF_TIMEOUT_PER_MB);

        qCInfo(appLog) << "File size:" << fileSizeInMB << "MB, Timeouts - unzip:" << unzipTimeout/1000
                       << "s, pandoc:" << pandocTimeout/1000 << "s, htmltopdf:" << htmlToPdfTimeout/1000 << "s";

        //解压的目的是为了让资源文件可以被转换的时候使用到，防止转换后丢失图片等媒体信息
        QProcess decompressor;
        *pprocess = &decompressor;
        decompressor.setWorkingDirectory(convertedFileDir);
        qCInfo(appLog) << "Unzipping DOCX document:" << targetDoc;
        QStringList unzipArgs;
        unzipArgs << targetDoc;
        qCDebug(appLog) << "执行命令: unzip" << unzipArgs;
        decompressor.start("unzip", unzipArgs);
        if (!decompressor.waitForStarted()) {
            return failConversion(QStringLiteral("Failed to start unzip process for file: %1").arg(targetDoc));
        }
        if (cancelToken)
            cancelToken->setProcess(&decompressor);
        const bool unzipFinished = decompressor.waitForFinished(unzipTimeout);
        if (cancelToken)
            cancelToken->clearProcess();
        if (!unzipFinished) {
            return failConversion(QStringLiteral("Unzip process failed for file: %1").arg(targetDoc));
        }
        if (!QDir(convertedFileDir + "/word").exists()) {
            return failConversion(QStringLiteral("Unzip failed! Directory not found: %1/word").arg(convertedFileDir));
        }
        if (cancelToken && cancelToken->isCanceled()) {
            error = deepin_reader::Document::ConvertFailed;
            *pprocess = nullptr;
            return nullptr;
        }
        qCInfo(appLog) << "Document unzipped successfully";
        QTemporaryFile tmpFile(convertedFileDir + "/word/" + QCoreApplication::applicationName() + "_XXXXXX.html");
        if (tmpFile.open()) { //fix 232871
            tmpHtmlFilePath = tmpFile.fileName(); // returns the unique file name
        }

        // docx -> html
        QProcess converter;
        *pprocess = &converter;
        converter.setWorkingDirectory(convertedFileDir + "/word");
        qCInfo(appLog) << "Converting DOCX to HTML:" << tmpHtmlFilePath;
        QString pandocDataDir = prefix + "/share/pandoc/data";
        QStringList pandocArgs;
        pandocArgs << targetDoc << "--data-dir=" + pandocDataDir << "-o" << tmpHtmlFilePath;
        qCDebug(appLog) << "执行命令: pandoc" << pandocArgs;
        converter.start("pandoc", pandocArgs);
        if (!converter.waitForStarted()) {
            return failConversion(QStringLiteral("Failed to start pandoc conversion process"));
        }
        if (cancelToken)
            cancelToken->setProcess(&converter);
        const bool pandocFinished = converter.waitForFinished(pandocTimeout);
        if (cancelToken)
            cancelToken->clearProcess();
        if (!pandocFinished) {
            return failConversion(QStringLiteral("Pandoc conversion process failed"));
        }
        QFile tmpHtmlFile(tmpHtmlFilePath);
        if (!tmpHtmlFile.exists()) {
            return failConversion(QStringLiteral("Pandoc conversion failed! Output file not found: %1").arg(tmpHtmlFilePath));
        }
        if (cancelToken && cancelToken->isCanceled()) {
            error = deepin_reader::Document::ConvertFailed;
            *pprocess = nullptr;
            return nullptr;
        }
        qCInfo(appLog) << "DOCX to HTML conversion completed";

        // html -> pdf
        QProcess converter2;
        *pprocess = &converter2;
        converter2.setWorkingDirectory(convertedFileDir + "/word");
        qCInfo(appLog) << "Converting HTML to PDF:" << realFilePath;

        QStringList htmltopdfArgs;
        htmltopdfArgs << tmpHtmlFilePath << realFilePath;
        qCDebug(appLog) << "执行命令:" << getHtmlToPdfPath() << htmltopdfArgs;
        converter2.start(getHtmlToPdfPath(), htmltopdfArgs);
        if (!converter2.waitForStarted()) {
            return failConversion(QStringLiteral("Failed to start htmltopdf conversion process"));
        }
        if (cancelToken)
            cancelToken->setProcess(&converter2);
        const bool htmlToPdfFinished = converter2.waitForFinished(htmlToPdfTimeout);
        if (cancelToken)
            cancelToken->clearProcess();
        if (!htmlToPdfFinished) {
            return failConversion(QStringLiteral("Htmltopdf conversion process failed"));
        }

        QFile realFile(realFilePath);
        if (!realFile.exists()) {
            return failConversion(QStringLiteral("Htmltopdf conversion failed! Output file not found: %1").arg(realFilePath));
        }
        if (cancelToken && cancelToken->isCanceled()) {
            error = deepin_reader::Document::ConvertFailed;
            *pprocess = nullptr;
            return nullptr;
        }
        qCInfo(appLog) << "HTML to PDF conversion completed";

        *pprocess = nullptr;
        qCInfo(appLog) << "Loading converted PDF document:" << realFilePath;
        document = deepin_reader::PDFDocument::loadDocument(realFilePath, password, error);
    }

    if (document) {
        qCInfo(appLog) << "Document created successfully for:" << filePath;
    } else {
        qCWarning(appLog) << "Failed to create document for:" << filePath << "Error:" << error;
    }
    return document;
}

bool SearchResult::setctionsFillText(std::function<QString(int, QRectF)> getText)
{
    qCDebug(appLog) << "Filling search result text for page:" << page;

    bool ret = false;
    for (auto &section : sections) {
        for (auto &line : section) {
            //这里的page比index大1
            int index = page - 1;
            QString text = getText(index, line.rect);
            if (!text.isEmpty()) {
                line.text = text;
                ret = true;
            }
        }
    }
    qCDebug(appLog) << "Search result text filled, success:" << ret;
    return ret;
}

QRectF SearchResult::sectionBoundingRect(const PageSection &section)
{
    qCDebug(appLog) << "Calculating bounding rect for search result section";

    QRectF ret;
    for (const PageLine &line : section) {
        ret = ret.united(line.rect);
    }
    return ret;
}

}
