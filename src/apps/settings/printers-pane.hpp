// The Printers & Scanners pane: CUPS printer list, status, default printer,
// pause/resume, test page, and active print queue (macOS two-column layout).

#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class Choices;
class QLabel;
class QListWidget;
class QPushButton;

class PrintersPane : public QWidget
{
    Q_OBJECT

  public:
    explicit PrintersPane(Choices& choices, QWidget* parent = nullptr);

  private:
    struct PrinterInfo
    {
        QString name;
        QString state; // "idle", "printing", "disabled"
        QString statusText;
        QString uri;
        bool isDefault = false;
    };

    void refreshPrinters();
    void updateDetail();
    void refreshJobs(const QString& printerName);
    void runAction(const QString& program, const QStringList& args, const QString& fallbackError, bool pkexecFallback = false);
    void openManageDialog();

    QList<PrinterInfo> printers;
    QString selected_name;

    QListWidget* printer_list = nullptr;
    QWidget* detail_content = nullptr;
    QLabel* empty_label = nullptr;
    QLabel* icon_label = nullptr;
    QLabel* name_label = nullptr;
    QLabel* status_label = nullptr;
    QLabel* uri_label = nullptr;
    QPushButton* default_btn = nullptr;
    QPushButton* pause_btn = nullptr;
    QPushButton* test_btn = nullptr;
    QListWidget* jobs_list = nullptr;
    QPushButton* cancel_job_btn = nullptr;
    QLabel* problem_label = nullptr;
};
