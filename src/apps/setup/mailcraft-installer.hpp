// Verified HTTPS user-space installer for MailCraft v0.46.0 (~/.local/).

#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

class MailcraftInstaller : public QObject
{
    Q_OBJECT

  public:
    explicit MailcraftInstaller(QObject* parent = nullptr);

    static bool isInstalled();
    void install();

  signals:
    void progressChanged(int percent, const QString& status);
    void finished(bool ok, const QString& message);

  private:
    void downloadArchive(const QString& expectedSha256);
    void extractAndConfigure(const QByteArray& archiveBytes);
    bool writeWrapperAndDesktop();

    QNetworkAccessManager m_network;
    bool m_busy = false;
};
