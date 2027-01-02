// Keyboard backlight control via UPower's D-Bus interface.
// Stays `available = false` without errors on desktops without one.

#pragma once

#include <QObject>

class KeyboardBacklight : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(double level READ level NOTIFY changed)

  public:
    explicit KeyboardBacklight(QObject* parent = nullptr);

    bool available() const;
    double level() const;

    Q_INVOKABLE void setTo(double value);

  signals:
    void changed();

  private slots:
    void onBrightnessChanged(int brightness);

  private:
    bool isAvailable = false;
    int maxBrightness = 0;
    int currentBrightness = 0;
};
