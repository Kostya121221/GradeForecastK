#include "client.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QUrl>
#include <curl/curl.h>
#include <memory>
#include <stdexcept>

namespace
{
struct CurlRuntime
{
    CurlRuntime()
    {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        {
            throw std::runtime_error("Не удалось запустить сетевой модуль");
        }
    }

    ~CurlRuntime()
    {
        curl_global_cleanup();
    }
};

size_t receive(char* data, size_t size, size_t count, void* context)
{
    QByteArray& bytes = *static_cast<QByteArray*>(context);
    const size_t limit = 24 * 1024 * 1024;
    if (size == 0 || count > (limit - size_t(bytes.size())) / size)
    {
        return 0;
    }
    try
    {
        bytes.append(data, qsizetype(size * count));
        return size * count;
    }
    catch (...)
    {
        return 0;
    }
}

QByteArray readCertificate()
{
    QFile file(qEnvironmentVariable("GF_CA_FILE"));
    if (!file.open(QIODevice::ReadOnly) || file.size() < 1 || file.size() > 32768)
    {
        throw std::invalid_argument("Укажите доступный файл сертификата сервера");
    }
    return file.readAll();
}
}

Client::Client() : Client(qEnvironmentVariable("GF_URL"), readCertificate())
{
}

Client::Client(const QString& address, const QByteArray& pem) : certificate_(pem)
{
    static CurlRuntime runtime;
    QUrl url(address, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty() ||
        url.hasQuery() || url.hasFragment() || (!url.path().isEmpty() && url.path() != "/"))
    {
        throw std::invalid_argument("Укажите адрес сервера в формате https://192.168.1.15:8443");
    }
    if (url.port() < 0)
    {
        url.setPort(8443);
    }
    url.setPath("/api");
    endpoint_ = url.toEncoded();
    if (pem.isEmpty())
    {
        throw std::invalid_argument("Нет сертификата сервера");
    }
}

Client::~Client()
{
    token_.fill(0);
}

QJsonObject Client::call(const QString& op, const QJsonObject& args)
{
    const bool signingIn = op == "login" || op == "setup";
    if (signingIn && !token_.isEmpty())
    {
        call("logout");
    }
    const QByteArray body =
        QJsonDocument(QJsonObject{{"op", op}, {"args", args}}).toJson(QJsonDocument::Compact);
    if (body.size() > 2 * 1024 * 1024)
    {
        throw std::runtime_error("Размер запроса превышает 2 МиБ");
    }
    QByteArray response;
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
    const auto add = [&](const QByteArray& header)
    {
        curl_slist* list = curl_slist_append(headers.get(), header.constData());
        if (!list)
        {
            throw std::bad_alloc();
        }
        headers.release();
        headers.reset(list);
    };
    add("Content-Type: application/json");
    add("Expect:");
    if (!token_.isEmpty())
    {
        add("Authorization: Bearer " + token_);
    }
    if (op == "logout")
    {
        token_.fill(0);
        token_.clear();
    }
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(curl_easy_init(), curl_easy_cleanup);
    if (!request)
    {
        throw std::runtime_error("Не удалось создать подключение");
    }
    const auto set = [&](CURLoption option, auto value)
    {
        if (curl_easy_setopt(request.get(), option, value) != CURLE_OK)
        {
            throw std::runtime_error("Ошибка параметров защищённого соединения");
        }
    };
    set(CURLOPT_URL, endpoint_.constData());
    set(CURLOPT_PROXY, "");
    set(CURLOPT_SSL_VERIFYPEER, 1L);
    set(CURLOPT_SSL_VERIFYHOST, 2L);
    curl_blob trust{certificate_.data(), size_t(certificate_.size()), CURL_BLOB_COPY};
    set(CURLOPT_CAINFO_BLOB, &trust);
    set(CURLOPT_CAPATH, static_cast<const char*>(nullptr));
    set(CURLOPT_SSLVERSION, long(CURL_SSLVERSION_TLSv1_2));
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT, 5L);
    set(CURLOPT_TIMEOUT, 20L);
    set(CURLOPT_HTTPHEADER, headers.get());
    set(CURLOPT_POSTFIELDSIZE, long(body.size()));
    set(CURLOPT_POSTFIELDS, body.constData());
    set(CURLOPT_WRITEFUNCTION, &receive);
    set(CURLOPT_WRITEDATA, &response);
    const CURLcode code = curl_easy_perform(request.get());
    if (code == CURLE_PEER_FAILED_VERIFICATION || code == CURLE_SSL_CACERT_BADFILE)
    {
        throw std::runtime_error(
            "Не удалось проверить сертификат. Уточните адрес и сертификат у администратора");
    }
    if (code != CURLE_OK)
    {
        throw std::runtime_error(
            "Нет ответа сервера. Проверьте сеть и обновите журнал перед повторной записью");
    }
    long status = 0;
    curl_easy_getinfo(request.get(), CURLINFO_RESPONSE_CODE, &status);
    const QJsonObject packet = QJsonDocument::fromJson(response).object();
    if (status == 401)
    {
        token_.fill(0);
        token_.clear();
    }
    if (status != 200 || !packet.value("result").isObject())
    {
        throw std::runtime_error(packet.value("error").toString("Неожиданный ответ сервера").toStdString());
    }
    const QJsonObject result = packet.value("result").toObject();
    if (signingIn && result.value("ok").toBool())
    {
        const QByteArray token = packet.value("token").toString().toLatin1();
        if (token.size() != 64 || QByteArray::fromHex(token).toHex() != token)
        {
            throw std::runtime_error("Сервер не подтвердил сеанс");
        }
        token_ = token;
    }
    return result;
}
