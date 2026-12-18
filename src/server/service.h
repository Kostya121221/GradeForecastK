#pragma once
#include <QJsonObject>
#include <QString>

void allowed(bool ok);

class Service
{
    QString login, version;

  public:
    QString username() const
    {
        return login;
    }

    QJsonObject call(const QString& op, const QJsonObject& args);
};
