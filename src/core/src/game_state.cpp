#include "suns/science_samples.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/game_state.hpp"
#include "suns/planetary_engineering.hpp"
#include "suns/megaprojects.hpp"
#include "suns/orbital_habitats.hpp"
#include "suns/native_orbital.hpp"
#include "suns/native_orbital_support.hpp"
#include "suns/deep_space.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/propulsion.hpp"
#include "suns/scanners.hpp"
#include "suns/mining.hpp"
#include "suns/equipment.hpp"
#include "suns/hulls.hpp"
#include "suns/campaign.hpp"
#include "suns/stations.hpp"
#include "suns/communications.hpp"
#include "suns/wormholes.hpp"
#include "star_name_pool.hpp"
#include "fleet_ratings.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>

namespace suns {

namespace {

std::uint64_t bounded(std::mt19937_64& rng, std::uint64_t upperExclusive)
{
    return upperExclusive == 0 ? 0 : rng() % upperExclusive;
}

StarClass generated_star_class(std::mt19937_64& rng)
{
    const auto roll = bounded(rng, 100);
    if (roll < 4) return StarClass::BlueWhite;
    if (roll < 10) return StarClass::White;
    if (roll < 20) return StarClass::YellowWhite;
    if (roll < 35) return StarClass::Yellow;
    if (roll < 62) return StarClass::Orange;
    return StarClass::Red;
}

std::uint64_t mix_stellar_seed(std::uint64_t value)
{
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27U)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31U);
}

StellarVariability generated_stellar_variability(std::uint64_t galaxySeed, StarId star)
{
    auto mixed = mix_stellar_seed(
        galaxySeed ^ (static_cast<std::uint64_t>(star) * 0xD6E8FEB86659FD93ULL));
    if (mixed % 20ULL != 0) return {};

    mixed = mix_stellar_seed(mixed);
    StellarVariability result;
    result.periodTurns = static_cast<std::uint16_t>(6 + mixed % 11ULL);
    result.amplitudePercent = static_cast<std::uint8_t>(5 + (mixed >> 8U) % 12ULL);
    result.phaseOffset = static_cast<std::uint16_t>((mixed >> 16U) % result.periodTurns);
    return result;
}

std::vector<std::string_view> generated_star_name_deck(std::mt19937_64& rng)
{
    std::vector<std::string_view> deck;
    deck.reserve(kCuratedStarNameCount);
    for (const auto name : kCuratedStarNames) deck.push_back(name);

    for (std::size_t remaining = deck.size(); remaining > 1; --remaining) {
        const auto other = static_cast<std::size_t>(bounded(rng, remaining));
        std::swap(deck[remaining - 1], deck[other]);
    }
    return deck;
}

std::string generated_planet_name(std::mt19937_64& rng, const std::string& starName)
{
    static constexpr std::array<const char*, 4> numerals = {"II", "III", "IV", "V"};
    return starName + " " + numerals[bounded(rng, numerals.size())];
}

std::int32_t generated_habitability(std::mt19937_64& rng, StarClass stellarClass)
{
    const auto a = bounded(rng, 86);
    const auto b = bounded(rng, 86);
    const auto baseline = static_cast<int>(15 + (a + b) / 2);
    return static_cast<std::int32_t>(
        std::clamp(baseline + stellar_habitability_bias(stellarClass), 5, 100));
}

bool far_enough(Position candidate, const std::vector<StarSystem>& stars, double minimumSeparation)
{
    const double minimumSquared = minimumSeparation * minimumSeparation;
    return std::all_of(stars.begin(), stars.end(), [&](const StarSystem& star) {
        const double dx = candidate.x - star.position.x;
        const double dy = candidate.y - star.position.y;
        return dx * dx + dy * dy >= minimumSquared;
    });
}

Position generated_position(
    std::mt19937_64& rng,
    const GalaxyConfig& config,
    const std::vector<StarSystem>& stars)
{
    const int halfWidth = static_cast<int>(config.width / 2.0);
    const int halfHeight = static_cast<int>(config.height / 2.0);
    const double requestedSeparation = config.minimumSeparation;

    for (int relaxation = 0; relaxation < 6; ++relaxation) {
        const double separation = requestedSeparation * std::pow(0.90, relaxation);
        for (int attempt = 0; attempt < 12000; ++attempt) {
            const auto x = static_cast<int>(bounded(rng, static_cast<std::uint64_t>(halfWidth * 2 + 1))) - halfWidth;
            const auto y = static_cast<int>(bounded(rng, static_cast<std::uint64_t>(halfHeight * 2 + 1))) - halfHeight;
            const Position candidate{static_cast<double>(x), static_cast<double>(y)};
            if (far_enough(candidate, stars, separation)) return candidate;
        }
    }

    throw std::runtime_error("Unable to place generated star systems with the requested galaxy density");
}

std::vector<ShipDesign> default_ship_designs(PlayerId owner, bool starsPropulsion = false)
{
    const auto engine = starsPropulsion ? ShipComponentType::QuickJump5 : ShipComponentType::FusionDrive;
    std::vector<ShipDesign> designs{
        {kScoutDesignId, owner, "Scout", starsPropulsion ? ShipHullType::StarsScout : ShipHullType::Scout,
         {engine, starsPropulsion ? ShipComponentType::RhinoScanner : ShipComponentType::LongRangeScanner}},
        {kColonyShipDesignId, owner, "Colony Ship", starsPropulsion ? ShipHullType::ColonyShip : ShipHullType::LightTransport,
         {engine, starsPropulsion ? ShipComponentType::StarsColonizationModule : ShipComponentType::ColonyModule}},
    };
    for (auto& design : designs) normalize_ship_design_placement(design);
    return designs;
}

const ShipComponentSpec* primary_engine(const ShipDesign& design, ShipComponentSpec& storage)
{
    for (const auto component : design.components) {
        auto spec = component_spec(component);
        if (spec.kind == ShipComponentKind::Engine) {
            storage = std::move(spec);
            return &storage;
        }
    }
    return nullptr;
}

} // namespace

PlanetEnvironment generated_planet_environment(
    std::uint64_t galaxySeed, PlanetId planet, StarClass stellarClass)
{
    auto mixed = mix_stellar_seed(
        galaxySeed ^ (static_cast<std::uint64_t>(planet) * 0xA24BAED4963EE407ULL));
    const auto classValue = static_cast<int>(stellarClass);
    const int thermalBias = (2 - classValue) * 4;
    PlanetEnvironment result;
    result.temperature = static_cast<std::uint8_t>(std::clamp(
        12 + static_cast<int>(mixed % 77ULL) + thermalBias, 0, 100));
    mixed = mix_stellar_seed(mixed);
    result.gravity = static_cast<std::uint8_t>(18 + mixed % 71ULL);
    mixed = mix_stellar_seed(mixed);
    const int radiationBias = std::max(0, 3 - classValue) * 5;
    result.radiation = static_cast<std::uint8_t>(std::clamp(
        2 + static_cast<int>(mixed % 65ULL) + radiationBias, 0, 100));
    return result;
}

PrecursorArtifactSite generated_precursor_artifact_site(
    std::uint64_t galaxySeed, PlanetId planet)
{
    // Provisional balance knob: playtesting should tune this without changing
    // the deterministic assignment algorithm or existing save files.
    constexpr std::uint64_t chancePerThousand = 35;
    auto mixed = mix_stellar_seed(
        galaxySeed ^ (static_cast<std::uint64_t>(planet) * 0x8CB92BA72F3D8DD7ULL)
        ^ 0x505245435552534FULL);
    PrecursorArtifactSite result;
    result.present = mixed % 1000ULL < chancePerThousand;
    mixed = mix_stellar_seed(mixed);
    result.researchPoints = static_cast<std::uint16_t>(8ULL + mixed % 7ULL);
    return result;
}

const StarSystem* find_star(const GameState& state, StarId id)
{
    const auto it = std::find_if(state.stars.begin(), state.stars.end(), [id](const StarSystem& star) {
        return star.id == id;
    });
    return it == state.stars.end() ? nullptr : &*it;
}

const Planet* find_planet(const GameState& state, PlanetId id)
{
    const auto it=std::find_if(state.planets.begin(),state.planets.end(),[id](const Planet& planet){return planet.id==id;});
    return it==state.planets.end()?nullptr:&*it;
}

const Planet* find_planet_at_star(const GameState& state, StarId star)
{
    const auto it = std::find_if(state.planets.begin(), state.planets.end(), [star](const Planet& planet) {
        return planet.star == star;
    });
    return it == state.planets.end() ? nullptr : &*it;
}

const Player* find_player(const GameState& state, PlayerId id)
{
    const auto it = std::find_if(state.players.begin(), state.players.end(), [id](const Player& player) {
        return player.id == id;
    });
    return it == state.players.end() ? nullptr : &*it;
}

const ShipDesign* find_ship_design(const GameState& state, ShipDesignId id)
{
    const auto it = std::find_if(state.shipDesigns.begin(), state.shipDesigns.end(), [id](const ShipDesign& design) {
        return design.id == id;
    });
    return it == state.shipDesigns.end() ? nullptr : &*it;
}

const OrbitalStation* find_orbital_station(const GameState& state, OrbitalStationId id)
{
    const auto it = std::find_if(
        state.orbitalStations.begin(), state.orbitalStations.end(),
        [id](const OrbitalStation& station) { return station.id == id; });
    return it == state.orbitalStations.end() ? nullptr : &*it;
}

const OrbitalStation* find_orbital_station_at_planet(const GameState& state, PlanetId planet)
{
    const auto it = std::find_if(
        state.orbitalStations.begin(), state.orbitalStations.end(),
        [planet](const OrbitalStation& station) { return station.planet == planet; });
    return it == state.orbitalStations.end() ? nullptr : &*it;
}

bool orbital_station_has_module(const OrbitalStation& station, OrbitalStationModule module)
{
    return std::find(station.modules.begin(), station.modules.end(), module) != station.modules.end();
}

bool colony_has_orbital_service(
    const GameState& state, PlanetId planet, PlayerId owner, OrbitalStationModule module)
{
    return std::any_of(
        state.orbitalStations.begin(), state.orbitalStations.end(),
        [&](const OrbitalStation& station) {
            return station.planet == planet && station.owner == owner
                && orbital_station_has_module(station, module);
        });
}

const ShipDesign* fleet_design(const GameState& state, const Fleet& fleet)
{
    if (fleet.ships.empty()) return fleet.design ? find_ship_design(state, fleet.design) : nullptr;
    for (const auto& stack : fleet.ships)
        if (stack.design && stack.count) return find_ship_design(state, stack.design);
    return nullptr;
}

std::vector<FleetShipStack> fleet_ship_stacks(const Fleet& fleet)
{
    if (fleet.ships.empty()) return fleet.design ? std::vector<FleetShipStack>{{fleet.design,1}} : std::vector<FleetShipStack>{};

    std::vector<FleetShipStack> result;
    for (const auto& stack : fleet.ships) {
        if (stack.design == 0 || stack.count == 0) continue;
        const auto existing = std::find_if(result.begin(), result.end(), [&](const FleetShipStack& candidate) {
            return candidate.design == stack.design;
        });
        if (existing == result.end()) result.push_back(stack);
        else existing->count += stack.count;
    }
    return result;
}

std::uint32_t fleet_ship_count(const Fleet& fleet)
{
    if (fleet.ships.empty()) return fleet.design ? 1 : 0;
    std::uint32_t total = 0;
    for (const auto& stack : fleet.ships) if (stack.design) total += stack.count;
    return total;
}

std::uint32_t fleet_ship_count(const Fleet& fleet, ShipDesignId design)
{
    if (!design) return 0;
    if (fleet.ships.empty()) return fleet.design == design ? 1 : 0;
    std::uint32_t total = 0;
    for (const auto& stack : fleet.ships) if (stack.design == design) total += stack.count;
    return total;
}

void normalize_fleet_composition(Fleet& fleet)
{
    fleet.ships = fleet_ship_stacks(fleet);
    if (!fleet.ships.empty()) fleet.design = fleet.ships.front().design;
}

namespace {

std::vector<ShipSlotSpec> make_hull_slots(
    std::uint8_t engineSlots, std::uint8_t generalSlots, std::uint8_t miningSlots)
{
    std::vector<ShipSlotSpec> slots;
    slots.reserve(static_cast<std::size_t>(engineSlots) + generalSlots + miningSlots);
    for (std::uint8_t index = 0; index < engineSlots; ++index) {
        slots.push_back({static_cast<ShipSlotId>(100 + index), ShipSlotCategory::Engine, index, 0});
    }
    for (std::uint8_t index = 0; index < generalSlots; ++index) {
        slots.push_back({static_cast<ShipSlotId>(200 + index), ShipSlotCategory::General,
            static_cast<std::uint8_t>(index % 3), static_cast<std::uint8_t>(1 + index / 3)});
    }
    for (std::uint8_t index = 0; index < miningSlots; ++index) {
        slots.push_back({static_cast<ShipSlotId>(300 + index), ShipSlotCategory::Mining, index, 3});
    }
    return slots;
}

} // namespace

ShipHullSpec hull_spec(ShipHullType type)
{
    if (const auto* hull = reference_hull(type)) return *hull;
    switch (type) {
    case ShipHullType::Scout:
        return {type, "Scout Hull", 34.5, 2, 300.0, 0.0, 1, 2, 0, make_hull_slots(1, 2, 0)};
    case ShipHullType::LightTransport:
        return {type, "Light Transport", 45.0, 2, 400.0, 5.0, 1, 3, 0, make_hull_slots(1, 3, 0)};
    case ShipHullType::MediumTransport:
        return {type, "Medium Transport", 70.0, 5, 500.0, 50.0, 2, 5, 0, make_hull_slots(2, 5, 0)};
    case ShipHullType::RemoteMiner:
        return {type, "Remote Miner", 120.0, 8, 500.0, 0.0, 2, 1, 2, make_hull_slots(2, 1, 2)};
    case ShipHullType::Utility:
        return {type, "Utility Hull", 85.0, 7, 500.0, 0.0, 2, 8, 0, make_hull_slots(2, 8, 0)};
    case ShipHullType::HeavyTransport:
        return {type, "Heavy Transport", 140.0, 12, 600.0, 250.0, 3, 6, 0, make_hull_slots(3, 6, 0)};
    case ShipHullType::MiniColonyShip:
        return {type, "Mini-Colony Ship", 8.0, 3, 150.0, 10.0, 1, 1, 0, make_hull_slots(1, 1, 0)};
    }
    return {type, "Unknown Hull", 0.0, 0, 0.0, 0.0, 0, 0, 0, {}};
}

static ShipComponentSpec build_component_spec(ShipComponentType type)
{
    if (const auto kind = construction_kit_kind(type); kind != OutpostKind::None) {
        ShipComponentSpec spec;
        spec.type = type; spec.name = kind == OutpostKind::FuelDepot ? "Fuel Depot Kit" : "Deep-space Relay Kit";
        spec.kind = ShipComponentKind::Mechanical;
        spec.mass = kind == OutpostKind::FuelDepot ? 80 : 50;
        spec.buildCost = kind == OutpostKind::FuelDepot ? 80 : 60;
        spec.fuelCapacity = kind == OutpostKind::FuelDepot ? 2500 : 0;
        if (kind == OutpostKind::SensorArray) {
            spec.name = "Sensor Array Kit"; spec.mass = 100; spec.buildCost = 120;
            // The transported kit supplies no scanning field until anchored.
        }
        if (kind == OutpostKind::CargoCache) {
            spec.name = "Cargo Cache Kit"; spec.mass = 100; spec.buildCost = 100;
            // Extra storage is deployed structure, not a mobile cargo bonus.
        }
        return spec;
    }
    if (const auto* gate = stargate_spec(type); gate && gate->specialistOnly) {
        ShipComponentSpec spec;
        spec.type = type; spec.name = gate->name; spec.kind = ShipComponentKind::Mechanical;
        spec.mass = 0; spec.buildCost = gate->cost;
        return spec;
    }
    if (const auto* engine = propulsion_technology(type)) return propulsion_component_spec(*engine);
    if (const auto* scanner = scanner_technology(type)) return scanner_component_spec(*scanner);
    if (const auto* miner = mining_technology(type)) return mining_component_spec(*miner);
    if (const auto* equipment = equipment_technology(type)) return equipment_component_spec(*equipment);
    ShipComponentSpec spec;
    spec.type = type;

    switch (type) {
    case ShipComponentType::FusionDrive:
        spec.name = "Fusion Drive";
        spec.kind = ShipComponentKind::Engine;
        spec.mass = 15.0;
        spec.buildCost = 3;
        spec.engineThrust = 595.0;
        spec.maxWarp = 8;
        spec.fuelPer100MassLy = {0.0, 0.05, 0.07, 0.10, 0.15, 0.23, 0.36, 0.60, 1.00, 1.65, 2.70};
        spec.overdriveDamagePercent = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 12.0, 35.0};
        break;
    case ShipComponentType::RamScoopDrive:
        spec.name = "Ram Scoop Drive";
        spec.kind = ShipComponentKind::Engine;
        spec.mass = 20.0;
        spec.buildCost = 5;
        spec.engineThrust = 520.0;
        spec.maxWarp = 9;
        spec.fuelPer100MassLy = {0.0, -0.08, -0.08, -0.06, -0.03, 0.0, 0.05, 0.13, 0.30, 0.68, 1.25};
        spec.overdriveDamagePercent = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 18.0};
        break;
    case ShipComponentType::RadiatingRamScoopDrive:
        spec.name = "Radiating Ram Scoop";
        spec.kind = ShipComponentKind::Engine;
        spec.mass = 18.0;
        spec.buildCost = 4;
        spec.engineThrust = 560.0;
        spec.maxWarp = 9;
        spec.fuelPer100MassLy = {0.0, -0.12, -0.12, -0.10, -0.07, -0.03, 0.0, 0.07, 0.18, 0.42, 0.90};
        spec.overdriveDamagePercent = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 14.0};
        spec.radiationHazard = 1.0;
        break;
    case ShipComponentType::AdvancedFusionDrive:
        spec.name = "Advanced Fusion Drive";
        spec.kind = ShipComponentKind::Engine;
        spec.mass = 16.0;
        spec.buildCost = 7;
        spec.engineThrust = 650.0;
        spec.maxWarp = 9;
        spec.fuelPer100MassLy = {0.0, 0.04, 0.05, 0.07, 0.10, 0.16, 0.24, 0.38, 0.62, 0.88, 1.45};
        spec.overdriveDamagePercent = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 10.0};
        break;
    case ShipComponentType::HighWarpDrive:
        spec.name = "High Warp Drive";
        spec.kind = ShipComponentKind::Engine;
        spec.mass = 25.0;
        spec.buildCost = 12;
        spec.engineThrust = 720.0;
        spec.maxWarp = 10;
        spec.fuelPer100MassLy = {0.0, 0.06, 0.08, 0.11, 0.16, 0.25, 0.40, 0.64, 1.05, 1.65, 2.40};
        spec.overdriveDamagePercent.fill(0.0);
        break;
    case ShipComponentType::EfficientRamScoopDrive:
        spec.name = "Efficient Ram Scoop";
        spec.kind = ShipComponentKind::Engine;
        spec.mass = 25.0;
        spec.buildCost = 13;
        spec.engineThrust = 610.0;
        spec.maxWarp = 9;
        spec.fuelPer100MassLy = {0.0, -0.13, -0.13, -0.12, -0.10, -0.08, -0.05, -0.01, 0.10, 0.32, 0.80};
        spec.overdriveDamagePercent = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 12.0};
        break;
    case ShipComponentType::LongRangeScanner:
        spec.name = "Long Range Scanner";
        spec.kind = ShipComponentKind::Scanner;
        spec.mass = 10.0;
        spec.buildCost = 3;
        spec.sensorRange = 50.0;
        break;
    case ShipComponentType::PenetratingScanner:
        spec.name = "Penetrating Scanner";
        spec.kind = ShipComponentKind::Scanner;
        spec.mass = 14.0;
        spec.buildCost = 6;
        spec.penetratingSensorRange = 70.0;
        spec.penetratesPlanets = true;
        break;
    case ShipComponentType::CompactLongRangeScanner:
        spec.name = "Compact Long Range Scanner";
        spec.kind = ShipComponentKind::Scanner;
        spec.mass = 5.0;
        spec.buildCost = 2;
        spec.sensorRange = 55.0;
        break;
    case ShipComponentType::ExtendedRangeScanner:
        spec.name = "Extended Range Scanner";
        spec.kind = ShipComponentKind::Scanner;
        spec.mass = 24.0;
        spec.buildCost = 8;
        spec.sensorRange = 160.0;
        break;
    case ShipComponentType::DeepPenetratingScanner:
        spec.name = "Deep Penetrating Scanner";
        spec.kind = ShipComponentKind::Scanner;
        spec.mass = 32.0;
        spec.buildCost = 14;
        spec.penetratingSensorRange = 145.0;
        spec.penetratesPlanets = true;
        break;
    case ShipComponentType::RelayArray:
        spec.name = "Relay Array";
        spec.kind = ShipComponentKind::Special;
        spec.mass = 22.0;
        spec.buildCost = 11;
        spec.relayRange = 180.0;
        break;
    case ShipComponentType::AnomalyDetector:
        spec.name = "Anomaly Detector";
        spec.kind = ShipComponentKind::Scanner;
        spec.mass = 20.0;
        spec.buildCost = 12;
        break;
    case ShipComponentType::FieldRepairBay:
        spec.name = "Field Repair Bay";
        spec.kind = ShipComponentKind::Special;
        spec.mass = 18.0;
        spec.buildCost = 10;
        spec.fieldRepairPerTurn = 8.0;
        break;
    case ShipComponentType::RemoteMiningModule:
        spec.name = "Remote Mining Module";
        spec.kind = ShipComponentKind::Mining;
        spec.mass = 80.0;
        spec.buildCost = 6;
        spec.remoteMiningUnits = 1.25;
        break;
    case ShipComponentType::ColonyModule:
        spec.name = "Colony Module";
        spec.kind = ShipComponentKind::Special;
        spec.mass = 25.0;
        spec.buildCost = 7;
        spec.enablesColonization = true;
        break;
    case ShipComponentType::FuelTank:
        spec.name = "Fuel Tank";
        spec.kind = ShipComponentKind::Fuel;
        spec.mass = 8.0;
        spec.buildCost = 2;
        spec.fuelCapacity = 300.0;
        break;
    case ShipComponentType::CargoPod:
        spec.name = "Cargo Pod";
        spec.kind = ShipComponentKind::Cargo;
        spec.mass = 12.0;
        spec.buildCost = 3;
        spec.cargoCapacity = 100.0;
        break;
    case ShipComponentType::AntimatterGenerator:
        spec.name = "Antimatter Generator";
        spec.kind = ShipComponentKind::Fuel;
        spec.mass = 10.0;
        spec.buildCost = 6;
        spec.fuelCapacity = 200.0;
        spec.fuelGenerationPerTurn = 50.0;
        break;
    }

    return spec;
}

const ShipComponentSpec& detail::component_ratings(ShipComponentType type)
{
    // All balance data are immutable. Resolve each ID through the original
    // catalogues once, independent of the player, campaign and turn.
    static const auto catalog = [] {
        std::array<ShipComponentSpec, static_cast<std::size_t>(kLastShipComponent) + 1> entries;
        for (std::size_t i = 0; i < entries.size(); ++i)
            entries[i] = build_component_spec(static_cast<ShipComponentType>(i));
        return entries;
    }();
    const auto index = static_cast<std::size_t>(type);
    static const ShipComponentSpec unknown{};
    return index < catalog.size() ? catalog[index] : unknown;
}

ShipComponentSpec component_spec(ShipComponentType type)
{
    if (static_cast<unsigned>(type) > static_cast<unsigned>(kLastShipComponent))
        return build_component_spec(type);
    return detail::component_ratings(type);
}

ShipSlotCategory ship_component_slot_category(ShipComponentType component)
{
    switch (component_spec(component).kind) {
    case ShipComponentKind::Engine: return ShipSlotCategory::Engine;
    case ShipComponentKind::Mining: return ShipSlotCategory::Mining;
    default: return ShipSlotCategory::General;
    }
}

std::vector<ShipComponentPlacement> autoplace_ship_components(
    ShipHullType hullType, const std::vector<ShipComponentType>& components)
{
    const auto hull = hull_spec(hullType);
    if (components.size() > hull.fittingSlots.size()) return {};
    std::vector<const ShipSlotSpec*> slots;
    slots.reserve(hull.fittingSlots.size());
    for (const auto& slot : hull.fittingSlots) slots.push_back(&slot);
    // Prefer dedicated cells and keep catalog order among equally flexible ones.
    std::stable_sort(slots.begin(), slots.end(), [](const auto* a, const auto* b) {
        return std::popcount(a->allowedEquipment) < std::popcount(b->allowedEquipment);
    });
    const auto empty = components.size();
    std::vector<std::size_t> fitted(slots.size(), empty);
    std::vector<bool> tried(slots.size());
    const auto place = [&](const auto& place_in_slot, std::size_t component) -> bool {
        for (std::size_t slot = 0; slot < slots.size(); ++slot) {
            if (fitted[slot] == empty && ship_slot_accepts(*slots[slot], components[component])) {
                fitted[slot] = component;
                return true;
            }
        }
        // Overlapping cell categories can leave a valid fit blocked by an
        // earlier choice. Relocate it only when no compatible cell is free.
        for (std::size_t slot = 0; slot < slots.size(); ++slot) {
            if (tried[slot] || !ship_slot_accepts(*slots[slot], components[component])) continue;
            tried[slot] = true;
            if (place_in_slot(place_in_slot, fitted[slot])) {
                fitted[slot] = component;
                return true;
            }
        }
        return false;
    };
    std::optional<ShipComponentType> engine;
    for (std::size_t component = 0; component < components.size(); ++component) {
        if (ship_component_slot_category(components[component]) == ShipSlotCategory::Engine) {
            if (engine && *engine != components[component]) return {};
            engine = components[component];
        }
        std::fill(tried.begin(), tried.end(), false);
        if (!place(place, component)) return {};
    }
    std::vector<ShipComponentPlacement> placements(components.size());
    for (std::size_t slot = 0; slot < slots.size(); ++slot) {
        if (fitted[slot] != empty) placements[fitted[slot]] = {slots[slot]->id, components[fitted[slot]]};
    }
    return placements;
}

void normalize_ship_design_engine_bank(ShipDesign& design)
{
    const auto firstEngine = std::find_if(
        design.components.begin(), design.components.end(), [](ShipComponentType component) {
            return component_spec(component).kind == ShipComponentKind::Engine;
        });
    if (firstEngine != design.components.end()) {
        const auto engine = *firstEngine;
        std::vector<ShipComponentType> normalized;
        normalized.reserve(design.components.size() + hull_spec(design.hull).requiredEngines);
        bool engineBankInserted = false;
        for (const auto component : design.components) {
            if (component_spec(component).kind == ShipComponentKind::Engine) {
                if (!engineBankInserted) {
                    normalized.insert(normalized.end(), hull_spec(design.hull).requiredEngines, engine);
                    engineBankInserted = true;
                }
                continue;
            }
            normalized.push_back(component);
        }
        design.components = std::move(normalized);
    }
    design.placements = autoplace_ship_components(design.hull, design.components);
}

void normalize_ship_design_placement(ShipDesign& design)
{
    if (design.placements.empty()) {
        design.placements = autoplace_ship_components(design.hull, design.components);
    }
}

std::string ship_design_validation_error(const ShipDesign& design)
{
    if (design.owner == 0) return "A ship design must have an owner.";
    if (design.name.empty()) return "A ship design must have a name.";
    if (design.name.size() > 48) return "A ship design name may contain at most 48 characters.";
    const auto hull = hull_spec(design.hull);
    if (hull.name == "Unknown Hull") return "Unknown ship hull.";
    if (std::count_if(design.components.begin(), design.components.end(), [](auto c) {
            return construction_kit_kind(c) != OutpostKind::None;
        }) > 1) return "A constructor may carry only one deep-space construction kit.";
    if (std::count_if(design.components.begin(), design.components.end(), [](auto c) {
        return c >= ShipComponentType::BulkRadiationScreen && c <= ShipComponentType::AdvancedRadiationScreen;
    }) > 1) return "Only one radiation screen may be fitted; upgrade it instead of stacking.";
    if (std::count(design.components.begin(), design.components.end(), ShipComponentType::ExpeditionStargate) > 1)
        return "Only one Expedition Stargate may be fitted.";
    if (std::count(design.components.begin(), design.components.end(), ShipComponentType::DecoyTransmitter) > 1)
        return "Only one Decoy Transmitter may be fitted.";
    for (const auto component : design.components) {
        if (component >= ShipComponentType::OrbitalShipyardKit && component <= ShipComponentType::AdvancedRadiationScreen
            && design.hull != ShipHullType::ExpeditionBase) return "Orbital base equipment requires an Expedition Base hull.";
        if (component == ShipComponentType::SurveyAutopilot && design.hull != ShipHullType::SurveyProbe)
            return "Survey Autopilot requires a Survey Probe hull.";
        if (component == ShipComponentType::DecoyTransmitter && design.hull != ShipHullType::SurveyProbe)
            return "Decoy Transmitter requires a Survey Probe hull.";
        if (design.hull == ShipHullType::SurveyProbe && construction_kit_kind(component) != OutpostKind::None
            && component != ShipComponentType::DeepSpaceRelayKit)
            return "Survey Probes can carry a Deep-space Relay Kit.";
        if ((component == ShipComponentType::ExpeditionDock || component == ShipComponentType::ExpeditionWorkshop
                || component == ShipComponentType::ExpeditionStargate)
            && design.hull != ShipHullType::ExpeditionBase)
            return "Expedition service modules require an Expedition Base hull.";
        if (design.hull == ShipHullType::ExpeditionBase && construction_kit_kind(component) != OutpostKind::None
            && component != ShipComponentType::OrbitalShipyardKit)
            return "Mobile bases cannot deploy permanent outposts.";
        if (static_cast<int>(component) < 0 || component > kLastShipComponent)
            return "Unknown ship component.";
        if (const auto* gate = stargate_spec(component); gate && gate->specialistOnly)
            return "Specialist stargates fit orbital stations only.";
        if (const auto* equipment = equipment_technology(component); equipment && equipment->unarmedTransportOnly) {
            if (design.hull != ShipHullType::SmallFreighter && design.hull != ShipHullType::MediumFreighter
                && design.hull != ShipHullType::LargeFreighter && design.hull != ShipHullType::SuperFreighter)
                return "Transport Cloaking fits unarmed freighter hulls only.";
            if (std::any_of(design.components.begin(), design.components.end(), [](auto fitted) {
                    const auto kind = component_spec(fitted).kind;
                    return kind == ShipComponentKind::BeamWeapon || kind == ShipComponentKind::Torpedo
                        || kind == ShipComponentKind::Bomb;
                })) return "Transport Cloaking cannot be fitted to an armed design.";
        }
    }
    if (ship_design_engine_slots_used(design) != hull.requiredEngines) {
        return "The hull requires exactly " + std::to_string(hull.requiredEngines)
            + (hull.requiredEngines == 1 ? " engine." : " identical engines.");
    }
    std::optional<ShipComponentType> engineType;
    for (const auto component : design.components) {
        if (component == ShipComponentType::SettlersDelight && design.hull != ShipHullType::MiniColonyShip
            && design.hull != ShipHullType::StarsMiniColonyShip)
            return "Settler's Delight fits only a Mini-Colony Ship.";
        if (component_spec(component).kind != ShipComponentKind::Engine) continue;
        if (!engineType) {
            engineType = component;
        } else if (*engineType != component) {
            return "Every engine in a hull's propulsion bank must be the same model.";
        }
    }

    const auto resolved = design.placements.empty()
        ? autoplace_ship_components(design.hull, design.components)
        : design.placements;
    if (resolved.size() != design.components.size()) {
        return design.placements.empty()
            ? "The hull does not have enough compatible slots for every component."
            : "Every component must have exactly one slot placement.";
    }

    std::vector<bool> matchedComponents(design.components.size(), false);
    std::vector<ShipSlotId> occupiedSlots;
    occupiedSlots.reserve(resolved.size());
    for (const auto& placement : resolved) {
        std::size_t componentIndex = design.components.size();
        for (std::size_t index = 0; index < design.components.size(); ++index) {
            if (!matchedComponents[index] && design.components[index] == placement.component) {
                componentIndex = index;
                break;
            }
        }
        if (componentIndex == design.components.size()) {
            return "Placed components do not match the design component list.";
        }
        matchedComponents[componentIndex] = true;

        if (std::find(occupiedSlots.begin(), occupiedSlots.end(), placement.slot) != occupiedSlots.end()) {
            return "Only one component may occupy a hull slot.";
        }
        const auto slot = std::find_if(hull.fittingSlots.begin(), hull.fittingSlots.end(), [&](const ShipSlotSpec& candidate) {
            return candidate.id == placement.slot;
        });
        if (slot == hull.fittingSlots.end()) return "A component refers to an unknown hull slot.";
        if (!ship_slot_accepts(*slot, placement.component)) {
            return "A component is placed in an incompatible hull slot.";
        }
        occupiedSlots.push_back(placement.slot);
    }
    return {};
}

std::size_t ship_design_engine_slots_used(const ShipDesign& design)
{
    return static_cast<std::size_t>(std::count_if(
        design.components.begin(), design.components.end(), [](ShipComponentType component) {
            return component_spec(component).kind == ShipComponentKind::Engine;
        }));
}

std::size_t ship_design_general_slots_used(const ShipDesign& design)
{
    return static_cast<std::size_t>(std::count_if(
        design.components.begin(), design.components.end(), [](ShipComponentType component) {
            const auto kind = component_spec(component).kind;
            return kind != ShipComponentKind::Engine && kind != ShipComponentKind::Mining;
        }));
}

std::size_t ship_design_mining_slots_used(const ShipDesign& design)
{
    return static_cast<std::size_t>(std::count_if(
        design.components.begin(), design.components.end(), [](ShipComponentType component) {
            return component_spec(component).kind == ShipComponentKind::Mining;
        }));
}

bool ship_design_valid(const ShipDesign& design)
{
    return ship_design_validation_error(design).empty();
}

std::string research_field_name(ResearchField field)
{
    switch (field) {
    case ResearchField::Energy: return "Energy";
    case ResearchField::Propulsion: return "Propulsion";
    case ResearchField::Construction: return "Construction";
    case ResearchField::Electronics: return "Electronics";
    case ResearchField::Biology: return "Biology";
    case ResearchField::Weapons: return "Weapons";
    }
    return "Unknown";
}

namespace {

constexpr std::size_t research_index(ResearchField field)
{
    return static_cast<std::size_t>(field);
}

} // namespace

std::uint8_t technology_level(const GameState& state, PlayerId player, ResearchField field)
{
    const auto* owner = find_player(state, player);
    const auto index = research_index(field);
    return owner && index < kResearchFieldCount ? owner->technology.levels[index] : 0;
}

std::uint32_t research_level_cost(ResearchField, std::uint8_t level)
{
    // Stars! normal base costs (StarsFAQ research table). State-dependent
    // costs must use the overload below, including total known levels.
    constexpr std::array<std::uint32_t, 27> costs{0,50,80,130,210,340,550,
        890,1440,2330,3770,6100,9870,13850,18040,22440,27050,31870,
        36900,42140,47590,53250,59120,65200,71490,77990,84700};
    return level <= kMaximumResearchLevel ? costs[level] : std::numeric_limits<std::uint32_t>::max();
}

std::uint32_t research_level_cost(const GameState& state, PlayerId id, ResearchField field, std::uint8_t level)
{
    if (!level) return 0;
    if (level > kMaximumResearchLevel || std::size_t(field) >= kResearchFieldCount)
        return std::numeric_limits<std::uint32_t>::max();
    const auto* player = find_player(state, id);
    std::uint32_t total = 0;
    if (player) for (auto known : player->technology.levels) total += known;
    const auto setting = player ? player->race.researchCosts[std::size_t(field)] : ResearchCost::Normal;
    const auto quarters = setting == ResearchCost::Cheap ? 2U : setting == ResearchCost::Expensive ? 7U : 4U;
    const auto cost = (research_level_cost(field, level) + 10U * total) * quarters / 4U;
    return cost * (state.slowResearch ? 2U : 1U);
}

bool component_available_to_player(
    const GameState& state, PlayerId player, ShipComponentType component)
{
    if (!find_player(state, player)) return false;
    if (static_cast<int>(component) < 0 || component > kLastShipComponent) return false;
    if (const auto* gate = stargate_spec(component); gate && gate->specialistOnly) return false;
    if (legacy_equipment_component(component) && !player_uses_legacy_equipment(state, player)) return false;
    if (legacy_propulsion_component(component) && !player_uses_legacy_propulsion(state, player)) return false;
    if (legacy_scanner_component(component) && !player_uses_legacy_scanners(state, player)) return false;
    if (component == ShipComponentType::RemoteMiningModule && !player_uses_legacy_mining(state, player)) return false;
    for (const auto& unlock : research_unlocks())
        if (unlock.component == component)
            return research_unlock_available(state, player, unlock);
    return true;
}

bool ship_design_available_to_player(
    const GameState& state, PlayerId player, const ShipDesign& design)
{
    return !design.retired && design.owner == player
        && ship_hull_available_to_player(state, player, design.hull)
        && std::all_of(design.components.begin(), design.components.end(), [&](ShipComponentType component) {
            return component_available_to_player(state, player, component);
        });
}

double ship_design_mass(const ShipDesign& design)
{
    double mass = hull_spec(design.hull).mass;
    for (const auto component : design.components) mass += detail::component_ratings(component).mass;
    return mass;
}

std::uint32_t ship_design_cost(const ShipDesign& design)
{
    std::uint32_t cost = hull_spec(design.hull).buildCost;
    for (const auto component : design.components) cost += detail::component_ratings(component).buildCost;
    return cost;
}

double ship_design_speed(const ShipDesign& design)
{
    double thrust = 0.0;
    for (const auto component : design.components) thrust += component_spec(component).engineThrust;
    const auto mass = ship_design_mass(design);
    return mass > 0.0 && thrust > 0.0 ? thrust * 10.0 / mass : 0.0;
}

bool ship_design_has_scanner(const ShipDesign& design)
{
    return std::any_of(design.components.begin(), design.components.end(), [](auto component) {
        return component_spec(component).kind == ShipComponentKind::Scanner;
    });
}

double ship_design_sensor_range(const ShipDesign& design)
{
    return std::max(ship_design_ordinary_sensor_range(design), ship_design_penetrating_sensor_range(design));
}

double ship_design_ordinary_sensor_range(const ShipDesign& design)
{
    double fourthPowers = 0.0;
    for (const auto component : design.components) {
        const auto range = detail::component_ratings(component).sensorRange;
        fourthPowers += range * range * range * range;
    }
    return std::sqrt(std::sqrt(fourthPowers));
}

double ship_design_communication_range(const ShipDesign& design)
{
    double range = ship_design_ordinary_sensor_range(design);
    for (const auto component : design.components) range += detail::component_ratings(component).relayRange;
    return range;
}

double ship_design_penetrating_sensor_range(const ShipDesign& design)
{
    double fourthPowers = 0.0;
    for (const auto component : design.components) {
        const auto range = detail::component_ratings(component).penetratingSensorRange;
        fourthPowers += range * range * range * range;
    }
    return std::sqrt(std::sqrt(fourthPowers));
}

bool ship_design_can_colonize(const ShipDesign& design)
{
    return std::any_of(design.components.begin(), design.components.end(), [](ShipComponentType component) {
        return component_spec(component).enablesColonization;
    });
}

bool ship_design_can_remote_mine(const ShipDesign& design)
{
    return hull_spec(design.hull).miningSlots > 0
        && std::any_of(design.components.begin(), design.components.end(), [](ShipComponentType component) {
            return component_spec(component).remoteMiningUnits > 0.0;
        });
}

std::uint8_t ship_design_max_warp(const ShipDesign& design)
{
    std::uint8_t maxWarp = 0;
    for (const auto component : design.components) maxWarp = std::max(maxWarp, detail::component_ratings(component).maxWarp);
    return design.hull == ShipHullType::ExpeditionBase ? std::min<std::uint8_t>(5, maxWarp) : maxWarp;
}

std::uint8_t ship_design_cruise_warp(const ShipDesign& design)
{
    ShipComponentSpec engine;
    const auto* spec = primary_engine(design, engine);
    if (!spec || spec->maxWarp == 0) return 1;
    const auto preferred = spec->optimalWarp != 0 ? spec->optimalWarp
        : (ship_design_can_colonize(design) ? kColonyShipCruiseWarp : kScoutCruiseWarp);
    return std::min(ship_design_max_warp(design), preferred);
}

double ship_design_fuel_rate(const ShipDesign& design, std::uint8_t warp)
{
    if (warp == 0 || warp > kMaxWarp) return 0.0;
    ShipComponentSpec engine;
    const auto* spec = primary_engine(design, engine);
    if (!spec) return 0.0;
    return spec->fuelPer100MassLy[warp];
}

double ship_design_overdrive_damage(const ShipDesign& design, std::uint8_t warp)
{
    if (warp == 0 || warp > kMaxWarp) return 0.0;
    ShipComponentSpec engine;
    const auto* spec = primary_engine(design, engine);
    return spec ? spec->overdriveDamagePercent[warp] : 0.0;
}

double ship_design_fuel_capacity(const ShipDesign& design)
{
    double capacity = hull_spec(design.hull).baseFuelCapacity;
    for (const auto component : design.components) capacity += detail::component_ratings(component).fuelCapacity;
    return capacity;
}

double ship_design_cargo_capacity(const ShipDesign& design)
{
    double capacity = hull_spec(design.hull).baseCargoCapacity;
    for (const auto component : design.components) capacity += detail::component_ratings(component).cargoCapacity;
    return capacity;
}

double ship_design_fuel_generation(const ShipDesign& design)
{
    double generation = hull_spec(design.hull).fuelGenerationPerTurn;
    for (const auto component : design.components) generation += detail::component_ratings(component).fuelGenerationPerTurn;
    return generation;
}

double ship_design_radiation_hazard(const ShipDesign& design)
{
    double hazard = 0.0;
    for (const auto component : design.components) hazard += detail::component_ratings(component).radiationHazard;
    return hazard;
}

bool same_position(Position a, Position b)
{
    constexpr double epsilon = 0.000001;
    return std::abs(a.x - b.x) < epsilon && std::abs(a.y - b.y) < epsilon;
}

double distance_between(Position a, Position b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

FleetEncounterGeometry analyze_fleet_encounter(
    Position pursuerStart,
    Position pursuerEnd,
    Position targetStart,
    Position targetEnd,
    double encounterRadius)
{
    const Position relativeStart{
        pursuerStart.x - targetStart.x,
        pursuerStart.y - targetStart.y,
    };
    const Position relativeVelocity{
        (pursuerEnd.x - pursuerStart.x) - (targetEnd.x - targetStart.x),
        (pursuerEnd.y - pursuerStart.y) - (targetEnd.y - targetStart.y),
    };
    const auto dot = [](Position left, Position right) {
        return left.x * right.x + left.y * right.y;
    };
    const auto interpolate = [](Position start, Position end, double time) {
        return Position{
            start.x + (end.x - start.x) * time,
            start.y + (end.y - start.y) * time,
        };
    };

    const auto velocitySquared = dot(relativeVelocity, relativeVelocity);
    const auto closestTime = velocitySquared <= 0.000000000001
        ? 0.0
        : std::clamp(-dot(relativeStart, relativeVelocity) / velocitySquared, 0.0, 1.0);
    const Position closestRelative{
        relativeStart.x + relativeVelocity.x * closestTime,
        relativeStart.y + relativeVelocity.y * closestTime,
    };

    FleetEncounterGeometry result;
    result.closestTimeFraction = closestTime;
    result.closestDistance = std::hypot(closestRelative.x, closestRelative.y);
    const auto targetPosition = [&](double time) {
        return interpolate(targetStart, targetEnd, time);
    };
    result.encounterPosition = targetPosition(closestTime);

    const auto radius = std::max(0.0, encounterRadius);
    const auto startDistanceSquared = dot(relativeStart, relativeStart);
    if (startDistanceSquared <= radius * radius + 0.000000000001) {
        result.encounterTimeFraction = 0.0;
        result.encounterPosition = targetPosition(0.0);
        return result;
    }
    if (velocitySquared <= 0.000000000001 || result.closestDistance > radius + 0.000000001) {
        return result;
    }

    const auto linear = 2.0 * dot(relativeStart, relativeVelocity);
    const auto constant = startDistanceSquared - radius * radius;
    const auto discriminant = linear * linear - 4.0 * velocitySquared * constant;
    if (discriminant < -0.000000001) return result;

    const auto entry = (-linear - std::sqrt(std::max(0.0, discriminant)))
        / (2.0 * velocitySquared);
    if (entry < -0.000000001 || entry > 1.0 + 0.000000001) return result;

    result.encounterTimeFraction = std::clamp(entry, 0.0, 1.0);
    result.encounterPosition = targetPosition(*result.encounterTimeFraction);
    return result;
}

double warp_distance(std::uint8_t warp)
{
    if (warp == 0 || warp > kMaxWarp) return 0.0;
    const auto value = static_cast<double>(warp);
    return value * value;
}

double colonist_cargo_mass(std::uint64_t colonists)
{
    return static_cast<double>(colonists) / kColonistsPerCargoUnit;
}

double ground_invasion_success_chance(std::uint64_t attackers, std::uint64_t defenders)
{
    if (attackers == 0) return 0.0;
    if (defenders == 0) return 1.0;
    const auto attackingPower = static_cast<long double>(attackers)
        * static_cast<long double>(attackers);
    const auto defendingPower = static_cast<long double>(defenders)
        * static_cast<long double>(defenders);
    return static_cast<double>(attackingPower / (attackingPower + defendingPower));
}

double mineral_cargo_mass(const MineralCargo& minerals)
{
    return std::max(0.0, minerals.ironium)
        + std::max(0.0, minerals.boranium)
        + std::max(0.0, minerals.germanium);
}

double fleet_speed(FleetRole role)
{
    return role == FleetRole::Scout ? kScoutTravelSpeed : kColonyShipTravelSpeed;
}

double fleet_sensor_range(FleetRole role)
{
    return role == FleetRole::Scout ? kScoutSensorRange : 0.0;
}

std::uint32_t fleet_eta(const Fleet& fleet)
{
    return fleet.destination
        ? travel_turns(fleet.position, *fleet.destination, warp_distance(fleet.warp))
        : 0;
}

double fleet_speed(const GameState& state, const Fleet& fleet)
{
    double speed = std::numeric_limits<double>::infinity();
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state, stack.design);
        if (!design) return 0.0;
        speed = std::min(speed, ship_design_speed(*design));
    }
    return std::isfinite(speed) ? speed : 0.0;
}

bool fleet_has_scanner(const GameState& state, const Fleet& fleet)
{
    if (fleet.outpost == OutpostKind::SensorArray && outpost_online(fleet)) return true;
    const auto stacks = fleet_ship_stacks(fleet);
    return std::any_of(stacks.begin(), stacks.end(), [&](const auto& stack) {
        const auto* design = find_ship_design(state, stack.design);
        return design && ship_design_has_scanner(*design);
    });
}

namespace {
double fleet_range(const GameState& state, const Fleet& fleet, OutpostKind kind,
    double outpostRange, double (*rating)(const ShipDesign&))
{
    if (fleet.outpost != OutpostKind::None && !outpost_online(fleet)) return 0;
    return std::max(fleet.outpost == kind ? outpostRange : 0.0, detail::best_fleet_rating(state, fleet, rating));
}
}

double fleet_sensor_range(const GameState& state, const Fleet& fleet)
{
    return fleet_range(state, fleet, OutpostKind::SensorArray,
        std::max(kOutpostSensorRangeLy, kOutpostPenetratingRangeLy), ship_design_sensor_range);
}

double fleet_ordinary_sensor_range(const GameState& state, const Fleet& fleet)
{
    return fleet_range(state, fleet, OutpostKind::SensorArray, kOutpostSensorRangeLy, ship_design_ordinary_sensor_range);
}

double fleet_communication_range(const GameState& state, const Fleet& fleet)
{
    return fleet_range(state, fleet, OutpostKind::CommunicationsRelay, kOutpostRelayRangeLy, ship_design_communication_range);
}

double fleet_penetrating_sensor_range(const GameState& state, const Fleet& fleet)
{
    return fleet_range(state, fleet, OutpostKind::SensorArray, kOutpostPenetratingRangeLy, ship_design_penetrating_sensor_range);
}

bool fleet_can_colonize(const GameState& state, const Fleet& fleet)
{
    if (native_orbital_race(state, fleet.owner)) return fleet_can_found_native_orbit(state, fleet);
    if (fleet.outpost != OutpostKind::None) return false;
    const auto stacks = fleet_ship_stacks(fleet);
    return std::any_of(stacks.begin(), stacks.end(), [&](const FleetShipStack& stack) {
        const auto* design = find_ship_design(state, stack.design);
        return design && std::any_of(design->components.begin(), design->components.end(), [](auto component) {
            return component != ShipComponentType::OrbitalConstructionModule && component_spec(component).enablesColonization;
        });
    });
}

bool fleet_can_remote_mine(const GameState& state, const Fleet& fleet)
{
    if (fleet.outpost != OutpostKind::None) return false;
    const auto stacks = fleet_ship_stacks(fleet);
    return std::any_of(stacks.begin(), stacks.end(), [&](const FleetShipStack& stack) {
        const auto* design = find_ship_design(state, stack.design);
        return design
            && ship_design_available_to_player(state, fleet.owner, *design)
            && ship_design_can_remote_mine(*design);
    });
}

std::uint8_t fleet_max_warp(const GameState& state, const Fleet& fleet)
{
    if (fleet.outpost != OutpostKind::None) return 0;
    std::uint8_t result = kMaxWarp;
    bool found = false;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state, stack.design);
        if (!design) return 0;
        result = std::min(result, ship_design_max_warp(*design));
        found = true;
    }
    return found ? result : 0;
}

double fleet_fuel_generation(const GameState& state, const Fleet& fleet)
{
    double result = 0.0;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            result += ship_design_fuel_generation(*design) * stack.count;
        }
    }
    return result;
}

double fleet_radiation_hazard(const GameState& state, const Fleet& fleet)
{
    double result = 0.0;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            result = std::max(result, ship_design_radiation_hazard(*design));
        }
    }
    return result;
}

std::uint32_t fleet_eta(const GameState&, const Fleet& fleet)
{
    return fleet_eta(fleet);
}

double fleet_fuel_capacity(const GameState& state, const Fleet& fleet)
{
    double capacity = 0.0;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            capacity += ship_design_fuel_capacity(*design) * stack.count;
        }
    }
    return capacity;
}

double fleet_cargo_capacity(const GameState& state, const Fleet& fleet)
{
    double capacity = 0.0;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            capacity += ship_design_cargo_capacity(*design) * stack.count;
        }
    }
    return capacity + (fleet.outpost==OutpostKind::CargoCache ? kOutpostCacheCapacityKt : 0.0);
}

double fleet_cargo_used(const GameState&, const Fleet& fleet)
{
    return colonist_cargo_mass(fleet.colonists) + mineral_cargo_mass(fleet.minerals) + science_sample_mass(fleet.scienceSamples) + fleet.xenocrystal;
}

double fleet_gross_mass(const GameState& state, const Fleet& fleet)
{
    double mass = fleet_cargo_used(state, fleet);
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            mass += ship_design_mass(*design) * stack.count;
        }
    }
    return mass;
}

namespace {

bool has_reference_engine(const GameState& state, const Fleet& fleet)
{
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design))
            for (const auto component : design->components)
                if (propulsion_technology(component)) return true;
    }
    return false;
}

bool scoop_engine(ShipComponentType type)
{
    if (const auto* reference=propulsion_technology(type)) return reference->ramScoop;
    return type==ShipComponentType::RamScoopDrive || type==ShipComponentType::RadiatingRamScoopDrive
        || type==ShipComponentType::EfficientRamScoopDrive;
}
std::pair<double,double> medium_fuel_multipliers(bool scoop,double density,int bound)
{
    if (bound<0) return {scoop?0.90:1.0,scoop?1.75:1.0};
    if (bound>0) return {scoop?1.0:1.30,1.0};
    return {scoop?1-0.10*density:1+0.30*density,scoop?1+0.75*density:1};
}
FleetFuelAmounts fleet_fuel_amounts(
    const GameState& state, const Fleet& fleet, double distance, bool rounded,
    double density=0, int bound=0, bool separateLegacy=false)
{
    if (distance <= 0.0 || fleet.warp == 0 || fleet.warp > kMaxWarp) return {};
    const auto charge = [rounded](double amount) {
        return rounded ? fuel_container_cost(amount) : amount;
    };
    // Keep the prototype's mass-weighted signed curve for legacy-only fleets.
    if (!has_reference_engine(state, fleet)) {
        double weightedRate = 0.0;
        double positiveRate=0, negativeRate=0;
        double dryMass = 0.0;
        for (const auto& stack : fleet_ship_stacks(fleet)) {
            const auto* design = find_ship_design(state, stack.design);
            if (!design) continue;
            const auto mass = ship_design_mass(*design) * stack.count;
            ShipComponentSpec storage; const auto* engine=primary_engine(*design,storage);
            const auto [consumption,collection]=medium_fuel_multipliers(engine && scoop_engine(engine->type),density,bound);
            const auto base=ship_design_fuel_rate(*design, fleet.warp)*mass;
            const auto rate=base*(base>=0?consumption:collection);
            weightedRate += rate; positiveRate+=std::max(0.0,rate); negativeRate+=std::max(0.0,-rate);
            dryMass += mass;
        }
        const auto change = dryMass > 0.0
            ? weightedRate / dryMass * fleet_gross_mass(state, fleet) / 100.0 * distance : 0.0;
        if (separateLegacy && dryMass>0) {
            const auto scale=fleet_gross_mass(state,fleet)/dryMass/100.0*distance;
            return {charge(positiveRate * scale), negativeRate * scale};
        }
        return {charge(std::max(0.0, change)), std::max(0.0, -change)};
    }

    FleetFuelAmounts result;
    double consumedContainers = 0.0;
    const auto addConsumption = [&](double amount) {
        if (rounded) consumedContainers += fuel_containers_required(amount);
        else result.consumed += std::max(0.0, amount);
    };
    const auto cargo = fleet_cargo_used(state, fleet);
    const auto capacity = fleet_cargo_capacity(state, fleet);
    const auto dryMass = fleet_gross_mass(state, fleet) - cargo;
    const auto* player = find_player(state, fleet.owner);
    const bool ife = player && player->race.improvedFuelEfficiency;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state, stack.design);
        if (!design) continue;
        auto mass = ship_design_mass(*design) * stack.count;
        // Cargo belongs to cargo-capable ships, rather than to escorts in
        // proportion to their dry mass. Fractional kt remains a Suns! unit.
        mass += cargo * (capacity > 0.0
            ? ship_design_cargo_capacity(*design) * stack.count / capacity
            : dryMass > 0.0 ? mass / dryMass : 0.0);
        ShipComponentSpec storage;
        const auto* engine = primary_engine(*design, storage);
        if (!engine) continue;
        const auto [consumption,collection]=medium_fuel_multipliers(scoop_engine(engine->type),density,bound);
        if (const auto* reference = propulsion_technology(engine->type)) {
            const auto baseEfficiency = reference->fuelEfficiency[fleet.warp];
            const auto efficiency = ife ? (baseEfficiency * 85 + 99) / 100 : baseEfficiency;
            const auto effectiveDistance = distance * consumption;
            const auto billedDistance = rounded ? std::ceil(std::max(0.0, effectiveDistance - 1e-9)) : effectiveDistance;
            // The distance and fuel bill are calculated for each design stack.
            addConsumption(mass * efficiency * billedDistance / 20000.0);
            result.collected += engine->fuelCollectedPerEngineLy[fleet.warp]
                * ship_design_engine_slots_used(*design) * stack.count * distance * collection;
        } else {
            const auto change = engine->fuelPer100MassLy[fleet.warp] * mass / 100.0 * distance;
            addConsumption(std::max(0.0, change) * consumption);
            result.collected += std::max(0.0, -change)*collection;
        }
    }
    if (rounded) {
        // Adding whole counts keeps an exactly funded fleet affordable.
        result.consumed = consumedContainers / kFuelContainersPerMg;
        result.collected = std::floor(result.collected + 1e-9);
    }
    return result;
}

} // namespace

double fleet_fuel_rate(const GameState& state, const Fleet& fleet)
{
    const auto amounts = fleet_fuel_amounts(state, fleet, 1.0, false);
    const auto mass = fleet_gross_mass(state, fleet);
    return mass > 0.0 ? (amounts.consumed - amounts.collected) * 100.0 / mass : 0.0;
}

double fleet_fuel_change_for_distance(const GameState& state, const Fleet& fleet, double distance)
{
    const auto amounts = fleet_fuel_amounts(state, fleet, distance, true);
    return amounts.consumed - amounts.collected;
}

double fleet_fuel_consumption_for_distance(const GameState& state, const Fleet& fleet, double distance)
{
    return fleet_fuel_amounts(state, fleet, distance, true).consumed;
}

double fleet_fuel_affordable_distance(const GameState& state, const Fleet& fleet, double maximumDistance)
{
    if (maximumDistance <= 0.0) return 0.0;
    const auto available = fuel_in_complete_containers(fleet.fuel);
    if (!has_reference_engine(state, fleet)) {
        const auto rate = fleet_fuel_amounts(state, fleet, 1.0, false).consumed;
        return rate > 0.0 ? std::min(maximumDistance, available / rate) : maximumDistance;
    }
    if (fleet_fuel_consumption_for_distance(state, fleet, maximumDistance) <= available + 1e-9)
        return maximumDistance;
    // Rounded consumption is monotone. Do not spend fuel that a different
    // engine will collect later in the same movement leg.
    double lo = 0.0, hi = maximumDistance;
    for (int iteration = 0; iteration < 56; ++iteration) {
        const auto middle = (lo + hi) / 2.0;
        if (fleet_fuel_consumption_for_distance(state, fleet, middle) <= available + 1e-9) lo = middle;
        else hi = middle;
    }
    return lo < 1e-8 ? 0.0 : lo;
}

FleetFuelAmounts fleet_fuel_amounts_for_segment(const GameState& state, const Fleet& fleet, Position end)
{
    return fleet_fuel_amounts(state, fleet, distance_between(fleet.position, end), true,
        medium_segment_density(state, fleet.position, end), 0, state.interstellarMediumEnabled);
}
double fleet_fuel_change_for_segment(const GameState& state, const Fleet& fleet, Position end)
{
    const auto amounts = fleet_fuel_amounts_for_segment(state, fleet, end);
    return amounts.consumed - amounts.collected;
}
double fleet_fuel_consumption_for_segment(const GameState& state, const Fleet& fleet, Position end)
{
    return fleet_fuel_amounts_for_segment(state, fleet, end).consumed;
}
double fleet_fuel_affordable_segment_distance(const GameState& state,const Fleet& fleet,Position end,double maximumDistance)
{
    if (!state.interstellarMediumEnabled) return fleet_fuel_affordable_distance(state,fleet,maximumDistance);
    const auto full=distance_between(fleet.position,end);
    const auto limit=std::min(full,std::max(0.0,maximumDistance));
    if (full<=0 || limit<=0) return 0;
    const auto available = fuel_in_complete_containers(fleet.fuel);
    const auto position=[&](double d) { return Position{fleet.position.x+(end.x-fleet.position.x)*d/full,
        fleet.position.y+(end.y-fleet.position.y)*d/full}; };
    if (fleet_fuel_consumption_for_segment(state,fleet,position(limit))<=available+1e-9) return limit;
    double lo=0,hi=limit;
    for (int i=0;i<56;++i) { const auto mid=(lo+hi)*0.5;
        if (fleet_fuel_consumption_for_segment(state,fleet,position(mid))<=available+1e-9) lo=mid; else hi=mid; }
    return lo<1e-8?0:lo;
}
SegmentFuelBounds fleet_segment_fuel_bounds(const GameState& state,const Fleet& fleet,double distance)
{
    const auto low=fleet_fuel_amounts(state,fleet,distance,true,0,state.interstellarMediumEnabled?-1:0,state.interstellarMediumEnabled);
    const auto high=fleet_fuel_amounts(state,fleet,distance,true,0,state.interstellarMediumEnabled?1:0,state.interstellarMediumEnabled);
    return {low.consumed,high.consumed,low.consumed-low.collected,high.consumed-high.collected};
}

std::uint8_t fleet_free_warp(const GameState& state, const Fleet& fleet)
{
    std::uint8_t freeWarp = kMaxWarp;
    bool fitted = false;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state, stack.design);
        if (!design) return 0;
        ShipComponentSpec storage;
        const auto* engine = primary_engine(*design, storage);
        // Legacy fleets retain their original fuel-limited movement.
        if (!engine || !propulsion_technology(engine->type)) return 0;
        freeWarp = std::min(freeWarp, engine->freeWarp);
        fitted = true;
    }
    return fitted ? freeWarp : 0;
}

double fleet_overdrive_damage_rate(
    const GameState& state, const Fleet& fleet, std::uint8_t warp)
{
    if (state.interstellarMediumEnabled)
        return fleet_medium_damage_rate(state,fleet,warp,interstellar_density(state,fleet.position));
    double result = 0.0;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            // A heterogeneous fleet must respect its least tolerant engine.
            result = std::max(result, ship_design_overdrive_damage(*design, warp));
        }
    }
    return result;
}

bool fleet_warp_valid(const GameState& state, const Fleet& fleet, std::uint8_t warp)
{
    if (warp > 5) for (const auto& stack : fleet_ship_stacks(fleet))
        if (const auto* d=find_ship_design(state,stack.design); d && d->hull==ShipHullType::ExpeditionBase) return false;
    return warp >= 1 && warp <= kMaxWarp
        && fleet_max_warp(state, fleet) > 0
        && fleet.damagePercent < 100.0;
}

bool within_range(Position source, Position target, double range)
{
    return range >= 0.0 && distance_between(source, target) <= range + 0.000001;
}

std::uint32_t travel_turns(Position from, Position to, double speed)
{
    if (speed <= 0.0 || same_position(from, to)) return 0;
    return static_cast<std::uint32_t>(std::ceil(distance_between(from, to) / speed));
}

SurveyLevel survey_level(const GameState& state, PlayerId player, StarId star)
{
    const auto* knownPlayer = find_player(state, player);
    if (!knownPlayer) return SurveyLevel::Detected;
    const auto knowledge = std::find_if(knownPlayer->surveyKnowledge.begin(), knownPlayer->surveyKnowledge.end(),
        [star](const SystemSurveyKnowledge& entry) { return entry.star == star; });
    if (knowledge != knownPlayer->surveyKnowledge.end()) return knowledge->level;

    // Compatibility for fixtures and saves created before staged surveying:
    // an old surveyed-star entry represented perfect knowledge.
    return std::find(knownPlayer->surveyedStars.begin(), knownPlayer->surveyedStars.end(), star)
            != knownPlayer->surveyedStars.end()
        ? SurveyLevel::GeologicalSurvey
        : SurveyLevel::Detected;
}

std::optional<std::uint64_t> system_intel_age(
    const GameState& state, PlayerId player, StarId star)
{
    // An owned colony can be many years from the nearest relay. Only a
    // received observation can refresh its age or reveal a change of owner.
    const auto* knownPlayer = find_player(state, player);
    if (!knownPlayer) return std::nullopt;
    const auto knowledge = std::find_if(
        knownPlayer->surveyKnowledge.begin(), knownPlayer->surveyKnowledge.end(),
        [star](const SystemSurveyKnowledge& entry) { return entry.star == star; });
    if (knowledge != knownPlayer->surveyKnowledge.end())
        return state.turn > knowledge->observedTurn ? state.turn - knowledge->observedTurn : 0;
    // Legacy surveys predate explicit observation years.
    if (std::find(knownPlayer->surveyedStars.begin(), knownPlayer->surveyedStars.end(), star)
        != knownPlayer->surveyedStars.end()) return 0;
    return std::nullopt;
}

std::optional<PlayerId> known_planet_owner(
    const GameState& state, PlayerId player, PlanetId planetId)
{
    const auto planetIt = std::find_if(state.planets.begin(), state.planets.end(),
        [planetId](const Planet& candidate) { return candidate.id == planetId; });
    if (planetIt == state.planets.end()) return std::nullopt;
    const auto* planet = &*planetIt;
    if (const auto* empire = find_player(state, player);
        empire && empire->race.primaryTrait == PrimaryRaceTrait::HabitatCivilization) {
        for (const auto& k : empire->surveyKnowledge) {
            if (k.star != planet->star || k.observedOwner != player || !k.planetSnapshot || !k.planetSnapshot->habitat) continue;
            const auto& h = *k.planetSnapshot->habitat;
            if (h.nativeOrbit.station && !h.nativeOrbit.population && !h.station
                && h.stationEvidenceTime % 3 == 1) return PlayerId{0};
        }
    }
    if (planet->owner == player) {
        if(const auto* p=find_player(state,player))
            for(const auto& k:p->surveyKnowledge) if(k.star==planet->star && k.observedOwner==player)return player;
        const auto* star=find_star(state,planet->star);
        if(star && communication_delay_turns(state,player,star->position)==0)return player;
    }
    if (survey_level(state, player, planet->star) < SurveyLevel::OrbitalSurvey)
        return std::nullopt;
    const auto* knownPlayer = find_player(state, player);
    if (!knownPlayer) return std::nullopt;
    const auto knowledge = std::find_if(
        knownPlayer->surveyKnowledge.begin(), knownPlayer->surveyKnowledge.end(),
        [&](const SystemSurveyKnowledge& entry) { return entry.star == planet->star; });
    if (knowledge != knownPlayer->surveyKnowledge.end() && knowledge->observedOwner)
        return knowledge->observedOwner;
    // Legacy knowledge has no ownership snapshot; require a fresh scan rather
    // than leaking the authoritative owner into the player view.
    return std::nullopt;
}

std::optional<StellarVariabilityIntel> known_stellar_variability(
    const GameState& state, PlayerId player, StarId starId)
{
    const auto* star = find_star(state, starId);
    if (!star) return std::nullopt;
    const auto* planet = find_planet_at_star(state, starId);
    const bool ownedSystem = planet && planet->owner == player;
    const auto level = survey_level(state, player, starId);
    if (!ownedSystem && level < SurveyLevel::OrbitalSurvey) return std::nullopt;

    if (!star_is_variable(*star)) return StellarVariabilityIntel{false, true};
    const bool characterized = ownedSystem || level >= SurveyLevel::GeologicalSurvey;
    return StellarVariabilityIntel{
        true,
        characterized,
        characterized ? star->variability.periodTurns : std::uint16_t{},
        characterized ? star->variability.amplitudePercent : std::uint8_t{},
        characterized ? star->variability.phaseOffset : std::uint16_t{},
    };
}

bool is_surveyed(const GameState& state, PlayerId player, StarId star)
{
    return survey_level(state, player, star) >= SurveyLevel::BasicScan;
}

std::optional<PlanetSurveySnapshot> capture_planet_survey(
    const GameState& state, PlayerId player, StarId star, SurveyLevel level,
    std::uint64_t observedTurn)
{
    const auto* planet = find_planet_at_star(state, star);
    if (!planet || level < SurveyLevel::BasicScan) return std::nullopt;
    if (level >= SurveyLevel::OrbitalSurvey) {
        PlanetSurveySnapshot result{planet->habitability, planet->environment, planet->naturalEnvironment,engineering_observation(*planet)};
        if(planet->owner!=player)result.engineering.transformation.shelterCapacity=0;
        if (!planet->owner || planet->owner == player)
            result.surfaceMinerals = SurfaceMineralObservation{planet->minerals, observedTurn, observedTurn <= state.turn};
        if (planet->owner == player) {
            result.scienceSamples=planet->scienceSamples;
            result.habitat=HabitatObservation{planet->habitat,engineering_station_available(state,*planet),planet->population,planet->industry,planet->minerals,planet->mines,planet->productionQueue};
            result.habitat->conditions=ColonyConditions{planet->defenses,planet->warDamage};
            result.habitat->radar=planet->radar;
            result.habitat->advancedFactories=planet->advancedFactories;
            result.habitat->advancedMines=planet->advancedMines;
            result.habitat->nativeOrbit=planet->nativeOrbit;
            result.habitat->stationEvidenceTime=3*observedTurn+(observedTurn<=state.turn?2:0);
            if(const auto* station=find_orbital_station_at_planet(state,planet->id);station && station->owner==player) result.habitat->station=*station;
            result.resonanceLab = planet->resonanceLab;
            const auto item = std::find_if(planet->productionQueue.begin(), planet->productionQueue.end(),
                [](const auto& item) { return item.kind == ProductionKind::ResonanceLaboratory; });
            if (item != planet->productionQueue.end()) result.resonanceQueueIndex = std::uint32_t(item - planet->productionQueue.begin());
            const auto engineering = std::find_if(planet->productionQueue.begin(),planet->productionQueue.end(),
                [](const auto& item) {return engineering_kind(item.kind);});
            if(engineering!=planet->productionQueue.end()) result.engineeringQueueIndex=std::uint32_t(engineering-planet->productionQueue.begin());
        }
        if (level >= SurveyLevel::DeepSurvey) result.xenocrystal = XenocrystalObservation{planet->xenocrystal, observedTurn, true, observedTurn,
            std::uint8_t(observedTurn <= state.turn)};
        if (result.xenocrystal && planet->owner == player)
            result.xenocrystal->colony = XenocrystalObservation::Colony{player, planet->population, planet->mines};
        if (result.xenocrystal && planet->owner && planet->owner != player) result.xenocrystal->site.surface = 0;
        return result;
    }
    const auto habitability = player_planet_habitability(state, player, *planet, observedTurn);
    std::uint64_t mixed = state.galaxySeed
        ^ (static_cast<std::uint64_t>(player) << 32U)
        ^ (static_cast<std::uint64_t>(planet->id) * 0x9E3779B97F4A7C15ULL);
    mixed ^= mixed >> 30U;
    mixed *= 0xBF58476D1CE4E5B9ULL;
    mixed ^= mixed >> 27U;
    const auto error = static_cast<int>((mixed % 7ULL) * 5ULL) - 15;
    const auto rough = std::clamp(static_cast<int>(habitability) + error, -100, 100);
    return PlanetSurveySnapshot{static_cast<std::int32_t>((rough >= 0 ? rough + 5 : rough - 5) / 10 * 10)};
}

std::optional<std::int32_t> known_planet_habitability(
    const GameState& state, PlayerId player, PlanetId planetId)
{
    if (native_orbital_race(state, player)) return known_native_orbital_habitability(state, player, planetId);
    const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [planetId](const Planet& candidate) {
        return candidate.id == planetId;
    });
    if (planet == state.planets.end()) return std::nullopt;

    const auto level = survey_level(state, player, planet->star);
    if (level < SurveyLevel::BasicScan && planet->owner != player) return std::nullopt;
    if (planet->observedHabitability) return planet->observedHabitability;

    if (planet->owner == player) {
        const auto* star=find_star(state,planet->star);
        if(star && communication_delay_turns(state,player,star->position)==0)
            return player_planet_habitability(state, player, *planet, state.turn);
    }
    auto observationTurn = state.turn;
    const PlanetSurveySnapshot* snapshot = nullptr;
    if (const auto* knownPlayer = find_player(state, player)) {
        const auto knowledge = std::find_if(
            knownPlayer->surveyKnowledge.begin(), knownPlayer->surveyKnowledge.end(),
            [&](const SystemSurveyKnowledge& entry) { return entry.star == planet->star; });
        if (knowledge != knownPlayer->surveyKnowledge.end()) {
            observationTurn = knowledge->observedTurn;
            if (knowledge->planetSnapshot) snapshot = &*knowledge->planetSnapshot;
        }
    }
    // Older saves did not retain this evidence. A new scan must supply it;
    // reconstructing it from the physical planet would disclose hidden changes.
    if (!snapshot) return std::nullopt;
    if (!snapshot->environment) return snapshot->habitability;
    Planet knownPlanet;
    knownPlanet.id = planet->id;
    knownPlanet.star = planet->star;
    knownPlanet.habitability = snapshot->habitability;
    knownPlanet.environment = *snapshot->environment;
    knownPlanet.engineering = snapshot->engineering;
    if(snapshot->habitat && snapshot->habitat->conditions)knownPlanet.warDamage=snapshot->habitat->conditions->damage;
    const auto aftermath=known_planet_aftermath(state,player,planetId);
    if(aftermath && aftermath->observedTurn>=observationTurn)
        knownPlanet.warDamage.contamination=(unsigned(aftermath->contaminationMinimum)+aftermath->contaminationMaximum)/2;
    return player_planet_habitability(state, player, knownPlanet,
        level >= SurveyLevel::GeologicalSurvey ? state.turn : observationTurn);
}

bool planet_geology_known(const GameState& state, PlayerId player, PlanetId planetId)
{
    const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [planetId](const Planet& candidate) {
        return candidate.id == planetId;
    });
    return planet != state.planets.end()
        && (planet->owner == player
            || survey_level(state, player, planet->star) >= SurveyLevel::GeologicalSurvey);
}

std::optional<bool> known_precursor_artifact_hint(
    const GameState& state, PlayerId player, PlanetId planetId)
{
    const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [planetId](const Planet& candidate) {
        return candidate.id == planetId;
    });
    if (planet == state.planets.end()
        || survey_level(state, player, planet->star) < SurveyLevel::DeepSurvey) {
        return std::nullopt;
    }
    // Deep surveys establish the presence of structures. They do not supply
    // updates on another empire's excavation or the reward it collected.
    return planet->precursorArtifacts.present
        && (!planet->precursorArtifacts.claimed || known_planet_owner(state, player, planetId) != player);
}

void set_survey_level(
    GameState& state,
    PlayerId player,
    StarId star,
    SurveyLevel level,
    std::uint64_t observedTurn,
    bool captureObservation)
{
    const auto it = std::find_if(state.players.begin(), state.players.end(), [player](const Player& candidate) {
        return candidate.id == player;
    });
    if (it == state.players.end()) return;

    const auto knowledge = std::find_if(it->surveyKnowledge.begin(), it->surveyKnowledge.end(),
        [star](const SystemSurveyKnowledge& entry) { return entry.star == star; });
    if (knowledge == it->surveyKnowledge.end()) {
        it->surveyKnowledge.push_back({star, level, observedTurn, std::nullopt});
    } else if (level > knowledge->level) {
        const bool firstOrbital = knowledge->level < SurveyLevel::OrbitalSurvey
            && level >= SurveyLevel::OrbitalSurvey;
        knowledge->level = level;
        // A newer rough scan cannot date an older, newly received exact survey.
        knowledge->observedTurn = firstOrbital ? observedTurn : std::max(knowledge->observedTurn, observedTurn);
    } else if (level == knowledge->level) {
        knowledge->observedTurn = std::max(knowledge->observedTurn, observedTurn);
    } else if (level >= SurveyLevel::OrbitalSurvey) {
        knowledge->observedTurn = std::max(knowledge->observedTurn, observedTurn);
    }

    const auto updated = std::find_if(it->surveyKnowledge.begin(), it->surveyKnowledge.end(),
        [star](const SystemSurveyKnowledge& entry) { return entry.star == star; });
    if (captureObservation && level >= SurveyLevel::BasicScan && updated != it->surveyKnowledge.end()
        && observedTurn >= updated->observedTurn
        && (level >= SurveyLevel::OrbitalSurvey || updated->level < SurveyLevel::OrbitalSurvey)) {
        const auto oldExotic = updated->planetSnapshot ? updated->planetSnapshot->xenocrystal : std::nullopt;
        const auto oldStock = updated->planetSnapshot ? updated->planetSnapshot->surfaceMinerals : std::nullopt;
        updated->planetSnapshot = capture_planet_survey(state, player, star, level, observedTurn);
        if (oldExotic && updated->planetSnapshot && !updated->planetSnapshot->xenocrystal)
            updated->planetSnapshot->xenocrystal = oldExotic;
        if (oldStock && updated->planetSnapshot && (!updated->planetSnapshot->surfaceMinerals
            || std::pair(oldStock->observedTurn, oldStock->finalSurface) > std::pair(updated->planetSnapshot->surfaceMinerals->observedTurn, updated->planetSnapshot->surfaceMinerals->finalSurface)))
            updated->planetSnapshot->surfaceMinerals = oldStock;
        if (level >= SurveyLevel::OrbitalSurvey)
            if (const auto* planet = find_planet_at_star(state, star)) updated->observedOwner = planet->owner;
    }

    if (level >= SurveyLevel::BasicScan
        && std::find(it->surveyedStars.begin(), it->surveyedStars.end(), star) == it->surveyedStars.end()) {
        it->surveyedStars.push_back(star);
    }
}

void mark_surveyed(GameState& state, PlayerId player, StarId star)
{
    set_survey_level(state, player, star, SurveyLevel::GeologicalSurvey, state.turn);
}

void refresh_sensor_intel(GameState& state)
{
    for (const auto& star : state.stars) {
        for (const auto& planet : state.planets) {
            if (planet.owner == 0) continue;
            const auto* sourceStar = find_star(state, planet.star);
            if (sourceStar && within_range(sourceStar->position, star.position, planetary_radar_range(planet.radar))) {
                set_survey_level(state, planet.owner, star.id,
                    star.id == planet.star ? SurveyLevel::GeologicalSurvey : SurveyLevel::SystemScan,
                    state.turn);
            }
        }
        for (const auto& fleet : state.fleets) {
            const auto range = fleet_sensor_range(state, fleet);
            if (fleet_has_scanner(state, fleet) && within_range(fleet.position, star.position, range)) {
                const auto penetratingRange = fleet_penetrating_sensor_range(state, fleet);
                set_survey_level(state, fleet.owner, star.id,
                    same_position(fleet.position, star.position)
                        ? SurveyLevel::OrbitalSurvey
                        : within_range(fleet.position, star.position, penetratingRange)
                            ? SurveyLevel::BasicScan
                            : SurveyLevel::SystemScan,
                    state.turn);
            }
        }
    }
}

std::uint64_t population_capacity(const Planet& planet)
{
    if(surface_sheltered(planet))return planet.engineering.transformation.shelterCapacity;
    return static_cast<std::uint64_t>(std::clamp(planet.habitability, 5, 100)) * kPopulationPerHabitability;
}

bool star_is_variable(const StarSystem& star)
{
    return star.variability.periodTurns > 0 && star.variability.amplitudePercent > 0;
}

double stellar_luminosity(const StarSystem& star, std::uint64_t turn)
{
    if (!star_is_variable(star)) return 1.0;
    constexpr double tau = 6.28318530717958647692;
    const auto period = static_cast<std::uint64_t>(star.variability.periodTurns);
    const auto year = turn > 0 ? turn - 1 : 0;
    const auto phase = (year % period + star.variability.phaseOffset % period) % period;
    const auto wave = std::sin(tau * static_cast<double>(phase) / static_cast<double>(period));
    return 1.0 + wave * static_cast<double>(star.variability.amplitudePercent) / 100.0;
}

std::int32_t current_planet_habitability(
    const GameState& state, const Planet& planet, std::uint64_t turn)
{
    return player_planet_habitability(state, planet.owner, planet, turn);
}

std::uint64_t population_capacity(
    const GameState& state, const Planet& planet, std::uint64_t turn)
{
    if(surface_sheltered(planet) && !native_orbital_race(state,planet.owner))return planet.engineering.transformation.shelterCapacity;
    return static_cast<std::uint64_t>(std::clamp(current_planet_habitability(state, planet, turn), 5, 100))
        * kPopulationPerHabitability;
}

namespace {
// Stars! surface model: full rate through 25% capacity, then quadratic
// crowding. Reference: Player's Guide 6-2/6-3 and Craig Stars planet.go.
std::int64_t surface_population_growth(const Planet& planet, int habitability,
    std::uint64_t capacity, std::uint8_t growthRate)
{
    if (!planet.owner || !planet.population || surface_sheltered(planet)) return 0;
    habitability = std::clamp(habitability, -100, 100);
    const auto population = planet.population;
    // Divide first: even UINT64_MAX populations in old files stay safe.
    const auto fraction = [](std::uint64_t value, std::uint64_t numerator, std::uint64_t denominator) {
        return value / denominator * numerator
            + (value % denominator * numerator + denominator / 2) / denominator;
    };
    const auto deaths = [&](std::uint64_t loss) {
        // Natural losses do not extinguish an established 100-person colony.
        // Smaller cargo-founded colonies are preserved, never inflated to 100.
        const auto floor = std::min<std::uint64_t>(population, 100);
        return -static_cast<std::int64_t>(std::min(loss, population - floor));
    };
    if (habitability < 0) return deaths(fraction(population, -habitability, 1000));
    if (population > capacity) {
        if (population >= capacity * 4) return deaths(fraction(population, 12, 100));
        // Below 4x capacity, both operands are bounded by four million.
        return deaths(fraction(population * (population - capacity), 1, 25 * capacity));
    }
    if (!habitability || population == capacity) return 0;
    auto growth = fraction(population * std::clamp<int>(growthRate, 1, 20), habitability, 10000);
    if (population * 4 > capacity) {
        const auto headroom = capacity - population;
        // Capacity <= 1,000,000: the numerator fits uint64_t. Integer arithmetic
        // keeps the same whole-person result across Linux and Windows hosts.
        growth = growth * 16 * headroom * headroom / (9 * capacity * capacity);
    }
    return static_cast<std::int64_t>(std::min(growth, capacity - population));
}
} // namespace

std::int64_t projected_population_growth(const Planet& planet)
{
    return surface_population_growth(planet, planet.habitability,
        population_capacity(planet), kDefaultPopulationGrowthRate);
}

std::int64_t projected_population_growth(
    const GameState& state, const Planet& planet, std::uint64_t turn)
{
    if (native_orbital_race(state, planet.owner)) return projected_native_population_change(state, planet);
    const auto* player = find_player(state, planet.owner);
    return surface_population_growth(planet, current_planet_habitability(state, planet, turn),
        population_capacity(state, planet, turn),
        player ? player->race.populationGrowthRate : kDefaultPopulationGrowthRate);
}

ColonyWorkforce colony_workforce(const GameState& state, const Planet& planet)
{
    if (!planet.owner || surface_sheltered(planet)) return {};
    const auto* player = find_player(state, planet.owner);
    const auto limit = [&](std::uint8_t rate) {
        const auto bounded = std::clamp(rate, kMinWorkforceRate, kMaxWorkforceRate);
        // Divide first to avoid overflowing even for the largest stored population.
        const auto count = planet.population / kPopulationPerWorkforceGroup * bounded
            + planet.population % kPopulationPerWorkforceGroup * bounded / kPopulationPerWorkforceGroup;
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(count, std::numeric_limits<std::uint32_t>::max()));
    };
    const auto factories = limit(player ? player->race.factoriesPerTenThousand : kDefaultWorkforceRate);
    const auto mines = limit(player ? player->race.minesPerTenThousand : kDefaultWorkforceRate);
    const auto workingFactories = std::min(planet.industry, factories);
    const auto workingMines = std::min(planet.mines, mines);
    return {factories, mines, workingFactories, workingMines,
        std::min(planet.advancedFactories, workingFactories), std::min(planet.advancedMines, workingMines)};
}

std::uint32_t colony_output(const GameState& state, const Planet& planet)
{
    if (native_orbital_race(state, planet.owner)) return native_orbital_output(state, planet);
    if (surface_sheltered(planet)) return 0;
    if (planet.owner == 0 || (planet.engineering.kind==PlanetaryEngineeringKind::OrbitalHabitat && !total_colony_population(planet))) return 0;
    const auto orbital=habitat_completed(planet) && planet.engineering.operational
        && planet.habitat.service==HabitatService::Normal?planet.habitat.population:0;
    const auto populationOutput = planet.population / kPopulationPerProductionUnit + orbital / kPopulationPerProductionUnit
        + (planet.population % kPopulationPerProductionUnit + orbital % kPopulationPerProductionUnit) / kPopulationPerProductionUnit;
    const auto workforce = colony_workforce(state, planet);
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(std::numeric_limits<std::uint32_t>::max(),
        std::uint64_t(workforce.operatingFactories) + workforce.operatingAdvancedFactories + populationOutput));
}

int stellar_habitability_bias(StarClass stellarClass)
{
    // A weak prior with deliberately broad overlap. Spectral class may guide
    // scouting intuition but can never identify a good planet on its own.
    switch (stellarClass) {
    case StarClass::BlueWhite: return -10;
    case StarClass::White: return -5;
    case StarClass::YellowWhite: return 2;
    case StarClass::Yellow: return 7;
    case StarClass::Orange: return 1;
    case StarClass::Red: return -4;
    }
    return 0;
}

EmpireTurnStatistics empire_turn_statistics(const GameState& state, PlayerId playerId)
{
    EmpireTurnStatistics result;
    result.turn = state.turn;

    // Native colonies disappear physically with their station, but that is
    // not a new HQ observation until its report arrives. Reuse the canonical
    // received view for colony assets and holds, so a delayed unload cannot
    // combine the old station stock with an already emptied physical hold.
    // This runs at history boundaries, never in a realtime UI prediction.
    const auto* empire = find_player(state, playerId);
    const bool native = empire && empire->race.primaryTrait == PrimaryRaceTrait::HabitatCivilization;
    const auto received = native && !state.mediumObserver
        ? std::optional<PlayerView>(make_player_view(state, playerId)) : std::nullopt;
    const auto& colonies = received ? received->state : state;
    const auto* knowledge = find_player(colonies, playerId);
    bool datedAsset = false;
    const auto observeAsset = [&](std::uint64_t observed) {
        if (!native) return;
        if (observed > state.turn) observed = 0;
        if (!datedAsset) {
            result.oldestAssetObservation = result.newestAssetObservation = observed;
            datedAsset = true;
        } else {
            result.oldestAssetObservation = std::min(result.oldestAssetObservation, observed);
            result.newestAssetObservation = std::max(result.newestAssetObservation, observed);
        }
        result.assetTotalsSynchronized = result.oldestAssetObservation != 0
            && result.oldestAssetObservation == result.newestAssetObservation;
    };
    for (const auto& planet : colonies.planets) {
        if (planet.owner != playerId) continue;
        if (native) {
            std::uint64_t observed{}, stationObserved{};
            if (knowledge) for (const auto& record : knowledge->surveyKnowledge)
                if (record.star == planet.star && record.observedOwner == playerId
                    && record.planetSnapshot && record.planetSnapshot->habitat) {
                    observed = record.observedTurn;
                    stationObserved = record.planetSnapshot->habitat->stationEvidenceTime / 3; break;
                }
            observeAsset(observed);
            if (planet.nativeOrbit.servicedTurn) observeAsset(planet.nativeOrbit.servicedTurn);
            if (stationObserved) observeAsset(stationObserved);
        }
        const auto output = native && planet.nativeOrbit.servicedTurn
            ? (native_orbital_station(colonies, planet) ? planet.nativeOrbit.productionAvailable : 0)
            : colony_output(colonies, planet);
        result.colonyHistory.push_back({planet.id, total_colony_population(planet), planet.industry,
            planet.mines, output, planet.minerals});
        ++result.colonies;
        result.population += total_colony_population(planet);
        result.factories += planet.industry;
        result.mines += planet.mines;
        result.productionOutput += output;
        result.minerals.ironium += planet.minerals.ironium;
        result.minerals.boranium += planet.minerals.boranium;
        result.minerals.germanium += planet.minerals.germanium;
    }

    auto knownFleets = received ? received->state.fleets : state.fleets;
    const auto missing = missing_fleet_contacts(state, playerId);
    // make_player_view already includes received missing-fleet contacts.
    if (!received) knownFleets.insert(knownFleets.end(), missing.begin(), missing.end());
    std::sort(knownFleets.begin(), knownFleets.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    for (const auto& source : knownFleets) {
        if (source.owner != playerId || unreported_orbital_ship(state,source)) continue;
        const bool pendingTransit = std::any_of(state.wormholeTransits.begin(), state.wormholeTransits.end(),
            [&](const auto& t) { return t.lastContact.id == source.id && t.lastContact.owner == playerId
                && t.status != WormholeTransitStatus::EmergenceConfirmed
                && t.status != WormholeTransitStatus::PresumedLost; });
        const auto* player = find_player(state, playerId);
        const bool undeliveredBattle = player && std::any_of(player->pendingPlayerReports.begin(), player->pendingPlayerReports.end(),
            [&](const auto& report) { return report.battle && report.deliveryTurn > state.turn
                && std::any_of(report.battle->units.begin(), report.battle->units.end(),
                    [&](const auto& unit) { return unit.fleet == source.id && unit.owner == playerId; }); });
        const auto fleet = received ? source : pendingTransit || undeliveredBattle
            || source.outpost == OutpostKind::OrbitalShipyard || source.telemetry.outpost == OutpostKind::OrbitalShipyard
            ? fleet_player_view(state, source) : source;
        observeAsset(fleet.telemetry.observedTurn);
        ++result.fleets;
        result.population += fleet.colonists;
        result.ships += fleet_ship_count(fleet);
        result.fleetMass += fleet_gross_mass(state, fleet);
        result.minerals.ironium += fleet.minerals.ironium;
        result.minerals.boranium += fleet.minerals.boranium;
        result.minerals.germanium += fleet.minerals.germanium;
        if (!pendingTransit && !undeliveredBattle && std::none_of(missing.begin(), missing.end(), [&](const auto& contact) { return contact.id == fleet.id; })
            && fleet_has_instant_link(state, fleet))
            result.fleetHistory.push_back({fleet.id, fleet_ship_count(fleet),
                fleet_gross_mass(state, fleet), fleet.fuel, fleet.minerals, fleet.colonists,
                fleet.damagePercent});
    }

    if (const auto* player = find_player(state, playerId)) {
        result.technologyLevels = player->technology.levels;
        result.technologyProgress = player->technology.progress;
    }
    result.fleetCargoRecorded = true;
    result.fleetDamageRecorded = true;
    return result;
}

void record_empire_turn_statistics(
    GameState& state, const std::vector<ColonyExtraction>& extraction, bool elapsedYear,
    const std::vector<ColonyFreightDelivery>& freight,
    const std::vector<RemoteExtraction>& remoteExtraction)
{
    for (auto& player : state.players) {
        auto snapshot = empire_turn_statistics(state, player.id);
        snapshot.extractionRecorded = elapsedYear;
        snapshot.battleStatisticsRecorded = elapsedYear;
        for (auto& losses : snapshot.operationalLosses) losses.recorded = elapsedYear;
        for (const auto& mined : extraction) {
            if (mined.owner != player.id) continue;
            snapshot.extraction.ironium += mined.minerals.ironium;
            snapshot.extraction.boranium += mined.minerals.boranium;
            snapshot.extraction.germanium += mined.minerals.germanium;
            const auto colony = std::find_if(snapshot.colonyHistory.begin(),
                snapshot.colonyHistory.end(), [&](const auto& record) {
                    return record.planet == mined.planet;
                });
            if (colony == snapshot.colonyHistory.end()) continue;
            colony->extraction.ironium += mined.minerals.ironium;
            colony->extraction.boranium += mined.minerals.boranium;
            colony->extraction.germanium += mined.minerals.germanium;
        }
        snapshot.freightRecorded = elapsedYear;
        for (const auto& delivered : freight) {
            // Native freight is measured on receipt alongside its received
            // asset view, never from the host's physical delivery ledger.
            if (delivered.owner != player.id || player.race.primaryTrait == PrimaryRaceTrait::HabitatCivilization) continue;
            snapshot.freightDelivered.ironium += delivered.minerals.ironium;
            snapshot.freightDelivered.boranium += delivered.minerals.boranium;
            snapshot.freightDelivered.germanium += delivered.minerals.germanium;
            snapshot.colonistsDelivered += delivered.colonists;
            const auto colony = std::find_if(snapshot.colonyHistory.begin(),
                snapshot.colonyHistory.end(), [&](const auto& record) {
                    return record.planet == delivered.planet;
                });
            if (colony == snapshot.colonyHistory.end()) continue;
            colony->freightDelivered.ironium += delivered.minerals.ironium;
            colony->freightDelivered.boranium += delivered.minerals.boranium;
            colony->freightDelivered.germanium += delivered.minerals.germanium;
            colony->colonistsDelivered += delivered.colonists;
        }
        snapshot.remoteExtractionRecorded = elapsedYear;
        for (const auto& mined : remoteExtraction) {
            if (mined.owner != player.id || player.race.primaryTrait == PrimaryRaceTrait::HabitatCivilization) continue;
            snapshot.remoteExtraction.ironium += mined.minerals.ironium;
            snapshot.remoteExtraction.boranium += mined.minerals.boranium;
            snapshot.remoteExtraction.germanium += mined.minerals.germanium;
            const auto site = std::find_if(snapshot.remoteMineHistory.begin(),
                snapshot.remoteMineHistory.end(), [&](const auto& record) {
                    return record.planet == mined.planet;
                });
            if (site == snapshot.remoteMineHistory.end()) {
                snapshot.remoteMineHistory.push_back({mined.planet, mined.minerals});
            } else {
                site->extraction.ironium += mined.minerals.ironium;
                site->extraction.boranium += mined.minerals.boranium;
                site->extraction.germanium += mined.minerals.germanium;
            }
        }
        if (!player.history.empty() && player.history.back().turn == state.turn) {
            snapshot.milestones = player.history.back().milestones;
            snapshot.operationalLosses = player.history.back().operationalLosses;
            for (std::size_t i = 0; i < snapshot.operationalLosses.size(); ++i) {
                auto& totals = snapshot.operationalLosses[i];
                if (elapsedYear && !totals.recorded
                    && std::none_of(snapshot.milestones.begin(), snapshot.milestones.end(), [&](const auto& marker) {
                        return milestone_loss_kind(marker.kind) == static_cast<OperationalLossKind>(i);
                    })) totals.recorded = true;
            }
            // Report receipt is already measured for this boundary, even if
            // assets are refreshed or the measurement call is repeated.
            snapshot.battles = player.history.back().battles;
            snapshot.battleStatisticsRecorded = snapshot.battleStatisticsRecorded
                || player.history.back().battleStatisticsRecorded;
            // Earlier readers can retain markers without measured casualties.
            // Refreshing such a year must not turn an unknown total into zero.
            if (!player.history.back().battleStatisticsRecorded
                && std::any_of(snapshot.milestones.begin(), snapshot.milestones.end(), [](const auto& marker) {
                    return marker.kind == HistoryMilestoneKind::SpaceBattle;
                })) snapshot.battleStatisticsRecorded = false;
            // Rebuilding a boundary to refresh population or ownership does
            // not erase the measured mining output of that already resolved year.
            if (!elapsedYear && player.history.back().extractionRecorded) {
                const auto& previous = player.history.back();
                snapshot.extractionRecorded = true;
                snapshot.extraction = previous.extraction;
                for (auto& colony : snapshot.colonyHistory) {
                    const auto old = std::find_if(previous.colonyHistory.begin(),
                        previous.colonyHistory.end(), [&](const auto& record) {
                            return record.planet == colony.planet;
                        });
                    if (old != previous.colonyHistory.end()) colony.extraction = old->extraction;
                }
            }
            if (!elapsedYear && player.history.back().freightRecorded) {
                const auto& previous = player.history.back();
                snapshot.freightRecorded = true;
                snapshot.freightDelivered = previous.freightDelivered;
                snapshot.colonistsDelivered = previous.colonistsDelivered;
                for (auto& colony : snapshot.colonyHistory) {
                    const auto old = std::find_if(previous.colonyHistory.begin(),
                        previous.colonyHistory.end(), [&](const auto& record) {
                            return record.planet == colony.planet;
                        });
                    if (old != previous.colonyHistory.end()) {
                        colony.freightDelivered = old->freightDelivered;
                        colony.colonistsDelivered = old->colonistsDelivered;
                    }
                }
            }
            if (!elapsedYear && player.history.back().remoteExtractionRecorded) {
                snapshot.remoteExtractionRecorded = true;
                snapshot.remoteExtraction = player.history.back().remoteExtraction;
                snapshot.remoteMineHistory = player.history.back().remoteMineHistory;
            }
            player.history.back() = std::move(snapshot);
        } else {
            player.history.push_back(std::move(snapshot));
        }
    }
}

namespace {

void initialize_initial_fleet_telemetry(Fleet& fleet, std::uint64_t turn)
{
    normalize_fleet_composition(fleet);
    fleet.telemetry.observedTurn = turn;
    fleet.telemetry.position = fleet.position;
    fleet.telemetry.destination = fleet.destination;
    fleet.telemetry.warp = fleet.warp;
    fleet.telemetry.fuel = fleet.fuel;
    fleet.telemetry.damagePercent = fleet.damagePercent;
    fleet.telemetry.outpost = fleet.outpost;
    fleet.telemetry.orbitalBase = fleet.orbitalBase;
    fleet.telemetry.mobileBase = fleet.mobileBase;
    fleet.telemetry.lastMovedTurn = fleet.lastMovedTurn;
    fleet.telemetry.lastServiceTurn = fleet.lastServiceTurn;
    fleet.telemetry.colonists = fleet.colonists;
    fleet.telemetry.arrivalAction = fleet.arrivalAction;
    fleet.telemetry.waypointQueue = fleet.waypointQueue;
    fleet.telemetry.minerals = fleet.minerals;
    fleet.telemetry.scienceSamples = fleet.scienceSamples;
    fleet.telemetry.xenocrystal = fleet.xenocrystal;
    fleet.telemetry.ships = fleet.ships;
}

} // namespace

GalaxyConfig galaxy_preset(GalaxySize size, GalaxyDensity density, std::uint64_t seed)
{
    const auto sizeIndex = static_cast<unsigned>(size);
    const auto densityIndex = static_cast<unsigned>(density);
    if (sizeIndex > 4 || densityIndex > 3) throw std::invalid_argument("Unknown galaxy preset");
    const double side = 400.0 * (sizeIndex + 1);
    // Original Stars! help gives approximate area per planet; Suns rounds the
    // resulting count. Packed is 30% above Dense, capped at 1000 systems.
    constexpr std::array<double, 4> areaPerSystem{6500.0, 5000.0, 4000.0, 4000.0 / 1.30};
    const auto count = static_cast<std::size_t>(std::lround(side * side / areaPerSystem[densityIndex]));
    return {seed, std::min(count, kMaximumGalaxySystems), side, side, 15.0};
}

GalaxyConfig normalized_galaxy_config(GalaxyConfig config)
{
    if (!std::isfinite(config.width) || !std::isfinite(config.height)
        || !std::isfinite(config.minimumSeparation))
        throw std::invalid_argument("Galaxy dimensions and separation must be finite");
    config.starCount = std::clamp<std::size_t>(config.starCount, 2, kMaximumGalaxySystems);
    config.width = std::clamp(config.width, 100.0, 10000.0);
    config.height = std::clamp(config.height, 100.0, 10000.0);
    config.minimumSeparation = std::clamp(config.minimumSeparation, 0.0, 100.0);
    return config;
}

GameState generate_game(const GalaxyConfig& requestedConfig)
{
    const auto config = normalized_galaxy_config(requestedConfig);
    const auto starCount = config.starCount;

    std::mt19937_64 physicalRng(config.seed);
    std::mt19937_64 namingRng(config.seed ^ 0x9E3779B97F4A7C15ULL);
    const auto nameDeck = generated_star_name_deck(namingRng);

    GameState state;
    state.slowResearch = requestedConfig.slowResearch;
    state.galaxySeed = config.seed;
    state.wormholeRules.width = config.width;
    state.wormholeRules.height = config.height;
    state.players.push_back({1, "Terrans", {1}});
    state.players.back().technology.levels[research_index(ResearchField::Electronics)] = 1;
    state.shipDesigns = default_ship_designs(1, true);
    state.stars.reserve(starCount);
    state.planets.reserve(starCount);

    state.stars.push_back({1, "Sol", {0.0, 0.0}, StarClass::Yellow});
    state.planets.push_back({1, 1, "Earth", 100, 1, kInitialHomePopulation, 4, {}});
    state.planets.front().environment = {50, 50, 8};
    state.planets.front().minerals = {100.0, 100.0, 100.0};
    state.planets.front().radar = PlanetaryRadarLevel::Full;
    state.planets.front().homeworld = true;
    state.orbitalStations.push_back({
        1, 1, 1, "Earth Orbital Dock", OrbitalStationHullType::OrbitalDock,
        {OrbitalStationModule::Shipyard, OrbitalStationModule::RefuelingDepot},
    });
    state.nextOrbitalStationId = 2;

    for (std::size_t index = 2; index <= starCount; ++index) {
        const auto id = static_cast<StarId>(index);
        const auto name = index - 2 < nameDeck.size()
            ? std::string(nameDeck[index - 2]) : "System " + std::to_string(index);
        const auto position = generated_position(physicalRng, config, state.stars);
        const auto stellarClass = generated_star_class(physicalRng);
        state.stars.push_back({
            id, name, position, stellarClass, generated_stellar_variability(config.seed, id)});
        state.planets.push_back({static_cast<PlanetId>(index), id, generated_planet_name(namingRng, name),
            generated_habitability(physicalRng, stellarClass), 0, 0, 1, {}});
        state.planets.back().environment = generated_planet_environment(config.seed, id, stellarClass);
        state.planets.back().precursorArtifacts = generated_precursor_artifact_site(config.seed, id);
    }

    const auto* scout = find_ship_design(state, kScoutDesignId);
    const auto scoutFuel = scout ? ship_design_fuel_capacity(*scout) : 0.0;
    const std::uint8_t scoutWarp = scout ? ship_design_cruise_warp(*scout) : 1;
    state.fleets.push_back({
        1, 1, "Scout 1", FleetRole::Scout, kScoutDesignId,
        {0.0, 0.0}, std::nullopt, scoutWarp, scoutFuel, 0,
    });
    initialize_initial_fleet_telemetry(state.fleets.back(), state.turn);
    state.nextFleetId = 2;
    generate_unknown_objects(state);
    generate_interstellar_medium(state);
    generate_xenocrystal_deposits(state);
    refresh_sensor_intel(state);
    record_empire_turn_statistics(state);
    return state;
}

GameState make_demo_game()
{
    GameState state;
    state.galaxySeed = 0;
    state.players.push_back({1, "Terrans", {1}});
    state.shipDesigns = default_ship_designs(1);
    state.stars = {
        {1, "Sol", {0.0, 0.0}, StarClass::Yellow},
        {2, "Alpha Centauri", {86.0, -42.0}, StarClass::YellowWhite},
        {3, "Sirius", {-118.0, 76.0}, StarClass::BlueWhite},
        {4, "Vega", {154.0, 96.0}, StarClass::BlueWhite},
        {5, "Altair", {42.0, 142.0}, StarClass::White},
        {6, "Tau Ceti", {-72.0, -126.0}, StarClass::Yellow},
        {7, "Epsilon Eridani", {142.0, -132.0}, StarClass::Orange},
        {8, "Procyon", {-168.0, -34.0}, StarClass::YellowWhite},
    };
    state.planets = {
        {1, 1, "Earth", 100, 1, kInitialHomePopulation, 4, {}},
        {2, 2, "Centauri II", 82, 0, 0, 1, {}},
        {3, 3, "Sirius III", 48, 0, 0, 1, {}},
        {4, 4, "Vega II", 71, 0, 0, 1, {}},
        {5, 5, "Altair IV", 63, 0, 0, 1, {}},
        {6, 6, "Tau Ceti III", 91, 0, 0, 1, {}},
        {7, 7, "Eridani II", 56, 0, 0, 1, {}},
        {8, 8, "Procyon II", 76, 0, 0, 1, {}},
    };
    state.planets.front().minerals = {100.0, 100.0, 100.0};
    state.planets.front().radar = PlanetaryRadarLevel::Full;
    state.planets.front().homeworld = true;
    state.orbitalStations.push_back({
        1, 1, 1, "Earth Orbital Dock", OrbitalStationHullType::OrbitalDock,
        {OrbitalStationModule::Shipyard, OrbitalStationModule::RefuelingDepot},
    });
    state.nextOrbitalStationId = 2;
    const auto* scout = find_ship_design(state, kScoutDesignId);
    const auto scoutFuel = scout ? ship_design_fuel_capacity(*scout) : 0.0;
    state.fleets.push_back({
        1, 1, "Scout 1", FleetRole::Scout, kScoutDesignId,
        {0.0, 0.0}, std::nullopt, kScoutCruiseWarp, scoutFuel, 0,
    });
    initialize_initial_fleet_telemetry(state.fleets.back(), state.turn);
    state.nextFleetId = 2;
    refresh_sensor_intel(state);
    record_empire_turn_statistics(state);
    return state;
}

} // namespace suns
