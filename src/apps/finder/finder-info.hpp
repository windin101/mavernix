#pragma once

#include <QDialog>
#include <QString>
#include <QVector>
#include <atomic>
#include <memory>
#include <sys/types.h>

#include "finder-theme.hpp"

class QCheckBox;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QToolButton;
class QWidget;

namespace UnifiedChrome
{
class TrafficLightsWidget;
class UnifiedTitleDragFilter;
} // namespace UnifiedChrome

struct AppHandler
{
    QString name;
    QString desktopId;
    QString desktopPath;
};

QVector<AppHandler> findDesktopHandlersForMime(const QString& mimeType);
bool applyPermissionsSafe(const QString& path, mode_t modeBits, QString* errorOut = nullptr);
bool isFinderDisplayAliasTarget(const QString& path);

class FinderInfoDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderInfoDialog(const QString& path, QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    QString targetPath() const { return m_path; }

  signals:
    void entryRenamed(const QString& oldPath, const QString& newPath);
    void labelChanged(const QString& path, const QString& newLabel);
    void tagsChanged(const QString& path);

  protected:
    void closeEvent(QCloseEvent* event) override;

  private:
    void loadGeneralInfo();
    void loadTags();
    void loadComments();
    void saveComments();
    void loadPreview();
    void loadOpenWith();
    void loadPermissions();
    void applyEditedPermissions();
    void applyNameChange();
    void onLockedToggled(bool locked);
    void onPermControlChanged();
    mode_t computeSelectedMode() const;
    QWidget* makeCollapsibleCard(QWidget* parent, const QString& title, QWidget** bodyOut, bool expanded = true);

    QString m_path;
    QString m_mimeType;
    bool m_isDir = false;
    bool m_isSymlink = false;
    bool m_canEditPerms = false;
    mode_t m_origMode = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;
    FinderThemeSpec m_theme;

    QWidget* m_titleBar = nullptr;
    QHBoxLayout* m_titleBarLayout = nullptr;
    UnifiedChrome::TrafficLightsWidget* m_trafficLights = nullptr;
    UnifiedChrome::UnifiedTitleDragFilter* m_titleDragFilter = nullptr;
    QLabel* m_titleBarLabel = nullptr;
    QWidget* m_titleBalanceSpacer = nullptr;

    QLabel* m_iconLabel = nullptr;
    QLabel* m_nameLabel = nullptr;
    QLabel* m_headerSizeLabel = nullptr;
    QLabel* m_headerModLabel = nullptr;

    QWidget* m_generalCard = nullptr;
    QCheckBox* m_lockedCheck = nullptr;
    QLabel* m_kindVal = nullptr;
    QLabel* m_sizeVal = nullptr;
    QLabel* m_whereVal = nullptr;
    QLabel* m_createdVal = nullptr;
    QLabel* m_modifiedVal = nullptr;
    QLabel* m_capacityTitle = nullptr;
    QLabel* m_capacityVal = nullptr;
    QLabel* m_availableTitle = nullptr;
    QLabel* m_availableVal = nullptr;
    QLabel* m_origTitle = nullptr;
    QLabel* m_origVal = nullptr;

    QWidget* m_tagsCard = nullptr;
    QWidget* m_tagsContainer = nullptr;

    QWidget* m_commentsCard = nullptr;
    QPlainTextEdit* m_commentsEdit = nullptr;
    QLabel* m_commentsStatus = nullptr;
    QString m_loadedComment;

    QWidget* m_previewCard = nullptr;
    QLabel* m_previewThumbLabel = nullptr;

    QWidget* m_nameCard = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLabel* m_nameStatus = nullptr;
    QString m_lastShownName;

    QWidget* m_openWithCard = nullptr;
    QComboBox* m_appCombo = nullptr;
    QPushButton* m_setDefaultBtn = nullptr;
    QLabel* m_openWithStatus = nullptr;

    QWidget* m_permCard = nullptr;
    QLabel* m_permNote = nullptr;
    QComboBox* m_ownerCombo = nullptr;
    QComboBox* m_groupCombo = nullptr;
    QComboBox* m_otherCombo = nullptr;
    QCheckBox* m_execCheck = nullptr;
    QPushButton* m_applyPermBtn = nullptr;
    QLabel* m_permStatus = nullptr;
};
