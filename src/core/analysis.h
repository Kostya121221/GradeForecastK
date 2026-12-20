#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QDate>
#include <stdexcept>

void check(bool valid, const char* message);
QJsonObject checkedPlan(const QJsonObject& plan, bool exam = true);
QJsonArray checkedScores(const QJsonArray& input, const QJsonArray& works);
QJsonObject analyze(QJsonObject row, const QJsonObject& plan, int lessons, bool exam = true);
