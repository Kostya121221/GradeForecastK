#pragma once

#include <QByteArray>
#include <QString>
#include <string>

class QSaveFile;
class QTableWidget;
class QWidget;

QByteArray askArchivePassword(QWidget* parent);

QString exportDirectory();
QString checkedFile(const QString& path, const QString& extension);
QByteArray tsv(const QTableWidget* table);
void saveTsv(const QString& path, const std::string& contents);
void writeEncrypted(QSaveFile& file, const char* entry, const std::string& contents, const char* password);
