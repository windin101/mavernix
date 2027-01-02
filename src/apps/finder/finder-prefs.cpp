#include "finder-prefs.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>
#include <functional>
#include <sys/stat.h>

namespace
{

constexpr const char* kTagDragMime = "application/x-mavernix-finder-tag-def";

QString resolveShellChoicesPath()
{
    const QString settingsPath = qEnvironmentVariable("DESKTOP_SHELL_SETTINGS");
    if (!settingsPath.isEmpty())
    {
        QFile f(settingsPath);
        if (f.open(QIODevice::ReadOnly))
        {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject())
            {
                const QString choices = doc.object().value(QStringLiteral("user_choices_file")).toString().trimmed();
                if (!choices.isEmpty())
                {
                    return choices;
                }
            }
        }
    }
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/mavernix/plain.json");
}

QJsonObject readChoicesJson(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
    {
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

bool writeChoicesJsonAtomic(const QString& path, const QJsonObject& root)
{
    const QString parentDir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(parentDir))
    {
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        return false;
    }
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size())
    {
        file.cancelWriting();
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (!file.commit())
    {
        return false;
    }
    ::chmod(QFile::encodeName(path).constData(), 0600);
    return true;
}

QIcon makeTagDotIcon(const QColor& color, bool hasColor)
{
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (hasColor && color.isValid())
    {
        p.setPen(QPen(color.darker(120), 0.9));
        p.setBrush(color);
        p.drawEllipse(QRectF(2.5, 2.5, 11.0, 11.0));
    }
    else
    {
        p.setPen(QPen(QColor(142, 142, 147), 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(3.0, 3.0, 10.0, 10.0));
    }
    return QIcon(pm);
}

QIcon makeVectorTabIcon(int tabIndex, bool classicLabels, bool dark)
{
    QIcon icon;
    for (const int scale : {1, 2})
    {
        QPixmap pm(28 * scale, 28 * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QColor outline = dark ? QColor(200, 202, 208) : QColor(115, 118, 126);

        if (tabIndex == 0)
        {
            // Light-switch plate (General)
            QLinearGradient plate(0, 2, 0, 26);
            plate.setColorAt(0.0, dark ? QColor(88, 90, 96) : QColor(250, 250, 252));
            plate.setColorAt(1.0, dark ? QColor(62, 64, 70) : QColor(218, 220, 226));
            p.setPen(QPen(outline, 1.2));
            p.setBrush(plate);
            p.drawRoundedRect(QRectF(5, 2.5, 18, 23), 2.5, 2.5);
            p.setBrush(outline);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(14, 5.5), 1.1, 1.1);
            p.drawEllipse(QPointF(14, 22.5), 1.1, 1.1);
            p.setPen(QPen(outline, 1.0));
            p.setBrush(dark ? QColor(120, 122, 130) : QColor(235, 236, 240));
            p.drawRect(QRectF(11.5, 9.5, 5, 9));
            p.setBrush(dark ? QColor(168, 170, 178) : QColor(195, 198, 206));
            p.drawRect(QRectF(12.2, 10.2, 3.6, 4.2));
        }
        else if (tabIndex == 1)
        {
            // Aqua pill (Labels) or macOS blue tag (Tags)
            QLinearGradient fill(0, 7, 0, 21);
            fill.setColorAt(0.0, QColor(102, 184, 255));
            fill.setColorAt(1.0, QColor(28, 122, 232));
            p.setPen(QPen(QColor(22, 92, 176), 1.1));
            p.setBrush(fill);
            if (classicLabels)
            {
                p.drawRoundedRect(QRectF(3, 7, 22, 14), 7, 7);
            }
            else
            {
                QPainterPath tag;
                tag.moveTo(4, 14);
                tag.lineTo(10, 7.5);
                tag.lineTo(23.5, 7.5);
                tag.lineTo(24.5, 8.5);
                tag.lineTo(24.5, 19.5);
                tag.lineTo(23.5, 20.5);
                tag.lineTo(10, 20.5);
                tag.closeSubpath();
                p.drawPath(tag);
                p.setBrush(dark ? QColor(42, 42, 46) : QColor(240, 242, 246));
                p.setPen(Qt::NoPen);
                p.drawEllipse(QPointF(9.5, 14), 1.8, 1.8);
            }
        }
        else if (tabIndex == 2)
        {
            // Mini Finder window with sidebar (Sidebar)
            p.setPen(QPen(outline, 1.2));
            p.setBrush(dark ? QColor(58, 60, 66) : QColor(250, 250, 252));
            p.drawRoundedRect(QRectF(3, 4.5, 22, 19), 2.5, 2.5);
            p.setBrush(dark ? QColor(82, 86, 94) : QColor(220, 228, 240));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(3.6, 5.1, 7.2, 17.8), 1.8, 1.8);
            p.setPen(QPen(outline, 1.0));
            p.drawLine(QPointF(10.8, 4.5), QPointF(10.8, 23.5));
            p.drawLine(QPointF(3, 9.0), QPointF(25, 9.0));
            for (qreal y : {12.0, 15.0, 18.0, 21.0})
            {
                p.drawLine(QPointF(5.0, y), QPointF(9.0, y));
            }
        }
        else
        {
            // Gear cog (Advanced)
            p.translate(14.0, 14.0);
            QPainterPath gear;
            constexpr int teeth = 10;
            for (int i = 0; i < teeth * 2; ++i)
            {
                const double angle = i * M_PI / teeth;
                const double r = (i % 2 == 0) ? 11.2 : 8.2;
                const QPointF pt(std::cos(angle) * r, std::sin(angle) * r);
                if (i == 0) gear.moveTo(pt);
                else gear.lineTo(pt);
            }
            gear.closeSubpath();
            QLinearGradient gFill(0, -11, 0, 11);
            gFill.setColorAt(0.0, dark ? QColor(180, 182, 190) : QColor(190, 194, 202));
            gFill.setColorAt(1.0, dark ? QColor(120, 122, 130) : QColor(132, 136, 146));
            p.setPen(QPen(outline, 1.0));
            p.setBrush(gFill);
            p.drawPath(gear);
            p.setBrush(dark ? QColor(42, 42, 46) : QColor(232, 232, 236));
            p.drawEllipse(QPointF(0, 0), 4.0, 4.0);
        }
        icon.addPixmap(pm);
    }
    return icon;
}

void populateColorCombo(QComboBox* combo)
{
    combo->addItem(makeTagDotIcon(QColor(), false), QStringLiteral("No Color"), QString());
    for (const FinderTagDef& def : finderTagPalette())
    {
        combo->addItem(makeTagDotIcon(def.color, true), def.name, def.color.name(QColor::HexRgb));
    }
}

int colorComboIndex(const QColor& color, bool hasColor)
{
    if (!hasColor || !color.isValid())
    {
        return 0;
    }
    const auto& pal = finderTagPalette();
    for (int i = 0; i < pal.size(); ++i)
    {
        if (pal[i].color.name(QColor::HexRgb).compare(color.name(QColor::HexRgb), Qt::CaseInsensitive) == 0)
        {
            return i + 1;
        }
    }
    return 0;
}

bool isClassicLabelsEra(FinderEra era)
{
    return era == FinderEra::Cheetah ||
           era == FinderEra::TigerAqua ||
           era == FinderEra::TigerMetal ||
           era == FinderEra::SnowLeopard ||
           era == FinderEra::MountainLion;
}

class DraggableTagListWidget : public QListWidget
{
  public:
    explicit DraggableTagListWidget(QWidget* parent = nullptr)
        : QListWidget(parent)
    {
        setAlternatingRowColors(true);
    }

  protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        m_startPos = e->pos();
        QListWidget::mousePressEvent(e);
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        if ((e->buttons() & Qt::LeftButton) &&
            (e->pos() - m_startPos).manhattanLength() >= QApplication::startDragDistance())
        {
            if (QListWidgetItem* it = itemAt(m_startPos))
            {
                auto* mime = new QMimeData();
                mime->setData(kTagDragMime, it->text().toUtf8());
                auto* drag = new QDrag(this);
                drag->setMimeData(mime);
                drag->setPixmap(it->icon().pixmap(16, 16));
                drag->exec(Qt::CopyAction);
                return;
            }
        }
        QListWidget::mouseMoveEvent(e);
    }

  private:
    QPoint m_startPos;
};

} // namespace

class FinderFavoriteTagsWell : public QWidget
{
  public:
    std::function<void(const QString& tagName)> onTagDropped;
    std::function<void(const QString& tagName)> onTagRemoved;

    explicit FinderFavoriteTagsWell(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setAcceptDrops(true);
        setMouseTracking(true);
        setFixedHeight(74);
    }

    void setTags(const QVector<FinderTagDef>& tags) { m_tags = tags; update(); }
    void setTheme(const FinderThemeSpec& spec) { m_theme = spec; update(); }

  protected:
    QRectF dotRect(int idx) const
    {
        constexpr qreal kDot = 16.0;
        constexpr qreal kGap = 18.0;
        const int n = static_cast<int>(m_tags.size());
        const qreal total = n * kDot + qMax(0, n - 1) * kGap;
        const qreal startX = qMax(24.0, (width() - total) / 2.0);
        return QRectF(startX + idx * (kDot + kGap), 29.0, kDot, kDot);
    }

    int hitDot(const QPoint& pos) const
    {
        for (int i = 0; i < m_tags.size(); ++i)
        {
            if (dotRect(i).adjusted(-4, -4, 4, 4).contains(pos))
            {
                return i;
            }
        }
        return -1;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF card = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        p.setBrush(m_theme.contentBg);
        p.setPen(QPen(m_dragOver ? m_theme.accent : m_theme.divider, m_dragOver ? 2.0 : 1.0));
        p.drawRoundedRect(card, 7.0, 7.0);

        QFont topF = font();
        topF.setPixelSize(12);
        p.setFont(topF);
        p.setPen(m_theme.mutedText);
        p.drawText(QRectF(16, 7, width() - 32, 18), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Tags…"));

        for (int i = 0; i < m_tags.size(); ++i)
        {
            const FinderTagDef& d = m_tags[i];
            const QRectF r = dotRect(i);
            if (i == m_hoverIdx)
            {
                p.setPen(QPen(m_theme.textColor, 1.4));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(r.adjusted(-2.5, -2.5, 2.5, 2.5));
            }
            if (d.hasColor)
            {
                p.setPen(QPen(d.color.darker(120), 0.9));
                p.setBrush(d.color);
                p.drawEllipse(r);
            }
            else
            {
                p.setPen(QPen(m_theme.mutedText, 1.5));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(r.adjusted(1.0, 1.0, -1.0, -1.0));
            }
        }

        QString bottom = QStringLiteral("Favorite Tags");
        if (m_hoverIdx >= 0 && m_hoverIdx < m_tags.size())
        {
            bottom = QStringLiteral("Click to remove “%1”").arg(m_tags[m_hoverIdx].name);
        }
        QFont botF = font();
        botF.setPixelSize(11);
        p.setFont(botF);
        p.setPen(m_theme.mutedText);
        p.drawText(QRectF(0, height() - 21, width(), 16), Qt::AlignCenter, bottom);
    }

    void dragEnterEvent(QDragEnterEvent* e) override
    {
        if (e->mimeData() && e->mimeData()->hasFormat(kTagDragMime))
        {
            m_dragOver = true;
            update();
            e->acceptProposedAction();
            return;
        }
        e->ignore();
    }

    void dragLeaveEvent(QDragLeaveEvent*) override
    {
        m_dragOver = false;
        update();
    }

    void dropEvent(QDropEvent* e) override
    {
        m_dragOver = false;
        update();
        if (e->mimeData() && e->mimeData()->hasFormat(kTagDragMime))
        {
            const QString name = QString::fromUtf8(e->mimeData()->data(kTagDragMime)).trimmed();
            if (!name.isEmpty() && onTagDropped)
            {
                onTagDropped(name);
            }
            e->acceptProposedAction();
            return;
        }
        e->ignore();
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        const int hit = hitDot(e->pos());
        if (hit != m_hoverIdx)
        {
            m_hoverIdx = hit;
            setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
        QWidget::mouseMoveEvent(e);
    }

    void leaveEvent(QEvent*) override
    {
        if (m_hoverIdx != -1)
        {
            m_hoverIdx = -1;
            unsetCursor();
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton)
        {
            const int hit = hitDot(e->pos());
            if (hit >= 0 && hit < m_tags.size() && onTagRemoved)
            {
                onTagRemoved(m_tags[hit].name);
                return;
            }
        }
        QWidget::mouseReleaseEvent(e);
    }

  private:
    QVector<FinderTagDef> m_tags;
    FinderThemeSpec m_theme;
    int m_hoverIdx = -1;
    bool m_dragOver = false;
};

FinderPrefsDialog::FinderPrefsDialog(QWidget* parent,
                                     const QString& configPath,
                                     const QString& tagsPath,
                                     const QString& choicesPath)
    : QDialog(parent, Qt::Dialog),
      m_configPath(configPath.isEmpty() ? finderConfigJsonPath() : configPath),
      m_tagsPath(tagsPath.isEmpty() ? finderTagsJsonPath() : tagsPath),
      m_choicesPath(choicesPath.isEmpty() ? resolveShellChoicesPath() : choicesPath)
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    resize(430, 560);
    setMinimumSize(400, 510);
    setWindowTitle(QStringLiteral("Finder Preferences"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Top left-aligned macOS icon toolbar strip
    m_tabStrip = new QWidget(this);
    auto* stripLay = new QHBoxLayout(m_tabStrip);
    stripLay->setContentsMargins(8, 6, 8, 6);
    stripLay->setSpacing(4);

    m_stack = new QStackedWidget(this);
    m_stack->addWidget(buildGeneralTab());
    m_stack->addWidget(buildTagsTab());
    m_stack->addWidget(buildSidebarTab());
    m_stack->addWidget(buildAdvancedTab());

    const QStringList labels = {
        QStringLiteral("General"),
        QStringLiteral("Tags"),
        QStringLiteral("Sidebar"),
        QStringLiteral("Advanced"),
    };
    for (int i = 0; i < labels.size(); ++i)
    {
        auto* btn = new QToolButton(m_tabStrip);
        btn->setText(labels[i]);
        btn->setIconSize(QSize(28, 28));
        btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setFixedSize(72, 54);
        connect(btn, &QToolButton::clicked, this, [this, i]() {
            m_stack->setCurrentIndex(i);
            for (int j = 0; j < m_tabButtons.size(); ++j)
            {
                m_tabButtons[j]->setChecked(j == i);
            }
        });
        m_tabButtons.append(btn);
        stripLay->addWidget(btn);
    }
    stripLay->addStretch(1);

    root->addWidget(m_tabStrip);
    root->addWidget(m_stack, 1);

    rebuildTabIcons();
    loadValues();
}

void FinderPrefsDialog::rebuildTabIcons()
{
    const bool classic = isClassicLabelsEra(m_theme.era);
    for (int i = 0; i < m_tabButtons.size(); ++i)
    {
        m_tabButtons[i]->setIcon(makeVectorTabIcon(i, classic, m_theme.dark));
    }
    if (m_tabButtons.size() > 1)
    {
        m_tabButtons[1]->setText(classic ? QStringLiteral("Labels") : QStringLiteral("Tags"));
    }
}

QWidget* FinderPrefsDialog::buildGeneralTab()
{
    auto* page = new QWidget(m_stack);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(28, 20, 28, 20);
    lay->setSpacing(12);

    auto* desktopLabel = new QLabel(QStringLiteral("Show these items on the desktop:"), page);
    lay->addWidget(desktopLabel);

    auto* desktopBoxLay = new QVBoxLayout;
    desktopBoxLay->setContentsMargins(14, 0, 0, 0);
    desktopBoxLay->setSpacing(6);

    m_deskHardDisksCheck = new QCheckBox(QStringLiteral("Hard disks"), page);
    m_deskHardDisksCheck->setObjectName(QStringLiteral("desktop_show_hard_disks"));
    m_deskExternalDisksCheck = new QCheckBox(QStringLiteral("External disks"), page);
    m_deskExternalDisksCheck->setObjectName(QStringLiteral("desktop_show_external_disks"));
    m_deskOpticalDisksCheck = new QCheckBox(QStringLiteral("CDs, DVDs, and iPods"), page);
    m_deskOpticalDisksCheck->setObjectName(QStringLiteral("desktop_show_optical_disks"));
    m_deskServersCheck = new QCheckBox(QStringLiteral("Connected servers"), page);
    m_deskServersCheck->setObjectName(QStringLiteral("desktop_show_connected_servers"));

    connect(m_deskHardDisksCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        saveDesktopVolumePref(QStringLiteral("show_hard_disks"), on);
    });
    connect(m_deskExternalDisksCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        saveDesktopVolumePref(QStringLiteral("show_external_disks"), on);
    });
    connect(m_deskOpticalDisksCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        saveDesktopVolumePref(QStringLiteral("show_optical_disks"), on);
    });
    connect(m_deskServersCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        saveDesktopVolumePref(QStringLiteral("show_connected_servers"), on);
    });

    desktopBoxLay->addWidget(m_deskHardDisksCheck);
    desktopBoxLay->addWidget(m_deskExternalDisksCheck);
    desktopBoxLay->addWidget(m_deskOpticalDisksCheck);
    desktopBoxLay->addWidget(m_deskServersCheck);
    lay->addLayout(desktopBoxLay);
    lay->addSpacing(8);

    auto* newWinLabel = new QLabel(QStringLiteral("New Finder windows show:"), page);
    lay->addWidget(newWinLabel);

    const QString home = QDir::cleanPath(QDir::homePath());
    m_newWinCombo = new QComboBox(page);
    m_newWinCombo->addItem(QStringLiteral("Home"), home);
    m_newWinCombo->addItem(QStringLiteral("Desktop"), home + QStringLiteral("/Desktop"));
    m_newWinCombo->addItem(QStringLiteral("Documents"), home + QStringLiteral("/Documents"));
    m_newWinCombo->addItem(QStringLiteral("Downloads"), home + QStringLiteral("/Downloads"));
    m_newWinCombo->addItem(QStringLiteral("Macintosh HD"), QStringLiteral("/"));
    m_newWinCombo->addItem(QStringLiteral("Other…"), QStringLiteral("__OTHER__"));
    connect(m_newWinCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
        if (m_loading) return;
        QString val = m_newWinCombo->itemData(idx).toString();
        if (val == QLatin1String("__OTHER__"))
        {
            const QString picked = QFileDialog::getExistingDirectory(
                this, QStringLiteral("Choose Default Folder"),
                m_prefs.newWindowPath.isEmpty() ? QDir::homePath() : m_prefs.newWindowPath);
            if (picked.isEmpty())
            {
                loadValues();
                return;
            }
            val = QDir::cleanPath(picked);
            const QString name = QFileInfo(val).fileName();
            const int insertAt = m_newWinCombo->count() - 1;
            m_newWinCombo->insertItem(insertAt, name.isEmpty() ? val : name, val);
            m_newWinCombo->setCurrentIndex(insertAt);
        }
        m_prefs.newWindowPath = (val == QDir::cleanPath(QDir::homePath())) ? QString() : val;
        savePrefs();
    });
    lay->addWidget(m_newWinCombo);

    lay->addSpacing(4);
    auto* defViewLabel = new QLabel(QStringLiteral("Default view:"), page);
    lay->addWidget(defViewLabel);
    m_defaultViewCombo = new QComboBox(page);
    m_defaultViewCombo->addItem(QStringLiteral("as Icons"), 0);
    m_defaultViewCombo->addItem(QStringLiteral("as List"), 1);
    m_defaultViewCombo->addItem(QStringLiteral("as Columns"), 2);
    connect(m_defaultViewCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (m_loading || idx < 0) return;
        m_prefs.viewMode = m_defaultViewCombo->itemData(idx).toInt();
        savePrefs();
    });
    lay->addWidget(m_defaultViewCombo);

    lay->addSpacing(10);
    m_genOpenNewWinCheck = new QCheckBox(QStringLiteral("Always open folders in a new window"), page);
    m_genHiddenCheck = new QCheckBox(QStringLiteral("Show hidden files"), page);
    m_genThumbnailsCheck = new QCheckBox(QStringLiteral("Show thumbnails in Icon View"), page);
    connect(m_genOpenNewWinCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.openFoldersInNewWindow = on;
        savePrefs();
    });
    connect(m_genHiddenCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showHidden = on;
        savePrefs();
    });
    connect(m_genThumbnailsCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showThumbnails = on;
        savePrefs();
    });

    lay->addWidget(m_genOpenNewWinCheck);
    lay->addWidget(m_genHiddenCheck);
    lay->addWidget(m_genThumbnailsCheck);
    lay->addStretch(1);
    return page;
}

QWidget* FinderPrefsDialog::buildTagsTab()
{
    auto* page = new QWidget(m_stack);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(20, 14, 20, 14);
    lay->setSpacing(8);

    auto* hint = new QLabel(QStringLiteral("Show these tags in the sidebar:"), page);
    lay->addWidget(hint);

    m_tagList = new DraggableTagListWidget(page);
    connect(m_tagList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (m_loading || !item) return;
        const int row = m_tagList->row(item);
        if (row >= 0 && row < m_tagDefs.size())
        {
            m_tagDefs[row].visibleInSidebar = (item->checkState() == Qt::Checked);
            saveTagDefinitions(m_tagsPath, m_tagDefs);
            emit preferencesChanged();
        }
    });
    connect(m_tagList, &QListWidget::currentRowChanged, this, [this](int row) {
        const bool valid = (row >= 0 && row < m_tagDefs.size());
        m_tagRemoveBtn->setEnabled(valid);
        m_tagRenameBtn->setEnabled(valid);
        m_tagFavBtn->setEnabled(valid);
        m_tagColorCombo->setEnabled(valid);
        if (valid)
        {
            m_tagColorCombo->blockSignals(true);
            m_tagColorCombo->setCurrentIndex(colorComboIndex(m_tagDefs[row].color, m_tagDefs[row].hasColor));
            m_tagColorCombo->blockSignals(false);
        }
    });
    lay->addWidget(m_tagList, 1);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(4);
    auto* addBtn = new QPushButton(QStringLiteral("+"), page);
    addBtn->setFixedWidth(30);
    m_tagRemoveBtn = new QPushButton(QStringLiteral("−"), page);
    m_tagRemoveBtn->setFixedWidth(30);
    m_tagRenameBtn = new QPushButton(QStringLiteral("Rename"), page);
    m_tagFavBtn = new QPushButton(QStringLiteral("Favorite"), page);
    m_tagColorCombo = new QComboBox(page);
    populateColorCombo(m_tagColorCombo);

    connect(addBtn, &QPushButton::clicked, this, &FinderPrefsDialog::addTag);
    connect(m_tagRemoveBtn, &QPushButton::clicked, this, &FinderPrefsDialog::removeSelectedTag);
    connect(m_tagRenameBtn, &QPushButton::clicked, this, &FinderPrefsDialog::renameSelectedTag);
    connect(m_tagFavBtn, &QPushButton::clicked, this, &FinderPrefsDialog::addSelectedTagToFavorites);
    connect(m_tagColorCombo, QOverload<int>::of(&QComboBox::activated), this, &FinderPrefsDialog::updateSelectedTagColor);

    btnRow->addWidget(addBtn);
    btnRow->addWidget(m_tagRemoveBtn);
    btnRow->addWidget(m_tagRenameBtn);
    btnRow->addWidget(m_tagFavBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_tagColorCombo);
    lay->addLayout(btnRow);

    auto* favHint = new QLabel(
        QStringLiteral("Drag your favorite tags to the area below to make them\navailable for quick use in Finder menus."), page);
    favHint->setWordWrap(true);
    lay->addWidget(favHint);

    m_favWell = new FinderFavoriteTagsWell(page);
    m_favWell->onTagDropped = [this](const QString& name) { addTagNameToFavorites(name); };
    m_favWell->onTagRemoved = [this](const QString& name) { removeTagNameFromFavorites(name); };
    lay->addWidget(m_favWell);
    return page;
}

QWidget* FinderPrefsDialog::buildSidebarTab()
{
    auto* page = new QWidget(m_stack);
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(20, 14, 20, 16);
    outer->setSpacing(8);

    auto* hdr = new QLabel(QStringLiteral("Show these items in the sidebar:"), page);
    outer->addWidget(hdr);

    m_sidebarCard = new QWidget(page);
    m_sidebarCard->setObjectName(QStringLiteral("prefsSidebarCard"));
    auto* cardLay = new QVBoxLayout(m_sidebarCard);
    cardLay->setContentsMargins(14, 12, 14, 12);
    cardLay->setSpacing(5);

    auto addGroupTitle = [&](const QString& text) {
        auto* l = new QLabel(text, m_sidebarCard);
        QFont f = l->font();
        f.setBold(true);
        f.setPixelSize(11);
        l->setFont(f);
        cardLay->addWidget(l);
    };
    auto addIconCheck = [&](QCheckBox* cb, const QString& iconName) {
        QIcon icon = QIcon::fromTheme(iconName);
        if (icon.isNull() && iconName == QLatin1String("folder-cloud"))
        {
            icon = QIcon::fromTheme(QStringLiteral("folder-remote"));
        }
        if (icon.isNull())
        {
            icon = QIcon::fromTheme(QStringLiteral("folder"));
        }
        cb->setIcon(icon);
        cb->setIconSize(QSize(15, 15));
        cardLay->addWidget(cb);
    };

    addGroupTitle(QStringLiteral("Favorites"));
    const QVector<QPair<QPair<QString, QString>, QString>> favItems = {
        {{QStringLiteral("home"),      QStringLiteral("Home")},      QStringLiteral("user-home")},
        {{QStringLiteral("desktop"),   QStringLiteral("Desktop")},   QStringLiteral("user-desktop")},
        {{QStringLiteral("documents"), QStringLiteral("Documents")}, QStringLiteral("folder-documents")},
        {{QStringLiteral("downloads"), QStringLiteral("Downloads")}, QStringLiteral("folder-download")},
        {{QStringLiteral("pictures"),  QStringLiteral("Pictures")},  QStringLiteral("folder-pictures")},
        {{QStringLiteral("music"),     QStringLiteral("Music")},     QStringLiteral("folder-music")},
        {{QStringLiteral("videos"),    QStringLiteral("Videos")},    QStringLiteral("folder-videos")},
        {{QStringLiteral("trash"),     QStringLiteral("Trash")},     QStringLiteral("user-trash")},
    };
    for (const auto& entry : favItems)
    {
        auto* cb = new QCheckBox(entry.first.second, m_sidebarCard);
        connect(cb, &QCheckBox::toggled, this, [this, key = entry.first.first](bool checked) {
            if (m_loading) return;
            if (checked) m_prefs.hiddenSidebarKeys.removeAll(key);
            else if (!m_prefs.hiddenSidebarKeys.contains(key)) m_prefs.hiddenSidebarKeys.append(key);
            savePrefs();
        });
        m_favChecks.append({entry.first.first, cb});
        addIconCheck(cb, entry.second);
    }

    if (QDir(QDir::homePath() + QStringLiteral("/Google Drive")).exists())
    {
        cardLay->addSpacing(4);
        addGroupTitle(QStringLiteral("Cloud"));
        auto* cb = new QCheckBox(QStringLiteral("Google Drive"), m_sidebarCard);
        connect(cb, &QCheckBox::toggled, this, [this](bool checked) {
            if (m_loading) return;
            const QString key = QStringLiteral("cloud");
            if (checked) m_prefs.hiddenSidebarKeys.removeAll(key);
            else if (!m_prefs.hiddenSidebarKeys.contains(key)) m_prefs.hiddenSidebarKeys.append(key);
            savePrefs();
        });
        m_favChecks.append({QStringLiteral("cloud"), cb});
        addIconCheck(cb, QStringLiteral("folder-cloud"));
    }

    cardLay->addSpacing(4);
    addGroupTitle(QStringLiteral("Locations"));
    m_sbMacHdCheck = new QCheckBox(QStringLiteral("Hard disks"), m_sidebarCard);
    m_sbExternalCheck = new QCheckBox(QStringLiteral("External disks"), m_sidebarCard);
    m_sbNetworkCheck = new QCheckBox(QStringLiteral("Connected servers"), m_sidebarCard);
    connect(m_sbMacHdCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showMacintoshHd = on;
        savePrefs();
    });
    connect(m_sbExternalCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showExternalDisks = on;
        savePrefs();
    });
    connect(m_sbNetworkCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showNetworkServers = on;
        savePrefs();
    });
    addIconCheck(m_sbMacHdCheck, QStringLiteral("drive-harddisk"));
    addIconCheck(m_sbExternalCheck, QStringLiteral("drive-removable-media"));
    addIconCheck(m_sbNetworkCheck, QStringLiteral("folder-remote"));

    cardLay->addSpacing(4);
    addGroupTitle(QStringLiteral("Tags"));
    m_sbTagsCheck = new QCheckBox(QStringLiteral("Recent Tags"), m_sidebarCard);
    m_sbTagsCheck->setIcon(makeTagDotIcon(QColor(), false));
    m_sbTagsCheck->setIconSize(QSize(15, 15));
    connect(m_sbTagsCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showSidebarTags = on;
        savePrefs();
    });
    cardLay->addWidget(m_sbTagsCheck);
    cardLay->addStretch(1);

    outer->addWidget(m_sidebarCard, 1);
    return page;
}

QWidget* FinderPrefsDialog::buildAdvancedTab()
{
    auto* page = new QWidget(m_stack);
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(28, 20, 28, 20);
    lay->setSpacing(10);

    m_advShowExtCheck = new QCheckBox(QStringLiteral("Show all filename extensions"), page);
    m_advWarnExtCheck = new QCheckBox(QStringLiteral("Show warning before changing an extension"), page);
    m_advEmptyTrashCheck = new QCheckBox(QStringLiteral("Show warning before emptying the Trash"), page);
    m_advDeleteImmCheck = new QCheckBox(QStringLiteral("Show warning before deleting immediately"), page);
    m_advFoldersFirstCheck = new QCheckBox(QStringLiteral("Keep folders on top in windows when sorting by name"), page);

    connect(m_advShowExtCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.showExtensions = on;
        savePrefs();
    });
    connect(m_advWarnExtCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.warnExtensionChange = on;
        savePrefs();
    });
    connect(m_advEmptyTrashCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.confirmEmptyTrash = on;
        savePrefs();
    });
    connect(m_advDeleteImmCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.confirmDeleteImmediately = on;
        savePrefs();
    });
    connect(m_advFoldersFirstCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        m_prefs.foldersFirst = on;
        savePrefs();
    });

    lay->addWidget(m_advShowExtCheck);
    lay->addWidget(m_advWarnExtCheck);
    lay->addWidget(m_advEmptyTrashCheck);
    lay->addWidget(m_advDeleteImmCheck);
    lay->addWidget(m_advFoldersFirstCheck);

    lay->addSpacing(12);
    auto* searchLabel = new QLabel(QStringLiteral("When performing a search:"), page);
    lay->addWidget(searchLabel);
    m_advSearchScopeCombo = new QComboBox(page);
    m_advSearchScopeCombo->addItem(QStringLiteral("Search the Current Folder"), false);
    m_advSearchScopeCombo->addItem(QStringLiteral("Search Current Folder & Subfolders"), true);
    connect(m_advSearchScopeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (m_loading || idx < 0) return;
        m_prefs.defaultSearchRecursive = m_advSearchScopeCombo->itemData(idx).toBool();
        savePrefs();
    });
    lay->addWidget(m_advSearchScopeCombo);
    lay->addStretch(1);
    return page;
}

void FinderPrefsDialog::loadValues()
{
    m_loading = true;
    m_prefs = loadFinderWindowPrefs(m_configPath);
    m_tagDefs = loadTagDefinitions(m_tagsPath);
    m_favoriteTags = loadFavoriteTagNames(m_tagsPath);

    // General
    const QJsonObject choicesRoot = readChoicesJson(m_choicesPath);
    const QJsonObject desktopFiles = choicesRoot.value(QStringLiteral("desktop_files")).toObject();
    m_deskHardDisksCheck->setChecked(desktopFiles.value(QStringLiteral("show_hard_disks")).toBool(false));
    m_deskExternalDisksCheck->setChecked(desktopFiles.value(QStringLiteral("show_external_disks")).toBool(true));
    m_deskOpticalDisksCheck->setChecked(desktopFiles.value(QStringLiteral("show_optical_disks")).toBool(true));
    m_deskServersCheck->setChecked(desktopFiles.value(QStringLiteral("show_connected_servers")).toBool(false));

    const QString targetPath = m_prefs.newWindowPath.isEmpty()
        ? QDir::cleanPath(QDir::homePath())
        : QDir::cleanPath(m_prefs.newWindowPath);
    int foundIdx = -1;
    for (int i = 0; i < m_newWinCombo->count(); ++i)
    {
        if (QDir::cleanPath(m_newWinCombo->itemData(i).toString()) == targetPath)
        {
            foundIdx = i;
            break;
        }
    }
    if (foundIdx < 0)
    {
        const QString name = QFileInfo(targetPath).fileName();
        foundIdx = m_newWinCombo->count() - 1;
        m_newWinCombo->insertItem(foundIdx, name.isEmpty() ? targetPath : name, targetPath);
    }
    m_newWinCombo->setCurrentIndex(foundIdx);
    m_defaultViewCombo->setCurrentIndex(qBound(0, m_prefs.viewMode, 2));
    m_genOpenNewWinCheck->setChecked(m_prefs.openFoldersInNewWindow);
    m_genHiddenCheck->setChecked(m_prefs.showHidden);
    m_genThumbnailsCheck->setChecked(m_prefs.showThumbnails);

    // Tags
    refreshTagList();
    refreshFavoriteWell();

    // Sidebar
    for (const auto& pair : m_favChecks)
    {
        pair.second->setChecked(!m_prefs.hiddenSidebarKeys.contains(pair.first));
    }
    m_sbMacHdCheck->setChecked(m_prefs.showMacintoshHd);
    m_sbExternalCheck->setChecked(m_prefs.showExternalDisks);
    m_sbNetworkCheck->setChecked(m_prefs.showNetworkServers);
    m_sbTagsCheck->setChecked(m_prefs.showSidebarTags);

    // Advanced
    m_advShowExtCheck->setChecked(m_prefs.showExtensions);
    m_advWarnExtCheck->setChecked(m_prefs.warnExtensionChange);
    m_advEmptyTrashCheck->setChecked(m_prefs.confirmEmptyTrash);
    m_advDeleteImmCheck->setChecked(m_prefs.confirmDeleteImmediately);
    m_advFoldersFirstCheck->setChecked(m_prefs.foldersFirst);
    m_advSearchScopeCombo->setCurrentIndex(m_prefs.defaultSearchRecursive ? 1 : 0);

    m_loading = false;
}

void FinderPrefsDialog::savePrefs()
{
    saveFinderWindowPrefs(m_configPath, m_prefs);
    emit preferencesChanged();
}

void FinderPrefsDialog::saveDesktopVolumePref(const QString& key, bool on)
{
    QJsonObject root = readChoicesJson(m_choicesPath);
    QJsonObject desktopFiles = root.value(QStringLiteral("desktop_files")).toObject();
    desktopFiles.insert(key, on);
    root.insert(QStringLiteral("desktop_files"), desktopFiles);
    writeChoicesJsonAtomic(m_choicesPath, root);
}

void FinderPrefsDialog::refreshTagList()
{
    const bool prev = m_loading;
    m_loading = true;
    const int keepRow = m_tagList->currentRow();
    m_tagList->clear();
    for (const FinderTagDef& def : m_tagDefs)
    {
        auto* item = new QListWidgetItem(makeTagDotIcon(def.color, def.hasColor), def.name, m_tagList);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(def.visibleInSidebar ? Qt::Checked : Qt::Unchecked);
    }
    if (keepRow >= 0 && keepRow < m_tagList->count())
    {
        m_tagList->setCurrentRow(keepRow);
    }
    const bool hasSel = m_tagList->currentRow() >= 0;
    m_tagRemoveBtn->setEnabled(hasSel);
    m_tagRenameBtn->setEnabled(hasSel);
    m_tagFavBtn->setEnabled(hasSel);
    m_tagColorCombo->setEnabled(hasSel);
    m_loading = prev;
}

void FinderPrefsDialog::refreshFavoriteWell()
{
    QVector<FinderTagDef> resolved;
    for (const QString& name : m_favoriteTags)
    {
        for (const FinderTagDef& d : m_tagDefs)
        {
            if (d.name.compare(name, Qt::CaseInsensitive) == 0)
            {
                resolved.append(d);
                break;
            }
        }
    }
    m_favWell->setTags(resolved);
}

void FinderPrefsDialog::addTag()
{
    bool ok = false;
    QString rawName = QInputDialog::getText(
        this, QStringLiteral("New Tag"), QStringLiteral("Tag name:"), QLineEdit::Normal, QString(), &ok);
    const QString name = rawName.remove(QLatin1Char(',')).trimmed();
    if (!ok || name.isEmpty())
    {
        return;
    }
    for (const FinderTagDef& d : m_tagDefs)
    {
        if (d.name.compare(name, Qt::CaseInsensitive) == 0)
        {
            QMessageBox::information(this, QStringLiteral("New Tag"),
                                     QStringLiteral("A tag named “%1” already exists.").arg(d.name));
            return;
        }
    }
    FinderTagDef def;
    def.name = name;
    def.color = finderTagColor(name);
    def.hasColor = false;
    def.visibleInSidebar = true;
    m_tagDefs.append(def);
    saveTagDefinitions(m_tagsPath, m_tagDefs);
    refreshTagList();
    m_tagList->setCurrentRow(m_tagDefs.size() - 1);
    emit preferencesChanged();
}

void FinderPrefsDialog::removeSelectedTag()
{
    const int row = m_tagList->currentRow();
    if (row < 0 || row >= m_tagDefs.size())
    {
        return;
    }
    const QString name = m_tagDefs[row].name;
    if (QMessageBox::question(this, QStringLiteral("Delete Tag"),
                              QStringLiteral("Remove tag “%1” from the tag list?").arg(name),
                              QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
    {
        return;
    }
    m_tagDefs.removeAt(row);
    m_favoriteTags.removeAll(name);
    saveTagDefinitions(m_tagsPath, m_tagDefs);
    saveFavoriteTagNames(m_tagsPath, m_favoriteTags);
    refreshTagList();
    refreshFavoriteWell();
    emit preferencesChanged();
}

void FinderPrefsDialog::renameSelectedTag()
{
    const int row = m_tagList->currentRow();
    if (row < 0 || row >= m_tagDefs.size())
    {
        return;
    }
    const QString oldName = m_tagDefs[row].name;
    bool ok = false;
    QString rawNew = QInputDialog::getText(
        this, QStringLiteral("Rename Tag"), QStringLiteral("New name:"), QLineEdit::Normal, oldName, &ok);
    const QString newName = rawNew.trimmed().remove(QLatin1Char(',')).trimmed();
    if (!ok || newName.isEmpty() || newName == oldName)
    {
        return;
    }
    m_tagDefs[row].name = newName;
    for (QString& fav : m_favoriteTags)
    {
        if (fav.compare(oldName, Qt::CaseInsensitive) == 0)
        {
            fav = newName;
        }
    }
    saveTagDefinitions(m_tagsPath, m_tagDefs);
    saveFavoriteTagNames(m_tagsPath, m_favoriteTags);

    QMap<QString, QStringList> map = loadAllTags(m_tagsPath);
    bool mapChanged = false;
    for (auto it = map.begin(); it != map.end(); ++it)
    {
        for (QString& t : it.value())
        {
            if (t.compare(oldName, Qt::CaseInsensitive) == 0)
            {
                t = newName;
                mapChanged = true;
            }
        }
    }
    if (mapChanged)
    {
        saveAllTags(m_tagsPath, map);
    }
    refreshTagList();
    refreshFavoriteWell();
    emit preferencesChanged();
}

void FinderPrefsDialog::addSelectedTagToFavorites()
{
    const int row = m_tagList->currentRow();
    if (row >= 0 && row < m_tagDefs.size())
    {
        addTagNameToFavorites(m_tagDefs[row].name);
    }
}

void FinderPrefsDialog::addTagNameToFavorites(const QString& name)
{
    if (m_favoriteTags.contains(name, Qt::CaseInsensitive))
    {
        return;
    }
    if (m_favoriteTags.size() >= 7)
    {
        QMessageBox::information(this, QStringLiteral("Favorite Tags"),
                                 QStringLiteral("You can keep up to 7 favorite tags in Finder menus. Click one in the box below to remove it first."));
        return;
    }
    m_favoriteTags.append(name);
    saveFavoriteTagNames(m_tagsPath, m_favoriteTags);
    refreshFavoriteWell();
    emit preferencesChanged();
}

void FinderPrefsDialog::removeTagNameFromFavorites(const QString& name)
{
    if (m_favoriteTags.removeAll(name) > 0)
    {
        saveFavoriteTagNames(m_tagsPath, m_favoriteTags);
        refreshFavoriteWell();
        emit preferencesChanged();
    }
}

void FinderPrefsDialog::updateSelectedTagColor(int comboIdx)
{
    const int row = m_tagList->currentRow();
    if (row < 0 || row >= m_tagDefs.size() || comboIdx < 0)
    {
        return;
    }
    const QString hex = m_tagColorCombo->itemData(comboIdx).toString();
    if (hex.isEmpty())
    {
        m_tagDefs[row].hasColor = false;
    }
    else
    {
        m_tagDefs[row].hasColor = true;
        m_tagDefs[row].color = QColor(hex);
    }
    saveTagDefinitions(m_tagsPath, m_tagDefs);
    refreshTagList();
    refreshFavoriteWell();
    emit preferencesChanged();
}

void FinderPrefsDialog::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const bool modern = (spec.era == FinderEra::BigSur || spec.era == FinderEra::LiquidGlass);
    setWindowTitle(modern ? QStringLiteral("Finder Settings") : QStringLiteral("Finder Preferences"));
    rebuildTabIcons();
    if (m_favWell) m_favWell->setTheme(spec);

    setStyleSheet(QStringLiteral(
                      "QDialog { background: %1; color: %2; } "
                      "QCheckBox, QLabel { color: %2; background: transparent; } "
                      "QListWidget { background: %3; alternate-background-color: %9; color: %2; "
                      "border: 1px solid %4; border-radius: %5px; } "
                      "QWidget#prefsSidebarCard { background: %3; border: 1px solid %4; border-radius: %5px; } "
                      "QPushButton { background: %6; color: %2; border: 1px solid %7; border-radius: %5px; padding: 3px 9px; } "
                      "QPushButton:hover { background: %8; } "
                      "QPushButton:disabled { opacity: 0.45; } ")
                      .arg(spec.windowBg.name(QColor::HexArgb),
                           spec.textColor.name(QColor::HexArgb),
                           spec.contentBg.name(QColor::HexArgb),
                           spec.divider.name(QColor::HexArgb))
                      .arg(qMin(spec.controlRadius, 6))
                      .arg(spec.buttonBg.name(QColor::HexArgb),
                           spec.buttonBorder.name(QColor::HexArgb),
                           spec.buttonHover.name(QColor::HexArgb),
                           spec.altRowBg.name(QColor::HexArgb)) +
                  finderComboStylesheet(spec) +
                  finderScrollBarStylesheet(spec));

    for (QComboBox* combo : {m_newWinCombo, m_defaultViewCombo, m_tagColorCombo, m_advSearchScopeCombo})
    {
        applyFinderComboPalette(combo, spec);
    }

    m_tabStrip->setStyleSheet(QStringLiteral(
                                  "background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2); "
                                  "border-bottom: 1px solid %3;")
                                  .arg(spec.toolbarTop.name(QColor::HexArgb),
                                       spec.toolbarBottom.name(QColor::HexArgb),
                                       spec.divider.name(QColor::HexArgb)));
    const QString tabBtnCss = QStringLiteral(
                                  "QToolButton { background: transparent; color: %1; border: none; "
                                  "border-radius: 6px; padding: 4px; font-size: 11px; } "
                                  "QToolButton:checked { background: %2; color: %3; } "
                                  "QToolButton:hover:!checked { background: %4; }")
                                  .arg(spec.textColor.name(QColor::HexArgb),
                                       spec.buttonActive.name(QColor::HexArgb),
                                       spec.darkActiveViewSegment ? QStringLiteral("#ffffff") : spec.textColor.name(QColor::HexArgb),
                                       spec.buttonHover.name(QColor::HexArgb));
    for (QToolButton* b : m_tabButtons)
    {
        b->setStyleSheet(tabBtnCss);
    }
}
