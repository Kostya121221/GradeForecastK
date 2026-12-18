#include "database.h"
#include "analysis.h"
#include <QFile>
#include <QJsonDocument>
#include <cstdio>
#include <vector>

QString jsonText(const QJsonObject& item)
{
    return QString::fromUtf8(QJsonDocument(item).toJson(QJsonDocument::Compact));
}

QString jsonText(const QJsonArray& item)
{
    return QString::fromUtf8(QJsonDocument(item).toJson(QJsonDocument::Compact));
}

QJsonObject readObject(const QString& text)
{
    return QJsonDocument::fromJson(text.toUtf8()).object();
}

Transaction::Transaction() : db(PQconnectdb(qgetenv("GF_DB").constData()), PQfinish)
{
    check(db && PQstatus(db.get()) == CONNECTION_OK, "Сервер не смог открыть базу данных.");
    run("begin", "BEGIN ISOLATION LEVEL REPEATABLE READ");
}

QStringList Transaction::run(const QString& label, const QByteArray& sql, const QStringList& values)
{
    std::vector<QByteArray> bytes;
    std::vector<const char*> args;
    for (const QString& s : values)
    {
        check(!s.contains(QChar(0)), "Недопустимый символ.");
        bytes.push_back(s.toUtf8());
    }
    for (const QByteArray& b : bytes)
    {
        args.push_back(b.constData());
    }
    std::unique_ptr<PGresult, decltype(&PQclear)> resultSet(
        PQexecParams(db.get(), sql.constData(), int(args.size()), nullptr, args.data(), nullptr, nullptr,
                     0),
        PQclear);
    if (!resultSet || (PQresultStatus(resultSet.get()) != PGRES_TUPLES_OK &&
                       PQresultStatus(resultSet.get()) != PGRES_COMMAND_OK))
    {
        const char* state = resultSet ? PQresultErrorField(resultSet.get(), PG_DIAG_SQLSTATE) : nullptr;
        QByteArray code = state ? state : "";
        fprintf(stderr, "SQL %s %s\n", label.toUtf8().constData(), code.constData());
        check(code != "23505", "Такая запись уже существует. Проверьте логин, код или назначение.");
        check(code != "23503", "Сначала создайте выбранную группу, преподавателя или дисциплину.");
        check(code != "40001" && code != "40P01" && code != "55P03",
              "Данные изменились. Обновите журнал и повторите действие.");
        throw std::runtime_error("postgres");
    }
    QStringList result;
    for (int i = 0; i < PQntuples(resultSet.get()); ++i)
    {
        result << QString::fromUtf8(PQgetvalue(resultSet.get(), i, 0));
    }
    return result;
}

QStringList Transaction::query(const QString& name, const QStringList& args)
{
    QFile file(":/" + name + ".sql");
    if (!file.open(QIODevice::ReadOnly))
    {
        throw std::runtime_error("query");
    }
    return run(name, file.readAll(), args);
}

QString Transaction::one(const QString& name, const QStringList& args)
{
    return query(name, args).value(0);
}

void Transaction::audit(const QString& action, const QJsonObject& detail)
{
    query("audit", {action, jsonText(detail)});
}

QJsonObject Transaction::commit(QJsonObject result)
{
    run("commit", "COMMIT");
    return result;
}
