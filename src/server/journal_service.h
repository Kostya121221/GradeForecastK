#pragma once

#include <QJsonObject>

class Transaction;

void requireRevision(Transaction& db, const QString& id, const QJsonObject& request);
QJsonObject courseList(Transaction& db);
QJsonObject journalRequest(Transaction& db, const QString& role, const QString& operation,
                           const QJsonObject& request);
