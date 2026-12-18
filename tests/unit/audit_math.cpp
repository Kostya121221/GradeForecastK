#include "analysis.h"
#include <cmath>
#include <iostream>

namespace {
int checks=0, failed=0;

void test(bool ok,const QString& name) {
    ++checks;
    if(ok) return;
    ++failed;
    std::cerr<<"FAIL "<<name.toStdString()<<'\n';
}

template<typename F>
void reject(const QString& name,F action) {
    bool caught=false;
    try { action(); } catch(const std::invalid_argument&) { caught=true; }
    test(caught,name);
}

QJsonObject work(int id,int max,bool required=false,QString due="",QString type="Лабораторная") {
    return {{"name",QString("Работа %1").arg(id)},{"type",type},{"max",max},{"required",required},{"due",due}};
}

QJsonObject score(int n) {return {{"state","graded"},{"points",n}};}
QJsonObject openWork(const QString& state="pending") {return {{"state",state},{"points",QJsonValue::Null}};}
QJsonObject plan(const QJsonArray& works,bool exam=true,int pass=60) {
    QJsonObject p{{"works",works},{"pass",pass}};
    if(exam) {p["good"]=70;p["excellent"]=85;}
    return checkedPlan(p,exam);
}

QJsonObject result(const QJsonObject& p,const QJsonArray& scores,const QJsonArray& attendance={},QJsonValue final=QJsonValue::Null) {
    QJsonObject row{{"scores",checkedScores(scores,p["works"].toArray())},{"attendance",attendance},{"final",final}};
    return analyze(row,p,int(attendance.size()),p.contains("good"));
}

bool near(double actual,double expected) {return std::abs(actual-expected)<1e-8;}

void grades() {
    int before=checks;
    for(int max:{1,2,3,7,10,19,23,47,50,73,99,100,101,299,1000}) {
        QJsonArray works{work(1,max,true)};
        auto exam=plan(works);
        for(int n=0;n<=max;++n) {
            int pct=n*100/max;
            int expected=pct<60?2:pct<70?3:pct<85?4:5;
            auto r=result(exam,{score(n)});
            test(r["grade"]==expected && r["calculated"]==expected && r["forecast"]==n &&
                 r["ceiling"]==n && r["coverage"]==100 && r["required"]==0,
                 QString("Экзамен %1 из %2").arg(n).arg(max));
        }
        for(int pass:{1,17,50,60,67,80,99,100}) {
            auto credit=plan(works,false,pass);
            for(int n=0;n<=max;++n) {
                auto r=result(credit,{score(n)});
                bool expected=n*100>=pass*max;
                test(r["grade"].isBool() && r["grade"].toBool()==expected &&
                     r["calculated"].isBool() && r["calculated"].toBool()==expected,
                     QString("Зачёт %1 из %2, порог %3").arg(n).arg(max).arg(pass));
            }
        }
    }
    std::cout<<"Пороги и итог: "<<checks-before<<'\n';
}

void forecast() {
    int before=checks;
    auto today=QDate::currentDate();
    for(int day:{-1,0,1}) for(bool required:{false,true})
    for(QString state:{"pending","revision","submitted"}) for(bool exam:{false,true})
    for(int n:{0,1,16,30,31,37}) {
        auto p=plan({work(1,37),work(2,13,required,today.addDays(day).toString(Qt::ISODate))},exam);
        auto r=result(p,{score(n),openWork(state)});
        bool late=day<0 && state!="submitted";
        int upper=n+(late?0:13);
        int numerator=n*(late?37:50);
        int possible=required && late?0:numerator/37;
        int expected=possible<30?2:possible<35?3:possible<43?4:5;
        bool ok=exam?r["grade"].toInt()==expected:r["grade"].isBool() && r["grade"].toBool()==(possible>=30);
        QString risk=upper<30?"критический":possible<30?"высокий":possible<35?"средний":"низкий";
        test(ok && r["risk"]==risk && r["earned"]==n && r["ceiling"]==upper &&
             r["required"]==int(required) && r["coverage"]==74 &&
             near(r["forecast"].toDouble(-1),numerator/37.0),
             QString("Срок %1, обязательность %2, статус %3, экзамен %4, баллы %5").arg(day).arg(required).arg(state).arg(exam).arg(n));
    }
    auto p=plan({work(1,40,true),work(2,20),work(3,40)});
    auto empty=analyze({},p,2);
    test(empty["forecast"].isNull() && empty["grade"].isNull() && empty["percent"].isNull() &&
         empty["scores"].toArray().size()==3 && empty["attendance"].toArray().size()==2,"Пустой журнал");
    auto r=result(p,{score(30),score(0),openWork()});
    test(r["forecast"]==50 && r["ceiling"]==70 && r["labs"]==1 && r["risk"]=="высокий","Контрольный пример");
    auto absent=result(p,{score(30),openWork(),openWork()});
    test(absent["forecast"]==75 && absent["ceiling"]==90,"Ноль и отсутствие оценки");
    auto credit=plan({work(1,80),work(2,20)},false);
    for(bool passed:{false,true}) {
        int n=passed?60:59;
        auto closed=result(credit,{score(n),openWork()},{},QJsonValue(passed));
        test(closed["grade"].isBool() && closed["grade"].toBool()==passed && closed["forecast"]==n &&
             closed["ceiling"]==n && closed["risk"]==(passed?"низкий":"высокий"),"Подтверждённый зачёт");
    }
    QJsonArray works,scores;
    for(int i=1;i<=30;++i) {
        works.append(work(i,1000));
        scores.append(score(1000));
    }
    auto max=result(plan(works),scores);
    test(max["grade"]==5 && max["earned"]==30000 && max["labs"]==30,"Максимум плана");
    works.append(work(31,1));
    reject("31 работа",[&]{plan(works);});
    std::cout<<"Прогноз и сроки: "<<checks-before<<'\n';
}

void attendance() {
    int before=checks;
    auto p=plan({work(1,100)});
    for(int present=0;present<=5;++present) for(int missed=0;missed<=5;++missed)
    for(int excused=0;excused<=5;++excused) {
        QJsonArray marks{"",""};
        for(int i=0;i<present;++i) marks.append("present");
        for(int i=0;i<missed;++i) marks.append("absent");
        for(int i=0;i<excused;++i) marks.append("excused");
        auto r=result(p,{score(90)},marks);
        int marked=present+missed+excused;
        bool percent=marked?near(r["percent"].toDouble(-1),100.0*present/marked):r["percent"].isNull();
        test(percent && r["risk"]==(missed*4>marked?"средний":"низкий") && r["calculated"]==5,
             QString("Посещаемость +%1 Н%2 У%3").arg(present).arg(missed).arg(excused));
    }
    auto four=plan({work(1,15),work(2,15),work(3,15),work(4,15)});
    auto fall=result(four,{score(15),score(14),score(13),score(13)});
    auto growth=result(four,{score(0),score(4),score(0),score(7)});
    test(fall["trend"]=="снижение" && fall["risk"]=="средний","Снижение ровно на 10 п.п. при 15,14,13,13 из 15");
    test(growth["trend"]=="рост","Рост ровно на 10 п.п. при 0,4,0,7 из 15");
    std::cout<<"Посещаемость и динамика: "<<checks-before<<'\n';
}

void trendSweep() {
    int before=checks,fall=0,rise=0,other=0,at=0;
    for(int max:{5,10,15,20}) {
        auto p=plan({work(1,max),work(2,max),work(3,max),work(4,max)});
        for(int a=0;a<=max;++a) for(int b=0;b<=max;++b)
        for(int c=0;c<=max;++c) for(int d=0;d<=max;++d) {
            int diff=50*(c+d-a-b);
            QString expected=diff<=-10*max?"снижение":diff>=10*max?"рост":"стабильно";
            if(std::abs(diff)==10*max) ++at;
            auto actual=result(p,{score(a),score(b),score(c),score(d)})["trend"].toString();
            ++checks;
            if(actual!=expected) {
                ++failed;
                if(diff==-10*max) ++fall;
                else if(diff==10*max) ++rise;
                else ++other;
            }
        }
    }
    std::cout<<"SWEEP: "<<checks-before<<", на границах "<<at<<", ошибки -10: "<<fall<<", +10: "<<rise<<", вне границ: "<<other<<std::endl;
}
void input() {
    int before=checks;
    for(int max:{-1,0,1001}) reject("Недопустимый максимум",[&]{plan({work(1,max)});});
    for(int pass:{0,101}) reject("Порог зачёта",[&]{plan({work(1,10)},false,pass);});
    reject("Совпали пороги экзамена",[]{plan({work(1,10)},true,70);});
    reject("Нет работ",[]{plan({});});
    reject("Повтор названия",[]{plan({work(1,1),work(1,2)});});
    for(QString due:{"2026-02-29","2026-04-31","2026-13-01","01.12.2026"})
        reject("Дата "+due,[&]{plan({work(1,10,false,due)});});
    for(QString type:{"Экзамен"," Экзамен "})
        reject("В зачётном плане тип работы «"+type+"»",[&]{plan({work(1,10,false,"",type)},false);});
    QJsonArray works{work(1,5)};
    for(QJsonValue points:QJsonArray{-1,6,0.5,"1",false,QJsonValue::Null})
        reject("Некорректный балл",[&]{checkedScores({QJsonObject{{"state","graded"},{"points",points}}},works);});
    for(QString state:{"pending","revision","submitted"})
        reject("Балл без оценки",[&]{checkedScores({QJsonObject{{"state",state},{"points",0}}},works);});
    reject("Нет баллов в запросе",[&]{checkedScores({},works);});
    reject("Лишний балл",[&]{checkedScores({score(0),score(5)},works);});
    reject("Лишний статус",[&]{checkedScores({openWork("other")},works);});
    std::cout<<"Проверка ввода: "<<checks-before<<'\n';
}
}

int main() {
    try {grades();forecast();attendance();input();trendSweep();}
    catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 2;}
    std::cout<<"Итого "<<checks<<", отклонений "<<failed<<'\n';
    return failed?1:0;
}
