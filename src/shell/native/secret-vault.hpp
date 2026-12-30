// QML bridge for storing and reading Home Assistant bearer tokens via Linux
// Secret Service (org.freedesktop.secrets), with one-way import from legacy
// plaintext token files.

#pragma once

#include <QObject>
#include <QString>

class SecretVault : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable CONSTANT)
    Q_PROPERTY(bool hasHomeAssistantToken READ hasHomeAssistantToken NOTIFY homeAssistantTokenChanged)

  public:
    explicit SecretVault(QObject* parent = nullptr);

    bool isAvailable() const;
    bool hasHomeAssistantToken() const;

    Q_INVOKABLE QString readHomeAssistantToken(const QString& legacyFilePath = QString());
    Q_INVOKABLE bool saveHomeAssistantToken(const QString& token);
    Q_INVOKABLE bool clearHomeAssistantToken();

  signals:
    void homeAssistantTokenChanged();
};
