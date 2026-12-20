bool guiCheck=false;

void checkAdminForm(QWidget& admin, QWidget& teacher, QWidget& student, Client& client)
{
    auto findButton = [](QWidget& window) -> QPushButton* {
        for (auto button : window.findChildren<QPushButton*>())
            if (button->text() == "Добавить администратора") return button;
        return nullptr;
    };
    auto button = findButton(admin);
    check(button && !findButton(teacher) && !findButton(student), "Неверная доступность кнопки администратора");
    const auto before = client.call("directory")["users"].toArray();
    int stage = 0, ticks = 0;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, [&] {
        if (++ticks > 200) std::_Exit(1);
        auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (auto warning = qobject_cast<QMessageBox*>(dialog)) {
            if (stage == 1 && warning->text().contains("ФИО")) stage = 2;
            else if (stage == 3 && warning->text().contains("Логин")) stage = 4;
            else if (stage == 5 && warning->standardButtons().testFlag(QMessageBox::No)) {
                stage = 6;
                warning->button(QMessageBox::No)->click();
                return;
            } else stage = -1;
            warning->reject();
            return;
        }
        auto fields = dialog->findChildren<QLineEdit*>();
        auto buttons = dialog->findChild<QDialogButtonBox*>();
        if (fields.size() != 3 || !buttons || stage < 0 || stage == 6) {
            dialog->reject();
            return;
        }
        fields[0]->setText(stage == 0 ? "123" : "Миронов Иван");
        fields[1]->setText(stage == 2 ? "bad.." : "mironov");
        fields[2]->setText(secret());
        ++stage;
        QTimer::singleShot(0, buttons->button(QDialogButtonBox::Save), &QPushButton::click);
    });
    guiCheck = true;
    driver.start(30);
    button->click();
    driver.stop();
    guiCheck = false;
    check(stage == 6 && client.call("directory")["users"].toArray() == before,
          "Проверка полей или отмена создания администратора не сработала");
}

void exportDialog(QWidget& w,bool works,QString name,QString outcome) {
    guiCheck=true;
    w.show();
    w.resize(1280,760);
    QApplication::processEvents();
    bool reached=false,selected=false;
    for(auto tabs:w.findChildren<QTabWidget*>()) {
        for(int i=0;i<tabs->count();++i) {
            auto title=tabs->tabText(i);
            if(title=="Отчёты") {tabs->setCurrentIndex(i);reached=true;}
            if((works && title=="Работы") || (!works && (title=="Студенты" || title=="Мой отчёт"))) {
                tabs->setCurrentIndex(i);
                selected=true;
            }
        }
    }
    QPushButton* button=nullptr;
    bool tryZip=outcome=="password";
    int rejected=0;
    for(auto b:w.findChildren<QPushButton*>())
        if(b->text()==(tryZip?"ZIP с паролем":"Выгрузить TSV")) button=b;
    check(reached && selected && button && button->isVisible() && button->isEnabled(),"Недоступна кнопка выгрузки");
    auto expected=testReport(&w,works);
    auto dest=path(name);
    check(!QFile::exists(dest),"Файл уже существует");
    QTimer driver;
    bool picked=false;
    int tick=0;
    QString msg;
    QObject::connect(&driver,&QTimer::timeout,[&]{
        QWidget* active=QApplication::activeModalWidget();
        if(++tick>180) {std::cerr<<"Истекло ожидание диалога "<<name.toStdString()<<std::endl;std::_Exit(2);}
        if(auto f=qobject_cast<QFileDialog*>(active)) {
            if(picked) return;
            picked=true;
            if(outcome=="cancel"){ f->reject(); return; }
            auto field=f->findChild<QLineEdit*>("fileNameEdit");
            if(!field) { f->reject(); return; }
            field->setText(name);
            QMetaObject::invokeMethod(f,"accept",Qt::QueuedConnection);
        } else if(auto m=qobject_cast<QMessageBox*>(active)) {
            msg=m->text();
            m->accept();
        } else if(tryZip && active && active->windowTitle()=="Пароль архива") {
            auto fields=active->findChildren<QLineEdit*>();
            auto dialog=qobject_cast<QDialog*>(active);
            QPushButton* create=nullptr;
            for(auto b:active->findChildren<QPushButton*>()) if(b->text()=="Создать ZIP") create=b;
            if(!dialog || !create || fields.size()!=2) {active->close();return;}
            auto password=secret();
            for(int i=0;i<2;++i) {
                fields[0]->setText(i?password:"abc");
                fields[1]->setText(i?secret():"abc");
                create->click();
                if(!dialog->isVisible()) return;
                for(auto message:dialog->findChildren<QLabel*>())
                    if(message->text()==(i?"Пароли не совпадают.":"Укажите пароль длиной от 12 символов.")) ++rejected;
            }
            dialog->reject();
        }
    });
    driver.start(25);
    button->click();
    driver.stop();
    guiCheck=false;
    w.hide();
    std::cout<<"SAVE "<<name.toStdString()<<" "<<msg.toStdString()<<std::endl;
    check(picked,"Не открыт диалог сохранения");
    if(tryZip) {
        check(rejected==2 && !QFile::exists(dest) && msg.isEmpty(),"Проверка пароля ZIP или отмена не сработала");
        std::cout<<"ZIP: короткий пароль и несовпадение отклонены, после отмены файла нет."<<std::endl;
        return;
    }
    if(outcome=="save") {
        check(msg.contains("Файл сохранён") && QFile::exists(dest) && readFile(dest)==expected,"Вместо открытой вкладки записан другой TSV");
        struct stat st{};
        check(::stat(QFile::encodeName(dest).constData(),&st)==0 && (st.st_mode&0777)==0600,"Права доступа файла TSV");
    } else {
        check(!QFile::exists(dest),"После отмены или устаревания остался файл");
        if(outcome=="cancel") check(msg.isEmpty(),"Отмена вызвала ошибку");
        if(outcome=="stale") check(msg.contains("Журнал обновлён"),"Нет предупреждения о смене данных");
    }
}
void guiExports(QString mode,Client& teacher,int id,QWidget& t,QWidget& s) {
    phase="диалоги TSV";
    auto prefix=mode+"_";
    for(auto name:QStringList{"students.tsv","works.tsv","personal.tsv"}) {
        exportDialog(name=="personal.tsv"?s:t,name=="works.tsv",prefix+name,"save");
        if(mode=="verify") check(readFile(path(prefix+name))==readFile(path("seed_"+name)),"Изменение реального файла после перезапуска");
    }
    exportDialog(t,false,prefix+"cancel.tsv","cancel");
    exportDialog(t,false,prefix+"cancel.zip","password");
    std::cout<<"SAVE: "<<mode.toStdString()<<" три TSV, соответствие вкладкам, права 0600 и отмена проверены."<<std::endl;
    if(mode!="verify") return;
    auto old=record(journal(teacher,id),"A001")["scores"].toArray();
    auto other=old;
    other.replace(0,mark(31));
    auto change=[&](Arr scores){
        teacher.call("saveScores",request(teacher,id,{{"code","A001"},{"scores",scores}}));
    };
    change(other);
    exportDialog(t,false,"outdated.tsv","stale");
    exportDialog(t,false,"updated.tsv","save");
    check(readFile(path("updated.tsv"))!=readFile(path("verify_students.tsv")),"После обновления экспорт не изменился");
    change(old);
    check(record(journal(teacher,id),"A001")["scores"]==old,"Не восстановлена контрольная запись");
    std::cout<<"SAVE: совпадение трёх файлов после перезапуска, запрет устаревшей выгрузки и повтор после обновления проверены."<<std::endl;
}

void checkPlanDialog(Client& teacher,int id) {
    auto before=journal(teacher,id);
    check(before["planLocked"]==false,"Пустой план ошибочно заблокирован");
    std::unique_ptr<QWidget> window(academic(teacher,"teacher"));
    auto button=[](QWidget* parent,QString title)->QPushButton* {
        for(auto b:parent->findChildren<QPushButton*>()) if(b->text()==title) return b;
        return nullptr;
    };
    auto edit=button(window.get(),"Изменить план");
    check(edit,"Нет кнопки редактирования плана");
    bool changed=false;
    QTimer driver;
    int tick=0;
    QObject::connect(&driver,&QTimer::timeout,[&]{
        if(++tick>180) {std::cerr<<"Истекло ожидание окна плана"<<std::endl;std::_Exit(2);}
        auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog) return;
        auto table=dialog->findChild<QTableWidget*>();
        auto add=button(dialog,"Добавить работу");
        auto remove=button(dialog,"Убрать выбранную");
        if(table && add && remove && table->rowCount()==3) {
            add->click();
            if(table->rowCount()==4) {
                table->setCurrentCell(0,0);
                remove->click();
                auto field=qobject_cast<QLineEdit*>(table->cellWidget(0,0));
                changed=table->rowCount()==3 && field && field->text()=="ЛР 1";
            }
        }
        dialog->reject();
    });
    guiCheck=true;
    driver.start(25);
    edit->click();
    driver.stop();
    guiCheck=false;
    check(changed && journal(teacher,id)==before,"После отмены правки плана изменились данные");
    bool checkedMinimum = false;
    QTimer::singleShot(0, window.get(), [&] {
        auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto table = dialog->findChild<QTableWidget*>();
        auto save = button(dialog, "Сохранить");
        if (table && table->columnCount() == 6 && save) {
            auto maximum = qobject_cast<QSpinBox*>(table->cellWidget(0, 2));
            auto required = qobject_cast<QCheckBox*>(table->cellWidget(0, 4));
            auto minimum = qobject_cast<QSpinBox*>(table->cellWidget(0, 5));
            if (maximum && required && minimum && minimum->isEnabled() && minimum->value() == 1) {
                required->setChecked(false);
                bool disabled = !minimum->isEnabled();
                required->setChecked(true);
                maximum->setValue(12);
                minimum->setValue(20);
                checkedMinimum = disabled && minimum->isEnabled() && minimum->value() == 12;
                maximum->setValue(40);
                minimum->setValue(15);
                save->click();
                return;
            }
        }
        dialog->reject();
    });
    guiCheck = true;
    edit->click();
    guiCheck = false;
    auto first = journal(teacher,id)["plan"].toObject()["works"].toArray().first().toObject();
    check(checkedMinimum && first["minimum"] == 15, "Не сохранён минимум из окна плана");
    std::cout << "Qt: проверены ввод, ограничение и повторное чтение минимума." << std::endl;
    std::cout<<"Qt: добавление и удаление строки плана, отмена и повторное чтение проверены."<<std::endl;
}

void checkScoreDialog(Client& teacher, int id)
{
    std::unique_ptr<QWidget> view(academic(teacher, "teacher"));
    auto table = view->findChild<QTableWidget*>("journal");
    check(table && table->rowCount() == 1 && table->item(0, 1)->text() == "Z001",
          "Не найдена строка для ввода оценки");

    bool ready = false;
    QTimer::singleShot(0, view.get(), [&] {
        auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto state = dialog->findChild<QComboBox*>();
        auto points = dialog->findChild<QSpinBox*>();
        auto buttons = dialog->findChild<QDialogButtonBox*>();
        if (state && points && buttons && state->currentData().toString() == "pending" && !points->isEnabled())
        {
            state->removeItem(state->findData("graded"));
            state->insertItem(0, "Оценена", "graded");
            state->setCurrentIndex(state->findData("submitted"));
            bool waiting = !points->isEnabled();
            state->setCurrentIndex(state->findData("graded"));
            ready = waiting && state->currentIndex() != 2 && points->isEnabled();
            if (ready)
            {
                points->setValue(17);
                for (auto button : buttons->buttons())
                {
                    if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole)
                    {
                        button->click();
                        return;
                    }
                }
            }
        }
        dialog->reject();
    });
    table->cellDoubleClicked(0, 3);
    auto saved = record(journal(teacher, id), "Z001")["scores"].toArray();
    check(ready && saved.at(1).toObject() == mark(17), "Балл зависит от порядка состояний");
    std::cout << "Qt: после перестановки статусов сохранены 17 баллов за вторую работу." << std::endl;
}

void markOpenRows(Client& teacher) {
    std::unique_ptr<QWidget> w(academic(teacher,"teacher"));
    QPushButton* open=nullptr;
    for(auto button:w->findChildren<QPushButton*>())
        if(button->text()=="Отметить выбранное занятие") open=button;
    check(open,"Нет кнопки для отметки занятия");
    bool checked=false;
    QTimer::singleShot(0,w.get(),[&]{
        auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog) return;
        auto table=dialog->findChild<QTableWidget*>();
        auto buttons=dialog->findChild<QDialogButtonBox*>();
        QPushButton* fill=nullptr;
        for(auto b:dialog->findChildren<QPushButton*>())
            if(b->text()=="Отметить всех присутствующими") fill=b;
        if(!table || !buttons || !fill || table->rowCount()!=51) {dialog->reject();return;}
        for(int i=0;i<table->rowCount();++i) {
            auto box=qobject_cast<QComboBox*>(table->cellWidget(i,1));
            if(box && box->isEnabled()) {
                box->removeItem(box->findData("present"));
                box->addItem("Присутствовал","present");
            }
        }
        fill->click();
        int marked=0,locked=0;
        for(int i=0;i<table->rowCount();++i) {
            auto box=qobject_cast<QComboBox*>(table->cellWidget(i,1));
            if(!box) continue;
            if(box->isEnabled() && box->currentData().toString()=="present") ++marked;
            if(!box->isEnabled() && box->currentData().toString().isEmpty() && table->item(i,0)->text().contains("Z001")) ++locked;
        }
        checked=marked==50 && locked==1;
        if(!checked) {dialog->reject();return;}
        for(auto b:buttons->buttons()) if(buttons->buttonRole(b)==QDialogButtonBox::AcceptRole) {
            b->click();
            return;
        }
        dialog->reject();
    });
    guiCheck=true;
    QTimer timeout;
    QObject::connect(&timeout,&QTimer::timeout,[]{std::cerr<<"Истекло ожидание отметок посещения"<<std::endl;std::_Exit(2);});
    timeout.start(10000);
    open->click();
    timeout.stop();
    guiCheck=false;
    check(checked,"Кнопка массового ввода затрагивает подтверждённый итог");
}
