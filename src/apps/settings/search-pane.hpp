// The Search (Spotlight) pane: result categories, limits, search folders,
// and privacy exclusions.

#pragma once

#include <QWidget>

class Choices;

class SearchPane : public QWidget
{
    Q_OBJECT

  public:
    explicit SearchPane(Choices& choices, QWidget* parent = nullptr);

  private:
    Choices& choices;
};
