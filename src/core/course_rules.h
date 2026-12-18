#pragma once

#include <QDate>
#include <QJsonArray>
#include <QJsonObject>
#include <vector>

struct Work
{
    QString name;
    QString type;
    int maximum = 10;
    int minimum = 0;
    bool required = false;
    QDate due;
};

std::vector<Work> readWorks(const QJsonArray& items);
int threshold(int total, int percent);
bool overdue(const QDate& due, const QString& state, const QDate& today);
std::vector<int> suggestPoints(const std::vector<Work>& works, std::vector<int> available, int needed);
