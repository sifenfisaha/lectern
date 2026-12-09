// SPDX-License-Identifier: GPL-3.0-or-later
// Keyword and pattern search over page text. Pure functions.
#pragma once

#include "base/types.h"

#include <QRegularExpression>

#include <expected>

namespace lectern::search {

struct Options {
    bool caseSensitive = false;
    bool wholeWord = false;
    bool regex = false; ///< Treat the query as a regular expression (PCRE syntax).
};

/// The text around a match, for a results list.
struct Snippet {
    QString before;
    QString match;
    QString after;
};

/// A compiled query.
class Pattern {
public:
    /// Compiles `query`. A plain query matches across line breaks: any run of whitespace in it
    /// matches any run of whitespace on the page, and a word hyphenated across a line break
    /// ("exam-\nple") matches its unbroken spelling ("example"). Returns a readable message
    /// when a regular expression is invalid or the query is empty.
    static std::expected<Pattern, QString> compile(const QString &query, const Options &options = {});

    /// Every non-overlapping, non-empty match on the page, in reading order.
    QVector<TextRange> findAll(const PageText &text) const;

    QString query() const { return m_query; }
    Options options() const { return m_options; }

private:
    QString m_query;
    Options m_options;
    QRegularExpression m_expression;
};

/// The match with up to `context` characters on each side, trimmed to word boundaries, with
/// line breaks shown as spaces.
Snippet snippetFor(const PageText &text, const TextRange &match, int context = 48);

} // namespace lectern::search
