// SPDX-License-Identifier: GPL-3.0-or-later
// The mind map of one open document, as rows the map view draws. Each row is a node whose
// branch is unfolded, with where it was and where it is going, so that one progress value
// animates every fold, unfold and rebuild.
#pragma once

#include "core/document_session.h"
#include "mindmap/mindmap.h"

#include <QAbstractListModel>
#include <QFontMetricsF>
#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <QtQml/qqmlregistration.h>

namespace lectern {

class MindMapModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    /// True when the document has no outline of its own and the headings were found in its text.
    Q_PROPERTY(bool guessed READ guessed NOTIFY stateChanged)
    Q_PROPERTY(int headingCount READ headingCount NOTIFY treeChanged)
    Q_PROPERTY(int highlightCount READ highlightCount NOTIFY treeChanged)
    Q_PROPERTY(int noteCount READ noteCount NOTIFY treeChanged)
    /// Nodes on the map once the current animation ends.
    Q_PROPERTY(int nodeCount READ nodeCount NOTIFY arranged)
    /// Where the nodes will be once the current animation ends, in map coordinates.
    Q_PROPERTY(QRectF bounds READ bounds NOTIFY arranged)
    Q_PROPERTY(bool canFold READ canFold NOTIFY arranged)
    Q_PROPERTY(bool canUnfold READ canUnfold NOTIFY arranged)
    /// True for a map so large that unfolding opens one level at a time.
    Q_PROPERTY(bool unfoldsByLevel READ unfoldsByLevel NOTIFY treeChanged)
    /// 0 to 1 through the move from each row's `fromRect` to its `toRect`, eased.
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(int duration READ duration WRITE setDuration NOTIFY durationChanged)
    Q_PROPERTY(int selectedRow READ selectedRow NOTIFY selectionChanged)
    /// Sizes the layout measured nodes with. The node delegate draws with the same numbers.
    Q_PROPERTY(QVariantMap metrics READ metrics CONSTANT)

public:
    enum class State { Opening, Locked, Failed, Reading, Empty, Ready };
    Q_ENUM(State)
    enum class Direction { Left, Right, Up, Down };
    Q_ENUM(Direction)
    enum Roles {
        KindRole = Qt::UserRole + 1, TitleRole, FullTextRole, CommentRole, PageRole, OffsetRole, DepthRole,
        BranchRole, LeftSideRole, HasChildrenRole, FoldedRole, HiddenCountRole, MarkColorRole,
        FromRectRole, ToRectRole, FromOpacityRole, ToOpacityRole
    };

    struct Row {
        QString key;       ///< "h:<path>" for the root and headings, "a:<annotation id>" for marks.
        QString parentKey; ///< Empty for the root.
        int parentRow = -1;
        mindmap::NodeKind kind = mindmap::NodeKind::Heading;
        QString title;
        QString fullText;  ///< The whole quote or note, which the title shortens.
        QString comment;   ///< What the reader wrote on a highlight.
        int page = -1;
        double top = 0.0;
        QColor color;
        int depth = 0;
        int branch = 0;
        bool leftSide = false;
        bool hasChildren = false;
        bool folded = false;
        int hiddenCount = 0;
        QRectF from;
        QRectF to;
        double fromOpacity = 1.0;
        double toOpacity = 1.0;
        bool leaving = false; ///< Folded away: removed once the animation ends.
    };

    explicit MindMapModel(QObject *parent = nullptr);
    ~MindMapModel() override;

    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    State state() const { return m_state; }
    bool guessed() const { return m_guessed; }
    int headingCount() const { return m_headingCount; }
    int highlightCount() const { return m_highlightCount; }
    int noteCount() const { return m_noteCount; }
    int nodeCount() const;
    QRectF bounds() const { return m_bounds; }
    bool canFold() const;
    bool canUnfold() const { return !m_folded.isEmpty(); }
    bool unfoldsByLevel() const;
    double progress() const { return m_progress; }
    int duration() const { return m_motion.duration(); }
    void setDuration(int ms);
    int selectedRow() const { return m_rowOfKey.value(m_selectedKey, -1); }
    QVariantMap metrics() const;

    const QVector<Row> &rows() const { return m_rows; }
    QRectF currentRect(const Row &row) const;
    double currentOpacity(const Row &row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// Folds or unfolds the branch of a row. The row stays where it is on the map.
    Q_INVOKABLE void toggle(int row);
    /// Folds every branch below the top level.
    Q_INVOKABLE void foldAll();
    Q_INVOKABLE void unfoldAll();
    Q_INVOKABLE void select(int row);
    /// Moves the selection along the map: outward to a child (unfolding a folded branch first),
    /// inward to the parent, or up and down to the nearest node of the same level and side.
    Q_INVOKABLE void navigate(Direction direction);
    /// Shows the place a row stands for in the document's tab.
    Q_INVOKABLE void open(int row);
    /// Where a row will be once the current animation ends.
    Q_INVOKABLE QRectF targetRect(int row) const;
    /// The whole map, folded branches included, as a nested Markdown list.
    Q_INVOKABLE QString markdown() const;

signals:
    void sessionChanged();
    void stateChanged();
    void treeChanged();
    void arranged();
    void progressChanged();
    void durationChanged();
    void selectionChanged();

private:
    void refresh();
    void findHeadings();
    void scheduleRebuild();
    void rebuild();
    void foldToFit();
    /// Lays the tree out and moves the rows there. `anchorKey` names the node that keeps its
    /// place; the rest of the map moves around it.
    void arrange(const QString &anchorKey);
    void settle();
    void reindex();
    void setState(State state);
    void setSelectedKey(const QString &key);
    QSizeF measure(const mindmap::Node &node, int depth);

    QPointer<DocumentSession> m_session;
    State m_state = State::Opening;
    bool m_guessed = false;
    bool m_headingsKnown = false;
    QVector<OutlineNode> m_outline;
    mindmap::Node m_root;
    int m_headingCount = 0;
    int m_highlightCount = 0;
    int m_noteCount = 0;

    QSet<QString> m_folded;           ///< Paths of folded nodes.
    bool m_foldChosen = false;        ///< The opening fold is chosen once, on the first build.
    QHash<QString, bool> m_leftSide;  ///< Top-level branches keep the side they first took.
    QHash<const mindmap::Node *, QSizeF> m_sizes;
    QHash<QString, std::pair<QString, QString>> m_markWords; ///< Annotation id to its full text and comment.

    QVector<Row> m_rows;
    QHash<QString, int> m_rowOfKey;
    QRectF m_bounds;
    QString m_selectedKey;

    double m_progress = 1.0;
    QVariantAnimation m_motion;
    QTimer m_rebuildTimer;
    QFutureWatcher<QVector<OutlineNode>> m_guess;

    QFont m_rootFont;
    QFont m_branchFont;
    QFont m_topicFont;
    QFont m_subtopicFont;
    QFont m_markFont;
};

} // namespace lectern
