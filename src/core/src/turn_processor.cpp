#include "suns/transport_lines.hpp"
#include "order_boundary_preview.hpp"
#include "suns/fleet_recycling.hpp"
#include "suns/orbital_habitats.hpp"
#include "suns/native_orbital.hpp"
#include "suns/native_orbital_support.hpp"
#include "suns/mining.hpp"
#include "suns/science_samples.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/survey_probes.hpp"
#include "suns/intergalactic_visitors.hpp"
#include "suns/turn_processor.hpp"
#include "suns/planetary_engineering.hpp"
#include "suns/megaprojects.hpp"
#include "suns/mobile_base.hpp"
#include "suns/orbital_bases.hpp"
#include "suns/deep_space.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/combat.hpp"
#include "suns/stations.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/wormholes.hpp"
#include "suns/campaign.hpp"
#include "suns/communications.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/production.hpp"
#include "suns/production_template_edits.hpp"
#include "suns/propulsion.hpp"
#include "suns/terraforming.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <iterator>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include "suns/ship_refit.hpp"
#include "fleet_sensor_sweep.hpp"
#include "flight_sensor_fields.hpp"

namespace suns {

std::uint32_t production_item_cost(const GameState& state, const ProductionItem& item)
{
    if (item.kind == ProductionKind::ShipRefit && item.refit) {
        const auto* a=find_ship_design(state,item.refit->source);const auto* b=find_ship_design(state,item.refit->target);
        if(a&&b)if(const auto q=ship_refit_quote(*a,*b))return q->work;
        return 0;
    }
    if (item.kind == ProductionKind::ResonanceLaboratory) return kResonanceWork;
    if (item.kind == ProductionKind::Research) return 0;
    if (item.kind == ProductionKind::Terraforming) return kTerraformingCost;
    if (item.kind == ProductionKind::Factory) return kFactoryCost;
    if (item.kind == ProductionKind::Mine) return kMineCost;
    if (item.kind == ProductionKind::AdvancedFactory || item.kind == ProductionKind::AdvancedMine
        || industry_upgrade_kind(item.kind)) return production_cost(item.kind);
    if (recovery_kind(item.kind) || item.kind == ProductionKind::LocalRadar || item.kind==ProductionKind::PlanetaryRadar || item.kind == ProductionKind::ColonyDefense) return production_cost(item.kind);
    if (item.kind == ProductionKind::OrbitalStation) return item.station ? station_build_cost(item.station->loadout) : kOrbitalDockCost;
    if (item.shipDesign != 0) {
        if (const auto* design = find_ship_design(state, item.shipDesign)) return ship_design_cost(*design);
    }
    return kColonyShipCost;
}

namespace {

constexpr bool valid_research_field(ResearchField field)
{
    return static_cast<std::size_t>(field) < kResearchFieldCount;
}

Player* mutable_player(GameState& state, PlayerId id)
{
    const auto it = std::find_if(state.players.begin(), state.players.end(), [id](const Player& player) {
        return player.id == id;
    });
    return it == state.players.end() ? nullptr : &*it;
}

std::uint64_t research_event_id(
    PlayerId player, std::uint64_t turn, ResearchField field, std::uint8_t level)
{
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&](std::uint64_t value) {
        for (int byte = 0; byte < 8; ++byte) {
            hash ^= (value >> (byte * 8)) & 0xffULL;
            hash *= 1099511628211ULL;
        }
    };
    mix(static_cast<std::uint64_t>(GameEventKind::ResearchLevelCompleted));
    mix(player);
    mix(turn);
    mix(static_cast<std::uint64_t>(field));
    mix(level);
    return hash;
}

void apply_research_points(
    GameState& state,
    PlayerId playerId,
    std::uint64_t points,
    std::uint64_t completionTurn,
    std::vector<GameEvent>& events)
{
    auto* player = mutable_player(state, playerId);
    if (!player || !player->technology.researchActive) return;

    while (points > 0) {
        const auto field = player->technology.focus;
        if (!valid_research_field(field)) return;
        const auto index = static_cast<std::size_t>(field);
        const auto level = player->technology.levels[index];
        if (level >= kMaximumResearchLevel) {
            if (!player->technology.queuedFocuses.empty()) {
                player->technology.focus = player->technology.queuedFocuses.front();
                player->technology.queuedFocuses.erase(player->technology.queuedFocuses.begin());
            } else {
                const auto lowest = std::min_element(player->technology.levels.begin(), player->technology.levels.end());
                if (*lowest >= kMaximumResearchLevel) return;
                player->technology.focus = ResearchField(std::distance(player->technology.levels.begin(), lowest));
            }
            continue;
        }

        const auto nextLevel = static_cast<std::uint8_t>(level + 1);
        const auto cost = research_level_cost(state, playerId, field, nextLevel);
        auto& progress = player->technology.progress[index];
        const auto remaining = cost > progress ? cost - progress : 0;
        const auto spent = std::uint32_t(std::min<std::uint64_t>(points, remaining));
        progress += spent;
        points -= spent;
        if (progress < cost) break;

        progress = 0;
        player->technology.levels[index] = nextLevel;
        events.push_back({
            research_event_id(playerId, completionTurn, field, nextLevel),
            completionTurn,
            completionTurn,
            playerId,
            GameEventKind::ResearchLevelCompleted,
            GameEventSeverity::Information,
            0,
            0,
            0,
            0,
            ProductionKind::Research,
            {},
            0,
            SurveyLevel::Detected,
            field,
            nextLevel,
        });

        if (!player->technology.queuedFocuses.empty()) {
            player->technology.focus = player->technology.queuedFocuses.front();
            player->technology.queuedFocuses.erase(player->technology.queuedFocuses.begin());
        }
    }
}

void apply_precursor_research(
    GameState& state,
    PlayerId playerId,
    Planet& planet,
    Position sourcePosition,
    std::uint32_t points,
    ResearchField initialField)
{
    auto* player = mutable_player(state, playerId);
    if (!player) return;

    queue_player_report(
        state,
        playerId,
        PlayerReportKind::PrecursorArtifactsDiscovered,
        sourcePosition,
        state.turn + 1,
        planet.star,
        planet.id,
        0,
        0,
        ProductionKind::Research,
        planet.precursorArtifacts.researchPoints,
        initialField);

    while (points > 0) {
        const auto field = player->technology.focus;
        if (!valid_research_field(field)) return;
        const auto index = static_cast<std::size_t>(field);
        const auto level = player->technology.levels[index];
        if (level >= kMaximumResearchLevel) {
            if (!player->technology.queuedFocuses.empty()) {
                player->technology.focus = player->technology.queuedFocuses.front();
                player->technology.queuedFocuses.erase(player->technology.queuedFocuses.begin());
            } else {
                const auto lowest = std::min_element(player->technology.levels.begin(), player->technology.levels.end());
                if (*lowest >= kMaximumResearchLevel) return;
                player->technology.focus = ResearchField(std::distance(player->technology.levels.begin(), lowest));
            }
            continue;
        }

        const auto nextLevel = static_cast<std::uint8_t>(level + 1);
        const auto cost = research_level_cost(state, playerId, field, nextLevel);
        auto& progress = player->technology.progress[index];
        const auto remaining = cost > progress ? cost - progress : 0;
        const auto spent = std::uint32_t(std::min<std::uint64_t>(points, remaining));
        progress += spent;
        points -= spent;
        if (progress < cost) break;

        progress = 0;
        player->technology.levels[index] = nextLevel;
        queue_player_report(
            state,
            playerId,
            PlayerReportKind::ResearchLevelCompleted,
            sourcePosition,
            state.turn + 1,
            planet.star,
            planet.id,
            0,
            0,
            ProductionKind::Research,
            0,
            field,
            nextLevel);

        if (!player->technology.queuedFocuses.empty()) {
            player->technology.focus = player->technology.queuedFocuses.front();
            player->technology.queuedFocuses.erase(player->technology.queuedFocuses.begin());
        }
    }

}

FleetRole presentation_role_for_design(const ShipDesign& design)
{
    return ship_design_can_colonize(design) ? FleetRole::ColonyShip : FleetRole::Scout;
}

void sync_fleet_presentation(GameState& state, Fleet& fleet)
{
    normalize_fleet_composition(fleet);
    if (const auto* design = fleet_design(state, fleet)) {
        fleet.role = presentation_role_for_design(*design);
    }
}

bool design_name_exists(const GameState& state, PlayerId owner, const std::string& name)
{
    return std::any_of(state.shipDesigns.begin(), state.shipDesigns.end(), [&](const ShipDesign& design) {
        return !design.retired && design.owner == owner && design.name == name;
    });
}

void create_ship_design(GameState& state, PlayerId player, const CreateShipDesignOrder& order)
{
    ShipDesign candidate{state.nextShipDesignId, player, order.name,
        order.hull, order.components, order.placements};
    if (!ship_design_valid(candidate)
        || !ship_design_available_to_player(state, player, candidate)
        || design_name_exists(state, player, candidate.name)) return;
    normalize_ship_design_placement(candidate);
    state.shipDesigns.push_back(std::move(candidate));
    ++state.nextShipDesignId;
}

bool valid_mineral_cargo(const MineralCargo& cargo)
{
    return cargo.ironium >= 0.0 && cargo.boranium >= 0.0 && cargo.germanium >= 0.0;
}

bool minerals_available(const MineralCargo& colony, const MineralCargo& current, const MineralCargo& target)
{
    constexpr double epsilon = 0.000001;
    return target.ironium - current.ironium <= colony.ironium + epsilon
        && target.boranium - current.boranium <= colony.boranium + epsilon
        && target.germanium - current.germanium <= colony.germanium + epsilon;
}

void transfer_minerals(MineralCargo& colony, MineralCargo& fleet, const MineralCargo& target)
{
    colony.ironium += fleet.ironium - target.ironium;
    colony.boranium += fleet.boranium - target.boranium;
    colony.germanium += fleet.germanium - target.germanium;
    fleet = target;
}

std::vector<ColonyExtraction> mine_colonies(GameState& state)
{
    std::vector<ColonyExtraction> extraction;
    for (auto& planet : state.planets) {
        if (planet.owner == 0) continue;
        const auto mined = projected_mineral_mining(state, planet);
        extraction.push_back({planet.id, planet.owner, mined});
        planet.minerals.ironium += mined.ironium;
        planet.minerals.boranium += mined.boranium;
        planet.minerals.germanium += mined.germanium;
    }
    return extraction;
}

std::optional<std::uint32_t> complete_production(
    GameState& state, Planet& planet, const ProductionItem& item)
{
    if (item.kind == ProductionKind::Research) return std::nullopt;
    // Local buildings and physical environment are resolved by the shared queue engine.
    if (industry_upgrade_kind(item.kind) || item.kind == ProductionKind::AdvancedFactory || item.kind == ProductionKind::AdvancedMine
        || recovery_kind(item.kind) || item.kind == ProductionKind::Factory || item.kind == ProductionKind::Mine
        || item.kind == ProductionKind::Terraforming || item.kind == ProductionKind::ColonyDefense
        || item.kind == ProductionKind::LocalRadar || item.kind == ProductionKind::PlanetaryRadar) return FleetId{0};
    if (item.kind == ProductionKind::OrbitalStation)
        return complete_orbital_station_production(state, planet, item.station);

    if (item.kind != ProductionKind::ColonyShip) return std::nullopt;
    const auto designId = item.shipDesign != 0 ? item.shipDesign : kColonyShipDesignId;
    const auto* star = find_star(state, planet.star);
    const auto* design = find_ship_design(state, designId);
    if (!star || !design || design->owner != planet.owner || !ship_design_valid(*design)) return std::nullopt;

    const auto id = state.nextFleetId++;
    state.fleets.push_back({
        id,
        planet.owner,
        design->name + " " + std::to_string(id),
        presentation_role_for_design(*design),
        design->id,
        star->position,
        std::nullopt,
        ship_design_cruise_warp(*design),
        ship_design_fuel_capacity(*design),
        0,
    });
    state.fleets.back().ships = {{design->id, 1}};
    state.fleets.back().orbitalShipyardBirth = true;
    return id;
}

std::uint32_t run_colony_production(GameState& state, Planet& planet)
{
    if (planet.owner == 0) return 0;
    const bool wasWaitingForMinerals = planet.productionWaitingForMinerals;
    const bool wasWaitingForShipyard = planet.productionWaitingForShipyard;
    const auto resolved = resolve_colony_production(state, planet,
        colony_has_orbital_service(state, planet.id, planet.owner, OrbitalStationModule::Shipyard));
    const auto* star = find_star(state, planet.star);
    std::uint32_t terraformingStep = 0;
    for (const auto& completion : resolved.completions) {
        const auto& completed = completion.item;
        if (engineering_kind(completed.kind) || completed.kind == ProductionKind::ResonanceLaboratory)
            continue; // Dedicated dated installation reports, never ship construction.
        if(completed.kind==ProductionKind::ShipRefit && completed.refit) {
            if(complete_ship_refit(state,planet,*completed.refit) && star)
                queue_player_report(state,planet.owner,PlayerReportKind::ProductionCompleted,star->position,state.turn+1,planet.star,planet.id,completed.refit->fleet,completed.refit->target,ProductionKind::ShipRefit,1);
            continue;
        }
        const auto object = complete_production(state, planet, completed);
        if (!object || !star) continue;
        const auto design = completed.kind == ProductionKind::ColonyShip
            ? (completed.shipDesign != 0 ? completed.shipDesign : kColonyShipDesignId) : ShipDesignId{0};
        const auto quantity = industry_upgrade_kind(completed.kind) || completed.kind == ProductionKind::AdvancedFactory
            || completed.kind == ProductionKind::AdvancedMine || reconstruction_kind(completed.kind) || completed.kind == ProductionKind::Factory || completed.kind == ProductionKind::Mine || completed.kind == ProductionKind::ColonyDefense
            ? completion.localQuantity : completion.terraformingHabitability ? ++terraformingStep : *object;
        queue_player_report(state, planet.owner, PlayerReportKind::ProductionCompleted,
            star->position, state.turn + 1, planet.star, planet.id,
            completed.kind == ProductionKind::ColonyShip ? *object : FleetId{0},
            design, completed.kind, quantity);
        if (completion.terraformingHabitability || recovery_kind(completed.kind)) {
            const auto player = std::find_if(state.players.begin(), state.players.end(),
                [&](const auto& candidate) { return candidate.id == planet.owner; });
            if (player != state.players.end()) {
                auto& report = player->pendingPlayerReports.back();
                report.terraformingHabitability = completion.terraformingHabitability;
                if (recovery_kind(completed.kind))
                    report.aftermath = observe_planet_aftermath(planet, true, state.turn + 1);
            }
        }
    }
    if (star && ((planet.productionWaitingForMinerals && !wasWaitingForMinerals)
        || (planet.productionWaitingForShipyard && !wasWaitingForShipyard))) {
        const auto blocked = std::find_if(planet.productionQueue.begin(), planet.productionQueue.end(),
            [](const auto& item) { return item.automation == ProductionAutomation::None; });
        if (blocked != planet.productionQueue.end()) {
            const auto design = blocked->kind == ProductionKind::ColonyShip
                ? (blocked->shipDesign != 0 ? blocked->shipDesign : kColonyShipDesignId) : ShipDesignId{0};
            queue_player_report(state, planet.owner, planet.productionWaitingForShipyard
                ? PlayerReportKind::ProductionWaitingForShipyard : PlayerReportKind::ProductionWaitingForMinerals,
                star->position, state.turn + 1, planet.star, planet.id, 0, design, blocked->kind);
        }
    }
    return resolved.researchPoints;
}

bool fleet_at_planet(const GameState& state, const Fleet& fleet, const Planet& planet)
{
    const auto* star = find_star(state, planet.star);
    return star && same_position(star->position, fleet.position);
}

struct CargoEndpointRef {
    Planet* planet{};
    Fleet* fleet{};
    Position position;
    bool orbital{};
    bool nativeOrbit{};
};

std::optional<CargoEndpointRef> resolve_cargo_endpoint(
    GameState& state, PlayerId player, CargoTransferEndpoint endpoint)
{
    if (endpoint.orbital && !endpoint.planet) return std::nullopt;
    if ((endpoint.planet == 0) == (endpoint.fleet == 0)) return std::nullopt;

    if (endpoint.planet != 0) {
        const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& candidate) {
            return candidate.id == endpoint.planet;
        });
        if (planet == state.planets.end()) return std::nullopt;
        const auto* star = find_star(state, planet->star);
        if (!star) return std::nullopt;
        if(endpoint.orbital) {
            if(planet->owner!=player || (native_orbital_race(state, player)
                ? !native_orbital_station(state, *planet) : !habitat_completed(*planet))) return std::nullopt;
            if(state.mediumObserver) {
                const auto* owner=find_player(state,player);
                const auto evidence=owner?std::find_if(owner->surveyKnowledge.begin(),owner->surveyKnowledge.end(),[&](const auto& k){return k.star==planet->star;}):std::vector<SystemSurveyKnowledge>::const_iterator{};
                if(!owner || evidence==owner->surveyKnowledge.end() || evidence->observedTurn!=state.turn || !evidence->planetSnapshot || !evidence->planetSnapshot->habitat) return std::nullopt;
            }
        }
        return CargoEndpointRef{&*planet, nullptr, star->position,endpoint.orbital,
            endpoint.orbital && native_orbital_race(state, player)};
    }

    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
        return candidate.id == endpoint.fleet && candidate.owner == player;
    });
    if (fleet == state.fleets.end()) return std::nullopt;
    return CargoEndpointRef{nullptr, &*fleet, fleet->position};
}

std::uint64_t ground_combat_random(
    const GameState& state,
    const Fleet& fleet,
    const Planet& planet,
    std::uint64_t attackers,
    std::uint64_t defenders,
    std::uint64_t salt)
{
    auto value = state.galaxySeed ^ (state.turn * 0x9e3779b97f4a7c15ULL);
    const auto mix = [&](std::uint64_t part) {
        value ^= part + 0x9e3779b97f4a7c15ULL + (value << 6U) + (value >> 2U);
        value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
        value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
        value ^= value >> 31U;
    };
    mix(fleet.id);
    mix(fleet.owner);
    mix(planet.id);
    mix(planet.owner);
    mix(attackers);
    mix(defenders);
    mix(salt);
    return value;
}

double unit_random(std::uint64_t value)
{
    return static_cast<double>(value >> 11U) * (1.0 / 9007199254740992.0);
}

std::uint32_t report_population(std::uint64_t population)
{
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(
        population, static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())));
}

bool hostile_station_blocks_landing(GameState& state, const Fleet& fleet, const Planet& planet)
{
    const auto* station = find_orbital_station_at_planet(state, planet.id);
    const auto* base = orbital_base_at(state, planet.id);
    if ((!station || station->owner == fleet.owner) && (!base || base->owner == fleet.owner)) return false;
    // Orbital control is required even against an unarmed dock. A failed
    // landing commits neither colonists nor minerals to the surface.
    const auto* player = find_player(state, fleet.owner);
    const bool alreadyReported = player && std::any_of(player->pendingPlayerReports.begin(),
        player->pendingPlayerReports.end(), [&](const auto& report) {
            return report.kind == PlayerReportKind::LandingBlocked && report.fleet == fleet.id
                && report.planet == planet.id && report.observedTurn == state.turn + 1;
        });
    if (!alreadyReported) {
        queue_player_report(state, fleet.owner, PlayerReportKind::LandingBlocked,
            fleet.position, state.turn + 1, planet.star, planet.id, fleet.id, fleet.design);
    }
    return true;
}

// floor(losses * group / total), without overflowing and without platform-
// dependent floating point rounding. The winning force always loses <= total.
std::uint64_t proportional_population_loss(std::uint64_t losses,std::uint64_t group,std::uint64_t total)
{
    std::uint64_t result=0,remainder=0;
    for(int bit=63;bit>=0;--bit) {
        result*=2;
        if(remainder>=total-remainder) {remainder-=total-remainder;++result;}
        else remainder*=2;
        if((group>>bit)&1U) {
            if(remainder>=total-losses) {remainder-=total-losses;++result;}
            else remainder+=losses;
        }
    }
    return result;
}

bool invade_colony(
    GameState& state, Fleet& fleet, Planet& planet, std::uint64_t attackingPopulation)
{
    if (native_orbital_race(state, fleet.owner)) return false;
    if (attackingPopulation == 0 || attackingPopulation > fleet.colonists
        || planet.owner == 0 || planet.owner == fleet.owner
        || !fleet_at_planet(state, fleet, planet)) {
        return false;
    }

    if (hostile_station_blocks_landing(state, fleet, planet)) return false;
    const auto defender = planet.owner;
    const auto defendingPopulation = total_colony_population(planet);
    const auto chance = ground_invasion_success_chance(attackingPopulation, defendingPopulation);
    const auto outcomeRoll = unit_random(ground_combat_random(
        state, fleet, planet, attackingPopulation, defendingPopulation, 0x494e564153494f4eULL));
    const bool attackerWon = outcomeRoll < chance;
    const auto casualtyFactor = 0.65 + 0.35 * unit_random(ground_combat_random(
        state, fleet, planet, attackingPopulation, defendingPopulation, 0x43415355414c5459ULL));

    fleet.colonists -= attackingPopulation;
    std::uint64_t survivors{};
    if (attackerWon) {
        const auto losses = std::min(
            attackingPopulation - 1,
            static_cast<std::uint64_t>(std::llround(
                static_cast<long double>(defendingPopulation) * casualtyFactor)));
        survivors = attackingPopulation - losses;
        planet.owner = fleet.owner;
        for (auto& sample : planet.scienceSamples) sample.retained = false;
        planet.radar = PlanetaryRadarLevel::None;
        planet.homeworld = false;
        planet.population = survivors;
        if(surface_sheltered(planet) && planet.population>planet.engineering.transformation.shelterCapacity) {
            const auto excess=planet.population-planet.engineering.transformation.shelterCapacity;
            planet.population-=excess;fleet.colonists+=excess;
        }
        planet.habitat.population=0; planet.habitat.service=HabitatService::Empty; planet.habitat.productionPaid=0;
        planet.productionQueue.clear();
        // A settlement default is not a conquest program. Captured worlds
        // await explicit production orders even when that default is selected.
        planet.productionWaitingForMinerals = false;
        planet.productionWaitingForShipyard = false;
        set_survey_level(
            state, fleet.owner, planet.star, SurveyLevel::GeologicalSurvey, state.turn + 1);
    } else {
        const auto losses = defendingPopulation == 0 ? std::uint64_t{0} : std::min(
            defendingPopulation - 1,
            static_cast<std::uint64_t>(std::llround(
                static_cast<long double>(attackingPopulation) * casualtyFactor)));
        survivors = defendingPopulation - losses;
        const auto orbitalLoss = defendingPopulation ? proportional_population_loss(losses,planet.habitat.population,defendingPopulation):0;
        planet.habitat.population-=orbitalLoss;
        planet.population-=losses-orbitalLoss;
    }

    if (const auto* star = find_star(state, planet.star)) {
        const auto attackerLosses = attackingPopulation - (attackerWon ? survivors : 0);
        const auto defenderLosses = defendingPopulation - (attackerWon ? 0 : survivors);
        queue_player_report(
            state,
            fleet.owner,
            attackerWon ? PlayerReportKind::GroundInvasionWon : PlayerReportKind::GroundInvasionLost,
            star->position,
            state.turn + 1,
            planet.star,
            planet.id,
            fleet.id,
            fleet.design,
            ProductionKind::ColonyShip,
            report_population(survivors), ResearchField::Electronics, 0, {}, 0, {}, 0,
            OperationalLossReport{OperationalLossKind::Ground, attackerLosses, defenderLosses});
        queue_player_report(
            state,
            defender,
            attackerWon ? PlayerReportKind::ColonyLost : PlayerReportKind::GroundDefenseWon,
            star->position,
            state.turn + 1,
            planet.star,
            planet.id,
            fleet.id,
            fleet.design,
            ProductionKind::ColonyShip,
            report_population(survivors), ResearchField::Electronics, 0, {}, 0, {}, 0,
            OperationalLossReport{OperationalLossKind::Ground, defenderLosses, attackerLosses});
    }
    return true;
}

std::uint64_t& endpoint_colonists(const CargoEndpointRef& endpoint)
{
    if (!endpoint.planet) return endpoint.fleet->colonists;
    if (endpoint.nativeOrbit) return endpoint.planet->nativeOrbit.population;
    return endpoint.orbital ? endpoint.planet->habitat.population : endpoint.planet->population;
}

MineralCargo& endpoint_minerals(CargoEndpointRef& endpoint)
{
    return endpoint.planet ? endpoint.planet->minerals : endpoint.fleet->minerals;
}

void record_freight_delivery(std::vector<ColonyFreightDelivery>& freight, const Planet& planet,
    MineralCargo minerals, std::uint64_t colonists = 0)
{
    if (planet.owner == 0 || (colonists == 0 && mineral_cargo_mass(minerals) <= 0.0)) return;
    freight.push_back({planet.id, planet.owner, minerals, colonists});
}

bool transfer_cargo(GameState& state, PlayerId player, const TransferCargoOrder& order,
    std::vector<ColonyFreightDelivery>& freight)
{
    constexpr double epsilon = 0.000001;
    auto source = resolve_cargo_endpoint(state, player, order.source);
    auto destination = resolve_cargo_endpoint(state, player, order.destination);
    if (!source || !destination || !same_position(source->position, destination->position)) return false;
    if ((source->planet && destination->planet && source->planet == destination->planet && source->orbital==destination->orbital)
        || (source->fleet && destination->fleet && source->fleet == destination->fleet)) {
        return false;
    }
    if (!valid_mineral_cargo(order.minerals)) return false;
    if(order.colonists && ((source->fleet && source->fleet->outpost==OutpostKind::CargoCache)
        || (destination->fleet && destination->fleet->outpost==OutpostKind::CargoCache))) return false;
    if (order.colonists && native_orbital_race(state, player)
        && ((source->planet && !source->nativeOrbit) || (destination->planet && !destination->nativeOrbit))) return false;
    if(source->orbital || destination->orbital) {
        // A native station uses its world's one shared mineral stock. Ordinary
        // independent habitats still expose only their resident transfer here.
        if(mineral_cargo_mass(order.minerals)>epsilon
            && ((source->orbital && !source->nativeOrbit) || (destination->orbital && !destination->nativeOrbit))) return false;
        if(source->planet && destination->planet && (!engineering_station_available(state,*source->planet)
            || !engineering_operation_available(state,*source->planet))) return false;
        if(destination->orbital) {
            const auto capacity = destination->nativeOrbit
                ? native_orbital_capacity(native_orbital_station(state, *destination->planet)->hull)
                : kOrbitalPopulationCapacity;
            const auto residents = endpoint_colonists(*destination);
            if (residents > capacity || order.colonists > capacity-residents) return false;
        }
    }

    const bool enemyDestination = destination->planet
        && destination->planet->owner != 0
        && destination->planet->owner != player;
    if (enemyDestination) {
        // Population may be unloaded onto an enemy colony only as an explicit
        // ground invasion. Minerals never move as a side effect of combat.
        if (!source->fleet || source->fleet->owner != player || order.colonists == 0
            || mineral_cargo_mass(order.minerals) > epsilon) {
            return false;
        }
        return invade_colony(state, *source->fleet, *destination->planet, order.colonists);
    }

    if (source->planet && source->planet->owner != 0 && source->planet->owner != player) {
        return false;
    }

    // Population belongs only to friendly colonies. Loading from a colony
    // retains one colonist, matching the existing exact-manifest order.
    if (order.colonists > 0) {
        if ((source->planet && source->planet->owner != player)
            || (destination->planet && destination->planet->owner != player)) {
            return false;
        }
        const auto available = endpoint_colonists(*source);
        const bool retainLastSurface=source->planet && !source->orbital && !source->planet->habitat.population && !surface_sheltered(*source->planet) && !destination->orbital;
        if (retainLastSurface ? order.colonists >= available : order.colonists > available) return false;
        const auto destinationPopulation = endpoint_colonists(*destination);
        if (order.colonists > std::numeric_limits<std::uint64_t>::max() - destinationPopulation) return false;
        if(destination->planet && !destination->orbital && !native_orbital_race(state,player)
            && !surface_shelter_accepts(*destination->planet,destinationPopulation+order.colonists))return false;
        if (source->fleet && destination->planet
            && hostile_station_blocks_landing(state, *source->fleet, *destination->planet)) return false;
    }

    auto& sourceMinerals = endpoint_minerals(*source);
    if (!mineral_cargo_sufficient(sourceMinerals, order.minerals)) return false;

    if (destination->fleet) {
        const auto transferredCargo = colonist_cargo_mass(order.colonists)
            + mineral_cargo_mass(order.minerals);
        if (fleet_cargo_used(state, *destination->fleet) + transferredCargo
            > fleet_cargo_capacity(state, *destination->fleet) + epsilon) {
            return false;
        }
    }

    // All validation is complete: apply the four resources atomically.
    if (order.colonists > 0) {
        endpoint_colonists(*source)-=order.colonists;
        endpoint_colonists(*destination)+=order.colonists;
    }

    auto& destinationMinerals = endpoint_minerals(*destination);
    subtract_minerals(sourceMinerals, order.minerals);
    destinationMinerals.ironium += order.minerals.ironium;
    destinationMinerals.boranium += order.minerals.boranium;
    destinationMinerals.germanium += order.minerals.germanium;
    if (source->fleet && destination->planet)
        record_freight_delivery(freight, *destination->planet, order.minerals, order.colonists);
    return true;
}

std::vector<RemoteExtraction> mine_remote_sites(GameState& state)
{
    std::vector<RemoteExtraction> extraction;
    for (const auto& fleet : state.fleets) {
        if (fleet.task != FleetTask::RemoteMining) continue;
        for (auto& planet : state.planets) {
            if (!remote_mining_site_available(state, fleet.owner, planet) || !fleet_at_planet(state, fleet, planet)) continue;
            MineralCargo fleetOutput;
            for (const auto& stack : fleet_ship_stacks(fleet)) {
                const auto* design = find_ship_design(state, stack.design);
                if (!design || !ship_design_available_to_player(state, fleet.owner, *design)
                    || !ship_design_can_remote_mine(*design)) continue;
                const auto mined = projected_remote_mining(state, planet, *design);
                const MineralCargo output{mined.ironium * stack.count,
                    mined.boranium * stack.count, mined.germanium * stack.count};
                planet.minerals.ironium += output.ironium;
                planet.minerals.boranium += output.boranium;
                planet.minerals.germanium += output.germanium;
                fleetOutput.ironium += output.ironium;
                fleetOutput.boranium += output.boranium;
                fleetOutput.germanium += output.germanium;
                if (mineral_cargo_mass(output) > 0.0)
                    extraction.push_back({planet.id, fleet.owner, output});
            }
            // Keep each miner's output with its actual source. Another fleet
            // at a neutral world cannot transmit a silent miner's outbox.
            // A friendly colony may still receive it through local exchange.
            if (native_orbital_race(state, fleet.owner) && mineral_cargo_mass(fleetOutput) > 0.0)
                if (const auto* star = find_star(state, planet.star))
                    queue_player_report(state, fleet.owner, PlayerReportKind::RemoteMiningOutput,
                        star->position, state.turn+1, star->id, planet.id, fleet.id, 0, ProductionKind::Mine,
                        0, ResearchField::Construction, 0, fleetOutput);
            break;
        }
    }
    return extraction;
}

Planet* friendly_colony_at_fleet(GameState& state, const Fleet& fleet)
{
    const auto it = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& planet) {
        return planet.owner == fleet.owner && fleet_at_planet(state, fleet, planet);
    });
    return it == state.planets.end() ? nullptr : &*it;
}

bool establish_colony(GameState& state, Fleet& fleet, Planet& planet,
    const std::optional<ProductionTemplate>& colonyPlan)
{
    const bool native = native_orbital_race(state, fleet.owner);
    const auto* player = find_player(state, fleet.owner);
    if (colonyPlan && (!production_template_valid(*colonyPlan) || !player
        || !production_template_applicable(player->race.primaryTrait, *colonyPlan))) return false;
    // A manual founding order cannot dismantle a fleet to evade an encounter
    // that would start a battle at the planning boundary.
    const auto contact = battle_contact(state, fleet);
    if (std::any_of(state.fleets.begin(), state.fleets.end(), [&](const auto& other) {
            return other.owner != fleet.owner
                && distance_between(fleet.position, other.position) <= kFleetEncounterRadius
                && space_battle_between(contact, battle_contact(state, other));
        })) return false;
    if (planet.owner != 0 || fleet.colonists == 0 || !fleet_can_colonize(state, fleet)) return false;
    // A fleet physically in orbit can survey and settle locally without
    // waiting for the observation to reach the empire's communication mesh.
    if (fleet_cargo_used(state, fleet) > fleet_cargo_capacity(state, fleet) + 0.000001) return false;
    if (planet.scienceSamples.size() + fleet.scienceSamples.size() > kMaximumScienceSamples) return false;
    if (fleet.xenocrystal > kMaximumXenocrystal - planet.xenocrystal.surface) return false;
    if (!fleet_at_planet(state, fleet, planet)) return false;
    if (hostile_station_blocks_landing(state, fleet, planet)) return false;
    if(!native && surface_sheltered(planet) && !surface_shelter_accepts(planet,fleet.colonists))return false;
    if (native && (planet.population || planet.habitat.population || planet.nativeOrbit.station
        || planet.nativeOrbit.population || planet.engineering.kind != PlanetaryEngineeringKind::None
        || find_orbital_station_at_planet(state, planet.id) || orbital_base_at(state, planet.id)
        || fleet.colonists > native_orbital_capacity(OrbitalStationHullType::OrbitalDock)
        || !state.nextOrbitalStationId || state.nextOrbitalStationId == std::numeric_limits<OrbitalStationId>::max()
        || find_orbital_station(state, state.nextOrbitalStationId))) return false;

    const auto stacks = fleet_ship_stacks(fleet);
    const auto colonizer = std::find_if(stacks.begin(), stacks.end(),
        [&](const FleetShipStack& stack) {
            const auto* design = find_ship_design(state, stack.design);
            return design && (native ? ship_design_can_found_native_orbit(*design)
                && ship_design_valid(*design) && ship_design_available_to_player(state, fleet.owner, *design)
                : std::any_of(design->components.begin(), design->components.end(), [](auto component) {
                    return component != ShipComponentType::OrbitalConstructionModule
                        && component_spec(component).enablesColonization;
                }));
        });
    if (colonizer == stacks.end()) return false;
    const auto colonizerDesign = colonizer->design;
    const auto salvage = fleet_colonization_salvage(state, fleet);

    planet.owner = fleet.owner;
    planet.radar = PlanetaryRadarLevel::None;
    planet.homeworld = false;
    if (native) {
        const auto id = state.nextOrbitalStationId++;
        state.orbitalStations.push_back({id, fleet.owner, planet.id, "Inhabited Orbital Dock",
            OrbitalStationHullType::OrbitalDock, {OrbitalStationModule::Shipyard, OrbitalStationModule::RefuelingDepot},
            native_orbital_founding_loadout().components});
        planet.population = 0; planet.industry = 0; planet.mines = 0;
        planet.advancedFactories = 0; planet.advancedMines = 0;
        planet.habitat = {};
        planet.nativeOrbit = {id, fleet.colonists};
        planet.radar = PlanetaryRadarLevel::Full;
        const auto supplies = native_orbital_founding_kit().supplies;
        planet.minerals.ironium += supplies.ironium;
        planet.minerals.boranium += supplies.boranium;
        planet.minerals.germanium += supplies.germanium;
    } else planet.population = fleet.colonists;
    planet.minerals.ironium += fleet.minerals.ironium + salvage.ironium;
    planet.minerals.boranium += fleet.minerals.boranium + salvage.boranium;
    planet.minerals.germanium += fleet.minerals.germanium + salvage.germanium;
    (void)unload_science_samples(state, planet, fleet, state.turn + 1);
    (void)move_xenocrystals(fleet.xenocrystal, planet.xenocrystal.surface, fleet.xenocrystal);
    // Ordinary settlers inherit surviving surface installations. Native
    // deployment supplies its paid orbital assets; physical war damage remains.
    planet.productionQueue.clear();
    // Ordinary founding supplies no radar. Native founding has its prepaid
    // receiver; neither kind silently selects an autonomous build programme.
    if (colonyPlan) planet.productionQueue = colonyPlan->items;
    planet.productionWaitingForMinerals = false;
    planet.productionWaitingForShipyard = false;
    const auto* foundedStar=find_star(state,planet.star);
    if(foundedStar) queue_survey_report(state,fleet.owner,planet.star,0,foundedStar->position,
        state.turn+1,SurveyLevel::GeologicalSurvey);
    const auto* star = find_star(state, planet.star);
    if (star) {
        queue_player_report(
            state,
            fleet.owner,
            PlayerReportKind::ColonyFounded,
            star->position,
            state.turn + 1,
            planet.star,
            planet.id,
            fleet.id,
            colonizerDesign);
        if (native && fleet.telemetry.observedTurn) {
            const auto* empire = find_player(state, fleet.owner);
            const auto due = empire->pendingPlayerReports.back().deliveryTurn;
            if (due > state.turn + 1) {
                auto contact = fleet;
                contact.pendingCommands.clear();
                state.pendingFleetLossContacts.push_back({std::move(contact), due});
            }
        }

        auto& artifacts = planet.precursorArtifacts;
        if (!native && artifacts.present && !artifacts.claimed) {
            artifacts.claimed = true;
            artifacts.discoveredBy = fleet.owner;
            const auto* player = find_player(state, fleet.owner);
            const auto field = player ? player->technology.focus : ResearchField::Electronics;
            apply_precursor_research(
                state,
                fleet.owner,
                planet,
                star->position,
                artifacts.researchPoints,
                field);
        }
    }

    // Successful colonization dismantles the entire fleet. Cargo minerals are
    // deposited in full above; fuel and construction resources are otherwise
    // lost. The caller removes the now-consumed FleetId atomically.
    return true;
}

std::optional<FleetArrivalAction> active_arrival_action(FleetArrivalAction action)
{
    return action.kind == FleetArrivalActionKind::None
        ? std::optional<FleetArrivalAction>{}
        : std::optional<FleetArrivalAction>{action};
}

bool execute_arrival_action(GameState& state, Fleet& fleet,
    std::vector<ColonyFreightDelivery>& freight, OrbitalDepotRefueling& depotFuel)
{
    if (!fleet.arrivalAction) return false;

    const auto action = *fleet.arrivalAction;
    fleet.arrivalAction.reset();
    if (action.kind == FleetArrivalActionKind::None) return false;
    if (const auto task = arrival_work_task(action.kind); task && *task != FleetTask::RemoteMining) {
        if (fleet_task_equipment_available(state, fleet, *task)) {
            fleet.task = *task; fleet.recoveryTarget=*task==FleetTask::RecoverSample?action.recoveryTarget:0;
        }
        return false;
    }
    // Keep a blocked colonization programme visible and retryable instead
    // of erasing its last waypoint and silently discarding the order.
    if (action.kind == FleetArrivalActionKind::Colonize) {
        const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& candidate) {
            return candidate.owner == 0 && fleet_at_planet(state, fleet, candidate);
        });
        if (planet == state.planets.end() || !establish_colony(state, fleet, *planet, action.colonyPlan)) {
            fleet.arrivalAction = action;
            fleet.destination = fleet.position;
            return false;
        }
        return true;
    }

    switch (action.kind) {
    case FleetArrivalActionKind::EnterWormhole:
        return false; // Handled before ordinary arrival actions.
    case FleetArrivalActionKind::LayMinefields:
    case FleetArrivalActionKind::SweepMinefields:
    case FleetArrivalActionKind::BombardColony:
    case FleetArrivalActionKind::FieldResearch:
    case FleetArrivalActionKind::RecoverWreckage:
    case FleetArrivalActionKind::RecoverSample:
    case FleetArrivalActionKind::DeployOutpost:
        return false; // Persistent work handled before this switch.
    case FleetArrivalActionKind::None:
    case FleetArrivalActionKind::ScrapFleet:
    case FleetArrivalActionKind::BroadcastDecoy:
        return false;
    case FleetArrivalActionKind::ScanOnce:
        if (fleet_has_scanner(state, fleet)) {
            fleet.waypointScanTurn = state.turn + 1;
            record_scan_transmission(state, fleet, fleet.waypointScanTurn);
            scan_fleet_fittings(state, fleet, fleet.waypointScanTurn);
        }
        return false;
    case FleetArrivalActionKind::LoadMinerals:
    case FleetArrivalActionKind::LoadAllAvailable: {
        const auto waitForMinimum = [&] {
            if(action.kind==FleetArrivalActionKind::LoadMinerals && action.mineralMinimum) {
                const auto aboard=action.cargo==FleetCargoKind::Ironium?fleet.minerals.ironium:
                    action.cargo==FleetCargoKind::Boranium?fleet.minerals.boranium:fleet.minerals.germanium;
                if(aboard+1e-6<action.mineralMinimum){fleet.arrivalAction=action;fleet.destination=fleet.position;}
            }
        };
        const auto capacity = fleet_cargo_capacity(state, fleet);
        const auto freeSpace = std::max(0.0, capacity - fleet_cargo_used(state, fleet));
        if (action.cargo == FleetCargoKind::Colonists || action.cargo==FleetCargoKind::OrbitalColonists) {
            auto* colony = friendly_colony_at_fleet(state, fleet);
            if (!colony) return false;
            const bool orbital=action.cargo==FleetCargoKind::OrbitalColonists;
            if (native_orbital_race(state, fleet.owner)) {
                if (!orbital || !native_orbital_station(state, *colony)) return false;
                auto& population = colony->nativeOrbit.population;
                if (population <= action.reservePopulation) return false;
                const auto load = std::min(population-action.reservePopulation,
                    static_cast<std::uint64_t>(std::floor(freeSpace*kColonistsPerCargoUnit+0.000001)));
                population -= load; fleet.colonists += load;
                return false;
            }
            if(orbital && !habitat_completed(*colony)) return false;
            auto& population=orbital?colony->habitat.population:colony->population;
            const auto reserve=(orbital || surface_sheltered(*colony))?action.reservePopulation:std::max<std::uint64_t>(1,action.reservePopulation);
            if(population<=reserve) return false;
            const auto available=population-reserve;
            const auto capacityColonists = static_cast<std::uint64_t>(
                std::floor(freeSpace * kColonistsPerCargoUnit + 0.000001));
            const auto load = std::min(available, capacityColonists);
            population -= load;
            fleet.colonists += load;
            return false;
        }

        auto surface = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& planet) {
            return (planet.owner == 0 || planet.owner == fleet.owner) && fleet_at_planet(state, fleet, planet);
        });
        if (surface == state.planets.end()) { waitForMinimum(); return false; }
        if (action.cargo == FleetCargoKind::Xenocrystal) {
            const auto known = known_xenocrystal(state, fleet.owner, surface->id);
            if (!known) return false;
            const auto load = std::min({surface->xenocrystal.surface, kMaximumXenocrystal - fleet.xenocrystal,
                std::uint32_t(std::min(double(kMaximumXenocrystal), std::floor(freeSpace + 1e-6)))});
            (void)move_xenocrystals(surface->xenocrystal.surface, fleet.xenocrystal, load);
            if (load) queue_player_report(state, fleet.owner, PlayerReportKind::XenocrystalAcquired, fleet.position,
                state.turn + 1, surface->star, surface->id, fleet.id, 0, ProductionKind::Research, load);
            return false;
        }
        double* source{};
        double* destination{};
        switch (action.cargo) {
        case FleetCargoKind::OrbitalColonists: break;
        case FleetCargoKind::Colonists: break;
        case FleetCargoKind::Ironium: source = &surface->minerals.ironium; destination = &fleet.minerals.ironium; break;
        case FleetCargoKind::Boranium: source = &surface->minerals.boranium; destination = &fleet.minerals.boranium; break;
        case FleetCargoKind::Germanium: source = &surface->minerals.germanium; destination = &fleet.minerals.germanium; break;
        case FleetCargoKind::All: break;
        case FleetCargoKind::Xenocrystal: break;
        }
        if (!source || !destination) return false;
        const auto reserve=action.kind==FleetArrivalActionKind::LoadMinerals?double(action.mineralReserve):0.0;
        const auto load = std::min(std::max(0.0,*source-reserve), freeSpace);
        *source -= load;
        *destination += load;
        if(action.kind==FleetArrivalActionKind::LoadMinerals && *destination+1e-6<action.mineralMinimum)waitForMinimum();
        return false;
    }
    case FleetArrivalActionKind::UnloadTransportStop:
    case FleetArrivalActionKind::UnloadTransportLine:
    case FleetArrivalActionKind::UnloadAll: {
        const bool visit=action.kind==FleetArrivalActionKind::UnloadTransportStop;
        const bool attributed=visit || action.kind==FleetArrivalActionKind::UnloadTransportLine;
        // The exact installation identity is frozen aboard. Never fall back to
        // another depot or the surface if the intended receiver is unavailable.
        if(attributed && action.transportDestinationFleet) {
            auto receiver=std::find_if(state.fleets.begin(),state.fleets.end(),[&](const Fleet& f){
                return f.id==action.transportDestinationFleet && f.id!=fleet.id && f.owner==fleet.owner
                    && f.outpost!=OutpostKind::None && f.outpost!=OutpostKind::CargoCache
                    && f.damagePercent<100 && same_position(f.position,fleet.position);
            });
            double* aboard=action.cargo==FleetCargoKind::Ironium?&fleet.minerals.ironium:
                action.cargo==FleetCargoKind::Boranium?&fleet.minerals.boranium:&fleet.minerals.germanium;
            if(receiver!=state.fleets.end()) {
                auto& stock=action.cargo==FleetCargoKind::Ironium?receiver->minerals.ironium:
                    action.cargo==FleetCargoKind::Boranium?receiver->minerals.boranium:receiver->minerals.germanium;
                const auto free=std::max(0.0,fleet_cargo_capacity(state,*receiver)-fleet_cargo_used(state,*receiver));
                const auto amount=std::min({*aboard,free,action.destinationTarget?
                    std::max(0.0,double(action.destinationTarget)-stock):*aboard});
                if(amount>0) {
                    *aboard-=amount;stock+=amount;
                    MineralCargo delivered;
                    (action.cargo==FleetCargoKind::Ironium?delivered.ironium:
                        action.cargo==FleetCargoKind::Boranium?delivered.boranium:delivered.germanium)=amount;
                    queue_player_report(state,fleet.owner,PlayerReportKind::TransportLineDelivery,fleet.position,
                        state.turn+1,0,0,fleet.id,0,ProductionKind::ColonyShip,0,ResearchField::Electronics,0,delivered);
                    for(auto& player:state.players)if(player.id==fleet.owner) {
                        auto& report=player.pendingPlayerReports.back();report.transportLine=action.transportLine;
                        report.transportRevision=action.transportRevision;report.transportDestinationFleet=receiver->id;
                    }
                }
            }
            if(*aboard>0 && (!visit || receiver==state.fleets.end())){fleet.arrivalAction=action;fleet.destination=fleet.position;}
            return false;
        }
        const bool targeted=attributed && action.destinationTarget;
        const auto waitForDemand=[&] {
            const auto amount=action.cargo==FleetCargoKind::Ironium?fleet.minerals.ironium:
                action.cargo==FleetCargoKind::Boranium?fleet.minerals.boranium:fleet.minerals.germanium;
            if(targeted && !visit && amount>0){fleet.arrivalAction=action;fleet.destination=fleet.position;}
        };
        const bool native = native_orbital_race(state, fleet.owner);
        if (native && (action.cargo==FleetCargoKind::Colonists || action.cargo==FleetCargoKind::All
            || action.cargo==FleetCargoKind::OrbitalColonists)) {
            auto* colony = friendly_colony_at_fleet(state, fleet);
            if (colony && !hostile_station_blocks_landing(state, fleet, *colony)) {
                const auto amount = unload_native_orbital_colonists(state, *colony, fleet);
                record_freight_delivery(freight, *colony, {}, amount);
            }
            // All still processes legal minerals, independently of housing.
            if (action.cargo!=FleetCargoKind::All) return false;
        }
        if(!native && action.cargo==FleetCargoKind::OrbitalColonists) {
            auto* colony=friendly_colony_at_fleet(state,fleet);
            if(!colony || !habitat_completed(*colony) || hostile_station_blocks_landing(state,fleet,*colony)) return false;
            const auto unload=std::min(fleet.colonists,kOrbitalPopulationCapacity-colony->habitat.population);
            colony->habitat.population+=unload; fleet.colonists-=unload;
            record_freight_delivery(freight,*colony,{},unload); return false;
        }
        if (!native && (action.cargo == FleetCargoKind::Colonists || action.cargo == FleetCargoKind::All)) {
            auto* colony = friendly_colony_at_fleet(state, fleet);
            if (colony) {
                if (fleet.colonists > 0 && hostile_station_blocks_landing(state, fleet, *colony)) return false;
                const auto capacity=surface_sheltered(*colony)?colony->engineering.transformation.shelterCapacity:std::numeric_limits<std::uint64_t>::max();
                const auto unloaded=std::min(fleet.colonists,capacity-std::min(capacity,colony->population));
                record_freight_delivery(freight, *colony, {}, unloaded);
                colony->population += unloaded;
                fleet.colonists -= unloaded;
            } else {
                const auto enemy = std::find_if(
                    state.planets.begin(), state.planets.end(), [&](const Planet& planet) {
                        return planet.owner != 0 && planet.owner != fleet.owner
                            && fleet_at_planet(state, fleet, planet);
                    });
                if (enemy != state.planets.end() && fleet.colonists > 0) {
                    (void)invade_colony(state, fleet, *enemy, fleet.colonists);
                } else if (action.cargo == FleetCargoKind::Colonists) {
                    return false;
                }
            }
        }
        auto surface = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& planet) {
            return (planet.owner == 0 || planet.owner == fleet.owner) && fleet_at_planet(state, fleet, planet);
        });
        if(visit && (surface==state.planets.end() || surface->owner!=fleet.owner || surface->id!=action.transportDestination)) {
            const auto aboard=action.cargo==FleetCargoKind::Ironium?fleet.minerals.ironium:
                action.cargo==FleetCargoKind::Boranium?fleet.minerals.boranium:fleet.minerals.germanium;
            if(aboard>0){fleet.arrivalAction=action;fleet.destination=fleet.position;}return false;
        }
        if (surface == state.planets.end()) {waitForDemand();return false;}
        if (native && action.cargo==FleetCargoKind::All && hostile_station_blocks_landing(state,fleet,*surface)) return false;
        if(targeted && (surface->owner!=fleet.owner || surface->id!=action.transportDestination)) {
            waitForDemand();return false;
        }
        MineralCargo delivered;
        const auto unloadMineral=[&](double& aboard,double& stock,double& manifest) {
            manifest=targeted?std::min(aboard,std::max(0.0,double(action.destinationTarget)-stock)):aboard;
            stock+=manifest;aboard-=manifest;
        };
        switch (action.cargo) {
        case FleetCargoKind::OrbitalColonists: break;
        case FleetCargoKind::Colonists: break;
        case FleetCargoKind::Ironium:
            unloadMineral(fleet.minerals.ironium,surface->minerals.ironium,delivered.ironium);
            break;
        case FleetCargoKind::Boranium:
            unloadMineral(fleet.minerals.boranium,surface->minerals.boranium,delivered.boranium);
            break;
        case FleetCargoKind::Germanium:
            unloadMineral(fleet.minerals.germanium,surface->minerals.germanium,delivered.germanium);
            break;
        case FleetCargoKind::All:
            delivered = fleet.minerals;
            surface->minerals.ironium += fleet.minerals.ironium;
            surface->minerals.boranium += fleet.minerals.boranium;
            surface->minerals.germanium += fleet.minerals.germanium;
            fleet.minerals = {};
            if (surface->owner == fleet.owner) {
                (void)unload_science_samples(state, *surface, fleet, state.turn + 1);
            }
            break;
        case FleetCargoKind::Xenocrystal:
            break;
        }
        if (action.cargo == FleetCargoKind::Xenocrystal || action.cargo == FleetCargoKind::All) {
            const auto amount = std::min(fleet.xenocrystal, kMaximumXenocrystal - surface->xenocrystal.surface);
            (void)move_xenocrystals(fleet.xenocrystal, surface->xenocrystal.surface, amount);
            if (amount) queue_player_report(state, fleet.owner, PlayerReportKind::XenocrystalAcquired, fleet.position,
                state.turn + 1, surface->star, surface->id, fleet.id, 0, ProductionKind::Research, amount);
        }
        if (surface->owner == fleet.owner) {
            record_freight_delivery(freight, *surface, delivered);
            if(attributed && transport_unload_valid(action)
                && surface->id==action.transportDestination && mineral_cargo_mass(delivered)>0) {
                queue_player_report(state,fleet.owner,PlayerReportKind::TransportLineDelivery,fleet.position,
                    state.turn+1,surface->star,surface->id,fleet.id,0,ProductionKind::ColonyShip,0,
                    ResearchField::Electronics,0,delivered);
                for(auto& p:state.players)if(p.id==fleet.owner) {
                    auto& report=p.pendingPlayerReports.back();
                    report.transportLine=action.transportLine;report.transportRevision=action.transportRevision;
                }
            }
        }
        waitForDemand();return false;
    }
    case FleetArrivalActionKind::Refuel: {
        const auto* colony = friendly_colony_at_fleet(state, fleet);
        if (!colony || !depotFuel.refuel(state, colony->id, fleet))
            refuel_from_outpost(state, fleet);
        return false;
    }
    case FleetArrivalActionKind::Colonize: {
        return false; // Handled before this switch, including blocked orders.
    }
    case FleetArrivalActionKind::RemoteMining: {
        if (!fleet_can_remote_mine(state, fleet)) return false;
        const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& candidate) {
            return remote_mining_site_available(state, fleet.owner, candidate) && fleet_at_planet(state, fleet, candidate);
        });
        if (planet == state.planets.end()) return false;
        fleet.task = FleetTask::RemoteMining;
        return false;
    }
    case FleetArrivalActionKind::MergeWithFleet:
        // Moving-target rendezvous resolves this action after both fleets have
        // completed their deterministic movement for the turn.
        return false;
    case FleetArrivalActionKind::SupplyOutpost:
        supply_outpost(state, fleet, action.reserveFuel);
        return false;
    }
    return false;
}

void activate_next_waypoint(GameState& state, Fleet& fleet)
{
    while (!fleet.destination && !fleet.waypointQueue.empty()) {
        const auto waypoint = fleet.waypointQueue.front();
        fleet.waypointQueue.erase(fleet.waypointQueue.begin());

        if (!fleet_warp_valid(state, fleet, waypoint.warp)) {
            fleet.waypointQueue.clear();
            fleet.arrivalAction.reset();
            fleet.repeatOrders = false;
            fleet.routeTemplate.clear();
            fleet.targetFleet = 0;
            return;
        }

        fleet.warp = waypoint.warp;
        fleet.arrivalAction = active_arrival_action(waypoint.arrivalAction);
        fleet.targetFleet = waypoint.targetFleet;

        if (waypoint.targetFleet != 0) {
            const auto target = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
                return candidate.id == waypoint.targetFleet && candidate.owner == fleet.owner;
            });
            fleet.destination = target != state.fleets.end() ? target->position : waypoint.destination;
            return;
        }

        if (!same_position(fleet.position, waypoint.destination)) {
            fleet.destination = waypoint.destination;
            return;
        }

        if (fleet.arrivalAction) {
            fleet.destination = waypoint.destination;
            return;
        }
    }
}

void generate_fleet_fuel(GameState& state, bool deployed)
{
    const auto refitting = fleets_under_refit(state);
    for (auto& fleet : state.fleets) {
        if ((fleet.outpost != OutpostKind::None) != deployed) continue;
        if (refitting.contains(fleet.id)) continue;
        const auto capacity = fleet_fuel_capacity(state, fleet);
        if (capacity <= 0.0) {
            fleet.fuel = 0.0;
            continue;
        }
        fleet.fuel = std::min(capacity, fuel_after_change(fleet.fuel, fleet_fuel_generation(state, fleet)));
    }
}

void refuel_fleets_at_orbital_services(GameState& state, OrbitalDepotRefueling& depotFuel)
{
    const auto refitting = fleets_under_refit(state);
    std::vector<Fleet*> fleets;
    fleets.reserve(state.fleets.size());
    for (auto& fleet : state.fleets) {
        // Preserve fuel already aboard while a refit can proceed. Filling the
        // old tanks could invalidate an accepted reduction in tank capacity.
        if (!refitting.contains(fleet.id)) fleets.push_back(&fleet);
    }
    std::sort(fleets.begin(), fleets.end(), [](const auto* a, const auto* b) { return a->id < b->id; });
    for (auto* fleet : fleets)
        if (const auto* colony = friendly_colony_at_fleet(state, *fleet))
            depotFuel.refuel(state, colony->id, *fleet);
}

double fleet_field_repair_rate(const GameState& state, const Fleet& fleet)
{
    const auto shipCount = fleet_ship_count(fleet);
    if (shipCount == 0) return 0.0;
    double total = 0.0;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state, stack.design);
        if (!design) continue;
        double perShip = 0.0;
        for (const auto component : design->components) {
            // A second bay on the same hull does not double its capacity.
            perShip = std::max(perShip, component_spec(component).fieldRepairPerTurn);
        }
        total += perShip * stack.count;
    }
    return total / shipCount;
}

void queue_fleet_movement_report(
    GameState& state, const Fleet& fleet, PlayerReportKind kind, std::uint64_t observationTurn);

void repair_fleet_damage(GameState& state, const GameState& previous)
{
    constexpr double shipyardRepairPerTurn = 20.0;
    for (auto& fleet : state.fleets) {
        if (fleet.damagePercent <= 0.0) continue;
        const auto* colony = friendly_colony_at_fleet(state, fleet);
        const bool atShipyard = colony && colony_has_orbital_service(
            state, colony->id, fleet.owner, OrbitalStationModule::Shipyard);
        double hullBonus = 0.0;
        const auto before = std::find_if(previous.fleets.begin(), previous.fleets.end(),
            [&](const auto& candidate) { return candidate.id == fleet.id; });
        if (before != previous.fleets.end() && same_position(before->position, fleet.position)
            && !fleet.destination && fleet.targetFleet == 0)
            for (const auto& stack : fleet_ship_stacks(fleet))
                if (const auto* design = find_ship_design(state, stack.design))
                    hullBonus = std::max(hullBonus, hull_spec(design->hull).fleetRepairBonus);
        const auto repair = (atShipyard ? shipyardRepairPerTurn : fleet_field_repair_rate(state, fleet)) + hullBonus;
        const bool immobilized = fleet.damagePercent >= 100.0;
        fleet.damagePercent = std::max(0.0, fleet.damagePercent - repair);
        if (immobilized && fleet.damagePercent < 100.0)
            queue_fleet_movement_report(
                state, fleet, PlayerReportKind::FleetMobilityRestored, state.turn + 1);
    }
}

bool fleet_ready_for_reorganization(const Fleet& fleet)
{
    if (fleet.outpost != OutpostKind::None) return false;
    return !fleet.destination
        && fleet.targetFleet == 0
        && fleet.waypointQueue.empty()
        && fleet.pendingCommands.empty()
        && fleet.task == FleetTask::None
        && !fleet.repeatOrders
        && fleet.routeTemplate.empty();
}

void refresh_merged_fleet_manifest(Fleet& fleet)
{
    // A merge keeps the destination FleetId so its route and every reference
    // to it remain valid. Give the result an unambiguous fleet name and update
    // the last confirmed manifest immediately: otherwise a delayed telemetry
    // snapshot can make the absorbed ships appear to have vanished.
    fleet.name = "Fleet #" + std::to_string(fleet.id);
    fleet.telemetry.ships = fleet.ships;
    fleet.telemetry.fuel = fleet.fuel;
    fleet.telemetry.damagePercent = fleet.damagePercent;
    fleet.telemetry.colonists = fleet.colonists;
    fleet.telemetry.minerals = fleet.minerals;
    fleet.telemetryInTransit.clear();
}

bool merge_fleet_special_cargo(GameState& state, Fleet& destination, const Fleet& source)
{
    if (source.xenocrystal > kMaximumXenocrystal - destination.xenocrystal) return false;
    if (destination.scienceSamples.size() + source.scienceSamples.size() > kMaximumScienceSamples) return false;
    auto knownSamples = confirmed_fleet_telemetry(state, destination).scienceSamples;
    for (const auto& sample : confirmed_fleet_telemetry(state, source).scienceSamples)
        if (std::none_of(knownSamples.begin(), knownSamples.end(), [&](const auto& s) { return s.source == sample.source; }))
            knownSamples.push_back(sample);
    // Historical inventories may together exceed the per-manifest bound.
    // Keep the destination's dated evidence until the combined report arrives.
    if (knownSamples.size() <= kMaximumScienceSamples) destination.telemetry.scienceSamples = std::move(knownSamples);
    const auto knownCrystals = std::uint64_t(confirmed_fleet_telemetry(state, destination).xenocrystal)
        + confirmed_fleet_telemetry(state, source).xenocrystal;
    if (knownCrystals <= kMaximumXenocrystal) destination.telemetry.xenocrystal = std::uint32_t(knownCrystals);
    destination.xenocrystal += source.xenocrystal;
    destination.scienceSamples.insert(destination.scienceSamples.end(), source.scienceSamples.begin(), source.scienceSamples.end());
    visit_fleet_report_outbox(state, [&](PlayerId owner, auto& report) {
        if (owner == destination.owner && report.transmissionFleet == source.id) report.transmissionFleet = destination.id;
    });
    return true;
}

bool merge_fleets(GameState& state, PlayerId player, const MergeFleetsOrder& order)
{
    if (order.destination == order.source) return false;
    const auto destination = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& fleet) {
        return fleet.id == order.destination && fleet.owner == player;
    });
    const auto source = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& fleet) {
        return fleet.id == order.source && fleet.owner == player;
    });
    if (destination == state.fleets.end() || source == state.fleets.end()
        || !same_position(destination->position, source->position)
        || !fleet_ready_for_reorganization(*destination)
        || !fleet_ready_for_reorganization(*source)) return false;
    if (!merge_fleet_special_cargo(state, *destination, *source)) return false;

    combine_probe_knowledge(*destination, *source);
    destination->lastMovedTurn = std::max(destination->lastMovedTurn, source->lastMovedTurn);
    destination->lastServiceTurn = std::max(destination->lastServiceTurn, source->lastServiceTurn);
    const auto sourceId = source->id;
    const auto destinationShips = fleet_dry_mass(state, *destination);
    const auto sourceShipCount = fleet_dry_mass(state, *source);
    auto sourceShips = fleet_ship_stacks(*source);
    sync_fleet_presentation(state, *destination);
    destination->ships.insert(destination->ships.end(), sourceShips.begin(), sourceShips.end());
    destination->fuel = fuel_after_change(destination->fuel, source->fuel);
    destination->colonists += source->colonists;
    destination->minerals.ironium += source->minerals.ironium;
    destination->minerals.boranium += source->minerals.boranium;
    destination->minerals.germanium += source->minerals.germanium;
    if (destinationShips + sourceShipCount > 0) {
        destination->damagePercent =
            (destination->damagePercent * destinationShips
                + source->damagePercent * sourceShipCount)
            / (destinationShips + sourceShipCount);
    }
    sync_fleet_presentation(state, *destination);
    destination->warp = std::min(destination->warp, fleet_max_warp(state, *destination));
    destination->fuel = std::min(destination->fuel, fleet_fuel_capacity(state, *destination));
    refresh_merged_fleet_manifest(*destination);
    std::erase_if(state.fleets, [&](const Fleet& fleet) { return fleet.id == sourceId; });
    return true;
}

double stack_capacity(
    const GameState& state,
    const std::vector<FleetShipStack>& stacks,
    double (*capacity)(const ShipDesign&))
{
    double total = 0.0;
    for (const auto& stack : stacks) {
        if (const auto* design = find_ship_design(state, stack.design)) {
            total += capacity(*design) * stack.count;
        }
    }
    return total;
}

bool split_fleet(GameState& state, PlayerId player, const SplitFleetOrder& order)
{
    const auto source = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& fleet) {
        return fleet.id == order.source && fleet.owner == player;
    });
    if (source == state.fleets.end() || !fleet_ready_for_reorganization(*source)) return false;

    if (order.ships.empty()) return false;
    Fleet requested;
    requested.design = source->design;
    requested.ships = order.ships;
    normalize_fleet_composition(requested);
    if (requested.ships.empty()) return false;

    // Build both results off-state: an impossible allocation must leave the
    // original fleet and nextFleetId untouched.
    Fleet remaining = *source;
    sync_fleet_presentation(state, remaining);
    std::uint32_t movedCount = 0;
    for (const auto& moved : requested.ships) {
        const auto available = fleet_ship_count(remaining, moved.design);
        if (available < moved.count) return false;
        movedCount += moved.count;
    }
    if (movedCount == 0 || movedCount >= fleet_ship_count(remaining)) return false;

    const auto totalFuelCapacity = fleet_fuel_capacity(state, remaining);
    const auto movedFuelCapacity = stack_capacity(state, requested.ships, ship_design_fuel_capacity);
    const auto totalCargoCapacity = fleet_cargo_capacity(state, remaining);
    const auto movedCargoCapacity = stack_capacity(state, requested.ships, ship_design_cargo_capacity);
    const auto fuelShare = totalFuelCapacity > 0.0 ? movedFuelCapacity / totalFuelCapacity : 0.0;
    // Specimens are indivisible. Keep as many as fit in the surviving source
    // hold, then move whole specimens; share ordinary cargo across the free holds.
    const auto keptSamples = std::min(remaining.scienceSamples.size(), std::size_t(std::max(0.0,
        std::floor((totalCargoCapacity - movedCargoCapacity + 1e-6) / kScienceSampleMass))));
    const auto movedSamples = remaining.scienceSamples.size() - keptSamples;
    if (movedSamples * kScienceSampleMass > movedCargoCapacity + 1e-6) return false;
    const auto ordinaryCapacity = totalCargoCapacity - science_sample_mass(remaining.scienceSamples);
    const auto cargoShare = ordinaryCapacity > 1e-6
        ? std::clamp((movedCargoCapacity - movedSamples * kScienceSampleMass) / ordinaryCapacity, 0.0, 1.0) : 0.0;

    auto remainingCapacity = totalCargoCapacity - movedCargoCapacity - keptSamples * kScienceSampleMass;
    auto detachedCapacity = movedCargoCapacity - movedSamples * kScienceSampleMass;
    const auto maxRemainingCrystals = std::uint32_t(std::min(double(remaining.xenocrystal), std::floor(remainingCapacity + 1e-6)));
    const auto maxDetachedCrystals = std::uint32_t(std::min(double(remaining.xenocrystal), std::floor(detachedCapacity + 1e-6)));
    const auto minimumCrystals = remaining.xenocrystal - maxRemainingCrystals;
    if (minimumCrystals > maxDetachedCrystals) return false;
    const auto movedCrystals = std::clamp(std::uint32_t(std::floor(remaining.xenocrystal * cargoShare)), minimumCrystals, maxDetachedCrystals);
    remainingCapacity -= remaining.xenocrystal - movedCrystals; detachedCapacity -= movedCrystals;
    const auto maxRemainingPopulation = std::uint64_t(std::floor((remainingCapacity + 1e-6) * kColonistsPerCargoUnit));
    const auto maxDetachedPopulation = std::uint64_t(std::floor((detachedCapacity + 1e-6) * kColonistsPerCargoUnit));
    const auto minimumMoved = remaining.colonists > maxRemainingPopulation ? remaining.colonists - maxRemainingPopulation : 0;
    const auto maximumMoved = std::min(remaining.colonists, maxDetachedPopulation);
    if (minimumMoved > maximumMoved) return false;

    Fleet detached = remaining;
    detached.xenocrystal = movedCrystals; remaining.xenocrystal -= movedCrystals;
    detached.scienceSamples.assign(remaining.scienceSamples.begin() + keptSamples, remaining.scienceSamples.end());
    remaining.scienceSamples.resize(keptSamples);
    detached.id = state.nextFleetId;
    detached.name = remaining.name + " Detachment " + std::to_string(detached.id);
    detached.ships = requested.ships;
    sync_fleet_presentation(state, detached);
    detached.destination.reset();
    detached.targetFleet = 0;
    detached.arrivalAction.reset();
    detached.waypointQueue.clear();
    detached.pendingCommands.clear();
    detached.mobileGate.reset();
    detached.battlePlansInTransit.clear();
    detached.appliedBattlePlanSequence = 0;
    detached.processedProgramSequence = 0;
    detached.visitor = {}; remaining.visitor = {};
    pause_probe(detached);
    pause_probe(remaining);
    detached.mobileBase.clients.clear();
    detached.telemetry = {};
    detached.telemetryInTransit.clear();
    detached.fuelStalled = false;
    detached.task = FleetTask::None;
    detached.repeatOrders = false;
    detached.routeTemplate.clear();
    detached.fuel = remaining.fuel * fuelShare;
    detached.colonists = std::clamp(std::uint64_t(std::floor(remaining.colonists * cargoShare)), minimumMoved, maximumMoved);
    remaining.colonists -= detached.colonists;
    // Integer population goes first. Share divisible cargo over the actual
    // free space left on each side, including when there are no minerals.
    const auto remainingFree = std::max(0.0, remainingCapacity - colonist_cargo_mass(remaining.colonists));
    const auto detachedFree = std::max(0.0, detachedCapacity - colonist_cargo_mass(detached.colonists));
    const auto mineralShare = remainingFree + detachedFree > 1e-6 ? detachedFree / (remainingFree + detachedFree) : 0.0;
    detached.minerals.ironium = remaining.minerals.ironium * mineralShare;
    detached.minerals.boranium = remaining.minerals.boranium * mineralShare;
    detached.minerals.germanium = remaining.minerals.germanium * mineralShare;

    remaining.fuel = fuel_after_change(remaining.fuel, -detached.fuel);
    remaining.minerals.ironium -= detached.minerals.ironium;
    remaining.minerals.boranium -= detached.minerals.boranium;
    remaining.minerals.germanium -= detached.minerals.germanium;
    for (const auto& moved : requested.ships) {
        const auto stack = std::find_if(remaining.ships.begin(), remaining.ships.end(), [&](const FleetShipStack& candidate) {
            return candidate.design == moved.design;
        });
        stack->count -= moved.count;
    }
    sync_fleet_presentation(state, remaining);
    remaining.warp = std::min(remaining.warp, fleet_max_warp(state, remaining));
    if (fleet_cargo_used(state, remaining) > fleet_cargo_capacity(state, remaining) + 1e-6
        || fleet_cargo_used(state, detached) > fleet_cargo_capacity(state, detached) + 1e-6) return false;
    // Name both single-ship results, reserving names of the fleets that remain.
    std::set<std::string> names;
    for(const auto& fleet:state.fleets)
        if(fleet.owner==player && fleet.id!=remaining.id)names.insert(fleet.name);
    if(fleet_ship_count(remaining)!=1)names.insert(remaining.name);
    if(fleet_ship_count(detached)!=1)names.insert(detached.name);
    const auto nameSingle=[&](Fleet& fleet) {
        if(fleet_ship_count(fleet)!=1)return;
        const auto* design=find_ship_design(state,fleet.design);
        const auto type=design?design->name:std::string("Ship");
        for(std::uint64_t number=1;;++number) {
            const auto suffix=" #"+std::to_string(number);
            auto length=std::min(type.size(),std::size_t(80)-suffix.size());
            // Keep a complete UTF-8 prefix within the ordinary fleet-name limit.
            while(length<type.size() && length && (static_cast<unsigned char>(type[length])&0xc0)==0x80)--length;
            auto name=type.substr(0,length)+suffix;
            if(names.insert(name).second){fleet.name=std::move(name);return;}
        }
    };
    nameSingle(remaining);nameSingle(detached);
    remaining.telemetry = {};
    remaining.telemetryInTransit.clear();
    *source = std::move(remaining);
    ++state.nextFleetId;
    state.fleets.push_back(std::move(detached));
    return true;
}

void queue_fleet_movement_report(
    GameState& state,
    const Fleet& fleet,
    PlayerReportKind kind,
    std::uint64_t observationTurn)
{
    StarId starId = 0;
    PlanetId planetId = 0;
    for (const auto& star : state.stars) {
        if (!same_position(star.position, fleet.position)) continue;
        starId = star.id;
        if (const auto* planet = find_planet_at_star(state, star.id)) planetId = planet->id;
        break;
    }
    queue_player_report(
        state,
        fleet.owner,
        kind,
        fleet.position,
        observationTurn,
        starId,
        planetId,
        fleet.id,
        fleet.design);
}

bool finish_fleet_arrival(GameState& state, Fleet& fleet, std::vector<FleetId>& consumedFleets,
    std::vector<ColonyFreightDelivery>& freight, OrbitalDepotRefueling& depotFuel,
    detail::FlightSensorFields* flightFields = nullptr)
{
    if (flightFields) detail::record_fleet_sensor_fields(state, fleet, state.turn + 1, *flightFields);
    if(fleet.electronics.wakeOnArrival) fleet.electronics={};
    fleet.fuelStalled = false;
    fleet.targetFleet = 0;
    const auto actionKind = fleet.arrivalAction ? fleet.arrivalAction->kind : FleetArrivalActionKind::None;
    if (actionKind == FleetArrivalActionKind::ScrapFleet || actionKind == FleetArrivalActionKind::BroadcastDecoy) {
        const auto consumed = actionKind == FleetArrivalActionKind::BroadcastDecoy
            ? broadcast_decoy(state, fleet, state.turn + 1)
            : scrap_fleet(state, fleet, state.turn + 1);
        if (consumed) {
            consumedFleets.push_back(fleet.id);
            return true;
        }
        fleet.destination = fleet.position; // Hold the failed final step; Stop can cancel it.
        return false;
    }
    if (fleet.arrivalAction && fleet.arrivalAction->kind == FleetArrivalActionKind::EnterWormhole) {
        if (enter_wormhole(state, fleet, fleet.arrivalAction->wormholeEndpoint)) {
            consumedFleets.push_back(fleet.id);
            return true;
        }
        return false;
    }
    if (fleet.arrivalAction && fleet.arrivalAction->kind == FleetArrivalActionKind::TransitStargate) {
        const auto action = *fleet.arrivalAction;
        const auto* source = find_planet(state, action.gateSource);
        const auto* star = source ? find_star(state, source->star) : nullptr;
        // Arriving by flight and jumping require separate years. The route
        // remains at this step; no later cargo action or flight can run early.
        if (fleet.lastMovedTurn > state.turn) {
            if (star) fleet.destination = star->position;
            return false;
        }
        const auto damageBefore = fleet.damagePercent;
        const auto departure = fleet.position;
        const bool transferred = transfer_fleet_through_stargate(state, fleet.owner, fleet.id,
            action.gateSource, action.gateDestination, action.gateResonant, true, &depotFuel, action.gateAllowOverload);
        const bool lost = transferred && fleet.damagePercent >= 100;
        const auto damage = transferred ? fleet.damagePercent - damageBefore : 0.0;
        const auto* planet = find_planet(state, transferred && !lost ? action.gateDestination : action.gateSource);
        // Gate reports carry either the crystals spent or damage in negative tenths of a percent.
        const auto quantity = damage > 0 ? -static_cast<std::int32_t>(std::ceil(damage * 10))
            : transferred && action.gateResonant ? static_cast<std::int32_t>(kResonantGateCrystals) : 0;
        queue_player_report(state, fleet.owner, transferred && !lost ? PlayerReportKind::StargateTransit
                : PlayerReportKind::StargateTransitFailed, lost ? departure : fleet.position, state.turn + 1,
            planet ? planet->star : 0, planet ? planet->id : 0, fleet.id, 0, ProductionKind::ColonyShip,
            quantity, ResearchField::Electronics, 0,
            fleet.minerals, fleet.colonists);
        if (lost) {
            const auto delivery = find_player(state, fleet.owner)->pendingPlayerReports.back().deliveryTurn;
            if (delivery > state.turn + 1) {
                auto contact = fleet;
                contact.damagePercent = damageBefore;
                contact.pendingCommands.clear();
                state.pendingFleetLossContacts.push_back({std::move(contact), delivery});
            }
            consumedFleets.push_back(fleet.id);
            return true;
        }
        if (!transferred) {
            // Hold and retry on the next turn. A delayed stop/replacement uses
            // the same ordinary command path as any other route programme.
            fleet.destination = fleet.position;
            return false;
        }
        fleet.arrivalAction.reset();
    }
    if (execute_arrival_action(state, fleet, freight, depotFuel)) {
        queue_fleet_movement_report(state, fleet, PlayerReportKind::RouteCompleted, state.turn + 1);
        consumedFleets.push_back(fleet.id);
        return true;
    }

    // Policy loading or destination top-up holds this waypoint and retries next
    // year. Do not advance the programme or spam arrival briefings while waiting.
    if(fleet.arrivalAction && (fleet.arrivalAction->kind==FleetArrivalActionKind::LoadMinerals
        || fleet.arrivalAction->kind==FleetArrivalActionKind::UnloadTransportLine
        || fleet.arrivalAction->kind==FleetArrivalActionKind::UnloadTransportStop))return false;
    activate_next_waypoint(state, fleet);
    if (!fleet.destination && fleet.waypointQueue.empty() && fleet.repeatOrders) {
        fleet.waypointQueue = fleet.routeTemplate;
        activate_next_waypoint(state, fleet);
        if (!fleet.destination) {
            fleet.repeatOrders = false;
            fleet.routeTemplate.clear();
        }
    }
    queue_fleet_movement_report(
        state,
        fleet,
        fleet.destination ? PlayerReportKind::FleetArrived : PlayerReportKind::RouteCompleted,
        state.turn + 1);
    return false;
}

bool fleet_id_list_contains(const std::vector<FleetId>& values, FleetId id)
{
    return std::find(values.begin(), values.end(), id) != values.end();
}

Fleet* friendly_fleet(GameState& state, PlayerId owner, FleetId id)
{
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
        return candidate.id == id && candidate.owner == owner;
    });
    return fleet == state.fleets.end() ? nullptr : &*fleet;
}

Fleet* fleet_by_id(GameState& state, FleetId id)
{
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
        return candidate.id == id;
    });
    return fleet == state.fleets.end() ? nullptr : &*fleet;
}

void abandon_lost_fleet_target(GameState& state, Fleet& fleet)
{
    const auto lostTarget = fleet.targetFleet;
    fleet.destination.reset();
    fleet.targetFleet = 0;
    fleet.arrivalAction.reset();
    fleet.waypointQueue.clear();
    fleet.repeatOrders = false;
    fleet.routeTemplate.clear();
    fleet.fuelStalled = false;
    queue_player_report(
        state,
        fleet.owner,
        PlayerReportKind::FleetTargetLost,
        fleet.position,
        state.turn + 1,
        0,
        0,
        fleet.id,
        fleet.design,
        ProductionKind::ColonyShip,
        lostTarget);
}

bool merge_rendezvous_fleet(GameState& state, Fleet& source, Fleet& destination)
{
    if (source.outpost != OutpostKind::None || destination.outpost != OutpostKind::None) return false;
    const bool local=fleet_has_instant_link(state,destination);
    const bool sourceReported=!unreported_orbital_ship(state,source);
    const auto oldTelemetry=destination.telemetry;
    auto oldSource=fleet_player_view(state,source);
    oldSource.telemetryInTransit=source.telemetryInTransit;
    if (!merge_fleet_special_cargo(state, destination, source)) return false;
    combine_probe_knowledge(destination, source);
    // A gate-spent movement year and used service capacity survive the
    // pursuing FleetId just as they do an explicit merge order.
    destination.lastMovedTurn = std::max(destination.lastMovedTurn, source.lastMovedTurn);
    destination.lastServiceTurn = std::max(destination.lastServiceTurn, source.lastServiceTurn);
    if (!destination.flightSignature.warp) destination.flightSignature = source.flightSignature;
    const auto sourceId = source.id;
    const auto destinationShips = fleet_dry_mass(state, destination);
    const auto sourceShipCount = fleet_dry_mass(state, source);
    auto sourceShips = fleet_ship_stacks(source);
    sync_fleet_presentation(state, destination);
    destination.ships.insert(destination.ships.end(), sourceShips.begin(), sourceShips.end());
    destination.fuel = fuel_after_change(destination.fuel, source.fuel);
    destination.colonists += source.colonists;
    destination.minerals.ironium += source.minerals.ironium;
    destination.minerals.boranium += source.minerals.boranium;
    destination.minerals.germanium += source.minerals.germanium;
    if (destinationShips + sourceShipCount > 0) {
        destination.damagePercent =
            (destination.damagePercent * destinationShips
                + source.damagePercent * sourceShipCount)
            / (destinationShips + sourceShipCount);
    }
    sync_fleet_presentation(state, destination);
    destination.warp = std::min(destination.warp, fleet_max_warp(state, destination));
    destination.fuel = std::min(destination.fuel, fleet_fuel_capacity(state, destination));
    if(local) refresh_merged_fleet_manifest(destination);
    else destination.telemetry=oldTelemetry;

    queue_player_report(
        state,
        destination.owner,
        PlayerReportKind::FleetsMerged,
        destination.position,
        state.turn + 1,
        0,
        0,
        destination.id,
        destination.design,
        ProductionKind::ColonyShip,
        sourceId);
    const auto due=fleet_report_delivery_turn(state,destination.owner,destination.position,state.turn+1,destination.id);
    if(!local && sourceReported && due>state.turn+1) {
        oldSource.pendingCommands.clear();
        state.pendingFleetLossContacts.push_back({std::move(oldSource),due});
    }
    return true;
}

bool resolve_fleet_target_arrival(
    GameState& state,
    Fleet& fleet,
    std::vector<FleetId>& consumedFleets,
    std::vector<ColonyFreightDelivery>& freight,
    OrbitalDepotRefueling& depotFuel,
    detail::FlightSensorFields* flightFields = nullptr)
{
    if (fleet.targetFleet == 0) return false;
    auto* target = friendly_fleet(state, fleet.owner, fleet.targetFleet);
    if (!target || fleet_id_list_contains(consumedFleets, target->id)) {
        abandon_lost_fleet_target(state, fleet);
        return true;
    }

    fleet.destination = target->position;
    if (!same_position(fleet.position, target->position)) return false;

    const auto action = fleet.arrivalAction.value_or(FleetArrivalAction{});
    fleet.targetFleet = 0;
    fleet.destination.reset();
    if (action.kind == FleetArrivalActionKind::MergeWithFleet) {
        fleet.arrivalAction.reset();
        if (merge_rendezvous_fleet(state, fleet, *target)) consumedFleets.push_back(fleet.id);
        return true;
    }
    if (action.kind == FleetArrivalActionKind::SupplyOutpost) {
        (void)transfer_mobile_base_fuel(state, fleet.owner,
            TransferFleetFuelOrder{fleet.id, target->id, std::numeric_limits<double>::max(), action.reserveFuel}, state.turn + 1);
        fleet.arrivalAction.reset();
    }

    (void)finish_fleet_arrival(state, fleet, consumedFleets, freight, depotFuel, flightFields);
    return true;
}

struct MovementBudget {
    double distance{};
    double damage{};
    FleetFuelAmounts fuel;
    double fuelMinimum{}, fuelMaximum{};
    FleetFlightSignature flightSignature;
};

MovementBudget fleet_movement_budget(
    const GameState& state, const Fleet& fleet, Position destination, double remaining, double turnFraction)
{
    constexpr double epsilon = 0.000001;
    if (remaining <= epsilon || !fleet_warp_valid(state, fleet, fleet.warp)) return {};
    const auto time = std::clamp(turnFraction, 0.0, 1.0);
    const auto speed = warp_distance(fleet.warp);
    const auto maximumDistance = std::min(remaining, speed * time);
    auto paidDistance = fleet_fuel_affordable_segment_distance(state, fleet, destination, maximumDistance);
    const auto full=distance_between(fleet.position,destination);
    const auto along=[&](double distance) { return full>0 ? Position{
        fleet.position.x+(destination.x-fleet.position.x)*distance/full,
        fleet.position.y+(destination.y-fleet.position.y)*distance/full} : fleet.position; };
    const bool fuelLimited = paidDistance < maximumDistance - epsilon;
    const auto capDamageDistance=[&](const Fleet& moving,double maximum,auto endpoint) {
        if (fleet_segment_damage(state,moving,endpoint(maximum)) < 100.0-moving.damagePercent) return maximum;
        double low=0,high=maximum;
        for (int i=0;i<48;++i) {
            const auto mid=(low+high)*0.5;
            if (fleet_segment_damage(state,moving,endpoint(mid)) < 100.0-moving.damagePercent) low=mid;
            else high=mid;
        }
        return high;
    };
    paidDistance=capDamageDistance(fleet,paidDistance,along);
    const auto paidEndpoint = along(paidDistance);
    MovementBudget result{
        paidDistance,
        fleet_segment_damage(state, fleet, paidEndpoint),
        fleet_fuel_amounts_for_segment(state, fleet, paidEndpoint),
    };
    const auto bounds=fleet_segment_fuel_bounds(state,fleet,paidDistance);
    result.fuelMinimum=bounds.consumedMinimum; result.fuelMaximum=bounds.consumedMaximum;
    // Reference engines fall back to the slowest free speed in the fleet
    // for the unused part of the year. The player's requested Warp is kept.
    const auto freeWarp = fleet_free_warp(state, fleet);
    if (fuelLimited && freeWarp > 0 && freeWarp < fleet.warp
        && fleet.damagePercent + result.damage < 100.0 - epsilon) {
        auto coasting = fleet;
        coasting.warp = freeWarp;
        coasting.position = paidEndpoint;
        coasting.damagePercent += result.damage;
        auto freeDistance = std::min(
            remaining - paidDistance, warp_distance(freeWarp) * std::max(0.0, time - paidDistance / speed));
        freeDistance=capDamageDistance(coasting,freeDistance,[&](double d) { return along(paidDistance+d); });
        const auto coastEndpoint = along(paidDistance + freeDistance);
        result.damage += fleet_segment_damage(state, coasting, coastEndpoint);
        result.distance += freeDistance;
        const auto coastFuel = fleet_fuel_amounts_for_segment(state, coasting, coastEndpoint);
        result.fuel.consumed += coastFuel.consumed;
        result.fuel.collected += coastFuel.collected;
        const auto coastBounds=fleet_segment_fuel_bounds(state,coasting,freeDistance);
        result.fuelMinimum+=coastBounds.consumedMinimum; result.fuelMaximum+=coastBounds.consumedMaximum;
    }
    if (result.distance > epsilon) {
        const auto actualWarp = paidDistance > epsilon ? fleet.warp : freeWarp;
        result.flightSignature = {actualWarp, freeWarp};
    }
    return result;
}

Position projected_movement_endpoint(
    const GameState& state,
    const Fleet& fleet,
    Position destination,
    double turnFraction)
{
    const auto remaining = distance_between(fleet.position, destination);
    if (remaining <= 0.000001 || !fleet_warp_valid(state, fleet, fleet.warp)) return fleet.position;

    const auto distance = fleet_movement_budget(state, fleet, destination, remaining, turnFraction).distance;
    if (distance <= 0.000001) return fleet.position;
    if (distance >= remaining - 0.000001) return destination;

    const auto fraction = distance / remaining;
    return {
        fleet.position.x + (destination.x - fleet.position.x) * fraction,
        fleet.position.y + (destination.y - fleet.position.y) * fraction,
    };
}

Position projected_turn_endpoint(const GameState& state, const Fleet& fleet, Position destination)
{
    return projected_movement_endpoint(state, fleet, destination, 1.0);
}

void apply_overdrive_damage(Fleet& fleet, double damage)
{
    if (damage <= 0.0) return;
    fleet.damagePercent = std::clamp(
        fleet.damagePercent + damage, 0.0, 100.0);
    if (fleet.damagePercent < 100.0 - 0.000001) return;
    fleet.damagePercent = 100.0;

    // Critically damaged fleets remain on the map for recovery mechanics and
    // future combat work, but their engines can no longer execute a route.
    fleet.destination.reset();
    fleet.arrivalAction.reset();
    fleet.waypointQueue.clear();
    fleet.repeatOrders = false;
    fleet.routeTemplate.clear();
    fleet.targetFleet = 0;
}

// Surviving colonists already exposed this year travel with their cargo cohort
// through rendezvous merges. New passengers entering an unsafe moving formation
// pay the annual loss once, regardless of how many segments it traverses.
using RadiationExposure = std::map<FleetId, std::uint64_t>;

void apply_movement_effects(GameState& state, Fleet& fleet, Position start, const MovementBudget& budget,
    RadiationExposure& exposure, std::vector<detail::FleetSensorSweep>& sensorSweeps)
{
    if (budget.flightSignature.warp && !same_position(start, fleet.position))
        fleet.flightSignature = budget.flightSignature;
    if (const auto sweep = detail::prepare_fleet_sensor_sweep(state, fleet, start, fleet.position, state.turn + 1))
        sensorSweeps.push_back(*sweep);

    if (!fleet_radiation_safe(state, fleet)) {
        const auto alreadyExposed = std::min(fleet.colonists, exposure[fleet.id]);
        auto unexposed = fleet;
        unexposed.colonists -= alreadyExposed;
        fleet.colonists -= projected_fleet_radiation_losses(state, unexposed);
        exposure[fleet.id] = fleet.colonists;
    }
    apply_overdrive_damage(fleet, budget.damage);
}

void continue_merged_fleet_route(
    GameState& state,
    Fleet& fleet,
    Position destination,
    double remainingTurnFraction,
    std::vector<FleetId>& consumedFleets,
    std::vector<ColonyFreightDelivery>& freight,
    std::vector<FleetMovementFuel>& movementFuel,
    RadiationExposure& exposure,
    OrbitalDepotRefueling& depotFuel,
    std::vector<detail::FleetSensorSweep>& sensorSweeps,
    detail::FlightSensorFields* flightFields)
{
    constexpr double epsilon = 0.000001;
    if (remainingTurnFraction <= epsilon) return;

    fleet.warp = std::min(fleet.warp, fleet_max_warp(state, fleet));
    const auto start = fleet.position;
    const auto routeDistance = distance_between(start, destination);
    if (routeDistance <= epsilon) {
        if (fleet.targetFleet == 0) {
            fleet.destination.reset();
            (void)finish_fleet_arrival(state, fleet, consumedFleets, freight, depotFuel, flightFields);
        }
        return;
    }

    const auto endpoint = projected_movement_endpoint(
        state, fleet, destination, remainingTurnFraction);
    const auto travelled = distance_between(start, endpoint);
    const auto requested = std::min(routeDistance, warp_distance(fleet.warp) * remainingTurnFraction);
    const auto affordable = fleet_fuel_affordable_segment_distance(state, fleet, destination, requested);
    if (travelled <= epsilon) {
        const auto fuelPerLy = fleet_fuel_consumption_for_segment(state, fleet, destination);
        if (routeDistance > epsilon && fuelPerLy > epsilon && !fleet.fuelStalled) {
            fleet.fuelStalled = true;
            queue_fleet_movement_report(
                state, fleet, PlayerReportKind::FleetStalledForFuel, state.turn + 1);
        }
        movementFuel.push_back({fleet.id, destination, fleet.targetFleet, 0.0, fleet.fuel,
            affordable + epsilon < requested});
        return;
    }

    const auto budget = fleet_movement_budget(state, fleet, endpoint, travelled, remainingTurnFraction);
    const auto afterBurn = fuel_after_consumption(fleet.fuel, budget.fuel.consumed);
    fleet.fuel = std::min(fleet_fuel_capacity(state, fleet), fuel_after_change(afterBurn, budget.fuel.collected));
    if (!same_position(fleet.position, endpoint)) fleet.lastMovedTurn = state.turn + 1;
    fleet.position = endpoint;
    movementFuel.push_back({fleet.id, destination, fleet.targetFleet, budget.fuel.consumed, fleet.fuel,
        affordable + epsilon < requested && travelled + epsilon >= affordable,budget.fuelMinimum,budget.fuelMaximum});
    fleet.fuelStalled = false;
    apply_movement_effects(state, fleet, start, budget, exposure, sensorSweeps);

    if (fleet.damagePercent < 100.0 && fleet.targetFleet == 0
        && same_position(endpoint, destination)) {
        fleet.destination.reset();
        (void)finish_fleet_arrival(state, fleet, consumedFleets, freight, depotFuel, flightFields);
    }
}

void advance_fleets(GameState& state, std::vector<ColonyFreightDelivery>& freight,
    std::vector<FleetMovementFuel>& movementFuel, OrbitalDepotRefueling& depotFuel)
{
    constexpr double epsilon = 0.000001;
    constexpr double encounterTimeEpsilon = 1e-9;
    std::vector<FleetId> consumedFleets;
    std::vector<FleetId> skipMovement;
    RadiationExposure exposure;

    // A rendezvous already true at the planning boundary resolves before either
    // fleet starts another leg. This mirrors fixed-coordinate arrival behavior.
    std::vector<FleetId> fleetIds;
    fleetIds.reserve(state.fleets.size());
    for (const auto& fleet : state.fleets) fleetIds.push_back(fleet.id);
    std::sort(fleetIds.begin(), fleetIds.end());
    // Gate and fleet retirement steps already at their source run before motion/battles.
    // In particular, an immobilized fleet can dismantle itself without flying.
    // An approach arriving later in the year waits for the following boundary.
    for (const auto id : fleetIds) {
        auto* fleet = fleet_by_id(state,id);
        if (!fleet || !fleet->destination || !same_position(fleet->position,*fleet->destination)
            || !fleet->arrivalAction || (fleet->arrivalAction->kind != FleetArrivalActionKind::TransitStargate
                && fleet->arrivalAction->kind != FleetArrivalActionKind::ScrapFleet
                && fleet->arrivalAction->kind != FleetArrivalActionKind::BroadcastDecoy)) continue;
        fleet->destination.reset();
        (void)finish_fleet_arrival(state, *fleet, consumedFleets, freight, depotFuel);
        skipMovement.push_back(id);
    }
    for (const auto id : fleetIds) {
        auto* fleet = fleet_by_id(state, id);
        if (!fleet || fleet_id_list_contains(consumedFleets, id) || fleet->targetFleet == 0) continue;
        auto* target = friendly_fleet(state, fleet->owner, fleet->targetFleet);
        if (!target || fleet_id_list_contains(consumedFleets, target->id)) {
            abandon_lost_fleet_target(state, *fleet);
            skipMovement.push_back(id);
            continue;
        }
        if (same_position(fleet->position, target->position)) {
            resolve_fleet_target_arrival(state, *fleet, consumedFleets, freight, depotFuel);
            skipMovement.push_back(id);
        }
    }
    if (!consumedFleets.empty()) {
        std::erase_if(state.fleets, [&](const Fleet& fleet) {
            return fleet_id_list_contains(consumedFleets, fleet.id);
        });
        consumedFleets.clear();
    }

    struct MotionPlan {
        FleetId fleet{};
        Position destination;
        Position endpoint;
        Position baseEndpoint;
        Position uninterruptedEndpoint;
        bool routed{};
        bool active{};
        bool intercepted{};
        bool anchored{};
        std::optional<std::size_t> rendezvous;
        std::optional<std::size_t> spaceBattle;
        BattleContact battle;
        bool mineRestricted{};
        Position start;

        Position position_at(double fraction) const
        {
            return {std::lerp(start.x, uninterruptedEndpoint.x, fraction),
                std::lerp(start.y, uninterruptedEndpoint.y, fraction)};
        }
    };
    std::vector<MotionPlan> plans;
    plans.reserve(state.fleets.size());
    for (const auto& fleet : state.fleets) {
        MotionPlan plan{fleet.id};
        plan.battle = battle_contact(state, fleet);
        plan.anchored = fleet.outpost != OutpostKind::None;
        plan.start = fleet.position;
        if (fleet.lastMovedTurn <= state.turn && !fleet_id_list_contains(skipMovement, fleet.id) && fleet.destination
            && fleet_warp_valid(state, fleet, fleet.warp)) {
            plan.routed = true;
            plan.active = true;
            plan.destination = *fleet.destination;
            if (fleet.targetFleet != 0) {
                if (const auto* target = friendly_fleet(state, fleet.owner, fleet.targetFleet)) {
                    plan.destination = target->position;
                }
            }
            plan.endpoint = projected_turn_endpoint(state, fleet, plan.destination);
        } else {
            plan.endpoint = fleet.position;
        }
        plan.baseEndpoint = plan.endpoint;
        plans.push_back(plan);
    }

    std::sort(plans.begin(), plans.end(), [](const auto& a, const auto& b) { return a.fleet < b.fleet; });
    // Moving-target legs aim at the target's deterministic end-of-turn
    // position. All plans use the same start-of-turn snapshot, so vector order
    // can never change pursuit results.
    for (auto& plan : plans) {
        auto* fleet = fleet_by_id(state, plan.fleet);
        if (!fleet || fleet->targetFleet == 0 || !plan.active) continue;
        const auto targetPlan = std::find_if(plans.begin(), plans.end(), [&](const MotionPlan& candidate) {
            return candidate.fleet == fleet->targetFleet;
        });
        if (targetPlan == plans.end()) continue;
        plan.destination = targetPlan->baseEndpoint;
        plan.endpoint = projected_turn_endpoint(state, *fleet, plan.destination);
    }

    // Simultaneous movement uses one field geometry. Consumption in FleetId
    // order must not invalidate a later fleet's already planned boundary.
    const auto navigationMinefields = state.minefields;
    for (auto& plan : plans) if (plan.active) {
        if (const auto* fleet = fleet_by_id(state,plan.fleet)) {
            const auto end = minefield_navigation_endpoint(state,*fleet,plan.endpoint);
            plan.mineRestricted = !same_position(end,plan.endpoint);
            plan.endpoint = end;
        }
    }
    for (auto& plan : plans) plan.uninterruptedEndpoint = plan.endpoint;

    struct EncounterCandidate {
        FleetId pursuer{};
        FleetId target{};
        double timeFraction{};
        Position position;
        Position targetDestination;
        bool targetRouted{};
        OrbitalStationId station{};
        VisitorId visitor{};
        bool fleetInitiated{};
        bool otherInitiated{};
    };
    std::vector<EncounterCandidate> encounters;
    for (const auto& plan : plans) {
        const auto* pursuer = fleet_by_id(state, plan.fleet);
        if (!pursuer || pursuer->targetFleet == 0 || !plan.active) continue;
        const auto targetPlan = std::find_if(plans.begin(), plans.end(), [&](const MotionPlan& candidate) {
            return candidate.fleet == pursuer->targetFleet;
        });
        const auto* target = friendly_fleet(state, pursuer->owner, pursuer->targetFleet);
        if (targetPlan == plans.end() || !target) continue;

        const auto geometry = analyze_fleet_encounter(
            pursuer->position,
            plan.endpoint,
            target->position,
            targetPlan->endpoint);
        if (!geometry.encounterTimeFraction) continue;
        encounters.push_back({
            pursuer->id,
            target->id,
            *geometry.encounterTimeFraction,
            geometry.encounterPosition,
            targetPlan->destination,
            targetPlan->routed,
        });
    }
    for (const auto& plan : plans) {
        const auto* f = fleet_by_id(state, plan.fleet);
        if (!f || !f->visitor.track.id || state.mediumObserver) continue;
        for (const auto& v : state.visitors) if (v.id == f->visitor.track.id && state.turn < v.departureTurn) {
            const Position end{v.position.x+v.velocity.x, v.position.y+v.velocity.y};
            const auto geometry = analyze_fleet_encounter(plan.start, plan.endpoint, v.position, end);
            if (geometry.encounterTimeFraction) encounters.push_back({plan.fleet,0,*geometry.encounterTimeFraction,geometry.encounterPosition,{},false,0,v.id});
        }
    }
    for (const auto& station : state.orbitalStations) {
        const auto stationContact = battle_contact(station);
        const auto* planet = find_planet(state, station.planet);
        const auto* star = planet ? find_star(state, planet->star) : nullptr;
        if (!star) continue;
        for (const auto& plan : plans) {
            const bool fleetInitiated = can_start_space_battle(plan.battle, stationContact);
            const bool stationInitiated = can_start_space_battle(stationContact, plan.battle);
            if (!fleetInitiated && !stationInitiated) continue;
            const auto geometry = analyze_fleet_encounter(plan.start, plan.endpoint, star->position, star->position);
            if (geometry.encounterTimeFraction)
                encounters.push_back({plan.fleet, 0, *geometry.encounterTimeFraction, geometry.encounterPosition,
                    {}, false, station.id, 0, fleetInitiated, stationInitiated});
        }
    }
    // Armed hostile fleets also meet along their continuous motion segments,
    // including flybys of an idle fleet. Different-time path crossings do not.
    for (std::size_t i = 0; i < plans.size(); ++i) {
        for (std::size_t j = i + 1; j < plans.size(); ++j) {
            const auto& first = plans[i];
            const auto& second = plans[j];
            const bool firstInitiated = can_start_space_battle(first.battle, second.battle);
            const bool secondInitiated = can_start_space_battle(second.battle, first.battle);
            if (!firstInitiated && !secondInitiated) continue;
            const auto geometry = analyze_fleet_encounter(first.start, first.endpoint, second.start, second.endpoint);
            if (!geometry.encounterTimeFraction) continue;
            const auto position = first.anchored ? first.start : geometry.encounterPosition;
            encounters.push_back({first.fleet, second.fleet, *geometry.encounterTimeFraction, position,
                {}, false, 0, 0, firstInitiated, secondInitiated});
        }
    }
    std::sort(encounters.begin(), encounters.end(), [](const EncounterCandidate& left, const EncounterCandidate& right) {
        if (left.timeFraction != right.timeFraction) {
            return left.timeFraction < right.timeFraction;
        }
        if (left.pursuer != right.pursuer) return left.pursuer < right.pursuer;
        if (left.target != right.target) return left.target < right.target;
        return left.station < right.station;
    });

    // Resolve at most one encounter per fleet in a turn. Competing intercepts
    // are ordered by physical time, then stable FleetId, so replay results do
    // not depend on storage order.
    std::vector<EncounterCandidate> resolvedEncounters;
    std::vector<SpaceBattleEncounter> spaceBattles;
    const auto motion_plan = [&](FleetId id) -> MotionPlan* {
        const auto plan = std::lower_bound(plans.begin(), plans.end(), id,
            [](const MotionPlan& candidate, FleetId id) { return candidate.fleet < id; });
        return plan == plans.end() || plan->fleet != id ? nullptr : &*plan;
    };
    const auto intercept = [&](MotionPlan& plan, Position position) {
        if (!plan.anchored) {
            plan.endpoint = position;
            plan.active = true;
        }
        plan.intercepted = true;
    };
    const auto placeBattle = [&](std::size_t index, Position position) {
        spaceBattles[index].position = position;
        for (auto& plan : plans)
            if (plan.spaceBattle == index && !plan.anchored) plan.endpoint = position;
    };
    const auto bringEscorts = [&](std::size_t index, const MotionPlan& cargo) {
        if (!cargo.battle.cargoShips) return;
        auto& battle = spaceBattles[index];
        const auto cargoPosition = cargo.position_at(battle.timeFraction);
        for (auto& escort : plans) {
            if (escort.battle.owner != cargo.battle.owner || !escort.battle.armed
                || escort.battle.plan.tactic != BattleTactic::Escort || escort.intercepted) continue;
            // Formation is measured relative to the cargo ship at contact,
            // independent of which fleet supplies the map's battle position.
            if (distance_between(escort.position_at(battle.timeFraction), cargoPosition)
                > kFleetEncounterRadius + epsilon) continue;
            intercept(escort, battle.position);
            escort.spaceBattle = index;
            battle.escorts.push_back(escort.fleet);
        }
    };
    const auto sameRendezvous = [&](const MotionPlan& plan, const EncounterCandidate& meeting, double time) {
        // Match the shared fleet on its original trajectory. The battle and
        // the rendezvous can use different objects as their position reference.
        return std::abs(meeting.timeFraction - time) <= encounterTimeEpsilon
            && distance_between(plan.position_at(time), meeting.position) <= kFleetEncounterRadius + epsilon;
    };
    for (const auto& encounter : encounters) {
        auto* first = motion_plan(encounter.pursuer);
        auto* second = encounter.target ? motion_plan(encounter.target) : nullptr;
        if (!first || (encounter.target && !second)) continue;
        if (!encounter.fleetInitiated && !encounter.otherInitiated) {
            // A visitor exchange belongs to the arrival phase, even if the
            // simultaneous attack was the first candidate to be selected.
            const bool visitorAtBattle = encounter.visitor && first->spaceBattle && !first->rendezvous
                && sameRendezvous(*first, encounter, spaceBattles[*first->spaceBattle].timeFraction);
            if ((first->intercepted && !visitorAtBattle) || (second && second->intercepted)) continue;
            if (!first->intercepted) intercept(*first, encounter.position);
            first->rendezvous = resolvedEncounters.size();
            if (second) {
                intercept(*second, encounter.position);
                second->rendezvous = first->rendezvous;
            }
            resolvedEncounters.push_back(encounter);
            continue;
        }

        const auto canJoin = [&](const MotionPlan& plan) {
            if (!plan.intercepted) return true;
            if (plan.spaceBattle)
                return std::abs(spaceBattles[*plan.spaceBattle].timeFraction - encounter.timeFraction) <= encounterTimeEpsilon;
            return plan.rendezvous && sameRendezvous(plan, resolvedEncounters[*plan.rendezvous], encounter.timeFraction);
        };
        if (!canJoin(*first) || (second && !canJoin(*second))) continue;
        const auto otherBattle = second ? second->spaceBattle : std::nullopt;
        auto index = first->spaceBattle.value_or(otherBattle.value_or(spaceBattles.size()));
        if (index == spaceBattles.size()) {
            auto position = encounter.position;
            if (!encounter.station && !first->anchored && !(second && second->anchored)) {
                if (first->rendezvous) position = resolvedEncounters[*first->rendezvous].position;
                else if (second && second->rendezvous) position = resolvedEncounters[*second->rendezvous].position;
            }
            spaceBattles.push_back({position, encounter.timeFraction});
        } else if (otherBattle && *otherBattle != index) {
            // Two selected groups can meet through a shared attack at this
            // instant. Keep the first location and combine their real pairs.
            const auto later = std::max(index, *otherBattle);
            index = std::min(index, *otherBattle);
            auto& source = spaceBattles[later];
            auto& destination = spaceBattles[index];
            const bool atStation = std::any_of(source.engagements.begin(), source.engagements.end(),
                [](const auto& engagement) { return engagement.station != 0; });
            destination.engagements.insert(destination.engagements.end(), source.engagements.begin(), source.engagements.end());
            destination.escorts.insert(destination.escorts.end(), source.escorts.begin(), source.escorts.end());
            source.engagements.clear();
            source.escorts.clear();
            for (auto& plan : plans) if (plan.spaceBattle == later) plan.spaceBattle = index;
            placeBattle(index, atStation ? source.position : destination.position);
        }
        auto& battle = spaceBattles[index];
        if (encounter.station && !same_position(battle.position, encounter.position))
            placeBattle(index, encounter.position);
        battle.engagements.push_back({encounter.pursuer, encounter.target, encounter.station,
            encounter.fleetInitiated, encounter.otherInitiated});
        const auto join = [&](MotionPlan& plan) {
            if (!plan.spaceBattle) {
                intercept(plan, battle.position);
                plan.spaceBattle = index;
            }
        };
        join(*first);
        if (second) join(*second);
        bringEscorts(index, *first);
        if (second) bringEscorts(index, *second);
    }

    std::vector<FleetId> fixedArrivals;
    std::vector<FleetId> mineDestroyedFleets;
    std::vector<detail::FleetSensorSweep> sensorSweeps;
    std::vector<detail::FleetSensorReadings> sensorReadings;
    const auto readSweeps = [&](const detail::FlightSensorFields* fields) {
        for (const auto& sweep : sensorSweeps)
            if (auto readings = detail::read_fleet_sensor_sweep(state, sweep, state.turn + 1, fields))
                sensorReadings.push_back(std::move(*readings));
        sensorSweeps.clear();
    };

    for (const auto id : fleetIds) {
        auto* movingFleet = fleet_by_id(state,id); if (!movingFleet) continue;
        auto& fleet = *movingFleet;
        const auto plan = std::find_if(plans.begin(), plans.end(), [&](const MotionPlan& candidate) {
            return candidate.fleet == fleet.id;
        });
        if (plan == plans.end() || !plan->active) {
            fleet.fuelStalled = false;
            continue;
        }

        const Position start = fleet.position;
        auto endpoint = plan->endpoint;
        if (plan->routed) fleet.destination = plan->destination;
        const auto remaining = distance_between(start, endpoint);
        const auto requestedDistance = plan->routed
            ? std::min(distance_between(start, plan->destination), warp_distance(fleet.warp)) : 0.0;
        const auto affordableDistance = fleet_fuel_affordable_segment_distance(state, fleet, plan->destination, requestedDistance);
        const auto recordFuel = [&](double consumed, bool mineStrike = false,double minimum=0,double maximum=0) {
            movementFuel.push_back({fleet.id, plan->destination, fleet.targetFleet,
                consumed, fleet.fuel,
                plan->routed && !plan->intercepted && !mineStrike
                    && affordableDistance + epsilon < requestedDistance
                    && distance_between(start, fleet.position) + epsilon >= affordableDistance,minimum,maximum});
        };
        if (remaining <= epsilon) {
            if (plan->mineRestricted && !plan->intercepted) {
                if (apply_minefield_crossing(state,fleet,start,endpoint,navigationMinefields)
                    && fleet.damagePercent >= 100) mineDestroyedFleets.push_back(fleet.id);
                if (!same_position(fleet.position, endpoint)) fleet.lastMovedTurn = state.turn + 1;
                fleet.position = endpoint;
                recordFuel(0.0, true);
                continue;
            }
            if (!same_position(fleet.position, endpoint)) fleet.lastMovedTurn = state.turn + 1;
            fleet.position = endpoint;
            recordFuel(0.0);
            const auto routeDistance = plan->routed
                ? distance_between(start, plan->destination)
                : 0.0;
            const auto fuelChangePerLy = fleet_fuel_consumption_for_segment(state, fleet, plan->destination);
            if (routeDistance > epsilon && fuelChangePerLy > epsilon && !plan->intercepted
                && !fleet.fuelStalled) {
                fleet.fuelStalled = true;
                queue_fleet_movement_report(
                    state, fleet, PlayerReportKind::FleetStalledForFuel, state.turn + 1);
            } else if (routeDistance <= epsilon || plan->intercepted) {
                fleet.fuelStalled = false;
            }
            if (plan->routed && !plan->intercepted && fleet.targetFleet == 0
                && same_position(endpoint, plan->destination)) {
                fixedArrivals.push_back(fleet.id);
            }
            continue;
        }
        fleet.fuelStalled = false;
        const auto previousDamage = fleet.damagePercent;
        const bool mineStrike = apply_minefield_crossing(state, fleet, start, endpoint,navigationMinefields);
        if (mineStrike && fleet.damagePercent >= 100) mineDestroyedFleets.push_back(fleet.id);
        auto beforeStrike = fleet; beforeStrike.damagePercent = previousDamage;

        const auto budget = fleet_movement_budget(state, beforeStrike, endpoint, distance_between(start, endpoint), 1.0);
        const auto capacity = fleet_fuel_capacity(state, fleet);
        const auto afterBurn = fuel_after_consumption(fleet.fuel, budget.fuel.consumed);
        fleet.fuel = std::min(capacity, fuel_after_change(afterBurn, budget.fuel.collected));
        if (!same_position(fleet.position, endpoint)) fleet.lastMovedTurn = state.turn + 1;
        fleet.position = endpoint;
        recordFuel(budget.fuel.consumed, mineStrike,budget.fuelMinimum,budget.fuelMaximum);

        apply_movement_effects(state, fleet, start, budget, exposure, sensorSweeps);

        if (!mineStrike && fleet.damagePercent < 100.0 && plan->routed && !plan->intercepted
            && fleet.targetFleet == 0
            && same_position(endpoint, plan->destination)) {
            fixedArrivals.push_back(fleet.id);
        }
    }

    // Freeze observations from the shared pre-battle geometry. A later loss
    // can reopen transmission without changing what the sensors already saw.
    readSweeps(nullptr);

    // Battles precede arrival actions, so a destroyed fleet cannot unload,
    // found a colony or escape an encounter by entering a wormhole.
    std::erase_if(state.fleets, [&](const auto& f) { return fleet_id_list_contains(mineDestroyedFleets,f.id); });
    resolve_space_battles(state, state.turn + 1, spaceBattles);
    for (const auto& contact : resolvedEncounters) if (contact.visitor) {
        auto* fleet = fleet_by_id(state, contact.pursuer);
        const auto* plan = motion_plan(contact.pursuer);
        // A shared battle can supply the fleet's stop position. A surviving
        // courier that is still there can complete the confirmed rendezvous.
        if (fleet && plan && same_position(fleet->position, plan->endpoint))
            complete_visitor_encounter(state, *fleet, contact.visitor, contact.position);
    }
    std::sort(fixedArrivals.begin(), fixedArrivals.end());

    std::optional<detail::FlightSensorFields> continuationFields;
    if (!state.mediumObserver && std::any_of(resolvedEncounters.begin(), resolvedEncounters.end(),
        [](const auto& encounter) { return encounter.targetRouted; })) {
        continuationFields = detail::stationary_flight_sensor_fields(state, state.turn + 1);
    }
    auto* flightFields = continuationFields ? &*continuationFields : nullptr;

    for (const auto id : fixedArrivals) {
        auto* fleet = fleet_by_id(state, id);
        if (!fleet || !fleet->destination || fleet_id_list_contains(consumedFleets, id)) continue;
        fleet->destination.reset();
        (void)finish_fleet_arrival(state, *fleet, consumedFleets, freight, depotFuel, flightFields);
    }

    for (const auto id : fleetIds) {
        auto* fleet = fleet_by_id(state, id);
        if (!fleet || fleet_id_list_contains(consumedFleets, id) || fleet->targetFleet == 0) continue;
        const auto encounter = std::find_if(
            resolvedEncounters.begin(), resolvedEncounters.end(), [&](const EncounterCandidate& candidate) {
                return candidate.pursuer == id;
            });
        const auto* plan = motion_plan(id);
        if (plan && plan->intercepted && encounter == resolvedEncounters.end()) {
            continue;
        }

        const auto targetId = fleet->targetFleet;
        const auto action = fleet->arrivalAction.value_or(FleetArrivalAction{});
        const auto* beforeMerge = fleet_by_id(state, targetId);
        const auto exposed = std::min(exposure[id], fleet->colonists)
            + (beforeMerge ? std::min(exposure[targetId], beforeMerge->colonists) : 0);
        const auto resolved = resolve_fleet_target_arrival(state, *fleet, consumedFleets, freight, depotFuel, flightFields);
        if (action.kind == FleetArrivalActionKind::MergeWithFleet
            && fleet_id_list_contains(consumedFleets, id)) exposure[targetId] = exposed;
        if (!resolved || encounter == resolvedEncounters.end()
            || action.kind != FleetArrivalActionKind::MergeWithFleet
            || !encounter->targetRouted) {
            continue;
        }

        auto* merged = fleet_by_id(state, targetId);
        if (!merged || fleet_id_list_contains(consumedFleets, targetId)
            || !merged->destination) {
            continue;
        }

        // The target FleetId and its route survive a merge. Use only the time
        // left after contact, and reduce Warp to the fastest setting supported
        // by every ship in the new heterogeneous fleet.
        continue_merged_fleet_route(
            state,
            *merged,
            encounter->targetDestination,
            1.0 - encounter->timeFraction,
            consumedFleets, freight, movementFuel, exposure, depotFuel, sensorSweeps, flightFields);
    }

    if (!consumedFleets.empty()) {
        std::erase_if(state.fleets, [&](const Fleet& fleet) {
            return fleet_id_list_contains(consumedFleets, fleet.id);
        });
    }

    // Arrival actions may wake, move or remove an emitter. Continued legs
    // use its field at the end of flight, before those actions took effect.
    if (flightFields && !sensorSweeps.empty()) detail::finish_flight_sensor_fields(state, state.turn + 1, *flightFields);
    readSweeps(flightFields);
    for (auto& readings : sensorReadings)
        detail::dispatch_fleet_sensor_readings(state, std::move(readings));
}

void grow_colonies(GameState& state)
{
    for (auto& planet : state.planets) {
        if (native_orbital_race(state, planet.owner)) { grow_native_orbit(state, planet); continue; }
        planet.habitat.population+=projected_orbital_growth(planet);
        const auto change = projected_population_growth(state, planet, state.turn);
        if (change >= 0) planet.population += static_cast<std::uint64_t>(change);
        else planet.population -= std::min(
            planet.population, static_cast<std::uint64_t>(-change));
    }
}

bool cargo_order_has_local_link(const GameState& state, PlayerId player, const Order& order)
{
    const auto local = [&](FleetId id) {
        const auto* fleet = find_service_fleet(state, id);
        return !id || (fleet && fleet->owner == player
            && communication_delay_turns(state, player, fleet->position) == 0);
    };
    return std::visit([&](const auto& cargo) {
        using T = std::decay_t<decltype(cargo)>;
        if constexpr (std::is_same_v<T, TransferCargoOrder>) {
            const auto base = [&](FleetId id) {
                const auto* fleet = find_service_fleet(state, id);
                return fleet && mobile_base_hulls(state, *fleet) > 0;
            };
            // Mobile-base service keeps its deferred delivery path. Ordinary
            // dockside cargo rechecks the current network for every order.
            return base(cargo.source.fleet) || base(cargo.destination.fleet)
                || (local(cargo.source.fleet) && local(cargo.destination.fleet));
        } else if constexpr (std::is_same_v<T, SetFleetColonistsOrder>
            || std::is_same_v<T, SetFleetMineralCargoOrder>) return local(cargo.fleet);
        else return false;
    }, order);
}

// Apply exactly the same cargo validation at the planning boundary and in
// the UI preview. This must not run mining, research, population growth or a
// whole year merely to display the previously queued ship manifest.
void apply_cargo_order(GameState& next, PlayerId player, const Order& order,
    std::vector<ColonyFreightDelivery>& freight)
{
    std::visit([&](const auto& concreteOrder) {
        using T = std::decay_t<decltype(concreteOrder)>;
        if constexpr (std::is_same_v<T, SetFleetColonistsOrder>) {
                        if (native_orbital_race(next, player)) return;
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony && candidate.owner == player;
                        });
                        const auto fleet = std::find_if(next.fleets.begin(), next.fleets.end(), [&](const Fleet& candidate) {
                            return candidate.id == concreteOrder.fleet && candidate.owner == player;
                        });
                        if (planet == next.planets.end() || fleet == next.fleets.end()) return;
                        if (!fleet_at_planet(next, *fleet, *planet)) return;

                        const auto requestedLoad = colonist_cargo_mass(concreteOrder.colonists)
                            + mineral_cargo_mass(fleet->minerals) + science_sample_mass(fleet->scienceSamples) + fleet->xenocrystal;
                        if (requestedLoad > fleet_cargo_capacity(next, *fleet) + 0.000001) return;

                        if (concreteOrder.colonists > fleet->colonists) {
                            const auto load = concreteOrder.colonists - fleet->colonists;
                            if (planet->population < load || (planet->population==load && !planet->habitat.population && !surface_sheltered(*planet))) return;
                            planet->population -= load;
                        } else {
                            const auto delivered = fleet->colonists - concreteOrder.colonists;
                            if(delivered>std::numeric_limits<std::uint64_t>::max()-planet->population
                                || !surface_shelter_accepts(*planet,planet->population+delivered))return;
                            planet->population += delivered;
                            record_freight_delivery(freight, *planet, {}, delivered);
                        }
                        fleet->colonists = concreteOrder.colonists;
        } else if constexpr (std::is_same_v<T, SetFleetMineralCargoOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony
                                && (candidate.owner == player || candidate.owner == 0);
                        });
                        const auto fleet = std::find_if(next.fleets.begin(), next.fleets.end(), [&](const Fleet& candidate) {
                            return candidate.id == concreteOrder.fleet && candidate.owner == player;
                        });
                        if (planet == next.planets.end() || fleet == next.fleets.end()) return;
                        if (!fleet_at_planet(next, *fleet, *planet) || !valid_mineral_cargo(concreteOrder.minerals)) return;

                        const auto requestedLoad = colonist_cargo_mass(fleet->colonists)
                            + mineral_cargo_mass(concreteOrder.minerals) + science_sample_mass(fleet->scienceSamples) + fleet->xenocrystal;
                        if (requestedLoad > fleet_cargo_capacity(next, *fleet) + 0.000001) return;
                        if (!minerals_available(planet->minerals, fleet->minerals, concreteOrder.minerals)) return;

                        if (planet->owner == player) {
                            record_freight_delivery(freight, *planet, {
                                std::max(0.0, fleet->minerals.ironium - concreteOrder.minerals.ironium),
                                std::max(0.0, fleet->minerals.boranium - concreteOrder.minerals.boranium),
                                std::max(0.0, fleet->minerals.germanium - concreteOrder.minerals.germanium)});
                        }
                        transfer_minerals(planet->minerals, fleet->minerals, concreteOrder.minerals);
        } else if constexpr (std::is_same_v<T, TransferCargoOrder>) {
            (void)transfer_cargo(next, player, concreteOrder, freight);
        }
    }, order);
}

std::uint64_t projected_manifest_date(const GameState& state, PlayerId player, FleetId id)
{
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(),
        [&](const Fleet& f) { return f.id == id && f.owner == player; });
    // A predicted position with a link is not evidence of a received report.
    return fleet != state.fleets.end() && fleet_has_instant_link(state, *fleet)
        ? fleet->telemetry.observedTurn : 0;
}

void refresh_projected_manifest(GameState& state, PlayerId player, FleetId id, std::uint64_t receivedTurn)
{
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(),
        [&](const Fleet& f) { return f.id == id && f.owner == player; });
    if (fleet == state.fleets.end()) return;
    // Snapshot the derived composition, but retain the input evidence date.
    // The snapshot helper's connection-based date never establishes freshness.
    fleet->telemetry = {};
    fleet->telemetry = confirmed_fleet_telemetry(state, *fleet);
    fleet->telemetry.observedTurn = receivedTurn;
}

// Command phase only: share validation and receipt semantics with forecasts.
// No movement, annual work, combat or report delivery is simulated here.
bool apply_fleet_command_order(GameState& state, PlayerId player, const Order& order, std::set<FleetId>& gated,
    OrbitalDepotRefueling& depotFuel, bool projection = false)
{
    bool handled = true;
    if(const auto fleet=transport_manual_override(order))release_transport_assignment(state,player,*fleet);
    std::visit([&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, SetTransportLineOrder>) {
            (void)set_transport_line(state, player, value);
        } else if constexpr (std::is_same_v<T, AssignTransportLineOrder>) {
            (void)assign_transport_line(state, player, value);
        } else if constexpr (std::is_same_v<T, MoveFleetOrder>) {
            (void)submit_fleet_route_command(
                state,
                player,
                value.fleet,
                value.destination,
                value.warp,
                value.arrivalAction,
                value.queuedWaypoints,
                value.repeatOrders,
                value.targetFleet,
                value.clearRoute,
                !projection);
        } else if constexpr (std::is_same_v<T, EncounterVisitorOrder>) {
            (void)submit_visitor_command(state, player, value);
        } else if constexpr (std::is_same_v<T, SetProbeProgramOrder>) {
            (void)submit_probe_command(state, player, value);
        } else if constexpr (std::is_same_v<T, DeleteShipDesignOrder>) {
            (void)delete_ship_design(state,player,value.design);
        } else if constexpr (std::is_same_v<T, RefitShipOrder>) {
            (void)queue_ship_refit(state,player,value);
        } else if constexpr (std::is_same_v<T, CreateShipDesignOrder>) {
            create_ship_design(state, player, value);
        } else if constexpr (std::is_same_v<T, RefuelFleetOrder>) {
            const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& candidate) {
                return candidate.id == value.colony && candidate.owner == player;
            });
            const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
                return candidate.id == value.fleet && candidate.owner == player;
            });
            if (planet == state.planets.end() || fleet == state.fleets.end()) return;
            if (!fleet_at_planet(state, *fleet, *planet)) return;
            depotFuel.refuel(state, planet->id, *fleet);
        } else if constexpr (std::is_same_v<T, ColonizePlanetOrder>) {
            const auto planet = std::find_if(state.planets.begin(), state.planets.end(), [&](const Planet& candidate) {
                return candidate.id == value.planet;
            });
            const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
                return candidate.id == value.fleet && candidate.owner == player;
            });
            if (planet == state.planets.end() || fleet == state.fleets.end()) return;
            if (establish_colony(state, *fleet, *planet, value.colonyPlan)) state.fleets.erase(fleet);
        } else if constexpr (std::is_same_v<T, SetRemoteMiningOrder>) {
            (void)submit_fleet_task_command(
                state,
                player,
                value.fleet,
                value.enabled ? FleetTask::RemoteMining : FleetTask::None,
                0,
                !projection);
        } else if constexpr (std::is_same_v<T, OrbitalBaseOrder>) {
            (void)submit_orbital_base_command(state, player, value.fleet, value.command);
        } else if constexpr (std::is_same_v<T, SetMobileBaseOrder>) {
            (void)submit_mobile_base_command(state, player, value.fleet, value.program);
        } else if constexpr (std::is_same_v<T, MobileGateOrder>) {
            // Later structural commands see packets in flight in either world.
            // Only the real service phase executes an admitted jump.
            (void)submit_mobile_gate_command(state, player, value);
        } else if constexpr (std::is_same_v<T, SetFleetTaskOrder>) {
            (void)submit_fleet_task_command(state, player, value.fleet, value.task, value.recoveryTarget, !projection);
        } else if constexpr (std::is_same_v<T, SetFleetElectronicsOrder>) {
            (void)submit_electronics_command(state, player, value.fleet, value.program);
        } else if constexpr (std::is_same_v<T, SetFleetBattlePlanOrder>) {
            (void)submit_battle_plan_command(state, player, value.fleet, value.plan);
        } else if constexpr (std::is_same_v<T, RenameFleetOrder>) {
            const auto found = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const auto& f) {
                return f.id == value.fleet && f.owner == player;
            });
            const bool visible = std::any_of(value.name.begin(), value.name.end(),
                [](unsigned char c) { return !std::isspace(c); });
            if (found != state.fleets.end() && visible && value.name.size() <= 80) found->name = value.name;
        } else if constexpr (std::is_same_v<T, MergeFleetsOrder>) {
            const auto receivedTurn = projection ? std::min(projected_manifest_date(state, player, value.source),
                projected_manifest_date(state, player, value.destination)) : 0;
            const bool usedGate = gated.contains(value.source)
                || gated.contains(value.destination);
            if (merge_fleets(state, player, value)) {
                if (usedGate) gated.insert(value.destination);
                if (projection) refresh_projected_manifest(state, player, value.destination, receivedTurn);
            }
        } else if constexpr (std::is_same_v<T, SplitFleetOrder>) {
            const auto receivedTurn = projection ? projected_manifest_date(state, player, value.source) : 0;
            const auto detached = state.nextFleetId;
            if (split_fleet(state, player, value)) {
                if (gated.contains(value.source)) gated.insert(detached);
                if (projection) {
                    refresh_projected_manifest(state, player, value.source, receivedTurn);
                    refresh_projected_manifest(state, player, detached, receivedTurn);
                }
            }
        } else handled = false;
    }, order);
    return handled;
}

} // namespace

namespace {
struct PlannedSplitReference { std::size_t order{}; FleetId fleet{}; };
using CreatedDesigns = std::map<std::string, ShipDesignId>;

// A pending name is a dependency on this submission's successful Create,
// never a request to fall back to an older project with the same name.
bool bind_created_design(Order& order,const GameState& state,PlayerId owner,const CreatedDesigns& created)
{
    std::string* name=nullptr;ShipDesignId* target=nullptr;
    if(auto* build=std::get_if<QueueShipDesignOrder>(&order)){name=&build->pendingDesignName;target=&build->design;}
    if(auto* refit=std::get_if<RefitShipOrder>(&order)){name=&refit->pendingTargetName;target=&refit->target;}
    if(!name || name->empty())return true;
    const auto it=created.find(*name);if(it==created.end())return false;
    const auto* design=find_ship_design(state,it->second);
    if(!design || design->retired || design->owner!=owner)return false;
    *target=design->id;name->clear();return true;
}

void record_created_design(const Order& order,ShipDesignId allocated,const GameState& state,CreatedDesigns& created)
{
    if(const auto* request=std::get_if<CreateShipDesignOrder>(&order)) {
        created.erase(request->name);
        if(state.nextShipDesignId!=allocated)created.emplace(request->name,allocated);
    }
}

template<class Cargo>
std::optional<PlannedBaseCargoTransfer> capture_base_transfer(const GameState& state,PlayerId player,
    const Cargo& cargo,bool captureLocal=true)
{
    const auto* from=find_service_fleet(state,cargo.source.fleet);
    const auto* to=find_service_fleet(state,cargo.destination.fleet);
    const auto base=[&](const Fleet* f){return f && mobile_base_hulls(state,*f)>0;};
    const auto* receiver=base(from)?from:base(to)?to:nullptr;
    if(!receiver)return {};
    const auto available=[&](FleetId id,const Fleet* f) {
        return !id || (f && f->owner==player && f->telemetry.observedTurn==state.turn && fleet_has_instant_link(state,*f));
    };
    const bool fleetPair=cargo.source.fleet && cargo.destination.fleet && !cargo.source.planet && !cargo.destination.planet;
    return PlannedBaseCargoTransfer{player,fleetPair?receiver->id:0,
        captureLocal && available(cargo.source.fleet,from) && available(cargo.destination.fleet,to),cargo};
}

// UI/AI callers supply a PlayerView: command validation must not inspect host truth.
GameState project_order_boundary(GameState projected, const PlayerOrders& pending,
    std::vector<PlannedSplitReference>* splits = nullptr,
    const detail::PlanningOrderPreview& beforeOrder = {},
    std::vector<PlannedBaseCargoTransfer>* deferred = nullptr,
    OrbitalDepotRefueling* projectedDepotFuel = nullptr)
{
    if(deferred)deferred->clear();
    for (auto& p : projected.planets)
        p.xenocrystal = known_xenocrystal(projected, pending.player, p.id).value_or(XenocrystalObservation{}).site;
    std::vector<ColonyFreightDelivery> unusedFreight;
    std::set<FleetId> gated;
    OrbitalDepotRefueling depotFuel;
    CreatedDesigns created;
    const auto defer=[&](const auto& cargo) {
        auto record=capture_base_transfer(projected,pending.player,cargo,deferred!=nullptr);
        if(!record)return false;
        if(deferred)deferred->push_back(std::move(*record));
        return true;
    };
    for (std::size_t index = 0; index < pending.orders.size(); ++index) {
        auto admission=pending.orders[index];
        if(!bind_created_design(admission,projected,pending.player,created))continue;
        if (beforeOrder) beforeOrder(projected, index);
        auto order = pending.orders[index];
        if(!bind_created_design(order,projected,pending.player,created))continue;
        const auto nextFleet = projected.nextFleetId;
        const auto nextDesign = projected.nextShipDesignId;
        if (apply_fleet_command_order(projected, pending.player, order, gated, depotFuel, true)) {
            record_created_design(order,nextDesign,projected,created);
            if (splits && std::holds_alternative<SplitFleetOrder>(order) && projected.nextFleetId != nextFleet)
                splits->push_back({index, nextFleet});
            continue;
        }
        if (const auto* gate = std::get_if<GateFleetOrder>(&order)) {
            if (!gated.contains(gate->fleet) && preview_stargate_transfer(projected, pending.player, *gate, &depotFuel))
                gated.insert(gate->fleet);
        } else if (const auto* sample = std::get_if<TransferScienceSampleOrder>(&order)) {
            (void)preview_science_sample_transfer(projected, pending.player, *sample);
        } else if (const auto* crystal = std::get_if<TransferXenocrystalOrder>(&order)) {
            // Base exchanges happen after movement and colony production.
            // They cannot finance this year's lab work or an earlier transfer.
            if (!defer(*crystal))
                (void)preview_xenocrystal_transfer(projected, pending.player, *crystal, &pending);
        } else if (const auto* engineering = std::get_if<SetPlanetaryEngineeringOrder>(&order)) {
            // Production's boundary hook already applies this order. Cargo-only
            // planning needs the same cheap state edit before later transfers.
            if(!beforeOrder) {
                const auto p=std::find_if(projected.planets.begin(),projected.planets.end(),[&](const auto& p){return p.id==engineering->colony && p.owner==pending.player;});
                if(p!=projected.planets.end())(void)apply_planetary_engineering_order(projected,*p,*engineering);
            }
        } else if (const auto* process = std::get_if<ProcessScienceSampleOrder>(&order)) {
            (void)process_science_sample(projected, pending.player, *process);
        } else if (const auto* fuel = std::get_if<TransferFleetFuelOrder>(&order)) {
            const auto* from = find_service_fleet(projected, fuel->source);
            const auto* to = find_service_fleet(projected, fuel->destination);
            if (from && to && !mobile_base_hulls(projected, *from) && !mobile_base_hulls(projected, *to)
                && fleet_has_instant_link(projected, *from) && fleet_has_instant_link(projected, *to))
                (void)transfer_mobile_base_fuel(projected, pending.player, *fuel, projected.turn);
        } else if (std::holds_alternative<SetFleetColonistsOrder>(order)
            || std::holds_alternative<SetFleetMineralCargoOrder>(order)
            || std::holds_alternative<TransferCargoOrder>(order)) {
            if(const auto* cargo=std::get_if<TransferCargoOrder>(&order)) {
                // Host defers these exchanges until after movement. They
                // cannot fund an ordinary command-phase withdrawal.
                if(defer(*cargo))continue;
            }
            if (cargo_order_has_local_link(projected, pending.player, order))
                apply_cargo_order(projected, pending.player, order, unusedFreight);
        }
    }
    if (projectedDepotFuel) *projectedDepotFuel = std::move(depotFuel);
    return projected;
}

// A detachment's planning ID comes from the player's received view. Bind it
// to the actual allocated ID only within this submission; hidden fleets and
// another player's simultaneous splits must never change subsequent intent.
bool remap_fleet_references(Order& order, const std::map<FleetId, FleetId>& aliases)
{
    bool valid = true;
    const auto remap = [&](FleetId& id) {
        if (const auto found = aliases.find(id); found != aliases.end()) {
            id = found->second;
            if (!id) valid = false;
        }
    };
    const auto action = [&](FleetArrivalAction& value) { remap(value.transportDestinationFleet); };
    std::visit([&](auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (requires { value.fleet; }) remap(value.fleet);
        if constexpr (std::is_same_v<T, SplitFleetOrder>) remap(value.source);
        if constexpr (std::is_same_v<T, MergeFleetsOrder> || std::is_same_v<T, TransferFleetFuelOrder>) {
            remap(value.source); remap(value.destination);
        }
        if constexpr (std::is_same_v<T, TransferCargoOrder> || std::is_same_v<T, TransferXenocrystalOrder>
            || std::is_same_v<T, TransferScienceSampleOrder>) {
            remap(value.source.fleet); remap(value.destination.fleet);
        }
        if constexpr (std::is_same_v<T, MoveFleetOrder>) {
            remap(value.targetFleet); action(value.arrivalAction);
            for (auto& leg : value.queuedWaypoints) { remap(leg.targetFleet); action(leg.arrivalAction); }
        }
        if constexpr (std::is_same_v<T, SetMobileBaseOrder>) for (auto& id : value.program.clients) remap(id);
        if constexpr (std::is_same_v<T, MobileGateOrder>) {
            remap(value.transit.source.base); remap(value.transit.destination.base);
        }
        if constexpr (std::is_same_v<T, OrbitalBaseOrder>) remap(value.command.receiver);
        if constexpr (std::is_same_v<T, SetTransportLineOrder>) {
            remap(value.value.destinationFleet);
            for (auto& stop : value.value.deliveries) remap(stop.fleet);
        }
    }, order);
    return valid;
}
} // namespace

GameState projected_cargo_order_state(GameState current, const PlayerOrders& pending,
    std::vector<PlannedBaseCargoTransfer>* deferred)
{
    return project_order_boundary(std::move(current),pending,nullptr,{},deferred);
}

std::optional<double> projected_orbital_dock_departure_fuel(
    const GameState& received, const PlayerOrders& pending, FleetId id)
{
    OrbitalDepotRefueling depotFuel;
    auto projected = project_order_boundary(received, pending, nullptr, {}, nullptr, &depotFuel);
    const auto* fleet = friendly_fleet(projected, pending.player, id);
    if (!fleet) return std::nullopt;
    const auto* colony = friendly_colony_at_fleet(projected, *fleet);
    const auto* station = colony ? find_orbital_station_at_planet(projected, colony->id) : nullptr;
    if (!station || station->owner != fleet->owner || station->hull != OrbitalStationHullType::OrbitalDock
        || !orbital_station_has_module(*station, OrbitalStationModule::RefuelingDepot)) return std::nullopt;

    generate_fleet_fuel(projected, false);
    refuel_fleets_at_orbital_services(projected, depotFuel);
    return fleet->fuel;
}

GameState projected_cargo_service_state(GameState projected,const std::vector<PlannedBaseCargoTransfer>& deferred)
{
    std::vector<ColonyFreightDelivery> unusedFreight;
    for(const auto& transfer:deferred) {
        if(!transfer.local)continue;
        if(transfer.receiver) {
            const auto* receiver=find_service_fleet(projected,transfer.receiver);
            if(!receiver || receiver->owner!=transfer.owner || !mobile_base_dock(projected,*receiver))continue;
        }
        std::visit([&](const auto& cargo) {
            const auto* from=find_service_fleet(projected,cargo.source.fleet);
            const auto* to=find_service_fleet(projected,cargo.destination.fleet);
            const auto base=[&](const Fleet* f){return f && mobile_base_hulls(projected,*f)>0;};
            const auto available=[&](const Fleet* f) {
                return !f || (f->telemetry.observedTurn==projected.turn && fleet_has_instant_link(projected,*f)
                    && !f->destination && !f->targetFleet && f->waypointQueue.empty() && !f->repeatOrders
                    && (!base(f) || mobile_base_service_error(projected,*f,projected.turn+1).empty()));
            };
            if(!available(from) || !available(to))return;
            if constexpr(std::is_same_v<std::decay_t<decltype(cargo)>,TransferXenocrystalOrder>)
                (void)transfer_xenocrystals(projected,transfer.owner,cargo,transfer.receiver!=0);
            else apply_cargo_order(projected,transfer.owner,cargo,unusedFreight);
        },transfer.order);
    }
    return projected;
}

GameState projected_cargo_service_draft(GameState projected,PlayerId player,const std::vector<TransferCargoOrder>& draft)
{
    std::vector<PlannedBaseCargoTransfer> deferred;
    for(const auto& cargo:draft)if(auto transfer=capture_base_transfer(projected,player,cargo))deferred.push_back(std::move(*transfer));
    return projected_cargo_service_state(std::move(projected),deferred);
}

GameState detail::project_order_boundary_state(GameState current, const PlayerOrders& pending,
    const PlanningOrderPreview& beforeOrder)
{
    return project_order_boundary(std::move(current), pending, nullptr, beforeOrder);
}

GameState planned_ship_design_state(const GameState& state, const PlayerOrders& pending)
{
    auto result = state;
    for (const auto& order : pending.orders) {
        if (const auto* create = std::get_if<CreateShipDesignOrder>(&order))
            create_ship_design(result, pending.player, *create);
        else if(const auto* remove=std::get_if<DeleteShipDesignOrder>(&order))
            (void)delete_ship_design(result,pending.player,remove->design);
    }
    return result;
}

const ShipDesign* resolve_ship_design_order(
    const GameState& state, PlayerId player, const QueueShipDesignOrder& order)
{
    if (!order.pendingDesignName.empty()) {
        const auto it = std::find_if(state.shipDesigns.begin(), state.shipDesigns.end(), [&](const ShipDesign& design) {
            return !design.retired && design.owner == player && design.name == order.pendingDesignName;
        });
        return it == state.shipDesigns.end() ? nullptr : &*it;
    }
    const auto* design = find_ship_design(state, order.design);
    return design && !design->retired && design->owner == player ? design : nullptr;
}

TurnResult TurnProcessor::process_with_events(
    const GameState& current,
    const std::vector<PlayerOrders>& submitted_orders) const
{
    GameState next = current;
    detail::assign_production_queue_ids(next);
    dispatch_fleet_report_outbox(next);
    // Establish a baseline for headless callers too, before overdue reports
    // are delivered at the current planning boundary.
    if (std::any_of(next.players.begin(), next.players.end(), [&](const auto& player) {
            return player.history.empty() || player.history.back().turn != next.turn;
        })) record_empire_turn_statistics(next);
    std::vector<FleetMovementFuel> movementFuel;
    std::vector<GameEvent> events = deliver_due_survey_reports(next);
    auto wormholeEvents = deliver_wormhole_reports(next);
    events.insert(events.end(), wormholeEvents.begin(), wormholeEvents.end());
    auto visitorEvents = deliver_visitor_reports(next);
    events.insert(events.end(), visitorEvents.begin(), visitorEvents.end());
    auto deliveredReports = deliver_due_player_reports(next);
    events.insert(events.end(), deliveredReports.begin(), deliveredReports.end());

    // Persisted traffic may already be due at this planning boundary.
    deliver_due_fleet_telemetry(next);
    deliver_due_fleet_commands(next);

    refresh_planetary_engineering(next);
    // Deployed installations cannot undergo ship refit. Their generators must
    // power upkeep and the communications network before commands are delivered.
    generate_fleet_fuel(next, true);
    maintain_outposts(next, next.turn + 1);
    advance_minefields(next);
    const auto extraction = mine_colonies(next);
    std::vector<ColonyFreightDelivery> freight;

    struct BaseServiceTransfer {
        PlayerId player;
        std::variant<TransferCargoOrder, TransferXenocrystalOrder, TransferFleetFuelOrder> order;
        FleetId commandReceiver{};
    };
    std::vector<BaseServiceTransfer> baseTransfers;
    std::vector<std::pair<PlayerId, TransferFleetFuelOrder>> baseFuel;
    const auto enqueueReceivedTransfer = [&](const PendingMobileBaseTransfer& packet) {
        if (packet.xenocrystal) baseTransfers.push_back({packet.owner,
            TransferXenocrystalOrder{{0, packet.source}, {0, packet.destination}, packet.xenocrystal}, packet.base});
        else if (packet.fuelOnly) baseTransfers.push_back({packet.owner,
            TransferFleetFuelOrder{packet.source, packet.destination, packet.fuelAmount, packet.sourceReserve}, packet.base});
        else baseTransfers.push_back({packet.owner,
            TransferCargoOrder{{0, packet.source}, {0, packet.destination}, packet.colonists, packet.minerals}, packet.base});
    };
    // Commands already due at this boundary precede new submissions, retaining
    // their saved order. New immediate commands join the same queue in place,
    // alongside surface exchanges; no cargo moves until the service phase.
    for (const auto& packet : next.pendingMobileBaseTransfers)
        if (packet.deliveryTurn <= next.turn) enqueueReceivedTransfer(packet);
    std::erase_if(next.pendingMobileBaseTransfers, [&](const auto& packet) { return packet.deliveryTurn <= next.turn; });
    const auto acceptTransfer = [&](PlayerId owner, FleetId source, FleetId destination,
                                    std::uint64_t colonists, MineralCargo minerals, double fuel, double reserve, bool fuelOnly,
                                    std::uint32_t xenocrystal = 0) {
        if (xenocrystal > kMaximumXenocrystal) return;
        if (fuelOnly ? (!std::isfinite(fuel) || fuel<=0 || !std::isfinite(reserve) || reserve<0)
                     : !valid_mineral_cargo(minerals)) return;
        const auto* from=find_service_fleet(next,source); const auto* to=find_service_fleet(next,destination);
        if (!from || !to || from->owner!=owner || to->owner!=owner || from==to) return;
        const auto* base=mobile_base_hulls(next,*from)>0?from:mobile_base_hulls(next,*to)>0?to:nullptr;
        if (!base) return;
        record_command_transmission(next,owner,base->position,next.turn);
        const PendingMobileBaseTransfer packet{owner,base->id,source,destination,next.turn,
            next.turn+communication_delay_turns(next,owner,base->position),colonists,minerals,fuel,reserve,fuelOnly,xenocrystal};
        if (packet.deliveryTurn <= next.turn) enqueueReceivedTransfer(packet);
        else next.pendingMobileBaseTransfers.push_back(packet);
    };

    std::set<FleetId> gatedThisTurn; // One physical gate hop per fleet and year.
    OrbitalDepotRefueling depotFuel;
    for (const auto& submission : submitted_orders) {
        CreatedDesigns created;
        std::optional<detail::ProductionQueueIdentity> queueIdentity;
        std::vector<detail::QueueEditTarget> queueTargets;
        std::size_t previousQueueOrder=0;
        if(find_player(current,submission.player) && std::any_of(submission.orders.begin(),submission.orders.end(),[](const auto& order){return std::holds_alternative<CancelProductionOrder>(order) || std::holds_alternative<ReorderProductionQueueOrder>(order);})) {
            const auto received=make_player_view(current,submission.player).state;
            queueTargets=production_queue_edit_targets(received,submission);
            queueIdentity.emplace(next,&received);
        }
        std::map<ShipDesignId, std::string> draftDeletions;
        if (find_player(current,submission.player) && std::any_of(submission.orders.begin(),submission.orders.end(),[](const auto& o){return std::holds_alternative<CreateShipDesignOrder>(o);})
            && std::any_of(submission.orders.begin(),submission.orders.end(),[](const auto& o){return std::holds_alternative<DeleteShipDesignOrder>(o);})) {
            const auto received=make_player_view(current,submission.player).state;
            const auto catalog=planned_ship_design_state(received,submission);
            for(const auto& design:catalog.shipDesigns)
                if(design.owner==submission.player && !find_ship_design(received,design.id))
                    draftDeletions.emplace(design.id,design.name);
        }
        std::vector<PlannedSplitReference> splits;
        if (find_player(current, submission.player)
            && std::any_of(submission.orders.begin(), submission.orders.end(), [](const auto& o) { return std::holds_alternative<SplitFleetOrder>(o); })) {
            auto received = make_player_view(current, submission.player).state;
            // Match the owner's planning boundary: a known command in flight
            // prevents a phantom split from consuming a detachment reference.
            for (auto& fleet : received.fleets) {
                if (fleet.owner != submission.player) continue;
                if (const auto* original = find_service_fleet(current, fleet.id);
                    original && original->owner == submission.player)
                    fleet.pendingCommands = original->pendingCommands;
            }
            (void)project_order_boundary(received, submission, &splits);
        }
        std::map<FleetId, FleetId> aliases;
        for (std::size_t index = 0; index < submission.orders.size(); ++index) {
            auto order = submission.orders[index];
            if(queueIdentity) {
                queueIdentity->synchronize(next,previousQueueOrder);previousQueueOrder=index;
                if(!queueIdentity->bind(order,queueTargets[index]))continue;
            }
            // A newly created design's planning ID can differ from the host's
            // global allocation. Bind only this submission's fresh IDs by name.
            if(auto* remove=std::get_if<DeleteShipDesignOrder>(&order)) {
                if(const auto draft=draftDeletions.find(remove->design);draft!=draftDeletions.end()) {
                    const auto actual=std::find_if(next.shipDesigns.begin(),next.shipDesigns.end(),[&](const auto& d){return !d.retired && d.owner==submission.player && d.name==draft->second;});
                    if(actual==next.shipDesigns.end())continue;
                    remove->design=actual->id;
                }
            }
            if(!bind_created_design(order,next,submission.player,created))continue;
            if (!remap_fleet_references(order, aliases)) {
                // A failed parent's nested split cannot leave an unbound ID
                // that later happens to name an unrelated physical fleet.
                if (std::holds_alternative<SplitFleetOrder>(order)) {
                    const auto reference = std::find_if(splits.begin(), splits.end(), [&](const auto& split) { return split.order == index; });
                    if (reference != splits.end()) aliases[reference->fleet] = 0;
                }
                continue;
            }
            const auto allocated = next.nextFleetId;
            const auto allocatedDesign = next.nextShipDesignId;
            if (apply_fleet_command_order(next, submission.player, order, gatedThisTurn, depotFuel)) {
                record_created_design(order,allocatedDesign,next,created);
                if (std::holds_alternative<SplitFleetOrder>(order)) {
                    const auto reference = std::find_if(splits.begin(), splits.end(), [&](const auto& split) { return split.order == index; });
                    if (reference != splits.end()) aliases[reference->fleet] = next.nextFleetId != allocated ? allocated : 0;
                }
                continue;
            }
            std::visit(
                [&](const auto& concreteOrder) {
                    using T = std::decay_t<decltype(concreteOrder)>;

                    if constexpr (std::is_same_v<T, GateFleetOrder>) {
                        if (gatedThisTurn.contains(concreteOrder.fleet)) return;
                        const auto fleet = std::find_if(next.fleets.begin(), next.fleets.end(),
                            [&](const auto& f) { return f.id == concreteOrder.fleet && f.owner == submission.player; });
                        if (fleet == next.fleets.end()) return;
                        if (communication_delay_turns(next, submission.player, fleet->position) > 0) {
                            const auto* source = find_planet(next, concreteOrder.source);
                            const auto* star = source ? find_star(next, source->star) : nullptr;
                            if (star) {
                                FleetArrivalAction action{FleetArrivalActionKind::TransitStargate};
                                action.gateSource = concreteOrder.source; action.gateDestination = concreteOrder.destination;
                                action.gateResonant = concreteOrder.resonant;
                                (void)submit_fleet_route_command(next, submission.player, fleet->id,
                                    star->position, fleet->warp, action, {});
                            }
                            return;
                        }
                        const bool transferred = transfer_fleet_through_stargate(next, submission.player,
                            concreteOrder.fleet, concreteOrder.source, concreteOrder.destination,
                            concreteOrder.resonant, false, &depotFuel);
                        if (transferred) { pause_probe(*fleet); fleet->visitor = {}; }
                        const auto target = transferred ? concreteOrder.destination : concreteOrder.source;
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(),
                            [&](const auto& p) { return p.id == target && p.owner == submission.player; });
                        queue_player_report(next, submission.player, transferred ? PlayerReportKind::StargateTransit
                                : PlayerReportKind::StargateTransitFailed,
                            fleet->position, next.turn + 1, planet == next.planets.end() ? 0 : planet->star,
                            planet == next.planets.end() ? 0 : planet->id, fleet->id, 0,
                            ProductionKind::ColonyShip, transferred && concreteOrder.resonant ? kResonantGateCrystals : 0,
                            ResearchField::Electronics, 0,
                            fleet->minerals, fleet->colonists);
                        if (transferred) gatedThisTurn.insert(concreteOrder.fleet);
                    } else if constexpr (std::is_same_v<T, SetPlanetaryEngineeringOrder>) {
                        const auto p=std::find_if(next.planets.begin(),next.planets.end(),[&](const auto& p){return p.id==concreteOrder.colony && p.owner==submission.player;});
                        if(p!=next.planets.end()) (void)apply_planetary_engineering_order(next,*p,concreteOrder);
                    } else if constexpr (std::is_same_v<T, QueueStationOrder>) {
                        (void)queue_station_construction(next,submission.player,concreteOrder);
                    } else if constexpr (std::is_same_v<T, TransferScienceSampleOrder>) {
                        (void)transfer_science_sample(next, submission.player, concreteOrder);
                    } else if constexpr (std::is_same_v<T, TransferXenocrystalOrder>) {
                        const auto involvesBase = [&](FleetId id) {
                            const auto* f = find_service_fleet(next, id);
                            return f && mobile_base_hulls(next, *f) > 0;
                        };
                        if (involvesBase(concreteOrder.source.fleet) || involvesBase(concreteOrder.destination.fleet)) {
                            if (concreteOrder.source.fleet && concreteOrder.destination.fleet
                                && !concreteOrder.source.planet && !concreteOrder.destination.planet) {
                                if (concreteOrder.amount) acceptTransfer(submission.player, concreteOrder.source.fleet,
                                    concreteOrder.destination.fleet, 0, {}, 0, 0, false, concreteOrder.amount);
                            } else baseTransfers.push_back({submission.player, concreteOrder, 0});
                        } else (void)transfer_xenocrystals(next, submission.player, concreteOrder);
                    } else if constexpr (std::is_same_v<T, SetResonanceLaboratoryOrder>) {
                        const auto p = std::find_if(next.planets.begin(), next.planets.end(), [&](const auto& p) { return p.id == concreteOrder.colony && p.owner == submission.player; });
                        if (p != next.planets.end()) (void)apply_resonance_order(next, *p, concreteOrder);
                    } else if constexpr (std::is_same_v<T, ProcessScienceSampleOrder>) {
                        (void)process_science_sample(next, submission.player, concreteOrder);
                    } else if constexpr (std::is_same_v<T, QueueProductionOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony && candidate.owner == submission.player;
                        });
                        if (planet == next.planets.end()) return;
                        if (const auto* owner = find_player(next, submission.player);
                            owner && !production_kind_applicable(owner->race.primaryTrait, concreteOrder.kind)) return;

                        if (concreteOrder.kind == ProductionKind::AdvancedFactory || concreteOrder.kind == ProductionKind::AdvancedMine
                            || industry_upgrade_kind(concreteOrder.kind)) {
                            (void)apply_production_batch(next, *planet, {planet->id, concreteOrder.kind});
                        } else if (concreteOrder.kind == ProductionKind::Factory) {
                            planet->productionQueue.push_back({ProductionKind::Factory, kFactoryCost, 0});
                        } else if (concreteOrder.kind == ProductionKind::Mine) {
                            planet->productionQueue.push_back({ProductionKind::Mine, kMineCost, 0});
                        } else if (concreteOrder.kind == ProductionKind::OrbitalStation) {
                            const bool alreadyQueued = std::any_of(
                                planet->productionQueue.begin(), planet->productionQueue.end(),
                                [](const ProductionItem& item) {
                                    return item.kind == ProductionKind::OrbitalStation;
                                });
                            if (!find_orbital_station_at_planet(next, planet->id) && !orbital_base_at(next, planet->id) && !alreadyQueued) {
                                planet->productionQueue.push_back({
                                    ProductionKind::OrbitalStation, kOrbitalDockCost, 0});
                            }
                        } else if (engineering_kind(concreteOrder.kind) || recovery_kind(concreteOrder.kind) || concreteOrder.kind == ProductionKind::Terraforming || concreteOrder.kind == ProductionKind::ColonyDefense) {
                            (void)apply_production_batch(next, *planet, {planet->id, concreteOrder.kind});
                        } else if (concreteOrder.kind == ProductionKind::Research) {
                            return;
                        } else if (concreteOrder.kind == ProductionKind::ColonyShip) {
                            const auto design = std::find_if(next.shipDesigns.begin(), next.shipDesigns.end(),
                                [&](const ShipDesign& candidate) {
                                    return !candidate.retired && candidate.owner == submission.player
                                        && ship_design_can_colonize(candidate) && shipyard_can_build(next, *planet, candidate);
                                });
                            if (design != next.shipDesigns.end())
                                planet->productionQueue.push_back({ProductionKind::ColonyShip, ship_design_cost(*design), design->id});
                        }
                    } else if constexpr (std::is_same_v<T, QueueProductionBatchOrder>
                        || std::is_same_v<T, ApplyProductionTemplateOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(),
                            [&](const auto& candidate) { return candidate.id == concreteOrder.colony
                                && candidate.owner == submission.player; });
                        if (planet == next.planets.end()) return;
                        if constexpr (std::is_same_v<T, QueueProductionBatchOrder>)
                            (void)apply_production_batch(next, *planet, concreteOrder);
                        else if (const auto* player = find_player(next, submission.player))
                            (void)apply_production_template(*planet, *player, concreteOrder.name,queueIdentity?&*queueIdentity:nullptr,index);
                    } else if constexpr (std::is_same_v<T, SetProductionTemplateOrder>) {
                        if (auto* player = mutable_player(next, submission.player))
                            index += apply_production_template_edit(*player, submission.orders, index) - 1;
                    } else if constexpr (std::is_same_v<T, SetColonyResearchOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony && candidate.owner == submission.player;
                        });
                        if (planet == next.planets.end()) return;
                        std::erase_if(planet->productionQueue, [](const ProductionItem& item) {
                            return item.kind == ProductionKind::Research;
                        });
                    } else if constexpr (std::is_same_v<T, SetResearchPlanOrder>) {
                        auto* player = mutable_player(next, submission.player);
                        if (!player
                            || (concreteOrder.active && !valid_research_field(concreteOrder.focus))
                            || (!concreteOrder.active && !concreteOrder.queuedFocuses.empty())
                            || !std::all_of(
                                concreteOrder.queuedFocuses.begin(),
                                concreteOrder.queuedFocuses.end(),
                                valid_research_field)) {
                            return;
                        }
                        player->technology.researchActive = concreteOrder.active;
                        if (concreteOrder.active) player->technology.focus = concreteOrder.focus;
                        player->technology.queuedFocuses = concreteOrder.queuedFocuses;
                    } else if constexpr (std::is_same_v<T, SetResearchAllocationOrder>) {
                        auto* player = mutable_player(next, submission.player);
                        if (!player || concreteOrder.percent > 100) return;
                        player->technology.researchAllocationPercent = concreteOrder.percent;
                    } else if constexpr (std::is_same_v<T, QueueShipDesignOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony && candidate.owner == submission.player;
                        });
                        const auto* design = resolve_ship_design_order(next, submission.player, concreteOrder);
                        if (planet == next.planets.end() || !design || design->owner != submission.player
                            || !shipyard_can_build(next, *planet, *design)
                            || !ship_design_valid(*design)) return;
                        planet->productionQueue.push_back({ProductionKind::ColonyShip, ship_design_cost(*design), design->id});
                    } else if constexpr (std::is_same_v<T, ReorderProductionQueueOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony && candidate.owner == submission.player;
                        });
                        if (planet == next.planets.end()
                            || concreteOrder.fromIndex >= planet->productionQueue.size()
                            || concreteOrder.toIndex >= planet->productionQueue.size()
                            || concreteOrder.fromIndex == concreteOrder.toIndex) {
                            return;
                        }
                        auto item = std::move(planet->productionQueue[concreteOrder.fromIndex]);
                        planet->productionQueue.erase(
                            planet->productionQueue.begin() + concreteOrder.fromIndex);
                        planet->productionQueue.insert(
                            planet->productionQueue.begin() + concreteOrder.toIndex,
                            std::move(item));
                        if(queueIdentity)queueIdentity->moved(concreteOrder.colony,concreteOrder.fromIndex,concreteOrder.toIndex,planet->productionQueue);
                    } else if constexpr (std::is_same_v<T, CancelProductionOrder>) {
                        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [&](const Planet& candidate) {
                            return candidate.id == concreteOrder.colony && candidate.owner == submission.player;
                        });
                        if (planet == next.planets.end() || concreteOrder.index >= planet->productionQueue.size()) return;
                        planet->productionQueue.erase(planet->productionQueue.begin() + concreteOrder.index);
                        if(queueIdentity)queueIdentity->erased(concreteOrder.colony,concreteOrder.index,planet->productionQueue);
                        if (concreteOrder.index == 0) {
                            planet->productionWaitingForMinerals = false;
                            planet->productionWaitingForShipyard = false;
                        }
                    } else if constexpr (std::is_same_v<T, SetFleetColonistsOrder>
                        || std::is_same_v<T, SetFleetMineralCargoOrder>
                        || std::is_same_v<T, TransferCargoOrder>) {
                        if (!cargo_order_has_local_link(next, submission.player, order)) return;
                        if constexpr (std::is_same_v<T, TransferCargoOrder>) {
                            const auto involvesBase = [&](FleetId id) {
                                const auto* f = find_service_fleet(next, id);
                                return f && mobile_base_hulls(next, *f) > 0;
                            };
                            if (involvesBase(concreteOrder.source.fleet) || involvesBase(concreteOrder.destination.fleet)) {
                                if (concreteOrder.source.fleet && concreteOrder.destination.fleet
                                    && !concreteOrder.source.planet && !concreteOrder.destination.planet)
                                    acceptTransfer(submission.player,concreteOrder.source.fleet,concreteOrder.destination.fleet,
                                        concreteOrder.colonists,concreteOrder.minerals,0,0,false);
                                else baseTransfers.push_back({submission.player, concreteOrder, 0});
                            } else apply_cargo_order(next, submission.player, order, freight);
                        } else apply_cargo_order(next, submission.player, order, freight);
                    } else if constexpr (std::is_same_v<T, TransferFleetFuelOrder>) {
                        const auto* from = find_service_fleet(next, concreteOrder.source);
                        const auto* to = find_service_fleet(next, concreteOrder.destination);
                        if (from && to && !mobile_base_hulls(next, *from) && !mobile_base_hulls(next, *to)) {
                            if (fleet_has_instant_link(next, *from) && fleet_has_instant_link(next, *to))
                                (void)transfer_mobile_base_fuel(next, submission.player, concreteOrder, next.turn);
                        } else acceptTransfer(submission.player,concreteOrder.source,concreteOrder.destination,0,{},concreteOrder.amount,concreteOrder.sourceReserve,true);
                    }
                },
                order);
        }
    }

    generate_fleet_fuel(next, false);
    // Admit commands against the fuel already aboard, as in the received
    // planning state. Other docked fleets still top up before movement; refit
    // fleets resume ordinary depot service after their job has completed.
    refuel_fleets_at_orbital_services(next, depotFuel);

    for(auto& planet:next.planets) decay_planet_contamination(planet);
    // Mine and queue source-bound reports before movement/combat can remove
    // their real transmitter. Already transmitted output survives its loss.
    const auto remoteExtraction = mine_remote_sites(next);
    mine_xenocrystals(next);
    advance_wormholes(next);
    resolve_wormhole_approaches(next);
    advance_survey_probes(next);
    prepare_visitor_navigation(next);
    advance_unknown_objects(next);
    prepare_science_sample_recovery(next,next.turn+1);
    advance_fleets(next, freight, movementFuel, depotFuel);
    advance_visitors(next);
    resolve_bombardments(next, next.turn + 1);
    run_strategic_tasks(next, next.turn + 1);
    deploy_outposts(next, next.turn + 1);
    // A scan and an independent mobile gate order can execute in the same
    // year. Sample the waypoint with the real pre-jump geometry and radio.
    const auto observationTurn = next.turn + 1;
    std::vector<WaypointContact> waypointContacts;
    resolve_mobile_gate_transits(next, [&](Fleet& fleet) {
        if (fleet.waypointScanTurn != observationTurn) return;
        observe_current_sensor_coverage(next, observationTurn, fleet.id);
        capture_waypoint_contacts(next, fleet, observationTurn, waypointContacts);
        observe_wormhole_sweep(next, fleet, fleet.position, fleet.position, observationTurn);
        observe_strategic_objects(next, observationTurn, fleet.id);
        observe_planetary_aftermath(next, observationTurn, fleet.id);
        observe_unknown_objects(next, observationTurn, fleet.id);
        observe_visitors(next, observationTurn, fleet.id);
        observe_interstellar_medium(next, observationTurn, fleet.id);
        fleet.waypointScanTurn = 0;
    });
    observe_current_wormholes(next, next.turn + 1);
    refresh_planetary_engineering(next);
    detail::assign_production_queue_ids(next);
    observe_current_sensor_coverage(next, next.turn + 1);
    observe_reconnaissance(next, observationTurn, waypointContacts);
    std::vector<std::pair<PlayerId, std::uint64_t>> researchByPlayer;
    for (auto& planet : next.planets) {
        const auto industry=run_colony_production(next,planet); // Pays native support before retained science.
        const auto contribution = std::uint64_t(industry) + retained_sample_research(next, planet);
        const auto parallel = resonance_research(next, planet);
        for (std::size_t field = 0; field < parallel.size(); ++field) if (parallel[field]) {
            const auto* star = find_star(next, planet.star);
            if (star) queue_player_report(next, planet.owner, PlayerReportKind::ScientificData, star->position,
                next.turn + 1, star->id, planet.id, 0, 0, ProductionKind::ResonanceLaboratory, parallel[field], ResearchField(field));
        }
        if (contribution == 0) continue;
        const auto total = std::find_if(researchByPlayer.begin(), researchByPlayer.end(), [&](const auto& entry) {
            return entry.first == planet.owner;
        });
        if (total == researchByPlayer.end()) researchByPlayer.emplace_back(planet.owner, contribution);
        else total->second += contribution;
    }
    for (const auto& [player, points] : researchByPlayer) {
        apply_research_points(next, player, points, next.turn + 1, events);
    }
    // Arrivals use the balance left by earlier services. A newly completed
    // depot can also serve fleets at this boundary.
    refuel_fleets_at_orbital_services(next, depotFuel);
    // Service validation uses the post-movement world, in receipt order.
    for (const auto& transfer : baseTransfers) {
        if (transfer.commandReceiver) {
            const auto* base = find_service_fleet(next, transfer.commandReceiver);
            if (!base || base->owner != transfer.player || !mobile_base_dock(next, *base)) continue;
        }
        const auto dockingAllowed = [&](FleetId id) {
            const auto* f = find_service_fleet(next, id);
            return !f || mobile_base_hulls(next, *f) == 0
                || mobile_base_service_error(next, *f, next.turn + 1).empty();
        };
        std::visit([&](const auto& cargo) {
            if constexpr (std::is_same_v<std::decay_t<decltype(cargo)>, TransferFleetFuelOrder>)
                baseFuel.emplace_back(transfer.player, cargo);
            else {
                if (!dockingAllowed(cargo.source.fleet) || !dockingAllowed(cargo.destination.fleet)) return;
                if constexpr (std::is_same_v<std::decay_t<decltype(cargo)>, TransferXenocrystalOrder>)
                    (void)transfer_xenocrystals(next, transfer.player, cargo, transfer.commandReceiver != 0);
                else apply_cargo_order(next, transfer.player, cargo, freight);
            }
        }, transfer.order);
    }
    // Repair once at the end of the year, after movement and construction.
    // Shipyards supersede onboard repair; fleets recover only once per year.
    repair_fleet_damage(next, current);
    for (const auto& [player, fuel] : baseFuel) (void)transfer_mobile_base_fuel(next, player, fuel, next.turn + 1);
    service_orbital_bases(next, next.turn + 1);
    service_mobile_bases(next, next.turn + 1);
    // One annual dose on real residents after cargo, combat and completed refits.
    // Radiation is not hull destruction; an empty live station can be resupplied.
    for (auto& planet : next.planets) {
        const auto dose = native_orbital_radiation_status(next, planet);
        if (!dose || !dose->annualLoss) continue;
        planet.nativeOrbit.population -= dose->annualLoss;
        if (const auto* star = find_star(next, planet.star))
            queue_player_report(next, planet.owner, PlayerReportKind::NativeOrbitalRadiationLoss,
                star->position, next.turn + 1, planet.star, planet.id, 0, 0, ProductionKind::OrbitalStation,
                0, ResearchField::Electronics, 0, {}, dose->annualLoss);
    }
    refresh_planetary_engineering(next);
    grow_colonies(next);
    if(advance_megaprojects(next))observe_current_wormholes(next,next.turn+1);
    refresh_planetary_engineering(next);
    detail::assign_production_queue_ids(next);
    publish_planetary_engineering_reports(next,current);
    publish_habitat_reports(next,current);
    publish_native_support_reports(next,current);
    publish_exotic_material_reports(next,current);
    publish_surface_mineral_reports(next, next.turn + 1);

    // The ledger counts physical deliveries; publish one manifest per receiving
    // colony instead of one message for every split cargo order or waypoint.
    std::sort(freight.begin(), freight.end(), [](const auto& left, const auto& right) {
        if (left.owner != right.owner) return left.owner < right.owner;
        return left.planet < right.planet;
    });
    for (std::size_t index = 0; index < freight.size();) {
        const auto owner = freight[index].owner;
        const auto planetId = freight[index].planet;
        MineralCargo minerals{};
        std::uint64_t colonists = 0;
        do {
            minerals.ironium += freight[index].minerals.ironium;
            minerals.boranium += freight[index].minerals.boranium;
            minerals.germanium += freight[index].minerals.germanium;
            colonists += freight[index].colonists;
            ++index;
        } while (index < freight.size() && freight[index].owner == owner && freight[index].planet == planetId);
        const auto planet = std::find_if(next.planets.begin(), next.planets.end(), [planetId](const Planet& candidate) {
            return candidate.id == planetId;
        });
        const auto* star = planet != next.planets.end() ? find_star(next, planet->star) : nullptr;
        if (star) queue_player_report(next, owner, PlayerReportKind::FreightDelivered,
            star->position, next.turn + 1, star->id, planetId, 0, 0,
            ProductionKind::ColonyShip, 0, ResearchField::Electronics, 0, minerals, colonists);
    }

    // The returned state is the next planning boundary. Commands arriving
    // during this elapsed year become active now but never rewrite movement
    // that has already happened. Telemetry is then emitted from truth.
    ++next.turn;
    deliver_due_fleet_commands(next);
    publish_fleet_telemetry(next, next.turn);
    dispatch_fleet_report_outbox(next);
    observe_strategic_objects(next, next.turn);
    observe_planetary_aftermath(next,next.turn);
    observe_unknown_objects(next,next.turn);
    observe_visitors(next);
    observe_interstellar_medium(next,next.turn);
    observe_emission_pulses(next,next.turn);
    for (auto& fleet : next.fleets) {
        fleet.waypointScanTurn = 0;
        fleet.flightSignature = {};
    }
    deliver_due_fleet_telemetry(next);
    std::erase_if(next.pendingStationContacts,[&](const auto& c) { return c.deliveryTurn <= next.turn; });
    deliver_strategic_intel(next);
    auto deliveredIntel = deliver_due_survey_reports(next);
    events.insert(events.end(), deliveredIntel.begin(), deliveredIntel.end());
    visitorEvents = deliver_visitor_reports(next);
    events.insert(events.end(), visitorEvents.begin(), visitorEvents.end());
    deliveredReports = deliver_due_player_reports(next);
    events.insert(events.end(), deliveredReports.begin(), deliveredReports.end());
    wormholeEvents = deliver_wormhole_reports(next);
    events.insert(events.end(), wormholeEvents.begin(), wormholeEvents.end());
    record_empire_turn_statistics(next, extraction, true, freight, remoteExtraction);
    for (const auto& event : events) {
        auto player = std::find_if(next.players.begin(), next.players.end(), [&](const Player& candidate) {
            return candidate.id == event.recipient;
        });
        if (player == next.players.end() || player->history.empty()) continue;
        if (event.kind == GameEventKind::RemoteMiningOutput
            && player->race.primaryTrait == PrimaryRaceTrait::HabitatCivilization) {
            const auto snapshot = std::find_if(player->history.begin(), player->history.end(),
                [&](const auto& h) { return h.turn == event.turn; });
            if (snapshot == player->history.end()) continue;
            snapshot->remoteExtractionRecorded = true;
            snapshot->remoteExtraction.ironium += event.deliveredMinerals.ironium;
            snapshot->remoteExtraction.boranium += event.deliveredMinerals.boranium;
            snapshot->remoteExtraction.germanium += event.deliveredMinerals.germanium;
            const auto site = std::find_if(snapshot->remoteMineHistory.begin(), snapshot->remoteMineHistory.end(),
                [&](const auto& x) { return x.planet == event.planet; });
            if (site == snapshot->remoteMineHistory.end()) snapshot->remoteMineHistory.push_back({event.planet, event.deliveredMinerals});
            else {
                site->extraction.ironium += event.deliveredMinerals.ironium;
                site->extraction.boranium += event.deliveredMinerals.boranium;
                site->extraction.germanium += event.deliveredMinerals.germanium;
            }
            continue;
        }
        if (event.kind == GameEventKind::FreightDelivered
            && player->race.primaryTrait == PrimaryRaceTrait::HabitatCivilization) {
            // A manifest can already be due at the loaded planning boundary.
            // Credit its receiving year, not the new year resolved below it.
            const auto snapshot = std::find_if(player->history.begin(), player->history.end(),
                [&](const auto& record) { return record.turn == event.turn; });
            if (snapshot == player->history.end()) continue;
            snapshot->freightRecorded = true;
            snapshot->freightDelivered.ironium += event.deliveredMinerals.ironium;
            snapshot->freightDelivered.boranium += event.deliveredMinerals.boranium;
            snapshot->freightDelivered.germanium += event.deliveredMinerals.germanium;
            snapshot->colonistsDelivered += event.deliveredColonists;
            const auto colony = std::find_if(snapshot->colonyHistory.begin(), snapshot->colonyHistory.end(),
                [&](const auto& record) { return record.planet == event.planet; });
            if (colony != snapshot->colonyHistory.end()) {
                colony->freightDelivered.ironium += event.deliveredMinerals.ironium;
                colony->freightDelivered.boranium += event.deliveredMinerals.boranium;
                colony->freightDelivered.germanium += event.deliveredMinerals.germanium;
                colony->colonistsDelivered += event.deliveredColonists;
            }
            continue;
        }
        std::optional<HistoryMilestoneKind> kind;
        switch (event.kind) {
        case GameEventKind::ColonyFounded: kind = HistoryMilestoneKind::ColonyFounded; break;
        case GameEventKind::ColonyLost:
            kind = event.losses && event.losses->kind == OperationalLossKind::Ground
                ? HistoryMilestoneKind::GroundDefenseLost : HistoryMilestoneKind::ColonyLost;
            break;
        case GameEventKind::EngineeringProgress:
            kind=event.quantity==0?HistoryMilestoneKind::EngineeringStarted
                :((event.quantity==100 && event.productionKind!=ProductionKind::RadicalTransformation)
                    || (event.productionKind==ProductionKind::RadicalTransformation && event.quantity==kTransformationProgressBase+100))
                    ?HistoryMilestoneKind::EngineeringCompleted:HistoryMilestoneKind::EngineeringProgress; break;
        case GameEventKind::EngineeringPaused: kind=HistoryMilestoneKind::EngineeringPaused; break;
        case GameEventKind::EngineeringResumed: kind=HistoryMilestoneKind::EngineeringResumed; break;
        case GameEventKind::EngineeringCaptured: kind=HistoryMilestoneKind::EngineeringCaptured; break;
        case GameEventKind::EngineeringDismantled: kind=HistoryMilestoneKind::EngineeringDismantled; break;
        case GameEventKind::ResearchLevelCompleted: kind = HistoryMilestoneKind::ResearchCompleted; break;
        case GameEventKind::FleetStalledForFuel: kind = HistoryMilestoneKind::FleetStalledForFuel; break;
        case GameEventKind::EnemyFleetDetected: kind = HistoryMilestoneKind::EnemyFleetDetected; break;
        case GameEventKind::EnemyFleetLost: kind = HistoryMilestoneKind::EnemyFleetLost; break;
        case GameEventKind::EnemyFleetReclassified: kind = HistoryMilestoneKind::EnemyFleetReclassified; break;
        case GameEventKind::SensorInterferenceChanged: kind = HistoryMilestoneKind::SensorInterferenceChanged; break;
        case GameEventKind::GroundInvasionWon: kind = HistoryMilestoneKind::GroundInvasionWon; break;
        case GameEventKind::GroundInvasionLost: kind = HistoryMilestoneKind::GroundInvasionLost; break;
        case GameEventKind::GroundDefenseWon: kind = HistoryMilestoneKind::GroundDefenseWon; break;
        case GameEventKind::SpaceBattle: kind = HistoryMilestoneKind::SpaceBattle; break;
        case GameEventKind::Bombardment: kind = HistoryMilestoneKind::Bombardment; break;
        case GameEventKind::PlanetaryAftermath: kind=HistoryMilestoneKind::PlanetaryAftermath; break;
        case GameEventKind::UnknownObjectObserved: kind=HistoryMilestoneKind::UnknownObjectReported; break;
        case GameEventKind::ScientificData:
            if(event.objectObservation) kind=HistoryMilestoneKind::UnknownObjectStudied;
            break;
        case GameEventKind::ProductionCompleted:
            if(reconstruction_kind(event.productionKind)) kind=HistoryMilestoneKind::Reconstruction;
            if(event.productionKind==ProductionKind::CleanupContamination) kind=HistoryMilestoneKind::ContaminationCleanup;
            break;
        case GameEventKind::MineStrike: kind = HistoryMilestoneKind::MineStrike; break;
        default: break;
        }
        if (!kind) continue;
        const bool fleetEvent = *kind == HistoryMilestoneKind::FleetStalledForFuel
            || *kind == HistoryMilestoneKind::EnemyFleetDetected
            || *kind == HistoryMilestoneKind::EnemyFleetLost
            || *kind == HistoryMilestoneKind::EnemyFleetReclassified
            || (*kind == HistoryMilestoneKind::SensorInterferenceChanged && event.fleet!=0)
            || *kind == HistoryMilestoneKind::SpaceBattle
            || *kind == HistoryMilestoneKind::MineStrike;
        const bool objectEvent=*kind==HistoryMilestoneKind::UnknownObjectReported || *kind==HistoryMilestoneKind::UnknownObjectStudied;
        if (objectEvent ? !event.objectObservation : *kind == HistoryMilestoneKind::ResearchCompleted ? event.technologyLevel == 0
            : fleetEvent ? (event.fleet == 0 && (*kind != HistoryMilestoneKind::SpaceBattle || event.planet == 0)) : event.planet == 0) continue;
        auto snapshot = std::prev(player->history.end());
        const auto lossKind = milestone_loss_kind(*kind);
        if (*kind>=HistoryMilestoneKind::EngineeringStarted || *kind == HistoryMilestoneKind::SpaceBattle || *kind==HistoryMilestoneKind::Reconstruction
            || *kind==HistoryMilestoneKind::ContaminationCleanup || *kind==HistoryMilestoneKind::PlanetaryAftermath || objectEvent || lossKind) {
            // Packets already due on load are received at the starting boundary,
            // not in the new year resolved by this call.
            snapshot = std::find_if(player->history.begin(), player->history.end(),
                [&](const auto& record) { return record.turn == event.turn; });
            if (snapshot == player->history.end()) continue;
            if (std::any_of(player->history.begin(), player->history.end(), [&](const auto& record) {
                    return std::any_of(record.milestones.begin(), record.milestones.end(),
                        [&](const auto& marker) { return marker.eventId == event.id; });
                })) continue;
        }
        auto& milestones = snapshot->milestones;
        if (std::any_of(milestones.begin(), milestones.end(), [&](const auto& recorded) {
                return recorded.eventId == event.id;
            })) continue;
        const bool unmeasuredBattles = !snapshot->battleStatisticsRecorded
            && std::any_of(milestones.begin(), milestones.end(), [](const auto& marker) {
                return marker.kind == HistoryMilestoneKind::SpaceBattle;
            });
        if (*kind == HistoryMilestoneKind::SpaceBattle && event.battle && !unmeasuredBattles) {
            snapshot->battleStatisticsRecorded = true;
            auto& totals = snapshot->battles;
            ++totals.reports;
            for (const auto& unit : event.battle->units) {
                const auto lost = std::uint64_t(unit.initialShips) - unit.survivingShips;
                if (unit.station) {
                    if (unit.owner == player->id) totals.ownStationsLost += lost;
                    else totals.opposingStationsLost += lost;
                } else if (unit.owner == player->id) totals.ownShipsLost += lost;
                else totals.opposingShipsLost += lost;
            }
        }
        if (lossKind) {
            auto& totals = snapshot->operationalLosses[static_cast<std::size_t>(*lossKind)];
            const bool unmeasured = !totals.recorded
                && std::any_of(milestones.begin(), milestones.end(), [&](const auto& marker) {
                    return milestone_loss_kind(marker.kind) == lossKind;
                });
            if (!event.losses || event.losses->kind != *lossKind || unmeasured) {
                // An old packet has no exact casualty summary. Keep the entire
                // category unknown rather than present a partially measured year.
                totals = {};
            } else {
                totals.recorded = true;
                ++totals.reports;
                totals.ownColonistsLost += event.losses->ownColonistsLost;
                totals.opposingColonistsLost += event.losses->opposingColonistsLost;
                totals.ownInstallationsLost += event.losses->ownInstallationsLost;
                totals.opposingInstallationsLost += event.losses->opposingInstallationsLost;
                totals.ownShipsLost += event.losses->ownShipsLost;
            }
        }
        milestones.push_back({event.id, event.observedTurn, *kind,
            event.planet, event.researchField, event.technologyLevel, event.fleet,
            event.objectObservation ? event.objectObservation->id : UnknownObjectId{0}});
    }
    if (!next.sentFleetPrograms.empty()) {
        std::set<std::pair<PlayerId, FleetId>> contacts;
        for (const auto& fleet : next.fleets) contacts.emplace(fleet.owner, fleet.id);
        for (const auto& loss : next.pendingFleetLossContacts) contacts.emplace(loss.lastContact.owner, loss.lastContact.id);
        for (const auto& transit : next.wormholeTransits)
            if (transit.status != WormholeTransitStatus::PresumedLost)
                contacts.emplace(transit.lastContact.owner, transit.lastContact.id);
        std::erase_if(next.sentFleetPrograms, [&](const auto& sent) { return !contacts.contains(sent.first); });
    }
    return {std::move(next), std::move(events), std::move(movementFuel)};
}

GameState TurnProcessor::process(
    const GameState& current,
    const std::vector<PlayerOrders>& submitted_orders) const
{
    return process_with_events(current, submitted_orders).state;
}

} // namespace suns
