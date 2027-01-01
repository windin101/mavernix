#include "settings-controls.hpp"

#include <QComboBox>
#include <QFile>
#include <QPalette>
#include <QPixmap>
#include <QSignalBlocker>
#include <QSignalSpy>
#include <QTest>
#include <QTimeEdit>
#include <QVBoxLayout>

class TestSettingsControls : public QObject
{
    Q_OBJECT

  private slots:
    void testIsDarkPalette()
    {
        QPalette light;
        light.setColor(QPalette::Window, QColor(0xf0, 0xf0, 0xf0));
        QVERIFY(!SettingsUI::isDarkPalette(light));
        QVERIFY(SettingsUI::canvasColor(light).lightness() > 200);

        QPalette dark;
        dark.setColor(QPalette::Window, QColor(0x20, 0x20, 0x22));
        QVERIFY(SettingsUI::isDarkPalette(dark));
        QVERIFY(SettingsUI::canvasColor(dark).lightness() < 64);
    }

    void testToggleSwitch()
    {
        SettingsUI::ToggleSwitch sw(false);
        QVERIFY(!sw.isChecked());
        QCOMPARE(sw.knobPos(), 0.0);

        QSignalSpy spy(&sw, &QAbstractButton::toggled);
        {
            const QSignalBlocker block(&sw);
            sw.setChecked(true);
        }
        QVERIFY(sw.isChecked());
        QCOMPARE(sw.knobPos(), 1.0);
        QCOMPARE(spy.count(), 0);

        sw.setChecked(false);
        QVERIFY(!sw.isChecked());
        QCOMPARE(sw.knobPos(), 0.0);
        QCOMPARE(spy.count(), 1);
    }

    void testSegmentedControl()
    {
        SettingsUI::SegmentedControl seg;
        QCOMPARE(seg.currentIndex(), -1);

        seg.addSegment(QStringLiteral("Output"));
        seg.addSegment(QStringLiteral("Input"));
        QCOMPARE(seg.currentIndex(), 0);

        QSignalSpy spy(&seg, &SettingsUI::SegmentedControl::currentChanged);
        seg.setCurrentIndex(1);
        QCOMPARE(seg.currentIndex(), 1);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toInt(), 1);

        // Out-of-range and redundant selections are ignored.
        seg.setCurrentIndex(99);
        seg.setCurrentIndex(-2);
        seg.setCurrentIndex(1);
        QCOMPARE(seg.currentIndex(), 1);
        QCOMPARE(spy.count(), 1);
    }

    void testSettingsCardRowVisibility()
    {
        SettingsUI::SettingsCard card;
        SettingsUI::ToggleSwitch* t1 = card.addToggleRow(QStringLiteral("First"), true);
        SettingsUI::ToggleSwitch* t2 = card.addToggleRow(QStringLiteral("Second"), false);
        SettingsUI::ToggleSwitch* t3 = card.addToggleRow(QStringLiteral("Third"), true);

        QWidget* r1 = t1->parentWidget();
        QWidget* r2 = t2->parentWidget();
        QWidget* r3 = t3->parentWidget();

        card.setRowVisible(r2, false);
        QVERIFY(!r1->isHidden());
        QVERIFY(r2->isHidden());
        QVERIFY(!r3->isHidden());

        card.setRowVisible(r1, false);
        QVERIFY(r1->isHidden());
        QVERIFY(!r3->isHidden());

        card.setRowVisible(r1, true);
        card.setRowVisible(r2, true);
        QVERIFY(!r1->isHidden());
        QVERIFY(!r2->isHidden());
    }

    void testAdjustedFontAndStyleSheet()
    {
        QFont pxFont;
        pxFont.setPixelSize(13);
        QCOMPARE(SettingsUI::adjustedFont(pxFont, 2).pixelSize(), 15);
        QCOMPARE(SettingsUI::adjustedFont(pxFont, -2).pixelSize(), 11);
        QCOMPARE(SettingsUI::adjustedFont(pxFont, -20).pixelSize(), 9);

        QFont ptFont;
        ptFont.setPointSize(11);
        QCOMPARE(SettingsUI::adjustedFont(ptFont, 2).pointSize(), 13);

        QPalette light;
        light.setColor(QPalette::Window, QColor(0xf0, 0xf0, 0xf0));
        const QString css = SettingsUI::modernControlStyleSheet(light);
        QVERIFY(!css.contains(QStringLiteral("min-height: 0")));
    }

    void testScrollBarAndModernControls()
    {
        const QStringList resources = {
            QStringLiteral(":/settings/icons/combo-chevrons-light.svg"),
            QStringLiteral(":/settings/icons/combo-chevrons-dark.svg"),
            QStringLiteral(":/settings/icons/spin-up-light.svg"),
            QStringLiteral(":/settings/icons/spin-up-dark.svg"),
            QStringLiteral(":/settings/icons/spin-down-light.svg"),
            QStringLiteral(":/settings/icons/spin-down-dark.svg"),
        };
        for (const QString& path : resources)
        {
            QVERIFY2(QFile::exists(path), qPrintable(QStringLiteral("Missing resource: ") + path));
            const QPixmap pm(path);
            QVERIFY2(!pm.isNull(), qPrintable(QStringLiteral("Failed to load SVG pixmap: ") + path));
        }

        QPalette light;
        light.setColor(QPalette::Window, QColor(0xf0, 0xf0, 0xf0));
        const QString sb = SettingsUI::modernScrollBarStyleSheet(light);
        QVERIFY(sb.contains(QStringLiteral("QScrollBar::add-line:vertical")));
        QVERIFY(sb.contains(QStringLiteral("width: 0px; height: 0px;")));

        const QString lightCss = SettingsUI::modernControlStyleSheet(light);
        QVERIFY(lightCss.contains(QStringLiteral("QComboBox::drop-down")));
        QVERIFY(lightCss.contains(QStringLiteral(":/settings/icons/combo-chevrons-light.svg")));
        QVERIFY(lightCss.contains(QStringLiteral(":/settings/icons/spin-up-light.svg")));
        QVERIFY(lightCss.contains(QStringLiteral(":/settings/icons/spin-down-light.svg")));
        QVERIFY(lightCss.contains(QStringLiteral("QScrollBar::handle:vertical")));
        QVERIFY(lightCss.contains(QStringLiteral("combobox-popup: 0;")));
        QVERIFY(lightCss.contains(QStringLiteral("QScrollArea#settingsMainScroll")));
        QVERIFY(lightCss.contains(QStringLiteral("QWidget#settingsRightCanvas QMenu")));
        QVERIFY(lightCss.contains(QStringLiteral("QComboBox QAbstractItemView")));
        QVERIFY(lightCss.contains(QStringLiteral("#ffffff")));

        QPalette dark;
        dark.setColor(QPalette::Window, QColor(0x20, 0x20, 0x22));
        const QString darkCss = SettingsUI::modernControlStyleSheet(dark);
        QVERIFY(darkCss.contains(QStringLiteral(":/settings/icons/combo-chevrons-dark.svg")));
        QVERIFY(darkCss.contains(QStringLiteral(":/settings/icons/spin-up-dark.svg")));
        QVERIFY(darkCss.contains(QStringLiteral(":/settings/icons/spin-down-dark.svg")));
        QVERIFY(darkCss.contains(QStringLiteral("#2c2c2e")));

        QWidget host;
        host.setObjectName(QStringLiteral("settingsRightCanvas"));
        host.setStyleSheet(lightCss);
        auto* layout = new QVBoxLayout(&host);
        auto* combo = new QComboBox(&host);
        combo->addItem(QStringLiteral("Big Sur Dark"));
        auto* timeEdit = new QTimeEdit(&host);
        layout->addWidget(combo);
        layout->addWidget(timeEdit);
        host.resize(260, 120);
        const QPixmap comboGrab = combo->grab();
        const QPixmap timeGrab = timeEdit->grab();
        QVERIFY(!comboGrab.isNull());
        QVERIFY(!timeGrab.isNull());
    }

    void testEraScrollBarStyleSheets()
    {
        QPalette light;
        light.setColor(QPalette::Window, QColor(0xf0, 0xf0, 0xf0));
        light.setColor(QPalette::Highlight, QColor(0x28, 0x74, 0xdc));

        const QString aqua = SettingsUI::eraScrollBarStyleSheet(light, QStringLiteral("cheetah"));
        QVERIFY(aqua.contains(QStringLiteral("width: 12px")));
        QVERIFY(aqua.contains(QStringLiteral("qlineargradient")));
        QVERIFY(aqua.contains(QStringLiteral("QAbstractScrollArea::corner")));

        const QString ml = SettingsUI::eraScrollBarStyleSheet(light, QStringLiteral("mountain-lion"));
        QVERIFY(ml.contains(QStringLiteral("width: 9px")));
        QVERIFY(ml.contains(QStringLiteral("rgba(0, 0, 0, 0.34)")));

        const QString tahoe = SettingsUI::eraScrollBarStyleSheet(light, QStringLiteral("tahoe"));
        QCOMPARE(tahoe, SettingsUI::modernScrollBarStyleSheet(light));
        QVERIFY(tahoe.contains(QStringLiteral("QAbstractScrollArea::corner")));
    }
};

QTEST_MAIN(TestSettingsControls)
#include "test-settings-controls.moc"
