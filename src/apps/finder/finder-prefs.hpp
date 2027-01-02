#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QVector>

#include "finder-sidebar.hpp"
#include "finder-tags.hpp"
#include "finder-theme.hpp"

class QCheckBox;
class QComboBox;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QToolButton;
class FinderFavoriteTagsWell;

class FinderPrefsDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderPrefsDialog(QWidget* parent = nullptr,
                               const QString& configPath = QString(),
                               const QString& tagsPath = QString(),
                               const QString& choicesPath = QString());

    void applyTheme(const FinderThemeSpec& spec);

  signals:
    void preferencesChanged();

  private:
    QWidget* buildGeneralTab();
    QWidget* buildTagsTab();
    QWidget* buildSidebarTab();
    QWidget* buildAdvancedTab();

    void loadValues();
    void savePrefs();
    void saveDesktopVolumePref(const QString& key, bool on);
    void refreshTagList();
    void refreshFavoriteWell();
    void addTag();
    void removeSelectedTag();
    void renameSelectedTag();
    void addSelectedTagToFavorites();
    void addTagNameToFavorites(const QString& name);
    void removeTagNameFromFavorites(const QString& name);
    void updateSelectedTagColor(int comboIdx);
    void rebuildTabIcons();

    QString m_configPath;
    QString m_tagsPath;
    QString m_choicesPath;
    FinderThemeSpec m_theme;
    FinderWindowPrefs m_prefs;
    QVector<FinderTagDef> m_tagDefs;
    QStringList m_favoriteTags;
    bool m_loading = false;

    QWidget* m_tabStrip = nullptr;
    QVector<QToolButton*> m_tabButtons;
    QStackedWidget* m_stack = nullptr;

    // General
    QCheckBox* m_deskHardDisksCheck = nullptr;
    QCheckBox* m_deskExternalDisksCheck = nullptr;
    QCheckBox* m_deskOpticalDisksCheck = nullptr;
    QCheckBox* m_deskServersCheck = nullptr;
    QComboBox* m_newWinCombo = nullptr;
    QComboBox* m_defaultViewCombo = nullptr;
    QCheckBox* m_genOpenNewWinCheck = nullptr;
    QCheckBox* m_genHiddenCheck = nullptr;
    QCheckBox* m_genThumbnailsCheck = nullptr;

    // Tags
    QListWidget* m_tagList = nullptr;
    QPushButton* m_tagRemoveBtn = nullptr;
    QPushButton* m_tagRenameBtn = nullptr;
    QPushButton* m_tagFavBtn = nullptr;
    QComboBox* m_tagColorCombo = nullptr;
    FinderFavoriteTagsWell* m_favWell = nullptr;

    // Sidebar
    QWidget* m_sidebarCard = nullptr;
    QVector<QPair<QString, QCheckBox*>> m_favChecks;
    QCheckBox* m_sbMacHdCheck = nullptr;
    QCheckBox* m_sbExternalCheck = nullptr;
    QCheckBox* m_sbNetworkCheck = nullptr;
    QCheckBox* m_sbTagsCheck = nullptr;

    // Advanced
    QCheckBox* m_advShowExtCheck = nullptr;
    QCheckBox* m_advWarnExtCheck = nullptr;
    QCheckBox* m_advEmptyTrashCheck = nullptr;
    QCheckBox* m_advDeleteImmCheck = nullptr;
    QCheckBox* m_advFoldersFirstCheck = nullptr;
    QComboBox* m_advSearchScopeCombo = nullptr;
};
