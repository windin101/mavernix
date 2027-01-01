#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QTimer>

enum class FinderEra
{
    Cheetah,
    TigerMetal,
    TigerAqua,
    SnowLeopard,
    MountainLion,
    Yosemite,
    BigSur,
    LiquidGlass,
};

enum class SidebarIconMode
{
    ColorTheme,
    EtchedGrey,
    FlatGrey,
    AccentOutline,
    MonoAdaptive,
};

struct FinderThemeSpec
{
    FinderEra era = FinderEra::Yosemite;
    bool dark = false;
    QString desktopName;
    QString iconTheme;
    QString fontFamily;
    int fontPixelSize = 13;

    QColor accent;
    QColor highlightText;
    QColor windowBg;
    QColor contentBg;
    QColor altRowBg;
    QColor sidebarBg;
    QColor sidebarText;
    QColor sidebarMuted;
    QColor toolbarTop;
    QColor toolbarBottom;
    QColor toolbarBorder;
    QColor divider;
    QColor textColor;
    QColor mutedText;
    QColor buttonBg;
    QColor buttonHover;
    QColor buttonActive;
    QColor buttonBorder;
    QColor searchBg;
    QColor searchBorder;

    QColor menuBg;
    QColor menuBorder;
    QColor menuText;
    QColor menuDisabledText;
    QColor menuSeparator;
    QColor menuHighlightBg;
    QColor menuHighlightText;
    int menuRadius = 6;

    SidebarIconMode sidebarIconMode = SidebarIconMode::FlatGrey;
    int sidebarIconSize = 16;
    bool hasSidebar = true;
    bool showSidebarHeaders = true;
    bool sidebarDevicesFirst = false;
    bool sidebarDisclosureTriangles = false;
    bool uppercaseSidebarHeaders = false;
    bool showToolbarTitle = false;
    bool darkActiveViewSegment = false;
    int toolbarHeight = 40;

    int selectionRadius = 4;
    int controlRadius = 5;
    int sidebarCardInset = 0;
    int sidebarCardRadius = 0;
    bool fullHeightSidebar = false;
    bool recessedBoxes = false;
    bool pinstripeToolbar = false;
    bool glossySelection = false;

    QPixmap windowTexture;
};

class QComboBox;

FinderEra eraForDesktop(const QString& desktop, bool hasWindowTexture);
QString finderEraLabel(FinderEra era);
void applyFinderIconTheme(const QString& iconThemeName);
QColor parseCssHexColor(const QString& raw, const QColor& fallback);
QString finderCssColor(const QColor& c);
QColor finderScaledAlpha(const QColor& c, double factor);
QString finderComboStylesheet(const FinderThemeSpec& spec);
QString finderScrollBarStylesheet(const FinderThemeSpec& spec);
QString finderDialogStylesheet(const FinderThemeSpec& spec);
void applyFinderComboPalette(QComboBox* combo, const FinderThemeSpec& spec);
QString finderMenuStylesheet(const FinderThemeSpec& spec);

class FinderThemeEngine : public QObject
{
    Q_OBJECT

  public:
    explicit FinderThemeEngine(QObject* parent = nullptr);

    const FinderThemeSpec& spec() const { return m_spec; }
    QString shellSettingsPath() const { return m_settingsPath; }
    void reload();

  signals:
    void themeChanged(const FinderThemeSpec& spec);

  private:
    static QString resolveShellSettingsPath();
    void ensureWatched();
    FinderThemeSpec loadSpec() const;

    QString m_settingsPath;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    FinderThemeSpec m_spec;
};
