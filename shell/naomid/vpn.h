// naomid — VPN на Xray (docs/VPN.md): ссылки VLESS и подписки, выбор сервера, служба naomi-vpn (Xray со входом TUN),
// DNS системы в туннель, пинг серверов. Ссылки и ключи — только в ~/.config/naomi/vpn/vpn.json (600, phablet); в
// журнал — имя сервера, хост, числа.
//
// Свойства: State (off | connecting | on | error | missing), Error, Server (id), Servers (id, name, host, port,
// security, transport, group, ping), Groups (id, title, host, updated, used, total, expire, count, skipped, error),
// RuDirect, Rx, Tx.
#pragma once

#include "bus_object.h"
#include "vpn_links.h"

#include <QDBusContext>
#include <QDBusMessage>
#include <QHash>
#include <QJsonObject>
#include <QTimer>

class QNetworkAccessManager;

class Vpn : public BusObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.naomi.Phone.Vpn")
    Q_PROPERTY(QString State READ state)
    Q_PROPERTY(QString Error READ error)
    Q_PROPERTY(bool Enabled READ enabled)      // выбор пользователя (State — что на деле)
    Q_PROPERTY(QString Server READ serverId)
    Q_PROPERTY(QVariantList Servers READ servers)
    Q_PROPERTY(QVariantList Groups READ groups)
    Q_PROPERTY(bool RuDirect READ ruDirect)
    Q_PROPERTY(qlonglong Rx READ rx)
    Q_PROPERTY(qlonglong Tx READ tx)
public:
    explicit Vpn(QObject *parent = nullptr);
    QString state() const { return prop("State").toString(); }
    QString error() const { return prop("Error").toString(); }
    bool enabled() const { return prop("Enabled").toBool(); }
    QString serverId() const { return prop("Server").toString(); }
    QVariantList servers() const { return prop("Servers").toList(); }
    QVariantList groups() const { return prop("Groups").toList(); }
    bool ruDirect() const { return prop("RuDirect").toBool(); }
    qlonglong rx() const { return prop("Rx").toLongLong(); }
    qlonglong tx() const { return prop("Tx").toLongLong(); }

public slots:
    Q_SCRIPTABLE void SetEnabled(bool on);
    Q_SCRIPTABLE void Select(const QString &id);
    // строки vless:// — в свои; http(s):// — подписка (ответ — когда загрузится): число добавленных серверов
    Q_SCRIPTABLE int Import(const QString &text);
    Q_SCRIPTABLE void Remove(const QString &id);   // сервер (свой) или подписка
    Q_SCRIPTABLE void Refresh(const QString &groupId);   // "" — все подписки
    Q_SCRIPTABLE void Ping();
    Q_SCRIPTABLE void SetRuDirect(bool on);

private slots:
    void onNmChanged(const QString &iface, const QVariantMap &changed, const QStringList &invalidated);

private:
    struct Group {
        QString id, url, userAgent, title, error;
        QByteArray body;              // тело подписки как пришло — разбирается при загрузке
        qint64 updated = 0;           // время Unix последней удачной загрузки
        SubscriptionMeta meta;
        QList<VlessLink> links;
        int skipped = 0;
    };
    void load();
    void save();
    void publishLists();
    const VlessLink *server(const QString &id) const;
    // call — вызов Import, ждущий ответа (base — сколько своих серверов он уже добавил); пусто — ответа не ждут
    void fetch(const QString &groupId, const QDBusMessage &call = {}, int base = 0);
    void pingNext();
    void apply();                     // привести службу, DNS и State к выбранному
    void startTunnel(const VlessLink &l);
    void stopTunnel();
    void checkUp();
    void setDns(bool on);
    void fail(const QString &why);
    static bool systemctl(const QStringList &args);

    bool m_enabled = false, m_ruDirect = true;
    QString m_server;
    QList<VlessLink> m_manual;
    QList<Group> m_groups;
    QHash<QString, int> m_ping;      // id → мс (−1 — не отвечает)
    struct PingJob { QString id, host; int port; };
    QList<PingJob> m_pingQueue;
    int m_pingRunning = 0;
    QNetworkAccessManager *m_net = nullptr;
    QTimer m_upCheck;                // ждём xray0 после запуска службы
    int m_upTries = 0;
    QTimer m_stats;                  // Rx/Tx, пока включён
    QTimer m_refresh;                // подписки — по их интервалу
    QTimer m_netChange;              // основное подключение сменилось — переподключить (с задержкой)
    QString m_primary;
};
