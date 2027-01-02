#pragma once

#include <QWidget>

class Choices;

class LockScreenPane : public QWidget
{
    Q_OBJECT

  public:
    explicit LockScreenPane(Choices& choices, QWidget* parent = nullptr);

  private:
    Choices& choices;
};
