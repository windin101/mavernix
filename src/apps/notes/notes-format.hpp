// Lossless rich-text (QTextDocument) <-> portable Markdown converter for Notes.
// Uses a minimal HTML subset (<mark data-hl="...">, <u>) alongside standard GFM.

#pragma once

#include <QColor>
#include <QString>
#include <QTextBlockFormat>
#include <QTextCharFormat>
#include <QTextFormat>

class QTextDocument;

namespace NotesFormat
{

enum class ParagraphStyle
{
    Body = 0,
    Title = 1,
    Heading = 2,
    Subheading = 3,
    Monostyled = 4,
    Quote = 5,
    Divider = 6,
};

enum class ListKind
{
    None = 0,
    Bullet = 1,
    Dashed = 2,
    Numbered = 3,
    Checklist = 4,
};

enum CustomProp
{
    PropParagraphStyle = QTextFormat::UserProperty + 100,
    PropListKind = QTextFormat::UserProperty + 101,
    PropListIndent = QTextFormat::UserProperty + 102,
    PropChecked = QTextFormat::UserProperty + 103,
    PropCollapsed = QTextFormat::UserProperty + 104,
    PropHighlightColor = QTextFormat::UserProperty + 105,
    PropNoteLinkTarget = QTextFormat::UserProperty + 106,
    PropImageRelPath = QTextFormat::UserProperty + 107,
    PropMathResult = QTextFormat::UserProperty + 108,
};

struct FormatTheme
{
    QColor textColor = QColor(QStringLiteral("#1d1d1f"));
    QColor mutedText = QColor(QStringLiteral("#6e6e73"));
    QColor goldAccent = QColor(QStringLiteral("#d69800"));
    QColor codeBg = QColor(0, 0, 0, 18);
    QColor quoteBorder = QColor(QStringLiteral("#d69800"));
    QColor tableBorder = QColor(0, 0, 0, 48);
    QColor tableHeaderBg = QColor(0, 0, 0, 14);
    bool dark = false;
    int baseFontPt = 14;
};

QColor highlightBgColor(const QString& name, bool dark);
QTextCharFormat charFormatForParagraph(ParagraphStyle style, const FormatTheme& theme);
QTextBlockFormat blockFormatForParagraph(ParagraphStyle style, int indentLevel, ListKind listKind, bool checked,
                                         const FormatTheme& theme);

void loadMarkdownIntoDocument(QTextDocument* doc, const QString& markdown, const FormatTheme& theme,
                              const QString& rootDir = QString());
QString serializeDocumentToMarkdown(const QTextDocument* doc);
bool sortCheckedChecklistRun(QTextDocument* doc, int blockNumber);
int headingLevelForStyle(ParagraphStyle style);

} // namespace NotesFormat
