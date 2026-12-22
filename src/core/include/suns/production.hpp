#pragma once

#include "suns/turn_processor.hpp"
#include "suns/production_queue_identity.hpp"

namespace suns {

struct ProductionCompletion {
    ProductionItem item;
    std::size_t originalIndex{};
    bool finishedBatch{};
    std::uint32_t localQuantity{};
    std::optional<std::int32_t> terraformingHabitability;
};

struct ColonyProductionResolution {
    std::vector<ProductionCompletion> completions;
    std::uint32_t researchPoints{};
    bool hasShipyard{};
    bool engineeringSupport{};
    std::vector<std::size_t> queueOrigins;
};

[[nodiscard]] std::uint64_t reconstruction_remaining(const Planet&,ProductionKind);
[[nodiscard]] std::uint64_t reconstruction_available(const Planet&,ProductionKind);

// Guaranteed research share of output after upkeep, before queue leftovers.
// Reserves one production point for a queued first local receiver.
[[nodiscard]] std::uint32_t colony_research_allocation(
    const GameState& state, const Planet& planet, std::uint32_t output);

// Common yearly queue resolver used by the host and the production forecast.
// Mutates local buildings, minerals and environment; callers materialize ships
// and orbital stations from the completion list.
[[nodiscard]] ColonyProductionResolution resolve_colony_production(
    const GameState& state, Planet& planet, bool hasShipyard, std::optional<bool> engineeringSupport = std::nullopt);
// A completed legacy queue row with no loadout builds a basic dock.
[[nodiscard]] std::optional<OrbitalStationId> complete_orbital_station_production(
    GameState&, const Planet&, const std::optional<StationConstruction>&);
[[nodiscard]] bool production_batch_valid(const QueueProductionBatchOrder& order);
// Structural racial applicability, independent of research and mineral budgets.
[[nodiscard]] bool production_kind_applicable(PrimaryRaceTrait, ProductionKind);
[[nodiscard]] bool production_template_applicable(PrimaryRaceTrait, const ProductionTemplate&);
bool apply_production_batch(const GameState& state, Planet& planet, const QueueProductionBatchOrder& order);
[[nodiscard]] bool production_template_valid(const ProductionTemplate& value);
// Suggestions only: never installed or selected implicitly in a new campaign.
[[nodiscard]] std::vector<ProductionTemplate> colony_development_presets();
bool set_production_template(Player& player, const SetProductionTemplateOrder& order);
bool apply_production_template(Planet& planet, const Player& player, const std::string& name,
    detail::ProductionQueueIdentity* identity = nullptr, std::size_t order = 0);
void apply_default_production_template(const GameState& state, Planet& planet);
[[nodiscard]] GameState planned_production_state(const GameState& state, const PlayerOrders& pending);
[[nodiscard]] std::vector<detail::QueueEditTarget> production_queue_edit_targets(const GameState& received, const PlayerOrders&);
// Only legacy untracked rows need a command trace; tracked reports work at any age.
[[nodiscard]] std::optional<std::string> production_queue_edit_error(
    const GameState& received, const PlayerOrders&, const Order& proposed);

} // namespace suns
