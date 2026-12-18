#include "analysis.h"
#include "course_rules.h"
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

void check(bool valid, const char* message)
{
    if (!valid)
    {
        throw std::invalid_argument(message);
    }
}

QString field(const QJsonObject& data, const QString& key, int limit)
{
    QString text = data[key].toString().trimmed();
    static const QRegularExpression invalidChars("[\\p{C}\\p{Zl}\\p{Zp}]|^[=+@-]");
    check(!text.isEmpty() && text.size() <= limit && !text.contains(invalidChars),
          "Проверьте заполнение полей и специальные символы.");
    return text;
}

QJsonObject checkedPlan(const QJsonObject& plan, bool exam)
{
    int pass = plan["pass"].toInt(), good = plan["good"].toInt(), excellent = plan["excellent"].toInt();
    if (exam)
    {
        check(0 < pass && pass < good && good < excellent && excellent <= 100,
              "Пороги оценок должны возрастать от 1 до 100.");
    }
    else
    {
        check(pass >= 1 && pass <= 100 && !plan.contains("good") && !plan.contains("excellent"),
              "Для зачёта задайте только проходной порог от 1 до 100 %.");
    }
    QJsonArray input = plan["works"].toArray();
    check(!input.empty() && input.size() <= 30, "Укажите от 1 до 30 работ.");
    QSet<QString> names;
    QJsonArray works;
    for (QJsonValue item : input)
    {
        QJsonObject work = item.toObject();
        QString name = field(work, "name", 120);
        QString type = field(work, "type");
        check(exam || type.compare("Экзамен", Qt::CaseInsensitive) != 0,
              "Для зачёта выберите другой тип работы.");
        check(!names.contains(name.toCaseFolded()), "Название работы повторяется.");
        names.insert(name.toCaseFolded());
        QString due = work["due"].toString();
        int maximum = work["max"].toInt();
        check(maximum >= 1 && maximum <= 1000 && work["required"].isBool() && work["due"].isString() &&
                  (due.isEmpty() || QDate::fromString(due, Qt::ISODate).toString(Qt::ISODate) == due),
              "Проверьте максимум баллов, срок и обязательность работы.");
        bool required = work["required"].toBool();
        int minimum = required ? 1 : 0;
        if (work.contains("minimum"))
        {
            minimum = work["minimum"].toInt(-1);
        }
        if (required)
        {
            check(minimum >= 1 && minimum <= maximum,
                  "Укажите минимум от 1 до максимума обязательной работы.");
        }
        else
        {
            check(minimum == 0, "Минимум задают только для обязательной работы.");
        }
        QJsonObject entry{{"name", name}, {"type", type}, {"max", maximum},
                          {"due", due}, {"required", required}};
        if (required)
        {
            entry["minimum"] = minimum;
        }
        works.append(entry);
    }
    if (!exam)
    {
        return {{"pass", pass}, {"works", works}};
    }
    return {{"pass", pass}, {"good", good}, {"excellent", excellent}, {"works", works}};
}

QJsonArray checkedScores(const QJsonArray& input, const QJsonArray& works)
{
    check(input.size() == works.size() && !works.empty(), "Изменился состав работ.");
    QJsonArray scores;
    for (int i = 0; i < works.size(); ++i)
    {
        QJsonObject score = input[i].toObject();
        QString state = score["state"].toString();
        QJsonValue points = score.value("points");
        if (state == "graded")
        {
            int value = points.toInt(-1);
            check(value >= 0 && value <= works[i].toObject()["max"].toInt(), "Балл вне диапазона.");
        }
        else
        {
            check((state == "pending" || state == "submitted" || state == "revision") && points.isNull(),
                  "Для неоценённой работы балл должен быть пустым.");
        }
        scores.append(QJsonObject{{"state", state}, {"points", points}});
    }
    return scores;
}

namespace
{
struct WorkResult
{
    int points;
    int maximum;
};

struct StudentProgress
{
    int total = 0;
    int earned = 0;
    int assessed = 0;
    int remaining = 0;
    int ungradedRequired = 0;
    int overdueRequired = 0;
    int labs = 0;
    int marked = 0;
    int present = 0;
    int absent = 0;
    bool underReview = false;
    std::vector<WorkResult> results;
    QStringList belowMinimum;

    QString minimumWarning() const
    {
        return "Не достигнут минимум по работе: " + belowMinimum.join(", ");
    }
};

StudentProgress countResults(const std::vector<Work>& works, const QJsonArray& scores,
                             const QJsonArray& attendance)
{
    StudentProgress progress;
    const QDate today = QDate::currentDate();
    for (size_t i = 0; i < works.size(); ++i)
    {
        const Work& work = works[i];
        const QJsonObject score = scores.at(int(i)).toObject();
        QString state = score["state"].toString();
        progress.total += work.maximum;

        if (state == "graded")
        {
            int points = score["points"].toInt();
            progress.earned += points;
            progress.assessed += work.maximum;
            progress.results.push_back({points, work.maximum});
            if (work.required && points < work.minimum)
            {
                progress.belowMinimum << work.name + QString(" (%1 < %2)").arg(points).arg(work.minimum);
            }
            if (points > 0 && work.type.startsWith("Лаб", Qt::CaseInsensitive))
            {
                ++progress.labs;
            }
            continue;
        }

        if (state == "submitted")
        {
            progress.underReview = true;
        }
        bool expired = overdue(work.due, state, today);
        if (!expired)
        {
            progress.remaining += work.maximum;
        }
        if (work.required)
        {
            ++progress.ungradedRequired;
            if (expired)
            {
                ++progress.overdueRequired;
            }
        }
    }

    for (QJsonValue mark : attendance)
    {
        if (mark.toString().isEmpty())
        {
            continue;
        }
        ++progress.marked;
        if (mark == "present")
        {
            ++progress.present;
        }
        if (mark == "absent")
        {
            ++progress.absent;
        }
    }
    return progress;
}

qint64 averagePercent(const WorkResult& a, const WorkResult& b, qint64 scale)
{
    qint64 first = 100 * scale * a.points / a.maximum;
    qint64 second = 100 * scale * b.points / b.maximum;
    return (first + second) / 2;
}

QString gradeTrend(const std::vector<WorkResult>& results)
{
    if (results.size() < 4)
    {
        return "мало данных";
    }

    size_t i = results.size() - 4;
    qint64 scale = 1;
    for (size_t j = i; j < results.size(); ++j)
    {
        scale *= results[j].maximum;
    }

    qint64 earlier = averagePercent(results[i], results[i + 1], scale);
    qint64 later = averagePercent(results[i + 2], results[i + 3], scale);
    const qint64 limit = 10 * scale;
    if (later - earlier >= limit)
    {
        return "рост";
    }
    if (earlier - later >= limit)
    {
        return "снижение";
    }
    return "стабильно";
}

QJsonValue gradeFor(double points, bool eligible, bool exam, const QJsonObject& plan, int total)
{
    int pass = threshold(total, plan["pass"].toInt());
    bool passed = eligible && points >= pass;
    if (!exam)
    {
        return passed;
    }
    if (!passed)
    {
        return 2;
    }
    if (points >= threshold(total, plan["excellent"].toInt()))
    {
        return 5;
    }
    if (points >= threshold(total, plan["good"].toInt()))
    {
        return 4;
    }
    return 3;
}

void assessRisk(QJsonObject& row, const StudentProgress& progress, int pass, qint64 projection)
{
    if (progress.total > 0 && progress.earned + progress.remaining < pass)
    {
        row["risk"] = "критический";
        QString reason = "В срок не хватает даже максимума доступных баллов";
        if (!progress.belowMinimum.isEmpty())
        {
            reason += ". " + progress.minimumWarning();
        }
        row["reason"] = reason;
        return;
    }

    QStringList reasons;
    bool hasScores = progress.assessed > 0;
    qint64 requiredPoints = qint64(pass) * progress.assessed;
    qint64 margin = projection - requiredPoints;
    if (hasScores && margin < 0)
    {
        reasons << "Прогноз ниже порога";
    }
    if (!progress.belowMinimum.isEmpty())
    {
        reasons << progress.minimumWarning();
    }
    if (progress.overdueRequired > 0)
    {
        reasons << "Просрочены обязательные работы";
    }

    bool highRisk = !reasons.isEmpty();
    if (hasScores && margin >= 0 && 10 * margin < qint64(progress.total) * progress.assessed)
    {
        reasons << "Малый запас до порога";
    }
    if (progress.absent * 4 > progress.marked)
    {
        reasons << "Более четверти занятий пропущено без уважительной причины";
    }
    if (row["trend"] == "снижение")
    {
        reasons << "Результаты снижаются";
    }

    if (reasons.isEmpty())
    {
        row["risk"] = hasScores ? "низкий" : "нет данных";
        row["reason"] = hasScores ? "Прогноз выше порога" : "Пока нет проверенных работ";
        return;
    }
    row["risk"] = highRisk ? "высокий" : "средний";
    row["reason"] = reasons.join(". ");
}
}

QJsonObject analyze(QJsonObject row, const QJsonObject& plan, int lessons, bool exam)
{
    QJsonArray works = plan["works"].toArray();
    QJsonArray scores = row["scores"].toArray();
    QJsonArray attendance = row["attendance"].toArray();
    while (scores.size() < works.size())
    {
        scores.append(QJsonObject{{"state", "pending"}, {"points", QJsonValue::Null}});
    }
    while (attendance.size() < lessons)
    {
        attendance.append("");
    }

    StudentProgress progress = countResults(readWorks(works), scores, attendance);
    row["scores"] = scores;
    row["attendance"] = attendance;
    row["earned"] = progress.earned;
    row["labs"] = progress.labs;
    row["required"] = progress.ungradedRequired;
    row["trend"] = gradeTrend(progress.results);
    row["coverage"] = 0;
    if (progress.total > 0)
    {
        row["coverage"] = 100.0 * progress.assessed / progress.total;
    }
    row["percent"] = QJsonValue::Null;
    if (progress.marked > 0)
    {
        row["percent"] = 100.0 * progress.present / progress.marked;
    }

    bool minimumMet = progress.belowMinimum.isEmpty();
    if (!minimumMet)
    {
        row["minimumWarning"] = progress.minimumWarning();
    }
    bool eligible = progress.ungradedRequired == 0 && minimumMet && progress.total > 0;
    row["calculated"] = gradeFor(progress.earned, eligible, exam, plan, progress.total);
    row["forecast"] = QJsonValue::Null;
    row["grade"] = QJsonValue::Null;
    QJsonValue finalGrade = row.value("final");
    if (finalGrade.isDouble() || finalGrade.isBool())
    {
        bool passed = exam ? finalGrade.toInt() >= 3 : finalGrade.toBool();
        row["grade"] = finalGrade;
        row["ceiling"] = progress.earned;
        if (progress.assessed > 0)
        {
            row["forecast"] = progress.earned;
        }
        row["risk"] = passed ? "низкий" : "высокий";
        QString reason = "Результат подтверждён";
        if (!minimumMet)
        {
            reason += ". " + progress.minimumWarning();
        }
        row["reason"] = reason;
        return row;
    }

    row["ceiling"] = progress.earned + progress.remaining;
    qint64 projection = qint64(progress.earned) * (progress.assessed + progress.remaining);
    if (progress.assessed > 0)
    {
        double forecast = static_cast<double>(projection) / progress.assessed;
        row["forecast"] = forecast;
        bool canPass = minimumMet && progress.overdueRequired == 0;
        row["grade"] = gradeFor(forecast, canPass, exam, plan, progress.total);
    }

    int pass = threshold(progress.total, plan["pass"].toInt());
    assessRisk(row, progress, pass, projection);
    if (progress.assessed == 0)
    {
        row["finalBlock"] = "Сначала оцените хотя бы одну работу.";
    }
    else if (progress.ungradedRequired > 0)
    {
        row["finalBlock"] = "Сначала оцените обязательные работы.";
    }
    else if (progress.underReview)
    {
        row["finalBlock"] = "Остались работы на проверке.";
    }
    return row;
}
