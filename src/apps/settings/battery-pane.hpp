#pragma once

#include <QWidget>

class Choices;
class QComboBox;
class QLabel;

class BatteryPane : public QWidget
{
    Q_OBJECT

  public:
    explicit BatteryPane(Choices& choices, QWidget* parent = nullptr);

  signals:
    void openPaneRequested(const QString& paneName);

  private:
    Choices& choices;
    QLabel* status_label = nullptr;
    QLabel* detail_label = nullptr;
    QWidget* bar_widget = nullptr;
    QComboBox* profile_combo = nullptr;
    QLabel* profile_note = nullptr;
    double charge_pct = 0.0;
    bool has_battery = false;
};
