#pragma once

#include <QPointer>
#include <QWidget>

class Choices;
class QPushButton;
class QVBoxLayout;

class AboutPane : public QWidget
{
    Q_OBJECT

  public:
    explicit AboutPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    void populate();
    void copySystemReport();

    Choices& choices;
    QVBoxLayout* content_layout = nullptr;
    QPointer<QPushButton> copy_button;
};
