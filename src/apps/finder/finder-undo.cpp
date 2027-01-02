#include "finder-undo.hpp"
#include "finder-ops.hpp"
#include "finder-tags.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace
{

void splitBaseAndExtension(const QString& fileName, bool isDir, QString& baseOut, QString& extOut)
{
    if (isDir)
    {
        baseOut = fileName;
        extOut.clear();
        return;
    }
    const int dot = fileName.lastIndexOf(QLatin1Char('.'));
    if (dot > 0 && dot + 1 < fileName.size())
    {
        baseOut = fileName.left(dot);
        extOut = fileName.mid(dot);
    }
    else
    {
        baseOut = fileName;
        extOut.clear();
    }
}

bool isValidNewName(const QString& name, QString* errOut)
{
    if (name.isEmpty())
    {
        if (errOut) *errOut = QStringLiteral("Resulting file name cannot be empty.");
        return false;
    }
    if (name == QLatin1String(".") || name == QLatin1String(".."))
    {
        if (errOut) *errOut = QStringLiteral("“%1” is not a valid file name.").arg(name);
        return false;
    }
    if (name.contains(QLatin1Char('/')) || name.contains(QChar(0)))
    {
        if (errOut) *errOut = QStringLiteral("File names cannot contain “/”.");
        return false;
    }
    return true;
}

QString findTrashedPathForOriginal(const QString& originalPath)
{
    const QString cleanedOrig = QDir::cleanPath(originalPath);
    QDir infoDir(trashInfoDir());
    const QFileInfoList infos = infoDir.entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files);
    QString bestPath;
    QDateTime bestTime;
    for (const QFileInfo& fi : infos)
    {
        QString orig;
        QDateTime delTime;
        if (!parseTrashInfoFile(fi.absoluteFilePath(), &orig, &delTime))
        {
            continue;
        }
        if (QDir::cleanPath(orig) != cleanedOrig)
        {
            continue;
        }
        const QString base = fi.fileName().chopped(10); // strip ".trashinfo"
        const QString trashedFile = QDir(trashFilesDir()).filePath(base);
        if (!pathExistsNoFollow(trashedFile))
        {
            continue;
        }
        if (bestPath.isEmpty() || (delTime.isValid() && (!bestTime.isValid() || delTime > bestTime)))
        {
            bestPath = trashedFile;
            bestTime = delTime;
        }
    }
    return bestPath;
}

bool executeEntry(FinderUndoEntry& entry, bool isUndo, QString* errorOut, QStringList* touchedPathsOut)
{
    auto touch = [touchedPathsOut](const QString& p) {
        if (touchedPathsOut && !p.isEmpty()) touchedPathsOut->append(p);
    };

    switch (entry.kind)
    {
      case FinderUndoKind::Rename:
      case FinderUndoKind::BatchRename:
      {
          const int count = entry.pathPairs.size();
          if (count == 0) return false;
          for (int step = 0; step < count; ++step)
          {
              const int idx = isUndo ? (count - 1 - step) : step;
              const auto& pair = entry.pathPairs[idx];
              const QString src = isUndo ? pair.second : pair.first;
              const QString dst = isUndo ? pair.first : pair.second;
              const QString dstName = QFileInfo(dst).fileName();
              QString outPath;
              if (!renameEntrySafe(src, dstName, &outPath, errorOut))
              {
                  return false;
              }
              updateTagPathOnRename(finderTagsJsonPath(), src, outPath);
              touch(src);
              touch(outPath);
          }
          return true;
      }

      case FinderUndoKind::Move:
      {
          const int count = entry.pathPairs.size();
          if (count == 0) return false;
          for (int step = 0; step < count; ++step)
          {
              const int idx = isUndo ? (count - 1 - step) : step;
              const auto& pair = entry.pathPairs[idx];
              const QString src = isUndo ? pair.second : pair.first;
              const QString dst = isUndo ? pair.first : pair.second;
              if (!moveEntrySafe(src, dst, nullptr, {}, errorOut))
              {
                  return false;
              }
              updateTagPathOnRename(finderTagsJsonPath(), src, dst);
              touch(src);
              touch(dst);
          }
          return true;
      }

      case FinderUndoKind::NewFolder:
      {
          if (entry.pathPairs.isEmpty()) return false;
          auto& pair = entry.pathPairs[0];
          if (isUndo)
          {
              if (!moveToTrashSafe(pair.first, nullptr, {}, errorOut))
              {
                  return false;
              }
              pair.second = findTrashedPathForOriginal(pair.first);
              touch(pair.first);
              return true;
          }
          const QString trashed = !pair.second.isEmpty() && pathExistsNoFollow(pair.second)
                                      ? pair.second
                                      : findTrashedPathForOriginal(pair.first);
          if (trashed.isEmpty())
          {
              if (errorOut) *errorOut = QStringLiteral("The folder is no longer in the Trash.");
              return false;
          }
          if (!restoreFromTrashSafe(trashed, nullptr, {}, errorOut))
          {
              return false;
          }
          touch(pair.first);
          return true;
      }

      case FinderUndoKind::Trash:
      {
          if (entry.pathPairs.isEmpty()) return false;
          for (auto& pair : entry.pathPairs)
          {
              if (isUndo)
              {
                  const QString trashed = !pair.second.isEmpty() && pathExistsNoFollow(pair.second)
                                              ? pair.second
                                              : findTrashedPathForOriginal(pair.first);
                  if (trashed.isEmpty())
                  {
                      if (errorOut) *errorOut = QStringLiteral("“%1” is no longer in the Trash.")
                                                    .arg(QFileInfo(pair.first).fileName());
                      return false;
                  }
                  if (!restoreFromTrashSafe(trashed, nullptr, {}, errorOut))
                  {
                      return false;
                  }
                  touch(pair.first);
              }
              else
              {
                  if (!moveToTrashSafe(pair.first, nullptr, {}, errorOut))
                  {
                      return false;
                  }
                  pair.second = findTrashedPathForOriginal(pair.first);
                  touch(pair.first);
              }
          }
          return true;
      }
    }
    return false;
}

} // namespace

void FinderUndoStack::push(FinderUndoEntry entry)
{
    m_undo.append(std::move(entry));
    if (m_undo.size() > kMaxDepth)
    {
        m_undo.removeFirst();
    }
    m_redo.clear();
}

QString FinderUndoStack::undoLabel() const
{
    if (m_undo.isEmpty()) return QStringLiteral("Undo");
    return QStringLiteral("Undo %1").arg(m_undo.last().description);
}

QString FinderUndoStack::redoLabel() const
{
    if (m_redo.isEmpty()) return QStringLiteral("Redo");
    return QStringLiteral("Redo %1").arg(m_redo.last().description);
}

bool FinderUndoStack::applyUndo(QString* errorOut, QStringList* touchedPathsOut)
{
    if (m_undo.isEmpty()) return false;
    FinderUndoEntry entry = m_undo.takeLast();
    if (!executeEntry(entry, true, errorOut, touchedPathsOut))
    {
        return false;
    }
    m_redo.append(std::move(entry));
    return true;
}

bool FinderUndoStack::applyRedo(QString* errorOut, QStringList* touchedPathsOut)
{
    if (m_redo.isEmpty()) return false;
    FinderUndoEntry entry = m_redo.takeLast();
    if (!executeEntry(entry, false, errorOut, touchedPathsOut))
    {
        return false;
    }
    m_undo.append(std::move(entry));
    return true;
}

void FinderUndoStack::clear()
{
    m_undo.clear();
    m_redo.clear();
}

BatchRenameResult computeBatchRenamePlan(const QStringList& paths,
                                         const BatchRenameSpec& spec,
                                         const QString& dateOverride)
{
    BatchRenameResult result;
    if (paths.isEmpty())
    {
        result.error = QStringLiteral("No items selected.");
        return result;
    }

    const QString dateStr = dateOverride.isEmpty()
                                ? QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"))
                                : dateOverride;

    QSet<QString> sourcePaths;
    for (const QString& p : paths)
    {
        sourcePaths.insert(QDir::cleanPath(p));
    }
    QSet<QString> targetPaths;

    int counter = spec.startNumber;
    for (const QString& rawPath : paths)
    {
        const QString cleanPath = QDir::cleanPath(rawPath);
        const QFileInfo fi(cleanPath);
        const QString oldName = fi.fileName();
        const bool isDir = !fi.isSymLink() && fi.isDir();

        QString base;
        QString ext;
        splitBaseAndExtension(oldName, isDir, base, ext);

        QString newName = oldName;
        switch (spec.mode)
        {
          case BatchRenameMode::ReplaceText:
          {
              if (!spec.findText.isEmpty())
              {
                  const Qt::CaseSensitivity cs = spec.caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
                  newName = oldName;
                  newName.replace(spec.findText, spec.replaceText, cs);
              }
              break;
          }
          case BatchRenameMode::AddText:
          {
              if (spec.addBeforeName)
              {
                  newName = spec.addText + base + ext;
              }
              else
              {
                  newName = base + spec.addText + ext;
              }
              break;
          }
          case BatchRenameMode::Format:
          {
              QString suffix;
              switch (spec.formatKind)
              {
                case BatchFormatKind::NameAndIndex:
                  suffix = QString::number(counter);
                  break;
                case BatchFormatKind::NameAndCounter:
                  suffix = QStringLiteral("%1").arg(counter, 5, 10, QLatin1Char('0'));
                  break;
                case BatchFormatKind::NameAndDate:
                  suffix = dateStr;
                  break;
              }
              const QString custom = spec.customFormat.isEmpty() ? base : spec.customFormat;
              if (spec.formatBeforeName)
              {
                  newName = suffix + QLatin1Char(' ') + custom + ext;
              }
              else
              {
                  newName = custom + QLatin1Char(' ') + suffix + ext;
              }
              ++counter;
              break;
          }
        }

        if (!isValidNewName(newName, &result.error))
        {
            return result;
        }

        const QString newFull = QDir::cleanPath(QDir(fi.absolutePath()).filePath(newName));
        if (targetPaths.contains(newFull))
        {
            result.error = QStringLiteral("Duplicate target name “%1”.").arg(newName);
            return result;
        }
        if (newFull != cleanPath && !sourcePaths.contains(newFull) && pathExistsNoFollow(newFull))
        {
            result.error = QStringLiteral("“%1” already exists.").arg(newName);
            return result;
        }
        targetPaths.insert(newFull);
        result.plan.append({cleanPath, newName});
    }

    result.ok = true;
    return result;
}

FinderBatchRenameDialog::FinderBatchRenameDialog(const QStringList& paths,
                                                 const FinderThemeSpec& spec,
                                                 QWidget* parent)
    : QDialog(parent, Qt::Dialog),
      m_paths(paths)
{
    setWindowTitle(QStringLiteral("Rename %1 Items").arg(paths.size()));
    resize(480, 260);
    setStyleSheet(finderDialogStylesheet(spec));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(12);

    auto* modeRow = new QHBoxLayout();
    m_modeCombo = new QComboBox(this);
    m_modeCombo->addItem(QStringLiteral("Replace Text"), static_cast<int>(BatchRenameMode::ReplaceText));
    m_modeCombo->addItem(QStringLiteral("Add Text"), static_cast<int>(BatchRenameMode::AddText));
    m_modeCombo->addItem(QStringLiteral("Format"), static_cast<int>(BatchRenameMode::Format));
    applyFinderComboPalette(m_modeCombo, spec);
    modeRow->addWidget(m_modeCombo);
    modeRow->addStretch(1);
    root->addLayout(modeRow);

    m_stack = new QStackedWidget(this);

    // Page 0: Replace Text
    auto* replacePage = new QWidget(m_stack);
    auto* rForm = new QFormLayout(replacePage);
    rForm->setContentsMargins(0, 4, 0, 0);
    m_findEdit = new QLineEdit(replacePage);
    m_replaceEdit = new QLineEdit(replacePage);
    m_caseCheck = new QCheckBox(QStringLiteral("Case sensitive"), replacePage);
    rForm->addRow(QStringLiteral("Find:"), m_findEdit);
    rForm->addRow(QStringLiteral("Replace with:"), m_replaceEdit);
    rForm->addRow(QString(), m_caseCheck);
    m_stack->addWidget(replacePage);

    // Page 1: Add Text
    auto* addPage = new QWidget(m_stack);
    auto* aForm = new QFormLayout(addPage);
    aForm->setContentsMargins(0, 4, 0, 0);
    m_addEdit = new QLineEdit(addPage);
    m_addWhereCombo = new QComboBox(addPage);
    m_addWhereCombo->addItem(QStringLiteral("after name"), false);
    m_addWhereCombo->addItem(QStringLiteral("before name"), true);
    applyFinderComboPalette(m_addWhereCombo, spec);
    aForm->addRow(QStringLiteral("Text:"), m_addEdit);
    aForm->addRow(QStringLiteral("Place:"), m_addWhereCombo);
    m_stack->addWidget(addPage);

    // Page 2: Format
    auto* fmtPage = new QWidget(m_stack);
    auto* fForm = new QFormLayout(fmtPage);
    fForm->setContentsMargins(0, 4, 0, 0);
    m_formatKindCombo = new QComboBox(fmtPage);
    m_formatKindCombo->addItem(QStringLiteral("Name and Index"), static_cast<int>(BatchFormatKind::NameAndIndex));
    m_formatKindCombo->addItem(QStringLiteral("Name and Counter"), static_cast<int>(BatchFormatKind::NameAndCounter));
    m_formatKindCombo->addItem(QStringLiteral("Name and Date"), static_cast<int>(BatchFormatKind::NameAndDate));
    m_formatWhereCombo = new QComboBox(fmtPage);
    m_formatWhereCombo->addItem(QStringLiteral("after name"), false);
    m_formatWhereCombo->addItem(QStringLiteral("before name"), true);
    applyFinderComboPalette(m_formatKindCombo, spec);
    applyFinderComboPalette(m_formatWhereCombo, spec);
    m_customFormatEdit = new QLineEdit(fmtPage);
    m_customFormatEdit->setPlaceholderText(QStringLiteral("Custom name"));
    m_startNumSpin = new QSpinBox(fmtPage);
    m_startNumSpin->setRange(0, 999999);
    m_startNumSpin->setValue(1);
    fForm->addRow(QStringLiteral("Name Format:"), m_formatKindCombo);
    fForm->addRow(QStringLiteral("Where:"), m_formatWhereCombo);
    fForm->addRow(QStringLiteral("Custom Format:"), m_customFormatEdit);
    fForm->addRow(QStringLiteral("Start numbers at:"), m_startNumSpin);
    m_stack->addWidget(fmtPage);

    root->addWidget(m_stack);

    m_exampleLabel = new QLabel(this);
    m_exampleLabel->setTextFormat(Qt::PlainText);
    m_exampleLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;")
                                      .arg(spec.mutedText.name(QColor::HexArgb)));
    root->addWidget(m_exampleLabel);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setTextFormat(Qt::PlainText);
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setStyleSheet(QStringLiteral("color: #ff453a; font-size: 12px;"));
    m_errorLabel->hide();
    root->addWidget(m_errorLabel);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_applyBtn = buttons->addButton(QStringLiteral("Rename"), QDialogButtonBox::AcceptRole);
    m_applyBtn->setDefault(true);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        const BatchRenameResult res = computeBatchRenamePlan(m_paths, currentSpec());
        if (!res.ok)
        {
            m_errorLabel->setText(res.error);
            m_errorLabel->show();
            return;
        }
        m_plan = res.plan;
        accept();
    });
    root->addWidget(buttons);

    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_stack->setCurrentIndex(idx);
        updatePreview();
    });
    connect(m_findEdit, &QLineEdit::textChanged, this, &FinderBatchRenameDialog::updatePreview);
    connect(m_replaceEdit, &QLineEdit::textChanged, this, &FinderBatchRenameDialog::updatePreview);
    connect(m_caseCheck, &QCheckBox::toggled, this, &FinderBatchRenameDialog::updatePreview);
    connect(m_addEdit, &QLineEdit::textChanged, this, &FinderBatchRenameDialog::updatePreview);
    connect(m_addWhereCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderBatchRenameDialog::updatePreview);
    connect(m_formatKindCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const bool usesNumber = m_formatKindCombo->currentData().toInt() != static_cast<int>(BatchFormatKind::NameAndDate);
        m_startNumSpin->setEnabled(usesNumber);
        updatePreview();
    });
    connect(m_formatWhereCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderBatchRenameDialog::updatePreview);
    connect(m_customFormatEdit, &QLineEdit::textChanged, this, &FinderBatchRenameDialog::updatePreview);
    connect(m_startNumSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &FinderBatchRenameDialog::updatePreview);

    updatePreview();
}

BatchRenameSpec FinderBatchRenameDialog::currentSpec() const
{
    BatchRenameSpec spec;
    spec.mode = static_cast<BatchRenameMode>(m_modeCombo->currentData().toInt());
    spec.findText = m_findEdit->text();
    spec.replaceText = m_replaceEdit->text();
    spec.caseSensitive = m_caseCheck->isChecked();
    spec.addText = m_addEdit->text();
    spec.addBeforeName = m_addWhereCombo->currentData().toBool();
    spec.formatKind = static_cast<BatchFormatKind>(m_formatKindCombo->currentData().toInt());
    spec.customFormat = m_customFormatEdit->text();
    spec.formatBeforeName = m_formatWhereCombo->currentData().toBool();
    spec.startNumber = m_startNumSpin->value();
    return spec;
}

void FinderBatchRenameDialog::updatePreview()
{
    const BatchRenameResult res = computeBatchRenamePlan(m_paths, currentSpec());
    if (!res.ok)
    {
        m_exampleLabel->clear();
        m_errorLabel->setText(res.error);
        m_errorLabel->show();
        m_applyBtn->setEnabled(false);
        return;
    }
    m_errorLabel->hide();
    m_applyBtn->setEnabled(true);
    if (!res.plan.isEmpty())
    {
        const QString before = QFileInfo(res.plan.first().first).fileName();
        const QString after = res.plan.first().second;
        m_exampleLabel->setText(QStringLiteral("Example: %1 → %2").arg(before, after));
    }
}
