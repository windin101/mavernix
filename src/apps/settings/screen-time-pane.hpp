#pragma once

#include <QWidget>

class Choices;
class QLabel;
class QVBoxLayout;

class ScreenTimePane : public QWidget
{
    Q_OBJECT

  public:
    explicit ScreenTimePane(Choices& choices, QWidget* parent = nullptr);

  private:
    void reloadData();

    Choices& choices;
    QLabel* today_label = nullptr;
    QLabel* avg_label = nullptr;
    QWidget* chart_widget = nullptr;
    QVBoxLayout* apps_layout = nullptr;
};
