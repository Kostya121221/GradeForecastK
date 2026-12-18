#include "profiles.h"
#include "client.h"
#include <ifaddrs.h>
#include <arpa/inet.h>

namespace
{
const QString config = "/var/lib/gradeforecast/GradeForecast.gfconfig";
const QString helper = "/usr/lib/gradeforecast-server/control";

QStringList addresses()
{
    QStringList result{"127.0.0.1"};
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0)
    {
        return result;
    }
    for (ifaddrs* i = list; i; i = i->ifa_next)
    {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET)
        {
            continue;
        }
        QString name = i->ifa_name;
        if (name.startsWith("docker") || name.startsWith("br-") || name.startsWith("veth"))
        {
            continue;
        }
        QString host = inet_ntoa(reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr);
        if (localAddress(host) && !result.contains(host))
        {
            result.append(host);
        }
    }
    freeifaddrs(list);
    return result;
}

Profile installed()
{
    QFile f(config);
    if (!f.open(QIODevice::ReadOnly))
    {
        throw std::runtime_error("Сначала запустите сервер.");
    }
    return Profile::parse(f.read(16385));
}

QString run(QWidget& parent, QStringList args, const QByteArray& input = {})
{
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char* key : {"LD_LIBRARY_PATH", "QT_PLUGIN_PATH", "QT_QPA_PLATFORM"})
    {
        env.remove(key);
    }
    process.setProcessEnvironment(env);
    process.start("/usr/bin/pkexec", QStringList{helper} + args);
    if (!process.waitForStarted())
    {
        throw std::runtime_error("Не удалось запустить pkexec.");
    }
    if (!input.isEmpty())
    {
        process.write(input + "\n");
    }
    process.closeWriteChannel();
    QProgressDialog wait("Выполняется операция. Дождитесь завершения.", QString(), 0, 0, &parent);
    wait.setWindowTitle("GradeForecast Server");
    wait.setWindowModality(Qt::ApplicationModal);
    wait.setCancelButton(nullptr);
    wait.setMinimumDuration(0);
    wait.show();
    while (!process.waitForFinished(120) && process.state() != QProcess::NotRunning)
    {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        if (process.exitCode() == 126 || process.exitCode() == 127)
        {
            throw std::runtime_error("Нужно подтверждение администратора Ubuntu.");
        }
        QByteArray error = process.readAllStandardError().trimmed().split('\n').last();
        throw std::runtime_error(error.isEmpty()
                                     ? "Операция не выполнена. Проверьте Docker и службу GradeForecast."
                                     : error.left(400).constData());
    }
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}
}

int serverPanel()
{
    if (!QFileInfo(helper).isExecutable())
    {
        QMessageBox::warning(nullptr, "GradeForecast", "Установите дополнение GradeForecast-Server.deb.");
        return 1;
    }
    QDialog dialog;
    dialog.setWindowTitle("GradeForecast Server");
    dialog.setMinimumWidth(580);
    QVBoxLayout layout(&dialog);
    layout.addWidget(new QLabel("<h2>Сервер GradeForecast</h2>"));
    QComboBox* box = new QComboBox;
    box->addItems(addresses());
    try
    {
        box->setCurrentText(installed().host);
    }
    catch (const std::exception&)
    {
    }
    layout.addWidget(
        new QLabel("127.0.0.1 — только этот компьютер. Для аудитории выберите адрес локальной сети."));
    layout.addWidget(box);
    QLabel* hint = new QLabel(
        "После смены адреса повторно нажмите «Запустить и включить автозапуск». Затем сохраните новый файл подключения.");
    hint->setWordWrap(true);
    layout.addWidget(hint);
    QLabel* info = new QLabel;
    info->setTextFormat(Qt::PlainText);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->setWordWrap(true);
    layout.addWidget(info);
    auto refresh = [&]
    {
        QString host;
        try
        {
            Profile profile = installed();
            host = profile.host;
            Client api(profile.url(), profile.pem);
            bool first = api.call("needsSetup")["needsSetup"].toBool();
            QString fp = profile.fingerprint();
            info->setText("Сервер и база доступны   ·   " + profile.url() + "\nSHA-256\n" + fp.left(47) +
                          "\n" + fp.mid(48) +
                          (first ? "\nСоздайте администратора в приложении GradeForecast." : ""));
        }
        catch (const std::exception& e)
        {
            QString message = QString::fromUtf8(e.what());
            info->setText(host.isEmpty() ? message : "Нет связи с сервером " + host + ".\n" + message);
        }
        if (!host.isEmpty() && host != box->currentText())
        {
            info->setText(info->text() + "\nВыбранный адрес " + box->currentText() + " ещё не применён.");
        }
    };
    QObject::connect(box, &QComboBox::currentTextChanged, &dialog, refresh);
    QGridLayout* grid = new QGridLayout;
    layout.addLayout(grid);
    auto add = [&](QString title, int row, int col, std::function<void()> action)
    {
        QPushButton* button = new QPushButton(title);
        button->setAutoDefault(false);
        grid->addWidget(button, row, col);
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, action]
        {
            try
            {
                action();
            }
            catch (const std::exception& e)
            {
                refresh();
                QMessageBox::warning(&dialog, "Сервер", QString::fromUtf8(e.what()));
            }
        });
    };
    add("Запустить и включить автозапуск", 0, 0, [&]
    {
        if (QFile::exists(config) &&
            QMessageBox::question(
                &dialog, "Перезапуск",
                "Перезапустить сервер на выбранном адресе? Пользователям потребуется войти заново.",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        run(dialog, {"start", box->currentText()});
        refresh();
    });
    add("Остановить и отключить автозапуск", 0, 1, [&]
    {
        if (QMessageBox::question(&dialog, "Остановка", "Завершить сеансы и остановить журнал?",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        run(dialog, {"stop"});
        info->setText("Сервер остановлен. Журнал сохранён.");
    });
    add("Файл подключения…", 1, 0, [&]
    {
        Profile profile = installed();
        if (profile.host != box->currentText())
        {
            throw std::runtime_error(
                "Сначала перезапустите сервер на выбранном адресе или выберите действующий адрес.");
        }
        Client api(profile.url(), profile.pem);
        api.call("needsSetup");
        QString path = QFileDialog::getSaveFileName(&dialog, "Сохранить подключение",
                                                    "GradeForecast.gfconfig", "GradeForecast (*.gfconfig)");
        if (path.isEmpty())
        {
            return;
        }
        if (!path.endsWith(".gfconfig"))
        {
            path += ".gfconfig";
            if (QFile::exists(path))
            {
                throw std::runtime_error("Такой файл уже существует. Выберите другое имя.");
            }
        }
        QSaveFile out(path);
        QByteArray bytes = profile.host.toLatin1() + "\n" + profile.pem;
        if (QFileInfo(path).isSymLink() || !out.open(QIODevice::WriteOnly) ||
            out.write(bytes) != bytes.size() || !out.commit())
        {
            throw std::runtime_error("Ошибка записи файла подключения.");
        }
        QMessageBox::information(&dialog, "Подключение",
                                 "Передайте файл пользователям. Отпечаток SHA-256 сообщите отдельно.");
    });
    add("Код первого входа", 1, 1, [&]
    {
        Profile profile = installed();
        Client api(profile.url(), profile.pem);
        if (!api.call("needsSetup")["needsSetup"].toBool())
        {
            throw std::runtime_error("Администратор уже создан. Код больше не нужен.");
        }
        QMessageBox msg(QMessageBox::Information, "Только для администратора", run(dialog, {"code"}),
                        QMessageBox::Ok, &dialog);
        msg.setTextInteractionFlags(Qt::TextSelectableByMouse);
        msg.exec();
    });
    add("Резервная копия…", 2, 0, [&]
    {
        bool ok = false;
        auto get = [&](QString title)
        { return QInputDialog::getText(&dialog, "Резервная копия", title, QLineEdit::Password, {}, &ok); };
        QString pass = get("Пароль копии от 12 до 128 символов");
        if (!ok)
        {
            return;
        }
        if (pass.size() < 12 || pass.size() > 128 || pass.contains('\n'))
        {
            throw std::invalid_argument("Проверьте длину пароля.");
        }
        QString again = get("Повторите пароль");
        if (!ok)
        {
            return;
        }
        if (pass != again)
        {
            throw std::invalid_argument("Пароли не совпадают.");
        }
        QString path = run(dialog, {"backup"}, pass.toUtf8());
        QMessageBox::information(&dialog, "Копия сохранена",
                                 "Копия зашифрована. Сохраните пароль отдельно.\n" + path);
    });
    add("Проверить связь с базой", 2, 1, refresh);
    layout.addWidget(
        new QLabel("Список сеансов доступен администратору в журнале через меню «Учётная запись»."));
    refresh();
    dialog.exec();
    return 0;
}
