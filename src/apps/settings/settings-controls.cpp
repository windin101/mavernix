#include "settings-controls.hpp"

#include "pane-parts.hpp"

#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPixmap>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QVBoxLayout>

namespace SettingsUI
{

namespace
{
QVariantMap g_sidebar_tokens;
QVariantMap g_card_tokens;

QColor tokenColor(const QVariantMap& map, const char* key, const QColor& fallback)
{
    const QString s = map.value(QLatin1String(key)).toString().trimmed();
    if (!s.isEmpty())
    {
        const QColor c(s);
        if (c.isValid())
        {
            return c;
        }
    }
    return fallback;
}
} // namespace

void applyThemeTokens(const QVariantMap& sidebarTokens, const QVariantMap& cardTokens)
{
    g_sidebar_tokens = sidebarTokens;
    g_card_tokens = cardTokens;
}

bool isDarkPalette(const QPalette& pal)
{
    return pal.color(QPalette::Window).lightness() < 128;
}

QColor canvasColor(const QPalette& pal)
{
    return isDarkPalette(pal) ? QColor(0x1c, 0x1c, 0x1e) : QColor(0xff, 0xff, 0xff);
}

QColor sidebarColor(const QPalette& pal)
{
    const QColor fb = isDarkPalette(pal) ? QColor(0x23, 0x23, 0x25) : QColor(0xef, 0xef, 0xf1);
    return tokenColor(g_sidebar_tokens, "background", fb);
}

QColor cardColor(const QPalette& pal)
{
    const QColor fb = isDarkPalette(pal) ? QColor(0x26, 0x26, 0x29) : QColor(0xf5, 0xf5, 0xf7);
    return tokenColor(g_card_tokens, "background", fb);
}

QColor cardBorderColor(const QPalette& pal)
{
    const QColor fb = isDarkPalette(pal) ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 16);
    return tokenColor(g_card_tokens, "border_color", fb);
}

QColor dividerColor(const QPalette& pal)
{
    const QColor fb = isDarkPalette(pal) ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 18);
    return tokenColor(g_card_tokens, "divider_color", fb);
}

QColor mutedTextColor(const QPalette& pal)
{
    return isDarkPalette(pal) ? QColor(255, 255, 255, 145) : QColor(0, 0, 0, 138);
}

QString cssRgba(const QColor& color)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

QFont adjustedFont(const QFont& font, int deltaPx)
{
    QFont out = font;
    if (out.pixelSize() > 0)
    {
        out.setPixelSize(qMax(9, out.pixelSize() + deltaPx));
    }
    else
    {
        out.setPointSize(qMax(9, out.pointSize() + deltaPx));
    }
    return out;
}

QString modernScrollBarStyleSheet(const QPalette& pal)
{
    const bool dark = isDarkPalette(pal);
    const QColor thumb = dark ? QColor(255, 255, 255, 74) : QColor(0, 0, 0, 66);
    const QColor thumb_hover = dark ? QColor(255, 255, 255, 112) : QColor(0, 0, 0, 108);
    const QColor thumb_pressed = dark ? QColor(255, 255, 255, 145) : QColor(0, 0, 0, 138);

    return QStringLiteral(
               "QScrollBar:vertical {"
               "  background: transparent; border: none; width: 8px; margin: 2px 1px; }"
               "QScrollBar::handle:vertical {"
               "  background: %1; border-radius: 3px; min-height: 28px; }"
               "QScrollBar::handle:vertical:hover { background: %2; }"
               "QScrollBar::handle:vertical:pressed { background: %3; }"
               "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
               "  width: 0px; height: 0px; border: none; background: none; }"
               "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }"
               "QScrollBar:horizontal {"
               "  background: transparent; border: none; height: 8px; margin: 1px 2px; }"
               "QScrollBar::handle:horizontal {"
               "  background: %1; border-radius: 3px; min-width: 28px; }"
               "QScrollBar::handle:horizontal:hover { background: %2; }"
               "QScrollBar::handle:horizontal:pressed { background: %3; }"
               "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {"
               "  width: 0px; height: 0px; border: none; background: none; }"
               "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; }"
               "QAbstractScrollArea::corner { background: transparent; border: none; }")
        .arg(cssRgba(thumb), cssRgba(thumb_hover), cssRgba(thumb_pressed));
}

QString eraScrollBarStyleSheet(const QPalette& pal, const QString& desktopName)
{
    const QString d = desktopName.trimmed().toLower();
    if (d.startsWith(QLatin1String("cheetah")) ||
        d.startsWith(QLatin1String("tiger")) ||
        d.startsWith(QLatin1String("snow-leopard")))
    {
        const QColor acc = pal.color(QPalette::Highlight).isValid()
                               ? pal.color(QPalette::Highlight)
                               : QColor(0x28, 0x74, 0xdc);
        const QString borderCol = acc.darker(128).name(QColor::HexRgb);
        return QStringLiteral(
                   "QScrollBar:vertical {"
                   "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #e8eaef, stop:0.5 #f8f9fb, stop:1 #f2f4f8);"
                   "  border: 1px solid #c4c7ce; border-radius: 6px; width: 12px; margin: 1px; }"
                   "QScrollBar::handle:vertical {"
                   "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:0.42 %2, stop:0.55 %3, stop:1 %4);"
                   "  border: 1px solid %5; border-radius: 5px; min-height: 30px; margin: 1px; }"
                   "QScrollBar::handle:vertical:hover {"
                   "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %6, stop:0.42 %7, stop:0.55 %8, stop:1 %9); }"
                   "QScrollBar::handle:vertical:pressed {"
                   "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %10, stop:0.42 %11, stop:0.55 %12, stop:1 %13); }"
                   "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
                   "  width: 0px; height: 0px; border: none; background: none; }"
                   "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }"
                   "QScrollBar:horizontal {"
                   "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #e8eaef, stop:0.5 #f8f9fb, stop:1 #f2f4f8);"
                   "  border: 1px solid #c4c7ce; border-radius: 6px; height: 12px; margin: 1px; }"
                   "QScrollBar::handle:horizontal {"
                   "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:0.42 %2, stop:0.55 %3, stop:1 %4);"
                   "  border: 1px solid %5; border-radius: 5px; min-width: 30px; margin: 1px; }"
                   "QScrollBar::handle:horizontal:hover {"
                   "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %6, stop:0.42 %7, stop:0.55 %8, stop:1 %9); }"
                   "QScrollBar::handle:horizontal:pressed {"
                   "  background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %10, stop:0.42 %11, stop:0.55 %12, stop:1 %13); }"
                   "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {"
                   "  width: 0px; height: 0px; border: none; background: none; }"
                   "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; }"
                   "QAbstractScrollArea::corner { background: transparent; border: none; }")
            .arg(acc.lighter(145).name(QColor::HexRgb),
                 acc.lighter(110).name(QColor::HexRgb),
                 acc.name(QColor::HexRgb),
                 acc.lighter(120).name(QColor::HexRgb),
                 borderCol,
                 acc.lighter(158).name(QColor::HexRgb),
                 acc.lighter(118).name(QColor::HexRgb),
                 acc.lighter(108).name(QColor::HexRgb),
                 acc.lighter(132).name(QColor::HexRgb),
                 acc.lighter(125).name(QColor::HexRgb),
                 acc.darker(108).name(QColor::HexRgb),
                 acc.darker(118).name(QColor::HexRgb),
                 acc.name(QColor::HexRgb));
    }

    if (d.startsWith(QLatin1String("mountain-lion")) ||
        d.startsWith(QLatin1String("mavericks")) ||
        d.startsWith(QLatin1String("sea-lion")))
    {
        return QStringLiteral(
            "QScrollBar:vertical {"
            "  background: transparent; border: none; width: 9px; margin: 2px 1px; }"
            "QScrollBar::handle:vertical {"
            "  background: rgba(0, 0, 0, 0.34); border-radius: 4px; min-height: 30px; }"
            "QScrollBar::handle:vertical:hover { background: rgba(0, 0, 0, 0.52); }"
            "QScrollBar::handle:vertical:pressed { background: rgba(0, 0, 0, 0.68); }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
            "  width: 0px; height: 0px; border: none; background: none; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }"
            "QScrollBar:horizontal {"
            "  background: transparent; border: none; height: 9px; margin: 1px 2px; }"
            "QScrollBar::handle:horizontal {"
            "  background: rgba(0, 0, 0, 0.34); border-radius: 4px; min-width: 30px; }"
            "QScrollBar::handle:horizontal:hover { background: rgba(0, 0, 0, 0.52); }"
            "QScrollBar::handle:horizontal:pressed { background: rgba(0, 0, 0, 0.68); }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {"
            "  width: 0px; height: 0px; border: none; background: none; }"
            "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: none; }"
            "QAbstractScrollArea::corner { background: transparent; border: none; }");
    }

    return modernScrollBarStyleSheet(pal);
}

QString modernControlStyleSheet(const QPalette& pal)
{
    const bool dark = isDarkPalette(pal);
    const QString suffix = dark ? QStringLiteral("dark") : QStringLiteral("light");
    const QColor canvas = canvasColor(pal);
    const QColor card = cardColor(pal);
    const QColor border = cardBorderColor(pal);
    const QColor accent = pal.color(QPalette::Highlight);
    const QColor accent_text = pal.color(QPalette::HighlightedText);
    const QColor btn_bg = dark ? QColor(255, 255, 255, 28) : QColor(0, 0, 0, 16);
    const QColor btn_hover = dark ? QColor(255, 255, 255, 42) : QColor(0, 0, 0, 26);
    const QColor btn_pressed = dark ? QColor(255, 255, 255, 56) : QColor(0, 0, 0, 38);
    const QColor btn_disabled = dark ? QColor(255, 255, 255, 12) : QColor(0, 0, 0, 8);
    const QColor combo_hover = dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 14);
    const QColor combo_badge = dark ? QColor(255, 255, 255, 32) : QColor(0, 0, 0, 20);
    const QColor combo_badge_hover = dark ? QColor(255, 255, 255, 48) : QColor(0, 0, 0, 32);
    const QString popup_hex = dark ? QStringLiteral("#2c2c2e") : QStringLiteral("#ffffff");
    const QColor popup_border = dark ? QColor(255, 255, 255, 38) : QColor(0, 0, 0, 28);
    const QColor spin_bg = dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 12);
    const QColor spin_border = dark ? QColor(255, 255, 255, 26) : QColor(0, 0, 0, 20);
    const QColor groove_bg = dark ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 32);
    const QColor handle_border = dark ? QColor(0, 0, 0, 90) : QColor(0, 0, 0, 42);
    const QColor text = pal.color(QPalette::Text);
    const QColor list_hover = dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 14);
    const QColor disabled_text = dark ? QColor(255, 255, 255, 85) : QColor(0, 0, 0, 85);

    const int cardRadius = qBound(4, g_card_tokens.value(QStringLiteral("corner_radius"), 12).toInt(), 20);
    return QStringLiteral(
               "QWidget#settingsRightCanvas { background-color: %1; }"
               "QWidget#settingsRightCanvas QScrollArea#settingsMainScroll { background: transparent; border: none; }"
               "QWidget#settingsRightCanvas QScrollArea#settingsMainScroll > QWidget > QWidget { background: transparent; }"
               "QWidget#settingsRightCanvas QWidget#settingsPage { background: transparent; }"
               "QWidget#settingsRightCanvas QFrame#settingsCard {"
               "  background-color: %2; border: 1px solid %3; border-radius: @CARD_RADIUS@px; }"
               "QWidget#settingsRightCanvas QFrame#settingsCard QLabel { border: none; background: transparent; }"
               "QWidget#settingsRightCanvas QFrame#settingsCard QCheckBox { border: none; background: transparent; }"
               "QWidget#settingsRightCanvas QSlider::groove:horizontal {"
               "  height: 4px; background: %4; border-radius: 2px; }"
               "QWidget#settingsRightCanvas QSlider::sub-page:horizontal {"
               "  height: 4px; background: %5; border-radius: 2px; }"
               "QWidget#settingsRightCanvas QSlider::handle:horizontal {"
               "  width: 16px; height: 16px; margin: -6px 0; border-radius: 8px;"
               "  background: #ffffff; border: 1px solid %6; }"
               "QWidget#settingsRightCanvas QSlider::handle:horizontal:disabled {"
               "  background: %7; border-color: %3; }"
               "QWidget#settingsRightCanvas QPushButton {"
               "  background-color: %8; color: %9; border: 1px solid transparent;"
               "  border-radius: 6px; padding: 4px 12px; }"
               "QWidget#settingsRightCanvas QPushButton:hover { background-color: %10; }"
               "QWidget#settingsRightCanvas QPushButton:pressed { background-color: %11; }"
               "QWidget#settingsRightCanvas QPushButton:disabled { background-color: %12; color: %13; }"
               "QWidget#settingsRightCanvas QPushButton:default {"
               "  background-color: %5; color: %14; }"
               "QWidget#settingsRightCanvas QPushButton[flat=\"true\"] {"
               "  background: transparent; border: none; }"
               "QWidget#settingsRightCanvas QPushButton[modernCustom=\"true\"] {"
               "  background: transparent; border: none; padding: 0; }"
               "QWidget#settingsRightCanvas QComboBox {"
               "  combobox-popup: 0;"
               "  background-color: transparent; color: %9; border: 1px solid transparent;"
               "  border-radius: 7px; padding: 3px 28px 3px 10px; min-height: 20px; }"
               "QWidget#settingsRightCanvas QComboBox:hover,"
               "QWidget#settingsRightCanvas QComboBox:focus,"
               "QWidget#settingsRightCanvas QComboBox:on {"
               "  background-color: %15; }"
               "QWidget#settingsRightCanvas QComboBox:disabled { color: %13; }"
               "QWidget#settingsRightCanvas QComboBox::drop-down {"
               "  subcontrol-origin: padding; subcontrol-position: center right;"
               "  width: 18px; height: 18px; margin-right: 4px;"
               "  border: none; border-radius: 9px; background-color: %16; }"
               "QWidget#settingsRightCanvas QComboBox::drop-down:hover { background-color: %17; }"
               "QWidget#settingsRightCanvas QComboBox::drop-down:disabled { background-color: %12; }"
               "QWidget#settingsRightCanvas QComboBox::down-arrow {"
               "  image: url(:/settings/icons/combo-chevrons-%23.svg); width: 10px; height: 10px; }"
               "QWidget#settingsRightCanvas QComboBox QAbstractItemView {"
               "  background-color: %18; color: %9; border: 1px solid %19;"
               "  border-radius: 8px; padding: 4px; outline: none;"
               "  selection-background-color: %5; selection-color: %14; }"
               "QWidget#settingsRightCanvas QComboBox QAbstractItemView::item {"
               "  background-color: %18; color: %9; border-radius: 5px; padding: 4px 8px; min-height: 20px; }"
               "QWidget#settingsRightCanvas QComboBox QAbstractItemView::item:selected,"
               "QWidget#settingsRightCanvas QComboBox QAbstractItemView::item:hover {"
               "  background-color: %5; color: %14; }"
               "QWidget#settingsRightCanvas QMenu {"
               "  background-color: %18; color: %9; border: 1px solid %19;"
               "  border-radius: 8px; padding: 4px; }"
               "QWidget#settingsRightCanvas QMenu::item {"
               "  background-color: transparent; color: %9; border-radius: 5px; padding: 4px 12px; }"
               "QWidget#settingsRightCanvas QMenu::item:selected {"
               "  background-color: %5; color: %14; }"
               "QWidget#settingsRightCanvas QTimeEdit, QWidget#settingsRightCanvas QSpinBox {"
               "  background-color: %20; color: %9; border: 1px solid %21;"
               "  border-radius: 7px; padding: 3px 22px 3px 8px; min-height: 20px; }"
               "QWidget#settingsRightCanvas QLineEdit {"
               "  background-color: %20; color: %9; border: 1px solid %21;"
               "  border-radius: 7px; padding: 3px 8px; min-height: 20px; }"
               "QWidget#settingsRightCanvas QLineEdit:focus { border-color: %5; }"
               "QWidget#settingsRightCanvas QLineEdit:disabled { color: %13; border-color: %3; }"
               "QWidget#settingsRightCanvas QTimeEdit:disabled, QWidget#settingsRightCanvas QSpinBox:disabled {"
               "  color: %13; border-color: %3; }"
               "QWidget#settingsRightCanvas QTimeEdit::up-button, QWidget#settingsRightCanvas QSpinBox::up-button {"
               "  subcontrol-origin: border; subcontrol-position: top right;"
               "  width: 18px; border: none; border-top-right-radius: 6px; background: transparent; }"
               "QWidget#settingsRightCanvas QTimeEdit::down-button, QWidget#settingsRightCanvas QSpinBox::down-button {"
               "  subcontrol-origin: border; subcontrol-position: bottom right;"
               "  width: 18px; border: none; border-bottom-right-radius: 6px; background: transparent; }"
               "QWidget#settingsRightCanvas QTimeEdit::up-button:hover, QWidget#settingsRightCanvas QSpinBox::up-button:hover,"
               "QWidget#settingsRightCanvas QTimeEdit::down-button:hover, QWidget#settingsRightCanvas QSpinBox::down-button:hover {"
               "  background-color: %15; }"
               "QWidget#settingsRightCanvas QTimeEdit::up-arrow, QWidget#settingsRightCanvas QSpinBox::up-arrow {"
               "  image: url(:/settings/icons/spin-up-%23.svg); width: 8px; height: 5px; }"
               "QWidget#settingsRightCanvas QTimeEdit::down-arrow, QWidget#settingsRightCanvas QSpinBox::down-arrow {"
               "  image: url(:/settings/icons/spin-down-%23.svg); width: 8px; height: 5px; }"
               "QWidget#settingsRightCanvas QListWidget {"
               "  background: transparent; border: none; outline: none; }"
               "QWidget#settingsRightCanvas QListWidget::item {"
               "  border-radius: 6px; padding: 4px 8px; }"
               "QWidget#settingsRightCanvas QListWidget::item:hover { background: %22; }"
               "QWidget#settingsRightCanvas QListWidget::item:selected {"
               "  background: %5; color: %14; }"
               "QWidget#settingsRightCanvas QTableWidget {"
               "  background: transparent; border: none; outline: none; }"
               "QWidget#settingsRightCanvas QTableWidget::item { padding: 4px 6px; border: none; }"
               "QWidget#settingsRightCanvas QTableWidget::item:selected {"
               "  background: %5; color: %14; }"
               "QWidget#settingsRightCanvas QHeaderView::section {"
               "  background: transparent; color: %9; border: none;"
               "  border-bottom: 1px solid %24; padding: 4px 6px; font-weight: bold; }")
               .arg(cssRgba(canvas), cssRgba(card), cssRgba(border), cssRgba(groove_bg), cssRgba(accent),
                   cssRgba(handle_border), cssRgba(dark ? QColor(120, 120, 124) : QColor(225, 225, 228)),
                   cssRgba(btn_bg), cssRgba(text), cssRgba(btn_hover), cssRgba(btn_pressed), cssRgba(btn_disabled),
                   cssRgba(disabled_text), cssRgba(accent_text), cssRgba(combo_hover), cssRgba(combo_badge),
                   cssRgba(combo_badge_hover), popup_hex, cssRgba(popup_border), cssRgba(spin_bg),
                   cssRgba(spin_border), cssRgba(list_hover), suffix, cssRgba(dividerColor(pal)))
                   .replace(QLatin1String("@CARD_RADIUS@"), QString::number(cardRadius)) +
           modernScrollBarStyleSheet(pal);
}

// --- ToggleSwitch -----------------------------------------------------------

ToggleSwitch::ToggleSwitch(bool checked, QWidget* parent) : QAbstractButton(parent)
{
    setCheckable(true);
    setChecked(checked);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(38, 22);
    setProperty("modernCustom", true);
    knob_pos = checked ? 1.0 : 0.0;

    anim = new QPropertyAnimation(this, "knobPos", this);
    anim->setDuration(140);
    anim->setEasingCurve(QEasingCurve::OutCubic);
}

QSize ToggleSwitch::sizeHint() const
{
    return QSize(38, 22);
}

void ToggleSwitch::setKnobPos(qreal pos)
{
    knob_pos = qBound(0.0, pos, 1.0);
    update();
}

void ToggleSwitch::checkStateSet()
{
    QAbstractButton::checkStateSet();
    const qreal target = isChecked() ? 1.0 : 0.0;
    if (anim == nullptr || signalsBlocked() || !isVisible())
    {
        if (anim != nullptr)
        {
            anim->stop();
        }
        knob_pos = target;
        update();
        return;
    }
    anim->stop();
    anim->setStartValue(knob_pos);
    anim->setEndValue(target);
    anim->start();
}

void ToggleSwitch::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const bool dark = isDarkPalette(palette());
    const bool enabled = isEnabled();
    const QColor off_track = dark ? QColor(255, 255, 255, 48) : QColor(0, 0, 0, 38);
    const QColor on_track = palette().color(QPalette::Highlight);

    auto blend = [](const QColor& a, const QColor& b, qreal t) {
        return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
            a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
    };

    QColor track = blend(off_track, on_track, knob_pos);
    if (!enabled)
    {
        track.setAlphaF(track.alphaF() * 0.45);
    }

    const QRectF track_rect(0.0, 0.0, width(), height());
    p.setPen(Qt::NoPen);
    p.setBrush(track);
    p.drawRoundedRect(track_rect, height() / 2.0, height() / 2.0);

    const qreal knob_d = 18.0;
    const qreal margin = 2.0;
    const qreal travel = width() - knob_d - 2.0 * margin;
    const qreal knob_x = margin + knob_pos * travel;
    const QRectF knob_rect(knob_x, margin, knob_d, knob_d);

    p.setBrush(QColor(0, 0, 0, enabled ? 28 : 14));
    p.drawEllipse(knob_rect.translated(0.0, 0.8));

    QColor knob_fill = enabled ? QColor(Qt::white) : QColor(240, 240, 242);
    p.setBrush(knob_fill);
    p.setPen(QPen(QColor(0, 0, 0, 26), 0.75));
    p.drawEllipse(knob_rect);
}

// --- SettingsCard -----------------------------------------------------------

SettingsCard::SettingsCard(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("settingsCard"));
    setFrameShape(QFrame::StyledPanel);
    setFrameShadow(QFrame::Plain);

    card_layout = new QVBoxLayout(this);
    card_layout->setContentsMargins(0, 0, 0, 0);
    card_layout->setSpacing(0);
}

QWidget* SettingsCard::appendEntry(QWidget* rowWidget)
{
    QWidget* divider = nullptr;
    if (!rows.isEmpty())
    {
        divider = new QWidget(this);
        divider->setFixedHeight(1);
        auto* div_layout = new QHBoxLayout(divider);
        div_layout->setContentsMargins(16, 0, 16, 0);
        auto* line = new QFrame;
        line->setFixedHeight(1);
        line->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                                .arg(cssRgba(dividerColor(palette()))));
        div_layout->addWidget(line);
        card_layout->addWidget(divider);
    }
    card_layout->addWidget(rowWidget);
    rows.append(RowEntry{rowWidget, divider});
    updateDividers();
    return rowWidget;
}

QWidget* SettingsCard::addRow(const QString& title, QWidget* control, const QString& subtitle)
{
    auto* row_widget = new QWidget(this);
    auto* row = new QHBoxLayout(row_widget);
    row->setContentsMargins(16, 10, 16, 10);
    row->setSpacing(14);

    const bool tall_control = (control != nullptr && control->sizeHint().height() > 48);

    auto* label_col = new QVBoxLayout;
    label_col->setContentsMargins(0, tall_control ? 4 : 0, 0, 0);
    label_col->setSpacing(2);

    auto* title_lbl = new QLabel(title);
    label_col->addWidget(title_lbl);

    if (!subtitle.isEmpty())
    {
        auto* sub_lbl = new QLabel(subtitle);
        sub_lbl->setWordWrap(true);
        sub_lbl->setFont(scaled_font(sub_lbl->font(), small_words_scale));
        sub_lbl->setStyleSheet(QStringLiteral("color: %1;").arg(cssRgba(mutedTextColor(palette()))));
        label_col->addWidget(sub_lbl);
    }

    if (tall_control)
    {
        label_col->addStretch(1);
    }

    row->addLayout(label_col, 1);
    if (control != nullptr)
    {
        row->addWidget(control, 0, tall_control ? (Qt::AlignRight | Qt::AlignTop) : (Qt::AlignRight | Qt::AlignVCenter));
    }
    return appendEntry(row_widget);
}

ToggleSwitch* SettingsCard::addToggleRow(const QString& title, bool checked, const QString& subtitle)
{
    auto* sw = new ToggleSwitch(checked, this);
    addRow(title, sw, subtitle);
    return sw;
}

QWidget* SettingsCard::addCustomWidget(QWidget* widget, int padH, int padV)
{
    auto* wrapper = new QWidget(this);
    auto* layout = new QVBoxLayout(wrapper);
    layout->setContentsMargins(padH, padV, padH, padV);
    layout->setSpacing(0);
    layout->addWidget(widget);
    return appendEntry(wrapper);
}

void SettingsCard::setRowVisible(QWidget* rowWidget, bool visible)
{
    for (const RowEntry& entry : rows)
    {
        if (entry.widget == rowWidget)
        {
            entry.widget->setVisible(visible);
            break;
        }
    }
    updateDividers();
}

void SettingsCard::updateDividers()
{
    bool seen_visible = false;
    for (const RowEntry& entry : rows)
    {
        const bool row_vis = !entry.widget->isHidden();
        if (entry.divider != nullptr)
        {
            entry.divider->setVisible(row_vis && seen_visible);
        }
        if (row_vis)
        {
            seen_visible = true;
        }
    }
}

// --- Section Heading --------------------------------------------------------

QLabel* makeSectionHeading(const QString& title, QWidget* parent)
{
    auto* label = new QLabel(title, parent);
    QFont f = label->font();
    f.setBold(true);
    label->setFont(f);
    label->setContentsMargins(4, 4, 0, 0);
    return label;
}

// --- SegmentedControl -------------------------------------------------------

SegmentedControl::SegmentedControl(QWidget* parent) : QWidget(parent)
{
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    track = new QFrame(this);
    track->setFixedHeight(28);
    const bool dark = isDarkPalette(palette());
    const QColor track_bg = dark ? QColor(255, 255, 255, 22) : QColor(0, 0, 0, 18);
    track->setStyleSheet(QStringLiteral("QFrame { background-color: %1; border: none; border-radius: 7px; }")
                             .arg(cssRgba(track_bg)));

    auto* seg_layout = new QHBoxLayout(track);
    seg_layout->setContentsMargins(2, 2, 2, 2);
    seg_layout->setSpacing(2);

    outer->addWidget(track);
}

void SegmentedControl::addSegment(const QString& label)
{
    const int idx = static_cast<int>(buttons.size());
    auto* btn = new QPushButton(label, track);
    btn->setProperty("modernCustom", true);
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedHeight(24);
    connect(btn, &QPushButton::clicked, this, [this, idx]() { setCurrentIndex(idx); });

    static_cast<QHBoxLayout*>(track->layout())->addWidget(btn, 1);
    buttons.append(btn);
    if (current_index < 0)
    {
        current_index = 0;
    }
    updateStyles();
}

void SegmentedControl::setCurrentIndex(int index)
{
    if (index < 0 || index >= buttons.size())
    {
        return;
    }
    const bool changed = (current_index != index);
    current_index = index;
    updateStyles();
    if (changed)
    {
        emit currentChanged(current_index);
    }
}

void SegmentedControl::updateStyles()
{
    const QColor accent = palette().color(QPalette::Highlight);
    const QColor accent_text = palette().color(QPalette::HighlightedText);
    const QColor text = palette().color(QPalette::Text);
    const QString active_css = QStringLiteral(
                                   "QPushButton { background-color: %1; color: %2; border: none;"
                                   "  border-radius: 6px; font-weight: bold; padding: 0 10px; }")
                                   .arg(cssRgba(accent), cssRgba(accent_text));
    const QString idle_css = QStringLiteral(
                                 "QPushButton { background-color: transparent; color: %1; border: none;"
                                 "  border-radius: 6px; font-weight: normal; padding: 0 10px; }")
                                 .arg(cssRgba(text));

    for (int i = 0; i < buttons.size(); ++i)
    {
        buttons[i]->setChecked(i == current_index);
        buttons[i]->setStyleSheet(i == current_index ? active_css : idle_css);
    }
}

// --- Hero Banner ------------------------------------------------------------

QFrame* makeHeroBanner(const QColor& badgeColor, const QString& iconName, const QString& title,
    const QString& subtitle, QWidget* trailingControl, QWidget* parent)
{
    auto* card = new SettingsCard(parent);
    auto* inner = new QWidget(card);
    auto* row = new QHBoxLayout(inner);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(12);

    const int size = 38;
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF rect(0.5, 0.5, size - 1.0, size - 1.0);
        QLinearGradient grad(rect.topLeft(), rect.bottomLeft());
        grad.setColorAt(0.0, badgeColor.lighter(115));
        grad.setColorAt(1.0, badgeColor.darker(108));
        p.setPen(QPen(QColor(0, 0, 0, 28), 0.75));
        p.setBrush(grad);
        p.drawRoundedRect(rect, 9.0, 9.0);

        const QIcon source = QIcon::fromTheme(iconName + QStringLiteral("-symbolic"),
            QIcon::fromTheme(iconName, QIcon::fromTheme(QStringLiteral("preferences-system"))));
        const int glyph_size = 22;
        const QPixmap glyph = source.pixmap(glyph_size * dpr, glyph_size * dpr);
        if (!glyph.isNull())
        {
            QPixmap tinted(glyph.size());
            tinted.setDevicePixelRatio(glyph.devicePixelRatio());
            tinted.fill(Qt::transparent);
            QPainter tp(&tinted);
            tp.drawPixmap(0, 0, glyph);
            tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tp.fillRect(tinted.rect(), Qt::white);
            tp.end();
            const qreal off = (size - glyph_size) / 2.0;
            p.drawPixmap(QRectF(off, off, glyph_size, glyph_size), tinted, tinted.rect());
        }
    }

    auto* icon_lbl = new QLabel(inner);
    icon_lbl->setFixedSize(size, size);
    icon_lbl->setPixmap(pm);
    row->addWidget(icon_lbl, 0, Qt::AlignTop);

    auto* text_col = new QVBoxLayout;
    text_col->setContentsMargins(0, 0, 0, 0);
    text_col->setSpacing(2);

    QString singleTitle = title;
    singleTitle.replace(QLatin1Char('\n'), QLatin1Char(' '));
    auto* title_lbl = new QLabel(singleTitle, inner);
    QFont tf = title_lbl->font();
    tf.setBold(true);
    title_lbl->setFont(tf);
    text_col->addWidget(title_lbl);

    if (!subtitle.isEmpty())
    {
        auto* sub_lbl = new QLabel(subtitle, inner);
        sub_lbl->setWordWrap(true);
        sub_lbl->setFont(scaled_font(sub_lbl->font(), small_words_scale));
        sub_lbl->setStyleSheet(QStringLiteral("color: %1;").arg(cssRgba(mutedTextColor(card->palette()))));
        text_col->addWidget(sub_lbl);
    }
    row->addLayout(text_col, 1);

    if (trailingControl != nullptr)
    {
        row->addWidget(trailingControl, 0, Qt::AlignVCenter);
    }
    card->addCustomWidget(inner, 16, 14);
    return card;
}

} // namespace SettingsUI
