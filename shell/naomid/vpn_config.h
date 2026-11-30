// naomid — конфигурация Xray для VPN (docs/VPN.md): вход TUN на весь трафик телефона, исходящий VLESS выбранного
// сервера, мимо туннеля — локальная сеть, адрес сервера и (ruDirect) российское; DNS системы — в туннель (172.19.0.2).
#pragma once

#include "vpn_links.h"

#include <QJsonObject>

namespace vpn {
inline constexpr char kTun[] = "xray0";
inline constexpr char kTunGateway4[] = "172.19.0.1/30";
inline constexpr char kTunGateway6[] = "fdfe:dcba:9876::1/126";
inline constexpr char kTunDns[] = "172.19.0.2";   // адрес в туннеле: ему DNS системы, отвечает Xray (исходящий dns)
} // namespace vpn

QJsonObject xrayConfig(const VlessLink &server, bool ruDirect);
