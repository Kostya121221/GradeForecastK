void auditData(Client& admin,Client& teacher,const Obj& secrets) {
    int passed=0;
    auto expect=[&](bool ok,const char* why){check(ok,why);++passed;};
    auto reject=[&](Client& api,const QString& op,Obj args){
        denied(api,op,args);
        ++passed;
    };
    auto directory=[&](){return admin.call("directory");};
    auto users=[&](){return directory()["users"].toArray();};
    phase="аудит границ и целостности справочника";
    admin.call("addGroup",{{"group","Аудит А"}});
    admin.call("addGroup",{{"group","Аудит Б"}});
    reject(admin,"addGroup",{{"group","Аудит А"}});
    reject(admin,"addGroup",{{"group","  "}});
    reject(admin,"addSubject",{{"subject","Криптография"}});
    reject(admin,"archive",{{"group","АБ-521"}});
    reject(admin,"setEnabled",{{"login","admin"},{"enabled",false}});
    reject(admin,"resetPassword",{{"login","admin"},{"password",secret()}});
    reject(admin,"import",{{"rows",Arr{}}});
    Arr tooMany;
    for(int i=0;i<51;++i) tooMany.append(Obj{});
    reject(admin,"import",{{"rows",tooMany}});
    auto tmp=secret();
    Obj first{{"login","one"},{"role","student"},{"code","C01"},{"group","Аудит А"},{"name","Студент Один"},{"password",tmp}};
    auto second=first;
    second["login"]=QString(32,'z');
    second["code"]="C02";
    second["name"]="Студент Два";
    auto count=users().size();
    for(auto invalid:QStringList{"ab",QString(33,'z'),"нет"}) {
        auto row=first;
        row["login"]=invalid;
        reject(admin,"addUser",row);
    }
    for(int width:{9,129}) {
        auto row=first;
        row["password"]=QString(width,'r');
        reject(admin,"addUser",row);
    }
    for(auto bad:QStringList{"АБ-521","Нет группы"}) {
        auto row=first;
        row["group"]=bad;
        reject(admin,"addUser",row);
    }
    auto same=second;
    same["code"]="C01";
    reject(admin,"import",{{"rows",Arr{first,same}}});
    expect(users().size()==count,"После неудачного импорта остались учётные записи");
    auto history=directory()["history"].toArray();
    for(auto v:history) check(v.toObject()["code"]!="C01","Нарушена атомарность импорта");
    ++passed;
    admin.call("import",{{"rows",Arr{first,second}}});
    expect(users().size()==count+2,"После импорта должны появиться две записи");
    reject(admin,"addUser",first);
    reject(admin,"move",{{"code","C01"},{"fromGroup","Аудит А"},{"group","Аудит А"}});
    reject(admin,"move",{{"code","C01"},{"fromGroup","Аудит А"},{"group","АБ-521"}});
    phase="проверка назначений и прав к журналу";
    Obj source{{"subject","Криптография"},{"group","Аудит А"},{"year",2000},{"term",1},{"control","exam"},{"teacher","teacher"}};
    for(int year:{1999,2101}) {
        auto bad=source;
        bad["year"]=year;
        reject(admin,"addCourse",bad);
    }
    for(int term:{0,13}) {
        auto bad=source;
        bad["term"]=term;
        reject(admin,"addCourse",bad);
    }
    for(auto name:{"admin","one"}) {
        auto bad=source;
        bad["teacher"]=name;
        reject(admin,"addCourse",bad);
    }
    auto other=source;
    other["group"]="Аудит Б";
    other["term"]=12;
    other["year"]=2100;
    other["control"]="pass";
    other["teacher"]="other";
    int id=admin.call("addCourse",source)["id"].toInt();
    int next=admin.call("addCourse",other)["id"].toInt();
    expect(id!=next && id>0 && next>0,"Не приняты границы учебного года и семестра");
    reject(admin,"addCourse",source);
    source["control"]="pass";
    reject(admin,"addCourse",source);
    Client student,peer;
    auto userPass=secret();
    login(student,"one",userPass,"student",tmp);
    login(peer,"teacher",secrets["teacher"].toString(),"teacher");
    expect(course(student)==id && course(teacher)==id,"Ошибка доступных курсов до перевода");
    expect(journal(student,id)["rows"].toArray().size()==1,"Студент видит чужую строку");
    expect(journal(teacher,id)["rows"].toArray().size()==2,"В журнале должны быть двое");
    reject(student,"journal",{{"course",next}});
    reject(teacher,"journal",{{"course",next}});
    reject(admin,"journal",{{"course",id}});
    reject(teacher,"addCourse",source);
    reject(student,"closeCourse",request(teacher,id));
    reject(student,"export",request(teacher,id,{{"kind","risk"}}));
    reject(student,"export",request(teacher,id,{{"kind","works"}}));
    reject(admin,"export",request(teacher,id,{{"kind","students"}}));
    phase="две открытые копии журнала";
    auto old=request(peer,id,{{"plan",plan()}});
    teacher.call("savePlan",old);
    reject(peer,"savePlan",old);
    auto baseline=journal(teacher,id);
    auto send=[&](const Arr& marks){return request(teacher,id,{{"code","C01"},{"scores",marks}});};
    const Obj pending{{"state","pending"},{"points",QJsonValue::Null}};
    const Obj submitted{{"state","submitted"},{"points",QJsonValue::Null}};
    for(auto values:QList<Arr>{{mark(-1),pending,pending},{mark(41),pending,pending},{mark(30),mark(21),pending},
                                  {mark(30),pending,mark(41)},{mark(30),pending},{pending,pending,pending,pending}}) {
        reject(teacher,"saveScores",send(values));
    }
    expect(journal(peer,id)==baseline,"Отклонённый ввод изменил журнал");
    teacher.call("saveScores",send(Arr{pending,mark(20),mark(40)}));
    check(record(journal(teacher,id),"C01")["finalBlock"]=="Сначала оцените обязательные работы.",
          "Не показана причина запрета итога при незакрытой обязательной работе");
    reject(teacher,"finalize",request(peer,id,{{"code","C01"}}));
    teacher.call("saveScores",send(Arr{mark(40),mark(20),submitted}));
    check(record(journal(teacher,id),"C01")["finalBlock"]=="Остались работы на проверке.",
          "Работа на проверке не блокирует подтверждение итога");
    reject(teacher,"finalize",request(peer,id,{{"code","C01"}}));
    auto stale=send(Arr{mark(30),mark(0),pending});
    peer.call("saveScores",send(Arr{mark(40),mark(20),mark(40)}));
    reject(teacher,"saveScores",stale);
    reject(admin,"closeCourse",stale);
    expect(record(journal(student,id),"C01")["earned"].toInt()==100,"Устаревший ввод затёр новый результат");
    teacher.call("finalize",request(teacher,id,{{"code","C01"}}));
    reject(peer,"finalize",request(peer,id,{{"code","C01"}}));
    expect(record(journal(student,id),"C01")["final"].toInt()==5,"Неверный результат за 100 баллов");
    phase="пакетное посещение и отмена при ошибке";
    Obj lesson{{"type","Лекция"},{"date",QDate::currentDate().addDays(-2).toString(Qt::ISODate)},{"topic","Тема 1"}};
    teacher.call("addLesson",request(peer,id,lesson));
    reject(teacher,"addLesson",request(peer,id,lesson));
    lesson["date"]=QDate::currentDate().addDays(2).toString(Qt::ISODate);
    reject(peer,"addLesson",request(peer,id,lesson));
    Obj item{{"code","C02"},{"attendance",Arr{"present"}}};
    auto otherItem=item;
    otherItem["code"]="C01";
    auto before=journal(peer,id);
    reject(peer,"saveAttendanceBatch",request(peer,id,{{"rows",Arr{item,item}}}));
    reject(peer,"saveAttendanceBatch",request(peer,id,{{"rows",Arr{item,otherItem}}}));
    expect(journal(teacher,id)==before,"Пакет сохранился частично");
    teacher.call("saveAttendance",request(peer,id,item));
    expect(record(journal(peer,id),"C02")["percent"].toInt()==100,"Посещение не сохранено");
    phase="история перевода, отзыв сеанса и архив";
    auto version=request(teacher,id,{{"kind","students"}});
    admin.call("move",{{"code","C01"},{"fromGroup","Аудит А"},{"group","Аудит Б"}});
    reject(teacher,"export",version);
    reject(teacher,"unfinalize",request(teacher,id,{{"code","C01"}}));
    expect(journal(teacher,id)["rows"].toArray().size()==1,"Переведённый студент остался у преподавателя");
    expect(record(journal(student,id),"C01")["final"].toInt()==5,"Итог старой группы потерян");
    auto newRow=record(journal(student,next),"C01");
    expect(newRow["earned"].toInt(-1)==0 && newRow["final"].isNull(),"Оценки попали в новую группу");
    admin.call("move",{{"code","C01"},{"fromGroup","Аудит Б"},{"group","Аудит А"}});
    expect(record(journal(teacher,id),"C01")["final"].toInt()==5,"Не восстановлен итог при возврате");
    int open=0,total=0;
    for(auto v:directory()["history"].toArray()) {
        auto entry=v.toObject();
        if(entry["code"]!="C01") continue;
        ++total;
        if(entry["until"].isNull()) ++open;
    }
    expect(open==1 && total==3,"Нарушена история зачисления");
    admin.call("setEnabled",{{"login","one"},{"enabled",false}});
    expect(!admin.call("sessions")["users"].toArray().contains("one"),"Отключённый сеанс не отозван сразу");
    reject(student,"heartbeat",{});
    reject(student,"journal",{{"course",id}});
    auto sessions=admin.call("sessions")["users"].toArray();
    expect(!sessions.contains("one"),"Сеанс отключённого пользователя остался в списке");
    admin.call("setEnabled",{{"login","one"},{"enabled",true}});
    reject(student,"journal",{{"course",id}});
    Client fresh;
    login(fresh,"one",userPass,"student");
    expect(record(journal(fresh,id),"C01")["earned"].toInt()==100,"Сброс доступа повредил баллы");
    reject(admin,"archive",{{"group","Аудит А"}});
    expect(record(journal(teacher,id),"C02")["final"].isNull(),"Отказ в архивации изменил журнал");
    teacher.call("saveScores",request(teacher,id,{{"code","C02"},{"scores",Arr{mark(0),pending,pending}}}));
    teacher.call("finalize",request(teacher,id,{{"code","C02"}}));
    admin.call("archive",{{"group","Аудит А"}});
    reject(teacher,"journal",{{"course",id}});
    expect(record(journal(fresh,id),"C01")["final"].toInt()==5,"Архив не сохранил итог");
    expect(teacher.call("courses")["rows"].toArray().isEmpty(),"Архивная группа осталась в работе преподавателя");
    fresh.call("logout");
    peer.call("logout");
    std::cout<<"Дополнительные проверки записей и прав: "<<passed<<" успешно."<<std::endl;
}
void auditEdge(Client& admin,Client& teacher,const Obj& secrets) {
    phase="интерфейс и пограничные случаи";
    for(auto g:{"Тест 1","Тест 2","Тест 3"}) admin.call("addGroup",{{"group",g}});
    auto tmp=secret();
    Obj first{{"login","edge01"},{"role","student"},{"code","X001"},{"group","Тест 1"},{"name","Студент Альфа"},{"password",tmp}};
    admin.call("addUser",first);
    Client stud;
    login(stud,"edge01",secret(),"student",tmp);
    Obj spec{{"subject","Криптография"},{"group","Тест 1"},{"year",2026},{"term",1},{"control","exam"},{"teacher","teacher"}};
    auto next=[&](int term,int a,int b){
        spec["term"]=term;
        int id=admin.call("addCourse",spec)["id"].toInt();
        Obj p=plan();
        p["works"]=Arr{work("Обязательная",a,true),work("Остаток",b,false)};
        teacher.call("savePlan",request(teacher,id,{{"plan",p}}));
        return id;
    };
    Obj blank{{"state","pending"},{"points",QJsonValue::Null}};
    auto grade=[&](int id,int n){
        teacher.call("saveScores",request(teacher,id,{{"code","X001"},{"scores",Arr{mark(n),blank}}}));
    };
    auto close=[&](int id){admin.call("closeCourse",request(teacher,id));};
    int a=next(1,40,60);
    grade(a,20);
    auto candidates=[&]{
        std::unique_ptr<QWidget> w(academic(teacher,"teacher"));
        auto table=w->findChild<QTableWidget*>("worksReport");
        check(table && table->rowCount()==2,"Нет второй работы");
        return table->item(1,7)->text();
    };
    check(candidates()=="1","Нет кандидата до подтверждения");
    auto confirm=[&](int id){teacher.call("finalize",request(teacher,id,{{"code","X001"}}));};
    confirm(a);
    auto r=record(journal(teacher,a),"X001");
    check(r["final"]==2 && r["ceiling"]==20 && candidates()=="0","После двойки осталась рекомендация");
    teacher.call("unfinalize",request(teacher,a,{{"code","X001"}}));
    check(candidates()=="1","После отмены подтверждения кандидат не вернулся");
    confirm(a);
    std::cout<<"Проверка отчёта по работам до подтверждения, после двойки и после отмены пройдена."<<std::endl;
    close(a);
    int b=next(2,21,8);
    grade(b,13);
    auto raw=record(journal(teacher,b),"X001");
    auto report=[&]{
        std::unique_ptr<QWidget> w(academic(teacher,"teacher"));
        return testReport(w.get(),false);
    };
    auto tsv=report();
    check(raw["forecast"].toDouble()>17.95 && raw["forecast"].toDouble()<18 && raw["risk"]=="высокий","Нарушена граница прогноза");
    check(tsv.contains("\t17,95\t") && tsv.contains("2026/2027\t2\n"),"Округление или семестр в TSV неверны");
    auto before=journal(teacher,b);
    denied(admin,"closeCourse",request(teacher,b));
    denied(admin,"archive",{{"group","Тест 1"}});
    check(before==journal(teacher,b),"Незавершённый журнал изменился при закрытии");
    confirm(b);
    close(b);
    denied(teacher,"journal",{{"course",b}});
    auto saved=record(journal(stud,b),"X001");
    check(saved["final"]==2 && saved["earned"]==13,"В закрытом курсе потеряны оценки");
    int c=next(3,21,8);
    grade(c,13);
    auto newer=report();
    check(tsv!=newer && newer.contains("2026/2027\t3\n"),"Выгрузки разных семестров не различаются");
    std::cout<<"Проверены точность прогноза 17,95 при пороге 18, защита закрытия и различие семестров."<<std::endl;
    auto second=first;
    second["login"]="edge02";
    second["code"]="X002";
    second["name"]="Студент Бета";
    admin.call("addUser",second);
    grade(c,21);
    teacher.call("saveScores",request(teacher,c,{{"code","X002"},{"scores",Arr{mark(0),blank}}}));
    {
        std::unique_ptr<QWidget> w(academic(teacher,"teacher"));
        w->resize(1024,700);
        w->show();
        QApplication::processEvents();
        auto table=w->findChild<QTableWidget*>("journal");
        auto search=w->findChild<QLineEdit*>();
        auto risk=w->findChild<QCheckBox*>();
        check(table && search && risk && table->rowCount()==2,"Не загружены элементы журнала");
        search->setText("X002");
        auto visible=[&]{
            QString s;
            for(int i=0;i<table->rowCount();++i) if(!table->isRowHidden(i))s+=table->item(i,1)->text();
            return s;
        };
        check(visible()=="X002","Фильтр по книжке");
        table->sortItems(2,Qt::AscendingOrder);
        QApplication::processEvents();
        check(visible()=="X002","Сортировка сбросила фильтр");
        search->clear();
        table->sortItems(2,Qt::DescendingOrder);
        check(visible()=="X001X002","Обратная сортировка по баллам");
        table->sortItems(2,Qt::AscendingOrder);
        check(visible()=="X002X001","Прямая сортировка по баллам");
        search->setText("Бета");
        check(visible()=="X002","Поиск по части ФИО");
        std::cout<<"Сортировка в обе стороны и поиск по ФИО и зачётной книжке проверены."<<std::endl;
        search->setText("несуществующий");
        check(visible().isEmpty(),"Пустой поиск");
        search->clear();
        risk->setChecked(true);
        check(visible()=="X002","Отбор группы риска");
        risk->setChecked(false);
        check(visible().size()==8,"Снятие фильтра");
        std::cout<<"UI: поиск, пустой результат, отбор и сброс проверены"<<std::endl;
    }
    grade(c, 13);
    {
        std::unique_ptr<QWidget> view(academic(teacher, "teacher"));
        checkRiskCount(view.get(), 2);
    }
    grade(c, 21);
    Client parallel;
    login(parallel,"admin",secrets["admin"].toString(),"admin");
    auto group=[&](Client& api){
        for(auto v:api.call("directory")["users"].toArray()) {
            auto obj=v.toObject();
            if(obj["code"]=="X002") return obj["group"].toString();
        }
        return QString();
    };
    auto old=group(parallel);
    admin.call("move",{{"code","X002"},{"fromGroup","Тест 1"},{"group","Тест 2"}});
    auto after=group(admin);
    denied(parallel,"move",{{"code","X002"},{"fromGroup","Тест 1"},{"group","Тест 3"}});
    denied(admin,"move",{{"code","X002"},{"group","Тест 3"}});
    check(old=="Тест 1" && after=="Тест 2" && group(admin)==after,"Перевод старым окном перезаписал группу");
    parallel.call("move",{{"code","X002"},{"fromGroup","Тест 2"},{"group","Тест 3"}});
    check(group(admin)=="Тест 3","Перевод после обновления не удался");
    std::cout<<"Конфликт переводов отклонён, новый перевод после обновления принят."<<std::endl;
    parallel.call("logout");
    stud.call("logout");
}

void auditRepeat(Client& admin,Client& teacher) {
    phase="повторная проверка плана";
    admin.call("addGroup",{{"group","Резерв"}});
    auto secret1=secret();
    Obj member{{"role","student"},{"group","Резерв"},{"name","Соколова Анастасия"},{"login","sok"},{"code","Z001"},{"password",secret1}};
    admin.call("addUser",member);
    Client stud;
    login(stud,"sok",secret(),"student",secret1);
    auto add=[&](int term,QString control="exam"){
        Obj c{{"subject","Криптография"},{"group","Резерв"},{"year",2030},{"term",term},{"teacher","teacher"},{"control",control}};
        return admin.call("addCourse",c)["id"].toInt();
    };
    Obj pending{{"state","pending"},{"points",QJsonValue::Null}};
    Obj submitted{{"state","submitted"},{"points",QJsonValue::Null}};
    auto save=[&](int id,Arr scores) {
        teacher.call("saveScores",request(teacher,id,{{"code","Z001"},{"scores",scores}}));
    };
    auto setPlan=[&](int id,Obj p){teacher.call("savePlan",request(teacher,id,{{"plan",p}}));};
    auto self=[&](int id){return record(journal(stud,id),"Z001");};
    auto autoPick=[&](int id,QString label,int target,QList<int> expected,bool reached){
        auto before=journal(stud,id);
        std::unique_ptr<QWidget> w(academic(stud,"student"));
        auto c=w->findChild<QComboBox*>("courses");
        check(c && c->currentData().toJsonObject()["id"]==id,"Открыта другая дисциплина");
        auto prior=testReport(w.get(),false);
        bool ran=false;
        previewScenario(w.get(),[&](QDialog& dlg){
            auto g=dlg.findChild<QTableWidget*>();
            auto goal=dlg.findChild<QComboBox*>("targetGrade");
            auto go=dlg.findChild<QPushButton*>("suggest");
            auto txt=dlg.findChild<QLabel*>("scenarioResult");
            check(g && goal && go && txt && g->rowCount()==expected.size() && goal->count()>target,"Неполное окно подбора");
            goal->setCurrentIndex(target);
            go->click();
            QStringList scores;
            for(int i=0;i<g->rowCount();++i) {
                auto spin=qobject_cast<QSpinBox*>(g->cellWidget(i,3));
                check(spin && spin->value()==expected[i],"Неожиданная рекомендация");
                scores.append(QString::number(spin->value()));
            }
            if(label=="просроченная обязательная") check(!go->isEnabled() && txt->text().startsWith("Цель недостижима в срок"),"Не показано препятствие к достижению цели");
            check(txt->text().contains("Цель достигнута")==reached,"Неверная достижимость");
            std::cout<<"MODEL "<<label.toStdString()<<" "<<scores.join(",").toStdString()<<" "<<txt->text().toStdString()<<std::endl;
            ran=true;
        });
        check(ran && before==journal(stud,id) && prior==testReport(w.get(),false),"Подбор изменил журнал или TSV");
    };
    int id=add(1);
    auto original=plan();
    auto edited=plan();
    edited["pass"]=55;
    setPlan(id,original);
    checkPlanDialog(teacher,id);
    setPlan(id,edited);
    check(journal(teacher,id)["plan"]==edited,"Правка плана до выставления баллов");
    auto untouched=journal(teacher,id);
    save(id,{pending,pending,pending});
    check(untouched==journal(teacher,id),"Пустое сохранение изменило журнал");
    Obj single=original;
    single["works"]=Arr{work("Одна работа",40,true)};
    setPlan(id,single);
    check(self(id)["scores"].toArray().size()==1,"После уменьшения плана остались пустые ячейки");
    setPlan(id,original);
    check(self(id)["scores"].toArray().size()==3,"После увеличения плана неверное число ячеек");
    save(id,{mark(0),pending,pending});
    auto graded=journal(teacher,id);
    check(graded["planLocked"].toBool(),"План не заблокирован после первой оценки");
    save(id,{mark(0),pending,pending});
    check(graded==journal(teacher,id),"Повтор баллов вызвал конфликт");
    denied(teacher,"savePlan",request(teacher,id,{{"plan",single}}));
    std::cout<<"Пустая строка сохраняет правку плана, ноль блокирует её, повтор не меняет версию."<<std::endl;
    checkScoreDialog(teacher,id);
    check(self(id)["earned"]==17,"Студент не видит сохранённый результат");
    auto archived=[&](int courseId) {
        std::unique_ptr<QWidget> w(academic(stud,"student"));
        auto c=w->findChild<QComboBox*>("courses");
        check(c && c->currentData().toJsonObject()["id"]==courseId,"Открыта другая дисциплина");
        bool blocked=false;
        for(auto b:w->findChildren<QPushButton*>()) if(b->text()=="Моделирование") blocked=!b->isEnabled();
        check(blocked,"В архиве оставлена кнопка подбора");
        bool ran=false;
        try {previewScenario(w.get(),[&](QDialog&){ran=true;});}
        catch(const std::runtime_error&) {blocked=true;}
        check(!ran && testReport(w.get(),false).contains("Z001"),"Потерян архив или доступен подбор");
    };
    id=add(2);
    setPlan(id,original);
    auto moveStudent=[&](QString from,QString to) {
        admin.call("move",{{"code","Z001"},{"fromGroup",from},{"group",to}});
    };
    moveStudent("Резерв","Тест 3");
    {
        std::unique_ptr<QWidget> empty(academic(teacher,"teacher"));
        bool message=false;
        for(auto label:empty->findChildren<QLabel*>())
            if(label->text().contains("Журнал пуст")) message=true;
        check(message,"Отсутствует сообщение о пустом журнале");
        checkRiskCount(empty.get(), 0);
    }
    setPlan(id,single);
    check(journal(stud,id)["plan"].toObject().isEmpty(),"В архиве появился новый план прежней группы");
    moveStudent("Тест 3","Резерв");
    setPlan(id,original);
    save(id,{mark(30),mark(0),pending});
    Obj lesson{{"date",QDate::currentDate().addDays(-1).toString(Qt::ISODate)},{"type","Практика"},{"topic","Шифры"}};
    teacher.call("addLesson",request(teacher,id,lesson));
    teacher.call("saveAttendance",request(teacher,id,{{"code","Z001"},{"attendance",Arr{"present"}}}));
    admin.call("move",{{"code","Z001"},{"fromGroup","Резерв"},{"group","Тест 3"}});
    check(!self(id)["active"].toBool(true) && journal(teacher,id)["rows"].toArray().isEmpty(),"Ошибка после перевода");
    lesson["topic"]="Следующая тема";
    teacher.call("addLesson",request(teacher,id,lesson));
    auto history=journal(stud,id);
    check(history["lessons"].toArray().size()==1 && history["lessons"].toArray().first().toObject()["topic"]=="Шифры"
          && record(history,"Z001")["percent"]==100 && history["plan"]==original,
          "После перевода изменились занятия прежней группы или пропал план с оценками");
    archived(id);
    moveStudent("Тест 3","Резерв");
    check(journal(stud,id)["lessons"].toArray().size()==2,"После возврата недоступна часть занятий");
    std::cout<<"План, посещаемость и результаты при переводе и возврате проверены."<<std::endl;
    denied(admin,"closeCourse",request(teacher,id));
    teacher.call("finalize",request(teacher,id,{{"code","Z001"}}));
    admin.call("closeCourse",request(teacher,id));
    check(journal(stud,id)["closed"].toBool() && self(id)["final"]==2,"Нет архивного результата");
    archived(id);
    std::cout<<"После перевода и закрытия история доступна, моделирование отключено."<<std::endl;
    phase="сроки и подбор";
    id=add(3);
    auto p=plan();
    auto timed=[](QString title,int max,bool required,int day){
        Obj w=work(title,max,required);
        w["due"]=QDate::currentDate().addDays(day).toString(Qt::ISODate);
        return w;
    };
    p["works"]=Arr{work("Первая",40,true),work("Вторая",20,false),timed("Третья",40,true,-2)};
    setPlan(id,p);
    save(id,{mark(40),pending,pending});
    autoPick(id,"просроченная обязательная",0,{40,-1,-1},false);
    save(id,{mark(40),pending,submitted});
    autoPick(id,"на проверке",0,{40,-1,20},true);
    save(id,{mark(40),pending,mark(20)});
    teacher.call("finalize",request(teacher,id,{{"code","Z001"}}));
    check(self(id)["final"]==3,"Фактическая тройка расходится с подбором");
    id=add(4,"pass");
    auto credit=Obj{{"pass",60},{"works",Arr{work("Теория",80,true),work("Тест",10,true),work("Практика",10,true)}}};
    setPlan(id,credit);
    save(id,{mark(59),pending,pending});
    autoPick(id,"резерв минимумов",0,{59,1,1},true);
    save(id,{mark(59),mark(1),mark(0)});
    teacher.call("finalize",request(teacher,id,{{"code","Z001"}}));
    check(self(id)["final"].isBool() && !self(id)["final"].toBool(),
          "При нуле за обязательную работу ошибочно поставлен зачёт");
    teacher.call("unfinalize",request(teacher,id,{{"code","Z001"}}));
    check(self(id)["risk"] == "высокий" && self(id)["grade"] == false, "Не показана нехватка баллов");
    {
        std::unique_ptr<QWidget> studentView(academic(stud, "student"));
        previewScenario(studentView.get(), [&](QDialog& dialog) {
            auto button = dialog.findChild<QPushButton*>("suggest");
            auto text = dialog.findChild<QLabel*>("scenarioResult");
            check(button && !button->isEnabled() && text && text->text().contains("Практика"),
                  "Предложен недостижимый зачёт");
        });
        std::unique_ptr<QWidget> teacherView(academic(teacher, "teacher"));
        auto report = teacherView->findChild<QTableWidget*>("worksReport");
        check(report && report->columnCount() == 12 && report->item(2,8)->text() == "1" &&
              report->item(2,9)->text() == "1", "Нет минимума или количества несдавших");
        check(testReport(teacherView.get(), false).contains("Не достигнут минимум") &&
              testReport(teacherView.get(), true).contains("Ниже минимума"), "Неполный отчёт о минимуме");
    }
    save(id,{mark(59),mark(1),mark(1)});
    teacher.call("finalize",request(teacher,id,{{"code","Z001"}}));
    check(self(id)["final"].toBool(),"Фактический зачёт расходится с подбором");
    std::cout << "Минимум: незачёт при 59+1+0, зачёт при 59+1+1. Сверены модель и оба отчёта." << std::endl;
    {
        std::unique_ptr<QWidget> view(academic(teacher,"teacher"));
        checkRiskCount(view.get(), 0);
    }
    id=add(5);
    p["works"]=Arr{work("База",40,true),work("Без срока",20,false),timed("Поздняя",20,false,4),timed("Ранняя",20,false,1)};
    setPlan(id,p);
    save(id,{mark(40),pending,pending,pending});
    autoPick(id,"порядок сроков",0,{40,-1,-1,20},true);
    autoPick(id,"цель 4",1,{40,-1,10,20},true);
    autoPick(id,"цель 5",2,{40,5,20,20},true);
    save(id,{mark(40),mark(5),mark(20),mark(20)});
    teacher.call("finalize",request(teacher,id,{{"code","Z001"}}));
    check(self(id)["final"]==5,"Фактическая пятёрка расходится с подбором");
    std::cout<<"MODEL: сценарии проверены без записи в базу. При переносе баллов подтверждены 3, зачёт, 5."<<std::endl;
    phase="границы пакетного ввода";
    auto count=[&]{return admin.call("directory")["users"].toArray().size();};
    std::cout<<"BULK: начало проверки размера пакетов"<<std::endl;
    auto before=count();
    Arr pack;
    auto password=secret();
    for(int i=1;i<=51;++i) {
        member["login"]=QString("bulk%1").arg(i);
        member["code"]=QString("B%1").arg(i,3,10,QChar('0'));
        member["name"]=QString("Учебный студент %1").arg(i);
        member["password"]=i==1?password.left(10):i==2?password.repeated(4).left(72):secret();
        pack.append(member);
    }
    denied(admin,"import",{{"rows",pack}});
    check(count()==before && journal(teacher,id)["rows"].toArray().size()==1,"Нарушена атомарность для 51 строки");
    pack.removeLast();
    admin.call("import",{{"rows",pack}});
    auto large=journal(teacher,id);
    check(count()==before+50 && large["rows"].toArray().size()==51,"Потеря студентов при импорте");
    check(record(large,"B050")["forecast"].isNull() && self(id)["final"]==5,"Импорт повредил старый итог");
    std::cout<<"BULK: 51 корректная строка отклонена без изменений, 50 приняты. Предыдущий итог сохранён."<<std::endl;
    teacher.call("addLesson",request(teacher,id,{{"date",QDate::currentDate().addDays(-1).toString(Qt::ISODate)},{"type","Практика"},{"topic","Учет"}}));
    Arr all;
    for(auto v:journal(teacher,id)["rows"].toArray()) {
        auto code=v.toObject().value("code");
        all.append(Obj{{"code",code},{"attendance",Arr{code=="Z001"?"":"present"}}});
    }
    auto mass=all;
    for(int i=0;i<mass.size();++i) if(mass.at(i).toObject()["code"]=="Z001")
        mass.replace(i,Obj{{"code","Z001"},{"attendance",Arr{"present"}}});
    auto snapshot=journal(teacher,id);
    denied(teacher,"saveAttendanceBatch",request(teacher,id,{{"rows",mass}}));
    check(journal(teacher,id)==snapshot,"Частично сохранён запрещённый пакет");
    std::cout<<"Пакет с правкой подтверждённого итога отклонён целиком."<<std::endl;
    markOpenRows(teacher);
    large=journal(teacher,id);
    check(record(large,"Z001")["percent"].isNull(),"Меняется подтверждённая строка");
    for(auto v:large["rows"].toArray()) if(v.toObject()["code"]!="Z001")
        check(v.toObject()["percent"]==100,"Посещаемость у части группы не изменилась");
    std::cout<<"BULK: 50 посещений сохранены при одной неизменной строке с подтверждённой оценкой."<<std::endl;
    std::unique_ptr<QWidget> w(academic(teacher,"teacher"));
    auto bytes=testReport(w.get(),false);
    check(bytes.count('\n')==52 && bytes.contains("B050") && bytes.contains("Z001"),"Потеря данных в TSV");
    check(testReport(w.get(),true).count('\n')==5,"Потеря работ в TSV");
    std::cout<<"BULK: в выгрузках 51 студент и 4 работы."<<std::endl;
    auto rev=large["revision"].toInt();
    auto stale=request(teacher,id,{{"rows",all}});
    teacher.call("saveAttendanceBatch",stale);
    auto latest=journal(teacher,id);
    check(rev==latest["revision"].toInt(),"Неизменённые отметки сменили версию");
    std::cout<<"Повтор тех же отметок посещаемости сохраняет версию журнала."<<std::endl;
    check(large["rows"]==latest["rows"],"Повтор тех же отметок изменил значения");
    auto nextPassword=secret();
    admin.call("addUser",{{"login","successor"},{"name","Преемник"},{"role","teacher"},{"password",nextPassword}});
    Client successor;
    login(successor,"successor",secret(),"teacher",nextPassword);
    denied(successor,"journal",{{"course",id}});
    admin.call("assign",request(teacher,id,{{"teacher","successor"}}));
    denied(teacher,"heartbeat");
    check(record(journal(successor,id),"Z001")["final"]==5 && journal(successor,id)["rows"].toArray().size()==51,"Смена преподавателя повредила журнал");
    std::cout<<"BULK: новый преподаватель получил 51 строку и прежний итог, прошлый сеанс отозван."<<std::endl;
    successor.call("logout");
    stud.call("logout");
}
