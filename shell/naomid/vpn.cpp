#include "vpn.h"
#include "vpn_config.h"

#include <QCryptographicHash>
#include <QDBusObjectPath>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSaveFile>
#include <QHostAddress>
#include <QHostInfo>
#include <QSocketNotifier>
#include <QUrl>

#include <algorithm>
#include <memory>
#include <arpa/inet.h>
#include <cerrno>
#include <climits>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcVpn, "naomid.vpn")

namespace {

const char kDir[] = "/home/phablet/.config/naomi/vpn";
const char kFile[] = "/home/phablet/.config/naomi/vpn/vpn.json";
const char kXray[] = "/home/phablet/naomi/opt/xray/xray";
const char kRunDir[] = "/run/naomi/vpn";
const char kConfig[] = "/run/naomi/vpn/config.json";
const char kNmRun[] = "/run/NetworkManager/conf.d";
// DNS системы — в туннель, пока VPN включён; /run — после перезагрузки его нет (не останется «залипшим»)
const char kDnsConf[] = "/run/NetworkManager/conf.d/95-naomi-vpn.conf";
// xray0 — не дело NetworkManager: иначе он сочтёт его основным подключением (маршрут по умолчанию с метрикой 1), и
// «сеть сменилась — переподключить» пошло бы по кругу. Своя секция — не трогает unmanaged-devices других файлов
const char kTunConf[] = "/run/NetworkManager/conf.d/94-naomi-vpn-tun.conf";
const char kService[] = "naomi-vpn.service";
const char kDefaultUa[] = "v2rayN/7.0";
constexpr uid_t kPhablet = 32011;
constexpr int kPingParallel = 8;
constexpr int kPingTimeoutMs = 3000;

QString shortId(const QString &s)
{
    return QString::fromLatin1(QCryptographicHash::hash(s.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
}

// файл — только phablet, 600; каталог — 700
bool writePrivate(const QString &path, const QByteArray &data, uid_t owner)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    if (!f.commit())
        return false;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return owner == 0 || ::chown(QFile::encodeName(path).constData(), owner, owner) == 0;
}

bool run(const QString &program, const QStringList &args)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    p.start(program, args);
    return p.waitForFinished(20000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

void reloadNm()
{
    run(QStringLiteral("nmcli"), {QStringLiteral("general"), QStringLiteral("reload"), QStringLiteral("conf,dns-full")});
}

QVariantMap linkMap(const VlessLink &l, const QString &group, int ping)
{
    return {{"id", l.id}, {"name", l.name}, {"host", l.host}, {"port", l.port}, {"security", l.security},
            {"transport", l.network}, {"group", group}, {"ping", ping}};
}

} // namespace

Vpn::Vpn(QObject *parent)
    : BusObject("/org/naomi/Phone/Vpn", "org.naomi.Phone.Vpn", parent)
    , m_net(new QNetworkAccessManager(this))
{
    set("State", "off");
    set("Error", QString());
    set("Rx", qlonglong(0));
    set("Tx", qlonglong(0));

    m_upCheck.setInterval(500);
    connect(&m_upCheck, &QTimer::timeout, this, &Vpn::checkUp);
    m_stats.setInterval(2000);
    connect(&m_stats, &QTimer::timeout, this, [this] {
        auto read = [](const char *what) {
            QFile f(QStringLiteral("/sys/class/net/%1/statistics/%2").arg(vpn::kTun, what));
            return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed().toLongLong() : 0;
        };
        set("Rx", read("rx_bytes"));
        set("Tx", read("tx_bytes"));
    });
    m_refresh.setInterval(30 * 60 * 1000);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (const Group &g : std::as_const(m_groups))
            if (now - g.updated >= qint64(g.meta.intervalHours) * 3600)
                fetch(g.id);
    });
    m_refresh.start();
    m_netChange.setSingleShot(true);
    m_netChange.setInterval(2000);
    connect(&m_netChange, &QTimer::timeout, this, [this] {
        if (m_enabled) {
            qCInfo(lcVpn, "сеть сменилась — переподключаю");
            apply();
        }
    });
    bus().connect("org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
                  "org.freedesktop.DBus.Properties", "PropertiesChanged", this,
                  SLOT(onNmChanged(QString,QVariantMap,QStringList)));

    QDir().mkpath(QLatin1String(kNmRun));
    QFile tun{QLatin1String(kTunConf)};
    if (!tun.exists() && tun.open(QIODevice::WriteOnly)) {
        tun.write(QByteArray("# НаомиФон: xray0 (VPN, docs/VPN.md) — не дело NetworkManager\n[device-naomi-vpn]\n"
                             "match-device=interface-name:") + vpn::kTun + "\nmanaged=0\n");
        tun.close();
        reloadNm();
    }

    load();
    // VPN выключен, а DNS-файл остался (naomid упал, пока был включён) — убрать: иначе DNS в несуществующий туннель
    if (!m_enabled && QFile::exists(QLatin1String(kDnsConf)))
        setDns(false);
    publishLists();
    apply();
    if (!m_manual.isEmpty() || !m_groups.isEmpty())
        QTimer::singleShot(5000, this, &Vpn::Ping);
}

// --- хранение -------------------------------------------------------------------------------------------------

void Vpn::load()
{
    QFile f{QLatin1String(kFile)};
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    m_enabled = o.value("enabled").toBool();
    m_ruDirect = o.value("ruDirect").toBool(true);
    m_server = o.value("server").toString();
    for (const QJsonValue &v : o.value("manual").toArray())
        if (auto l = parseVless(v.toString()))
            m_manual << *l;
    for (const QJsonValue &v : o.value("groups").toArray()) {
        const QJsonObject j = v.toObject();
        Group g;
        g.id = j.value("id").toString();
        g.url = j.value("url").toString();
        g.userAgent = j.value("userAgent").toString(QLatin1String(kDefaultUa));
        g.title = j.value("title").toString();
        g.error = j.value("error").toString();
        g.updated = qint64(j.value("updated").toDouble());
        g.body = QByteArray::fromBase64(j.value("body").toString().toLatin1());
        g.meta.upload = qint64(j.value("upload").toDouble());
        g.meta.download = qint64(j.value("download").toDouble());
        g.meta.total = qint64(j.value("total").toDouble());
        g.meta.expire = qint64(j.value("expire").toDouble());
        g.meta.intervalHours = j.value("interval").toInt(24);
        const ParsedList p = parseSubscriptionBody(g.body);
        g.links = p.links;
        g.skipped = p.skipped;
        if (!g.url.isEmpty())
            m_groups << g;
    }
}

void Vpn::save()
{
    QJsonArray manual, groups;
    for (const VlessLink &l : std::as_const(m_manual))
        manual.append(l.raw);
    for (const Group &g : std::as_const(m_groups))
        groups.append(QJsonObject{{"id", g.id}, {"url", g.url}, {"userAgent", g.userAgent}, {"title", g.title},
                                  {"error", g.error}, {"updated", double(g.updated)},
                                  {"body", QString::fromLatin1(g.body.toBase64())},
                                  {"upload", double(g.meta.upload)}, {"download", double(g.meta.download)},
                                  {"total", double(g.meta.total)}, {"expire", double(g.meta.expire)},
                                  {"interval", g.meta.intervalHours}});
    const QJsonObject o{{"enabled", m_enabled}, {"ruDirect", m_ruDirect}, {"server", m_server},
                        {"manual", manual}, {"groups", groups}};
    QDir().mkpath(QLatin1String(kDir));
    QFile::setPermissions(QLatin1String(kDir), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    (void)!::chown(kDir, kPhablet, kPhablet);
    if (!writePrivate(QLatin1String(kFile), QJsonDocument(o).toJson(QJsonDocument::Indented), kPhablet))
        qCWarning(lcVpn, "не сохранить настройки VPN");
}

void Vpn::publishLists()
{
    QVariantList servers, groups;
    for (const VlessLink &l : std::as_const(m_manual))
        servers << linkMap(l, QString(), m_ping.value(l.id, 0));
    for (const Group &g : std::as_const(m_groups)) {
        for (const VlessLink &l : g.links)
            servers << linkMap(l, g.id, m_ping.value(l.id, 0));
        groups << QVariantMap{{"id", g.id}, {"title", g.title.isEmpty() ? QUrl(g.url).host() : g.title},
                              {"host", QUrl(g.url).host()}, {"updated", g.updated},
                              {"used", g.meta.upload + g.meta.download}, {"total", g.meta.total},
                              {"expire", g.meta.expire}, {"count", int(g.links.size())}, {"skipped", g.skipped},
                              {"error", g.error}};
    }
    set("Servers", servers);
    set("Groups", groups);
    set("Server", m_server);
    set("RuDirect", m_ruDirect);
    set("Enabled", m_enabled);
}

const VlessLink *Vpn::server(const QString &id) const
{
    for (const VlessLink &l : m_manual)
        if (l.id == id)
            return &l;
    for (const Group &g : m_groups)
        for (const VlessLink &l : g.links)
            if (l.id == id)
                return &l;
    return nullptr;
}

// --- методы ---------------------------------------------------------------------------------------------------

void Vpn::SetEnabled(bool on)
{
    if (on && !server(m_server)) {   // не выбран — первый
        const QVariantList servers = prop("Servers").toList();
        if (!servers.isEmpty())
            m_server = servers.first().toMap().value("id").toString();
    }
    m_enabled = on;
    save();
    publishLists();
    apply();
}

void Vpn::Select(const QString &id)
{
    if (!server(id) || id == m_server)
        return;
    m_server = id;
    save();
    publishLists();
    if (m_enabled)
        apply();
}

int Vpn::Import(const QString &text)
{
    int added = 0;
    QStringList urls;
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
            || line.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)) {
            urls << line;
        } else if (auto l = parseVless(line)) {
            if (!server(l->id)) {
                m_manual << *l;
                ++added;
            }
        }
    }
    if (added && !server(m_server))
        m_server = m_manual.first().id;
    QString first;
    for (const QString &url : std::as_const(urls)) {
        const QString id = shortId(url);
        bool known = false;
        for (const Group &g : std::as_const(m_groups))
            known = known || g.id == id;
        if (!known) {
            Group g;
            g.id = id;
            g.url = url;
            g.userAgent = QLatin1String(kDefaultUa);
            m_groups << g;
        }
        if (first.isEmpty())
            first = id;
        else
            fetch(id);
    }
    save();
    publishLists();
    qCInfo(lcVpn, "добавлено своих серверов: %d, подписок: %lld", added, qlonglong(urls.size()));
    if (!first.isEmpty()) {
        if (calledFromDBus()) {   // ответ — когда подписка загрузится: число её серверов и своих
            setDelayedReply(true);
            fetch(first, message(), added);
        } else {
            fetch(first);
        }
        return added;
    }
    if (added)
        Ping();
    return added;
}

void Vpn::Remove(const QString &id)
{
    bool removed = false;
    for (int i = 0; i < m_manual.size(); ++i)
        if (m_manual[i].id == id) {
            m_manual.removeAt(i);
            removed = true;
            break;
        }
    for (int i = 0; !removed && i < m_groups.size(); ++i)
        if (m_groups[i].id == id) {
            m_groups.removeAt(i);
            removed = true;
        }
    if (!removed)
        return;
    const bool wasCurrent = !server(m_server);
    save();
    publishLists();
    if (wasCurrent && m_enabled) {
        m_enabled = false;   // выбранный сервер ушёл — выключить, а не подключаться к случайному
        save();
        publishLists();
        apply();
    }
}

void Vpn::Refresh(const QString &groupId)
{
    for (const Group &g : std::as_const(m_groups))
        if (groupId.isEmpty() || g.id == groupId)
            fetch(g.id);
}

void Vpn::SetRuDirect(bool on)
{
    if (on == m_ruDirect)
        return;
    m_ruDirect = on;
    save();
    publishLists();
    if (m_enabled)
        apply();
}

// --- подписка -------------------------------------------------------------------------------------------------

void Vpn::fetch(const QString &groupId, const QDBusMessage &call, int base)
{
    QString url, ua;
    for (const Group &g : std::as_const(m_groups))
        if (g.id == groupId) {
            url = g.url;
            ua = g.userAgent;
        }
    if (url.isEmpty())
        return;
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, ua);
    req.setTransferTimeout(20000);
    QNetworkReply *r = m_net->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r, groupId, call, base] {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = r->readAll();
        int count = 0;
        QString error;
        for (Group &g : m_groups) {
            if (g.id != groupId)
                continue;
            // текст ошибки сети содержит адрес подписки — его не показываем и не пишем
            if (r->error() != QNetworkReply::NoError)
                error = QStringLiteral("подписка не загрузилась (ошибка сети %1)").arg(int(r->error()));
            else if (status != 200)
                error = QStringLiteral("подписка не загрузилась (HTTP %1)").arg(status);
            if (error.isEmpty()) {
                const ParsedList p = parseSubscriptionBody(body);
                if (p.links.isEmpty()) {
                    error = p.error;
                } else {
                    g.body = body;
                    g.links = p.links;
                    g.skipped = p.skipped;
                    g.meta = parseSubscriptionHeaders(r->rawHeaderPairs());
                    if (!g.meta.title.isEmpty())
                        g.title = g.meta.title;
                    g.updated = QDateTime::currentSecsSinceEpoch();
                    count = int(p.links.size());
                }
            }
            g.error = error;
            qCInfo(lcVpn, "подписка %s: %s", qPrintable(QUrl(g.url).host()),
                   error.isEmpty() ? qPrintable(QStringLiteral("%1 серверов, пропущено %2").arg(count).arg(g.skipped))
                                   : qPrintable(error));
        }
        if (!server(m_server)) {
            const QVariantList servers = (publishLists(), prop("Servers").toList());
            if (!servers.isEmpty())
                m_server = servers.first().toMap().value("id").toString();
        }
        save();
        publishLists();
        set("Error", error);
        if (call.type() == QDBusMessage::MethodCallMessage) {
            if (!error.isEmpty())
                bus().send(call.createErrorReply(QStringLiteral("org.naomi.Phone.Vpn.Error"), error));
            else
                bus().send(call.createReply(base + count));
        }
        if (count)
            Ping();
    });
}

// --- пинг: время TCP-подключения, до 8 сразу -------------------------------------------------------------------

void Vpn::Ping()
{
    m_pingQueue.clear();
    for (const VlessLink &l : std::as_const(m_manual))
        m_pingQueue << PingJob{l.id, l.host, l.port};
    for (const Group &g : std::as_const(m_groups))
        for (const VlessLink &l : g.links)
            m_pingQueue << PingJob{l.id, l.host, l.port};
    pingNext();
}

// Интерфейс маршрута по умолчанию мимо туннеля (наименьшая метрика, не xray0): к нему привязан сокет пинга — иначе
// при включённом VPN подключение уходит в TUN, а тот «принимает» любое соединение сам, за миллисекунду
static QByteArray physicalInterface()
{
    QFile f(QStringLiteral("/proc/net/route"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QByteArray best;
    int bestMetric = INT_MAX;
    f.readLine();   // заголовок
    while (!f.atEnd()) {
        const QList<QByteArray> c = f.readLine().simplified().split(' ');
        if (c.size() < 7 || c[1] != "00000000" || c[0] == vpn::kTun)
            continue;
        const int metric = c[6].toInt();
        if (metric < bestMetric) {
            bestMetric = metric;
            best = c[0];
        }
    }
    return best;
}

void Vpn::pingNext()
{
    while (m_pingRunning < kPingParallel && !m_pingQueue.isEmpty()) {
        const PingJob job = m_pingQueue.takeFirst();
        ++m_pingRunning;
        QHostInfo::lookupHost(job.host, this, [this, job](const QHostInfo &hi) {
            auto finish = [this, id = job.id](int ms) {
                m_ping.insert(id, ms);
                --m_pingRunning;
                if (m_pingRunning == 0 && m_pingQueue.isEmpty())
                    publishLists();
                pingNext();
            };
            if (hi.error() != QHostInfo::NoError || hi.addresses().isEmpty()) {
                finish(-1);
                return;
            }
            const QHostAddress a = hi.addresses().first();
            sockaddr_storage sa{};
            socklen_t len = 0;
            if (a.protocol() == QAbstractSocket::IPv6Protocol) {
                auto *s6 = reinterpret_cast<sockaddr_in6 *>(&sa);
                s6->sin6_family = AF_INET6;
                s6->sin6_port = htons(quint16(job.port));
                const Q_IPV6ADDR ip = a.toIPv6Address();
                memcpy(&s6->sin6_addr, &ip, sizeof ip);
                len = sizeof *s6;
            } else {
                auto *s4 = reinterpret_cast<sockaddr_in *>(&sa);
                s4->sin_family = AF_INET;
                s4->sin_port = htons(quint16(job.port));
                s4->sin_addr.s_addr = htonl(a.toIPv4Address());
                len = sizeof *s4;
            }
            const int fd = ::socket(sa.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
            if (fd < 0) {
                finish(-1);
                return;
            }
            const QByteArray dev = physicalInterface();
            if (!dev.isEmpty())
                (void)::setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, dev.constData(), socklen_t(dev.size()));
            QElapsedTimer clock;
            clock.start();
            if (::connect(fd, reinterpret_cast<sockaddr *>(&sa), len) == 0) {
                ::close(fd);
                finish(int(std::max<qint64>(1, clock.elapsed())));
                return;
            }
            if (errno != EINPROGRESS) {
                ::close(fd);
                finish(-1);
                return;
            }
            auto *n = new QSocketNotifier(fd, QSocketNotifier::Write, this);
            auto over = std::make_shared<bool>(false);
            auto end = [n, fd, over, finish, clock](bool timedOut) {
                if (*over)
                    return;
                *over = true;
                int err = 1;
                socklen_t l = sizeof err;
                if (!timedOut)
                    ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &l);
                n->setEnabled(false);
                n->deleteLater();
                ::close(fd);
                finish(!timedOut && err == 0 ? int(std::max<qint64>(1, clock.elapsed())) : -1);
            };
            connect(n, &QSocketNotifier::activated, this, [end] { end(false); });
            QTimer::singleShot(kPingTimeoutMs, n, [end] { end(true); });
        });
    }
}

// --- туннель --------------------------------------------------------------------------------------------------

bool Vpn::systemctl(const QStringList &args)
{
    return run(QStringLiteral("systemctl"), args);
}

void Vpn::apply()
{
    m_netChange.stop();
    if (!m_enabled) {
        stopTunnel();
        set("State", "off");
        set("Error", QString());
        return;
    }
    if (!QFileInfo(QLatin1String(kXray)).isExecutable()) {
        stopTunnel();
        set("State", "missing");
        set("Error", QStringLiteral("Xray не установлен (tools/naomi vpn install)"));
        return;
    }
    const VlessLink *l = server(m_server);
    if (!l) {
        fail(QStringLiteral("сервер не выбран"));
        return;
    }
    startTunnel(*l);
}

void Vpn::startTunnel(const VlessLink &l)
{
    QDir().mkpath(QLatin1String(kRunDir));
    // Xray работает от phablet (naomi-vpn.service): каталог и конфигурация — его, 700 и 600
    QFile::setPermissions(QLatin1String(kRunDir), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    (void)!::chown(kRunDir, kPhablet, kPhablet);
    if (!writePrivate(QLatin1String(kConfig), QJsonDocument(xrayConfig(l, m_ruDirect)).toJson(), kPhablet)) {
        fail(QStringLiteral("не записать конфигурацию"));
        return;
    }
    set("State", "connecting");
    set("Error", QString());
    qCInfo(lcVpn, "включаю: %s (%s:%d, %s/%s)%s", qPrintable(l.name), qPrintable(l.host), l.port,
           qPrintable(l.security), qPrintable(l.network), m_ruDirect ? ", российское — напрямую" : "");
    systemctl({QStringLiteral("reset-failed"), QLatin1String(kService)});
    if (!systemctl({QStringLiteral("restart"), QLatin1String(kService)})) {
        fail(QStringLiteral("служба Xray не запустилась"));
        return;
    }
    m_upTries = 0;
    m_upCheck.start();
}

void Vpn::checkUp()
{
    const bool up = QFile::exists(QStringLiteral("/sys/class/net/%1").arg(vpn::kTun));
    const bool active = systemctl({QStringLiteral("is-active"), QStringLiteral("--quiet"), QLatin1String(kService)});
    if (up && active) {
        m_upCheck.stop();
        setDns(true);
        set("State", "on");
        m_stats.start();
        qCInfo(lcVpn, "включён");
        return;
    }
    if (++m_upTries > 30 || (!active && m_upTries > 4))
        fail(QStringLiteral("Xray не запустился — конфигурация или сервер (journalctl -u naomi-vpn)"));
}

void Vpn::stopTunnel()
{
    m_upCheck.stop();
    m_stats.stop();
    setDns(false);   // сначала DNS назад, потом туннель: не оставить DNS в пустоту
    systemctl({QStringLiteral("stop"), QLatin1String(kService)});
    QFile::remove(QLatin1String(kConfig));
    set("Rx", qlonglong(0));
    set("Tx", qlonglong(0));
}

void Vpn::fail(const QString &why)
{
    stopTunnel();
    set("State", "error");
    set("Error", why);
    qCWarning(lcVpn, "%s", qPrintable(why));
}

void Vpn::setDns(bool on)
{
    QFile f{QLatin1String(kDnsConf)};
    if (on) {
        QDir().mkpath(QLatin1String(kNmRun));
        if (!f.open(QIODevice::WriteOnly))
            return;
        f.write(QByteArray("# НаомиФон: VPN включён — DNS системы в туннель (docs/VPN.md); убирает naomid\n"
                           "[global-dns-domain-*]\nservers=") + vpn::kTunDns + "\n");
        f.close();
    } else if (f.exists()) {
        f.remove();
    } else {
        return;
    }
    reloadNm();
}

void Vpn::onNmChanged(const QString &iface, const QVariantMap &changed, const QStringList &)
{
    if (iface != QLatin1String("org.freedesktop.NetworkManager") || !changed.contains("PrimaryConnection"))
        return;
    const QString primary = qvariant_cast<QDBusObjectPath>(changed.value("PrimaryConnection")).path();
    if (primary == m_primary)
        return;
    const bool first = m_primary.isEmpty();
    m_primary = primary;
    if (!first && m_enabled && primary != QLatin1String("/"))
        m_netChange.start();
}
