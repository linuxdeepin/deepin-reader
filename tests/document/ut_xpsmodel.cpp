// Copyright (C) 2026 ~ 2020 UnionTech Software Technology Co.,Ltd.
// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "XpsDocumentAdapter.h"
#include "PDFModel.h"
#include "dpdfdoc.h"
#include "dpdfpage.h"
#include "XpsTextExtractor.h"
#include "Model.h"
#include "ut_defines.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QPageSize>
#include <QProcess>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#include <gtest/gtest.h>

using namespace deepin_reader;

namespace {

QString xpsFilePath()
{
    // Try resource path first (UTSOURCEDIR macro), then cwd-relative fallback
    QString path = QString(UTSOURCEDIR) + "/files/normal.xps";
    if (QFile(path).exists())
        return path;

    path = QCoreApplication::applicationDirPath() + "/files/normal.xps";
    if (QFile(path).exists())
        return path;

    return path;  // may not exist on minimal CI runners
}

bool hasXpsFile()
{
    return QFile(xpsFilePath()).exists();
}

}  // namespace

class TestXpsDocumentAdapter : public ::testing::Test
{
public:
    void SetUp() override
    {
        m_path = xpsFilePath();
        if (!hasXpsFile())
            GTEST_SKIP() << "normal.xps not available, skipping XPS adapter tests";

        Document::Error error = Document::NoError;
        m_doc.reset(XpsDocumentAdapter::loadDocument(m_path, error));
        ASSERT_NE(m_doc, nullptr);
        EXPECT_EQ(error, Document::NoError);
    }

    void TearDown() override {}

protected:
    QString m_path;
    std::unique_ptr<XpsDocumentAdapter> m_doc;
};

TEST_F(TestXpsDocumentAdapter, pageCountIsPositive)
{
    EXPECT_GT(m_doc->pageCount(), 0);
}

TEST_F(TestXpsDocumentAdapter, pageInRangeReturnsValid)
{
    int count = m_doc->pageCount();
    ASSERT_GT(count, 0);

    std::unique_ptr<Page> page(m_doc->page(0));
    EXPECT_NE(page, nullptr);

    // Out of range returns null
    std::unique_ptr<Page> badPage(m_doc->page(count));
    EXPECT_EQ(badPage, nullptr);

    std::unique_ptr<Page> negativePage(m_doc->page(-1));
    EXPECT_EQ(negativePage, nullptr);
}

TEST_F(TestXpsDocumentAdapter, saveFilterContainsXpsAndPdf)
{
    QStringList filters = m_doc->saveFilter();
    EXPECT_FALSE(filters.isEmpty());
    bool hasXps = false, hasPdf = false;
    for (const QString &filter : filters) {
        if (filter.contains("*.xps", Qt::CaseInsensitive))
            hasXps = true;
        if (filter.contains("*.pdf", Qt::CaseInsensitive))
            hasPdf = true;
    }
    EXPECT_TRUE(hasXps);
    EXPECT_TRUE(hasPdf);
}

TEST_F(TestXpsDocumentAdapter, saveReturnsFalseReadonly)
{
    // XPS is read-only; save() in place should always return false
    EXPECT_FALSE(m_doc->save());
}

TEST_F(TestXpsDocumentAdapter, saveAsEmptyPathFails)
{
    EXPECT_FALSE(m_doc->saveAs(QString()));
}

TEST_F(TestXpsDocumentAdapter, saveAsUnsupportedFormatFails)
{
    EXPECT_FALSE(m_doc->saveAs(QStringLiteral("/tmp/test_unknown.xxx")));
}

TEST_F(TestXpsDocumentAdapter, saveAsSamePathSucceeds)
{
    EXPECT_TRUE(m_doc->saveAs(m_path));
}

TEST_F(TestXpsDocumentAdapter, saveAsCopyXps)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    QString target = tmpDir.path() + "/copy.xps";

    ASSERT_TRUE(m_doc->saveAs(target));
    EXPECT_TRUE(QFile(target).exists());
    EXPECT_GT(QFile(target).size(), 0);
}

TEST_F(TestXpsDocumentAdapter, saveAsExportPdf)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    QString target = tmpDir.path() + "/export.pdf";

    ASSERT_TRUE(m_doc->saveAs(target));
    EXPECT_TRUE(QFile(target).exists());
    EXPECT_GT(QFile(target).size(), 0);
}

TEST_F(TestXpsDocumentAdapter, outlineNotEmptyOrValid)
{
    // Outline may be empty but call must not crash
    Outline out = m_doc->outline();
    Q_UNUSED(out);
    SUCCEED();
}

TEST_F(TestXpsDocumentAdapter, propertiesContainsFormat)
{
    Properties props = m_doc->properties();
    EXPECT_FALSE(props.isEmpty());
    EXPECT_TRUE(props.contains("Format"));
}

TEST_F(TestXpsDocumentAdapter, pageSizeOfFirstPage)
{
    int count = m_doc->pageCount();
    ASSERT_GT(count, 0);

    QSizeF size = m_doc->pageSize(0);
    EXPECT_GT(size.width(), 0.0);
    EXPECT_GT(size.height(), 0.0);

    // Out of range returns empty
    QSizeF bad = m_doc->pageSize(count);
    EXPECT_TRUE(bad.isEmpty());

    QSizeF negative = m_doc->pageSize(-1);
    EXPECT_TRUE(negative.isEmpty());
}

TEST_F(TestXpsDocumentAdapter, renderPageReturnsValidImage)
{
    int count = m_doc->pageCount();
    ASSERT_GT(count, 0);

    QSizeF size = m_doc->pageSize(0);
    int w = static_cast<int>(size.width());
    int h = static_cast<int>(size.height());

    QImage img = m_doc->renderPage(0, w, h, QRect());
    EXPECT_FALSE(img.isNull());
    EXPECT_EQ(img.width(), w);
    EXPECT_EQ(img.height(), h);
}

TEST_F(TestXpsDocumentAdapter, renderPageInvalidSizeReturnsNull)
{
    QImage img = m_doc->renderPage(0, 0, 0, QRect());
    EXPECT_TRUE(img.isNull());

    QImage negativeImg = m_doc->renderPage(0, -10, -10, QRect());
    EXPECT_TRUE(negativeImg.isNull());
}

TEST_F(TestXpsDocumentAdapter, renderPageInvalidIndexReturnsNull)
{
    int count = m_doc->pageCount();
    QImage img = m_doc->renderPage(count, 100, 100, QRect());
    EXPECT_TRUE(img.isNull());
}

TEST_F(TestXpsDocumentAdapter, renderPageWithSlice)
{
    int count = m_doc->pageCount();
    ASSERT_GT(count, 0);

    QImage img = m_doc->renderPage(0, 200, 200, QRect(0, 0, 100, 100));
    EXPECT_FALSE(img.isNull());
    EXPECT_EQ(img.width(), 100);
    EXPECT_EQ(img.height(), 100);
}

TEST_F(TestXpsDocumentAdapter, pageAdapterSizeFAndRender)
{
    std::unique_ptr<Page> page(m_doc->page(0));
    ASSERT_NE(page, nullptr);

    QSizeF size = page->sizeF();
    EXPECT_GT(size.width(), 0.0);
    EXPECT_GT(size.height(), 0.0);

    QImage img = page->render(100, 100);
    EXPECT_FALSE(img.isNull());
}

TEST_F(TestXpsDocumentAdapter, pageAdapterText)
{
    std::unique_ptr<Page> page(m_doc->page(0));
    ASSERT_NE(page, nullptr);

    QSizeF size = page->sizeF();
    QRectF fullRect(0, 0, size.width(), size.height());
    QString text = page->text(fullRect);
    // Text may be empty for image-only pages, but call must not crash
    Q_UNUSED(text);
    SUCCEED();
}

TEST_F(TestXpsDocumentAdapter, pageAdapterSearch)
{
    std::unique_ptr<Page> page(m_doc->page(0));
    ASSERT_NE(page, nullptr);

    // Search for an unlikely-to-match string
    QVector<PageSection> results = page->search("__xyz_test_no_match__", false, false);
    EXPECT_TRUE(results.isEmpty());
}

TEST_F(TestXpsDocumentAdapter, pageAdapterWordsAndAnnotations)
{
    std::unique_ptr<Page> page(m_doc->page(0));
    ASSERT_NE(page, nullptr);

    QList<Word> words = page->words();
    // Words may or may not be empty
    Q_UNUSED(words);

    QList<Annotation *> annotations = page->annotations();
    EXPECT_TRUE(annotations.isEmpty());  // XPS adapter doesn't support annotations

    EXPECT_FALSE(page->canAddAndRemoveAnnotations());
    EXPECT_FALSE(page->hasWidgetAnnots());
}

TEST_F(TestXpsDocumentAdapter, pageAdapterGetLinkAtPoint)
{
    // XpsPageAdapter::getLinkAtPoint always returns an empty Link;
    // exercising it directly (via -fno-access-control) ensures coverage.
    std::unique_ptr<XpsPageAdapter> xpage(static_cast<XpsPageAdapter *>(m_doc->page(0)));
    ASSERT_NE(xpage, nullptr);

    Link link = xpage->getLinkAtPoint(QPointF(0, 0));
    // Default-constructed Link has page == -1 and empty urlOrFileName.
    EXPECT_EQ(link.page, -1);
    EXPECT_TRUE(link.urlOrFileName.isEmpty());
}

TEST_F(TestXpsDocumentAdapter, loadDocumentInvalidPath)
{
    Document::Error error = Document::NoError;
    std::unique_ptr<XpsDocumentAdapter> bad(XpsDocumentAdapter::loadDocument(QString(), error));
    EXPECT_EQ(bad, nullptr);
    EXPECT_EQ(error, Document::FileError);
}

TEST_F(TestXpsDocumentAdapter, loadDocumentNonExistentFile)
{
    Document::Error error = Document::NoError;
    std::unique_ptr<XpsDocumentAdapter> bad(XpsDocumentAdapter::loadDocument("/tmp/__no_such_xps_file__.xps", error));
    EXPECT_NE(error, Document::NoError);
}

// XpsTextExtractor tests
class TestXpsTextExtractor : public ::testing::Test
{
public:
    void SetUp() override
    {
        m_path = xpsFilePath();
        if (!hasXpsFile())
            GTEST_SKIP() << "normal.xps not available, skipping XPS text extractor tests";
    }

protected:
    QString m_path;
};

TEST_F(TestXpsTextExtractor, extractWordsFromFirstPage)
{
    QList<Word> words = XpsTextExtractor::extractWords(m_path, 0);
    // Words may be empty for image-only or non-text pages
    Q_UNUSED(words);
    SUCCEED();
}

TEST_F(TestXpsTextExtractor, extractWordsInvalidPageIndex)
{
    QList<Word> words = XpsTextExtractor::extractWords(m_path, 9999);
    EXPECT_TRUE(words.isEmpty());
}

TEST_F(TestXpsTextExtractor, extractTextRunsFromFirstPage)
{
    QList<XpsTextExtractor::TextRun> runs = XpsTextExtractor::extractTextRuns(m_path, 0);
    Q_UNUSED(runs);
    SUCCEED();
}

TEST_F(TestXpsTextExtractor, extractTextRunsInvalidPageIndex)
{
    QList<XpsTextExtractor::TextRun> runs = XpsTextExtractor::extractTextRuns(m_path, 9999);
    EXPECT_TRUE(runs.isEmpty());
}

TEST_F(TestXpsTextExtractor, extractWordsFromInvalidFile)
{
    QList<Word> words = XpsTextExtractor::extractWords("/tmp/__no_such_xps_file__.xps", 0);
    EXPECT_TRUE(words.isEmpty());
}

// Factory test for XPS path
TEST(UT_DocumentFactory_XPS, getDocumentXps)
{
    QString path = xpsFilePath();
    if (!QFile(path).exists())
        GTEST_SKIP() << "normal.xps not available";

    Document::Error error = Document::NoError;
    std::unique_ptr<Document> doc(DocumentFactory::getDocument(Dr::XPS, path, QString(), QString(), nullptr, error));
    EXPECT_NE(doc, nullptr);
    EXPECT_EQ(error, Document::NoError);
    EXPECT_GT(doc->pageCount(), 0);
}

TEST(UT_DocumentFactory_XPS, getDocumentXpsNonExistent)
{
    Document::Error error = Document::NoError;
    Document *doc = DocumentFactory::getDocument(Dr::XPS, "/tmp/__no_such_file__.xps", QString(), QString(), nullptr, error);
    EXPECT_EQ(doc, nullptr);
    EXPECT_NE(error, Document::NoError);
}

// Tests for XpsTextExtractor private helpers (reachable via -fno-access-control).
TEST_F(TestXpsTextExtractor, findFixedPagePathKnownIndex)
{
    QString p0 = XpsTextExtractor::findFixedPagePath(m_path, 0);
    EXPECT_EQ(p0.toStdString(), "Documents/1/Pages/1.fpage");

    QString p2 = XpsTextExtractor::findFixedPagePath(m_path, 2);
    EXPECT_EQ(p2.toStdString(), "Documents/1/Pages/3.fpage");
}

TEST_F(TestXpsTextExtractor, findFixedPagePathNegativeIndex)
{
    QString p = XpsTextExtractor::findFixedPagePath(m_path, -1);
    EXPECT_TRUE(p.isEmpty());
}

TEST_F(TestXpsTextExtractor, readFixedPageFromZipValid)
{
    QByteArray data = XpsTextExtractor::readFixedPageFromZip(m_path, 0);
    // The first page of normal.xps should yield non-empty XML.
    EXPECT_FALSE(data.isEmpty());
}

TEST_F(TestXpsTextExtractor, readFixedPageFromZipOutOfRange)
{
    QByteArray data = XpsTextExtractor::readFixedPageFromZip(m_path, 99999);
    // Out-of-range page returns empty data from zip lookup.
    EXPECT_TRUE(data.isEmpty());
}

TEST_F(TestXpsTextExtractor, readFontFromZipInvalidUri)
{
    QByteArray data = XpsTextExtractor::readFontFromZip(m_path, QStringLiteral("/no/such/font.otf"));
    EXPECT_TRUE(data.isEmpty());
}

TEST_F(TestXpsTextExtractor, readFontFromZipEmptyInputs)
{
    QByteArray data1 = XpsTextExtractor::readFontFromZip(QString(), QStringLiteral("font.otf"));
    EXPECT_TRUE(data1.isEmpty());

    QByteArray data2 = XpsTextExtractor::readFontFromZip(m_path, QString());
    EXPECT_TRUE(data2.isEmpty());
}

// Helper to advance the XML reader to the first start element.
static bool advanceToFirstStartElement(QXmlStreamReader &xml)
{
    while (!xml.atEnd()) {
        QXmlStreamReader::TokenType t = xml.readNext();
        if (t == QXmlStreamReader::StartElement)
            return true;
        if (t == QXmlStreamReader::EndElement)
            return false;
    }
    return false;
}

TEST_F(TestXpsTextExtractor, parseGlyphsBasic)
{
    // Build a minimal Glyphs XML and call parseGlyphs directly.
    const QByteArray xmlData =
        "<Glyphs "
        "OriginX=\"10\" OriginY=\"20\" "
        "FontRenderingEmSize=\"16\" "
        "UnicodeString=\"Hello\" "
        "FontUri=\"/fonts/test.otf\" "
        "Indices=\"0.5;1.0;2.0;3.0;4.0\" "
        "RenderTransform=\"1,0,0,1,5,7\" />";

    QXmlStreamReader xml(xmlData);
    ASSERT_TRUE(advanceToFirstStartElement(xml));
    ASSERT_EQ(xml.name().toString().toStdString(), "Glyphs");

    QTransform parent;
    XpsTextExtractor::GlyphInfo info = XpsTextExtractor::parseGlyphs(xml, parent);

    EXPECT_EQ(info.text.toStdString(), "Hello");
    EXPECT_EQ(info.position, QPointF(10, 20));
    EXPECT_DOUBLE_EQ(info.fontSize, 16.0);
    EXPECT_EQ(info.fontUri.toStdString(), "/fonts/test.otf");
    EXPECT_FALSE(info.boundingBox.isEmpty());
}

TEST_F(TestXpsTextExtractor, parseGlyphsEscapeSequence)
{
    // "{}" escape sequence at the start should be skipped.
    const QByteArray xmlData =
        "<Glyphs "
        "OriginX=\"0\" OriginY=\"0\" "
        "FontRenderingEmSize=\"12\" "
        "UnicodeString=\"{}World\" />";

    QXmlStreamReader xml(xmlData);
    ASSERT_TRUE(advanceToFirstStartElement(xml));

    QTransform parent;
    XpsTextExtractor::GlyphInfo info = XpsTextExtractor::parseGlyphs(xml, parent);
    EXPECT_EQ(info.text.toStdString(), "World");
}

TEST_F(TestXpsTextExtractor, parseGlyphsEmptyUnicodeString)
{
    const QByteArray xmlData = "<Glyphs OriginX=\"0\" OriginY=\"0\" UnicodeString=\"\"/>";
    QXmlStreamReader xml(xmlData);
    ASSERT_TRUE(advanceToFirstStartElement(xml));

    QTransform parent;
    XpsTextExtractor::GlyphInfo info = XpsTextExtractor::parseGlyphs(xml, parent);
    EXPECT_TRUE(info.text.isEmpty());
}

TEST_F(TestXpsTextExtractor, parseGlyphsMissingOrigin)
{
    // Without OriginX/OriginY, parseGlyphs returns early (just text set).
    const QByteArray xmlData = "<Glyphs UnicodeString=\"abc\"/>";
    QXmlStreamReader xml(xmlData);
    ASSERT_TRUE(advanceToFirstStartElement(xml));

    QTransform parent;
    XpsTextExtractor::GlyphInfo info = XpsTextExtractor::parseGlyphs(xml, parent);
    EXPECT_EQ(info.text.toStdString(), "abc");
    // Position is default-constructed QPointF.
    EXPECT_TRUE(info.position.isNull());
}

/* ========== PMS 回归用例（sev1/2 bug 补强，批次1） ========== */

// PMS: https://pms.uniontech.com/bug-view-343541.html  commit: a3cb6cff
TEST_F(TestXpsDocumentAdapter, BUG343541_renderPage_highDpiScaling)
{
    // XPS 渲染慢修复（cairo_matrix 高DPI 缩放）：目标尺寸大于逻辑页尺寸时
    // 按 A4@300dpi 渲染不崩溃且尺寸精确
    ASSERT_GT(m_doc->pageCount(), 0);
    QImage img = m_doc->renderPage(0, 2480, 3508, QRect());
    EXPECT_FALSE(img.isNull());
    EXPECT_EQ(img.size(), QSize(2480, 3508));
}

// PMS: https://pms.uniontech.com/bug-view-343541.html  commit: a3cb6cff
TEST_F(TestXpsDocumentAdapter, BUG343541_renderPage_fixedSizeAndGuard)
{
    // 固定尺寸渲染与守卫补充：单维负值/负页码返回空图且不崩溃
    QImage img = m_doc->renderPage(0, 100, 100, QRect());
    EXPECT_FALSE(img.isNull());
    EXPECT_EQ(img.size(), QSize(100, 100));

    // 单维负值（既有用例仅覆盖双负值与零值）
    EXPECT_TRUE(m_doc->renderPage(0, -1, 100, QRect()).isNull());
    EXPECT_TRUE(m_doc->renderPage(0, 100, -1, QRect()).isNull());
    // 负页码（既有用例仅覆盖越界正页码）
    EXPECT_TRUE(m_doc->renderPage(-1, 100, 100, QRect()).isNull());
}


/* ========== AT发现问题回归用例 ========== */

// 【AT发现】合法自定义页名 XPS 可显示但搜索始终无结果：
// FixedDoc.fdoc 中 PageContent Source 可以是任意合法页名，findFixedPagePath 必须
// 按 OPC 包结构解析，而不是硬编码 Documents/1/Pages/{n}.fpage
TEST_F(TestXpsTextExtractor, customPageNamesResolvedFromFixedDoc)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const QString customXps = tmpDir.path() + "/custom-pages.xps";

    // 用 normal.xps 构造自定义页名的合法 XPS：页内容不变，仅重命名页部件并更新 FixedDoc
    QProcess unzip;
    unzip.setWorkingDirectory(tmpDir.path());
    unzip.start(QStringLiteral("unzip"), {QStringLiteral("-q"), m_path});
    ASSERT_TRUE(unzip.waitForFinished());
    ASSERT_EQ(unzip.exitCode(), 0);

    const QString pagesDir = tmpDir.path() + "/Documents/1/Pages/";
    ASSERT_TRUE(QFile::rename(pagesDir + "1.fpage", pagesDir + "custom-page-1.fpage"));
    ASSERT_TRUE(QFile::rename(pagesDir + "2.fpage", pagesDir + "custom-page-2.fpage"));

    QFile fdoc(tmpDir.path() + "/Documents/1/FixedDoc.fdoc");
    ASSERT_TRUE(fdoc.open(QIODevice::ReadOnly));
    const QByteArray fdocRaw = fdoc.readAll();
    fdoc.close();
    // FixedDoc.fdoc 为 UTF-16LE（可带 BOM），按 UTF-16 解码后替换页名再写回
    QString fdocXml = QString::fromUtf16(reinterpret_cast<const char16_t *>(fdocRaw.constData()));
    fdocXml.replace("Pages/1.fpage", "Pages/custom-page-1.fpage");
    fdocXml.replace("Pages/2.fpage", "Pages/custom-page-2.fpage");
    ASSERT_TRUE(fdoc.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray utf16(reinterpret_cast<const char *>(fdocXml.utf16()), fdocXml.size() * 2);
    fdoc.write(utf16);
    fdoc.close();

    QProcess pack;
    pack.setWorkingDirectory(tmpDir.path());
    pack.start(QStringLiteral("cmake"), {QStringLiteral("-E"), QStringLiteral("tar"),
                                         QStringLiteral("cf"), customXps, QStringLiteral("--format=zip"),
                                         QStringLiteral(".")});
    ASSERT_TRUE(pack.waitForFinished());
    ASSERT_EQ(pack.exitCode(), 0);

    // 自定义页名应被正确解析到实际页部件
    EXPECT_EQ(XpsTextExtractor::findFixedPagePath(customXps, 0).toStdString(),
              "Documents/1/Pages/custom-page-1.fpage");
    EXPECT_EQ(XpsTextExtractor::findFixedPagePath(customXps, 1).toStdString(),
              "Documents/1/Pages/custom-page-2.fpage");
    // 越界页不返回有效页部件：对于自定义页名，兜底的标准路径不存在，读取结果为空
    EXPECT_TRUE(XpsTextExtractor::readFixedPageFromZip(customXps, 2).isEmpty());

    // 页面正文提取应成功（非空），与标准页名文件内容一致
    EXPECT_FALSE(XpsTextExtractor::readFixedPageFromZip(customXps, 0).isEmpty());
    EXPECT_FALSE(XpsTextExtractor::readFixedPageFromZip(customXps, 1).isEmpty());
    const QList<Word> words = XpsTextExtractor::extractWords(customXps, 0);
    const QList<Word> stdWords = XpsTextExtractor::extractWords(m_path, 0);
    EXPECT_EQ(words.size(), stdWords.size());
}

// 【AT发现】XPS 另存 PDF 时页面物理尺寸被放大 33%：
// XPS 逻辑尺寸 96 DPI，PDF 页面单位 72 DPI，导出时应换算为 points
TEST_F(TestXpsDocumentAdapter, saveAsExportPdf_usesPointSize)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const QString target = tmpDir.path() + "/export-size.pdf";
    ASSERT_TRUE(m_doc->saveAs(target));

    QFile pdf(target);
    ASSERT_TRUE(pdf.open(QIODevice::ReadOnly));
    const QByteArray content = pdf.readAll();
    const QSizeF logical = m_doc->pageSize(0);
    const double expectedW = logical.width() * 72.0 / 96.0;
    const double expectedH = logical.height() * 72.0 / 96.0;

    // 使用 DPdfDoc 固定 72 DPI 读回导出页的实际点尺寸，确认完成 96->72 DPI 换算
    DPdfDoc pdfDoc(target);
    ASSERT_TRUE(pdfDoc.isValid());
    DPdfPage *pdfPage = pdfDoc.page(0, 72, 72); // 页对象由 DPdfDoc 缓存持有，不可外部释放
    ASSERT_NE(pdfPage, nullptr);
    const QSizeF exported = pdfPage->sizeF(); // xRes=72 时 sizeF 即页面 points
    EXPECT_NEAR(exported.width(), expectedW, 2.0);
    EXPECT_NEAR(exported.height(), expectedH, 2.0);
    // 确认不是放大的 96 DPI 原始逻辑尺寸
    EXPECT_LT(exported.width(), logical.width() - 1.0);
    EXPECT_LT(exported.height(), logical.height() - 1.0);
}
