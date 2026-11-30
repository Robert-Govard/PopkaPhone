// naomid — разбор ссылок VLESS и подписок для VPN (docs/VPN.md). Только разбор: без сети и файлов, чтобы его
// проверяла отдельная программа (device/vpn/vpn_links_test) на выдуманных образцах.
#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

#include <optional>

// Сервер VLESS — поля ссылки vless://UUID@host:port?параметры#имя (или исходящего JSON-конфигурации Xray)
struct VlessLink {
    QString id;          // устойчивый: первые 12 hex SHA-1 от ссылки без имени
    QString name, uuid, host;
    int port = 0;
    QString security;    // none | tls | reality
    QString sni, fp, alpn, pbk, sid, spx, flow;
    QString network;     // type ссылки: tcp | ws | grpc | xhttp | httpupgrade
    QString headerType, hostHeader, path, serviceName, mode, authority;
    QString raw;         // исходная ссылка (для JSON-конфигураций — компактный JSON исходящего)
};

std::optional<VlessLink> parseVless(const QString &line);

// Тело подписки: список ссылок по строке, он же в base64 (обычном или URL-safe, с паддингом и без), или JSON
// конфигураций Xray (одна или массив; берутся исходящие vless). error — понятная пользователю причина, если ссылок нет
struct ParsedList {
    QList<VlessLink> links;
    int skipped = 0;     // непустых строк, которые не VLESS или неполные
    QString error;
};
ParsedList parseSubscriptionBody(const QByteArray &body);

// Заголовки ответа подписки: profile-title (бывает «base64:…»), subscription-userinfo, profile-update-interval (часы)
struct SubscriptionMeta {
    QString title;
    qint64 upload = 0, download = 0, total = 0, expire = 0;   // байты; expire — время Unix, 0 — бессрочно
    int intervalHours = 24;
};
SubscriptionMeta parseSubscriptionHeaders(const QList<QPair<QByteArray, QByteArray>> &headers);
