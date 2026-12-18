#include "academic.h"
#include "report_export.h"
#include <stdexcept>

using namespace Journal;

namespace
{
struct RiskRecord
{
    QString code;
    QString name;
    QString risk;
    QString reason;
};

QString riskPath(const QJsonObject& course)
{
    QJsonArray fields{course["subject"], course["group"], course["year"], course["term"], course["teacher"]};
    QByteArray key = QJsonDocument(fields).toJson(QJsonDocument::Compact);
    QByteArray hash = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
    QString name = "risk_" + QString::fromLatin1(hash.toHex().left(24)) + ".dat";
    return checkedFile(QDir(exportDirectory()).filePath(name), "dat");
}

QByteArray serialize(const QJsonObject& course, const std::vector<RiskRecord>& records)
{
    QByteArray bytes("GFR3");
    QDataStream out(&bytes, QIODevice::Append);
    out << course["subject"].toString() << course["group"].toString() << course["revision"].toInt();
    for (const RiskRecord& record : records)
    {
        out << record.code << record.name << record.risk << record.reason;
    }
    require(out.status() == QDataStream::Ok, "Ошибка подготовки файла риска.");
    return bytes;
}

std::vector<RiskRecord> readRiskFile(const QString& path, const QByteArray& expected)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "Файл риска не найден или недоступен.");
    require(file.size() == expected.size(), "Файл устарел или повреждён. Сохраните его ещё раз.");
    QByteArray bytes = file.read(expected.size());
    require(bytes == expected && file.atEnd(), "Файл устарел или повреждён. Сохраните его ещё раз.");

    QDataStream input(bytes);
    char tag[4];
    require(input.readRawData(tag, 4) == 4 && QByteArray(tag, 4) == "GFR3", "Неизвестный формат файла.");
    QString subject, group;
    int revision;
    input >> subject >> group >> revision;
    require(input.status() == QDataStream::Ok, "Заголовок повреждён.");

    std::vector<RiskRecord> records;
    while (!input.atEnd())
    {
        RiskRecord record;
        input >> record.code >> record.name >> record.risk >> record.reason;
        require(input.status() == QDataStream::Ok, "Не удалось прочитать запись группы риска.");
        records.push_back(record);
    }
    return records;
}
}

void Academic::prepareRiskTable(QTableWidget* table, bool read)
{
    require(teacher, "Файл риска доступен только преподавателю.");
    ensureCurrent();
    QString path = riskPath(course);
    std::vector<RiskRecord> records;
    for (const Student& person : rows)
    {
        const QJsonObject& row = person.record;
        if (atRisk(row))
        {
            records.push_back({person.code, person.name, row["risk"].toString(), row["reason"].toString()});
        }
    }

    QByteArray bytes = serialize(course, records);
    if (read)
    {
        records = readRiskFile(path, bytes);
    }
    else
    {
        api.call("export", request({{"kind", "risk"}}));
        QSaveFile file(path);
        require(file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
                    file.write(bytes) == bytes.size() && file.commit(),
                "Ошибка записи файла риска.");
    }

    head(table, {"Студент", "Риск", "Причина"});
    for (const RiskRecord& record : records)
    {
        appendRow(table, {record.name + "  ·  " + record.code, record.risk, record.reason});
    }
}

void Academic::riskFile(bool read)
{
    QDialog dialog(this);
    dialog.setWindowTitle("Группа риска");
    QVBoxLayout* layout = new QVBoxLayout(&dialog);
    QTableWidget* table = grid();
    layout->addWidget(table);
    prepareRiskTable(table, read);
    if (read)
    {
        dialog.resize(740, 420);
        dialog.exec();
    }
    else
    {
        QMessageBox::information(this, "Файл риска", QString("Сохранено записей — %1.").arg(table->rowCount()));
    }
}
