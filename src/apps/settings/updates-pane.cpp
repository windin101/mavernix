#include "updates-pane.hpp"

#include "choices.hpp"
#include "machine.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace
{

QPixmap makeUpdateEmblem(const QColor& accent, int size)
{
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF circle(1.0, 1.0, size - 2.0, size - 2.0);
    QLinearGradient grad(circle.topLeft(), circle.bottomRight());
    grad.setColorAt(0.0, accent.lighter(128));
    grad.setColorAt(1.0, accent.darker(118));
    p.setPen(QPen(QColor(0, 0, 0, 28), 1.0));
    p.setBrush(grad);
    p.drawEllipse(circle);

    // Subtle specular highlight
    QLinearGradient gloss(circle.topLeft(), QPointF(circle.center().x(), circle.center().y()));
    gloss.setColorAt(0.0, QColor(255, 255, 255, 85));
    gloss.setColorAt(1.0, QColor(255, 255, 255, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(gloss);
    p.drawEllipse(circle.adjusted(3.0, 2.0, -3.0, -size * 0.44));

    // Crisp circular sync arrows
    const qreal cx = size / 2.0;
    const qreal cy = size / 2.0;
    const qreal r = size * 0.24;
    QPen arrowPen(Qt::white, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(arrowPen);
    p.setBrush(Qt::NoBrush);
    const QRectF arcRect(cx - r, cy - r, r * 2.0, r * 2.0);
    p.drawArc(arcRect, 35 * 16, 130 * 16);
    p.drawArc(arcRect, 215 * 16, 130 * 16);

    // Arrowheads
    auto drawHead = [&](qreal x, qreal y, qreal dx1, qreal dy1, qreal dx2, qreal dy2) {
        p.drawLine(QPointF(x, y), QPointF(x + dx1, y + dy1));
        p.drawLine(QPointF(x, y), QPointF(x + dx2, y + dy2));
    };
    drawHead(cx - r * 0.94, cy - r * 0.28, -2.8, -5.0, 4.8, -2.8);
    drawHead(cx + r * 0.94, cy + r * 0.28, 2.8, 5.0, -4.8, 2.8);

    p.end();
    return pm;
}

QString formatLastChecked(qint64 epoch)
{
    if (epoch <= 0)
    {
        return QStringLiteral("Never checked");
    }
    const QDateTime dt = QDateTime::fromSecsSinceEpoch(epoch);
    const qint64 secsAgo = QDateTime::currentSecsSinceEpoch() - epoch;
    if (secsAgo < 60)
    {
        return QStringLiteral("Just now");
    }
    if (secsAgo < 3600)
    {
        return QStringLiteral("%1m ago").arg(secsAgo / 60);
    }
    if (dt.date() == QDate::currentDate())
    {
        return QStringLiteral("Today at %1").arg(dt.toString(QStringLiteral("h:mm AP")));
    }
    return dt.toString(QStringLiteral("MMM d, h:mm AP"));
}

void clearLayout(QLayout* layout)
{
    if (!layout)
    {
        return;
    }
    while (QLayoutItem* item = layout->takeAt(0))
    {
        if (QWidget* w = item->widget())
        {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
            delete item;
        }
        else if (QLayout* sub = item->layout())
        {
            clearLayout(sub);
            delete sub; // QLayout inherits QLayoutItem (sub == item)
        }
        else
        {
            delete item;
        }
    }
}

} // namespace

UpdatesPane::UpdatesPane(Choices& choices, QWidget* parent)
    : QWidget(parent), choices(choices), m_manager(this)
{
    m_prefs = PkgBackend::loadUpdatePrefs();
    m_lastResult = PkgBackend::loadCachedUpdateStatus();
    m_rebootRequired = m_lastResult.rebootRequired || PkgBackend::detectRunningKernelMismatch();

    connect(&m_manager, &PkgBackend::PkgUpdateManager::checkStarted, this, [this]() {
        m_checking = true;
        refreshHeroSummary();
    });
    connect(&m_manager, &PkgBackend::PkgUpdateManager::checkFinished, this,
            [this](const PkgBackend::UpdateCheckResult& result) {
                m_checking = false;
                m_lastResult = result;
                m_rebootRequired = result.rebootRequired || PkgBackend::detectRunningKernelMismatch();
                if (!result.errors.isEmpty())
                {
                    if (m_preserveErrorOnNextCheck && !m_activeErrors.isEmpty())
                    {
                        QVector<PkgBackend::PkgErrorInfo> combined = m_activeErrors;
                        combined += result.errors;
                        showErrorCard(QStringLiteral("Update finished with errors"), combined);
                    }
                    else
                    {
                        showErrorCard(QStringLiteral("Update check reported errors"), result.errors);
                    }
                }
                else if (!m_preserveErrorOnNextCheck)
                {
                    hideErrorCard();
                }
                m_preserveErrorOnNextCheck = false;
                refreshHeroSummary();
                rebuildDetailsList();
                if (m_restartCard)
                {
                    m_restartCard->setVisible(m_rebootRequired);
                }
                emit updateCountChanged(result.items.size());
            });

    connect(&m_manager, &PkgBackend::PkgUpdateManager::operationStarted, this, [this](const QString& title) {
        m_updating = true;
        m_preserveErrorOnNextCheck = false;
        hideErrorCard();
        m_liveLogEdit->clear();
        m_progressPhase->setText(title);
        m_progressBar->setRange(0, 0);
        m_progressCard->setVisible(true);
        m_updateNowBtn->setEnabled(false);
        m_checkNowBtn->setEnabled(false);
        setRowUpdateButtonsEnabled(false);
    });
    connect(&m_manager, &PkgBackend::PkgUpdateManager::operationProgress, this,
            [this](const QString& phase, int percent) {
                m_progressPhase->setText(phase);
                if (percent < 0)
                {
                    m_progressBar->setRange(0, 0);
                }
                else
                {
                    m_progressBar->setRange(0, 100);
                    m_progressBar->setValue(percent);
                }
            });
    connect(&m_manager, &PkgBackend::PkgUpdateManager::operationOutput, this, &UpdatesPane::appendLogLine);
    connect(&m_manager, &PkgBackend::PkgUpdateManager::operationFinished, this,
            [this](bool ok, const PkgBackend::PkgErrorInfo& error, bool rebootRequired) {
                m_updating = false;
                m_progressCard->setVisible(false);
                m_updateNowBtn->setEnabled(true);
                m_checkNowBtn->setEnabled(true);
                setRowUpdateButtonsEnabled(true);
                if (rebootRequired)
                {
                    m_rebootRequired = true;
                    if (m_restartCard)
                    {
                        m_restartCard->setVisible(true);
                    }
                }
                if (!ok)
                {
                    QVector<PkgBackend::PkgErrorInfo> errs = m_manager.lastOperationErrors();
                    if (errs.isEmpty())
                    {
                        errs.push_back(error);
                    }
                    showErrorCard(error.title.isEmpty() ? QStringLiteral("Update failed") : error.title, errs);
                    refreshHeroSummary();
                    if (m_manager.lastOperationHadPartialSuccess())
                    {
                        m_preserveErrorOnNextCheck = true;
                        startCheck();
                    }
                    return;
                }
                startCheck();
            });

    populate();

    // Auto-check on first open if cache is stale or empty.
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const bool stale = (m_lastResult.checkedEpoch <= 0) ||
                       (m_prefs.autoCheck && (now - m_lastResult.checkedEpoch) > m_prefs.checkIntervalHours * 3600LL);
    if (stale)
    {
        QTimer::singleShot(250, this, &UpdatesPane::startCheck);
    }
}

QString UpdatesPane::buildOsSummary() const
{
    Machine machine;
    QString os = machine.osName();
    if (os.isEmpty())
    {
        os = QStringLiteral("Arch Linux");
    }
    const QString ver = machine.osVersion();
    const QString kernel = machine.kernel();
    QString out = os;
    if (!ver.isEmpty())
    {
        out += QLatin1Char(' ') + ver;
    }
    if (!kernel.isEmpty())
    {
        out += QStringLiteral(" \u00B7 Kernel %1").arg(kernel);
    }
    return out;
}

void UpdatesPane::populate()
{
    const QPalette pal = palette();
    const bool dark = SettingsUI::isDarkPalette(pal);
    const QString divCss = SettingsUI::cssRgba(SettingsUI::dividerColor(pal));
    const QString mutedCss = SettingsUI::cssRgba(SettingsUI::mutedTextColor(pal));
    const QColor accent = pal.color(QPalette::Highlight).isValid()
                              ? pal.color(QPalette::Highlight)
                              : QColor(0x00, 0x7a, 0xff);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    setFixedWidth(intro_width_px);

    // --- Hero Update Card (matches macOS Tahoe Software Update layout) ---
    auto* heroCard = new SettingsUI::SettingsCard(this);
    auto* heroBody = new QWidget(heroCard);
    auto* heroLay = new QVBoxLayout(heroBody);
    heroLay->setContentsMargins(0, 0, 0, 0);
    heroLay->setSpacing(10);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(12);

    auto* emblem = new QLabel(heroBody);
    emblem->setFixedSize(48, 48);
    emblem->setPixmap(makeUpdateEmblem(accent, 48));
    topRow->addWidget(emblem, 0, Qt::AlignVCenter);

    auto* titleCol = new QVBoxLayout();
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    m_heroTitle = new QLabel(heroBody);
    QFont tf = SettingsUI::adjustedFont(m_heroTitle->font(), 2);
    tf.setBold(true);
    m_heroTitle->setFont(tf);
    titleCol->addWidget(m_heroTitle);

    m_heroSub = new QLabel(heroBody);
    m_heroSub->setFont(SettingsUI::adjustedFont(m_heroSub->font(), -1));
    m_heroSub->setStyleSheet(QStringLiteral("color: %1;").arg(mutedCss));
    titleCol->addWidget(m_heroSub);
    topRow->addLayout(titleCol, 1);

    m_checkNowBtn = new QPushButton(QStringLiteral("Check Now"), heroBody);
    m_checkNowBtn->setCursor(Qt::PointingHandCursor);
    connect(m_checkNowBtn, &QPushButton::clicked, this, &UpdatesPane::startCheck);
    topRow->addWidget(m_checkNowBtn);

    m_updateNowBtn = new QPushButton(QStringLiteral("Update Now"), heroBody);
    m_updateNowBtn->setDefault(true);
    m_updateNowBtn->setCursor(Qt::PointingHandCursor);
    connect(m_updateNowBtn, &QPushButton::clicked, this, &UpdatesPane::startUpdateAll);
    topRow->addWidget(m_updateNowBtn);

    heroLay->addLayout(topRow);

    auto* sep1 = new QFrame(heroBody);
    sep1->setFixedHeight(1);
    sep1->setStyleSheet(QStringLiteral("background-color: %1; border: none;").arg(divCss));
    heroLay->addWidget(sep1);

    m_heroDesc = new QLabel(heroBody);
    m_heroDesc->setWordWrap(true);
    m_heroDesc->setStyleSheet(QStringLiteral("font-size: 12px; color: %1;").arg(mutedCss));
    heroLay->addWidget(m_heroDesc);

    auto* infoRow = new QHBoxLayout();
    infoRow->addStretch(1);
    m_moreInfoBtn = new QPushButton(QStringLiteral("More Info\u2026"), heroBody);
    m_moreInfoBtn->setFlat(true);
    m_moreInfoBtn->setCursor(Qt::PointingHandCursor);
    m_moreInfoBtn->setStyleSheet(
        QStringLiteral("QPushButton { color: %1; background: transparent; border: none; font-size: 12px; font-weight: 600; }")
            .arg(accent.name(QColor::HexRgb)));
    connect(m_moreInfoBtn, &QPushButton::clicked, this, [this]() {
        m_moreInfoExpanded = !m_moreInfoExpanded;
        if (m_detailsCard)
        {
            m_detailsCard->setVisible(m_moreInfoExpanded);
        }
        m_moreInfoBtn->setText(m_moreInfoExpanded ? QStringLiteral("Hide Details") : QStringLiteral("More Info\u2026"));
    });
    infoRow->addWidget(m_moreInfoBtn);
    heroLay->addLayout(infoRow);

    heroCard->addCustomWidget(heroBody, 16, 16);
    root->addWidget(heroCard);

    // --- Live Progress Card ---
    auto* progressCard = new SettingsUI::SettingsCard(this);
    m_progressCard = progressCard;
    auto* progBody = new QWidget(progressCard);
    auto* progLay = new QVBoxLayout(progBody);
    progLay->setContentsMargins(0, 0, 0, 0);
    progLay->setSpacing(8);

    auto* pHdr = new QHBoxLayout();
    m_progressPhase = new QLabel(QStringLiteral("Installing Updates\u2026"), progBody);
    m_progressPhase->setTextFormat(Qt::PlainText);
    QFont pf = m_progressPhase->font();
    pf.setBold(true);
    m_progressPhase->setFont(pf);
    pHdr->addWidget(m_progressPhase, 1);

    m_toggleLogBtn = new QPushButton(QStringLiteral("Show Details"), progBody);
    connect(m_toggleLogBtn, &QPushButton::clicked, this, [this]() {
        m_logExpanded = !m_logExpanded;
        m_liveLogEdit->setVisible(m_logExpanded);
        m_toggleLogBtn->setText(m_logExpanded ? QStringLiteral("Hide Details") : QStringLiteral("Show Details"));
    });
    pHdr->addWidget(m_toggleLogBtn);

    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), progBody);
    connect(m_cancelBtn, &QPushButton::clicked, &m_manager, &PkgBackend::PkgUpdateManager::cancelOperation);
    pHdr->addWidget(m_cancelBtn);
    progLay->addLayout(pHdr);

    m_progressBar = new QProgressBar(progBody);
    m_progressBar->setFixedHeight(8);
    m_progressBar->setTextVisible(false);
    progLay->addWidget(m_progressBar);

    m_liveLogEdit = new QPlainTextEdit(progBody);
    m_liveLogEdit->setReadOnly(true);
    m_liveLogEdit->setMaximumBlockCount(5000);
    m_liveLogEdit->setMinimumHeight(140);
    m_liveLogEdit->setMaximumHeight(220);
    m_liveLogEdit->setFont(QFont(QStringLiteral("monospace"), 9));
    m_liveLogEdit->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px; }")
            .arg(dark ? QStringLiteral("#18181a") : QStringLiteral("#f5f5f7"),
                 dark ? QStringLiteral("#e8e8ec") : QStringLiteral("#1d1d1f"),
                 divCss));
    m_liveLogEdit->setVisible(false);
    progLay->addWidget(m_liveLogEdit);
    progressCard->addCustomWidget(progBody, 16, 14);
    m_progressCard->setVisible(false);
    root->addWidget(m_progressCard);

    // --- Prominent Fault-Finding Error Card (auto-shown on ANY failure) ---
    m_errorCard = new QFrame(this);
    m_errorCard->setStyleSheet(
        QStringLiteral("QFrame#updatesErrorCard { background-color: %1; border: 1px solid #ff3b30; border-radius: 12px; }")
            .arg(dark ? QStringLiteral("rgba(255,59,48,0.12)") : QStringLiteral("rgba(255,59,48,0.08)")));
    m_errorCard->setObjectName(QStringLiteral("updatesErrorCard"));
    auto* errLay = new QVBoxLayout(m_errorCard);
    errLay->setContentsMargins(16, 14, 16, 14);
    errLay->setSpacing(8);

    m_errorTitle = new QLabel(m_errorCard);
    m_errorTitle->setTextFormat(Qt::PlainText);
    m_errorTitle->setWordWrap(true);
    QFont ef = m_errorTitle->font();
    ef.setBold(true);
    m_errorTitle->setFont(ef);
    m_errorTitle->setStyleSheet(QStringLiteral("color: #ff3b30; background: transparent; border: none;"));
    errLay->addWidget(m_errorTitle);

    m_errorCmd = new QLabel(m_errorCard);
    m_errorCmd->setTextFormat(Qt::PlainText);
    m_errorCmd->setWordWrap(true);
    m_errorCmd->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_errorCmd->setFont(QFont(QStringLiteral("monospace"), 9));
    m_errorCmd->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;").arg(mutedCss));
    errLay->addWidget(m_errorCmd);

    m_errorOutput = new QPlainTextEdit(m_errorCard);
    m_errorOutput->setReadOnly(true);
    m_errorOutput->setMinimumHeight(130);
    m_errorOutput->setMaximumHeight(260);
    m_errorOutput->setFont(QFont(QStringLiteral("monospace"), 9));
    m_errorOutput->setStyleSheet(
        QStringLiteral("QPlainTextEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 6px; }")
            .arg(dark ? QStringLiteral("#1b1515") : QStringLiteral("#ffffff"),
                 dark ? QStringLiteral("#ffd6d6") : QStringLiteral("#421414"),
                 QStringLiteral("rgba(255,59,48,0.35)")));
    errLay->addWidget(m_errorOutput);

    auto* errBtns = new QHBoxLayout();
    auto* copyBtn = new QPushButton(QStringLiteral("Copy Error Report"), m_errorCard);
    m_copyErrorBtn = copyBtn;
    connect(copyBtn, &QPushButton::clicked, this, &UpdatesPane::copyErrorsToClipboard);
    errBtns->addWidget(copyBtn);

    auto* retryBtn = new QPushButton(QStringLiteral("Retry"), m_errorCard);
    connect(retryBtn, &QPushButton::clicked, this, &UpdatesPane::startCheck);
    errBtns->addWidget(retryBtn);

    errBtns->addStretch(1);

    auto* dismissBtn = new QPushButton(QStringLiteral("Dismiss"), m_errorCard);
    connect(dismissBtn, &QPushButton::clicked, this, &UpdatesPane::hideErrorCard);
    errBtns->addWidget(dismissBtn);
    errLay->addLayout(errBtns);

    m_errorCard->setVisible(false);
    root->addWidget(m_errorCard);

    // --- Restart Required Card ---
    auto* restartCard = new SettingsUI::SettingsCard(this);
    m_restartCard = restartCard;
    auto* rbBody = new QWidget(restartCard);
    auto* rbLay = new QHBoxLayout(rbBody);
    rbLay->setContentsMargins(0, 0, 0, 0);
    rbLay->setSpacing(10);
    auto* rbLbl = new QLabel(
        QStringLiteral("<b>Restart Required:</b> A new Linux kernel was installed. Restart to load the updated kernel modules."),
        rbBody);
    rbLbl->setWordWrap(true);
    rbLay->addWidget(rbLbl, 1);
    auto* rbBtn = new QPushButton(QStringLiteral("Restart Now\u2026"), rbBody);
    connect(rbBtn, &QPushButton::clicked, this, [this]() {
        const auto ans = QMessageBox::question(
            this, QStringLiteral("Restart Computer"),
            QStringLiteral("Save your work before restarting. Restart now?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (ans == QMessageBox::Yes)
        {
            QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")});
        }
    });
    rbLay->addWidget(rbBtn);
    restartCard->addCustomWidget(rbBody, 16, 12);
    m_restartCard->setVisible(m_rebootRequired);
    root->addWidget(m_restartCard);

    // --- Expandable Package Details Card (placed below progress & error cards) ---
    auto* detailsCard = new SettingsUI::SettingsCard(this);
    m_detailsCard = detailsCard;
    m_detailsHost = new QWidget(detailsCard);
    m_detailsLayout = new QVBoxLayout(m_detailsHost);
    m_detailsLayout->setContentsMargins(0, 0, 0, 0);
    m_detailsLayout->setSpacing(6);
    detailsCard->addCustomWidget(m_detailsHost, 16, 14);
    m_detailsCard->setVisible(false);
    root->addWidget(m_detailsCard);

    // --- Installed Card ---
    auto* installedCard = new SettingsUI::SettingsCard(this);
    m_installedVal = new QLabel(buildOsSummary(), installedCard);
    m_installedVal->setStyleSheet(QStringLiteral("color: %1;").arg(mutedCss));
    m_installedVal->setTextInteractionFlags(Qt::TextSelectableByMouse);
    installedCard->addRow(QStringLiteral("Installed"), m_installedVal);
    root->addWidget(installedCard);

    // --- Automatic Updates Card ---
    auto* autoCard = new SettingsUI::SettingsCard(this);
    auto* autoRight = new QWidget(autoCard);
    auto* autoRow = new QHBoxLayout(autoRight);
    autoRow->setContentsMargins(0, 0, 0, 0);
    autoRow->setSpacing(8);
    m_autoVal = new QLabel(m_prefs.autoCheck ? QStringLiteral("On") : QStringLiteral("Off"), autoRight);
    m_autoVal->setStyleSheet(QStringLiteral("color: %1;").arg(mutedCss));
    autoRow->addWidget(m_autoVal);
    auto* infoBtn = new QPushButton(QStringLiteral("\u24D8"), autoRight);
    infoBtn->setFlat(true);
    infoBtn->setFixedSize(26, 26);
    infoBtn->setCursor(Qt::PointingHandCursor);
    infoBtn->setToolTip(QStringLiteral("Configure Automatic Update Checks"));
    connect(infoBtn, &QPushButton::clicked, this, &UpdatesPane::openAutoUpdateSettings);
    autoRow->addWidget(infoBtn);
    autoCard->addRow(QStringLiteral("Automatic Updates"), autoRight);
    root->addWidget(autoCard);

    auto* footnote = new QLabel(
        QStringLiteral("System repository updates always install together as a single transaction to keep Arch/Manjaro "
                       "packages consistent. Flatpak apps and AUR packages can be updated individually under More Info."),
        this);
    footnote->setWordWrap(true);
    footnote->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; padding: 0 4px;").arg(mutedCss));
    root->addWidget(footnote);

    refreshHeroSummary();
    rebuildDetailsList();
    if (!m_lastResult.errors.isEmpty())
    {
        showErrorCard(QStringLiteral("Last update check reported errors"), m_lastResult.errors);
    }
}

void UpdatesPane::refreshHeroSummary()
{
    if (!m_heroTitle)
    {
        return;
    }

    if (m_checking)
    {
        m_heroTitle->setText(QStringLiteral("Checking for Updates\u2026"));
        m_heroSub->setText(QStringLiteral("Querying %1%2%3")
                               .arg(m_lastResult.backendName.isEmpty() ? PkgBackend::detectAvailableBackendName() : m_lastResult.backendName)
                               .arg(m_prefs.includeFlatpak ? QStringLiteral(", Flatpak") : QString())
                               .arg(m_prefs.includeAur ? QStringLiteral(", AUR") : QString()));
        m_heroDesc->setText(QStringLiteral("Reading available package updates without modifying system databases."));
        m_updateNowBtn->setVisible(false);
        m_moreInfoBtn->setVisible(false);
        m_checkNowBtn->setEnabled(false);
        return;
    }

    m_checkNowBtn->setEnabled(!m_updating);

    const int total = m_lastResult.items.size();
    if (total == 0)
    {
        const bool hadErrors = !m_activeErrors.isEmpty();
        m_heroTitle->setText(hadErrors ? QStringLiteral("Update Check Incomplete")
                                       : QStringLiteral("Your System is Up to Date"));
        m_heroSub->setText(QStringLiteral("Last checked: %1 \u00B7 Backend: %2")
                               .arg(formatLastChecked(m_lastResult.checkedEpoch),
                                    m_lastResult.backendName.isEmpty() ? PkgBackend::detectAvailableBackendName() : m_lastResult.backendName));
        m_heroDesc->setText(hadErrors ? QStringLiteral("One or more update sources returned an error. See the error report below.")
                                      : QStringLiteral("No pending updates were found across your enabled package sources."));
        m_updateNowBtn->setVisible(false);
        m_moreInfoBtn->setVisible(false);
        if (m_detailsCard)
        {
            m_detailsCard->setVisible(false);
        }
        m_moreInfoExpanded = false;
        return;
    }

    int repoCount = 0;
    int fpCount = 0;
    int aurCount = 0;
    int fwCount = 0;
    bool hasKernel = false;
    qint64 totalBytes = 0;
    for (const auto& item : m_lastResult.items)
    {
        totalBytes += item.downloadBytes;
        if (item.isKernel) hasKernel = true;
        switch (item.source)
        {
        case PkgBackend::PkgSource::Repo: repoCount++; break;
        case PkgBackend::PkgSource::Flatpak: fpCount++; break;
        case PkgBackend::PkgSource::Aur: aurCount++; break;
        case PkgBackend::PkgSource::Firmware: fwCount++; break;
        }
    }

    m_heroTitle->setText(QStringLiteral("System Update Available"));
    QString sub = QStringLiteral("%1 update%2").arg(total).arg(total == 1 ? QString() : QStringLiteral("s"));
    if (totalBytes > 0)
    {
        sub += QStringLiteral(" \u2014 %1").arg(PkgBackend::formatByteSize(totalBytes));
    }
    sub += QStringLiteral(" \u00B7 Checked %1").arg(formatLastChecked(m_lastResult.checkedEpoch));
    m_heroSub->setText(sub);

    QStringList parts;
    if (repoCount > 0) parts.append(QStringLiteral("%1 system package%2").arg(repoCount).arg(repoCount == 1 ? QString() : QStringLiteral("s")));
    if (fpCount > 0) parts.append(QStringLiteral("%1 Flatpak app%2").arg(fpCount).arg(fpCount == 1 ? QString() : QStringLiteral("s")));
    if (aurCount > 0) parts.append(QStringLiteral("%1 AUR package%2").arg(aurCount).arg(aurCount == 1 ? QString() : QStringLiteral("s")));
    if (fwCount > 0) parts.append(QStringLiteral("%1 firmware update%2").arg(fwCount).arg(fwCount == 1 ? QString() : QStringLiteral("s")));
    QString desc = QStringLiteral("Includes ") + parts.join(QStringLiteral(", ")) + QLatin1Char('.');
    if (hasKernel)
    {
        desc += QStringLiteral(" Includes a Linux kernel update (restart required after installing).");
    }
    m_heroDesc->setText(desc);

    m_updateNowBtn->setVisible(true);
    m_updateNowBtn->setEnabled(!m_updating);
    m_moreInfoBtn->setVisible(true);
    m_moreInfoBtn->setText(m_moreInfoExpanded ? QStringLiteral("Hide Details") : QStringLiteral("More Info\u2026"));
}

void UpdatesPane::rebuildDetailsList()
{
    if (!m_detailsLayout)
    {
        return;
    }
    clearLayout(m_detailsLayout);
    m_rowUpdateBtns.clear();

    const QPalette pal = palette();
    const QString divCss = SettingsUI::cssRgba(SettingsUI::dividerColor(pal));
    const QString mutedCss = SettingsUI::cssRgba(SettingsUI::mutedTextColor(pal));

    QVector<PkgBackend::PkgUpdateItem> kernels;
    QVector<PkgBackend::PkgUpdateItem> apps;
    QVector<PkgBackend::PkgUpdateItem> libs;
    QVector<PkgBackend::PkgUpdateItem> flatpaks;
    QVector<PkgBackend::PkgUpdateItem> aurs;
    QVector<PkgBackend::PkgUpdateItem> firmware;

    for (const auto& item : m_lastResult.items)
    {
        if (item.source == PkgBackend::PkgSource::Flatpak)
        {
            flatpaks.push_back(item);
        }
        else if (item.source == PkgBackend::PkgSource::Aur)
        {
            aurs.push_back(item);
        }
        else if (item.source == PkgBackend::PkgSource::Firmware)
        {
            firmware.push_back(item);
        }
        else if (item.isKernel)
        {
            kernels.push_back(item);
        }
        else if (!item.iconName.isEmpty() || !item.summary.isEmpty())
        {
            apps.push_back(item);
        }
        else
        {
            libs.push_back(item);
        }
    }

    enum class RowAction
    {
        None,
        Flatpak,
        Aur,
    };

    auto addGroup = [&](const QString& title, const QVector<PkgBackend::PkgUpdateItem>& items, RowAction rowAction) {
        if (items.isEmpty())
        {
            return;
        }
        auto* hdr = new QLabel(QStringLiteral("%1 (%2)").arg(title).arg(items.size()), m_detailsHost);
        QFont hf = hdr->font();
        hf.setBold(true);
        hf.setPixelSize(11);
        hdr->setFont(hf);
        hdr->setStyleSheet(QStringLiteral("color: %1; padding-top: 6px;").arg(mutedCss));
        m_detailsLayout->addWidget(hdr);

        const int showLimit = 60;
        for (int i = 0; i < items.size() && i < showLimit; ++i)
        {
            const auto& item = items[i];
            auto* row = new QFrame(m_detailsHost);
            row->setStyleSheet(QStringLiteral("QFrame { border-top: 1px solid %1; background: transparent; }").arg(divCss));
            auto* rl = new QHBoxLayout(row);
            rl->setContentsMargins(2, 6, 2, 6);
            rl->setSpacing(8);

            auto* textCol = new QVBoxLayout();
            textCol->setContentsMargins(0, 0, 0, 0);
            textCol->setSpacing(1);
            QString nameText = item.displayName;
            if (item.isKernel)
            {
                nameText += QStringLiteral("  [Restart required]");
            }
            auto* nameLbl = new QLabel(nameText, row);
            nameLbl->setTextFormat(Qt::PlainText);
            QFont nf = nameLbl->font();
            nf.setBold(item.isKernel || !item.iconName.isEmpty());
            nameLbl->setFont(nf);
            textCol->addWidget(nameLbl);

            QString verLine;
            if (!item.currentVersion.isEmpty() && !item.newVersion.isEmpty())
            {
                verLine = QStringLiteral("%1 \u2192 %2").arg(item.currentVersion, item.newVersion);
            }
            else if (!item.newVersion.isEmpty())
            {
                verLine = item.newVersion;
            }
            if (item.downloadBytes > 0)
            {
                verLine += (verLine.isEmpty() ? QString() : QStringLiteral(" \u00B7 ")) +
                           PkgBackend::formatByteSize(item.downloadBytes);
            }
            auto* verLbl = new QLabel(verLine, row);
            verLbl->setTextFormat(Qt::PlainText);
            verLbl->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; border: none;").arg(mutedCss));
            textCol->addWidget(verLbl);
            rl->addLayout(textCol, 1);

            if (rowAction == RowAction::Flatpak || rowAction == RowAction::Aur)
            {
                auto* btn = new QPushButton(QStringLiteral("Update"), row);
                btn->setCursor(Qt::PointingHandCursor);
                btn->setEnabled(!m_updating);
                const QString itemId = item.id;
                if (rowAction == RowAction::Flatpak)
                {
                    const bool isUser = item.isUserFlatpak;
                    connect(btn, &QPushButton::clicked, this, [this, itemId, isUser]() {
                        startSingleFlatpak(itemId, isUser);
                    });
                }
                else
                {
                    connect(btn, &QPushButton::clicked, this, [this, itemId]() {
                        startSingleAur(itemId);
                    });
                }
                m_rowUpdateBtns.push_back(btn);
                rl->addWidget(btn);
            }
            m_detailsLayout->addWidget(row);
        }
        if (items.size() > showLimit)
        {
            auto* more = new QLabel(QStringLiteral("\u2026and %1 more").arg(items.size() - showLimit), m_detailsHost);
            more->setStyleSheet(QStringLiteral("font-size: 11px; color: %1; padding: 4px 2px;").arg(mutedCss));
            m_detailsLayout->addWidget(more);
        }
    };

    addGroup(QStringLiteral("System & Kernel"), kernels, RowAction::None);
    addGroup(QStringLiteral("Applications"), apps, RowAction::None);
    addGroup(QStringLiteral("Flatpak Apps"), flatpaks, RowAction::Flatpak);
    addGroup(QStringLiteral("AUR Packages"), aurs, RowAction::Aur);
    addGroup(QStringLiteral("Firmware"), firmware, RowAction::None);
    addGroup(QStringLiteral("Libraries & System Packages"), libs, RowAction::None);
}

void UpdatesPane::setRowUpdateButtonsEnabled(bool enabled)
{
    for (auto& btn : m_rowUpdateBtns)
    {
        if (btn)
        {
            btn->setEnabled(enabled);
        }
    }
}

void UpdatesPane::startCheck()
{
    if (m_manager.isBusy())
    {
        return;
    }
    m_prefs = PkgBackend::loadUpdatePrefs();
    m_manager.checkForUpdates(m_prefs);
}

void UpdatesPane::startUpdateAll()
{
    if (m_manager.isBusy() || m_lastResult.items.isEmpty())
    {
        return;
    }
    m_prefs = PkgBackend::loadUpdatePrefs();
    m_manager.runAllUpdates(m_lastResult, m_prefs.includeAur);
}

void UpdatesPane::startSingleFlatpak(const QString& appId, bool isUser)
{
    if (m_manager.isBusy())
    {
        return;
    }
    m_manager.runSingleFlatpakUpdate(appId, isUser);
}

void UpdatesPane::startSingleAur(const QString& pkgName)
{
    if (m_manager.isBusy())
    {
        return;
    }
    m_manager.runSingleAurUpdate(pkgName);
}

void UpdatesPane::showErrorCard(const QString& title, const QVector<PkgBackend::PkgErrorInfo>& errors)
{
    m_activeErrors = errors;
    m_errorTitle->setText(title);

    QStringList cmds;
    QStringList details;
    for (const auto& e : errors)
    {
        if (!e.command.isEmpty())
        {
            cmds.append(QStringLiteral("$ %1  (exit %2)").arg(e.command).arg(e.exitCode));
        }
        QString block = QStringLiteral("[%1] %2 (exit code %3)")
                            .arg(e.timestamp.isEmpty() ? QStringLiteral("error") : e.timestamp,
                                 e.title)
                            .arg(e.exitCode);
        if (!e.stderrText.isEmpty())
        {
            block += QStringLiteral("\nstderr:\n") + e.stderrText;
        }
        if (!e.stdoutText.isEmpty())
        {
            block += QStringLiteral("\nstdout:\n") + e.stdoutText;
        }
        details.append(block);
    }

    m_errorCmd->setText(cmds.join(QLatin1Char('\n')));
    m_errorCmd->setVisible(!cmds.isEmpty());
    m_errorOutput->setPlainText(details.join(QStringLiteral("\n\n---\n\n")));
    m_errorCard->setVisible(true);
}

void UpdatesPane::hideErrorCard()
{
    m_activeErrors.clear();
    if (m_errorCard)
    {
        m_errorCard->setVisible(false);
    }
}

void UpdatesPane::appendLogLine(const QString& line, bool isError)
{
    if (!m_liveLogEdit)
    {
        return;
    }
    m_liveLogEdit->appendPlainText(isError ? (QStringLiteral("[stderr] ") + line) : line);
}

void UpdatesPane::copyErrorsToClipboard()
{
    if (m_activeErrors.isEmpty())
    {
        return;
    }
    const QString report = PkgBackend::formatMultiDiagnosticReport(m_activeErrors, buildOsSummary());
    QApplication::clipboard()->setText(report);
    if (m_copyErrorBtn)
    {
        m_copyErrorBtn->setText(QStringLiteral("Copied!"));
        QTimer::singleShot(1500, this, [this]() {
            if (m_copyErrorBtn)
            {
                m_copyErrorBtn->setText(QStringLiteral("Copy Error Report"));
            }
        });
    }
}

void UpdatesPane::openAutoUpdateSettings()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Automatic Updates"));
    dlg.setMinimumWidth(380);
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* autoChk = new QCheckBox(QStringLiteral("Check for updates automatically"), &dlg);
    autoChk->setChecked(m_prefs.autoCheck);
    form->addRow(QString(), autoChk);

    auto* intervalCombo = new QComboBox(&dlg);
    intervalCombo->addItem(QStringLiteral("Every hour"), 1);
    intervalCombo->addItem(QStringLiteral("Every 6 hours"), 6);
    intervalCombo->addItem(QStringLiteral("Every 12 hours"), 12);
    intervalCombo->addItem(QStringLiteral("Once a day"), 24);
    const int idx = intervalCombo->findData(m_prefs.checkIntervalHours);
    intervalCombo->setCurrentIndex(idx >= 0 ? idx : 1);
    form->addRow(QStringLiteral("Check interval:"), intervalCombo);

    auto* fpChk = new QCheckBox(QStringLiteral("Include Flatpak apps"), &dlg);
    fpChk->setChecked(m_prefs.includeFlatpak);
    form->addRow(QString(), fpChk);

    auto* aurChk = new QCheckBox(QStringLiteral("Include AUR packages (community-maintained)"), &dlg);
    aurChk->setChecked(m_prefs.includeAur);
    form->addRow(QString(), aurChk);

    auto* fwChk = new QCheckBox(QStringLiteral("Include device firmware (fwupdmgr)"), &dlg);
    fwChk->setChecked(m_prefs.includeFirmware);
    form->addRow(QString(), fwChk);
    lay->addLayout(form);

    auto* note = new QLabel(
        QStringLiteral("Automatic checks are read-only and never install packages unattended. "
                       "System upgrades always run interactively so conflicts and prompts are visible."),
        &dlg);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("font-size: 11px; color: palette(mid);"));
    lay->addWidget(note);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    if (dlg.exec() == QDialog::Accepted)
    {
        m_prefs.autoCheck = autoChk->isChecked();
        m_prefs.checkIntervalHours = intervalCombo->currentData().toInt();
        m_prefs.includeFlatpak = fpChk->isChecked();
        m_prefs.includeAur = aurChk->isChecked();
        m_prefs.includeFirmware = fwChk->isChecked();
        PkgBackend::saveUpdatePrefs(m_prefs);
        m_autoVal->setText(m_prefs.autoCheck ? QStringLiteral("On") : QStringLiteral("Off"));
        startCheck();
    }
}
