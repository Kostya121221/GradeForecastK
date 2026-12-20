#include "client.h"
#include "profiles.h"
#include "input.h"
#include <QtWidgets>
#include <sys/stat.h>

QWidget* adminPanel(Client&);
QWidget* academic(Client&, const QString&);

namespace
{
class JournalWindow final : public QMainWindow
{
  public:
    QEventLoop session;

  protected:
    void closeEvent(QCloseEvent* event) override
    {
        QMainWindow::closeEvent(event);
        if (event->isAccepted())
        {
            session.quit();
        }
    }
};

void error(QWidget* parent, const std::exception& e)
{
    QMessageBox::warning(parent, "GradeForecast", QString::fromUtf8(e.what()));
}

QLineEdit* secret(QFormLayout& form, const QString& label)
{
    QLineEdit* field = new QLineEdit;
    field->setEchoMode(QLineEdit::Password);
    form.addRow(label, field);
    return field;
}

void buttons(QDialog& dialog, QFormLayout& form, const QString& action)
{
    QDialogButtonBox* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(action);
    box->button(QDialogButtonBox::Cancel)->setText("Отмена");
    QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form.addRow(box);
}

bool change(Client& api, QWidget* parent, const QString& initial = {})
{
    QDialog dialog(parent);
    dialog.setWindowTitle("Смена пароля");
    QFormLayout form(&dialog);
    QLineEdit* old = secret(form, "Текущий пароль");
    old->setText(initial);
    QLineEdit* next = secret(form, "Новый пароль");
    QLineEdit* confirm = secret(form, "Повторите пароль");
    form.addRow(new QLabel("От 10 символов, не более 72 байт в UTF-8."));
    buttons(dialog, form, "Сохранить");
    while (dialog.exec() == QDialog::Accepted)
    {
        try
        {
            if (next->text() != confirm->text())
            {
                throw std::invalid_argument("Пароли не совпадают.");
            }
            Input::password(next->text());
            if (old->text() == next->text())
            {
                throw std::invalid_argument("Новый пароль должен отличаться от текущего.");
            }
            api.call("changePassword", {{"oldPassword", old->text()}, {"password", next->text()}});
            return true;
        }
        catch (const std::exception& e)
        {
            error(parent, e);
        }
    }
    return false;
}

QJsonObject signIn(Client& api, Profiles* profiles, bool& retry)
{
    bool first = api.call("needsSetup")["needsSetup"].toBool();
    QDialog dialog;
    dialog.setWindowTitle(first ? "Создание администратора" : "Вход в GradeForecast");
    dialog.setMinimumWidth(420);
    QFormLayout form(&dialog);
    form.addRow(new QLabel("<h2>GradeForecast</h2>"));
    if (profiles)
    {
        QComboBox* box = new QComboBox;
        profiles->fill(box);
        form.addRow("Сервер", box);
        QPushButton* manage = new QPushButton("Управление подключениями…");
        manage->setAutoDefault(false);
        form.addRow(manage);
        if (!profiles->warning.isEmpty())
        {
            QLabel* notice = new QLabel(profiles->warning);
            notice->setWordWrap(true);
            form.addRow(notice);
        }
        QObject::connect(box, &QComboBox::currentIndexChanged, &dialog, [&](int i)
        {
            if (i < 0 || i == profiles->current)
            {
                return;
            }
            profiles->current = i;
            retry = true;
            dialog.reject();
        });
        QObject::connect(manage, &QPushButton::clicked, &dialog, [&]
        {
            retry = true;
            dialog.done(2);
        });
    }
    else
    {
        form.addRow(new QLabel(qEnvironmentVariable("GF_URL").toHtmlEscaped()));
    }
    QLineEdit* login = new QLineEdit;
    login->setPlaceholderText("ivanov.i");
    form.addRow("Логин", login);
    QLineEdit* name = first ? new QLineEdit : nullptr;
    if (first)
    {
        name->setPlaceholderText("Иванов Иван Иванович");
        form.addRow("ФИО", name);
    }
    QLineEdit* password = secret(form, "Пароль");
    QLineEdit* confirm = first ? secret(form, "Повторите пароль") : nullptr;
    QLineEdit* code = first ? secret(form, "Код настройки") : nullptr;
    if (first)
    {
        form.addRow(new QLabel("Пароль от 10 символов, до 72 байт в UTF-8.\nПолучите код у владельца сервера."));
    }
    buttons(dialog, form, first ? "Создать администратора" : "Войти");
    login->setFocus();
    while (dialog.exec() == QDialog::Accepted)
    {
        try
        {
            QJsonObject args{{"login", Input::login(login->text())}, {"password", password->text()}};
            if (password->text().isEmpty() || password->text().toUtf8().size() > 72)
            {
                throw std::invalid_argument("Введите пароль длиной до 72 байт в UTF-8.");
            }
            if (first)
            {
                if (confirm->text() != password->text())
                {
                    throw std::invalid_argument("Пароли не совпадают.");
                }
                args["name"] = Input::fullName(name->text());
                Input::password(password->text());
                QString setupCode = code->text().trimmed();
                if (setupCode.toUtf8().size() < 16 || setupCode.toUtf8().size() > 256)
                {
                    throw std::invalid_argument("Скопируйте код первого входа из панели сервера.");
                }
                args["setupCode"] = setupCode;
            }
            QJsonObject user = api.call(first ? "setup" : "login", args);
            if (!user["ok"].toBool())
            {
                throw std::invalid_argument(
                    "Вход не выполнен. Проверьте данные или обратитесь к администратору.");
            }
            if (user["reset"].toBool() && !change(api, nullptr, password->text()))
            {
                api.call("logout");
                return {};
            }
            return user;
        }
        catch (const std::exception& e)
        {
            password->clear();
            error(nullptr, e);
        }
    }
    if (dialog.result() == 2)
    {
        password->clear();
        login->clear();
        retry = profiles->manage() || profiles->ready();
    }
    return {};
}
}

int main(int argc, char** argv)
{
    umask(0077);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setStyle("Fusion");
    app.setStyleSheet(
        "QPushButton, QComboBox, QLineEdit, QSpinBox, QDateEdit {padding: 4px 6px; min-height: 20px;} "
        "QHeaderView::section {padding: 5px;} QTabBar::tab {padding: 8px 10px;} "
        "QTableView {selection-background-color: #235a77;selection-color: white;}");
    app.setApplicationName("GradeForecast");
    if (app.arguments().contains("--server"))
    {
        return serverPanel();
    }
    std::unique_ptr<Profiles> profiles;
    if (!qEnvironmentVariableIsSet("GF_URL"))
    {
        try
        {
            profiles = std::make_unique<Profiles>();
            if (!profiles->ready() && !profiles->manage())
            {
                return 0;
            }
        }
        catch (const std::exception& e)
        {
            error(nullptr, e);
            return 1;
        }
    }
    for (;;)
    {
        try
        {
            std::unique_ptr<Client> connection;
            QString server;
            if (profiles)
            {
                const Profile& profile = profiles->selected();
                connection = std::make_unique<Client>(profile.url(), profile.pem);
                server = "  •  " + profile.name + "  •  " + profile.host;
                qputenv("GF_PROFILE", profile.fingerprint().remove(':').left(16).toLatin1());
            }
            else
            {
                connection = std::make_unique<Client>();
            }
            Client& api = *connection;
            bool retry = false;
            QJsonObject user = signIn(api, profiles.get(), retry);
            if (retry)
            {
                continue;
            }
            if (user.isEmpty())
            {
                return 0;
            }
            QString role = user["role"].toString();
            QString title = "Преподаватель";
            if (role == "admin")
            {
                title = "Администратор";
            }
            else if (role == "student")
            {
                title = "Студент";
            }
            JournalWindow window;
            window.setWindowTitle("GradeForecast  •  " + title + "  •  " + user["name"].toString() + server);
            window.setCentralWidget(role == "admin" ? adminPanel(api) : academic(api, role));
            bool again = false;
            QMenu* account = window.menuBar()->addMenu("Учётная запись");
            if (role == "admin")
            {
                account->addAction("Открытые сеансы", &window, [&]
                {
                    try
                    {
                        QStringList names;
                        for (QJsonValue entry : api.call("sessions")["users"].toArray())
                        {
                            names.append(entry.toString());
                        }
                        names.sort();
                        QMessageBox::information(&window, "Открытые сеансы",
                                                 QString("Сеансов: %1\n").arg(names.size()) +
                                                     names.join("\n"));
                    }
                    catch (const std::exception& e)
                    {
                        error(&window, e);
                    }
                });
            }
            account->addAction("Сменить пароль", &window, [&] { change(api, &window); });
            account->addAction("Сменить пользователя", QKeySequence("Ctrl+Shift+L"), &window, [&]
            {
                again = true;
                window.close();
            });
            account->addAction("Выход", &window, &QWidget::close);
            QTimer heartbeat;
            QObject::connect(&heartbeat, &QTimer::timeout, &window, [&]
            {
                try
                {
                    api.call("heartbeat");
                }
                catch (const std::exception&)
                {
                    heartbeat.stop();
                    again = true;
                    for (QWidget* widget : app.topLevelWidgets())
                    {
                        if (QDialog* dialog = qobject_cast<QDialog*>(widget))
                        {
                            dialog->reject();
                        }
                    }
                    window.hide();
                    window.session.quit();
                }
            });
            heartbeat.start(15000);
            QSize size = window.screen()->availableGeometry().size();
            window.resize(QSize(1320, 800).boundedTo(size * 0.94));
            window.show();
            window.session.exec();
            heartbeat.stop();
            try
            {
                api.call("logout");
            }
            catch (const std::exception&)
            {
            }
            if (!again)
            {
                return 0;
            }
        }
        catch (const std::exception& e)
        {
            error(nullptr, e);
            if (profiles && profiles->manage())
            {
                continue;
            }
            return 1;
        }
    }
}
