#include "academic.h"
#include "report_export.h"
#include <algorithm>
#include <stdexcept>

using namespace Journal;

namespace
{
struct Option
{
    QString code;
    QString title;
    QString symbol = {};
};

const QList<Option> workStates{
    {"pending", "Не оценена"},
    {"submitted", "На проверке"},
    {"graded", "Оценена"},
    {"revision", "Доработка"}
};

const QList<Option> attendanceMarks{
    {"", "Нет отметки", "—"},
    {"present", "Присутствовал", "+"},
    {"absent", "Отсутствовал", "Н"},
    {"excused", "Уважительная причина", "У"}
};

QComboBox* optionBox(const QList<Option>& options, const QString& code)
{
    QComboBox* box = new QComboBox;
    for (const Option& option : options)
    {
        box->addItem(option.title, option.code);
    }
    box->setCurrentIndex(box->findData(code));
    return box;
}

QString cellText(const QList<Option>& options, const QString& code)
{
    for (const Option& option : options)
    {
        if (option.code == code)
        {
            return option.symbol.isEmpty() ? option.title : option.symbol;
        }
    }
    return "—";
}

QString coverageName(double percent)
{
    if (percent <= 0)
    {
        return "нет данных";
    }
    if (percent < 25)
    {
        return "низкая";
    }
    if (percent < 60)
    {
        return "средняя";
    }
    return "высокая";
}
}

bool Academic::attempt(const std::function<void()>& handler)
{
    try
    {
        handler();
        return true;
    }
    catch (const std::exception& e)
    {
        QMessageBox::warning(this, "Журнал", QString::fromUtf8(e.what()));
        return false;
    }
}

QPushButton* Academic::action(QLayout* bar, const QString& title, std::function<void()> handler)
{
    QPushButton* button = new QPushButton(title);
    bar->addWidget(button);
    connect(button, &QPushButton::clicked, this, [this, handler] { attempt(handler); });
    return button;
}

QVBoxLayout* Academic::page(QString name)
{
    QWidget* tab = new QWidget;
    pages->addTab(tab, name);
    return new QVBoxLayout(tab);
}

QJsonObject Academic::request(QJsonObject args)
{
    args["course"] = course.value("id");
    args["revision"] = course.value("revision");
    return args;
}

void Academic::updateData(QString operation, QJsonObject args)
{
    api.call(operation, request(args));
    reload();
}

void Academic::refresh()
{
    int selected = course.value("id").toInt();
    pages->hide();
    summary->clear();
    pages->setEnabled(false);
    selector->clear();
    QJsonArray list = api.call("courses")["rows"].toArray();
    int index = 0;
    for (QJsonValue value : list)
    {
        QJsonObject c = value.toObject();
        QString title = QString("%1  ·  %2  ·  %3  ·  %4 семестр")
                            .arg(c["subject"].toString(), c["group"].toString(), printable(c["year"]),
                                 printable(c["term"]));
        if (c["closed"].toBool())
        {
            title += "  ·  архив";
        }
        title += c["control"] == "exam" ? "  ·  экзамен" : "  ·  зачёт";
        if (c["id"].toInt() == selected)
        {
            index = selector->count();
        }
        selector->addItem(title, QVariant::fromValue(c));
    }
    selector->setCurrentIndex(index);
    reload();
}

void Academic::openCourse()
{
    attempt([this] { reload(); });
}

void Academic::reload()
{
    pages->hide();
    pages->setEnabled(false);
    summary->setText("Выберите дисциплину или обновите список.");
    int courseId = selector->currentData().toJsonObject()["id"].toInt();
    course = {};
    if (courseId == 0)
    {
        summary->setText("Пока нет назначенных дисциплин. Обратитесь к администратору.");
        return;
    }
    course = api.call("journal", {{"course", courseId}});
    asOf = QDate::fromString(course.value("asOf").toString(), Qt::ISODate);
    if (!asOf.isValid())
    {
        asOf = QDate::currentDate();
    }
    plan = course.value("plan").toObject();
    lessons = course.value("lessons").toArray();
    tasks = readWorks(plan["works"].toArray());
    total = 0;
    for (const Work& work : tasks)
    {
        total += work.maximum;
    }

    bool canSimulate = false;
    rows.clear();
    for (QJsonValue value : course.value("rows").toArray())
    {
        QJsonObject row = value.toObject();
        rows.push_back({row["name"].toString(), row["code"].toString(), row});
        if (editable(row))
        {
            canSimulate = true;
        }
    }
    modelButton->setEnabled(canSimulate);
    fillPlan();
    fillRows();
    fillWorks();
    filter();
    pages->setEnabled(true);
    pages->show();
}

bool Academic::exam() const
{
    return course.value("control").toString() == "exam";
}

bool Academic::archived(const QJsonObject& row) const
{
    return course.value("closed").toBool() || !row["active"].toBool(true);
}

bool Academic::editable(const QJsonObject& row) const
{
    return !archived(row) && row["final"].isNull();
}

QString Academic::academicYear() const
{
    int year = course.value("year").toInt();
    return QString("%1/%2").arg(year).arg(year + 1);
}

QString Academic::forecastText(QJsonValue value) const
{
    if (!value.isDouble() || value.toDouble() == value.toInt())
    {
        return printable(value);
    }
    return decimal(value.toDouble(), threshold(total, plan["pass"].toInt()) + 0.1 * total);
}

void Academic::ensureCurrent()
{
    try
    {
        if (api.call("journal", {{"course", course.value("id")}}) == course)
        {
            return;
        }
    }
    catch (...)
    {
        summary->clear();
        pages->hide();
        pages->setEnabled(false);
        throw;
    }
    reload();
    throw std::runtime_error("Данные изменились. Журнал обновлён. Повторите действие.");
}

QString Academic::grade(QJsonValue value) const
{
    if (exam())
    {
        return value.isDouble() ? printable(value) : QString("—");
    }
    if (!value.isBool())
    {
        return "—";
    }
    return value.toBool() ? "Зачтено" : "Не зачтено";
}

void Academic::prepareColumns()
{
    QStringList base{"Студент", "Зачётная книжка"};
    QStringList columns = base, dates = base;
    for (const Work& work : tasks)
    {
        columns << work.name + "\nиз " + QString::number(work.maximum);
    }
    for (QJsonValue value : lessons)
    {
        dates << dateText(value.toObject()["date"].toString()) + " · " +
                     value.toObject()["type"].toString() + "\n" + value.toObject()["topic"].toString();
    }
    head(journal, columns + QStringList{"Баллы", "Прогноз", "Итог"});
    head(presence, dates + QStringList{"Посещаемость, %"});
    head(analysis, base + QStringList{"Риск", "Причина", "Оценено, %", "Доля оценённых баллов", "Динамика",
                                      "Предел в срок", exam() ? "Прогноз оценки" : "Прогноз зачёта",
                                      exam() ? "До оценки 3, баллов" : "До зачёта, баллов",
                                      "Обязательных без оценки"});
    head(students, base + QStringList{"Группа", "Дисциплина", "Баллы", "Максимум", "Прогноз",
                                      "Предел в срок", "Посещаемость, %", "Риск", "Причина",
                                      exam() ? "Экзамен" : "Зачёт", "Учебный год", "Семестр"});
}

void Academic::fillRows()
{
    prepareColumns();
    int danger = 0, assessed = 0, graded = 0, marked = 0;
    double sum = 0, attendanceSum = 0, gradeSum = 0;
    QStringList deadlines;
    for (const Student& entry : rows)
    {
        const QJsonObject& row = entry.record;
        bool history = archived(row);
        bool open = editable(row);
        QString forecast = history ? QString("—") : forecastText(row["forecast"]);
        QString ceiling = history ? QString("—") : printable(row["ceiling"]);
        QString risk = history && row["final"].isNull() ? QString("—") : printable(row["risk"]);
        QString reason = printable(row["reason"]);
        if (history)
        {
            reason = row["final"].isNull() ? "Архив" : "Архив. Результат подтверждён";
        }
        QStringList who{entry.name, entry.code};
        QStringList values = who, visits = who;
        QJsonArray scores = row["scores"].toArray();
        for (int i = 0; i < int(tasks.size()); ++i)
        {
            QJsonObject score = scores.at(i).toObject();
            QString status = score["state"].toString();
            const Work& task = tasks[i];
            if (!teacher && open && task.due.isValid() && status != "graded" && status != "submitted")
            {
                deadlines << task.due.toString(Qt::ISODate) + " " + task.name;
            }
            if (status == "graded")
            {
                values << printable(score["points"]);
            }
            else if (open && overdue(task.due, status, asOf))
            {
                values << "Просрочена";
            }
            else
            {
                values << cellText(workStates, status);
            }
        }
        for (QJsonValue mark : row["attendance"].toArray())
        {
            visits << cellText(attendanceMarks, mark.toString());
        }
        values << printable(row["earned"]) << forecast << grade(row["final"]);
        int position = appendRow(journal, values);
        journal->item(position, 1)->setData(Qt::UserRole, position);
        appendRow(presence, visits + QStringList{printable(row["percent"])});
        QString missing = "—";
        if (open && total > 0)
        {
            int gap = threshold(total, plan["pass"].toInt()) - row["earned"].toInt();
            missing = QString::number(std::max(0, gap));
        }
        appendRow(analysis,
                  who + QStringList{risk, reason, printable(row["coverage"]),
                                    coverageName(row["coverage"].toDouble()), printable(row["trend"]),
                                    ceiling, grade(history ? row["final"] : row["grade"]), missing,
                                    printable(row["required"])});
        appendRow(students,
                  who + QStringList{course.value("group").toString(), course.value("subject").toString(),
                                    printable(row["earned"]), QString::number(total), forecast, ceiling,
                                    printable(row["percent"]), risk, reason, grade(row["final"]),
                                    academicYear(), printable(course.value("term"))});
        danger += !history && atRisk(row);
        if (row["percent"].isDouble())
        {
            attendanceSum += row["percent"].toDouble();
            ++marked;
        }
        if (row["final"].isDouble())
        {
            gradeSum += row["final"].toDouble();
            ++graded;
        }
        if (!history && row["forecast"].isDouble())
        {
            sum += row["forecast"].toDouble();
            ++assessed;
        }
    }
    QString text = exam() ? "Экзамен" : "Зачёт";
    if (course.value("closed").toBool() || (!teacher && !rows.empty() && archived(rows.front().record)))
    {
        text.prepend("Архив   ·   ");
    }
    text += "   ·   Преподаватель " + printable(course.value("teacherName"));
    if (teacher && rows.empty())
    {
        text += "   ·   Журнал пуст. В группе пока нет студентов.";
    }
    else if (teacher)
    {
        text += QString("   ·   В группе риска %1 из %2   ·   Средний прогноз %3")
                    .arg(danger)
                    .arg(int(rows.size()))
                    .arg(assessed ? decimal(sum / assessed) : "—");
    }
    if (teacher && exam() && graded)
    {
        text += "   ·   Средняя оценка " + decimal(gradeSum / graded);
    }
    if (teacher && marked)
    {
        text += "   ·   Посещаемость " + decimal(attendanceSum / marked) + "%";
    }
    if (!teacher && !deadlines.empty())
    {
        deadlines.sort();
        QStringList upcoming;
        for (const QString& item : deadlines.mid(0, 3))
        {
            upcoming << item.mid(11) + " — " + dateText(item.left(10));
        }
        text += "\nСроки сдачи: " + upcoming.join("  ·  ");
    }
    if (!total)
    {
        text += "   ·   Нет плана дисциплины";
    }
    summary->setText(text);
    journal->setSortingEnabled(true);
    journal->sortItems(0, Qt::AscendingOrder);
}

const Student& Academic::studentAt(int row) const
{
    require(row >= 0 && row < journal->rowCount(), "Выберите студента в журнале.");
    QTableWidgetItem* item = journal->item(row, 1);
    require(item && item->data(Qt::UserRole).isValid(), "Обновите журнал.");
    int position = item->data(Qt::UserRole).toInt();
    require(position >= 0 && position < int(rows.size()) && rows[position].code == item->text(),
            "Обновите журнал.");
    return rows[position];
}

QJsonObject Academic::selectedStudent(int row) const
{
    const Student& person = studentAt(row);
    require(!journal->isRowHidden(row), "Выберите студента в журнале.");
    return person.record;
}

void Academic::filter()
{
    QString term = search->text().trimmed();
    for (int i = 0; i < journal->rowCount(); ++i)
    {
        const Student& person = studentAt(i);
        bool matches = (person.name + " " + person.code).contains(term, Qt::CaseInsensitive);
        bool excluded = riskOnly->isChecked() && !atRisk(person.record);
        journal->setRowHidden(i, excluded || !matches);
    }
}

void Academic::showEditor(QDialog& dialog, const std::function<void()>& save)
{
    QDialogButtonBox* buttons = new QDialogButtonBox;
    buttons->addButton("Сохранить", QDialogButtonBox::AcceptRole);
    buttons->addButton("Отмена", QDialogButtonBox::RejectRole);
    dialog.layout()->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [this, &dialog, save]
    {
        if (attempt(save))
        {
            dialog.accept();
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

void Academic::onScoreClicked(int row, int column)
{
    attempt([&] { enterScore(row, column); });
}

void Academic::onAttendanceClicked(int, int column)
{
    attempt([&] { mark(column - 2); });
}

void Academic::enterScore(int row, int column)
{
    int i = column - 2;
    require(i >= 0 && i < int(tasks.size()), "Выберите ячейку с результатом работы.");
    QJsonObject studentRow = selectedStudent(row);
    const Work& work = tasks[i];
    QJsonArray scores = studentRow["scores"].toArray();
    QJsonObject score = scores.at(i).toObject();
    QDialog dialog(this);
    dialog.setWindowTitle(studentName(studentRow));
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QString title = work.name + "   ·   Максимум " + QString::number(work.maximum);
    if (work.minimum > 0)
    {
        title += "   ·   Минимум " + QString::number(work.minimum);
    }
    layout->addWidget(label(title));
    QComboBox* state = optionBox(workStates, score["state"].toString());
    QSpinBox* points = number(0, work.maximum, score["points"].toInt());
    auto updatePoints = [state, points] { points->setEnabled(state->currentData().toString() == "graded"); };
    connect(state, &QComboBox::currentIndexChanged, points, updatePoints);
    updatePoints();
    layout->addWidget(state);
    layout->addWidget(points);

    showEditor(dialog, [=]
    {
        QString code = state->currentData().toString();
        require(!code.isEmpty(), "Выберите состояние работы.");
        QJsonArray updated = scores;
        QJsonValue value = QJsonValue::Null;
        if (code == "graded")
        {
            value = points->value();
        }
        updated[i] = QJsonObject{{"state", code}, {"points", value}};
        updateData("saveScores", {{"code", studentRow["code"]}, {"scores", updated}});
    });
}

void Academic::confirm()
{
    ensureCurrent();
    QJsonObject row = selectedStudent(journal->currentRow());
    if (row.contains("finalBlock"))
    {
        throw std::runtime_error(row["finalBlock"].toString().toStdString());
    }
    bool undo = !row["final"].isNull();
    QString result = grade(row["calculated"]);
    QString message =
        studentName(row) + " — " +
        (undo ? QString("отменить подтверждение итога?") : "подтвердить результат «" + result + "»?");
    if (!undo && row.contains("minimumWarning"))
    {
        message += "\n" + row["minimumWarning"].toString();
    }
    if (QMessageBox::question(this, "Итог", message) == QMessageBox::Yes)
    {
        updateData(undo ? "unfinalize" : "finalize", {{"code", row["code"]}});
    }
}

void Academic::addLesson()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Новое занятие");
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QFormLayout* form = new QFormLayout;
    layout->addLayout(form);
    QDateEdit* date = new QDateEdit(asOf);
    date->setCalendarPopup(true);
    date->setMaximumDate(asOf);
    QComboBox* type = choice({"Лекция", "Практика", "Лабораторная", "Консультация", "Другое"});
    QLineEdit* topic = new QLineEdit;
    topic->setMaxLength(128);
    form->addRow("Дата", date);
    form->addRow("Вид", type);
    form->addRow("Тема", topic);

    showEditor(dialog, [=]
    {
        updateData("addLesson", {{"date", date->date().toString(Qt::ISODate)},
                                 {"type", type->currentText()},
                                 {"topic", topic->text().trimmed()}});
    });
}

void Academic::mark(int index)
{
    require(index >= 0 && index < lessons.size(), "Добавьте занятие или выберите его столбец.");
    require(!rows.empty(), "В группе пока нет студентов.");
    QJsonObject lesson = lessons.at(index).toObject();
    QDialog dialog(this);
    dialog.setWindowTitle(dateText(lesson["date"].toString()) + " · " + lesson["topic"].toString());
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QTableWidget* table = grid();
    head(table, {"Студент", "Отметка"});
    table->setMinimumSize(550, 360);
    table->verticalHeader()->setDefaultSectionSize(46);
    layout->addWidget(table);
    QList<QComboBox*> boxes;
    for (const Student& entry : rows)
    {
        const QJsonObject& studentRow = entry.record;
        QString mark = studentRow["attendance"].toArray().at(index).toString();
        QComboBox* box = optionBox(attendanceMarks, mark);
        box->setEnabled(editable(studentRow));
        int pos = appendRow(table, {studentName(studentRow)});
        table->setCellWidget(pos, 1, box);
        boxes.append(box);
    }
    action(layout, "Отметить всех присутствующими", [boxes]
    {
        for (QComboBox* box : boxes)
        {
            if (box->isEnabled())
            {
                box->setCurrentIndex(box->findData("present"));
            }
        }
    });

    showEditor(dialog, [=]
    {
        QJsonArray all;
        for (int i = 0; i < int(rows.size()); ++i)
        {
            if (!boxes.at(i)->isEnabled())
            {
                continue;
            }
            const QJsonObject& row = rows.at(i).record;
            QJsonArray visits = row["attendance"].toArray();
            require(boxes.at(i)->currentData().isValid(), "Выберите отметку посещаемости.");
            visits[index] = boxes.at(i)->currentData().toString();
            all.append(QJsonObject{{"code", row["code"]}, {"attendance", visits}});
        }
        require(!all.isEmpty(), "В журнале нет строк, доступных для изменения.");
        updateData("saveAttendanceBatch", {{"rows", all}});
    });
}

Academic::Academic(Client& client, bool editAllowed) : api(client), teacher(editAllowed)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    QHBoxLayout* bar = new QHBoxLayout;
    selector->setObjectName("courses");
    journal->setObjectName("journal");
    planTable->setObjectName("workPlan");
    presence->setObjectName("attendance");
    analysis->setObjectName("analysis");
    students->setObjectName("studentsReport");
    works->setObjectName("worksReport");
    bar->addWidget(selector, 1);
    auto refreshList = [this] { refresh(); };
    action(bar, "Обновить", refreshList);
    layout->addLayout(bar);
    layout->addWidget(summary);
    layout->addWidget(pages);
    QVBoxLayout* journalPage = page(teacher ? "Журнал" : "Мои результаты");
    QHBoxLayout* tools = new QHBoxLayout;
    journalPage->addLayout(tools);
    if (teacher)
    {
        search->setPlaceholderText("ФИО или зачётная книжка");
        tools->addWidget(search);
        tools->addWidget(riskOnly);
        connect(search, &QLineEdit::textChanged, this, &Academic::filter);
        connect(riskOnly, &QCheckBox::toggled, this, &Academic::filter);
        action(tools, "Подтвердить / отменить итог", [this] { confirm(); });
        connect(journal, &QTableWidget::cellDoubleClicked, this, &Academic::onScoreClicked);
        journalPage->addWidget(
            label("Чтобы выставить баллы или поменять статус, дважды нажмите ячейку работы."));
    }
    modelButton = action(tools, "Моделирование", [this] { simulate(); });
    journalPage->addWidget(journal);
    QVBoxLayout* planPage = page("План дисциплины");
    planPage->addWidget(scale);
    planPage->addWidget(planTable);
    if (teacher)
    {
        action(planPage, "Изменить план", [this] { editPlan(); });
    }
    QVBoxLayout* attendancePage = page("Посещаемость");
    attendancePage->addWidget(
        label("+ присутствовал     Н пропуск     У уважительная причина     — нет отметки"));
    attendancePage->addWidget(presence);
    if (teacher)
    {
        QHBoxLayout* controls = new QHBoxLayout;
        attendancePage->addLayout(controls);
        action(controls, "Добавить занятие", [this] { addLesson(); });
        action(controls, "Отметить выбранное занятие", [this] {
            mark(presence->currentColumn() >= 2 ? presence->currentColumn() - 2
                                                : int(lessons.size()) - 1);
        });
        connect(presence, &QTableWidget::cellDoubleClicked, this, &Academic::onAttendanceClicked);
    }
    QVBoxLayout* analysisPage = page("Аналитика");
    analysisPage->addWidget(label(
        "Доля оценённых баллов: 0% — нет данных, до 25% — низкая, от 25% до 60% — средняя, от 60% — высокая."));
    analysisPage->addWidget(analysis);
    if (teacher)
    {
        QHBoxLayout* controls = new QHBoxLayout;
        analysisPage->addLayout(controls);
        action(controls, "Сохранить файл риска", [this] { riskFile(false); });
        action(controls, "Открыть файл риска", [this] { riskFile(true); });
    }
    QVBoxLayout* reportPage = page("Отчёты");
    reports->addTab(students, teacher ? "Студенты" : "Мой отчёт");
    if (teacher)
    {
        reports->addTab(works, "Работы");
    }
    else
    {
        works->setParent(reports);
    }
    reportPage->addWidget(reports);
    QHBoxLayout* options = new QHBoxLayout;
    reportPage->addLayout(options);
    options->addWidget(label("Сохраните файл в предложенной папке. Обычный TSV не зашифрован."), 1);
    action(options, "Выгрузить TSV", [this] { save(false); });
    action(options, "ZIP с паролем", [this] { save(true); });
    connect(selector, &QComboBox::activated, this, &Academic::openCourse);
    if (!teacher)
    {
        search->setParent(this);
        riskOnly->setParent(this);
        search->hide();
        riskOnly->hide();
        works->hide();
    }
    if (!QDir("/exports").exists())
    {
        qputenv("GF_PRIVATE_EXPORTS", "1");
    }
    QDir().mkpath(exportDirectory());
    attempt(refreshList);
}

QWidget* academic(Client& api, const QString& role)
{
    return new Academic(api, role == "teacher");
}
