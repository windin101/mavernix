#include "notes-editor.hpp"

#include <QAbstractTextDocumentLayout>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QKeyEvent>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextTable>
#include <QTimer>
#include <QUrl>

#include "google-token.hpp"
#include "notes-math.hpp"

namespace
{
constexpr int kGutterWidth = 30;
}

class NotesEditorGutter : public QWidget
{
  public:
    explicit NotesEditorGutter(NotesTextEdit* editor) : QWidget(editor), m_editor(editor)
    {
        setCursor(Qt::PointingHandCursor);
    }

  protected:
    void paintEvent(QPaintEvent* event) override { m_editor->paintGutter(event); }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton)
        {
            m_editor->handleGutterClick(event->pos());
        }
    }

  private:
    NotesTextEdit* m_editor = nullptr;
};

NotesTextEdit::NotesTextEdit(QWidget* parent) : QTextEdit(parent)
{
    setAcceptRichText(false);
    setFrameShape(QFrame::NoFrame);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);

    m_gutter = new NotesEditorGutter(this);
    setViewportMargins(kGutterWidth, 0, 0, 0);

    m_linkPopup = new QListWidget(this);
    m_linkPopup->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint);
    m_linkPopup->setFocusPolicy(Qt::NoFocus);
    m_linkPopup->hide();
    connect(m_linkPopup, &QListWidget::itemClicked, this, [this](QListWidgetItem*) { acceptLinkPopupItem(); });

    connect(document(), &QTextDocument::contentsChanged, this, [this]() {
        if (m_loading || m_suppressSignals)
        {
            return;
        }
        m_gutter->update();
        emit documentEdited();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() { m_gutter->update(); });
    connect(this, &QTextEdit::cursorPositionChanged, this, [this]() { m_gutter->update(); });

    updateGutterGeometry();
}

NotesFormat::FormatTheme NotesTextEdit::buildFormatTheme() const
{
    NotesFormat::FormatTheme ft;
    ft.dark = m_theme.dark;
    ft.baseFontPt = qBound(11, m_baseFontPt, 22);
    ft.textColor = m_theme.textColor.isValid() ? m_theme.textColor : QColor(QStringLiteral("#1d1d1f"));
    ft.mutedText = m_theme.mutedText.isValid() ? m_theme.mutedText : QColor(QStringLiteral("#6e6e73"));
    ft.goldAccent = m_theme.dark ? QColor(QStringLiteral("#ffd60a")) : QColor(QStringLiteral("#d69800"));
    ft.codeBg = m_theme.dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 18);
    ft.quoteBorder = ft.goldAccent;
    ft.tableBorder = m_theme.dark ? QColor(255, 255, 255, 58) : QColor(0, 0, 0, 52);
    ft.tableHeaderBg = m_theme.dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 14);
    return ft;
}

void NotesTextEdit::loadMarkdown(const QString& markdown, const QString& rootDir)
{
    m_loading = true;
    m_suppressSignals = true;
    hideLinkPopup();
    dismissMathSuggestion();
    NotesFormat::loadMarkdownIntoDocument(document(), markdown, buildFormatTheme(), rootDir);
    m_suppressSignals = false;
    m_loading = false;
    m_gutter->update();
    viewport()->update();
}

QString NotesTextEdit::toMarkdown() const
{
    return NotesFormat::serializeDocumentToMarkdown(document());
}

void NotesTextEdit::applyTheme(const FinderThemeSpec& spec, int baseFontPt)
{
    m_theme = spec;
    m_baseFontPt = qBound(11, baseFontPt, 22);

    const QColor bg = spec.contentBg.isValid() ? spec.contentBg : palette().base().color();
    const QColor fg = spec.textColor.isValid() ? spec.textColor : palette().text().color();
    setStyleSheet(
        QStringLiteral("QTextEdit { background-color: %1; color: %2; padding: 10px 16px; font-size: %3pt; border: none; }")
            .arg(bg.name(QColor::HexRgb))
            .arg(fg.name(QColor::HexRgb))
            .arg(m_baseFontPt));

    const QString popupBg = spec.menuBg.isValid() ? spec.menuBg.name(QColor::HexRgb) : bg.name(QColor::HexRgb);
    const QString popupBorder = spec.menuBorder.isValid() ? spec.menuBorder.name(QColor::HexRgb)
                                                          : spec.divider.name(QColor::HexRgb);
    const QString popupHi = spec.dark ? QStringLiteral("#ffd60a") : QStringLiteral("#d69800");
    m_linkPopup->setStyleSheet(
        QStringLiteral("QListWidget { background-color: %1; border: 1px solid %2; border-radius: 6px; padding: 3px; color: %3; }"
                       "QListWidget::item { padding: 5px 8px; border-radius: 4px; }"
                       "QListWidget::item:selected { background-color: %4; color: #1a1a1a; }")
            .arg(popupBg, popupBorder, fg.name(QColor::HexRgb), popupHi));

    m_gutter->update();
    viewport()->update();
}

void NotesTextEdit::setAutoSortCheckedItems(bool enabled)
{
    m_autoSortChecked = enabled;
}

void NotesTextEdit::setMathNotesMode(const QString& mode)
{
    if (mode == QLatin1String("insert") || mode == QLatin1String("suggest") || mode == QLatin1String("off"))
    {
        m_mathMode = mode;
    }
    if (m_mathMode != QLatin1String("suggest"))
    {
        dismissMathSuggestion();
    }
}

void NotesTextEdit::setNoteLinkCandidates(const QList<NoteLinkCandidate>& candidates)
{
    m_linkCandidates = candidates;
}

void NotesTextEdit::setReadOnlyMode(bool readOnly)
{
    setReadOnly(readOnly);
    if (readOnly)
    {
        hideLinkPopup();
        dismissMathSuggestion();
    }
    m_gutter->update();
}

bool NotesTextEdit::isInTable() const
{
    return textCursor().currentTable() != nullptr;
}

bool NotesTextEdit::isOnHeading() const
{
    const auto style =
        static_cast<NotesFormat::ParagraphStyle>(textCursor().blockFormat().intProperty(NotesFormat::PropParagraphStyle));
    return NotesFormat::headingLevelForStyle(style) > 0;
}

void NotesTextEdit::resizeEvent(QResizeEvent* event)
{
    QTextEdit::resizeEvent(event);
    updateGutterGeometry();
}

void NotesTextEdit::updateGutterGeometry()
{
    const QRect cr = contentsRect();
    m_gutter->setGeometry(QRect(cr.left(), cr.top(), kGutterWidth, cr.height()));
}

QRectF NotesTextEdit::blockViewportRect(const QTextBlock& block) const
{
    if (!block.isValid() || !block.isVisible())
    {
        return QRectF();
    }
    const QAbstractTextDocumentLayout* layout = document()->documentLayout();
    QRectF br = layout->blockBoundingRect(block);
    br.translate(0, -verticalScrollBar()->value());
    return br;
}

int NotesTextEdit::blockNumberAtY(int viewportY) const
{
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
    {
        if (!b.isVisible())
        {
            continue;
        }
        const QRectF r = blockViewportRect(b);
        if (r.isValid() && viewportY >= r.top() && viewportY <= r.bottom() + 2.0)
        {
            return b.blockNumber();
        }
    }
    return -1;
}

int NotesTextEdit::numberIndexForBlock(const QTextBlock& block) const
{
    const int indent = block.blockFormat().intProperty(NotesFormat::PropListIndent);
    int idx = 1;
    QTextBlock prev = block.previous();
    while (prev.isValid())
    {
        const auto pk = static_cast<NotesFormat::ListKind>(prev.blockFormat().intProperty(NotesFormat::PropListKind));
        if (pk != NotesFormat::ListKind::Numbered)
        {
            break;
        }
        const int pi = prev.blockFormat().intProperty(NotesFormat::PropListIndent);
        if (pi == indent)
        {
            idx += 1;
        }
        else if (pi < indent)
        {
            break;
        }
        prev = prev.previous();
    }
    return idx;
}

void NotesTextEdit::paintGutter(QPaintEvent* event)
{
    QPainter p(m_gutter);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor bg = m_theme.contentBg.isValid() ? m_theme.contentBg : palette().base().color();
    p.fillRect(event->rect(), bg);

    const QColor gold = m_theme.dark ? QColor(QStringLiteral("#ffd60a")) : QColor(QStringLiteral("#d69800"));
    const QColor muted = m_theme.mutedText.isValid() ? m_theme.mutedText : QColor(QStringLiteral("#8e8e93"));
    const QColor textCol = m_theme.textColor.isValid() ? m_theme.textColor : QColor(QStringLiteral("#1d1d1f"));

    const int topOffset = viewport()->y() - m_gutter->y();

    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
    {
        if (!b.isVisible())
        {
            continue;
        }
        // Skip blocks inside tables for gutter controls.
        QTextCursor probe(b);
        if (probe.currentTable() != nullptr)
        {
            continue;
        }
        const QRectF br = blockViewportRect(b);
        if (!br.isValid() || br.bottom() + topOffset < event->rect().top() ||
            br.top() + topOffset > event->rect().bottom())
        {
            continue;
        }
        const qreal centerY = br.top() + topOffset + qMin<qreal>(br.height() / 2.0, m_baseFontPt * 0.95);
        const QTextBlockFormat bf = b.blockFormat();
        const auto style = static_cast<NotesFormat::ParagraphStyle>(bf.intProperty(NotesFormat::PropParagraphStyle));
        const auto listKind = static_cast<NotesFormat::ListKind>(bf.intProperty(NotesFormat::PropListKind));
        const bool collapsed = bf.boolProperty(NotesFormat::PropCollapsed);

        if (NotesFormat::headingLevelForStyle(style) > 0)
        {
            QPainterPath tri;
            const qreal cx = 14.0;
            if (collapsed)
            {
                tri.moveTo(cx - 3.0, centerY - 4.5);
                tri.lineTo(cx + 3.5, centerY);
                tri.lineTo(cx - 3.0, centerY + 4.5);
            }
            else
            {
                tri.moveTo(cx - 4.5, centerY - 2.5);
                tri.lineTo(cx + 4.5, centerY - 2.5);
                tri.lineTo(cx, centerY + 3.5);
            }
            tri.closeSubpath();
            p.setPen(Qt::NoPen);
            p.setBrush(muted);
            p.drawPath(tri);
            continue;
        }

        if (listKind == NotesFormat::ListKind::Checklist)
        {
            const bool checked = bf.boolProperty(NotesFormat::PropChecked);
            const QRectF circle(8.0, centerY - 7.5, 15.0, 15.0);
            if (checked)
            {
                p.setPen(Qt::NoPen);
                p.setBrush(gold);
                p.drawEllipse(circle);

                QPen checkPen(QColor(Qt::white), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                p.setPen(checkPen);
                p.drawLine(QPointF(circle.left() + 3.8, circle.top() + 7.7),
                           QPointF(circle.left() + 6.6, circle.top() + 10.6));
                p.drawLine(QPointF(circle.left() + 6.6, circle.top() + 10.6),
                           QPointF(circle.left() + 11.4, circle.top() + 4.6));
            }
            else
            {
                p.setPen(QPen(muted, 1.5));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(circle);
            }
        }
        else if (listKind == NotesFormat::ListKind::Bullet)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(textCol);
            p.drawEllipse(QPointF(16.0, centerY), 2.6, 2.6);
        }
        else if (listKind == NotesFormat::ListKind::Dashed)
        {
            p.setPen(QPen(textCol, 1.6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(12.0, centerY), QPointF(20.0, centerY));
        }
        else if (listKind == NotesFormat::ListKind::Numbered)
        {
            const int n = numberIndexForBlock(b);
            p.setPen(textCol);
            QFont f = font();
            f.setPointSize(qMax(10, m_baseFontPt - 2));
            p.setFont(f);
            p.drawText(QRectF(2.0, centerY - 9.0, 24.0, 18.0), Qt::AlignRight | Qt::AlignVCenter,
                       QStringLiteral("%1.").arg(n));
        }
    }
}

void NotesTextEdit::paintEvent(QPaintEvent* event)
{
    QTextEdit::paintEvent(event);

    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor divCol = m_theme.divider.isValid() ? m_theme.divider : QColor(0, 0, 0, 45);
    const QColor gold = m_theme.dark ? QColor(QStringLiteral("#ffd60a")) : QColor(QStringLiteral("#d69800"));

    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
    {
        if (!b.isVisible())
        {
            continue;
        }
        const auto style =
            static_cast<NotesFormat::ParagraphStyle>(b.blockFormat().intProperty(NotesFormat::PropParagraphStyle));
        if (style != NotesFormat::ParagraphStyle::Divider && style != NotesFormat::ParagraphStyle::Quote)
        {
            continue;
        }
        const QRectF br = blockViewportRect(b);
        if (!br.isValid() || br.bottom() < 0 || br.top() > viewport()->height())
        {
            continue;
        }
        if (style == NotesFormat::ParagraphStyle::Divider)
        {
            const qreal y = br.center().y();
            p.setPen(QPen(divCol, 1.0));
            p.drawLine(QPointF(16.0, y), QPointF(viewport()->width() - 16.0, y));
        }
        else if (style == NotesFormat::ParagraphStyle::Quote)
        {
            p.setPen(QPen(gold, 3.0, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(10.0, br.top() + 2.0), QPointF(10.0, br.bottom() - 2.0));
        }
    }
}

void NotesTextEdit::handleGutterClick(const QPoint& pos)
{
    const int topOffset = viewport()->y() - m_gutter->y();
    const int blockNum = blockNumberAtY(pos.y() - topOffset);
    if (blockNum < 0)
    {
        return;
    }
    const QTextBlock b = document()->findBlockByNumber(blockNum);
    if (!b.isValid())
    {
        return;
    }
    const auto style =
        static_cast<NotesFormat::ParagraphStyle>(b.blockFormat().intProperty(NotesFormat::PropParagraphStyle));
    const auto listKind = static_cast<NotesFormat::ListKind>(b.blockFormat().intProperty(NotesFormat::PropListKind));

    if (NotesFormat::headingLevelForStyle(style) > 0)
    {
        toggleHeadingCollapse(blockNum);
        return;
    }
    if (listKind == NotesFormat::ListKind::Checklist && !isReadOnly())
    {
        toggleChecklistBlock(blockNum);
    }
}

void NotesTextEdit::toggleChecklistBlock(int blockNumber)
{
    QTextBlock b = document()->findBlockByNumber(blockNumber);
    if (!b.isValid())
    {
        return;
    }
    const bool newChecked = !b.blockFormat().boolProperty(NotesFormat::PropChecked);
    const NotesFormat::FormatTheme ft = buildFormatTheme();

    m_suppressSignals = true;
    QTextCursor c(b);
    c.beginEditBlock();
    QTextBlockFormat bf = b.blockFormat();
    bf.setProperty(NotesFormat::PropChecked, newChecked);
    c.setBlockFormat(bf);

    c.movePosition(QTextCursor::StartOfBlock);
    c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    QTextCharFormat cf;
    cf.setFontStrikeOut(newChecked);
    cf.setForeground(newChecked ? ft.mutedText : ft.textColor);
    c.mergeCharFormat(cf);
    c.endEditBlock();

    if (m_autoSortChecked)
    {
        NotesFormat::sortCheckedChecklistRun(document(), blockNumber);
    }
    m_suppressSignals = false;
    m_gutter->update();
    viewport()->update();
    emitEdited();
}

void NotesTextEdit::toggleHeadingCollapse(int blockNumber)
{
    QTextBlock heading = document()->findBlockByNumber(blockNumber);
    if (!heading.isValid())
    {
        return;
    }
    const bool nowCollapsed = !heading.blockFormat().boolProperty(NotesFormat::PropCollapsed);
    m_suppressSignals = true;
    QTextCursor c(heading);
    QTextBlockFormat bf = heading.blockFormat();
    bf.setProperty(NotesFormat::PropCollapsed, nowCollapsed);
    c.setBlockFormat(bf);
    applyCollapsedVisibilityFrom(blockNumber);
    m_suppressSignals = false;
    m_gutter->update();
    viewport()->update();
}

void NotesTextEdit::applyCollapsedVisibilityFrom(int blockNumber)
{
    QTextBlock heading = document()->findBlockByNumber(blockNumber);
    if (!heading.isValid())
    {
        return;
    }
    const auto hStyle =
        static_cast<NotesFormat::ParagraphStyle>(heading.blockFormat().intProperty(NotesFormat::PropParagraphStyle));
    const int hLevel = NotesFormat::headingLevelForStyle(hStyle);
    if (hLevel <= 0)
    {
        return;
    }
    const bool collapsed = heading.blockFormat().boolProperty(NotesFormat::PropCollapsed);
    const int startPos = heading.position();
    int endPos = startPos + heading.length();

    bool subCollapsed = false;
    int subLevel = 99;
    for (QTextBlock b = heading.next(); b.isValid(); b = b.next())
    {
        const auto s =
            static_cast<NotesFormat::ParagraphStyle>(b.blockFormat().intProperty(NotesFormat::PropParagraphStyle));
        const int lvl = NotesFormat::headingLevelForStyle(s);
        if (lvl > 0 && lvl <= hLevel)
        {
            break;
        }
        if (collapsed)
        {
            b.setVisible(false);
        }
        else
        {
            if (lvl > 0)
            {
                if (subCollapsed && lvl <= subLevel)
                {
                    subCollapsed = false;
                    subLevel = 99;
                }
                b.setVisible(!subCollapsed);
                if (!subCollapsed && b.blockFormat().boolProperty(NotesFormat::PropCollapsed))
                {
                    subCollapsed = true;
                    subLevel = lvl;
                }
            }
            else
            {
                b.setVisible(!subCollapsed);
            }
        }
        endPos = b.position() + b.length();
    }
    document()->markContentsDirty(startPos, qMax(1, endPos - startPos));
}

void NotesTextEdit::expandAllSections()
{
    m_suppressSignals = true;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
    {
        b.setVisible(true);
        if (b.blockFormat().boolProperty(NotesFormat::PropCollapsed))
        {
            QTextCursor c(b);
            QTextBlockFormat bf = b.blockFormat();
            bf.setProperty(NotesFormat::PropCollapsed, false);
            c.setBlockFormat(bf);
        }
    }
    m_suppressSignals = false;
    document()->markContentsDirty(0, qMax(1, document()->characterCount()));
    m_gutter->update();
    viewport()->update();
}

void NotesTextEdit::collapseAllSections()
{
    m_suppressSignals = true;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next())
    {
        const auto s =
            static_cast<NotesFormat::ParagraphStyle>(b.blockFormat().intProperty(NotesFormat::PropParagraphStyle));
        if (NotesFormat::headingLevelForStyle(s) > 0)
        {
            QTextCursor c(b);
            QTextBlockFormat bf = b.blockFormat();
            bf.setProperty(NotesFormat::PropCollapsed, true);
            c.setBlockFormat(bf);
            applyCollapsedVisibilityFrom(b.blockNumber());
        }
    }
    m_suppressSignals = false;
    m_gutter->update();
    viewport()->update();
}

void NotesTextEdit::keyPressEvent(QKeyEvent* event)
{
    // Handle >> note-link popup navigation first.
    if (m_linkPopupActive && m_linkPopup->isVisible())
    {
        if (event->key() == Qt::Key_Escape)
        {
            hideLinkPopup();
            return;
        }
        if (event->key() == Qt::Key_Down)
        {
            const int row = qMin(m_linkPopup->count() - 1, m_linkPopup->currentRow() + 1);
            m_linkPopup->setCurrentRow(row);
            return;
        }
        if (event->key() == Qt::Key_Up)
        {
            const int row = qMax(0, m_linkPopup->currentRow() - 1);
            m_linkPopup->setCurrentRow(row);
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        {
            acceptLinkPopupItem();
            return;
        }
    }

    // Accept Math suggestion on Tab.
    if (event->key() == Qt::Key_Tab && !m_pendingMathResult.isEmpty())
    {
        insertMathSuggestion();
        return;
    }

    // Table navigation with Tab / Shift+Tab.
    if ((event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab) && textCursor().currentTable() != nullptr)
    {
        moveTableCell(event->key() == Qt::Key_Tab);
        return;
    }

    // List indentation with Tab / Shift+Tab.
    if (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab)
    {
        const auto lk =
            static_cast<NotesFormat::ListKind>(textCursor().blockFormat().intProperty(NotesFormat::PropListKind));
        if (lk != NotesFormat::ListKind::None)
        {
            if (event->key() == Qt::Key_Tab)
            {
                indentList();
            }
            else
            {
                outdentList();
            }
            return;
        }
    }

    // Enter handling for headings & lists.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !isReadOnly())
    {
        dismissMathSuggestion();
        QTextCursor c = textCursor();
        const QTextBlockFormat bf = c.blockFormat();
        const auto style = static_cast<NotesFormat::ParagraphStyle>(bf.intProperty(NotesFormat::PropParagraphStyle));
        const auto lk = static_cast<NotesFormat::ListKind>(bf.intProperty(NotesFormat::PropListKind));
        const int indent = bf.intProperty(NotesFormat::PropListIndent);
        const NotesFormat::FormatTheme ft = buildFormatTheme();

        if (lk != NotesFormat::ListKind::None)
        {
            if (c.block().text().trimmed().isEmpty())
            {
                // Exit list to Body on blank item.
                c.beginEditBlock();
                c.setBlockFormat(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, 0,
                                                                      NotesFormat::ListKind::None, false, ft));
                c.setBlockCharFormat(NotesFormat::charFormatForParagraph(NotesFormat::ParagraphStyle::Body, ft));
                c.endEditBlock();
                setTextCursor(c);
                m_gutter->update();
                return;
            }
            c.beginEditBlock();
            c.insertBlock(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, indent, lk, false, ft),
                          NotesFormat::charFormatForParagraph(NotesFormat::ParagraphStyle::Body, ft));
            c.endEditBlock();
            setTextCursor(c);
            m_gutter->update();
            return;
        }

        if (NotesFormat::headingLevelForStyle(style) > 0 && c.atBlockEnd())
        {
            c.beginEditBlock();
            c.insertBlock(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, 0,
                                                               NotesFormat::ListKind::None, false, ft),
                          NotesFormat::charFormatForParagraph(NotesFormat::ParagraphStyle::Body, ft));
            c.endEditBlock();
            setTextCursor(c);
            m_gutter->update();
            return;
        }
    }

    QTextEdit::keyPressEvent(event);

    if (isReadOnly())
    {
        return;
    }

    // Inline Math Notes trigger on `=`
    if (event->text() == QLatin1String("=") && m_mathMode != QLatin1String("off"))
    {
        handleEqualsTyped();
        return;
    }
    if (!m_pendingMathResult.isEmpty() && !event->text().isEmpty())
    {
        dismissMathSuggestion();
    }

    // `>>` note-link autocomplete
    if (m_linkPopupActive)
    {
        updateLinkPopupFilter();
    }
    else if (event->text() == QLatin1String(">"))
    {
        checkLinkAutocompleteTrigger();
    }
}

void NotesTextEdit::handleEqualsTyped()
{
    QTextCursor c = textCursor();
    const QTextBlock block = c.block();
    const int col = c.positionInBlock();
    if (col <= 1)
    {
        return;
    }
    const QString lineBeforeEq = block.text().left(col - 1);
    QStringList priorLines;
    for (QTextBlock b = document()->begin(); b.isValid() && b != block; b = b.next())
    {
        priorLines.append(b.text());
    }

    const NotesMath::EvalResult res = NotesMath::evaluateLineBeforeEquals(lineBeforeEq, priorLines);
    if (!res.ok || res.formatted.isEmpty())
    {
        return;
    }

    if (m_mathMode == QLatin1String("insert"))
    {
        const NotesFormat::FormatTheme ft = buildFormatTheme();
        m_suppressSignals = true;
        QTextCursor ins(c);
        ins.beginEditBlock();
        QTextCharFormat resFmt;
        resFmt.setForeground(ft.goldAccent);
        resFmt.setFontItalic(true);
        resFmt.setProperty(NotesFormat::PropMathResult, true);
        ins.insertText(QStringLiteral(" ") + res.formatted, resFmt);
        ins.endEditBlock();
        setTextCursor(ins);
        m_suppressSignals = false;
        emitEdited();
    }
    else if (m_mathMode == QLatin1String("suggest"))
    {
        m_pendingMathResult = res.formatted;
        emit mathSuggestionReady(res.formatted);
    }
}

void NotesTextEdit::insertMathSuggestion()
{
    if (m_pendingMathResult.isEmpty() || isReadOnly())
    {
        return;
    }
    const QString result = m_pendingMathResult;
    dismissMathSuggestion();
    const NotesFormat::FormatTheme ft = buildFormatTheme();
    m_suppressSignals = true;
    QTextCursor c = textCursor();
    c.beginEditBlock();
    QTextCharFormat resFmt;
    resFmt.setForeground(ft.goldAccent);
    resFmt.setFontItalic(true);
    resFmt.setProperty(NotesFormat::PropMathResult, true);
    c.insertText(QStringLiteral(" ") + result, resFmt);
    c.endEditBlock();
    setTextCursor(c);
    m_suppressSignals = false;
    emitEdited();
}

void NotesTextEdit::dismissMathSuggestion()
{
    if (!m_pendingMathResult.isEmpty())
    {
        m_pendingMathResult.clear();
        emit mathSuggestionCleared();
    }
}

void NotesTextEdit::checkLinkAutocompleteTrigger()
{
    if (m_linkCandidates.isEmpty())
    {
        return;
    }
    const QTextCursor c = textCursor();
    const int col = c.positionInBlock();
    if (col < 2)
    {
        return;
    }
    const QString text = c.block().text();
    if (text.mid(col - 2, 2) == QLatin1String(">>"))
    {
        m_linkPopupActive = true;
        m_linkTriggerPos = c.position() - 2;
        updateLinkPopupFilter();
    }
}

void NotesTextEdit::updateLinkPopupFilter()
{
    if (!m_linkPopupActive)
    {
        return;
    }
    const int curPos = textCursor().position();
    if (curPos < m_linkTriggerPos + 2)
    {
        hideLinkPopup();
        return;
    }
    QTextCursor grab(document());
    grab.setPosition(m_linkTriggerPos + 2);
    grab.setPosition(curPos, QTextCursor::KeepAnchor);
    const QString query = grab.selectedText().trimmed().toLower();
    if (query.contains(QLatin1Char('\n')))
    {
        hideLinkPopup();
        return;
    }

    m_linkPopup->clear();
    for (const NoteLinkCandidate& cand : m_linkCandidates)
    {
        if (query.isEmpty() || cand.title.toLower().contains(query) || cand.folder.toLower().contains(query))
        {
            const QString label =
                cand.folder.isEmpty() ? cand.title : QStringLiteral("%1  (%2)").arg(cand.title, cand.folder);
            auto* item = new QListWidgetItem(label, m_linkPopup);
            item->setData(Qt::UserRole, cand.title);
            item->setData(Qt::UserRole + 1, cand.key);
        }
    }
    if (m_linkPopup->count() == 0)
    {
        hideLinkPopup();
        return;
    }
    m_linkPopup->setCurrentRow(0);
    const QRect cr = cursorRect();
    const QPoint gp = viewport()->mapToGlobal(QPoint(cr.left(), cr.bottom() + 4));
    m_linkPopup->resize(260, qMin(200, m_linkPopup->count() * 28 + 8));
    m_linkPopup->move(gp);
    m_linkPopup->show();
}

void NotesTextEdit::acceptLinkPopupItem()
{
    if (!m_linkPopupActive || !m_linkPopup->currentItem())
    {
        hideLinkPopup();
        return;
    }
    const QString title = m_linkPopup->currentItem()->data(Qt::UserRole).toString();
    const QString key = m_linkPopup->currentItem()->data(Qt::UserRole + 1).toString();
    const int triggerPos = m_linkTriggerPos;
    const int curPos = textCursor().position();
    hideLinkPopup();

    const NotesFormat::FormatTheme ft = buildFormatTheme();
    m_suppressSignals = true;
    QTextCursor c(document());
    c.beginEditBlock();
    c.setPosition(triggerPos);
    c.setPosition(curPos, QTextCursor::KeepAnchor);
    c.removeSelectedText();

    QTextCharFormat linkFmt;
    linkFmt.setAnchor(true);
    linkFmt.setAnchorHref(QStringLiteral("mavernix-note://") + QString::fromUtf8(QUrl::toPercentEncoding(key)));
    linkFmt.setProperty(NotesFormat::PropNoteLinkTarget, key);
    linkFmt.setForeground(ft.goldAccent);
    linkFmt.setFontUnderline(true);
    c.insertText(title, linkFmt);

    QTextCharFormat resetFmt = NotesFormat::charFormatForParagraph(NotesFormat::ParagraphStyle::Body, ft);
    c.insertText(QStringLiteral(" "), resetFmt);
    c.endEditBlock();
    setTextCursor(c);
    m_suppressSignals = false;
    emitEdited();
}

void NotesTextEdit::hideLinkPopup()
{
    m_linkPopupActive = false;
    m_linkTriggerPos = -1;
    if (m_linkPopup)
    {
        m_linkPopup->hide();
    }
}

void NotesTextEdit::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_mousePressPos = event->pos();
        m_pressedAnchor = anchorAt(event->pos());
    }
    QTextEdit::mousePressEvent(event);
}

void NotesTextEdit::mouseMoveEvent(QMouseEvent* event)
{
    const QString anchor = anchorAt(event->pos());
    viewport()->setCursor(anchor.isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
    QTextEdit::mouseMoveEvent(event);
}

void NotesTextEdit::mouseReleaseEvent(QMouseEvent* event)
{
    QTextEdit::mouseReleaseEvent(event);
    if (event->button() == Qt::LeftButton && !m_pressedAnchor.isEmpty() &&
        (event->pos() - m_mousePressPos).manhattanLength() < 5 && !textCursor().hasSelection())
    {
        const QString href = m_pressedAnchor;
        m_pressedAnchor.clear();
        if (href.startsWith(QLatin1String("mavernix-note://")))
        {
            const QString target = QUrl::fromPercentEncoding(href.mid(16).toUtf8());
            emit noteLinkClicked(target);
        }
        else if (href.startsWith(QLatin1String(".attachments/")))
        {
            emit attachmentLinkClicked(href);
        }
        else
        {
            const QUrl url(href);
            if (isSafeHttpUrl(url))
            {
                QDesktopServices::openUrl(url);
            }
            else if (url.scheme().compare(QLatin1String("mailto"), Qt::CaseInsensitive) == 0)
            {
                const QUrl safe = buildSafeMailtoUrl(url.path());
                if (safe.isValid())
                {
                    QDesktopServices::openUrl(safe);
                }
            }
        }
        return;
    }
    m_pressedAnchor.clear();
}

void NotesTextEdit::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        QTextCursor c = cursorForPosition(event->pos());
        if (!c.isNull())
        {
            const QTextCharFormat cf = c.charFormat();
            if (cf.isImageFormat())
            {
                const QString rel = cf.property(NotesFormat::PropImageRelPath).toString();
                if (!rel.isEmpty())
                {
                    emit imageDoubleClicked(rel);
                    return;
                }
            }
            // Also check character right before cursor when clicking right edge of image.
            if (c.position() > 0)
            {
                c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, 1);
                const QTextCharFormat pcf = c.charFormat();
                if (pcf.isImageFormat())
                {
                    const QString rel = pcf.property(NotesFormat::PropImageRelPath).toString();
                    if (!rel.isEmpty())
                    {
                        emit imageDoubleClicked(rel);
                        return;
                    }
                }
            }
        }
    }
    QTextEdit::mouseDoubleClickEvent(event);
}

bool NotesTextEdit::canInsertFromMimeData(const QMimeData* source) const
{
    if (!isReadOnly() && (source->hasImage() || source->hasUrls()))
    {
        return true;
    }
    return QTextEdit::canInsertFromMimeData(source);
}

void NotesTextEdit::insertFromMimeData(const QMimeData* source)
{
    if (!isReadOnly())
    {
        if (source->hasImage())
        {
            const QImage img = qvariant_cast<QImage>(source->imageData());
            if (!img.isNull())
            {
                emit imagePasted(img);
                return;
            }
        }
        if (source->hasUrls())
        {
            QList<QUrl> localUrls;
            for (const QUrl& u : source->urls())
            {
                if (u.isLocalFile())
                {
                    localUrls.append(u);
                }
            }
            if (!localUrls.isEmpty())
            {
                emit filesDropped(localUrls);
                return;
            }
        }
    }
    QTextEdit::insertFromMimeData(source);
}

void NotesTextEdit::insertAttachmentMarkdown(const QString& mdSnippet, const QString& rootDir)
{
    if (isReadOnly() || mdSnippet.isEmpty())
    {
        return;
    }
    const QString existing = toMarkdown();
    const QString updated = existing.isEmpty() ? mdSnippet : (existing + QLatin1Char('\n') + mdSnippet);
    loadMarkdown(updated, rootDir);
    moveCursor(QTextCursor::End);
    emitEdited();
}

void NotesTextEdit::contextMenuEvent(QContextMenuEvent* event)
{
    QMenu* menu = createStandardContextMenu();
    if (!menu)
    {
        return;
    }
    menu->setStyleSheet(finderMenuStylesheet(m_theme));

    if (!isReadOnly())
    {
        menu->addSeparator();
        QMenu* fmtMenu = menu->addMenu(QStringLiteral("Format"));
        fmtMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        fmtMenu->addAction(QStringLiteral("Title"), this, [this]() { setParagraphStyle(NotesFormat::ParagraphStyle::Title); });
        fmtMenu->addAction(QStringLiteral("Heading"), this, [this]() { setParagraphStyle(NotesFormat::ParagraphStyle::Heading); });
        fmtMenu->addAction(QStringLiteral("Subheading"), this, [this]() { setParagraphStyle(NotesFormat::ParagraphStyle::Subheading); });
        fmtMenu->addAction(QStringLiteral("Body"), this, [this]() { setParagraphStyle(NotesFormat::ParagraphStyle::Body); });
        fmtMenu->addAction(QStringLiteral("Monostyled"), this, [this]() { setParagraphStyle(NotesFormat::ParagraphStyle::Monostyled); });
        fmtMenu->addAction(QStringLiteral("Block Quote"), this, [this]() { setParagraphStyle(NotesFormat::ParagraphStyle::Quote); });
        fmtMenu->addSeparator();
        QMenu* hlMenu = fmtMenu->addMenu(QStringLiteral("Highlight"));
        hlMenu->setStyleSheet(finderMenuStylesheet(m_theme));
        hlMenu->addAction(QStringLiteral("None"), this, [this]() { applyHighlight(QString()); });
        hlMenu->addAction(QStringLiteral("Purple"), this, [this]() { applyHighlight(QStringLiteral("purple")); });
        hlMenu->addAction(QStringLiteral("Pink"), this, [this]() { applyHighlight(QStringLiteral("pink")); });
        hlMenu->addAction(QStringLiteral("Orange"), this, [this]() { applyHighlight(QStringLiteral("orange")); });
        hlMenu->addAction(QStringLiteral("Mint"), this, [this]() { applyHighlight(QStringLiteral("mint")); });
        hlMenu->addAction(QStringLiteral("Blue"), this, [this]() { applyHighlight(QStringLiteral("blue")); });
        fmtMenu->addSeparator();
        fmtMenu->addAction(QStringLiteral("Bulleted List"), this, [this]() { toggleListStyle(NotesFormat::ListKind::Bullet); });
        fmtMenu->addAction(QStringLiteral("Dashed List"), this, [this]() { toggleListStyle(NotesFormat::ListKind::Dashed); });
        fmtMenu->addAction(QStringLiteral("Numbered List"), this, [this]() { toggleListStyle(NotesFormat::ListKind::Numbered); });
        fmtMenu->addAction(QStringLiteral("Checklist"), this, [this]() { toggleListStyle(NotesFormat::ListKind::Checklist); });
        fmtMenu->addSeparator();
        fmtMenu->addAction(QStringLiteral("Insert Divider"), this, &NotesTextEdit::insertDivider);

        if (isInTable())
        {
            QMenu* tblMenu = menu->addMenu(QStringLiteral("Table"));
            tblMenu->setStyleSheet(finderMenuStylesheet(m_theme));
            tblMenu->addAction(QStringLiteral("Add Row Above"), this, [this]() { addTableRow(false); });
            tblMenu->addAction(QStringLiteral("Add Row Below"), this, [this]() { addTableRow(true); });
            tblMenu->addAction(QStringLiteral("Add Column Left"), this, [this]() { addTableColumn(false); });
            tblMenu->addAction(QStringLiteral("Add Column Right"), this, [this]() { addTableColumn(true); });
            tblMenu->addSeparator();
            tblMenu->addAction(QStringLiteral("Delete Row"), this, &NotesTextEdit::deleteTableRow);
            tblMenu->addAction(QStringLiteral("Delete Column"), this, &NotesTextEdit::deleteTableColumn);
            tblMenu->addAction(QStringLiteral("Delete Table"), this, &NotesTextEdit::deleteTable);
        }
    }

    if (isOnHeading())
    {
        menu->addSeparator();
        const int bn = textCursor().blockNumber();
        const bool collapsed = textCursor().blockFormat().boolProperty(NotesFormat::PropCollapsed);
        menu->addAction(collapsed ? QStringLiteral("Expand Section") : QStringLiteral("Collapse Section"), this,
                        [this, bn]() { toggleHeadingCollapse(bn); });
    }

    menu->exec(event->globalPos());
    delete menu;
}

void NotesTextEdit::emitEdited()
{
    emit documentEdited();
}

void NotesTextEdit::setParagraphStyle(NotesFormat::ParagraphStyle style)
{
    if (isReadOnly())
    {
        return;
    }
    const NotesFormat::FormatTheme ft = buildFormatTheme();
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.setBlockFormat(NotesFormat::blockFormatForParagraph(style, 0, NotesFormat::ListKind::None, false, ft));
    const QTextCharFormat cf = NotesFormat::charFormatForParagraph(style, ft);
    c.setBlockCharFormat(cf);
    c.movePosition(QTextCursor::StartOfBlock);
    c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    c.mergeCharFormat(cf);
    c.endEditBlock();
    setTextCursor(c);
    m_gutter->update();
    viewport()->update();
    emitEdited();
}

void NotesTextEdit::applySelectionOrWordFormat(std::function<void(QTextCharFormat&)> fn)
{
    if (isReadOnly())
    {
        return;
    }
    QTextCursor c = textCursor();
    QTextCharFormat fmt = c.charFormat();
    fn(fmt);
    if (!c.hasSelection())
    {
        c.select(QTextCursor::WordUnderCursor);
    }
    if (c.hasSelection())
    {
        c.mergeCharFormat(fmt);
    }
    mergeCurrentCharFormat(fmt);
    emitEdited();
}

void NotesTextEdit::toggleBold()
{
    const bool makeBold = textCursor().charFormat().fontWeight() < QFont::Bold;
    applySelectionOrWordFormat([makeBold](QTextCharFormat& f) { f.setFontWeight(makeBold ? QFont::Bold : QFont::Normal); });
}

void NotesTextEdit::toggleItalic()
{
    const bool makeItalic = !textCursor().charFormat().fontItalic();
    applySelectionOrWordFormat([makeItalic](QTextCharFormat& f) { f.setFontItalic(makeItalic); });
}

void NotesTextEdit::toggleUnderline()
{
    const bool makeUnderline = !textCursor().charFormat().fontUnderline();
    applySelectionOrWordFormat([makeUnderline](QTextCharFormat& f) { f.setFontUnderline(makeUnderline); });
}

void NotesTextEdit::toggleStrikethrough()
{
    const bool makeStrike = !textCursor().charFormat().fontStrikeOut();
    applySelectionOrWordFormat([makeStrike](QTextCharFormat& f) { f.setFontStrikeOut(makeStrike); });
}

void NotesTextEdit::applyHighlight(const QString& colorName)
{
    const bool dark = m_theme.dark;
    applySelectionOrWordFormat([colorName, dark](QTextCharFormat& f) {
        if (colorName.isEmpty())
        {
            f.clearProperty(NotesFormat::PropHighlightColor);
            f.clearBackground();
        }
        else
        {
            f.setProperty(NotesFormat::PropHighlightColor, colorName);
            f.setBackground(NotesFormat::highlightBgColor(colorName, dark));
        }
    });
}

void NotesTextEdit::insertDivider()
{
    if (isReadOnly())
    {
        return;
    }
    const NotesFormat::FormatTheme ft = buildFormatTheme();
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::EndOfBlock);
    c.insertBlock(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Divider, 0,
                                                       NotesFormat::ListKind::None, false, ft),
                  NotesFormat::charFormatForParagraph(NotesFormat::ParagraphStyle::Divider, ft));
    c.insertBlock(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, 0,
                                                       NotesFormat::ListKind::None, false, ft),
                  NotesFormat::charFormatForParagraph(NotesFormat::ParagraphStyle::Body, ft));
    c.endEditBlock();
    setTextCursor(c);
    viewport()->update();
    emitEdited();
}

void NotesTextEdit::toggleListStyle(NotesFormat::ListKind kind)
{
    if (isReadOnly())
    {
        return;
    }
    const NotesFormat::FormatTheme ft = buildFormatTheme();
    QTextCursor c = textCursor();
    const int startPos = c.selectionStart();
    const int endPos = c.selectionEnd();
    QTextBlock b = document()->findBlock(startPos);
    const QTextBlock last = document()->findBlock(endPos);

    const auto curKind = static_cast<NotesFormat::ListKind>(b.blockFormat().intProperty(NotesFormat::PropListKind));
    const auto targetKind = (curKind == kind) ? NotesFormat::ListKind::None : kind;

    c.beginEditBlock();
    while (b.isValid())
    {
        QTextCursor bc(b);
        const int indent = b.blockFormat().intProperty(NotesFormat::PropListIndent);
        bc.setBlockFormat(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, indent, targetKind,
                                                               false, ft));
        if (b == last)
        {
            break;
        }
        b = b.next();
    }
    c.endEditBlock();
    m_gutter->update();
    viewport()->update();
    emitEdited();
}

void NotesTextEdit::indentList()
{
    if (isReadOnly())
    {
        return;
    }
    QTextCursor c = textCursor();
    const QTextBlockFormat bf = c.blockFormat();
    const auto lk = static_cast<NotesFormat::ListKind>(bf.intProperty(NotesFormat::PropListKind));
    if (lk == NotesFormat::ListKind::None)
    {
        return;
    }
    const int newIndent = qMin(4, bf.intProperty(NotesFormat::PropListIndent) + 1);
    c.setBlockFormat(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, newIndent, lk,
                                                          bf.boolProperty(NotesFormat::PropChecked), buildFormatTheme()));
    setTextCursor(c);
    m_gutter->update();
    emitEdited();
}

void NotesTextEdit::outdentList()
{
    if (isReadOnly())
    {
        return;
    }
    QTextCursor c = textCursor();
    const QTextBlockFormat bf = c.blockFormat();
    const auto lk = static_cast<NotesFormat::ListKind>(bf.intProperty(NotesFormat::PropListKind));
    if (lk == NotesFormat::ListKind::None)
    {
        return;
    }
    const int newIndent = qMax(0, bf.intProperty(NotesFormat::PropListIndent) - 1);
    c.setBlockFormat(NotesFormat::blockFormatForParagraph(NotesFormat::ParagraphStyle::Body, newIndent, lk,
                                                          bf.boolProperty(NotesFormat::PropChecked), buildFormatTheme()));
    setTextCursor(c);
    m_gutter->update();
    emitEdited();
}

void NotesTextEdit::insertTable(int rows, int cols)
{
    if (isReadOnly() || rows < 1 || cols < 1)
    {
        return;
    }
    const NotesFormat::FormatTheme ft = buildFormatTheme();
    QTextTableFormat tblFmt;
    tblFmt.setBorder(1.0);
    tblFmt.setBorderBrush(ft.tableBorder);
    tblFmt.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    tblFmt.setCellPadding(6.0);
    tblFmt.setCellSpacing(0.0);
    tblFmt.setTopMargin(8.0);
    tblFmt.setBottomMargin(8.0);
    tblFmt.setWidth(QTextLength(QTextLength::PercentageLength, 96));

    QTextCursor c = textCursor();
    c.beginEditBlock();
    QTextTable* table = c.insertTable(rows, cols, tblFmt);
    for (int col = 0; col < cols; ++col)
    {
        QTextTableCell header = table->cellAt(0, col);
        QTextCharFormat hf = header.format();
        hf.setBackground(ft.tableHeaderBg);
        header.setFormat(hf);
    }
    c.endEditBlock();
    setTextCursor(table->cellAt(0, 0).firstCursorPosition());
    emitEdited();
}

void NotesTextEdit::moveTableCell(bool forward)
{
    QTextCursor c = textCursor();
    QTextTable* table = c.currentTable();
    if (!table)
    {
        return;
    }
    const QTextTableCell cell = table->cellAt(c);
    int r = cell.row();
    int col = cell.column();
    if (forward)
    {
        if (col + 1 < table->columns())
        {
            col += 1;
        }
        else if (r + 1 < table->rows())
        {
            r += 1;
            col = 0;
        }
        else
        {
            table->appendRows(1);
            r += 1;
            col = 0;
        }
    }
    else
    {
        if (col > 0)
        {
            col -= 1;
        }
        else if (r > 0)
        {
            r -= 1;
            col = table->columns() - 1;
        }
    }
    setTextCursor(table->cellAt(r, col).firstCursorPosition());
}

void NotesTextEdit::addTableRow(bool below)
{
    QTextTable* table = textCursor().currentTable();
    if (!table || isReadOnly())
    {
        return;
    }
    const int row = table->cellAt(textCursor()).row();
    table->insertRows(below ? (row + 1) : row, 1);
    emitEdited();
}

void NotesTextEdit::addTableColumn(bool right)
{
    QTextTable* table = textCursor().currentTable();
    if (!table || isReadOnly())
    {
        return;
    }
    const int col = table->cellAt(textCursor()).column();
    table->insertColumns(right ? (col + 1) : col, 1);
    emitEdited();
}

void NotesTextEdit::deleteTableRow()
{
    QTextTable* table = textCursor().currentTable();
    if (!table || isReadOnly())
    {
        return;
    }
    if (table->rows() <= 1)
    {
        deleteTable();
        return;
    }
    table->removeRows(table->cellAt(textCursor()).row(), 1);
    emitEdited();
}

void NotesTextEdit::deleteTableColumn()
{
    QTextTable* table = textCursor().currentTable();
    if (!table || isReadOnly())
    {
        return;
    }
    if (table->columns() <= 1)
    {
        deleteTable();
        return;
    }
    table->removeColumns(table->cellAt(textCursor()).column(), 1);
    emitEdited();
}

void NotesTextEdit::deleteTable()
{
    QTextTable* table = textCursor().currentTable();
    if (!table || isReadOnly())
    {
        return;
    }
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.setPosition(table->firstPosition() - 1);
    c.setPosition(table->lastPosition() + 1, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    c.endEditBlock();
    setTextCursor(c);
    emitEdited();
}
