#pragma once

#include <QPixmap>
#include <QVector>
#include <QWidget>

#include "finder-model.hpp"
#include "finder-theme.hpp"

class QLabel;
class QListView;
class QPushButton;
class QSplitter;

class FinderGalleryView : public QWidget
{
    Q_OBJECT

  public:
    explicit FinderGalleryView(QWidget* parent = nullptr);

    void setModel(FinderDirModel* model);
    void applyTheme(const FinderThemeSpec& spec);
    QVector<FinderEntry> selectedEntries() const;
    void selectAll();
    bool editSelected();

  signals:
    void entryActivated(const FinderEntry& entry);
    void contextMenuForEntries(const QPoint& globalPos, const QVector<FinderEntry>& entries);
    void quickLookRequested();
    void getInfoRequested(const QString& path);

  protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

  private:
    void updateHeroFromSelection();
    void rescaleHeroPixmap();

    FinderThemeSpec m_theme;
    FinderDirModel* m_model = nullptr;
    FinderEntry m_currentEntry;
    QPixmap m_heroPixmap;
    quint64 m_previewGen = 0;

    QSplitter* m_splitter = nullptr;
    QWidget* m_previewContainer = nullptr;
    QLabel* m_heroLabel = nullptr;

    QWidget* m_inspector = nullptr;
    QLabel* m_nameLabel = nullptr;
    QLabel* m_kindLabel = nullptr;
    QLabel* m_sizeVal = nullptr;
    QLabel* m_createdVal = nullptr;
    QLabel* m_modifiedVal = nullptr;
    QLabel* m_tagsVal = nullptr;
    QPushButton* m_openBtn = nullptr;
    QPushButton* m_qlBtn = nullptr;
    QPushButton* m_infoBtn = nullptr;

    QWidget* m_stripContainer = nullptr;
    QListView* m_strip = nullptr;
};
