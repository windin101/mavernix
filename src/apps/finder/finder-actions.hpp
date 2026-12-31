#pragma once

#include <QDialog>
#include <QString>
#include <atomic>
#include <memory>

#include "finder-theme.hpp"

class QLabel;
class QLineEdit;
class QMimeData;

struct FileChecksums
{
    QString sha256;
    QString md5;
    qint64 bytes = 0;
    bool ok = false;
    QString error;
};

bool rotateImageFileSafe(const QString& path, int degreesClockwise, QString* errorOut = nullptr);
bool convertImageFileSafe(const QString& srcPath,
                          const QString& targetExt,
                          QString* createdPathOut = nullptr,
                          QString* errorOut = nullptr);
bool convertVideoToMp4Safe(const QString& srcPath,
                           QString* createdPathOut = nullptr,
                           QString* errorOut = nullptr);
bool extractAudioMp3Safe(const QString& srcPath,
                         QString* createdPathOut = nullptr,
                         QString* errorOut = nullptr);
FileChecksums computeFileChecksumsSafe(const QString& path,
                                       const std::atomic_bool* cancel = nullptr);
bool createFileFromClipboardSafe(const QString& destDir,
                                 const QMimeData* mime,
                                 QString* createdPathOut = nullptr,
                                 QString* errorOut = nullptr);

class FinderChecksumDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit FinderChecksumDialog(const QString& path, QWidget* parent = nullptr);

    void applyTheme(const FinderThemeSpec& spec);

  protected:
    void closeEvent(QCloseEvent* event) override;

  private:
    QString m_path;
    std::shared_ptr<std::atomic_bool> m_cancel;
    QLabel* m_headerLabel = nullptr;
    QLabel* m_sizeLabel = nullptr;
    QLineEdit* m_shaEdit = nullptr;
    QLineEdit* m_md5Edit = nullptr;
    QLabel* m_statusLabel = nullptr;
};
