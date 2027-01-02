#pragma once

#include <QWidget>

class Choices;

class FocusPane : public QWidget
{
    Q_OBJECT

  public:
    explicit FocusPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    Choices& choices;
};
