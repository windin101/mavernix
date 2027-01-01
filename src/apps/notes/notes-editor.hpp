// Rich WYSIWYG Markdown editor for mavernix-notes with left-gutter checklists,
// collapsible heading sections, inline tables, >> note-link autocomplete, and
// offline inline Math Notes (=).

#pragma once

#include <QList>
#include <QString>
#include <QTextEdit>

#include "finder-theme.hpp"
#include "notes-format.hpp"

class QListWidget;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;
class QWidget;

struct NoteLinkCandidate
{
    QString title;
    QString key;
    QString folder;
};

class NotesTextEdit : public QTextEdit
{
    Q_OBJECT

  public:
    explicit NotesTextEdit(QWidget* parent = nullptr);

    void loadMarkdown(const QString& markdown, const QString& rootDir = QString());
    QString toMarkdown() const;
    void applyTheme(const FinderThemeSpec& spec, int baseFontPt);
    void setAutoSortCheckedItems(bool enabled);
    void setMathNotesMode(const QString& mode);
    void setNoteLinkCandidates(const QList<NoteLinkCandidate>& candidates);
    void setReadOnlyMode(bool readOnly);
    bool isInTable() const;
    bool isOnHeading() const;

    // Formatting API
    void setParagraphStyle(NotesFormat::ParagraphStyle style);
    void toggleBold();
    void toggleItalic();
    void toggleUnderline();
    void toggleStrikethrough();
    void applyHighlight(const QString& colorName);
    void insertDivider();
    void toggleListStyle(NotesFormat::ListKind kind);
    void indentList();
    void outdentList();
    void insertTable(int rows, int cols);
    void addTableRow(bool below);
    void addTableColumn(bool right);
    void deleteTableRow();
    void deleteTableColumn();
    void deleteTable();
    void expandAllSections();
    void collapseAllSections();
    void insertMathSuggestion();
    void dismissMathSuggestion();
    void insertAttachmentMarkdown(const QString& mdSnippet, const QString& rootDir);

  signals:
    void documentEdited();
    void noteLinkClicked(const QString& target);
    void mathSuggestionReady(const QString& formattedResult);
    void mathSuggestionCleared();
    void imagePasted(const QImage& image);
    void filesDropped(const QList<QUrl>& urls);
    void imageDoubleClicked(const QString& relPath);
    void attachmentLinkClicked(const QString& relPath);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool canInsertFromMimeData(const QMimeData* source) const override;
    void insertFromMimeData(const QMimeData* source) override;

  private:
    friend class NotesEditorGutter;

    void paintGutter(QPaintEvent* event);
    void handleGutterClick(const QPoint& pos);
    void toggleChecklistBlock(int blockNumber);
    void toggleHeadingCollapse(int blockNumber);
    void applyCollapsedVisibilityFrom(int blockNumber);
    void updateGutterGeometry();
    void handleEqualsTyped();
    void checkLinkAutocompleteTrigger();
    void updateLinkPopupFilter();
    void acceptLinkPopupItem();
    void hideLinkPopup();
    void emitEdited();
    NotesFormat::FormatTheme buildFormatTheme() const;
    int blockNumberAtY(int viewportY) const;
    QRectF blockViewportRect(const QTextBlock& block) const;
    void applySelectionOrWordFormat(std::function<void(QTextCharFormat&)> fn);
    void moveTableCell(bool forward);
    int numberIndexForBlock(const QTextBlock& block) const;

    QWidget* m_gutter = nullptr;
    QListWidget* m_linkPopup = nullptr;
    FinderThemeSpec m_theme;
    int m_baseFontPt = 14;
    bool m_autoSortChecked = true;
    QString m_mathMode = QStringLiteral("insert");
    QString m_pendingMathResult;
    bool m_suppressSignals = false;
    bool m_loading = false;

    bool m_linkPopupActive = false;
    int m_linkTriggerPos = -1;
    QList<NoteLinkCandidate> m_linkCandidates;

    QPoint m_mousePressPos;
    QString m_pressedAnchor;
};
