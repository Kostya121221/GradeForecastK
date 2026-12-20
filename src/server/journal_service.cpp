#include "journal_service.h"
#include "analysis.h"
#include "input.h"
#include "database.h"
#include "service.h"
#include <QSet>

void requireRevision(Transaction& db, const QString& id, const QJsonObject& request)
{
    QString revision = db.one("lock", {id});
    allowed(!revision.isEmpty());
    check(request["revision"].toInt(-1) == revision.toInt(),
          "Журнал изменён другим пользователем. Обновите его перед сохранением.");
}

namespace
{
QJsonArray roster(Transaction& db, const QJsonObject& course)
{
    QJsonArray rows;
    QString id = QString::number(course["id"].toInt());
    QJsonObject plan = course["plan"].toObject();
    int lessonCount = course["lessons"].toArray().size();
    bool exam = course["control"] == "exam";
    for (const QString& item : db.query("roster", {id}))
    {
        rows.append(analyze(readObject(item), plan, lessonCount, exam));
    }
    return rows;
}

QJsonObject findStudent(const QJsonArray& rows, const QString& code)
{
    for (QJsonValue entry : rows)
    {
        QJsonObject student = entry.toObject();
        if (student["code"] == code)
        {
            return student;
        }
    }
    throw std::invalid_argument("Студент отсутствует в журнале.");
}

QJsonArray saveAttendance(Transaction& db, const QString& id, const QJsonArray& rows,
                          const QJsonArray& changes, int lessonCount)
{
    check(!changes.empty() && changes.size() <= rows.size() && lessonCount > 0,
          "Выберите занятие и студентов.");
    QJsonArray edits;
    QSet<QString> seen;
    for (QJsonValue item : changes)
    {
        QJsonObject entry = item.toObject();
        QString code = Input::studentCode(entry["code"].toString());
        QJsonObject before = findStudent(rows, code);
        QJsonArray marks = entry["attendance"].toArray();
        check(!seen.contains(code) && marks.size() == lessonCount, "Проверьте список студентов и занятий.");
        seen.insert(code);
        for (QJsonValue mark : marks)
        {
            check(mark == "" || mark == "present" || mark == "absent" || mark == "excused",
                  "Неизвестная отметка посещения.");
        }
        if (marks == before["attendance"].toArray())
        {
            continue;
        }
        check(!db.one("attendance", {id, code, jsonText(marks)}).isEmpty(),
              "Сначала отмените подтверждение итога.");
        edits.append(QJsonObject{{"code", code}, {"before", before["attendance"]}, {"after", marks}});
    }

    return edits;
}

void saveFinal(Transaction& db, const QString& id, const QJsonObject& row, bool hasPlan, bool exam,
               bool confirm)
{
    QString code = row["code"].toString();
    check(hasPlan && row["final"].isNull() == confirm, "Проверьте план и состояние итоговой оценки.");
    if (confirm && row.contains("finalBlock"))
    {
        throw std::invalid_argument(row["finalBlock"].toString().toStdString());
    }
    QJsonValue result = row.value("calculated");
    QString value;
    if (confirm)
    {
        if (result.isBool())
        {
            value = result.toBool() ? "true" : "false";
        }
        else
        {
            value = QString::number(result.toInt());
        }
    }
    const QString queryName = exam ? "final" : "credit";
    allowed(!db.one(queryName, {id, code, value}).isEmpty());
}

QJsonObject addLesson(Transaction& db, const QString& id, const QJsonArray& lessons, const QJsonObject& request)
{
    QDate date = QDate::fromString(request["date"].toString(), Qt::ISODate);
    check(
        date.isValid() && date.toString(Qt::ISODate) == request["date"].toString() &&
            date <= QDate::currentDate() && lessons.size() < 300,
        "Для учёта посещаемости укажите дату уже проведённого занятия. В журнале допускается до 300 занятий.");
    QString type = request["type"].toString();
    check(Input::lessonTypes().contains(type), "Выберите вид занятия из списка.");
    QJsonObject lesson{{"date", request["date"]}, {"type", type},
                       {"topic", Input::topic(request["topic"].toString())}};
    check(!lessons.contains(lesson), "Такое занятие уже есть.");
    db.query("lesson", {id, jsonText(lesson)});
    return lesson;
}

bool changeResult(Transaction& db, const QJsonObject& course, const QJsonArray& rows,
                  const QString& operation, const QJsonObject& request, QJsonObject& detail)
{
    QString id = QString::number(course["id"].toInt());
    QJsonArray works = course["plan"].toObject()["works"].toArray();
    QString code = Input::studentCode(request["code"].toString());
    QJsonObject row = findStudent(rows, code);
    detail["code"] = code;
    if (operation == "saveScores")
    {
        check(row["final"].isNull(), "Сначала отмените подтверждение итога.");
        QJsonArray scores = checkedScores(request["scores"].toArray(), works);
        if (scores == row["scores"].toArray())
        {
            return false;
        }
        check(!db.one("scores", {id, code, jsonText(scores)}).isEmpty(),
              "Сначала отмените подтверждение итога.");
        detail["before"] = row["scores"];
        detail["after"] = scores;
        return true;
    }

    bool confirm = operation == "finalize";
    saveFinal(db, id, row, !works.isEmpty(), course["control"] == "exam", confirm);
    detail["before"] = row["final"];
    if (confirm)
    {
        detail["after"] = row["calculated"];
    }
    return true;
}
}

QJsonObject courseList(Transaction& db)
{
    QJsonArray result;
    for (const QString& item : db.query("courses", {"0"}))
    {
        QJsonObject course = readObject(item);
        QJsonArray rows = roster(db, course);
        int risk = 0, count = 0, unconfirmed = 0;
        double total = 0;
        for (QJsonValue item : rows)
        {
            QJsonObject row = item.toObject();
            if (row["active"].toBool() && row["final"].isNull())
            {
                ++unconfirmed;
            }
            if (row["forecast"].isDouble())
            {
                total += row["forecast"].toDouble();
                ++count;
            }
            if (row["risk"] != "низкий" && row["risk"] != "нет данных")
            {
                ++risk;
            }
        }
        course.remove("lessons");
        course.remove("plan");
        course["count"] = int(rows.size());
        course["risk"] = risk;
        course["unconfirmed"] = unconfirmed;
        course["average"] = QJsonValue::Null;
        if (count > 0)
        {
            course["average"] = total / count;
        }
        result.append(course);
    }
    return db.commit({{"rows", result}});
}

QJsonObject journalRequest(Transaction& db, const QString& role, const QString& operation,
                           const QJsonObject& request)
{
    QString id = QString::number(request["course"].toInt());
    allowed(id != "0");
    bool readOnly = operation == "journal" || operation == "export";
    if (!readOnly)
    {
        allowed(role == "teacher");
        requireRevision(db, id, request);
    }
    QJsonObject course = readObject(db.one("courses", {id}));
    allowed(!course.empty());
    if (operation == "export")
    {
        QString kind = request["kind"].toString();
        allowed(kind == "students" || (role == "teacher" && (kind == "works" || kind == "risk")));
        check(course["revision"] == request["revision"], "Перед выгрузкой обновите журнал.");
        db.audit(operation, {{"course", id}, {"kind", kind}});
        return db.commit();
    }
    QJsonArray rows = roster(db, course);
    if (readOnly)
    {
        course["asOf"] = QDate::currentDate().toString(Qt::ISODate);
        if (role == "teacher")
        {
            course["planLocked"] = !db.one("planUsed", {id}).isEmpty();
        }
        course["rows"] = rows;
        return db.commit(course);
    }
    QJsonObject plan = course["plan"].toObject();
    QJsonArray lessons = course["lessons"].toArray();
    QJsonObject detail{{"course", id}};
    if (operation == "savePlan")
    {
        QJsonObject next = checkedPlan(request["plan"].toObject(), course["control"] == "exam");
        check(db.one("planUsed", {id}).isEmpty(), "После выставления результатов состав работ зафиксирован.");
        if (next == plan)
        {
            return db.commit({{"ok", true}, {"revision", course.value("revision")}});
        }
        db.query("savePlan", {id, jsonText(next)});
        detail["before"] = plan;
        detail["after"] = next;
    }
    else if (operation == "addLesson")
    {
        detail["lesson"] = addLesson(db, id, lessons, request);
    }
    else if (operation == "saveAttendance" || operation == "saveAttendanceBatch")
    {
        QJsonArray changes = request["rows"].toArray();
        if (operation == "saveAttendance")
        {
            changes = QJsonArray{request};
        }
        QJsonArray edits = saveAttendance(db, id, rows, changes, lessons.size());
        if (edits.isEmpty())
        {
            return db.commit({{"ok", true}, {"revision", course.value("revision")}});
        }
        detail["changes"] = edits;
    }
    else if (operation == "saveScores" || operation == "finalize" || operation == "unfinalize")
    {
        if (!changeResult(db, course, rows, operation, request, detail))
        {
            return db.commit({{"ok", true}, {"revision", course.value("revision")}});
        }
    }
    else
    {
        allowed(false);
    }
    db.audit(operation, detail);
    return db.commit({{"ok", true}, {"revision", db.one("bump", {id}).toInt()}});
}
