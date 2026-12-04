#pragma once

#include "suns/game_state.hpp"

#include <QDateTime>
#include <QString>

namespace suns {

inline constexpr int kNetworkProtocolVersion = 1;
inline constexpr auto kNetworkStatusPath = "/api/v1/status";
inline constexpr auto kNetworkTurnPath = "/api/v1/turn";
inline constexpr auto kNetworkOrdersPath = "/api/v1/orders";
inline constexpr auto kOrdersRevisionHeader = "X-Suns-Orders-Revision";
inline constexpr auto kBinaryContentType = "application/octet-stream";
inline constexpr qsizetype kMaxNetworkOrderBytes = 8 * 1024 * 1024;
inline constexpr qsizetype kMaxNetworkTurnBytes = 256 * 1024 * 1024;
inline constexpr qsizetype kMaxNetworkStatusBytes = 256 * 1024;

struct NetworkPlayerReadiness {
    PlayerId id{};
    QString name;
    QDateTime receivedAt;
};

struct NetworkGameStatus {
    std::uint64_t campaign{}, year{};
    PlayerId player{};
    std::uint32_t ordersRevision{};
    QDateTime resolvedAt;
    bool acceptingOrders{};
    QString notice;
    std::vector<NetworkPlayerReadiness> players;
};

} // namespace suns
