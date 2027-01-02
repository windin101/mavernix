#include "finder-gallery.hpp"
#include "finder-thumbs.hpp"

#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QMetaObject>
#include <QPdfDocument>
#include <QPointer>
#include <QPushButton>
#include <QRunnable>
#include <QSplitter>
#include <QThreadPool>
#include <QVBoxLayout>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

FinderGalleryView::FinderGalleryView(QWidget* parent)
    : QWidget(parent)
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    // Hero preview area
    m_previewContainer = new QWidget(m_splitter);
    auto* pvLay = new QVBoxLayout(m_previewContainer);
    pvLay->setContentsMargins(24, 24, 24, 24);
    m_heroLabel = new QLabel(QStringLiteral("Select an item to preview"), m_previewContainer);
    m_heroLabel->setAlignment(Qt::AlignCenter);
    m_heroLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_heroLabel->setMinimumSize(160, 120);
    pvLay->addWidget(m_heroLabel, 1);
    m_splitter->addWidget(m_previewContainer);

    // Metadata inspector
    m_inspector = new QWidget(m_splitter);
    m_inspector->setFixedWidth(250);
    auto* insLay = new QVBoxLayout(m_inspector);
    insLay->setContentsMargins(16, 18, 16, 16);
    insLay->setSpacing(10);

    m_nameLabel = new QLabel(m_inspector);
    m_nameLabel->setTextFormat(Qt::PlainText);
    m_nameLabel->setWordWrap(true);
    QFont nf = m_nameLabel->font();
    nf.setBold(true);
    nf.setPixelSize(14);
    m_nameLabel->setFont(nf);
    insLay->addWidget(m_nameLabel);

    m_kindLabel = new QLabel(m_inspector);
    m_kindLabel->setTextFormat(Qt::PlainText);
    insLay->addWidget(m_kindLabel);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 6, 0, 6);
    form->setSpacing(6);
    m_sizeVal = new QLabel(m_inspector);
    m_createdVal = new QLabel(m_inspector);
    m_modifiedVal = new QLabel(m_inspector);
    m_tagsVal = new QLabel(m_inspector);
    m_tagsVal->setWordWrap(true);
    for (QLabel* lbl : {m_sizeVal, m_createdVal, m_modifiedVal, m_tagsVal})
    {
        lbl->setTextFormat(Qt::PlainText);
    }
    form->addRow(QStringLiteral("Size:"), m_sizeVal);
    form->addRow(QStringLiteral("Created:"), m_createdVal);
    form->addRow(QStringLiteral("Modified:"), m_modifiedVal);
    form->addRow(QStringLiteral("Tags:"), m_tagsVal);
    insLay->addLayout(form);

    insLay->addStretch(1);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(6);
    m_openBtn = new QPushButton(QStringLiteral("Open"), m_inspector);
    m_qlBtn = new QPushButton(QStringLiteral("Quick Look"), m_inspector);
    m_infoBtn = new QPushButton(QStringLiteral("Info"), m_inspector);
    for (QPushButton* b : {m_openBtn, m_qlBtn, m_infoBtn})
    {
        b->setEnabled(false);
        btnRow->addWidget(b);
    }
    insLay->addLayout(btnRow);
    m_splitter->addWidget(m_inspector);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 0);

    root->addWidget(m_splitter, 1);

    // Bottom filmstrip
    m_stripContainer = new QWidget(this);
    auto* stripLay = new QVBoxLayout(m_stripContainer);
    stripLay->setContentsMargins(0, 0, 0, 0);
    stripLay->setSpacing(0);

    m_strip = new QListView(m_stripContainer);
    m_strip->setViewMode(QListView::IconMode);
    m_strip->setFlow(QListView::LeftToRight);
    m_strip->setWrapping(false);
    m_strip->setResizeMode(QListView::Adjust);
    m_strip->setMovement(QListView::Static);
    m_strip->setUniformItemSizes(true);
    m_strip->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_strip->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_strip->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_strip->setFrameShape(QFrame::NoFrame);
    m_strip->setContextMenuPolicy(Qt::CustomContextMenu);
    m_strip->setEditTriggers(QAbstractItemView::EditKeyPressed);
    m_strip->installEventFilter(this);
    stripLay->addWidget(m_strip);

    root->addWidget(m_stripContainer);

    connect(m_openBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentEntry.fullPath.isEmpty()) emit entryActivated(m_currentEntry);
    });
    connect(m_qlBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentEntry.fullPath.isEmpty()) emit quickLookRequested();
    });
    connect(m_infoBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentEntry.fullPath.isEmpty()) emit getInfoRequested(m_currentEntry.fullPath);
    });
    connect(m_strip, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (m_model)
        {
            const FinderEntry e = m_model->entryAt(idx.row());
            if (!e.fullPath.isEmpty()) emit entryActivated(e);
        }
    });
    connect(m_strip, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        emit contextMenuForEntries(m_strip->viewport()->mapToGlobal(pos), selectedEntries());
    });
}

void FinderGalleryView::setModel(FinderDirModel* model)
{
    m_model = model;
    m_strip->setModel(model);
    if (m_strip->selectionModel())
    {
        connect(m_strip->selectionModel(), &QItemSelectionModel::selectionChanged,
                this, &FinderGalleryView::updateHeroFromSelection);
        connect(m_strip->selectionModel(), &QItemSelectionModel::currentChanged,
                this, &FinderGalleryView::updateHeroFromSelection);
    }
    if (model)
    {
        connect(model, &QAbstractItemModel::modelReset, this, [this]() {
            if (m_model && m_model->rowCount() > 0)
            {
                m_strip->setCurrentIndex(m_model->index(0, FinderDirModel::ColName));
            }
            updateHeroFromSelection();
        });
    }
}

void FinderGalleryView::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const int thumbPx = qBound(40, spec.galleryThumbSize, 96);
    m_strip->setIconSize(QSize(thumbPx, thumbPx));
    m_strip->setGridSize(QSize(thumbPx + 24, thumbPx + 28));
    m_stripContainer->setFixedHeight(thumbPx + 42);

    const QColor previewBg = spec.galleryPreviewBg.isValid() ? spec.galleryPreviewBg : spec.contentBg;
    const QColor inspectorBg = spec.galleryInspectorBg.isValid() ? spec.galleryInspectorBg : spec.sidebarBg;
    const QColor stripBg = spec.galleryStripBg.isValid() ? spec.galleryStripBg : spec.sidebarBg;
    const QColor stripBorder = spec.galleryStripBorder.isValid() ? spec.galleryStripBorder : spec.divider;

    m_previewContainer->setStyleSheet(QStringLiteral("background-color: %1;").arg(previewBg.name(QColor::HexRgb)));
    m_inspector->setStyleSheet(QStringLiteral("QWidget { background-color: %1; color: %2; } "
                                              "QPushButton { background-color: %3; color: %2; "
                                              "border: 1px solid %4; border-radius: %5px; padding: 4px 8px; } "
                                              "QPushButton:hover { background-color: %6; }")
                                   .arg(inspectorBg.name(QColor::HexRgb),
                                        spec.textColor.name(QColor::HexRgb),
                                        spec.buttonBg.name(QColor::HexRgb),
                                        spec.buttonBorder.name(QColor::HexRgb))
                                   .arg(qMin(spec.controlRadius, 6))
                                   .arg(spec.buttonHover.name(QColor::HexRgb)));
    m_kindLabel->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;")
                                   .arg(spec.mutedText.name(QColor::HexRgb)));
    m_stripContainer->setStyleSheet(QStringLiteral("background-color: %1; border-top: 1px solid %2;")
                                        .arg(stripBg.name(QColor::HexRgb),
                                             stripBorder.name(QColor::HexRgb)));
    m_strip->setStyleSheet(QStringLiteral("QListView { background-color: %1; color: %2; border: none; outline: none; } "
                                          "QListView::item { border-radius: %3px; padding: 4px; } "
                                          "QListView::item:selected { background-color: %4; color: %5; }")
                               .arg(stripBg.name(QColor::HexRgb),
                                    spec.textColor.name(QColor::HexRgb))
                               .arg(spec.selectionRadius)
                               .arg(spec.accent.name(QColor::HexRgb),
                                    spec.highlightText.name(QColor::HexRgb)) +
                           finderScrollBarStylesheet(spec));
}

QVector<FinderEntry> FinderGalleryView::selectedEntries() const
{
    QVector<FinderEntry> out;
    if (!m_model || !m_strip->selectionModel())
    {
        return out;
    }
    QList<int> seenRows;
    for (const QModelIndex& idx : m_strip->selectionModel()->selectedIndexes())
    {
        if (idx.isValid() && !seenRows.contains(idx.row()))
        {
            seenRows.append(idx.row());
            const FinderEntry e = m_model->entryAt(idx.row());
            if (!e.fullPath.isEmpty()) out.push_back(e);
        }
    }
    return out;
}

void FinderGalleryView::selectAll()
{
    m_strip->selectAll();
}

bool FinderGalleryView::editSelected()
{
    if (!m_strip->selectionModel()) return false;
    const QModelIndex cur = m_strip->currentIndex();
    if (cur.isValid())
    {
        m_strip->edit(cur.siblingAtColumn(FinderDirModel::ColName));
        return true;
    }
    return false;
}

void FinderGalleryView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    rescaleHeroPixmap();
}

bool FinderGalleryView::eventFilter(QObject* obj, QEvent* event)
{
    if (obj == m_strip && event->type() == QEvent::KeyPress)
    {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Space && ke->modifiers() == Qt::NoModifier)
        {
            emit quickLookRequested();
            return true;
        }
        if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) && m_strip->currentIndex().isValid())
        {
            editSelected();
            return true;
        }
        if (((ke->modifiers() & Qt::ControlModifier) &&
             (ke->key() == Qt::Key_O || ke->key() == Qt::Key_Down)) &&
            !m_currentEntry.fullPath.isEmpty())
        {
            emit entryActivated(m_currentEntry);
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

void FinderGalleryView::rescaleHeroPixmap()
{
    if (m_heroPixmap.isNull())
    {
        return;
    }
    const QSize target = m_heroLabel->size().boundedTo(m_heroPixmap.size());
    if (target.width() > 0 && target.height() > 0)
    {
        m_heroLabel->setPixmap(m_heroPixmap.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void FinderGalleryView::updateHeroFromSelection()
{
    ++m_previewGen;
    const QVector<FinderEntry> sel = selectedEntries();
    if (sel.isEmpty())
    {
        m_currentEntry = {};
        m_heroPixmap = QPixmap();
        m_heroLabel->clear();
        m_heroLabel->setText(QStringLiteral("Select an item to preview"));
        m_nameLabel->clear();
        m_kindLabel->clear();
        m_sizeVal->clear();
        m_createdVal->clear();
        m_modifiedVal->clear();
        m_tagsVal->clear();
        m_openBtn->setEnabled(false);
        m_qlBtn->setEnabled(false);
        m_infoBtn->setEnabled(false);
        return;
    }

    const FinderEntry e = sel.first();
    m_currentEntry = e;
    m_nameLabel->setText(e.displayName);
    m_kindLabel->setText(e.kind);
    m_sizeVal->setText(e.isDir ? QStringLiteral("--") : formatByteSize(e.size));
    const QFileInfo fi(e.fullPath);
    const QDateTime birth = fi.birthTime();
    m_createdVal->setText(birth.isValid() ? birth.toString(QStringLiteral("d MMM yyyy, HH:mm")) : QStringLiteral("--"));
    m_modifiedVal->setText(e.modified.isValid() ? e.modified.toString(QStringLiteral("d MMM yyyy, HH:mm")) : QStringLiteral("--"));
    m_tagsVal->setText(e.tags.isEmpty() ? QStringLiteral("None") : e.tags.join(QStringLiteral(", ")));
    m_openBtn->setEnabled(true);
    m_qlBtn->setEnabled(true);
    m_infoBtn->setEnabled(!e.fullPath.endsWith(QLatin1String(".desktop")) || fi.exists());

    // Show large icon immediately while async preview loads.
    QIcon icon = QIcon::fromTheme(e.iconName);
    if (icon.isNull())
    {
        icon = QIcon::fromTheme(e.isDir ? QStringLiteral("folder") : QStringLiteral("text-x-generic"));
    }
    m_heroPixmap = icon.pixmap(256, 256);
    rescaleHeroPixmap();

    const PreviewKind pk = classifyPreviewPath(e.fullPath, e.isDir, e.isSymlink);
    if (pk != PreviewKind::Image && pk != PreviewKind::Svg && pk != PreviewKind::Pdf)
    {
        return;
    }

    const quint64 gen = m_previewGen;
    QPointer<FinderGalleryView> self(this);
    const QString path = e.fullPath;

    class GalleryPreviewTask : public QRunnable
    {
      public:
        GalleryPreviewTask(QPointer<FinderGalleryView> v, quint64 g, QString p, PreviewKind k)
            : m_view(std::move(v)), m_gen(g), m_path(std::move(p)), m_kind(k)
        {
            setAutoDelete(true);
        }
        void run() override
        {
            QImage img;
            if (m_kind == PreviewKind::Pdf)
            {
                QPdfDocument doc;
                if (doc.load(m_path) == QPdfDocument::Error::None && doc.pageCount() > 0)
                {
                    const QSizeF pts = doc.pagePointSize(0);
                    const QSize target = pts.isValid() && pts.width() > 0 && pts.height() > 0
                                             ? pts.toSize().scaled(960, 720, Qt::KeepAspectRatio)
                                             : QSize(720, 960);
                    img = doc.render(0, target);
                }
            }
            else
            {
                const int fd = ::open(QFile::encodeName(m_path).constData(),
                                      O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
                if (fd >= 0)
                {
                    struct stat st{};
                    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
                        st.st_size > 0 && st.st_size <= 40LL * 1024 * 1024)
                    {
                        QFile file;
                        if (file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
                        {
                            QImageReader reader(&file);
                            reader.setAutoTransform(true);
                            const QSize orig = reader.size();
                            if (reader.canRead() && orig.isValid() && orig.width() > 0 && orig.height() > 0 &&
                                orig.width() <= 8192 && orig.height() <= 8192)
                            {
                                reader.setScaledSize(orig.scaled(1200, 900, Qt::KeepAspectRatio));
                                img = reader.read();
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
            if (img.isNull()) return;
            if (QCoreApplication* app = QCoreApplication::instance())
            {
                QMetaObject::invokeMethod(
                    app,
                    [v = m_view, g = m_gen, img]() {
                        if (!v || g != v->m_previewGen) return;
                        v->m_heroPixmap = QPixmap::fromImage(img);
                        v->rescaleHeroPixmap();
                    },
                    Qt::QueuedConnection);
            }
        }

      private:
        QPointer<FinderGalleryView> m_view;
        quint64 m_gen = 0;
        QString m_path;
        PreviewKind m_kind = PreviewKind::Generic;
    };
    QThreadPool::globalInstance()->start(new GalleryPreviewTask(self, gen, path, pk));
}
