#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <libpq-fe.h>
#include <memory>

QString jsonText(const QJsonObject& item);
QString jsonText(const QJsonArray& item);
QJsonObject readObject(const QString& text);

class Transaction
{
    std::unique_ptr<PGconn, decltype(&PQfinish)> db;
    QStringList run(const QString& label, const QByteArray& sql, const QStringList& values = {});

  public:
    Transaction();
    QStringList query(const QString& name, const QStringList& args = {});
    QString one(const QString& name, const QStringList& args = {});
    void audit(const QString& action, const QJsonObject& detail);
    QJsonObject commit(QJsonObject result = {{"ok", true}});
};
