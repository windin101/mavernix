#include "printers-pane.hpp"

#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>

#include "choices.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

static QIcon printer_dot(const QColor& colour)
{
    const int size = 12;
    QPixmap picture(size * 2, size * 2);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(colour.darker(130));
    painter.setBrush(colour);
    painter.drawEllipse(QRectF(4, 4, size * 2 - 8, size * 2 - 8));
    painter.end();
    picture.setDevicePixelRatio(2);
    return QIcon(picture);
}

static QString run_lpstat(const QStringList& args, bool* ok = nullptr)
{
    QProcess proc;
    proc.start(QStringLiteral("lpstat"), args);
    const bool finished = proc.waitForFinished(3000);
    if (ok != nullptr)
    {
        *ok = finished && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    }
    return finished ? QString::fromUtf8(proc.readAllStandardOutput()) : QString();
}

PrintersPane::PrintersPane(Choices& choices, QWidget* parent) : QWidget(parent)
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    setFixedWidth(intro_width_px);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto* trailing_host = new QWidget;
    auto* trailing_row = new QHBoxLayout(trailing_host);
    trailing_row->setContentsMargins(0, 0, 0, 0);
    trailing_row->setSpacing(6);
    auto* refresh_btn = new QPushButton(word("printers_refresh", "Refresh"));
    auto* manage_btn = new QPushButton(word("printers_manage", "Add / Manage…"));
    connect(refresh_btn, &QPushButton::clicked, this, &PrintersPane::refreshPrinters);
    connect(manage_btn, &QPushButton::clicked, this, &PrintersPane::openManageDialog);
    trailing_row->addWidget(refresh_btn);
    trailing_row->addWidget(manage_btn);

    root->addWidget(SettingsUI::makeHeroBanner(QColor(0x8e, 0x8e, 0x93), QStringLiteral("printer"),
        word("printers_title", "Printers & Scanners"),
        word("printers_intro", "Manage CUPS printers, default destination, test pages, and active print queues."),
        trailing_host, this));

    // Main split card: printer list | detail & queue.
    auto* main_card = new SettingsUI::SettingsCard(this);
    auto* split_host = new QWidget;
    auto* row = new QHBoxLayout(split_host);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);

    printer_list = new QListWidget;
    printer_list->setFixedSize(210, 310);
    printer_list->setUniformItemSizes(true);
    connect(printer_list, &QListWidget::currentRowChanged, this, [this](int idx) {
        selected_name = (idx >= 0 && idx < printers.size()) ? printers[idx].name : QString();
        updateDetail();
    });
    row->addWidget(printer_list);

    auto* vdiv = new QFrame;
    vdiv->setFixedWidth(1);
    vdiv->setStyleSheet(QStringLiteral("background-color: %1; border: none;")
                            .arg(SettingsUI::cssRgba(SettingsUI::dividerColor(palette()))));
    row->addWidget(vdiv);

    auto* box = new QWidget;
    auto* box_layout = new QVBoxLayout(box);
    box_layout->setContentsMargins(18, 16, 18, 16);

    empty_label = new QLabel(word("printers_none", "No printers configured."));
    empty_label->setAlignment(Qt::AlignCenter);
    empty_label->setFont(scaled_font(empty_label->font(), small_words_scale));
    empty_label->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    empty_label->setWordWrap(true);
    box_layout->addWidget(empty_label);

    detail_content = new QWidget;
    auto* detail_col = new QVBoxLayout(detail_content);
    detail_col->setContentsMargins(0, 0, 0, 0);
    detail_col->setSpacing(12);

    // Header: large icon + name + status + URI.
    auto* header = new QHBoxLayout;
    header->setSpacing(12);
    icon_label = new QLabel;
    icon_label->setFixedSize(48, 48);
    const QIcon p_icon = QIcon::fromTheme(QStringLiteral("printer"));
    icon_label->setPixmap(p_icon.pixmap(48, 48));
    header->addWidget(icon_label, 0, Qt::AlignTop);

    auto* meta = new QVBoxLayout;
    meta->setSpacing(2);
    name_label = new QLabel;
    QFont name_font = SettingsUI::adjustedFont(name_label->font(), 2);
    name_font.setBold(true);
    name_label->setFont(name_font);
    status_label = new QLabel;
    uri_label = new QLabel;
    uri_label->setFont(scaled_font(uri_label->font(), small_words_scale));
    uri_label->setStyleSheet(
        QStringLiteral("color: %1;").arg(SettingsUI::cssRgba(SettingsUI::mutedTextColor(palette()))));
    uri_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    meta->addWidget(name_label);
    meta->addWidget(status_label);
    meta->addWidget(uri_label);
    header->addLayout(meta, 1);
    detail_col->addLayout(header);

    // Actions row.
    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);
    default_btn = new QPushButton(word("printers_set_default", "Set as Default"));
    pause_btn = new QPushButton(word("printers_pause", "Pause"));
    test_btn = new QPushButton(word("printers_test_page", "Print Test Page"));
    connect(default_btn, &QPushButton::clicked, this, [this]() {
        static const QRegularExpression kPrinterRe(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]*$"));
        if (!selected_name.isEmpty() && kPrinterRe.match(selected_name).hasMatch())
        {
            runAction(QStringLiteral("lpoptions"), {QStringLiteral("-d"), selected_name},
                QStringLiteral("Could not set default printer."));
        }
    });
    connect(pause_btn, &QPushButton::clicked, this, [this]() {
        static const QRegularExpression kPrinterRe(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]*$"));
        if (selected_name.isEmpty() || !kPrinterRe.match(selected_name).hasMatch())
        {
            return;
        }
        bool is_disabled = false;
        for (const PrinterInfo& p : printers)
        {
            if (p.name == selected_name)
            {
                is_disabled = (p.state == QLatin1String("disabled"));
                break;
            }
        }
        const QString absEnable = QStringLiteral("/usr/sbin/cupsenable");
        const QString absDisable = QStringLiteral("/usr/sbin/cupsdisable");
        const QString cmd = is_disabled
                                ? (QFile::exists(absEnable) ? absEnable : QStringLiteral("cupsenable"))
                                : (QFile::exists(absDisable) ? absDisable : QStringLiteral("cupsdisable"));
        runAction(cmd, {selected_name}, QStringLiteral("Could not change printer state."), true);
    });
    connect(test_btn, &QPushButton::clicked, this, [this]() {
        static const QRegularExpression kPrinterRe(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]*$"));
        const QString test_file = QStringLiteral("/usr/share/cups/data/testprint");
        if (!selected_name.isEmpty() && kPrinterRe.match(selected_name).hasMatch() && QFile::exists(test_file))
        {
            runAction(QStringLiteral("lp"), {QStringLiteral("-d"), selected_name, test_file},
                QStringLiteral("Could not print test page."));
        }
    });
    actions->addWidget(default_btn);
    actions->addWidget(pause_btn);
    actions->addWidget(test_btn);
    actions->addStretch();
    detail_col->addLayout(actions);

    // Print queue section.
    auto* queue_label = new QLabel(word("printers_queue", "Active Jobs"));
    QFont qlf = queue_label->font();
    qlf.setBold(true);
    queue_label->setFont(qlf);
    detail_col->addWidget(queue_label);

    jobs_list = new QListWidget;
    jobs_list->setFixedHeight(104);
    detail_col->addWidget(jobs_list);

    auto* job_actions = new QHBoxLayout;
    cancel_job_btn = new QPushButton(word("printers_cancel_job", "Cancel Job"));
    cancel_job_btn->setEnabled(false);
    connect(jobs_list, &QListWidget::currentRowChanged, this,
        [this](int idx) { cancel_job_btn->setEnabled(idx >= 0 && jobs_list->item(idx) != nullptr); });
    connect(cancel_job_btn, &QPushButton::clicked, this, [this]() {
        if (QListWidgetItem* item = jobs_list->currentItem())
        {
            static const QRegularExpression kJobRe(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]*-[0-9]+$"));
            const QString job_id = item->data(Qt::UserRole).toString();
            if (!job_id.isEmpty() && kJobRe.match(job_id).hasMatch())
            {
                runAction(QStringLiteral("cancel"), {job_id}, QStringLiteral("Could not cancel print job."));
            }
        }
    });
    job_actions->addWidget(cancel_job_btn);
    job_actions->addStretch();
    detail_col->addLayout(job_actions);

    problem_label = new QLabel;
    problem_label->setWordWrap(true);
    detail_col->addWidget(problem_label);
    detail_col->addStretch();

    box_layout->addWidget(detail_content);
    row->addWidget(box, 1);

    main_card->addCustomWidget(split_host, 0, 0);
    root->addWidget(main_card);

    refreshPrinters();
}

void PrintersPane::refreshPrinters()
{
    printers.clear();
    problem_label->clear();

    bool p_ok = false;
    const QString p_out = run_lpstat({QStringLiteral("-p")}, &p_ok);
    const QString d_out = run_lpstat({QStringLiteral("-d")});
    const QString v_out = run_lpstat({QStringLiteral("-v")});

    QString default_name;
    const QRegularExpression def_re(QStringLiteral("system default destination:\\s*(\\S+)"));
    if (const auto m = def_re.match(d_out); m.hasMatch())
    {
        default_name = m.captured(1);
    }

    QMap<QString, QString> uris;
    const QRegularExpression uri_re(QStringLiteral("^device for (\\S+):\\s*(.+)$"));
    for (const QString& line : v_out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (const auto m = uri_re.match(line.trimmed()); m.hasMatch())
        {
            uris.insert(m.captured(1), m.captured(2).trimmed());
        }
    }

    const QRegularExpression p_re(QStringLiteral("^printer ([A-Za-z0-9_][A-Za-z0-9_.-]*)\\s+(.+)$"));
    for (const QString& line : p_out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QString trimmed = line.trimmed();
        const auto m = p_re.match(trimmed);
        if (!m.hasMatch())
        {
            continue;
        }
        PrinterInfo info;
        info.name = m.captured(1);
        const QString rest = m.captured(2);
        if (rest.startsWith(QLatin1String("now printing"), Qt::CaseInsensitive))
        {
            info.state = QStringLiteral("printing");
            info.statusText = QStringLiteral("Printing");
        }
        else if (rest.startsWith(QLatin1String("disabled"), Qt::CaseInsensitive))
        {
            info.state = QStringLiteral("disabled");
            info.statusText = QStringLiteral("Paused");
        }
        else
        {
            info.state = QStringLiteral("idle");
            info.statusText = QStringLiteral("Idle");
        }
        info.isDefault = (info.name == default_name);
        info.uri = uris.value(info.name);
        printers.append(info);
    }

    const QSignalBlocker blocker(printer_list);
    printer_list->clear();
    int restore = -1;
    for (int i = 0; i < printers.size(); i++)
    {
        const PrinterInfo& p = printers[i];
        QColor dot_color(QStringLiteral("#34c759"));
        if (p.state == QLatin1String("printing"))
        {
            dot_color = QColor(QStringLiteral("#007aff"));
        }
        else if (p.state == QLatin1String("disabled"))
        {
            dot_color = QColor(QStringLiteral("#ff9500"));
        }
        const QString label = p.isDefault ? p.name + QStringLiteral(" (Default)") : p.name;
        auto* item = new QListWidgetItem(printer_dot(dot_color), label, printer_list);
        item->setData(Qt::UserRole, p.name);
        if (p.name == selected_name)
        {
            restore = i;
        }
    }

    if (!printers.isEmpty())
    {
        const int target = restore >= 0 ? restore : 0;
        printer_list->setCurrentRow(target);
        selected_name = printers[target].name;
    }
    else
    {
        selected_name.clear();
        if (!p_ok)
        {
            empty_label->setText(QStringLiteral("No printers found (CUPS may not be running)."));
        }
        else
        {
            empty_label->setText(QStringLiteral("No printers configured."));
        }
    }
    updateDetail();
}

void PrintersPane::updateDetail()
{
    const PrinterInfo* current = nullptr;
    for (const PrinterInfo& p : printers)
    {
        if (p.name == selected_name)
        {
            current = &p;
            break;
        }
    }
    empty_label->setVisible(current == nullptr);
    detail_content->setVisible(current != nullptr);
    if (current == nullptr)
    {
        return;
    }

    name_label->setText(current->name);
    status_label->setText(current->isDefault ? current->statusText + QStringLiteral("  ·  Default Printer")
                                             : current->statusText);
    uri_label->setText(current->uri.isEmpty() ? QStringLiteral("Unknown device URI") : current->uri);

    default_btn->setEnabled(!current->isDefault);
    pause_btn->setText(current->state == QLatin1String("disabled") ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    test_btn->setEnabled(QFile::exists(QStringLiteral("/usr/share/cups/data/testprint")));
    refreshJobs(current->name);
}

void PrintersPane::refreshJobs(const QString& printerName)
{
    jobs_list->clear();
    cancel_job_btn->setEnabled(false);

    const QString out = run_lpstat({QStringLiteral("-o"), printerName});
    for (const QString& line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        const QString trimmed = line.trimmed();
        const QString job_id = trimmed.section(QLatin1Char(' '), 0, 0);
        if (!job_id.isEmpty())
        {
            auto* item = new QListWidgetItem(trimmed, jobs_list);
            item->setData(Qt::UserRole, job_id);
        }
    }
}

void PrintersPane::runAction(
    const QString& program, const QStringList& args, const QString& fallbackError, bool pkexecFallback)
{
    problem_label->clear();
    auto* proc = new QProcess(this);
    connect(proc, &QProcess::finished, this,
        [this, proc, program, args, fallbackError, pkexecFallback](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (status == QProcess::NormalExit && exitCode == 0)
        {
            refreshPrinters();
            return;
        }
        if (pkexecFallback)
        {
            QStringList pk_args;
            pk_args << program << args;
            runAction(QStringLiteral("pkexec"), pk_args, fallbackError, false);
            return;
        }
        const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
        problem_label->setText(err.isEmpty() ? fallbackError : err);
        refreshPrinters();
    });
    proc->start(program, args);
}

void PrintersPane::openManageDialog()
{
    if (!QStandardPaths::findExecutable(QStringLiteral("system-config-printer")).isEmpty())
    {
        QProcess::startDetached(QStringLiteral("system-config-printer"), {});
        return;
    }
    QProcess::startDetached(QStringLiteral("gio"), {QStringLiteral("open"), QStringLiteral("http://localhost:631")});
}
