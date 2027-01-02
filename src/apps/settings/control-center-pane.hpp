#pragma once

#include <QWidget>

class Choices;

class ControlCenterPane : public QWidget
{
    Q_OBJECT

  public:
    explicit ControlCenterPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    Choices& choices;
};
