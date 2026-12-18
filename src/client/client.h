#pragma once

#include <QByteArray>
#include <QJsonObject>

class Client
{
  public:
    Client();
    Client(const QString& address, const QByteArray& pem);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    QJsonObject call(const QString& op, const QJsonObject& args = {});

  private:
    QByteArray endpoint_, certificate_, token_;
};
