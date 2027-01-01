#include "notes-format.hpp"

#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextImageFormat>
#include <QTextTable>
#include <QTextTableCell>
#include <QTextTableFormat>
#include <QUrl>

#include <vector>

namespace
{

bool isSafeAttachmentRelPath(const QString& relPath)
{
    if (!relPath.startsWith(QLatin1String(".attachments/")) || relPath.contains(QLatin1Char('\\')))
    {
        return false;
    }
    const QStringList parts = relPath.split(QLatin1Char('/'));
    for (const QString& p : parts)
    {
        if (p.isEmpty() || p == QLatin1String(".") || p == QLatin1String(".."))
        {
            return false;
        }
    }
    return true;
}

bool isSafeInlineUrl(const QString& rawUrl)
{
    const QUrl url(rawUrl);
    if (!url.isValid())
    {
        return false;
    }
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https") || scheme == QLatin1String("mailto");
}

QString normalizeHighlightName(const QString& raw)
{
    const QString n = raw.trimmed().toLower();
    if (n == QLatin1String("purple") || n == QLatin1String("pink") || n == QLatin1String("orange") ||
        n == QLatin1String("mint") || n == QLatin1String("blue"))
    {
        return n;
    }
    return QStringLiteral("orange");
}

QString escapeTableCellMd(QString text)
{
    text.replace(QLatin1Char('|'), QStringLiteral("\\|"));
    text.replace(QLatin1Char('\n'), QStringLiteral(" "));
    return text.trimmed();
}

QStringList splitTableRow(const QString& line)
{
    QString trimmed = line.trimmed();
    if (trimmed.startsWith(QLatin1Char('|')))
    {
        trimmed = trimmed.mid(1);
    }
    if (trimmed.endsWith(QLatin1Char('|')) && !trimmed.endsWith(QStringLiteral("\\|")))
    {
        trimmed.chop(1);
    }
    QStringList cells;
    QString current;
    for (int i = 0; i < trimmed.size(); ++i)
    {
        if (trimmed[i] == QLatin1Char('\\') && i + 1 < trimmed.size() && trimmed[i + 1] == QLatin1Char('|'))
        {
            current.append(QLatin1Char('|'));
            ++i;
            continue;
        }
        if (trimmed[i] == QLatin1Char('|'))
        {
            cells.append(current.trimmed());
            current.clear();
            continue;
        }
        current.append(trimmed[i]);
    }
    cells.append(current.trimmed());
    return cells;
}

bool isTableSeparatorLine(const QString& line)
{
    const QString t = line.trimmed();
    if (!t.contains(QLatin1Char('|')) && !t.contains(QLatin1Char('-')))
    {
        return false;
    }
    static const QRegularExpression kSepRe(QStringLiteral("^\\|?\\s*:?-+:?\\s*(\\|\\s*:?-+:?\\s*)+\\|?$"));
    return kSepRe.match(t).hasMatch();
}

bool isTableBodyLine(const QString& line)
{
    const QString t = line.trimmed();
    if (t.isEmpty())
    {
        return false;
    }
    if (t.startsWith(QLatin1Char('|')))
    {
        return true;
    }
    // Strip [[...|...]] wiki-links before checking for column separators.
    QString stripped = t;
    static const QRegularExpression kWikiLinkRe(QStringLiteral("\\[\\[[^\\]]*\\]\\]"));
    stripped.remove(kWikiLinkRe);
    return stripped.contains(QLatin1Char('|'));
}

bool isDividerLine(const QString& trimmed)
{
    return trimmed == QLatin1String("---") || trimmed == QLatin1String("***") || trimmed == QLatin1String("___");
}

struct InlineState
{
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool code = false;
    QString highlight;
};

QTextCharFormat applyInlineState(QTextCharFormat fmt, const InlineState& st, const NotesFormat::FormatTheme& theme,
                                 bool checkedStrike)
{
    if (st.bold)
    {
        fmt.setFontWeight(QFont::Bold);
    }
    if (st.italic)
    {
        fmt.setFontItalic(true);
    }
    if (st.underline)
    {
        fmt.setFontUnderline(true);
    }
    if (st.strike || checkedStrike)
    {
        fmt.setFontStrikeOut(true);
    }
    if (checkedStrike)
    {
        fmt.setForeground(theme.mutedText);
    }
    if (st.code)
    {
        QFont f = fmt.font();
        f.setFamilies({QStringLiteral("monospace"), QStringLiteral("DejaVu Sans Mono")});
        f.setPointSize(qMax(10, theme.baseFontPt - 1));
        fmt.setFont(f);
        fmt.setBackground(theme.codeBg);
    }
    if (!st.highlight.isEmpty())
    {
        fmt.setProperty(NotesFormat::PropHighlightColor, st.highlight);
        fmt.setBackground(NotesFormat::highlightBgColor(st.highlight, theme.dark));
    }
    return fmt;
}

void insertInlineMarkdown(QTextCursor& cursor, const QString& text, const QTextCharFormat& baseFmt,
                          const NotesFormat::FormatTheme& theme, const QString& rootDir, bool checkedStrike)
{
    int i = 0;
    const int n = text.size();
    QString plainBuf;

    auto flushPlain = [&]() {
        if (plainBuf.isEmpty())
        {
            return;
        }
        // Visually tint standalone #tags gold without altering underlying text.
        static const QRegularExpression kTagRe(
            QStringLiteral("(^|\\s)(#[A-Za-z][A-Za-z0-9_-]{0,39})(?![A-Za-z0-9_-])"));
        const bool isHeading =
            cursor.blockFormat().intProperty(NotesFormat::PropParagraphStyle) ==
                static_cast<int>(NotesFormat::ParagraphStyle::Title) ||
            cursor.blockFormat().intProperty(NotesFormat::PropParagraphStyle) ==
                static_cast<int>(NotesFormat::ParagraphStyle::Heading) ||
            cursor.blockFormat().intProperty(NotesFormat::PropParagraphStyle) ==
                static_cast<int>(NotesFormat::ParagraphStyle::Subheading);

        if (isHeading || checkedStrike)
        {
            cursor.insertText(plainBuf, applyInlineState(baseFmt, InlineState{}, theme, checkedStrike));
            plainBuf.clear();
            return;
        }

        int pos = 0;
        auto it = kTagRe.globalMatch(plainBuf);
        while (it.hasNext())
        {
            const auto m = it.next();
            const int tagStart = m.capturedStart(2);
            const int tagLen = m.capturedLength(2);
            if (tagStart > pos)
            {
                cursor.insertText(plainBuf.mid(pos, tagStart - pos), baseFmt);
            }
            QTextCharFormat tagFmt = baseFmt;
            tagFmt.setForeground(theme.goldAccent);
            cursor.insertText(plainBuf.mid(tagStart, tagLen), tagFmt);
            pos = tagStart + tagLen;
        }
        if (pos < plainBuf.size())
        {
            cursor.insertText(plainBuf.mid(pos), baseFmt);
        }
        plainBuf.clear();
    };

    while (i < n)
    {
        // Image: ![alt](path)
        if (text[i] == QLatin1Char('!') && i + 1 < n && text[i + 1] == QLatin1Char('['))
        {
            const int closeBracket = text.indexOf(QLatin1Char(']'), i + 2);
            if (closeBracket > i && closeBracket + 1 < n && text[closeBracket + 1] == QLatin1Char('('))
            {
                const int closeParen = text.indexOf(QLatin1Char(')'), closeBracket + 2);
                if (closeParen > closeBracket)
                {
                    const QString alt = text.mid(i + 2, closeBracket - (i + 2));
                    const QString relPath = text.mid(closeBracket + 2, closeParen - (closeBracket + 2)).trimmed();
                    if (isSafeAttachmentRelPath(relPath))
                    {
                        flushPlain();
                        QTextImageFormat imgFmt;
                        imgFmt.setProperty(NotesFormat::PropImageRelPath, relPath);
                        imgFmt.setName(relPath);
                        imgFmt.setToolTip(alt);
                        if (!rootDir.isEmpty())
                        {
                            const QString rootCanon = QFileInfo(rootDir).canonicalFilePath();
                            const QFileInfo imgInfo(rootDir + QLatin1Char('/') + relPath);
                            const QString imgCanon = imgInfo.canonicalFilePath();
                            if (!rootCanon.isEmpty() && imgInfo.exists() && !imgInfo.isSymLink() &&
                                imgCanon.startsWith(rootCanon + QLatin1Char('/')))
                            {
                                QImage img(imgCanon);
                                if (!img.isNull())
                                {
                                    constexpr int kMaxW = 420;
                                    if (img.width() > kMaxW)
                                    {
                                        img = img.scaledToWidth(kMaxW, Qt::SmoothTransformation);
                                    }
                                    cursor.document()->addResource(QTextDocument::ImageResource, QUrl(relPath), img);
                                    imgFmt.setWidth(img.width());
                                    imgFmt.setHeight(img.height());
                                }
                            }
                        }
                        cursor.insertImage(imgFmt);
                        i = closeParen + 1;
                        continue;
                    }
                }
            }
        }

        // Internal note link: [[Title|target]] or [[Title]]
        if (text[i] == QLatin1Char('[') && i + 1 < n && text[i + 1] == QLatin1Char('['))
        {
            const int endLink = text.indexOf(QStringLiteral("]]"), i + 2);
            if (endLink > i + 2)
            {
                flushPlain();
                const QString inner = text.mid(i + 2, endLink - (i + 2));
                const int bar = inner.indexOf(QLatin1Char('|'));
                const QString label = (bar >= 0) ? inner.left(bar).trimmed() : inner.trimmed();
                const QString target = (bar >= 0) ? inner.mid(bar + 1).trimmed() : label;
                QTextCharFormat linkFmt = applyInlineState(baseFmt, InlineState{}, theme, checkedStrike);
                linkFmt.setAnchor(true);
                linkFmt.setAnchorHref(QStringLiteral("mavernix-note://") +
                                      QString::fromUtf8(QUrl::toPercentEncoding(target)));
                linkFmt.setProperty(NotesFormat::PropNoteLinkTarget, target);
                linkFmt.setForeground(theme.goldAccent);
                linkFmt.setFontUnderline(true);
                cursor.insertText(label.isEmpty() ? target : label, linkFmt);
                i = endLink + 2;
                continue;
            }
        }

        // External link: [label](url)
        if (text[i] == QLatin1Char('['))
        {
            const int closeBracket = text.indexOf(QLatin1Char(']'), i + 1);
            if (closeBracket > i && closeBracket + 1 < n && text[closeBracket + 1] == QLatin1Char('('))
            {
                const int closeParen = text.indexOf(QLatin1Char(')'), closeBracket + 2);
                if (closeParen > closeBracket)
                {
                    const QString label = text.mid(i + 1, closeBracket - (i + 1));
                    const QString href = text.mid(closeBracket + 2, closeParen - (closeBracket + 2)).trimmed();
                    if (isSafeInlineUrl(href))
                    {
                        flushPlain();
                        QTextCharFormat linkFmt = applyInlineState(baseFmt, InlineState{}, theme, checkedStrike);
                        linkFmt.setAnchor(true);
                        linkFmt.setAnchorHref(href);
                        linkFmt.setForeground(theme.goldAccent);
                        linkFmt.setFontUnderline(true);
                        cursor.insertText(label, linkFmt);
                        i = closeParen + 1;
                        continue;
                    }
                }
            }
        }

        // Highlight: <mark data-hl="color">text</mark> or <mark>text</mark>
        if (text.mid(i, 5).compare(QLatin1String("<mark"), Qt::CaseInsensitive) == 0)
        {
            const int openEnd = text.indexOf(QLatin1Char('>'), i + 5);
            if (openEnd > i)
            {
                const QString openTag = text.mid(i, openEnd - i + 1);
                const int closeIdx = text.indexOf(QStringLiteral("</mark>"), openEnd + 1, Qt::CaseInsensitive);
                if (closeIdx > openEnd)
                {
                    static const QRegularExpression kHlAttrRe(QStringLiteral("data-hl=\"([A-Za-z]+)\""));
                    const auto m = kHlAttrRe.match(openTag);
                    const QString colorName = normalizeHighlightName(m.hasMatch() ? m.captured(1) : QString());
                    flushPlain();
                    InlineState st;
                    st.highlight = colorName;
                    cursor.insertText(text.mid(openEnd + 1, closeIdx - openEnd - 1),
                                      applyInlineState(baseFmt, st, theme, checkedStrike));
                    i = closeIdx + 7;
                    continue;
                }
            }
        }

        // Underline: <u>text</u>
        if (text.mid(i, 3).compare(QLatin1String("<u>"), Qt::CaseInsensitive) == 0)
        {
            const int closeIdx = text.indexOf(QStringLiteral("</u>"), i + 3, Qt::CaseInsensitive);
            if (closeIdx > i + 3)
            {
                flushPlain();
                InlineState st;
                st.underline = true;
                cursor.insertText(text.mid(i + 3, closeIdx - (i + 3)),
                                  applyInlineState(baseFmt, st, theme, checkedStrike));
                i = closeIdx + 4;
                continue;
            }
        }

        // Inline code: `text`
        if (text[i] == QLatin1Char('`'))
        {
            const int closeIdx = text.indexOf(QLatin1Char('`'), i + 1);
            if (closeIdx > i + 1)
            {
                flushPlain();
                InlineState st;
                st.code = true;
                cursor.insertText(text.mid(i + 1, closeIdx - (i + 1)),
                                  applyInlineState(baseFmt, st, theme, checkedStrike));
                i = closeIdx + 1;
                continue;
            }
        }

        // Bold: **text**
        if (text[i] == QLatin1Char('*') && i + 1 < n && text[i + 1] == QLatin1Char('*'))
        {
            const int closeIdx = text.indexOf(QStringLiteral("**"), i + 2);
            if (closeIdx > i + 2)
            {
                flushPlain();
                InlineState st;
                st.bold = true;
                cursor.insertText(text.mid(i + 2, closeIdx - (i + 2)),
                                  applyInlineState(baseFmt, st, theme, checkedStrike));
                i = closeIdx + 2;
                continue;
            }
        }

        // Strikethrough: ~~text~~
        if (text[i] == QLatin1Char('~') && i + 1 < n && text[i + 1] == QLatin1Char('~'))
        {
            const int closeIdx = text.indexOf(QStringLiteral("~~"), i + 2);
            if (closeIdx > i + 2)
            {
                flushPlain();
                InlineState st;
                st.strike = true;
                cursor.insertText(text.mid(i + 2, closeIdx - (i + 2)),
                                  applyInlineState(baseFmt, st, theme, checkedStrike));
                i = closeIdx + 2;
                continue;
            }
        }

        // Italic: *text*
        if (text[i] == QLatin1Char('*'))
        {
            const int closeIdx = text.indexOf(QLatin1Char('*'), i + 1);
            if (closeIdx > i + 1 && text[i + 1] != QLatin1Char(' '))
            {
                flushPlain();
                InlineState st;
                st.italic = true;
                cursor.insertText(text.mid(i + 1, closeIdx - (i + 1)),
                                  applyInlineState(baseFmt, st, theme, checkedStrike));
                i = closeIdx + 1;
                continue;
            }
        }

        plainBuf.append(text[i]);
        ++i;
    }
    flushPlain();
}

QString serializeBlockInlines(const QTextBlock& block, bool isMonostyled, bool isCheckedChecklist)
{
    QString out;
    for (auto it = block.begin(); !it.atEnd(); ++it)
    {
        const QTextFragment frag = it.fragment();
        if (!frag.isValid())
        {
            continue;
        }
        const QTextCharFormat cf = frag.charFormat();
        if (cf.isImageFormat())
        {
            const QString relPath = cf.property(NotesFormat::PropImageRelPath).toString();
            if (!relPath.isEmpty())
            {
                out += QStringLiteral("![%1](%2)").arg(cf.toolTip(), relPath);
            }
            continue;
        }

        QString text = frag.text();
        text.replace(QChar::LineSeparator, QLatin1Char('\n'));
        if (text.isEmpty())
        {
            continue;
        }
        if (isMonostyled)
        {
            out += text;
            continue;
        }

        // Internal note link
        const QString noteTarget = cf.property(NotesFormat::PropNoteLinkTarget).toString();
        if (!noteTarget.isEmpty())
        {
            out += QStringLiteral("[[%1|%2]]").arg(text, noteTarget);
            continue;
        }

        // External link
        if (cf.isAnchor() && !cf.anchorHref().isEmpty())
        {
            const QString href = cf.anchorHref();
            if (!href.startsWith(QLatin1String("mavernix-note://")))
            {
                out += QStringLiteral("[%1](%2)").arg(text, href);
                continue;
            }
        }

        // Inline code detection
        const QString fam = cf.fontFamilies().toStringList().join(QLatin1Char(',')).toLower();
        const bool isCode = fam.contains(QLatin1String("mono")) || fam.contains(QLatin1String("courier"));
        const QString hl = cf.property(NotesFormat::PropHighlightColor).toString();
        const bool isBold = cf.fontWeight() >= QFont::Bold &&
                            block.blockFormat().intProperty(NotesFormat::PropParagraphStyle) ==
                                static_cast<int>(NotesFormat::ParagraphStyle::Body);
        const bool isItalic = cf.fontItalic() && !cf.property(NotesFormat::PropMathResult).toBool();
        const bool isUnderline = cf.fontUnderline();
        const bool isStrike = cf.fontStrikeOut() && !isCheckedChecklist;

        if (isCode)
        {
            out += QStringLiteral("`%1`").arg(text);
            continue;
        }

        QString seg = text;
        if (!hl.isEmpty())
        {
            seg = QStringLiteral("<mark data-hl=\"%1\">%2</mark>").arg(hl, seg);
        }
        if (isUnderline)
        {
            seg = QStringLiteral("<u>%1</u>").arg(seg);
        }
        if (isStrike)
        {
            seg = QStringLiteral("~~%1~~").arg(seg);
        }
        if (isBold)
        {
            seg = QStringLiteral("**%1**").arg(seg);
        }
        if (isItalic)
        {
            seg = QStringLiteral("*%1*").arg(seg);
        }
        out += seg;
    }
    return out;
}

struct SavedBlockData
{
    QTextBlockFormat blockFmt;
    QTextCharFormat charFmt;
    struct Frag
    {
        QString text;
        QTextCharFormat fmt;
        bool isImage = false;
    };
    std::vector<Frag> frags;
};

SavedBlockData captureBlock(const QTextBlock& block)
{
    SavedBlockData data;
    data.blockFmt = block.blockFormat();
    data.charFmt = block.charFormat();
    for (auto it = block.begin(); !it.atEnd(); ++it)
    {
        const QTextFragment f = it.fragment();
        if (!f.isValid())
        {
            continue;
        }
        data.frags.push_back({f.text(), f.charFormat(), f.charFormat().isImageFormat()});
    }
    return data;
}

void writeCapturedBlock(QTextCursor& cursor, const SavedBlockData& data)
{
    cursor.setBlockFormat(data.blockFmt);
    cursor.setBlockCharFormat(data.charFmt);
    for (const auto& f : data.frags)
    {
        if (f.isImage)
        {
            cursor.insertImage(f.fmt.toImageFormat());
        }
        else
        {
            cursor.insertText(f.text, f.fmt);
        }
    }
}

} // namespace

namespace NotesFormat
{

QColor highlightBgColor(const QString& name, bool dark)
{
    const QString n = name.trimmed().toLower();
    const int alpha = dark ? 105 : 95;
    if (n == QLatin1String("purple"))
    {
        return QColor(175, 82, 222, alpha);
    }
    if (n == QLatin1String("pink"))
    {
        return QColor(255, 55, 95, alpha);
    }
    if (n == QLatin1String("orange"))
    {
        return QColor(255, 159, 10, alpha);
    }
    if (n == QLatin1String("mint"))
    {
        return QColor(48, 209, 88, alpha);
    }
    if (n == QLatin1String("blue"))
    {
        return QColor(10, 132, 255, alpha);
    }
    return QColor(Qt::transparent);
}

int headingLevelForStyle(ParagraphStyle style)
{
    switch (style)
    {
    case ParagraphStyle::Title:
        return 1;
    case ParagraphStyle::Heading:
        return 2;
    case ParagraphStyle::Subheading:
        return 3;
    default:
        return 0;
    }
}

QTextCharFormat charFormatForParagraph(ParagraphStyle style, const FormatTheme& theme)
{
    QTextCharFormat cf;
    cf.setForeground(theme.textColor);
    QFont f = cf.font();
    switch (style)
    {
    case ParagraphStyle::Title:
        f.setPointSize(theme.baseFontPt + 8);
        f.setWeight(QFont::Bold);
        break;
    case ParagraphStyle::Heading:
        f.setPointSize(theme.baseFontPt + 4);
        f.setWeight(QFont::Bold);
        break;
    case ParagraphStyle::Subheading:
        f.setPointSize(theme.baseFontPt + 1);
        f.setWeight(QFont::DemiBold);
        break;
    case ParagraphStyle::Monostyled:
        f.setFamilies({QStringLiteral("monospace"), QStringLiteral("DejaVu Sans Mono")});
        f.setPointSize(qMax(10, theme.baseFontPt - 1));
        break;
    case ParagraphStyle::Quote:
        f.setPointSize(theme.baseFontPt);
        cf.setForeground(theme.mutedText);
        break;
    case ParagraphStyle::Divider:
        f.setPointSize(6);
        break;
    case ParagraphStyle::Body:
    default:
        f.setPointSize(theme.baseFontPt);
        f.setWeight(QFont::Normal);
        break;
    }
    cf.setFont(f);
    return cf;
}

QTextBlockFormat blockFormatForParagraph(ParagraphStyle style, int indentLevel, ListKind listKind, bool checked,
                                         const FormatTheme& theme)
{
    QTextBlockFormat bf;
    bf.setProperty(PropParagraphStyle, static_cast<int>(style));
    bf.setProperty(PropListKind, static_cast<int>(listKind));
    bf.setProperty(PropListIndent, qBound(0, indentLevel, 4));
    bf.setProperty(PropChecked, checked);

    const qreal indentPx = qBound(0, indentLevel, 4) * 22.0;
    bf.setLeftMargin(indentPx + (style == ParagraphStyle::Quote ? 14.0 : 0.0));

    switch (style)
    {
    case ParagraphStyle::Title:
        bf.setTopMargin(8);
        bf.setBottomMargin(4);
        break;
    case ParagraphStyle::Heading:
        bf.setTopMargin(10);
        bf.setBottomMargin(3);
        break;
    case ParagraphStyle::Subheading:
        bf.setTopMargin(8);
        bf.setBottomMargin(2);
        break;
    case ParagraphStyle::Monostyled:
        bf.setTopMargin(1);
        bf.setBottomMargin(1);
        bf.setBackground(theme.codeBg);
        break;
    case ParagraphStyle::Quote:
        bf.setTopMargin(3);
        bf.setBottomMargin(3);
        break;
    case ParagraphStyle::Divider:
        bf.setTopMargin(8);
        bf.setBottomMargin(8);
        break;
    case ParagraphStyle::Body:
    default:
        bf.setTopMargin(1);
        bf.setBottomMargin(2);
        break;
    }

    if (listKind != ListKind::None)
    {
        bf.setLeftMargin(indentPx + 20.0);
    }
    return bf;
}

void loadMarkdownIntoDocument(QTextDocument* doc, const QString& markdown, const FormatTheme& theme,
                              const QString& rootDir)
{
    if (!doc)
    {
        return;
    }
    doc->clear();
    QTextCursor cursor(doc);

    const QStringList lines = markdown.split(QLatin1Char('\n'));
    bool firstBlock = true;
    bool inFence = false;

    auto nextBlock = [&](ParagraphStyle style, int indent, ListKind listKind, bool checked) {
        const QTextBlockFormat bf = blockFormatForParagraph(style, indent, listKind, checked, theme);
        const QTextCharFormat cf = charFormatForParagraph(style, theme);
        if (firstBlock)
        {
            cursor.setBlockFormat(bf);
            cursor.setBlockCharFormat(cf);
            firstBlock = false;
        }
        else
        {
            cursor.insertBlock(bf, cf);
        }
        return cf;
    };

    static const QRegularExpression kChecklistRe(QStringLiteral("^(\\s*)[-*]\\s+\\[([ xX])\\]\\s+(.*)$"));
    static const QRegularExpression kDashedRe(QStringLiteral("^(\\s*)\u2013\\s+(.*)$"));
    static const QRegularExpression kBulletRe(QStringLiteral("^(\\s*)[-*]\\s+(.*)$"));
    static const QRegularExpression kNumberedRe(QStringLiteral("^(\\s*)\\d+\\.\\s+(.*)$"));
    static const QRegularExpression kFenceRe(QStringLiteral("^\\s*```"));

    for (int i = 0; i < lines.size(); ++i)
    {
        const QString& rawLine = lines[i];

        if (kFenceRe.match(rawLine).hasMatch())
        {
            inFence = !inFence;
            continue;
        }
        if (inFence)
        {
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Monostyled, 0, ListKind::None, false);
            cursor.insertText(rawLine, cf);
            continue;
        }

        const QString trimmed = rawLine.trimmed();

        // GFM Table
        if (trimmed.contains(QLatin1Char('|')) && i + 1 < lines.size() && isTableSeparatorLine(lines[i + 1]))
        {
            QList<QStringList> rows;
            rows.append(splitTableRow(rawLine));
            int j = i + 2;
            while (j < lines.size() && isTableBodyLine(lines[j]))
            {
                rows.append(splitTableRow(lines[j]));
                ++j;
            }
            int colCount = 0;
            for (const auto& r : rows)
            {
                colCount = qMax(colCount, r.size());
            }
            if (colCount > 0)
            {
                QTextTableFormat tblFmt;
                tblFmt.setBorder(1.0);
                tblFmt.setBorderBrush(theme.tableBorder);
                tblFmt.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                tblFmt.setCellPadding(6.0);
                tblFmt.setCellSpacing(0.0);
                tblFmt.setTopMargin(8.0);
                tblFmt.setBottomMargin(8.0);
                tblFmt.setWidth(QTextLength(QTextLength::PercentageLength, 96));

                QTextTable* table = cursor.insertTable(rows.size(), colCount, tblFmt);
                for (int r = 0; r < rows.size(); ++r)
                {
                    for (int c = 0; c < colCount; ++c)
                    {
                        QTextTableCell cell = table->cellAt(r, c);
                        QTextCharFormat cellChar = charFormatForParagraph(ParagraphStyle::Body, theme);
                        if (r == 0)
                        {
                            QTextCharFormat headerFmt = cell.format();
                            headerFmt.setBackground(theme.tableHeaderBg);
                            cell.setFormat(headerFmt);
                            cellChar.setFontWeight(QFont::DemiBold);
                        }
                        QTextCursor cc = cell.firstCursorPosition();
                        const QString cellText = (c < rows[r].size()) ? rows[r][c] : QString();
                        insertInlineMarkdown(cc, cellText, cellChar, theme, rootDir, false);
                    }
                }
                cursor.movePosition(QTextCursor::End);
                // Qt places a trailing empty block right after a table; reuse it for the next line.
                firstBlock = true;
                i = j - 1;
                continue;
            }
        }

        // Divider
        if (isDividerLine(trimmed))
        {
            nextBlock(ParagraphStyle::Divider, 0, ListKind::None, false);
            continue;
        }

        // Headings
        if (rawLine.startsWith(QLatin1String("### ")))
        {
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Subheading, 0, ListKind::None, false);
            insertInlineMarkdown(cursor, rawLine.mid(4), cf, theme, rootDir, false);
            continue;
        }
        if (rawLine.startsWith(QLatin1String("## ")))
        {
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Heading, 0, ListKind::None, false);
            insertInlineMarkdown(cursor, rawLine.mid(3), cf, theme, rootDir, false);
            continue;
        }
        if (rawLine.startsWith(QLatin1String("# ")))
        {
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Title, 0, ListKind::None, false);
            insertInlineMarkdown(cursor, rawLine.mid(2), cf, theme, rootDir, false);
            continue;
        }

        // Quote
        if (rawLine.startsWith(QLatin1String("> ")))
        {
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Quote, 0, ListKind::None, false);
            insertInlineMarkdown(cursor, rawLine.mid(2), cf, theme, rootDir, false);
            continue;
        }

        // Checklist
        if (const auto m = kChecklistRe.match(rawLine); m.hasMatch())
        {
            const int indent = qBound(0, m.captured(1).size() / 2, 4);
            const bool checked = m.captured(2).compare(QLatin1String("x"), Qt::CaseInsensitive) == 0;
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Body, indent, ListKind::Checklist, checked);
            insertInlineMarkdown(cursor, m.captured(3), cf, theme, rootDir, checked);
            continue;
        }

        // Dashed list
        if (const auto m = kDashedRe.match(rawLine); m.hasMatch())
        {
            const int indent = qBound(0, m.captured(1).size() / 2, 4);
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Body, indent, ListKind::Dashed, false);
            insertInlineMarkdown(cursor, m.captured(2), cf, theme, rootDir, false);
            continue;
        }

        // Bullet list
        if (const auto m = kBulletRe.match(rawLine); m.hasMatch())
        {
            const int indent = qBound(0, m.captured(1).size() / 2, 4);
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Body, indent, ListKind::Bullet, false);
            insertInlineMarkdown(cursor, m.captured(2), cf, theme, rootDir, false);
            continue;
        }

        // Numbered list
        if (const auto m = kNumberedRe.match(rawLine); m.hasMatch())
        {
            const int indent = qBound(0, m.captured(1).size() / 2, 4);
            const QTextCharFormat cf = nextBlock(ParagraphStyle::Body, indent, ListKind::Numbered, false);
            insertInlineMarkdown(cursor, m.captured(2), cf, theme, rootDir, false);
            continue;
        }

        // Normal body line
        const QTextCharFormat cf = nextBlock(ParagraphStyle::Body, 0, ListKind::None, false);
        insertInlineMarkdown(cursor, rawLine, cf, theme, rootDir, false);
    }

    if (firstBlock)
    {
        nextBlock(ParagraphStyle::Body, 0, ListKind::None, false);
    }
    doc->setModified(false);
}

QString serializeDocumentToMarkdown(const QTextDocument* doc)
{
    if (!doc)
    {
        return QString();
    }

    QStringList outLines;
    bool inMonoFence = false;
    QHash<int, int> numberedCounters;

    auto closeMonoIfOpen = [&]() {
        if (inMonoFence)
        {
            outLines.append(QStringLiteral("```"));
            inMonoFence = false;
        }
    };

    QTextFrame* root = doc->rootFrame();
    for (auto it = root->begin(); !it.atEnd(); ++it)
    {
        if (QTextFrame* childFrame = it.currentFrame())
        {
            if (auto* table = qobject_cast<QTextTable*>(childFrame))
            {
                closeMonoIfOpen();
                numberedCounters.clear();
                const int rows = table->rows();
                const int cols = table->columns();
                for (int r = 0; r < rows; ++r)
                {
                    QStringList cells;
                    for (int c = 0; c < cols; ++c)
                    {
                        QTextTableCell cell = table->cellAt(r, c);
                        QStringList cellParts;
                        for (auto cit = cell.begin(); !cit.atEnd(); ++cit)
                        {
                            const QTextBlock cb = cit.currentBlock();
                            if (cb.isValid())
                            {
                                cellParts.append(serializeBlockInlines(cb, false, false));
                            }
                        }
                        cells.append(escapeTableCellMd(cellParts.join(QLatin1Char(' '))));
                    }
                    outLines.append(QStringLiteral("| ") + cells.join(QStringLiteral(" | ")) + QStringLiteral(" |"));
                    if (r == 0)
                    {
                        QStringList seps;
                        for (int c = 0; c < cols; ++c)
                        {
                            seps.append(QStringLiteral("---"));
                        }
                        outLines.append(QStringLiteral("| ") + seps.join(QStringLiteral(" | ")) + QStringLiteral(" |"));
                    }
                }
            }
            continue;
        }

        const QTextBlock block = it.currentBlock();
        if (!block.isValid())
        {
            continue;
        }
        const QTextBlockFormat bf = block.blockFormat();
        const auto style = static_cast<ParagraphStyle>(bf.intProperty(PropParagraphStyle));
        const auto listKind = static_cast<ListKind>(bf.intProperty(PropListKind));
        const int indent = qBound(0, bf.intProperty(PropListIndent), 4);
        const bool checked = bf.boolProperty(PropChecked);

        if (style == ParagraphStyle::Monostyled)
        {
            numberedCounters.clear();
            if (!inMonoFence)
            {
                outLines.append(QStringLiteral("```"));
                inMonoFence = true;
            }
            outLines.append(serializeBlockInlines(block, true, false));
            continue;
        }

        closeMonoIfOpen();

        if (listKind != ListKind::Numbered)
        {
            numberedCounters.clear();
        }

        if (style == ParagraphStyle::Divider)
        {
            outLines.append(QStringLiteral("---"));
            continue;
        }

        const QString text = serializeBlockInlines(block, false, listKind == ListKind::Checklist && checked);
        const QString pad = QString(indent * 2, QLatin1Char(' '));

        if (listKind == ListKind::Checklist)
        {
            outLines.append(pad + (checked ? QStringLiteral("- [x] ") : QStringLiteral("- [ ] ")) + text);
        }
        else if (listKind == ListKind::Bullet)
        {
            outLines.append(pad + QStringLiteral("- ") + text);
        }
        else if (listKind == ListKind::Dashed)
        {
            outLines.append(pad + QStringLiteral("\u2013 ") + text);
        }
        else if (listKind == ListKind::Numbered)
        {
            const int num = numberedCounters.value(indent, 0) + 1;
            numberedCounters.insert(indent, num);
            outLines.append(pad + QStringLiteral("%1. ").arg(num) + text);
        }
        else if (style == ParagraphStyle::Title)
        {
            outLines.append(QStringLiteral("# ") + text);
        }
        else if (style == ParagraphStyle::Heading)
        {
            outLines.append(QStringLiteral("## ") + text);
        }
        else if (style == ParagraphStyle::Subheading)
        {
            outLines.append(QStringLiteral("### ") + text);
        }
        else if (style == ParagraphStyle::Quote)
        {
            outLines.append(QStringLiteral("> ") + text);
        }
        else
        {
            outLines.append(text);
        }
    }

    closeMonoIfOpen();
    return outLines.join(QLatin1Char('\n'));
}

bool sortCheckedChecklistRun(QTextDocument* doc, int blockNumber)
{
    if (!doc)
    {
        return false;
    }
    QTextBlock anchor = doc->findBlockByNumber(blockNumber);
    if (!anchor.isValid() || anchor.blockFormat().intProperty(PropListKind) != static_cast<int>(ListKind::Checklist))
    {
        return false;
    }

    QTextBlock start = anchor;
    while (start.previous().isValid() &&
           start.previous().blockFormat().intProperty(PropListKind) == static_cast<int>(ListKind::Checklist))
    {
        start = start.previous();
    }

    QTextBlock end = anchor;
    while (end.next().isValid() &&
           end.next().blockFormat().intProperty(PropListKind) == static_cast<int>(ListKind::Checklist))
    {
        end = end.next();
    }

    // Group each top-level checklist item with its deeper-indented subtasks.
    struct RunGroup
    {
        bool checked = false;
        std::vector<SavedBlockData> blocks;
    };
    std::vector<RunGroup> groups;
    int baseIndent = 99;
    for (QTextBlock b = start; b.isValid(); b = b.next())
    {
        baseIndent = qMin(baseIndent, b.blockFormat().intProperty(PropListIndent));
        if (b == end)
        {
            break;
        }
    }

    bool anyChanged = false;
    bool seenChecked = false;
    for (QTextBlock b = start; b.isValid(); b = b.next())
    {
        const int indent = b.blockFormat().intProperty(PropListIndent);
        const bool isChecked = b.blockFormat().boolProperty(PropChecked);
        if (groups.empty() || indent <= baseIndent)
        {
            RunGroup g;
            g.checked = isChecked;
            g.blocks.push_back(captureBlock(b));
            groups.push_back(std::move(g));
            if (isChecked)
            {
                seenChecked = true;
            }
            else if (seenChecked)
            {
                anyChanged = true;
            }
        }
        else
        {
            groups.back().blocks.push_back(captureBlock(b));
        }
        if (b == end)
        {
            break;
        }
    }

    if (!anyChanged)
    {
        return false;
    }

    std::vector<SavedBlockData> ordered;
    for (const auto& g : groups)
    {
        if (!g.checked)
        {
            for (const auto& bd : g.blocks)
            {
                ordered.push_back(bd);
            }
        }
    }
    for (const auto& g : groups)
    {
        if (g.checked)
        {
            for (const auto& bd : g.blocks)
            {
                ordered.push_back(bd);
            }
        }
    }

    const int startPos = start.position();
    const int endPos = end.position() + end.length() - 1;
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    cursor.setPosition(startPos);
    cursor.setPosition(endPos, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();

    for (size_t i = 0; i < ordered.size(); ++i)
    {
        if (i > 0)
        {
            cursor.insertBlock();
        }
        writeCapturedBlock(cursor, ordered[i]);
    }
    cursor.endEditBlock();
    return true;
}

} // namespace NotesFormat
