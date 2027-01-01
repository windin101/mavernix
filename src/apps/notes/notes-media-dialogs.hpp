// Media dialogs and inline widgets for mavernix-notes:
// ImageMarkupDialog, PdfViewerDialog, AudioPlayerCard, and AudioRecorderBar.

#pragma once

#include <QDialog>
#include <QFrame>
#include <QImage>
#include <QString>
#include <QTimer>

#include "finder-theme.hpp"

class QAudioInput;
class QAudioOutput;
class QLabel;
class QMediaCaptureSession;
class QMediaPlayer;
class QMediaRecorder;
class QPdfDocument;
class QPdfView;
class QPlainTextEdit;
class QPushButton;
class QSlider;

class ImageMarkupDialog : public QDialog
{
    Q_OBJECT

  public:
    ImageMarkupDialog(const QString& imagePath, bool newBlankSketch, const FinderThemeSpec& theme,
                      QWidget* parent = nullptr);

    QString savedPath() const { return m_imagePath; }

  private:
    QString m_imagePath;
};

class PdfViewerDialog : public QDialog
{
    Q_OBJECT

  public:
    PdfViewerDialog(const QString& pdfPath, const FinderThemeSpec& theme, QWidget* parent = nullptr);

  private:
    void updatePageLabel();

    QString m_pdfPath;
    QPdfDocument* m_doc = nullptr;
    QPdfView* m_view = nullptr;
    QLabel* m_pageLabel = nullptr;
};

class AudioPlayerCard : public QFrame
{
    Q_OBJECT

  public:
    AudioPlayerCard(const QString& audioAbsPath, const QString& audioRelPath, const QString& displayName,
                    const FinderThemeSpec& theme, QWidget* parent = nullptr, bool lockedNote = false);

  signals:
    void transcriptChanged(const QString& audioRelPath, const QString& text);

  private:
    void loadTranscript();
    void saveTranscript();
    void updateTimeLabel();
    void runWhisperIfAvailable();

    QString m_absPath;
    QString m_relPath;
    bool m_lockedNote = false;
    QMediaPlayer* m_player = nullptr;
    QAudioOutput* m_audioOutput = nullptr;
    QPushButton* m_playBtn = nullptr;
    QSlider* m_seekSlider = nullptr;
    QLabel* m_timeLabel = nullptr;
    QPlainTextEdit* m_transcriptEdit = nullptr;
    QTimer m_saveTimer;
    bool m_seeking = false;
};

class AudioRecorderBar : public QFrame
{
    Q_OBJECT

  public:
    explicit AudioRecorderBar(const FinderThemeSpec& theme, QWidget* parent = nullptr);

    bool startRecording(const QString& outputAbsPath, const QString& outputRelPath, QString* errorOut = nullptr);
    void stopAndCancel();
    bool isRecording() const { return m_recording; }
    void applyTheme(const FinderThemeSpec& theme);

  signals:
    void recordingFinished(const QString& relPath, const QString& displayName);
    void recordingCancelled();

  private:
    void finishRecording();
    void togglePause();
    void updateTimerLabel();

    QMediaCaptureSession* m_session = nullptr;
    QAudioInput* m_input = nullptr;
    QMediaRecorder* m_recorder = nullptr;
    QTimer m_elapsedTimer;
    qint64 m_elapsedMs = 0;
    bool m_recording = false;
    bool m_paused = false;
    QString m_outAbs;
    QString m_outRel;

    QLabel* m_timeLabel = nullptr;
    QPushButton* m_pauseBtn = nullptr;
    QPushButton* m_doneBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};
