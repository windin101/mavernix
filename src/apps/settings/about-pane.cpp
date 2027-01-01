#include "about-pane.hpp"

#include "choices.hpp"
#include "machine.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#ifndef MAVERNIX_VERSION
#define MAVERNIX_VERSION "0.8.2"
#endif

namespace
{

QString prettyDesktopName(const QString& raw)
{
    if (raw.isEmpty())
    {
        return QString();
    }
    QStringList words = raw.split(QLatin1Char('-'), Qt::SkipEmptyParts);
    for (QString& word : words)
    {
        if (!word.isEmpty())
        {
            word[0] = word[0].toUpper();
        }
    }
    return words.join(QLatin1Char(' '));
}

QColor parseColorOr(const QString& text, const QColor& fallback)
{
    const QColor c(text);
    return c.isValid() ? c : fallback;
}

QPixmap makeComputerBadge(const QVariantMap& backgroundSpec, int size)
{
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);

    QLinearGradient grad(0, 0, size, size);
    const QVariantList gradientStops = backgroundSpec.value(QStringLiteral("gradient")).toList();
    if (gradientStops.size() >= 2)
    {
        grad.setColorAt(0.0, parseColorOr(gradientStops.first().toString(), QColor(0x3a, 0x6b, 0x9f)));
        grad.setColorAt(1.0, parseColorOr(gradientStops.last().toString(), QColor(0x1f, 0x3b, 0x5c)));
    }
    else
    {
        const QColor base = parseColorOr(
            backgroundSpec.value(QStringLiteral("color")).toString(), QColor(0x3a, 0x6b, 0x9f));
        grad.setColorAt(0.0, base.lighter(118));
        grad.setColorAt(1.0, base.darker(122));
    }

    p.setPen(QPen(QColor(255, 255, 255, 72), 1.5));
    p.setBrush(grad);
    p.drawEllipse(QRectF(1.0, 1.0, size - 2.0, size - 2.0));

    // Minimal white monitor silhouette.
    p.setPen(QPen(Qt::white, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(QColor(255, 255, 255, 36));
    const QRectF screenRect(size * 0.24, size * 0.28, size * 0.52, size * 0.34);
    p.drawRoundedRect(screenRect, 3.0, 3.0);

    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(size * 0.50, size * 0.62), QPointF(size * 0.50, size * 0.72));
    p.drawLine(QPointF(size * 0.38, size * 0.72), QPointF(size * 0.62, size * 0.72));
    p.end();
    return pm;
}

QFrame* makeCard(QWidget* parent)
{
    auto* card = new QFrame(parent);
    card->setFrameShape(QFrame::StyledPanel);
    card->setFrameShadow(QFrame::Plain);
    const QPalette pal = parent != nullptr ? parent->palette() : QApplication::palette();
    card->setStyleSheet(
        QStringLiteral(
            "QFrame#aboutCard { background-color: %1; border: 1px solid %2; border-radius: 12px; }"
            "QFrame#aboutCard QLabel { border: none; background: transparent; }"
            "QFrame#aboutCard QProgressBar { border: none; border-radius: 4px;"
            " background-color: %3; text-align: center; }"
            "QFrame#aboutCard QProgressBar::chunk { background-color: palette(highlight); border-radius: 4px; }")
            .arg(SettingsUI::cssRgba(SettingsUI::cardColor(pal)),
                SettingsUI::cssRgba(SettingsUI::cardBorderColor(pal)),
                SettingsUI::cssRgba(SettingsUI::isDarkPalette(pal) ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 22))));
    card->setObjectName(QStringLiteral("aboutCard"));
    return card;
}

QFrame* makeDivider()
{
    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFixedHeight(1);
    line->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                            .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(QApplication::palette()))));
    return line;
}

QWidget* makeSectionHeader(const QString& title, const QString& actionText = QString(),
    const std::function<void()>& onAction = {})
{
    auto* row_widget = new QWidget;
    auto* row = new QHBoxLayout(row_widget);
    row->setContentsMargins(4, 2, 4, 0);
    row->setSpacing(8);

    auto* label = new QLabel(title);
    QFont f = label->font();
    f.setBold(true);
    label->setFont(f);
    row->addWidget(label);
    row->addStretch();

    if (!actionText.isEmpty() && onAction)
    {
        auto* btn = new QPushButton(actionText);
        QObject::connect(btn, &QPushButton::clicked, row_widget, onAction);
        row->addWidget(btn);
    }
    return row_widget;
}

void addKeyValueRow(QVBoxLayout* cardLayout, bool& hasRows, const QString& labelText, const QString& valueText)
{
    if (valueText.trimmed().isEmpty())
    {
        return;
    }
    if (hasRows)
    {
        cardLayout->addWidget(makeDivider());
    }
    hasRows = true;

    auto* row = new QHBoxLayout;
    row->setContentsMargins(16, 10, 16, 10);
    row->setSpacing(12);

    auto* key = new QLabel(labelText);
    key->setFixedWidth(132);
    QFont kf = key->font();
    kf.setBold(true);
    key->setFont(kf);
    key->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    row->addWidget(key, 0, Qt::AlignTop);

    auto* val = new QLabel(valueText);
    val->setWordWrap(true);
    val->setTextInteractionFlags(Qt::TextSelectableByMouse);
    val->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    row->addWidget(val, 1);

    cardLayout->addLayout(row);
}

QList<QPair<QString, QString>> activeNetworkInterfaces()
{
    QList<QPair<QString, QString>> result;
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces())
    {
        const QNetworkInterface::InterfaceFlags flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack))
        {
            continue;
        }
        QStringList ipv4;
        for (const QNetworkAddressEntry& entry : iface.addressEntries())
        {
            const QHostAddress ip = entry.ip();
            if (ip.protocol() == QAbstractSocket::IPv4Protocol && !ip.isLoopback())
            {
                ipv4.append(ip.toString());
            }
        }
        if (ipv4.isEmpty())
        {
            continue;
        }
        const QString name =
            iface.humanReadableName().isEmpty() ? iface.name() : iface.humanReadableName();
        result.append({name, ipv4.join(QStringLiteral(", "))});
    }
    return result;
}

QString formatGpuLine(const QVariantMap& gpu, bool showPrimary)
{
    QString text = gpu.value(QStringLiteral("name")).toString();
    const double vram_gb = gpu.value(QStringLiteral("vram_gb")).toDouble();
    const QString driver = gpu.value(QStringLiteral("driver")).toString();
    QStringList details;
    if (vram_gb > 0.0)
    {
        QString vram = QString::number(vram_gb, 'f', 1);
        if (vram.endsWith(QLatin1String(".0")))
        {
            vram.chop(2);
        }
        details.append(QStringLiteral("%1 GB VRAM").arg(vram));
    }
    if (!driver.isEmpty())
    {
        details.append(driver);
    }
    if (showPrimary && gpu.value(QStringLiteral("boot_vga")).toBool())
    {
        details.append(QStringLiteral("Primary"));
    }
    if (!details.isEmpty())
    {
        text += QStringLiteral(" (%1)").arg(details.join(QStringLiteral(", ")));
    }
    return text;
}

void clearLayout(QLayout* layout)
{
    while (QLayoutItem* item = layout->takeAt(0))
    {
        if (QWidget* w = item->widget())
        {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
            delete item;
        }
        else if (QLayout* child = item->layout())
        {
            clearLayout(child);
            delete child; // QLayout inherits QLayoutItem (child == item)
        }
        else
        {
            delete item;
        }
    }
}

} // namespace

AboutPane::AboutPane(Choices& choices, QWidget* parent) : QWidget(parent), choices(choices)
{
    setFixedWidth(intro_width_px);
    content_layout = new QVBoxLayout(this);
    content_layout->setContentsMargins(0, 0, 0, 0);
    content_layout->setSpacing(12);
    populate();
}

void AboutPane::copySystemReport()
{
    Machine machine;
    QStringList net_lines;
    for (const auto& [name, addrs] : activeNetworkInterfaces())
    {
        net_lines.append(QStringLiteral("%1: %2").arg(name, addrs));
    }
    const QString report = machine.formatSystemReport(
        prettyDesktopName(choices.runningDesktop()), QStringLiteral(MAVERNIX_VERSION), net_lines);
    if (QClipboard* clipboard = QApplication::clipboard())
    {
        clipboard->setText(report);
    }
    if (copy_button != nullptr)
    {
        copy_button->setText(QStringLiteral("Copied ✓"));
        QPointer<QPushButton> btn = copy_button;
        QTimer::singleShot(2000, this, [btn]() {
            if (btn != nullptr)
            {
                btn->setText(QStringLiteral("Copy System Report"));
            }
        });
    }
}

void AboutPane::populate()
{
    clearLayout(content_layout);
    Machine machine;

    const QString host = machine.hostName();
    const QString model = machine.computer();
    const QString board = machine.motherboard();
    const QString os_name = machine.osName();
    const QString os_ver = machine.osVersion();
    const QString kernel = machine.kernel();
    const QString desktop = prettyDesktopName(choices.runningDesktop());
    const QVariantMap desktop_bg = choices.themeTable(QStringLiteral("desktop"))
                                       .value(QStringLiteral("background"))
                                       .toMap();

    // --- Hero Card ---
    auto* hero_card = makeCard(this);
    auto* hero_row = new QHBoxLayout(hero_card);
    hero_row->setContentsMargins(16, 16, 16, 16);
    hero_row->setSpacing(14);

    auto* badge = new QLabel;
    badge->setFixedSize(56, 56);
    badge->setPixmap(makeComputerBadge(desktop_bg, 56));
    hero_row->addWidget(badge, 0, Qt::AlignVCenter);

    auto* hero_text = new QVBoxLayout;
    hero_text->setSpacing(2);

    auto* title = new QLabel(!host.isEmpty() ? host : (!model.isEmpty() ? model : QStringLiteral("This Computer")));
    QFont tf = SettingsUI::adjustedFont(title->font(), 3);
    tf.setBold(true);
    title->setFont(tf);
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hero_text->addWidget(title);

    const QString subtitle_text = !model.isEmpty() ? model : board;
    if (!subtitle_text.isEmpty() && subtitle_text != title->text())
    {
        auto* subtitle = new QLabel(subtitle_text);
        subtitle->setTextInteractionFlags(Qt::TextSelectableByMouse);
        hero_text->addWidget(subtitle);
    }

    QString os_summary = os_name;
    if (!os_ver.isEmpty())
    {
        os_summary += QLatin1Char(' ') + os_ver;
    }
    if (!kernel.isEmpty())
    {
        os_summary += QStringLiteral(" · Kernel %1").arg(kernel);
    }
    auto* os_note = new QLabel(os_summary);
    os_note->setFont(scaled_font(os_note->font(), small_words_scale));
    os_note->setTextInteractionFlags(Qt::TextSelectableByMouse);
    hero_text->addWidget(os_note);
    hero_row->addLayout(hero_text, 1);

    auto* btn_col = new QVBoxLayout;
    btn_col->setSpacing(6);

    auto* copy_btn = new QPushButton(QStringLiteral("Copy System Report"));
    copy_button = copy_btn;
    connect(copy_btn, &QPushButton::clicked, this, &AboutPane::copySystemReport);
    btn_col->addWidget(copy_btn);

    auto* refresh_btn = new QPushButton(QStringLiteral("Refresh"));
    connect(refresh_btn, &QPushButton::clicked, this, &AboutPane::populate);
    btn_col->addWidget(refresh_btn);

    auto* update_btn = new QPushButton(QStringLiteral("Software Update\u2026"));
    connect(update_btn, &QPushButton::clicked, this, [this]() { emit openPaneRequested(QStringLiteral("updates")); });
    btn_col->addWidget(update_btn);

    hero_row->addLayout(btn_col);
    content_layout->addWidget(hero_card);

    // --- Hardware Card ---
    content_layout->addWidget(makeSectionHeader(QStringLiteral("Hardware")));
    auto* hw_card = makeCard(this);
    auto* hw_layout = new QVBoxLayout(hw_card);
    hw_layout->setContentsMargins(0, 0, 0, 0);
    hw_layout->setSpacing(0);
    bool hw_has_rows = false;

    addKeyValueRow(hw_layout, hw_has_rows, QStringLiteral("Model"), model);
    if (!board.isEmpty() && board != model)
    {
        addKeyValueRow(hw_layout, hw_has_rows, QStringLiteral("Motherboard"), board);
    }
    addKeyValueRow(hw_layout, hw_has_rows, QStringLiteral("Firmware / BIOS"), machine.biosVersion());

    QString cpu_text = machine.processor();
    QStringList cpu_parts;
    const QString topology = machine.cpuTopology();
    const QString arch = machine.architecture();
    if (!topology.isEmpty())
    {
        cpu_parts.append(topology);
    }
    if (!arch.isEmpty())
    {
        cpu_parts.append(arch);
    }
    if (!cpu_parts.isEmpty())
    {
        cpu_text = cpu_text.isEmpty() ? cpu_parts.join(QStringLiteral(", "))
                                      : QStringLiteral("%1\n%2").arg(cpu_text, cpu_parts.join(QStringLiteral(" · ")));
    }
    addKeyValueRow(hw_layout, hw_has_rows, QStringLiteral("Processor"), cpu_text);

    const QVariantMap mem = machine.memoryDetails();
    QString mem_text = mem.value(QStringLiteral("total_text")).toString();
    const double mem_total_gb = mem.value(QStringLiteral("total_gb")).toDouble();
    if (mem_total_gb > 0.0)
    {
        mem_text += QStringLiteral("\n%1 GB used of %2 GB")
                        .arg(QString::number(mem.value(QStringLiteral("used_gb")).toDouble(), 'f', 1),
                            QString::number(mem_total_gb, 'f', 1));
    }
    addKeyValueRow(hw_layout, hw_has_rows, QStringLiteral("Memory"), mem_text);

    const QVariantList gpus = machine.graphicsDevices();
    for (int i = 0; i < gpus.size(); ++i)
    {
        const QString label = (gpus.size() == 1)
            ? QStringLiteral("Graphics")
            : QStringLiteral("Graphics %1").arg(i + 1);
        addKeyValueRow(hw_layout, hw_has_rows, label, formatGpuLine(gpus.at(i).toMap(), gpus.size() > 1));
    }
    if (hw_has_rows)
    {
        content_layout->addWidget(hw_card);
    }
    else
    {
        hw_card->deleteLater();
    }

    // --- Software & Session Card ---
    content_layout->addWidget(makeSectionHeader(QStringLiteral("Software & Session")));
    auto* sw_card = makeCard(this);
    auto* sw_layout = new QVBoxLayout(sw_card);
    sw_layout->setContentsMargins(0, 0, 0, 0);
    sw_layout->setSpacing(0);
    bool sw_has_rows = false;

    QString os_full = os_name;
    if (!os_ver.isEmpty())
    {
        os_full += QLatin1Char(' ') + os_ver;
    }
    addKeyValueRow(sw_layout, sw_has_rows, QStringLiteral("Operating System"), os_full);
    addKeyValueRow(sw_layout, sw_has_rows, QStringLiteral("Kernel"), kernel);
    QString desktop_text = QStringLiteral("Mavernix %1").arg(QStringLiteral(MAVERNIX_VERSION));
    if (!desktop.isEmpty())
    {
        desktop_text += QStringLiteral(" (%1)").arg(desktop);
    }
    addKeyValueRow(sw_layout, sw_has_rows, QStringLiteral("Desktop"), desktop_text);
    addKeyValueRow(sw_layout, sw_has_rows, QStringLiteral("Display Server"), machine.displayServer());
    addKeyValueRow(sw_layout, sw_has_rows, QStringLiteral("Host Name"), host);
    addKeyValueRow(sw_layout, sw_has_rows, QStringLiteral("Uptime"), machine.uptime());
    content_layout->addWidget(sw_card);

    // --- Displays Card ---
    const QVariantList display_list = machine.displays();
    if (!display_list.isEmpty())
    {
        content_layout->addWidget(makeSectionHeader(
            QStringLiteral("Displays"), QStringLiteral("Display Settings…"),
            [this]() { emit openPaneRequested(QStringLiteral("display")); }));
        auto* disp_card = makeCard(this);
        auto* disp_layout = new QVBoxLayout(disp_card);
        disp_layout->setContentsMargins(0, 0, 0, 0);
        disp_layout->setSpacing(0);

        for (int i = 0; i < display_list.size(); ++i)
        {
            if (i > 0)
            {
                disp_layout->addWidget(makeDivider());
            }
            const QVariantMap d = display_list.at(i).toMap();
            const double dpr = d.value(QStringLiteral("device_pixel_ratio"), 1.0).toDouble();
            const int inches = d.value(QStringLiteral("diagonal_inches")).toInt();
            const double hz = d.value(QStringLiteral("refresh_rate")).toDouble();

            auto* row = new QVBoxLayout;
            row->setContentsMargins(16, 11, 16, 11);
            row->setSpacing(2);

            QString dtitle = d.value(QStringLiteral("title")).toString();
            if (dpr > 1.0)
            {
                dtitle += QStringLiteral(" (Retina)");
            }
            auto* name_lbl = new QLabel(dtitle);
            QFont nf = name_lbl->font();
            nf.setBold(true);
            name_lbl->setFont(nf);
            name_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            row->addWidget(name_lbl);

            QString detail = QStringLiteral("%1 × %2")
                                 .arg(d.value(QStringLiteral("pixel_width")).toInt())
                                 .arg(d.value(QStringLiteral("pixel_height")).toInt());
            if (dpr > 1.0)
            {
                detail += QStringLiteral(" (%1 × %2 logical)")
                              .arg(d.value(QStringLiteral("logical_width")).toInt())
                              .arg(d.value(QStringLiteral("logical_height")).toInt());
            }
            if (hz > 0.0)
            {
                detail += QStringLiteral(" @ %1 Hz").arg(qRound(hz));
            }
            if (inches > 0)
            {
                detail += QStringLiteral(" · %1-inch").arg(inches);
            }
            auto* detail_lbl = new QLabel(detail);
            detail_lbl->setFont(scaled_font(detail_lbl->font(), small_words_scale));
            detail_lbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
            row->addWidget(detail_lbl);

            disp_layout->addLayout(row);
        }
        content_layout->addWidget(disp_card);
    }

    // --- Storage Card ---
    const QVariantList volumes = machine.storageVolumes();
    if (!volumes.isEmpty())
    {
        content_layout->addWidget(makeSectionHeader(QStringLiteral("Storage")));
        auto* storage_card = makeCard(this);
        auto* storage_layout = new QVBoxLayout(storage_card);
        storage_layout->setContentsMargins(0, 0, 0, 0);
        storage_layout->setSpacing(0);

        for (int i = 0; i < volumes.size(); ++i)
        {
            if (i > 0)
            {
                storage_layout->addWidget(makeDivider());
            }
            const QVariantMap v = volumes.at(i).toMap();
            const bool mounted = v.value(QStringLiteral("mounted")).toBool();
            const bool is_startup = v.value(QStringLiteral("is_startup")).toBool();
            const double total_gb = v.value(QStringLiteral("total_gb")).toDouble();
            const double avail_gb = v.value(QStringLiteral("available_gb")).toDouble();
            const double used_gb = v.value(QStringLiteral("used_gb")).toDouble();
            const double used_fraction = v.value(QStringLiteral("used_fraction")).toDouble();
            const QString mount_point = v.value(QStringLiteral("mount_point")).toString();
            const QString fs_type = v.value(QStringLiteral("fs_type")).toString();
            const QString vol_model = v.value(QStringLiteral("model")).toString();
            const QString vol_name = v.value(QStringLiteral("name")).toString();
            const QString device = v.value(QStringLiteral("device")).toString();

            auto* block = new QVBoxLayout;
            block->setContentsMargins(16, 11, 16, 11);
            block->setSpacing(6);

            auto* top_row = new QHBoxLayout;
            top_row->setSpacing(8);
            QString heading = vol_name.isEmpty() ? QStringLiteral("Storage") : vol_name;
            if (is_startup)
            {
                heading += QStringLiteral("  ·  Startup Disk");
            }
            auto* name_lbl = new QLabel(heading);
            QFont nf = name_lbl->font();
            nf.setBold(true);
            name_lbl->setFont(nf);
            top_row->addWidget(name_lbl);
            top_row->addStretch();

            const QString size_text = mounted
                ? QStringLiteral("%1 available of %2")
                      .arg(Machine::formatStorageSize(avail_gb), Machine::formatStorageSize(total_gb))
                : QStringLiteral("%1 (Not Mounted)").arg(Machine::formatStorageSize(total_gb));
            auto* size_lbl = new QLabel(size_text);
            size_lbl->setFont(scaled_font(size_lbl->font(), small_words_scale));
            top_row->addWidget(size_lbl);
            block->addLayout(top_row);

            auto* bar = new QProgressBar;
            bar->setFixedHeight(8);
            bar->setRange(0, 1000);
            bar->setTextVisible(false);
            bar->setValue(mounted ? qBound(0, qRound(used_fraction * 1000.0), 1000) : 0);
            block->addWidget(bar);

            auto* bottom_row = new QHBoxLayout;
            bottom_row->setSpacing(8);
            QString sub;
            if (mounted)
            {
                sub = QStringLiteral("%1 used · %2").arg(Machine::formatStorageSize(used_gb), mount_point);
                if (!fs_type.isEmpty())
                {
                    sub += QStringLiteral(" (%1)").arg(fs_type);
                }
                if (!vol_model.isEmpty() && vol_model != vol_name)
                {
                    sub += QStringLiteral(" · %1").arg(vol_model);
                }
            }
            else
            {
                sub = QStringLiteral("Unmounted disk · %1").arg(device);
            }
            auto* sub_lbl = new QLabel(sub);
            sub_lbl->setFont(scaled_font(sub_lbl->font(), small_words_scale));
            sub_lbl->setWordWrap(true);
            bottom_row->addWidget(sub_lbl, 1);

            if (mounted && !mount_point.isEmpty())
            {
                auto* open_btn = new QPushButton(QStringLiteral("Open"));
                connect(open_btn, &QPushButton::clicked, this, [mount_point]() {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(mount_point));
                });
                bottom_row->addWidget(open_btn, 0, Qt::AlignRight);
            }
            block->addLayout(bottom_row);
            storage_layout->addLayout(block);
        }
        content_layout->addWidget(storage_card);
    }

    // --- Network Card ---
    const auto interfaces = activeNetworkInterfaces();
    content_layout->addWidget(makeSectionHeader(
        QStringLiteral("Network"), QStringLiteral("Network Settings…"),
        [this]() { emit openPaneRequested(QStringLiteral("network")); }));
    auto* net_card = makeCard(this);
    auto* net_layout = new QVBoxLayout(net_card);
    net_layout->setContentsMargins(0, 0, 0, 0);
    net_layout->setSpacing(0);
    bool net_has_rows = false;
    for (const auto& [name, addrs] : interfaces)
    {
        addKeyValueRow(net_layout, net_has_rows, name, addrs);
    }
    if (!net_has_rows)
    {
        addKeyValueRow(net_layout, net_has_rows, QStringLiteral("Status"), QStringLiteral("No active IPv4 connection"));
    }
    content_layout->addWidget(net_card);
}
