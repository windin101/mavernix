#pragma once

#include <QDialog>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

#include "finder-theme.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;

// --- Undo / Redo Stack --------------------------------------------------------
enum class FinderUndoKind
{
    Rename,
    BatchRename,
    Move,
    NewFolder,
    Trash,
};

struct FinderUndoEntry
{
    FinderUndoKind kind = FinderUndoKind::Rename;
    QString description;
    QVector<QPair<QString, QString>> pathPairs; // (old/src, new/dst or trashedPath)
};

class FinderUndoStack
{
  public:
    static constexpr int kMaxDepth = 30;

    void push(FinderUndoEntry entry);
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString undoLabel() const;
    QString redoLabel() const;

    bool applyUndo(QString* errorOut = nullptr, QStringList* touchedPathsOut = nullptr);
    bool applyRedo(QString* errorOut = nullptr, QStringList* touchedPathsOut = nullptr);
    void clear();

  private:
    QVector<FinderUndoEntry> m_undo;
    QVector<FinderUndoEntry> m_redo;
};

// --- Batch Rename Engine ------------------------------------------------------
enum class BatchRenameMode
{
    ReplaceText = 0,
    AddText = 1,
    Format = 2,
};

enum class BatchFormatKind
{
    NameAndIndex = 0,
    NameAndCounter = 1,
    NameAndDate = 2,
};

struct BatchRenameSpec
{
    BatchRenameMode mode = BatchRenameMode::ReplaceText;

    // ReplaceText
    QString findText;
    QString replaceText;
    bool caseSensitive = false;

    // AddText
    QString addText;
    bool addBeforeName = false;

    // Format
    BatchFormatKind formatKind = BatchFormatKind::NameAndIndex;
    QString customFormat;
    bool formatBeforeName = false;
    int startNumber = 1;
};

struct BatchRenameResult
{
    QVector<QPair<QString, QString>> plan; // (oldFullPath, newFileName)
    QString error;
    bool ok = false;
};

BatchRenameResult computeBatchRenamePlan(const QStringList& paths,
                                         const BatchRenameSpec& spec,
                                         const QString& dateOverride = QString());

class FinderBatchRenameDialog : public QDialog
{
    Q_OBJECT

  public:
    FinderBatchRenameDialog(const QStringList& paths,
                            const FinderThemeSpec& spec,
                            QWidget* parent = nullptr);

    QVector<QPair<QString, QString>> acceptedPlan() const { return m_plan; }

  private:
    void updatePreview();
    BatchRenameSpec currentSpec() const;

    QStringList m_paths;
    QVector<QPair<QString, QString>> m_plan;

    QComboBox* m_modeCombo = nullptr;
    QStackedWidget* m_stack = nullptr;

    // ReplaceText
    QLineEdit* m_findEdit = nullptr;
    QLineEdit* m_replaceEdit = nullptr;
    QCheckBox* m_caseCheck = nullptr;

    // AddText
    QLineEdit* m_addEdit = nullptr;
    QComboBox* m_addWhereCombo = nullptr;

    // Format
    QComboBox* m_formatKindCombo = nullptr;
    QComboBox* m_formatWhereCombo = nullptr;
    QLineEdit* m_customFormatEdit = nullptr;
    QSpinBox* m_startNumSpin = nullptr;

    QLabel* m_exampleLabel = nullptr;
    QLabel* m_errorLabel = nullptr;
    QPushButton* m_applyBtn = nullptr;
};
