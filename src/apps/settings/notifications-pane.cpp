#include "notifications-pane.hpp"

#include <QComboBox>
#include <QCheckBox>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLinearGradient>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QTimeEdit>
#include <QVBoxLayout>

#include "choices.hpp"
#include "installed-applications.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{

enum ItemRoles
{
    RoleKind = Qt::UserRole,
    RoleAppName = Qt::UserRole + 1,
};

QIcon appIcon(const QString& icon)
{
    if (icon.startsWith(QLatin1Char('/')))
    {
        return QIcon(icon);
    }
    return QIcon::fromTheme(icon, QIcon::fromTheme(QStringLiteral("application-x-executable")));
}

bool boolChoice(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.value(table, key);
    return v.isValid() ? v.toBool() : fallback;
}

bool currentBoolChoice(const Choices& choices, const QString& table, const QString& key, bool fallback)
{
    const QVariant v = choices.current(table, key);
    return v.isValid() ? v.toBool() : fallback;
}

} // namespace

// Clickable macOS Mojave-style alert style preview card ("None" / "Banners").
class AlertStyleCard : public QPushButton
{
  public:
    AlertStyleCard(const QString& title, bool showBanner, QWidget* parent = nullptr)
        : QPushButton(parent), card_title(title), has_banner(showBanner)
    {
        setCheckable(true);
        setFixedSize(136, 98);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
        setProperty("modernCustom", true);
    }

    QSize sizeHint() const override { return QSize(136, 98); }
    QSize minimumSizeHint() const override { return QSize(136, 98); }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF previewRect(6.0, 6.0, width() - 12.0, 68.0);
        const bool selected = isChecked();

        // Selection frame.
        if (selected)
        {
            p.setPen(QPen(QColor(0x00, 0x7a, 0xff), 2.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(previewRect.adjusted(-2.5, -2.5, 2.5, 2.5), 8.0, 8.0);
        }

        // Miniature desktop wallpaper backdrop.
        QPainterPath clip;
        clip.addRoundedRect(previewRect, 6.0, 6.0);
        p.save();
        p.setClipPath(clip);

        QLinearGradient wall(previewRect.topLeft(), previewRect.bottomRight());
        wall.setColorAt(0.0, QColor(0x3a, 0x62, 0x99));
        wall.setColorAt(0.55, QColor(0x6b, 0x5c, 0x8f));
        wall.setColorAt(1.0, QColor(0xc9, 0x82, 0x6e));
        p.fillRect(previewRect, wall);

        // Mini menu bar strip.
        p.fillRect(QRectF(previewRect.left(), previewRect.top(), previewRect.width(), 9.0), QColor(255, 255, 255, 195));

        // Mini app window.
        const QRectF winRect(previewRect.left() + 14.0, previewRect.top() + 20.0, 74.0, 38.0);
        p.setBrush(QColor(255, 255, 255, 235));
        p.setPen(QPen(QColor(0, 0, 0, 45), 0.75));
        p.drawRoundedRect(winRect, 3.0, 3.0);

        // Mini traffic lights.
        const QColor dots[3] = {QColor(0xff, 0x5f, 0x56), QColor(0xff, 0xbd, 0x2e), QColor(0x27, 0xc9, 0x3f)};
        for (int i = 0; i < 3; i++)
        {
            p.setPen(Qt::NoPen);
            p.setBrush(dots[i]);
            p.drawEllipse(QPointF(winRect.left() + 5.5 + i * 5.0, winRect.top() + 4.5), 1.5, 1.5);
        }

        // Miniature banner pill at top-right when Banners style.
        if (has_banner)
        {
            const QRectF banner(previewRect.right() - 52.0, previewRect.top() + 14.0, 46.0, 17.0);
            p.setPen(QPen(QColor(0, 0, 0, 40), 0.75));
            p.setBrush(QColor(255, 255, 255, 240));
            p.drawRoundedRect(banner, 4.0, 4.0);

            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0x00, 0x7a, 0xff));
            p.drawRoundedRect(QRectF(banner.left() + 4.0, banner.top() + 4.0, 9.0, 9.0), 2.0, 2.0);
            p.setBrush(QColor(0x55, 0x55, 0x5a));
            p.drawRoundedRect(QRectF(banner.left() + 16.0, banner.top() + 4.5, 23.0, 2.6), 1.0, 1.0);
            p.setBrush(QColor(0x98, 0x98, 0x9d));
            p.drawRoundedRect(QRectF(banner.left() + 16.0, banner.top() + 9.5, 18.0, 2.2), 1.0, 1.0);
        }

        p.restore();

        // Thin outer edge when unselected.
        if (!selected)
        {
            p.setPen(QPen(QColor(0, 0, 0, 60), 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(previewRect, 6.0, 6.0);
        }

        // Label beneath card.
        QFont f = font();
        f.setBold(selected);
        p.setFont(f);
        p.setPen(selected ? QColor(0x00, 0x7a, 0xff) : palette().windowText().color());
        p.drawText(QRectF(0.0, 76.0, width(), 20.0), Qt::AlignCenter, card_title);
    }

  private:
    QString card_title;
    bool has_banner = false;
};

NotificationsPane::NotificationsPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    const QString table = QStringLiteral("notifications");
    const QString time_format = QStringLiteral("HH:mm");

    const QStringList initial_muted = choices.value(table, QStringLiteral("muted_apps")).toStringList();
    muted_apps = QSet<QString>(initial_muted.begin(), initial_muted.end());

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0xff, 0x3b, 0x30),
        QStringLiteral("preferences-system-notifications"), word("notifications_title", "Notifications"),
        word("notifications_intro",
            "Customize Do Not Disturb, banner timing, alert sounds, and per-application alerts."),
        nullptr, this));

    // --- Section: Do Not Disturb & Banners ----------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("notifications_dnd_heading", "Do Not Disturb & Banners")));
    auto* dnd_card = new SettingsUI::SettingsCard(this);

    dnd_enabled = dnd_card->addToggleRow(word("notifications_dnd_label", "Do Not Disturb"),
        boolChoice(choices, table, QStringLiteral("do_not_disturb"), false),
        word("notifications_dnd_note",
            "Banners and alert sounds are silenced; notifications still appear in Notification Center."));
    connect(dnd_enabled, &QAbstractButton::toggled, this, [this, table](bool on) {
        this->choices.set(table, QStringLiteral("do_not_disturb"), on);
    });

    const bool scheduled = boolChoice(choices, table, QStringLiteral("dnd_schedule"), false);
    dnd_schedule = dnd_card->addToggleRow(word("notifications_dnd_schedule", "Scheduled Do Not Disturb"), scheduled);

    const auto timeBox = [&](const char* key, const char* fallback) {
        const QVariant raw = choices.value(table, QLatin1String(key));
        const QString text = raw.isValid() ? raw.toString() : QString::fromUtf8(fallback);
        auto* edit = new QTimeEdit(QTime::fromString(text, time_format));
        edit->setDisplayFormat(time_format);
        if (!edit->time().isValid())
        {
            edit->setTime(QTime::fromString(QString::fromUtf8(fallback), time_format));
        }
        return edit;
    };
    dnd_from = timeBox("dnd_from", "22:00");
    dnd_until = timeBox("dnd_until", "07:00");

    auto* schedule_host = new QWidget;
    auto* schedule_row = new QHBoxLayout(schedule_host);
    schedule_row->setContentsMargins(0, 0, 0, 0);
    schedule_row->setSpacing(6);
    schedule_row->addWidget(new QLabel(word("notifications_dnd_from", "From")));
    schedule_row->addWidget(dnd_from);
    schedule_row->addWidget(new QLabel(word("notifications_dnd_until", "to")));
    schedule_row->addWidget(dnd_until);
    auto* sched_hours_row = dnd_card->addRow(word("notifications_dnd_hours", "Schedule hours"), schedule_host);
    sched_hours_row->setEnabled(scheduled);
    dnd_from->setEnabled(scheduled);
    dnd_until->setEnabled(scheduled);

    connect(dnd_schedule, &QAbstractButton::toggled, this, [this, table, time_format, sched_hours_row](bool on) {
        sched_hours_row->setEnabled(on);
        dnd_from->setEnabled(on);
        dnd_until->setEnabled(on);
        if (on)
        {
            this->choices.set(table, QStringLiteral("dnd_from"), dnd_from->time().toString(time_format));
            this->choices.set(table, QStringLiteral("dnd_until"), dnd_until->time().toString(time_format));
        }
        this->choices.set(table, QStringLiteral("dnd_schedule"), on);
    });
    connect(dnd_from, &QTimeEdit::timeChanged, this, [this, table, time_format](const QTime& time) {
        this->choices.set(table, QStringLiteral("dnd_from"), time.toString(time_format));
    });
    connect(dnd_until, &QTimeEdit::timeChanged, this, [this, table, time_format](const QTime& time) {
        this->choices.set(table, QStringLiteral("dnd_until"), time.toString(time_format));
    });

    const QVariant chosen_seconds = choices.value(table, QStringLiteral("banner_seconds"));
    banner_slider = stops_slider(
        {2, 3, 4, 5, 7, 10, 15, 20}, chosen_seconds.isValid() ? chosen_seconds.toDouble() : 5, [this, table](double v) {
        this->choices.set(table, QStringLiteral("banner_seconds"), qRound(v));
    });
    dnd_card->addRow(word("banner_time", "Banner duration"),
        with_end_words(banner_slider, word("banner_time_short", "Briefly"), word("banner_time_long", "Long")));

    play_sound = dnd_card->addToggleRow(word("notifications_sound", "Play sound for notifications"),
        boolChoice(choices, table, QStringLiteral("sound"), true));
    connect(play_sound, &QAbstractButton::toggled, this,
        [this, table](bool on) { this->choices.set(table, QStringLiteral("sound"), on); });

    auto* pres_combo = new QComboBox;
    pres_combo->addItem(QStringLiteral("Theme Default"), QString());
    pres_combo->addItem(QStringLiteral("Floating Cards"), QStringLiteral("floating_cards"));
    pres_combo->addItem(QStringLiteral("Push Drawer"), QStringLiteral("push_drawer"));
    const QVariant cur_pres = choices.current(table, QStringLiteral("presentation"));
    const int pres_idx = pres_combo->findData(cur_pres.isValid() ? cur_pres.toString() : QString());
    pres_combo->setCurrentIndex(pres_idx >= 0 ? pres_idx : 0);
    connect(pres_combo, &QComboBox::activated, this, [this, table, pres_combo]() {
        const QString val = pres_combo->currentData().toString();
        if (val.isEmpty())
        {
            const QList<Choices::Key> keys = {{table, QStringLiteral("presentation")}};
            this->choices.remove(keys);
        }
        else
        {
            this->choices.set(table, QStringLiteral("presentation"), val);
        }
    });
    dnd_card->addRow(word("notifications_presentation", "Notification Center style"), pres_combo);

    auto* clock_opens = dnd_card->addToggleRow(
        word("notifications_clock_opens", "Click menu bar clock to open Notification Center"),
        boolChoice(choices, QStringLiteral("panel"), QStringLiteral("clock_opens_notifications"), false));
    connect(clock_opens, &QAbstractButton::toggled, this, [this](bool on) {
        this->choices.set(QStringLiteral("panel"), QStringLiteral("clock_opens_notifications"), on);
    });
    root->addWidget(dnd_card);

    // --- Section: Application Notifications ---------------------------------
    root->addWidget(SettingsUI::makeSectionHeading(word("notifications_apps_header", "Application Notifications")));
    auto* apps_card = new SettingsUI::SettingsCard(this);
    auto* split_host = new QWidget;
    auto* split_row = new QHBoxLayout(split_host);
    split_row->setContentsMargins(0, 0, 0, 0);
    split_row->setSpacing(0);

    source_list = new QListWidget;
    source_list->setFixedSize(215, 240);
    source_list->setIconSize(QSize(20, 20));
    source_list->setUniformItemSizes(true);

    QSet<QString> added_names;
    for (const InstalledApplication& app : installed_applications())
    {
        if (added_names.contains(app.name))
        {
            continue;
        }
        added_names.insert(app.name);
        auto* item = new QListWidgetItem(appIcon(app.icon), app.name, source_list);
        item->setData(RoleKind, QStringLiteral("app"));
        item->setData(RoleAppName, app.name);
        updateAppRowText(app.name, muted_apps.contains(app.name));
    }
    for (const QString& name : initial_muted)
    {
        if (!added_names.contains(name))
        {
            added_names.insert(name);
            auto* item = new QListWidgetItem(
                QIcon::fromTheme(QStringLiteral("application-x-executable")), name, source_list);
            item->setData(RoleKind, QStringLiteral("app"));
            item->setData(RoleAppName, name);
            updateAppRowText(name, true);
        }
    }
    split_row->addWidget(source_list);

    auto* vdiv = new QFrame;
    vdiv->setFixedWidth(1);
    vdiv->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                            .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
    split_row->addWidget(vdiv);

    auto* app_page = new QWidget;
    auto* app_layout = new QVBoxLayout(app_page);
    app_layout->setContentsMargins(18, 16, 18, 16);
    app_layout->setSpacing(12);

    auto* app_header = new QHBoxLayout;
    app_header->setSpacing(10);
    app_icon_label = new QLabel;
    app_icon_label->setFixedSize(32, 32);
    app_name_label = new QLabel;
    QFont title_font = SettingsUI::adjustedFont(app_name_label->font(), 2);
    title_font.setBold(true);
    app_name_label->setFont(title_font);
    app_header->addWidget(app_icon_label);
    app_header->addWidget(app_name_label, 1);
    app_layout->addLayout(app_header);

    auto* style_heading = new QLabel(word("notifications_alert_style", "Alert style"));
    QFont shf = style_heading->font();
    shf.setBold(true);
    style_heading->setFont(shf);
    app_layout->addWidget(style_heading);

    card_none = new AlertStyleCard(word("notifications_style_none", "None"), false);
    card_banners = new AlertStyleCard(word("notifications_style_banners", "Banners"), true);
    connect(card_none, &QPushButton::clicked, this, [this]() {
        if (!selected_app.isEmpty())
        {
            setAppMuted(selected_app, true);
        }
    });
    connect(card_banners, &QPushButton::clicked, this, [this]() {
        if (!selected_app.isEmpty())
        {
            setAppMuted(selected_app, false);
        }
    });

    auto* cards_row = new QHBoxLayout;
    cards_row->setSpacing(14);
    cards_row->addWidget(card_none);
    cards_row->addWidget(card_banners);
    cards_row->addStretch();
    app_layout->addLayout(cards_row);

    app_style_note = new QLabel;
    app_style_note->setWordWrap(true);
    app_style_note->setFont(scaled_font(app_style_note->font(), small_words_scale));
    app_style_note->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    app_layout->addWidget(app_style_note);
    app_layout->addStretch();

    split_row->addWidget(app_page, 1);
    apps_card->addCustomWidget(split_host, 0, 0);
    root->addWidget(apps_card);

    connect(source_list, &QListWidget::currentItemChanged, this,
        [this](QListWidgetItem* current, QListWidgetItem*) { updateSelection(current); });

    if (source_list->count() > 0)
    {
        source_list->setCurrentRow(0);
    }
    else
    {
        app_name_label->setText(QStringLiteral("No applications found"));
        card_none->setVisible(false);
        card_banners->setVisible(false);
    }

    // Watch the user choices file so DND toggles in the top bar or
    // Notification Center reflect immediately.
    const QString choices_file = choices.userChoicesFile();
    watcher = new QFileSystemWatcher(this);
    watcher->addPath(QFileInfo(choices_file).absolutePath());
    auto follow = [this, choices_file]() {
        if (QFileInfo::exists(choices_file) && !watcher->files().contains(choices_file))
        {
            watcher->addPath(choices_file);
        }
        showCurrent();
    };
    follow();
    connect(watcher, &QFileSystemWatcher::fileChanged, this, follow);
    connect(watcher, &QFileSystemWatcher::directoryChanged, this, follow);
}

void NotificationsPane::updateSelection(QListWidgetItem* item)
{
    if (item == nullptr || item->data(RoleKind).toString() != QLatin1String("app"))
    {
        return;
    }

    selected_app = item->data(RoleAppName).toString();
    app_icon_label->setPixmap(item->icon().pixmap(32, 32));
    app_name_label->setText(selected_app);

    const bool is_muted = muted_apps.contains(selected_app);
    const QSignalBlocker b_none(card_none);
    const QSignalBlocker b_banners(card_banners);
    card_none->setChecked(is_muted);
    card_banners->setChecked(!is_muted);
    app_style_note->setText(
        is_muted ? QStringLiteral("Notifications from %1 are muted and will not show banners.").arg(selected_app)
                 : QStringLiteral("Banners appear in the upper-right corner and go away automatically."));
}

void NotificationsPane::updateAppRowText(const QString& appName, bool muted)
{
    for (int i = 0; i < source_list->count(); i++)
    {
        QListWidgetItem* item = source_list->item(i);
        if (item->data(RoleKind).toString() == QLatin1String("app") &&
            item->data(RoleAppName).toString() == appName)
        {
            item->setText(muted ? appName + QStringLiteral("  ·  None") : appName);
            break;
        }
    }
}

void NotificationsPane::setAppMuted(const QString& appName, bool muted)
{
    if (muted)
    {
        muted_apps.insert(appName);
    }
    else
    {
        muted_apps.remove(appName);
    }
    updateAppRowText(appName, muted);
    writeMutedApps();

    const QSignalBlocker b_none(card_none);
    const QSignalBlocker b_banners(card_banners);
    card_none->setChecked(muted);
    card_banners->setChecked(!muted);
    app_style_note->setText(
        muted ? QStringLiteral("Notifications from %1 are muted and will not show banners.").arg(appName)
              : QStringLiteral("Banners appear in the upper-right corner and go away automatically."));
}

void NotificationsPane::writeMutedApps()
{
    QStringList sorted = muted_apps.values();
    sorted.sort(Qt::CaseInsensitive);
    choices.set(QStringLiteral("notifications"), QStringLiteral("muted_apps"), sorted);
}

void NotificationsPane::showCurrent()
{
    const QSignalBlocker dnd_blocker(dnd_enabled);
    const QSignalBlocker sched_blocker(dnd_schedule);
    const QSignalBlocker from_blocker(dnd_from);
    const QSignalBlocker until_blocker(dnd_until);
    const QSignalBlocker sound_blocker(play_sound);

    const QString table = QStringLiteral("notifications");
    const QString time_format = QStringLiteral("HH:mm");

    dnd_enabled->setChecked(currentBoolChoice(choices, table, QStringLiteral("do_not_disturb"), false));
    const bool scheduled = currentBoolChoice(choices, table, QStringLiteral("dnd_schedule"), false);
    dnd_schedule->setChecked(scheduled);
    dnd_from->setEnabled(scheduled);
    dnd_until->setEnabled(scheduled);

    const QVariant from_val = choices.current(table, QStringLiteral("dnd_from"));
    if (from_val.isValid())
    {
        const QTime t = QTime::fromString(from_val.toString(), time_format);
        if (t.isValid())
        {
            dnd_from->setTime(t);
        }
    }
    const QVariant until_val = choices.current(table, QStringLiteral("dnd_until"));
    if (until_val.isValid())
    {
        const QTime t = QTime::fromString(until_val.toString(), time_format);
        if (t.isValid())
        {
            dnd_until->setTime(t);
        }
    }

    play_sound->setChecked(currentBoolChoice(choices, table, QStringLiteral("sound"), true));

    const QVariant muted_val = choices.current(table, QStringLiteral("muted_apps"));
    const QStringList muted = muted_val.isValid() ? muted_val.toStringList() : QStringList();
    muted_apps = QSet<QString>(muted.begin(), muted.end());
    for (int i = 0; i < source_list->count(); i++)
    {
        QListWidgetItem* item = source_list->item(i);
        if (item->data(RoleKind).toString() == QLatin1String("app"))
        {
            const QString app_name = item->data(RoleAppName).toString();
            item->setText(muted_apps.contains(app_name) ? app_name + QStringLiteral("  ·  None") : app_name);
        }
    }

    if (!selected_app.isEmpty())
    {
        const bool is_muted = muted_apps.contains(selected_app);
        const QSignalBlocker b_none(card_none);
        const QSignalBlocker b_banners(card_banners);
        card_none->setChecked(is_muted);
        card_banners->setChecked(!is_muted);
    }
}
