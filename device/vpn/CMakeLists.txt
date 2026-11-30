# Проверка разбора ссылок VLESS и подписок и конфигурации Xray (vpn_links_test.cpp; docs/VPN.md). Сборка на телефоне,
# в среде сборки: cmake -S ~/naomi/src/device/vpn -B ~/naomi/vpntest -G Ninja && ninja -C ~/naomi/vpntest
cmake_minimum_required(VERSION 3.16)
project(vpn_links_test CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 REQUIRED COMPONENTS Core Network)
set(NAOMID ${CMAKE_CURRENT_SOURCE_DIR}/../../shell/naomid)
add_executable(vpn_links_test vpn_links_test.cpp ${NAOMID}/vpn_links.cpp ${NAOMID}/vpn_config.cpp)
target_include_directories(vpn_links_test PRIVATE ${NAOMID})
target_link_libraries(vpn_links_test PRIVATE Qt6::Core Qt6::Network)
