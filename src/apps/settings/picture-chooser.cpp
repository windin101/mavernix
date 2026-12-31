#include "picture-chooser.hpp"

#include <QAction>
#include <QButtonGroup>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QStandardPaths>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <tuple>

#include "choices.hpp"
#include "dynamic-wallpaper.hpp"
#include "pane-parts.hpp"
#include "settings-controls.hpp"

namespace
{

const QSize THUMBNAIL_SIZE(124, 74);
const QSize CELL_SIZE(138, 102);
const QSize PREVIEW_SIZE(216, 130);
const int LIST_HEIGHT_PX = 316;
const int LIST_LEAST_HEIGHT_PX = CELL_SIZE.height() + 14;
const int MAX_PICTURES_FILES = 120;
const int MAX_FOLDER_FILES = 500;

enum ItemRoles
{
    RoleValue = Qt::UserRole,
    RoleCategory = Qt::UserRole + 1,
    RoleLabel = Qt::UserRole + 2,
    RoleFolderPath = Qt::UserRole + 3,
    RoleDynamicSource = Qt::UserRole + 4,
    RoleDynamicLightPath = Qt::UserRole + 5,
    RoleDynamicDarkPath = Qt::UserRole + 6,
    RoleDynamicKind = Qt::UserRole + 7,
    RoleDynamicFrameCount = Qt::UserRole + 8,
};

const QStringList& imageFilters()
{
    static const QStringList filters = {
        QStringLiteral("*.jpg"),
        QStringLiteral("*.jpeg"),
        QStringLiteral("*.png"),
        QStringLiteral("*.webp"),
        QStringLiteral("*.bmp"),
        QStringLiteral("*.svg"),
    };
    return filters;
}

struct DecodedImage
{
    QImage image;
    QSize original_size;
};

DecodedImage decode_cropped(const QString& file, const QSize& logicalSize, qreal pixelRatio)
{
    DecodedImage result;
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const QSize whole = reader.size();
    if (!whole.isValid() || whole.width() <= 0 || whole.height() <= 0)
    {
        return result;
    }
    result.original_size = whole;

    const QSize wanted = logicalSize * pixelRatio;
    const QSize covering = whole.scaled(wanted, Qt::KeepAspectRatioByExpanding);
    reader.setScaledSize(covering);
    const QImage image = reader.read();
    if (image.isNull())
    {
        return result;
    }

    const QRect middle((covering.width() - wanted.width()) / 2, (covering.height() - wanted.height()) / 2,
        wanted.width(), wanted.height());
    QImage cropped = image.copy(middle);
    cropped.setDevicePixelRatio(pixelRatio);
    result.image = cropped;
    return result;
}

DecodedImage decode_cropped_cached(const QString& file, const QSize& logicalSize, qreal pixelRatio)
{
    const QFileInfo fi(file);
    if (!fi.exists())
    {
        return {};
    }
    const QSize wanted = logicalSize * pixelRatio;
    const QString canon = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    const QByteArray keyData = QStringLiteral("%1|%2|%3|%4x%5")
                                   .arg(canon)
                                   .arg(fi.lastModified().toMSecsSinceEpoch())
                                   .arg(fi.size())
                                   .arg(wanted.width())
                                   .arg(wanted.height())
                                   .toUtf8();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(keyData, QCryptographicHash::Sha256).toHex());
    const QString cacheDir =
        QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/mavernix/wallpaper-thumbs");
    const QString cachePath = cacheDir + QLatin1Char('/') + hash + QStringLiteral(".jpg");

    if (QFileInfo::exists(cachePath))
    {
        QImage cached(cachePath);
        if (!cached.isNull() && cached.size() == wanted)
        {
            cached.setDevicePixelRatio(pixelRatio);
            DecodedImage result;
            result.image = cached;
            return result;
        }
    }

    DecodedImage decoded = decode_cropped(file, logicalSize, pixelRatio);
    if (!decoded.image.isNull())
    {
        QDir().mkpath(cacheDir);
        const QString tmpPath =
            cacheDir + QLatin1Char('/') + hash + QLatin1Char('.') + QUuid::createUuid().toString(QUuid::WithoutBraces) +
            QStringLiteral(".tmp");
        if (decoded.image.save(tmpPath, "JPEG", 90))
        {
            if (!QFile::rename(tmpPath, cachePath))
            {
                QFile::remove(tmpPath);
            }
        }
        else
        {
            QFile::remove(tmpPath);
        }
    }
    return decoded;
}

DecodedImage decode_split_cropped_cached(
    const QString& lightFile, const QString& darkFile, const QSize& logicalSize, qreal pixelRatio)
{
    const QFileInfo lfi(lightFile);
    const QFileInfo dfi(darkFile);
    if (!lfi.exists() && !dfi.exists())
    {
        return {};
    }
    if (!lfi.exists())
    {
        return decode_cropped_cached(darkFile, logicalSize, pixelRatio);
    }
    if (!dfi.exists() || lightFile == darkFile)
    {
        return decode_cropped_cached(lightFile, logicalSize, pixelRatio);
    }

    const QSize wanted = logicalSize * pixelRatio;
    const QByteArray keyData = QStringLiteral("split|%1|%2|%3|%4|%5|%6|%7x%8")
                                   .arg(lfi.canonicalFilePath())
                                   .arg(lfi.lastModified().toMSecsSinceEpoch())
                                   .arg(lfi.size())
                                   .arg(dfi.canonicalFilePath())
                                   .arg(dfi.lastModified().toMSecsSinceEpoch())
                                   .arg(dfi.size())
                                   .arg(wanted.width())
                                   .arg(wanted.height())
                                   .toUtf8();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(keyData, QCryptographicHash::Sha256).toHex());
    const QString cacheDir =
        QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/mavernix/wallpaper-thumbs");
    const QString cachePath = cacheDir + QLatin1Char('/') + hash + QStringLiteral(".jpg");

    if (QFileInfo::exists(cachePath))
    {
        QImage cached(cachePath);
        if (!cached.isNull() && cached.size() == wanted)
        {
            cached.setDevicePixelRatio(pixelRatio);
            DecodedImage result;
            result.image = cached;
            return result;
        }
    }

    const DecodedImage lightDec = decode_cropped(lightFile, logicalSize, pixelRatio);
    const DecodedImage darkDec = decode_cropped(darkFile, logicalSize, pixelRatio);
    if (lightDec.image.isNull())
    {
        return darkDec;
    }
    if (darkDec.image.isNull())
    {
        return lightDec;
    }

    QImage combined(wanted, QImage::Format_ARGB32_Premultiplied);
    combined.fill(Qt::transparent);
    QPainter p(&combined);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const qreal w = wanted.width();
    const qreal h = wanted.height();

    // Light frame top-left triangle, dark frame bottom-right triangle.
    p.save();
    QPainterPath topLeft;
    topLeft.moveTo(0, 0);
    topLeft.lineTo(w, 0);
    topLeft.lineTo(0, h);
    topLeft.closeSubpath();
    p.setClipPath(topLeft);
    p.drawImage(QRectF(0, 0, w, h), lightDec.image);
    p.restore();

    p.save();
    QPainterPath bottomRight;
    bottomRight.moveTo(w, 0);
    bottomRight.lineTo(w, h);
    bottomRight.lineTo(0, h);
    bottomRight.closeSubpath();
    p.setClipPath(bottomRight);
    p.drawImage(QRectF(0, 0, w, h), darkDec.image);
    p.restore();

    p.setPen(QPen(QColor(255, 255, 255, 170), std::max(1.0, pixelRatio)));
    p.drawLine(QPointF(0, h), QPointF(w, 0));
    p.end();

    QDir().mkpath(cacheDir);
    const QString tmpPath =
        cacheDir + QLatin1Char('/') + hash + QLatin1Char('.') + QUuid::createUuid().toString(QUuid::WithoutBraces) +
        QStringLiteral(".tmp");
    if (combined.save(tmpPath, "JPEG", 90))
    {
        if (!QFile::rename(tmpPath, cachePath))
        {
            QFile::remove(tmpPath);
        }
    }
    else
    {
        QFile::remove(tmpPath);
    }

    combined.setDevicePixelRatio(pixelRatio);
    DecodedImage result;
    result.image = combined;
    result.original_size = lightDec.original_size;
    return result;
}

QString findImportHeicHelper()
{
    const QStringList candidates = {
        QStringLiteral("/usr/lib/mavernix/session/bin/mavernix-import-heic"),
        QStringLiteral("/usr/local/lib/mavernix/session/bin/mavernix-import-heic"),
        QStandardPaths::findExecutable(QStringLiteral("mavernix-import-heic")),
    };
    for (const QString& path : candidates)
    {
        if (!path.isEmpty() && QFileInfo::exists(path))
        {
            return path;
        }
    }
    return QString();
}

std::tuple<int, int, QString> macosSortKey(const QString& baseName)
{
    static const QRegularExpression tenRe(QStringLiteral("^10-(\\d+)(?:[\\-_]|$)"));
    static const QRegularExpression majorRe(QStringLiteral("^(\\d+)(?:[\\-_]|$)"));
    const QString lower = baseName.toLower();
    if (const auto m = tenRe.match(lower); m.hasMatch())
    {
        return {10, m.captured(1).toInt(), lower};
    }
    if (const auto m = majorRe.match(lower); m.hasMatch())
    {
        return {m.captured(1).toInt(), 0, lower};
    }
    return {0, 0, lower};
}

QString formatMacosWallpaperLabel(const QString& baseName)
{
    QString s = baseName;
    static const QRegularExpression resSuffix(QStringLiteral("[\\-_](?:5|6)[kK]$"));
    s.remove(resSuffix);

    if (s.startsWith(QStringLiteral("10-0_10-1"), Qt::CaseInsensitive))
    {
        QString rest = s.mid(9);
        rest.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
        return (QStringLiteral("Cheetah / Puma") + rest).simplified();
    }

    static const QList<std::pair<QString, QString>> classicNames = {
        {QStringLiteral("10-15"), QStringLiteral("Catalina")},
        {QStringLiteral("10-14"), QStringLiteral("Mojave")},
        {QStringLiteral("10-13"), QStringLiteral("High Sierra")},
        {QStringLiteral("10-12"), QStringLiteral("Sierra")},
        {QStringLiteral("10-11"), QStringLiteral("El Capitan")},
        {QStringLiteral("10-10"), QStringLiteral("Yosemite")},
        {QStringLiteral("10-9"), QStringLiteral("Mavericks")},
        {QStringLiteral("10-8"), QStringLiteral("Mountain Lion")},
        {QStringLiteral("10-7"), QStringLiteral("Lion")},
        {QStringLiteral("10-6"), QStringLiteral("Snow Leopard")},
        {QStringLiteral("10-5"), QStringLiteral("Leopard")},
        {QStringLiteral("10-4"), QStringLiteral("Tiger")},
        {QStringLiteral("10-3"), QStringLiteral("Panther")},
        {QStringLiteral("10-2"), QStringLiteral("Jaguar")},
    };
    for (const auto& entry : classicNames)
    {
        if (s == entry.first)
        {
            return entry.second;
        }
        if (s.startsWith(entry.first + QLatin1Char('-')) || s.startsWith(entry.first + QLatin1Char('_')))
        {
            QString rest = s.mid(entry.first.size() + 1);
            rest.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
            rest = rest.simplified();
            if (rest.startsWith(entry.second, Qt::CaseInsensitive))
            {
                return rest;
            }
            return entry.second + QLatin1Char(' ') + rest;
        }
    }

    static const QRegularExpression leadingVersion(QStringLiteral("^\\d+[\\-_]"));
    s.remove(leadingVersion);
    s.replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
    return s.simplified();
}

class WallpaperList : public QListWidget
{
  public:
    QSize sizeHint() const override { return QSize(intro_width_px, LIST_HEIGHT_PX); }
};

class WallpaperThumbDelegate : public QStyledItemDelegate
{
  public:
    explicit WallpaperThumbDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);

        const bool selected = (option.state & QStyle::State_Selected) != 0;
        const int x = option.rect.left() + (option.rect.width() - THUMBNAIL_SIZE.width()) / 2;
        const int y = option.rect.top() + 5;
        const QRectF thumbRect(x, y, THUMBNAIL_SIZE.width(), THUMBNAIL_SIZE.height());

        if (selected)
        {
            painter->setPen(QPen(option.palette.color(QPalette::Highlight), 2.5));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(thumbRect.adjusted(-2.5, -2.5, 2.5, 2.5), 8.0, 8.0);
        }

        QPainterPath clip;
        clip.addRoundedRect(thumbRect, 6.0, 6.0);
        painter->save();
        painter->setClipPath(clip);

        const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        const QPixmap pm = icon.pixmap(THUMBNAIL_SIZE, 2.0);
        if (!pm.isNull())
        {
            painter->drawPixmap(thumbRect, pm, pm.rect());
        }
        else
        {
            painter->fillRect(thumbRect, option.palette.color(QPalette::Midlight));
        }

        // Translucent dynamic sun/moon badge on bottom-right corner of Dynamic sets.
        if (!index.data(RoleDynamicSource).toString().isEmpty())
        {
            const qreal d = 16.0;
            const QRectF badge(thumbRect.right() - d - 5.0, thumbRect.bottom() - d - 5.0, d, d);
            painter->setPen(QPen(QColor(255, 255, 255, 210), 1.1));
            painter->setBrush(QColor(20, 20, 24, 155));
            painter->drawEllipse(badge);

            QPainterPath half;
            half.moveTo(badge.center());
            half.arcTo(badge.adjusted(2.5, 2.5, -2.5, -2.5), 90.0, 180.0);
            half.closeSubpath();
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(255, 255, 255, 235));
            painter->drawPath(half);
        }
        painter->restore();

        if (!selected)
        {
            painter->setPen(QPen(QColor(0, 0, 0, 48), 1.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(thumbRect, 6.0, 6.0);
        }

        const QString text = index.data(RoleLabel).toString();
        QFont f = option.font;
        f = scaled_font(f, small_words_scale);
        f.setBold(selected);
        painter->setFont(f);
        painter->setPen(selected ? option.palette.color(QPalette::Highlight)
                                 : option.palette.color(QPalette::Text));
        const QRect textRect(option.rect.left() + 4, y + THUMBNAIL_SIZE.height() + 4, option.rect.width() - 8, 18);
        const QString elided = painter->fontMetrics().elidedText(text, Qt::ElideRight, textRect.width());
        painter->drawText(textRect, Qt::AlignHCenter | Qt::AlignTop, elided);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return CELL_SIZE; }
};

QString categoryLabel(const QString& cat)
{
    if (cat == QLatin1String("dynamic")) return QStringLiteral("Dynamic");
    if (cat == QLatin1String("macos")) return QStringLiteral("macOS");
    if (cat == QLatin1String("modern")) return QStringLiteral("Modern");
    if (cat == QLatin1String("theme")) return QStringLiteral("Theme");
    if (cat == QLatin1String("imported")) return QStringLiteral("Imported");
    if (cat == QLatin1String("folders")) return QStringLiteral("Folders");
    if (cat == QLatin1String("pictures")) return QStringLiteral("Pictures");
    return QStringLiteral("All");
}

} // namespace

// Live miniature desktop preview card showing current wallpaper, menu bar
// translucency, and floating Dock pill.
class DesktopPreviewWidget : public QWidget
{
  public:
    explicit DesktopPreviewWidget(QWidget* parent = nullptr) : QWidget(parent)
    {
        setFixedSize(PREVIEW_SIZE);
    }

    void setWallpaper(const QPixmap& pm)
    {
        wallpaper = pm;
        update();
    }

    void setMenuBarState(bool translucent, double opacity)
    {
        bar_translucent = translucent;
        bar_opacity = qBound(0.2, opacity, 1.0);
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);

        const QRectF bezel(1.0, 1.0, width() - 2.0, height() - 2.0);
        p.setPen(QPen(QColor(0, 0, 0, 72), 1.0));
        p.setBrush(QColor(0x1f, 0x1f, 0x22));
        p.drawRoundedRect(bezel, 8.0, 8.0);

        const QRectF screen = bezel.adjusted(4.0, 4.0, -4.0, -4.0);
        QPainterPath clip;
        clip.addRoundedRect(screen, 5.0, 5.0);
        p.save();
        p.setClipPath(clip);

        if (!wallpaper.isNull())
        {
            p.drawPixmap(screen, wallpaper, wallpaper.rect());
        }
        else
        {
            QLinearGradient grad(screen.topLeft(), screen.bottomRight());
            grad.setColorAt(0.0, QColor(0x3a, 0x5c, 0x82));
            grad.setColorAt(1.0, QColor(0x1e, 0x2d, 0x42));
            p.fillRect(screen, grad);
        }

        // Top menu bar preview reflecting live translucency settings.
        const int barAlpha = bar_translucent ? qRound(bar_opacity * 255.0) : 245;
        p.fillRect(QRectF(screen.left(), screen.top(), screen.width(), 12.0), QColor(246, 246, 249, barAlpha));
        p.fillRect(QRectF(screen.left(), screen.top() + 12.0, screen.width(), 0.75), QColor(0, 0, 0, 42));

        // Miniature menu bar dots.
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 145));
        p.drawEllipse(QPointF(screen.left() + 8.0, screen.top() + 6.0), 2.2, 2.2);
        p.drawRoundedRect(QRectF(screen.left() + 15.0, screen.top() + 4.5, 16.0, 3.0), 1.5, 1.5);
        p.drawRoundedRect(QRectF(screen.right() - 28.0, screen.top() + 4.5, 22.0, 3.0), 1.5, 1.5);

        // Miniature floating Dock pill at bottom.
        const QRectF dock(screen.center().x() - 48.0, screen.bottom() - 13.0, 96.0, 9.5);
        p.setPen(QPen(QColor(255, 255, 255, 130), 0.75));
        p.setBrush(QColor(245, 245, 248, 168));
        p.drawRoundedRect(dock, 4.0, 4.0);

        const QColor dotColors[5] = {
            QColor(0x00, 0x7a, 0xff),
            QColor(0x34, 0xc7, 0x59),
            QColor(0xff, 0x95, 0x00),
            QColor(0xaf, 0x52, 0xde),
            QColor(0xff, 0x3b, 0x30),
        };
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 5; i++)
        {
            p.setBrush(dotColors[i]);
            p.drawRoundedRect(QRectF(dock.left() + 11.0 + i * 16.0, dock.top() + 2.0, 10.0, 5.5), 1.5, 1.5);
        }

        p.restore();
    }

  private:
    QPixmap wallpaper;
    bool bar_translucent = false;
    double bar_opacity = 0.8;
};

PictureChooser::PictureChooser(Choices& choices, QWidget* parent)
    : QWidget(parent), choices(choices), active_category(QStringLiteral("all"))
{
    const QVariantMap words = choices.configTable(QStringLiteral("settings")).value(QStringLiteral("words")).toMap();
    const auto word = [&words](const char* key, const char* fallback) {
        return words.value(QLatin1String(key), QString::fromUtf8(fallback)).toString();
    };

    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(12);
    setMaximumWidth(intro_width_px);

    // --- Live miniature desktop preview card --------------------------------
    auto* preview_row = new QHBoxLayout;
    preview_row->setSpacing(16);

    preview = new DesktopPreviewWidget;
    preview_row->addWidget(preview);

    auto* meta_col = new QVBoxLayout;
    meta_col->setSpacing(4);
    meta_col->addStretch();

    current_title = new QLabel(QStringLiteral("Theme Default"));
    QFont titleFont = SettingsUI::adjustedFont(current_title->font(), 3);
    titleFont.setBold(true);
    current_title->setFont(titleFont);
    meta_col->addWidget(current_title);

    current_subtitle = new QLabel;
    current_subtitle->setFont(scaled_font(current_subtitle->font(), small_words_scale));
    current_subtitle->setEnabled(false);
    meta_col->addWidget(current_subtitle);

    meta_col->addSpacing(8);

    auto* btn_row = new QHBoxLayout;
    btn_row->setSpacing(8);
    add_btn = new QPushButton(word("desktop_picture_add", "Add…"));
    auto* add_menu = new QMenu(add_btn);
    add_menu->addAction(word("desktop_picture_import", "Import Pictures…"), this, &PictureChooser::importPictures);
    add_menu->addAction(word("desktop_picture_add_folder", "Add Folder…"), this, &PictureChooser::addFolder);
    add_menu->addSeparator();
    manage_folders_action = add_menu->addAction(
        word("desktop_picture_manage_folders", "Manage Folders…"), this, &PictureChooser::manageFolders);
    add_btn->setMenu(add_menu);

    auto* use_default = new QPushButton(word("desktop_picture_default", "Use Default"));
    connect(use_default, &QPushButton::clicked, this, [this]() { choose(QString()); });

    dynamic_mode_combo = new QComboBox;
    dynamic_mode_combo->addItem(word("desktop_dynamic_mode_dynamic", "Dynamic"), QStringLiteral("dynamic"));
    dynamic_mode_combo->addItem(word("desktop_dynamic_mode_light", "Light (Still)"), QStringLiteral("light"));
    dynamic_mode_combo->addItem(word("desktop_dynamic_mode_dark", "Dark (Still)"), QStringLiteral("dark"));
    dynamic_mode_combo->setVisible(false);
    connect(dynamic_mode_combo, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
        if (active_dynamic_source.isEmpty() || idx < 0)
        {
            return;
        }
        const QString mode = dynamic_mode_combo->itemData(idx).toString();
        chooseDynamic(active_dynamic_source, mode);
    });

    btn_row->addWidget(add_btn);
    btn_row->addWidget(use_default);
    btn_row->addWidget(dynamic_mode_combo);
    btn_row->addStretch();
    meta_col->addLayout(btn_row);
    meta_col->addStretch();

    preview_row->addLayout(meta_col, 1);
    rows->addLayout(preview_row);

    // --- Category filter tabs -----------------------------------------------
    auto* tab_row = new QHBoxLayout;
    tab_row->setSpacing(6);
    category_group = new QButtonGroup(this);
    category_group->setExclusive(true);

    const QStringList catIds = {
        QStringLiteral("all"),
        QStringLiteral("dynamic"),
        QStringLiteral("macos"),
        QStringLiteral("modern"),
        QStringLiteral("theme"),
        QStringLiteral("imported"),
        QStringLiteral("folders"),
        QStringLiteral("pictures"),
    };
    for (int i = 0; i < catIds.size(); i++)
    {
        const QString& cat = catIds[i];
        auto* btn = new QPushButton(categoryLabel(cat));
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setProperty("categoryId", cat);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { padding: 3px 12px; border-radius: 10px; border: 1px solid rgba(128,128,128,55);"
            " background: transparent; }"
            "QPushButton:checked { background: palette(highlight); color: palette(highlighted-text);"
            " border-color: palette(highlight); }"));
        category_group->addButton(btn, i);
        category_buttons.insert(cat, btn);
        tab_row->addWidget(btn);
    }
    tab_row->addStretch();
    rows->addLayout(tab_row);

    connect(category_group, &QButtonGroup::idClicked, this, [this](int id) {
        if (auto* btn = category_group->button(id))
        {
            applyCategoryFilter(btn->property("categoryId").toString());
        }
    });

    // --- 4-column rounded thumbnail grid ------------------------------------
    list = new WallpaperList;
    list->setViewMode(QListView::IconMode);
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setIconSize(THUMBNAIL_SIZE);
    list->setGridSize(CELL_SIZE);
    list->setWordWrap(false);
    list->setUniformItemSizes(true);
    list->setMinimumHeight(LIST_LEAST_HEIGHT_PX);
    list->setMaximumHeight(LIST_HEIGHT_PX);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setFrameShape(QFrame::StyledPanel);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setItemDelegate(new WallpaperThumbDelegate(list));
    connect(list, &QWidget::customContextMenuRequested, this, &PictureChooser::showItemContextMenu);
    rows->addWidget(list);

    // Populate imported .heic dynamic packs (~/.local/share/mavernix/wallpapers/dynamic).
    loadDynamicPacks();

    // Populate "macOS" category from local 6K/5K archive (~/.local/share/mavernix/wallpapers),
    // auto-grouping sibling Day/Night, Light/Dark, Base/Dark, and Dawn/Day/Dusk/Night sets
    // into Dynamic cards without modifying files.
    const QString macosDirPath =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mavernix/wallpapers");
    const QDir macosDir(macosDirPath);
    if (macosDir.exists())
    {
        QSet<QString> macosConsumed;
        const auto macosSets = DynamicWallpaper::scanDirectoryForDynamicSets(macosDirPath, &macosConsumed);
        for (const auto& set : macosSets)
        {
            addDynamicSet(set);
        }

        QFileInfoList macosFiles = macosDir.entryInfoList(imageFilters(), QDir::Files);
        std::sort(macosFiles.begin(), macosFiles.end(), [](const QFileInfo& a, const QFileInfo& b) {
            const auto ka = macosSortKey(a.completeBaseName());
            const auto kb = macosSortKey(b.completeBaseName());
            if (std::get<0>(ka) != std::get<0>(kb)) return std::get<0>(ka) > std::get<0>(kb);
            if (std::get<1>(ka) != std::get<1>(kb)) return std::get<1>(ka) > std::get<1>(kb);
            return std::get<2>(ka) < std::get<2>(kb);
        });
        for (const QFileInfo& fi : macosFiles)
        {
            const QString fp = fi.absoluteFilePath();
            const QString canon = fi.canonicalFilePath();
            if (macosConsumed.contains(fp) || (!canon.isEmpty() && macosConsumed.contains(canon)))
            {
                continue;
            }
            addPicture(fp, QStringLiteral("macos"), formatMacosWallpaperLabel(fi.completeBaseName()));
        }
    }

    // Populate "Modern" category: current theme default + modern shipped SVGs.
    const QString themeBg = themeBackground();
    if (!themeBg.isEmpty())
    {
        addPicture(themeBg, QStringLiteral("modern"), QStringLiteral("Theme Default"));
    }
    const struct
    {
        const char* slug;
        const char* label;
    } modernLooks[] = {
        {"yosemite", "Yosemite"},
        {"yosemite-dark", "Yosemite Dark"},
        {"big-sur", "Big Sur"},
        {"big-sur-dark", "Big Sur Dark"},
        {"monterey", "Monterey"},
        {"monterey-dark", "Monterey Dark"},
        {"sonoma", "Sonoma"},
        {"sonoma-dark", "Sonoma Dark"},
        {"sequoia", "Sequoia"},
        {"sequoia-dark", "Sequoia Dark"},
        {"tahoe", "Tahoe"},
        {"tahoe-dark", "Tahoe Dark"},
        {"golden-gate", "Golden Gate"},
        {"golden-gate-dark", "Golden Gate Dark"},
        {"mountain-lion", "Mountain Lion"},
        {"snow-leopard", "Snow Leopard"},
        {"tiger", "Tiger"},
        {"cheetah", "Cheetah"},
    };
    const QStringList themeRoots = {
        QStringLiteral("/usr/share/mavernix/themes"),
        QFileInfo(choices.themeDirectory()).absolutePath(),
    };
    for (const auto& look : modernLooks)
    {
        for (const QString& rootDir : themeRoots)
        {
            const QString candidate =
                rootDir + QLatin1Char('/') + QLatin1String(look.slug) + QStringLiteral("/images/wallpaper.svg");
            if (QFileInfo::exists(candidate))
            {
                addPicture(candidate, QStringLiteral("modern"), QLatin1String(look.label));
                break;
            }
        }
    }

    // Populate "Theme" category from desktop.pictures inside the current theme,
    // plus wallpapers/ from every other imported/installed theme so users can
    // pick Mojave/Catalina/etc. wallpapers regardless of which desktop is active.
    const QString folder_in_theme =
        choices.themeTable(QStringLiteral("desktop")).value(QStringLiteral("pictures")).toString();
    QSet<QString> scannedDirs;
    QSet<QString> seenThemeFiles;
    if (!folder_in_theme.isEmpty())
    {
        const QString activePath = choices.themeDirectory() + QLatin1Char('/') + folder_in_theme;
        const QDir folder(activePath);
        if (folder.exists())
        {
            const QString canon = QFileInfo(activePath).canonicalFilePath();
            if (!canon.isEmpty())
            {
                scannedDirs.insert(canon);
            }
            for (const QString& file : folder.entryList(imageFilters(), QDir::Files, QDir::Name))
            {
                seenThemeFiles.insert(file.toLower());
                addPicture(folder_in_theme + QLatin1Char('/') + file, QStringLiteral("theme"));
            }
        }
    }

    const QStringList allThemeRoots = {
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mavernix/themes"),
        QFileInfo(choices.themeDirectory()).absolutePath(),
        QStringLiteral("/usr/share/mavernix/themes"),
    };
    for (const QString& rootPath : allThemeRoots)
    {
        const QDir rootDir(rootPath);
        if (rootPath.isEmpty() || !rootDir.exists())
        {
            continue;
        }
        for (const QFileInfo& themeInfo : rootDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        {
            const QString wpPath = themeInfo.absoluteFilePath() + QStringLiteral("/wallpapers");
            const QDir wpDir(wpPath);
            if (!wpDir.exists())
            {
                continue;
            }
            const QString canon = QFileInfo(wpPath).canonicalFilePath();
            if (!canon.isEmpty() && scannedDirs.contains(canon))
            {
                continue;
            }
            if (!canon.isEmpty())
            {
                scannedDirs.insert(canon);
            }
            for (const QFileInfo& fi : wpDir.entryInfoList(imageFilters(), QDir::Files, QDir::Name))
            {
                const QString key = fi.fileName().toLower();
                if (seenThemeFiles.contains(key))
                {
                    continue;
                }
                seenThemeFiles.insert(key);
                addPicture(fi.absoluteFilePath(), QStringLiteral("theme"));
            }
        }
    }

    loadImportedPictures();
    loadUserFolders();

    // Populate "Pictures" category from ~/Pictures/Wallpapers and ~/Pictures.
    const QString picturesRoot = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QStringList pictureDirs = {
        picturesRoot + QStringLiteral("/Wallpapers"),
        picturesRoot,
    };
    int userAdded = 0;
    for (const QString& dirPath : pictureDirs)
    {
        if (dirPath.isEmpty() || userAdded >= MAX_PICTURES_FILES)
        {
            break;
        }
        const QDir dir(dirPath);
        if (!dir.exists())
        {
            continue;
        }
        for (const QFileInfo& fi : dir.entryInfoList(imageFilters(), QDir::Files, QDir::Name))
        {
            if (userAdded >= MAX_PICTURES_FILES)
            {
                break;
            }
            addPicture(fi.absoluteFilePath(), QStringLiteral("pictures"));
            userAdded++;
        }
    }

    // Ensure the currently chosen wallpaper is always listed (unless part of a Dynamic card).
    const QString chosen = choices.value(QStringLiteral("desktop"), QStringLiteral("picture")).toString();
    const QString chosenDynamic = choices.value(QStringLiteral("desktop"), QStringLiteral("dynamic_source")).toString();
    if (chosenDynamic.isEmpty() && !chosen.isEmpty() && findItemByValue(chosen) == nullptr)
    {
        bool inDynamic = false;
        const QStringList searchDirs = {
            dynamicDirPath(),
            QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mavernix/wallpapers"),
            importedDirPath(),
        };
        const auto foundSet = DynamicWallpaper::findDynamicSetContainingFile(chosen, searchDirs + userFolders());
        if (foundSet.isValid() && findItemByDynamicSource(foundSet.source) != nullptr)
        {
            inDynamic = true;
        }
        if (!inDynamic)
        {
            addPicture(chosen, QStringLiteral("pictures"));
        }
    }

    updateCategoryButtons();
    markChosen();

    connect(list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const QString dynSource = item->data(RoleDynamicSource).toString();
        if (!dynSource.isEmpty())
        {
            const QString mode =
                (dynSource == active_dynamic_source && dynamic_mode_combo != nullptr && dynamic_mode_combo->isVisible())
                    ? dynamic_mode_combo->currentData().toString()
                    : QStringLiteral("dynamic");
            chooseDynamic(dynSource, mode.isEmpty() ? QStringLiteral("dynamic") : mode);
        }
        else
        {
            choose(item->data(RoleValue).toString());
        }
    });
}

void PictureChooser::setMenuBarPreview(bool translucent, double opacity)
{
    if (preview != nullptr)
    {
        preview->setMenuBarState(translucent, opacity);
    }
}

void PictureChooser::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (thumbnails_wanted)
    {
        return;
    }
    thumbnails_wanted = true;
    const int chosen_row = std::max(list->currentRow(), 0);
    for (int step = 0; step < 2 * list->count(); step++)
    {
        const int row = chosen_row + (step % 2 == 0 ? -(step / 2) : step / 2 + 1);
        if (row >= 0 && row < list->count())
        {
            loadThumbnailForItem(list->item(row));
        }
    }
}

void PictureChooser::loadThumbnailForItem(QListWidgetItem* item)
{
    if (item == nullptr)
    {
        return;
    }
    const QString dynSource = item->data(RoleDynamicSource).toString();
    if (!dynSource.isEmpty())
    {
        loadDynamicThumbnail(
            dynSource, item->data(RoleDynamicLightPath).toString(), item->data(RoleDynamicDarkPath).toString());
    }
    else
    {
        loadThumbnail(item->data(RoleValue).toString());
    }
}

void PictureChooser::addDynamicSet(const DynamicWallpaper::DynamicWallpaperSet& set, const QString& folderPath)
{
    if (!set.isValid() || findItemByDynamicSource(set.source) != nullptr)
    {
        return;
    }

    auto* item = new QListWidgetItem(set.name);
    item->setData(RoleValue, set.lightImagePath());
    item->setData(RoleCategory, QStringLiteral("dynamic"));
    item->setData(RoleLabel, set.name);
    item->setData(RoleFolderPath, folderPath);
    item->setData(RoleDynamicSource, set.source);
    item->setData(RoleDynamicLightPath, set.lightImagePath());
    item->setData(RoleDynamicDarkPath, set.darkImagePath());
    item->setData(RoleDynamicKind, set.kind);
    item->setData(RoleDynamicFrameCount, static_cast<int>(set.frames.size()));
    item->setToolTip(QStringLiteral("%1 (%2 frames)").arg(set.name).arg(set.frames.size()));
    QPixmap blank(THUMBNAIL_SIZE);
    blank.fill(Qt::transparent);
    item->setIcon(blank);
    list->addItem(item);

    if (active_category != QLatin1String("all") && active_category != QLatin1String("dynamic"))
    {
        item->setHidden(true);
    }
    if (thumbnails_wanted)
    {
        loadDynamicThumbnail(set.source, set.lightImagePath(), set.darkImagePath());
    }
}

void PictureChooser::addPicture(const QString& value, const QString& category, const QString& displayName)
{
    if (value.isEmpty() || findItemByValue(value) != nullptr)
    {
        return;
    }
    const QString fullPath = fileOf(value);
    if (!QFileInfo::exists(fullPath))
    {
        return;
    }

    const QString label = displayName.isEmpty() ? QFileInfo(value).completeBaseName() : displayName;
    auto* item = new QListWidgetItem(label);
    item->setData(RoleValue, value);
    item->setData(RoleCategory, category);
    item->setData(RoleLabel, label);
    item->setToolTip(label);
    QPixmap blank(THUMBNAIL_SIZE);
    blank.fill(Qt::transparent);
    item->setIcon(blank);
    list->addItem(item);

    if (active_category != QLatin1String("all") && category != active_category)
    {
        item->setHidden(true);
    }
    if (thumbnails_wanted)
    {
        loadThumbnail(value);
    }
}

void PictureChooser::updateCategoryButtons()
{
    QMap<QString, int> counts;
    for (int i = 0; i < list->count(); i++)
    {
        counts[list->item(i)->data(RoleCategory).toString()]++;
    }
    for (auto it = category_buttons.constBegin(); it != category_buttons.constEnd(); ++it)
    {
        if (it.key() == QLatin1String("all"))
        {
            it.value()->setVisible(true);
        }
        else
        {
            it.value()->setVisible(counts.value(it.key(), 0) > 0);
        }
    }
}

void PictureChooser::applyCategoryFilter(const QString& category)
{
    active_category = category;
    for (int i = 0; i < list->count(); i++)
    {
        QListWidgetItem* item = list->item(i);
        const bool show = (category == QLatin1String("all")) ||
                          (item->data(RoleCategory).toString() == category);
        item->setHidden(!show);
    }
    list->scrollToTop();
}

void PictureChooser::markChosen()
{
    const QString dynSource = choices.value(QStringLiteral("desktop"), QStringLiteral("dynamic_source")).toString();
    const QString dynMode = choices.value(QStringLiteral("desktop"), QStringLiteral("dynamic_mode")).toString();
    QString chosen = choices.value(QStringLiteral("desktop"), QStringLiteral("picture")).toString();

    list->clearSelection();

    if (!dynSource.isEmpty())
    {
        if (QListWidgetItem* dynItem = findItemByDynamicSource(dynSource))
        {
            const QString mode = dynMode.isEmpty() ? QStringLiteral("dynamic") : dynMode;
            active_dynamic_source = dynSource;
            list->setCurrentItem(dynItem);
            list->scrollToItem(dynItem);
            if (dynamic_mode_combo != nullptr)
            {
                const int idx = dynamic_mode_combo->findData(mode);
                dynamic_mode_combo->setCurrentIndex(idx >= 0 ? idx : 0);
                dynamic_mode_combo->setVisible(true);
            }
            updateDynamicPreview(dynSource, mode);
            return;
        }
    }

    if (chosen.isEmpty())
    {
        chosen = themeBackground();
        active_dynamic_source.clear();
        if (dynamic_mode_combo != nullptr)
        {
            dynamic_mode_combo->setVisible(false);
        }
        if (QListWidgetItem* item = findItemByValue(chosen))
        {
            list->setCurrentItem(item);
            list->scrollToItem(item);
        }
        updatePreview(chosen);
        return;
    }

    if (QListWidgetItem* item = findItemByValue(chosen))
    {
        active_dynamic_source.clear();
        if (dynamic_mode_combo != nullptr)
        {
            dynamic_mode_combo->setVisible(false);
        }
        list->setCurrentItem(item);
        list->scrollToItem(item);
        updatePreview(chosen);
        return;
    }

    // Check if the active picture (e.g. a theme's preferred_picture) belongs to a Dynamic card.
    const QStringList searchDirs = {
        dynamicDirPath(),
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/mavernix/wallpapers"),
        importedDirPath(),
    };
    const auto memberSet = DynamicWallpaper::findDynamicSetContainingFile(chosen, searchDirs + userFolders());
    if (memberSet.isValid())
    {
        if (QListWidgetItem* dynItem = findItemByDynamicSource(memberSet.source))
        {
            const QString memberMode = DynamicWallpaper::findMemberMode(memberSet, chosen);
            const QString displayMode = memberMode.isEmpty() ? QStringLiteral("light") : memberMode;
            active_dynamic_source = memberSet.source;
            list->setCurrentItem(dynItem);
            list->scrollToItem(dynItem);
            if (dynamic_mode_combo != nullptr)
            {
                const int idx = dynamic_mode_combo->findData(displayMode);
                dynamic_mode_combo->setCurrentIndex(idx >= 0 ? idx : 0);
                dynamic_mode_combo->setVisible(true);
            }
            updateDynamicPreview(memberSet.source, displayMode);
            return;
        }
    }

    active_dynamic_source.clear();
    if (dynamic_mode_combo != nullptr)
    {
        dynamic_mode_combo->setVisible(false);
    }
    updatePreview(chosen);
}

void PictureChooser::choose(const QString& value)
{
    choices.remove({
        {QStringLiteral("desktop"), QStringLiteral("dynamic_source")},
        {QStringLiteral("desktop"), QStringLiteral("dynamic_mode")},
    });
    choices.set(QStringLiteral("desktop"), QStringLiteral("picture"), value);
    QProcess::startDetached(QStringLiteral("mavernix-sync-greeter"), {});
    markChosen();
}

void PictureChooser::chooseDynamic(const QString& source, const QString& mode)
{
    const QString cleanMode = mode.isEmpty() ? QStringLiteral("dynamic") : mode;
    const QString resolved = resolveDynamicFramePath(source, cleanMode);
    if (resolved.isEmpty())
    {
        return;
    }
    choices.set(QStringLiteral("desktop"), QStringLiteral("dynamic_source"), source);
    choices.set(QStringLiteral("desktop"), QStringLiteral("dynamic_mode"), cleanMode);
    choices.set(QStringLiteral("desktop"), QStringLiteral("picture"), resolved);
    QProcess::startDetached(QStringLiteral("mavernix-sync-greeter"), {});
    markChosen();
}

void PictureChooser::loadDynamicThumbnail(const QString& source, const QString& lightPath, const QString& darkPath)
{
    const qreal dpr = devicePixelRatioF();
    QtConcurrent::run(decode_split_cropped_cached, lightPath, darkPath, THUMBNAIL_SIZE, dpr)
        .then(this, [this, source](const DecodedImage& decoded) {
            QListWidgetItem* item = findItemByDynamicSource(source);
            if (item == nullptr || decoded.image.isNull())
            {
                return;
            }
            item->setIcon(QIcon(QPixmap::fromImage(decoded.image)));
        });
}

void PictureChooser::updateDynamicPreview(const QString& source, const QString& mode)
{
    QListWidgetItem* item = findItemByDynamicSource(source);
    const QString title = item != nullptr ? item->data(RoleLabel).toString() : QStringLiteral("Dynamic Wallpaper");
    const int frameCount = item != nullptr ? item->data(RoleDynamicFrameCount).toInt() : 0;
    const QString modeLabel = mode == QLatin1String("light")
                                  ? QStringLiteral("Light (Still)")
                                  : (mode == QLatin1String("dark") ? QStringLiteral("Dark (Still)")
                                                                   : QStringLiteral("Dynamic"));
    const QString frameInfo =
        frameCount > 0 ? QStringLiteral("  ·  %1 frames").arg(frameCount) : QString();
    current_title->setText(title);
    current_subtitle->setText(QStringLiteral("%1%2").arg(modeLabel, frameInfo));

    const QString path = resolveDynamicFramePath(source, mode);
    if (path.isEmpty() || !QFileInfo::exists(path))
    {
        preview->setWallpaper(QPixmap());
        return;
    }

    const int gen = ++preview_generation;
    const qreal dpr = devicePixelRatioF();
    QtConcurrent::run(decode_cropped, path, PREVIEW_SIZE, dpr)
        .then(this, [this, gen, modeLabel, frameInfo](const DecodedImage& decoded) {
            if (gen != preview_generation)
            {
                return;
            }
            if (!decoded.image.isNull())
            {
                preview->setWallpaper(QPixmap::fromImage(decoded.image));
                if (decoded.original_size.isValid())
                {
                    current_subtitle->setText(QStringLiteral("%1 × %2  ·  %3%4")
                            .arg(decoded.original_size.width())
                            .arg(decoded.original_size.height())
                            .arg(modeLabel, frameInfo));
                }
            }
        });
}

void PictureChooser::loadThumbnail(const QString& value)
{
    const QString path = fileOf(value);
    const qreal dpr = devicePixelRatioF();
    QtConcurrent::run(decode_cropped_cached, path, THUMBNAIL_SIZE, dpr).then(this, [this, value, path, dpr](const DecodedImage& decoded) {
        QListWidgetItem* item = findItemByValue(value);
        if (item == nullptr)
        {
            return;
        }
        if (!decoded.image.isNull())
        {
            item->setIcon(QIcon(QPixmap::fromImage(decoded.image)));
        }
        else if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive))
        {
            const QPixmap pm = QIcon(path).pixmap(THUMBNAIL_SIZE * dpr);
            if (!pm.isNull())
            {
                item->setIcon(QIcon(pm));
            }
        }
    });
}

void PictureChooser::updatePreview(const QString& value)
{
    const QString chosenRaw = choices.value(QStringLiteral("desktop"), QStringLiteral("picture")).toString();
    const bool usingDefault = chosenRaw.isEmpty();

    if (value.isEmpty())
    {
        current_title->setText(QStringLiteral("Theme Default"));
        current_subtitle->setText(QStringLiteral("Built-in theme background"));
        preview->setWallpaper(QPixmap());
        return;
    }

    QListWidgetItem* item = findItemByValue(value);
    const QString title = item != nullptr ? item->data(RoleLabel).toString() : QFileInfo(value).completeBaseName();
    const QString sourceTag =
        usingDefault ? QStringLiteral("Theme Default")
                     : (item != nullptr ? categoryLabel(item->data(RoleCategory).toString()) : QStringLiteral("Custom"));
    current_title->setText(title);
    current_subtitle->setText(sourceTag);

    const QString path = fileOf(value);
    if (!QFileInfo::exists(path))
    {
        preview->setWallpaper(QPixmap());
        return;
    }

    const int gen = ++preview_generation;
    preview_requested_value = value;
    const qreal dpr = devicePixelRatioF();

    QtConcurrent::run(decode_cropped, path, PREVIEW_SIZE, dpr)
        .then(this, [this, gen, path, sourceTag, dpr](const DecodedImage& decoded) {
        if (gen != preview_generation)
        {
            return;
        }
        if (!decoded.image.isNull())
        {
            preview->setWallpaper(QPixmap::fromImage(decoded.image));
            if (decoded.original_size.isValid())
            {
                current_subtitle->setText(QStringLiteral("%1 × %2  ·  %3")
                        .arg(decoded.original_size.width())
                        .arg(decoded.original_size.height())
                        .arg(sourceTag));
            }
        }
        else if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive))
        {
            preview->setWallpaper(QIcon(path).pixmap(PREVIEW_SIZE * dpr));
            current_subtitle->setText(QStringLiteral("Vector wallpaper  ·  %1").arg(sourceTag));
        }
    });
}

QString PictureChooser::importedDirPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/mavernix/wallpapers/imported");
}

QString PictureChooser::dynamicDirPath() const
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/mavernix/wallpapers/dynamic");
}

bool PictureChooser::resolvedLocation(double& latOut, double& lonOut) const
{
    const QVariant manLatV = choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_latitude"));
    const QVariant manLonV = choices.current(QStringLiteral("desktop"), QStringLiteral("dynamic_longitude"));
    if (manLatV.isValid() && manLonV.isValid())
    {
        bool okLat = false;
        bool okLon = false;
        const double lat = manLatV.toDouble(&okLat);
        const double lon = manLonV.toDouble(&okLon);
        if (okLat && okLon && DynamicWallpaper::isValidLocation(lat, lon))
        {
            latOut = lat;
            lonOut = lon;
            return true;
        }
    }

    const QVariantList widgets = choices.current(QStringLiteral("desktop_widgets"), QStringLiteral("items")).toList();
    for (const QVariant& entryV : widgets)
    {
        const QVariantMap entry = entryV.toMap();
        if (entry.value(QStringLiteral("type")).toString() != QLatin1String("weather"))
        {
            continue;
        }
        const QVariantMap cfg = entry.value(QStringLiteral("config")).toMap();
        if (!cfg.contains(QStringLiteral("latitude")) || !cfg.contains(QStringLiteral("longitude")))
        {
            continue;
        }
        bool okLat = false;
        bool okLon = false;
        const double lat = cfg.value(QStringLiteral("latitude")).toDouble(&okLat);
        const double lon = cfg.value(QStringLiteral("longitude")).toDouble(&okLon);
        if (okLat && okLon && DynamicWallpaper::isValidLocation(lat, lon))
        {
            latOut = lat;
            lonOut = lon;
            return true;
        }
    }
    latOut = std::numeric_limits<double>::quiet_NaN();
    lonOut = std::numeric_limits<double>::quiet_NaN();
    return false;
}

QString PictureChooser::resolveDynamicFramePath(const QString& source, const QString& mode) const
{
    const auto set = DynamicWallpaper::resolveDynamicSource(source);
    if (!set.isValid())
    {
        return QString();
    }
    double lat = std::numeric_limits<double>::quiet_NaN();
    double lon = std::numeric_limits<double>::quiet_NaN();
    const bool hasLoc = resolvedLocation(lat, lon);
    const int idx = DynamicWallpaper::selectFrameIndex(set, mode, QDateTime::currentDateTime(), hasLoc, lat, lon);
    return set.framePath(idx);
}

void PictureChooser::loadDynamicPacks()
{
    const auto packs = DynamicWallpaper::scanDynamicPacksDir(dynamicDirPath());
    for (const auto& pack : packs)
    {
        addDynamicSet(pack);
    }
}

QStringList PictureChooser::userFolders() const
{
    return choices.value(QStringLiteral("desktop"), QStringLiteral("wallpaper_folders")).toStringList();
}

void PictureChooser::loadImportedPictures()
{
    const QString importedPath = importedDirPath();
    const QDir dir(importedPath);
    if (!dir.exists())
    {
        return;
    }
    QSet<QString> consumed;
    const auto sets = DynamicWallpaper::scanDirectoryForDynamicSets(importedPath, &consumed);
    for (const auto& set : sets)
    {
        addDynamicSet(set);
    }

    QFileInfoList files = dir.entryInfoList(imageFilters(), QDir::Files);
    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        if (a.lastModified() != b.lastModified())
        {
            return a.lastModified() > b.lastModified();
        }
        return a.fileName().localeAwareCompare(b.fileName()) < 0;
    });
    for (const QFileInfo& fi : files)
    {
        const QString fp = fi.absoluteFilePath();
        const QString canon = fi.canonicalFilePath();
        if (consumed.contains(fp) || (!canon.isEmpty() && consumed.contains(canon)))
        {
            continue;
        }
        addPicture(fp, QStringLiteral("imported"));
    }
}

void PictureChooser::loadUserFolders()
{
    const QStringList folders = userFolders();
    if (manage_folders_action != nullptr)
    {
        manage_folders_action->setEnabled(!folders.isEmpty());
    }
    for (const QString& folder : folders)
    {
        const QDir dir(folder);
        if (!dir.exists())
        {
            continue;
        }
        QSet<QString> consumed;
        const auto sets = DynamicWallpaper::scanDirectoryForDynamicSets(folder, &consumed);
        for (const auto& set : sets)
        {
            addDynamicSet(set, folder);
        }

        QFileInfoList files = dir.entryInfoList(imageFilters(), QDir::Files);
        std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
            const auto ka = macosSortKey(a.completeBaseName());
            const auto kb = macosSortKey(b.completeBaseName());
            if (std::get<0>(ka) != 0 || std::get<0>(kb) != 0)
            {
                if (std::get<0>(ka) != std::get<0>(kb)) return std::get<0>(ka) > std::get<0>(kb);
                if (std::get<1>(ka) != std::get<1>(kb)) return std::get<1>(ka) > std::get<1>(kb);
            }
            return std::get<2>(ka) < std::get<2>(kb);
        });
        int added = 0;
        for (const QFileInfo& fi : files)
        {
            if (added >= MAX_FOLDER_FILES)
            {
                break;
            }
            const QString path = fi.absoluteFilePath();
            const QString canon = fi.canonicalFilePath();
            if (consumed.contains(path) || (!canon.isEmpty() && consumed.contains(canon)))
            {
                continue;
            }
            const QString label = std::get<0>(macosSortKey(fi.completeBaseName())) > 0
                                      ? formatMacosWallpaperLabel(fi.completeBaseName())
                                      : fi.completeBaseName();
            addPicture(path, QStringLiteral("folders"), label);
            if (QListWidgetItem* item = findItemByValue(path))
            {
                if (item->data(RoleCategory).toString() == QLatin1String("folders"))
                {
                    item->setData(RoleFolderPath, folder);
                }
            }
            added++;
        }
    }
}

void PictureChooser::reloadUserFolders()
{
    for (int i = list->count() - 1; i >= 0; --i)
    {
        QListWidgetItem* item = list->item(i);
        const QString cat = item->data(RoleCategory).toString();
        const QString folderPath = item->data(RoleFolderPath).toString();
        if (cat == QLatin1String("folders") || (cat == QLatin1String("dynamic") && !folderPath.isEmpty()))
        {
            delete list->takeItem(i);
        }
    }
    loadUserFolders();
    updateCategoryButtons();
    if (active_category == QLatin1String("folders"))
    {
        bool anyFolders = false;
        for (int i = 0; i < list->count(); ++i)
        {
            if (list->item(i)->data(RoleCategory).toString() == QLatin1String("folders"))
            {
                anyFolders = true;
                break;
            }
        }
        if (!anyFolders)
        {
            active_category = QStringLiteral("all");
            if (auto* allBtn = category_buttons.value(QStringLiteral("all")))
            {
                allBtn->setChecked(true);
            }
        }
    }
    applyCategoryFilter(active_category);
    markChosen();
}

void PictureChooser::importPictures()
{
    const QString pictures_folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Import Wallpapers"), pictures_folder,
        QStringLiteral("Pictures & Dynamic Wallpapers (*.jpg *.jpeg *.png *.webp *.bmp *.svg *.heic *.heif)"));
    if (files.isEmpty())
    {
        return;
    }

    const QString destDir = importedDirPath();
    if (!QDir().mkpath(destDir))
    {
        QMessageBox::warning(this, QStringLiteral("Import Wallpapers"),
            QStringLiteral("Could not create the imported wallpapers folder."));
        return;
    }
    const QString destCanon = QFileInfo(destDir).canonicalFilePath();

    QStringList heicQueue;
    QString firstImported;
    int skipped = 0;
    for (const QString& src : files)
    {
        const QFileInfo srcInfo(src);
        if (!srcInfo.exists() || !srcInfo.isFile())
        {
            skipped++;
            continue;
        }
        const QString suffix = srcInfo.suffix().toLower();
        if (suffix == QLatin1String("heic") || suffix == QLatin1String("heif"))
        {
            heicQueue.append(src);
            continue;
        }
        const bool isSvg = suffix == QLatin1String("svg");
        if (isSvg ? srcInfo.size() <= 0 : !QImageReader(src).canRead())
        {
            skipped++;
            continue;
        }

        QString finalPath;
        if (!destCanon.isEmpty() && srcInfo.canonicalPath() == destCanon)
        {
            finalPath = srcInfo.absoluteFilePath();
        }
        else
        {
            const QString fileName = srcInfo.fileName();
            const QFileInfo candidateInfo(fileName);
            const QString stem = candidateInfo.completeBaseName();
            const QString ext = candidateInfo.suffix();
            finalPath = destDir + QLatin1Char('/') + fileName;
            int n = 2;
            while (QFileInfo::exists(finalPath))
            {
                const QString numbered = ext.isEmpty() ? QStringLiteral("%1-%2").arg(stem).arg(n)
                                                       : QStringLiteral("%1-%2.%3").arg(stem).arg(n).arg(ext);
                finalPath = destDir + QLatin1Char('/') + numbered;
                n++;
            }
            if (!QFile::copy(src, finalPath))
            {
                skipped++;
                continue;
            }
        }

        addPicture(finalPath, QStringLiteral("imported"));
        if (firstImported.isEmpty())
        {
            firstImported = finalPath;
        }
    }

    updateCategoryButtons();
    if (!firstImported.isEmpty())
    {
        choose(firstImported);
    }
    if (skipped > 0)
    {
        QMessageBox::warning(this, QStringLiteral("Import Wallpapers"),
            skipped == 1 ? QStringLiteral("1 selected file could not be read as a supported image and was skipped.")
                         : QStringLiteral("%1 selected files could not be read as supported images and were skipped.")
                               .arg(skipped));
    }
    if (!heicQueue.isEmpty())
    {
        importHeicQueue(heicQueue);
    }
}

void PictureChooser::importHeicQueue(const QStringList& heicFiles)
{
    const QString helper = findImportHeicHelper();
    if (helper.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("Import Dynamic Wallpaper"),
            QStringLiteral("The mavernix-import-heic helper is not installed."));
        return;
    }

    if (add_btn != nullptr)
    {
        add_btn->setEnabled(false);
    }
    current_subtitle->setText(QStringLiteral("Importing HEIC wallpaper…"));

    const auto errors = std::make_shared<QStringList>();
    const auto remaining = std::make_shared<QStringList>(heicFiles);
    const auto firstDynamic = std::make_shared<QString>();
    const auto firstStatic = std::make_shared<QString>();

    const auto stepFn = std::make_shared<std::function<void()>>();
    *stepFn = [this, helper, errors, remaining, firstDynamic, firstStatic, stepFn]() {
        if (remaining->isEmpty())
        {
            if (add_btn != nullptr)
            {
                add_btn->setEnabled(true);
            }
            updateCategoryButtons();
            if (!firstDynamic->isEmpty())
            {
                chooseDynamic(*firstDynamic, QStringLiteral("dynamic"));
            }
            else if (!firstStatic->isEmpty())
            {
                choose(*firstStatic);
            }
            else
            {
                markChosen();
            }
            if (!errors->isEmpty())
            {
                QMessageBox::warning(this, QStringLiteral("Import Dynamic Wallpaper"), errors->join(QLatin1Char('\n')));
            }
            return;
        }

        const QString src = remaining->takeFirst();
        auto* proc = new QProcess(this);
        auto* watchdog = new QTimer(proc);
        watchdog->setSingleShot(true);
        connect(watchdog, &QTimer::timeout, proc, [proc]() {
            if (proc->state() != QProcess::NotRunning)
            {
                proc->kill();
            }
        });
        connect(proc, &QProcess::errorOccurred, this,
            [proc, watchdog, src, errors, stepFn](QProcess::ProcessError) {
                if (proc->state() == QProcess::NotRunning && watchdog->isActive())
                {
                    watchdog->stop();
                    errors->append(QStringLiteral("%1: failed to launch importer.").arg(QFileInfo(src).fileName()));
                    proc->deleteLater();
                    (*stepFn)();
                }
            });
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, proc, watchdog, src, errors, firstDynamic, firstStatic, stepFn](int exitCode, QProcess::ExitStatus status) {
                watchdog->stop();
                const QByteArray out = proc->readAllStandardOutput();
                const QByteArray errOut = proc->readAllStandardError();
                proc->deleteLater();

                const QJsonObject obj = QJsonDocument::fromJson(out).object();
                if (status != QProcess::NormalExit || exitCode != 0 || !obj.value(QStringLiteral("ok")).toBool())
                {
                    const QString msg = obj.value(QStringLiteral("error")).toString(
                        QString::fromUtf8(errOut).trimmed().isEmpty() ? QStringLiteral("Import failed.")
                                                                      : QString::fromUtf8(errOut).trimmed());
                    errors->append(QStringLiteral("%1: %2").arg(QFileInfo(src).fileName(), msg));
                }
                else if (obj.value(QStringLiteral("kind")).toString() == QLatin1String("dynamic"))
                {
                    const QString manifest = obj.value(QStringLiteral("path")).toString();
                    const auto pack = DynamicWallpaper::loadDynamicPack(manifest);
                    if (pack.isValid())
                    {
                        addDynamicSet(pack);
                        if (firstDynamic->isEmpty())
                        {
                            *firstDynamic = pack.source;
                        }
                    }
                }
                else
                {
                    const QString staticPath = obj.value(QStringLiteral("path")).toString();
                    if (!staticPath.isEmpty())
                    {
                        addPicture(staticPath, QStringLiteral("imported"));
                        if (firstStatic->isEmpty())
                        {
                            *firstStatic = staticPath;
                        }
                    }
                }
                (*stepFn)();
            });
        watchdog->start(90000);
        proc->start(helper, {QStringLiteral("--output-dir"), dynamicDirPath(),
                             QStringLiteral("--static-dir"), importedDirPath(),
                             QStringLiteral("--"), src});
    };

    (*stepFn)();
}

void PictureChooser::addFolder()
{
    const QString pictures_folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString picked = QFileDialog::getExistingDirectory(this, QStringLiteral("Add Wallpaper Folder"), pictures_folder);
    if (picked.isEmpty())
    {
        return;
    }
    const QString canon = QFileInfo(picked).canonicalFilePath();
    if (canon.isEmpty())
    {
        return;
    }
    const QString homeCanon = QFileInfo(QDir::homePath()).canonicalFilePath();
    if (canon == QLatin1String("/") || (!homeCanon.isEmpty() && canon == homeCanon))
    {
        QMessageBox::information(this, QStringLiteral("Add Wallpaper Folder"),
            QStringLiteral("Please choose a specific wallpaper subfolder instead of the root or entire home directory."));
        return;
    }

    if (QDir(canon).entryInfoList(imageFilters(), QDir::Files).isEmpty())
    {
        QMessageBox::information(this, QStringLiteral("Add Wallpaper Folder"),
            QStringLiteral("No supported images were found in this folder."));
        return;
    }

    QStringList folders = userFolders();
    if (!folders.contains(canon))
    {
        folders.append(canon);
        choices.set(QStringLiteral("desktop"), QStringLiteral("wallpaper_folders"), folders);
    }
    reloadUserFolders();
    if (auto* btn = category_buttons.value(QStringLiteral("folders")))
    {
        btn->setChecked(true);
        applyCategoryFilter(QStringLiteral("folders"));
    }
}

void PictureChooser::manageFolders()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Wallpaper Folders"));
    dialog.resize(460, 300);

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 14);
    layout->setSpacing(12);

    auto* folderList = new QListWidget;
    layout->addWidget(folderList, 1);

    auto* btnRow = new QHBoxLayout;
    auto* addBtn = new QPushButton(QStringLiteral("Add Folder…"));
    auto* removeBtn = new QPushButton(QStringLiteral("Remove"));
    auto* doneBtn = new QPushButton(QStringLiteral("Done"));
    doneBtn->setDefault(true);
    btnRow->addWidget(addBtn);
    btnRow->addWidget(removeBtn);
    btnRow->addStretch();
    btnRow->addWidget(doneBtn);
    layout->addLayout(btnRow);

    const auto refreshList = [this, folderList, removeBtn]() {
        folderList->clear();
        const QStringList folders = userFolders();
        for (const QString& folder : folders)
        {
            const int count = QDir(folder).exists()
                                  ? static_cast<int>(QDir(folder).entryInfoList(imageFilters(), QDir::Files).size())
                                  : 0;
            const QString label = QStringLiteral("%1  (%2 %3)")
                                      .arg(folder)
                                      .arg(count)
                                      .arg(count == 1 ? QStringLiteral("image") : QStringLiteral("images"));
            auto* item = new QListWidgetItem(label, folderList);
            item->setData(Qt::UserRole, folder);
        }
        removeBtn->setEnabled(folderList->currentItem() != nullptr);
    };
    refreshList();

    connect(folderList, &QListWidget::currentItemChanged, &dialog,
        [removeBtn](QListWidgetItem* current) { removeBtn->setEnabled(current != nullptr); });
    connect(addBtn, &QPushButton::clicked, &dialog, [this, refreshList]() {
        addFolder();
        refreshList();
    });
    connect(removeBtn, &QPushButton::clicked, &dialog, [this, folderList, refreshList]() {
        const QListWidgetItem* current = folderList->currentItem();
        if (current == nullptr)
        {
            return;
        }
        const QString target = current->data(Qt::UserRole).toString();
        QStringList folders = userFolders();
        folders.removeAll(target);
        choices.set(QStringLiteral("desktop"), QStringLiteral("wallpaper_folders"), folders);
        reloadUserFolders();
        refreshList();
    });
    connect(doneBtn, &QPushButton::clicked, &dialog, &QDialog::accept);

    dialog.exec();
}

void PictureChooser::showItemContextMenu(const QPoint& pos)
{
    QListWidgetItem* item = list->itemAt(pos);
    if (item == nullptr)
    {
        return;
    }
    const QString dynSource = item->data(RoleDynamicSource).toString();
    const QString value = item->data(RoleValue).toString();
    const QString category = item->data(RoleCategory).toString();
    const QString folderPath = item->data(RoleFolderPath).toString();
    const QString fullPath = fileOf(value);

    QMenu menu(this);
    if (!dynSource.isEmpty())
    {
        menu.addAction(QStringLiteral("Set as Dynamic Wallpaper"), this,
            [this, dynSource]() { chooseDynamic(dynSource, QStringLiteral("dynamic")); });
        menu.addAction(QStringLiteral("Set Light (Still)"), this,
            [this, dynSource]() { chooseDynamic(dynSource, QStringLiteral("light")); });
        menu.addAction(QStringLiteral("Set Dark (Still)"), this,
            [this, dynSource]() { chooseDynamic(dynSource, QStringLiteral("dark")); });
        menu.addSeparator();
        menu.addAction(QStringLiteral("Open Containing Folder"), this, [fullPath]() {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(fullPath).absolutePath()));
        });

        // Imported .heic dynamic packs live inside wallpapers/dynamic/<pack>/dynamic.json.
        const QString dynRootCanon = QFileInfo(dynamicDirPath()).canonicalFilePath();
        if (!dynSource.startsWith(QLatin1String("auto:")) && !dynRootCanon.isEmpty())
        {
            const QFileInfo manifestInfo(dynSource);
            const QDir packDir = manifestInfo.absoluteDir();
            if (QFileInfo(packDir.absolutePath()).canonicalPath() == dynRootCanon)
            {
                menu.addSeparator();
                menu.addAction(QStringLiteral("Move Dynamic Pack to Trash"), this, [this, dynSource, packDir]() {
                    if (!QFile::moveToTrash(packDir.absolutePath()))
                    {
                        QMessageBox::warning(this, QStringLiteral("Dynamic Wallpaper"),
                            QStringLiteral("Could not move this dynamic pack to the Trash."));
                        return;
                    }
                    if (QListWidgetItem* victim = findItemByDynamicSource(dynSource))
                    {
                        delete list->takeItem(list->row(victim));
                    }
                    updateCategoryButtons();
                    if (choices.value(QStringLiteral("desktop"), QStringLiteral("dynamic_source")).toString() ==
                        dynSource)
                    {
                        choose(QString());
                    }
                });
            }
        }
        else if (!folderPath.isEmpty())
        {
            menu.addSeparator();
            const QString dirName = QFileInfo(folderPath).fileName();
            menu.addAction(QStringLiteral("Remove Folder “%1” from Picker").arg(dirName), this, [this, folderPath]() {
                QStringList folders = userFolders();
                folders.removeAll(folderPath);
                choices.set(QStringLiteral("desktop"), QStringLiteral("wallpaper_folders"), folders);
                reloadUserFolders();
            });
        }

        menu.exec(list->viewport()->mapToGlobal(pos));
        return;
    }

    menu.addAction(QStringLiteral("Set as Wallpaper"), this, [this, value]() { choose(value); });
    menu.addAction(QStringLiteral("Open Containing Folder"), this, [fullPath]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(fullPath).absolutePath()));
    });

    if (category == QLatin1String("imported"))
    {
        menu.addSeparator();
        menu.addAction(QStringLiteral("Move Imported Picture to Trash"), this, [this, value, fullPath]() {
            if (!QFile::moveToTrash(fullPath))
            {
                QMessageBox::warning(this, QStringLiteral("Wallpaper"),
                    QStringLiteral("Could not move this picture to the Trash."));
                return;
            }
            if (QListWidgetItem* victim = findItemByValue(value))
            {
                delete list->takeItem(list->row(victim));
            }
            updateCategoryButtons();
            if (choices.value(QStringLiteral("desktop"), QStringLiteral("picture")).toString() == value)
            {
                choose(QString());
            }
        });
    }
    else if (category == QLatin1String("folders") && !folderPath.isEmpty())
    {
        menu.addSeparator();
        const QString dirName = QFileInfo(folderPath).fileName();
        menu.addAction(QStringLiteral("Remove Folder “%1” from Picker").arg(dirName), this, [this, folderPath]() {
            QStringList folders = userFolders();
            folders.removeAll(folderPath);
            choices.set(QStringLiteral("desktop"), QStringLiteral("wallpaper_folders"), folders);
            reloadUserFolders();
        });
    }

    menu.exec(list->viewport()->mapToGlobal(pos));
}

QListWidgetItem* PictureChooser::findItemByValue(const QString& value) const
{
    for (int i = 0; i < list->count(); i++)
    {
        QListWidgetItem* item = list->item(i);
        if (item->data(RoleDynamicSource).toString().isEmpty() && item->data(RoleValue).toString() == value)
        {
            return item;
        }
    }
    return nullptr;
}

QListWidgetItem* PictureChooser::findItemByDynamicSource(const QString& source) const
{
    if (source.isEmpty())
    {
        return nullptr;
    }
    for (int i = 0; i < list->count(); i++)
    {
        QListWidgetItem* item = list->item(i);
        if (item->data(RoleDynamicSource).toString() == source)
        {
            return item;
        }
    }
    return nullptr;
}

QString PictureChooser::fileOf(const QString& value) const
{
    if (value.startsWith(QLatin1Char('/')))
    {
        return value;
    }
    return choices.themeDirectory() + QLatin1Char('/') + value;
}

QString PictureChooser::themeBackground() const
{
    return choices.themeTable(QStringLiteral("desktop"))
        .value(QStringLiteral("background"))
        .toMap()
        .value(QStringLiteral("image"))
        .toString();
}
