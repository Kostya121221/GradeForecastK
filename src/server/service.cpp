#include "service.h"
#include "analysis.h"
#include "database.h"
#include "journal_service.h"
#include <QRegularExpression>

void allowed(bool ok)
{
    check(ok, "Действие недоступно для этой учётной записи.");
}

namespace
{
QString validLogin(const QJsonObject& request)
{
    QString login = request["login"].toString().trimmed().toLower();
    static const QRegularExpression format("^[a-z0-9._-]{3,32}\\z");
    check(format.match(login).hasMatch(),
          "Логин должен содержать 3–32 латинских буквы, цифры или символы . _ -");
    return login;
}

bool passwordFits(const QString& password)
{
    return !password.contains(QChar(0)) && password.toUtf8().size() <= 72;
}

QString checkedPassword(const QString& password)
{
    check(password.size() >= 10 && !password.trimmed().isEmpty() && passwordFits(password),
          "Укажите пароль от 10 символов, не длиннее 72 байт в UTF-8.");
    return password;
}

bool matches(Transaction& db, const QString& login, const QString& password)
{
    return passwordFits(password) && db.one("verifyPassword", {login, password}) == "t";
}

void enroll(Transaction& db, const QJsonObject& request, bool move)
{
    QString code = field(request, "code", 32), group = field(request, "group");
    static const QRegularExpression format("^[a-zA-Z0-9_-]{1,32}\\z");
    check(format.match(code).hasMatch(), "Проверьте номер зачётной книжки.");
    check(!db.one("activeGroup", {group}).isEmpty(), "Группа не найдена или в архиве.");
    if (move)
    {
        QString from = field(request, "fromGroup");
        check(from != group, "Выберите другую группу.");
        check(!db.one("transfer", {code, group, from}).isEmpty(),
              "Студента нет в исходной группе. Обновите список перед переводом.");
        db.query("leave", {code});
        db.query("depart", {code});
    }
    else
    {
        db.query("student", {code, validLogin(request), group});
    }
    db.query("membership", {code, group});
    db.query("enroll", {code, group});
    db.audit(move ? "Перевод" : "Зачисление", {{"code", code}, {"group", group}});
}

void createUser(Transaction& db, const QJsonObject& request, bool bulk)
{
    QString login = validLogin(request), role = request["role"].toString();
    allowed(role == "student" || (!bulk && role == "teacher"));
    db.query("addUser",
             {login, field(request, "name", 120), checkedPassword(request["password"].toString()), role});
    if (role == "student")
    {
        enroll(db, request, false);
    }
    db.audit("Создание пользователя", {{"login", login}, {"role", role}});
}

void requireFinals(Transaction& db, const QString& id, const QString& group)
{
    QString missing = db.one("unconfirmed", {id, group});
    check(!missing.isEmpty(), "Не удалось проверить итоговые оценки.");
    if (missing != "0")
    {
        QString action = group.isEmpty() ? "Курс не завершён." : "Группа не перенесена в архив.";
        QString message =
            QString("%1 Неподтверждённых итогов: %2. Проверьте столбец «Без итога» в назначениях.")
                .arg(action, missing);
        throw std::invalid_argument(message.toStdString());
    }
}

QJsonObject changeCourse(Transaction& db, const QString& operation, const QJsonObject& request)
{
    QString teacher = request["teacher"].toString();
    if (operation != "closeCourse")
    {
        check(!db.one("teacher", {teacher}).isEmpty(), "Выберите действующего преподавателя.");
    }
    QString id = QString::number(request["course"].toInt());
    QString revokedLogin;
    if (operation == "addCourse")
    {
        QString group = field(request, "group"), control = request["control"].toString();
        int year = request["year"].toInt(), term = request["term"].toInt();
        check(!db.one("activeGroup", {group}).isEmpty() && (control == "pass" || control == "exam") &&
                  year >= 2000 && year <= 2100 && term >= 1 && term <= 12,
              "Проверьте группу, год, семестр и форму контроля.");
        id = db.one(operation, {field(request, "subject"), group, QString::number(year),
                                QString::number(term), control, teacher});
        db.query("enrollAll", {id, group});
    }
    else
    {
        requireRevision(db, id, request);
        if (operation == "assign")
        {
            revokedLogin = db.one(operation, {id, teacher});
        }
        else
        {
            requireFinals(db, id, {});
            db.query(operation, {id});
        }
    }
    db.audit(operation, {{"course", id}, {"teacher", teacher}});
    QJsonObject answer{{"ok", true}, {"id", id.toInt()}};
    if (!revokedLogin.isEmpty())
    {
        answer["revokedLogin"] = revokedLogin;
    }
    return db.commit(answer);
}

QJsonObject admin(Transaction& db, const QString& operation, const QJsonObject& request)
{
    if (operation == "directory")
    {
        return db.commit(readObject(db.one("directory")));
    }
    if (operation == "addUser")
    {
        createUser(db, request, false);
    }
    else if (operation == "import")
    {
        QJsonArray rows = request["rows"].toArray();
        check(!rows.empty() && rows.size() <= 50, "За один раз можно добавить от 1 до 50 студентов.");
        for (QJsonValue row : rows)
        {
            createUser(db, row.toObject(), true);
        }
    }
    else if (operation == "move")
    {
        enroll(db, request, true);
    }
    else if (operation == "setEnabled" || operation == "unlock" || operation == "resetPassword")
    {
        QString target = validLogin(request);
        QJsonObject user = readObject(db.one("account", {target}));
        allowed(!user.empty() && user["role"] != "admin");
        if (operation == "resetPassword")
        {
            db.query("password", {target, checkedPassword(request["password"].toString()), "true"});
        }
        else if (operation == "unlock")
        {
            db.query("unlock", {target});
        }
        else
        {
            check(request["enabled"].isBool(), "Укажите состояние учётной записи.");
            check(user["enabled"] != request["enabled"],
                  "Состояние учётной записи уже изменено. Обновите список.");
            db.query("enabled", {target, request["enabled"].toBool() ? "true" : "false"});
        }
        db.audit(operation, {{"login", target}, {"enabled", request.value("enabled").toBool()}});
    }
    else if (operation == "addGroup" || operation == "archive" || operation == "addSubject")
    {
        QString name = field(request, operation == "addSubject" ? "subject" : "group");
        QString result = db.one(operation, {name});
        if (operation == "archive")
        {
            check(!result.isEmpty(), "Группа уже в архиве или не найдена.");
            requireFinals(db, "0", name);
            db.query("archiveCourses", {name});
        }
        db.audit(operation, {{"name", name}});
    }
    else if (operation == "addCourse" || operation == "assign" || operation == "closeCourse")
    {
        return changeCourse(db, operation, request);
    }
    else
    {
        allowed(false);
    }
    return db.commit();
}
}

QJsonObject Service::call(const QString& operation, const QJsonObject& request)
{
    Transaction db;
    if (operation == "needsSetup")
    {
        return db.commit({{"needsSetup", db.one("needs") == "t"}});
    }
    if (operation == "setup" || operation == "login")
    {
        QString user = validLogin(request);
        QString password = request["password"].toString();
        db.query("actor", {user, ""});
        if (operation == "setup")
        {
            check(db.one("needs") == "t", "Администратор уже создан.");
            db.query("addUser", {user, field(request, "name", 120), checkedPassword(password), "admin"});
        }
        QJsonObject record = readObject(db.one("account", {user}));
        if (!record["enabled"].toBool() || record["locked"].toBool() || !matches(db, user, password))
        {
            if (record["enabled"].toBool() && !record["locked"].toBool())
            {
                db.query("fail", {user});
            }
            db.audit("Отказ во входе", {});
            return db.commit({{"ok", false}});
        }
        db.query("unlock", {user});
        login = user;
        version = record["version"].toString();
        db.audit(operation, {});
        return db.commit(
            {{"ok", true}, {"role", record["role"]}, {"name", record["name"]}, {"reset", record["reset"]}});
    }
    if (operation == "logout")
    {
        db.query("actor", {login, ""});
        db.audit(operation, {});
        return db.commit();
    }
    QJsonObject user = readObject(db.one("account", {login}));
    check(user["enabled"].toBool() && user["version"].toString() == version,
          "Доступ отозван. Войдите заново.");
    QString role = user["role"].toString();
    db.query("actor", {login, role});

    if (operation == "heartbeat")
    {
        return db.commit();
    }
    if (operation == "changePassword")
    {
        QString next = request["password"].toString();
        check(matches(db, login, request["oldPassword"].toString()) && next != request["oldPassword"].toString(),
              "Проверьте текущий пароль и укажите другой новый пароль.");
        QString changed = db.one("password", {login, checkedPassword(next), "false"});
        db.audit(operation, {});
        QJsonObject result = db.commit();
        version = changed;
        return result;
    }
    check(!user["reset"].toBool(), "Перед началом работы смените временный пароль.");
    if (operation == "sessions")
    {
        allowed(role == "admin");
        return db.commit();
    }
    if (operation == "courses")
    {
        return courseList(db);
    }
    if (role == "admin")
    {
        return admin(db, operation, request);
    }
    return journalRequest(db, role, operation, request);
}
