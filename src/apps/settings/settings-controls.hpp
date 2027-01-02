// Shared Golden Gate-style controls and palette helpers for mavernix-settings
// (used in sidebar mode so classic Mojave-Big Sur grid layouts remain untouched).

#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QFrame>
#include <QList>
#include <QPalette>
#include <QString>
#include <QVariantMap>
#include <QWidget>

class QLabel;
class QPropertyAnimation;
class QPushButton;
class QVBoxLayout;

namespace SettingsUI
{

bool isDarkPalette(const QPalette& pal);
void applyThemeTokens(const QVariantMap& sidebarTokens, const QVariantMap& cardTokens);
QColor canvasColor(const QPalette& pal);
QColor sidebarColor(const QPalette& pal);
QColor cardColor(const QPalette& pal);
QColor cardBorderColor(const QPalette& pal);
QColor dividerColor(const QPalette& pal);
QColor mutedTextColor(const QPalette& pal);
QString cssRgba(const QColor& color);
QFont adjustedFont(const QFont& font, int deltaPx);
QString modernScrollBarStyleSheet(const QPalette& pal);
QString eraScrollBarStyleSheet(const QPalette& pal, const QString& desktopName);
QString modernControlStyleSheet(const QPalette& pal);

class ToggleSwitch : public QAbstractButton
{
    Q_OBJECT
    Q_PROPERTY(qreal knobPos READ knobPos WRITE setKnobPos)

  public:
    explicit ToggleSwitch(bool checked = false, QWidget* parent = nullptr);

    QSize sizeHint() const override;
    qreal knobPos() const { return knob_pos; }
    void setKnobPos(qreal pos);

  protected:
    void checkStateSet() override;
    void paintEvent(QPaintEvent* event) override;

  private:
    qreal knob_pos = 0.0;
    QPropertyAnimation* anim = nullptr;
};

class SettingsCard : public QFrame
{
    Q_OBJECT

  public:
    explicit SettingsCard(QWidget* parent = nullptr);

    QWidget* addRow(const QString& title, QWidget* control, const QString& subtitle = QString());
    ToggleSwitch* addToggleRow(const QString& title, bool checked, const QString& subtitle = QString());
    QWidget* addCustomWidget(QWidget* widget, int padH = 16, int padV = 12);
    void setRowVisible(QWidget* rowWidget, bool visible);

  private:
    struct RowEntry
    {
        QWidget* widget = nullptr;
        QWidget* divider = nullptr;
    };

    void updateDividers();
    QWidget* appendEntry(QWidget* rowWidget);

    QVBoxLayout* card_layout = nullptr;
    QList<RowEntry> rows;
};

QLabel* makeSectionHeading(const QString& title, QWidget* parent = nullptr);

class SegmentedControl : public QWidget
{
    Q_OBJECT

  public:
    explicit SegmentedControl(QWidget* parent = nullptr);

    void addSegment(const QString& label);
    void setCurrentIndex(int index);
    int currentIndex() const { return current_index; }

  signals:
    void currentChanged(int index);

  private:
    void updateStyles();

    QFrame* track = nullptr;
    QList<QPushButton*> buttons;
    int current_index = -1;
};

QFrame* makeHeroBanner(const QColor& badgeColor, const QString& iconName, const QString& title,
    const QString& subtitle, QWidget* trailingControl = nullptr, QWidget* parent = nullptr);

} // namespace SettingsUI
