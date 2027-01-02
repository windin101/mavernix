#include "preview-window.hpp"

#include "app-menu-builder.hpp"

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPrintDialog>
#include <QPrinter>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QVBoxLayout>

PreviewWindow::PreviewWindow(AppThemeEngine* themeEngine, const QString& initialPath, QWidget* parent)
    : QMainWindow(parent), m_themeEngine(themeEngine)
{
    m_spec = themeEngine ? themeEngine->spec() : AppThemeSpec{};
    setWindowTitle(QStringLiteral("Preview"));
    resize(860, 620);
    buildMenus();
    buildUi();
    applyTheme(m_spec);
    if (m_themeEngine)
    {
        connect(m_themeEngine, &AppThemeEngine::themeChanged, this, &PreviewWindow::applyTheme);
    }
    if (!initialPath.isEmpty())
    {
        openPath(initialPath);
    }
}

void PreviewWindow::buildMenus()
{
    auto* bar = AppMenuBuilder::obtainMenuBar(this);
    auto* fileMenu = bar->addMenu(QStringLiteral("&File"));
    fileMenu->addAction(QStringLiteral("Open…"), QKeySequence::Open, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(
            this, QStringLiteral("Open Image or PDF"), QString(),
            QStringLiteral("Images & PDFs (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.svg *.pdf);;All Files (*)"));
        if (!p.isEmpty()) openPath(p);
    });
    fileMenu->addAction(QStringLiteral("Export…"), QKeySequence(QStringLiteral("Ctrl+Shift+S")), this, &PreviewWindow::showExportDialog);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Print…"), QKeySequence::Print, this, &PreviewWindow::printDocument);
    fileMenu->addSeparator();
    fileMenu->addAction(QStringLiteral("Close"), QKeySequence::Close, this, &QWidget::close);

    auto* viewMenu = bar->addMenu(QStringLiteral("&View"));
    viewMenu->addAction(QStringLiteral("Zoom In"), QKeySequence::ZoomIn, this, [this]() {
        m_zoom = qMin(8.0, m_zoom * 1.25);
        renderCurrentPage();
    });
    viewMenu->addAction(QStringLiteral("Zoom Out"), QKeySequence::ZoomOut, this, [this]() {
        m_zoom = qMax(0.1, m_zoom / 1.25);
        renderCurrentPage();
    });
    viewMenu->addAction(QStringLiteral("Actual Size"), QKeySequence(QStringLiteral("Ctrl+0")), this, [this]() {
        m_zoom = 1.0;
        renderCurrentPage();
    });
    viewMenu->addAction(QStringLiteral("Zoom to Fit"), QKeySequence(QStringLiteral("Ctrl+9")), this, &PreviewWindow::zoomToFit);

    auto* toolsMenu = bar->addMenu(QStringLiteral("&Tools"));
    toolsMenu->addAction(QStringLiteral("Rotate Left"), QKeySequence(QStringLiteral("Ctrl+L")), this, [this]() {
        m_doc.rotateLeft();
        populateThumbnails();
        renderCurrentPage();
    });
    toolsMenu->addAction(QStringLiteral("Rotate Right"), QKeySequence(QStringLiteral("Ctrl+R")), this, [this]() {
        m_doc.rotateRight();
        populateThumbnails();
        renderCurrentPage();
    });
    toolsMenu->addSeparator();
    toolsMenu->addAction(QStringLiteral("Flip Horizontal"), this, [this]() {
        m_doc.flipHorizontal();
        renderCurrentPage();
    });
    toolsMenu->addAction(QStringLiteral("Flip Vertical"), this, [this]() {
        m_doc.flipVertical();
        renderCurrentPage();
    });
    toolsMenu->addSeparator();
    toolsMenu->addAction(QStringLiteral("Adjust Size…"), this, &PreviewWindow::showResizeDialog);
    toolsMenu->addAction(QStringLiteral("Show Inspector"), QKeySequence(QStringLiteral("Ctrl+I")), this, &PreviewWindow::showInspector);
}

void PreviewWindow::buildUi()
{
    auto* splitter = new QSplitter(Qt::Horizontal, this);

    m_thumbs = new QListWidget(splitter);
    m_thumbs->setViewMode(QListView::IconMode);
    m_thumbs->setIconSize(QSize(96, 120));
    m_thumbs->setResizeMode(QListView::Adjust);
    m_thumbs->setMovement(QListView::Static);
    m_thumbs->setFixedWidth(138);
    m_thumbs->setVisible(false);
    connect(m_thumbs, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < m_doc.pageCount())
        {
            m_currentPage = row;
            renderCurrentPage();
        }
    });

    m_scroll = new QScrollArea(splitter);
    m_scroll->setAlignment(Qt::AlignCenter);
    m_canvas = new QLabel(QStringLiteral("Open an image or PDF with File → Open…"), m_scroll);
    m_canvas->setAlignment(Qt::AlignCenter);
    m_scroll->setWidget(m_canvas);
    m_scroll->setWidgetResizable(false);

    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);

    m_statusLabel = new QLabel(this);
    statusBar()->addPermanentWidget(m_statusLabel);
}

void PreviewWindow::applyTheme(const AppThemeSpec& spec)
{
    m_spec = spec;
    setStyleSheet(QStringLiteral(
                      "QMainWindow { background: %1; }"
                      "QScrollArea { background: %2; border: none; }"
                      "QListWidget { background: %3; color: %4; border: none; border-right: 1px solid %5; }"
                      "QLabel { color: %4; }"
                      "QStatusBar { background: %6; color: %7; border-top: 1px solid %5; }")
                      .arg(finderCssColor(spec.windowBg),
                           finderCssColor(spec.galleryPreviewBg),
                           finderCssColor(spec.sidebarBg),
                           finderCssColor(spec.textColor),
                           finderCssColor(spec.divider),
                           finderCssColor(spec.toolbarBottom),
                           finderCssColor(spec.mutedText)) +
                  finderScrollBarStylesheet(spec));
    menuBar()->setStyleSheet(finderMenuStylesheet(spec));
}

void PreviewWindow::openPath(const QString& path)
{
    QString err;
    if (!m_doc.load(path, &err))
    {
        QMessageBox::warning(this, QStringLiteral("Preview"), err);
        return;
    }
    m_currentPage = 0;
    setWindowTitle(QFileInfo(path).fileName() + QStringLiteral(" — Preview"));
    populateThumbnails();
    zoomToFit();
}

void PreviewWindow::populateThumbnails()
{
    m_thumbs->clear();
    const int pages = m_doc.pageCount();
    m_thumbs->setVisible(pages > 1);
    if (pages <= 1) return;

    for (int i = 0; i < pages; ++i)
    {
        const QImage thumb = m_doc.renderPage(i, 0.2);
        auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(thumb)), QString::number(i + 1));
        m_thumbs->addItem(item);
    }
    m_thumbs->setCurrentRow(qBound(0, m_currentPage, pages - 1));
}

void PreviewWindow::renderCurrentPage()
{
    if (m_doc.kind() == PreviewDocument::Kind::None)
    {
        m_canvas->setText(QStringLiteral("Open an image or PDF with File → Open…"));
        m_canvas->adjustSize();
        m_statusLabel->clear();
        return;
    }
    const QImage img = m_doc.renderPage(m_currentPage, m_zoom);
    if (img.isNull()) return;
    const QPixmap pm = QPixmap::fromImage(img);
    m_canvas->setPixmap(pm);
    m_canvas->resize(pm.size());

    const QSize sz = m_doc.pagePixelSize(m_currentPage);
    m_statusLabel->setText(QStringLiteral("%1  ·  %2×%3  ·  %4%  ·  Page %5/%6")
                               .arg(m_doc.formatName())
                               .arg(sz.width())
                               .arg(sz.height())
                               .arg(qRound(m_zoom * 100.0))
                               .arg(m_currentPage + 1)
                               .arg(m_doc.pageCount()));
}

void PreviewWindow::zoomToFit()
{
    const QSize sz = m_doc.pagePixelSize(m_currentPage);
    if (!sz.isValid() || sz.isEmpty())
    {
        m_zoom = 1.0;
        renderCurrentPage();
        return;
    }
    const QSize avail = m_scroll->viewport()->size() - QSize(28, 28);
    if (avail.width() > 40 && avail.height() > 40)
    {
        const double sx = static_cast<double>(avail.width()) / static_cast<double>(sz.width());
        const double sy = static_cast<double>(avail.height()) / static_cast<double>(sz.height());
        m_zoom = qBound(0.1, qMin(1.0, qMin(sx, sy)), 8.0);
    }
    else
    {
        m_zoom = 1.0;
    }
    renderCurrentPage();
}

void PreviewWindow::showExportDialog()
{
    if (m_doc.kind() == PreviewDocument::Kind::None) return;
    const QString dest = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export As"), QFileInfo(m_doc.filePath()).completeBaseName() + QStringLiteral(".png"),
        QStringLiteral("PNG Image (*.png);;JPEG Image (*.jpg *.jpeg);;WebP Image (*.webp)"));
    if (dest.isEmpty()) return;
    const QString fmt = QFileInfo(dest).suffix().isEmpty() ? QStringLiteral("PNG") : QFileInfo(dest).suffix().toUpper();
    QString err;
    if (!m_doc.exportImage(dest, fmt, 92, &err))
    {
        QMessageBox::warning(this, QStringLiteral("Export Failed"), err);
    }
}

void PreviewWindow::showResizeDialog()
{
    if (m_doc.kind() != PreviewDocument::Kind::Image)
    {
        QMessageBox::information(this, QStringLiteral("Adjust Size"), QStringLiteral("Resizing is available for image files."));
        return;
    }
    const QSize cur = m_doc.pagePixelSize(0);
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Adjust Size"));
    auto* form = new QFormLayout(&dlg);
    auto* wSpin = new QSpinBox(&dlg);
    wSpin->setRange(1, 16384);
    wSpin->setValue(cur.width());
    auto* hSpin = new QSpinBox(&dlg);
    hSpin->setRange(1, 16384);
    hSpin->setValue(cur.height());
    form->addRow(QStringLiteral("Width:"), wSpin);
    form->addRow(QStringLiteral("Height:"), hSpin);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(btns);
    if (dlg.exec() == QDialog::Accepted)
    {
        m_doc.resizeImage(QSize(wSpin->value(), hSpin->value()));
        renderCurrentPage();
    }
}

void PreviewWindow::showInspector()
{
    QMessageBox::information(this, QStringLiteral("Inspector"), m_doc.inspectorSummary(m_currentPage));
}

void PreviewWindow::printDocument()
{
    if (m_doc.kind() == PreviewDocument::Kind::None) return;
    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dlg(&printer, this);
    if (dlg.exec() != QDialog::Accepted) return;

    QPainter painter(&printer);
    const int pages = m_doc.pageCount();
    for (int i = 0; i < pages; ++i)
    {
        if (i > 0) printer.newPage();
        const QImage img = m_doc.renderPage(i, 2.0);
        const QRect pageRect = printer.pageLayout().paintRectPixels(printer.resolution());
        const QSize scaled = img.size().scaled(pageRect.size(), Qt::KeepAspectRatio);
        painter.drawImage(QRect(pageRect.topLeft(), scaled), img);
    }
}
