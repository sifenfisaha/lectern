// SPDX-License-Identifier: GPL-3.0-or-later
// The text of an open document. Pages in view get their full text with character geometry.
// Every page gets a slim copy (text, lines and blocks, no character boxes) once the background
// pass reaches it, which is what search, the outline guess and the word counts read.
#pragma once

#include "base/types.h"
#include "core/render_service.h"

#include <QCache>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QtQml/qqmlregistration.h>

namespace lectern {

class TextIndex : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by a document session")
    Q_PROPERTY(int indexedPages READ indexedPages NOTIFY progressChanged)
    Q_PROPERTY(int pageCount READ pageCount CONSTANT)
    Q_PROPERTY(bool complete READ isComplete NOTIFY progressChanged)
    Q_PROPERTY(bool scanned READ isScanned NOTIFY progressChanged)
    /// Words read so far, over all pages.
    Q_PROPERTY(int totalWords READ totalWords NOTIFY progressChanged)

public:
    /// `cacheKey` names the document in the on-disk cache of scanned text.
    TextIndex(const DocRef &document, const QString &cacheKey, int pageCount, QObject *parent = nullptr);
    ~TextIndex() override;

    int pageCount() const { return int(m_slim.size()); }

    /// The full text of a page, or null until it is loaded. Call request() to load it.
    PageTextPtr page(PageIndex page) const;
    /// The links of a page. Empty until the page is loaded.
    QVector<Link> links(PageIndex page) const;
    /// Loads a page soon, unless it is here or on its way. pageReady() follows.
    void request(PageIndex page);

    /// Starts reading every page in the background. Safe to call again.
    void indexAll();
    /// The slim text of a page, or null until the background pass has read it.
    PageTextPtr slim(PageIndex page) const { return m_slim.value(page); }
    const QVector<PageTextPtr> &slimPages() const { return m_slim; }
    int indexedPages() const { return m_indexed; }
    bool isComplete() const { return m_indexed == pageCount(); }
    /// True when at least one page had to be read by OCR.
    bool isScanned() const { return m_scanned; }
    int wordCount(PageIndex page) const { return m_words.value(page, 0); }
    /// Words in the whole document, counting the pages read so far.
    int totalWords() const { return m_totalWords; }

signals:
    void pageReady(int page);
    /// The slim text of a page became available.
    void pageIndexed(int page);
    void progressChanged();

private:
    struct Loaded {
        PageTextPtr text;
        QVector<Link> links;
    };
    void post(PageIndex page, RenderService::Priority priority);
    void arrived(PageIndex page, PageTextPtr text, const QVector<Link> &links, int words, bool keepFull);

    DocRef m_document;
    QString m_cacheKey;
    mutable QCache<PageIndex, Loaded> m_full; ///< The most recently used pages with geometry.
    QVector<PageTextPtr> m_slim;
    QVector<int> m_words;
    QHash<PageIndex, JobHandle> m_jobs;
    QSet<PageIndex> m_urgent; ///< Pages someone asked for that have not arrived yet.
    int m_indexed = 0;
    int m_totalWords = 0;
    bool m_scanned = false;
    bool m_indexing = false;
    Mailbox<TextIndex> m_mailbox{this};
};

} // namespace lectern
