#pragma once
#include <QtWidgets>

struct Profile
{
    QString name, host;
    QByteArray pem;

    QString url() const
    {
        return "https://" + host + ":8443";
    }

    QString fingerprint() const;
    static Profile parse(const QByteArray& bytes);
};

class Profiles
{
    QList<Profile> items;
    QString file;
    int preferred = -1;
    bool damaged = false;
    void save();

  public:
    int current = -1;
    QString warning;
    Profiles();

    bool empty() const
    {
        return items.isEmpty();
    }

    bool ready() const
    {
        return current >= 0 && current < items.size();
    }

    const Profile& selected() const
    {
        return items.at(current);
    }

    void fill(QComboBox* box) const;
    bool manage();
};

int serverPanel();
bool localAddress(const QString& host);
