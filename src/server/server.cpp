#include "service.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <microhttpd.h>
#include <netinet/in.h>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace
{
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
volatile std::sig_atomic_t stopping = 0;

void stop(int)
{
    stopping = 1;
}

QByteArray readFile(const char* variable)
{
    QFile file(qEnvironmentVariable(variable));
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 65536)
    {
        throw std::runtime_error(variable);
    }
    QByteArray content = file.readAll();
    if (content.size() != file.size() || content.contains('\0'))
    {
        throw std::runtime_error(variable);
    }
    return content;
}

QByteArray randomToken()
{
    QFile random("/dev/urandom");
    if (!random.open(QIODevice::ReadOnly))
    {
        throw std::runtime_error("random");
    }
    const QByteArray bytes = random.read(32);
    if (bytes.size() != 32)
    {
        throw std::runtime_error("random");
    }
    return bytes.toHex();
}

bool valid(const QJsonValue& value, int depth = 0)
{
    if (depth > 12)
    {
        return false;
    }
    if (value.isString())
    {
        const QString text = value.toString();
        return text.isValidUtf16() && !text.contains(QChar::Null);
    }
    if (value.isArray())
    {
        for (const auto& entry : value.toArray())
        {
            if (!valid(entry, depth + 1))
            {
                return false;
            }
        }
    }
    if (value.isObject())
    {
        const QJsonObject obj = value.toObject();
        for (auto i = obj.begin(); i != obj.end(); ++i)
        {
            if (i.key().contains(QChar::Null) || !valid(i.value(), depth + 1))
            {
                return false;
            }
        }
    }
    return true;
}

MHD_Result reply(MHD_Connection* connection, unsigned status, const QJsonObject& packet)
{
    const QByteArray data = QJsonDocument(packet).toJson(QJsonDocument::Compact);
    if (data.size() > 24 * 1024 * 1024)
    {
        return reply(connection, 413, {{"error", "Слишком много данных. Уточните выборку"}});
    }
    MHD_Response* response = MHD_create_response_from_buffer(
        size_t(data.size()), const_cast<char*>(data.constData()), MHD_RESPMEM_MUST_COPY);
    if (!response)
    {
        return MHD_NO;
    }
    MHD_add_response_header(response, "Content-Type", "application/json; charset=utf-8");
    MHD_add_response_header(response, "Cache-Control", "no-store");
    MHD_add_response_header(response, "X-Content-Type-Options", "nosniff");
    const MHD_Result result = MHD_queue_response(connection, status, response);
    MHD_destroy_response(response);
    return result;
}

MHD_Result error(MHD_Connection* connection, unsigned status, const QString& message)
{
    return reply(connection, status, {{"error", message}});
}

struct Session
{
    std::unique_ptr<Service> service;
    Clock::time_point expiry;
};

struct Attempts
{
    unsigned failed = 0;
    Clock::time_point expiry;
};

class Server
{
    std::map<QByteArray, Session> sessions;
    std::map<uint32_t, Attempts> attempts;
    std::mutex mutex;
    const QByteArray setupCode = readFile("GF_SETUP_CODE_FILE").trimmed();

    bool matches(const QByteArray& supplied) const
    {
        if (supplied.size() != setupCode.size())
        {
            return false;
        }
        volatile unsigned difference = 0;
        for (qsizetype i = 0; i < supplied.size(); ++i)
        {
            difference |= unsigned(supplied.at(i) ^ setupCode.at(i));
        }
        return difference == 0;
    }

    void revoke(const QString& login, const Service* keep)
    {
        if (login.isEmpty())
        {
            return;
        }
        for (auto it = sessions.begin(); it != sessions.end();)
        {
            const Service* user = it->second.service.get();
            if (user != keep && user->username() == login)
            {
                it = sessions.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    MHD_Result login(MHD_Connection* c, const QString& op, QJsonObject args)
    {
        const MHD_ConnectionInfo* info = MHD_get_connection_info(c, MHD_CONNECTION_INFO_CLIENT_ADDRESS);
        if (!info || !info->client_addr || info->client_addr->sa_family != AF_INET)
        {
            return error(c, 403, "Недоступный адрес");
        }
        const auto ip = reinterpret_cast<const sockaddr_in*>(info->client_addr)->sin_addr.s_addr;
        if (!attempts.count(ip) && attempts.size() >= 1024)
        {
            return error(c, 429, "Слишком много запросов");
        }
        auto& current = attempts[ip];
        const Clock::time_point now = Clock::now();
        if (current.expiry <= now)
        {
            current = {0, now + 60s};
        }
        if (current.failed >= 8)
        {
            return error(c, 429, "Слишком много попыток. Подождите минуту");
        }
        if (sessions.size() >= 64)
        {
            return error(c, 503, "Достигнут лимит открытых сеансов");
        }
        ++current.failed;
        if (op == "setup" && !matches(args.take("setupCode").toString().toUtf8()))
        {
            return error(c, 403, "Неверный код первоначальной настройки");
        }
        auto service = std::make_unique<Service>();
        const QJsonObject result = service->call(op, args);
        if (!result.value("ok").toBool())
        {
            return reply(c, 200, {{"result", result}});
        }
        const QByteArray token = randomToken();
        if (!sessions.emplace(token, Session{std::move(service), Clock::now() + 15min}).second)
        {
            throw std::runtime_error("token");
        }
        attempts.erase(ip);
        return reply(c, 200, {{"result", result}, {"token", QString::fromLatin1(token)}});
    }

  public:
    Server()
    {
        if (setupCode.size() < 16 || setupCode.size() > 256)
        {
            throw std::runtime_error("GF_SETUP_CODE_FILE");
        }
    }

    void expire()
    {
        std::lock_guard<std::mutex> guard(mutex);
        const Clock::time_point now = Clock::now();
        for (auto it = sessions.begin(); it != sessions.end();)
        {
            if (it->second.expiry <= now)
            {
                it = sessions.erase(it);
            }
            else
            {
                ++it;
            }
        }
        for (auto it = attempts.begin(); it != attempts.end();)
        {
            if (it->second.expiry <= now)
            {
                it = attempts.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    MHD_Result call(MHD_Connection* c, const QByteArray& body)
    {
        const QJsonObject packet = QJsonDocument::fromJson(body).object();
        const QString op = packet.value("op").toString();
        if (op.isEmpty() || op.size() > 64 || !packet.value("args").isObject() || !valid(packet))
        {
            return error(c, 400, "Некорректный запрос");
        }
        const QJsonObject args = packet.value("args").toObject();
        std::lock_guard<std::mutex> guard(mutex);
        if (op == "needsSetup")
        {
            return reply(c, 200, {{"result", Service().call(op, {})}});
        }
        if (op == "login" || op == "setup")
        {
            return login(c, op, args);
        }
        const QByteArray auth(MHD_lookup_connection_value(c, MHD_HEADER_KIND, "Authorization"));
        auto it = sessions.end();
        if (auth.size() == 71 && auth.startsWith("Bearer "))
        {
            it = sessions.find(auth.mid(7));
        }
        if (it == sessions.end() || it->second.expiry <= Clock::now())
        {
            return error(c, 401, "Сеанс истёк. Войдите снова");
        }
        if (op == "logout")
        {
            auto session = sessions.extract(it);
            session.mapped().service->call(op, {});
            return reply(c, 200, {{"result", QJsonObject{{"ok", true}}}});
        }
        Service* current = it->second.service.get();
        QJsonObject result = current->call(op, args);
        if (op == "changePassword")
        {
            revoke(current->username(), current);
        }
        if (op == "setEnabled" || op == "resetPassword")
        {
            revoke(args.value("login").toString().trimmed().toLower(), current);
        }
        if (op == "assign")
        {
            revoke(result.take("revokedLogin").toString(), current);
        }
        if (op == "sessions")
        {
            QJsonArray users;
            for (const auto& entry : sessions)
            {
                if (entry.second.expiry > Clock::now())
                {
                    users.append(entry.second.service->username());
                }
            }
            return reply(c, 200, {{"result", QJsonObject{{"users", users}}}});
        }
        if (op != "heartbeat")
        {
            it->second.expiry = Clock::now() + 15min;
        }
        return reply(c, 200, {{"result", result}});
    }
};

void complete(void*, MHD_Connection*, void** state, MHD_RequestTerminationCode)
{
    delete static_cast<QByteArray*>(*state);
    *state = nullptr;
}

MHD_Result handle(void* server, MHD_Connection* c, const char* url, const char* method, const char*,
                  const char* chunk, size_t* length, void** state)
{
    try
    {
        if (!*state)
        {
            if (!std::strcmp(method, "GET") && !std::strcmp(url, "/health"))
            {
                return reply(c, 200, {{"ok", true}});
            }
            if (std::strcmp(method, "POST") || std::strcmp(url, "/api"))
            {
                return error(c, 404, "Неизвестный адрес");
            }
            const QByteArray type(MHD_lookup_connection_value(c, MHD_HEADER_KIND, "Content-Type"));
            if (type.split(';').first().trimmed().toLower() != "application/json")
            {
                return error(c, 415, "Требуется JSON");
            }
            *state = new QByteArray;
            return MHD_YES;
        }
        QByteArray& body = *static_cast<QByteArray*>(*state);
        if (*length)
        {
            if (*length > 2 * 1024 * 1024 - size_t(body.size()))
            {
                return MHD_NO;
            }
            body.append(chunk, qsizetype(*length));
            *length = 0;
            return MHD_YES;
        }
        return static_cast<Server*>(server)->call(c, body);
    }
    catch (const std::invalid_argument& ex)
    {
        return error(c, 400, QString::fromUtf8(ex.what()).left(512));
    }
    catch (...)
    {
        return error(c, 500, "Ошибка сервера. Обратитесь к администратору");
    }
}
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    std::signal(SIGPIPE, SIG_IGN);
    try
    {
        const QByteArray cert = readFile("GF_CERT_FILE");
        const QByteArray key = readFile("GF_KEY_FILE");
        Server server;
        MHD_Daemon* daemon = MHD_start_daemon(
            MHD_USE_INTERNAL_POLLING_THREAD | MHD_USE_TLS, 8443, nullptr, nullptr, &handle, &server,
            MHD_OPTION_CONNECTION_LIMIT, 96u, MHD_OPTION_PER_IP_CONNECTION_LIMIT, 12u,
            MHD_OPTION_CONNECTION_TIMEOUT, 15u, MHD_OPTION_NOTIFY_COMPLETED, &complete, nullptr,
            MHD_OPTION_HTTPS_MEM_CERT, cert.constData(), MHD_OPTION_HTTPS_MEM_KEY, key.constData(),
            MHD_OPTION_HTTPS_PRIORITIES, "NORMAL:-VERS-ALL:+VERS-TLS1.3:+VERS-TLS1.2", MHD_OPTION_END);
        if (!daemon)
        {
            throw std::runtime_error("HTTPS");
        }
        std::cout << "GradeForecast запущен на порту 8443" << std::endl;
        while (!stopping)
        {
            std::this_thread::sleep_for(1s);
            server.expire();
        }
        MHD_stop_daemon(daemon);
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << "Проверьте параметры запуска сервера: " << e.what() << std::endl;
        return 1;
    }
}
