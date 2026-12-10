// SPDX-License-Identifier: GPL-3.0-or-later
#include "search/search.h"

#include <algorithm>

namespace lectern::search {
namespace {

// Text extraction keeps a hyphen that splits a word at the end of a line, so a plain query may
// cross one between any two of its characters.
const QString kHyphenBreak = QStringLiteral("(?:-\\n)?");

QString plainPattern(const QString &query)
{
    QString pattern;
    bool spaceBefore = false;
    for (const char32_t c : query.trimmed().toUcs4()) {
        if (QChar::isSpace(c)) {
            spaceBefore = true;
            continue;
        }
        if (spaceBefore)
            pattern += QStringLiteral("\\s+");
        else if (!pattern.isEmpty())
            pattern += kHyphenBreak;
        pattern += QRegularExpression::escape(QString::fromUcs4(&c, 1));
        spaceBefore = false;
    }
    return pattern;
}

} // namespace

std::expected<Pattern, QString> Pattern::compile(const QString &query, const Options &options)
{
    if (query.trimmed().isEmpty())
        return std::unexpected(QStringLiteral("The search query is empty."));

    // Anchors in a regular expression mean the start and end of a line, which is what a reader
    // sees on the page.
    QRegularExpression::PatternOptions flags = QRegularExpression::UseUnicodePropertiesOption
                                               | QRegularExpression::MultilineOption;
    if (!options.caseSensitive)
        flags |= QRegularExpression::CaseInsensitiveOption;

    QString pattern = options.regex ? query : plainPattern(query);
    if (options.regex) {
        const QRegularExpression check(pattern, flags);
        if (!check.isValid())
            return std::unexpected(QStringLiteral("Invalid regular expression at position %1: %2.")
                                       .arg(check.patternErrorOffset())
                                       .arg(check.errorString()));
    }
    // \b would misjudge queries that start or end with punctuation, so test the neighbours.
    if (options.wholeWord)
        pattern = QStringLiteral("(?<!\\w)(?:%1)(?!\\w)").arg(pattern);

    Pattern result;
    result.m_query = query;
    result.m_options = options;
    result.m_expression = QRegularExpression(pattern, flags);
    result.m_expression.optimize();
    return result;
}

QVector<TextRange> Pattern::findAll(const PageText &text) const
{
    QVector<TextRange> ranges;
    if (m_query.isEmpty())
        return ranges;
    auto it = m_expression.globalMatchView(text.text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        if (match.capturedLength() > 0)
            ranges.append({text.page, int(match.capturedStart()), int(match.capturedEnd())});
    }
    return ranges;
}

Snippet snippetFor(const PageText &text, const TextRange &match, int context)
{
    const QString &s = text.text;
    const int size = int(s.size());
    const int begin = std::clamp(match.begin, 0, size);
    const int end = std::clamp(match.end, begin, size);
    context = std::max(context, 0);

    int from = std::max(0, begin - context);
    if (from > 0 && !s[from - 1].isSpace())
        while (from < begin && !s[from].isSpace())
            ++from;
    while (from < begin && s[from].isSpace())
        ++from;

    int to = std::min(size, end + context);
    if (to < size && !s[to].isSpace())
        while (to > end && !s[to - 1].isSpace())
            --to;
    while (to > end && s[to - 1].isSpace())
        --to;

    const auto flat = [&s](int a, int b) { return s.mid(a, b - a).replace(QLatin1Char('\n'), QLatin1Char(' ')); };
    // A pattern can match a whole page. The range says where the match is. This is what a row shows.
    return {flat(from, begin), clipped(flat(begin, end), kExcerptChars), flat(end, to)};
}

} // namespace lectern::search
