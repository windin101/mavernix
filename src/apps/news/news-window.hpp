// Era-themed Qt6 Widgets magazine news aggregator window for Mavernix News.

#pragma once

#include "finder-theme.hpp"
#include "news-store.hpp"

#include <QHash>
#include <QMainWindow>
#include <QPointer>
#include <QString>
#include <QVector>

class QAction;
class QAudioOutput;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QMediaPlayer;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSlider;
class QStackedWidget;
class QTextBrowser;
class QTimer;
class QVBoxLayout;

class NewsWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit NewsWindow(NewsBackend::NewsStore* store, const QString& initialView = QString(),
        const QString& initialQuery = QString(), QWidget* parent = nullptr);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

  private:
    enum class ViewKind
    {
        Today,
        TopStories,
        Audio,
        Sports,
        Saved,
        History,
        Topic,
        Channel,
        Search,
        Reader,
    };

    struct NavState
    {
        ViewKind kind = ViewKind::Today;
        QString key;
        bool operator==(const NavState& other) const { return kind == other.kind && key == other.key; }
    };

    void buildUi();
    void buildMenuBar();
    void wireStoreSignals();
    void applyTheme(const FinderThemeSpec& spec);
    void rebuildSidebar();
    void refreshSidebarIcons();
    void updateSidebarSelection();
    void updateSidebarStatus();

    void navigateTo(const NavState& state, bool recordHistory = true);
    void stepHistory(int delta);
    void updateHistoryButtons();
    void toggleSidebar();
    void refreshCurrentView();

    // Feed rendering
    void rebuildFeedView();
    QWidget* makeCountryFilterBar(QWidget* parent);
    QWidget* makeSportsFilterBar(QWidget* parent);
    QWidget* makeAudioEpisodeCard(const NewsBackend::NewsArticle& episode, QWidget* parent);
    QWidget* makeHeroCard(const NewsBackend::NewsArticle& article, QWidget* parent);
    QWidget* makeCompactTopCard(const NewsBackend::NewsArticle& article, QWidget* parent);
    QWidget* makeStoryCard(const NewsBackend::NewsArticle& article, QWidget* parent);
    QWidget* makePublisherRow(const NewsBackend::NewsArticle& article, QWidget* parent);
    QWidget* makeThumbnailWidget(const NewsBackend::NewsArticle& article, int fixedHeight, QWidget* parent);
    QVector<NewsBackend::NewsArticle> filteredArticlesForView(const NavState& nav) const;
    void registerThumbWidget(const QString& imageUrl, QLabel* label, int targetW, int targetH,
        const QColor& fallbackBg, const QString& fallbackText, bool roundAllCorners);
    void updateThumbLabelsForUrl(const QString& url);
    void applyCroppedPixmap(QLabel* label, const QPixmap& src, int targetW, int targetH,
        int radius, bool roundAllCorners);

    // Context menu & article actions
    void showStoryContextMenu(const NewsBackend::NewsArticle& article, const QPoint& globalPos);
    void openArticleInReader(const NewsBackend::NewsArticle& article);
    void openUrlSafely(const QString& url);
    void copyTextToClipboard(const QString& text);
    void toggleSaveStory(const NewsBackend::NewsArticle& article);

    // Reader view
    void populateReaderHeader(const NewsBackend::NewsArticle& article);
    void renderReaderContent(const NewsBackend::NewsReaderContent& content);
    void showReaderError(const NewsBackend::NewsFetchError& error);
    void applyReaderAppearance();
    void syncReaderBrowserHeight();

    // Error card
    void showErrorBanner(const QString& title, const QVector<NewsBackend::NewsFetchError>& errors);
    void hideErrorBanner();
    void copyErrorsToClipboard();

    // Regions & Sources, Notifications, Sports Leagues, and Audio Player
    void openRegionsSourcesDialog(int initialTab = 0, const QString& presetTopic = QString());
    void openNotificationsDialog();
    void openSportsLeaguesDialog();
    void ensureAudioPlayer();
    void playAudioEpisode(const NewsBackend::NewsArticle& episode);
    void stopAndHideAudioBar();
    void updateAudioPlayButton();
    void updateAudioTimeLabel(qint64 posMs, qint64 durMs);
    void cycleAudioSpeed();

    int activeGridColumns() const;

    NewsBackend::NewsStore* m_store = nullptr;
    FinderThemeEngine m_themeEngine;
    FinderThemeSpec m_theme;

    QVector<NavState> m_history;
    int m_historyIndex = -1;
    QString m_countryFilter; // empty = All enabled countries
    QString m_sportsFilter;  // empty = All Sports, "__my__" = My Sports, else league name
    QString m_activeSearchQuery;
    int m_feedShownCount = 24;
    int m_lastGridCols = 3;

    // Active reader article
    NewsBackend::NewsArticle m_readerArticle;
    NewsBackend::NewsReaderContent m_readerContent;
    bool m_hasReaderArticle = false;
    bool m_hasReaderContent = false;
    bool m_readerLoading = false;
    bool m_sidebarVisible = true;

    struct ThumbBinding
    {
        QPointer<QLabel> label;
        int targetW = 320;
        int targetH = 180;
        int radius = 10;
        bool roundAllCorners = false;
    };
    QHash<QString, QVector<ThumbBinding>> m_thumbBindings;

    // Shell widgets
    QFrame* m_sidebarCard = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QAction* m_searchIconAction = nullptr;
    QListWidget* m_sidebarList = nullptr;
    QPushButton* m_sidebarSourcesBtn = nullptr;
    QLabel* m_sidebarStatus = nullptr;

    QWidget* m_toolbar = nullptr;
    QPushButton* m_sidebarToggleBtn = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QLabel* m_toolbarTitle = nullptr;
    QPushButton* m_sourcesBtn = nullptr;
    QPushButton* m_notifyBtn = nullptr;
    QPushButton* m_refreshBtn = nullptr;

    QFrame* m_errorCard = nullptr;
    QLabel* m_errorTitle = nullptr;
    QPlainTextEdit* m_errorOutput = nullptr;
    QPointer<QPushButton> m_copyErrorBtn;
    QVector<NewsBackend::NewsFetchError> m_displayedErrors;

    QStackedWidget* m_stack = nullptr;

    // Feed page
    QScrollArea* m_feedScroll = nullptr;
    QVBoxLayout* m_feedLayout = nullptr;

    // Reader page
    QWidget* m_readerPage = nullptr;
    QWidget* m_readerBar = nullptr;
    QLabel* m_readerBarPublisher = nullptr;
    QPushButton* m_readerSerifBtn = nullptr;
    QComboBox* m_readerThemeCombo = nullptr;
    QPushButton* m_readerSaveBtn = nullptr;
    QScrollArea* m_readerScroll = nullptr;
    QWidget* m_readerCanvas = nullptr;
    QLabel* m_readerEyebrow = nullptr;
    QLabel* m_readerTitle = nullptr;
    QLabel* m_readerStandfirst = nullptr;
    QLabel* m_readerMeta = nullptr;
    QLabel* m_readerHeroImage = nullptr;
    QFrame* m_readerNoticeFrame = nullptr;
    QLabel* m_readerNoticeLabel = nullptr;
    QTextBrowser* m_readerBrowser = nullptr;
    QLabel* m_readerLoadingLabel = nullptr;

    // Persistent Audio Player bar
    QFrame* m_audioBar = nullptr;
    QLabel* m_audioArt = nullptr;
    QLabel* m_audioTitle = nullptr;
    QLabel* m_audioSubtitle = nullptr;
    QLabel* m_audioError = nullptr;
    QPushButton* m_audioPlayBtn = nullptr;
    QSlider* m_audioSlider = nullptr;
    QLabel* m_audioTime = nullptr;
    QPushButton* m_audioSpeedBtn = nullptr;
    QPushButton* m_audioMuteBtn = nullptr;
    QMediaPlayer* m_audioPlayer = nullptr;
    QAudioOutput* m_audioOutput = nullptr;
    NewsBackend::NewsArticle m_activeEpisode;
    bool m_hasActiveEpisode = false;
    bool m_audioSeeking = false;
    int m_audioSpeedIdx = 0;

    QTimer* m_searchDebounce = nullptr;
    QTimer* m_resizeDebounce = nullptr;
    QTimer* m_autoRefreshTimer = nullptr;
};
