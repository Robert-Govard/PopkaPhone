#include "vpn_links.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace {

QString stableId(const QString &raw)
{
    return QString::fromLatin1(QCryptographicHash::hash(raw.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
}

bool isUuid(const QString &s)
{
    static const QRegularExpression re(QStringLiteral("^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-"
                                                      "[0-9a-fA-F]{12}$"));
    return re.match(s).hasMatch();
}

// base64 обычный или URL-safe, с паддингом и без; не base64 — пусто
QByteArray fromAnyBase64(QByteArray s)
{
    s = s.simplified().replace(' ', QByteArray());
    if (s.isEmpty())
        return {};
    const auto r = QByteArray::fromBase64Encoding(s, QByteArray::Base64UrlEncoding
                                                         | QByteArray::AbortOnBase64DecodingErrors);
    if (r)
        return *r;
    const auto r2 = QByteArray::fromBase64Encoding(s, QByteArray::AbortOnBase64DecodingErrors);
    return r2 ? *r2 : QByteArray();
}

QString str(const QJsonObject &o, const char *key) { return o.value(QLatin1String(key)).toString(); }

// исходящий vless из JSON Xray: settings.vnext[0] (старая форма) или плоские settings (address, port, id)
std::optional<VlessLink> fromOutbound(const QJsonObject &out, const QString &remarks)
{
    if (str(out, "protocol") != QLatin1String("vless"))
        return std::nullopt;
    const QJsonObject settings = out.value(QLatin1String("settings")).toObject();
    QJsonObject server = settings, user = settings;
    const QJsonArray vnext = settings.value(QLatin1String("vnext")).toArray();
    if (!vnext.isEmpty()) {
        server = vnext.first().toObject();
        user = server.value(QLatin1String("users")).toArray().first().toObject();
    }
    VlessLink l;
    l.host = str(server, "address");
    l.port = server.value(QLatin1String("port")).toInt();
    l.uuid = str(user, "id");
    l.flow = str(user, "flow");
    if (l.host.isEmpty() || l.port <= 0 || l.port > 65535 || !isUuid(l.uuid))
        return std::nullopt;
    const QJsonObject ss = out.value(QLatin1String("streamSettings")).toObject();
    l.network = str(ss, "network").isEmpty() ? QStringLiteral("tcp") : str(ss, "network");
    l.security = str(ss, "security").isEmpty() ? QStringLiteral("none") : str(ss, "security");
    const QJsonObject reality = ss.value(QLatin1String("realitySettings")).toObject();
    const QJsonObject tls = ss.value(QLatin1String("tlsSettings")).toObject();
    if (l.security == QLatin1String("reality")) {
        l.sni = str(reality, "serverName");
        l.fp = str(reality, "fingerprint");
        l.pbk = str(reality, "publicKey");
        l.sid = str(reality, "shortId");
        l.spx = str(reality, "spiderX");
    } else if (l.security == QLatin1String("tls")) {
        l.sni = str(tls, "serverName");
        l.fp = str(tls, "fingerprint");
        QStringList alpn;
        for (const QJsonValue &v : tls.value(QLatin1String("alpn")).toArray())
            alpn << v.toString();
        l.alpn = alpn.join(QLatin1Char(','));
    }
    const QJsonObject ws = ss.value(QLatin1String("wsSettings")).toObject();
    const QJsonObject grpc = ss.value(QLatin1String("grpcSettings")).toObject();
    const QJsonObject xhttp = ss.value(QLatin1String("xhttpSettings")).toObject();
    const QJsonObject hu = ss.value(QLatin1String("httpupgradeSettings")).toObject();
    if (l.network == QLatin1String("ws")) {
        l.path = str(ws, "path");
        l.hostHeader = str(ws, "host");
        if (l.hostHeader.isEmpty())
            l.hostHeader = ws.value(QLatin1String("headers")).toObject().value(QLatin1String("Host")).toString();
    } else if (l.network == QLatin1String("grpc")) {
        l.serviceName = str(grpc, "serviceName");
        l.authority = str(grpc, "authority");
        l.mode = grpc.value(QLatin1String("multiMode")).toBool() ? QStringLiteral("multi") : QStringLiteral("gun");
    } else if (l.network == QLatin1String("xhttp")) {
        l.path = str(xhttp, "path");
        l.hostHeader = str(xhttp, "host");
        l.mode = str(xhttp, "mode");
    } else if (l.network == QLatin1String("httpupgrade")) {
        l.path = str(hu, "path");
        l.hostHeader = str(hu, "host");
    }
    l.name = remarks.isEmpty() ? str(out, "tag") : remarks;
    l.raw = QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
    l.id = stableId(l.raw);
    return l;
}

ParsedList fromJson(const QJsonDocument &doc)
{
    ParsedList r;
    QJsonArray configs = doc.isArray() ? doc.array() : QJsonArray{doc.object()};
    for (const QJsonValue &c : configs) {
        const QJsonObject cfg = c.toObject();
        const QString remarks = str(cfg, "remarks");
        for (const QJsonValue &o : cfg.value(QLatin1String("outbounds")).toArray()) {
            const QJsonObject out = o.toObject();
            if (str(out, "protocol") != QLatin1String("vless"))
                continue;
            if (auto l = fromOutbound(out, remarks))
                r.links << *l;
            else
                ++r.skipped;
        }
    }
    if (r.links.isEmpty())
        r.error = QStringLiteral("в конфигурации нет серверов VLESS");
    return r;
}

ParsedList fromLines(const QString &text)
{
    ParsedList r;
    QStringList seen;
    for (QString line : text.split(QRegularExpression(QStringLiteral("[\r\n]+")))) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        if (auto l = parseVless(line)) {
            if (!seen.contains(l->id)) {
                seen << l->id;
                r.links << *l;
            }
        } else {
            ++r.skipped;
        }
    }
    if (r.links.isEmpty())
        r.error = r.skipped ? QStringLiteral("нет ссылок VLESS (пропущено %1)").arg(r.skipped)
                            : QStringLiteral("подписка пуста");
    return r;
}

bool isHappCrypt(const QByteArray &s)
{
    return s.trimmed().startsWith("happ://");
}

} // namespace

std::optional<VlessLink> parseVless(const QString &line)
{
    const QString s = line.trimmed();
    if (!s.startsWith(QLatin1String("vless://"), Qt::CaseInsensitive))
        return std::nullopt;
    const QUrl url(s, QUrl::TolerantMode);
    if (!url.isValid())
        return std::nullopt;
    VlessLink l;
    l.uuid = url.userName(QUrl::FullyDecoded);
    l.host = url.host(QUrl::FullyDecoded);
    l.port = url.port(-1);
    if (!isUuid(l.uuid) || l.host.isEmpty() || l.port <= 0 || l.port > 65535)
        return std::nullopt;
    const QUrlQuery q(url);
    auto v = [&q](const char *key) { return q.queryItemValue(QLatin1String(key), QUrl::FullyDecoded); };
    l.security = v("security").isEmpty() ? QStringLiteral("none") : v("security").toLower();
    l.sni = v("sni");
    l.fp = v("fp");
    l.alpn = v("alpn");
    l.pbk = v("pbk");
    l.sid = v("sid");
    l.spx = v("spx");
    l.flow = v("flow");
    l.network = v("type").isEmpty() ? QStringLiteral("tcp") : v("type").toLower();
    l.headerType = v("headerType");
    l.hostHeader = v("host");
    l.path = v("path");
    l.serviceName = v("serviceName");
    l.mode = v("mode");
    l.authority = v("authority");
    l.name = url.fragment(QUrl::FullyDecoded);
    if (l.name.isEmpty())
        l.name = l.host;
    l.raw = s;
    l.id = stableId(s.section(QLatin1Char('#'), 0, 0));
    return l;
}

ParsedList parseSubscriptionBody(const QByteArray &body)
{
    const QByteArray b = body.trimmed();
    if (b.isEmpty())
        return {{}, 0, QStringLiteral("подписка пуста")};
    if (isHappCrypt(b))
        return {{}, 0, QStringLiteral("ссылки зашифрованы для Happ — не поддерживается")};
    if (b.startsWith('[') || b.startsWith('{')) {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(b, &err);
        if (err.error == QJsonParseError::NoError)
            return fromJson(doc);
    }
    if (b.contains("://"))
        return fromLines(QString::fromUtf8(b));
    const QByteArray decoded = fromAnyBase64(b);
    if (isHappCrypt(decoded))
        return {{}, 0, QStringLiteral("ссылки зашифрованы для Happ — не поддерживается")};
    if (decoded.contains("://"))
        return fromLines(QString::fromUtf8(decoded));
    if (b.startsWith('<'))
        return {{}, 0, QStringLiteral("вместо подписки пришла страница (HTML)")};
    return {{}, 0, QStringLiteral("подписка не разобрана")};
}

SubscriptionMeta parseSubscriptionHeaders(const QList<QPair<QByteArray, QByteArray>> &headers)
{
    SubscriptionMeta m;
    for (const auto &[rawName, rawValue] : headers) {
        const QByteArray name = rawName.trimmed().toLower();
        const QByteArray value = rawValue.trimmed();
        if (name == "profile-title") {
            m.title = value.startsWith("base64:") ? QString::fromUtf8(fromAnyBase64(value.mid(7)))
                                                  : QString::fromUtf8(value);
        } else if (name == "subscription-userinfo") {
            for (const QByteArray &part : value.split(';')) {
                const qsizetype eq = part.indexOf('=');
                if (eq < 0)
                    continue;
                const QByteArray k = part.left(eq).trimmed().toLower();
                const qint64 n = part.mid(eq + 1).trimmed().toLongLong();
                if (k == "upload") m.upload = n;
                else if (k == "download") m.download = n;
                else if (k == "total") m.total = n;
                else if (k == "expire") m.expire = n;
            }
        } else if (name == "profile-update-interval") {
            const int h = value.toInt();
            if (h > 0)
                m.intervalHours = h;
        }
    }
    return m;
}
