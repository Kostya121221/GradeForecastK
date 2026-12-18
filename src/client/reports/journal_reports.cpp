#include "academic.h"
#include "report_export.h"
#include <stdexcept>

using namespace Journal;

namespace
{
class ArchivePassword
{
  public:
    explicit ArchivePassword(QWidget* parent) : bytes(askArchivePassword(parent))
    {
    }

    ~ArchivePassword()
    {
        bytes.fill(0);
    }

    QByteArray bytes;
};

QString filePart(QString value)
{
    value.replace(QRegularExpression("[^\\p{L}\\p{N}_-]+"), "_");
    return value.left(24);
}
}

bool Academic::canReachPass(const QJsonObject& row, int index) const
{
    if (row.contains("minimumWarning"))
    {
        return false;
    }
    const Work& work = tasks[index];
    int gap = threshold(total, plan["pass"].toInt()) - row["earned"].toInt();
    if (gap <= 0 && !work.required)
    {
        return false;
    }
    if (gap > work.maximum)
    {
        return false;
    }
    QJsonArray scores = row["scores"].toArray();
    for (int i = 0; i < int(tasks.size()); ++i)
    {
        if (i == index || !tasks[i].required)
        {
            continue;
        }
        if (scores.at(i).toObject()["state"] != "graded")
        {
            return false;
        }
    }
    return true;
}

void Academic::fillWorks()
{
    head(works,
         {"Дисциплина", "Группа", "Работа", "Максимум", "Проверено", "Средний балл", "Просрочено",
          exam() ? "Хватит до оценки 3, чел." : "Хватит до зачёта, чел.", "Минимум", "Ниже минимума, чел.",
          "Учебный год", "Семестр"});
    for (int i = 0; i < int(tasks.size()); ++i)
    {
        const Work& work = tasks[i];
        int late = 0, count = 0, sum = 0, candidates = 0, below = 0;
        for (const Student& entry : rows)
        {
            const QJsonObject& row = entry.record;
            QJsonArray scores = row["scores"].toArray();
            QJsonObject score = scores.at(i).toObject();
            QString state = score["state"].toString();
            if (state == "graded")
            {
                ++count;
                int points = score["points"].toInt();
                sum += points;
                if (points < work.minimum)
                {
                    ++below;
                }
            }
            else if (!editable(row))
            {
                continue;
            }
            else if (overdue(work.due, state, asOf))
            {
                ++late;
            }
            else if (canReachPass(row, i))
            {
                ++candidates;
            }
        }
        QString average = count ? decimal(double(sum) / count) : "—";
        QString minimum = work.minimum > 0 ? QString::number(work.minimum) : "—";
        QString missed = work.minimum > 0 ? QString::number(below) : "—";
        appendRow(works, {course.value("subject").toString(), course.value("group").toString(),
                          work.name, QString::number(work.maximum), QString::number(count), average,
                          QString::number(late), QString::number(candidates), minimum, missed,
                          academicYear(), printable(course.value("term"))});
    }
}

void Academic::saveArchive(bool byWork, const QString& path, const QByteArray& password)
{
    require(!byWork || teacher, "Разрешён только личный отчёт.");
    ensureCurrent();
    const std::string content = tsv(byWork ? works : students).toStdString();
    QSaveFile file(checkedFile(path, "zip"));
    require(file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner),
            "Не удалось создать файл.");
    writeEncrypted(file, byWork ? "works.tsv" : "students.tsv", content, password.constData());
    api.call("export", request({{"kind", byWork ? "works" : "students"}}));
    require(file.commit(), "Не удалось сохранить архив.");
}

void Academic::save(bool encrypted)
{
    bool byWork = reports->currentWidget() == works;
    QTableWidget* table = byWork ? works : students;
    require(table->rowCount() > 0, "Нет строк для выгрузки.");
    QString kind = byWork ? QString("works") : QString("students");
    QString ext = encrypted ? QString("zip") : QString("tsv");
    QFileDialog dialog(this, "Сохранить отчёт", exportDirectory(), "*." + ext);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(ext);
    QString fileName = teacher ? kind : QString("personal");
    fileName += "_" + filePart(course.value("group").toString()) + "_" + filePart(course.value("subject").toString());
    fileName += "_" + academicYear().replace('/', '-') + "_s" + printable(course.value("term"));
    dialog.selectFile(fileName + "." + ext);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }
    QString path = checkedFile(dialog.selectedFiles().first(), ext);
    if (encrypted)
    {
        ArchivePassword password(this);
        if (password.bytes.isEmpty())
        {
            return;
        }
        saveArchive(byWork, path, password.bytes);
    }
    else
    {
        ensureCurrent();
        api.call("export", request({{"kind", kind}}));
        saveTsv(path, tsv(table).toStdString());
    }
    QMessageBox::information(this, "Отчёт", "Файл сохранён.");
}
