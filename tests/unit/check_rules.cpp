#include "analysis.h"
#include "input.h"
#include "course_rules.h"
#include <iostream>

namespace {
QJsonObject work(int i,int max,bool required=false,QString due={}) {
    return {{"name","Работа "+QString::number(i)},{"type","Лабораторная"},
            {"max",max},{"due",due.isNull()?QString(""):due},{"required",required}};
}

QJsonObject result(int n) {return {{"state","graded"},{"points",n}};}

QJsonObject assess(const QJsonArray& works,const QJsonArray& scores,const QJsonArray& attendance={},int final=0) {
    auto plan=checkedPlan({{"pass",60},{"good",70},{"excellent",85},{"works",works}});
    QJsonObject row{{"scores",checkedScores(scores,works)},{"attendance",attendance}};
    if(final) row["final"]=final;
    return analyze(row,plan,int(attendance.size()));
}

template<typename F>
void rejected(F fn) {
    try {fn();} catch(const std::invalid_argument&) {return;}
    throw std::runtime_error("Ошибочные данные приняты");
}
}

void checkInputs()
{
    check(Input::fullName("  Петрова-Соколова   Анна  ") == "Петрова-Соколова Анна", "Пробелы в ФИО");
    for (QString name : {"О’Нил Анна", "Иванов И.И.", "Иванов И. И.", "D'Angelo Marco", "Ёлкин Пётр"})
        check(Input::fullName(name) == name, "Корректное ФИО");
    for (QString name : {"", "Иванов", "Иванов 23", "Ивaнов Иван", "Иванов И..", "Иванов -Иван",
                         "Пётр\tИванов", "А А", "Иванов 👾", "Иванов Анна--Мария", "Пётр\nИванов"})
        rejected([&]{ Input::fullName(name); });
    rejected([]{ Input::fullName("Сидоров " + QString(113, 'x')); });
    check(Input::login("  Ivan.IV-2_5 ") == "ivan.iv-2_5", "Регистр логина");
    check(Input::login(QString(32, 'z')).size() == 32, "Предельный логин");
    for (QString value : {".._", "123", "ab", "ab.", "a..b", "имя", "ab c", "abc\n", "-abc", "A_-1"})
        rejected([&]{ Input::login(value); });
    rejected([]{ Input::login(QString(33, 'a')); });
    check(Input::studentCode("A-01_2") == "A-01_2", "Номер зачётной книжки");
    for (QString code : {"", "_", "ABC", "A 1", "A1-", "А001", "0--1"})
        rejected([&]{ Input::studentCode(code); });
    check(Input::group(" АБ-521 ") == "АБ-521", "Название группы");
    for (QString group : {"...", "АБ--5", "=5", "АБ\n521", "Группа!"})
        rejected([&]{ Input::group(group); });
    check(Input::subject("Программирование на C++") == "Программирование на C++", "Название курса");
    check(Input::workName("ЛР  1") == "ЛР  1", "Внутренние пробелы в названии");
    check(Input::topic("TCP/IP (IPv6)") == "TCP/IP (IPv6)", "Тема занятия");
    for (QString value : {"", "=SUM(A1)", "@test", "<b>Тема</b>", "123", "Тема\t1", "🙂"})
    {
        rejected([&]{ Input::topic(value); });
        rejected([&]{ Input::subject(value); });
        rejected([&]{ Input::workName(value); });
    }
    rejected([]{ Input::subject(QString(101, 'a')); });
    rejected([]{ Input::topic(QString(161, 'a')); });
    rejected([]{ Input::workName(QString(121, 'a')); });
    check(Input::password(QString(36, QChar(0x0410))).toUtf8().size() == 72, "Граница пароля");
    rejected([]{ Input::password(QString(37, QChar(0x0410))); });
    rejected([]{ Input::password("     short     "); });
    rejected([]{ Input::password("0123456789\n"); });
    auto bad = work(1, 10);
    bad["type"] = "Лишний тип";
    rejected([&]{ assess({bad}, {result(1)}); });
}

int main() {
    try {
        checkInputs();
        QString yesterday=QDate::currentDate().addDays(-1).toString(Qt::ISODate);
        QJsonObject pending{{"state","pending"},{"points",QJsonValue::Null}};
        QJsonObject submitted{{"state","submitted"},{"points",QJsonValue::Null}};
        QJsonObject revision{{"state","revision"},{"points",QJsonValue::Null}};
        QJsonArray set{work(1,80),work(2,20,true,yesterday)};
        auto late=assess(set,{result(75),revision});
        check(late["required"]==1 && late["risk"]=="высокий" && late["grade"]==2 &&
              late["ceiling"]==75,"Просроченная обязательная работа");
        auto review=assess(set,{result(75),submitted});
        check(review["ceiling"]==95 && review["forecast"].toDouble()==93.75 &&
              review["risk"]=="низкий" && review["required"]==1,"Работа на проверке");
        auto low=assess(set,{result(55),pending});
        check(low["risk"]=="критический" && low["ceiling"]==55,"Не достижим порог");
        QJsonArray single{work(1,100)};
        for(int n:{0,59,60,69,70,84,85,100}) {
            int grade=n<60?2:n<70?3:n<85?4:5;
            auto actual=assess(single,{result(n)});
            check(actual["calculated"].toInt()==grade && actual["grade"].toInt()==grade,"Порог оценки");
        }
        check(assess({work(1,7)},{result(4)})["grade"]==2,"Округление порога");
        check(assess({work(1,7)},{result(5)})["grade"]==4,"Нестандартный максимум");
        auto none=assess(single,{pending},{""});
        check(none["risk"]=="нет данных" && none["percent"].isNull() && none["grade"].isNull(),"Пустой журнал");
        auto allowed=assess(single,{result(90)},{"excused","present",""});
        check(allowed["risk"]=="низкий" && allowed["percent"]==50,"Уважительный пропуск");
        auto missed=assess(single,{result(90)},{"absent","present",""});
        check(missed["risk"]=="средний" && missed["percent"]==50,"Пропуск занятия");
        QJsonArray four{work(1,10),work(2,20),work(3,30),work(4,40)};
        auto fall=assess(four,{result(10),result(20),result(21),result(28)});
        check(fall["trend"]=="снижение" && fall["risk"]=="средний" && fall["labs"]==4,"Снижение успеваемости");
        check(assess(four,{result(5),result(10),result(30),result(40)})["trend"]=="рост","Рост успеваемости");
        auto closed=assess({work(1,70),work(2,30)},{result(65),pending},{},3);
        check(closed["grade"]==3 && closed["ceiling"]==65 && closed["forecast"]==65,"Закрытая ведомость");
        rejected([&]{assess(single,{result(-1)});});
        rejected([&]{assess(single,{result(101)});});
        rejected([&]{assess({work(1,5),work(1,10)},{pending,pending});});
        rejected([&]{assess({work(1,5,false,"2026-02-29")},{pending});});
        rejected([&]{assess(single,{QJsonObject{{"state","submitted"},{"points",0}}});});
        QJsonObject lab = work(2, 20, true);
        lab["minimum"] = 12;
        QJsonArray course{work(1, 80), lab};
        QJsonObject failed = assess(course, {result(75), result(11)});
        check(failed["calculated"] == 2 && failed["grade"] == 2 && failed["risk"] == "высокий" &&
              failed["reason"].toString().contains("Работа 2"), "Пропущен обязательный минимум");
        QJsonObject passed = assess(course, {result(75), result(12)});
        check(passed["calculated"] == 5 && passed["grade"] == 5 && !passed.contains("minimumWarning"),
              "Не принята нижняя граница");
        QJsonObject waiting = assess(course, {result(75), submitted});
        check(waiting["grade"] == 5 && waiting.contains("finalBlock"), "Работа на проверке принята за ноль");
        for (QJsonValue invalid : QJsonArray{-1, 0, 21, 1.5, "12", true, QJsonValue::Null})
        {
            lab["minimum"] = invalid;
            rejected([&] { assess({lab}, {result(17)}); });
        }
        lab["required"] = false;
        lab["minimum"] = 5;
        rejected([&] { assess({lab}, {result(17)}); });
        QJsonObject legacy{{"pass", 60}, {"works", QJsonArray{work(1,80,true), work(2,20,true)}}};
        QJsonObject oldRow{{"scores", QJsonArray{result(60), result(0)}}};
        check(analyze(oldRow, legacy, 0, false)["calculated"].toBool(), "Изменился расчёт старого плана");
        std::vector<Work> works{
            {"А", "Тест", 20, 0, false, {}},
            {"Б", "Тест", 10, 4, true, {}},
            {"В", "Тест", 10, 6, true, {}}
        };
        check(suggestPoints(works, {0, 1, 2}, 2) == std::vector<int>{0, 4, 6}, "Не выделены минимумы");
        check(suggestPoints(works, {0, 1, 2}, 12) == std::vector<int>{0, 6, 6}, "Изменился порядок равных работ");
        check(suggestPoints(works, {0, 1, 2}, 25) == std::vector<int>{5, 10, 10}, "Рано выбрана необязательная работа");
        check(suggestPoints(works, {0, 2}, 90) == std::vector<int>{20, 0, 10}, "Затронута недоступная работа");
        check(suggestPoints(works, {}, 15) == std::vector<int>{0, 0, 0}, "Выданы баллы без доступных работ");
        QJsonArray mixed{work(1, 3), work(2, 6), work(3, 5), work(4, 15)};
        check(assess(mixed, {result(1), result(4), result(3), result(9)})["trend"] == "рост",
              "Ровно плюс 10 процентных пунктов");
        check(assess(mixed, {result(1), result(4), result(2), result(6)})["trend"] == "снижение",
              "Ровно минус 10 процентных пунктов");
        std::cout << "Проверены подбор баллов и динамика для разных максимумов." << std::endl;
        std::cout << "Проверены минимумы, границы и чтение сохранённых планов." << std::endl;
        std::cout<<"Проверены пороги, сроки, состояния работ, посещаемость, риск, динамика и итог."<<std::endl;
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<std::endl;
        return 1;
    }
}
