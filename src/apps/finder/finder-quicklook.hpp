#pragma once

#include <QDialog>
#include <QPixmap>
#include <QVector>
#include <atomic>
#include <memory>

#include "finder-model.hpp"
#include "finder-theme.hpp"

class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QToolButton;

class FinderQuickLookDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderQuickLookDialog(QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);
    void showEntries(const QVector<FinderEntry>& siblings, int index);
    void openCurrentWithDefault();

  signals:
    void openEntryRequested(const FinderEntry& entry);

  protected:
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;

  private:
    void showCurrent();
    void stepBy(int delta);
    void cancelPending();
    void updateHeader();
    void updateVisualPixmap();
    void showInfoCard(const FinderEntry& entry, const QStringList& extraLines);

    FinderThemeSpec m_theme;
    QVector<FinderEntry> m_entries;
    int m_index = -1;
    quint64 m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;

    QWidget* m_header = nullptr;
    QToolButton* m_prevBtn = nullptr;
    QToolButton* m_nextBtn = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_indexLabel = nullptr;
    QPushButton* m_openBtn = nullptr;
    QToolButton* m_closeBtn = nullptr;

    QStackedWidget* m_stack = nullptr;
    QLabel* m_loadingLabel = nullptr;

    QWidget* m_visualPage = nullptr;
    QLabel* m_visualLabel = nullptr;
    QLabel* m_visualMeta = nullptr;
    QPixmap m_currentPixmap;

    QWidget* m_textPage = nullptr;
    QPlainTextEdit* m_textView = nullptr;
    QLabel* m_textBanner = nullptr;

    QWidget* m_infoPage = nullptr;
    QLabel* m_infoIcon = nullptr;
    QLabel* m_infoName = nullptr;
    QLabel* m_infoKind = nullptr;
    QLabel* m_infoMeta = nullptr;
};
