#include "finder-quicklook.hpp"
#include "finder-thumbs.hpp"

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
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QRunnable>
#include <QStackedWidget>
#include <QThreadPool>
#include <QToolButton>
#include <QVBoxLayout>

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

    root->addWidget(m_stack, 1);
}

void FinderQuickLookDialog::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    setStyleSheet(QStringLiteral("QDialog { background: %1; color: %2; } ")
                      .arg(spec.windowBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb)) +
                  finderScrollBarStylesheet(spec));
    m_header->setStyleSheet(QStringLiteral("background: %1; border-bottom: 1px solid %2;")
                                .arg(spec.toolbarTop.name(QColor::HexArgb),
                                     spec.divider.name(QColor::HexArgb)));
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
    m_closeBtn->setStyleSheet(btnCss);
    m_titleLabel->setStyleSheet(QStringLiteral("color: %1; background: transparent; border: none;")
                                    .arg(spec.textColor.name(QColor::HexArgb)));
    m_indexLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; background: transparent; border: none;")
                                    .arg(spec.mutedText.name(QColor::HexArgb)));
    const QString wellBg = spec.dark ? QStringLiteral("#141416") : QStringLiteral("#e8e8ec");
    m_visualLabel->setStyleSheet(QStringLiteral("background: %1;").arg(wellBg));
    m_visualMeta->setStyleSheet(QStringLiteral("background: %1; color: %2; font-size: 11px; border-top: 1px solid %3;")
                                    .arg(spec.toolbarBottom.name(QColor::HexArgb),
                                         spec.mutedText.name(QColor::HexArgb),
                                         spec.divider.name(QColor::HexArgb)));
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
      case Qt::Key_Space:
      case Qt::Key_Escape:
        hide();
        event->accept();
        return;
      case Qt::Key_Left:
      case Qt::Key_Up:
        stepBy(-1);
        event->accept();
        return;
      case Qt::Key_Right:
      case Qt::Key_Down:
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
