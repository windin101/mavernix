#pragma once

#include <QWidget>

class Choices;
class QLabel;
class QLineEdit;

class GeneralPane : public QWidget
{
    Q_OBJECT

  public:
    explicit GeneralPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    Choices& choices;
    QLineEdit* hostname_edit = nullptr;
    QLabel* hostname_status = nullptr;
    QLabel* locale_label = nullptr;
    QLabel* keymap_label = nullptr;
    QLabel* ssh_status = nullptr;
    QLabel* smb_status = nullptr;
    QLabel* avahi_status = nullptr;
};
