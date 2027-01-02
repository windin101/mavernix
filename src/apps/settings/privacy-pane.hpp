#pragma once

#include <QWidget>

class Choices;
class QLabel;
class QListWidget;

class PrivacyPane : public QWidget
{
    Q_OBJECT

  public:
    explicit PrivacyPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    void inspectFlatpakApp(const QString& appId);

    Choices& choices;
    QLabel* encryption_label = nullptr;
    QLabel* firewall_label = nullptr;
    QListWidget* flatpak_list = nullptr;
    QLabel* perms_label = nullptr;
};
