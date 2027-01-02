#include "clipboard-history.hpp"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QStandardPaths>

namespace
{
const int MAX_HISTORY_ITEMS = 30;
const int MAX_ITEM_BYTES = 8192;
const char RECORD_SEPARATOR = 0x1e;
} // namespace

ClipboardHistory::ClipboardHistory(QObject* parent) : QObject(parent)
{
    wlCopyPath = QStandardPaths::findExecutable(QStringLiteral("wl-copy"));
    const QString wlPastePath = QStandardPaths::findExecutable(QStringLiteral("wl-paste"));
    if (wlPastePath.isEmpty())
    {
        return;
    }

    watcher = new QProcess(this);
    connect(watcher, &QProcess::readyReadStandardOutput, this, [this]() {
        buffer.append(watcher->readAllStandardOutput());
        int sep = -1;
        while ((sep = buffer.indexOf(RECORD_SEPARATOR)) >= 0)
        {
            const QByteArray chunk = buffer.left(sep);
            buffer.remove(0, sep + 1);
            if (!chunk.isEmpty())
            {
                recordText(QString::fromUtf8(chunk.left(MAX_ITEM_BYTES)));
            }
        }
        if (buffer.size() > MAX_ITEM_BYTES * 4)
        {
            buffer.clear();
        }
    });
    watcher->start(wlPastePath, {
        QStringLiteral("--type"),
        QStringLiteral("text"),
        QStringLiteral("--watch"),
        QStringLiteral("sh"),
        QStringLiteral("-c"),
        QStringLiteral("head -c 8192; printf '\\036'"),
    });
}

ClipboardHistory::~ClipboardHistory()
{
    if (watcher != nullptr)
    {
        watcher->terminate();
        if (!watcher->waitForFinished(200))
        {
            watcher->kill();
            watcher->waitForFinished(100);
        }
    }
}

QVariantList ClipboardHistory::items() const
{
    return history;
}

void ClipboardHistory::recordText(const QString& raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
    {
        return;
    }

    for (int i = 0; i < history.size(); ++i)
    {
        if (history.at(i).toMap().value(QStringLiteral("text")).toString() == raw)
        {
            if (i == 0)
            {
                return;
            }
            history.removeAt(i);
            break;
        }
    }

    QString preview = trimmed;
    preview.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    if (preview.size() > 120)
    {
        preview = preview.left(119) + QChar(0x2026);
    }

    history.prepend(QVariantMap{
        {QStringLiteral("text"), raw},
        {QStringLiteral("preview"), preview},
        {QStringLiteral("timestamp"), QDateTime::currentDateTime().toString(QStringLiteral("HH:mm"))},
    });
    while (history.size() > MAX_HISTORY_ITEMS)
    {
        history.removeLast();
    }
    emit changed();
}

void ClipboardHistory::copyText(const QString& text)
{
    if (text.isEmpty())
    {
        return;
    }
    if (!wlCopyPath.isEmpty())
    {
        auto* proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), proc, &QObject::deleteLater);
        connect(proc, &QProcess::errorOccurred, proc, &QObject::deleteLater);
        proc->start(wlCopyPath, {});
        if (proc->waitForStarted(200))
        {
            proc->write(text.toUtf8());
            proc->closeWriteChannel();
        }
        else
        {
            proc->deleteLater();
        }
    }
    if (QClipboard* cb = QGuiApplication::clipboard())
    {
        cb->setText(text);
    }
    recordText(text);
}

void ClipboardHistory::clear()
{
    if (history.isEmpty())
    {
        return;
    }
    history.clear();
    emit changed();
}
