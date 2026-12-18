#pragma once

#include <QtWidgets>

namespace Journal
{
void require(bool ok, const char* message);
QLabel* label(const QString& text);
QSpinBox* number(int from, int to, int n);
QComboBox* choice(QStringList values, QString selected = {});
QTableWidget* grid();
void head(QTableWidget* table, QStringList titles);
int appendRow(QTableWidget* table, const QStringList& values);
QString decimal(double n, double boundary = 0);
QString printable(QJsonValue value);
QString studentName(const QJsonObject& row);
QString dateText(QString s);
bool atRisk(const QJsonObject& row);
}
