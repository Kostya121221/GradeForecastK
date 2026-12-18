#include "course_rules.h"
#include <algorithm>

std::vector<Work> readWorks(const QJsonArray& items)
{
    std::vector<Work> works;
    for (QJsonValue item : items)
    {
        QJsonObject row = item.toObject();
        Work work;
        work.name = row["name"].toString();
        work.type = row["type"].toString();
        work.maximum = row["max"].toInt();
        work.required = row["required"].toBool();
        work.minimum = row["minimum"].toInt();
        work.due = QDate::fromString(row["due"].toString(), Qt::ISODate);
        works.push_back(work);
    }
    return works;
}

int threshold(int total, int percent)
{
    return (total * percent + 99) / 100;
}

bool overdue(const QDate& due, const QString& state, const QDate& today)
{
    return due.isValid() && due < today && state != "submitted" && state != "graded";
}

namespace
{
bool comesFirst(const Work& a, const Work& b)
{
    if (a.required != b.required)
    {
        return a.required;
    }
    if (a.maximum != b.maximum)
    {
        return a.maximum > b.maximum;
    }
    if (a.due.isValid() != b.due.isValid())
    {
        return a.due.isValid();
    }
    return a.due < b.due;
}
}

std::vector<int> suggestPoints(const std::vector<Work>& works, std::vector<int> available, int needed)
{
    std::vector<int> points(works.size(), 0);
    for (int i : available)
    {
        points[i] = works[i].minimum;
        needed -= points[i];
    }

    std::stable_sort(available.begin(), available.end(),
                     [&](int a, int b) { return comesFirst(works[a], works[b]); });
    for (int i : available)
    {
        if (needed <= 0)
        {
            break;
        }
        int extra = std::min(needed, works[i].maximum - points[i]);
        points[i] += extra;
        needed -= extra;
    }
    return points;
}
