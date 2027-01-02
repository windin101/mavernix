#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

#include "finder-theme.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProcess;
class QProgressBar;
class QPushButton;

bool isAllowedServerUri(const QString& rawUri, QString* normalizedOut = nullptr, QString* errorOut = nullptr);

class FinderConnectDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderConnectDialog(const FinderThemeSpec& spec, QWidget* parent = nullptr);
    ~FinderConnectDialog() override;

  signals:
    void serverMounted(const QString& mountPath);

  private:
    void loadServers();
    void saveServers() const;
    static QString serversJsonPath();
    void addFavorite();
    void removeFavorite();
    void startConnect();
    QString resolveGvfsMountPath(const QString& uri) const;

    QLineEdit* m_addressEdit = nullptr;
    QComboBox* m_recentCombo = nullptr;
    QListWidget* m_favList = nullptr;
    QPushButton* m_addFavBtn = nullptr;
    QPushButton* m_removeFavBtn = nullptr;
    QPushButton* m_connectBtn = nullptr;
    QProgressBar* m_busyBar = nullptr;
    QLabel* m_statusLabel = nullptr;

    QStringList m_favorites;
    QStringList m_recents;
    QProcess* m_mountProc = nullptr;
    QString m_activeUri;
};
