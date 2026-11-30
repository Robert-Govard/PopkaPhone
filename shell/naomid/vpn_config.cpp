#include "vpn_config.h"

#include <QHostAddress>
#include <QJsonArray>

namespace {

// российское — напрямую: базы Xray (geosite.dat, geoip.dat из архива выпуска) и зоны .ru, .рф, .su
const QJsonArray kRuDomains{QStringLiteral("geosite:category-ru"), QStringLiteral("domain:ru"),
                            QStringLiteral("domain:xn--p1ai"), QStringLiteral("domain:su")};

QJsonArray split(const QString &s)
{
    QJsonArray a;
    for (const QString &p : s.split(QLatin1Char(','), Qt::SkipEmptyParts))
        a.append(p.trimmed());
    return a;
}

QJsonObject streamSettings(const VlessLink &l)
{
    QJsonObject ss{{"network", l.network}, {"security", l.security}};
    if (l.network == QLatin1String("ws")) {
        ss.insert("wsSettings", QJsonObject{{"path", l.path.isEmpty() ? QStringLiteral("/") : l.path},
                                            {"host", l.hostHeader}});
    } else if (l.network == QLatin1String("grpc")) {
        QJsonObject g{{"serviceName", l.serviceName}, {"multiMode", l.mode == QLatin1String("multi")}};
        if (!l.authority.isEmpty())
            g.insert("authority", l.authority);
        ss.insert("grpcSettings", g);
    } else if (l.network == QLatin1String("xhttp")) {
        ss.insert("xhttpSettings", QJsonObject{{"path", l.path.isEmpty() ? QStringLiteral("/") : l.path},
                                               {"host", l.hostHeader},
                                               {"mode", l.mode.isEmpty() ? QStringLiteral("auto") : l.mode}});
    } else if (l.network == QLatin1String("httpupgrade")) {
        ss.insert("httpupgradeSettings", QJsonObject{{"path", l.path.isEmpty() ? QStringLiteral("/") : l.path},
                                                     {"host", l.hostHeader}});
    } else if (l.network == QLatin1String("tcp") && l.headerType == QLatin1String("http")) {
        const QJsonObject request{{"path", QJsonArray{l.path.isEmpty() ? QStringLiteral("/") : l.path}},
                                  {"headers", QJsonObject{{"Host", QJsonArray{l.hostHeader}}}}};
        const QJsonObject header{{"type", "http"}, {"request", request}};
        ss.insert("tcpSettings", QJsonObject{{"header", header}});
    }
    const QString fp = l.fp.isEmpty() ? QStringLiteral("chrome") : l.fp;
    if (l.security == QLatin1String("reality")) {
        ss.insert("realitySettings", QJsonObject{{"serverName", l.sni}, {"fingerprint", fp}, {"publicKey", l.pbk},
                                                 {"shortId", l.sid}, {"spiderX", l.spx}});
    } else if (l.security == QLatin1String("tls")) {
        QJsonObject tls{{"serverName", l.sni.isEmpty() ? l.host : l.sni}, {"fingerprint", fp}};
        if (!l.alpn.isEmpty())
            tls.insert("alpn", split(l.alpn));
        ss.insert("tlsSettings", tls);
    }
    return ss;
}

} // namespace

QJsonObject xrayConfig(const VlessLink &l, bool ruDirect)
{
    QJsonObject user{{"id", l.uuid}, {"encryption", "none"}};
    if (!l.flow.isEmpty())
        user.insert("flow", l.flow);
    const QJsonObject vnext{{"address", l.host}, {"port", l.port}, {"users", QJsonArray{user}}};
    const QJsonObject proxy{{"tag", "proxy"},
                            {"protocol", "vless"},
                            {"settings", QJsonObject{{"vnext", QJsonArray{vnext}}}},
                            {"streamSettings", streamSettings(l)}};

    const QJsonObject tun{
        {"tag", "tun"},
        {"port", 0},
        {"protocol", "tun"},
        {"settings", QJsonObject{
            {"name", vpn::kTun},
            {"mtu", 1500},
            {"gateway", QJsonArray{vpn::kTunGateway4, vpn::kTunGateway6}},
            {"autoSystemRoutingTable", QJsonArray{"0.0.0.0/0", "::/0"}},
            {"autoOutboundsInterface", "auto"}}},
        // имя сайта — из первых байтов соединения (TLS, HTTP, QUIC): по нему правила «российское — напрямую»; только
        // для маршрута — соединение идёт на тот же адрес
        {"sniffing", QJsonObject{{"enabled", true}, {"destOverride", QJsonArray{"http", "tls", "quic"}},
                                 {"routeOnly", true}}}};

    // сервер VPN — мимо туннеля (на случай, если привязка сокетов Xray к интерфейсу не сработает)
    const bool serverIp = !QHostAddress(l.host).isNull();
    QJsonObject serverDirect{{"type", "field"}, {"outboundTag", "direct"}};
    serverDirect.insert(serverIp ? "ip" : "domain",
                        QJsonArray{serverIp ? l.host : QStringLiteral("full:") + l.host});

    QJsonArray rules{
        QJsonObject{{"type", "field"}, {"inboundTag", QJsonArray{"tun"}}, {"port", "53"}, {"outboundTag", "dns-out"}},
        QJsonObject{{"type", "field"}, {"ip", QJsonArray{"geoip:private"}}, {"outboundTag", "direct"}},
        serverDirect};
    QJsonArray dnsServers;
    if (ruDirect) {
        rules.append(QJsonObject{{"type", "field"}, {"domain", kRuDomains}, {"outboundTag", "direct"}});
        rules.append(QJsonObject{{"type", "field"}, {"ip", QJsonArray{"geoip:ru"}}, {"outboundTag", "direct"}});
        dnsServers.append(QJsonObject{{"address", "77.88.8.8"}, {"domains", kRuDomains}, {"skipFallback", true}});
    }
    rules.append(QJsonObject{{"type", "field"}, {"network", "tcp,udp"}, {"outboundTag", "proxy"}});
    dnsServers.append("1.1.1.1");
    dnsServers.append("8.8.8.8");

    return QJsonObject{
        {"log", QJsonObject{{"loglevel", "warning"}, {"access", "none"}}},
        {"dns", QJsonObject{{"servers", dnsServers}}},
        {"inbounds", QJsonArray{tun}},
        {"outbounds", QJsonArray{proxy,
                                 QJsonObject{{"tag", "direct"}, {"protocol", "freedom"}},
                                 QJsonObject{{"tag", "block"}, {"protocol", "blackhole"}},
                                 QJsonObject{{"tag", "dns-out"}, {"protocol", "dns"}}}},
        {"routing", QJsonObject{{"domainStrategy", "IPIfNonMatch"}, {"rules", rules}}}};
}
