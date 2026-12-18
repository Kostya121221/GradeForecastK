#include "academic.h"
#include <algorithm>
#include <stdexcept>

using namespace Journal;

namespace
{
class ScenarioDialog : public QDialog
{
    std::vector<Work> tasks;
    QVector<int> thresholds;
    int total;
    int earned;
    int ceiling;
    QTableWidget* table;
    QComboBox* target;
    QLabel* result;
    QVector<QSpinBox*> fields;
    QStringList expiredRequired;
    QString belowMinimum;

    bool missing(int index) const
    {
        return tasks[index].required && fields[index]->value() < tasks[index].minimum;
    }

    void suggestScores()
    {
        std::vector<int> available;
        for (int i = 0; i < fields.size(); ++i)
        {
            if (fields[i]->isEnabled())
            {
                available.push_back(i);
            }
        }
        int goal = thresholds.at(target->currentIndex());
        std::vector<int> points = suggestPoints(tasks, available, goal - earned);
        for (int i : available)
        {
            QSignalBlocker block(fields[i]);
            bool skip = points[i] == 0 && !tasks[i].required;
            fields[i]->setValue(skip ? -1 : points[i]);
        }
        recalculate();
    }

    void showRequiredPoints(int goal, int points, int missingCount)
    {
        for (int i = 0; i < fields.size(); ++i)
        {
            QSpinBox* field = fields[i];
            if (!field->isEnabled())
            {
                continue;
            }

            QTableWidgetItem* hint = table->item(i, 4);
            if (!expiredRequired.isEmpty())
            {
                hint->setText("Есть просроченные обязательные");
                continue;
            }
            int otherMissing = missingCount;
            if (missing(i))
            {
                --otherMissing;
            }
            if (otherMissing > 0)
            {
                hint->setText("Нужны другие обязательные");
                continue;
            }
            int otherPoints = points - std::max(0, field->value());
            int needed = std::max(tasks[i].minimum, goal - otherPoints);
            hint->setText(needed > field->maximum() ? "Недостаточно" : QString::number(needed));
        }
    }

    void recalculate()
    {
        int goal = thresholds.at(target->currentIndex());
        int points = 0;
        int missingCount = 0;
        for (int i = 0; i < fields.size(); ++i)
        {
            points += std::max(fields[i]->value(), 0);
            if (missing(i))
            {
                ++missingCount;
            }
        }
        showRequiredPoints(goal, points, missingCount);
        if (!belowMinimum.isEmpty())
        {
            result->setText(belowMinimum + ". Для достижения цели преподаватель должен исправить балл.");
            return;
        }

        QString message;
        if (!expiredRequired.isEmpty())
        {
            message = "Цель недостижима в срок. Просрочены обязательные работы: " + expiredRequired.first();
            if (expiredRequired.size() > 1)
            {
                message += QString(" (ещё %1)").arg(expiredRequired.size() - 1);
            }
            message += ". Уточните срок у преподавателя. ";
            result->setToolTip(expiredRequired.join("\n").toHtmlEscaped());
        }
        message += QString("Получится %1 из %2. Цель — %3. ").arg(points).arg(total).arg(goal);

        if (goal > ceiling && expiredRequired.isEmpty())
        {
            message +=
                QString("Цель недостижима. В срок можно набрать максимум %1 из %2. ").arg(ceiling).arg(total);
        }
        else if (points < goal && expiredRequired.isEmpty())
        {
            message += QString("Осталось набрать %1. ").arg(goal - points);
        }
        if (missingCount)
        {
            message += QString("Не выполнены условия по обязательным работам (*) — %1.").arg(missingCount);
        }
        else if (points >= goal)
        {
            message += "Цель достигнута в этом сценарии.";
        }
        result->setText(message);
    }

  public:
    ScenarioDialog(QWidget* parent, const QJsonObject& row, const std::vector<Work>& works,
                   const QVector<int>& goalsInPoints, int maximum, QDate asOf)
        : QDialog(parent), tasks(works), thresholds(goalsInPoints), total(maximum),
          earned(row["earned"].toInt()), ceiling(row["ceiling"].toInt()),
          belowMinimum(row["minimumWarning"].toString())
    {
        QJsonArray scores = row["scores"].toArray();
        setWindowTitle("Моделирование результата");
        QVBoxLayout* layout = new QVBoxLayout(this);
        layout->addWidget(label(studentName(row) + "   ·   Изменения не влияют на журнал."));
        QStringList goals{"Зачёт"};
        if (thresholds.size() == 3)
        {
            int good = thresholds.at(1);
            goals = QStringList{thresholds.at(0) == good ? "Не ниже 3" : "Оценка 3",
                                good == thresholds.at(2) ? "Не ниже 4" : "Оценка 4", "Оценка 5"};
        }
        target = choice(goals);
        target->setObjectName("targetGrade");
        layout->addWidget(target);
        table = grid();
        table->setMinimumSize(710, 310);
        head(table, {"Работа", "Срок", "Максимум", "Планируемый балл", "Нужно при прочих равных"});
        table->verticalHeader()->setDefaultSectionSize(45);
        layout->addWidget(table);
        for (int i = 0; i < int(tasks.size()); ++i)
        {
            const Work& work = tasks[i];
            QJsonObject score = scores.at(i).toObject();
            QString state = score["state"].toString();
            bool late = overdue(work.due, state, asOf);
            if (late && work.required)
            {
                expiredRequired << work.name;
            }
            QString title = work.name;
            if (work.required)
            {
                title += " *";
                if (work.minimum > 0)
                {
                    title += QString(" (от %1)").arg(work.minimum);
                }
            }
            QString date = work.due.isValid() ? work.due.toString("dd.MM.yyyy") : "—";
            appendRow(table, {title, date, QString::number(work.maximum), {}, {}});
            QSpinBox* box = number(-1, work.maximum, score["points"].toInt(-1));
            box->setSpecialValueText("Пропустить");
            box->setEnabled(!late && state != "graded");
            if (late)
            {
                table->item(i, 4)->setText("Срок истёк");
            }
            table->setCellWidget(i, 3, box);
            fields.append(box);
        }
        result = label({});
        result->setObjectName("scenarioResult");
        layout->addWidget(result);
        QPushButton* suggest = new QPushButton("Подобрать работы до цели");
        suggest->setObjectName("suggest");
        suggest->setEnabled(expiredRequired.isEmpty() && belowMinimum.isEmpty());
        layout->addWidget(suggest);

        connect(suggest, &QPushButton::clicked, this, &ScenarioDialog::suggestScores);
        connect(target, &QComboBox::currentIndexChanged, this, &ScenarioDialog::recalculate);
        for (QSpinBox* field : fields)
        {
            connect(field, &QSpinBox::valueChanged, this, &ScenarioDialog::recalculate);
        }
        recalculate();
    }
};
}

std::unique_ptr<QDialog> Academic::createScenario()
{
    ensureCurrent();
    require(total > 0 && !rows.empty(), "Нет плана или результатов.");
    QJsonObject row = teacher ? selectedStudent(journal->currentRow()) : rows.front().record;
    require(!archived(row), "В архиве моделирование недоступно.");
    require(row["final"].isNull(), "Итог уже подтверждён. Моделирование доступно до подведения итогов.");
    QVector<int> thresholds{threshold(total, plan["pass"].toInt())};
    if (exam())
    {
        thresholds.append(threshold(total, plan["good"].toInt()));
        thresholds.append(threshold(total, plan["excellent"].toInt()));
    }
    return std::make_unique<ScenarioDialog>(this, row, tasks, thresholds, total, asOf);
}

void Academic::simulate()
{
    std::unique_ptr<QDialog> dialog = createScenario();
    dialog->exec();
    ensureCurrent();
}
