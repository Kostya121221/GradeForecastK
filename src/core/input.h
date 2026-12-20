#pragma once

#include <QStringList>

namespace Input
{
QString fullName(const QString& text);
QString login(const QString& text);
QString studentCode(const QString& text);
QString group(const QString& text);
QString subject(const QString& text);
QString workName(const QString& text);
QString topic(const QString& text);
QString password(const QString& text);
const QStringList& workTypes();
const QStringList& lessonTypes();
}
