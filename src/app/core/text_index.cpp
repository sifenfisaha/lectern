// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/text_index.h"

#include "ocr/ocr.h"
#include "text/page_text.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace lectern {

namespace {

constexpr int kFullPagesKept = 64;
constexpr quint32 kCacheMagic = 0x4c4f4352; // "LOCR"

QString ocrCachePath(const QString &cacheKey, PageIndex page)
{
    return QStringLiteral("%1/ocr/%2/%3.words")
        .arg(QStandardPaths::writableLocation(QStandardPaths::CacheLocation), cacheKey)
        .arg(page);
}

bool readCachedWords(const QString &path, QVector<RawWord> &words)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_6_5);
    quint32 magic = 0;
    qint32 count = 0;
    in >> magic >> count;
    if (magic != kCacheMagic || count < 0 || count > 100000)
        return false;
    words.resize(count);
    for (RawWord &word : words)
        in >> word.text >> word.box >> word.charBoxes >> word.spaceAfter;
    return in.status() == QDataStream::Ok;
}

void writeCachedWords(const QString &path, const QVector<RawWord> &words)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_5);
    out << kCacheMagic << qint32(words.size());
    for (const RawWord &word : words)
        out << word.text << word.box << word.charBoxes << word.spaceAfter;
    file.commit();
}

// Scans a page that has no text of its own. Results are kept on disk, because reading a page
// takes around a second.
bool scanPage(pdf::View &view, PageIndex page, const QString &cacheKey, QVector<RawWord> &words)
{
    static const bool available = ocr::isAvailable();
    if (!available)
        return false;
    const QString cachePath = ocrCachePath(cacheKey, page);
    if (readCachedWords(cachePath, words))
        return true;
    if (!ocr::needsOcr(words, view.render(page, 0.3)))
        return false;

    // About 300 dpi, raised for small pages and capped for posters.
    const QSizeF size = view.pageSize(page);
    const double longSide = std::max(size.width(), size.height());
    const double pixels = std::clamp(longSide * 300.0 / 72.0, 1800.0, 3600.0);
    auto recognized = ocr::recognize(view.render(page, pixels / longSide), size);
    if (!recognized)
        return false;
    words = std::move(*recognized);
    writeCachedWords(cachePath, words);
    return true;
}

} // namespace

TextIndex::TextIndex(const DocRef &document, const QString &cacheKey, int pageCount, QObject *parent)
    : QObject(parent), m_document(document), m_cacheKey(cacheKey), m_full(kFullPagesKept)
{
    m_slim.resize(pageCount);
    m_words.resize(pageCount);
}

TextIndex::~TextIndex()
{
    for (JobHandle &job : m_jobs)
        job.cancel();
}

PageTextPtr TextIndex::page(PageIndex page) const
{
    const Loaded *loaded = m_full.object(page);
    return loaded ? loaded->text : nullptr;
}

QVector<Link> TextIndex::links(PageIndex page) const
{
    const Loaded *loaded = m_full.object(page);
    return loaded ? loaded->links : QVector<Link>();
}

void TextIndex::request(PageIndex page)
{
    if (page < 0 || page >= pageCount() || m_full.contains(page) || m_urgent.contains(page))
        return;
    // A queued background read of the same page is replaced by an urgent one.
    if (auto job = m_jobs.find(page); job != m_jobs.end())
        job->cancel();
    m_urgent.insert(page);
    post(page, RenderService::Visible);
}

void TextIndex::indexAll()
{
    if (m_indexing)
        return;
    m_indexing = true;
    for (PageIndex page = 0; page < pageCount(); ++page) {
        if (!m_slim.at(page) && !m_jobs.contains(page))
            post(page, RenderService::Background);
    }
}

void TextIndex::post(PageIndex page, RenderService::Priority priority)
{
    const auto address = m_mailbox.address();
    const QString cacheKey = m_cacheKey;
    // The background pass reads every page. Only pages someone asked for keep their geometry,
    // or the pass would push the pages in view out of the cache.
    const bool keepFull = priority != RenderService::Background;
    m_jobs.insert(page, RenderService::instance()->post(
                            m_document, priority, [=](pdf::View &view, const auto &cancelled) {
                                QVector<RawWord> words = view.words(page);
                                const bool scanned = words.size() < 4 && scanPage(view, page, cacheKey, words);
                                if (cancelled())
                                    return;
                                auto text = std::make_shared<PageText>(
                                    text::buildPageText(page, view.pageSize(page), words, scanned));
                                const int count = text::wordCount(*text);
                                const QVector<Link> links = view.links(page);
                                address.post([=](TextIndex &self) { self.arrived(page, text, links, count, keepFull); });
                            }));
}

void TextIndex::arrived(PageIndex page, PageTextPtr text, const QVector<Link> &links, int words, bool keepFull)
{
    if (keepFull) {
        m_jobs.remove(page);
        m_urgent.remove(page);
        m_full.insert(page, new Loaded{text, links});
    } else if (m_slim.at(page)) {
        return; // An urgent read of the same page got here first.
    } else {
        m_jobs.remove(page);
    }

    if (!m_slim.at(page)) {
        auto slim = std::make_shared<PageText>(*text);
        slim->boxes.clear();
        m_slim[page] = std::move(slim);
        m_words[page] = words;
        m_totalWords += words;
        ++m_indexed;
        const bool firstScan = text->fromOcr && !m_scanned;
        m_scanned = m_scanned || text->fromOcr;
        emit pageIndexed(page);
        emit progressChanged();
        // A scanned document is read through to the end on its own, so that search, selection
        // and reading aloud work on every page. The results are kept on disk.
        if (firstScan)
            indexAll();
    }
    if (keepFull)
        emit pageReady(page);
}

} // namespace lectern
