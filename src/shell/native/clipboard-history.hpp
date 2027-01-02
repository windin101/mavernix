// Session clipboard history backed by `wl-paste --type text --watch`.
// Falls back cleanly to a no-op watcher when `wl-paste` is unavailable.

#pragma once

#include <QObject>
#include <QProcess>
#include <QVariantList>

class ClipboardHistory : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)

  public:
    explicit ClipboardHistory(QObject* parent = nullptr);
    ~ClipboardHistory() override;

    QVariantList items() const;

    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void clear();

  signals:
    void changed();

  private:
    void recordText(const QString& raw);

    QVariantList history;
    QProcess* watcher = nullptr;
    QByteArray buffer;
    QString wlCopyPath;
};
