#pragma once

#include <QDialog>
#include <QString>

#include "finder-theme.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

struct FinderFolderViewOptions
{
    int viewMode = 2; // 0=Icons, 1=List, 2=Columns, 3=Gallery
    int sortColumn = 0;
    Qt::SortOrder sortOrder = Qt::AscendingOrder;
    int iconSize = 64;
    int gridSpacing = 24;
    int textSize = 12;
    QString labelPosition = QStringLiteral("bottom"); // "bottom" | "right"
    bool showItemInfo = false;
    bool showExtensions = true;
    bool useRelativeDates = true;
    bool showThumbnails = true;
    bool foldersFirst = true;
};

QString finderFolderViewsJsonPath();
bool loadFolderViewOptions(const QString& jsonPath, const QString& folderPath, FinderFolderViewOptions& out);
bool saveFolderViewOptions(const QString& jsonPath, const QString& folderPath, const FinderFolderViewOptions& opts);

class FinderViewOptionsDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderViewOptionsDialog(const FinderThemeSpec& spec, QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void setFolder(const QString& folderPath, const FinderFolderViewOptions& opts);
    FinderFolderViewOptions options() const;

  signals:
    void optionsChanged(const QString& folderPath, const FinderFolderViewOptions& opts);
    void useAsDefaultsRequested(const FinderFolderViewOptions& opts);

  private:
    void emitChanged();

    QString m_folderPath;
    bool m_updating = false;
    FinderThemeSpec m_theme;

    QLabel* m_titleLabel = nullptr;
    QComboBox* m_viewCombo = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QComboBox* m_orderCombo = nullptr;
    QSlider* m_iconSizeSlider = nullptr;
    QLabel* m_iconSizeVal = nullptr;
    QSlider* m_spacingSlider = nullptr;
    QLabel* m_spacingVal = nullptr;
    QComboBox* m_textSizeCombo = nullptr;
    QComboBox* m_labelPosCombo = nullptr;
    QCheckBox* m_itemInfoCheck = nullptr;
    QCheckBox* m_extCheck = nullptr;
    QCheckBox* m_relDateCheck = nullptr;
    QCheckBox* m_thumbCheck = nullptr;
    QCheckBox* m_foldersFirstCheck = nullptr;
    QPushButton* m_defaultsBtn = nullptr;
};
