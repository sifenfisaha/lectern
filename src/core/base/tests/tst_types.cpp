// SPDX-License-Identifier: GPL-3.0-or-later
#include "base/types.h"

#include <QTest>

using namespace lectern;

class TypesTest : public QObject {
    Q_OBJECT

private slots:
    void clippedCutsAtTheLimit_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<qsizetype>("limit");
        QTest::addColumn<QString>("expected");
        const QString smile = QString::fromUcs4(U"\U0001F600"); // Two UTF-16 units.
        QTest::newRow("shorter") << QStringLiteral("abc") << qsizetype(5) << QStringLiteral("abc");
        QTest::newRow("at the limit") << QStringLiteral("abcde") << qsizetype(5) << QStringLiteral("abcde");
        QTest::newRow("longer") << QStringLiteral("abcdef") << qsizetype(5) << QStringLiteral("abcde…");
        QTest::newRow("empty") << QString() << qsizetype(5) << QString();
        QTest::newRow("no room") << QStringLiteral("abc") << qsizetype(0) << QStringLiteral("…");
        // A cut inside a pair would leave half a character, which is drawn as a box.
        QTest::newRow("pair across the cut") << (QStringLiteral("abcd") + smile + QStringLiteral("z")) << qsizetype(5)
                                             << QStringLiteral("abcd…");
        QTest::newRow("pair before the cut") << (QStringLiteral("abc") + smile + QStringLiteral("zz")) << qsizetype(5)
                                             << (QStringLiteral("abc") + smile + QStringLiteral("…"));
    }

    void clippedCutsAtTheLimit()
    {
        QFETCH(QString, text);
        QFETCH(qsizetype, limit);
        QFETCH(QString, expected);
        QCOMPARE(clipped(text, limit), expected);
    }
};

QTEST_GUILESS_MAIN(TypesTest)
#include "tst_types.moc"
