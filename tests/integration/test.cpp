#include "client.h"
#include <QtWidgets>
#include <memory>
#include <stdexcept>
#include <iostream>
#include <cstdlib>
#include <sys/stat.h>

QWidget* adminPanel(Client&);
QWidget* academic(Client&, const QString&);
void checkReports(QWidget*,QWidget*);
void checkRiskCount(QWidget* view, int expected);
QByteArray testReport(QWidget*, bool);

void previewScenario(QWidget*, const std::function<void(QDialog&)>&);

namespace {
using Obj = QJsonObject;
using Arr = QJsonArray;
QString phase;
QString path(const QString& name) {
    auto dir = qEnvironmentVariable("GF_TEST_DIR");
    if (dir.isEmpty()) throw std::runtime_error("Не задан GF_TEST_DIR");
    return QDir(dir).filePath(name);
}
void check(bool pass, const char* message) {
    if (!pass) throw std::runtime_error(message);
}
void writeFile(const QString& name, const QByteArray& data) {
    QFile f(path(name));
    check(f.open(QIODevice::NewOnly | QIODevice::WriteOnly) && f.write(data)==data.size() && f.flush(),
          "Не удалось записать контрольный файл");
}
QByteArray readFile(const QString& name) {
    QFile f(name);
    check(f.open(QFile::ReadOnly), "Не удалось открыть контрольный файл");
    return f.readAll();
}
QString secret() {
    return "Gf9!" + QUuid::createUuid().toString(QUuid::Id128);
}
void denied(Client& user, const QString& op, const Obj& args={}) {
    try {
        user.call(op,args);
    } catch (const std::runtime_error& e) {
        QString error = QString::fromUtf8(e.what());
        if (error.startsWith("Ошибка сервера") || error.startsWith("Нет ответа") ||
            error.startsWith("Не удалось проверить сертификат")) throw;
        return;
    }
    throw std::runtime_error(("Операция должна быть отклонена: "+op).toStdString());
}
void login(Client& api, QString login, QString password, QString role, QString initial={}) {
    auto answer=api.call("login",{{"login",login},{"password",initial.isEmpty()?password:initial}});
    check(answer["ok"].toBool() && answer["role"]==role,"Неверная роль или ошибка входа");
    check(answer["reset"].toBool()==!initial.isEmpty(),"Ошибка статуса временного пароля");
    if (!initial.isEmpty()) {
        denied(api,"courses");
        api.call("changePassword",{{"oldPassword",initial},{"password",password}});
    }
    api.call("heartbeat");
}
int course(Client& api) {
    auto rows=api.call("courses")["rows"].toArray();
    check(rows.size()==1,"Неверное количество назначений");
    int id=rows.first().toObject()["id"].toInt();
    check(id>0,"Нет ключа курса");
    return id;
}
Obj journal(Client& api,int id) {
    return api.call("journal",{{"course",id}});
}
Obj record(const Obj& data, QString code) {
    for (auto v:data["rows"].toArray())
        if (v.toObject()["code"]==code) return v.toObject();
    throw std::runtime_error("В журнале нет ожидаемого студента");
}
Obj request(Client& api,int id,Obj args={}) {
    args["course"]=id;
    args["revision"]=journal(api,id)["revision"];
    return args;
}
Obj work(QString name,int max,bool required) {
    Obj item{{"name", name}, {"type", "Лабораторная"}, {"max", max}, {"required", required}, {"due", ""}};
    if (required) item["minimum"] = 1;
    return item;
}
Obj mark(int points) {
    return {{"state","graded"},{"points",points}};
}
Obj plan() {
    return {{"pass",60},{"good",70},{"excellent",85},
            {"works",Arr{work("ЛР  1",40,true),work("ЛР 1",20,false),work("Третья",40,false)}}};
}
void create(Client& admin,Client& teacher,Client& student,const Obj& secrets) {
    phase="первичная настройка";
    Obj setup{{"login","admin"},{"password",secrets["admin"]},{"name","Иванов Иван"},{"setupCode",secret()}};
    denied(admin,"setup",setup);
    setup["setupCode"]=QString::fromUtf8(readFile(qEnvironmentVariable("GF_SETUP_CODE_FILE")).trimmed());
    Obj invalidSetup=setup;
    invalidSetup["name"]="123";
    denied(admin,"setup",invalidSetup);
    check(admin.call("setup",setup)["ok"].toBool(),"Не удалось создать администратора");
    Client guest;
    setup["login"]="repeated";
    denied(guest,"setup",setup);
    check(!guest.call("needsSetup")["needsSetup"].toBool(),"Первичная настройка открылась повторно");
    phase="справочники и зачисление";
    admin.call("addGroup",{{"group","АБ-521"}});
    admin.call("addGroup",{{"group","АБ-522"}});
    admin.call("addSubject",{{"subject","Криптография"}});
    const auto temp=QString(36, QChar(0x0430));
    denied(admin,"addUser",{{"login","teacher"},{"name","Первый преподаватель"},{"role","teacher"},
                            {"password",temp+"x"}});
    admin.call("addUser",{{"login","teacher"},{"name","Первый преподаватель"},{"role","teacher"},{"password",temp}});
    admin.call("addUser",{{"login","other"},{"name","Второй преподаватель"},{"role","teacher"},{"password",secret()}});
    const auto first=secret();
    Obj alice{{"login","alice"},{"name","Учебный студент"},{"role","student"},{"code","A001"},
              {"password",first},{"group","АБ-521"}};
    admin.call("addUser",alice);
    admin.call("addCourse",{{"subject","Криптография"},{"group","АБ-521"},{"year",2026},
                            {"term",3},{"control","exam"},{"teacher","teacher"}});
    Obj bob{{"login","bob"},{"name","Второй студент"},{"role","student"},{"code","A002"},
            {"password",secret()},{"group","АБ-521"}};
    denied(admin,"import",{{"rows",Arr{bob,alice}}});
    admin.call("import",{{"rows",Arr{bob}}});
    phase="права и смена паролей";
    check(!teacher.call("login",{{"login","teacher"},{"password",temp+"x"}})["ok"].toBool(),
          "Пароль длиннее 72 байт совпал после обрезки");
    login(teacher,"teacher",secrets["teacher"].toString(),"teacher",temp);
    login(student,"alice",secrets["alice"].toString(),"student",first);
    int id=course(teacher);
    check(course(student)==id && journal(teacher,id)["rows"].toArray().size()==2,"Ошибка автоматического зачисления");
    denied(student,"directory");
    denied(teacher,"directory");
    denied(teacher,"sessions");
    denied(student,"sessions");
    check(admin.call("sessions")["users"].toArray().contains("teacher"),"Нет сеанса преподавателя");
    denied(teacher,"addUser",alice);
    phase="добавление второго администратора";
    Obj second{{"role","admin"},{"login","Second.Admin"},{"name","Соколова Анна-Мария"},{"password",secret()}};
    denied(guest,"addUser",second);
    denied(student,"addUser",second);
    denied(teacher,"addUser",second);
    denied(admin,"import",{{"rows",Arr{second}}});
    for (QString name : {"123", "Тест", "Иванов Иван1", "Иванов <Иван>"}) {
        Obj bad=second;
        bad["name"]=name;
        denied(admin,"addUser",bad);
    }
    for (QString value : {"...", "a__b", "иванов", "test."}) {
        Obj bad=second;
        bad["login"]=value;
        denied(admin,"addUser",bad);
    }
    denied(admin,"addGroup",{{"group","АБ--521"}});
    denied(admin,"addSubject",{{"subject","=Текст"}});
    Obj validStudent=alice;
    validStudent["login"]="csvtest";
    validStudent["code"]="C555";
    Obj badStudent=validStudent;
    badStudent["login"]="csvbad";
    badStudent["code"]="---";
    denied(admin,"import",{{"rows",Arr{validStudent,badStudent}}});
    check(admin.call("directory")["users"].toArray().size()==5,"Часть ошибочного импорта записалась");
    admin.call("addUser",second);
    second["login"]="second.admin";
    denied(admin,"addUser",second);
    Client another;
    auto firstLogin=another.call("login",{{"login","second.admin"},{"password",second["password"]}});
    check(firstLogin["role"]=="admin" && firstLogin["reset"].toBool(),"Нет смены временного пароля");
    denied(another,"directory");
    Obj third=second;
    third["login"]="third.admin";
    denied(another,"addUser",third);
    another.call("changePassword",{{"oldPassword",second["password"]},{"password",secrets["second"]}});
    check(another.call("directory")["users"].toArray().size()==6,"Нет доступа у второго администратора");
    denied(another,"setEnabled",{{"login","admin"},{"enabled",false}});
    denied(admin,"resetPassword",{{"login","second.admin"},{"password",secret()}});
    another.call("logout");
    phase="план и проверка изменений журнала";
    auto p=request(teacher,id,{{"plan",plan()}});
    denied(student,"savePlan",p);
    denied(admin,"savePlan",p);
    auto invalidPlan=plan();
    invalidPlan["works"]=Arr{work("=Сумма",40,true)};
    denied(teacher,"savePlan",request(teacher,id,{{"plan",invalidPlan}}));
    teacher.call("savePlan",p);
    denied(teacher,"savePlan",p);
    auto same=request(teacher,id,{{"plan",plan()}});
    check(teacher.call("savePlan",same)["revision"]==same["revision"],"Повторное сохранение плана изменило журнал");
    auto row=record(journal(teacher,id),"A001");
    check(row["forecast"].isNull() && row["percent"].isNull(),"В новом журнале уже есть оценки");
    phase="оценки";
    const Obj pending{{"state","pending"},{"points",QJsonValue::Null}};
    auto scores=request(teacher,id,{{"code","A001"},{"scores",Arr{mark(30),mark(0),pending}}});
    auto invalid=scores;
    invalid["scores"]=Arr{mark(41),mark(0),pending};
    denied(teacher,"saveScores",invalid);
    denied(student,"saveScores",scores);
    denied(admin,"saveScores",scores);
    teacher.call("saveScores",scores);
    teacher.call("saveScores",request(teacher,id,{{"code","A002"},{"scores",Arr{mark(40),mark(20),mark(30)}}}));
    teacher.call("finalize",request(teacher,id,{{"code","A002"}}));
    check(record(journal(teacher,id),"A002")["final"].toInt()==5,"Неверная итоговая оценка");
    teacher.call("unfinalize",request(teacher,id,{{"code","A002"}}));
    phase="посещаемость";
    const auto today=QDate::currentDate().toString(Qt::ISODate);
    denied(teacher,"addLesson",request(teacher,id,{{"date",today},{"topic","=A1"},{"type","Лекция"}}));
    denied(teacher,"addLesson",request(teacher,id,{{"date",today},{"topic","Тема"},{"type","Произвольный"}}));
    teacher.call("addLesson",request(teacher,id,{{"date",QDate::currentDate().addDays(-1).toString(Qt::ISODate)},
                                                {"topic","Защита данных"},{"type","Лекция"}}));
    Arr visits{Obj{{"code","A001"},{"attendance",Arr{"present"}}},Obj{{"code","A002"},{"attendance",Arr{"excused"}}}};
    auto attendance=request(teacher,id,{{"rows",visits}});
    denied(student,"saveAttendanceBatch",attendance);
    teacher.call("saveAttendanceBatch",attendance);
}
void checkPass(Client& admin,Client& teacher,Client& student) {
    phase="зачётная дисциплина";
    std::unique_ptr<QWidget> panelAdmin(adminPanel(admin));
    bool choiceVerified=false;
    for(auto button:panelAdmin->findChildren<QPushButton*>()) {
        if(button->text()!="Назначить дисциплину") continue;
        QTimer::singleShot(0,panelAdmin.get(),[&]{
            auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog) return;
            auto box=dialog->findChild<QComboBox*>("controlType");
            choiceVerified=box && box->currentIndex()==-1 && box->count()==2 &&
                            box->itemText(0)=="Экзамен" && box->itemText(1)=="Зачёт";
            dialog->reject();
        });
        button->click();
        break;
    }
    check(choiceVerified,"Не проверен выбор формы контроля администратором");
    Obj courseData{{"subject","Криптография"},{"group","АБ-521"},{"year",2027},{"term",4},{"teacher","teacher"}};
    denied(admin,"addCourse",courseData);
    courseData["control"]="pass";
    int id=admin.call("addCourse",courseData)["id"].toInt();
    check(id>0 && journal(student,id)["control"]=="pass","Форма контроля не сохранилась");
    denied(teacher,"savePlan",request(teacher,id,{{"plan",plan()}}));
    Obj one{{"pass",80},{"works",Arr{work("Практикум",50,true)}}};
    teacher.call("savePlan",request(teacher,id,{{"plan",one}}));
    for(int n:{39,40}) {
        Obj score{{"code","A001"},{"scores",Arr{mark(n)}}};
        teacher.call("saveScores",request(teacher,id,score));
        auto forecast=record(journal(student,id),"A001").value("grade");
        check(forecast.isBool() && forecast.toBool()==(n>=40),"Неверный прогноз зачёта");
        teacher.call("finalize",request(teacher,id,{{"code","A001"}}));
        auto saved=record(journal(student,id),"A001").value("final");
        check(saved==forecast,"Зачёт записан как оценка");
        denied(teacher,"saveScores",request(teacher,id,score));
        std::unique_ptr<QWidget> panel(academic(student,"student"));
        auto report=testReport(panel.get(),false);
        check(report.contains("Зачёт") && report.contains(n==39?"Не зачтено":"Зачтено"),"Неверный текст зачёта в TSV");
        if(n==39) teacher.call("unfinalize",request(teacher,id,{{"code","A001"}}));
    }
    denied(admin,"closeCourse",request(teacher,id));
    teacher.call("saveScores",request(teacher,id,{{"code","A002"},{"scores",Arr{mark(0)}}}));
    teacher.call("finalize",request(teacher,id,{{"code","A002"}}));
    auto failed=record(journal(teacher,id),"A002").value("final");
    check(failed.isBool() && !failed.toBool(),"Нет подтверждённого незачёта");
    auto revision=journal(teacher,id).value("revision");
    admin.call("closeCourse",{{"course",id},{"revision",revision}});
    check(record(journal(student,id),"A001")["final"].toBool(),"Потерян зачёт после закрытия");
    std::cout<<"Проверен обязательный выбор формы контроля, зачёт при 40 из 50, незачёт при 39 и текст в TSV."<<std::endl;
}
void reports(QWidget& view) {
    for (bool works:{false,true}) {
        auto bytes=testReport(&view,works);
        auto lines=bytes.trimmed().split('\n');
        check(bytes.startsWith("\xef\xbb\xbf") && lines.size()==(works?4:3),"Неверное количество строк TSV или кодировка");
        for (auto line:lines) check(line.count('\t')==(works?11:13),"Нарушена структура TSV");
        check(bytes.contains("Учебный год\tСеместр") && bytes.contains("2026/2027\t3\n"),"Выгрузка не содержит год и семестр");
        check(bytes.contains("A001")!=works && bytes.contains("A002")!=works && bytes.contains("Учебный студент")!=works,
              "Ошибка состава персональных полей в выгрузке");
        auto name=works?"works.tsv":"students.tsv";
        if (phase=="seed") writeFile(name,bytes);
        else check(readFile(path(name))==bytes,"Содержимое выгрузки изменилось после перезапуска");
    }
}
#include "test_dialogs.h"
#include "test_journal.h"

void checkAll(QString mode,Client& admin,Client& teacher,Client& student,const Obj& secrets) {
    phase="проверка результатов";
    int id=course(student);
    auto data=journal(student,id);
    check(QDate::fromString(data["asOf"].toString(),Qt::ISODate).isValid(),"Сервер не передал дату расчёта");
    check(data["rows"].toArray().size()==1,"Показан чужой результат");
    auto row=record(data,"A001");
    check(row["earned"].toInt()==30 && row["forecast"].toDouble()==50 && row["ceiling"].toInt()==70 &&
          row["percent"].toDouble()==100 && row["risk"]=="высокий","Ошибка прогноза, риска или посещаемости");
    auto scores=row["scores"].toArray();
    check(scores.size()==3 && scores.at(1).toObject()["points"].toInt(-1)==0 &&
          scores.at(2).toObject()["points"].isNull(),"Смешаны нулевая оценка и отсутствие проверки");
    auto directory=admin.call("directory");
    check(directory["users"].toArray().size()==6 && !directory["audit"].toArray().isEmpty(),"Ошибка аудита");
    for(auto key:{"admin","teacher","alice","second"})
        check(!QJsonDocument(directory).toJson().contains(secrets[key].toString().toUtf8()),"Пароль попал в справочник");
    phase="окна трёх ролей";
    std::unique_ptr<QWidget> a(adminPanel(admin)),t(academic(teacher,"teacher")),s(academic(student,"student"));
    for (auto* window:{a.get(),t.get(),s.get()}) {
        window->resize(1400,850);
        window->show();
        QApplication::processEvents();
        check(window->isVisible() && !window->grab().isNull(),"Окно не отображается");
        window->hide();
    }
    checkAdminForm(*a,*t,*s,admin);
    phase=mode;
    for (QString kind:{"students","works","risk"})
        teacher.call("export",request(teacher,id,{{"kind",kind}}));
    denied(student,"export",request(student,id,{{"kind","works"}}));
    student.call("export",request(student,id,{{"kind","students"}}));
    reports(*t);
    checkReports(t.get(),s.get());
    check(journal(student,id)==data,"Моделирование изменило журнал");
    guiExports(mode,teacher,id,*t,*s);
    if(mode=="verify") {
        phase="проверка окончательных оценок и блокировки";
        denied(teacher,"savePlan",request(teacher,id,{{"plan",plan()}}));
        auto saved=record(journal(teacher,id),"A002")["scores"].toArray();
        teacher.call("finalize",request(teacher,id,{{"code","A002"}}));
        denied(teacher,"saveScores",request(teacher,id,{{"code","A002"},{"scores",saved}}));
        teacher.call("unfinalize",request(teacher,id,{{"code","A002"}}));
        denied(teacher,"saveAttendance",request(teacher,id,{{"code","A001"},{"attendance",Arr{"unknown"}}}));
        denied(teacher,"export",{{"course",id},{"kind","students"},{"revision",-1}});
        denied(student,"move",{{"code","A001"},{"fromGroup","АБ-521"},{"group","АБ-522"}});
        Client guest;
        denied(guest,"courses");
        for(int i=0;i<5;++i)
            check(!guest.call("login",{{"login","bob"},{"password",secret()}})["ok"].toBool(),"Некорректный вход");
        bool locked=false;
        for(auto item:admin.call("directory")["users"].toArray())
            if(item.toObject()["login"]=="bob") locked=item.toObject()["locked"].toBool();
        check(locked,"Не заблокирован вход после пяти ошибок");
        admin.call("unlock",{{"login","bob"}});
        checkPass(admin,teacher,student);
        phase="перевод и отзыв доступа";
        admin.call("move",{{"code","A002"},{"fromGroup","АБ-521"},{"group","АБ-522"}});
        check(journal(teacher,id)["rows"].toArray().size()==1,"Студент остался в старой группе");
        admin.call("move",{{"code","A002"},{"fromGroup","АБ-522"},{"group","АБ-521"}});
        check(record(journal(teacher,id),"A002")["earned"].toInt()==90,"Потеряны результаты после перевода");
        for(auto code:{"A001","A002"})
            teacher.call("finalize",request(teacher,id,{{"code",code}}));
        auto revision=journal(teacher,id).value("revision");
        admin.call("assign",{{"course",id},{"revision",revision},{"teacher","other"}});
        check(!admin.call("sessions")["users"].toArray().contains("teacher"),"Сеансы прежнего преподавателя ещё открыты");
        denied(teacher,"heartbeat");
        denied(teacher,"journal",{{"course",id}});
        Client previous;
        login(previous,"teacher",secrets["teacher"].toString(),"teacher");
        denied(previous,"journal",{{"course",id}});
        check(previous.call("courses")["rows"].toArray().isEmpty(),"Снятая дисциплина доступна после нового входа");
        admin.call("setEnabled",{{"login","alice"},{"enabled",false}});
        denied(student,"heartbeat");
        Client fresh;
        check(!fresh.call("login",{{"login","alice"},{"password",secrets["alice"]}})["ok"].toBool(),
              "Вход заблокированного пользователя");
        admin.call("setEnabled",{{"login","alice"},{"enabled",true}});
        Client activeStudent;
        login(activeStudent,"alice",secrets["alice"].toString(),"student");
        denied(admin,"setEnabled",{{"login","alice"},{"enabled",true}});
        activeStudent.call("heartbeat");
        auto temporary=secret();
        admin.call("resetPassword",{{"login","alice"},{"password",temporary}});
        login(fresh,"alice",secret(),"student",temporary);
        auto cursor=admin.call("courses")["rows"].toArray().last().toObject();
        admin.call("closeCourse",{{"course",id},{"revision",cursor["revision"]}});
        admin.call("archive",{{"group","АБ-521"}});
        check(record(journal(fresh,id),"A001")["earned"].toInt()==30,"Архивирование скрыло результаты");
        auditData(admin,previous,secrets);
        auditEdge(admin,previous,secrets);
        auditRepeat(admin,previous);
    }
    admin.call("logout");
    denied(admin,"directory");
}
}

int main(int argc,char** argv) {
    umask(0077);
    QApplication app(argc,argv);
    QTimer watchdog;
    QObject::connect(&watchdog,&QTimer::timeout,[]{
        if(!guiCheck && QApplication::activeModalWidget()) {
            std::cerr << "Окно ошибки в автоматическом сценарии" << std::endl;
            std::_Exit(1);
        }
    });
    watchdog.start(200);
    try {
        check(argc==2,"Укажите seed или verify");
        QString mode=QString::fromLatin1(argv[1]);
        Client admin,teacher,student;
        Obj passwords;
        if(mode=="seed") {
            passwords={{"admin",secret()},{"teacher",secret()},{"alice",secret()},{"second",secret()}};
            writeFile("fixture.json",QJsonDocument(passwords).toJson());
            create(admin,teacher,student,passwords);
        } else {
            check(mode=="verify","Недопустимый этап проверки");
            phase="повторный вход";
            passwords=QJsonDocument::fromJson(readFile(path("fixture.json"))).object();
            Client second;
            login(second,"Second.Admin",passwords["second"].toString(),"admin");
            check(second.call("directory")["users"].toArray().size()==6,"Пропали пользователи после перезапуска");
            second.call("logout");
            login(admin,"admin",passwords["admin"].toString(),"admin");
            login(teacher,"teacher",passwords["teacher"].toString(),"teacher");
            login(student,"alice",passwords["alice"].toString(),"student");
        }
        checkAll(mode,admin,teacher,student,passwords);
        std::cout << mode.toStdString() << " — проверены роли, журнал, прогноз, посещаемость и две выгрузки TSV" << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << phase.toStdString() << " — " << e.what() << std::endl;
        return 1;
    }
}
