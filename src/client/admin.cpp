#include "client.h"

#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QMap>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <functional>
#include <stdexcept>

namespace
{

void require(bool ok, const QString& message)
{
    if (!ok)
    {
        throw std::invalid_argument(message.toStdString());
    }
}

QString field(const QJsonObject& row, const QString& key)
{
    const QJsonValue value = row.value(key);
    return value.isNull() || value.isUndefined() ? QString() : value.toVariant().toString();
}

QString localTime(const QJsonObject& row, const QString& key)
{
    const QDateTime t = QDateTime::fromString(field(row, key), Qt::ISODate);
    return t.isValid() ? t.toLocalTime().toString("dd.MM.yyyy HH:mm:ss") : "—";
}

QString description(const QString& key)
{
    static const QMap<QString, QString> names{{"setup", "Первичная настройка"},
                                              {"login", "Вход"},
                                              {"logout", "Выход"},
                                              {"changePassword", "Смена пароля"},
                                              {"unlock", "Разблокировка входа"},
                                              {"setEnabled", "Изменение доступа"},
                                              {"resetPassword", "Сброс пароля"},
                                              {"addSubject", "Добавление дисциплины"},
                                              {"addGroup", "Добавление группы"},
                                              {"archive", "Архивация группы"},
                                              {"assign", "Смена преподавателя"},
                                              {"addCourse", "Назначение дисциплины"},
                                              {"closeCourse", "Завершение курса"},
                                              {"savePlan", "Изменение плана"},
                                              {"addLesson", "Новое занятие"},
                                              {"saveAttendance", "Посещаемость"},
                                              {"saveAttendanceBatch", "Посещаемость группы"},
                                              {"saveScores", "Выставление баллов"},
                                              {"finalize", "Утверждение итога"},
                                              {"unfinalize", "Отмена утверждения"},
                                              {"export", "Выгрузка отчёта"},
                                              {"teacher", "Преподаватель"},
                                              {"student", "Студент"},
                                              {"students", "Студенты"},
                                              {"works", "Работы"},
                                              {"risk", "Группа риска"},
                                              {"pending", "—"},
                                              {"revision", "доработка"},
                                              {"submitted", "на проверке"},
                                              {"present", "+"},
                                              {"absent", "Н"},
                                              {"excused", "У"},
                                              {"", "—"}};
    return names.value(key, key);
}

QString marks(const QJsonValue& value)
{
    if (value.isBool())
    {
        return value.toBool() ? "Зачтено" : "Не зачтено";
    }
    if (value.isDouble())
    {
        return QString::number(value.toInt());
    }
    if (value.isObject())
    {
        const QJsonObject plan = value.toObject();
        if (!plan.contains("good"))
        {
            return QString("%1 работ, порог зачёта %2 %")
                .arg(plan.value("works").toArray().size())
                .arg(field(plan, "pass"));
        }
        return QString("%1 работ, пороги %2 / %3 / %4 %")
            .arg(plan.value("works").toArray().size())
            .arg(field(plan, "pass"), field(plan, "good"), field(plan, "excellent"));
    }
    QStringList result;
    for (QJsonValue item : value.toArray())
    {
        if (item.isString())
        {
            result << description(item.toString());
        }
        else
        {
            const QJsonObject row = item.toObject();
            result << (row.value("points").isDouble() ? field(row, "points")
                                                      : description(field(row, "state")));
        }
    }
    return result.empty() ? "—" : result.join(" / ");
}

QString changes(const QJsonObject& data)
{
    return marks(data.value("before")) + " → " + marks(data.value("after"));
}

void prepare(QTableWidget* table, const QStringList& headers)
{
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setSelectionBehavior(QTableWidget::SelectRows);
    table->setSelectionMode(QTableWidget::SingleSelection);
    table->setEditTriggers(QTableWidget::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setMaximumSectionSize(430);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setHorizontalScrollMode(QTableWidget::ScrollPerPixel);
}

void append(QTableWidget* table, const QStringList& cells)
{
    const int row = table->rowCount();
    table->insertRow(row);
    for (int i = 0; i < cells.size(); ++i)
    {
        QTableWidgetItem* item = new QTableWidgetItem(cells.at(i));
        item->setToolTip(cells.at(i).toHtmlEscaped());
        table->setItem(row, i, item);
    }
}

struct Form : QDialog
{
    QFormLayout* form = new QFormLayout(this);

    Form(QWidget* owner, const QString& title) : QDialog(owner)
    {
        setWindowTitle(title);
        setMinimumWidth(440);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    }

    QLineEdit* edit(const QString& title, int limit = 120, bool secret = false)
    {
        QLineEdit* line = new QLineEdit;
        line->setMaxLength(limit);
        if (secret)
        {
            line->setEchoMode(QLineEdit::Password);
        }
        form->addRow(title, line);
        return line;
    }

    QComboBox* choice(const QString& title, const QStringList& options)
    {
        require(!options.isEmpty(), "Нет доступных значений для поля «" + title + "»");
        QComboBox* box = new QComboBox;
        box->addItems(options);
        form->addRow(title, box);
        return box;
    }

    QSpinBox* number(const QString& title, int low, int high, int value)
    {
        QSpinBox* box = new QSpinBox;
        box->setRange(low, high);
        box->setValue(value);
        form->addRow(title, box);
        return box;
    }

    void submit(const std::function<void()>& send)
    {
        QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Save)->setText("Сохранить");
        buttons->button(QDialogButtonBox::Cancel)->setText("Отмена");
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [&]
        {
            try
            {
                send();
                accept();
            }
            catch (const std::exception& e)
            {
                QMessageBox::warning(this, "Проверьте данные", QString::fromUtf8(e.what()));
            }
        });
        exec();
    }
};

void accountValid(const QJsonObject& user)
{
    static const QRegularExpression login("^[a-z0-9._-]{3,32}$");
    static const QRegularExpression code("^[a-zA-Z0-9_-]{1,32}$");
    require(login.match(field(user, "login")).hasMatch(),
            "Логин должен содержать от 3 до 32 строчных латинских букв, цифр или знаков . _ -");
    const QString name = field(user, "name").trimmed();
    require(!name.isEmpty() && name.size() <= 120, "Проверьте ФИО");
    const QString pass = field(user, "password");
    require(!pass.trimmed().isEmpty() && pass.size() >= 10 && pass.toUtf8().size() <= 72,
            "Укажите временный пароль от 10 символов, не длиннее 72 байт в UTF-8");
    if (user.value("role") == "student")
    {
        require(code.match(field(user, "code")).hasMatch(), "Проверьте номер зачётной книжки");
        require(!field(user, "group").isEmpty(), "Выберите учебную группу");
    }
}

QStringList splitCsv(const QString& line)
{
    QStringList fields;
    QString cell;
    bool quoted = false, ended = false;
    for (int i = 0; i < line.size(); ++i)
    {
        const QChar c = line.at(i);
        if (quoted)
        {
            if (c != '"')
            {
                cell += c;
            }
            else if (i + 1 < line.size() && line.at(i + 1) == '"')
            {
                cell += c;
                ++i;
            }
            else
            {
                quoted = false;
                ended = true;
            }
        }
        else if (c == ';')
        {
            fields << cell;
            cell.clear();
            ended = false;
        }
        else
        {
            require(!ended, "Лишние символы после кавычек");
            if (c == '"')
            {
                require(cell.isEmpty(), "Проверьте кавычки");
                quoted = true;
            }
            else
            {
                cell += c;
            }
        }
    }
    require(!quoted, "Не закрыты кавычки");
    fields << cell;
    return fields;
}

class Admin final : public QTabWidget
{
    Client& api;
    QJsonObject directory;
    QJsonArray courses;
    QTableWidget *users, *groups, *subjects, *journal, *history, *audit;
    QLineEdit* search = new QLineEdit;
    QComboBox* role = new QComboBox;

    QJsonArray list(const QString& key) const
    {
        return directory.value(key).toArray();
    }

    QStringList options(const QString& key) const
    {
        QStringList result;
        for (const QJsonValue& entry : list(key))
        {
            const QJsonObject row = entry.toObject();
            if (!row.value("archived").toBool())
            {
                result << field(row, "name");
            }
        }
        return result;
    }

    QComboBox* teachers(Form& form)
    {
        QStringList logins;
        for (const QJsonValue& entry : list("users"))
        {
            const QJsonObject row = entry.toObject();
            if (row.value("role") == "teacher" && row.value("enabled").toBool())
            {
                logins << field(row, "login");
            }
        }
        QComboBox* box = form.choice("Преподаватель", logins);
        for (int i = 0; i < box->count(); ++i)
        {
            const QString login = logins.at(i);
            box->setItemData(i, login);
            box->setItemText(i, teacherName(login));
        }
        return box;
    }

    QString teacherName(const QString& login) const
    {
        for (const QJsonValue& entry : list("users"))
        {
            QJsonObject row = entry.toObject();
            if (row.value("login") == login)
            {
                return field(row, "name") + " (" + login + ")";
            }
        }
        return login;
    }

    QJsonObject selected(QTableWidget* table, const QJsonArray& rows) const
    {
        const int row = table->currentRow();
        require(row >= 0 && row < rows.size() && !table->isRowHidden(row), "Выберите строку в таблице");
        return rows.at(row).toObject();
    }

    QJsonObject selectedUser() const
    {
        const QJsonObject user = selected(users, list("users"));
        require(user.value("role") != "admin", "Для своей учётной записи используйте меню смены пароля");
        return user;
    }

    bool confirm(const QString& message)
    {
        QMessageBox box(QMessageBox::Question, "Подтверждение", "", QMessageBox::Yes | QMessageBox::No, this);
        box.setTextFormat(Qt::PlainText);
        box.setText(message);
        box.setDefaultButton(QMessageBox::No);
        return box.exec() == QMessageBox::Yes;
    }

    QTableWidget* page(const QString& name, const QStringList& headers,
                       std::initializer_list<std::pair<QString, std::function<void()>>> actions)
    {
        QWidget* widget = new QWidget;
        QVBoxLayout* layout = new QVBoxLayout(widget);
        QGridLayout* buttons = new QGridLayout;
        layout->addLayout(buttons);
        int i = 0;
        for (const auto& action : actions)
        {
            QPushButton* button = new QPushButton(action.first);
            buttons->addWidget(button, i / 4, i % 4);
            ++i;
            connect(button, &QPushButton::clicked, this, [this, run = action.second]
            {
                try
                {
                    run();
                }
                catch (const std::exception& e)
                {
                    QMessageBox::warning(this, "Операция не выполнена", QString::fromUtf8(e.what()));
                }
                refresh();
            });
        }
        QPushButton* reload = new QPushButton("Обновить");
        buttons->addWidget(reload, i / 4, i % 4);
        connect(reload, &QPushButton::clicked, this, [this] { refresh(); });
        QTableWidget* table = new QTableWidget;
        prepare(table, headers);
        layout->addWidget(table);
        addTab(widget, name);
        return table;
    }

    void filter()
    {
        const QString needle = search->text().trimmed();
        for (int i = 0; i < users->rowCount(); ++i)
        {
            bool found = needle.isEmpty();
            for (int j = 0; j < 5 && !found; ++j)
            {
                found = users->item(i, j)->text().contains(needle, Qt::CaseInsensitive);
            }
            users->setRowHidden(
                i, !found || (role->currentIndex() > 0 && users->item(i, 2)->text() != role->currentText()));
        }
    }

    void refresh()
    {
        try
        {
            const QJsonObject next = api.call("directory");
            courses = api.call("courses").value("rows").toArray();
            directory = next;
        }
        catch (const std::exception& e)
        {
            directory = {};
            courses = {};
            QMessageBox::warning(this, "Не удалось обновить данные", QString::fromUtf8(e.what()));
        }
        for (QTableWidget* table : {users, groups, subjects, journal, history, audit})
        {
            table->setRowCount(0);
        }
        fillDirectory();
        fillCourses();
        fillHistory();
    }

    void fillDirectory()
    {
        QMap<QString, int> counts;
        for (const QJsonValue& entry : list("users"))
        {
            const QJsonObject row = entry.toObject();
            QString roleName = field(row, "role");
            QString label = "Администратор";
            if (roleName == "teacher")
            {
                label = "Преподаватель";
            }
            else if (roleName == "student")
            {
                label = "Студент";
                ++counts[field(row, "group")];
            }
            QString status = "Активна";
            if (!row.value("enabled").toBool())
            {
                status = "Отключена";
            }
            else if (row.value("locked").toBool())
            {
                status = "Вход заблокирован";
            }
            append(users, {field(row, "name"), field(row, "login"), label, field(row, "group"),
                           field(row, "code"), status});
        }
        filter();
        for (const QJsonValue& entry : list("groups"))
        {
            const QJsonObject row = entry.toObject();
            const QString name = field(row, "name");
            append(groups, {name, QString::number(counts.value(name)),
                            row.value("archived").toBool() ? "Архив" : "Активна"});
        }
        for (const QJsonValue& entry : list("subjects"))
        {
            append(subjects, {field(entry.toObject(), "name")});
        }
    }

    void fillCourses()
    {
        for (const QJsonValue& entry : courses)
        {
            const QJsonObject row = entry.toObject();
            const int year = field(row, "year").toInt();
            append(journal,
                   {field(row, "subject"), field(row, "group"), QString("%1/%2").arg(year).arg(year + 1),
                    field(row, "term"), row.value("control") == "exam" ? "Экзамен" : "Зачёт",
                    teacherName(field(row, "teacher")), field(row, "count"),
                    row.value("average").isDouble() ? QString::number(row.value("average").toDouble(), 'f', 1)
                                                    : "—",
                    field(row, "risk"), field(row, "unconfirmed"),
                    row.value("closed").toBool() ? "Завершён" : "Открыт"});
        }
    }

    void fillHistory()
    {
        for (const QJsonValue& entry : list("history"))
        {
            const QJsonObject row = entry.toObject();
            append(history, {field(row, "code"), field(row, "group"), localTime(row, "since"),
                             localTime(row, "until")});
        }
        for (const QJsonValue& entry : list("audit"))
        {
            const QJsonObject row = entry.toObject();
            const QJsonObject data = row.value("detail").toObject();
            QStringList details;
            const QString action = field(row, "action");
            if (data.contains("course"))
            {
                for (QJsonValue item : courses)
                {
                    const QJsonObject course = item.toObject();
                    if (field(course, "id") == field(data, "course"))
                    {
                        details << field(course, "subject") + ", " + field(course, "group") + ", " +
                                       field(course, "year") + ", семестр " + field(course, "term");
                        break;
                    }
                }
            }
            for (const char* key : {"name", "login", "group", "code", "teacher"})
            {
                if (!field(data, key).isEmpty())
                {
                    details << field(data, key);
                }
            }
            for (const char* key : {"role", "kind"})
            {
                if (data.contains(key))
                {
                    details << description(field(data, key));
                }
            }
            if (action == "setEnabled")
            {
                details << (data.value("enabled").toBool() ? "Доступ разрешён" : "Доступ закрыт");
            }
            if (data.contains("before"))
            {
                details << changes(data);
            }
            if (data.contains("lesson"))
            {
                QJsonObject lesson = data.value("lesson").toObject();
                details << field(lesson, "date") << field(lesson, "type") << field(lesson, "topic");
            }
            for (QJsonValue item : data.value("changes").toArray())
            {
                QJsonObject change = item.toObject();
                details << field(change, "code") + " " + changes(change);
            }
            append(audit,
                   {localTime(row, "at"), field(row, "actor"), description(action), details.join(", ")});
        }
    }

    void createUser(bool student)
    {
        Form form(this, student ? "Добавить студента" : "Добавить преподавателя");
        QLineEdit* name = form.edit("ФИО");
        QLineEdit* login = form.edit("Логин", 32);
        QLineEdit* password = form.edit("Временный пароль", 128, true);
        password->setPlaceholderText("От 10 символов");
        QLineEdit* code = student ? form.edit("Зачётная книжка", 32) : nullptr;
        QComboBox* group = student ? form.choice("Группа", options("groups")) : nullptr;
        form.submit([&]
        {
            QJsonObject user{{"login", login->text().trimmed()},
                             {"name", name->text().trimmed()},
                             {"role", student ? "student" : "teacher"},
                             {"password", password->text()}};
            if (student)
            {
                user.insert("code", code->text().trimmed());
                user.insert("group", group->currentText());
            }
            accountValid(user);
            api.call("addUser", user);
        });
    }

    void importStudents()
    {
        Form preview(this, "Импорт студентов");
        preview.resize(780, 480);
        preview.form->addRow(new QLabel(
            "CSV в UTF-8. Заголовок первой строки\nlogin;name;code;group;password\nИспользуйте временные пароли. После импорта удалите файл."));
        QPushButton* choose = new QPushButton("Открыть файл CSV");
        preview.form->addRow(choose);
        QTableWidget* table = new QTableWidget;
        prepare(table, {"Логин", "ФИО", "Зачётная книжка", "Группа"});
        preview.form->addRow(table);
        QLabel* total = new QLabel;
        preview.form->addRow(total);
        QJsonArray rows;
        connect(choose, &QPushButton::clicked, &preview, [&]
        {
            const QString path =
                QFileDialog::getOpenFileName(&preview, "Студенты", "/exports", "CSV (*.csv)");
            if (path.isEmpty())
            {
                return;
            }
            rows = {};
            total->clear();
            table->setRowCount(0);
            int line = 1;
            try
            {
                QFile file(path);
                require(file.open(QIODevice::ReadOnly), "Не удалось открыть файл");
                const QByteArray bytes = file.read(1024 * 1024 + 1);
                require(bytes.size() <= 1024 * 1024 && file.atEnd() && file.error() == QFile::NoError,
                        "Проверьте размер и доступность файла (до 1 МиБ)");
                QString csv = QString::fromUtf8(bytes);
                require(!csv.contains(QChar::ReplacementCharacter) && !csv.contains(QChar::Null),
                        "Сохраните файл в UTF-8");
                if (csv.startsWith(QChar::ByteOrderMark))
                {
                    csv.remove(0, 1);
                }
                const QStringList lines = csv.replace("\r\n", "\n").split('\n');
                require(lines.first().trimmed() == "login;name;code;group;password",
                        "Проверьте заголовок CSV");
                QSet<QString> logins, codes;
                for (const QJsonValue& item : list("users"))
                {
                    logins.insert(field(item.toObject(), "login"));
                    codes.insert(field(item.toObject(), "code"));
                }
                const QStringList activeGroups = options("groups");
                for (line = 2; line <= lines.size(); ++line)
                {
                    const QString& text = lines.at(line - 1);
                    if (text.trimmed().isEmpty())
                    {
                        continue;
                    }
                    const QStringList fields = splitCsv(text);
                    require(fields.size() == 5, "Ожидалось пять полей");
                    const QString login = fields.at(0).trimmed(), name = fields.at(1).trimmed();
                    const QString code = fields.at(2).trimmed(), group = fields.at(3).trimmed();
                    QJsonObject user{{"login", login}, {"name", name},   {"role", "student"},
                                     {"code", code},   {"group", group}, {"password", fields.at(4)}};
                    accountValid(user);
                    require(activeGroups.contains(group), "Нет такой активной группы");
                    require(!logins.contains(login) && !codes.contains(code),
                            "Логин или зачётная книжка уже используются");
                    require(rows.size() < 50, "Разделите список на файлы до 50 студентов");
                    logins.insert(login);
                    codes.insert(code);
                    rows.append(user);
                    append(table, {login, name, code, group});
                }
                total->setText(QString("Студентов для добавления — %1").arg(rows.size()));
            }
            catch (const std::exception& e)
            {
                rows = {};
                table->setRowCount(0);
                QMessageBox::warning(&preview, "Импорт",
                                     QString("Строка %1. %2").arg(line).arg(QString::fromUtf8(e.what())));
            }
        });
        preview.submit([&]
        {
            require(!rows.isEmpty(), "Откройте файл со списком студентов");
            api.call("import", {{"rows", rows}});
        });
    }

    void changeGroup()
    {
        const QJsonObject row = selectedUser();
        require(row.value("role") == "student", "Выберите студента");
        Form form(this, "Перевод в другую группу");
        form.form->addRow("Студент", new QLabel(field(row, "name").toHtmlEscaped()));
        form.form->addRow("Текущая группа", new QLabel(field(row, "group").toHtmlEscaped()));
        QStringList choices = options("groups");
        choices.removeAll(field(row, "group"));
        QComboBox* group = form.choice("Новая группа", choices);
        form.submit([&]
        {
            api.call("move", {{"code", row.value("code")},
                              {"fromGroup", row.value("group")},
                              {"group", group->currentText()}});
        });
    }

    void setPassword()
    {
        const QJsonObject user = selectedUser();
        Form form(this, "Сброс пароля — " + field(user, "login"));
        QLineEdit* password = form.edit("Временный пароль", 128, true);
        QLineEdit* repeat = form.edit("Повторите пароль", 128, true);
        form.submit([&]
        {
            require(password->text() == repeat->text() && password->text().size() >= 10 &&
                        password->text().toUtf8().size() <= 72,
                    "Пароли должны совпадать. Используйте от 10 символов и не более 72 байт в UTF-8.");
            api.call("resetPassword", {{"login", user.value("login")}, {"password", password->text()}});
        });
    }

    void enableUser()
    {
        const QJsonObject row = selectedUser();
        const bool enable = !row.value("enabled").toBool();
        if (confirm(QString(enable ? "Включить учётную запись %1?" : "Отключить учётную запись %1?")
                        .arg(field(row, "login"))))
        {
            api.call("setEnabled", {{"login", row.value("login")}, {"enabled", enable}});
        }
    }

    void createItem(bool group)
    {
        Form form(this, group ? "Добавить группу" : "Добавить дисциплину");
        QLineEdit* name = form.edit("Название");
        form.submit([&]
        {
            require(!name->text().trimmed().isEmpty(), "Заполните название");
            api.call(group ? "addGroup" : "addSubject",
                     {{group ? "group" : "subject", name->text().trimmed()}});
        });
    }

    void addCourse()
    {
        Form form(this, "Назначение дисциплины");
        QComboBox* subject = form.choice("Дисциплина", options("subjects"));
        QComboBox* group = form.choice("Группа", options("groups"));
        QComboBox* teacher = teachers(form);
        const QDate today = QDate::currentDate();
        QSpinBox* year = form.number("Начало учебного года", 2000, 2100, today.year() - (today.month() < 9));
        QSpinBox* term = form.number("Семестр", 1, 12, 1);
        QComboBox* control = form.choice("Форма контроля", {"Экзамен", "Зачёт"});
        control->setPlaceholderText("Выберите форму контроля");
        control->setCurrentIndex(-1);
        control->setObjectName("controlType");
        form.submit([&]
        {
            require(control->currentIndex() >= 0, "Выберите экзамен или зачёт.");
            api.call("addCourse", {{"subject", subject->currentText()},
                                   {"group", group->currentText()},
                                   {"teacher", teacher->currentData().toString()},
                                   {"year", year->value()},
                                   {"term", term->value()},
                                   {"control", control->currentIndex() == 0 ? "exam" : "pass"}});
        });
    }

    void updateCourse(bool close)
    {
        const QJsonObject row = selected(journal, courses);
        require(!row.value("closed").toBool(), "Курс уже завершён");
        QJsonObject args{{"course", row.value("id")}, {"revision", row.value("revision")}};
        if (close)
        {
            if (confirm(
                    QString(
                        "Завершить курс «%1» группы %2 за %3 семестр? Изменение оценок станет недоступно.")
                        .arg(field(row, "subject"), field(row, "group"), field(row, "term"))))
            {
                api.call("closeCourse", args);
            }
            return;
        }
        Form form(this, "Смена преподавателя");
        QComboBox* teacher = teachers(form);
        form.submit([&]
        {
            args.insert("teacher", teacher->currentData().toString());
            require(args.value("teacher") != row.value("teacher"), "Выберите другого преподавателя");
            api.call("assign", args);
        });
    }

    void archiveGroup()
    {

        const QJsonObject row = selected(groups, list("groups"));
        require(!row.value("archived").toBool(), "Группа уже в архиве");
        if (confirm("Переместить группу " + field(row, "name") +
                    " в архив? Все её курсы завершатся. Отменить это действие нельзя."))
        {
            api.call("archive", {{"group", row.value("name")}});
        }
    }

    void showAuditEntry()
    {

        const int index = audit->currentRow();
        require(index >= 0, "Выберите запись журнала");
        QDialog dialog(this);
        dialog.setWindowTitle(audit->item(index, 2)->text());
        dialog.resize(640, 320);
        QVBoxLayout* layout = new QVBoxLayout(&dialog);
        QPlainTextEdit* contents = new QPlainTextEdit;
        contents->setReadOnly(true);
        contents->setPlainText(audit->item(index, 0)->text() + "    " + audit->item(index, 1)->text() +
                               "\n\n" + audit->item(index, 3)->text());
        layout->addWidget(contents);
        dialog.exec();
    }

  public:
    explicit Admin(Client& client) : api(client)
    {
        users = page("Пользователи", {"ФИО", "Логин", "Роль", "Группа", "Зачётная книжка", "Учётная запись"},
                     {{"Добавить студента", [this] { createUser(true); }},
                      {"Добавить преподавателя", [this] { createUser(false); }},
                      {"Импорт CSV", [this] { importStudents(); }},
                      {"Перевести в группу", [this] { changeGroup(); }},
                      {"Сбросить пароль", [this] { setPassword(); }},
                      {"Включить / отключить", [this] { enableUser(); }},
                      {"Разблокировать вход",
                       [this] { api.call("unlock", {{"login", selectedUser().value("login")}}); }}});
        QHBoxLayout* filters = new QHBoxLayout;
        search->setPlaceholderText("Поиск по ФИО, логину, группе или зачётной книжке");
        role->addItems({"Все роли", "Студент", "Преподаватель", "Администратор"});
        filters->addWidget(search);
        filters->addWidget(role);
        static_cast<QVBoxLayout*>(widget(0)->layout())->insertLayout(1, filters);
        connect(search, &QLineEdit::textChanged, this, &Admin::filter);
        connect(role, &QComboBox::currentIndexChanged, this, &Admin::filter);
        groups = page(
            "Группы", {"Группа", "Студентов", "Состояние"},
            {{"Добавить группу", [this] { createItem(true); }}, {"В архив", [this] { archiveGroup(); }}});
        subjects = page("Дисциплины", {"Название дисциплины"},
                        {{"Добавить дисциплину", [this] { createItem(false); }}});
        journal = page("Назначения",
                       {"Дисциплина", "Группа", "Учебный год", "Семестр", "Контроль", "Преподаватель",
                        "Студентов", "Средний прогноз", "В группе риска", "Без итога", "Курс"},
                       {{"Назначить дисциплину", [this] { addCourse(); }},
                        {"Сменить преподавателя", [this] { updateCourse(false); }},
                        {"Завершить курс", [this] { updateCourse(true); }}});
        history = page("Переводы", {"Зачётная книжка", "Группа", "Дата зачисления", "Дата перевода"}, {});
        audit = page("Журнал действий", {"Время", "Пользователь", "Действие", "Подробности"},
                     {{"Просмотреть запись", [this] { showAuditEntry(); }}});
        refresh();
    }
};
}

QWidget* adminPanel(Client& api)
{
    return new Admin(api);
}
