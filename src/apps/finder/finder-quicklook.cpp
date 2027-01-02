#include "finder-quicklook.hpp"
#include "finder-thumbs.hpp"

#include <QAudioOutput>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QIcon>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaPlayer>
#include <QMetaObject>
#include <QPdfDocument>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QRunnable>
#include <QSlider>
#include <QStackedWidget>
#include <QThreadPool>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoFrame>
#include <QVideoSink>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

constexpr qint64 kQuickLookMaxImageBytes = 40LL * 1024 * 1024;
constexpr int kQuickLookMaxImageDim = 8192;
constexpr qint64 kQuickLookMaxTextBytes = 256LL * 1024;

QString formatFolderStatsLines(const FolderStats& stats)
{
    QStringList lines;
    const QString approx = stats.truncated ? QStringLiteral("at least ") : QString();
    lines << QStringLiteral("Size: %1%2").arg(approx, formatByteSize(stats.totalBytes));
    lines << QStringLiteral("Items: %1%2 files, %3 folders")
                 .arg(approx)
                 .arg(stats.fileCount)
                 .arg(stats.dirCount);
    if (stats.symlinkCount > 0)
    {
        lines << QStringLiteral("Aliases: %1").arg(stats.symlinkCount);
    }
    return lines.join(QLatin1Char('\n'));
}

} // namespace

FinderQuickLookDialog::FinderQuickLookDialog(QWidget* parent)
    : QDialog(parent, Qt::Dialog)
{
    setWindowTitle(QStringLiteral("Quick Look"));
    resize(760, 580);
    setMinimumSize(460, 360);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header
    m_header = new QWidget(this);
    m_header->setFixedHeight(44);
    auto* hLay = new QHBoxLayout(m_header);
    hLay->setContentsMargins(10, 6, 10, 6);
    hLay->setSpacing(6);

    m_prevBtn = new QToolButton(m_header);
    m_prevBtn->setText(QStringLiteral("‹"));
    m_prevBtn->setFixedSize(28, 26);
    m_prevBtn->setToolTip(QStringLiteral("Previous (Left)"));
    connect(m_prevBtn, &QToolButton::clicked, this, [this]() { stepBy(-1); });

    m_nextBtn = new QToolButton(m_header);
    m_nextBtn->setText(QStringLiteral("›"));
    m_nextBtn->setFixedSize(28, 26);
    m_nextBtn->setToolTip(QStringLiteral("Next (Right)"));
    connect(m_nextBtn, &QToolButton::clicked, this, [this]() { stepBy(1); });

    m_titleLabel = new QLabel(m_header);
    QFont tf = m_titleLabel->font();
    tf.setBold(true);
    tf.setPixelSize(13);
    m_titleLabel->setFont(tf);
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_titleLabel->setMinimumWidth(0);

    m_indexLabel = new QLabel(m_header);
    m_openBtn = new QPushButton(QStringLiteral("Open"), m_header);
    connect(m_openBtn, &QPushButton::clicked, this, &FinderQuickLookDialog::openCurrentWithDefault);

    m_fullscreenBtn = new QToolButton(m_header);
    m_fullscreenBtn->setText(QStringLiteral("⤢"));
    m_fullscreenBtn->setFixedSize(26, 26);
    m_fullscreenBtn->setToolTip(QStringLiteral("Toggle Full Screen"));
    connect(m_fullscreenBtn, &QToolButton::clicked, this, &FinderQuickLookDialog::toggleFullScreenMode);

    m_closeBtn = new QToolButton(m_header);
    m_closeBtn->setText(QStringLiteral("×"));
    m_closeBtn->setFixedSize(26, 26);
    m_closeBtn->setToolTip(QStringLiteral("Close (Space / Esc)"));
    connect(m_closeBtn, &QToolButton::clicked, this, &QWidget::hide);

    hLay->addWidget(m_prevBtn);
    hLay->addWidget(m_nextBtn);
    hLay->addWidget(m_titleLabel, 1);
    hLay->addWidget(m_indexLabel);
    hLay->addWidget(m_openBtn);
    hLay->addWidget(m_fullscreenBtn);
    hLay->addWidget(m_closeBtn);
    root->addWidget(m_header);

    // Center stack
    m_stack = new QStackedWidget(this);

    // Page 0: Loading
    m_loadingLabel = new QLabel(QStringLiteral("Loading preview…"), m_stack);
    m_loadingLabel->setAlignment(Qt::AlignCenter);
    m_stack->addWidget(m_loadingLabel);

    // Page 1: Visual (Image / SVG / PDF / Video)
    m_visualPage = new QWidget(m_stack);
    auto* vLay = new QVBoxLayout(m_visualPage);
    vLay->setContentsMargins(0, 0, 0, 0);
    vLay->setSpacing(0);
    m_visualLabel = new QLabel(m_visualPage);
    m_visualLabel->setAlignment(Qt::AlignCenter);
    m_visualLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_visualLabel->setMinimumSize(100, 100);
    m_visualMeta = new QLabel(m_visualPage);
    m_visualMeta->setTextFormat(Qt::PlainText);
    m_visualMeta->setAlignment(Qt::AlignCenter);
    m_visualMeta->setFixedHeight(28);
    vLay->addWidget(m_visualLabel, 1);
    vLay->addWidget(m_visualMeta);
    m_stack->addWidget(m_visualPage);

    // Page 2: Text / Code
    m_textPage = new QWidget(m_stack);
    auto* tLay = new QVBoxLayout(m_textPage);
    tLay->setContentsMargins(0, 0, 0, 0);
    tLay->setSpacing(0);
    m_textView = new QPlainTextEdit(m_textPage);
    m_textView->setReadOnly(true);
    m_textView->setFrameShape(QFrame::NoFrame);
    m_textView->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(qMax(9, mono.pointSize()));
    m_textView->setFont(mono);
    m_textBanner = new QLabel(QStringLiteral("Showing first 256 KB"), m_textPage);
    m_textBanner->setAlignment(Qt::AlignCenter);
    m_textBanner->setFixedHeight(24);
    m_textBanner->hide();
    tLay->addWidget(m_textView, 1);
    tLay->addWidget(m_textBanner);
    m_stack->addWidget(m_textPage);

    // Page 3: Info card (Folders / Audio / Symlinks / Generic)
    m_infoPage = new QWidget(m_stack);
    auto* iLay = new QVBoxLayout(m_infoPage);
    iLay->setContentsMargins(32, 32, 32, 32);
    iLay->setSpacing(10);
    iLay->addStretch(1);
    m_infoIcon = new QLabel(m_infoPage);
    m_infoIcon->setAlignment(Qt::AlignCenter);
    m_infoName = new QLabel(m_infoPage);
    m_infoName->setTextFormat(Qt::PlainText);
    m_infoName->setAlignment(Qt::AlignCenter);
    m_infoName->setWordWrap(true);
    QFont inf = m_infoName->font();
    inf.setBold(true);
    inf.setPixelSize(18);
    m_infoName->setFont(inf);
    m_infoKind = new QLabel(m_infoPage);
    m_infoKind->setTextFormat(Qt::PlainText);
    m_infoKind->setAlignment(Qt::AlignCenter);
    m_infoMeta = new QLabel(m_infoPage);
    m_infoMeta->setTextFormat(Qt::PlainText);
    m_infoMeta->setAlignment(Qt::AlignCenter);
    m_infoMeta->setWordWrap(true);
    m_infoMeta->setTextInteractionFlags(Qt::TextSelectableByMouse);
    iLay->addWidget(m_infoIcon);
    iLay->addWidget(m_infoName);
    iLay->addWidget(m_infoKind);
    iLay->addWidget(m_infoMeta);
    iLay->addStretch(1);
    m_stack->addWidget(m_infoPage);

    // Page 4: Multi-page PDF viewer
    m_pdfPage = new QWidget(m_stack);
    auto* pdfLay = new QVBoxLayout(m_pdfPage);
    pdfLay->setContentsMargins(0, 0, 0, 0);
    pdfLay->setSpacing(0);
    m_pdfImage = new QLabel(m_pdfPage);
    m_pdfImage->setAlignment(Qt::AlignCenter);
    m_pdfImage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_pdfImage->setMinimumSize(100, 100);
    pdfLay->addWidget(m_pdfImage, 1);
    auto* pdfBar = new QWidget(m_pdfPage);
    pdfBar->setFixedHeight(34);
    auto* pdfBarLay = new QHBoxLayout(pdfBar);
    pdfBarLay->setContentsMargins(12, 4, 12, 4);
    pdfBarLay->setSpacing(8);
    m_pdfPrevBtn = new QToolButton(pdfBar);
    m_pdfPrevBtn->setText(QStringLiteral("‹ Prev"));
    m_pdfPageLabel = new QLabel(pdfBar);
    m_pdfPageLabel->setAlignment(Qt::AlignCenter);
    m_pdfNextBtn = new QToolButton(pdfBar);
    m_pdfNextBtn->setText(QStringLiteral("Next ›"));
    pdfBarLay->addStretch(1);
    pdfBarLay->addWidget(m_pdfPrevBtn);
    pdfBarLay->addWidget(m_pdfPageLabel);
    pdfBarLay->addWidget(m_pdfNextBtn);
    pdfBarLay->addStretch(1);
    pdfLay->addWidget(pdfBar);
    m_stack->addWidget(m_pdfPage);

    connect(m_pdfPrevBtn, &QToolButton::clicked, this, [this]() {
        if (m_pdfDoc && m_pdfPageIndex > 0)
        {
            --m_pdfPageIndex;
            renderCurrentPdfPage();
        }
    });
    connect(m_pdfNextBtn, &QToolButton::clicked, this, [this]() {
        if (m_pdfDoc && m_pdfPageIndex + 1 < m_pdfDoc->pageCount())
        {
            ++m_pdfPageIndex;
            renderCurrentPdfPage();
        }
    });

    // Page 5: Media player (QMediaPlayer/QVideoWidget created lazily)
    m_mediaPage = new QWidget(m_stack);
    auto* medLay = new QVBoxLayout(m_mediaPage);
    medLay->setContentsMargins(0, 0, 0, 0);
    medLay->setSpacing(0);
    m_mediaSurfaceHost = new QWidget(m_mediaPage);
    auto* hostLay = new QVBoxLayout(m_mediaSurfaceHost);
    hostLay->setContentsMargins(0, 0, 0, 0);
    m_mediaAudioIcon = new QLabel(m_mediaSurfaceHost);
    m_mediaAudioIcon->setAlignment(Qt::AlignCenter);
    m_mediaAudioIcon->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    hostLay->addWidget(m_mediaAudioIcon, 1);
    m_mediaSurfaceLabel = m_mediaAudioIcon;
    medLay->addWidget(m_mediaSurfaceHost, 1);

    auto* ctrlBar = new QWidget(m_mediaPage);
    ctrlBar->setFixedHeight(40);
    auto* ctrlLay = new QHBoxLayout(ctrlBar);
    ctrlLay->setContentsMargins(12, 6, 12, 6);
    ctrlLay->setSpacing(8);
    m_playPauseBtn = new QPushButton(QStringLiteral("Play"), ctrlBar);
    m_playPauseBtn->setFixedWidth(64);
    m_seekSlider = new QSlider(Qt::Horizontal, ctrlBar);
    m_seekSlider->setRange(0, 0);
    m_timeLabel = new QLabel(QStringLiteral("0:00 / 0:00"), ctrlBar);
    m_timeLabel->setFixedWidth(84);
    m_timeLabel->setAlignment(Qt::AlignCenter);
    m_muteBtn = new QToolButton(ctrlBar);
    m_muteBtn->setCheckable(true);
    m_muteBtn->setText(QStringLiteral("Mute"));
    ctrlLay->addWidget(m_playPauseBtn);
    ctrlLay->addWidget(m_seekSlider, 1);
    ctrlLay->addWidget(m_timeLabel);
    ctrlLay->addWidget(m_muteBtn);
    medLay->addWidget(ctrlBar);
    m_stack->addWidget(m_mediaPage);

    root->addWidget(m_stack, 1);
}

void FinderQuickLookDialog::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const QColor qlBg = spec.quickLookBg.isValid() ? spec.quickLookBg : spec.contentBg;
    const QColor qlHdr = spec.quickLookHeaderBg.isValid() ? spec.quickLookHeaderBg : spec.toolbarTop;
    const QColor qlBorder = spec.quickLookBorder.isValid() ? spec.quickLookBorder : spec.divider;
    const QColor qlMeta = spec.quickLookMetaText.isValid() ? spec.quickLookMetaText : spec.mutedText;

    setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; } ")
                      .arg(qlBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb)) +
                  finderScrollBarStylesheet(spec));
    m_header->setStyleSheet(QStringLiteral("background: %1; border-bottom: 1px solid %2;")
                                .arg(qlHdr.name(QColor::HexArgb),
                                     qlBorder.name(QColor::HexArgb)));
    const QString btnCss = QStringLiteral(
                               "QPushButton, QToolButton { background: %1; color: %2; border: 1px solid %3; "
                               "border-radius: %4px; padding: 3px 8px; } "
                               "QPushButton:hover, QToolButton:hover { background: %5; } "
                               "QPushButton:disabled, QToolButton:disabled { opacity: 0.45; }")
                               .arg(spec.buttonBg.name(QColor::HexArgb),
                                    spec.textColor.name(QColor::HexArgb),
                                    spec.buttonBorder.name(QColor::HexArgb))
                               .arg(qMin(spec.controlRadius, 8))
                               .arg(spec.buttonHover.name(QColor::HexArgb));
    m_prevBtn->setStyleSheet(btnCss);
    m_nextBtn->setStyleSheet(btnCss);
    m_openBtn->setStyleSheet(btnCss);
    m_fullscreenBtn->setStyleSheet(btnCss);
    m_closeBtn->setStyleSheet(btnCss);
    m_pdfPrevBtn->setStyleSheet(btnCss);
    m_pdfNextBtn->setStyleSheet(btnCss);
    m_playPauseBtn->setStyleSheet(btnCss);
    m_muteBtn->setStyleSheet(btnCss);
    m_titleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;")
                                    .arg(spec.textColor.name(QColor::HexArgb)));
    m_indexLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; background: transparent; border: none;")
                                    .arg(qlMeta.name(QColor::HexArgb)));
    m_pdfPageLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;")
                                      .arg(qlMeta.name(QColor::HexArgb)));
    m_timeLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;")
                                   .arg(qlMeta.name(QColor::HexArgb)));
    const QString wellBg = spec.dark ? QStringLiteral("#141416") : QStringLiteral("#e8e8ec");
    m_visualLabel->setStyleSheet(QStringLiteral("background: %1;").arg(wellBg));
    m_pdfImage->setStyleSheet(QStringLiteral("background: %1;").arg(wellBg));
    m_mediaSurfaceHost->setStyleSheet(QStringLiteral("background: %1;").arg(wellBg));
    m_visualMeta->setStyleSheet(QStringLiteral("background: %1; color: %2; font-size: 11px; border-top: 1px solid %3;")
                                    .arg(qlHdr.name(QColor::HexArgb),
                                         qlMeta.name(QColor::HexArgb),
                                         qlBorder.name(QColor::HexArgb)));
    m_textView->setStyleSheet(QStringLiteral("QPlainTextEdit { background: %1; color: %2; padding: 10px; }")
                                  .arg(spec.contentBg.name(QColor::HexArgb),
                                       spec.textColor.name(QColor::HexArgb)));
    m_textBanner->setStyleSheet(QStringLiteral("background: %1; color: %2; font-size: 11px; border-top: 1px solid %3;")
                                    .arg(spec.toolbarBottom.name(QColor::HexArgb),
                                         spec.mutedText.name(QColor::HexArgb),
                                         spec.divider.name(QColor::HexArgb)));
    m_infoPage->setStyleSheet(QStringLiteral("background: %1;").arg(spec.contentBg.name(QColor::HexArgb)));
    m_infoName->setStyleSheet(QStringLiteral("color: %1;").arg(spec.textColor.name(QColor::HexArgb)));
    m_infoKind->setStyleSheet(QStringLiteral("color: %1; font-size: 13px;").arg(spec.mutedText.name(QColor::HexArgb)));
    m_infoMeta->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(spec.mutedText.name(QColor::HexArgb)));
    m_loadingLabel->setStyleSheet(QStringLiteral("background: %1; color: %2;")
                                      .arg(spec.contentBg.name(QColor::HexArgb),
                                           spec.mutedText.name(QColor::HexArgb)));
    updateHeader();
}

void FinderQuickLookDialog::showEntries(const QVector<FinderEntry>& siblings, int index)
{
    if (siblings.isEmpty() || index < 0 || index >= siblings.size())
    {
        return;
    }
    m_entries = siblings;
    m_index = index;
    show();
    raise();
    activateWindow();
    showCurrent();
}

void FinderQuickLookDialog::openCurrentWithDefault()
{
    if (m_index >= 0 && m_index < m_entries.size())
    {
        emit openEntryRequested(m_entries[m_index]);
    }
}

void FinderQuickLookDialog::cancelPending()
{
    ++m_generation;
    if (m_cancel)
    {
        m_cancel->store(true, std::memory_order_relaxed);
        m_cancel.reset();
    }
    stopMedia();
    if (m_pdfDoc)
    {
        m_pdfDoc->close();
    }
}

void FinderQuickLookDialog::toggleFullScreenMode()
{
    if (isFullScreen())
    {
        showNormal();
        m_fullscreenBtn->setText(QStringLiteral("⤢"));
    }
    else
    {
        showFullScreen();
        m_fullscreenBtn->setText(QStringLiteral("⤡"));
    }
}

void FinderQuickLookDialog::stopMedia()
{
    if (m_mediaPlayer)
    {
        m_mediaPlayer->stop();
        m_mediaPlayer->setSource(QUrl());
    }
}

void FinderQuickLookDialog::ensureMediaWidgets()
{
    if (m_mediaPlayer)
    {
        return;
    }
    m_audioOutput = new QAudioOutput(this);
    m_mediaPlayer = new QMediaPlayer(this);
    m_mediaPlayer->setAudioOutput(m_audioOutput);
    m_videoSink = new QVideoSink(this);
    m_mediaPlayer->setVideoOutput(m_videoSink);
    connect(m_videoSink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame& frame) {
        if (!m_mediaIsVideo || !frame.isValid() || !m_mediaSurfaceLabel) return;
        const QImage img = frame.toImage();
        if (img.isNull()) return;
        const QSize target = m_mediaSurfaceLabel->size().boundedTo(img.size());
        if (target.width() > 0 && target.height() > 0)
        {
            m_mediaSurfaceLabel->setPixmap(QPixmap::fromImage(img.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
    });

    auto fmtTime = [](qint64 ms) {
        const qint64 secs = qMax<qint64>(0, ms / 1000);
        return QStringLiteral("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QLatin1Char('0'));
    };

    connect(m_playPauseBtn, &QPushButton::clicked, this, [this]() {
        if (!m_mediaPlayer) return;
        if (m_mediaPlayer->playbackState() == QMediaPlayer::PlayingState)
        {
            m_mediaPlayer->pause();
        }
        else
        {
            m_mediaPlayer->play();
        }
    });
    connect(m_mediaPlayer, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState st) {
        m_playPauseBtn->setText(st == QMediaPlayer::PlayingState ? QStringLiteral("Pause") : QStringLiteral("Play"));
    });
    connect(m_mediaPlayer, &QMediaPlayer::durationChanged, this, [this, fmtTime](qint64 dur) {
        m_seekSlider->setRange(0, static_cast<int>(qMin<qint64>(dur, INT_MAX)));
        m_timeLabel->setText(QStringLiteral("%1 / %2").arg(fmtTime(m_mediaPlayer->position()), fmtTime(dur)));
    });
    connect(m_mediaPlayer, &QMediaPlayer::positionChanged, this, [this, fmtTime](qint64 pos) {
        if (!m_seeking)
        {
            m_seekSlider->setValue(static_cast<int>(qMin<qint64>(pos, INT_MAX)));
        }
        m_timeLabel->setText(QStringLiteral("%1 / %2").arg(fmtTime(pos), fmtTime(m_mediaPlayer->duration())));
    });
    connect(m_seekSlider, &QSlider::sliderPressed, this, [this]() { m_seeking = true; });
    connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
        m_seeking = false;
        if (m_mediaPlayer) m_mediaPlayer->setPosition(m_seekSlider->value());
    });
    connect(m_muteBtn, &QToolButton::toggled, this, [this](bool muted) {
        if (m_audioOutput) m_audioOutput->setMuted(muted);
        m_muteBtn->setText(muted ? QStringLiteral("Unmute") : QStringLiteral("Mute"));
    });
}

void FinderQuickLookDialog::showPdfDocument(const FinderEntry& entry)
{
    if (!m_pdfDoc)
    {
        m_pdfDoc = new QPdfDocument(this);
    }
    m_pdfDoc->close();
    if (m_pdfDoc->load(entry.fullPath) != QPdfDocument::Error::None || m_pdfDoc->pageCount() <= 0)
    {
        showInfoCard(entry, {QStringLiteral("PDF preview unavailable.")});
        return;
    }
    m_pdfPageIndex = 0;
    m_stack->setCurrentIndex(4);
    renderCurrentPdfPage();
}

void FinderQuickLookDialog::renderCurrentPdfPage()
{
    if (!m_pdfDoc || m_pdfDoc->pageCount() <= 0)
    {
        return;
    }
    const int count = m_pdfDoc->pageCount();
    m_pdfPageIndex = qBound(0, m_pdfPageIndex, count - 1);
    const QSizeF pts = m_pdfDoc->pagePointSize(m_pdfPageIndex);
    const qreal dpr = devicePixelRatioF();
    const QSize box = m_pdfImage->size().expandedTo(QSize(320, 400)) * dpr;
    const QSize target = (pts.isValid() && pts.width() > 0 && pts.height() > 0)
                             ? pts.toSize().scaled(box, Qt::KeepAspectRatio)
                             : box;
    const QImage img = m_pdfDoc->render(m_pdfPageIndex, target);
    QPixmap pm = QPixmap::fromImage(img);
    pm.setDevicePixelRatio(dpr);
    m_pdfImage->setPixmap(pm);
    m_pdfPageLabel->setText(QStringLiteral("Page %1 of %2").arg(m_pdfPageIndex + 1).arg(count));
    m_pdfPrevBtn->setEnabled(m_pdfPageIndex > 0);
    m_pdfNextBtn->setEnabled(m_pdfPageIndex + 1 < count);
}

void FinderQuickLookDialog::showMediaEntry(const FinderEntry& entry, bool isVideo)
{
    ensureMediaWidgets();
    m_mediaIsVideo = isVideo;
    m_mediaSurfaceLabel->clear();
    if (!isVideo)
    {
        QIcon icon = QIcon::fromTheme(entry.iconName);
        if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("audio-x-generic"));
        m_mediaSurfaceLabel->setPixmap(icon.pixmap(128, 128));
    }
    m_mediaPlayer->setSource(QUrl::fromLocalFile(entry.fullPath));
    m_playPauseBtn->setText(QStringLiteral("Play"));
    m_stack->setCurrentIndex(5);
}

void FinderQuickLookDialog::updateHeader()
{
    const bool has = (m_index >= 0 && m_index < m_entries.size());
    const bool multi = (m_entries.size() > 1);
    m_prevBtn->setEnabled(multi);
    m_nextBtn->setEnabled(multi);
    m_openBtn->setEnabled(has);
    if (!has)
    {
        m_titleLabel->clear();
        m_indexLabel->clear();
        return;
    }
    const FinderEntry& e = m_entries[m_index];
    const int avail = qMax(80, m_titleLabel->width());
    m_titleLabel->setText(m_titleLabel->fontMetrics().elidedText(e.displayName, Qt::ElideMiddle, avail));
    m_titleLabel->setToolTip(e.displayName);
    setWindowTitle(e.displayName);
    m_indexLabel->setText(multi ? QStringLiteral("%1 of %2").arg(m_index + 1).arg(m_entries.size()) : QString());
}

void FinderQuickLookDialog::updateVisualPixmap()
{
    if (m_currentPixmap.isNull())
    {
        m_visualLabel->clear();
        return;
    }
    const QSize target = m_visualLabel->size().boundedTo(m_currentPixmap.size());
    if (target.width() <= 0 || target.height() <= 0)
    {
        return;
    }
    m_visualLabel->setPixmap(m_currentPixmap.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void FinderQuickLookDialog::showInfoCard(const FinderEntry& entry, const QStringList& extraLines)
{
    QIcon icon = QIcon::fromTheme(entry.iconName);
    if (icon.isNull())
    {
        icon = QIcon::fromTheme(entry.isDir ? QStringLiteral("folder") : QStringLiteral("text-x-generic"));
    }
    m_infoIcon->setPixmap(icon.pixmap(128, 128));
    m_infoName->setText(entry.displayName);
    m_infoKind->setText(entry.kind);

    QStringList lines;
    if (!entry.isDir)
    {
        lines << QStringLiteral("Size: %1").arg(formatByteSize(entry.size));
    }
    if (entry.modified.isValid())
    {
        lines << QStringLiteral("Modified: %1").arg(entry.modified.toString(QStringLiteral("d MMM yyyy, HH:mm")));
    }
    if (entry.isSymlink)
    {
        lines << QStringLiteral("Points to: %1").arg(sanitizeDisplayName(QFileInfo(entry.fullPath).symLinkTarget()));
    }
    lines << extraLines;
    m_infoMeta->setText(lines.join(QLatin1Char('\n')));
    m_stack->setCurrentIndex(3);
}

void FinderQuickLookDialog::showCurrent()
{
    cancelPending();
    if (m_index < 0 || m_index >= m_entries.size())
    {
        return;
    }
    const FinderEntry entry = m_entries[m_index];
    m_currentPixmap = QPixmap();
    m_visualLabel->clear();
    m_textView->clear();
    m_textBanner->hide();
    updateHeader();

    const PreviewKind kind = classifyPreviewPath(entry.fullPath, entry.isDir, entry.isSymlink);
    if (kind == PreviewKind::Pdf)
    {
        showPdfDocument(entry);
        return;
    }
    if (kind == PreviewKind::Video || kind == PreviewKind::Audio)
    {
        showMediaEntry(entry, kind == PreviewKind::Video);
        return;
    }
    if (kind == PreviewKind::Generic)
    {
        showInfoCard(entry, {});
        return;
    }

    if (kind == PreviewKind::Folder)
    {
        showInfoCard(entry, {QStringLiteral("Calculating size…")});
    }
    else
    {
        m_stack->setCurrentIndex(0);
    }

    const quint64 gen = m_generation;
    auto cancel = std::make_shared<std::atomic_bool>(false);
    m_cancel = cancel;
    QPointer<FinderQuickLookDialog> self(this);

    class QuickLookTask : public QRunnable
    {
      public:
        QuickLookTask(QPointer<FinderQuickLookDialog> dlg,
                      quint64 g,
                      std::shared_ptr<std::atomic_bool> c,
                      FinderEntry e,
                      PreviewKind k)
            : m_dlg(std::move(dlg)), m_gen(g), m_cancel(std::move(c)), m_entry(std::move(e)), m_kind(k)
        {
            setAutoDelete(true);
        }

        void run() override
        {
            if (m_cancel->load(std::memory_order_relaxed))
            {
                return;
            }
            QImage img;
            QString meta;
            QString text;
            bool textTruncated = false;
            bool isBinary = false;
            QStringList infoLines;
            bool useInfo = false;

            const QFileInfo fi(m_entry.fullPath);
            switch (m_kind)
            {
              case PreviewKind::Image:
              case PreviewKind::Svg:
              {
                  const bool isSvg = (m_kind == PreviewKind::Svg);
                  const bool isSvgz = m_entry.fullPath.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive);
                  const qint64 maxBytes = isSvg ? (2LL * 1024 * 1024) : kQuickLookMaxImageBytes;
                  if (!isSvgz && m_entry.fullPath.startsWith(QLatin1Char('/')))
                  {
                      const int fd = ::open(QFile::encodeName(m_entry.fullPath).constData(),
                                            O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
                      if (fd >= 0)
                      {
                          struct stat st{};
                          if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
                              st.st_size > 0 && st.st_size <= maxBytes)
                          {
                              QFile file;
                              if (file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
                              {
                                  QImageReader reader(&file);
                                  reader.setAutoTransform(true);
                                  if (reader.canRead())
                                  {
                                      const QSize orig = reader.size();
                                      if (isSvg)
                                      {
                                          reader.setScaledSize((orig.isValid() && orig.width() > 0 && orig.height() > 0)
                                                                   ? orig.scaled(1200, 900, Qt::KeepAspectRatio)
                                                                   : QSize(960, 720));
                                          img = reader.read();
                                          meta = QStringLiteral("SVG · %1").arg(formatByteSize(m_entry.size));
                                      }
                                      else if (orig.isValid() && orig.width() > 0 && orig.height() > 0 &&
                                               orig.width() <= kQuickLookMaxImageDim && orig.height() <= kQuickLookMaxImageDim)
                                      {
                                          reader.setScaledSize(orig.scaled(1200, 900, Qt::KeepAspectRatio));
                                          img = reader.read();
                                          meta = QStringLiteral("%1 · %2×%3 · %4")
                                                     .arg(m_entry.kind)
                                                     .arg(orig.width())
                                                     .arg(orig.height())
                                                     .arg(formatByteSize(m_entry.size));
                                      }
                                  }
                              }
                              else
                              {
                                  ::close(fd);
                              }
                          }
                          else
                          {
                              ::close(fd);
                          }
                      }
                  }
                  if (img.isNull())
                  {
                      useInfo = true;
                  }
                  break;
              }
              case PreviewKind::Text:
              {
                  text = readTextPreviewSafe(m_entry.fullPath, kQuickLookMaxTextBytes, &textTruncated, &isBinary);
                  if (isBinary)
                  {
                      useInfo = true;
                  }
                  break;
              }
              case PreviewKind::Pdf:
              {
                  img = renderPdfPageToImage(m_entry.fullPath, 960, 5000);
                  if (!img.isNull())
                  {
                      meta = QStringLiteral("PDF Document · Page 1 · %1").arg(formatByteSize(m_entry.size));
                  }
                  else
                  {
                      useInfo = true;
                      infoLines << QStringLiteral("PDF preview unavailable.");
                  }
                  break;
              }
              case PreviewKind::Video:
              {
                  img = extractVideoFrameToImage(m_entry.fullPath, 960, 5000);
                  const QStringList summary = probeMediaSummary(m_entry.fullPath, 3000);
                  if (!img.isNull())
                  {
                      QStringList parts;
                      parts << m_entry.kind;
                      parts << summary;
                      parts << formatByteSize(m_entry.size);
                      meta = parts.join(QStringLiteral(" · "));
                  }
                  else
                  {
                      useInfo = true;
                      infoLines = summary;
                  }
                  break;
              }
              case PreviewKind::Audio:
              {
                  useInfo = true;
                  infoLines = probeMediaSummary(m_entry.fullPath, 3000);
                  break;
              }
              case PreviewKind::Folder:
              {
                  useInfo = true;
                  const FolderStats st = calculateFolderStatsSafe(m_entry.fullPath, m_cancel.get());
                  infoLines << formatFolderStatsLines(st);
                  break;
              }
              case PreviewKind::Generic:
                useInfo = true;
                break;
            }

            if (m_cancel->load(std::memory_order_relaxed))
            {
                return;
            }

            if (QCoreApplication* app = QCoreApplication::instance())
            {
                QMetaObject::invokeMethod(
                    app,
                    [dlg = m_dlg, gen = m_gen, entry = m_entry, kind = m_kind,
                     img, meta, text, textTruncated, infoLines, useInfo]() {
                        if (!dlg || gen != dlg->m_generation || !dlg->isVisible())
                        {
                            return;
                        }
                        if (useInfo)
                        {
                            dlg->showInfoCard(entry, infoLines);
                        }
                        else if (kind == PreviewKind::Text)
                        {
                            dlg->m_textView->setPlainText(text);
                            dlg->m_textBanner->setVisible(textTruncated);
                            dlg->m_stack->setCurrentIndex(2);
                        }
                        else if (!img.isNull())
                        {
                            dlg->m_currentPixmap = QPixmap::fromImage(img);
                            dlg->m_visualMeta->setText(meta);
                            dlg->m_stack->setCurrentIndex(1);
                            dlg->updateVisualPixmap();
                        }
                        else
                        {
                            dlg->showInfoCard(entry, infoLines);
                        }
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderQuickLookDialog> m_dlg;
        quint64 m_gen = 0;
        std::shared_ptr<std::atomic_bool> m_cancel;
        FinderEntry m_entry;
        PreviewKind m_kind;
    };

    QThreadPool::globalInstance()->start(new QuickLookTask(self, gen, cancel, entry, kind));
}

void FinderQuickLookDialog::stepBy(int delta)
{
    if (m_entries.size() <= 1)
    {
        return;
    }
    const int n = static_cast<int>(m_entries.size());
    m_index = (m_index + delta + n) % n;
    showCurrent();
}

void FinderQuickLookDialog::keyPressEvent(QKeyEvent* event)
{
    switch (event->key())
    {
      case Qt::Key_Escape:
        if (isFullScreen())
        {
            toggleFullScreenMode();
            event->accept();
            return;
        }
        hide();
        event->accept();
        return;
      case Qt::Key_Space:
        if (m_stack && m_stack->currentIndex() == 5 && m_mediaPlayer)
        {
            if (m_mediaPlayer->playbackState() == QMediaPlayer::PlayingState) m_mediaPlayer->pause();
            else m_mediaPlayer->play();
            event->accept();
            return;
        }
        hide();
        event->accept();
        return;
      case Qt::Key_PageUp:
      case Qt::Key_Up:
        if (m_stack && m_stack->currentIndex() == 4 && m_pdfDoc && m_pdfPageIndex > 0)
        {
            --m_pdfPageIndex;
            renderCurrentPdfPage();
            event->accept();
            return;
        }
        stepBy(-1);
        event->accept();
        return;
      case Qt::Key_PageDown:
      case Qt::Key_Down:
        if (m_stack && m_stack->currentIndex() == 4 && m_pdfDoc && m_pdfPageIndex + 1 < m_pdfDoc->pageCount())
        {
            ++m_pdfPageIndex;
            renderCurrentPdfPage();
            event->accept();
            return;
        }
        stepBy(1);
        event->accept();
        return;
      case Qt::Key_Left:
        stepBy(-1);
        event->accept();
        return;
      case Qt::Key_Right:
        stepBy(1);
        event->accept();
        return;
      default:
        break;
    }
    QDialog::keyPressEvent(event);
}

void FinderQuickLookDialog::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    updateHeader();
    if (m_stack && m_stack->currentIndex() == 1)
    {
        updateVisualPixmap();
    }
    else if (m_stack && m_stack->currentIndex() == 4)
    {
        renderCurrentPdfPage();
    }
}

void FinderQuickLookDialog::closeEvent(QCloseEvent* event)
{
    cancelPending();
    QDialog::closeEvent(event);
}

void FinderQuickLookDialog::hideEvent(QHideEvent* event)
{
    cancelPending();
    QDialog::hideEvent(event);
}
