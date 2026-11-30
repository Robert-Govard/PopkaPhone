// НаомиФон — проверка разбора ссылок VLESS и подписок (shell/naomid/vpn_links.*; docs/VPN.md) и конфигурации Xray
// (vpn_config.*). Образцы — выдуманные: UUID, ключи, адреса документации (192.0.2.x, 2001:db8::, example.com).
//   vpn_links_test                 проверки; итог — PASS или FAIL с перечнем
//   vpn_links_test configs ПАПКА   ещё и конфигурации Xray по образцам — для `xray run -test -c` на телефоне
#include "vpn_links.h"
#include "vpn_config.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>

#include <cstdio>

static int g_fail = 0;
static void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        ++g_fail;
}

static const char kUuid[] = "11111111-2222-4333-8444-555555555555";
static const QString kReality = QStringLiteral(
    "vless://11111111-2222-4333-8444-555555555555@192.0.2.10:443?encryption=none&security=reality&sni=www.example.com"
    "&fp=chrome&pbk=AbCdEfGhIjKlMnOpQrStUvWxYz0123456789-_abcde&sid=6ba85179e30d4fc2&spx=%2F&flow=xtls-rprx-vision"
    "&type=tcp&headerType=none#%D0%93%D0%B5%D1%80%D0%BC%D0%B0%D0%BD%D0%B8%D1%8F%20%F0%9F%87%A9%F0%9F%87%AA");
static const QString kWsTls = QStringLiteral(
    "vless://11111111-2222-4333-8444-555555555556@cdn.example.com:8443?security=tls&sni=cdn.example.com&alpn=h2%2Chttp%2F1.1"
    "&fp=firefox&type=ws&host=ws.example.com&path=%2Fws%3Fed%3D2048#WS");
static const QString kGrpc = QStringLiteral(
    "vless://11111111-2222-4333-8444-555555555557@192.0.2.11:443?security=reality&sni=example.org&pbk=AQIDBAUGBwgJCgsMDQ4PEBESExQVFhcYGRobHB0eHyA&sid=ab"
    "&type=grpc&serviceName=svc&mode=multi#gRPC");
static const QString kXhttp = QStringLiteral(
    "vless://11111111-2222-4333-8444-555555555558@[2001:db8::1]:2053?security=tls&sni=x.example.com&type=xhttp"
    "&path=%2Fx&mode=auto#XHTTP%20v6");

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const auto r = parseVless(kReality);
    check(r.has_value(), "Reality: разобрана");
    if (r) {
        check(r->uuid == QLatin1String(kUuid), "Reality: uuid");
        check(r->host == "192.0.2.10" && r->port == 443, "Reality: адрес");
        check(r->security == "reality" && r->sni == "www.example.com" && r->fp == "chrome", "Reality: security/sni/fp");
        check(r->pbk == "AbCdEfGhIjKlMnOpQrStUvWxYz0123456789-_abcde" && r->sid == "6ba85179e30d4fc2", "Reality: pbk/sid");
        check(r->spx == "/" && r->flow == "xtls-rprx-vision" && r->network == "tcp", "Reality: spx/flow/tcp");
        check(r->name == QString::fromUtf8("Германия 🇩🇪"), "Reality: имя из фрагмента (кириллица, эмодзи)");
        check(r->id.size() == 12, "Reality: id — 12 hex");
        const auto renamed = parseVless(QString(kReality).replace("#%D0%93", "#X"));
        check(renamed && renamed->id == r->id, "id не зависит от имени");
    }
    const auto ws = parseVless(kWsTls);
    check(ws && ws->network == "ws" && ws->hostHeader == "ws.example.com" && ws->path == "/ws?ed=2048"
              && ws->alpn == "h2,http/1.1" && ws->security == "tls", "TLS ws: host/path/alpn");
    const auto g = parseVless(kGrpc);
    check(g && g->network == "grpc" && g->serviceName == "svc" && g->mode == "multi", "gRPC: serviceName/mode");
    const auto x = parseVless(kXhttp);
    check(x && x->host == "2001:db8::1" && x->port == 2053 && x->network == "xhttp" && x->path == "/x"
              && x->name == "XHTTP v6", "xhttp, IPv6 в скобках");
    check(!parseVless(QStringLiteral("vless://11111111-2222-4333-8444-555555555555@192.0.2.1?security=none")),
          "без порта — нет");
    check(!parseVless(QStringLiteral("vless://@192.0.2.1:443")), "без uuid — нет");
    check(!parseVless(QStringLiteral("vmess://eyJhZGQiOiIxIn0=")), "vmess — нет");
    check(!parseVless(QStringLiteral("vless://not-a-uuid@192.0.2.1:443")), "uuid не той формы — нет");

    // подписка: base64 URL-safe без паддинга, три ссылки и строка мусора
    const QByteArray list = (kReality + "\n" + kWsTls + "\r\n" + kGrpc + "\nмусор\n").toUtf8();
    QByteArray b64 = list.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const ParsedList p1 = parseSubscriptionBody(b64);
    check(p1.links.size() == 3 && p1.skipped == 1 && p1.error.isEmpty(), "подписка base64url без паддинга: 3 + 1 пропуск");
    const ParsedList p2 = parseSubscriptionBody(list);
    check(p2.links.size() == 3 && p2.skipped == 1, "подписка списком");
    const ParsedList p3 = parseSubscriptionBody(list.toBase64());
    check(p3.links.size() == 3, "подписка base64 обычный");
    const ParsedList html = parseSubscriptionBody("<!DOCTYPE html><html><body>Login</body></html>");
    check(html.links.isEmpty() && !html.error.isEmpty(), "HTML — ошибка");
    const ParsedList crypt = parseSubscriptionBody("happ://crypt3/AAAABBBBCCCC");
    check(crypt.links.isEmpty() && crypt.error.contains("Happ"), "happ://crypt — ошибка про Happ");
    const ParsedList empty = parseSubscriptionBody("");
    check(empty.links.isEmpty() && !empty.error.isEmpty(), "пусто — ошибка");
    const QByteArray json = R"([{"remarks":"A","outbounds":[{"protocol":"vless","tag":"proxy","settings":{"vnext":[{"address":"192.0.2.20","port":443,"users":[{"id":"11111111-2222-4333-8444-555555555559","encryption":"none","flow":"xtls-rprx-vision"}]}]},"streamSettings":{"network":"tcp","security":"reality","realitySettings":{"serverName":"example.net","fingerprint":"chrome","publicKey":"KCkqKywtLi8wMTIzNDU2Nzg5Ojs8PT4_QEFCQ0RFRkc","shortId":"01"}}},{"protocol":"freedom","tag":"direct"}]},
{"remarks":"B","outbounds":[{"protocol":"vless","settings":{"vnext":[{"address":"192.0.2.21","port":8443,"users":[{"id":"11111111-2222-4333-8444-55555555555a","encryption":"none"}]}]},"streamSettings":{"network":"ws","security":"tls","tlsSettings":{"serverName":"b.example.net"},"wsSettings":{"path":"/b","headers":{"Host":"b.example.net"}}}}]}])";
    const ParsedList pj = parseSubscriptionBody(json);
    check(pj.links.size() == 2, "JSON Xray: два vless");
    if (pj.links.size() == 2) {
        check(pj.links[0].name == "A" && pj.links[0].security == "reality" && pj.links[0].pbk == "KCkqKywtLi8wMTIzNDU2Nzg5Ojs8PT4_QEFCQ0RFRkc"
                  && pj.links[0].flow == "xtls-rprx-vision", "JSON Xray: Reality");
        check(pj.links[1].network == "ws" && pj.links[1].path == "/b" && pj.links[1].hostHeader == "b.example.net",
              "JSON Xray: ws");
    }

    const SubscriptionMeta m = parseSubscriptionHeaders({
        {"Profile-Title", "base64:0J/RgNC+0LLQsA=="},
        {"subscription-userinfo", "upload=100; download=2048; total=10737418240; expire=1798761600"},
        {"profile-update-interval", "12"}});
    check(m.title == QString::fromUtf8("Прова"), "заголовок base64: имя подписки");
    check(m.upload == 100 && m.download == 2048 && m.total == 10737418240LL && m.expire == 1798761600, "userinfo");
    check(m.intervalHours == 12, "интервал обновления");
    check(parseSubscriptionHeaders({}).intervalHours == 24, "интервал по умолчанию — 24 ч");
    check(parseSubscriptionHeaders({{"profile-title", "Простое имя"}}).title == QString::fromUtf8("Простое имя"),
          "заголовок без base64");

    if (argc > 2 && QByteArray(argv[1]) == "configs") {
        QDir().mkpath(argv[2]);
        int n = 0;
        for (const QString &s : {kReality, kWsTls, kGrpc, kXhttp})
            for (bool ru : {true, false}) {
                QFile f(QDir(argv[2]).filePath(QStringLiteral("c%1.json").arg(++n)));
                if (f.open(QIODevice::WriteOnly))
                    f.write(QJsonDocument(xrayConfig(*parseVless(s), ru)).toJson());
            }
        for (const VlessLink &l : pj.links) {
            QFile f(QDir(argv[2]).filePath(QStringLiteral("c%1.json").arg(++n)));
            if (f.open(QIODevice::WriteOnly))
                f.write(QJsonDocument(xrayConfig(l, true)).toJson());
        }
        std::printf("конфигураций: %d\n", n);
    }
    std::printf("%s\n", g_fail ? "FAIL" : "PASS");
    return g_fail ? 1 : 0;
}
