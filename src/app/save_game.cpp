#include "suns/transport_lines.hpp"
#include <set>
#include "save_game.hpp"
#include "suns/campaign.hpp"
#include "suns/computer_player.hpp"
#include "suns/production.hpp"
#include "suns/combat.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/stations.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/communications.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/deep_space.hpp"
#include "suns/mobile_base.hpp"
#include "suns/orbital_bases.hpp"
#include "suns/planetary_engineering.hpp"
#include "suns/megaprojects.hpp"
#include "suns/orbital_habitats.hpp"
#include "suns/native_orbital.hpp"
#include "suns/native_orbital_support.hpp"
#include "suns/science_samples.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/survey_probes.hpp"
#include "suns/intergalactic_visitors.hpp"

#include <QDataStream>
#include <QFile>
#include <QRandomGenerator>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <stdexcept>
#include <limits>

namespace suns {

namespace {

constexpr quint32 kSaveMagic = 0x53554E53u; // "SUNS"
constexpr quint32 kSaveFormatVersion = 145;
constexpr quint32 kProductionExtensionMagic = 0x50524F44u; // PROD
constexpr quint32 kOldestSupportedSaveFormatVersion = 12;
constexpr quint32 kTurnOrderMagic = 0x534F5244u; // "SORD"
constexpr quint32 kTurnOrderFormatVersion = 64;
constexpr quint32 kNetworkDraftOrderFormatVersion = 65;
constexpr quint32 kFittingTurnOrderFormatVersion = 66;
constexpr quint32 kFittingDraftOrderFormatVersion = 67;
constexpr quint32 kCountermeasureTurnOrderFormatVersion = 68;
constexpr quint32 kCountermeasureDraftOrderFormatVersion = 69;
constexpr quint32 kGateOverloadOrderFormatVersion = 70;
constexpr quint32 kGateOverloadDraftOrderFormatVersion = 71;
constexpr quint32 kGateArrivalOrderFormatVersion = 72;
constexpr quint32 kGateArrivalDraftOrderFormatVersion = 73;
constexpr quint8 kGateResonantFlag = 1;
constexpr quint8 kGateOverloadFlag = 2;
constexpr quint8 kGateArrivalWaypointFlag = 4;
constexpr quint32 kOldestSupportedTurnOrderFormatVersion = 1;
constexpr quint32 kMaxCollectionItems = 100000;
// A host keeps delivered messages for every empire across all years. The
// archive and read marks can outgrow the per-collection limit in an ordinary
// campaign. Keep the same bounded count on both sides of the existing format.
constexpr quint32 kMaxArchiveItems = 1'000'000;
thread_local quint32 gReadSaveFormatVersion = kSaveFormatVersion;

quint8 newestEngineeringKind()
{
    return quint8(gReadSaveFormatVersion>=132?PlanetaryEngineeringKind::WormholeExperiment
        :gReadSaveFormatVersion>=131?PlanetaryEngineeringKind::AtmosphericRegulator
        :gReadSaveFormatVersion>=126?PlanetaryEngineeringKind::ClimateStabilizer
        :gReadSaveFormatVersion>=94?PlanetaryEngineeringKind::OrbitalHabitat
        :gReadSaveFormatVersion>=92?PlanetaryEngineeringKind::AdaptiveMagnetosphere:PlanetaryEngineeringKind::OrbitalShades);
}

quint8 newestUnknownObjectKind()
{
    return quint8(gReadSaveFormatVersion>=142 ? UnknownObjectKind::SubspaceEcho
        :gReadSaveFormatVersion>=134 ? UnknownObjectKind::RogueComet
        :gReadSaveFormatVersion>=130 ? UnknownObjectKind::RoguePlanetoid
        :gReadSaveFormatVersion>=124 ? UnknownObjectKind::DriftingDerelict : UnknownObjectKind::CompactRemnant);
}

quint8 newestShipComponent()
{
    return static_cast<quint8>(gReadSaveFormatVersion >= 143 ? ShipComponentType::CountermeasureArray
        : gReadSaveFormatVersion >= 141 ? ShipComponentType::ShipFittingScanner
        : gReadSaveFormatVersion >= 137 ? ShipComponentType::DecoyTransmitter
        : gReadSaveFormatVersion >= 136 ? ShipComponentType::AreaJammer
        : gReadSaveFormatVersion >= 135 ? ShipComponentType::ExpeditionStargate
        : gReadSaveFormatVersion >= 134 ? ShipComponentType::GeologicalScanner
        : gReadSaveFormatVersion >= 129 ? ShipComponentType::CargoCacheKit : gReadSaveFormatVersion >= 123 ? ShipComponentType::SensorArrayKit : gReadSaveFormatVersion >= 97 ? ShipComponentType::AdvancedRadiationScreen : gReadSaveFormatVersion >= 88 ? ShipComponentType::SurveyAutopilot : gReadSaveFormatVersion >= 84
        ? ShipComponentType::ExpeditionWorkshop : gReadSaveFormatVersion >= 82
        ? ShipComponentType::DeepSpaceRelayKit : gReadSaveFormatVersion >= 81
        ? ShipComponentType::InfinityStargate : gReadSaveFormatVersion >= 60
        ? ShipComponentType::Superlatanium : gReadSaveFormatVersion >= 58
        ? ShipComponentType::RoboUltraMiner : gReadSaveFormatVersion >= 57
        ? ShipComponentType::PeerlessScanner : gReadSaveFormatVersion >= 55
        ? ShipComponentType::GalaxyScoop : gReadSaveFormatVersion >= 54
        ? ShipComponentType::AnomalyDetector : gReadSaveFormatVersion >= 52
        ? ShipComponentType::FieldRepairBay : gReadSaveFormatVersion >= 48
        ? ShipComponentType::RelayArray : gReadSaveFormatVersion >= 45
        ? ShipComponentType::DeepPenetratingScanner : gReadSaveFormatVersion >= 39
            ? ShipComponentType::HighWarpDrive : ShipComponentType::ExtendedRangeScanner);
}

std::uint64_t mixId(std::uint64_t value)
{
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

std::uint64_t legacyCampaignId(const GalaxyConfig& config)
{
    const auto value = mixId(config.seed ^ (static_cast<std::uint64_t>(config.starCount) << 32U));
    return value == 0 ? 1 : value;
}

std::uint64_t legacyTurnToken(std::uint64_t campaignId, std::uint64_t turn)
{
    const auto value = mixId(campaignId ^ mixId(turn));
    return value == 0 ? 1 : value;
}

void markCorrupt(QDataStream& stream)
{
    stream.setStatus(QDataStream::ReadCorruptData);
}

// Surface population changes scale by 1000. Existing cargo and numeric loading
// orders change by 100, preserving their previous kt occupancy at 100 kg/person.
std::uint64_t migratedPopulation(QDataStream& stream, quint64 value, std::uint64_t factor)
{
    if (gReadSaveFormatVersion >= 32) return value;
    if (value > std::numeric_limits<std::uint64_t>::max() / factor) {
        markCorrupt(stream);
        return 0;
    }
    return value * factor;
}

bool readCount(QDataStream& stream, quint32& count)
{
    stream >> count;
    if (stream.status() != QDataStream::Ok || count > kMaxCollectionItems) {
        markCorrupt(stream);
        return false;
    }
    return true;
}

template <typename Enum>
void writeEnum(QDataStream& stream, Enum value)
{
    stream << static_cast<quint8>(value);
}

template <typename Enum>
bool readEnum(QDataStream& stream, Enum& value, quint8 maxValue)
{
    quint8 raw{};
    stream >> raw;
    if (stream.status() != QDataStream::Ok || raw > maxValue) {
        markCorrupt(stream);
        return false;
    }
    value = static_cast<Enum>(raw);
    return true;
}

void writeString(QDataStream& stream, const std::string& value)
{
    stream << QString::fromStdString(value);
}

void readString(QDataStream& stream, std::string& value)
{
    QString text;
    stream >> text;
    value = text.toStdString();
}

void writePosition(QDataStream& stream, const Position& value)
{
    stream << value.x << value.y;
}

void readPosition(QDataStream& stream, Position& value)
{
    stream >> value.x >> value.y;
    if (!std::isfinite(value.x) || !std::isfinite(value.y)
        || std::abs(value.x) > 1e9 || std::abs(value.y) > 1e9) markCorrupt(stream);
}

void writeMinerals(QDataStream& stream, const MineralCargo& value)
{
    stream << value.ironium << value.boranium << value.germanium;
}

void readMinerals(QDataStream& stream, MineralCargo& value)
{
    stream >> value.ironium >> value.boranium >> value.germanium;
    for (const double amount : {value.ironium, value.boranium, value.germanium})
        if (!std::isfinite(amount) || amount < 0 || amount > 1e15) markCorrupt(stream);
}

void writeShipStacks(QDataStream& stream, const std::vector<FleetShipStack>& values)
{
    stream << static_cast<quint32>(values.size());
    for (const auto& value : values) {
        stream << static_cast<quint32>(value.design)
               << static_cast<quint32>(value.count);
    }
}

void readShipStacks(QDataStream& stream, std::vector<FleetShipStack>& values)
{
    quint32 count{};
    if (!readCount(stream, count)) return;
    values.clear();
    values.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        quint32 design{};
        quint32 ships{};
        stream >> design >> ships;
        if (design == 0 || ships == 0) {
            markCorrupt(stream);
            return;
        }
        values.push_back({static_cast<ShipDesignId>(design), static_cast<std::uint32_t>(ships)});
    }
}

void writeProductionTemplate(QDataStream& stream, const ProductionTemplate& value);
void readProductionTemplate(QDataStream& stream, ProductionTemplate& value);

void writeColonyPlan(QDataStream& stream, const std::optional<ProductionTemplate>& value)
{
    if (value && !production_template_valid(*value)) { stream.setStatus(QDataStream::WriteFailed); return; }
    stream << quint8(value.has_value());
    if (value) writeProductionTemplate(stream, *value);
}

void readColonyPlan(QDataStream& stream, std::optional<ProductionTemplate>& value)
{
    value.reset();
    if (gReadSaveFormatVersion < 75) return;
    quint8 present{};
    stream >> present;
    if (present > 1) { markCorrupt(stream); return; }
    if (present) {
        ProductionTemplate plan;
        readProductionTemplate(stream, plan);
        if (!production_template_valid(plan)) { markCorrupt(stream); return; }
        value = std::move(plan);
    }
}

void writeRecoveryTarget(QDataStream& stream,bool active,UnknownObjectId target)
{
    if(target>0x7fffffffU || (!active && target)) {stream.setStatus(QDataStream::WriteFailed);return;}
    if(active)stream<<quint32(target);
}
UnknownObjectId readRecoveryTarget(QDataStream& stream,bool active)
{
    UnknownObjectId target{};if(gReadSaveFormatVersion>=125 && active)stream>>target;
    if(target>0x7fffffffU)markCorrupt(stream);return target;
}

void writeArrivalAction(QDataStream& stream, const FleetArrivalAction& value)
{
    if (!mineral_load_policy_valid(value) || !transport_unload_valid(value) || !stargate_action_valid(value)) {
        stream.setStatus(QDataStream::WriteFailed); return;
    }
    if (value.colonyPlan && value.kind != FleetArrivalActionKind::Colonize) { stream.setStatus(QDataStream::WriteFailed); return; }
    writeEnum(stream, value.kind);
    stream << static_cast<quint64>(value.reservePopulation);
    writeEnum(stream, value.cargo);
    stream << static_cast<quint32>(value.wormholeEndpoint);
    writeColonyPlan(stream, value.colonyPlan);
    if (!std::isfinite(value.reserveFuel) || value.reserveFuel < 0 || value.reserveFuel > 1e12
        || (value.kind != FleetArrivalActionKind::SupplyOutpost && value.reserveFuel != 0)) { stream.setStatus(QDataStream::WriteFailed); return; }
    if (value.kind == FleetArrivalActionKind::SupplyOutpost) stream << value.reserveFuel;
    if (value.kind == FleetArrivalActionKind::TransitStargate) {
        // Flags 0 and 1 retain the old boolean layout for ordinary and resonant steps.
        const auto flags = quint8((value.gateResonant ? kGateResonantFlag : 0)
            | (value.gateAllowOverload ? kGateOverloadFlag : 0) | (value.gateHasArrivalWaypoint ? kGateArrivalWaypointFlag : 0));
        stream << quint32(value.gateSource) << quint32(value.gateDestination) << flags;
    }
    if(value.kind==FleetArrivalActionKind::LoadMinerals)stream<<quint32(value.mineralReserve)<<quint32(value.mineralMinimum);
    if((value.kind==FleetArrivalActionKind::UnloadTransportLine || value.kind==FleetArrivalActionKind::UnloadTransportStop)) {
        stream<<quint32(value.transportLine)<<quint64(value.transportRevision)<<quint32(value.transportDestination)<<quint32(value.destinationTarget);
        if(!value.transportDestination)stream<<quint32(value.transportDestinationFleet);
    }
    writeRecoveryTarget(stream,value.kind==FleetArrivalActionKind::RecoverSample,value.recoveryTarget);
}

void readArrivalAction(QDataStream& stream, FleetArrivalAction& value)
{
    if (!readEnum(stream, value.kind, static_cast<quint8>(gReadSaveFormatVersion >= 138 ? FleetArrivalActionKind::ScanOnce
        : gReadSaveFormatVersion >= 137 ? FleetArrivalActionKind::BroadcastDecoy
        : gReadSaveFormatVersion >= 109 ? FleetArrivalActionKind::ScrapFleet : gReadSaveFormatVersion >= 107 ? FleetArrivalActionKind::UnloadTransportStop : gReadSaveFormatVersion >= 104 ? FleetArrivalActionKind::UnloadTransportLine : gReadSaveFormatVersion >= 103 ? FleetArrivalActionKind::LoadMinerals : gReadSaveFormatVersion >= 96 ? FleetArrivalActionKind::TransitStargate : gReadSaveFormatVersion >= 86 ? FleetArrivalActionKind::RecoverSample : gReadSaveFormatVersion >= 82
        ? FleetArrivalActionKind::SupplyOutpost : gReadSaveFormatVersion >= 74
        ? FleetArrivalActionKind::RecoverWreckage : gReadSaveFormatVersion >= 54
        ? FleetArrivalActionKind::EnterWormhole : FleetArrivalActionKind::MergeWithFleet))) return;
    quint64 reserve{};
    stream >> reserve;
    value.reservePopulation = migratedPopulation(stream, reserve, 1000);
    readEnum(stream, value.cargo, static_cast<quint8>(gReadSaveFormatVersion >= 94 ? FleetCargoKind::OrbitalColonists : gReadSaveFormatVersion >= 87 ? FleetCargoKind::Xenocrystal : FleetCargoKind::All));
    if (gReadSaveFormatVersion >= 54) {
        quint32 endpoint{};
        stream >> endpoint;
        value.wormholeEndpoint = endpoint;
        if ((value.kind == FleetArrivalActionKind::EnterWormhole) != (endpoint != 0)) markCorrupt(stream);
    }
    readColonyPlan(stream, value.colonyPlan);
    if (value.colonyPlan && value.kind != FleetArrivalActionKind::Colonize) markCorrupt(stream);
    value.reserveFuel = 0;
    if (value.kind == FleetArrivalActionKind::SupplyOutpost) stream >> value.reserveFuel;
    if (!std::isfinite(value.reserveFuel) || value.reserveFuel < 0 || value.reserveFuel > 1e12) markCorrupt(stream);
    value.gateSource = value.gateDestination = 0;
    value.gateResonant = value.gateAllowOverload = value.gateHasArrivalWaypoint = false;
    if (value.kind == FleetArrivalActionKind::TransitStargate) {
        quint32 source{}, destination{};
        quint8 flags{};
        stream >> source >> destination >> flags;
        value.gateSource = source; value.gateDestination = destination;
        value.gateResonant = (flags & kGateResonantFlag) != 0;
        value.gateAllowOverload = (flags & kGateOverloadFlag) != 0;
        value.gateHasArrivalWaypoint = (flags & kGateArrivalWaypointFlag) != 0;
        auto supportedFlags = kGateResonantFlag;
        if (gReadSaveFormatVersion >= 144) supportedFlags |= kGateOverloadFlag;
        if (gReadSaveFormatVersion >= 145) supportedFlags |= kGateArrivalWaypointFlag;
        if ((flags & ~supportedFlags) || !stargate_action_valid(value)) markCorrupt(stream);
    }
    value.mineralReserve=value.mineralMinimum=0;
    if(value.kind==FleetArrivalActionKind::LoadMinerals)stream>>value.mineralReserve>>value.mineralMinimum;
    value.transportLine=0;value.transportRevision=0;value.transportDestination=0;value.destinationTarget=0;value.transportDestinationFleet=0;
    if((value.kind==FleetArrivalActionKind::UnloadTransportLine || value.kind==FleetArrivalActionKind::UnloadTransportStop)) {quint64 revision{};stream>>value.transportLine>>revision>>value.transportDestination;value.transportRevision=revision;
        if(gReadSaveFormatVersion>=105)stream>>value.destinationTarget;
        if(gReadSaveFormatVersion>=106 && !value.transportDestination)stream>>value.transportDestinationFleet;}
    if(!mineral_load_policy_valid(value) || !transport_unload_valid(value))markCorrupt(stream);
    value.recoveryTarget=readRecoveryTarget(stream,value.kind==FleetArrivalActionKind::RecoverSample);
}

void writeWaypoint(QDataStream& stream, const FleetWaypoint& value)
{
    writePosition(stream, value.destination);
    stream << static_cast<quint8>(value.warp);
    writeArrivalAction(stream, value.arrivalAction);
    stream << static_cast<quint32>(value.targetFleet);
}

void readWaypoint(QDataStream& stream, FleetWaypoint& value)
{
    readPosition(stream, value.destination);
    quint8 warp{};
    stream >> warp;
    value.warp = static_cast<std::uint8_t>(warp);
    readArrivalAction(stream, value.arrivalAction);
    value.targetFleet = 0;
    if (gReadSaveFormatVersion >= 15) {
        quint32 targetFleet{};
        stream >> targetFleet;
        value.targetFleet = static_cast<FleetId>(targetFleet);
    }
}


void writeOptionalPosition(QDataStream& stream, const std::optional<Position>& value)
{
    stream << static_cast<quint8>(value.has_value() ? 1 : 0);
    if (value) writePosition(stream, *value);
}

bool readOptionalPosition(QDataStream& stream, std::optional<Position>& value)
{
    quint8 present{};
    stream >> present;
    if (present > 1) {
        markCorrupt(stream);
        return false;
    }
    value.reset();
    if (present) {
        Position position;
        readPosition(stream, position);
        value = position;
    }
    return stream.status() == QDataStream::Ok;
}

// Validate persistent work without changing the readers for unrelated routes.
bool invalidWaypointWork(const FleetRouteProgram& value)
{
    if (gReadSaveFormatVersion < 74) return false;
    const auto work = [](const FleetArrivalAction& action) {
        return arrival_work_task(action.kind).has_value() || action.colonyPlan.has_value()
            || action.kind == FleetArrivalActionKind::TransitStargate || action.kind == FleetArrivalActionKind::BroadcastDecoy
            || action.kind == FleetArrivalActionKind::ScanOnce;
    };
    const bool hasWork = work(value.arrivalAction) || std::any_of(
        value.queuedWaypoints.begin(), value.queuedWaypoints.end(),
        [&](const auto& waypoint) { return work(waypoint.arrivalAction); });
    return hasWork && !fleet_route_tasks_valid(value);
}

void writeRouteProgram(QDataStream& stream, const FleetRouteProgram& value)
{
    writePosition(stream, value.destination);
    stream << static_cast<quint8>(value.warp);
    writeArrivalAction(stream, value.arrivalAction);
    stream << static_cast<quint32>(value.queuedWaypoints.size());
    for (const auto& waypoint : value.queuedWaypoints) writeWaypoint(stream, waypoint);
    stream << static_cast<quint8>(value.clearRoute ? 1 : 0);
    stream << static_cast<quint8>(value.repeatOrders ? 1 : 0);
    stream << static_cast<quint32>(value.targetFleet);
}

void readRouteProgram(QDataStream& stream, FleetRouteProgram& value)
{
    readPosition(stream, value.destination);
    quint8 warp{};
    stream >> warp;
    value.warp = static_cast<std::uint8_t>(warp);
    readArrivalAction(stream, value.arrivalAction);
    quint32 count{};
    if (!readCount(stream, count)) return;
    value.queuedWaypoints.clear();
    value.queuedWaypoints.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        FleetWaypoint waypoint;
        readWaypoint(stream, waypoint);
        if (stream.status() != QDataStream::Ok) return;
        value.queuedWaypoints.push_back(waypoint);
    }
    quint8 clearRoute{};
    stream >> clearRoute;
    if (clearRoute > 1) {
        markCorrupt(stream);
        return;
    }
    value.clearRoute = clearRoute != 0;
    quint8 repeatOrders{};
    stream >> repeatOrders;
    if (repeatOrders > 1) {
        markCorrupt(stream);
        return;
    }
    value.repeatOrders = repeatOrders != 0;
    value.targetFleet = 0;
    if (gReadSaveFormatVersion >= 15) {
        quint32 targetFleet{};
        stream >> targetFleet;
        value.targetFleet = static_cast<FleetId>(targetFleet);
    }
    if (invalidWaypointWork(value)) markCorrupt(stream);
}

template<class FleetState> void validateStoredRoute(QDataStream& stream, const FleetState& value)
{
    if (gReadSaveFormatVersion < 74) return;
    if (invalidWaypointWork({value.destination.value_or(value.position), value.warp,
            value.arrivalAction.value_or(FleetArrivalAction{}), value.waypointQueue,
            false, false, value.targetFleet})) markCorrupt(stream);
    if (!value.routeTemplate.empty()) {
        const auto& first = value.routeTemplate.front();
        const std::vector<FleetWaypoint> rest(value.routeTemplate.begin() + 1, value.routeTemplate.end());
        if (invalidWaypointWork({first.destination, first.warp, first.arrivalAction,
                rest, false, value.repeatOrders, first.targetFleet})) markCorrupt(stream);
    }
}

void writeMobileBaseProgram(QDataStream& stream, const MobileBaseProgram& value)
{
    if (!mobile_base_program_valid(value)) { stream.setStatus(QDataStream::WriteFailed); return; }
    stream << quint8(value.enabled) << value.fuelReserve << quint32(value.clients.size());
    for (auto id : value.clients) stream << quint32(id);
}
void readMobileBaseProgram(QDataStream& stream, MobileBaseProgram& value)
{
    quint8 enabled{}; quint32 count{};
    stream >> enabled >> value.fuelReserve;
    if (enabled > 1 || !readCount(stream, count) || count > 128) { markCorrupt(stream); return; }
    value.enabled = enabled; value.clients.clear();
    for (quint32 i=0; i<count; ++i) { quint32 id{}; stream >> id; value.clients.push_back(id); }
    if (!mobile_base_program_valid(value)) markCorrupt(stream);
}
template<class T> void writeMobileBaseState(QDataStream& stream, const T& value)
{
    writeMobileBaseProgram(stream, value.mobileBase);
    stream << quint64(value.lastMovedTurn) << quint64(value.lastServiceTurn);
}
template<class T> void readMobileBaseState(QDataStream& stream, T& value)
{
    if (gReadSaveFormatVersion < 84) return;
    readMobileBaseProgram(stream, value.mobileBase);
    quint64 moved{}, serviced{}; stream >> moved >> serviced;
    value.lastMovedTurn=moved; value.lastServiceTurn=serviced;
}

void writeTelemetry(QDataStream& stream, const FleetTelemetry& value)
{
    stream << static_cast<quint64>(value.observedTurn);
    writePosition(stream, value.position);
    writeOptionalPosition(stream, value.destination);
    stream << static_cast<quint8>(value.warp)
           << value.fuel
           << value.damagePercent
           << static_cast<quint64>(value.colonists);
    stream << static_cast<quint8>(value.arrivalAction.has_value() ? 1 : 0);
    if (value.arrivalAction) writeArrivalAction(stream, *value.arrivalAction);
    stream << static_cast<quint32>(value.waypointQueue.size());
    for (const auto& waypoint : value.waypointQueue) writeWaypoint(stream, waypoint);
    writeMinerals(stream, value.minerals);
    writeEnum(stream, value.task);
    writeRecoveryTarget(stream,value.task==FleetTask::RecoverSample,value.task==FleetTask::RecoverSample?value.recoveryTarget:0);
    stream << static_cast<quint8>(value.repeatOrders ? 1 : 0)
           << static_cast<quint32>(value.routeTemplate.size());
    for (const auto& waypoint : value.routeTemplate) writeWaypoint(stream, waypoint);
    writeShipStacks(stream, value.ships);
    stream << static_cast<quint32>(value.targetFleet);
}

void readTelemetry(QDataStream& stream, FleetTelemetry& value)
{
    quint64 observed{};
    stream >> observed;
    value.observedTurn = static_cast<std::uint64_t>(observed);
    readPosition(stream, value.position);
    if (!readOptionalPosition(stream, value.destination)) return;

    quint8 warp{};
    quint64 colonists{};
    stream >> warp >> value.fuel;
    value.damagePercent = 0.0;
    if (gReadSaveFormatVersion >= 30) stream >> value.damagePercent;
    stream >> colonists;
    if (!std::isfinite(value.damagePercent)
        || value.damagePercent < 0.0 || value.damagePercent > 100.0) {
        markCorrupt(stream);
        return;
    }
    value.warp = static_cast<std::uint8_t>(warp);
    value.colonists = migratedPopulation(stream, colonists, 100);

    quint8 hasArrival{};
    stream >> hasArrival;
    if (hasArrival > 1) {
        markCorrupt(stream);
        return;
    }
    value.arrivalAction.reset();
    if (hasArrival) {
        FleetArrivalAction action;
        readArrivalAction(stream, action);
        if (stream.status() != QDataStream::Ok) return;
        value.arrivalAction = action;
    }

    quint32 count{};
    if (!readCount(stream, count)) return;
    value.waypointQueue.clear();
    value.waypointQueue.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        FleetWaypoint waypoint;
        readWaypoint(stream, waypoint);
        if (stream.status() != QDataStream::Ok) return;
        value.waypointQueue.push_back(waypoint);
    }
    readMinerals(stream, value.minerals);
    if (!readEnum(stream, value.task, static_cast<quint8>(gReadSaveFormatVersion >= 86 ? FleetTask::RecoverSample : gReadSaveFormatVersion >= 82 ? FleetTask::DeployOutpost : gReadSaveFormatVersion >= 62 ? FleetTask::Salvage : FleetTask::RemoteMining))) return;
    value.recoveryTarget=readRecoveryTarget(stream,value.task==FleetTask::RecoverSample);
    quint8 repeatOrders{};
    stream >> repeatOrders;
    if (repeatOrders > 1) {
        markCorrupt(stream);
        return;
    }
    value.repeatOrders = repeatOrders != 0;
    quint32 templateCount{};
    if (!readCount(stream, templateCount)) return;
    value.routeTemplate.clear();
    value.routeTemplate.reserve(templateCount);
    for (quint32 index = 0; index < templateCount; ++index) {
        FleetWaypoint waypoint;
        readWaypoint(stream, waypoint);
        if (stream.status() != QDataStream::Ok) return;
        value.routeTemplate.push_back(waypoint);
    }
    if (gReadSaveFormatVersion >= 13) readShipStacks(stream, value.ships);
    value.targetFleet = 0;
    if (gReadSaveFormatVersion >= 15) {
        quint32 targetFleet{};
        stream >> targetFleet;
        value.targetFleet = static_cast<FleetId>(targetFleet);
    }
    validateStoredRoute(stream, value);
}

void writePendingCommand(QDataStream& stream, const PendingFleetCommand& value)
{
    stream << static_cast<quint64>(value.issuedTurn)
           << static_cast<quint64>(value.deliveryTurn);
    writeRouteProgram(stream, value.program);
    stream << static_cast<quint8>(value.task.has_value() ? 1 : 0);
    if (value.task) writeEnum(stream, *value.task);
    writeRecoveryTarget(stream,value.task==FleetTask::RecoverSample,value.recoveryTarget);
}

void readPendingCommand(QDataStream& stream, PendingFleetCommand& value)
{
    quint64 issued{};
    quint64 delivery{};
    stream >> issued >> delivery;
    value.issuedTurn = static_cast<std::uint64_t>(issued);
    value.deliveryTurn = static_cast<std::uint64_t>(delivery);
    readRouteProgram(stream, value.program);
    quint8 hasTask{};
    stream >> hasTask;
    if (hasTask > 1) {
        markCorrupt(stream);
        return;
    }
    value.task.reset();
    if (hasTask) {
        FleetTask task{};
        if (!readEnum(stream, task, static_cast<quint8>(gReadSaveFormatVersion >= 86 ? FleetTask::RecoverSample : gReadSaveFormatVersion >= 82 ? FleetTask::DeployOutpost : gReadSaveFormatVersion >= 62 ? FleetTask::Salvage : FleetTask::RemoteMining))) return;
        value.task = task;
    }
    value.recoveryTarget=readRecoveryTarget(stream,value.task==FleetTask::RecoverSample);
}

void writePendingTelemetry(QDataStream& stream, const PendingFleetTelemetry& value)
{
    stream << static_cast<quint64>(value.deliveryTurn);
    writeTelemetry(stream, value.telemetry);
}

void readPendingTelemetry(QDataStream& stream, PendingFleetTelemetry& value)
{
    quint64 delivery{};
    stream >> delivery;
    value.deliveryTurn = static_cast<std::uint64_t>(delivery);
    readTelemetry(stream, value.telemetry);
}

void writeStar(QDataStream& stream, const StarSystem& value)
{
    stream << static_cast<quint32>(value.id);
    writeString(stream, value.name);
    writePosition(stream, value.position);
    writeEnum(stream, value.stellarClass);
    stream << static_cast<quint16>(value.variability.periodTurns)
           << static_cast<quint8>(value.variability.amplitudePercent)
           << static_cast<quint16>(value.variability.phaseOffset);
}

void readStar(QDataStream& stream, StarSystem& value)
{
    quint32 id{};
    stream >> id;
    value.id = static_cast<StarId>(id);
    readString(stream, value.name);
    readPosition(stream, value.position);
    readEnum(stream, value.stellarClass, static_cast<quint8>(StarClass::Red));
    value.variability = {};
    if (gReadSaveFormatVersion >= 23) {
        quint16 period{};
        quint8 amplitude{};
        quint16 phase{};
        stream >> period >> amplitude >> phase;
        const bool stable = period == 0 && amplitude == 0 && phase == 0;
        const bool validVariable = period >= 2 && amplitude >= 1 && amplitude <= 50 && phase < period;
        if (!stable && !validVariable) {
            markCorrupt(stream);
            return;
        }
        value.variability = {
            static_cast<std::uint16_t>(period),
            static_cast<std::uint8_t>(amplitude),
            static_cast<std::uint16_t>(phase),
        };
    }
}

void writeShipDesign(QDataStream& stream, const ShipDesign& value)
{
    stream << static_cast<quint32>(value.id) << static_cast<quint32>(value.owner);
    writeString(stream, value.name);
    writeEnum(stream, value.hull);
    stream << static_cast<quint32>(value.components.size());
    for (const auto component : value.components) writeEnum(stream, component);
    const auto placements = value.placements.empty()
        ? autoplace_ship_components(value.hull, value.components)
        : value.placements;
    stream << (static_cast<quint32>(placements.size()) | (value.retired ? 0x80000000u : 0u));
    for (const auto& placement : placements) {
        stream << static_cast<quint16>(placement.slot);
        writeEnum(stream, placement.component);
    }
}

void readShipDesign(QDataStream& stream, ShipDesign& value)
{
    quint32 id{};
    quint32 owner{};
    stream >> id >> owner;
    value.id = static_cast<ShipDesignId>(id);
    value.owner = static_cast<PlayerId>(owner);
    readString(stream, value.name);
    const auto newestHull = gReadSaveFormatVersion >= 88 ? ShipHullType::SurveyProbe : gReadSaveFormatVersion >= 84 ? ShipHullType::ExpeditionBase : gReadSaveFormatVersion >= 56 ? ShipHullType::MetaMorph : gReadSaveFormatVersion >= 55 ? ShipHullType::MiniColonyShip : gReadSaveFormatVersion >= 43 ? ShipHullType::HeavyTransport
        : gReadSaveFormatVersion >= 20 ? ShipHullType::Utility : ShipHullType::RemoteMiner;
    if (!readEnum(stream, value.hull, static_cast<quint8>(newestHull))) return;

    quint32 count{};
    if (!readCount(stream, count)) return;
    value.components.clear();
    value.components.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        ShipComponentType component{};
        if (!readEnum(stream, component, newestShipComponent())) return;
        value.components.push_back(component);
    }
    value.placements.clear();
    if (gReadSaveFormatVersion >= 19) {
        quint32 placementCount{};
        stream >> placementCount;
        value.retired=(placementCount & 0x80000000u)!=0;
        if(value.retired && gReadSaveFormatVersion<127){markCorrupt(stream);return;}
        placementCount &= 0x7fffffffu;
        if(placementCount>4096){markCorrupt(stream);return;}
        value.placements.reserve(placementCount);
        for (quint32 index = 0; index < placementCount; ++index) {
            quint16 slot{};
            ShipComponentType component{};
            stream >> slot;
            if (!readEnum(stream, component, newestShipComponent())) return;
            value.placements.push_back({static_cast<ShipSlotId>(slot), component});
        }
    }
    if (gReadSaveFormatVersion < 20) normalize_ship_design_engine_bank(value);
}

void writeProductionExtras(QDataStream& stream, const ProductionItem& value)
{
    writeEnum(stream, value.automation);
    stream << quint32(value.quantity) << quint8(value.autoGenerated);
}

void readProductionExtras(QDataStream& stream, ProductionItem& value)
{
    quint32 quantity{};
    quint8 generated{};
    if (!readEnum(stream, value.automation, quint8(ProductionAutomation::MaxTerraform))) return;
    stream >> quantity >> generated;
    value.quantity = quantity;
    value.autoGenerated = generated != 0;
    if(value.kind==ProductionKind::ShipRefit && (quantity!=1 || generated || value.automation!=ProductionAutomation::None || !value.refit)){markCorrupt(stream);return;}
    if(recovery_kind(value.kind) && (generated || value.automation!=ProductionAutomation::None
        || value.shipDesign || value.remainingCost>production_cost(value.kind))) markCorrupt(stream);
    if (quantity == 0 || quantity > kMaximumProductionBatch || generated > 1
        || (value.automation != ProductionAutomation::None
            && (!production_batch_valid({0, value.kind, quantity, value.automation})
                || generated != 0 || value.shipDesign != 0 || value.remainingCost != production_cost(value.kind)))
        || (generated != 0 && (quantity != 1 || value.shipDesign != 0
            || !production_batch_valid({0, value.kind, 1})))) markCorrupt(stream);
}

void writeStationFit(QDataStream& stream, const StationConstruction& work)
{
    writeEnum(stream,work.loadout.hull);
    stream << quint8(work.loadout.shipyard) << quint8(work.loadout.refueling) << quint32(work.refitStation)
           << quint32(work.loadout.components.size());
    for(auto c:work.loadout.components) writeEnum(stream,c);
}
void readStationFit(QDataStream& stream, StationConstruction& work)
{
    quint8 yard{},fuel{}; quint32 target{},count{};
    if(!readEnum(stream,work.loadout.hull,quint8(gReadSaveFormatVersion >= 122 ? kLastOrbitalStationHull : OrbitalStationHullType::Fortress))) return;
    stream >> yard >> fuel >> target;
    const auto& hull = station_hull_spec(work.loadout.hull);
    if(yard>1 || fuel>1 || !readCount(stream,count) || count>unsigned(hull.weapons+hull.defenses+hull.electronics)) { markCorrupt(stream); return; }
    work.loadout.shipyard=yard; work.loadout.refueling=fuel; work.refitStation=target;
    for(quint32 i=0;i<count;++i) {
        ShipComponentType c; if(!readEnum(stream,c,newestShipComponent())) return;
        work.loadout.components.push_back(c);
    }
    if(!station_loadout_valid(work.loadout)) markCorrupt(stream);
}

void writeProductionItem(QDataStream& stream, const ProductionItem& value)
{
    writeEnum(stream, value.kind);
    stream << quint32(value.remainingCost) << quint32(value.shipDesign);
    if(value.kind==ProductionKind::ShipRefit) {
        if(!value.refit || value.quantity!=1 || value.automation!=ProductionAutomation::None || value.autoGenerated || !value.refit->fleet || !value.refit->source || !value.refit->target || value.refit->source==value.refit->target || value.shipDesign!=value.refit->target){stream.setStatus(QDataStream::WriteFailed);return;}
        stream<<quint32(value.refit->fleet)<<quint32(value.refit->source)<<quint32(value.refit->target);
    }
}

void readProductionItem(QDataStream& stream, ProductionItem& value)
{
    const auto newestKind = gReadSaveFormatVersion >= 132 ? ProductionKind::WormholeExperiment : gReadSaveFormatVersion >= 131 ? ProductionKind::AtmosphericRegulator : gReadSaveFormatVersion >= 127 ? ProductionKind::ShipRefit : gReadSaveFormatVersion >= 126 ? ProductionKind::ClimateStabilizer : gReadSaveFormatVersion >= 111 ? ProductionKind::UpgradeMine : gReadSaveFormatVersion >= 94 ? ProductionKind::OrbitalHabitat : gReadSaveFormatVersion >= 92 ? ProductionKind::AdaptiveMagnetosphere : gReadSaveFormatVersion >= 87 ? ProductionKind::ResonanceLaboratory : gReadSaveFormatVersion >= 85 ? ProductionKind::OrbitalShades : gReadSaveFormatVersion >= 78 ? ProductionKind::CleanupContamination : gReadSaveFormatVersion >= 77 ? ProductionKind::ReconstructMine : gReadSaveFormatVersion >= 71 ? ProductionKind::PlanetaryRadar : gReadSaveFormatVersion >= 65 ? ProductionKind::ColonyDefense : gReadSaveFormatVersion >= 59 ? ProductionKind::Terraforming
        : gReadSaveFormatVersion >= 24 ? ProductionKind::OrbitalStation : ProductionKind::Research;
    if (!readEnum(stream, value.kind, quint8(newestKind))) return;
    quint32 cost{}, design{};
    stream >> cost >> design;
    if (gReadSaveFormatVersion < 111 && value.kind == ProductionKind::Factory && cost > 6) {
        markCorrupt(stream); return;
    }
    value.remainingCost = gReadSaveFormatVersion < 111 && value.kind == ProductionKind::Factory
        ? cost + (kFactoryCost - 6) : cost;
    value.shipDesign = design;
    if(value.kind==ProductionKind::ShipRefit) {
        ShipRefitJob j;stream>>j.fleet>>j.source>>j.target;
        if(!j.fleet || !j.source || !j.target || j.source==j.target || j.target!=design){markCorrupt(stream);return;}
        value.refit=j;
    }
}

void writeProductionTemplate(QDataStream& stream, const ProductionTemplate& value)
{
    writeString(stream, value.name);
    stream << quint8(value.defaultForNewColonies) << quint32(value.items.size());
    for (const auto& item : value.items) { writeProductionItem(stream, item); writeProductionExtras(stream, item); }
}

void readProductionTemplate(QDataStream& stream, ProductionTemplate& value)
{
    quint8 isDefault{};
    quint32 count{};
    readString(stream, value.name);
    stream >> isDefault;
    if (isDefault > 1 || !readCount(stream, count) || count > 64) { markCorrupt(stream); return; }
    value.defaultForNewColonies = isDefault != 0;
    for (quint32 i = 0; i < count && stream.status() == QDataStream::Ok; ++i) {
        ProductionItem item;
        readProductionItem(stream, item);
        readProductionExtras(stream, item);
        value.items.push_back(item);
    }
}

void writePlanet(QDataStream& stream, const Planet& value)
{
    stream << static_cast<quint32>(value.id)
           << static_cast<quint32>(value.star);
    writeString(stream, value.name);
    stream << static_cast<qint32>(value.habitability)
           << static_cast<quint32>(value.owner)
           << static_cast<quint64>(value.population)
           << static_cast<quint32>(value.industry);

    stream << static_cast<quint32>(value.productionQueue.size());
    for (const auto& item : value.productionQueue) writeProductionItem(stream, item);
    writeMinerals(stream, value.minerals);
    stream << static_cast<quint32>(value.mines)
           << static_cast<quint8>(value.productionWaitingForMinerals ? 1 : 0)
           << static_cast<quint8>(value.productionWaitingForShipyard ? 1 : 0)
           << static_cast<quint8>(value.environment.temperature)
           << static_cast<quint8>(value.environment.gravity)
           << static_cast<quint8>(value.environment.radiation)
           << static_cast<quint8>(value.precursorArtifacts.present ? 1 : 0)
           << static_cast<quint8>(value.precursorArtifacts.claimed ? 1 : 0)
           << static_cast<quint32>(value.precursorArtifacts.discoveredBy)
           << static_cast<quint16>(value.precursorArtifacts.researchPoints);
    stream << quint8(value.observedHabitability.has_value());
    if (value.observedHabitability) stream << qint32(*value.observedHabitability);
    stream << quint8(value.observedConcentration.has_value());
    if (value.observedConcentration) writeMinerals(stream, *value.observedConcentration);

}

void readPlanet(QDataStream& stream, Planet& value)
{
    quint32 id{};
    quint32 star{};
    qint32 habitability{};
    quint32 owner{};
    quint64 population{};
    quint32 industry{};

    stream >> id >> star;
    readString(stream, value.name);
    stream >> habitability >> owner >> population >> industry;
    if (gReadSaveFormatVersion <= 17) {
        quint32 discardedProductionStockpile{};
        stream >> discardedProductionStockpile;
    }

    value.id = static_cast<PlanetId>(id);
    value.star = static_cast<StarId>(star);
    value.habitability = static_cast<std::int32_t>(habitability);
    value.owner = static_cast<PlayerId>(owner);
    value.population = migratedPopulation(stream, population, 1000);
    value.industry = static_cast<std::uint32_t>(industry);

    quint32 count{};
    if (!readCount(stream, count)) return;
    value.productionQueue.clear();
    value.productionQueue.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        ProductionItem item;
        readProductionItem(stream, item);
        if (stream.status() != QDataStream::Ok) return;
        if (item.kind != ProductionKind::Research || gReadSaveFormatVersion >= 59) value.productionQueue.push_back(item);
    }
    readMinerals(stream, value.minerals);

    quint32 mines{};
    quint8 waitingForMinerals{};
    stream >> mines >> waitingForMinerals;
    if (waitingForMinerals > 1) {
        markCorrupt(stream);
        return;
    }
    value.mines = static_cast<std::uint32_t>(mines);
    value.productionWaitingForMinerals = waitingForMinerals != 0;
    value.productionWaitingForShipyard = false;
    if (gReadSaveFormatVersion >= 24) {
        quint8 waitingForShipyard{};
        stream >> waitingForShipyard;
        if (waitingForShipyard > 1) {
            markCorrupt(stream);
            return;
        }
        value.productionWaitingForShipyard = waitingForShipyard != 0;
    }
    if (gReadSaveFormatVersion >= 25) {
        quint8 temperature{};
        quint8 gravity{};
        quint8 radiation{};
        stream >> temperature >> gravity >> radiation;
        if (temperature > 100 || gravity > 100 || radiation > 100) {
            markCorrupt(stream);
            return;
        }
        value.environment = {temperature, gravity, radiation};
    }
    if (gReadSaveFormatVersion >= 27) {
        quint8 present{};
        quint8 claimed{};
        quint32 discoveredBy{};
        quint16 researchPoints{};
        stream >> present >> claimed >> discoveredBy >> researchPoints;
        if (present > 1 || claimed > 1 || (claimed != 0 && present == 0)) {
            markCorrupt(stream);
            return;
        }
        value.precursorArtifacts = {
            present != 0,
            claimed != 0,
            static_cast<PlayerId>(discoveredBy),
            static_cast<std::uint16_t>(researchPoints),
        };
    }
    if (gReadSaveFormatVersion >= 31) {
        quint8 hasHabitability{}, hasConcentration{};
        stream >> hasHabitability;
        if (hasHabitability > 1) { markCorrupt(stream); return; }
        if (hasHabitability) {
            qint32 valueRead{};
            stream >> valueRead;
            if (valueRead < -100 || valueRead > 100) { markCorrupt(stream); return; }
            value.observedHabitability = valueRead;
        }
        stream >> hasConcentration;
        if (hasConcentration > 1) { markCorrupt(stream); return; }
        if (hasConcentration) {
            MineralCargo concentration;
            readMinerals(stream, concentration);
            for (double v : {concentration.ironium, concentration.boranium, concentration.germanium})
                if (!std::isfinite(v) || v < 0 || v > 100) { markCorrupt(stream); return; }
            value.observedConcentration = concentration;
        }
    }
}

void writeBattle(QDataStream& stream, const std::optional<SpaceBattleReport>& value)
{
    stream << quint8(value.has_value());
    if (!value) return;
    stream << quint64(value->observedTurn);
    writePosition(stream, value->position);
    stream << quint8(value->rounds) << quint8(value->stalemate) << quint8(value->logTruncated)
           << quint32(value->units.size());
    for (const auto& u : value->units) {
        stream << quint32(u.owner) << quint32(u.fleet) << quint32(u.design);
        writeString(stream, u.fleetName);
        writeString(stream, u.designName);
        stream << quint32(u.initialShips) << quint32(u.survivingShips) << u.remainingArmor << u.remainingShields;
        stream << quint32(u.station);
        stream << quint8(u.initiated) << quint8(u.attemptedWithdrawal) << quint8(u.withdrawalRound);
    }
    stream << quint32(value->shots.size());
    for (const auto& s : value->shots) {
        stream << quint8(s.round) << quint32(s.attacker) << quint32(s.target);
        writeEnum(stream, s.weapon);
        stream << quint64(s.fired) << quint64(s.hits) << s.range << s.shieldDamage << s.armorDamage << quint32(s.shipsDestroyed);
    }
}

void readBattle(QDataStream& stream, std::optional<SpaceBattleReport>& value)
{
    value.reset();
    quint8 present{};
    stream >> present;
    if (present > 1) { markCorrupt(stream); return; }
    if (!present) return;
    SpaceBattleReport battle;
    quint64 turn{};
    quint8 rounds{}, stalemate{}, truncated{};
    stream >> turn;
    readPosition(stream, battle.position);
    stream >> rounds >> stalemate >> truncated;
    if (rounds == 0 || rounds > kSpaceBattleRoundLimit || stalemate > 1 || truncated > 1) { markCorrupt(stream); return; }
    battle.observedTurn = turn;
    battle.rounds = rounds;
    battle.stalemate = stalemate;
    battle.logTruncated = truncated;
    quint32 count{};
    if (!readCount(stream, count) || count < 2) { markCorrupt(stream); return; }
    const auto validAmount = [](double n) { return std::isfinite(n) && n >= 0 && n <= 1e15; };
    for (quint32 i = 0; i < count; ++i) {
        SpaceBattleUnit u;
        quint32 owner{}, fleet{}, design{}, initial{}, surviving{};
        stream >> owner >> fleet >> design;
        readString(stream, u.fleetName);
        readString(stream, u.designName);
        stream >> initial >> surviving >> u.remainingArmor >> u.remainingShields;
        if(gReadSaveFormatVersion >= 65) stream >> u.station;
        if (gReadSaveFormatVersion >= 133) {
            quint8 initiated{}, attempted{};
            stream >> initiated >> attempted >> u.withdrawalRound;
            if (initiated > 1 || attempted > 1 || (attempted && u.station)
                || (u.withdrawalRound && (!attempted || !surviving || u.withdrawalRound > rounds))) {
                markCorrupt(stream);
                return;
            }
            u.initiated = initiated != 0;
            u.attemptedWithdrawal = attempted != 0;
        }
        if (!owner || (u.station ? (fleet || design || initial!=1) : (!fleet || !design)) || !initial || surviving > initial
            || !validAmount(u.remainingArmor) || !validAmount(u.remainingShields)
            || (surviving == 0 && (u.remainingArmor != 0 || u.remainingShields != 0))) { markCorrupt(stream); return; }
        u.owner = owner; u.fleet = fleet; u.design = design; u.initialShips = initial; u.survivingShips = surviving;
        battle.units.push_back(std::move(u));
    }
    if (!readCount(stream, count) || count > kSpaceBattleLogLimit) { markCorrupt(stream); return; }
    for (quint32 i = 0; i < count; ++i) {
        SpaceBattleShot s;
        quint8 round{};
        quint32 attacker{}, target{}, destroyed{};
        quint64 fired{}, hits{};
        stream >> round >> attacker >> target;
        if (!readEnum(stream, s.weapon, quint8(ShipComponentType::Superlatanium))) return;
        stream >> fired >> hits >> s.range >> s.shieldDamage >> s.armorDamage >> destroyed;
        const auto spec = component_spec(s.weapon);
        if (round == 0 || round > rounds || attacker >= battle.units.size() || target >= battle.units.size()
            || battle.units[attacker].owner == battle.units[target].owner || hits > fired
            || destroyed > battle.units[target].initialShips
            || (spec.kind != ShipComponentKind::BeamWeapon && spec.kind != ShipComponentKind::Torpedo)
            || !validAmount(s.range) || s.range > spec.weaponRange + 1e-6
            || !validAmount(s.shieldDamage) || !validAmount(s.armorDamage)) { markCorrupt(stream); return; }
        s.round = round; s.attacker = attacker; s.target = target; s.fired = fired; s.hits = hits; s.shipsDestroyed = destroyed;
        battle.shots.push_back(s);
    }
    value = std::move(battle);
}

bool hasLossPayload(GameEventKind kind)
{
    return kind == GameEventKind::GroundInvasionWon || kind == GameEventKind::GroundInvasionLost
        || kind == GameEventKind::GroundDefenseWon || kind == GameEventKind::ColonyLost
        || kind == GameEventKind::Bombardment || kind == GameEventKind::MineStrike;
}

bool hasLossPayload(PlayerReportKind kind)
{
    return kind == PlayerReportKind::GroundInvasionWon || kind == PlayerReportKind::GroundInvasionLost
        || kind == PlayerReportKind::GroundDefenseWon || kind == PlayerReportKind::ColonyLost
        || kind == PlayerReportKind::Bombardment || kind == PlayerReportKind::MineStrike;
}

void writeLosses(QDataStream& stream, const std::optional<OperationalLossReport>& losses)
{
    stream << quint8(losses.has_value());
    if (!losses) return;
    writeEnum(stream, losses->kind);
    stream << quint64(losses->ownColonistsLost) << quint64(losses->opposingColonistsLost)
           << quint64(losses->ownInstallationsLost) << quint64(losses->opposingInstallationsLost)
           << quint64(losses->ownShipsLost);
}

void readLosses(QDataStream& stream, std::optional<OperationalLossReport>& losses)
{
    quint8 present{}; stream >> present;
    if (present > 1) { markCorrupt(stream); return; }
    if (!present) { losses.reset(); return; }
    OperationalLossReport value;
    if (!readEnum(stream, value.kind, quint8(OperationalLossKind::Mines))) return;
    quint64 own{}, opposing{}, ownInstallations{}, opposingInstallations{}, ships{};
    stream >> own >> opposing >> ownInstallations >> opposingInstallations >> ships;
    value.ownColonistsLost = own; value.opposingColonistsLost = opposing;
    value.ownInstallationsLost = ownInstallations; value.opposingInstallationsLost = opposingInstallations;
    value.ownShipsLost = ships;
    if ((value.kind != OperationalLossKind::Bombardment && (ownInstallations || opposingInstallations))
        || (value.kind != OperationalLossKind::Mines && ships)
        || (value.kind == OperationalLossKind::Mines && opposing)) markCorrupt(stream);
    losses = value;
}

bool lossesMatchEvent(const std::optional<OperationalLossReport>& losses, GameEventKind kind)
{
    if (!losses) return true; // Earlier packets may have no exact summary.
    switch (losses->kind) {
    case OperationalLossKind::Ground:
        return kind == GameEventKind::GroundInvasionWon || kind == GameEventKind::GroundInvasionLost
            || kind == GameEventKind::GroundDefenseWon || kind == GameEventKind::ColonyLost;
    case OperationalLossKind::Bombardment: return kind == GameEventKind::Bombardment;
    case OperationalLossKind::Mines: return kind == GameEventKind::MineStrike;
    }
    return false;
}

bool lossesMatchReport(const std::optional<OperationalLossReport>& losses, PlayerReportKind kind)
{
    if (!losses) return true;
    switch (kind) {
    case PlayerReportKind::GroundInvasionWon: return lossesMatchEvent(losses, GameEventKind::GroundInvasionWon);
    case PlayerReportKind::GroundInvasionLost: return lossesMatchEvent(losses, GameEventKind::GroundInvasionLost);
    case PlayerReportKind::GroundDefenseWon: return lossesMatchEvent(losses, GameEventKind::GroundDefenseWon);
    case PlayerReportKind::ColonyLost: return lossesMatchEvent(losses, GameEventKind::ColonyLost);
    case PlayerReportKind::Bombardment: return lossesMatchEvent(losses, GameEventKind::Bombardment);
    case PlayerReportKind::MineStrike: return lossesMatchEvent(losses, GameEventKind::MineStrike);
    default: return false;
    }
}

void writeGameEvent(QDataStream& stream, const GameEvent& value)
{
    stream << static_cast<quint64>(value.id)
           << static_cast<quint64>(value.turn)
           << static_cast<quint64>(value.observedTurn)
           << static_cast<quint32>(value.recipient);
    writeEnum(stream, value.kind);
    writeEnum(stream, value.severity);
    stream << static_cast<quint32>(value.star)
           << static_cast<quint32>(value.planet)
           << static_cast<quint32>(value.fleet)
           << static_cast<quint32>(value.shipDesign);
    writeEnum(stream, value.productionKind);
    stream << value.position.x << value.position.y
           << static_cast<qint32>(value.quantity);
    writeEnum(stream, value.surveyLevel);
    writeEnum(stream, value.researchField);
    stream << static_cast<quint8>(value.technologyLevel)
           << static_cast<quint8>(value.precursorArtifactHint ? 1 : 0);
    writeMinerals(stream, value.deliveredMinerals);
    stream << static_cast<quint64>(value.deliveredColonists);
    stream << static_cast<quint32>(value.contactOwner);
    stream << static_cast<quint32>(value.wormholeEndpoint);
    if (value.kind == GameEventKind::SpaceBattle) writeBattle(stream, value.battle);
    if (hasLossPayload(value.kind)) writeLosses(stream, value.losses);
    if (is_visitor_event(value.kind))
        writeEnum(stream, value.visitorProfile);
}

void readGameEvent(QDataStream& stream, GameEvent& value)
{
    quint64 id{};
    quint64 turn{};
    quint64 observedTurn{};
    quint32 recipient{};
    quint32 star{};
    quint32 planet{};
    quint32 fleet{};
    quint32 shipDesign{};
    qint32 quantity{};
    quint8 technologyLevel{};
    stream >> id >> turn >> observedTurn >> recipient;
    const auto newestEventKind = gReadSaveFormatVersion >= 141 ? GameEventKind::FleetFittingScanned
        : gReadSaveFormatVersion >= 138 ? GameEventKind::RadioSilenceEnded
            : gReadSaveFormatVersion >= 137 ? GameEventKind::DecoyBroadcastStatus
            : gReadSaveFormatVersion >= 135 ? GameEventKind::MobileStargateTransitFailed
            : gReadSaveFormatVersion >= 134 ? GameEventKind::RemoteGeologyObserved : gReadSaveFormatVersion >= 121 ? GameEventKind::NativeOrbitalSupportFailure : gReadSaveFormatVersion >= 119 ? GameEventKind::NativeOrbitalRadiationLoss : gReadSaveFormatVersion >= 118 ? GameEventKind::RemoteMiningOutput : gReadSaveFormatVersion >= 114 ? GameEventKind::VisitorCourseChanged : gReadSaveFormatVersion >= 109 ? GameEventKind::FleetScrapStatus : gReadSaveFormatVersion >= 97 ? GameEventKind::OrbitalBaseStatus : gReadSaveFormatVersion >= 89 ? GameEventKind::VisitorDeparted : gReadSaveFormatVersion >= 87 ? GameEventKind::ResonanceProjectStatus : gReadSaveFormatVersion >= 86 ? GameEventKind::SampleHoldFull : gReadSaveFormatVersion >= 85 ? GameEventKind::LandingBlocked : gReadSaveFormatVersion >= 82 ? GameEventKind::OutpostFuelExhausted : gReadSaveFormatVersion >= 81 ? GameEventKind::StargateTransitFailed : gReadSaveFormatVersion >= 80 ? GameEventKind::InterstellarMediumObserved : gReadSaveFormatVersion >= 79 ? GameEventKind::UnknownObjectObserved : gReadSaveFormatVersion >= 78 ? GameEventKind::PlanetaryAftermath : gReadSaveFormatVersion >= 66 ? GameEventKind::SensorInterferenceChanged : gReadSaveFormatVersion >= 62 ? GameEventKind::EmissionDetected : gReadSaveFormatVersion >= 61 ? GameEventKind::SpaceBattle : gReadSaveFormatVersion >= 54
        ? GameEventKind::WormholeCollapsed : gReadSaveFormatVersion >= 53
        ? GameEventKind::FleetMobilityRestored : gReadSaveFormatVersion >= 46
        ? GameEventKind::EnemyFleetLost : gReadSaveFormatVersion >= 44
        ? GameEventKind::FreightDelivered : gReadSaveFormatVersion >= 36
        ? GameEventKind::ColonyLost
        : gReadSaveFormatVersion >= 27
            ? GameEventKind::PrecursorArtifactsDiscovered
            : GameEventKind::ProductionWaitingForShipyard;
    if (!readEnum(stream, value.kind, static_cast<quint8>(newestEventKind))) return;
    if (!readEnum(stream, value.severity, static_cast<quint8>(GameEventSeverity::Critical))) return;
    stream >> star >> planet >> fleet >> shipDesign;
    if (!readEnum(stream, value.productionKind, static_cast<quint8>(gReadSaveFormatVersion >= 132 ? ProductionKind::WormholeExperiment : gReadSaveFormatVersion >= 131 ? ProductionKind::AtmosphericRegulator : gReadSaveFormatVersion >= 127 ? ProductionKind::ShipRefit : gReadSaveFormatVersion >= 126 ? ProductionKind::ClimateStabilizer : gReadSaveFormatVersion >= 111 ? ProductionKind::UpgradeMine : gReadSaveFormatVersion >= 94 ? ProductionKind::OrbitalHabitat : gReadSaveFormatVersion >= 92 ? ProductionKind::AdaptiveMagnetosphere : gReadSaveFormatVersion >= 87 ? ProductionKind::ResonanceLaboratory : gReadSaveFormatVersion >= 85 ? ProductionKind::OrbitalShades : gReadSaveFormatVersion >= 78 ? ProductionKind::CleanupContamination : gReadSaveFormatVersion >= 77 ? ProductionKind::ReconstructMine : gReadSaveFormatVersion >= 71 ? ProductionKind::PlanetaryRadar : gReadSaveFormatVersion >= 65 ? ProductionKind::ColonyDefense : gReadSaveFormatVersion >= 59 ? ProductionKind::Terraforming : ProductionKind::OrbitalStation))) return;
    stream >> value.position.x >> value.position.y >> quantity;
    const auto newestSurveyLevel = gReadSaveFormatVersion >= 28
        ? SurveyLevel::DeepSurvey
        : SurveyLevel::GeologicalSurvey;
    if (!readEnum(stream, value.surveyLevel, static_cast<quint8>(newestSurveyLevel))) return;
    if (!readEnum(stream, value.researchField, static_cast<quint8>(ResearchField::Weapons))) return;
    stream >> technologyLevel;
    quint8 precursorArtifactHint{};
    if (gReadSaveFormatVersion >= 28) {
        stream >> precursorArtifactHint;
        if (precursorArtifactHint > 1) {
            markCorrupt(stream);
            return;
        }
    }
    if (!std::isfinite(value.position.x) || !std::isfinite(value.position.y)) {
        markCorrupt(stream);
        return;
    }
    value.id = static_cast<std::uint64_t>(id);
    value.turn = static_cast<std::uint64_t>(turn);
    value.observedTurn = static_cast<std::uint64_t>(observedTurn);
    value.recipient = static_cast<PlayerId>(recipient);
    value.star = static_cast<StarId>(star);
    value.planet = static_cast<PlanetId>(planet);
    value.fleet = static_cast<FleetId>(fleet);
    value.shipDesign = static_cast<ShipDesignId>(shipDesign);
    value.quantity = static_cast<std::int32_t>(quantity);
    value.technologyLevel = static_cast<std::uint8_t>(technologyLevel);
    value.precursorArtifactHint = precursorArtifactHint != 0;
    if (gReadSaveFormatVersion >= 44) {
        readMinerals(stream, value.deliveredMinerals);
        quint64 colonists{};
        stream >> colonists;
        value.deliveredColonists = colonists;
    }
    if (gReadSaveFormatVersion >= 46) {
        quint32 owner{};
        stream >> owner;
        value.contactOwner = owner;
    }
    if (gReadSaveFormatVersion >= 54) {
        quint32 endpoint{};
        stream >> endpoint;
        value.wormholeEndpoint = endpoint;
    }
    if (gReadSaveFormatVersion >= 61 && value.kind == GameEventKind::SpaceBattle) {
        readBattle(stream, value.battle);
        if (!value.battle || value.battle->observedTurn != value.observedTurn
            || !same_position(value.battle->position, value.position)
            || std::none_of(value.battle->units.begin(), value.battle->units.end(),
                [&](const auto& unit) { return unit.owner == value.recipient; })) markCorrupt(stream);
    }
    if (gReadSaveFormatVersion >= 64 && hasLossPayload(value.kind)) {
        readLosses(stream, value.losses);
        if (!lossesMatchEvent(value.losses, value.kind)) markCorrupt(stream);
    }
    if (gReadSaveFormatVersion >= 113 && is_visitor_event(value.kind))
        readEnum(stream, value.visitorProfile, quint8(VisitorProfile::Shieldwright));
    if (value.kind == GameEventKind::RemoteGeologyObserved
        && (!value.planet || !value.fleet || !value.observedTurn
            || !remote_geology_bands_valid(value.deliveredMinerals))) markCorrupt(stream);
    if (value.kind == GameEventKind::MobileStargateTransit || value.kind == GameEventKind::MobileStargateTransitFailed) {
        const bool success = value.kind == GameEventKind::MobileStargateTransit;
        if (!value.fleet || !value.observedTurn || (success ? value.quantity <= 0 : value.quantity != 0)) markCorrupt(stream);
    }
}

bool readArchiveCount(QDataStream& stream, quint32& count, qint64 minimumItemBytes)
{
    stream >> count;
    // A short file must not reserve a large array of GameEvent objects.
    if (stream.status() != QDataStream::Ok || count > kMaxArchiveItems
        || (!stream.device()->isSequential() && stream.device()->bytesAvailable() < count * minimumItemBytes)) {
        markCorrupt(stream);
        return false;
    }
    return true;
}

bool readMessageArchive(QDataStream& stream, std::vector<GameEvent>& events)
{
    // Even v26 had IDs, dates, position, quantity and event tags (70 bytes).
    quint32 count{};
    if (!readArchiveCount(stream, count, 70)) return false;
    events.clear();
    events.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        readGameEvent(stream, events.emplace_back());
        if (stream.status() != QDataStream::Ok) return false;
    }
    return true;
}

void writeMessageIds(QDataStream& stream, const std::vector<std::uint64_t>& ids)
{
    stream << static_cast<quint32>(ids.size());
    for (const auto id : ids) stream << static_cast<quint64>(id);
}

void readMessageIds(QDataStream& stream, std::vector<std::uint64_t>& ids)
{
    quint32 count{};
    if (!readArchiveCount(stream, count, sizeof(quint64))) return;
    ids.clear();
    ids.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        quint64 id{};
        stream >> id;
        if (stream.status() != QDataStream::Ok) return;
        ids.push_back(static_cast<std::uint64_t>(id));
    }
}

void writeOrbitalStation(QDataStream& stream, const OrbitalStation& value)
{
    stream << static_cast<quint32>(value.id)
           << static_cast<quint32>(value.owner)
           << static_cast<quint32>(value.planet);
    writeString(stream, value.name);
    writeEnum(stream, value.hull);
    stream << static_cast<quint32>(value.modules.size());
    for (const auto module : value.modules) writeEnum(stream, module);
}

void readOrbitalStation(QDataStream& stream, OrbitalStation& value)
{
    quint32 id{};
    quint32 owner{};
    quint32 planet{};
    stream >> id >> owner >> planet;
    value.id = static_cast<OrbitalStationId>(id);
    value.owner = static_cast<PlayerId>(owner);
    value.planet = static_cast<PlanetId>(planet);
    readString(stream, value.name);
    if (!readEnum(
            stream, value.hull, static_cast<quint8>(gReadSaveFormatVersion >= 122 ? kLastOrbitalStationHull : gReadSaveFormatVersion >= 65 ? OrbitalStationHullType::Fortress : OrbitalStationHullType::OrbitalDock))) {
        return;
    }
    quint32 count{};
    if (!readCount(stream, count)) return;
    value.modules.clear();
    value.modules.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        OrbitalStationModule module{};
        if (!readEnum(
                stream, module, static_cast<quint8>(OrbitalStationModule::RefuelingDepot))) {
            return;
        }
        if (std::find(value.modules.begin(), value.modules.end(), module) != value.modules.end()) {
            markCorrupt(stream);
            return;
        }
        value.modules.push_back(module);
    }
}

void writeEmpireTurnStatistics(QDataStream& stream, const EmpireTurnStatistics& value)
{
    stream << static_cast<quint64>(value.turn)
           << static_cast<quint64>(value.population)
           << static_cast<quint32>(value.colonies)
           << static_cast<quint32>(value.factories)
           << static_cast<quint32>(value.mines)
           << static_cast<quint32>(value.productionOutput);
    writeMinerals(stream, value.minerals);
    stream << static_cast<quint32>(value.fleets)
           << static_cast<quint32>(value.ships)
           << value.fleetMass;
    for (const auto level : value.technologyLevels) stream << static_cast<quint8>(level);
    for (const auto progress : value.technologyProgress) stream << static_cast<quint32>(progress);
    stream << static_cast<quint32>(value.colonyHistory.size());
    for (const auto& colony : value.colonyHistory) {
        stream << static_cast<quint32>(colony.planet)
               << static_cast<quint64>(colony.population)
               << static_cast<quint32>(colony.factories)
               << static_cast<quint32>(colony.mines)
               << static_cast<quint32>(colony.productionOutput);
        writeMinerals(stream, colony.minerals);
        writeMinerals(stream, colony.extraction);
        writeMinerals(stream, colony.freightDelivered);
        stream << static_cast<quint64>(colony.colonistsDelivered);
    }
    writeMinerals(stream, value.extraction);
    stream << static_cast<quint8>(value.extractionRecorded ? 1 : 0);
    stream << static_cast<quint32>(value.milestones.size());
    for (const auto& marker : value.milestones) {
        stream << static_cast<quint64>(marker.eventId)
               << static_cast<quint64>(marker.observedTurn);
        writeEnum(stream, marker.kind);
        stream << static_cast<quint32>(marker.planet);
        writeEnum(stream, marker.researchField);
        stream << static_cast<quint8>(marker.technologyLevel);
        stream << static_cast<quint32>(marker.fleet);
    }
    writeMinerals(stream, value.freightDelivered);
    stream << static_cast<quint64>(value.colonistsDelivered)
           << static_cast<quint8>(value.freightRecorded ? 1 : 0);
    writeMinerals(stream, value.remoteExtraction);
    stream << static_cast<quint8>(value.remoteExtractionRecorded ? 1 : 0)
           << static_cast<quint32>(value.remoteMineHistory.size());
    for (const auto& site : value.remoteMineHistory) {
        stream << static_cast<quint32>(site.planet);
        writeMinerals(stream, site.extraction);
    }
    stream << static_cast<quint32>(value.fleetHistory.size());
    for (const auto& fleet : value.fleetHistory)
        stream << static_cast<quint32>(fleet.fleet)
               << static_cast<quint32>(fleet.ships)
               << fleet.grossMass << fleet.fuel;
    stream << static_cast<quint8>(value.fleetCargoRecorded ? 1 : 0);
    for (const auto& fleet : value.fleetHistory) {
        writeMinerals(stream, fleet.minerals);
        stream << static_cast<quint64>(fleet.colonists);
    }
    stream << static_cast<quint8>(value.fleetDamageRecorded ? 1 : 0);
    for (const auto& fleet : value.fleetHistory) stream << fleet.damagePercent;
}

void readEmpireTurnStatistics(QDataStream& stream, EmpireTurnStatistics& value)
{
    quint64 turn{};
    quint64 population{};
    quint32 colonies{};
    quint32 factories{};
    quint32 mines{};
    quint32 productionOutput{};
    stream >> turn >> population >> colonies >> factories >> mines >> productionOutput;
    value.turn = static_cast<std::uint64_t>(turn);
    value.population = migratedPopulation(stream, population, 1000);
    value.colonies = static_cast<std::uint32_t>(colonies);
    value.factories = static_cast<std::uint32_t>(factories);
    value.mines = static_cast<std::uint32_t>(mines);
    value.productionOutput = static_cast<std::uint32_t>(productionOutput);
    readMinerals(stream, value.minerals);
    quint32 fleets{};
    quint32 ships{};
    stream >> fleets >> ships >> value.fleetMass;
    value.fleets = static_cast<std::uint32_t>(fleets);
    value.ships = static_cast<std::uint32_t>(ships);
    for (auto& level : value.technologyLevels) {
        quint8 stored{};
        stream >> stored;
        level = static_cast<std::uint8_t>(stored);
    }
    for (auto& progress : value.technologyProgress) {
        quint32 stored{};
        stream >> stored;
        progress = static_cast<std::uint32_t>(stored);
    }
    if (gReadSaveFormatVersion >= 37) {
        quint32 count{};
        if (!readCount(stream, count)) return;
        value.colonyHistory.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            ColonyTurnStatistics colony;
            quint32 planet{};
            quint64 population{};
            stream >> planet >> population >> colony.factories >> colony.mines
                   >> colony.productionOutput;
            colony.planet = static_cast<PlanetId>(planet);
            colony.population = static_cast<std::uint64_t>(population);
            readMinerals(stream, colony.minerals);
            if (gReadSaveFormatVersion >= 38) readMinerals(stream, colony.extraction);
            if (gReadSaveFormatVersion >= 41) {
                readMinerals(stream, colony.freightDelivered);
                quint64 colonistsDelivered{};
                stream >> colonistsDelivered;
                colony.colonistsDelivered = colonistsDelivered;
            }
            if (colony.planet == 0 || std::any_of(value.colonyHistory.begin(),
                    value.colonyHistory.end(), [&](const auto& other) {
                        return other.planet == colony.planet;
                    })) {
                markCorrupt(stream);
                return;
            }
            value.colonyHistory.push_back(colony);
        }
    }
    if (gReadSaveFormatVersion >= 38) {
        readMinerals(stream, value.extraction);
        quint8 recorded{};
        stream >> recorded;
        if (recorded > 1) markCorrupt(stream);
        value.extractionRecorded = recorded == 1;
    }
    if (gReadSaveFormatVersion >= 40) {
        quint32 count{};
        if (!readCount(stream, count)) return;
        value.milestones.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            HistoryMilestone marker;
            quint64 id{}, observedTurn{};
            quint32 planet{};
            stream >> id >> observedTurn;
            if (!readEnum(stream, marker.kind,
                    static_cast<quint8>(gReadSaveFormatVersion >= 85 ? HistoryMilestoneKind::EngineeringDismantled : gReadSaveFormatVersion >= 79 ? HistoryMilestoneKind::UnknownObjectStudied : gReadSaveFormatVersion >= 78 ? HistoryMilestoneKind::ContaminationCleanup : gReadSaveFormatVersion >= 77 ? HistoryMilestoneKind::Reconstruction : gReadSaveFormatVersion >= 66 ? HistoryMilestoneKind::SensorInterferenceChanged : gReadSaveFormatVersion >= 64 ? HistoryMilestoneKind::MineStrike : gReadSaveFormatVersion >= 61 ? HistoryMilestoneKind::SpaceBattle : gReadSaveFormatVersion >= 44
                        ? gReadSaveFormatVersion >= 51
                            ? HistoryMilestoneKind::GroundDefenseWon
                            : HistoryMilestoneKind::FleetStalledForFuel
                        : HistoryMilestoneKind::ResearchCompleted))) return;
            stream >> planet;
            if (!readEnum(stream, marker.researchField,
                    static_cast<quint8>(ResearchField::Weapons))) return;
            stream >> marker.technologyLevel;
            if (gReadSaveFormatVersion >= 44) {
                quint32 fleet{};
                stream >> fleet;
                marker.fleet = fleet;
            }
            marker.eventId = id;
            marker.observedTurn = observedTurn;
            marker.planet = planet;
            const bool fleetEvent = marker.kind == HistoryMilestoneKind::FleetStalledForFuel
                || marker.kind == HistoryMilestoneKind::EnemyFleetDetected
                || marker.kind == HistoryMilestoneKind::EnemyFleetLost
                || marker.kind == HistoryMilestoneKind::EnemyFleetReclassified
                || (marker.kind == HistoryMilestoneKind::SensorInterferenceChanged && marker.fleet!=0)
                || marker.kind == HistoryMilestoneKind::SpaceBattle
                || marker.kind == HistoryMilestoneKind::MineStrike;
            if (marker.eventId == 0 || marker.observedTurn > value.turn
                || (marker.kind==HistoryMilestoneKind::UnknownObjectReported || marker.kind==HistoryMilestoneKind::UnknownObjectStudied ? false : marker.kind == HistoryMilestoneKind::ResearchCompleted
                    ? marker.technologyLevel == 0
                    : fleetEvent ? (marker.fleet == 0 && (marker.kind != HistoryMilestoneKind::SpaceBattle || marker.planet == 0)) : marker.planet == 0)
                || std::any_of(value.milestones.begin(), value.milestones.end(), [&](const auto& other) {
                    return other.eventId == marker.eventId;
                })) {
                markCorrupt(stream);
                return;
            }
            value.milestones.push_back(marker);
        }
    }
    if (gReadSaveFormatVersion >= 41) {
        readMinerals(stream, value.freightDelivered);
        quint8 recorded{};
        quint64 colonistsDelivered{};
        stream >> colonistsDelivered >> recorded;
        value.colonistsDelivered = colonistsDelivered;
        if (recorded > 1) markCorrupt(stream);
        value.freightRecorded = recorded == 1;
    }
    if (gReadSaveFormatVersion >= 42) {
        readMinerals(stream, value.remoteExtraction);
        quint8 recorded{};
        stream >> recorded;
        if (recorded > 1) markCorrupt(stream);
        value.remoteExtractionRecorded = recorded == 1;
        quint32 count{};
        if (!readCount(stream, count)) return;
        value.remoteMineHistory.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            RemoteMineTurnStatistics site;
            quint32 planet{};
            stream >> planet;
            site.planet = planet;
            readMinerals(stream, site.extraction);
            if (site.planet == 0 || std::any_of(value.remoteMineHistory.begin(),
                    value.remoteMineHistory.end(), [&](const auto& other) {
                        return other.planet == site.planet;
                    })) {
                markCorrupt(stream);
                return;
            }
            value.remoteMineHistory.push_back(site);
        }
    }
    if (gReadSaveFormatVersion >= 47) {
        quint32 count{};
        if (!readCount(stream, count)) return;
        value.fleetHistory.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            FleetTurnStatistics fleet;
            stream >> fleet.fleet >> fleet.ships >> fleet.grossMass >> fleet.fuel;
            if (fleet.fleet == 0 || fleet.ships == 0
                || std::any_of(value.fleetHistory.begin(), value.fleetHistory.end(),
                    [&](const auto& other) { return other.fleet == fleet.fleet; })) {
                markCorrupt(stream);
                return;
            }
            value.fleetHistory.push_back(fleet);
        }
    }
    if (gReadSaveFormatVersion >= 49) {
        quint8 recorded{};
        stream >> recorded;
        if (recorded > 1) { markCorrupt(stream); return; }
        value.fleetCargoRecorded = recorded == 1;
        for (auto& fleet : value.fleetHistory) {
            readMinerals(stream, fleet.minerals);
            quint64 colonists{};
            stream >> colonists;
            fleet.colonists = colonists;
        }
    }
    if (gReadSaveFormatVersion >= 50) {
        quint8 recorded{};
        stream >> recorded;
        if (recorded > 1) { markCorrupt(stream); return; }
        value.fleetDamageRecorded = recorded == 1;
        for (auto& fleet : value.fleetHistory) stream >> fleet.damagePercent;
    }
}

bool validEmpireTurnStatistics(const EmpireTurnStatistics& value)
{
    const auto validAmount = [](double amount) {
        return std::isfinite(amount) && amount >= 0.0;
    };
    return value.turn != 0
        && validAmount(value.minerals.ironium)
        && validAmount(value.minerals.boranium)
        && validAmount(value.minerals.germanium)
        && validAmount(value.extraction.ironium)
        && validAmount(value.extraction.boranium)
        && validAmount(value.extraction.germanium)
        && validAmount(value.freightDelivered.ironium)
        && validAmount(value.freightDelivered.boranium)
        && validAmount(value.freightDelivered.germanium)
        && validAmount(value.remoteExtraction.ironium)
        && validAmount(value.remoteExtraction.boranium)
        && validAmount(value.remoteExtraction.germanium)
        && validAmount(value.fleetMass)
        && std::all_of(value.colonyHistory.begin(), value.colonyHistory.end(),
            [&](const auto& colony) {
                return colony.planet != 0
                    && validAmount(colony.minerals.ironium)
                    && validAmount(colony.minerals.boranium)
                    && validAmount(colony.minerals.germanium)
                    && validAmount(colony.extraction.ironium)
                    && validAmount(colony.extraction.boranium)
                    && validAmount(colony.extraction.germanium)
                    && validAmount(colony.freightDelivered.ironium)
                    && validAmount(colony.freightDelivered.boranium)
                    && validAmount(colony.freightDelivered.germanium);
            })
        && std::all_of(value.remoteMineHistory.begin(), value.remoteMineHistory.end(),
            [&](const auto& site) {
                return site.planet != 0
                    && validAmount(site.extraction.ironium)
                    && validAmount(site.extraction.boranium)
                    && validAmount(site.extraction.germanium);
            })
        && std::all_of(value.fleetHistory.begin(), value.fleetHistory.end(),
            [&](const auto& fleet) {
                return fleet.fleet != 0 && fleet.ships != 0
                    && validAmount(fleet.grossMass) && validAmount(fleet.fuel)
                    && validAmount(fleet.minerals.ironium)
                    && validAmount(fleet.minerals.boranium)
                    && validAmount(fleet.minerals.germanium)
                    && validAmount(fleet.damagePercent) && fleet.damagePercent <= 100.0;
            });
}

void writePlayer(QDataStream& stream, const Player& value)
{
    stream << static_cast<quint32>(value.id);
    writeString(stream, value.name);
    stream << static_cast<quint32>(value.surveyedStars.size());
    for (const auto star : value.surveyedStars) stream << static_cast<quint32>(star);
    stream << static_cast<quint32>(value.surveyKnowledge.size());
    for (const auto& knowledge : value.surveyKnowledge) {
        stream << static_cast<quint32>(knowledge.star);
        writeEnum(stream, knowledge.level);
        stream << static_cast<quint64>(knowledge.observedTurn);
        stream << quint8(knowledge.observedOwner.has_value());
        if (knowledge.observedOwner) stream << quint32(*knowledge.observedOwner);
    }
    stream << static_cast<quint32>(value.pendingSurveyReports.size());
    for (const auto& report : value.pendingSurveyReports) {
        stream << static_cast<quint32>(report.star)
               << static_cast<quint32>(report.sourceFleet)
               << static_cast<quint64>(report.observedTurn)
               << static_cast<quint64>(report.deliveryTurn);
        writeEnum(stream, report.level);
        stream << quint8(report.observedOwner.has_value());
        if (report.observedOwner) stream << quint32(*report.observedOwner);
    }
    stream << static_cast<quint32>(value.pendingPlayerReports.size());
    for (const auto& report : value.pendingPlayerReports) {
        writeEnum(stream, report.kind);
        stream << static_cast<quint64>(report.observedTurn)
               << static_cast<quint64>(report.deliveryTurn)
               << static_cast<quint32>(report.star)
               << static_cast<quint32>(report.planet)
               << static_cast<quint32>(report.fleet)
               << static_cast<quint32>(report.shipDesign);
        writeEnum(stream, report.productionKind);
        writePosition(stream, report.position);
        stream << static_cast<quint32>(report.quantity);
        writeEnum(stream, report.researchField);
        stream << static_cast<quint8>(report.technologyLevel);
        writeMinerals(stream, report.deliveredMinerals);
        stream << static_cast<quint64>(report.deliveredColonists);
        writePosition(stream, report.contactPosition);
        stream << static_cast<quint32>(report.contactOwner);
        if (report.kind == PlayerReportKind::SpaceBattle) writeBattle(stream, report.battle);
        if (hasLossPayload(report.kind)) writeLosses(stream, report.losses);
        if(report.kind==PlayerReportKind::TransportLineDelivery) {
            stream<<quint32(report.transportLine)<<quint64(report.transportRevision);
            if(report.planet && report.transportDestinationFleet)stream.setStatus(QDataStream::WriteFailed);
            if(!report.planet)stream<<quint32(report.transportDestinationFleet);
        }
        else if(report.transportLine || report.transportRevision || report.transportDestinationFleet)stream.setStatus(QDataStream::WriteFailed);
    }
    stream << value.race.radiationTolerance
           << static_cast<quint8>(value.race.radiationImmune ? 1 : 0);
    for (const auto level : value.technology.levels) stream << static_cast<quint8>(level);
    for (const auto progress : value.technology.progress) stream << static_cast<quint32>(progress);
    writeEnum(stream, value.technology.focus);
    stream << static_cast<quint8>(value.technology.researchActive ? 1 : 0);
    stream << static_cast<quint32>(value.technology.queuedFocuses.size());
    for (const auto field : value.technology.queuedFocuses) writeEnum(stream, field);
    stream << static_cast<quint8>(value.technology.researchAllocationPercent);
    writeEnum(stream, value.race.primaryTrait);
    stream << static_cast<quint8>(value.race.habitableTemperature.minimum)
           << static_cast<quint8>(value.race.habitableTemperature.maximum)
           << static_cast<quint8>(value.race.habitableGravity.minimum)
           << static_cast<quint8>(value.race.habitableGravity.maximum)
           << static_cast<quint8>(value.race.habitableRadiation.minimum)
           << static_cast<quint8>(value.race.habitableRadiation.maximum);
    stream << static_cast<quint32>(value.history.size());
    for (const auto& snapshot : value.history) writeEmpireTurnStatistics(stream, snapshot);
    stream << quint8(value.race.environmentBased);
    stream << static_cast<quint32>(value.observedEnemyFleets.size());
    for (const auto& contact : value.observedEnemyFleets) {
        stream << static_cast<quint32>(contact.fleet)
               << static_cast<quint32>(contact.owner);
        writePosition(stream, contact.lastPosition);
        stream << static_cast<quint32>(contact.reportingFleet)
               << static_cast<quint32>(contact.reportingColony);
    }

}

void readPlayer(QDataStream& stream, Player& value)
{
    quint32 id{};
    stream >> id;
    value.id = static_cast<PlayerId>(id);
    readString(stream, value.name);

    quint32 count{};
    if (!readCount(stream, count)) return;
    value.surveyedStars.clear();
    value.surveyedStars.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        quint32 star{};
        stream >> star;
        value.surveyedStars.push_back(static_cast<StarId>(star));
    }

    if (!readCount(stream, count)) return;
    value.surveyKnowledge.clear();
    value.surveyKnowledge.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        quint32 star{};
        quint64 observedTurn{};
        SurveyLevel level{};
        stream >> star;
        const auto newestSurveyLevel = gReadSaveFormatVersion >= 28
            ? SurveyLevel::DeepSurvey
            : SurveyLevel::GeologicalSurvey;
        if (!readEnum(stream, level, static_cast<quint8>(newestSurveyLevel))) return;
        stream >> observedTurn;
        std::optional<PlayerId> observedOwner;
        if (gReadSaveFormatVersion >= 35) {
            quint8 hasOwner{};
            stream >> hasOwner;
            if (hasOwner > 1) { markCorrupt(stream); return; }
            if (hasOwner) {
                quint32 owner{};
                stream >> owner;
                observedOwner = static_cast<PlayerId>(owner);
            }
        }
        value.surveyKnowledge.push_back({
            static_cast<StarId>(star),
            level,
            static_cast<std::uint64_t>(observedTurn),
            observedOwner,
        });
    }

    if (!readCount(stream, count)) return;
    value.pendingSurveyReports.clear();
    value.pendingSurveyReports.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        quint32 star{};
        quint32 sourceFleet{};
        quint64 observedTurn{};
        quint64 deliveryTurn{};
        SurveyLevel level{};
        stream >> star >> sourceFleet >> observedTurn >> deliveryTurn;
        const auto newestSurveyLevel = gReadSaveFormatVersion >= 28
            ? SurveyLevel::DeepSurvey
            : SurveyLevel::GeologicalSurvey;
        if (!readEnum(stream, level, static_cast<quint8>(newestSurveyLevel))) return;
        std::optional<PlayerId> observedOwner;
        if (gReadSaveFormatVersion >= 35) {
            quint8 hasOwner{};
            stream >> hasOwner;
            if (hasOwner > 1) { markCorrupt(stream); return; }
            if (hasOwner) {
                quint32 owner{};
                stream >> owner;
                observedOwner = static_cast<PlayerId>(owner);
            }
        }
        value.pendingSurveyReports.push_back({
            static_cast<StarId>(star),
            static_cast<FleetId>(sourceFleet),
            static_cast<std::uint64_t>(observedTurn),
            static_cast<std::uint64_t>(deliveryTurn),
            level,
            observedOwner,
        });
    }

    if (!readCount(stream, count)) return;
    value.pendingPlayerReports.clear();
    value.pendingPlayerReports.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        PendingPlayerReport report;
        const auto newestReportKind = gReadSaveFormatVersion >= 141 ? PlayerReportKind::FleetFittingScanned
            : gReadSaveFormatVersion >= 138 ? PlayerReportKind::RadioSilenceEnded
            : gReadSaveFormatVersion >= 137 ? PlayerReportKind::DecoyBroadcastStatus
            : gReadSaveFormatVersion >= 135 ? PlayerReportKind::MobileStargateTransitFailed
            : gReadSaveFormatVersion >= 134 ? PlayerReportKind::RemoteGeologyObserved : gReadSaveFormatVersion >= 121 ? PlayerReportKind::NativeOrbitalSupportFailure : gReadSaveFormatVersion >= 119 ? PlayerReportKind::NativeOrbitalRadiationLoss : gReadSaveFormatVersion >= 118 ? PlayerReportKind::RemoteMiningOutput : gReadSaveFormatVersion >= 109 ? PlayerReportKind::FleetScrapStatus : gReadSaveFormatVersion >= 104 ? PlayerReportKind::TransportLineDelivery : gReadSaveFormatVersion >= 97 ? PlayerReportKind::OrbitalBaseStatus : gReadSaveFormatVersion >= 87 ? PlayerReportKind::ResonanceProjectStatus : gReadSaveFormatVersion >= 86 ? PlayerReportKind::SampleHoldFull : gReadSaveFormatVersion >= 85 ? PlayerReportKind::LandingBlocked : gReadSaveFormatVersion >= 82 ? PlayerReportKind::OutpostFuelExhausted : gReadSaveFormatVersion >= 81 ? PlayerReportKind::StargateTransitFailed : gReadSaveFormatVersion >= 80 ? PlayerReportKind::InterstellarMediumObserved : gReadSaveFormatVersion >= 79 ? PlayerReportKind::UnknownObjectObserved : gReadSaveFormatVersion >= 78 ? PlayerReportKind::PlanetaryAftermath : gReadSaveFormatVersion >= 66 ? PlayerReportKind::SensorInterferenceChanged : gReadSaveFormatVersion >= 62 ? PlayerReportKind::EmissionDetected : gReadSaveFormatVersion >= 61 ? PlayerReportKind::SpaceBattle : gReadSaveFormatVersion >= 53
            ? PlayerReportKind::FleetMobilityRestored : gReadSaveFormatVersion >= 46
            ? PlayerReportKind::EnemyFleetLost : gReadSaveFormatVersion >= 44
            ? PlayerReportKind::FreightDelivered : gReadSaveFormatVersion >= 36
            ? PlayerReportKind::ColonyLost
            : gReadSaveFormatVersion >= 27
                ? PlayerReportKind::ResearchLevelCompleted
                : (gReadSaveFormatVersion >= 24
                    ? PlayerReportKind::ProductionWaitingForShipyard
                    : PlayerReportKind::FleetsMerged);
        if (!readEnum(stream, report.kind, static_cast<quint8>(newestReportKind))) return;
        quint64 observedTurn{};
        quint64 deliveryTurn{};
        quint32 star{};
        quint32 planet{};
        quint32 fleet{};
        quint32 shipDesign{};
        stream >> observedTurn >> deliveryTurn >> star >> planet >> fleet >> shipDesign;
        const auto newestProductionKind = gReadSaveFormatVersion >= 132 ? ProductionKind::WormholeExperiment : gReadSaveFormatVersion >= 131 ? ProductionKind::AtmosphericRegulator : gReadSaveFormatVersion >= 127 ? ProductionKind::ShipRefit : gReadSaveFormatVersion >= 126 ? ProductionKind::ClimateStabilizer : gReadSaveFormatVersion >= 111 ? ProductionKind::UpgradeMine : gReadSaveFormatVersion >= 94 ? ProductionKind::OrbitalHabitat : gReadSaveFormatVersion >= 92 ? ProductionKind::AdaptiveMagnetosphere : gReadSaveFormatVersion >= 87 ? ProductionKind::ResonanceLaboratory : gReadSaveFormatVersion >= 85 ? ProductionKind::OrbitalShades : gReadSaveFormatVersion >= 78 ? ProductionKind::CleanupContamination : gReadSaveFormatVersion >= 77 ? ProductionKind::ReconstructMine : gReadSaveFormatVersion >= 71 ? ProductionKind::PlanetaryRadar : gReadSaveFormatVersion >= 65 ? ProductionKind::ColonyDefense : gReadSaveFormatVersion >= 59 ? ProductionKind::Terraforming : gReadSaveFormatVersion >= 24
            ? ProductionKind::OrbitalStation
            : ProductionKind::Research;
        if (!readEnum(
                stream, report.productionKind, static_cast<quint8>(newestProductionKind))) {
            return;
        }
        readPosition(stream, report.position);
        quint32 quantity{};
        stream >> quantity;
        if (gReadSaveFormatVersion >= 27) {
            if (!readEnum(
                    stream,
                    report.researchField,
                    static_cast<quint8>(ResearchField::Weapons))) {
                return;
            }
            quint8 technologyLevel{};
            stream >> technologyLevel;
            report.technologyLevel = static_cast<std::uint8_t>(technologyLevel);
        }
        if (gReadSaveFormatVersion >= 44) {
            readMinerals(stream, report.deliveredMinerals);
            quint64 colonists{};
            stream >> colonists;
            report.deliveredColonists = colonists;
        }
        if (gReadSaveFormatVersion >= 46) {
            readPosition(stream, report.contactPosition);
            quint32 owner{};
            stream >> owner;
            report.contactOwner = owner;
        }
        report.observedTurn = static_cast<std::uint64_t>(observedTurn);
        report.deliveryTurn = static_cast<std::uint64_t>(deliveryTurn);
        report.star = static_cast<StarId>(star);
        report.planet = static_cast<PlanetId>(planet);
        report.fleet = static_cast<FleetId>(fleet);
        report.shipDesign = static_cast<ShipDesignId>(shipDesign);
        report.quantity = static_cast<std::uint32_t>(quantity);
        if (report.kind == PlayerReportKind::MobileStargateTransit || report.kind == PlayerReportKind::MobileStargateTransitFailed) {
            const bool success = report.kind == PlayerReportKind::MobileStargateTransit;
            if (!fleet || !observedTurn || (success ? !quantity || quantity > std::numeric_limits<qint32>::max() : quantity != 0)) {
                markCorrupt(stream);
                return;
            }
        }
        if (gReadSaveFormatVersion >= 61 && report.kind == PlayerReportKind::SpaceBattle) {
            readBattle(stream, report.battle);
            if ((report.kind == PlayerReportKind::SpaceBattle) != report.battle.has_value()
                || (report.battle && (report.battle->observedTurn != report.observedTurn
                    || report.deliveryTurn < report.observedTurn
                    || !same_position(report.battle->position, report.position)
                    || std::none_of(report.battle->units.begin(), report.battle->units.end(),
                        [&](const auto& unit) { return unit.owner == value.id; })))) markCorrupt(stream);
        }
        if (gReadSaveFormatVersion >= 64 && hasLossPayload(report.kind)) {
            readLosses(stream, report.losses);
            if (!lossesMatchReport(report.losses, report.kind)) markCorrupt(stream);
        }
        if(report.kind==PlayerReportKind::TransportLineDelivery) {
            quint64 revision{};stream>>report.transportLine>>revision;report.transportRevision=revision;
            if(gReadSaveFormatVersion>=106 && !report.planet)stream>>report.transportDestinationFleet;
            const TransportLineReceipt r{report.transportLine,report.transportRevision,report.fleet,report.planet,report.observedTurn,report.observedTurn,report.deliveredMinerals,report.transportDestinationFleet};
            if(!transport_receipt_valid(r,report.observedTurn))markCorrupt(stream);
        }
        value.pendingPlayerReports.push_back(report);
    }

    quint8 immune{};
    stream >> value.race.radiationTolerance >> immune;
    if (immune > 1 || !std::isfinite(value.race.radiationTolerance)
        || value.race.radiationTolerance < 0.0 || value.race.radiationTolerance > 1.0) {
        markCorrupt(stream);
        return;
    }
    value.race.radiationImmune = immune != 0;

    for (auto& level : value.technology.levels) {
        quint8 stored{};
        stream >> stored;
        level = static_cast<std::uint8_t>(stored);
    }
    for (auto& progress : value.technology.progress) {
        quint32 stored{};
        stream >> stored;
        progress = static_cast<std::uint32_t>(stored);
    }
    if (!readEnum(stream, value.technology.focus, static_cast<quint8>(ResearchField::Weapons))) return;
    value.technology.researchActive = true;
    if (gReadSaveFormatVersion >= 17) {
        quint8 active{};
        stream >> active;
        if (active > 1) {
            markCorrupt(stream);
            return;
        }
        value.technology.researchActive = active != 0;
    }
    value.technology.queuedFocuses.clear();
    if (gReadSaveFormatVersion >= 16) {
        if (!readCount(stream, count)) return;
        value.technology.queuedFocuses.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            ResearchField field{};
            if (!readEnum(stream, field, static_cast<quint8>(ResearchField::Weapons))) return;
            value.technology.queuedFocuses.push_back(field);
        }
    } else {
        quint8 hasNext{};
        stream >> hasNext;
        if (hasNext > 1) {
            markCorrupt(stream);
            return;
        }
        if (hasNext) {
            ResearchField next{};
            if (!readEnum(stream, next, static_cast<quint8>(ResearchField::Weapons))) return;
            value.technology.queuedFocuses.push_back(next);
        }
    }
    value.technology.researchAllocationPercent = 0;
    if (gReadSaveFormatVersion >= 18) {
        quint8 percent{};
        stream >> percent;
        if (percent > 100) {
            markCorrupt(stream);
            return;
        }
        value.technology.researchAllocationPercent = percent;
    }
    value.race.primaryTrait = PrimaryRaceTrait::Generalist;
    value.race.habitableTemperature = {25, 75};
    value.race.habitableGravity = {30, 70};
    value.race.habitableRadiation = {0, 40};
    value.history.clear();
    if (gReadSaveFormatVersion >= 22) {
        if (!readEnum(
                stream,
                value.race.primaryTrait,
                static_cast<quint8>(PrimaryRaceTrait::RemoteLogisticsSpecialist))) {
            return;
        }
        if (gReadSaveFormatVersion >= 29) {
            quint8 temperatureMinimum{};
            quint8 temperatureMaximum{};
            quint8 gravityMinimum{};
            quint8 gravityMaximum{};
            quint8 radiationMinimum{};
            quint8 radiationMaximum{};
            stream >> temperatureMinimum >> temperatureMaximum
                   >> gravityMinimum >> gravityMaximum
                   >> radiationMinimum >> radiationMaximum;
            const auto validRange = [](quint8 minimum, quint8 maximum) {
                return minimum <= maximum && maximum <= 100;
            };
            if (!validRange(temperatureMinimum, temperatureMaximum)
                || !validRange(gravityMinimum, gravityMaximum)
                || !validRange(radiationMinimum, radiationMaximum)) {
                markCorrupt(stream);
                return;
            }
            value.race.habitableTemperature = {temperatureMinimum, temperatureMaximum};
            value.race.habitableGravity = {gravityMinimum, gravityMaximum};
            value.race.habitableRadiation = {radiationMinimum, radiationMaximum};
        }
        if (!readCount(stream, count)) return;
        value.history.reserve(count);
        std::uint64_t previousTurn{};
        for (quint32 index = 0; index < count; ++index) {
            EmpireTurnStatistics snapshot;
            readEmpireTurnStatistics(stream, snapshot);
            if (stream.status() != QDataStream::Ok
                || !validEmpireTurnStatistics(snapshot)
                || (previousTurn != 0 && snapshot.turn <= previousTurn)) {
                markCorrupt(stream);
                return;
            }
            previousTurn = snapshot.turn;
            value.history.push_back(std::move(snapshot));
        }
    }
    if (gReadSaveFormatVersion >= 31) {
        quint8 environmentBased{};
        stream >> environmentBased;
        if (environmentBased > 1) { markCorrupt(stream); return; }
        value.race.environmentBased = environmentBased != 0;
    }

    if (gReadSaveFormatVersion >= 46) {
        if (!readCount(stream, count)) return;
        value.observedEnemyFleets.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            Player::EnemyContact contact;
            quint32 fleet{}, owner{}, reportingFleet{}, reportingColony{};
            stream >> fleet >> owner;
            readPosition(stream, contact.lastPosition);
            stream >> reportingFleet >> reportingColony;
            contact.fleet = fleet;
            contact.owner = owner;
            contact.reportingFleet = reportingFleet;
            contact.reportingColony = reportingColony;
            if (fleet == 0 || owner == 0 || owner == value.id
                || (reportingFleet == 0) == (reportingColony == 0)
                || std::any_of(value.observedEnemyFleets.begin(), value.observedEnemyFleets.end(),
                    [&](const auto& known) { return known.fleet == fleet; })) {
                markCorrupt(stream);
                return;
            }
            value.observedEnemyFleets.push_back(contact);
        }
    }

    value.race.legacyBiologyAdaptation = value.race.environmentBased;

}

void writeFleet(QDataStream& stream, const Fleet& value)
{
    stream << static_cast<quint32>(value.id)
           << static_cast<quint32>(value.owner);
    writeString(stream, value.name);
    writeEnum(stream, value.role);
    stream << static_cast<quint32>(value.design);
    writePosition(stream, value.position);

    stream << static_cast<quint8>(value.destination.has_value() ? 1 : 0);
    if (value.destination) writePosition(stream, *value.destination);

    stream << static_cast<quint8>(value.warp)
           << value.fuel
           << value.damagePercent
           << static_cast<quint64>(value.colonists);

    stream << static_cast<quint8>(value.arrivalAction.has_value() ? 1 : 0);
    if (value.arrivalAction) writeArrivalAction(stream, *value.arrivalAction);

    stream << static_cast<quint32>(value.waypointQueue.size());
    for (const auto& waypoint : value.waypointQueue) writeWaypoint(stream, waypoint);
    writeMinerals(stream, value.minerals);

    stream << static_cast<quint32>(value.pendingCommands.size());
    for (const auto& command : value.pendingCommands) writePendingCommand(stream, command);
    writeTelemetry(stream, value.telemetry);
    stream << static_cast<quint32>(value.telemetryInTransit.size());
    for (const auto& packet : value.telemetryInTransit) writePendingTelemetry(stream, packet);
    stream << static_cast<quint8>(value.fuelStalled ? 1 : 0);
    writeEnum(stream, value.task);
    writeRecoveryTarget(stream,value.task==FleetTask::RecoverSample,value.task==FleetTask::RecoverSample?value.recoveryTarget:0);
    stream << static_cast<quint8>(value.repeatOrders ? 1 : 0)
           << static_cast<quint32>(value.routeTemplate.size());
    for (const auto& waypoint : value.routeTemplate) writeWaypoint(stream, waypoint);
    writeShipStacks(stream, fleet_ship_stacks(value));
    stream << static_cast<quint32>(value.targetFleet);
}

void readFleet(QDataStream& stream, Fleet& value)
{
    quint32 id{};
    quint32 owner{};
    stream >> id >> owner;
    value.id = static_cast<FleetId>(id);
    value.owner = static_cast<PlayerId>(owner);
    readString(stream, value.name);
    if (!readEnum(stream, value.role, static_cast<quint8>(FleetRole::ColonyShip))) return;

    quint32 design{};
    stream >> design;
    value.design = static_cast<ShipDesignId>(design);
    readPosition(stream, value.position);

    quint8 hasDestination{};
    stream >> hasDestination;
    if (hasDestination > 1) {
        markCorrupt(stream);
        return;
    }
    value.destination.reset();
    if (hasDestination) {
        Position destination;
        readPosition(stream, destination);
        value.destination = destination;
    }

    quint8 warp{};
    quint64 colonists{};
    stream >> warp >> value.fuel;
    value.damagePercent = 0.0;
    if (gReadSaveFormatVersion >= 30) stream >> value.damagePercent;
    stream >> colonists;
    if (!std::isfinite(value.damagePercent)
        || value.damagePercent < 0.0 || value.damagePercent > 100.0) {
        markCorrupt(stream);
        return;
    }
    value.warp = static_cast<std::uint8_t>(warp);
    value.colonists = migratedPopulation(stream, colonists, 100);

    quint8 hasArrivalAction{};
    stream >> hasArrivalAction;
    if (hasArrivalAction > 1) {
        markCorrupt(stream);
        return;
    }
    value.arrivalAction.reset();
    if (hasArrivalAction) {
        FleetArrivalAction action;
        readArrivalAction(stream, action);
        if (stream.status() != QDataStream::Ok) return;
        value.arrivalAction = action;
    }

    quint32 count{};
    if (!readCount(stream, count)) return;
    value.waypointQueue.clear();
    value.waypointQueue.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        FleetWaypoint waypoint;
        readWaypoint(stream, waypoint);
        if (stream.status() != QDataStream::Ok) return;
        value.waypointQueue.push_back(waypoint);
    }
    readMinerals(stream, value.minerals);

    quint32 pendingCount{};
    if (!readCount(stream, pendingCount)) return;
    value.pendingCommands.clear();
    value.pendingCommands.reserve(pendingCount);
    for (quint32 index = 0; index < pendingCount; ++index) {
        PendingFleetCommand command;
        readPendingCommand(stream, command);
        if (stream.status() != QDataStream::Ok) return;
        value.pendingCommands.push_back(std::move(command));
    }

    readTelemetry(stream, value.telemetry);
    if (stream.status() != QDataStream::Ok) return;

    quint32 telemetryCount{};
    if (!readCount(stream, telemetryCount)) return;
    value.telemetryInTransit.clear();
    value.telemetryInTransit.reserve(telemetryCount);
    for (quint32 index = 0; index < telemetryCount; ++index) {
        PendingFleetTelemetry packet;
        readPendingTelemetry(stream, packet);
        if (stream.status() != QDataStream::Ok) return;
        value.telemetryInTransit.push_back(std::move(packet));
    }

    quint8 fuelStalled{};
    stream >> fuelStalled;
    if (fuelStalled > 1) {
        markCorrupt(stream);
        return;
    }
    value.fuelStalled = fuelStalled != 0;
    if (!readEnum(stream, value.task, static_cast<quint8>(gReadSaveFormatVersion >= 86 ? FleetTask::RecoverSample : gReadSaveFormatVersion >= 82 ? FleetTask::DeployOutpost : gReadSaveFormatVersion >= 62 ? FleetTask::Salvage : FleetTask::RemoteMining))) return;
    value.recoveryTarget=readRecoveryTarget(stream,value.task==FleetTask::RecoverSample);
    quint8 repeatOrders{};
    stream >> repeatOrders;
    if (repeatOrders > 1) {
        markCorrupt(stream);
        return;
    }
    value.repeatOrders = repeatOrders != 0;
    quint32 templateCount{};
    if (!readCount(stream, templateCount)) return;
    value.routeTemplate.clear();
    value.routeTemplate.reserve(templateCount);
    for (quint32 index = 0; index < templateCount; ++index) {
        FleetWaypoint waypoint;
        readWaypoint(stream, waypoint);
        if (stream.status() != QDataStream::Ok) return;
        value.routeTemplate.push_back(waypoint);
    }
    if (gReadSaveFormatVersion >= 13) readShipStacks(stream, value.ships);
    value.targetFleet = 0;
    if (gReadSaveFormatVersion >= 15) {
        quint32 targetFleet{};
        stream >> targetFleet;
        value.targetFleet = static_cast<FleetId>(targetFleet);
    }
    normalize_fleet_composition(value);
    if (value.telemetry.ships.empty()) value.telemetry.ships = value.ships;
    for (auto& packet : value.telemetryInTransit) {
        if (packet.telemetry.ships.empty()) packet.telemetry.ships = value.ships;
    }
    validateStoredRoute(stream, value);
}

template <typename Value, typename Writer>
void writeVector(QDataStream& stream, const std::vector<Value>& values, Writer writer)
{
    stream << static_cast<quint32>(values.size());
    for (const auto& value : values) writer(stream, value);
}

template <typename Value, typename Reader>
bool readVector(QDataStream& stream, std::vector<Value>& values, Reader reader)
{
    quint32 count{};
    if (!readCount(stream, count)) return false;
    values.clear();
    values.reserve(count);
    for (quint32 index = 0; index < count; ++index) {
        Value value;
        reader(stream, value);
        if (stream.status() != QDataStream::Ok) return false;
        values.push_back(std::move(value));
    }
    return true;
}

void addLegacyOrbitalStations(GameState& state)
{
    state.orbitalStations.clear();
    state.nextOrbitalStationId = 1;
    for (const auto& planet : state.planets) {
        if (planet.owner == 0) continue;
        const auto id = state.nextOrbitalStationId++;
        state.orbitalStations.push_back({
            id,
            planet.owner,
            planet.id,
            planet.name + " Orbital Dock",
            OrbitalStationHullType::OrbitalDock,
            {OrbitalStationModule::Shipyard, OrbitalStationModule::RefuelingDepot},
        });
    }
}

void writeWormholeKnowledge(QDataStream& stream, const WormholeKnowledge& value)
{
    stream << static_cast<quint32>(value.endpoint);
    writePosition(stream, value.lastPosition);
    stream << static_cast<quint64>(value.observedTurn);
    writeEnum(stream, value.stability);
    stream << static_cast<quint32>(value.linkedEndpoint) << static_cast<quint8>(value.collapsed);
}

void readWormholeKnowledge(QDataStream& stream, WormholeKnowledge& value)
{
    quint32 endpoint{}, linked{};
    quint64 turn{};
    quint8 collapsed{};
    stream >> endpoint;
    readPosition(stream, value.lastPosition);
    stream >> turn;
    readEnum(stream, value.stability, static_cast<quint8>(WormholeStability::Stable));
    stream >> linked >> collapsed;
    value.endpoint = endpoint;
    value.observedTurn = turn;
    value.linkedEndpoint = linked;
    value.collapsed = collapsed != 0;
    if (!endpoint || linked == endpoint || collapsed > 1) markCorrupt(stream);
}

void writeWormholeReport(QDataStream& stream, const PendingWormholeReport& value)
{
    writeEnum(stream, value.kind);
    stream << static_cast<quint64>(value.observedTurn) << static_cast<quint64>(value.deliveryTurn)
           << static_cast<quint32>(value.fleet);
    writeWormholeKnowledge(stream, value.knowledge);
}

void readWormholeReport(QDataStream& stream, PendingWormholeReport& value)
{
    quint64 observed{}, delivered{};
    quint32 fleet{};
    readEnum(stream, value.kind, static_cast<quint8>(WormholeReportKind::Collapsed));
    stream >> observed >> delivered >> fleet;
    value.observedTurn = observed;
    value.deliveryTurn = delivered;
    value.fleet = fleet;
    readWormholeKnowledge(stream, value.knowledge);
    if (delivered < observed || value.knowledge.observedTurn != observed) markCorrupt(stream);
}

void writeWormhole(QDataStream& stream, const Wormhole& value)
{
    for (const auto& mouth : value.endpoints) {
        stream << static_cast<quint32>(mouth.id);
        writePosition(stream, mouth.position);
        writeEnum(stream, mouth.signature);
        writePosition(stream, mouth.driftDirection);
    }
    stream << static_cast<quint64>(value.createdTurn) << static_cast<quint64>(value.collapseTurn) << value.stability;
}

void readWormhole(QDataStream& stream, Wormhole& value)
{
    for (auto& mouth : value.endpoints) {
        quint32 id{};
        stream >> id;
        mouth.id = id;
        readPosition(stream, mouth.position);
        readEnum(stream, mouth.signature, static_cast<quint8>(WormholeSignature::Weak));
        readPosition(stream, mouth.driftDirection);
        if (std::abs(mouth.driftDirection.x) > 1 || std::abs(mouth.driftDirection.y) > 1) markCorrupt(stream);
        if (!id) markCorrupt(stream);
    }
    quint64 created{}, collapse{};
    stream >> created >> collapse >> value.stability;
    value.createdTurn = created;
    value.collapseTurn = collapse;
    if (collapse <= created || !std::isfinite(value.stability) || value.stability < 0 || value.stability > 1
        || value.endpoints[0].id == value.endpoints[1].id) markCorrupt(stream);
}

void writeWormholeTransit(QDataStream& stream, const WormholeTransit& value)
{
    writeFleet(stream, value.lastContact);
    stream << static_cast<quint32>(value.endpoint) << static_cast<quint64>(value.enteredTurn)
           << static_cast<quint64>(value.overdueTurn) << static_cast<quint64>(value.presumedLostTurn);
    writeEnum(stream, value.status);
}

void readWormholeTransit(QDataStream& stream, WormholeTransit& value)
{
    readFleet(stream, value.lastContact);
    quint32 endpoint{};
    quint64 entered{}, overdue{}, presumed{};
    stream >> endpoint >> entered >> overdue >> presumed;
    value.endpoint = endpoint;
    value.enteredTurn = entered;
    value.overdueTurn = overdue;
    value.presumedLostTurn = presumed;
    readEnum(stream, value.status, static_cast<quint8>(WormholeTransitStatus::EmergenceConfirmed));
    // Zero deadlines are the deliberately redacted player-turn representation.
    if (!endpoint || !entered || presumed < overdue || (overdue && overdue < entered)
        || !value.lastContact.id || !value.lastContact.owner) markCorrupt(stream);
}

void writeWormholeState(QDataStream& stream, const GameState& value)
{
    const auto& r = value.wormholeRules;
    stream << static_cast<quint32>(value.nextWormholeEndpointId)
           << r.width << r.height << r.spawnChancePerTurn << static_cast<quint32>(r.maximumPairs)
           << static_cast<quint32>(r.minimumLifetime) << static_cast<quint32>(r.maximumLifetime)
           << r.driftPerTurn << r.relocationChance << r.minimumLossChance << r.instabilityLossChance
           << r.detectorRiskMultiplier << static_cast<quint32>(r.overdueGraceTurns)
           << static_cast<quint32>(r.presumedLostGraceTurns);
    writeVector(stream, value.wormholes, writeWormhole);
    writeVector(stream, value.wormholeTransits, writeWormholeTransit);
    stream << static_cast<quint32>(value.players.size());
    for (const auto& player : value.players) {
        stream << static_cast<quint32>(player.id);
        writeVector(stream, player.wormholeKnowledge, writeWormholeKnowledge);
        writeVector(stream, player.pendingWormholeReports, writeWormholeReport);
    }
}

void readWormholeState(QDataStream& stream, GameState& value)
{
    auto& r = value.wormholeRules;
    quint32 next{}, pairs{}, minimum{}, maximum{}, overdue{}, presumed{};
    stream >> next >> r.width >> r.height >> r.spawnChancePerTurn >> pairs >> minimum >> maximum
           >> r.driftPerTurn >> r.relocationChance >> r.minimumLossChance >> r.instabilityLossChance
           >> r.detectorRiskMultiplier >> overdue >> presumed;
    value.nextWormholeEndpointId = next;
    r.maximumPairs = pairs;
    r.minimumLifetime = minimum;
    r.maximumLifetime = maximum;
    r.overdueGraceTurns = overdue;
    r.presumedLostGraceTurns = presumed;
    const auto probability = [](double n) { return std::isfinite(n) && n >= 0 && n <= 1; };
    if (!next || !std::isfinite(r.width) || !std::isfinite(r.height) || r.width <= 0 || r.height <= 0
        || r.width > 1e9 || r.height > 1e9 || !std::isfinite(r.driftPerTurn) || r.driftPerTurn < 0
        || r.driftPerTurn > 1e6 || !probability(r.spawnChancePerTurn) || !probability(r.relocationChance)
        || !probability(r.minimumLossChance) || !probability(r.instabilityLossChance)
        || !probability(r.detectorRiskMultiplier) || pairs > 10000 || minimum == 0 || maximum < minimum
        || maximum > 10000 || overdue > 10000 || presumed > 10000) { markCorrupt(stream); return; }
    if (!readVector(stream, value.wormholes, readWormhole)) return;
    if (!readVector(stream, value.wormholeTransits, readWormholeTransit)) return;
    std::vector<WormholeEndpointId> ids;
    for (const auto& hole : value.wormholes) for (const auto& mouth : hole.endpoints) {
        if (mouth.id >= next || std::find(ids.begin(), ids.end(), mouth.id) != ids.end()) { markCorrupt(stream); return; }
        ids.push_back(mouth.id);
    }
    quint32 players{};
    stream >> players;
    if (players != value.players.size()) { markCorrupt(stream); return; }
    for (auto& player : value.players) {
        quint32 id{};
        stream >> id;
        if (id != player.id) { markCorrupt(stream); return; }
        if (!readVector(stream, player.wormholeKnowledge, readWormholeKnowledge)) return;
        if (!readVector(stream, player.pendingWormholeReports, readWormholeReport)) return;
        ids.clear();
        for (const auto& k : player.wormholeKnowledge) {
            if (std::find(ids.begin(), ids.end(), k.endpoint) != ids.end()) { markCorrupt(stream); return; }
            ids.push_back(k.endpoint);
        }
    }
    ids.clear();
    for (const auto& t : value.wormholeTransits) {
        if (!find_player(value, t.lastContact.owner) || std::find(ids.begin(), ids.end(), t.lastContact.id) != ids.end()) {
            markCorrupt(stream); return;
        }
        ids.push_back(t.lastContact.id);
    }
}

void writeProductionExtension(QDataStream& stream, const GameState& value)
{
    QByteArray payload;
    QDataStream data(&payload, QIODevice::WriteOnly);
    data.setVersion(QDataStream::Qt_6_4);
    data << quint32(value.players.size());
    for (const auto& player : value.players) {
        data << quint32(player.id) << quint8(player.race.legacyBiologyAdaptation) << quint32(player.productionTemplates.size());
        for (const auto& entry : player.productionTemplates) writeProductionTemplate(data, entry);
    }
    data << quint32(value.planets.size());
    for (const auto& planet : value.planets) {
        data << quint32(planet.id) << quint8(planet.naturalEnvironment.has_value());
        if (planet.naturalEnvironment) data << quint8(planet.naturalEnvironment->temperature)
            << quint8(planet.naturalEnvironment->gravity) << quint8(planet.naturalEnvironment->radiation);
        data << quint32(planet.productionQueue.size());
        for (const auto& item : planet.productionQueue) writeProductionExtras(data, item);
    }
    stream << kProductionExtensionMagic << payload;
}

void readProductionExtension(QDataStream& stream, GameState& value)
{
    quint32 magic{}, size{}, count{};
    stream >> magic >> size;
    if (magic != kProductionExtensionMagic || size > 32U * 1024U * 1024U) { markCorrupt(stream); return; }
    QByteArray payload(size, '\0');
    if (stream.readRawData(payload.data(), int(size)) != int(size)) { markCorrupt(stream); return; }
    QDataStream data(payload);
    data.setVersion(QDataStream::Qt_6_4);
    if (!readCount(data, count) || count != value.players.size()) { markCorrupt(stream); return; }
    for (auto& player : value.players) {
        quint32 id{};
        quint8 legacy{};
        data >> id >> legacy;
        if (id != player.id || legacy > 1 || !readCount(data, count) || count > 16) { markCorrupt(stream); return; }
        player.race.legacyBiologyAdaptation = legacy != 0;
        bool hasDefault = false;
        std::vector<ProductionTemplate> restored;
        restored.reserve(count);
        for (quint32 i = 0; i < count; ++i) {
            ProductionTemplate entry;
            readProductionTemplate(data, entry);
            // Restore archive invariants. Racial admission is checked when new
            // orders execute; legacy programs remain available for repair.
            if (data.status() != QDataStream::Ok || !production_template_valid(entry)
                || (entry.defaultForNewColonies && hasDefault)
                || std::any_of(restored.begin(), restored.end(), [&](const auto& prior) { return prior.name == entry.name; })) {
                markCorrupt(stream); return;
            }
            hasDefault |= entry.defaultForNewColonies;
            restored.push_back(std::move(entry));
        }
        player.productionTemplates = std::move(restored);
    }
    if (!readCount(data, count) || count != value.planets.size()) { markCorrupt(stream); return; }
    for (auto& planet : value.planets) {
        quint32 id{};
        quint8 present{}, temperature{}, gravity{}, radiation{};
        data >> id >> present;
        if (id != planet.id || present > 1) { markCorrupt(stream); return; }
        if (present) {
            data >> temperature >> gravity >> radiation;
            if (temperature > 100 || gravity > 100 || radiation > 100) { markCorrupt(stream); return; }
            planet.naturalEnvironment = PlanetEnvironment{temperature, gravity, radiation};
        }
        if (!readCount(data, count) || count != planet.productionQueue.size()) { markCorrupt(stream); return; }
        for (auto& item : planet.productionQueue) readProductionExtras(data, item);
    }
    if (data.status() != QDataStream::Ok || !data.atEnd()) markCorrupt(stream);
    for (auto& planet : value.planets)
        std::erase_if(planet.productionQueue, [](const auto& item) { return item.kind == ProductionKind::Research; });
}

#include "recon_save.inc"
#include "computer_save.inc"
#include "unknown_objects_save.inc"
#include "interstellar_medium_save.inc"
#include "deep_space_save.inc"
#include "mobile_base_save.inc"
#include "survey_save.inc"
#include "planetary_engineering_save.inc"
#include "strategic_save.inc"
#include "science_samples_save.inc"
#include "exotic_materials_save.inc"
#include "survey_probes_save.inc"
#include "remote_geology_save.inc"
#include "mobile_gates_save.inc"
#include "visitors_save.inc"
#include "colony_materials_save.inc"
#include "engineering_queue_save.inc"
#include "field_science_completion_save.inc"
#include "orbital_habitats_save.inc"
#include "native_orbital_save.inc"
#include "orbital_bases_save.inc"
#include "colony_conditions_save.inc"
#include "transport_lines_save.inc"
#include "workforce_save.inc"
#include "fleet_recycling_save.inc"
#include "surface_minerals_save.inc"
#include "economy_save.inc"
#include "production_queue_save.inc"
#include "battle_plans_save.inc"
#include "sent_fleet_programs_save.inc"

void writeGameState(QDataStream& stream, const GameState& value)
{
    stream << static_cast<quint64>(value.turn)
           << static_cast<quint64>(value.galaxySeed)
           << static_cast<quint32>(value.nextFleetId)
           << static_cast<quint32>(value.nextShipDesignId)
           << static_cast<quint32>(value.nextOrbitalStationId);
    writeVector(stream, value.players, writePlayer);
    writeVector(stream, value.shipDesigns, writeShipDesign);
    writeVector(stream, value.stars, writeStar);
    writeVector(stream, value.planets, writePlanet);
    writeVector(stream, value.fleets, writeFleet);
    writeVector(stream, value.orbitalStations, writeOrbitalStation);
    writeWormholeState(stream, value);
    stream << quint32(value.players.size());
    for (const auto& player : value.players) {
        stream << quint32(player.id) << quint8(player.race.improvedFuelEfficiency)
               << quint8(player.race.noRamScoopEngines) << quint8(player.race.settlerEngineAccess)
               << quint8(player.race.hullAccess) << quint8(player.race.advancedRemoteMining) << quint8(player.race.basicRemoteMining);
    }
    writeProductionExtension(stream, value);
    stream << quint32(value.pendingFleetLossContacts.size());
    for (const auto& contact : value.pendingFleetLossContacts) {
        writeFleet(stream, contact.lastContact);
        stream << quint64(contact.deliveryTurn);
    }
    writeStrategicExtension(stream, value);
}

void readGameState(QDataStream& stream, GameState& value)
{
    quint64 turn{};
    quint64 seed{};
    quint32 nextFleet{};
    quint32 nextDesign{};
    quint32 nextStation{1};
    stream >> turn >> seed >> nextFleet >> nextDesign;
    if (gReadSaveFormatVersion >= 24) stream >> nextStation;
    value.turn = static_cast<std::uint64_t>(turn);
    value.galaxySeed = static_cast<std::uint64_t>(seed);
    value.nextFleetId = static_cast<FleetId>(nextFleet);
    value.nextShipDesignId = static_cast<ShipDesignId>(nextDesign);
    value.nextOrbitalStationId = static_cast<OrbitalStationId>(nextStation);

    if (!readVector(stream, value.players, readPlayer)) return;
    if (!readVector(stream, value.shipDesigns, readShipDesign)) return;
    if (!readVector(stream, value.stars, readStar)) return;
    if (!readVector(stream, value.planets, readPlanet)) return;
    if (gReadSaveFormatVersion < 25) {
        for (auto& planet : value.planets) {
            const auto* star = find_star(value, planet.star);
            if (!star) continue;
            planet.environment = planet.owner != 0 && planet.id == 1
                ? PlanetEnvironment{50, 50, 8}
                : generated_planet_environment(value.galaxySeed, planet.id, star->stellarClass);
        }
    }
    if (gReadSaveFormatVersion < 27) {
        for (auto& planet : value.planets) {
            // Do not award discoveries retroactively on colonies from an old
            // campaign. Only untouched worlds receive their deterministic site.
            if (planet.owner == 0) {
                planet.precursorArtifacts = generated_precursor_artifact_site(
                    value.galaxySeed, planet.id);
            }
        }
    }
    if (!readVector(stream, value.fleets, readFleet)) return;
    if (gReadSaveFormatVersion >= 24) {
        if (!readVector(stream, value.orbitalStations, readOrbitalStation)) return;
    } else {
        addLegacyOrbitalStations(value);
    }
    if (gReadSaveFormatVersion >= 54) readWormholeState(stream, value);
    if (gReadSaveFormatVersion >= 55) {
        quint32 count{};
        if (!readCount(stream, count) || count != value.players.size()) { markCorrupt(stream); return; }
        for (auto& player : value.players) {
            quint32 id{};
            quint8 efficiency{}, noScoops{}, settlers{};
            stream >> id >> efficiency >> noScoops >> settlers;
            if (id != player.id || efficiency > 1 || noScoops > 1 || settlers > 1) {
                markCorrupt(stream); return;
            }
            player.race.improvedFuelEfficiency = efficiency;
            player.race.noRamScoopEngines = noScoops;
            player.race.settlerEngineAccess = settlers;
            if (gReadSaveFormatVersion >= 56) {
                quint8 access{}, advanced{}, basic{};
                stream >> access >> advanced >> basic;
                if (access > quint8(HullAccess::HyperExpansion) || advanced > 1 || basic > 1 || (advanced && basic)) {
                    markCorrupt(stream); return;
                }
                player.race.hullAccess = static_cast<HullAccess>(access);
                player.race.advancedRemoteMining = advanced;
                player.race.basicRemoteMining = basic;
            }
        }
    }
    if (gReadSaveFormatVersion >= 59) readProductionExtension(stream, value);
    if (gReadSaveFormatVersion >= 61) {
        quint32 count{};
        if (!readCount(stream, count)) return;
        for (quint32 i = 0; i < count; ++i) {
            PendingFleetLossContact contact;
            quint64 delivery{};
            readFleet(stream, contact.lastContact);
            stream >> delivery;
            contact.deliveryTurn = delivery;
            if (delivery <= value.turn || !find_player(value, contact.lastContact.owner)
                || std::any_of(value.fleets.begin(), value.fleets.end(), [&](const auto& f) { return f.id == contact.lastContact.id; })
                || std::any_of(value.pendingFleetLossContacts.begin(), value.pendingFleetLossContacts.end(),
                    [&](const auto& c) { return c.lastContact.id == contact.lastContact.id; })) { markCorrupt(stream); return; }
            value.pendingFleetLossContacts.push_back(std::move(contact));
        }
    }
    if (gReadSaveFormatVersion >= 62) readStrategicExtension(stream, value);
    if (gReadSaveFormatVersion < 22) record_empire_turn_statistics(value);
    else if (gReadSaveFormatVersion < 37) {
        // Earlier snapshots cannot be reconstructed without replay. Only the
        // loaded planning boundary can receive a faithful colony breakdown.
        for (auto& player : value.players) {
            if (player.history.empty() || player.history.back().turn != value.turn) continue;
            player.history.back().colonyHistory =
                empire_turn_statistics(value, player.id).colonyHistory;
        }
    }
}

void writeGalaxyConfig(QDataStream& stream, const GalaxyConfig& value)
{
    stream << static_cast<quint64>(value.seed)
           << static_cast<quint32>(value.starCount)
           << value.width
           << value.height
           << value.minimumSeparation;
}

void readGalaxyConfig(QDataStream& stream, GalaxyConfig& value)
{
    quint64 seed{};
    quint32 starCount{};
    stream >> seed >> starCount >> value.width >> value.height >> value.minimumSeparation;
    value.seed = static_cast<std::uint64_t>(seed);
    value.starCount = static_cast<std::size_t>(starCount);
}

void writeOrder(QDataStream& stream, const Order& order)
{
    std::visit([&](const auto& concrete) {
        using T = std::decay_t<decltype(concrete)>;
        if constexpr (std::is_same_v<T, DeleteShipDesignOrder>) {
            stream << quint8{38} << quint32(concrete.design);
        } else if constexpr (std::is_same_v<T, RefitShipOrder>) {
            stream<<quint8{39}<<quint32(concrete.colony)<<quint32(concrete.fleet)<<quint32(concrete.source)<<quint32(concrete.target);
            writeString(stream,concrete.pendingTargetName);
        } else if constexpr (std::is_same_v<T, MoveFleetOrder>) {
            stream << quint8{0} << static_cast<quint32>(concrete.fleet);
            writePosition(stream, concrete.destination);
            stream << static_cast<quint8>(concrete.warp);
            writeArrivalAction(stream, concrete.arrivalAction);
            stream << static_cast<quint32>(concrete.queuedWaypoints.size());
            for (const auto& waypoint : concrete.queuedWaypoints) writeWaypoint(stream, waypoint);
            stream << static_cast<quint8>(concrete.repeatOrders ? 1 : 0);
            stream << static_cast<quint32>(concrete.targetFleet) << quint8(concrete.clearRoute);
        } else if constexpr (std::is_same_v<T, QueueProductionOrder>) {
            stream << quint8{1} << static_cast<quint32>(concrete.colony);
            writeEnum(stream, concrete.kind);
        } else if constexpr (std::is_same_v<T, CreateShipDesignOrder>) {
            stream << quint8{2};
            writeString(stream, concrete.name);
            writeEnum(stream, concrete.hull);
            stream << static_cast<quint32>(concrete.components.size());
            for (const auto component : concrete.components) writeEnum(stream, component);
            stream << static_cast<quint32>(concrete.placements.size());
            for (const auto& placement : concrete.placements) {
                stream << static_cast<quint16>(placement.slot);
                writeEnum(stream, placement.component);
            }
        } else if constexpr (std::is_same_v<T, QueueShipDesignOrder>) {
            stream << quint8{3} << static_cast<quint32>(concrete.colony)
                   << static_cast<quint32>(concrete.design) << QString::fromStdString(concrete.pendingDesignName);
        } else if constexpr (std::is_same_v<T, SetFleetColonistsOrder>) {
            stream << quint8{4} << static_cast<quint32>(concrete.colony)
                   << static_cast<quint32>(concrete.fleet)
                   << static_cast<quint64>(concrete.colonists);
        } else if constexpr (std::is_same_v<T, SetFleetMineralCargoOrder>) {
            stream << quint8{5} << static_cast<quint32>(concrete.colony)
                   << static_cast<quint32>(concrete.fleet);
            writeMinerals(stream, concrete.minerals);
        } else if constexpr (std::is_same_v<T, RefuelFleetOrder>) {
            stream << quint8{6} << static_cast<quint32>(concrete.colony)
                   << static_cast<quint32>(concrete.fleet);
        } else if constexpr (std::is_same_v<T, ColonizePlanetOrder>) {
            stream << quint8{7} << static_cast<quint32>(concrete.fleet)
                   << static_cast<quint32>(concrete.planet);
            writeColonyPlan(stream, concrete.colonyPlan);
        } else if constexpr (std::is_same_v<T, SetColonyResearchOrder>) {
            stream << quint8{8} << static_cast<quint32>(concrete.colony)
                   << static_cast<quint8>(concrete.enabled ? 1 : 0);
        } else if constexpr (std::is_same_v<T, SetResearchPlanOrder>) {
            stream << quint8{9};
            stream << static_cast<quint8>(concrete.active ? 1 : 0);
            writeEnum(stream, concrete.focus);
            stream << static_cast<quint32>(concrete.queuedFocuses.size());
            for (const auto field : concrete.queuedFocuses) writeEnum(stream, field);
        } else if constexpr (std::is_same_v<T, SetRemoteMiningOrder>) {
            stream << quint8{10} << static_cast<quint32>(concrete.fleet)
                   << static_cast<quint8>(concrete.enabled ? 1 : 0);
        } else if constexpr (std::is_same_v<T, TransferCargoOrder>) {
            stream << quint8{11}
                   << static_cast<quint32>(concrete.source.planet)
                   << static_cast<quint32>(concrete.source.fleet)
                   << static_cast<quint32>(concrete.destination.planet)
                   << static_cast<quint32>(concrete.destination.fleet)
                   << static_cast<quint64>(concrete.colonists);
            writeMinerals(stream, concrete.minerals);
            stream << quint8(concrete.source.orbital) << quint8(concrete.destination.orbital);
        } else if constexpr (std::is_same_v<T, MergeFleetsOrder>) {
            stream << quint8{12}
                   << static_cast<quint32>(concrete.destination)
                   << static_cast<quint32>(concrete.source);
        } else if constexpr (std::is_same_v<T, SplitFleetOrder>) {
            stream << quint8{13} << static_cast<quint32>(concrete.source);
            writeShipStacks(stream, concrete.ships);
        } else if constexpr (std::is_same_v<T, ReorderProductionQueueOrder>) {
            stream << quint8{14}
                   << static_cast<quint32>(concrete.colony)
                   << static_cast<quint32>(concrete.fromIndex)
                   << static_cast<quint32>(concrete.toIndex);
        } else if constexpr (std::is_same_v<T, SetResearchAllocationOrder>) {
            stream << quint8{15} << static_cast<quint8>(concrete.percent);
        } else if constexpr (std::is_same_v<T, CancelProductionOrder>) {
            stream << quint8{16} << quint32(concrete.colony) << quint32(concrete.index);
        } else if constexpr (std::is_same_v<T, QueueProductionBatchOrder>) {
            stream << quint8{18} << quint32(concrete.colony);
            writeEnum(stream, concrete.kind);
            stream << quint32(concrete.quantity);
            writeEnum(stream, concrete.automation);
        } else if constexpr (std::is_same_v<T, SetProductionTemplateOrder>) {
            if (concrete.renameSource && !concrete.remove) { stream.setStatus(QDataStream::WriteFailed); return; }
            stream << quint8{19};
            writeProductionTemplate(stream, concrete.value);
            stream << quint8(concrete.remove) << quint8(concrete.renameSource);
        } else if constexpr (std::is_same_v<T, ApplyProductionTemplateOrder>) {
            stream << quint8{20} << quint32(concrete.colony);
            writeString(stream, concrete.name);
        } else if constexpr (std::is_same_v<T, SetPlanetaryEngineeringOrder>) {
            if(!engineering_order_shape_valid(concrete)) {stream.setStatus(QDataStream::WriteFailed);return;}
            stream << quint8{27} << quint32(concrete.colony); writeEnum(stream,concrete.kind); writeEnum(stream,concrete.action); stream << quint8(concrete.strength);
            if(concrete.kind==PlanetaryEngineeringKind::ClimateStabilizer)stream<<quint8(concrete.targetTemperature);
            if(concrete.kind==PlanetaryEngineeringKind::AtmosphericRegulator)stream<<quint8(concrete.targetRadiation);
        } else if constexpr (std::is_same_v<T, TransferScienceSampleOrder>) {
            if(concrete.source.orbital || concrete.destination.orbital) {stream.setStatus(QDataStream::WriteFailed);return;}
            stream << quint8{28} << quint32(concrete.source.planet) << quint32(concrete.source.fleet)
                << quint32(concrete.destination.planet) << quint32(concrete.destination.fleet) << quint32(concrete.sample);
        } else if constexpr (std::is_same_v<T, ProcessScienceSampleOrder>) {
            stream << quint8{29} << quint32(concrete.colony) << quint32(concrete.sample) << quint8(concrete.retain);
        } else if constexpr (std::is_same_v<T, TransferXenocrystalOrder>) {
            if(concrete.source.orbital || concrete.destination.orbital) {stream.setStatus(QDataStream::WriteFailed);return;}
            stream << quint8{30} << quint32(concrete.source.planet) << quint32(concrete.source.fleet)
                << quint32(concrete.destination.planet) << quint32(concrete.destination.fleet) << quint32(concrete.amount);
        } else if constexpr (std::is_same_v<T, EncounterVisitorOrder>) {
            stream << quint8{33} << quint32(concrete.fleet) << quint32(concrete.visitor) << quint8(concrete.warp);
        } else if constexpr (std::is_same_v<T, SetProbeProgramOrder>) {
            stream << quint8{32} << quint32(concrete.fleet); writeEnum(stream, concrete.action); writeProbeProgram(stream, concrete.program);
        } else if constexpr (std::is_same_v<T, SetResonanceLaboratoryOrder>) {
            stream << quint8{31} << quint32(concrete.colony); writeEnum(stream, concrete.action); stream << quint8(concrete.active);
        } else if constexpr (std::is_same_v<T, TransferFleetFuelOrder>) {
            stream << quint8{26} << quint32(concrete.source) << quint32(concrete.destination) << concrete.amount << concrete.sourceReserve;
        } else if constexpr (std::is_same_v<T, SetTransportLineOrder>) {
            if(concrete.remove ? !concrete.value.id || !concrete.value.revision : !transport_line_spec_valid(concrete.value)) {
                stream.setStatus(QDataStream::WriteFailed);return;
            }
            stream<<quint8(concrete.value.deliveries.empty()?35:37)<<quint8(concrete.remove);writeTransportSpec(stream,concrete.value);
            if(!concrete.value.deliveries.empty())writeDeliveryStops(stream,concrete.value.deliveries);
        } else if constexpr (std::is_same_v<T, AssignTransportLineOrder>) {
            if(!concrete.line || !concrete.fleet){stream.setStatus(QDataStream::WriteFailed);return;}
            stream<<quint8{36}<<quint32(concrete.line)<<quint32(concrete.fleet)<<quint8(concrete.remove);
        } else if constexpr (std::is_same_v<T, OrbitalBaseOrder>) {
            stream << quint8{34} << quint32(concrete.fleet); writeOrbitalCommand(stream,concrete.command);
        } else if constexpr (std::is_same_v<T, SetMobileBaseOrder>) {
            stream << quint8{25} << quint32(concrete.fleet); writeMobileBaseProgram(stream, concrete.program);
        } else if constexpr (std::is_same_v<T, GateFleetOrder>) {
            stream << quint8{24} << quint32(concrete.fleet)
                   << quint32(concrete.source) << quint32(concrete.destination) << quint8(concrete.resonant);
        } else if constexpr (std::is_same_v<T, QueueStationOrder>) {
            stream << quint8{23} << quint32(concrete.colony); writeStationFit(stream,concrete.construction);
        } else if constexpr (std::is_same_v<T, SetFleetTaskOrder>) {
            stream << quint8{21} << quint32(concrete.fleet); writeEnum(stream, concrete.task);
            writeRecoveryTarget(stream,concrete.task==FleetTask::RecoverSample,concrete.recoveryTarget);
        } else if constexpr (std::is_same_v<T, SetFleetElectronicsOrder>) {
            stream << quint8{22} << quint32(concrete.fleet); writeElectronics(stream, concrete.program);
        } else if constexpr (std::is_same_v<T, SetFleetBattlePlanOrder>) {
            if (!concrete.fleet) { stream.setStatus(QDataStream::WriteFailed); return; }
            stream << quint8{40} << quint32(concrete.fleet);
            writeBattlePlan(stream, concrete.plan);
        } else if constexpr (std::is_same_v<T, MobileGateOrder>) {
            if (!concrete.fleet) { stream.setStatus(QDataStream::WriteFailed); return; }
            stream << quint8{41} << quint32(concrete.fleet);
            writeMobileGateTransit(stream, concrete.transit);
        } else if constexpr (std::is_same_v<T, RenameFleetOrder>) {
            stream << quint8{17} << quint32(concrete.fleet);
            writeString(stream, concrete.name);
        }
    }, order);
}

bool readOrder(QDataStream& stream, Order& order)
{
    quint8 tag{};
    stream >> tag;
    if (stream.status() != QDataStream::Ok) return false;

    switch (tag) {
    case 41: {
        if (gReadSaveFormatVersion < 135) { markCorrupt(stream); return false; }
        MobileGateOrder value;
        stream >> value.fleet;
        if (!value.fleet) markCorrupt(stream);
        if (!readMobileGateTransit(stream, value.transit)) return false;
        order = value;
        return true;
    }
    case 40: {
        if (gReadSaveFormatVersion < 133) { markCorrupt(stream); return false; }
        SetFleetBattlePlanOrder value;
        stream >> value.fleet;
        readBattlePlan(stream, value.plan);
        if (!value.fleet) markCorrupt(stream);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 38: {
        if(gReadSaveFormatVersion<127){markCorrupt(stream);return false;}
        DeleteShipDesignOrder v;stream>>v.design;if(!v.design)markCorrupt(stream);order=v;return stream.status()==QDataStream::Ok;
    }
    case 39: {
        if(gReadSaveFormatVersion<127){markCorrupt(stream);return false;}
        RefitShipOrder v;stream>>v.colony>>v.fleet>>v.source>>v.target;readString(stream,v.pendingTargetName);
        if(!v.colony || !v.fleet || !v.source || (!v.target && v.pendingTargetName.empty()) || (v.pendingTargetName.empty() && v.source==v.target) || v.pendingTargetName.size()>256)markCorrupt(stream);
        order=v;return stream.status()==QDataStream::Ok;
    }
    case 37:
    case 35: {
        if(tag==37 && gReadSaveFormatVersion<107){markCorrupt(stream);return false;}
        if(gReadSaveFormatVersion<102){markCorrupt(stream);return false;}
        SetTransportLineOrder value;quint8 remove{};stream>>remove;value.remove=remove;readTransportSpec(stream,value.value);
        if(tag==37)readDeliveryStops(stream,value.value.deliveries);
        if(remove>1 || (value.remove ? !value.value.id || !value.value.revision : !transport_line_spec_valid(value.value)))markCorrupt(stream);
        order=value;return stream.status()==QDataStream::Ok;
    }
    case 36: {
        if(gReadSaveFormatVersion<102){markCorrupt(stream);return false;}
        AssignTransportLineOrder value;quint8 remove{};stream>>value.line>>value.fleet>>remove;value.remove=remove;
        if(remove>1 || !value.line || !value.fleet)markCorrupt(stream);
        order=value;return stream.status()==QDataStream::Ok;
    }
    case 0: {
        MoveFleetOrder value;
        quint32 fleet{};
        quint8 warp{};
        stream >> fleet;
        value.fleet = static_cast<FleetId>(fleet);
        readPosition(stream, value.destination);
        stream >> warp;
        value.warp = static_cast<std::uint8_t>(warp);
        readArrivalAction(stream, value.arrivalAction);
        quint32 count{};
        if (!readCount(stream, count)) return false;
        value.queuedWaypoints.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            FleetWaypoint waypoint;
            readWaypoint(stream, waypoint);
            if (stream.status() != QDataStream::Ok) return false;
            value.queuedWaypoints.push_back(waypoint);
        }
        quint8 repeatOrders{};
        stream >> repeatOrders;
        if (repeatOrders > 1) {
            markCorrupt(stream);
            return false;
        }
        value.repeatOrders = repeatOrders != 0;
        if (gReadSaveFormatVersion >= 15) {
            quint32 targetFleet{};
            stream >> targetFleet;
            value.targetFleet = static_cast<FleetId>(targetFleet);
        }
        if (gReadSaveFormatVersion >= 32) {
            quint8 clear{};
            stream >> clear;
            if (clear > 1) { markCorrupt(stream); return false; }
            value.clearRoute = clear != 0;
        }
        if (invalidWaypointWork({value.destination, value.warp,
                value.arrivalAction, value.queuedWaypoints, value.clearRoute, value.repeatOrders, value.targetFleet})) {
            markCorrupt(stream);
            return false;
        }
        order = std::move(value);
        return stream.status() == QDataStream::Ok;
    }
    case 1: {
        QueueProductionOrder value;
        quint32 colony{};
        stream >> colony;
        value.colony = static_cast<PlanetId>(colony);
        const auto newestKind = gReadSaveFormatVersion >= 132 ? ProductionKind::WormholeExperiment : gReadSaveFormatVersion >= 131 ? ProductionKind::AtmosphericRegulator : gReadSaveFormatVersion >= 127 ? ProductionKind::ShipRefit : gReadSaveFormatVersion >= 126 ? ProductionKind::ClimateStabilizer : gReadSaveFormatVersion >= 111 ? ProductionKind::UpgradeMine : gReadSaveFormatVersion >= 94 ? ProductionKind::OrbitalHabitat : gReadSaveFormatVersion >= 92 ? ProductionKind::AdaptiveMagnetosphere : gReadSaveFormatVersion >= 87 ? ProductionKind::ResonanceLaboratory : gReadSaveFormatVersion >= 85 ? ProductionKind::OrbitalShades : gReadSaveFormatVersion >= 78 ? ProductionKind::CleanupContamination : gReadSaveFormatVersion >= 77 ? ProductionKind::ReconstructMine : gReadSaveFormatVersion >= 71 ? ProductionKind::PlanetaryRadar : gReadSaveFormatVersion >= 65 ? ProductionKind::ColonyDefense : gReadSaveFormatVersion >= 59 ? ProductionKind::Terraforming : gReadSaveFormatVersion >= 24
            ? ProductionKind::OrbitalStation
            : ProductionKind::Research;
        if (!readEnum(stream, value.kind, static_cast<quint8>(newestKind))) return false;
        order = value;
        return true;
    }
    case 2: {
        CreateShipDesignOrder value;
        readString(stream, value.name);
        const auto newestHull = gReadSaveFormatVersion >= 88 ? ShipHullType::SurveyProbe : gReadSaveFormatVersion >= 84 ? ShipHullType::ExpeditionBase : gReadSaveFormatVersion >= 56 ? ShipHullType::MetaMorph : gReadSaveFormatVersion >= 55 ? ShipHullType::MiniColonyShip : gReadSaveFormatVersion >= 43 ? ShipHullType::HeavyTransport
            : gReadSaveFormatVersion >= 20 ? ShipHullType::Utility : ShipHullType::RemoteMiner;
        if (!readEnum(stream, value.hull, static_cast<quint8>(newestHull))) return false;
        quint32 count{};
        if (!readCount(stream, count)) return false;
        value.components.reserve(count);
        for (quint32 index = 0; index < count; ++index) {
            ShipComponentType component{};
            if (!readEnum(stream, component, newestShipComponent())) return false;
            value.components.push_back(component);
        }
        if (gReadSaveFormatVersion >= 19) {
            quint32 placementCount{};
            if (!readCount(stream, placementCount)) return false;
            value.placements.reserve(placementCount);
            for (quint32 index = 0; index < placementCount; ++index) {
                quint16 slot{};
                ShipComponentType component{};
                stream >> slot;
                if (!readEnum(stream, component, newestShipComponent())) return false;
                value.placements.push_back({static_cast<ShipSlotId>(slot), component});
            }
        }
        if (gReadSaveFormatVersion < 20) {
            ShipDesign migrated{0, 1, value.name, value.hull, value.components, value.placements};
            normalize_ship_design_engine_bank(migrated);
            value.components = std::move(migrated.components);
            value.placements = std::move(migrated.placements);
        }
        order = std::move(value);
        return true;
    }
    case 3: {
        QueueShipDesignOrder value;
        quint32 colony{};
        quint32 design{};
        stream >> colony >> design;
        if (gReadSaveFormatVersion >= 34) {
            QString name;
            stream >> name;
            value.pendingDesignName = name.toStdString();
        }
        value.colony = static_cast<PlanetId>(colony);
        value.design = static_cast<ShipDesignId>(design);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 4: {
        SetFleetColonistsOrder value;
        quint32 colony{};
        quint32 fleet{};
        quint64 colonists{};
        stream >> colony >> fleet >> colonists;
        value.colony = static_cast<PlanetId>(colony);
        value.fleet = static_cast<FleetId>(fleet);
        value.colonists = migratedPopulation(stream, colonists, 100);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 5: {
        SetFleetMineralCargoOrder value;
        quint32 colony{};
        quint32 fleet{};
        stream >> colony >> fleet;
        value.colony = static_cast<PlanetId>(colony);
        value.fleet = static_cast<FleetId>(fleet);
        readMinerals(stream, value.minerals);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 6: {
        RefuelFleetOrder value;
        quint32 colony{};
        quint32 fleet{};
        stream >> colony >> fleet;
        value.colony = static_cast<PlanetId>(colony);
        value.fleet = static_cast<FleetId>(fleet);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 7: {
        ColonizePlanetOrder value;
        quint32 fleet{};
        quint32 planet{};
        stream >> fleet >> planet;
        value.fleet = static_cast<FleetId>(fleet);
        value.planet = static_cast<PlanetId>(planet);
        readColonyPlan(stream, value.colonyPlan);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 8: {
        SetColonyResearchOrder value;
        quint32 colony{};
        quint8 enabled{};
        stream >> colony >> enabled;
        if (enabled > 1) {
            markCorrupt(stream);
            return false;
        }
        value.colony = static_cast<PlanetId>(colony);
        value.enabled = enabled != 0;
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 9: {
        SetResearchPlanOrder value;
        if (gReadSaveFormatVersion >= 17) {
            quint8 active{};
            stream >> active;
            if (active > 1) {
                markCorrupt(stream);
                return false;
            }
            value.active = active != 0;
        }
        if (!readEnum(stream, value.focus, static_cast<quint8>(ResearchField::Weapons))) return false;
        if (gReadSaveFormatVersion >= 16) {
            quint32 count{};
            if (!readCount(stream, count)) return false;
            value.queuedFocuses.reserve(count);
            for (quint32 index = 0; index < count; ++index) {
                ResearchField field{};
                if (!readEnum(stream, field, static_cast<quint8>(ResearchField::Weapons))) return false;
                value.queuedFocuses.push_back(field);
            }
        } else {
            quint8 hasNext{};
            stream >> hasNext;
            if (hasNext > 1) {
                markCorrupt(stream);
                return false;
            }
            if (hasNext) {
                ResearchField next{};
                if (!readEnum(stream, next, static_cast<quint8>(ResearchField::Weapons))) return false;
                value.queuedFocuses.push_back(next);
            }
        }
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 10: {
        SetRemoteMiningOrder value;
        quint32 fleet{};
        quint8 enabled{};
        stream >> fleet >> enabled;
        if (enabled > 1) {
            markCorrupt(stream);
            return false;
        }
        value.fleet = static_cast<FleetId>(fleet);
        value.enabled = enabled != 0;
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 11: {
        TransferCargoOrder value;
        quint32 sourcePlanet{};
        quint32 sourceFleet{};
        quint32 destinationPlanet{};
        quint32 destinationFleet{};
        quint64 colonists{};
        stream >> sourcePlanet >> sourceFleet >> destinationPlanet >> destinationFleet >> colonists;
        value.source = {
            static_cast<PlanetId>(sourcePlanet),
            static_cast<FleetId>(sourceFleet),
        };
        value.destination = {
            static_cast<PlanetId>(destinationPlanet),
            static_cast<FleetId>(destinationFleet),
        };
        value.colonists = migratedPopulation(stream, colonists, 100);
        readMinerals(stream, value.minerals);
        if(gReadSaveFormatVersion>=94) {
            quint8 from{},to{};stream>>from>>to;
            if(from>1 || to>1 || (from && !value.source.planet) || (to && !value.destination.planet)
                || ((from || to) && mineral_cargo_mass(value.minerals)>0)) markCorrupt(stream);
            value.source.orbital=from;value.destination.orbital=to;
        }
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 12: {
        MergeFleetsOrder value;
        quint32 destination{};
        quint32 source{};
        stream >> destination >> source;
        value.destination = static_cast<FleetId>(destination);
        value.source = static_cast<FleetId>(source);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 13: {
        SplitFleetOrder value;
        quint32 source{};
        stream >> source;
        value.source = static_cast<FleetId>(source);
        readShipStacks(stream, value.ships);
        order = std::move(value);
        return stream.status() == QDataStream::Ok;
    }
    case 14: {
        ReorderProductionQueueOrder value;
        quint32 colony{};
        quint32 fromIndex{};
        quint32 toIndex{};
        stream >> colony >> fromIndex >> toIndex;
        value.colony = static_cast<PlanetId>(colony);
        value.fromIndex = static_cast<std::uint32_t>(fromIndex);
        value.toIndex = static_cast<std::uint32_t>(toIndex);
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 15: {
        SetResearchAllocationOrder value;
        quint8 percent{};
        stream >> percent;
        if (percent > 100) {
            markCorrupt(stream);
            return false;
        }
        value.percent = percent;
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 16: {
        if (gReadSaveFormatVersion < 33) { markCorrupt(stream); return false; }
        quint32 colony{}, index{};
        stream >> colony >> index;
        order = CancelProductionOrder{colony, index};
        return stream.status() == QDataStream::Ok;
    }
    case 17: {
        if (gReadSaveFormatVersion < 35) { markCorrupt(stream); return false; }
        quint32 fleet{};
        std::string name;
        stream >> fleet;
        readString(stream, name);
        if (name.empty() || name.size() > 80) { markCorrupt(stream); return false; }
        order = RenameFleetOrder{static_cast<FleetId>(fleet), std::move(name)};
        return stream.status() == QDataStream::Ok;
    }
    case 18: {
        if (gReadSaveFormatVersion < 59) { markCorrupt(stream); return false; }
        QueueProductionBatchOrder value;
        quint32 colony{}, quantity{};
        stream >> colony;
        value.colony = colony;
        if (!readEnum(stream, value.kind, quint8(gReadSaveFormatVersion >= 132 ? ProductionKind::WormholeExperiment : gReadSaveFormatVersion >= 131 ? ProductionKind::AtmosphericRegulator : gReadSaveFormatVersion >= 127 ? ProductionKind::ShipRefit : gReadSaveFormatVersion >= 126 ? ProductionKind::ClimateStabilizer : gReadSaveFormatVersion >= 111 ? ProductionKind::UpgradeMine : gReadSaveFormatVersion >= 94 ? ProductionKind::OrbitalHabitat : gReadSaveFormatVersion >= 92 ? ProductionKind::AdaptiveMagnetosphere : gReadSaveFormatVersion >= 87 ? ProductionKind::ResonanceLaboratory : gReadSaveFormatVersion >= 85 ? ProductionKind::OrbitalShades : gReadSaveFormatVersion >= 78 ? ProductionKind::CleanupContamination : gReadSaveFormatVersion >= 77 ? ProductionKind::ReconstructMine : gReadSaveFormatVersion >= 71 ? ProductionKind::PlanetaryRadar : gReadSaveFormatVersion >= 65 ? ProductionKind::ColonyDefense : ProductionKind::Terraforming))) return false;
        stream >> quantity;
        value.quantity = quantity;
        if (!readEnum(stream, value.automation, quint8(ProductionAutomation::MaxTerraform))) return false;
        if (!production_batch_valid(value)) { markCorrupt(stream); return false; }
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 19: {
        if (gReadSaveFormatVersion < 59) { markCorrupt(stream); return false; }
        SetProductionTemplateOrder value;
        readProductionTemplate(stream, value.value);
        quint8 remove{}, rename{};
        stream >> remove;
        if (gReadSaveFormatVersion >= 120) stream >> rename;
        value.remove = remove != 0;
        value.renameSource = rename != 0;
        if (remove > 1 || rename > 1 || (rename && !remove) || (remove == 0 && !production_template_valid(value.value))
            || value.value.name.empty() || value.value.name.size() > 80) { markCorrupt(stream); return false; }
        order = std::move(value);
        return stream.status() == QDataStream::Ok;
    }
    case 20: {
        if (gReadSaveFormatVersion < 59) { markCorrupt(stream); return false; }
        ApplyProductionTemplateOrder value;
        quint32 colony{};
        stream >> colony;
        value.colony = colony;
        readString(stream, value.name);
        if (value.name.empty() || value.name.size() > 80) { markCorrupt(stream); return false; }
        order = std::move(value);
        return stream.status() == QDataStream::Ok;
    }
    case 21: {
        if (gReadSaveFormatVersion < 62) { markCorrupt(stream); return false; }
        SetFleetTaskOrder value; stream >> value.fleet;
        if (!readEnum(stream, value.task, quint8(gReadSaveFormatVersion >= 86 ? FleetTask::RecoverSample : gReadSaveFormatVersion >= 82 ? FleetTask::DeployOutpost : FleetTask::Salvage))) return false;
        value.recoveryTarget=readRecoveryTarget(stream,value.task==FleetTask::RecoverSample);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 22: {
        if (gReadSaveFormatVersion < 62) { markCorrupt(stream); return false; }
        SetFleetElectronicsOrder value; stream >> value.fleet; readElectronics(stream, value.program);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 23: {
        if(gReadSaveFormatVersion<65) { markCorrupt(stream); return false; }
        QueueStationOrder value; stream >> value.colony; readStationFit(stream,value.construction);
        order=std::move(value); return stream.status()==QDataStream::Ok;
    }
    case 24: {
        if (gReadSaveFormatVersion < 70) { markCorrupt(stream); return false; }
        GateFleetOrder value;
        stream >> value.fleet >> value.source >> value.destination;
        if (gReadSaveFormatVersion >= 90) {
            quint8 resonant{}; stream >> resonant;
            if (resonant > 1) { markCorrupt(stream); return false; }
            value.resonant = resonant != 0;
        }
        if (!value.fleet || !value.source || !value.destination
            || value.source == value.destination) { markCorrupt(stream); return false; }
        order = value;
        return stream.status() == QDataStream::Ok;
    }
    case 25: {
        if (gReadSaveFormatVersion < 84) { markCorrupt(stream); return false; }
        SetMobileBaseOrder value; stream >> value.fleet; readMobileBaseProgram(stream, value.program);
        if (!value.fleet) markCorrupt(stream);
        order=value; return stream.status()==QDataStream::Ok;
    }
    case 28: {
        if (gReadSaveFormatVersion < 86) { markCorrupt(stream); return false; }
        TransferScienceSampleOrder value;
        stream >> value.source.planet >> value.source.fleet >> value.destination.planet >> value.destination.fleet >> value.sample;
        if (!value.sample || bool(value.source.planet) == bool(value.source.fleet)
            || bool(value.destination.planet) == bool(value.destination.fleet)
            || (value.source.planet == value.destination.planet && value.source.fleet == value.destination.fleet)) markCorrupt(stream);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 29: {
        if (gReadSaveFormatVersion < 86) { markCorrupt(stream); return false; }
        ProcessScienceSampleOrder value; quint8 retain{}; stream >> value.colony >> value.sample >> retain;
        if (!value.colony || !value.sample || retain > 1) markCorrupt(stream);
        value.retain = retain != 0; order = value; return stream.status() == QDataStream::Ok;
    }
    case 26: {
        if (gReadSaveFormatVersion < 84) { markCorrupt(stream); return false; }
        TransferFleetFuelOrder value; stream >> value.source >> value.destination >> value.amount >> value.sourceReserve;
        if (!value.source || !value.destination || value.source == value.destination || !std::isfinite(value.amount)
            || value.amount <= 0 || !std::isfinite(value.sourceReserve) || value.sourceReserve < 0) markCorrupt(stream);
        order=value; return stream.status()==QDataStream::Ok;
    }
    case 30: {
        if (gReadSaveFormatVersion < 87) { markCorrupt(stream); return false; }
        TransferXenocrystalOrder value;
        stream >> value.source.planet >> value.source.fleet >> value.destination.planet >> value.destination.fleet >> value.amount;
        if (bool(value.source.planet) == bool(value.source.fleet) || bool(value.destination.planet) == bool(value.destination.fleet)
            || !value.amount || value.amount > kMaximumXenocrystal) markCorrupt(stream);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 34: {
        if (gReadSaveFormatVersion < 97) { markCorrupt(stream); return false; }
        OrbitalBaseOrder value; stream >> value.fleet; readOrbitalCommand(stream,value.command);
        if (!value.fleet) markCorrupt(stream);
        order=value; return stream.status()==QDataStream::Ok;
    }
    case 33: {
        if (gReadSaveFormatVersion < 89) { markCorrupt(stream); return false; }
        EncounterVisitorOrder value; stream >> value.fleet >> value.visitor >> value.warp;
        if (!value.fleet || value.visitor > 0x7fffffffU || !value.warp || value.warp > kMaxWarp) markCorrupt(stream);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 32: {
        if (gReadSaveFormatVersion < 88) { markCorrupt(stream); return false; }
        SetProbeProgramOrder value; stream >> value.fleet;
        if (!readEnum(stream, value.action, quint8(ProbeAction::UpdateKnowledge))) return false;
        readProbeProgram(stream, value.program);
        if (!value.fleet) markCorrupt(stream);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 31: {
        if (gReadSaveFormatVersion < 87) { markCorrupt(stream); return false; }
        SetResonanceLaboratoryOrder value; quint8 active{}; stream >> value.colony;
        if (!readEnum(stream, value.action, quint8(ResonanceAction::SetActive))) return false;
        stream >> active; value.active = active != 0;
        if (!value.colony || active > 1) markCorrupt(stream);
        order = value; return stream.status() == QDataStream::Ok;
    }
    case 27: {
        if(gReadSaveFormatVersion<85) { markCorrupt(stream); return false; }
        SetPlanetaryEngineeringOrder value; quint8 strength{}; stream >> value.colony;
        if(!readEnum(stream,value.kind,newestEngineeringKind())
            || !readEnum(stream,value.action,quint8(gReadSaveFormatVersion>=132?EngineeringAction::ActivateExperiment:EngineeringAction::SetOutput))) return false;
        stream >> strength; value.strength=strength;
        if(value.kind==PlanetaryEngineeringKind::ClimateStabilizer) {quint8 target{};stream>>target;value.targetTemperature=target;}
        if(value.kind==PlanetaryEngineeringKind::AtmosphericRegulator) {quint8 target{};stream>>target;value.targetRadiation=target;}
        if(!engineering_order_shape_valid(value)) markCorrupt(stream);
        order=value; return stream.status()==QDataStream::Ok;
    }
    default:
        markCorrupt(stream);
        return false;
    }
}

void writePlayerOrders(QDataStream& stream, const PlayerOrders& value)
{
    stream << static_cast<quint32>(value.player)
           << static_cast<quint32>(value.orders.size());
    for (const auto& order : value.orders) writeOrder(stream, order);
}

void readPlayerOrders(QDataStream& stream, PlayerOrders& value)
{
    quint32 player{};
    stream >> player;
    value.player = static_cast<PlayerId>(player);

    quint32 count{};
    if (!readCount(stream, count)) return;
    value.orders.clear();
    // A truncated network packet can advertise far more orders than it carries.
    value.orders.reserve(std::min(count, 256U));
    for (quint32 index = 0; index < count; ++index) {
        Order order = MoveFleetOrder{};
        if (!readOrder(stream, order)) return;
        value.orders.push_back(std::move(order));
    }
}

void writeDescriptions(QDataStream& stream, const QStringList& values)
{
    stream << static_cast<quint32>(values.size());
    for (const auto& value : values) stream << value;
}

void readDescriptions(QDataStream& stream, QStringList& values)
{
    quint32 count{};
    if (!readCount(stream, count)) return;
    values.clear();
    values.reserve(std::min(count, 256U));
    for (quint32 index = 0; index < count; ++index) {
        QString value;
        stream >> value;
        if (stream.status() != QDataStream::Ok) return;
        values.push_back(value);
    }
}

// Old order payloads did not distinguish Rename from an independent Delete.
// Recover only the exact pair emitted by the editor, before any order removal.
// Modern files carry the semantic flag, including inboxes without descriptions.
void restoreLegacyTemplateRenameIntent(PlayerOrders& value, const QStringList& descriptions)
{
    for (std::size_t index = 0; index + 1 < value.orders.size(); ++index) {
        auto* source = std::get_if<SetProductionTemplateOrder>(&value.orders[index]);
        const auto* replacement = std::get_if<SetProductionTemplateOrder>(&value.orders[index + 1]);
        if (source && source->remove && replacement && !replacement->remove
            && descriptions[qsizetype(index)] == "Rename colony template " + QString::fromStdString(source->value.name)
            && descriptions[qsizetype(index + 1)] == "Save colony template " + QString::fromStdString(replacement->value.name))
            source->renameSource = true;
    }
}

template <typename Id>
void writeOptionalId(QDataStream& stream, const std::optional<Id>& value)
{
    stream << static_cast<quint8>(value.has_value() ? 1 : 0);
    if (value) stream << static_cast<quint32>(*value);
}

template <typename Id>
void readOptionalId(QDataStream& stream, std::optional<Id>& value)
{
    quint8 hasValue{};
    stream >> hasValue;
    if (hasValue > 1) {
        markCorrupt(stream);
        return;
    }
    value.reset();
    if (!hasValue) return;
    quint32 raw{};
    stream >> raw;
    value = static_cast<Id>(raw);
}

bool stateContainsStar(const GameState& state, StarId id)
{
    return std::any_of(state.stars.begin(), state.stars.end(), [id](const StarSystem& star) {
        return star.id == id;
    });
}

bool stateContainsFleet(const GameState& state, PlayerId owner, FleetId id)
{
    if (std::any_of(state.fleets.begin(), state.fleets.end(), [id](const Fleet& fleet) {
        return fleet.id == id;
    })) return true;

    const auto* player = find_player(state, owner);
    return player && std::any_of(player->enemyContacts.begin(), player->enemyContacts.end(), [id](const ReconContact& contact) {
        return contact.fleet == id && !contact.lost && contact.quality != ContactQuality::Probable;
    });
}

} // namespace

bool write_save_game(QIODevice& device, const SaveGameData& data, QString& errorMessage)
{
    errorMessage.clear();
    if (data.strategicMessages.size() > kMaxArchiveItems || data.readStrategicMessageIds.size() > kMaxArchiveItems) {
        errorMessage = QString("The strategic message archive exceeds the save limit of %1 entries.").arg(kMaxArchiveItems);
        return false;
    }
    if (data.campaignId == 0 || data.turnToken == 0) {
        errorMessage = "Save game is missing its turn-exchange identity.";
        return false;
    }
    for (const auto& player : data.state.players) {
        if (!workforceRatesValid(player.race)) {
            errorMessage = "Factory and mine operation must be between 5 and 25 per 10,000 colonists.";
            return false;
        }
        if (!computer_state_valid(player, data.state.turn)) {
            errorMessage = "Invalid empire controller or computer decision history.";
            return false;
        }
    }
    QDataStream stream(&device);
    stream.setVersion(QDataStream::Qt_6_4);
    stream << kSaveMagic << kSaveFormatVersion;
    stream << static_cast<quint64>(data.campaignId)
           << static_cast<quint64>(data.turnToken);
    writeGalaxyConfig(stream, data.galaxyConfig);
    writeGameState(stream, data.state);
    writePlayerOrders(stream, data.pendingOrders);
    writeDescriptions(stream, data.pendingDescriptions);
    writeOptionalId(stream, data.selectedStar);
    writeOptionalId(stream, data.selectedFleet);
    stream << static_cast<quint8>(data.showSensorRanges ? 1 : 0);
    stream << static_cast<quint32>(data.strategicMessages.size());
    for (const auto& event : data.strategicMessages) writeGameEvent(stream, event);
    writeMessageIds(stream, data.readStrategicMessageIds);
    writeEnum(stream, data.mode);
    stream << quint32(data.playerTokens.size());
    for (const auto& [player, token] : data.playerTokens) stream << quint32(player) << quint64(token);
    writeVector(stream, data.inbox, writePlayerOrders);
    writeReconMessages(stream,data);
    // Radar infrastructure is a trailing v71 extension. Keep the historical
    // planet record binary layout intact for previous save migration fixtures.
    stream << quint32(data.state.planets.size());
    for (const auto& planet : data.state.planets)
        stream << quint32(planet.id) << quint8(planet.radar) << quint8(planet.homeworld);
    writeFriendlyRadar(stream, data.state);
    writeReportSources(stream, data.state);
    writeScienceSamples(stream, data.state);
    writeExoticMaterials(stream, data.state);
    writeSurveyProbes(stream, data.state);
    writeVisitors(stream, data.state);
    writeColonyMaterials(stream, data.state);
    writeEngineeringQueues(stream, data.state);
    writeFieldScienceCompletion(stream, data.state);
    writeOrbitalHabitats(stream,data.state);
    writeOrbitalBases(stream,data.state);
    writeColonyConditions(stream,data.state);
    writeOrbitalLifecycle(stream,data.state);
    writeTransportLines(stream,data.state);
    writeTransportStatistics(stream,data.state);
    writeTransportVisits(stream,data.state);
    writeWorkforce(stream,data.state);
    writeWreckMinerals(stream,data.state);
    writeSurfaceMinerals(stream,data.state);
    writeEconomy(stream,data.state);
    writePopulationRules(stream,data.state);
    writeNativeOrbit(stream,data.state);
    writeProductionQueueIds(stream,data.state);
    writeBattlePlans(stream, data.state);
    writeRemoteGeology(stream, data.state);
    writeMobileGateCommands(stream, data.state, data.mode == SessionMode::PlayerTurn);
    writeEmissionActivities(stream, data.state);
    writeSentFleetPrograms(stream, data.state);
    writeReceivedFleetFittings(stream, data.state);

    if (stream.status() != QDataStream::Ok) {
        errorMessage = "Failed while serializing the Suns! save game.";
        return false;
    }
    return true;
}

bool read_save_game(QIODevice& device, SaveGameData& data, QString& errorMessage)
{
    errorMessage.clear();
    QDataStream stream(&device);
    stream.setVersion(QDataStream::Qt_6_4);

    quint32 magic{};
    quint32 version{};
    stream >> magic >> version;
    if (stream.status() != QDataStream::Ok || magic != kSaveMagic) {
        errorMessage = "This is not a Suns! save file, or the file is damaged.";
        return false;
    }
    if (version < kOldestSupportedSaveFormatVersion || version > kSaveFormatVersion) {
        errorMessage = QString("Unsupported Suns! save version %1 (this build reads versions %2 through %3).")
                           .arg(version)
                           .arg(kOldestSupportedSaveFormatVersion)
                           .arg(kSaveFormatVersion);
        return false;
    }
    // v99 carries ORLC, v100 carries CCON, and v101 preserves both tails.
    gReadSaveFormatVersion = version;

    SaveGameData loaded;
    loaded.migratedPopulation = version < 32;
    if (version >= 21) {
        quint64 campaignId{};
        quint64 turnToken{};
        stream >> campaignId >> turnToken;
        loaded.campaignId = static_cast<std::uint64_t>(campaignId);
        loaded.turnToken = static_cast<std::uint64_t>(turnToken);
    }
    readGalaxyConfig(stream, loaded.galaxyConfig);
    readGameState(stream, loaded.state);
    if (version < 21) {
        loaded.campaignId = legacyCampaignId(loaded.galaxyConfig);
        loaded.turnToken = legacyTurnToken(loaded.campaignId, loaded.state.turn);
    }
    readPlayerOrders(stream, loaded.pendingOrders);
    readDescriptions(stream, loaded.pendingDescriptions);
    readOptionalId(stream, loaded.selectedStar);
    readOptionalId(stream, loaded.selectedFleet);
    quint8 showSensors{};
    stream >> showSensors;
    if (showSensors > 1) markCorrupt(stream);
    loaded.showSensorRanges = showSensors != 0;
    if (version >= 26) {
        if (!readMessageArchive(stream, loaded.strategicMessages)) {
            errorMessage = "The strategic message archive is damaged.";
            return false;
        }
        readMessageIds(stream, loaded.readStrategicMessageIds);
    }

    if (version >= 31) {
        if (!readEnum(stream, loaded.mode, quint8(SessionMode::PlayerTurn))) return false;
        quint32 count{};
        if (!readCount(stream, count)) return false;
        for (quint32 i = 0; i < count; ++i) {
            quint32 player{};
            quint64 token{};
            stream >> player >> token;
            if (token == 0 || !find_player(loaded.state, player)
                || !loaded.playerTokens.emplace(player, token).second) markCorrupt(stream);
        }
        if (!readVector(stream, loaded.inbox, readPlayerOrders)) return false;
    }

    if(version>=66) readReconMessages(stream,loaded);
    if (version >= 71) {
        quint32 count{};
        if (!readCount(stream, count) || count != loaded.state.planets.size()) {
            markCorrupt(stream);
        } else {
            for (auto& planet : loaded.state.planets) {
                quint32 id{};
                quint8 radar{}, homeworld{};
                stream >> id >> radar >> homeworld;
                if (id != planet.id || radar > quint8(PlanetaryRadarLevel::Full) || homeworld > 1) {
                    markCorrupt(stream);
                    break;
                }
                planet.radar = PlanetaryRadarLevel(radar);
                planet.homeworld = homeworld != 0;
            }
        }
    } else {
        // Existing colonies in older saves retain their previous implicit
        // scanners; fresh colonies in new campaigns begin without radar.
        for (auto& planet : loaded.state.planets) if (planet.owner && planet.population) {
            planet.radar = PlanetaryRadarLevel::Full;
            planet.homeworld = true;
        }
    }
    if (version >= 72) readFriendlyRadar(stream, loaded.state);
    if (version >= 73) readReportSources(stream, loaded.state);
    if (version >= 86) readScienceSamples(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    if (version >= 87) readExoticMaterials(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    if (version >= 88) readSurveyProbes(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    if (version >= 89) readVisitors(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    if (version >= 91) readColonyMaterials(stream, loaded.state);
    if (version >= 92) readEngineeringQueues(stream, loaded.state);
    if (version >= 93) readFieldScienceCompletion(stream, loaded.state);
    else migratePendingScientificData(loaded.state);
    if(version>=94) readOrbitalHabitats(stream,loaded.state);
    if(version>=97) readOrbitalBases(stream,loaded.state);
    if(version>=100) readColonyConditions(stream,loaded.state);
    if(version==99 || version>=101) readOrbitalLifecycle(stream,loaded.state);
    if(version>=102) readTransportLines(stream,loaded.state);
    if(version>=104) readTransportStatistics(stream,loaded.state);
    if(version>=107) readTransportVisits(stream,loaded.state);
    if(version>=108) readWorkforce(stream,loaded.state);
    if(version>=109) readWreckMinerals(stream,loaded.state);
    if(version>=110) readSurfaceMinerals(stream,loaded.state);
    if(version>=111) readEconomy(stream,loaded.state);
    if(version>=112) readPopulationRules(stream,loaded.state);
    else for (auto& player : loaded.state.players) player.race.populationGrowthRate = 10;
    if(version>=115) readNativeOrbit(stream,loaded.state);
    if(version>=128) readProductionQueueIds(stream,loaded.state);
    if (version >= 133) readBattlePlans(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    if (version >= 134) readRemoteGeology(stream, loaded.state);
    if (version >= 135) readMobileGateCommands(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    if (version >= 139) readEmissionActivities(stream, loaded.state);
    if (version >= 140) readSentFleetPrograms(stream, loaded.state, loaded.mode == SessionMode::PlayerTurn);
    else if (stream.status() == QDataStream::Ok) migrateSentFleetPrograms(loaded.state,
        loaded.mode == SessionMode::PlayerTurn ? std::optional{loaded.pendingOrders.player} : std::nullopt);
    if (version >= 141) readReceivedFleetFittings(stream, loaded.state);
    loaded.galaxyConfig.slowResearch = loaded.state.slowResearch;
    if (version<80 && loaded.mode==SessionMode::PlayerTurn) loaded.state.mediumObserver=loaded.pendingOrders.player;
    if (version>=80 && loaded.mode==SessionMode::PlayerTurn
        && (loaded.state.mediumObserver!=loaded.pendingOrders.player || !loaded.state.interstellarClouds.empty())) markCorrupt(stream);
    if (stream.status() != QDataStream::Ok) {
        errorMessage = "The Suns! save file is truncated or contains invalid data.";
        return false;
    }
    if (version >= 139 && loaded.mode != SessionMode::PlayerTurn)
        restore_emission_intel(loaded.state, loaded.strategicMessages);
    if(version<79 && loaded.mode!=SessionMode::PlayerTurn) generate_unknown_objects(loaded.state,false);
    if (loaded.pendingDescriptions.size() != static_cast<qsizetype>(loaded.pendingOrders.orders.size())) {
        errorMessage = "The Suns! save file has an inconsistent planning-order section.";
        return false;
    }
    if (version < 120) restoreLegacyTemplateRenameIntent(loaded.pendingOrders, loaded.pendingDescriptions);
    for (auto index = loaded.pendingOrders.orders.size(); index > 0; --index) {
        const auto& order = loaded.pendingOrders.orders[index - 1];
        const bool obsolete = std::holds_alternative<SetColonyResearchOrder>(order)
            || (std::get_if<QueueProductionOrder>(&order)
                && std::get<QueueProductionOrder>(order).kind == ProductionKind::Research);
        if (!obsolete) continue;
        loaded.pendingOrders.orders.erase(loaded.pendingOrders.orders.begin() + (index - 1));
        loaded.pendingDescriptions.removeAt(static_cast<qsizetype>(index - 1));
    }
    if (loaded.state.turn == 0 || loaded.state.players.empty() || loaded.state.stars.empty()) {
        errorMessage = "The Suns! save file does not contain a valid game state.";
        return false;
    }
    for (const auto& player : loaded.state.players) {
        if (!player.history.empty() && player.history.back().turn > loaded.state.turn) {
            errorMessage = "The Suns! save file contains empire history from a future turn.";
            return false;
        }
    }
    if (loaded.campaignId == 0 || loaded.turnToken == 0) {
        errorMessage = "The Suns! save file has an invalid turn-exchange identity.";
        return false;
    }
    for (const auto& design : loaded.state.shipDesigns) {
        const auto validationError = ship_design_validation_error(design);
        if (validationError.empty()) continue;
        errorMessage = QString("Ship design '%1' cannot be loaded: %2")
                           .arg(QString::fromStdString(design.name),
                               QString::fromStdString(validationError));
        return false;
    }
    OrbitalStationId maximumStationId{};
    for (std::size_t index = 0; index < loaded.state.orbitalStations.size(); ++index) {
        const auto& station = loaded.state.orbitalStations[index];
        const auto planet = std::find_if(
            loaded.state.planets.begin(), loaded.state.planets.end(),
            [&](const Planet& candidate) { return candidate.id == station.planet; });
        const bool duplicateId = std::any_of(
            loaded.state.orbitalStations.begin(),
            loaded.state.orbitalStations.begin() + static_cast<std::ptrdiff_t>(index),
            [&](const OrbitalStation& candidate) { return candidate.id == station.id; });
        const bool duplicateOrbit = std::any_of(
            loaded.state.orbitalStations.begin(),
            loaded.state.orbitalStations.begin() + static_cast<std::ptrdiff_t>(index),
            [&](const OrbitalStation& candidate) { return candidate.planet == station.planet; });
        // Older saves can retain a foreign station above a captured colony.
        if (station.id == 0 || station.owner == 0 || station.planet == 0 || station.name.empty()
            || planet == loaded.state.planets.end() || !find_player(loaded.state,station.owner)
            || duplicateId || duplicateOrbit) {
            errorMessage = "The Suns! save file contains an invalid orbital station.";
            return false;
        }
        maximumStationId = std::max(maximumStationId, station.id);
    }
    if (loaded.state.nextOrbitalStationId == 0
        || loaded.state.nextOrbitalStationId <= maximumStationId) {
        errorMessage = "The Suns! save file contains an invalid orbital-station identity sequence.";
        return false;
    }

    // Cache capacity depends on the deployed kind; validate again after all
    // cargo/sample extensions have populated complete physical/dated snapshots.
    const auto cacheValid=[&](const Fleet& f) {
        const bool cache=f.outpost==OutpostKind::CargoCache || f.telemetry.outpost==OutpostKind::CargoCache
            || std::any_of(f.telemetryInTransit.begin(),f.telemetryInTransit.end(),[](const auto& t){return t.telemetry.outpost==OutpostKind::CargoCache;});
        return !cache || outpostCarrierValid(loaded.state,f);
    };
    if(std::any_of(loaded.state.fleets.begin(),loaded.state.fleets.end(),[&](const auto& f){return !cacheValid(f);})
        || std::any_of(loaded.state.pendingFleetLossContacts.begin(),loaded.state.pendingFleetLossContacts.end(),[&](const auto& c){return !cacheValid(c.lastContact);})
        || std::any_of(loaded.state.wormholeTransits.begin(),loaded.state.wormholeTransits.end(),[&](const auto& c){return !cacheValid(c.lastContact);})) {
        errorMessage="The Suns! save file contains an invalid cargo-cache state.";
        return false;
    }

    const auto* planningPlayer = find_player(loaded.state, loaded.pendingOrders.player);
    if (!planningPlayer || planningPlayer->controller != PlayerController::Human) {
        errorMessage = "The local planning player must be a human empire.";
        return false;
    }
    if (loaded.mode == SessionMode::Host) {
        const auto humans = std::count_if(loaded.state.players.begin(), loaded.state.players.end(),
            [](const Player& player) { return player.controller == PlayerController::Human; });
        if (loaded.playerTokens.size() != std::size_t(humans)
            || std::any_of(loaded.playerTokens.begin(), loaded.playerTokens.end(), [&](const auto& entry) {
                const auto* player = find_player(loaded.state, entry.first);
                return !player || player->controller != PlayerController::Human;
            })) {
            errorMessage = "The host must contain turn identities for human empires only.";
            return false;
        }
        std::vector<PlayerId> accepted;
        for (const auto& orders : loaded.inbox) {
            const auto* player = find_player(loaded.state, orders.player);
            if (!player || player->controller != PlayerController::Human
                || orders.player == loaded.pendingOrders.player
                || std::find(accepted.begin(), accepted.end(), orders.player) != accepted.end()) {
                errorMessage = "Invalid host inbox.";
                return false;
            }
            accepted.push_back(orders.player);
        }
    } else if (!loaded.playerTokens.empty() || !loaded.inbox.empty()) {
        errorMessage = "Only host saves may contain an inbox or player tokens.";
        return false;
    }
    if (loaded.mode == SessionMode::PlayerTurn
        && (loaded.state.galaxySeed != 0 || loaded.galaxyConfig.seed != 0
            || loaded.state.players.size() != 1)) {
        errorMessage = "Invalid player turn projection.";
        return false;
    }

    // UI context is expendable. If a later build removes a selected object,
    // keep the game loadable and simply fall back to a valid map selection.
    if (loaded.selectedStar && !stateContainsStar(loaded.state, *loaded.selectedStar)) loaded.selectedStar.reset();
    if (loaded.selectedFleet && !stateContainsFleet(loaded.state, loaded.pendingOrders.player, *loaded.selectedFleet))
        loaded.selectedFleet.reset();

    data = std::move(loaded);
    return true;
}

bool write_turn_orders(QIODevice& device, const TurnOrderFileData& data, QString& errorMessage)
{
    errorMessage.clear();
    if (data.campaignId == 0 || data.turn == 0 || data.turnToken == 0 || data.orders.player == 0) {
        errorMessage = "Turn orders are missing their campaign, turn, token or player identity.";
        return false;
    }
    if (data.descriptions.size() != static_cast<qsizetype>(data.orders.orders.size())) {
        errorMessage = "Turn orders have an inconsistent description section.";
        return false;
    }

    auto newestComponent = ShipComponentType::DecoyTransmitter;
    bool gateOverload = false;
    bool gateArrivalWaypoint = false;
    const auto scanGateAction = [&](const FleetArrivalAction& action) {
        gateOverload |= action.gateAllowOverload;
        gateArrivalWaypoint |= action.gateHasArrivalWaypoint;
    };
    for (const auto& order : data.orders.orders) {
        if (const auto* ship = std::get_if<CreateShipDesignOrder>(&order)) {
            for (const auto component : ship->components) newestComponent = std::max(newestComponent, component);
            for (const auto& slot : ship->placements) newestComponent = std::max(newestComponent, slot.component);
        } else if (const auto* station = std::get_if<QueueStationOrder>(&order)) {
            for (const auto component : station->construction.loadout.components)
                newestComponent = std::max(newestComponent, component);
        } else if (const auto* move = std::get_if<MoveFleetOrder>(&order)) {
            scanGateAction(move->arrivalAction);
            for (const auto& waypoint : move->queuedWaypoints) scanGateAction(waypoint.arrivalAction);
        }
    }
    auto version = data.networkOrdersRevision ? kNetworkDraftOrderFormatVersion : kTurnOrderFormatVersion;
    if (gateArrivalWaypoint)
        version = data.networkOrdersRevision ? kGateArrivalDraftOrderFormatVersion : kGateArrivalOrderFormatVersion;
    else if (gateOverload)
        version = data.networkOrdersRevision ? kGateOverloadDraftOrderFormatVersion : kGateOverloadOrderFormatVersion;
    else if (newestComponent >= ShipComponentType::CountermeasureArray)
        version = data.networkOrdersRevision ? kCountermeasureDraftOrderFormatVersion : kCountermeasureTurnOrderFormatVersion;
    else if (newestComponent == ShipComponentType::ShipFittingScanner)
        version = data.networkOrdersRevision ? kFittingDraftOrderFormatVersion : kFittingTurnOrderFormatVersion;

    QDataStream stream(&device);
    stream.setVersion(QDataStream::Qt_6_4);
    stream << kTurnOrderMagic
           << version
           << static_cast<quint64>(data.campaignId)
           << static_cast<quint64>(data.turn)
           << static_cast<quint64>(data.turnToken);
    writePlayerOrders(stream, data.orders);
    writeDescriptions(stream, data.descriptions);
    if (data.networkOrdersRevision) stream << quint32(*data.networkOrdersRevision);

    if (stream.status() != QDataStream::Ok) {
        errorMessage = "Failed while serializing the Suns! turn orders.";
        return false;
    }
    return true;
}

bool read_turn_orders(QIODevice& device, TurnOrderFileData& data, QString& errorMessage)
{
    errorMessage.clear();
    QDataStream stream(&device);
    stream.setVersion(QDataStream::Qt_6_4);
    quint32 magic{};
    quint32 version{};
    quint64 campaignId{};
    quint64 turn{};
    quint64 turnToken{};
    stream >> magic >> version;
    if (stream.status() != QDataStream::Ok || magic != kTurnOrderMagic) {
        errorMessage = "This is not a Suns! turn-order file, or the file is damaged.";
        return false;
    }
    if (version < kOldestSupportedTurnOrderFormatVersion || version > kGateArrivalDraftOrderFormatVersion) {
        errorMessage = QString("Unsupported Suns! turn-order version %1 (this build reads versions %2-%3).")
                           .arg(version)
                           .arg(kOldestSupportedTurnOrderFormatVersion)
                           .arg(kGateArrivalDraftOrderFormatVersion);
        return false;
    }

    TurnOrderFileData loaded;
    stream >> campaignId >> turn >> turnToken;
    loaded.campaignId = static_cast<std::uint64_t>(campaignId);
    loaded.turn = static_cast<std::uint64_t>(turn);
    loaded.turnToken = static_cast<std::uint64_t>(turnToken);
    // Turn-order v2 adds ProductionKind::OrbitalStation. Version 1 otherwise
    // matches the save-v23 order payload and remains importable.
    gReadSaveFormatVersion = version >= kGateArrivalOrderFormatVersion ? 145
        : version >= kGateOverloadOrderFormatVersion ? 144
        : version >= kCountermeasureTurnOrderFormatVersion ? 143
        : version >= kFittingTurnOrderFormatVersion ? 141
        : version >= 64 ? 138 : version >= 63 ? 137 : version >= 62 ? 136 : version >= 61 ? 135 : version >= 60 ? 134 : version >= 59 ? 133 : version >= 58 ? 132 : version >= 57 ? 131 : version >= 56 ? 129 : version >= 55 ? 127 : version >= 54 ? 126 : version >= 53 ? 125 : version >= 52 ? 123 : version >= 51 ? 122 : version >= 50 ? 120 : version >= 49 ? 111 : version >= 48 ? 109 : version >= 47 ? 107 : version >= 46 ? 106 : version >= 45 ? 105 : version >= 44 ? 104 : version >= 43 ? 103 : version >= 42 ? 102 : version >= 41 ? 101 : version >= 40 ? 97 : version >= 39 ? 96 : version >= 38 ? 94 : version >= 37 ? 92 : version >= 36 ? 90 : version >= 35 ? 89 : version >= 34 ? 88 : version >= 33 ? 87 : version >= 32 ? 86 : version >= 31 ? 85 : version >= 30 ? 84 : version >= 29 ? 82 : version >= 28 ? 81 : version >= 27 ? 78 : version >= 26 ? 77 : version >= 25 ? 75 : version >= 24 ? 74 : version >= 23 ? 71 : version >= 22 ? 70 : version >= 21 ? 66 : version >= 20 ? 65 : version >= 19 ? 62 : version >= 18 ? 60 : version >= 17 ? 59 : version >= 16 ? 58 : version >= 15 ? 57 : version >= 14 ? 56 : version >= 13 ? 55 : version >= 12 ? 54 : version >= 11 ? 52 : version == 10 ? 48 : version == 9 ? 45 : version == 8 ? 43 : version == 7 ? 39 : version == 6 ? 35 : version == 5 ? 34 : version == 4 ? 33
        : version == 3 ? 32 : version == 2 ? 31 : 23;
    readPlayerOrders(stream, loaded.orders);
    readDescriptions(stream, loaded.descriptions);
    if (version == kNetworkDraftOrderFormatVersion || version == kFittingDraftOrderFormatVersion
        || version == kCountermeasureDraftOrderFormatVersion || version == kGateOverloadDraftOrderFormatVersion
        || version == kGateArrivalDraftOrderFormatVersion) {
        quint32 revision{};
        stream >> revision;
        loaded.networkOrdersRevision = revision;
    }

    if (stream.status() != QDataStream::Ok || !stream.atEnd()) {
        errorMessage = "The Suns! turn-order file is truncated or contains invalid data.";
        return false;
    }
    if (loaded.campaignId == 0 || loaded.turn == 0 || loaded.turnToken == 0 || loaded.orders.player == 0) {
        errorMessage = "The Suns! turn-order file has invalid campaign, turn, token or player metadata.";
        return false;
    }
    if (loaded.descriptions.size() != static_cast<qsizetype>(loaded.orders.orders.size())) {
        errorMessage = "The Suns! turn-order file has an inconsistent description section.";
        return false;
    }
    if (version < 50) restoreLegacyTemplateRenameIntent(loaded.orders, loaded.descriptions);

    data = std::move(loaded);
    return true;
}

namespace {
template<class Data, class Encoder>
bool write_exchange_file(const QString& path, const Data& data, QString& error, Encoder encode)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QString("Cannot open %1 for writing: %2").arg(path, file.errorString());
        return false;
    }
    if (!encode(file, data, error)) return false;
    if (!file.commit()) {
        error = QString("Cannot commit %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

template<class Data, class Decoder>
bool read_exchange_file(const QString& path, Data& data, QString& error, Decoder decode)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QString("Cannot open %1: %2").arg(path, file.errorString());
        return false;
    }
    return decode(file, data, error);
}
}

bool write_save_game_file(const QString& path, const SaveGameData& data, QString& error)
{
    return write_exchange_file(path, data, error, write_save_game);
}

bool read_save_game_file(const QString& path, SaveGameData& data, QString& error)
{
    return read_exchange_file(path, data, error, read_save_game);
}

bool write_turn_order_file(const QString& path, const TurnOrderFileData& data, QString& error)
{
    return write_exchange_file(path, data, error, write_turn_orders);
}

bool read_turn_order_file(const QString& path, TurnOrderFileData& data, QString& error)
{
    return read_exchange_file(path, data, error, read_turn_orders);
}

std::uint64_t new_exchange_id()
{
    std::uint64_t value{};
    while (!value) value = QRandomGenerator::global()->generate64();
    return value;
}

TurnExchangeTokens new_turn_exchange_tokens(const GameState& state, SessionMode mode, PlayerId localPlayer)
{
    TurnExchangeTokens result;
    if (mode == SessionMode::Host) {
        for (const auto& player : state.players)
            if (player.controller == PlayerController::Human) result.players.emplace(player.id, new_exchange_id());
        result.local = result.players.at(localPlayer);
    } else {
        result.local = new_exchange_id();
    }
    return result;
}

QString validate_turn_submission(const SaveGameData& host, const TurnOrderFileData& packet,
    std::optional<PlayerId> authenticatedPlayer)
{
    if (host.mode != SessionMode::Host) return "Open the host campaign to collect player orders.";
    if (authenticatedPlayer && *authenticatedPlayer != packet.orders.player)
        return "These orders belong to another player.";
    if (packet.campaignId != host.campaignId) return "These orders belong to another campaign.";
    if (packet.turn != host.state.turn) return "These orders belong to another turn.";
    const auto* player = find_player(host.state, packet.orders.player);
    if (!player) return "Unknown player.";
    if (player->controller != PlayerController::Human) return "Computer empires submit orders automatically on the host.";
    const auto token = host.playerTokens.find(packet.orders.player);
    if (token == host.playerTokens.end()) return "Unknown player.";
    if (token->second != packet.turnToken) return "These orders use an expired or incorrect player token.";
    if (!authenticatedPlayer && packet.orders.player == host.pendingOrders.player)
        return "Use the host's local planning controls for this player.";
    return {};
}

SaveGameData make_player_turn(const SaveGameData& host, PlayerId player)
{
    if (host.mode != SessionMode::Host) throw std::invalid_argument("Only a host exports player turns");
    const auto* recipient = find_player(host.state, player);
    if (!recipient || recipient->controller != PlayerController::Human)
        throw std::invalid_argument("Only human empires receive player turn files");
    SaveGameData packet;
    packet.mode = SessionMode::PlayerTurn;
    packet.campaignId = host.campaignId;
    packet.turnToken = host.playerTokens.at(player);
    packet.galaxyConfig = host.galaxyConfig;
    packet.galaxyConfig.seed = 0;
    packet.state = make_player_view(host.state, player).state;
    packet.pendingOrders = {player, {}};
    // Avoid repeatedly relocating a growing archive of large event records.
    packet.strategicMessages.reserve(std::count_if(host.strategicMessages.begin(), host.strategicMessages.end(),
        [player](const GameEvent& event) { return event.recipient == player; }));
    for (const auto& event : host.strategicMessages)
        if (event.recipient == player) packet.strategicMessages.push_back(event);
    for (const auto& fleet : packet.state.fleets) if (fleet.owner == player) {
        packet.selectedFleet = fleet.id;
        break;
    }
    return packet;
}

} // namespace suns
