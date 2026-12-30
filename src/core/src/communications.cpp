#include "suns/orbital_habitats.hpp"
#include "suns/communications.hpp"
#include "suns/combat.hpp"
#include "suns/survey_probes.hpp"
#include "suns/intergalactic_visitors.hpp"
#include "suns/mobile_base.hpp"
#include "suns/orbital_bases.hpp"
#include "suns/wormholes.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/science_samples.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/production.hpp"
#include "suns/mining.hpp"
#include "suns/fleet_recycling.hpp"
#include "fleet_sensor_sweep.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <type_traits>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace suns {

namespace {

struct CommunicationField {
    Position position;
    double radius{};
    bool connected{};
    bool fastEnabled{true};
    bool capital{};
};

struct FastLinkInterference {
    std::vector<Position> emitters;
    std::vector<Position> reportedReceivers;

    bool blocks(Position position) const
    {
        return std::any_of(emitters.begin(), emitters.end(), [&](Position center) {
            return distance_between(position, center) <= kAreaJammerRangeLy;
        }) || std::any_of(reportedReceivers.begin(), reportedReceivers.end(), [&](Position receiver) {
            return same_position(position, receiver);
        });
    }
};

struct CommunicationQueryFrame {
    const GameState* state{};
    bool enabled{};
    CommunicationQueryFrame* previous{};
    std::map<std::pair<PlayerId, std::uint64_t>, std::vector<CommunicationField>> graphs;
    std::map<std::pair<PlayerId, std::uint64_t>, FastLinkInterference> fastInterference;
};

thread_local CommunicationQueryFrame* communicationQueries{};

FastLinkInterference build_fast_interference(const GameState& state, PlayerId owner, std::uint64_t turn)
{
    FastLinkInterference interference;
    if (!state.mediumObserver) {
        interference.emitters = hostile_area_jammers(state, owner, turn);
        return interference;
    }
    const auto* player = state.mediumObserver == owner ? find_player(state, owner) : nullptr;
    if (!player) return interference;
    const auto received = [&](const SensorStatus& status) {
        return status.deliveryTurn <= state.turn && status.observedTurn <= turn;
    };
    for (const auto& status : player->sensorStatus) {
        if (!status.fastLinkJammed || !received(status)) continue;
        // A received measurement belongs to a particular receiver and position.
        std::optional<Position> radarPosition;
        if (status.fleet) {
            const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const auto& fleet) {
                return fleet.id == status.fleet && fleet.owner == owner;
            });
            if (fleet == state.fleets.end()) continue;
            if (!same_position(fleet->position, status.position)) {
                // A matching coarse radar track has not established that the
                // receiver left its measured position. Include its map point.
                const auto track = std::find_if(player->friendlyFleetContacts.begin(),
                    player->friendlyFleetContacts.end(), [&](const auto& contact) {
                        return contact.fleet == fleet->id && !contact.lost && contact.deliveryTurn <= state.turn
                            && contact.lastSeenTurn <= turn && contact.lastSeenTurn > fleet->telemetry.observedTurn
                            && same_position(contact.position, fleet->position)
                            && distance_between(contact.position, status.position) <= contact.uncertainty;
                    });
                if (track == player->friendlyFleetContacts.end()) continue;
                radarPosition = track->position;
            }
        } else {
            const auto* planet = find_planet(state, status.colony);
            const auto* star = planet ? find_star(state, planet->star) : nullptr;
            if (!planet || planet->owner != owner || !star || !same_position(star->position, status.position)) continue;
        }
        if (std::any_of(player->sensorStatus.begin(), player->sensorStatus.end(), [&](const auto& newer) {
                return newer.observedTurn > status.observedTurn && received(newer) && same_position(newer.position, status.position);
            })) continue;
        interference.reportedReceivers.push_back(status.position);
        if (radarPosition) interference.reportedReceivers.push_back(*radarPosition);
    }
    return interference;
}

const FastLinkInterference& fast_interference(const GameState& state, PlayerId owner, std::uint64_t turn,
    FastLinkInterference& temporary)
{
    auto* frame = communicationQueries;
    if (frame && frame->enabled && frame->state == &state) {
        auto [entry, inserted] = frame->fastInterference.try_emplace({owner, turn});
        if (inserted) entry->second = build_fast_interference(state, owner, turn);
        return entry->second;
    }
    temporary = build_fast_interference(state, owner, turn);
    return temporary;
}

bool has_friendly_colony(const GameState& state, PlayerId owner, Position position)
{
    return std::any_of(state.planets.begin(), state.planets.end(), [&](const Planet& planet) {
        if (planet.owner != owner || total_colony_population(planet) == 0) return false;
        const auto* star = find_star(state, planet.star);
        return star && same_position(star->position, position);
    });
}

bool fleet_can_share_reports(const GameState& state, const Fleet& fleet, std::uint64_t turn)
{
    // Local ship/surface exchange does not enable the fleet's long-range
    // transmitter, active sensors or relay field. The colony forwards the data.
    return fleet_transmits(fleet, turn) || has_friendly_colony(state, fleet.owner, fleet.position);
}

const Fleet* report_source(const GameState& state, PlayerId owner, Position position,
    std::uint64_t turn, FleetId observer)
{
    if (has_friendly_colony(state, owner, position)) return nullptr;
    if(observer) for(const auto& f:state.fleets) if(f.id==observer && f.owner==owner) return &f;
    const Fleet* best=nullptr;
    for(const auto& f:state.fleets) if(f.owner==owner && same_position(f.position,position))
        if(!best || std::pair{fleet_available_turn(f,turn),f.id}<std::pair{fleet_available_turn(*best,turn),best->id}) best=&f;
    return best;
}

std::vector<CommunicationField> build_communication_fields(
    const GameState& state,
    PlayerId player, std::uint64_t atTurn, const FastLinkInterference& interference)
{
    std::vector<CommunicationField> fields;

    // A built radar serves both scanning and communications. Only a homeworld
    // receiver roots the capital mesh: outposts form separate radio islands
    // until their radar or allied fleet scanner range overlaps that mesh.
    for (const auto& planet : state.planets) {
        if (planet.owner != player || total_colony_population(planet) == 0 || planet.radar == PlanetaryRadarLevel::None) continue;
        const auto* star = find_star(state, planet.star);
        if (!star) continue;
        const bool fast = !interference.blocks(star->position);
        fields.push_back({star->position, planetary_radar_range(planet.radar), planet.homeworld && fast, fast, planet.homeworld});
    }

    // Ordinary scanners and dedicated relay arrays participate in the mesh.
    // Penetrating-only scanners do not extend communications.
    for (const auto& fleet : state.fleets) {
        if (fleet.owner != player || !fleet_transmits(fleet, atTurn)) continue;
        const auto range = fleet_communication_range(state, fleet);
        if (range <= 0.0) continue;
        fields.push_back({fleet.position, range, false, !interference.blocks(fleet.position)});
    }

    std::vector<std::size_t> frontier;
    for (std::size_t i=0;i<fields.size();++i) if(fields[i].connected) frontier.push_back(i);
    for (std::size_t head=0;head<frontier.size();++head) {
        const auto current=frontier[head];
        for (std::size_t i=0;i<fields.size();++i) if(fields[i].fastEnabled && !fields[i].connected
            && distance_between(fields[i].position,fields[current].position)<=fields[i].radius+fields[current].radius+0.000001) {
            fields[i].connected=true;frontier.push_back(i);
        }
    }

    return fields;
}

const std::vector<CommunicationField>& communication_fields(
    const GameState& state, PlayerId player, std::uint64_t atTurn, const FastLinkInterference& interference,
    std::vector<CommunicationField>& temporary)
{
    auto* frame = communicationQueries;
    if (frame && frame->enabled && frame->state == &state) {
        const auto key = std::pair{player, atTurn};
        const auto found = frame->graphs.find(key);
        if (found != frame->graphs.end()) return found->second;
        return frame->graphs.emplace(key, build_communication_fields(state, player, atTurn, interference)).first->second;
    }
    temporary = build_communication_fields(state, player, atTurn, interference);
    return temporary;
}

bool inside_field(Position position, const CommunicationField& field)
{
    return distance_between(position, field.position) <= field.radius + 0.000001;
}

std::vector<bool> field_component_containing(
    const std::vector<CommunicationField>& fields,
    Position position)
{
    std::vector<bool> component(fields.size(), false);
    for (std::size_t index = 0; index < fields.size(); ++index) {
        component[index] = fields[index].fastEnabled && inside_field(position, fields[index]);
    }

    std::vector<std::size_t> frontier;
    for(std::size_t i=0;i<fields.size();++i) if(component[i])frontier.push_back(i);
    for(std::size_t head=0;head<frontier.size();++head) {
        const auto member=frontier[head];
        for(std::size_t i=0;i<fields.size();++i) if(fields[i].fastEnabled && !component[i]
            && distance_between(fields[i].position,fields[member].position)<=fields[i].radius+fields[member].radius+0.000001) {
            component[i]=true;frontier.push_back(i);
        }
    }
    return component;
}

bool inside_component(
    Position position,
    const std::vector<CommunicationField>& fields,
    const std::vector<bool>& component)
{
    for (std::size_t index = 0; index < fields.size(); ++index) {
        if (component[index] && inside_field(position, fields[index])) return true;
    }
    return false;
}

std::optional<FleetArrivalAction> active_arrival_action(FleetArrivalAction action)
{
    return action.kind == FleetArrivalActionKind::None
        ? std::optional<FleetArrivalAction>{}
        : std::optional<FleetArrivalAction>{action};
}

bool route_tasks_valid(const FleetRouteProgram& program, const GameState* map)
{
    const auto targetActionValid = [](FleetId target, const FleetArrivalAction& action) {
        if (action.colonyPlan && (action.kind != FleetArrivalActionKind::Colonize
            || !production_template_valid(*action.colonyPlan))) return false;
        if (action.kind < FleetArrivalActionKind::None || action.kind > FleetArrivalActionKind::ScanOnce) return false;
        if (!mineral_load_policy_valid(action) || !transport_unload_valid(action)
            || action.recoveryTarget>0x7fffffffU || (action.kind!=FleetArrivalActionKind::RecoverSample && action.recoveryTarget)) return false;
        if (!std::isfinite(action.reserveFuel) || action.reserveFuel < 0 || action.reserveFuel > 1e12
            || (action.kind != FleetArrivalActionKind::SupplyOutpost && action.reserveFuel != 0)) return false;
        if ((action.kind == FleetArrivalActionKind::EnterWormhole) != (action.wormholeEndpoint != 0)) return false;
        if (!stargate_action_valid(action)) return false;
        if (target != 0) {
            return action.kind == FleetArrivalActionKind::None
                || action.kind == FleetArrivalActionKind::MergeWithFleet
                || action.kind == FleetArrivalActionKind::SupplyOutpost;
        }
        return action.kind != FleetArrivalActionKind::MergeWithFleet;
    };
    if (!targetActionValid(program.targetFleet, program.arrivalAction)) return false;
    if (std::any_of(program.queuedWaypoints.begin(), program.queuedWaypoints.end(),
            [&](const FleetWaypoint& waypoint) {
                return !targetActionValid(waypoint.targetFleet, waypoint.arrivalAction);
            })) {
        return false;
    }
    if (terminal_arrival_action(program.arrivalAction.kind) && !program.queuedWaypoints.empty()) return false;
    for (std::size_t index = 0; index + 1 < program.queuedWaypoints.size(); ++index) {
        if (terminal_arrival_action(program.queuedWaypoints[index].arrivalAction.kind)) return false;
    }
    if (program.repeatOrders) {
        if (program.queuedWaypoints.empty()) return false;
        const auto incompatible = [](const FleetArrivalAction& action) {
            return terminal_arrival_action(action.kind);
        };
        if (incompatible(program.arrivalAction)
            || std::any_of(program.queuedWaypoints.begin(), program.queuedWaypoints.end(),
                [&](const FleetWaypoint& waypoint) { return incompatible(waypoint.arrivalAction); })) {
            return false;
        }
        if (!fleet_route_has_distinct_destinations(map, program.destination, program.arrivalAction,
                program.targetFleet, program.queuedWaypoints)) return false;
    }
    return true;
}

bool route_work_equipment_valid(const GameState& state, const Fleet& fleet, const FleetRouteProgram& program)
{
    const auto valid = [&](const FleetArrivalAction& action) {
        if (action.kind == FleetArrivalActionKind::BroadcastDecoy) return decoy_probe_available(state, fleet);
        if (action.kind == FleetArrivalActionKind::ScanOnce) return fleet_has_scanner(state, fleet);
        const auto task = arrival_work_task(action.kind);
        return !task || fleet_task_equipment_available(state, fleet, *task);
    };
    return valid(program.arrivalAction) && std::all_of(program.queuedWaypoints.begin(), program.queuedWaypoints.end(),
        [&](const auto& waypoint) { return valid(waypoint.arrivalAction); });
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

bool apply_route_program(GameState& state, Fleet& fleet, const FleetRouteProgram& program)
{
    if (program.clearRoute) {
        pause_probe(fleet); fleet.visitor = {};
        fleet.mobileGate.reset();
        fleet.destination.reset();
        fleet.arrivalAction.reset();
        fleet.waypointQueue.clear();
        fleet.task = FleetTask::None; fleet.recoveryTarget=0;
        fleet.repeatOrders = false;
        fleet.routeTemplate.clear();
        fleet.targetFleet = 0;
        return true;
    }
    if (fleet.outpost != OutpostKind::None || !route_tasks_valid(program, &state)
        || !route_work_equipment_valid(state, fleet, program)) return false;
    const auto requestedWarp = program.warp == 0 ? fleet.warp : program.warp;
    if (!fleet_warp_valid(state, fleet, requestedWarp)) return false;
    if (std::any_of(program.queuedWaypoints.begin(), program.queuedWaypoints.end(),
            [&](const FleetWaypoint& waypoint) { return !fleet_warp_valid(state, fleet, waypoint.warp); })) {
        return false;
    }

    pause_probe(fleet); fleet.visitor = {};
    fleet.mobileGate.reset();
    fleet.warp = requestedWarp;

    // A travel programme replaces stationary work. Delayed movement commands
    // cancel mining only when they physically reach the fleet.
    fleet.task = FleetTask::None; fleet.recoveryTarget=0;
    fleet.arrivalAction = active_arrival_action(program.arrivalAction);
    fleet.waypointQueue = program.queuedWaypoints;
    fleet.repeatOrders = program.repeatOrders;
    fleet.targetFleet = program.targetFleet;
    fleet.routeTemplate.clear();
    if (program.repeatOrders) {
        fleet.routeTemplate.reserve(1 + program.queuedWaypoints.size());
        fleet.routeTemplate.push_back({
            program.destination, requestedWarp, program.arrivalAction, program.targetFleet});
        fleet.routeTemplate.insert(
            fleet.routeTemplate.end(), program.queuedWaypoints.begin(), program.queuedWaypoints.end());
    }

    Position resolvedDestination = program.destination;
    if (program.targetFleet != 0) {
        const auto target = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
            return candidate.id == program.targetFleet && candidate.owner == fleet.owner;
        });
        if (target != state.fleets.end()) resolvedDestination = target->position;
    }

    if (program.targetFleet != 0) {
        fleet.destination = resolvedDestination;
    } else if (same_position(fleet.position, resolvedDestination)) {
        if (fleet.arrivalAction) {
            fleet.destination = resolvedDestination;
        } else {
            fleet.destination.reset();
            activate_next_waypoint(state, fleet);
        }
    } else {
        fleet.destination = resolvedDestination;
    }
    return true;
}

bool apply_task_program(GameState& state, Fleet& fleet, FleetTask task, UnknownObjectId recoveryTarget=0)
{
    if(recoveryTarget>0x7fffffffU || (task!=FleetTask::RecoverSample && recoveryTarget))return false;
    if (task == FleetTask::None) {
        fleet.task = FleetTask::None; fleet.recoveryTarget=0;
        pause_probe(fleet); fleet.visitor = {};
        return true;
    }
    if (task != FleetTask::RemoteMining) {
        if (!strategic_task_available(state, fleet, task)) return false;
        fleet.task = task; fleet.recoveryTarget=task==FleetTask::RecoverSample?recoveryTarget:0;
        pause_probe(fleet); fleet.visitor = {};
        return true;
    }
    if (fleet.destination || fleet.targetFleet != 0
        || !fleet.waypointQueue.empty()) return false;

    if (!fleet_can_remote_mine(state, fleet)) return false;

    const auto atMiningSite = std::any_of(
        state.planets.begin(), state.planets.end(), [&](const Planet& planet) {
            const auto* star = find_star(state, planet.star);
            return remote_mining_site_available(state, fleet.owner, planet)
                && star && same_position(star->position, fleet.position);
        });
    if (!atMiningSite) return false;
    pause_probe(fleet); fleet.visitor = {};
    fleet.task = FleetTask::RemoteMining; fleet.recoveryTarget=0;
    return true;
}

FleetTelemetry authoritative_snapshot(const GameState& state, const Fleet& fleet, std::uint64_t observedTurn)
{
    FleetTelemetry result;
    result.observedTurn = observedTurn;
    result.position = fleet.position;
    result.destination = fleet.destination;
    result.warp = fleet.warp;
    result.fuel = fleet.fuel;
    result.damagePercent = fleet.damagePercent;
    result.electronics = fleet.electronics;
    result.battlePlan = fleet.battlePlan;
    result.outpost = fleet.outpost;
    result.orbitalBase = fleet.orbitalBase;
    result.mobileBase = fleet.mobileBase;
    result.lastMovedTurn = fleet.lastMovedTurn;
    result.lastServiceTurn = fleet.lastServiceTurn;
    result.colonists = fleet.colonists;
    result.arrivalAction = fleet.arrivalAction;
    result.waypointQueue = fleet.waypointQueue;
    result.minerals = fleet.minerals;
    result.scienceSamples = fleet.scienceSamples;
    result.xenocrystal = fleet.xenocrystal;
    result.visitor = fleet.visitor;
    result.probe = fleet.probe; result.probe.surveys.clear();
    result.task = fleet.task; result.recoveryTarget=fleet.task==FleetTask::RecoverSample?fleet.recoveryTarget:0;
    result.repeatOrders = fleet.repeatOrders;
    result.routeTemplate = fleet.routeTemplate;
    result.ships = fleet_ship_stacks(fleet);
    result.targetFleet = fleet.targetFleet;
    result.processedProgramSequence = fleet.processedProgramSequence;
    return result;
}

bool projection_needs_arrival_outcome(const FleetArrivalAction& action)
{
    return action.kind==FleetArrivalActionKind::TransitStargate
        || action.kind==FleetArrivalActionKind::ScrapFleet
        || action.kind==FleetArrivalActionKind::BroadcastDecoy
        || (action.kind==FleetArrivalActionKind::LoadMinerals && action.mineralMinimum)
        || action.kind==FleetArrivalActionKind::UnloadTransportStop
        || (action.kind==FleetArrivalActionKind::UnloadTransportLine && (action.destinationTarget || action.transportDestinationFleet));
}

void activate_next_predicted_waypoint(
    Position position,
    std::optional<Position>& destination,
    std::uint8_t& warp,
    std::vector<FleetWaypoint>& queue,
    bool repeatOrders,
    const std::vector<FleetWaypoint>& routeTemplate, bool& outcomePending)
{
    if (!destination && queue.empty() && repeatOrders) queue = routeTemplate;
    while (!destination && !queue.empty()) {
        const auto waypoint = queue.front();
        queue.erase(queue.begin());
        warp = waypoint.warp;
        outcomePending = projection_needs_arrival_outcome(waypoint.arrivalAction);
        if (outcomePending || !same_position(position, waypoint.destination)) {
            destination = waypoint.destination;
            return;
        }
    }
}

Position project_from_telemetry(const FleetTelemetry& telemetry, std::uint64_t age)
{
    if (telemetry.outpost != OutpostKind::None) return telemetry.position;
    constexpr double epsilon = 0.000001;
    Position position = telemetry.position;
    auto destination = telemetry.destination;
    auto warp = telemetry.warp;
    auto queue = telemetry.waypointQueue;
    bool outcomePending = telemetry.arrivalAction && projection_needs_arrival_outcome(*telemetry.arrivalAction);

    for (std::uint64_t turn = 0; turn < age; ++turn) {
        if (!destination) {
            activate_next_predicted_waypoint(
                position, destination, warp, queue, telemetry.repeatOrders, telemetry.routeTemplate, outcomePending);
            if (!destination) break;
        }

        const auto remaining = distance_between(position, *destination);
        const auto maximumDistance = warp_distance(warp);
        if (remaining <= epsilon || maximumDistance <= epsilon) {
            position = *destination;
            if (outcomePending) break; // Geometry cannot confirm gate transit or fulfillment of a cargo policy.
            destination.reset();
            activate_next_predicted_waypoint(
                position, destination, warp, queue, telemetry.repeatOrders, telemetry.routeTemplate, outcomePending);
            continue;
        }

        if (maximumDistance >= remaining - epsilon) {
            position = *destination;
            if (outcomePending) break; // Geometry cannot confirm gate transit or fulfillment of a cargo policy.
            destination.reset();
            activate_next_predicted_waypoint(
                position, destination, warp, queue, telemetry.repeatOrders, telemetry.routeTemplate, outcomePending);
        } else {
            const auto fraction = maximumDistance / remaining;
            position.x += (destination->x - position.x) * fraction;
            position.y += (destination->y - position.y) * fraction;
        }
    }

    return position;
}

} // namespace

struct CommunicationQueryScope::Impl {
    CommunicationQueryFrame frame;
};

CommunicationQueryScope::CommunicationQueryScope(const GameState& state, bool cacheQueries)
    : impl_(std::make_unique<Impl>())
{
    auto& frame = impl_->frame;
    frame.state = &state;
    frame.enabled = cacheQueries && (!communicationQueries || communicationQueries->enabled);
    frame.previous = communicationQueries;
    communicationQueries = &frame;
}

CommunicationQueryScope::~CommunicationQueryScope()
{
    auto** link = &communicationQueries;
    while (*link && *link != &impl_->frame) link = &(*link)->previous;
    if (*link) *link = impl_->frame.previous;
}

bool fleet_route_tasks_valid(const FleetRouteProgram& program)
{
    return route_tasks_valid(program, nullptr);
}

bool fleet_route_has_distinct_destinations(const GameState* map, Position first,
    const FleetArrivalAction& firstAction, FleetId firstTarget, const std::vector<FleetWaypoint>& remaining)
{
    const auto endpoint = [map](Position position, const FleetArrivalAction& action) -> std::optional<Position> {
        if (action.kind != FleetArrivalActionKind::TransitStargate) return position;
        const auto* planet = map ? find_planet(*map, action.gateDestination) : nullptr;
        const auto* star = planet ? find_star(*map, planet->star) : nullptr;
        if (star) return star->position;
        return std::nullopt;
    };
    const auto firstEndpoint = endpoint(first, firstAction);
    return std::any_of(remaining.begin(), remaining.end(), [&](const FleetWaypoint& waypoint) {
        // A repeating route can fly back to an entrance after working at its exit.
        if (firstTarget != waypoint.targetFleet || !same_position(first, waypoint.destination)) return true;
        const auto nextEndpoint = endpoint(waypoint.destination, waypoint.arrivalAction);
        return !firstEndpoint || !nextEndpoint || !same_position(*firstEndpoint, *nextEndpoint);
    });
}

namespace {
constexpr double kInterferedSlowLinkReach = 3 * kCommunicationSignalSpeed;

CommunicationRoute route_with_interference(const GameState& state, PlayerId player, Position position,
    std::uint64_t atTurn, const FastLinkInterference& interference)
{
    std::vector<CommunicationField> temporary;
    const auto& fields = communication_fields(state, player, atTurn, interference, temporary);
    const auto jamDelay = communication_jamming_delay(state, player, position, atTurn);
    const bool sourceJammed = interference.blocks(position);
    const auto slowRoute = [&](Position transmitter, Position receiver, double gap) {
        const auto propagation = std::max(1U, static_cast<std::uint32_t>(std::ceil(gap / kCommunicationSignalSpeed)));
        const bool weakReception = gap > kInterferedSlowLinkReach
            && (interference.blocks(transmitter) || interference.blocks(receiver));
        return CommunicationRoute{SignalChannel::Slow, transmitter, receiver, propagation,
            jamDelay + std::uint32_t(weakReception)};
    };

    // At headquarters the ship and colony exchange data locally, without a fast hop.
    if (sourceJammed && std::any_of(fields.begin(), fields.end(), [&](const auto& field) {
            return field.capital && same_position(position, field.position);
        })) return {SignalChannel::Fast, position, position, 0, jamDelay};

    // The capital's receiver still anchors slow routes while jammed. Use the
    // legacy fallback only when the capital has no radar field at all.
    // Ship-only combat scenarios resolve onboard orders locally.
    if (std::none_of(fields.begin(), fields.end(), [](const CommunicationField& field) {
            return field.capital;
        })) {
        const bool hasColony = std::any_of(state.planets.begin(), state.planets.end(),
            [&](const Planet& planet) { return planet.owner == player && total_colony_population(planet) > 0; });
        Position capital=position;
        for(const auto& p:state.planets) if(p.owner==player && total_colony_population(p))
            if(const auto* star=find_star(state,p.star)) { capital=star->position; if(p.homeworld) break; }
        return hasColony ? slowRoute(position, capital, distance_between(position, capital))
            : CommunicationRoute{SignalChannel::Fast, position, capital, 0, jamDelay};
    }

    // A position inside any field connected to a colony root belongs to the
    // instantaneous empire mesh.
    if (!sourceJammed) for (const auto& field : fields) {
        if (field.connected && inside_field(position, field)) return {SignalChannel::Fast, position, field.position, 0, jamDelay};
    }

    // A detached scanner island still communicates instantaneously inside its
    // own component. Find all physical transceivers belonging to the source
    // island and to the colony-rooted mesh, then use the shortest real
    // point-to-point subspace hop. Scanner radii never subtract from this distance:
    // there is no receiver on the imaginary surface of a sensor field.
    const auto sourceComponent = sourceJammed ? std::vector<bool>{} : field_component_containing(fields, position);
    std::vector<Position> sourceTransceivers{position};
    std::vector<Position> connectedTransceivers;

    for (const auto& planet : state.planets) {
        if (planet.owner != player || total_colony_population(planet) == 0 || planet.radar == PlanetaryRadarLevel::None) continue;
        const auto* star = find_star(state, planet.star);
        if (!star) continue;
        const bool fastEnabled = !interference.blocks(star->position);
        if (planet.homeworld || (fastEnabled
            && std::any_of(fields.begin(), fields.end(), [&](const CommunicationField& field) {
                return field.connected && inside_field(star->position, field);
            }))) connectedTransceivers.push_back(star->position);
        if (!sourceJammed && fastEnabled && inside_component(star->position, fields, sourceComponent))
            sourceTransceivers.push_back(star->position);
    }
    for (const auto& fleet : state.fleets) {
        if (fleet.owner != player || !fleet_transmits(fleet,atTurn) || interference.blocks(fleet.position)) continue;
        const auto inConnectedMesh = std::any_of(
            fields.begin(), fields.end(), [&](const CommunicationField& field) {
                return field.connected && inside_field(fleet.position, field);
            });
        if (inConnectedMesh) connectedTransceivers.push_back(fleet.position);
        if (!sourceJammed && inside_component(fleet.position, fields, sourceComponent)) {
            sourceTransceivers.push_back(fleet.position);
        }
    }

    Position transmitter=position, receiverPosition=position;
    double nearest = std::numeric_limits<double>::infinity();
    for (const auto source : sourceTransceivers) {
        for (const auto receiver : connectedTransceivers) {
            const auto gap = distance_between(source, receiver);
            if (gap < nearest - 1e-6 || (std::abs(gap-nearest)<=1e-6
                && std::tuple{source.x,source.y,receiver.x,receiver.y}
                    < std::tuple{transmitter.x,transmitter.y,receiverPosition.x,receiverPosition.y})) {
                nearest=gap; transmitter=source; receiverPosition=receiver;
            }
        }
    }
    if (!std::isfinite(nearest)) return slowRoute(position, position, 0);
    if (!sourceJammed && nearest <= 0.000001 && !interference.blocks(receiverPosition))
        return {SignalChannel::Fast, transmitter, receiverPosition, 0, jamDelay};

    return slowRoute(transmitter, receiverPosition, nearest);
}
} // namespace

CommunicationRoute communication_route(const GameState& state, PlayerId player, Position position, std::uint64_t atTurn)
{
    if (!atTurn) atTurn = state.turn;
    FastLinkInterference temporary;
    return route_with_interference(state, player, position, atTurn, fast_interference(state, player, atTurn, temporary));
}

bool fast_communication_jammed_at(const GameState& state, PlayerId player, Position position, std::uint64_t atTurn)
{
    FastLinkInterference temporary;
    return fast_interference(state, player, atTurn ? atTurn : state.turn, temporary).blocks(position);
}

std::uint32_t communication_delay_turns(const GameState& state, PlayerId player, Position position, std::uint64_t atTurn)
{
    // An available capital radio needs no graph search. Packet emission still
    // uses the full route to retain the physical transmitter and receiver.
    if (!atTurn) atTurn = state.turn;
    FastLinkInterference temporary;
    const auto& interference = fast_interference(state, player, atTurn, temporary);
    for (const auto& planet : state.planets) {
        if (planet.owner != player || !planet.homeworld || total_colony_population(planet) == 0
            || planet.radar == PlanetaryRadarLevel::None) continue;
        const auto* star = find_star(state, planet.star);
        if (star && distance_between(position, star->position) <= planetary_radar_range(planet.radar)
            && (same_position(position, star->position)
                || (!interference.blocks(star->position) && !interference.blocks(position))))
            return communication_jamming_delay(state, player, position, atTurn);
    }
    const auto route = route_with_interference(state, player, position, atTurn, interference);
    return route.propagationTurns+route.receiverDelay;
}

namespace {
void record_pulse(GameState& state, PlayerId owner, Position position, std::uint64_t turn, SignalChannel channel,
    SignalActivity activity = SignalActivity::RadioTraffic, FleetId scanner = 0)
{
    if (!find_player(state,owner)) return;
    const auto batch = std::find_if(state.emissions.begin(), state.emissions.end(), [&](const auto& p) {
        return !p.decoyOnly && p.owner==owner && p.emittedTurn==turn && p.channel==channel && same_position(p.position,position);
    });
    if (batch != state.emissions.end()) {
        // Sources share a yearly channel batch. Freeze it once any receiver
        // has intercepted it, including reports created during interception.
        if (batch->receipts.empty())
            batch->activity = SignalActivity(std::uint8_t(batch->activity) | std::uint8_t(activity));
        return;
    }
    EmissionPulse pulse; pulse.id=state.nextEmissionId++; pulse.owner=owner;
    pulse.position=position; pulse.emittedTurn=turn; pulse.channel=channel;
    pulse.fleet = scanner;
    pulse.activity = activity;
    // Preserve a pulse through every currently fitted receiver's possible reach.
    // This bounds host storage without querying a future target or its position.
    pulse.maximumRange=2*kColonySensorRange;
    for(const auto& f:state.fleets) {
        pulse.maximumRange=std::max(pulse.maximumRange,2*fleet_sensor_range(state,f));
        if(f.owner==owner && same_position(f.position,position) && fleet_transmits(f,turn)) {
            if(!pulse.fleet || f.id<pulse.fleet) pulse.fleet=f.id;
            if(f.electronics.deception) {
                double strength=0;
                for(const auto& stack:fleet_ship_stacks(f)) if(const auto* d=find_ship_design(state,stack.design)) {
                    double remaining=1;
                    for(auto c:d->components) remaining*=1-std::clamp(component_spec(c).jammingPercent/100,0.0,1.0);
                    strength=std::max(strength,1-remaining);
                }
                pulse.deceptionStrength=std::max(pulse.deceptionStrength,std::min(0.95,strength));
            }
        }
    }
    for(const auto& p:state.planets) if(p.owner==owner && total_colony_population(p))
        if(const auto* star=find_star(state,p.star); star && same_position(star->position,position)) {
            pulse.colony=p.id; pulse.fleet=0; pulse.deceptionStrength=0; break;
        }
    state.emissions.push_back(std::move(pulse));
}
}
void detail::record_dispatched_report(
    GameState& state, PlayerId owner, Position position, std::uint64_t turn, const CommunicationRoute& route)
{
    if(!same_position(route.transmitter,position)) record_pulse(state,owner,position,turn,SignalChannel::Fast);
    record_pulse(state,owner,route.transmitter,turn,route.channel);
}
void record_report_transmission(GameState& state,PlayerId owner,Position position,std::uint64_t turn,FleetId observer)
{
    if(held_report_source(state,owner,position,turn,observer)) return;
    detail::record_dispatched_report(state, owner, position, turn, communication_route(state, owner, position, turn));
}
void record_scan_transmission(GameState& state, const Fleet& fleet, std::uint64_t turn)
{
    record_pulse(state, fleet.owner, fleet.position, turn, SignalChannel::Fast, SignalActivity::ActiveElectronics, fleet.id);
}
namespace {
std::uint32_t dispatch_command_delay(GameState& state, PlayerId owner, Position target, std::uint64_t turn)
{
    const auto route = communication_route(state, owner, target, turn);
    // Commands originate at the actual connected endpoint, never at their silent receiver.
    if (std::any_of(state.planets.begin(), state.planets.end(), [&](const auto& planet) {
            return planet.owner == owner && planet.homeworld && total_colony_population(planet);
        }))
        record_pulse(state, owner, route.receiver, turn, route.channel);
    return route.propagationTurns + route.receiverDelay;
}
} // namespace

void record_command_transmission(GameState& state, PlayerId owner, Position target, std::uint64_t turn)
{
    dispatch_command_delay(state, owner, target, turn);
}

std::uint64_t dispatch_report_delivery_turn(GameState& state,PlayerId owner,Position source,std::uint64_t turn,FleetId observer)
{
    if (held_report_source(state, owner, source, turn, observer)) return kAwaitingTransmission;
    const auto route = communication_route(state, owner, source, turn);
    detail::record_dispatched_report(state, owner, source, turn, route);
    return turn + route.propagationTurns + route.receiverDelay;
}

bool fleet_has_instant_link(const GameState& state, const Fleet& fleet)
{
    return fleet_can_share_reports(state, fleet, state.turn)
        && communication_delay_turns(state, fleet.owner, fleet.position) == 0;
}

bool unreported_orbital_ship(const GameState& state, const Fleet& fleet)
{
    return fleet.orbitalShipyardBirth && !fleet.telemetry.observedTurn && !fleet_has_instant_link(state,fleet);
}

FleetTelemetry confirmed_fleet_telemetry(const GameState& state, const Fleet& fleet)
{
    if (fleet.telemetry.observedTurn != 0) return fleet.telemetry;
    if (fleet_has_instant_link(state, fleet)) return authoritative_snapshot(state, fleet, state.turn);
    return {};
}

namespace {

// Reading a timestamp must not copy the route, cargo and ship stacks. Match
// confirmed_fleet_telemetry for legacy fleets without an explicit manifest.
std::uint64_t telemetry_turn(const GameState& state, const Fleet& fleet)
{
    if (fleet.telemetry.observedTurn) return fleet.telemetry.observedTurn;
    return fleet_has_instant_link(state, fleet) ? state.turn : 0;
}

const ReconContact* newer_radar_contact(const GameState& state, const Fleet& fleet, std::uint64_t observed)
{
    const auto* player = find_player(state, fleet.owner);
    if (!player || observed >= state.turn) return nullptr;
    for (const auto& contact : player->friendlyFleetContacts)
        if (contact.fleet == fleet.id && !contact.lost && contact.deliveryTurn <= state.turn
            && contact.lastSeenTurn <= state.turn && contact.lastSeenTurn > observed)
            return &contact;
    return nullptr;
}

Position reported_position(const GameState& state, const Fleet& fleet, const FleetTelemetry& telemetry)
{
    if (const auto* contact = newer_radar_contact(state, fleet, telemetry.observedTurn)) return contact->position;
    const auto age = state.turn > telemetry.observedTurn ? state.turn - telemetry.observedTurn : 0;
    return project_from_telemetry(telemetry, age);
}

} // namespace

std::uint64_t fleet_telemetry_age(const GameState& state, const Fleet& fleet)
{
    const auto observed = telemetry_turn(state, fleet);
    return state.turn > observed ? state.turn - observed : 0;
}

Position projected_fleet_position(const GameState& state, const Fleet& fleet)
{
    if (fleet.telemetry.observedTurn) return reported_position(state, fleet, fleet.telemetry);
    return reported_position(state, fleet, confirmed_fleet_telemetry(state, fleet));
}

std::optional<ReconContact> fleet_radar_position(const GameState& state, const Fleet& fleet)
{
    if (const auto* contact = newer_radar_contact(state, fleet, telemetry_turn(state, fleet))) return *contact;
    return {};
}

std::uint64_t fleet_position_age(const GameState& state, const Fleet& fleet)
{
    auto observed = telemetry_turn(state, fleet);
    if (const auto* contact = newer_radar_contact(state, fleet, observed)) observed = contact->lastSeenTurn;
    return state.turn > observed ? state.turn - observed : 0;
}

std::vector<Fleet> missing_fleet_contacts(const GameState& state, PlayerId player)
{
    auto contacts = wormhole_missing_contacts(state, player);
    for (const auto& loss : state.pendingFleetLossContacts)
        if (loss.lastContact.owner == player && loss.deliveryTurn > state.turn
            && !unreported_orbital_ship(state,loss.lastContact))
            contacts.push_back(fleet_player_view(state, loss.lastContact));
    return contacts;
}

const SentFleetProgram* unconfirmed_fleet_program(const GameState& state, const Fleet& reported)
{
    const auto sent = state.sentFleetPrograms.find({reported.owner, reported.id});
    return sent != state.sentFleetPrograms.end() && sent->second.sequence > reported.telemetry.processedProgramSequence
        ? &sent->second : nullptr;
}

Fleet fleet_player_view(const GameState& state, const Fleet& fleet)
{
    for (const auto& transit : state.wormholeTransits) {
        if (transit.lastContact.id == fleet.id && transit.lastContact.owner == fleet.owner
            && &fleet != &transit.lastContact && fleet.telemetry.observedTurn < transit.enteredTurn
            && transit.status != WormholeTransitStatus::EmergenceConfirmed
            && transit.status != WormholeTransitStatus::PresumedLost)
            return fleet_player_view(state, transit.lastContact);
    }
    auto telemetry = confirmed_fleet_telemetry(state, fleet);
    Fleet view = fleet;
    view.position = reported_position(state, fleet, telemetry);
    view.destination = telemetry.destination;
    view.warp = telemetry.warp;
    view.fuel = telemetry.fuel;
    view.damagePercent = telemetry.damagePercent;
    view.electronics = telemetry.electronics;
    view.battlePlan = telemetry.battlePlan;
    view.appliedBattlePlanSequence = 0;
    view.battlePlansInTransit.clear();
    view.outpost = telemetry.outpost;
    view.orbitalBase = telemetry.orbitalBase;
    view.mobileBase = telemetry.mobileBase;
    view.lastMovedTurn = telemetry.lastMovedTurn;
    view.flightSignature = {};
    view.lastServiceTurn = telemetry.lastServiceTurn;
    view.colonists = telemetry.colonists;
    view.arrivalAction = telemetry.arrivalAction;
    view.waypointQueue = telemetry.waypointQueue;
    view.minerals = telemetry.minerals;
    view.scienceSamples = telemetry.scienceSamples;
    view.xenocrystal = telemetry.xenocrystal;
    view.visitor = telemetry.visitor;
    view.probe = telemetry.probe; view.probe.surveys.clear();
    view.task = telemetry.task; view.recoveryTarget=telemetry.recoveryTarget;
    view.repeatOrders = telemetry.repeatOrders;
    view.routeTemplate = telemetry.routeTemplate;
    view.targetFleet = telemetry.targetFleet;
    view.processedProgramSequence = telemetry.processedProgramSequence;
    if (!telemetry.ships.empty()) { view.ships = telemetry.ships; view.design = view.ships.front().design; }
    view.orbitalShipyardBirth = false;
    view.pendingCommands.clear();
    view.mobileGate.reset();
    view.telemetry = std::move(telemetry); view.telemetry.probe.surveys.clear();
    view.telemetryInTransit.clear();
    return view;
}

namespace {

std::uint64_t remember_sent_program(GameState& state, PlayerId owner, FleetId fleet,
    const FleetRouteProgram& route, std::optional<FleetTask> task)
{
    if (!fleet || !find_player(state, owner)) return 0;
    auto& sent = state.sentFleetPrograms[{owner, fleet}];
    if (sent.sequence == std::numeric_limits<std::uint64_t>::max()) return 0;
    sent.route = route;
    sent.task = task;
    return ++sent.sequence;
}

} // namespace

bool submit_fleet_route_command(
    GameState& state,
    PlayerId player,
    FleetId fleetId,
    Position destination,
    std::uint8_t warp,
    FleetArrivalAction arrivalAction,
    const std::vector<FleetWaypoint>& queuedWaypoints,
    bool repeatOrders,
    FleetId targetFleet,
    bool clearRoute,
    bool recordSenderIntent)
{
    FleetRouteProgram program{
        destination, warp, arrivalAction, queuedWaypoints, false, repeatOrders, targetFleet};
    if (!route_tasks_valid(program, &state)) return false;
    std::uint64_t sequence{};
    if (recordSenderIntent) {
        auto sent = program;
        sent.clearRoute = clearRoute;
        sequence = remember_sent_program(state, player, fleetId, sent, {});
    }
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
        return candidate.id == fleetId && candidate.owner == player;
    });
    if (fleet == state.fleets.end()) return false;

    // A rejection or immediate application is reported with the next manifest.
    // A deferred command reports processing once its packet actually arrives.
    const auto previous = fleet->processedProgramSequence;
    fleet->processedProgramSequence = std::max(previous, sequence);
    if (!route_work_equipment_valid(state, *fleet, program)) return false;
    const auto knownFleet = fleet_player_view(state, *fleet);
    const auto bindRecovery=[&](FleetArrivalAction& action,Position point) {
        if(action.kind!=FleetArrivalActionKind::RecoverSample)return true;
        if(!action.recoveryTarget)action.recoveryTarget=science_recovery_target(state,player,point);
        return action.recoveryTarget && sample_observation_received(state,player,action.recoveryTarget);
    };
    if(!bindRecovery(program.arrivalAction,program.destination))return false;
    for(auto& waypoint:program.queuedWaypoints)if(!bindRecovery(waypoint.arrivalAction,waypoint.destination))return false;
    if (!fleet_work_order_error(state, knownFleet, program.destination, program.arrivalAction).empty()
        || std::any_of(program.queuedWaypoints.begin(), program.queuedWaypoints.end(), [&](const auto& waypoint) {
            return !fleet_work_order_error(state, knownFleet, waypoint.destination, waypoint.arrivalAction).empty();
        })) return false;
    const auto validTarget = [&](FleetId candidateId) {
        if (candidateId == 0) return true;
        return candidateId != fleetId
            && std::any_of(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
                return candidate.id == candidateId && candidate.owner == player;
            });
    };
    const auto knownEntry = [&](Position position, const FleetArrivalAction& action) {
        if (action.kind == FleetArrivalActionKind::TransitStargate) {
            const auto* source = find_planet(state, action.gateSource);
            const auto* star = source ? find_star(state, source->star) : nullptr;
            const auto* destination = find_planet(state, action.gateDestination);
            // The intent must name received systems, but newly received loss of
            // a fitting must not silently discard a programme authored earlier.
            // Physical ownership/fittings are checked locally at every attempt.
            return star && destination && same_position(position, star->position)
                && survey_level(state,player,source->star)>=SurveyLevel::OrbitalSurvey
                && survey_level(state,player,destination->star)>=SurveyLevel::OrbitalSurvey;
        }
        if (action.kind != FleetArrivalActionKind::EnterWormhole) return true;
        const auto* knowledge = known_wormhole(state, player, action.wormholeEndpoint);
        return knowledge && !knowledge->collapsed && knowledge->stability != WormholeStability::Unknown;
    };
    if (!knownEntry(destination, arrivalAction) || std::any_of(queuedWaypoints.begin(), queuedWaypoints.end(),
        [&](const auto& waypoint) { return !knownEntry(waypoint.destination, waypoint.arrivalAction); })) return false;
    if (!validTarget(targetFleet)
        || std::any_of(queuedWaypoints.begin(), queuedWaypoints.end(),
            [&](const FleetWaypoint& waypoint) { return !validTarget(waypoint.targetFleet); })) {
        return false;
    }
    const auto visiblePosition = projected_fleet_position(state, *fleet);
    program.clearRoute = clearRoute || (targetFleet == 0 && same_position(destination, visiblePosition)
        && arrivalAction.kind == FleetArrivalActionKind::None
        && queuedWaypoints.empty());
    const auto requestedWarp = warp == 0 ? fleet->warp : warp;
    if (!program.clearRoute && !fleet_warp_valid(state, *fleet, requestedWarp)) return false;
    if (std::any_of(queuedWaypoints.begin(), queuedWaypoints.end(),
            [&](const FleetWaypoint& waypoint) { return !fleet_warp_valid(state, *fleet, waypoint.warp); })) {
        return false;
    }

    const auto delay = dispatch_command_delay(state, player, fleet->position, state.turn);
    if (delay == 0) {
        if (program.clearRoute) cancel_pending_fleet_commands(*fleet);
        return apply_route_program(state, *fleet, program);
    }

    fleet->processedProgramSequence = previous;
    fleet->pendingCommands.push_back(PendingFleetCommand{
        state.turn,
        state.turn + delay,
        std::move(program),
    });
    fleet->pendingCommands.back().programSequence = sequence;
    return true;
}

bool submit_fleet_task_command(
    GameState& state,
    PlayerId player,
    FleetId fleetId,
    FleetTask task, UnknownObjectId recoveryTarget, bool recordSenderIntent)
{
    if(recoveryTarget>0x7fffffffU || (task!=FleetTask::RecoverSample && recoveryTarget))return false;
    const auto sequence = recordSenderIntent ? remember_sent_program(state, player, fleetId, {}, task) : 0;
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(), [&](const Fleet& candidate) {
        return candidate.id == fleetId && candidate.owner == player;
    });
    if (fleet == state.fleets.end()) return false;
    const auto previous = fleet->processedProgramSequence;
    fleet->processedProgramSequence = std::max(previous, sequence);
    if(task==FleetTask::RecoverSample) {
        const auto known=fleet_player_view(state,*fleet);
        if(!recoveryTarget)recoveryTarget=known.task==FleetTask::RecoverSample && known.recoveryTarget
            ? known.recoveryTarget : science_recovery_target(state,player,known.position);
        if(!recoveryTarget || !sample_observation_received(state,player,recoveryTarget))return false;
    }

    const auto delay = dispatch_command_delay(state, player, fleet->position, state.turn);
    if (delay == 0) return apply_task_program(state, *fleet, task, recoveryTarget);

    fleet->processedProgramSequence = previous;
    fleet->pendingCommands.push_back(PendingFleetCommand{
        state.turn,
        state.turn + delay,
        {},
        task,
    });
    fleet->pendingCommands.back().recoveryTarget=recoveryTarget;
    fleet->pendingCommands.back().programSequence = sequence;
    return true;
}

bool submit_battle_plan_command(GameState& state, PlayerId player, FleetId id, FleetBattlePlan plan)
{
    const auto fleet = std::find_if(state.fleets.begin(), state.fleets.end(),
        [&](const auto& candidate) { return candidate.id == id && candidate.owner == player; });
    if (fleet == state.fleets.end() || !fleet_battle_plan_valid(plan)) return false;
    auto sequence = fleet->appliedBattlePlanSequence;
    for (const auto& pending : fleet->battlePlansInTransit)
        sequence = std::max(sequence, pending.sequence);
    if (sequence == std::numeric_limits<std::uint64_t>::max()) return false;

    const auto delay = dispatch_command_delay(state, player, fleet->position, state.turn);
    if (!delay) {
        fleet->battlePlan = plan;
        fleet->appliedBattlePlanSequence = sequence + 1;
    } else {
        fleet->battlePlansInTransit.push_back({plan, state.turn + delay, sequence + 1});
    }
    return true;
}

void cancel_pending_fleet_commands(Fleet& fleet)
{
    for (const auto& pending : fleet.pendingCommands)
        fleet.processedProgramSequence = std::max(fleet.processedProgramSequence, pending.programSequence);
    fleet.pendingCommands.clear();
}

void deliver_due_fleet_commands(GameState& state)
{
    for (auto& fleet : state.fleets) {
        if (fleet.electronics.resumeTurn && state.turn >= fleet.electronics.resumeTurn) fleet.electronics = {};
        // A flight-program Stop leaves plan updates in transit. A slow
        // update can be overtaken by a more recent transmission.
        std::erase_if(fleet.battlePlansInTransit, [&](const auto& pending) {
            if (pending.deliveryTurn > state.turn) return false;
            if (pending.sequence > fleet.appliedBattlePlanSequence) {
                fleet.battlePlan = pending.plan;
                fleet.appliedBattlePlanSequence = pending.sequence;
            }
            return true;
        });
        std::stable_sort(fleet.pendingCommands.begin(), fleet.pendingCommands.end(),
            [](const PendingFleetCommand& lhs, const PendingFleetCommand& rhs) {
                if (lhs.deliveryTurn != rhs.deliveryTurn) return lhs.deliveryTurn < rhs.deliveryTurn;
                return lhs.issuedTurn < rhs.issuedTurn;
            });

        std::optional<std::uint64_t> stoppedThrough;
        std::uint64_t stoppedDelivery{};
        std::size_t processed = 0;
        for (const auto& pending : fleet.pendingCommands) {
            if (pending.deliveryTurn > state.turn) break;
            ++processed;
            fleet.processedProgramSequence = std::max(fleet.processedProgramSequence, pending.programSequence);
            // Equal-year, equal-arrival packets retain stable issue order:
            // a later Resume/route in that batch must survive its earlier Stop.
            // Older/overtaken packets still cannot revive a stopped programme.
            if (stoppedThrough && (pending.issuedTurn < *stoppedThrough
                || (pending.issuedTurn == *stoppedThrough && pending.deliveryTurn != stoppedDelivery))) continue;
            if (pending.orbitalBase) {
                apply_orbital_base_command(state, fleet, *pending.orbitalBase);
            }
            else if (pending.visitor) {
                apply_visitor_command(state, fleet, *pending.visitor);
                if (!pending.visitor->track.id) { stoppedThrough = pending.issuedTurn; stoppedDelivery = pending.deliveryTurn; }
            }
            else if (pending.probe) {
                apply_probe_command(state, fleet, *pending.probe);
                if (pending.probe->action == ProbeAction::Stop) { stoppedThrough = pending.issuedTurn; stoppedDelivery = pending.deliveryTurn; }
            }
            else if (pending.mobileBase) {
                if (mobile_base_dock(state, fleet) || mobile_base_gate(state, fleet)) fleet.mobileBase = *pending.mobileBase;
            }
            else if (pending.mobileGate) { fleet.mobileGate = pending.mobileGate; }
            else if (pending.electronics) {
                const auto& e = *pending.electronics;
                apply_electronics_program(fleet,e.resumeTurn && e.resumeTurn <= state.turn ? ElectronicsProgram{} : e);
            }
            else if (pending.task) apply_task_program(state, fleet, *pending.task, pending.recoveryTarget);
            else {
                apply_route_program(state, fleet, pending.program);
                if (pending.program.clearRoute) { stoppedThrough = pending.issuedTurn; stoppedDelivery = pending.deliveryTurn; }
            }
        }
        fleet.pendingCommands.erase(fleet.pendingCommands.begin(), fleet.pendingCommands.begin() + processed);
        std::erase_if(fleet.pendingCommands, [&](const PendingFleetCommand& pending) {
            if (!stoppedThrough || pending.issuedTurn > *stoppedThrough) return false;
            fleet.processedProgramSequence = std::max(fleet.processedProgramSequence, pending.programSequence);
            return true;
        });
    }
}

void deliver_due_fleet_telemetry(GameState& state)
{
    const auto deliver = [&](Fleet& fleet) {
        for (const auto& packet : fleet.telemetryInTransit) {
            if (packet.deliveryTurn > state.turn) continue;
            if (packet.telemetry.observedTurn >= fleet.telemetry.observedTurn) {
                fleet.telemetry = packet.telemetry;
            }
        }
        std::erase_if(fleet.telemetryInTransit, [&](const PendingFleetTelemetry& packet) {
            return packet.deliveryTurn <= state.turn;
        });
    };
    for (auto& fleet : state.fleets) deliver(fleet);
    // A lost physical source cannot recall packets that were already sent.
    // Keep updating its last known contact until the loss report itself arrives.
    for (auto& loss : state.pendingFleetLossContacts) deliver(loss.lastContact);
}

void publish_fleet_telemetry(GameState& state, std::uint64_t observationTurn)
{
    for (const auto& station : state.orbitalStations) {
        if (!station_area_jammer_active(station)) continue;
        const auto* planet = find_planet(state, station.planet);
        if (const auto* star = planet ? find_star(state, planet->star) : nullptr)
            record_pulse(state, station.owner, star->position, observationTurn, SignalChannel::Fast, SignalActivity::ActiveElectronics);
    }
    // Resolve every transmitting fleet against one immutable radio network.
    // End the scope before appending pulses or changing any manifests.
    std::vector<std::pair<Fleet*, CommunicationRoute>> transmissions;
    transmissions.reserve(state.fleets.size());
    {
        const CommunicationQueryScope scope(state);
        for (auto& fleet : state.fleets)
            if (fleet_can_share_reports(state, fleet, observationTurn))
                transmissions.emplace_back(&fleet, communication_route(state, fleet.owner, fleet.position, observationTurn));
    }
    for (const auto& [sender, route] : transmissions) {
        auto& fleet = *sender;
        // Active scan/jamming is a real fast-channel emission even when this
        // year's data packet must take the slow route. Communication-only
        // windows leave these emitters off.
        if(fleet_active_sensors(fleet,observationTurn)) {
            bool jammer=false;
            for(const auto& stack:fleet_ship_stacks(fleet)) if(const auto* d=find_ship_design(state,stack.design))
                for(auto c:d->components) jammer|=component_spec(c).jammingPercent>0;
            if (fleet_has_scanner(state, fleet) || jammer || fleet_area_jammer_active(state, fleet, observationTurn))
                record_pulse(state, fleet.owner, fleet.position, observationTurn, SignalChannel::Fast, SignalActivity::ActiveElectronics);
        }
        detail::record_dispatched_report(state, fleet.owner, fleet.position, observationTurn, route);
        const auto snapshot = authoritative_snapshot(state, fleet, observationTurn);
        const auto delay = route.propagationTurns + route.receiverDelay;
        // A full manifest also carries confirmation of the operations that made
        // it. A later transmission may overtake the original slow report (for
        // example after a gate hop). Follow the entire absorbed lineage, even
        // through an edge whose report already arrives sooner. Report order
        // must not leave an ancestor's old manifest alongside the new one.
        for (auto& player : state.players) if (player.id == fleet.owner) {
            using Confirmation = std::pair<PendingPlayerReport*, FleetId>;
            std::unordered_map<FleetId, std::vector<Confirmation>> confirmations;
            for (auto& report : player.pendingPlayerReports) {
                if (report.observedTurn > observationTurn) continue;
                if (report.kind == PlayerReportKind::FleetsMerged)
                    confirmations[report.fleet].push_back({&report, report.quantity});
                else if (report.kind == PlayerReportKind::OrbitalBaseStatus && (report.quantity == 4 || report.quantity == 5)) {
                    const auto loss = std::find_if(state.pendingFleetLossContacts.begin(), state.pendingFleetLossContacts.end(), [&](const auto& loss) {
                        return loss.lastContact.owner == player.id && loss.lastContact.id == report.fleet;
                    });
                    if (loss != state.pendingFleetLossContacts.end() && loss->lastContact.orbitalBase.retirement)
                        confirmations[loss->lastContact.orbitalBase.retirement->receiver].push_back({&report, report.fleet});
                }
            }
            if (!confirmations.contains(fleet.id)) continue;
            std::vector<FleetId> lineage{fleet.id};
            std::unordered_set<FleetId> visited{fleet.id};
            for (std::size_t i = 0; i < lineage.size(); ++i) {
                const auto edges = confirmations.find(lineage[i]);
                if (edges == confirmations.end()) continue;
                for (const auto& [report, source] : edges->second) {
                    if (visited.insert(source).second) lineage.push_back(source);
                    if (observationTurn + delay >= report->deliveryTurn) continue;
                    report->deliveryTurn = observationTurn + delay;
                    report->transmissionFleet = 0;
                    for (auto& missing : state.pendingFleetLossContacts)
                        if (missing.lastContact.owner == fleet.owner && missing.lastContact.id == source)
                            missing.deliveryTurn = std::min(missing.deliveryTurn, report->deliveryTurn);
                }
            }
        }
        if (delay == 0) {
            if (snapshot.observedTurn >= fleet.telemetry.observedTurn) fleet.telemetry = snapshot;
            std::erase_if(fleet.telemetryInTransit, [&](const PendingFleetTelemetry& packet) {
                return packet.telemetry.observedTurn <= snapshot.observedTurn;
            });
        } else {
            fleet.telemetryInTransit.push_back(PendingFleetTelemetry{
                observationTurn + delay,
                snapshot,
            });
        }
    }
}

FleetId held_report_source(const GameState& state, PlayerId owner, Position position,
    std::uint64_t turn, FleetId observer)
{
    const auto* source=report_source(state,owner,position,turn,observer);
    return source && !fleet_transmits(*source,turn) ? source->id : 0;
}

std::uint64_t fleet_report_delivery_turn(const GameState& state, PlayerId owner, Position position,
    std::uint64_t turn, FleetId observer)
{
    if(held_report_source(state,owner,position,turn,observer)) return kAwaitingTransmission;
    return turn+communication_delay_turns(state,owner,position,turn);
}

void transfer_fleet_report_outbox(GameState& state, PlayerId player, FleetId source, FleetId receiver)
{
    visit_fleet_report_outbox(state, [&](PlayerId owner, auto& report) {
        if (owner == player && report.deliveryTurn == kAwaitingTransmission && report.transmissionFleet == source)
            report.transmissionFleet = receiver;
    });
}

void dispatch_fleet_report_outbox(GameState& state, FleetId onlyFleet, std::uint64_t atTurn)
{
    const auto dispatchTurn = atTurn ? atTurn : state.turn;
    visit_fleet_report_outbox(state,[&](PlayerId owner,auto& report) {
        if (onlyFleet && report.transmissionFleet != onlyFleet) return;
        if(report.deliveryTurn!=kAwaitingTransmission || !report.transmissionFleet) return;
        const auto source=std::find_if(state.fleets.begin(),state.fleets.end(),[&](const auto& f) {
            return f.id==report.transmissionFleet && f.owner==owner;
        });
        if(source==state.fleets.end() || !fleet_can_share_reports(state,*source,dispatchTurn)) return;
        report.deliveryTurn=dispatch_report_delivery_turn(state,owner,source->position,dispatchTurn,source->id);
        report.transmissionFleet=0;
        if constexpr(std::is_same_v<std::remove_cvref_t<decltype(report)>,PendingPlayerReport>) {
            if(report.contact) { report.contact->deliveryTurn=report.deliveryTurn; report.contact->transmissionFleet=0; }
            if(report.sensorStatus) { report.sensorStatus->deliveryTurn=report.deliveryTurn; report.sensorStatus->transmissionFleet=0; }
            if(report.kind==PlayerReportKind::FleetsMerged)
                for(auto& missing:state.pendingFleetLossContacts)
                    if(missing.deliveryTurn==kAwaitingTransmission && missing.lastContact.owner==owner
                        && missing.lastContact.id==report.quantity) missing.deliveryTurn=report.deliveryTurn;
            if(report.battle) {
                for(auto& loss:state.pendingFleetLossContacts) if(loss.deliveryTurn==kAwaitingTransmission && loss.lastContact.owner==owner)
                    if(std::any_of(report.battle->units.begin(),report.battle->units.end(),[&](const auto& u){return u.owner==owner && u.fleet==loss.lastContact.id;})) loss.deliveryTurn=report.deliveryTurn;
                for(auto& loss:state.pendingStationContacts) if(loss.deliveryTurn==kAwaitingTransmission && loss.lastContact.owner==owner)
                    if(std::any_of(report.battle->units.begin(),report.battle->units.end(),[&](const auto& u){return u.owner==owner && u.station==loss.lastContact.id;})) loss.deliveryTurn=report.deliveryTurn;
            }
            if (report.kind == PlayerReportKind::OrbitalBaseStatus && (report.quantity == 4 || report.quantity == 5))
                for (auto& loss : state.pendingFleetLossContacts)
                    if (loss.deliveryTurn == kAwaitingTransmission && loss.lastContact.owner == owner
                        && loss.lastContact.id == report.fleet) loss.deliveryTurn = report.deliveryTurn;
        }
    });
}

} // namespace suns
