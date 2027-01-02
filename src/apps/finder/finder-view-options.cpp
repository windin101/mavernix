#include "finder-view-options.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QSlider>
#include <QStandardPaths>
#include <QVBoxLayout>

QString finderFolderViewsJsonPath()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfg).filePath(QStringLiteral("mavernix/finder-folder-views.json"));
}

bool loadFolderViewOptions(const QString& jsonPath, const QString& folderPath, FinderFolderViewOptions& out)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly))
    {
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    const QString key = QDir::cleanPath(folderPath);
    if (!root.contains(key))
    {
        return false;
    }
    const QJsonObject o = root.value(key).toObject();
    out.viewMode = qBound(0, o.value(QStringLiteral("viewMode")).toInt(out.viewMode), 3);
    out.sortColumn = qBound(0, o.value(QStringLiteral("sortColumn")).toInt(out.sortColumn), 3);
    out.sortOrder = o.value(QStringLiteral("sortOrder")).toString() == QLatin1String("desc")
                        ? Qt::DescendingOrder
                        : Qt::AscendingOrder;
    out.iconSize = qBound(32, o.value(QStringLiteral("iconSize")).toInt(out.iconSize), 128);
    out.gridSpacing = qBound(8, o.value(QStringLiteral("gridSpacing")).toInt(out.gridSpacing), 80);
    out.textSize = qBound(10, o.value(QStringLiteral("textSize")).toInt(out.textSize), 16);
    const QString lp = o.value(QStringLiteral("labelPosition")).toString().trimmed().toLower();
    out.labelPosition = (lp == QLatin1String("right")) ? QStringLiteral("right") : QStringLiteral("bottom");
    out.showItemInfo = o.value(QStringLiteral("showItemInfo")).toBool(out.showItemInfo);
    out.showExtensions = o.value(QStringLiteral("showExtensions")).toBool(out.showExtensions);
    out.useRelativeDates = o.value(QStringLiteral("useRelativeDates")).toBool(out.useRelativeDates);
    out.showThumbnails = o.value(QStringLiteral("showThumbnails")).toBool(out.showThumbnails);
    out.foldersFirst = o.value(QStringLiteral("foldersFirst")).toBool(out.foldersFirst);
    return true;
}

bool saveFolderViewOptions(const QString& jsonPath, const QString& folderPath, const FinderFolderViewOptions& opts)
{
    QJsonObject root;
    QFile in(jsonPath);
    if (in.open(QIODevice::ReadOnly))
    {
        root = QJsonDocument::fromJson(in.readAll()).object();
    }
    QJsonObject o;
    o.insert(QStringLiteral("viewMode"), opts.viewMode);
    o.insert(QStringLiteral("sortColumn"), opts.sortColumn);
    o.insert(QStringLiteral("sortOrder"), opts.sortOrder == Qt::DescendingOrder
                                              ? QStringLiteral("desc")
                                              : QStringLiteral("asc"));
    o.insert(QStringLiteral("iconSize"), opts.iconSize);
    o.insert(QStringLiteral("gridSpacing"), opts.gridSpacing);
    o.insert(QStringLiteral("textSize"), opts.textSize);
    o.insert(QStringLiteral("labelPosition"), opts.labelPosition);
    o.insert(QStringLiteral("showItemInfo"), opts.showItemInfo);
    o.insert(QStringLiteral("showExtensions"), opts.showExtensions);
    o.insert(QStringLiteral("useRelativeDates"), opts.useRelativeDates);
    o.insert(QStringLiteral("showThumbnails"), opts.showThumbnails);
    o.insert(QStringLiteral("foldersFirst"), opts.foldersFirst);
    root.insert(QDir::cleanPath(folderPath), o);

    QDir().mkpath(QFileInfo(jsonPath).absolutePath());
    QSaveFile out(jsonPath);
    if (!out.open(QIODevice::WriteOnly))
    {
        return false;
    }
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return out.commit();
}

FinderViewOptionsDialog::FinderViewOptionsDialog(const FinderThemeSpec& spec, QWidget* parent)
    : QDialog(parent, Qt::Tool)
{
    setWindowTitle(QStringLiteral("View Options"));
    setFixedWidth(290);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 14);
    root->setSpacing(10);

    m_titleLabel = new QLabel(QStringLiteral("Folder"), this);
    QFont tf = m_titleLabel->font();
    tf.setBold(true);
    m_titleLabel->setFont(tf);
    root->addWidget(m_titleLabel);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 0, 0, 0);
    form->setSpacing(8);

    m_viewCombo = new QComboBox(this);
    m_viewCombo->addItem(QStringLiteral("Icons"), 0);
    m_viewCombo->addItem(QStringLiteral("List"), 1);
    m_viewCombo->addItem(QStringLiteral("Columns"), 2);
    m_viewCombo->addItem(QStringLiteral("Gallery"), 3);
    form->addRow(QStringLiteral("Open in:"), m_viewCombo);

    m_sortCombo = new QComboBox(this);
    m_sortCombo->addItem(QStringLiteral("Name"), 0);
    m_sortCombo->addItem(QStringLiteral("Date Modified"), 1);
    m_sortCombo->addItem(QStringLiteral("Size"), 2);
    m_sortCombo->addItem(QStringLiteral("Kind"), 3);
    form->addRow(QStringLiteral("Sort By:"), m_sortCombo);

    m_orderCombo = new QComboBox(this);
    m_orderCombo->addItem(QStringLiteral("Ascending"), static_cast<int>(Qt::AscendingOrder));
    m_orderCombo->addItem(QStringLiteral("Descending"), static_cast<int>(Qt::DescendingOrder));
    form->addRow(QStringLiteral("Order:"), m_orderCombo);

    auto* sizeRow = new QHBoxLayout();
    m_iconSizeSlider = new QSlider(Qt::Horizontal, this);
    m_iconSizeSlider->setRange(32, 128);
    m_iconSizeVal = new QLabel(QStringLiteral("64 px"), this);
    m_iconSizeVal->setFixedWidth(42);
    sizeRow->addWidget(m_iconSizeSlider, 1);
    sizeRow->addWidget(m_iconSizeVal);
    form->addRow(QStringLiteral("Icon Size:"), sizeRow);

    auto* spaceRow = new QHBoxLayout();
    m_spacingSlider = new QSlider(Qt::Horizontal, this);
    m_spacingSlider->setRange(8, 80);
    m_spacingVal = new QLabel(QStringLiteral("24 px"), this);
    m_spacingVal->setFixedWidth(42);
    spaceRow->addWidget(m_spacingSlider, 1);
    spaceRow->addWidget(m_spacingVal);
    form->addRow(QStringLiteral("Grid Spacing:"), spaceRow);

    m_textSizeCombo = new QComboBox(this);
    for (int sz = 10; sz <= 16; ++sz)
    {
        m_textSizeCombo->addItem(QString::number(sz), sz);
    }
    form->addRow(QStringLiteral("Text Size:"), m_textSizeCombo);

    m_labelPosCombo = new QComboBox(this);
    m_labelPosCombo->addItem(QStringLiteral("Bottom"), QStringLiteral("bottom"));
    m_labelPosCombo->addItem(QStringLiteral("Right"), QStringLiteral("right"));
    form->addRow(QStringLiteral("Label Position:"), m_labelPosCombo);

    root->addLayout(form);

    m_itemInfoCheck = new QCheckBox(QStringLiteral("Show item info"), this);
    m_extCheck = new QCheckBox(QStringLiteral("Show filename extensions"), this);
    m_relDateCheck = new QCheckBox(QStringLiteral("Use relative dates"), this);
    m_thumbCheck = new QCheckBox(QStringLiteral("Show icon preview"), this);
    m_foldersFirstCheck = new QCheckBox(QStringLiteral("Keep folders on top"), this);
    root->addWidget(m_itemInfoCheck);
    root->addWidget(m_extCheck);
    root->addWidget(m_relDateCheck);
    root->addWidget(m_thumbCheck);
    root->addWidget(m_foldersFirstCheck);

    m_defaultsBtn = new QPushButton(QStringLiteral("Use as Defaults"), this);
    root->addWidget(m_defaultsBtn);

    connect(m_viewCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderViewOptionsDialog::emitChanged);
    connect(m_sortCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderViewOptionsDialog::emitChanged);
    connect(m_orderCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderViewOptionsDialog::emitChanged);
    connect(m_iconSizeSlider, &QSlider::valueChanged, this, [this](int v) {
        m_iconSizeVal->setText(QStringLiteral("%1 px").arg(v));
        emitChanged();
    });
    connect(m_spacingSlider, &QSlider::valueChanged, this, [this](int v) {
        m_spacingVal->setText(QStringLiteral("%1 px").arg(v));
        emitChanged();
    });
    connect(m_textSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderViewOptionsDialog::emitChanged);
    connect(m_labelPosCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FinderViewOptionsDialog::emitChanged);
    connect(m_itemInfoCheck, &QCheckBox::toggled, this, &FinderViewOptionsDialog::emitChanged);
    connect(m_extCheck, &QCheckBox::toggled, this, &FinderViewOptionsDialog::emitChanged);
    connect(m_relDateCheck, &QCheckBox::toggled, this, &FinderViewOptionsDialog::emitChanged);
    connect(m_thumbCheck, &QCheckBox::toggled, this, &FinderViewOptionsDialog::emitChanged);
    connect(m_foldersFirstCheck, &QCheckBox::toggled, this, &FinderViewOptionsDialog::emitChanged);
    connect(m_defaultsBtn, &QPushButton::clicked, this, [this]() {
        emit useAsDefaultsRequested(options());
    });

    applyTheme(spec);
}

void FinderViewOptionsDialog::applyTheme(const FinderThemeSpec& spec)
{
    m_theme = spec;
    const QColor bg = spec.viewOptionsBg.isValid() ? spec.viewOptionsBg : spec.windowBg;
    const QColor border = spec.viewOptionsBorder.isValid() ? spec.viewOptionsBorder : spec.divider;
    const QColor secText = spec.viewOptionsSectionText.isValid() ? spec.viewOptionsSectionText : spec.mutedText;
    setStyleSheet(finderDialogStylesheet(spec) +
                  QStringLiteral("QDialog { background-color: %1; border: 1px solid %2; border-radius: %3px; }")
                      .arg(bg.name(QColor::HexRgb), border.name(QColor::HexRgb))
                      .arg(spec.viewOptionsRadius));
    m_titleLabel->setStyleSheet(QStringLiteral("color: %1;").arg(secText.name(QColor::HexRgb)));
    for (QComboBox* c : {m_viewCombo, m_sortCombo, m_orderCombo, m_textSizeCombo, m_labelPosCombo})
    {
        applyFinderComboPalette(c, spec);
    }
}

void FinderViewOptionsDialog::setFolder(const QString& folderPath, const FinderFolderViewOptions& opts)
{
    m_updating = true;
    m_folderPath = QDir::cleanPath(folderPath);
    const QString name = QFileInfo(m_folderPath).fileName();
    m_titleLabel->setText(name.isEmpty() ? m_folderPath : name);

    m_viewCombo->setCurrentIndex(qMax(0, m_viewCombo->findData(opts.viewMode)));
    m_sortCombo->setCurrentIndex(qMax(0, m_sortCombo->findData(opts.sortColumn)));
    m_orderCombo->setCurrentIndex(qMax(0, m_orderCombo->findData(static_cast<int>(opts.sortOrder))));
    m_iconSizeSlider->setValue(qBound(32, opts.iconSize, 128));
    m_iconSizeVal->setText(QStringLiteral("%1 px").arg(m_iconSizeSlider->value()));
    m_spacingSlider->setValue(qBound(8, opts.gridSpacing, 80));
    m_spacingVal->setText(QStringLiteral("%1 px").arg(m_spacingSlider->value()));
    m_textSizeCombo->setCurrentIndex(qMax(0, m_textSizeCombo->findData(qBound(10, opts.textSize, 16))));
    m_labelPosCombo->setCurrentIndex(qMax(0, m_labelPosCombo->findData(opts.labelPosition == QLatin1String("right") ? QStringLiteral("right") : QStringLiteral("bottom"))));
    m_itemInfoCheck->setChecked(opts.showItemInfo);
    m_extCheck->setChecked(opts.showExtensions);
    m_relDateCheck->setChecked(opts.useRelativeDates);
    m_thumbCheck->setChecked(opts.showThumbnails);
    m_foldersFirstCheck->setChecked(opts.foldersFirst);
    m_updating = false;
}

FinderFolderViewOptions FinderViewOptionsDialog::options() const
{
    FinderFolderViewOptions o;
    o.viewMode = m_viewCombo->currentData().toInt();
    o.sortColumn = m_sortCombo->currentData().toInt();
    o.sortOrder = static_cast<Qt::SortOrder>(m_orderCombo->currentData().toInt());
    o.iconSize = m_iconSizeSlider->value();
    o.gridSpacing = m_spacingSlider->value();
    o.textSize = m_textSizeCombo->currentData().toInt();
    o.labelPosition = m_labelPosCombo->currentData().toString();
    o.showItemInfo = m_itemInfoCheck->isChecked();
    o.showExtensions = m_extCheck->isChecked();
    o.useRelativeDates = m_relDateCheck->isChecked();
    o.showThumbnails = m_thumbCheck->isChecked();
    o.foldersFirst = m_foldersFirstCheck->isChecked();
    return o;
}

void FinderViewOptionsDialog::emitChanged()
{
    if (m_updating || m_folderPath.isEmpty())
    {
        return;
    }
    const FinderFolderViewOptions opts = options();
    saveFolderViewOptions(finderFolderViewsJsonPath(), m_folderPath, opts);
    emit optionsChanged(m_folderPath, opts);
}
