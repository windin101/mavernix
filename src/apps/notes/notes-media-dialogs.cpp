#include "notes-media-dialogs.hpp"
#include "oauth-common.hpp"

#include <QAudioDevice>
#include <QAudioInput>
#include <QAudioOutput>
#include <QBuffer>
#include <QButtonGroup>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QMediaRecorder>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPdfDocument>
#include <QPdfPageNavigator>
#include <QPdfView>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QSlider>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <memory>
#include <vector>

namespace
{

void clearBtnIcons(QDialogButtonBox* box)
{
    if (!box)
    {
        return;
    }
    for (QAbstractButton* b : box->buttons())
    {
        b->setIcon(QIcon());
    }
}

QString fmtMs(qint64 ms)
{
    if (ms < 0)
    {
        ms = 0;
    }
    const qint64 totalSec = ms / 1000;
    const qint64 mins = totalSec / 60;
    const qint64 secs = totalSec % 60;
    return QStringLiteral("%1:%2").arg(mins, 2, 10, QLatin1Char('0')).arg(secs, 2, 10, QLatin1Char('0'));
}

enum class DrawTool
{
    Pen,
    Highlighter,
    Arrow,
    Rect,
    Text,
};

class MarkupCanvasWidget : public QWidget
{
  public:
    explicit MarkupCanvasWidget(const QImage& baseImg, QWidget* parent = nullptr)
        : QWidget(parent), m_image(baseImg.convertToFormat(QImage::Format_ARGB32))
    {
        setMinimumSize(qMin(900, qMax(360, m_image.width())), qMin(640, qMax(260, m_image.height())));
        resize(m_image.size());
        setCursor(Qt::CrossCursor);
    }

    void setTool(DrawTool t) { m_tool = t; }
    void setColor(const QColor& c) { m_color = c; }
    void setStrokeWidth(int w) { m_strokeWidth = qBound(2, w, 24); }
    const QImage& image() const { return m_image; }

    void undo()
    {
        if (!m_undoStack.empty())
        {
            m_image = m_undoStack.back();
            m_undoStack.pop_back();
            update();
        }
    }

    void clearAll()
    {
        pushUndo();
        m_image.fill(Qt::white);
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor(0x2c, 0x2c, 0x2e));
        const QRect dst = displayRect();
        p.drawImage(dst, m_image);

        if (m_dragging && (m_tool == DrawTool::Arrow || m_tool == DrawTool::Rect))
        {
            QPen pen(m_color, m_strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            const QPointF a = imgToWidget(m_startPos);
            const QPointF b = imgToWidget(m_curPos);
            if (m_tool == DrawTool::Rect)
            {
                p.drawRect(QRectF(a, b).normalized());
            }
            else
            {
                drawArrow(p, a, b, m_strokeWidth);
            }
        }
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
        {
            return;
        }
        const QPointF ip = widgetToImg(event->position());
        if (m_tool == DrawTool::Text)
        {
            bool ok = false;
            const QString txt = QInputDialog::getText(this, QStringLiteral("Add Text"),
                                                      QStringLiteral("Annotation text:"), QLineEdit::Normal, QString(),
                                                      &ok);
            if (ok && !txt.isEmpty())
            {
                pushUndo();
                QPainter p(&m_image);
                p.setRenderHint(QPainter::Antialiasing, true);
                QFont f = font();
                f.setPointSize(qMax(14, m_strokeWidth * 3));
                f.setBold(true);
                p.setFont(f);
                p.setPen(m_color);
                p.drawText(ip, txt);
                update();
            }
            return;
        }
        pushUndo();
        m_dragging = true;
        m_startPos = ip;
        m_curPos = ip;
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!m_dragging)
        {
            return;
        }
        const QPointF ip = widgetToImg(event->position());
        if (m_tool == DrawTool::Pen || m_tool == DrawTool::Highlighter)
        {
            QPainter p(&m_image);
            p.setRenderHint(QPainter::Antialiasing, true);
            QColor col = m_color;
            int w = m_strokeWidth;
            if (m_tool == DrawTool::Highlighter)
            {
                col.setAlpha(95);
                w = qMax(14, m_strokeWidth * 3);
            }
            p.setPen(QPen(col, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(m_curPos, ip);
        }
        m_curPos = ip;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!m_dragging || event->button() != Qt::LeftButton)
        {
            return;
        }
        m_dragging = false;
        const QPointF ip = widgetToImg(event->position());
        if (m_tool == DrawTool::Arrow || m_tool == DrawTool::Rect)
        {
            QPainter p(&m_image);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(m_color, m_strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            if (m_tool == DrawTool::Rect)
            {
                p.drawRect(QRectF(m_startPos, ip).normalized());
            }
            else
            {
                drawArrow(p, m_startPos, ip, m_strokeWidth);
            }
        }
        update();
    }

  private:
    static void drawArrow(QPainter& p, const QPointF& from, const QPointF& to, int strokeW)
    {
        p.drawLine(from, to);
        const double angle = std::atan2(to.y() - from.y(), to.x() - from.x());
        const double headLen = qMax(12.0, strokeW * 3.5);
        const QPointF p1(to.x() - headLen * std::cos(angle - 0.5), to.y() - headLen * std::sin(angle - 0.5));
        const QPointF p2(to.x() - headLen * std::cos(angle + 0.5), to.y() - headLen * std::sin(angle + 0.5));
        p.drawLine(to, p1);
        p.drawLine(to, p2);
    }

    void pushUndo()
    {
        if (m_undoStack.size() >= 30)
        {
            m_undoStack.erase(m_undoStack.begin());
        }
        m_undoStack.push_back(m_image.copy());
    }

    QRect displayRect() const
    {
        const QSize fit = m_image.size().scaled(size(), Qt::KeepAspectRatio);
        return QRect((width() - fit.width()) / 2, (height() - fit.height()) / 2, fit.width(), fit.height());
    }

    QPointF widgetToImg(const QPointF& wp) const
    {
        const QRect d = displayRect();
        if (d.width() <= 0 || d.height() <= 0)
        {
            return wp;
        }
        return QPointF((wp.x() - d.left()) * m_image.width() / d.width(),
                       (wp.y() - d.top()) * m_image.height() / d.height());
    }

    QPointF imgToWidget(const QPointF& ip) const
    {
        const QRect d = displayRect();
        return QPointF(d.left() + ip.x() * d.width() / qMax(1, m_image.width()),
                       d.top() + ip.y() * d.height() / qMax(1, m_image.height()));
    }

    QImage m_image;
    std::vector<QImage> m_undoStack;
    DrawTool m_tool = DrawTool::Pen;
    QColor m_color = QColor(Qt::black);
    int m_strokeWidth = 4;
    bool m_dragging = false;
    QPointF m_startPos;
    QPointF m_curPos;
};

} // namespace

// ============================================================================
// ImageMarkupDialog
// ============================================================================

ImageMarkupDialog::ImageMarkupDialog(const QString& imagePath, bool newBlankSketch, const FinderThemeSpec& theme,
                                     QWidget* parent)
    : QDialog(parent), m_imagePath(imagePath)
{
    setWindowTitle(newBlankSketch ? QStringLiteral("New Sketch") : QStringLiteral("Markup Image"));
    resize(860, 620);
    setStyleSheet(finderDialogStylesheet(theme) + finderComboStylesheet(theme));

    QImage base;
    if (!newBlankSketch)
    {
        base.load(imagePath);
    }
    if (base.isNull())
    {
        base = QImage(960, 640, QImage::Format_ARGB32);
        base.fill(Qt::white);
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(6);
    auto* canvas = new MarkupCanvasWidget(base, this);

    auto* toolGroup = new QButtonGroup(this);
    auto addTool = [&](const QString& label, DrawTool tool, bool checked) {
        auto* btn = new QPushButton(label, this);
        btn->setCheckable(true);
        btn->setChecked(checked);
        toolGroup->addButton(btn);
        connect(btn, &QPushButton::clicked, this, [canvas, tool]() { canvas->setTool(tool); });
        bar->addWidget(btn);
    };
    addTool(QStringLiteral("Pen"), DrawTool::Pen, true);
    addTool(QStringLiteral("Highlighter"), DrawTool::Highlighter, false);
    addTool(QStringLiteral("Arrow"), DrawTool::Arrow, false);
    addTool(QStringLiteral("Rect"), DrawTool::Rect, false);
    addTool(QStringLiteral("Text"), DrawTool::Text, false);

    bar->addSpacing(8);
    const QColor paletteColors[] = {Qt::black, QColor(QStringLiteral("#ff3b30")), QColor(QStringLiteral("#d69800")),
                                    QColor(QStringLiteral("#0a84ff")), QColor(QStringLiteral("#30d158")), Qt::white};
    for (const QColor& col : paletteColors)
    {
        auto* cb = new QPushButton(this);
        cb->setFixedSize(22, 22);
        cb->setStyleSheet(QStringLiteral("QPushButton { background-color: %1; border: 1px solid #888; border-radius: 11px; }")
                              .arg(col.name(QColor::HexRgb)));
        connect(cb, &QPushButton::clicked, this, [canvas, col]() { canvas->setColor(col); });
        bar->addWidget(cb);
    }

    bar->addSpacing(8);
    auto* widthSlider = new QSlider(Qt::Horizontal, this);
    widthSlider->setRange(2, 24);
    widthSlider->setValue(4);
    widthSlider->setFixedWidth(90);
    connect(widthSlider, &QSlider::valueChanged, canvas, &MarkupCanvasWidget::setStrokeWidth);
    bar->addWidget(widthSlider);

    bar->addStretch();
    auto* undoBtn = new QPushButton(QStringLiteral("Undo"), this);
    connect(undoBtn, &QPushButton::clicked, canvas, &MarkupCanvasWidget::undo);
    bar->addWidget(undoBtn);
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, canvas, &MarkupCanvasWidget::undo);

    auto* clearBtn = new QPushButton(QStringLiteral("Clear"), this);
    connect(clearBtn, &QPushButton::clicked, canvas, &MarkupCanvasWidget::clearAll);
    bar->addWidget(clearBtn);
    root->addLayout(bar);

    root->addWidget(canvas, 1);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    clearBtnIcons(box);
    connect(box, &QDialogButtonBox::accepted, this, [this, canvas]() {
        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        if (!buf.open(QIODevice::WriteOnly) || !canvas->image().save(&buf, "PNG") ||
            !OAuthCommon::writePrivateAtomicFile(m_imagePath, pngBytes))
        {
            QMessageBox::warning(this, QStringLiteral("Save Failed"),
                                 QStringLiteral("Could not save image markup to disk."));
            return;
        }
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(box);
}

// ============================================================================
// PdfViewerDialog
// ============================================================================

PdfViewerDialog::PdfViewerDialog(const QString& pdfPath, const FinderThemeSpec& theme, QWidget* parent)
    : QDialog(parent), m_pdfPath(pdfPath)
{
    setWindowTitle(QFileInfo(pdfPath).fileName());
    resize(820, 740);
    setStyleSheet(finderDialogStylesheet(theme));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    m_doc = new QPdfDocument(this);
    m_doc->load(pdfPath);

    m_view = new QPdfView(this);
    m_view->setDocument(m_doc);
    m_view->setPageMode(QPdfView::PageMode::MultiPage);
    m_view->setZoomMode(QPdfView::ZoomMode::FitToWidth);

    auto* bar = new QHBoxLayout();
    auto* prevBtn = new QPushButton(QStringLiteral("Prev"), this);
    auto* nextBtn = new QPushButton(QStringLiteral("Next"), this);
    m_pageLabel = new QLabel(this);
    auto* zoomOutBtn = new QPushButton(QStringLiteral("\u2212"), this);
    auto* zoom100Btn = new QPushButton(QStringLiteral("100%"), this);
    auto* zoomInBtn = new QPushButton(QStringLiteral("+"), this);
    auto* fitBtn = new QPushButton(QStringLiteral("Fit Width"), this);
    auto* extBtn = new QPushButton(QStringLiteral("Open Externally"), this);
    auto* closeBtn = new QPushButton(QStringLiteral("Close"), this);

    bar->addWidget(prevBtn);
    bar->addWidget(nextBtn);
    bar->addWidget(m_pageLabel);
    bar->addStretch();
    bar->addWidget(zoomOutBtn);
    bar->addWidget(zoom100Btn);
    bar->addWidget(zoomInBtn);
    bar->addWidget(fitBtn);
    bar->addWidget(extBtn);
    bar->addWidget(closeBtn);
    root->addLayout(bar);
    root->addWidget(m_view, 1);

    connect(prevBtn, &QPushButton::clicked, this, [this]() {
        auto* nav = m_view->pageNavigator();
        nav->jump(qMax(0, nav->currentPage() - 1), {});
        updatePageLabel();
    });
    connect(nextBtn, &QPushButton::clicked, this, [this]() {
        auto* nav = m_view->pageNavigator();
        nav->jump(qMin(qMax(0, m_doc->pageCount() - 1), nav->currentPage() + 1), {});
        updatePageLabel();
    });
    connect(zoomOutBtn, &QPushButton::clicked, this, [this]() {
        m_view->setZoomMode(QPdfView::ZoomMode::Custom);
        m_view->setZoomFactor(qMax(0.25, m_view->zoomFactor() * 0.85));
    });
    connect(zoomInBtn, &QPushButton::clicked, this, [this]() {
        m_view->setZoomMode(QPdfView::ZoomMode::Custom);
        m_view->setZoomFactor(qMin(4.0, m_view->zoomFactor() * 1.15));
    });
    connect(zoom100Btn, &QPushButton::clicked, this, [this]() {
        m_view->setZoomMode(QPdfView::ZoomMode::Custom);
        m_view->setZoomFactor(1.0);
    });
    connect(fitBtn, &QPushButton::clicked, this, [this]() { m_view->setZoomMode(QPdfView::ZoomMode::FitToWidth); });
    connect(extBtn, &QPushButton::clicked, this, [this]() { QDesktopServices::openUrl(QUrl::fromLocalFile(m_pdfPath)); });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_view->pageNavigator(), &QPdfPageNavigator::currentPageChanged, this, [this]() { updatePageLabel(); });

    updatePageLabel();
}

void PdfViewerDialog::updatePageLabel()
{
    const int total = m_doc->pageCount();
    const int cur = total > 0 ? (m_view->pageNavigator()->currentPage() + 1) : 0;
    m_pageLabel->setText(QStringLiteral("Page %1 / %2").arg(cur).arg(total));
}

// ============================================================================
// AudioPlayerCard
// ============================================================================

AudioPlayerCard::AudioPlayerCard(const QString& audioAbsPath, const QString& audioRelPath, const QString& displayName,
                                 const FinderThemeSpec& theme, QWidget* parent, bool lockedNote)
    : QFrame(parent), m_absPath(audioAbsPath), m_relPath(audioRelPath), m_lockedNote(lockedNote)
{
    setFrameShape(QFrame::StyledPanel);
    setStyleSheet(QStringLiteral("AudioPlayerCard { background-color: %1; border: 1px solid %2; border-radius: 10px; }"
                                 "QLabel { background: transparent; border: none; color: %3; }"
                                 "QPushButton { padding: 3px 8px; border-radius: 6px; border: 1px solid %2;"
                                 "background-color: %4; color: %3; font-size: 11px; }")
                      .arg(finderCssColor(theme.altRowBg))
                      .arg(finderCssColor(theme.divider))
                      .arg(finderCssColor(theme.textColor))
                      .arg(finderCssColor(theme.buttonBg)));

    m_player = new QMediaPlayer(this);
    m_audioOutput = new QAudioOutput(this);
    m_player->setAudioOutput(m_audioOutput);
    m_player->setSource(QUrl::fromLocalFile(audioAbsPath));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 8);
    root->setSpacing(6);

    auto* top = new QHBoxLayout();
    auto* nameLbl = new QLabel(QStringLiteral("\U0001F399 ") + displayName, this);
    nameLbl->setTextFormat(Qt::PlainText);
    nameLbl->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 12px;"));
    top->addWidget(nameLbl, 1);

    auto* back15 = new QPushButton(QStringLiteral("\u21BA15"), this);
    m_playBtn = new QPushButton(QStringLiteral("\u25B6"), this);
    auto* fwd15 = new QPushButton(QStringLiteral("15\u21BB"), this);
    auto* transBtn = new QPushButton(QStringLiteral("Transcript"), this);
    transBtn->setCheckable(true);

    top->addWidget(back15);
    top->addWidget(m_playBtn);
    top->addWidget(fwd15);
    top->addWidget(transBtn);
    root->addLayout(top);

    auto* seekRow = new QHBoxLayout();
    m_seekSlider = new QSlider(Qt::Horizontal, this);
    m_seekSlider->setRange(0, 0);
    m_timeLabel = new QLabel(QStringLiteral("00:00 / 00:00"), this);
    m_timeLabel->setStyleSheet(QStringLiteral("font-size: 10px; color: %1;").arg(finderCssColor(theme.mutedText)));
    seekRow->addWidget(m_seekSlider, 1);
    seekRow->addWidget(m_timeLabel);
    root->addLayout(seekRow);

    m_transcriptEdit = new QPlainTextEdit(this);
    m_transcriptEdit->setPlaceholderText(
        m_lockedNote ? QStringLiteral("Transcripts are disabled for locked notes (would be stored unencrypted).")
                     : QStringLiteral("Transcript / call notes (auto-saved & searchable)…"));
    m_transcriptEdit->setReadOnly(m_lockedNote);
    m_transcriptEdit->setFixedHeight(86);
    m_transcriptEdit->setVisible(false);
    root->addWidget(m_transcriptEdit);

    if (!m_lockedNote && !QStandardPaths::findExecutable(QStringLiteral("whisper-cli")).isEmpty())
    {
        auto* whisperBtn = new QPushButton(QStringLiteral("Transcribe (whisper-cli)"), this);
        whisperBtn->setVisible(false);
        connect(transBtn, &QPushButton::toggled, whisperBtn, &QWidget::setVisible);
        connect(whisperBtn, &QPushButton::clicked, this, &AudioPlayerCard::runWhisperIfAvailable);
        root->addWidget(whisperBtn, 0, Qt::AlignRight);
    }

    connect(transBtn, &QPushButton::toggled, m_transcriptEdit, &QWidget::setVisible);
    connect(m_playBtn, &QPushButton::clicked, this, [this]() {
        if (m_player->playbackState() == QMediaPlayer::PlayingState)
        {
            m_player->pause();
        }
        else
        {
            m_player->play();
        }
    });
    connect(back15, &QPushButton::clicked, this,
            [this]() { m_player->setPosition(qMax<qint64>(0, m_player->position() - 15000)); });
    connect(fwd15, &QPushButton::clicked, this,
            [this]() { m_player->setPosition(qMin(m_player->duration(), m_player->position() + 15000)); });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState st) {
        m_playBtn->setText(st == QMediaPlayer::PlayingState ? QStringLiteral("\u23F8") : QStringLiteral("\u25B6"));
    });
    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 dur) {
        m_seekSlider->setRange(0, static_cast<int>(qMin<qint64>(dur, INT_MAX)));
        updateTimeLabel();
    });
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 pos) {
        if (!m_seeking)
        {
            m_seekSlider->setValue(static_cast<int>(qMin<qint64>(pos, INT_MAX)));
        }
        updateTimeLabel();
    });
    connect(m_seekSlider, &QSlider::sliderPressed, this, [this]() { m_seeking = true; });
    connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
        m_seeking = false;
        m_player->setPosition(m_seekSlider->value());
    });

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(600);
    if (!m_lockedNote)
    {
        connect(&m_saveTimer, &QTimer::timeout, this, &AudioPlayerCard::saveTranscript);
        connect(m_transcriptEdit, &QPlainTextEdit::textChanged, this, [this]() { m_saveTimer.start(); });
        loadTranscript();
    }
}

void AudioPlayerCard::loadTranscript()
{
    if (m_lockedNote)
    {
        return;
    }
    QByteArray data;
    if (OAuthCommon::readPrivateFileBounded(m_absPath + QStringLiteral(".txt"), 512 * 1024, data))
    {
        m_transcriptEdit->setPlainText(QString::fromUtf8(data));
        m_saveTimer.stop();
    }
}

void AudioPlayerCard::saveTranscript()
{
    if (m_lockedNote)
    {
        return;
    }
    const QString text = m_transcriptEdit->toPlainText();
    if (OAuthCommon::writePrivateAtomicFile(m_absPath + QStringLiteral(".txt"), text.toUtf8()))
    {
        emit transcriptChanged(m_relPath, text);
    }
}

void AudioPlayerCard::updateTimeLabel()
{
    m_timeLabel->setText(QStringLiteral("%1 / %2").arg(fmtMs(m_player->position()), fmtMs(m_player->duration())));
}

void AudioPlayerCard::runWhisperIfAvailable()
{
    if (m_lockedNote)
    {
        return;
    }
    const QString bin = QStandardPaths::findExecutable(QStringLiteral("whisper-cli"));
    if (bin.isEmpty())
    {
        return;
    }
    constexpr qint64 kMaxWhisperBytes = 256 * 1024;
    auto* proc = new QProcess(this);
    auto* timer = new QTimer(proc);
    timer->setSingleShot(true);
    timer->setInterval(60000);
    connect(timer, &QTimer::timeout, proc, &QProcess::kill);

    auto outBuf = std::make_shared<QByteArray>();
    auto done = std::make_shared<bool>(false);
    connect(proc, &QProcess::readyReadStandardOutput, this, [proc, outBuf, kMaxWhisperBytes]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        if (outBuf->size() + chunk.size() > kMaxWhisperBytes)
        {
            outBuf->append(chunk.left(qMax<qsizetype>(0, kMaxWhisperBytes - outBuf->size())));
            proc->kill();
            return;
        }
        outBuf->append(chunk);
    });
    auto finish = [this, proc, timer, outBuf, done](bool ok) {
        if (*done)
        {
            return;
        }
        *done = true;
        timer->stop();
        if (ok)
        {
            const QByteArray tail = proc->readAllStandardOutput();
            if (!tail.isEmpty() && outBuf->size() < kMaxWhisperBytes)
            {
                outBuf->append(tail.left(qMax<qsizetype>(0, kMaxWhisperBytes - outBuf->size())));
            }
            const QString text = QString::fromUtf8(*outBuf).trimmed();
            if (!text.isEmpty())
            {
                m_transcriptEdit->setPlainText(text);
                saveTranscript();
            }
        }
        proc->deleteLater();
    };
    connect(proc, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) finish(false);
    });
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [finish](int code, QProcess::ExitStatus st) { finish(st == QProcess::NormalExit && code == 0); });
    timer->start();
    proc->start(bin, {QStringLiteral("-f"), m_absPath, QStringLiteral("-nt")});
}

// ============================================================================
// AudioRecorderBar
// ============================================================================

AudioRecorderBar::AudioRecorderBar(const FinderThemeSpec& theme, QWidget* parent) : QFrame(parent)
{
    setFrameShape(QFrame::StyledPanel);
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(12, 6, 12, 6);
    lay->setSpacing(10);

    auto* dot = new QLabel(QStringLiteral("\u25CF Recording"), this);
    dot->setStyleSheet(QStringLiteral("color: #ff3b30; font-weight: 600; background: transparent; border: none;"));
    lay->addWidget(dot);

    m_timeLabel = new QLabel(QStringLiteral("00:00.0"), this);
    m_timeLabel->setStyleSheet(QStringLiteral("font-family: monospace; font-weight: 600; background: transparent; border: none;"));
    lay->addWidget(m_timeLabel);
    lay->addStretch();

    m_pauseBtn = new QPushButton(QStringLiteral("Pause"), this);
    m_doneBtn = new QPushButton(QStringLiteral("Done"), this);
    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);
    lay->addWidget(m_pauseBtn);
    lay->addWidget(m_doneBtn);
    lay->addWidget(m_cancelBtn);

    connect(m_pauseBtn, &QPushButton::clicked, this, &AudioRecorderBar::togglePause);
    connect(m_doneBtn, &QPushButton::clicked, this, &AudioRecorderBar::finishRecording);
    connect(m_cancelBtn, &QPushButton::clicked, this, &AudioRecorderBar::stopAndCancel);

    m_elapsedTimer.setInterval(100);
    connect(&m_elapsedTimer, &QTimer::timeout, this, [this]() {
        if (!m_paused)
        {
            m_elapsedMs += 100;
            updateTimerLabel();
        }
    });

    applyTheme(theme);
    setVisible(false);
}

void AudioRecorderBar::applyTheme(const FinderThemeSpec& theme)
{
    setStyleSheet(QStringLiteral("AudioRecorderBar { background-color: %1; border-bottom: 1px solid %2; }"
                                 "QPushButton { padding: 3px 10px; border: 1px solid %2; border-radius: 6px;"
                                 "background-color: %3; color: %4; font-size: 12px; }")
                      .arg(finderCssColor(theme.altRowBg))
                      .arg(finderCssColor(theme.divider))
                      .arg(finderCssColor(theme.buttonBg))
                      .arg(finderCssColor(theme.textColor)));
}

bool AudioRecorderBar::startRecording(const QString& outputAbsPath, const QString& outputRelPath, QString* errorOut)
{
    if (QMediaDevices::defaultAudioInput().isNull())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("No microphone / audio input device detected.");
        }
        return false;
    }

    stopAndCancel();
    m_outAbs = outputAbsPath;
    m_outRel = outputRelPath;

    if (!m_session)
    {
        m_session = new QMediaCaptureSession(this);
        m_input = new QAudioInput(QMediaDevices::defaultAudioInput(), this);
        m_recorder = new QMediaRecorder(this);
        m_session->setAudioInput(m_input);
        m_session->setRecorder(m_recorder);
    }

    m_recorder->setOutputLocation(QUrl::fromLocalFile(outputAbsPath));
    m_recorder->record();

    m_elapsedMs = 0;
    m_paused = false;
    m_recording = true;
    m_pauseBtn->setText(QStringLiteral("Pause"));
    updateTimerLabel();
    m_elapsedTimer.start();
    setVisible(true);
    return true;
}

void AudioRecorderBar::togglePause()
{
    if (!m_recorder || !m_recording)
    {
        return;
    }
    if (m_paused)
    {
        m_recorder->record();
        m_paused = false;
        m_pauseBtn->setText(QStringLiteral("Pause"));
    }
    else
    {
        m_recorder->pause();
        m_paused = true;
        m_pauseBtn->setText(QStringLiteral("Resume"));
    }
}

void AudioRecorderBar::finishRecording()
{
    if (!m_recording)
    {
        return;
    }
    m_elapsedTimer.stop();
    m_recording = false;
    if (m_recorder)
    {
        m_recorder->stop();
    }
    setVisible(false);
    emit recordingFinished(m_outRel, QFileInfo(m_outAbs).fileName());
}

void AudioRecorderBar::stopAndCancel()
{
    const bool wasRec = m_recording;
    m_elapsedTimer.stop();
    m_recording = false;
    m_paused = false;
    if (m_recorder && wasRec)
    {
        m_recorder->stop();
    }
    if (wasRec && !m_outAbs.isEmpty())
    {
        QFile::remove(m_outAbs);
    }
    setVisible(false);
    if (wasRec)
    {
        emit recordingCancelled();
    }
}

void AudioRecorderBar::updateTimerLabel()
{
    const qint64 tenths = (m_elapsedMs / 100) % 10;
    m_timeLabel->setText(QStringLiteral("%1.%2").arg(fmtMs(m_elapsedMs)).arg(tenths));
}
