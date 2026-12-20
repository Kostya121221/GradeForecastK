#include "academic.h"
#include "analysis.h"
#include "input.h"
#include <algorithm>
#include <stdexcept>

using namespace Journal;

namespace
{
void addWork(QTableWidget* table, bool exam, const Work& work)
{
    require(table->rowCount() < 30, "Допускается до 30 работ.");
    int i = appendRow(table, {});
    QLineEdit* name = new QLineEdit(work.name);
    name->setMinimumWidth(210);
    name->setPlaceholderText("Лабораторная № 1");
    table->setCellWidget(i, 0, name);
    QStringList options = Input::workTypes();
    if (!exam)
    {
        options.removeAll("Экзамен");
    }
    table->setCellWidget(i, 1, choice(options, work.type));
    QSpinBox* maximum = number(1, 1000, work.maximum);
    table->setCellWidget(i, 2, maximum);
    QLineEdit* due = new QLineEdit(work.due.toString(Qt::ISODate));
    due->setPlaceholderText("Без срока");
    table->setCellWidget(i, 3, due);
    QCheckBox* required = new QCheckBox("Да");
    required->setChecked(work.required);
    table->setCellWidget(i, 4, required);
    QSpinBox* minimum = number(1, work.maximum, std::max(1, work.minimum));
    table->setCellWidget(i, 5, minimum);
    minimum->setEnabled(required->isChecked());
    QObject::connect(required, &QCheckBox::toggled, minimum, &QSpinBox::setEnabled);
    QObject::connect(maximum, &QSpinBox::valueChanged, minimum, &QSpinBox::setMaximum);
}

QJsonObject readWork(QTableWidget* table, int row)
{
    QString name = static_cast<QLineEdit*>(table->cellWidget(row, 0))->text();
    QString type = static_cast<QComboBox*>(table->cellWidget(row, 1))->currentText();
    int maximum = static_cast<QSpinBox*>(table->cellWidget(row, 2))->value();
    QString date = static_cast<QLineEdit*>(table->cellWidget(row, 3))->text();
    bool required = static_cast<QCheckBox*>(table->cellWidget(row, 4))->isChecked();

    name = Input::workName(name);
    require(date.isEmpty() || QDate::fromString(date, Qt::ISODate).toString(Qt::ISODate) == date,
            "Проверьте срок сдачи. Формат даты — ГГГГ-ММ-ДД.");
    QJsonObject work{{"name", name}, {"type", type}, {"max", maximum}, {"due", date}, {"required", required}};
    if (required)
    {
        work["minimum"] = static_cast<QSpinBox*>(table->cellWidget(row, 5))->value();
    }
    return work;
}
}

void Academic::fillPlan()
{
    head(planTable, {"Работа", "Вид", "Максимум", "Срок сдачи", "Обязательная", "Минимум"});
    for (const Work& work : tasks)
    {
        QString due = work.due.isValid() ? work.due.toString("dd.MM.yyyy") : "—";
        QString minimum = work.minimum > 0 ? QString::number(work.minimum) : "—";
        appendRow(planTable, {work.name, work.type, QString::number(work.maximum), due,
                              work.required ? "Да" : "Нет", minimum});
    }
    QString text = QString("Максимум %1 баллов. Порог %2% (%3 балл.).")
                       .arg(total)
                       .arg(plan["pass"].toInt())
                       .arg(threshold(total, plan["pass"].toInt()));
    if (exam())
    {
        text += QString(" На «4» — %1% (%2 балл.), на «5» — %3% (%4 балл.).")
                    .arg(plan["good"].toInt())
                    .arg(threshold(total, plan["good"].toInt()))
                    .arg(plan["excellent"].toInt())
                    .arg(threshold(total, plan["excellent"].toInt()));
    }
    scale->setText(total ? text : "План пока не составлен.");
}

void Academic::editPlan()
{
    ensureCurrent();
    require(!course["planLocked"].toBool(),
            "План уже используется. После внесения результатов менять его нельзя.");
    QDialog dialog(this);
    dialog.setWindowTitle("План дисциплины");
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QFormLayout* form = new QFormLayout;
    QSpinBox* pass = number(1, 100, plan["pass"].toInt(60));
    QSpinBox* good = exam() ? number(1, 100, plan["good"].toInt(70)) : nullptr;
    QSpinBox* best = exam() ? number(1, 100, plan["excellent"].toInt(85)) : nullptr;
    form->addRow(exam() ? "Порог тройки, %" : "Порог зачёта, %", pass);
    if (exam())
    {
        form->addRow("Порог четвёрки, %", good);
        form->addRow("Порог пятёрки, %", best);
    }
    layout->addLayout(form);
    QTableWidget* table = grid();
    head(table, {"Название", "Тип", "Баллы", "Срок (ГГГГ-ММ-ДД)", "Обязательная", "Минимум"});
    table->setMinimumSize(860, 260);
    table->verticalHeader()->setDefaultSectionSize(46);
    layout->addWidget(table);
    layout->addWidget(label("Для обязательной работы задайте минимум от 1 до максимума. "
                            "Если балл ниже, итогом будет двойка или незачёт."));
    for (const Work& work : tasks)
    {
        addWork(table, exam(), work);
    }
    QHBoxLayout* bar = new QHBoxLayout;
    layout->addLayout(bar);
    action(bar, "Добавить работу", [this, table] { addWork(table, exam(), {}); });
    action(bar, "Убрать выбранную", [table]
    {
        require(table->currentRow() >= 0, "Выберите работу в таблице плана.");
        table->removeRow(table->currentRow());
    });
    action(bar, "Заполнить пример", [this, table]
    {
        require(!table->rowCount(), "Для примера нужен пустой план.");
        addWork(table, exam(), {"Лабораторная № 1", "Лабораторная", 40, 1, true, {}});
        addWork(table, exam(), {"Лабораторная № 2", "Лабораторная", 20, 0, false, {}});
        addWork(table, exam(), {"Практическая работа", "Практическая", 40, 0, false, {}});
    });

    showEditor(dialog, [=]
    {
        if (exam())
        {
            require(pass->value() < good->value() && good->value() < best->value(),
                    "Пороги должны возрастать.");
        }
        QJsonArray items;
        for (int i = 0; i < table->rowCount(); ++i)
        {
            try
            {
                items.append(readWork(table, i));
            }
            catch (const std::exception& error)
            {
                table->selectRow(i);
                throw std::invalid_argument(QString("Строка %1. %2").arg(i + 1)
                                                .arg(QString::fromUtf8(error.what())).toStdString());
            }
        }
        require(items.size() > 0, "Добавьте работу в план.");
        QJsonObject settings{{"works", items}, {"pass", pass->value()}};
        if (exam())
        {
            settings["good"] = good->value();
            settings["excellent"] = best->value();
        }
        updateData("savePlan", {{"plan", checkedPlan(settings, exam())}});
    });
}
