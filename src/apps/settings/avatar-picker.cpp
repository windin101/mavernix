#include "avatar-picker.hpp"

#include <functional>

#include <QButtonGroup>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLinearGradient>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QRadialGradient>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{

struct GradientPair
{
    QColor top;
    QColor bottom;
};

const GradientPair kMonogramGradients[] = {
    {QColor(0x5a, 0xc8, 0xfa), QColor(0x00, 0x7a, 0xff)}, // Blue
    {QColor(0xbf, 0x5a, 0xf2), QColor(0x7d, 0x2a, 0xe8)}, // Purple
    {QColor(0xff, 0x64, 0x82), QColor(0xd7, 0x00, 0x4b)}, // Pink
    {QColor(0xff, 0x69, 0x61), QColor(0xd7, 0x00, 0x15)}, // Red
    {QColor(0xff, 0xb3, 0x40), QColor(0xff, 0x6a, 0x00)}, // Orange
    {QColor(0xff, 0xe0, 0x66), QColor(0xd4, 0x9b, 0x00)}, // Yellow
    {QColor(0x5e, 0xd9, 0x72), QColor(0x24, 0x8a, 0x3d)}, // Green
    {QColor(0x64, 0xd2, 0xff), QColor(0x00, 0x71, 0xa4)}, // Teal
    {QColor(0x8e, 0x8e, 0x93), QColor(0x48, 0x48, 0x4a)}, // Graphite
    {QColor(0x7d, 0x7a, 0xff), QColor(0x36, 0x34, 0xa3)}, // Indigo
};
constexpr int kMonogramGradientCount = static_cast<int>(sizeof(kMonogramGradients) / sizeof(kMonogramGradients[0]));

const QColor kEmojiBgColors[] = {
    QColor(0xd6, 0xe8, 0xff),
    QColor(0xe6, 0xd8, 0xff),
    QColor(0xff, 0xd9, 0xe6),
    QColor(0xff, 0xe5, 0xc7),
    QColor(0xff, 0xf4, 0xc2),
    QColor(0xd4, 0xf2, 0xdc),
    QColor(0xc9, 0xf0, 0xf7),
    QColor(0xe5, 0xe5, 0xea),
};
constexpr int kEmojiBgCount = static_cast<int>(sizeof(kEmojiBgColors) / sizeof(kEmojiBgColors[0]));

const char* const kEmojiList[] = {
    "🚀", "🎧", "☕", "🎮", "🐱", "🦊",
    "🦉", "🐻", "🎸", "📷", "⚡", "🌿",
    "🏔️", "🌊", "🎨", "💻", "🔧", "🌟",
    "🌙", "🔥", "🧭", "🛸", "🐉", "🍀",
};
constexpr int kEmojiCount = static_cast<int>(sizeof(kEmojiList) / sizeof(kEmojiList[0]));

QPixmap circularPixmapFromImage(const QImage& img, int size)
{
    const int dpr = 2;
    QPixmap out(size * dpr, size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    QPainterPath clip;
    clip.addEllipse(0, 0, size, size);
    painter.setClipPath(clip);

    if (!img.isNull())
    {
        const QImage scaled =
            img.scaled(size * dpr, size * dpr, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const int sx = (scaled.width() - size * dpr) / 2;
        const int sy = (scaled.height() - size * dpr) / 2;
        painter.drawImage(QRect(0, 0, size, size), scaled, QRect(sx, sy, size * dpr, size * dpr));
    }
    else
    {
        painter.fillRect(0, 0, size, size, QColor(0xd1, 0xd1, 0xd6));
    }

    painter.setClipping(false);
    QPen ring(QColor(0, 0, 0, 38), 1.0);
    painter.setPen(ring);
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QRectF(0.5, 0.5, size - 1.0, size - 1.0));
    painter.end();
    return out;
}

QImage centerCropSquare(const QImage& src, int targetSize)
{
    if (src.isNull())
    {
        return QImage();
    }
    const int side = qMin(src.width(), src.height());
    const QImage cropped = src.copy((src.width() - side) / 2, (src.height() - side) / 2, side, side);
    return cropped.scaled(targetSize, targetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_ARGB32);
}

QFont pickEmojiFont(int pixelSize)
{
    static const QStringList candidates = {
        QStringLiteral("Noto Color Emoji"),
        QStringLiteral("Apple Color Emoji"),
        QStringLiteral("Twemoji"),
        QStringLiteral("Segoe UI Emoji"),
    };
    const QStringList families = QFontDatabase::families();
    QFont font;
    for (const QString& name : candidates)
    {
        if (families.contains(name))
        {
            font.setFamily(name);
            break;
        }
    }
    font.setPixelSize(pixelSize);
    return font;
}

class SwatchButton : public QPushButton
{
  public:
    SwatchButton(const QColor& top, const QColor& bottom, int diameter, QWidget* parent = nullptr)
        : QPushButton(parent), top_color(top), bottom_color(bottom)
    {
        setCheckable(true);
        setFixedSize(diameter, diameter);
        setCursor(Qt::PointingHandCursor);
        setFlat(true);
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bounds(3.0, 3.0, width() - 6.0, height() - 6.0);
        QLinearGradient grad(bounds.topLeft(), bounds.bottomLeft());
        grad.setColorAt(0.0, top_color);
        grad.setColorAt(1.0, bottom_color);
        p.setBrush(grad);
        p.setPen(QPen(QColor(0, 0, 0, 36), 1.0));
        p.drawEllipse(bounds);

        if (isChecked())
        {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0x00, 0x7a, 0xff), 2.0));
            p.drawEllipse(QRectF(1.0, 1.0, width() - 2.0, height() - 2.0));
        }
    }

  private:
    QColor top_color;
    QColor bottom_color;
};

} // namespace

// Interactive circular drag-to-pan / zoom photo cropper.
class CropPreviewWidget : public QWidget
{
  public:
    explicit CropPreviewWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedSize(200, 200);
        setCursor(Qt::OpenHandCursor);
    }

    void setSourceImage(const QImage& img)
    {
        source = img;
        zoom = 1.0;
        offset = QPointF(0.0, 0.0);
        update();
        emitChanged();
    }

    bool hasImage() const { return !source.isNull(); }

    void setZoom(double z)
    {
        zoom = qBound(1.0, z, 3.0);
        clampOffset();
        update();
        emitChanged();
    }

    QImage renderCropped(int size) const
    {
        QImage out(size, size, QImage::Format_ARGB32);
        out.fill(Qt::transparent);
        if (source.isNull())
        {
            return out;
        }
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF target = computeDrawRect(size, size, size);
        p.drawImage(target, source);
        p.end();
        return out;
    }

    std::function<void()> onChanged;

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);

        const int margin = 12;
        const int diameter = qMin(width(), height()) - margin * 2;
        const QRectF circle((width() - diameter) / 2.0, (height() - diameter) / 2.0, diameter, diameter);

        p.fillRect(rect(), QColor(0x1c, 0x1c, 0x1e));
        if (source.isNull())
        {
            p.setPen(QColor(255, 255, 255, 160));
            p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No photo selected"));
            return;
        }

        const QRectF drawRect = computeDrawRect(width(), height(), diameter);
        p.drawImage(drawRect, source);

        // Dim outside the circular aperture.
        QPainterPath mask;
        mask.addRect(rect());
        QPainterPath hole;
        hole.addEllipse(circle);
        mask = mask.subtracted(hole);
        p.fillPath(mask, QColor(0, 0, 0, 140));

        p.setPen(QPen(QColor(255, 255, 255, 220), 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(circle);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && !source.isNull())
        {
            dragging = true;
            last_pos = event->position();
            setCursor(Qt::ClosedHandCursor);
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!dragging || source.isNull())
        {
            return;
        }
        const QPointF delta = event->position() - last_pos;
        last_pos = event->position();
        const int diameter = qMin(width(), height()) - 24;
        if (diameter > 0)
        {
            offset += delta / static_cast<double>(diameter);
            clampOffset();
            update();
            emitChanged();
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override
    {
        dragging = false;
        setCursor(Qt::OpenHandCursor);
    }

  private:
    QRectF computeDrawRect(int w, int h, int diameter) const
    {
        const double srcW = source.width();
        const double srcH = source.height();
        const double baseScale = static_cast<double>(diameter) / qMin(srcW, srcH);
        const double scale = baseScale * zoom;
        const double drawW = srcW * scale;
        const double drawH = srcH * scale;
        const double cx = w / 2.0 + offset.x() * diameter;
        const double cy = h / 2.0 + offset.y() * diameter;
        return QRectF(cx - drawW / 2.0, cy - drawH / 2.0, drawW, drawH);
    }

    void clampOffset()
    {
        if (source.isNull())
        {
            offset = QPointF(0.0, 0.0);
            return;
        }
        const double srcW = source.width();
        const double srcH = source.height();
        const double minDim = qMin(srcW, srcH);
        const double maxX = qMax(0.0, ((srcW / minDim) * zoom - 1.0) / 2.0);
        const double maxY = qMax(0.0, ((srcH / minDim) * zoom - 1.0) / 2.0);
        offset.setX(qBound(-maxX, offset.x(), maxX));
        offset.setY(qBound(-maxY, offset.y(), maxY));
    }

    void emitChanged()
    {
        if (onChanged)
        {
            onChanged();
        }
    }

    QImage source;
    double zoom = 1.0;
    QPointF offset;
    bool dragging = false;
    QPointF last_pos;
};

AvatarPickerDialog::AvatarPickerDialog(const QString& initialName, const QString& currentPicturePath, QWidget* parent)
    : QDialog(parent), current_picture_path(currentPicturePath), selected_emoji(QString::fromUtf8(kEmojiList[0]))
{
    setWindowTitle(QStringLiteral("Choose User Picture"));
    setModal(true);
    resize(560, 420);
    setMinimumSize(540, 390);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 14);
    root->setSpacing(12);

    auto* body = new QHBoxLayout;
    body->setSpacing(14);
    root->addLayout(body, 1);

    // Left column: live 104×104 circular preview + category list.
    auto* left_col = new QVBoxLayout;
    left_col->setSpacing(12);

    preview_label = new QLabel;
    preview_label->setFixedSize(104, 104);
    preview_label->setAlignment(Qt::AlignCenter);
    auto* preview_wrap = new QHBoxLayout;
    preview_wrap->addStretch();
    preview_wrap->addWidget(preview_label);
    preview_wrap->addStretch();
    left_col->addLayout(preview_wrap);

    categories = new QListWidget;
    categories->setFixedWidth(135);
    categories->setIconSize(QSize(18, 18));
    categories->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("image-x-generic")), QStringLiteral("Gallery")));
    categories->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("draw-text")), QStringLiteral("Monogram")));
    categories->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("face-smile")), QStringLiteral("Emoji")));
    categories->addItem(new QListWidgetItem(
        QIcon::fromTheme(QStringLiteral("document-open")), QStringLiteral("Photo…")));
    left_col->addWidget(categories, 1);
    body->addLayout(left_col);

    // Right column: stacked editor pages.
    pages = new QStackedWidget;
    body->addWidget(pages, 1);

    // Page 0: Gallery
    gallery_list = new QListWidget;
    gallery_list->setViewMode(QListWidget::IconMode);
    gallery_list->setResizeMode(QListWidget::Adjust);
    gallery_list->setMovement(QListWidget::Static);
    gallery_list->setIconSize(QSize(56, 56));
    gallery_list->setGridSize(QSize(68, 68));
    gallery_list->setSpacing(4);
    gallery_list->setWordWrap(false);
    gallery_list->setUniformItemSizes(true);
    connect(gallery_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item != nullptr)
        {
            loadGalleryImage(item->data(Qt::UserRole).toString());
        }
    });
    pages->addWidget(gallery_list);

    // Page 1: Monogram
    auto* monogram_page = new QWidget;
    auto* mono_layout = new QVBoxLayout(monogram_page);
    mono_layout->setContentsMargins(10, 12, 10, 10);
    mono_layout->setSpacing(14);

    auto* initials_row = new QHBoxLayout;
    auto* initials_label = new QLabel(QStringLiteral("Initials:"));
    monogram_edit = new QLineEdit(initialsFromName(initialName));
    monogram_edit->setMaxLength(2);
    monogram_edit->setFixedWidth(72);
    monogram_edit->setAlignment(Qt::AlignCenter);
    QFont mono_font = SettingsUI::adjustedFont(monogram_edit->font(), 4);
    mono_font.setBold(true);
    monogram_edit->setFont(mono_font);
    connect(monogram_edit, &QLineEdit::textChanged, this, [this](const QString& text) {
        const QString upper = text.toUpper();
        if (upper != text)
        {
            monogram_edit->setText(upper);
            return;
        }
        renderMonogram();
    });
    initials_row->addWidget(initials_label);
    initials_row->addWidget(monogram_edit);
    initials_row->addStretch();
    mono_layout->addLayout(initials_row);

    auto* color_label = new QLabel(QStringLiteral("Background:"));
    mono_layout->addWidget(color_label);

    auto* swatch_grid = new QGridLayout;
    swatch_grid->setSpacing(8);
    auto* mono_group = new QButtonGroup(this);
    mono_group->setExclusive(true);
    for (int i = 0; i < kMonogramGradientCount; i++)
    {
        auto* btn = new SwatchButton(kMonogramGradients[i].top, kMonogramGradients[i].bottom, 34);
        btn->setChecked(i == monogram_color_index);
        mono_group->addButton(btn, i);
        swatch_grid->addWidget(btn, i / 5, i % 5);
    }
    connect(mono_group, &QButtonGroup::idClicked, this, [this](int id) {
        monogram_color_index = id;
        renderMonogram();
    });
    auto* swatch_wrap = new QHBoxLayout;
    swatch_wrap->addLayout(swatch_grid);
    swatch_wrap->addStretch();
    mono_layout->addLayout(swatch_wrap);
    mono_layout->addStretch();
    pages->addWidget(monogram_page);

    // Page 2: Emoji
    auto* emoji_page = new QWidget;
    auto* emoji_layout = new QVBoxLayout(emoji_page);
    emoji_layout->setContentsMargins(6, 6, 6, 6);
    emoji_layout->setSpacing(12);

    auto* emoji_grid = new QGridLayout;
    emoji_grid->setSpacing(4);
    auto* emoji_group = new QButtonGroup(this);
    emoji_group->setExclusive(true);
    const QFont emoji_btn_font = pickEmojiFont(22);
    for (int i = 0; i < kEmojiCount; i++)
    {
        const QString glyph = QString::fromUtf8(kEmojiList[i]);
        auto* btn = new QPushButton(glyph);
        btn->setFont(emoji_btn_font);
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setFixedSize(46, 46);
        btn->setCursor(Qt::PointingHandCursor);
        emoji_group->addButton(btn, i);
        emoji_grid->addWidget(btn, i / 6, i % 6);
    }
    connect(emoji_group, &QButtonGroup::idClicked, this, [this](int id) {
        if (id >= 0 && id < kEmojiCount)
        {
            selected_emoji = QString::fromUtf8(kEmojiList[id]);
            renderEmoji();
        }
    });
    emoji_layout->addLayout(emoji_grid);

    auto* emoji_bg_row = new QHBoxLayout;
    emoji_bg_row->setSpacing(6);
    emoji_bg_row->addWidget(new QLabel(QStringLiteral("Tint:")));
    auto* emoji_bg_group = new QButtonGroup(this);
    emoji_bg_group->setExclusive(true);
    for (int i = 0; i < kEmojiBgCount; i++)
    {
        const QColor c = kEmojiBgColors[i];
        auto* btn = new SwatchButton(c.lighter(108), c.darker(108), 26);
        btn->setChecked(i == emoji_color_index);
        emoji_bg_group->addButton(btn, i);
        emoji_bg_row->addWidget(btn);
    }
    emoji_bg_row->addStretch();
    connect(emoji_bg_group, &QButtonGroup::idClicked, this, [this](int id) {
        emoji_color_index = id;
        renderEmoji();
    });
    emoji_layout->addLayout(emoji_bg_row);
    emoji_layout->addStretch();
    pages->addWidget(emoji_page);

    // Page 3: Photo crop
    auto* photo_page = new QWidget;
    auto* photo_layout = new QVBoxLayout(photo_page);
    photo_layout->setContentsMargins(10, 8, 10, 8);
    photo_layout->setSpacing(10);

    auto* choose_btn = new QPushButton(QStringLiteral("Choose Image File…"));
    connect(choose_btn, &QPushButton::clicked, this, &AvatarPickerDialog::choosePhotoFile);
    auto* choose_row = new QHBoxLayout;
    choose_row->addWidget(choose_btn);
    choose_row->addStretch();
    photo_layout->addLayout(choose_row);

    crop_widget = new CropPreviewWidget;
    crop_widget->onChanged = [this]() { renderPhotoCrop(); };
    auto* crop_wrap = new QHBoxLayout;
    crop_wrap->addStretch();
    crop_wrap->addWidget(crop_widget);
    crop_wrap->addStretch();
    photo_layout->addLayout(crop_wrap);

    auto* zoom_row = new QHBoxLayout;
    zoom_row->addWidget(new QLabel(QStringLiteral("Zoom:")));
    zoom_slider = new QSlider(Qt::Horizontal);
    zoom_slider->setRange(100, 300);
    zoom_slider->setValue(100);
    zoom_slider->setEnabled(false);
    connect(zoom_slider, &QSlider::valueChanged, this, [this](int value) {
        crop_widget->setZoom(value / 100.0);
    });
    zoom_row->addWidget(zoom_slider, 1);
    photo_layout->addLayout(zoom_row);

    photo_hint = new QLabel(QStringLiteral("Drag inside the circle to reposition the photo."));
    photo_hint->setFont(scaled_font(photo_hint->font(), small_words_scale));
    photo_hint->setEnabled(false);
    photo_layout->addWidget(photo_hint);
    photo_layout->addStretch();
    pages->addWidget(photo_page);

    // Bottom buttons.
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    remove_button = new QPushButton(QStringLiteral("Remove Picture"));
    remove_button->setEnabled(!current_picture_path.isEmpty() && QFileInfo::exists(current_picture_path));
    connect(remove_button, &QPushButton::clicked, this, [this]() {
        remove_requested = true;
        accept();
    });
    auto* cancel_button = new QPushButton(QStringLiteral("Cancel"));
    connect(cancel_button, &QPushButton::clicked, this, &QDialog::reject);
    save_button = new QPushButton(QStringLiteral("Save"));
    save_button->setDefault(true);
    save_button->setEnabled(false);
    connect(save_button, &QPushButton::clicked, this, &QDialog::accept);

    buttons->addWidget(remove_button);
    buttons->addStretch();
    buttons->addWidget(cancel_button);
    buttons->addWidget(save_button);
    root->addLayout(buttons);

    connect(categories, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0)
        {
            return;
        }
        pages->setCurrentIndex(row);
        if (row == 0)
        {
            if (!gallery_loaded)
            {
                populateGallery();
            }
            if (auto* item = gallery_list->currentItem())
            {
                loadGalleryImage(item->data(Qt::UserRole).toString());
            }
        }
        else if (row == 1)
        {
            renderMonogram();
        }
        else if (row == 2)
        {
            renderEmoji();
        }
        else if (row == 3)
        {
            renderPhotoCrop();
        }
    });

    // Seed preview with current picture if one exists.
    if (!current_picture_path.isEmpty() && QFileInfo::exists(current_picture_path))
    {
        QImage existing(current_picture_path);
        if (!existing.isNull())
        {
            current_image = centerCropSquare(existing, 256);
            has_selection = true;
            updatePreview();
        }
    }

    populateGallery();
    categories->setCurrentRow(0);
    if (!has_selection && gallery_list->count() > 0)
    {
        gallery_list->setCurrentRow(0);
    }
    updatePreview();
}

void AvatarPickerDialog::populateGallery()
{
    gallery_loaded = true;
    gallery_list->clear();

    QStringList dirs = {
        QStringLiteral("/usr/share/plasma/avatars/photos"),
        QStringLiteral("/usr/share/plasma/avatars"),
        QStringLiteral("/usr/share/pixmaps/faces"),
        QStringLiteral("/usr/share/pixmaps/avatars"),
    };
    const QDir themes_dir(QDir::homePath() + QStringLiteral("/.local/share/mavernix/themes"));
    if (themes_dir.exists())
    {
        for (const QFileInfo& theme : themes_dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        {
            const QString wp = theme.absoluteFilePath() + QStringLiteral("/wallpapers");
            if (QFileInfo::exists(wp))
            {
                dirs.append(wp);
            }
        }
    }

    const QStringList filters = {
        QStringLiteral("*.png"),
        QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"),
        QStringLiteral("*.webp"),
        QStringLiteral("*.bmp"),
    };

    constexpr int kMaxGalleryImages = 48;
    int added = 0;
    for (const QString& dir_path : dirs)
    {
        if (added >= kMaxGalleryImages)
        {
            break;
        }
        const QDir dir(dir_path);
        if (!dir.exists())
        {
            continue;
        }
        for (const QFileInfo& fi : dir.entryInfoList(filters, QDir::Files, QDir::Name))
        {
            if (added >= kMaxGalleryImages)
            {
                break;
            }
            QImageReader reader(fi.absoluteFilePath());
            reader.setAutoTransform(true);
            const QSize orig = reader.size();
            if (orig.isValid() && orig.width() > 0 && orig.height() > 0)
            {
                QSize scaled = orig;
                scaled.scale(112, 112, Qt::KeepAspectRatioByExpanding);
                reader.setScaledSize(scaled);
            }
            const QImage thumb = reader.read();
            if (thumb.isNull())
            {
                continue;
            }
            auto* item = new QListWidgetItem(QIcon(circularPixmapFromImage(thumb, 56)), QString(), gallery_list);
            item->setData(Qt::UserRole, fi.absoluteFilePath());
            item->setToolTip(fi.completeBaseName());
            added++;
        }
    }

    if (added == 0)
    {
        gallery_list->addItem(new QListWidgetItem(QStringLiteral("No images found")));
    }
}

void AvatarPickerDialog::loadGalleryImage(const QString& path)
{
    if (path.isEmpty())
    {
        return;
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage raw = reader.read();
    if (raw.isNull())
    {
        return;
    }
    current_image = centerCropSquare(raw, 256);
    has_selection = true;
    updatePreview();
}

void AvatarPickerDialog::renderMonogram()
{
    const int size = 256;
    QImage out(size, size, QImage::Format_ARGB32);
    out.fill(Qt::transparent);

    const GradientPair pair = kMonogramGradients[qBound(0, monogram_color_index, kMonogramGradientCount - 1)];
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    QLinearGradient grad(0, 0, 0, size);
    grad.setColorAt(0.0, pair.top);
    grad.setColorAt(1.0, pair.bottom);
    p.fillRect(0, 0, size, size, grad);

    QString text = monogram_edit->text().trimmed().toUpper();
    if (text.isEmpty())
    {
        text = QStringLiteral("?");
    }
    QFont f = font();
    f.setBold(true);
    f.setPixelSize(text.length() == 1 ? 128 : 104);
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, text);
    p.end();

    current_image = out;
    has_selection = true;
    updatePreview();
}

void AvatarPickerDialog::renderEmoji()
{
    const int size = 256;
    QImage out(size, size, QImage::Format_ARGB32);
    out.fill(Qt::transparent);

    const QColor base = kEmojiBgColors[qBound(0, emoji_color_index, kEmojiBgCount - 1)];
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    QRadialGradient grad(size * 0.5, size * 0.35, size * 0.72);
    grad.setColorAt(0.0, base.lighter(108));
    grad.setColorAt(1.0, base.darker(110));
    p.fillRect(0, 0, size, size, grad);

    p.setFont(pickEmojiFont(136));
    p.drawText(QRect(0, 4, size, size), Qt::AlignCenter, selected_emoji);
    p.end();

    current_image = out;
    has_selection = true;
    updatePreview();
}

void AvatarPickerDialog::renderPhotoCrop()
{
    if (!crop_widget->hasImage())
    {
        return;
    }
    current_image = crop_widget->renderCropped(256);
    has_selection = !current_image.isNull();
    updatePreview();
}

void AvatarPickerDialog::updatePreview()
{
    preview_label->setPixmap(circularPixmapFromImage(current_image, 104));
    save_button->setEnabled(has_selection && !current_image.isNull());
}

void AvatarPickerDialog::choosePhotoFile()
{
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString picked = QFileDialog::getOpenFileName(
        this, QStringLiteral("Choose Image"), pictures.isEmpty() ? QDir::homePath() : pictures,
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    if (picked.isEmpty())
    {
        return;
    }
    QImageReader reader(picked);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull())
    {
        photo_hint->setText(QStringLiteral("Could not load that image."));
        return;
    }
    zoom_slider->setEnabled(true);
    zoom_slider->setValue(100);
    photo_hint->setText(QStringLiteral("Drag inside the circle to reposition the photo."));
    crop_widget->setSourceImage(img);
}

QString AvatarPickerDialog::initialsFromName(const QString& name)
{
    const QStringList parts = name.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.isEmpty())
    {
        return QStringLiteral("U");
    }
    if (parts.size() >= 2)
    {
        return (parts.first().left(1) + parts.last().left(1)).toUpper();
    }
    return parts.first().left(2).toUpper();
}
