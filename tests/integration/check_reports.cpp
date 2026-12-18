#include "report_export.h"
#include <QtWidgets>
#include <iostream>
#include <functional>
#include <memory>
#include <stdexcept>
#include <zip.h>

QByteArray testReport(QWidget*, bool);
void previewScenario(QWidget*, const std::function<void(QDialog&)>&);
void previewRisk(QWidget*, bool, const std::function<void(QTableWidget*)>&);
void archiveReport(QWidget*, bool, const QString&, const QByteArray&);

namespace {
void expect(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}

void scenario(QDialog& dialog) {
    auto* choice = dialog.findChild<QComboBox*>("targetGrade");
    auto* suggest = dialog.findChild<QPushButton*>("suggest");
    auto* result = dialog.findChild<QLabel*>("scenarioResult");
    auto* grid = dialog.findChild<QTableWidget*>();
    expect(choice && suggest && result && grid && grid->rowCount()==3 && choice->count()==3,
           "Неполный набор параметров сценария.");
    auto* first = qobject_cast<QSpinBox*>(grid->cellWidget(0,3));
    auto* zero = qobject_cast<QSpinBox*>(grid->cellWidget(1,3));
    auto* pending = qobject_cast<QSpinBox*>(grid->cellWidget(2,3));
    expect(first && zero && pending && !first->isEnabled() && !zero->isEnabled() &&
           pending->isEnabled() && first->value()==30 && zero->value()==0 && pending->value()==-1,
           "Проверенные работы должны быть защищены от изменения.");
    for (int target=0; target<3; ++target) {
        choice->setCurrentIndex(target);
        suggest->click();
        int n = target==0 ? 30 : 40;
        expect(pending->value()==n && result->text().contains(QString("Получится %1 из 100").arg(n+30)),
               "Автоподбор для выбранной оценки дал неверное количество баллов.");
        expect(result->text().contains("Цель достигнута")== (target<2), "Неверная достижимость цели.");
        if (target==2)
            expect(result->text().contains("максимум 70 из 100") && !result->text().contains("Осталось набрать"),
                   "Моделирование предлагает набрать больше доступного максимума.");
    }
    pending->setValue(12);
    expect(result->text().contains("Получится 42 из 100"),"Ручной сценарий не пересчитан.");
    expect(first->value()==30 && zero->value()==0,"Сценарий изменил выставленные баллы.");
}

void checkArchive(QWidget* view, bool works, QString fileName) {
    auto folder = qEnvironmentVariable("GF_TEST_DIR");
    expect(!folder.isEmpty(),"Отсутствует каталог контрольных файлов.");
    auto path = QDir(folder).filePath(fileName);
    auto password = QUuid::createUuid().toByteArray(QUuid::Id128);
    archiveReport(view,works,path,password);
    auto expected = testReport(view,works);
    auto bytes = QFile::encodeName(path);
    std::unique_ptr<zip_t,decltype(&zip_discard)> zip(zip_open(bytes.constData(),ZIP_RDONLY,nullptr),zip_discard);
    expect(zip && zip_get_num_entries(zip.get(),0)==1,"Нет единственного отчёта в ZIP.");
    zip_stat_t stat;
    zip_stat_init(&stat);
    expect(zip_stat_index(zip.get(),0,0,&stat)==0 && (stat.valid & ZIP_STAT_ENCRYPTION_METHOD) &&
           stat.encryption_method==ZIP_EM_AES_256 && stat.name &&
           QByteArray(stat.name)==(works?"works.tsv":"students.tsv"),"Ошибка имени файла или метода шифрования.");
    auto correctContent=[&](const QByteArray& key){
        auto* entry = zip_fopen_index_encrypted(zip.get(),0,0,key.constData());
        if (!entry) return false;
        QByteArray data(expected.size()+1,0);
        zip_int64_t count = 0;
        while (count<data.size()) {
            auto n = zip_fread(entry,data.data()+count,data.size()-count);
            if (n<=0) {
                if (n<0) count=-1;
                break;
            }
            count+=n;
        }
        bool complete = zip_fclose(entry)==0 && count==expected.size();
        return complete && data.left(count)==expected;
    };
    expect(!correctContent(password+"wrong"),"Неверный пароль открыл содержимое отчёта.");
    expect(correctContent(password),"Отчёт не расшифрован или отличается от открытой вкладки.");
}

void selection(QTableWidget* list) {
    expect(list->rowCount()==1 && list->item(0,0) && list->item(0,0)->text()=="Учебный студент  ·  A001" &&
           list->item(0,1) && list->item(0,1)->text()=="высокий",
           "В выборке риска ошибка состава или уровня риска.");
}
}

void checkRiskCount(QWidget* view, int expected)
{
    for (bool read : {false, true})
    {
        previewRisk(view, read, [expected](QTableWidget* table) {
            expect(table->rowCount() == expected, "Ошибка числа записей в файле риска");
        });
    }
}

void checkRiskFile(QWidget* teacher, QWidget* student)
{
    QDir folder(exportDirectory());
    QStringList names = folder.entryList({"risk_*.dat"}, QDir::Files);
    expect(names.size() == 1, "Не найден контрольный файл риска");
    QFile file(folder.filePath(names.first()));
    expect(file.open(QIODevice::ReadOnly), "Не удалось открыть файл риска");
    QByteArray original = file.readAll();
    file.close();
    expect(original.startsWith("GFR3") && original.size() > 5, "Ошибка заголовка риска");

    for (int i = 0; i < 3; ++i)
    {
        QByteArray changed = original;
        if (i == 0) changed[0] = 'X';
        if (i == 1) changed.chop(1);
        if (i == 2) changed[changed.size() - 1] = char(changed.back() ^ 1);
        expect(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(changed) == changed.size(),
               "Не удалось подготовить контрольный файл риска");
        file.close();
        bool rejected = false;
        try { previewRisk(teacher, true, selection); }
        catch (const std::runtime_error& error) {
            rejected = QString::fromUtf8(error.what()).contains("повреждён");
        }
        expect(rejected, "Программа приняла повреждённый файл риска");
        previewRisk(teacher, false, selection);
    }

    bool denied = false;
    try { previewRisk(student, true, selection); }
    catch (const std::runtime_error& error) {
        denied = QString::fromUtf8(error.what()).contains("только преподавателю");
    }
    expect(denied, "Записи группы риска доступны студенту");
    previewRisk(teacher, true, selection);
    std::cout << "К08: проверено чтение записей, отказ студенту, обрыв и изменение файла." << std::endl;
}

void checkReports(QWidget* teacher,QWidget* student) {
    auto before=testReport(student,false);
    auto works=testReport(teacher,true);
    expect(works.contains("\tЛР  1\t") && works.contains("\tЛР 1\t"),"При выгрузке изменились названия работ.");
    expect(before.count('\n')==2 && before.contains("A001") && !before.contains("A002") &&
           !before.contains("Второй студент"),"Личный отчёт содержит чужие данные.");
    auto* visits=student->findChild<QTableWidget*>("attendance");
    auto* stats=student->findChild<QTableWidget*>("analysis");
    expect(visits && visits->item(0,2) && visits->item(0,2)->text()=="+" &&
           visits->item(0,3) && visits->item(0,3)->text()=="100","Ошибка отображения посещаемости.");
    expect(stats && stats->item(0,5) && stats->item(0,5)->text()=="высокая",
           "Неверная достаточность прогноза при 60%.");
    previewScenario(student,scenario);
    expect(testReport(student,false)==before,"Сценарий изменил личный отчёт.");
    previewRisk(teacher,false,selection);
    previewRisk(teacher,true,selection);
    checkRiskFile(teacher,student);
    QTemporaryDir outside;
    expect(outside.isValid(),"Не создан временный каталог для проверки пути.");
    auto invalid=outside.filePath("report.zip");
    bool blocked=false;
    try {archiveReport(teacher,false,invalid,QUuid::createUuid().toByteArray(QUuid::Id128));}
    catch (const std::runtime_error& error) {
        blocked=QString::fromUtf8(error.what()).contains("Выберите обычный файл");
    }
    expect(blocked && !QFile::exists(invalid),"Архив сохранён вне каталога отчётов.");
    checkArchive(teacher,false,"group.zip");
    checkArchive(teacher,true,"tasks.zip");
    checkArchive(student,false,"personal.zip");
}
