// SPDX-License-Identifier: GPL-3.0-or-later
#include "docpanels_certificates.h"

#include <QSet>
#include <QStringDecoder>
#include <QTimeZone>

namespace lectern::docpanels {

namespace {

// One ASN.1 element: its tag, what is inside it, and all of its bytes.
struct Element {
    quint8 tag = 0;
    QByteArrayView content;
    QByteArrayView whole;
};

constexpr quint8 Integer = 0x02;
constexpr quint8 ObjectId = 0x06;
constexpr quint8 Sequence = 0x30;
constexpr quint8 Set = 0x31;
constexpr quint8 UtcTime = 0x17;
constexpr quint8 GeneralizedTime = 0x18;
constexpr quint8 ContextZero = 0xa0; ///< [0], constructed.
constexpr int MaxDepth = 32;

std::optional<Element> readElement(QByteArrayView data, int depth = 0);

// The elements inside a constructed element, up to the first that cannot be read.
QVector<Element> childrenOf(QByteArrayView content, int depth = 0)
{
    QVector<Element> children;
    while (!content.isEmpty()) {
        const auto child = readElement(content, depth + 1);
        if (!child)
            break;
        children.append(*child);
        content = content.sliced(child->whole.size());
    }
    return children;
}

// DER, plus BER's indefinite length, which some signing tools write for the outer layers.
std::optional<Element> readElement(QByteArrayView data, int depth)
{
    if (data.size() < 2 || depth > MaxDepth)
        return std::nullopt;
    const quint8 tag = quint8(data[0]);
    if ((tag & 0x1f) == 0x1f)
        return std::nullopt; // Multi-byte tags appear nowhere in a signature.
    const quint8 first = quint8(data[1]);
    qsizetype offset = 2;

    if (first == 0x80) {
        if (!(tag & 0x20))
            return std::nullopt;
        // The content runs to a pair of zero bytes that ends this element, not one inside it.
        qsizetype end = offset;
        while (end + 2 <= data.size()) {
            if (data[end] == 0 && data[end + 1] == 0)
                return Element{tag, data.sliced(offset, end - offset), data.first(end + 2)};
            const auto child = readElement(data.sliced(end), depth + 1);
            if (!child)
                return std::nullopt;
            end += child->whole.size();
        }
        return std::nullopt;
    }

    qsizetype length = first;
    if (first & 0x80) {
        const int count = first & 0x7f;
        if (count > 4 || offset + count > data.size())
            return std::nullopt;
        length = 0;
        for (int i = 0; i < count; ++i)
            length = (length << 8) | quint8(data[offset++]);
    }
    if (length > data.size() - offset)
        return std::nullopt;
    return Element{tag, data.sliced(offset, length), data.first(offset + length)};
}

QString decodeString(const Element &element)
{
    switch (element.tag) {
    case 0x0c: // UTF8String
        return QString::fromUtf8(element.content);
    case 0x13: // PrintableString
    case 0x14: // TeletexString, in practice Latin-1
    case 0x16: // IA5String
        return QString::fromLatin1(element.content);
    case 0x1e: { // BMPString
        QStringDecoder decoder(QStringConverter::Utf16BE);
        return decoder(element.content);
    }
    default:
        return {};
    }
}

QString commonNameOf(const Element &name)
{
    static const QByteArray commonNameOid("\x55\x04\x03", 3); // 2.5.4.3
    QString found;
    for (const Element &relative : childrenOf(name.content)) {
        for (const Element &pair : childrenOf(relative.content)) {
            const auto parts = childrenOf(pair.content);
            if (parts.size() == 2 && parts[0].tag == ObjectId && parts[0].content == commonNameOid)
                found = decodeString(parts[1]);
        }
    }
    return found;
}

QDateTime readTime(const Element &element)
{
    QString text = QString::fromLatin1(element.content);
    if (text.endsWith(u'Z'))
        text.chop(1);
    if (const qsizetype dot = text.indexOf(u'.'); dot >= 0)
        text.truncate(dot);
    if (element.tag == UtcTime) // Two-digit years below 50 are in the 2000s (RFC 5280).
        text.prepend(text.left(2).toInt() < 50 ? QStringLiteral("20") : QStringLiteral("19"));
    else if (element.tag != GeneralizedTime)
        return {};
    const QDate date = QDate::fromString(text.left(8), u"yyyyMMdd");
    const QTime time = QTime::fromString(text.mid(8).leftJustified(6, u'0'), u"HHmmss");
    if (!date.isValid() || !time.isValid())
        return {};
    return QDateTime(date, time, QTimeZone::UTC);
}

struct Certificate {
    Element whole;
    QByteArrayView serial;
    QByteArrayView issuer; ///< The whole Name element, to compare with a signer's.
    Element subject;
    Element validity;
};

std::optional<Certificate> readCertificate(const Element &element)
{
    if (element.tag != Sequence)
        return std::nullopt;
    const auto outer = childrenOf(element.content);
    if (outer.isEmpty() || outer[0].tag != Sequence)
        return std::nullopt;
    const auto fields = childrenOf(outer[0].content);
    const qsizetype first = !fields.isEmpty() && fields[0].tag == ContextZero ? 1 : 0; // The version.
    if (fields.size() < first + 5)
        return std::nullopt;
    const Element &serial = fields[first];
    const Element &issuer = fields[first + 2];
    const Element &validity = fields[first + 3];
    const Element &subject = fields[first + 4];
    if (serial.tag != Integer || issuer.tag != Sequence || validity.tag != Sequence || subject.tag != Sequence)
        return std::nullopt;
    return Certificate{element, serial.content, issuer.whole, subject, validity};
}

} // namespace

std::optional<SignerCertificate> signerCertificate(QByteArrayView cms)
{
    static const QByteArray signedDataOid("\x2a\x86\x48\x86\xf7\x0d\x01\x07\x02", 9); // 1.2.840.113549.1.7.2
    const auto contentInfo = readElement(cms);
    if (!contentInfo || contentInfo->tag != Sequence)
        return std::nullopt;
    const auto info = childrenOf(contentInfo->content);
    if (info.size() < 2 || info[0].tag != ObjectId || info[0].content != signedDataOid || info[1].tag != ContextZero)
        return std::nullopt;
    const auto wrapped = childrenOf(info[1].content);
    if (wrapped.isEmpty() || wrapped[0].tag != Sequence)
        return std::nullopt;

    // SignedData: version, digest algorithms, content, [0] certificates, [1] CRLs, signer infos.
    const auto signedData = childrenOf(wrapped[0].content);
    QVector<Certificate> certificates;
    for (const Element &field : signedData) {
        if (field.tag != ContextZero)
            continue;
        for (const Element &candidate : childrenOf(field.content)) {
            if (const auto certificate = readCertificate(candidate))
                certificates.append(*certificate);
        }
    }
    if (certificates.isEmpty())
        return std::nullopt;

    // The signer names its certificate by issuer and serial number. Others in the set are the chain.
    const Certificate *chosen = &certificates.first();
    if (signedData.size() > 1 && signedData.last().tag == Set) {
        const auto signers = childrenOf(signedData.last().content);
        const auto signer = signers.isEmpty() ? QVector<Element>() : childrenOf(signers.first().content);
        const auto id = signer.size() > 1 && signer[1].tag == Sequence ? childrenOf(signer[1].content) : QVector<Element>();
        if (id.size() == 2) {
            for (const Certificate &certificate : certificates) {
                if (certificate.issuer == id[0].whole && certificate.serial == id[1].content) {
                    chosen = &certificate;
                    break;
                }
            }
        }
    }

    SignerCertificate result;
    result.der = chosen->whole.whole.toByteArray();
    result.commonName = commonNameOf(chosen->subject);
    const auto times = childrenOf(chosen->validity.content);
    if (times.size() == 2) {
        result.validFrom = readTime(times[0]);
        result.validUntil = readTime(times[1]);
    }
    return result;
}

QVector<SignerCertificate> signerCertificates(QByteArrayView pdf)
{
    // Every signature dictionary has /ByteRange [a b c d]: the signed bytes are [a, a+b) and
    // [c, c+d), and the gap between them is the hex string <...> that holds the CMS data.
    QVector<SignerCertificate> found;
    QSet<qint64> seen;
    constexpr QByteArrayView key("/ByteRange");
    qsizetype at = 0;
    while ((at = pdf.indexOf(key, at)) >= 0) {
        at += key.size();
        qsizetype p = at;
        const auto skipSpace = [&] {
            while (p < pdf.size() && QChar::isSpace(uchar(pdf[p])))
                ++p;
        };
        skipSpace();
        if (p >= pdf.size() || pdf[p] != '[')
            continue;
        ++p;
        qint64 range[4] = {};
        bool ok = true;
        for (qint64 &value : range) {
            skipSpace();
            const qsizetype start = p;
            while (p < pdf.size() && p - start < 18 && pdf[p] >= '0' && pdf[p] <= '9')
                ++p;
            value = pdf.sliced(start, p - start).toLongLong(&ok);
            if (!ok)
                break;
        }
        const qint64 open = range[1];
        const qint64 close = range[2] - 1;
        if (!ok || open <= 0 || close <= open || close >= pdf.size() || pdf[open] != '<' || pdf[close] != '>'
            || seen.contains(open))
            continue;
        seen.insert(open);
        const QByteArray cms = QByteArray::fromHex(pdf.sliced(open + 1, close - open - 1).toByteArray());
        if (const auto certificate = signerCertificate(cms))
            found.append(*certificate);
    }
    return found;
}

} // namespace lectern::docpanels
