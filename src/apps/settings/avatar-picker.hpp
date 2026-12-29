// Visual macOS-style user picture picker: Gallery, Monogram, Emoji, and Photo crop.

#pragma once

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QPointF>
#include <QString>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class CropPreviewWidget;

class AvatarPickerDialog : public QDialog
{
    Q_OBJECT

  public:
    AvatarPickerDialog(const QString& initialName, const QString& currentPicturePath, QWidget* parent = nullptr);

    QImage selectedImage() const { return current_image; }
    bool removeRequested() const { return remove_requested; }

  private:
    void populateGallery();
    void loadGalleryImage(const QString& path);
    void renderMonogram();
    void renderEmoji();
    void renderPhotoCrop();
    void updatePreview();
    void choosePhotoFile();
    static QString initialsFromName(const QString& name);

    QString current_picture_path;
    QImage current_image;
    bool has_selection = false;
    bool remove_requested = false;

    QLabel* preview_label = nullptr;
    QListWidget* categories = nullptr;
    QStackedWidget* pages = nullptr;
    QPushButton* save_button = nullptr;
    QPushButton* remove_button = nullptr;

    // Gallery
    QListWidget* gallery_list = nullptr;
    bool gallery_loaded = false;

    // Monogram
    QLineEdit* monogram_edit = nullptr;
    int monogram_color_index = 0;

    // Emoji
    QString selected_emoji;
    int emoji_color_index = 0;

    // Photo crop
    CropPreviewWidget* crop_widget = nullptr;
    QSlider* zoom_slider = nullptr;
    QLabel* photo_hint = nullptr;
};
