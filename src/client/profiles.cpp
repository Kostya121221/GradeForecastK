#include "profiles.h"
#include "client.h"
#include <openssl/pem.h>
#include <openssl/x509v3.h>
#include <arpa/inet.h>
#include <unistd.h>

bool localAddress(const QString& host)
{
    in_addr address{};
    if (host.contains(QChar::Null) || inet_pton(AF_INET, host.toLatin1().constData(), &address) != 1)
    {
        return false;
    }
    quint32 ip = ntohl(address.s_addr);
    return ip == 0x7f000001 || (ip >> 24) == 10 || (ip >> 16) == 0xc0a8 || (ip >> 20) == 0xac1;
}

namespace
{
void require(bool ok, const char* message)
{
    if (!ok)
    {
        throw std::invalid_argument(message);
    }
}

QByteArray readFile(const QString& path, int max)
{
    QFile fileHandle(path);
    QFileInfo info(path);
    require(info.isFile() && !info.isSymLink() && info.size() <= max && fileHandle.open(QIODevice::ReadOnly),
            "Проверьте размер и доступность файла.");
    QByteArray data = fileHandle.read(max + 1);
    require(!data.isEmpty() && data.size() <= max && fileHandle.atEnd(), "Не удалось прочитать файл.");
    return data;
}

bool validName(const QString& text)
{
    static const QRegularExpression allowed(R"(^[\p{L}\p{N} ._()\-]{1,48}$)");
    return !text.trimmed().isEmpty() && allowed.match(text).hasMatch();
}
}

Profile Profile::parse(const QByteArray& bytes)
{
    QByteArray data = bytes;
    data.replace("\r\n", "\n");
    int pos = data.indexOf('\n');
    require(pos > 0 && pos <= 15 && data.size() <= 16384 && !data.contains('\0'),
            "Ошибка формата .gfconfig.");
    QString address = QString::fromLatin1(data.left(pos));
    QByteArray cert = data.mid(pos + 1);
    require(localAddress(address), "Нужен IPv4 локальной сети или 127.0.0.1.");
    require(cert.startsWith("-----BEGIN CERTIFICATE-----\n") && cert.count("-----BEGIN") == 1 &&
                cert.trimmed().endsWith("-----END CERTIFICATE-----"),
            "Нужен один открытый сертификат сервера.");
    std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(cert.data(), cert.size()), BIO_free);
    std::unique_ptr<X509, decltype(&X509_free)> ca(
        bio ? PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr) : nullptr, X509_free);
    require(ca && X509_check_ca(ca.get()) > 0 && X509_cmp_current_time(X509_get0_notAfter(ca.get())) > 0 &&
                X509_cmp_current_time(X509_get0_notBefore(ca.get())) < 0,
            "Сертификат недействителен. Проверьте дату компьютера.");
    std::unique_ptr<BIO, decltype(&BIO_free)> output(BIO_new(BIO_s_mem()), BIO_free);
    require(output && PEM_write_bio_X509(output.get(), ca.get()) == 1, "Ошибка чтения сертификата.");
    char* buf = nullptr;
    long size = BIO_get_mem_data(output.get(), &buf);
    QByteArray pem(buf, size);
    require(cert.trimmed() == pem.trimmed(), "Лишние данные в файле подключения.");
    return {"Журнал", address, pem};
}

QString Profile::fingerprint() const
{
    QByteArray body = pem;
    body.replace("-----BEGIN CERTIFICATE-----", "").replace("-----END CERTIFICATE-----", "");
    return QString::fromLatin1(
        QCryptographicHash::hash(QByteArray::fromBase64(body), QCryptographicHash::Sha256)
            .toHex(':')
            .toUpper());
}

Profiles::Profiles()
{
    file = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/servers.json";
    if (!QFile::exists(file))
    {
        return;
    }
    QJsonObject data;
    try
    {
        data = QJsonDocument::fromJson(readFile(file, 524288)).object();
        require(data["servers"].isArray(), "Повреждён список подключений.");
    }
    catch (const std::invalid_argument&)
    {
        damaged = true;
        warning = "Не удалось прочитать список серверов. Добавьте файл подключения заново.";
        return;
    }
    const QJsonArray rows = data["servers"].toArray();
    const int saved = data["default"].toInt(-1);
    QSet<QString> hosts;
    for (int i = 0; i < rows.size(); ++i)
    {
        try
        {
            QJsonObject row = rows.at(i).toObject();
            Profile entry = Profile::parse(row["config"].toString().toLatin1());
            entry.name = row["name"].toString();
            require(validName(entry.name) && items.size() < 16 && !hosts.contains(entry.host),
                    "Проверьте список подключений.");
            if (i == saved)
            {
                preferred = items.size();
            }
            hosts.insert(entry.host);
            items.append(entry);
        }
        catch (const std::invalid_argument&)
        {
            damaged = true;
        }
    }
    current = preferred;
    if (damaged && empty())
    {
        warning = "Нет исправных подключений. Добавьте файл заново.";
    }
    else if (!empty() && !ready())
    {
        warning = "Основной сервер не выбран или его запись повреждена. Выберите сервер вручную.";
    }
    else if (damaged)
    {
        warning = "Часть подключений пропущена. Проверьте дату компьютера и добавьте нужные файлы заново.";
    }
}

void Profiles::save()
{
    QJsonArray rows;
    for (const auto& item : items)
    {
        rows.append(
            QJsonObject{{"name", item.name}, {"config", item.host + "\n" + QString::fromLatin1(item.pem)}});
    }
    QByteArray data = QJsonDocument(QJsonObject{{"servers", rows}, {"default", preferred}}).toJson();
    require(!QFileInfo(file).isSymLink(), "Проверьте файл servers.json.");
    QSaveFile out(file);
    require(QDir().mkpath(QFileInfo(file).absolutePath()) && out.open(QIODevice::WriteOnly) &&
                out.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && out.write(data) == data.size(),
            "Не удалось записать список серверов.");
    QString copy;
    if (damaged)
    {
        QFileInfo old(file);
        copy = file + ".bak-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        require(old.isFile() && !old.isSymLink() &&
                    ::link(QFile::encodeName(file).constData(), QFile::encodeName(copy).constData()) == 0,
                "Не удалось сохранить прежний список. Проверьте файл servers.json.");
    }
    if (!out.commit())
    {
        if (!copy.isEmpty())
        {
            QFile::remove(copy);
        }
        throw std::runtime_error("Не удалось сохранить список серверов.");
    }
    damaged = false;
    warning.clear();
}

void Profiles::fill(QComboBox* box) const
{
    QSignalBlocker block(box);
    box->clear();
    box->setPlaceholderText("Выберите сервер");
    for (int i = 0; i < items.size(); ++i)
    {
        const auto& item = items[i];
        box->addItem(item.name + "  ·  " + item.host + (preferred == i ? "  ★" : ""));
    }
    box->setCurrentIndex(ready() ? current : -1);
}

bool Profiles::manage()
{
    const Profile previous = ready() ? selected() : Profile{};
    QDialog dialog;
    dialog.setWindowTitle("Подключения GradeForecast");
    dialog.setMinimumWidth(530);
    QVBoxLayout layout(&dialog);
    QLabel* label =
        new QLabel("Получите файл .gfconfig у администратора. Звёздочкой отмечен сервер по умолчанию.");
    label->setWordWrap(true);
    layout.addWidget(label);
    QLabel* notice = new QLabel;
    notice->setWordWrap(true);
    layout.addWidget(notice);
    QComboBox* box = new QComboBox;
    layout.addWidget(box);
    QLabel* info = new QLabel;
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout.addWidget(info);
    QGridLayout* controls = new QGridLayout;
    layout.addLayout(controls);
    auto button = [&](QString text, int row, int col)
    {
        QPushButton* control = new QPushButton(text);
        controls->addWidget(control, row, col);
        return control;
    };
    QPushButton* add = button("Добавить файл…", 0, 0);
    QPushButton* rename = button("Переименовать", 0, 1);
    QPushButton* remove = button("Удалить", 0, 2);
    QPushButton* test = button("Проверить связь", 1, 0);
    QPushButton* favorite = button("По умолчанию", 1, 1);
    QPushButton* use = button("Ко входу", 1, 2);
    auto refresh = [&]
    {
        fill(box);
        notice->setText(warning);
        notice->setVisible(!warning.isEmpty());
        for (QPushButton* control : {rename, remove, test, favorite, use})
        {
            control->setEnabled(ready());
        }
        if (ready())
        {
            use->setDefault(true);
        }
        if (empty())
        {
            info->setText("Сохранённых подключений нет.");
        }
        else if (!ready())
        {
            info->setText("Для входа выберите подключение из списка.");
        }
        else
        {
            info->setText(selected().url() + "\nSHA-256\n" + selected().fingerprint().left(47) + "\n" +
                          selected().fingerprint().mid(48));
        }
    };
    QObject::connect(box, &QComboBox::currentIndexChanged, &dialog, [&](int i)
    {
        if (i >= 0)
        {
            current = i;
            refresh();
        }
    });
    QObject::connect(use, &QPushButton::clicked, &dialog, &QDialog::accept);
    auto action = [&](QPushButton* control, std::function<void()> run)
    {
        QObject::connect(control, &QPushButton::clicked, &dialog, [&, run]
        {
            Profiles old = *this;
            try
            {
                run();
                refresh();
            }
            catch (const std::exception& e)
            {
                *this = old;
                refresh();
                QMessageBox::warning(&dialog, "Подключение", QString::fromUtf8(e.what()));
            }
        });
    };
    action(add, [&]
    {
        require(items.size() < 16, "Можно сохранить до 16 серверов.");
        QString path = QFileDialog::getOpenFileName(&dialog, "Выберите файл подключения", {},
                                                    "GradeForecast (*.gfconfig)");
        if (path.isEmpty())
        {
            return;
        }
        Profile item = Profile::parse(readFile(path, 16384));
        for (auto& other : items)
        {
            require(
                other.host != item.host,
                "Этот адрес уже добавлен. При замене сервера сначала проверьте отпечаток и удалите прежнее подключение.");
        }
        QString fp = item.fingerprint();
        QString msg = "Адрес: " + item.url() + "\n\nСверьте SHA-256 с администратором по другому каналу.\n" +
                      fp.left(47) + "\n" + fp.mid(48) + "\n\nОтпечаток совпадает?";
        if (QMessageBox::question(&dialog, "Проверка сервера", msg, QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        item.name = QString("Журнал %1").arg(items.size() + 1);
        current = items.size();
        items.append(item);
        if (items.size() == 1)
        {
            preferred = current;
        }
        save();
    });
    action(rename, [&]
    {
        bool ok = false;
        QString name = QInputDialog::getText(&dialog, "Название сервера", "Название", QLineEdit::Normal,
                                             selected().name, &ok)
                           .trimmed();
        if (!ok)
        {
            return;
        }
        require(validName(name), "Введите до 48 букв, цифр, пробелов или знаков . _ - ( ).");
        items[current].name = name;
        save();
    });
    action(remove, [&]
    {
        if (QMessageBox::question(&dialog, "Удаление подключения",
                                  "Удалить " + selected().host + " из списка? Данные сервера сохранятся.",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        items.removeAt(current);
        if (preferred == current)
        {
            preferred = -1;
        }
        else if (preferred > current)
        {
            --preferred;
        }
        current = preferred;
        save();
    });
    action(favorite, [&]
    {
        preferred = current;
        save();
    });
    action(test, [&]
    {
        Client api(selected().url(), selected().pem);
        api.call("needsSetup");
        QMessageBox::information(&dialog, "Проверка", "Сертификат проверен. Сервер и база доступны.");
    });
    refresh();
    (empty() ? add : use)->setDefault(true);
    if (!ready() && !empty())
    {
        box->setFocus();
    }
    if (dialog.exec() == QDialog::Accepted && ready())
    {
        return true;
    }
    current = -1;
    for (int i = 0; i < items.size(); ++i)
    {
        if (items[i].host == previous.host && items[i].pem == previous.pem)
        {
            current = i;
        }
    }
    return false;
}
