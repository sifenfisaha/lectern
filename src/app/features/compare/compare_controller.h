// SPDX-License-Identifier: GPL-3.0-or-later
// Side-by-side comparison of two documents: reads both texts, diffs them on a worker thread,
// marks what was removed on the left and what was added on the right, steps through the
// changes, and keeps the two views on the same passage while the reader scrolls either one.
#pragma once

#include "compare_result.h"
#include "core/document_session.h"
#include "core/render_service.h"

#include <QAbstractListModel>
#include <QColor>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

Q_MOC_INCLUDE("core/pdf_view.h")

namespace lectern {

class PdfView;

class CompareController : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    /// The two documents and their views. `first` shows on the left until `swapped` is set.
    Q_PROPERTY(lectern::DocumentSession *first READ first WRITE setFirst NOTIFY sidesChanged)
    Q_PROPERTY(lectern::DocumentSession *second READ second WRITE setSecond NOTIFY sidesChanged)
    Q_PROPERTY(lectern::PdfView *firstView READ firstView WRITE setFirstView NOTIFY sidesChanged)
    Q_PROPERTY(lectern::PdfView *secondView READ secondView WRITE setSecondView NOTIFY sidesChanged)
    /// Puts `second` on the left and compares the other way round.
    Q_PROPERTY(bool swapped READ swapped WRITE setSwapped NOTIFY swappedChanged)
    Q_PROPERTY(Phase phase READ phase NOTIFY phaseChanged)
    /// The file the phase is about when it is Locked, Failed or NoText. Empty when both are.
    Q_PROPERTY(QString problemFile READ problemFile NOTIFY phaseChanged)
    /// How much of both texts has been read, 0 to 1.
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(int count READ count NOTIFY resultChanged)
    Q_PROPERTY(int removedWords READ removedWords NOTIFY resultChanged)
    Q_PROPERTY(int addedWords READ addedWords NOTIFY resultChanged)
    /// The row of the change in focus, or -1.
    Q_PROPERTY(int current READ current NOTIFY currentChanged)
    Q_PROPERTY(bool scrollTogether READ scrollTogether WRITE setScrollTogether NOTIFY scrollTogetherChanged)
    Q_PROPERTY(QColor removedColor READ removedColor WRITE setRemovedColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor addedColor READ addedColor WRITE setAddedColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor removedFocusColor READ removedFocusColor WRITE setRemovedFocusColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor addedFocusColor READ addedFocusColor WRITE setAddedFocusColor NOTIFY colorsChanged)

public:
    /// Where the comparison stands. Each phase names what the reader is waiting for.
    enum class Phase {
        Opening,   ///< A document is still loading.
        Locked,    ///< A document needs its password.
        Failed,    ///< A document could not be opened.
        Reading,   ///< Both are open; their text is being read.
        Comparing, ///< Both texts are read; the diff runs.
        Ready,     ///< The changes are known (maybe none).
        NoText,    ///< A document has no text to compare, such as a scan nothing could be read from.
    };
    Q_ENUM(Phase)

    enum Roles {
        KindRole = Qt::UserRole + 1,
        LeftPageRole,
        RightPageRole,
        BeforeLeadRole,
        BeforeTextRole,
        BeforeTailRole,
        AfterLeadRole,
        AfterTextRole,
        AfterTailRole,
    };

    explicit CompareController(QObject *parent = nullptr);
    ~CompareController() override;

    DocumentSession *first() const { return m_first.session; }
    void setFirst(DocumentSession *session);
    DocumentSession *second() const { return m_second.session; }
    void setSecond(DocumentSession *session);
    PdfView *firstView() const { return m_first.view; }
    void setFirstView(PdfView *view);
    PdfView *secondView() const { return m_second.view; }
    void setSecondView(PdfView *view);
    bool swapped() const { return m_swapped; }
    void setSwapped(bool swapped);

    Phase phase() const { return m_phase; }
    QString problemFile() const { return m_problemFile; }
    double progress() const { return m_progress; }
    int count() const { return int(m_result.entries.size()); }
    int removedWords() const { return m_result.removedWords; }
    int addedWords() const { return m_result.addedWords; }
    int current() const { return m_current; }
    bool scrollTogether() const { return m_scrollTogether; }
    void setScrollTogether(bool on);

    QColor removedColor() const { return m_removedColor; }
    void setRemovedColor(const QColor &color);
    QColor addedColor() const { return m_addedColor; }
    void setAddedColor(const QColor &color);
    QColor removedFocusColor() const { return m_removedFocusColor; }
    void setRemovedFocusColor(const QColor &color);
    QColor addedFocusColor() const { return m_addedFocusColor; }
    void setAddedFocusColor(const QColor &color);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// Steps to the next change: after the one in focus while it is on screen, otherwise after
    /// what the reader is looking at. Wraps around at the end.
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    /// Puts a change in focus and brings it into view on both sides.
    Q_INVOKABLE void activate(int row);
    /// The reader is about to work with this view (the pointer is over it): it leads the scrolling.
    Q_INVOKABLE void lead(lectern::PdfView *view);

signals:
    void sidesChanged();
    void swappedChanged();
    void phaseChanged();
    void progressChanged();
    void resultChanged();
    void currentChanged();
    void scrollTogetherChanged();
    void colorsChanged();

private:
    struct Side {
        QPointer<DocumentSession> session;
        QPointer<PdfView> view;
    };

    const Side &left() const { return m_swapped ? m_second : m_first; }
    const Side &right() const { return m_swapped ? m_first : m_second; }
    PdfView *partnerOf(const PdfView *view) const;
    /// The view the reader drives, or the left one before the reader touched either.
    PdfView *leadView() const;

    void setSession(Side &side, DocumentSession *session);
    void setView(Side &side, PdfView *view);
    void restart();
    void evaluate();
    void startDiff();
    void adopt(CompareResult result, int generation, bool swapped);
    void setPhase(Phase phase, const QString &problemFile);

    void setCurrent(int row);
    void show(int row);
    bool focusOnScreen() const;
    /// The first change at or below the top of the leading view, or the last one above its bottom.
    int rowNear(bool forward) const;
    void applyMarks();

    void viewScrolled();
    void viewTouched(PdfView *view);
    void linkScrollInput();
    void follow();
    void linkZoom(PdfView *source);

    Side m_first;
    Side m_second;
    bool m_swapped = false;
    Phase m_phase = Phase::Opening;
    QString m_problemFile;
    double m_progress = 0.0;

    CompareResult m_result;
    int m_generation = 0;       ///< Bumped when a document changes, so late diffs are dropped.
    int m_resultGeneration = -1; ///< The generation m_result belongs to.
    int m_runningGeneration = -1;
    int m_current = -1;

    QPointer<PdfView> m_leader; ///< The view the reader drives. The other one follows it.
    bool m_following = false;   ///< Moving the follower: its own scroll signal is ours.
    bool m_linkingZoom = false;
    bool m_touched = false;     ///< The reader has scrolled or clicked since the tab opened.
    bool m_scrollTogether = true;

    QColor m_removedColor = QColor(0xff, 0xc9, 0xc9);
    QColor m_addedColor = QColor(0xb2, 0xf2, 0xbb);
    QColor m_removedFocusColor = QColor(0xff, 0x87, 0x87);
    QColor m_addedFocusColor = QColor(0x69, 0xdb, 0x7c);

    Mailbox<CompareController> m_mailbox{this};
};

} // namespace lectern
