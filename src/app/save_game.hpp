#pragma once

#include "suns/game_state.hpp"
#include "suns/turn_processor.hpp"

#include <QString>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <map>
#include <vector>

class QIODevice;

namespace suns {

enum class SessionMode : std::uint8_t { Solo, Host, PlayerTurn };

struct SaveGameData {
    std::uint64_t campaignId{};
    std::uint64_t turnToken{};
    GalaxyConfig galaxyConfig;
    GameState state;
    PlayerOrders pendingOrders;
    QStringList pendingDescriptions;
    std::optional<StarId> selectedStar;
    std::optional<FleetId> selectedFleet;
    bool showSensorRanges{true};
    std::vector<GameEvent> strategicMessages;
    std::vector<std::uint64_t> readStrategicMessageIds;
    SessionMode mode{SessionMode::Solo};
    std::map<PlayerId, std::uint64_t> playerTokens;
    std::vector<PlayerOrders> inbox;
    bool migratedPopulation{}; // Read-time information; not persisted.
};

// Shared PBEM and network payload. It contains orders and their exchange identity.
struct TurnOrderFileData {
    std::uint64_t campaignId{};
    std::uint64_t turn{};
    std::uint64_t turnToken{};
    PlayerOrders orders;
    QStringList descriptions;
    std::optional<std::uint32_t> networkOrdersRevision; // Base revision in a saved network draft.
};

// Returns a reason without modifying the inbox. Reimport replaces a player's
// submission only after the caller explicitly chooses to do so.
[[nodiscard]] QString validate_turn_submission(
    const SaveGameData& host, const TurnOrderFileData& packet,
    std::optional<PlayerId> authenticatedPlayer = std::nullopt);
[[nodiscard]] SaveGameData make_player_turn(const SaveGameData& host, PlayerId player);

struct TurnExchangeTokens {
    std::uint64_t local{};
    std::map<PlayerId, std::uint64_t> players;
};

[[nodiscard]] std::uint64_t new_exchange_id();
[[nodiscard]] TurnExchangeTokens new_turn_exchange_tokens(const GameState&, SessionMode, PlayerId localPlayer);

[[nodiscard]] bool write_save_game(QIODevice&, const SaveGameData&, QString& errorMessage);
[[nodiscard]] bool read_save_game(QIODevice&, SaveGameData&, QString& errorMessage);
[[nodiscard]] bool write_turn_orders(QIODevice&, const TurnOrderFileData&, QString& errorMessage);
[[nodiscard]] bool read_turn_orders(QIODevice&, TurnOrderFileData&, QString& errorMessage);

[[nodiscard]] bool write_save_game_file(
    const QString& filePath,
    const SaveGameData& data,
    QString& errorMessage);

[[nodiscard]] bool read_save_game_file(
    const QString& filePath,
    SaveGameData& data,
    QString& errorMessage);

[[nodiscard]] bool write_turn_order_file(
    const QString& filePath,
    const TurnOrderFileData& data,
    QString& errorMessage);

[[nodiscard]] bool read_turn_order_file(
    const QString& filePath,
    TurnOrderFileData& data,
    QString& errorMessage);

} // namespace suns
