#include "save_game.hpp"
#include "suns/campaign.hpp"
#include "suns/hulls.hpp"
#include "suns/scanners.hpp"
#include "suns/mining.hpp"
#include "suns/production.hpp"
#include "suns/terraforming.hpp"
#include "suns/equipment.hpp"
#include "suns/stations.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/player_knowledge.hpp"
#include "suns/communications.hpp"
#include "suns/planetary_recovery.hpp"
#include "suns/unknown_objects.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/deep_space.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QDataStream>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <cassert>
#include <iostream>

namespace {
using namespace suns;

// These old-layout fixtures have no pending/archive evidence.
void strip_engineering_tail(QByteArray& bytes)
{
    QByteArray tag; QDataStream tagStream(&tag,QIODevice::WriteOnly); tagStream<<quint32{0x454e4749u};
    const auto tail=bytes.indexOf(tag); if(tail<0)return;
    QDataStream tailHeader(bytes.mid(tail+4)); quint32 tailSize{}; tailHeader>>tailSize;
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream<<quint32{0x53545241u};
    const auto start=bytes.indexOf(marker); assert(start>=0);
    QDataStream header(bytes.mid(start+4)); quint32 size{}; header>>size;
    assert(tail+8+tailSize==start+8+size); bytes.remove(tail,8+tailSize);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(start+4)); patch<<quint32(size-8-tailSize);
}
void strip_mobile_base_tail(QByteArray& bytes)
{
    strip_engineering_tail(bytes);
    QByteArray tag; QDataStream tagStream(&tag,QIODevice::WriteOnly); tagStream << quint32{0x4d4f4249u};
    const auto tail=bytes.indexOf(tag); if (tail < 0) return;
    QDataStream tailHeader(bytes.mid(tail+4)); quint32 tailSize{}; tailHeader >> tailSize;
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream << quint32{0x53545241u};
    const auto start=bytes.indexOf(marker); assert(start>=0);
    QDataStream header(bytes.mid(start+4)); quint32 size{}; header >> size;
    assert(tail+8+tailSize==start+8+size);
    bytes.remove(tail,8+tailSize);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(start+4)); patch << quint32(size-8-tailSize);
}
void strip_survey_tail(QByteArray& bytes)
{
    strip_mobile_base_tail(bytes);
    QByteArray tag; QDataStream tagStream(&tag,QIODevice::WriteOnly); tagStream << quint32{0x53555256u};
    const auto tail=bytes.indexOf(tag); assert(tail>=0 && bytes.indexOf(tag,tail+1)<0);
    QDataStream tailHeader(bytes.mid(tail+4)); quint32 tailSize{}; tailHeader >> tailSize;
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream << quint32{0x53545241u};
    const auto start=bytes.indexOf(marker); assert(start>=0 && bytes.indexOf(marker,start+1)<0);
    QDataStream header(bytes.mid(start+4)); quint32 size{}; header >> size;
    assert(tail>=start+8 && tail+8+tailSize==start+8+size);
    bytes.remove(tail,8+tailSize);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(start+4)); patch << quint32(size-8-tailSize);
}
void strip_outpost_tail(QByteArray& bytes)
{
    strip_survey_tail(bytes);
    QByteArray tag; QDataStream tagStream(&tag,QIODevice::WriteOnly); tagStream<<quint32{0x4f555450u};
    const auto tail=bytes.indexOf(tag); assert(tail>=0 && bytes.indexOf(tag,tail+1)<0);
    QDataStream tailHeader(bytes.mid(tail+4)); quint32 tailSize{}; tailHeader>>tailSize;
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream<<quint32{0x53545241u};
    const auto start=bytes.indexOf(marker); assert(start>=0 && bytes.indexOf(marker,start+1)<0);
    QDataStream header(bytes.mid(start+4)); quint32 size{}; header>>size;
    assert(tail>=start+8 && tail+8+tailSize==start+8+size);
    bytes.remove(tail,8+tailSize);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(start+4)); patch<<quint32(size-8-tailSize);
}
void strip_interstellar_medium_tail(QByteArray& bytes)
{
    strip_outpost_tail(bytes);
    QByteArray tag; QDataStream tagStream(&tag,QIODevice::WriteOnly); tagStream<<quint32{0x4d454449u};
    const auto tail=bytes.indexOf(tag); assert(tail>=0 && bytes.indexOf(tag,tail+1)<0);
    QDataStream tailHeader(bytes.mid(tail+4)); quint32 tailSize{}; tailHeader>>tailSize;
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream<<quint32{0x53545241u};
    const auto start=bytes.indexOf(marker); assert(start>=0 && bytes.indexOf(marker,start+1)<0);
    QDataStream header(bytes.mid(start+4)); quint32 size{}; header>>size;
    assert(tail>=start+8 && tail+8+tailSize==start+8+size);
    bytes.remove(tail,8+tailSize);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(start+4)); patch<<quint32(size-8-tailSize);
}
void strip_unknown_objects_tail(QByteArray& bytes)
{
    strip_interstellar_medium_tail(bytes);
    QByteArray tag; QDataStream tagStream(&tag,QIODevice::WriteOnly); tagStream<<quint32{0x554e4b4fu};
    const auto tail=bytes.indexOf(tag); assert(tail>=0 && bytes.indexOf(tag,tail+1)<0);
    QDataStream tailHeader(bytes.mid(tail+4)); quint32 tailSize{}; tailHeader>>tailSize;
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream<<quint32{0x53545241u};
    const auto start=bytes.indexOf(marker); assert(start>=0 && bytes.indexOf(marker,start+1)<0);
    QDataStream header(bytes.mid(start+4)); quint32 size{}; header>>size;
    assert(tail>=start+8 && tail+8+tailSize==start+8+size);
    bytes.remove(tail,8+tailSize);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(start+4)); patch<<quint32(size-8-tailSize);
}

// Pre-v60 campaigns used the prototype colonizer even on reference hulls.
GameState pre_equipment_campaign(const GalaxyConfig& config, const std::vector<EmpireSetup>& empires)
{
    auto state = generate_campaign(config, empires);
    for (auto& design : state.shipDesigns) {
        std::replace(design.components.begin(), design.components.end(),
            ShipComponentType::StarsColonizationModule, ShipComponentType::ColonyModule);
        design.placements.clear();
        normalize_ship_design_placement(design);
    }
    return state;
}

// Non-battle records retain their v60 shape. Strip the new empty host-only
// loss-contact list to produce an actual pre-combat state layout.
bool write_pre_combat_fixture(const QString& path, const SaveGameData& value, QString& error)
{
    assert(value.state.pendingFleetLossContacts.empty());
    for (const auto& p : value.state.players)
        for (const auto& r : p.pendingPlayerReports) assert(r.kind != PlayerReportKind::SpaceBattle);
    for (const auto& e : value.strategicMessages) assert(e.kind != GameEventKind::SpaceBattle);
    if (!write_save_game_file(path, value, error)) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) return false;
    auto bytes = file.readAll();
    QByteArray marker;
    QDataStream shape(&marker, QIODevice::WriteOnly);
    shape << quint32{0x50524F44u};
    const auto offset = bytes.indexOf(marker);
    assert(offset >= 0 && bytes.indexOf(marker, offset + 1) < 0);
    QDataStream extension(bytes.mid(offset + 4));
    quint32 size{}; extension >> size;
    assert(bytes.mid(offset + 8 + size, 4) == QByteArray(4, '\0'));
    // v62 adds a bounded trailing strategic extension after the v61 loss list.
    QByteArray strategicMarker; QDataStream strategicShape(&strategicMarker, QIODevice::WriteOnly);
    strategicShape << quint32{0x53545241u};
    const auto strategicOffset = bytes.indexOf(strategicMarker, offset + 8 + size + 4);
    assert(strategicOffset >= 0);
    QDataStream strategicHeader(bytes.mid(strategicOffset + 4)); quint32 strategicSize{};
    strategicHeader >> strategicSize; bytes.remove(strategicOffset, 8 + strategicSize);
    bytes.remove(offset + 8 + size, 4);
    QDataStream header(&bytes, QIODevice::ReadWrite);
    assert(header.device()->seek(4)); header << quint32{60};
    return file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size();
}

// Older fixtures must have the old record layout, not just an older header.
// v59 appends a bounded production extension after the unchanged v58 GameState.
bool write_pre_terraforming_fixture(const QString& path, const SaveGameData& value, QString& error)
{
    if (!write_pre_combat_fixture(path, value, error)) return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) return false;
    auto bytes = file.readAll();
    QByteArray marker;
    QDataStream shape(&marker, QIODevice::WriteOnly);
    shape << quint32{0x50524F44u};
    const auto offset = bytes.indexOf(marker);
    assert(offset >= 0 && bytes.indexOf(marker, offset + 1) < 0);
    QDataStream extension(bytes.mid(offset + 4));
    quint32 size{};
    extension >> size;
    bytes.remove(offset, 8 + size);
    QDataStream header(&bytes, QIODevice::ReadWrite);
    assert(header.device()->seek(4)); header << quint32{58};
    return file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size();
}

void round_trip_preserves_communications_and_planning()
{
    SaveGameData original;
    original.campaignId = 0x123456789abcdef0ULL;
    original.turnToken = 0x0fedcba987654321ULL;
    original.galaxyConfig = GalaxyConfig{20260825, 24, 940.0, 700.0, 50.0};
    original.state = generate_game(original.galaxyConfig);
    original.state.turn = 77;
    original.state.fleets.front().damagePercent = 23.5;
    original.state.stars[1].variability = {13, 12, 7};
    original.state.planets.front().mines = 17;
    original.state.planets.front().productionWaitingForMinerals = true;
    original.state.planets.front().productionWaitingForShipyard = true;
    original.state.planets.front().environment = {63, 47, 29};
    original.state.planets[1].habitability = -45;
    original.state.planets[1].observedHabitability = -35;
    original.state.planets[1].precursorArtifacts = {true, true, 1, 13};
    original.state.orbitalStations.front().name = "Sol Prime Orbital Dock";
    original.state.players.front().surveyKnowledge.push_back({2, SurveyLevel::DeepSurvey, 75, PlayerId{0}});
    original.state.players.front().pendingSurveyReports.push_back({
        2, 1, 76, 79, SurveyLevel::DeepSurvey, PlayerId{2},
    });
    original.state.players.front().pendingPlayerReports.push_back({
        PlayerReportKind::ColonyLost,
        76,
        79,
        2,
        2,
        1,
        kScoutDesignId,
        ProductionKind::ColonyShip,
        {420.0, 10.0},
        0,
        ResearchField::Biology,
        3,
    });
    original.state.players.front().pendingPlayerReports.back().deliveredMinerals = {2.5, 1.0, 0.25};
    original.state.players.front().pendingPlayerReports.back().deliveredColonists = 1234;
    auto enemyReport = original.state.players.front().pendingPlayerReports.back();
    enemyReport.kind = PlayerReportKind::EnemyFleetDetected;
    enemyReport.fleet = 42;
    enemyReport.contactPosition = {425.0, 15.0};
    enemyReport.contactOwner = 2;
    original.state.players.front().pendingPlayerReports.push_back(enemyReport);
    auto recoveryReport = enemyReport;
    recoveryReport.kind = PlayerReportKind::FleetMobilityRestored;
    recoveryReport.fleet = 1;
    original.state.players.front().pendingPlayerReports.push_back(recoveryReport);
    original.state.players.front().observedEnemyFleets.push_back({42, 2, {425.0, 15.0}, 1, 0});
    original.state.players.front().technology.levels[3] = 1;
    original.state.players.front().technology.progress[3] = 7;
    original.state.players.front().technology.focus = ResearchField::Electronics;
    original.state.players.front().technology.queuedFocuses = {
        ResearchField::Propulsion,
        ResearchField::Construction,
    };
    original.state.players.front().technology.researchAllocationPercent = 35;
    // Keep this broad surface-state fixture on an unimplemented reserved ID.
    // Native orbital identity now has housing invariants covered separately.
    original.state.players.front().race.primaryTrait = PrimaryRaceTrait::RemoteLogisticsSpecialist;
    original.state.players.front().race.radiationTolerance = 0.91;
    original.state.players.front().race.radiationImmune = true;
    original.state.players.front().race.habitableTemperature = {18, 64};
    original.state.players.front().race.habitableGravity = {27, 73};
    original.state.players.front().race.habitableRadiation = {4, 52};
    record_empire_turn_statistics(original.state);
    original.state.players.front().history.back().extraction = {3.25, 2.5, 1.75};
    original.state.players.front().history.back().extractionRecorded = true;
    original.state.players.front().history.back().colonyHistory.front().extraction = {3.25, 2.5, 1.75};
    original.state.players.front().history.back().freightDelivered = {4.5, 3.25, 2.0};
    original.state.players.front().history.back().colonistsDelivered = 12000;
    original.state.players.front().history.back().freightRecorded = true;
    original.state.players.front().history.back().colonyHistory.front().freightDelivered = {4.5, 3.25, 2.0};
    original.state.players.front().history.back().colonyHistory.front().colonistsDelivered = 12000;
    original.state.players.front().history.back().remoteExtraction = {6.25, 5.5, 4.75};
    original.state.players.front().history.back().remoteExtractionRecorded = true;
    original.state.players.front().history.back().remoteMineHistory.push_back({2, {6.25, 5.5, 4.75}});
    original.state.players.front().history.back().fleetHistory.push_back({
        998, 3, 42.5, 17.25, {1.25, 2.5, 3.75}, 5500, 64.25});
    original.state.players.front().history.back().milestones.push_back({
        12345, 77, HistoryMilestoneKind::ResearchCompleted, 0, ResearchField::Electronics, 2});
    original.state.players.front().history.back().milestones.push_back({
        12346, 77, HistoryMilestoneKind::FleetStalledForFuel, 0, ResearchField::Electronics, 0, 1});
    original.state.players.front().history.back().milestones.push_back({
        12347, 75, HistoryMilestoneKind::EnemyFleetDetected, 0, ResearchField::Electronics, 0, 42});
    original.state.players.front().history.back().milestones.push_back({
        12348, 77, HistoryMilestoneKind::GroundInvasionLost, 2});
    original.state.shipDesigns.push_back({
        original.state.nextShipDesignId++, 1, "Relay", ShipHullType::Scout,
        {ShipComponentType::FusionDrive, ShipComponentType::RelayArray},
        {{100, ShipComponentType::FusionDrive}, {200, ShipComponentType::RelayArray}}});
    original.state.shipDesigns.push_back({
        original.state.nextShipDesignId++, 1, "Repair", ShipHullType::Scout,
        {ShipComponentType::FusionDrive, ShipComponentType::FieldRepairBay},
        {{100, ShipComponentType::FusionDrive}, {200, ShipComponentType::FieldRepairBay}}});
    original.state.shipDesigns.push_back({
        original.state.nextShipDesignId++,
        1,
        "Remote Miner",
        ShipHullType::RemoteMiner,
        {ShipComponentType::AdvancedFusionDrive,
         ShipComponentType::AdvancedFusionDrive,
         ShipComponentType::ExtendedRangeScanner,
         ShipComponentType::RemoteMiningModule},
        {{100, ShipComponentType::AdvancedFusionDrive},
         {101, ShipComponentType::AdvancedFusionDrive},
         {200, ShipComponentType::ExtendedRangeScanner},
         {300, ShipComponentType::RemoteMiningModule}},
    });

    auto& scout = original.state.fleets.front();
    scout.position = {420.0, 10.0};
    scout.destination = Position{600.0, 20.0};
    scout.warp = 8;
    scout.fuel = 217.75;
    scout.colonists = 1234;
    scout.minerals = {1.25, 2.5, 3.75};
    scout.ships = {{kScoutDesignId, 2}, {3, 1}};
    scout.pendingCommands.push_back({
        77,
        80,
        {{0.0, 0.0}, 7, {FleetArrivalActionKind::Refuel, 1}, {{{90.0, 30.0}, 6, {}}}, true},
    });
    scout.pendingCommands.push_back({78, 81, {}, FleetTask::None});
    scout.telemetry = {
        75,
        {300.0, 10.0},
        Position{600.0, 20.0},
        8,
        250.0,
        900,
        std::nullopt,
        {{{600.0, 20.0}, 8, {}}},
        {4.0, 5.0, 6.0},
    };
    scout.telemetryInTransit.push_back({
        79,
        {76, {360.0, 10.0}, Position{600.0, 20.0}, 8, 230.0, 950,
         std::nullopt, {}, {7.0, 8.0, 9.0}},
    });
    scout.telemetry.task = FleetTask::RemoteMining;
    scout.telemetry.repeatOrders = true;
    scout.telemetry.routeTemplate = {
        {{600.0, 20.0}, 8, {}},
        {{300.0, 10.0}, 8, {}},
    };
    scout.telemetry.ships = scout.ships;
    scout.telemetry.damagePercent = 7.5;
    scout.telemetryInTransit.front().telemetry.damagePercent = 18.0;
    scout.telemetryInTransit.front().telemetry.ships = scout.ships;
    scout.fuelStalled = true;
    scout.task = FleetTask::RemoteMining;
    scout.repeatOrders = true;
    scout.routeTemplate = scout.telemetry.routeTemplate;
    scout.targetFleet = 2;
    scout.pendingCommands.front().program.targetFleet = 3;
    scout.pendingCommands.front().program.queuedWaypoints.front().targetFleet = 4;
    scout.telemetry.targetFleet = 5;
    scout.telemetry.routeTemplate.front().targetFleet = 6;
    scout.telemetryInTransit.front().telemetry.targetFleet = 7;
    scout.routeTemplate.front().targetFleet = 8;

    MoveFleetOrder move;
    move.fleet = scout.id;
    move.destination = {200.0, -100.0};
    move.warp = 8;
    move.arrivalAction.kind = FleetArrivalActionKind::LoadAllAvailable;
    move.arrivalAction.cargo = FleetCargoKind::Germanium;
    move.queuedWaypoints.push_back({{300.0, -100.0}, 7, {FleetArrivalActionKind::UnloadAll, 1, FleetCargoKind::Germanium}});
    move.repeatOrders = true;
    move.targetFleet = 9;
    move.queuedWaypoints.front().targetFleet = 10;
    original.pendingOrders = {1, {
        move,
        QueueProductionOrder{1, ProductionKind::Mine},
        SetResearchPlanOrder{
            ResearchField::Electronics,
            {ResearchField::Propulsion, ResearchField::Construction},
        },
        SetResearchAllocationOrder{35},
        SetRemoteMiningOrder{scout.id, false},
        TransferCargoOrder{{1, 0}, {0, scout.id}, 100, {1.0, 2.0, 3.0}},
        MergeFleetsOrder{scout.id, 2},
        SplitFleetOrder{scout.id, {{kScoutDesignId, 1}}},
        ReorderProductionQueueOrder{1, 2, 0},
        CreateShipDesignOrder{
            "Utility Tender",
            ShipHullType::Utility,
            {ShipComponentType::FusionDrive, ShipComponentType::FusionDrive,
             ShipComponentType::CargoPod},
            {{100, ShipComponentType::FusionDrive},
             {101, ShipComponentType::FusionDrive},
             {201, ShipComponentType::CargoPod}},
        },
        CreateShipDesignOrder{
            "Repair Scout", ShipHullType::Scout,
            {ShipComponentType::FusionDrive, ShipComponentType::FieldRepairBay},
            {{100, ShipComponentType::FusionDrive}, {200, ShipComponentType::FieldRepairBay}},
        },
    }};
    original.pendingDescriptions = {
        "move", "mine", "research plan", "research allocation", "stop remote mining", "transfer cargo",
        "merge fleets", "split fleet", "reorder production",
        "create placed design", "create repair design",
    };
    original.selectedStar = 2;
    original.selectedFleet = scout.id;
    original.showSensorRanges = false;
    GameEvent archivedMessage;
    archivedMessage.id = 0x12345678ULL;
    archivedMessage.turn = 76;
    archivedMessage.observedTurn = 75;
    archivedMessage.recipient = 1;
    archivedMessage.kind = GameEventKind::ProductionCompleted;
    archivedMessage.star = 1;
    archivedMessage.planet = 1;
    archivedMessage.shipDesign = kScoutDesignId;
    archivedMessage.productionKind = ProductionKind::ColonyShip;
    archivedMessage.position = {0.0, 0.0};
    original.strategicMessages.push_back(archivedMessage);
    auto deepSurveyMessage = archivedMessage;
    deepSurveyMessage.id += 1;
    deepSurveyMessage.kind = GameEventKind::SystemSurveyed;
    deepSurveyMessage.surveyLevel = SurveyLevel::DeepSurvey;
    deepSurveyMessage.precursorArtifactHint = true;
    original.strategicMessages.push_back(deepSurveyMessage);
    auto invasionMessage = archivedMessage;
    invasionMessage.id += 2;
    invasionMessage.kind = GameEventKind::GroundInvasionWon;
    invasionMessage.planet = 2;
    invasionMessage.quantity = 731;
    original.strategicMessages.push_back(invasionMessage);
    auto enemyMessage = archivedMessage;
    enemyMessage.id += 3;
    enemyMessage.kind = GameEventKind::EnemyFleetDetected;
    enemyMessage.fleet = 42;
    enemyMessage.contactOwner = 2;
    enemyMessage.position = {425.0, 15.0};
    original.strategicMessages.push_back(enemyMessage);
    auto recoveryMessage = archivedMessage;
    recoveryMessage.id += 4;
    recoveryMessage.kind = GameEventKind::FleetMobilityRestored;
    recoveryMessage.fleet = 1;
    original.strategicMessages.push_back(recoveryMessage);
    original.readStrategicMessageIds.push_back(archivedMessage.id);

    QTemporaryDir directory;
    assert(directory.isValid());
    const auto path = directory.filePath("campaign.suns");
    QString error;
    assert(write_save_game_file(path, original, error));

    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    assert(error.isEmpty());
    assert(loaded.campaignId == original.campaignId);
    assert(loaded.turnToken == original.turnToken);
    assert(loaded.state.turn == 77);
    assert(loaded.state.fleets.front().damagePercent == 23.5);
    assert(loaded.state.stars[1].variability.periodTurns == 13);
    assert(loaded.state.stars[1].variability.amplitudePercent == 12);
    assert(loaded.state.stars[1].variability.phaseOffset == 7);
    assert(loaded.state.planets.front().mines == 17);
    assert(loaded.state.planets.front().productionWaitingForMinerals);
    assert(loaded.state.planets.front().productionWaitingForShipyard);
    assert(loaded.state.planets.front().environment.temperature == 63);
    assert(loaded.state.planets.front().environment.gravity == 47);
    assert(loaded.state.planets.front().environment.radiation == 29);
    assert(loaded.state.planets[1].habitability == -45);
    assert(loaded.state.planets[1].observedHabitability == -35);
    assert(loaded.state.planets[1].precursorArtifacts.present);
    assert(loaded.state.planets[1].precursorArtifacts.claimed);
    assert(loaded.state.planets[1].precursorArtifacts.discoveredBy == 1);
    assert(loaded.state.planets[1].precursorArtifacts.researchPoints == 13);
    assert(loaded.state.nextOrbitalStationId == original.state.nextOrbitalStationId);
    assert(loaded.state.orbitalStations.size() == 1);
    assert(loaded.state.orbitalStations.front().id == 1);
    assert(loaded.state.orbitalStations.front().owner == 1);
    assert(loaded.state.orbitalStations.front().planet == 1);
    assert(loaded.state.orbitalStations.front().name == "Sol Prime Orbital Dock");
    assert(orbital_station_has_module(
        loaded.state.orbitalStations.front(), OrbitalStationModule::Shipyard));
    assert(orbital_station_has_module(
        loaded.state.orbitalStations.front(), OrbitalStationModule::RefuelingDepot));
    assert(loaded.state.players.front().pendingSurveyReports.size() == 1);
    assert(loaded.state.players.front().surveyKnowledge.size() >= 2);
    const auto savedKnowledge = std::find_if(
        loaded.state.players.front().surveyKnowledge.begin(),
        loaded.state.players.front().surveyKnowledge.end(),
        [](const SystemSurveyKnowledge& entry) { return entry.star == 2; });
    assert(savedKnowledge != loaded.state.players.front().surveyKnowledge.end());
    assert(savedKnowledge->level == SurveyLevel::DeepSurvey);
    assert(savedKnowledge->observedTurn == 75);
    assert(savedKnowledge->observedOwner == PlayerId{0});
    assert(loaded.state.players.front().pendingSurveyReports.front().star == 2);
    assert(loaded.state.players.front().pendingSurveyReports.front().sourceFleet == 1);
    assert(loaded.state.players.front().pendingSurveyReports.front().observedTurn == 76);
    assert(loaded.state.players.front().pendingSurveyReports.front().deliveryTurn == 79);
    assert(loaded.state.players.front().pendingSurveyReports.front().level == SurveyLevel::DeepSurvey);
    assert(loaded.state.players.front().pendingSurveyReports.front().observedOwner == PlayerId{2});
    assert(loaded.state.players.front().pendingPlayerReports.size() == 3);
    const auto& report = loaded.state.players.front().pendingPlayerReports.front();
    assert(report.kind == PlayerReportKind::ColonyLost);
    assert(report.observedTurn == 76);
    assert(report.deliveryTurn == 79);
    assert(report.fleet == 1);
    assert(same_position(report.position, {420.0, 10.0}));
    assert(report.researchField == ResearchField::Biology);
    assert(report.technologyLevel == 3);
    assert(report.deliveredMinerals.ironium == 2.5);
    assert(report.deliveredColonists == 1234);
    assert(loaded.state.players.front().pendingPlayerReports[1].kind == PlayerReportKind::EnemyFleetDetected);
    assert(loaded.state.players.front().pendingPlayerReports[1].contactOwner == 2);
    assert(same_position(loaded.state.players.front().pendingPlayerReports[1].contactPosition,
        {425.0, 15.0}));
    assert(loaded.state.players.front().pendingPlayerReports.back().kind == PlayerReportKind::FleetMobilityRestored);
    assert(loaded.state.players.front().observedEnemyFleets.size() == 1);
    assert(loaded.state.players.front().observedEnemyFleets.front().fleet == 42);
    const auto& technology = loaded.state.players.front().technology;
    assert(technology.levels[3] == 1);
    assert(technology.progress[3] == 7);
    assert(technology.focus == ResearchField::Electronics);
    assert(technology.researchActive);
    assert(technology.queuedFocuses.size() == 2);
    assert(technology.queuedFocuses[0] == ResearchField::Propulsion);
    assert(technology.queuedFocuses[1] == ResearchField::Construction);
    assert(technology.researchAllocationPercent == 35);
    assert(loaded.state.players.front().race.primaryTrait == PrimaryRaceTrait::RemoteLogisticsSpecialist);
    assert(loaded.state.players.front().race.radiationTolerance == 0.91);
    assert(loaded.state.players.front().race.radiationImmune);
    assert(loaded.state.players.front().race.habitableTemperature.minimum == 18);
    assert(loaded.state.players.front().race.habitableTemperature.maximum == 64);
    assert(loaded.state.players.front().race.habitableGravity.minimum == 27);
    assert(loaded.state.players.front().race.habitableGravity.maximum == 73);
    assert(loaded.state.players.front().race.habitableRadiation.minimum == 4);
    assert(loaded.state.players.front().race.habitableRadiation.maximum == 52);
    assert(loaded.state.players.front().history.size() == 2);
    assert(loaded.state.players.front().history.front().turn == 1);
    assert(loaded.state.players.front().history.back().turn == 77);
    assert(loaded.state.players.front().history.back().population == suns::kInitialHomePopulation);
    assert(loaded.state.players.front().history.back().colonyHistory.size() == 1);
    assert(loaded.state.players.front().history.back().colonyHistory.front().planet
        == original.state.planets.front().id);
    assert(loaded.state.players.front().history.back().colonyHistory.front().mines == 17);
    assert(loaded.state.players.front().history.back().extraction.ironium == 3.25);
    assert(loaded.state.players.front().history.back().extractionRecorded);
    assert(loaded.state.players.front().history.back().colonyHistory.front().extraction.germanium == 1.75);
    assert(loaded.state.players.front().history.back().freightRecorded);
    assert(loaded.state.players.front().history.back().freightDelivered.ironium == 4.5);
    assert(loaded.state.players.front().history.back().colonistsDelivered == 12000);
    assert(loaded.state.players.front().history.back().colonyHistory.front().freightDelivered.boranium == 3.25);
    assert(loaded.state.players.front().history.back().remoteExtractionRecorded);
    assert(loaded.state.players.front().history.back().remoteExtraction.boranium == 5.5);
    assert(loaded.state.players.front().history.back().remoteMineHistory.size() == 1);
    assert(loaded.state.players.front().history.back().remoteMineHistory.front().planet == 2);
    assert(loaded.state.players.front().history.back().remoteMineHistory.front().extraction.germanium == 4.75);
    assert(loaded.state.players.front().history.back().fleetHistory.size()
        == original.state.players.front().history.back().fleetHistory.size());
    assert(loaded.state.players.front().history.back().fleetHistory.back().fleet == 998);
    assert(loaded.state.players.front().history.back().fleetHistory.back().ships == 3);
    assert(loaded.state.players.front().history.back().fleetHistory.back().grossMass == 42.5);
    assert(loaded.state.players.front().history.back().fleetHistory.back().fuel == 17.25);
    assert(loaded.state.players.front().history.back().fleetCargoRecorded);
    assert(loaded.state.players.front().history.back().fleetHistory.back().minerals.germanium == 3.75);
    assert(loaded.state.players.front().history.back().fleetHistory.back().colonists == 5500);
    assert(loaded.state.players.front().history.back().fleetDamageRecorded);
    assert(loaded.state.players.front().history.back().fleetHistory.back().damagePercent == 64.25);
    assert(loaded.state.players.front().history.back().milestones.size() == 4);
    assert(loaded.state.players.front().history.back().milestones.front().eventId == 12345);
    assert(loaded.state.players.front().history.back().milestones.front().technologyLevel == 2);
    assert(loaded.state.players.front().history.back().milestones[1].fleet == 1);
    assert(loaded.state.players.front().history.back().milestones[2].fleet == 42);
    assert(loaded.state.players.front().history.back().milestones[2].observedTurn == 75);
    assert(loaded.state.players.front().history.back().milestones.back().kind
        == HistoryMilestoneKind::GroundInvasionLost);
    assert(loaded.state.planets.front().productionQueue.empty());
    assert(loaded.state.shipDesigns.back().components.front() == ShipComponentType::AdvancedFusionDrive);
    assert(loaded.state.shipDesigns.back().components[1] == ShipComponentType::AdvancedFusionDrive);
    assert(loaded.state.shipDesigns.back().components[2] == ShipComponentType::ExtendedRangeScanner);
    assert(loaded.state.shipDesigns.back().components.back() == ShipComponentType::RemoteMiningModule);
    const auto relay = std::find_if(loaded.state.shipDesigns.begin(), loaded.state.shipDesigns.end(),
        [](const ShipDesign& design) { return design.name == "Relay"; });
    assert(relay != loaded.state.shipDesigns.end());
    assert(relay->placements.back().component == ShipComponentType::RelayArray);
    const auto repair = std::find_if(loaded.state.shipDesigns.begin(), loaded.state.shipDesigns.end(),
        [](const ShipDesign& design) { return design.name == "Repair"; });
    assert(repair != loaded.state.shipDesigns.end());
    assert(repair->placements.back().component == ShipComponentType::FieldRepairBay);
    assert(loaded.state.shipDesigns.back().hull == ShipHullType::RemoteMiner);
    assert(loaded.state.shipDesigns.back().placements.size() == 4);
    assert(loaded.state.shipDesigns.back().placements[0].slot == 100);
    assert(loaded.state.shipDesigns.back().placements[1].slot == 101);
    assert(loaded.state.shipDesigns.back().placements[2].slot == 200);
    assert(loaded.state.shipDesigns.back().placements[3].slot == 300);

    const auto& fleet = loaded.state.fleets.front();
    assert(same_position(fleet.position, {420.0, 10.0}));
    assert(fleet.pendingCommands.size() == 2);
    assert(fleet.pendingCommands.front().issuedTurn == 77);
    assert(fleet.pendingCommands.front().deliveryTurn == 80);
    assert(fleet.pendingCommands.front().program.warp == 7);
    assert(fleet.pendingCommands.front().program.queuedWaypoints.size() == 1);
    assert(fleet.pendingCommands.front().program.clearRoute);
    assert(fleet.pendingCommands.front().program.targetFleet == 3);
    assert(fleet.pendingCommands.front().program.queuedWaypoints.front().targetFleet == 4);
    assert(!fleet.pendingCommands.front().task);
    assert(fleet.pendingCommands[1].task == FleetTask::None);
    assert(fleet.telemetry.observedTurn == 75);
    assert(same_position(fleet.telemetry.position, {300.0, 10.0}));
    assert(fleet.telemetry.destination.has_value());
    assert(fleet.telemetry.colonists == 900);
    assert(fleet.telemetry.minerals.germanium == 6.0);
    assert(fleet.telemetry.task == FleetTask::RemoteMining);
    assert(fleet.telemetry.repeatOrders);
    assert(fleet.telemetry.targetFleet == 5);
    assert(fleet.telemetry.routeTemplate.size() == 2);
    assert(fleet.telemetry.routeTemplate.front().targetFleet == 6);
    assert(fleet.telemetryInTransit.size() == 1);
    assert(fleet.telemetryInTransit.front().deliveryTurn == 79);
    assert(fleet.telemetryInTransit.front().telemetry.observedTurn == 76);
    assert(fleet.telemetryInTransit.front().telemetry.targetFleet == 7);
    assert(fleet.fuelStalled);
    assert(fleet.task == FleetTask::RemoteMining);
    assert(fleet.repeatOrders);
    assert(fleet.routeTemplate.size() == 2);
    assert(fleet.routeTemplate.front().targetFleet == 8);
    assert(fleet.targetFleet == 2);
    assert(fleet_ship_count(fleet) == 3);
    assert(fleet_ship_count(fleet, kScoutDesignId) == 2);
    assert(fleet_ship_count(fleet, 3) == 1);
    assert(fleet.telemetry.ships.size() == 2);
    assert(fleet.telemetry.damagePercent == 7.5);
    assert(fleet.telemetryInTransit.front().telemetry.damagePercent == 18.0);
    assert(fleet.telemetryInTransit.front().telemetry.ships.size() == 2);

    assert(loaded.pendingOrders.orders.size() == 11);
    const auto* savedMove = std::get_if<MoveFleetOrder>(&loaded.pendingOrders.orders.front());
    assert(savedMove && savedMove->arrivalAction.kind == FleetArrivalActionKind::LoadAllAvailable);
    assert(savedMove->arrivalAction.cargo == FleetCargoKind::Germanium);
    assert(savedMove->repeatOrders);
    assert(savedMove->targetFleet == 9);
    assert(savedMove->queuedWaypoints.size() == 1);
    assert(savedMove->queuedWaypoints.front().targetFleet == 10);
    const auto* mine = std::get_if<QueueProductionOrder>(&loaded.pendingOrders.orders[1]);
    assert(mine && mine->kind == ProductionKind::Mine);
    const auto* plan = std::get_if<SetResearchPlanOrder>(&loaded.pendingOrders.orders[2]);
    assert(plan && plan->focus == ResearchField::Electronics);
    assert(plan->active);
    assert(plan->queuedFocuses.size() == 2);
    assert(plan->queuedFocuses[0] == ResearchField::Propulsion);
    assert(plan->queuedFocuses[1] == ResearchField::Construction);
    const auto* allocation = std::get_if<SetResearchAllocationOrder>(&loaded.pendingOrders.orders[3]);
    assert(allocation && allocation->percent == 35);
    const auto* stopMining = std::get_if<SetRemoteMiningOrder>(&loaded.pendingOrders.orders[4]);
    assert(stopMining && stopMining->fleet == scout.id && !stopMining->enabled);
    const auto* transfer = std::get_if<TransferCargoOrder>(&loaded.pendingOrders.orders[5]);
    assert(transfer);
    assert(transfer->source.planet == 1 && transfer->source.fleet == 0);
    assert(transfer->destination.planet == 0 && transfer->destination.fleet == scout.id);
    assert(transfer->colonists == 100);
    assert(transfer->minerals.ironium == 1.0);
    assert(transfer->minerals.boranium == 2.0);
    assert(transfer->minerals.germanium == 3.0);
    const auto* merge = std::get_if<MergeFleetsOrder>(&loaded.pendingOrders.orders[6]);
    assert(merge && merge->destination == scout.id && merge->source == 2);
    const auto* split = std::get_if<SplitFleetOrder>(&loaded.pendingOrders.orders[7]);
    assert(split && split->source == scout.id && split->ships.size() == 1);
    assert(split->ships.front().design == kScoutDesignId && split->ships.front().count == 1);
    const auto* reorder = std::get_if<ReorderProductionQueueOrder>(&loaded.pendingOrders.orders[8]);
    assert(reorder && reorder->colony == 1 && reorder->fromIndex == 2 && reorder->toIndex == 0);
    const auto* createDesign = std::get_if<CreateShipDesignOrder>(&loaded.pendingOrders.orders[9]);
    assert(createDesign && createDesign->name == "Utility Tender");
    assert(createDesign->hull == ShipHullType::Utility);
    assert(createDesign->placements.size() == 3);
    assert(createDesign->placements[0].slot == 100);
    assert(createDesign->placements[1].slot == 101);
    assert(createDesign->placements[2].slot == 201);
    const auto* repairOrder = std::get_if<CreateShipDesignOrder>(&loaded.pendingOrders.orders[10]);
    assert(repairOrder && repairOrder->name == "Repair Scout");
    assert(repairOrder->placements.back().component == ShipComponentType::FieldRepairBay);
    assert(loaded.pendingDescriptions == original.pendingDescriptions);
    assert(loaded.selectedStar == original.selectedStar);
    assert(loaded.selectedFleet == original.selectedFleet);
    assert(!loaded.showSensorRanges);
    assert(loaded.strategicMessages.size() == 5);
    assert(loaded.strategicMessages.front().id == archivedMessage.id);
    assert(loaded.strategicMessages.front().kind == GameEventKind::ProductionCompleted);
    assert(loaded.strategicMessages.front().planet == 1);
    assert(loaded.strategicMessages.front().shipDesign == kScoutDesignId);
    assert(loaded.strategicMessages[1].surveyLevel == SurveyLevel::DeepSurvey);
    assert(loaded.strategicMessages[1].precursorArtifactHint);
    assert(loaded.strategicMessages[2].kind == GameEventKind::GroundInvasionWon);
    assert(loaded.strategicMessages[3].kind == GameEventKind::EnemyFleetDetected);
    assert(loaded.strategicMessages[3].contactOwner == 2);
    assert(loaded.strategicMessages.back().kind == GameEventKind::FleetMobilityRestored);
    assert(loaded.strategicMessages[2].quantity == 731);
    assert(loaded.readStrategicMessageIds == original.readStrategicMessageIds);
}

void turn_order_file_round_trip_preserves_envelope_and_orders()
{
    MoveFleetOrder move;
    move.fleet = 4;
    move.destination = {120.0, -45.0};
    move.warp = 7;
    move.arrivalAction.kind = FleetArrivalActionKind::MergeWithFleet;
    move.targetFleet = 9;
    move.queuedWaypoints.push_back({{240.0, 30.0}, 6, {FleetArrivalActionKind::Refuel, 2}});

    TurnOrderFileData original;
    original.campaignId = 0xa11ce55badf00dULL;
    original.turn = 42;
    original.turnToken = 0x55aa55aa12344321ULL;
    original.orders = {2, {
        move,
        QueueProductionOrder{3, ProductionKind::OrbitalStation},
        SetResearchAllocationOrder{30},
    }};
    original.descriptions = {"intercept and merge", "build orbital dock", "research 30%"};

    QTemporaryDir directory;
    assert(directory.isValid());
    const auto path = directory.filePath("turn-42.sunsorders");
    QString error;
    assert(write_turn_order_file(path, original, error));

    TurnOrderFileData loaded;
    assert(read_turn_order_file(path, loaded, error));
    assert(error.isEmpty());
    assert(loaded.campaignId == original.campaignId);
    assert(loaded.turn == 42);
    assert(loaded.turnToken == original.turnToken);
    assert(loaded.orders.player == 2);
    assert(loaded.orders.orders.size() == 3);
    assert(loaded.descriptions == original.descriptions);

    const auto* loadedMove = std::get_if<MoveFleetOrder>(&loaded.orders.orders[0]);
    assert(loadedMove);
    assert(loadedMove->fleet == 4);
    assert(loadedMove->warp == 7);
    assert(loadedMove->targetFleet == 9);
    assert(loadedMove->arrivalAction.kind == FleetArrivalActionKind::MergeWithFleet);
    assert(loadedMove->queuedWaypoints.size() == 1);
    assert(loadedMove->queuedWaypoints.front().arrivalAction.kind == FleetArrivalActionKind::Refuel);

    const auto* production = std::get_if<QueueProductionOrder>(&loaded.orders.orders[1]);
    assert(production && production->colony == 3
        && production->kind == ProductionKind::OrbitalStation);
    const auto* allocation = std::get_if<SetResearchAllocationOrder>(&loaded.orders.orders[2]);
    assert(allocation && allocation->percent == 30);
}

void high_warp_component_round_trips()
{
    QTemporaryDir directory;
    assert(directory.isValid());
    QString error;
    SaveGameData original;
    original.galaxyConfig = {20260925, 24, 940.0, 700.0, 50.0};
    original.state = generate_game(original.galaxyConfig);
    original.campaignId = 5;
    original.turnToken = 7;
    original.pendingOrders = {1, {}};
    const auto id = original.state.nextShipDesignId++;
    original.state.shipDesigns.push_back({id, 1, "Warp Ten Scout",
        ShipHullType::Scout, {ShipComponentType::HighWarpDrive}});
    const auto savePath = directory.filePath("warp-ten.suns");
    assert(write_save_game_file(savePath, original, error));
    SaveGameData loaded;
    assert(read_save_game_file(savePath, loaded, error));
    assert(find_ship_design(loaded.state, id)->components.front() == ShipComponentType::HighWarpDrive);

    TurnOrderFileData packet{5, 1, 7,
        {1, {CreateShipDesignOrder{"Warp Ten Scout", ShipHullType::Scout,
            {ShipComponentType::HighWarpDrive}}}}, {"Design Warp Ten Scout"}};
    const auto ordersPath = directory.filePath("warp-ten.sunsorders");
    assert(write_turn_order_file(ordersPath, packet, error));
    TurnOrderFileData imported;
    assert(read_turn_order_file(ordersPath, imported, error));
    const auto& design = std::get<CreateShipDesignOrder>(imported.orders.orders.front());
    assert(design.components.front() == ShipComponentType::HighWarpDrive);
}

void heavy_transport_round_trips()
{
    QTemporaryDir directory;
    assert(directory.isValid());
    QString error;
    SaveGameData original;
    original.galaxyConfig = {20260925, 24, 940.0, 700.0, 50.0};
    original.state = generate_game(original.galaxyConfig);
    original.campaignId = 15;
    original.turnToken = 9;
    original.pendingOrders = {1, {}};
    original.state.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Construction)] = 2;
    const auto id = original.state.nextShipDesignId++;
    original.state.shipDesigns.push_back({id, 1, "Bulk Hauler", ShipHullType::HeavyTransport,
        {ShipComponentType::FusionDrive, ShipComponentType::FusionDrive, ShipComponentType::FusionDrive}});
    const auto savePath = directory.filePath("heavy-transport.suns");
    assert(write_save_game_file(savePath, original, error));
    SaveGameData loaded;
    assert(read_save_game_file(savePath, loaded, error));
    const auto* savedDesign = find_ship_design(loaded.state, id);
    assert(savedDesign && savedDesign->hull == ShipHullType::HeavyTransport);
    assert(ship_design_valid(*savedDesign));
    assert(ship_design_available_to_player(loaded.state, 1, *savedDesign));

    TurnOrderFileData packet{15, loaded.state.turn, 9,
        {1, {CreateShipDesignOrder{"New Bulk Hauler", ShipHullType::HeavyTransport,
            {ShipComponentType::FusionDrive, ShipComponentType::FusionDrive,
             ShipComponentType::FusionDrive}}}}, {"Design new bulk hauler"}};
    const auto ordersPath = directory.filePath("heavy-transport.sunsorders");
    assert(write_turn_order_file(ordersPath, packet, error));
    TurnOrderFileData imported;
    assert(read_turn_order_file(ordersPath, imported, error));
    const auto& design = std::get<CreateShipDesignOrder>(imported.orders.orders.front());
    assert(design.hull == ShipHullType::HeavyTransport);
    assert(design.components.size() == 3);

    // Older packet versions reject the new hull ordinal rather than misreading it.
    {
        QFile file(ordersPath);
        assert(file.open(QIODevice::ReadWrite) && file.seek(4));
        QDataStream stream(&file);
        stream << quint32{7};
    }
    assert(!read_turn_order_file(ordersPath, imported, error));
}

void population_migration_and_clear_orders()
{
    QTemporaryDir directory;
    QString error;
    SaveGameData legacy;
    legacy.campaignId = 12;
    legacy.turnToken = 34;
    legacy.state = make_demo_game();
    // Build a v31-shaped fixture from the current writer. Keep newer survey
    // payloads empty and strip v37's colony-history count plus v38's
    // extraction/freight totals before downgrading
    // the header; the historical empire snapshot itself must still migrate.
    legacy.state.players[0].surveyKnowledge.clear();
    legacy.state.players[0].pendingSurveyReports.clear();
    legacy.state.planets[0].population = 1000;
    legacy.state.players[0].history[0].population = 1000;
    legacy.state.players[0].history[0].colonyHistory.clear();
    legacy.state.players[0].history[0].fleetHistory.clear();
    legacy.state.players[0].history[0].technologyProgress.back() = 0xF00DF00D;
    legacy.state.fleets[0].design = kColonyShipDesignId;
    legacy.state.fleets[0].colonists = 300;
    legacy.state.fleets[0].telemetry.colonists = 200;
    legacy.state.fleets[0].arrivalAction = FleetArrivalAction{FleetArrivalActionKind::LoadAllAvailable, 100};
    legacy.pendingOrders = {1, {SetFleetColonistsOrder{1, 1, 400}}};
    legacy.pendingDescriptions = {"Load legacy cargo"};
    const auto path = directory.filePath("v31.suns");
    assert(write_pre_terraforming_fixture(path, legacy, error));
    // v31 and v32 layouts are identical for this no-MoveFleetOrder fixture.
    {
        QFile file(path);
        assert(file.open(QIODevice::ReadWrite));
        auto bytes = file.readAll();
        const auto marker = QByteArray::fromHex("f00df00d00000000");
        const auto markerPosition = bytes.indexOf(marker);
        assert(markerPosition >= 0 && bytes.indexOf(marker, markerPosition + 1) < 0);
        bytes.remove(markerPosition + 4, 4 + 3 * 8 + 1 + 4 + 3 * 8 + 8 + 1 + 3 * 8 + 1 + 4 + 4 + 1 + 1);
        // v46 adds the host's observed-contact count after environmentBased.
        bytes.remove(markerPosition + 5, 4);
        // v54 adds a 4-byte mouth ID to this single arrival action and a
        // 112-byte empty WH section (one player) after GameState.
        const auto actionMarker = QByteArray::fromHex("0100000000000000640000000000");
        const auto actionPosition = bytes.indexOf(actionMarker);
        assert(actionPosition >= 0 && bytes.indexOf(actionMarker, actionPosition + 1) < 0);
        bytes.remove(actionPosition + 10, 5); // WH endpoint and v75 optional-plan presence.
        QByteArray whMarker;
        QDataStream whStream(&whMarker, QIODevice::WriteOnly);
        whStream << quint32{1} << legacy.state.wormholeRules.width << legacy.state.wormholeRules.height;
        const auto whPosition = bytes.indexOf(whMarker);
        assert(whPosition >= 0 && bytes.indexOf(whMarker, whPosition + 1) < 0);
        bytes.remove(whPosition, 112 + 14); // Empty WH plus v55 propulsion and v56 hull access for one player.
        // v37 colony records through v47 fleet count, v49 cargo and v50 damage flags.
        assert(file.resize(0) && file.seek(0));
        assert(file.write(bytes) == bytes.size() && file.seek(4));
        QDataStream stream(&file);
        stream << quint32{31};
    }
    SaveGameData migrated;
    assert(read_save_game_file(path, migrated, error));
    assert(migrated.migratedPopulation);
    assert(migrated.state.planets[0].population == 1'000'000);
    assert(migrated.state.players[0].history[0].population == 1'000'000);
    assert(migrated.state.players[0].history[0].colonyHistory.size() == 1);
    assert(migrated.state.players[0].history[0].colonyHistory[0].population == 1'000'000);
    assert(migrated.state.players[0].history[0].extraction.ironium == 0.0);
    assert(!migrated.state.players[0].history[0].extractionRecorded);
    assert(migrated.state.players[0].history[0].milestones.empty());
    assert(!migrated.state.players[0].history[0].freightRecorded);
    assert(!migrated.state.players[0].history[0].remoteExtractionRecorded);
    assert(migrated.state.players[0].history[0].fleetHistory.empty());
    assert(migrated.state.fleets[0].colonists == 30'000);
    assert(colonist_cargo_mass(migrated.state.fleets[0].colonists) == 300.0);
    assert(migrated.state.fleets[0].telemetry.colonists == 20'000);
    assert(migrated.state.fleets[0].arrivalAction->reservePopulation == 100'000);
    assert(std::get<SetFleetColonistsOrder>(migrated.pendingOrders.orders[0]).colonists == 40'000);
    // Resaving migrated data uses the real current layout, including the
    // optional colony-program field; population must not migrate a second time.
    assert(write_save_game_file(path, migrated, error));
    assert(read_save_game_file(path, migrated, error));
    assert(!migrated.migratedPopulation && migrated.state.planets[0].population == 1'000'000);

    const auto ordersPath = directory.filePath("orders.sunsorders");
    TurnOrderFileData packet{12, 1, 34, {1, {SetFleetColonistsOrder{1, 1, 400}}}, {"Legacy load"}};
    assert(write_turn_order_file(ordersPath, packet, error));
    {
        QFile file(ordersPath);
        assert(file.open(QIODevice::ReadWrite) && file.seek(4));
        QDataStream stream(&file);
        stream << quint32{2};
    }
    assert(read_turn_order_file(ordersPath, packet, error));
    assert(std::get<SetFleetColonistsOrder>(packet.orders.orders[0]).colonists == 40'000);
    MoveFleetOrder stop{1, {999, 999}, 5};
    stop.clearRoute = true;
    packet.orders.orders = {stop};
    packet.descriptions = {"Stop"};
    assert(write_turn_order_file(ordersPath, packet, error));
    assert(read_turn_order_file(ordersPath, packet, error));
    assert(std::get<MoveFleetOrder>(packet.orders.orders[0]).clearRoute);
}

void old_format_is_rejected_cleanly()
{
    QTemporaryDir directory;
    assert(directory.isValid());
    const auto path = directory.filePath("old.suns");
    QFile file(path);
    assert(file.open(QIODevice::WriteOnly));
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_4);
    stream << quint32{0x53554E53u} << quint32{6};
    file.close();

    SaveGameData loaded;
    QString error;
    assert(!read_save_game_file(path, loaded, error));
    assert(error.contains("Unsupported Suns! save version"));
}

void cancellation_round_trips_in_save_and_turn_packet()
{
    QTemporaryDir directory;
    QString error;
    SaveGameData saved;
    saved.campaignId = 12;
    saved.turnToken = 34;
    saved.state = make_demo_game();
    saved.pendingOrders = {1, {CancelProductionOrder{1, 2}, QueueShipDesignOrder{1, 0, "New Surveyor"},
        RenameFleetOrder{1, "Trailblazer"}}};
    saved.pendingDescriptions = {"Cancel third build", "Queue new Surveyor", "Rename fleet"};
    const auto path = directory.filePath("cancel.suns");
    assert(write_save_game_file(path, saved, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    const auto savedCancel = std::get<CancelProductionOrder>(loaded.pendingOrders.orders.at(0));
    assert(savedCancel.colony == 1 && savedCancel.index == 2);
    assert(std::get<QueueShipDesignOrder>(loaded.pendingOrders.orders.at(1)).pendingDesignName == "New Surveyor");
    assert(std::get<RenameFleetOrder>(loaded.pendingOrders.orders.at(2)).name == "Trailblazer");
    TurnOrderFileData packet{12, saved.state.turn, 34, saved.pendingOrders, saved.pendingDescriptions};
    const auto ordersPath = directory.filePath("cancel.sunsorders");
    assert(write_turn_order_file(ordersPath, packet, error));
    TurnOrderFileData read;
    assert(read_turn_order_file(ordersPath, read, error));
    const auto packetCancel = std::get<CancelProductionOrder>(read.orders.orders.at(0));
    assert(packetCancel.colony == 1 && packetCancel.index == 2);
    assert(std::get<QueueShipDesignOrder>(read.orders.orders.at(1)).pendingDesignName == "New Surveyor");
    assert(std::get<RenameFleetOrder>(read.orders.orders.at(2)).name == "Trailblazer");
}

void wormholes_round_trip_and_keep_player_exports_private()
{
    SaveGameData host;
    host.mode = SessionMode::Host;
    host.campaignId = 123;
    host.turnToken = 456;
    host.playerTokens = {{1, 456}};
    host.pendingOrders = {1, {}};
    host.state = make_demo_game();
    host.state.nextWormholeEndpointId = 21;
    host.state.wormholes.push_back({{{{19, {25, 0}, WormholeSignature::Strong},
        {20, {-400, 200}, WormholeSignature::Weak}}}, 1, 16, 0.6});
    host.state.players.front().wormholeKnowledge.push_back({19, {20, 0}, 1, WormholeStability::Variable});
    host.state.players.front().pendingWormholeReports.push_back({WormholeReportKind::Observation, 2, 4, 1,
        {20, {-400, 200}, 2, WormholeStability::Variable, 19}});
    auto action = FleetArrivalAction{};
    action.kind = FleetArrivalActionKind::EnterWormhole;
    action.wormholeEndpoint = 19;
    host.pendingOrders.orders.push_back(MoveFleetOrder{1, {20, 0}, 8, action});
    host.pendingDescriptions = {"Enter WH 19"};
    host.state.fleets.front().arrivalAction = action;
    host.state.wormholeTransits.push_back({host.state.fleets.front(), 19, 1, 12, 17});
    host.state.wormholeRules.driftPerTurn = 4.5;
    GameEvent event;
    event.id = 55;
    event.turn = 1;
    event.recipient = 1;
    event.kind = GameEventKind::WormholeEntered;
    event.wormholeEndpoint = 19;
    host.strategicMessages.push_back(event);
    QTemporaryDir dir;
    QString error;
    const auto path = dir.filePath("wormholes.suns");
    assert(write_save_game_file(path, host, error));
    SaveGameData read;
    assert(read_save_game_file(path, read, error));
    assert(read.state.wormholes.size() == 1 && read.state.nextWormholeEndpointId == 21);
    assert(read.state.wormholes.front().endpoints[1].signature == WormholeSignature::Weak);
    assert(read.state.wormholes.front().collapseTurn == 16);
    assert(read.state.wormholeRules.driftPerTurn == 4.5);
    assert(read.state.players.front().wormholeKnowledge.front().lastPosition.x == 20);
    assert(read.state.players.front().pendingWormholeReports.front().knowledge.linkedEndpoint == 19);
    assert(read.state.wormholeTransits.front().presumedLostTurn == 17);
    assert(read.strategicMessages.front().wormholeEndpoint == 19);
    assert(std::get<MoveFleetOrder>(read.pendingOrders.orders.front()).arrivalAction.wormholeEndpoint == 19);
    TurnOrderFileData orders{123, 1, 456, host.pendingOrders, host.pendingDescriptions};
    const auto ordersPath = dir.filePath("wormholes.sunsorders");
    assert(write_turn_order_file(ordersPath, orders, error));
    TurnOrderFileData readOrders;
    assert(read_turn_order_file(ordersPath, readOrders, error));
    assert(std::get<MoveFleetOrder>(readOrders.orders.orders.front()).arrivalAction.kind == FleetArrivalActionKind::EnterWormhole);
    assert(std::get<MoveFleetOrder>(readOrders.orders.orders.front()).arrivalAction.wormholeEndpoint == 19);
    const auto packet = make_player_turn(host, 1);
    assert(packet.state.wormholes.empty() && packet.state.galaxySeed == 0);
    assert(packet.state.wormholeTransits.empty());
    assert(packet.state.players.front().pendingWormholeReports.empty());
    const auto packetPath = dir.filePath("a.sunsturn");
    assert(write_save_game_file(packetPath, packet, error));
    auto hidden = host;
    hidden.state.nextWormholeEndpointId = 700;
    hidden.state.wormholes.front().endpoints[0].position = {91, 88};
    hidden.state.wormholes.front().endpoints[1].position = {-999, 700};
    hidden.state.wormholes.front().stability = 0.01;
    hidden.state.wormholes.front().collapseTurn = 100;
    hidden.state.wormholeRules.minimumLossChance = 0.2;
    hidden.state.wormholeTransits.front().presumedLostTurn = 999;
    const auto hiddenPath = dir.filePath("b.sunsturn");
    assert(write_save_game_file(hiddenPath, make_player_turn(hidden, 1), error));
    QFile a(packetPath), b(hiddenPath);
    assert(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
    assert(a.readAll() == b.readAll());
    assert(read_save_game_file(packetPath, read, error));
    assert(read.state.wormholes.empty() && read.state.players.front().wormholeKnowledge.size() == 1);
    // Loss before an entry report preserves the exact same owner packet as a live, remote fleet.
    host.state.fleets.front().arrivalAction.reset();
    host.state.wormholeTransits.front().lastContact = host.state.fleets.front();
    const auto alivePath = dir.filePath("alive.sunsturn");
    assert(write_save_game_file(alivePath, make_player_turn(host, 1), error));
    host.state.fleets.clear();
    const auto lostPath = dir.filePath("lost.sunsturn");
    assert(write_save_game_file(lostPath, make_player_turn(host, 1), error));
    QFile alive(alivePath), lost(lostPath);
    assert(alive.open(QIODevice::ReadOnly) && lost.open(QIODevice::ReadOnly));
    assert(alive.readAll() == lost.readAll());
}

void pre_wormhole_formats_remain_readable()
{
    QTemporaryDir dir;
    SaveGameData old;
    old.campaignId = 21;
    old.turnToken = 34;
    old.state = make_demo_game();
    old.pendingOrders = {1, {}};
    QString error;
    const auto path = dir.filePath("v53.suns");
    assert(write_pre_terraforming_fixture(path, old, error));
    {
        QFile file(path);
        assert(file.open(QIODevice::ReadWrite));
        auto bytes = file.readAll();
        QByteArray marker;
        QDataStream shape(&marker, QIODevice::WriteOnly);
        shape << quint32{1} << old.state.wormholeRules.width << old.state.wormholeRules.height;
        const auto offset = bytes.indexOf(marker);
        assert(offset >= 0 && bytes.indexOf(marker, offset + 1) < 0);
        bytes.remove(offset, 112 + 14); // Empty WH and propulsion/hull extensions with one player.
        assert(file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size() && file.seek(4));
        QDataStream header(&file);
        header << quint32{53};
    }
    SaveGameData read;
    assert(read_save_game_file(path, read, error));
    assert(read.state.wormholes.empty() && read.state.wormholeTransits.empty());
    assert(read.state.fleets.size() == old.state.fleets.size());
    FleetArrivalAction action;
    action.reservePopulation = 1094; // Distinct marker for the single old action.
    TurnOrderFileData orders{21, 1, 34, {1, {MoveFleetOrder{1, {20, 30}, 7, action}}}, {"Ordinary flight"}};
    const auto orderPath = dir.filePath("v11.sunsorders");
    assert(write_turn_order_file(orderPath, orders, error));
    {
        QFile file(orderPath);
        assert(file.open(QIODevice::ReadWrite));
        auto bytes = file.readAll();
        QByteArray marker;
        QDataStream shape(&marker, QIODevice::WriteOnly);
        shape << quint8{0} << quint64{1094} << quint8{0} << quint32{0};
        const auto offset = bytes.indexOf(marker);
        assert(offset >= 0 && bytes.indexOf(marker, offset + 1) < 0);
        bytes.remove(offset + 10, 5); // WH endpoint and v75 optional-plan presence.
        assert(file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size() && file.seek(4));
        QDataStream header(&file);
        header << quint32{11};
    }
    TurnOrderFileData readOrders;
    assert(read_turn_order_file(orderPath, readOrders, error));
    assert(std::get<MoveFleetOrder>(readOrders.orders.orders.front()).arrivalAction.wormholeEndpoint == 0);
    assert(std::get<MoveFleetOrder>(readOrders.orders.orders.front()).destination.x == 20);
}

void moving_transit_outcomes_have_identical_undelivered_packets()
{
    SaveGameData initial;
    initial.mode = SessionMode::Host;
    initial.campaignId = 21;
    initial.turnToken = 34;
    initial.playerTokens = {{1, 34}};
    initial.pendingOrders = {1, {}};
    initial.state = make_demo_game();
    auto& state = initial.state;
    state.turn = 3;
    state.wormholeRules.spawnChancePerTurn = 0;
    state.wormholeRules.driftPerTurn = 0;
    state.wormholeRules.relocationChance = 0;
    state.wormholeRules.instabilityLossChance = 0;
    state.nextWormholeEndpointId = 21;
    state.wormholes.push_back({{{{19, {300, 0}, WormholeSignature::Strong},
        {20, {-400, 200}, WormholeSignature::Weak}}}, 1, 50, 0.7});
    state.players.front().wormholeKnowledge.push_back({19, {300, 0}, 1, WormholeStability::Variable});
    auto& moving = state.fleets.front();
    moving.position = {236, 0};
    moving.telemetry.position = moving.position;
    moving.destination = Position{300, 0};
    moving.telemetry.destination = moving.destination;
    moving.arrivalAction = FleetArrivalAction{FleetArrivalActionKind::EnterWormhole, 1, FleetCargoKind::Colonists, 19};
    moving.telemetry.arrivalAction = moving.arrivalAction;
    auto inFlight = moving.telemetry;
    inFlight.observedTurn = 2;
    inFlight.position = {250, 0};
    inFlight.fuel = 123;
    moving.telemetryInTransit.push_back({5, inFlight});
    auto other = moving;
    other.id = 2;
    other.name = "Second scout";
    other.position = other.telemetry.position = {0, 0};
    other.destination.reset(); other.telemetry.destination.reset();
    other.arrivalAction.reset(); other.telemetry.arrivalAction.reset();
    other.telemetryInTransit.clear();
    FleetRouteProgram stop;
    stop.clearRoute = true;
    moving.pendingCommands.push_back({state.turn, state.turn + 10, stop});
    moving.pendingCommands.back().programSequence = 1;
    state.sentFleetPrograms[{1, moving.id}] = {1, stop};
    state.fleets.push_back(other);
    state.nextFleetId = 3;
    auto lost = initial, alive = initial;
    lost.state.wormholeRules.minimumLossChance = 1;
    alive.state.wormholeRules.minimumLossChance = 0;
    lost.state = TurnProcessor{}.process(lost.state, {});
    alive.state = TurnProcessor{}.process(alive.state, {});
    assert(lost.state.fleets.size() == 1 && alive.state.fleets.size() == 2);
    assert(lost.state.players.front().history.back().fleets == 2);
    const auto lostPacket = make_player_turn(lost, 1), alivePacket = make_player_turn(alive, 1);
    assert(lostPacket.state.fleets[0].id == 1 && alivePacket.state.fleets[0].id == 1);
    assert(lostPacket.state.fleets[0].position.x == 300 && alivePacket.state.fleets[0].position.x == 300);
    const auto* sent = unconfirmed_fleet_program(lostPacket.state, lostPacket.state.fleets[0]);
    assert(lostPacket.state.fleets[0].pendingCommands.empty() && sent && sent->route.clearRoute);
    assert(lostPacket.state.wormholeTransits.empty() && alivePacket.state.wormholeTransits.empty());
    QTemporaryDir dir;
    QString error;
    const auto aPath = dir.filePath("moving-alive.sunsturn"), bPath = dir.filePath("moving-lost.sunsturn");
    assert(write_save_game_file(aPath, alivePacket, error));
    assert(write_save_game_file(bPath, lostPacket, error));
    QFile a(aPath), b(bPath);
    assert(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
    assert(a.readAll() == b.readAll());
    // Undelivered cargo changes after emergence cannot affect player statistics.
    alive.state.fleets.front().colonists = 9000;
    alive.state.fleets.front().minerals = {10, 20, 30};
    const auto known = empire_turn_statistics(alive.state, 1);
    const auto missing = empire_turn_statistics(lost.state, 1);
    assert(known.population == missing.population && known.fleetMass == missing.fleetMass);
    assert(known.minerals.ironium == missing.minerals.ironium);
    for (int year = 5; year <= 6; ++year) {
        alive.state = TurnProcessor{}.process(alive.state, {});
        lost.state = TurnProcessor{}.process(lost.state, {});
        assert(alive.state.turn == static_cast<std::uint64_t>(year));
        const auto live = make_player_turn(alive, 1), gone = make_player_turn(lost, 1);
        assert(live.state.fleets.front().telemetry.observedTurn == (year == 5 ? 2 : 4));
        assert(gone.state.fleets.front().telemetry.observedTurn == live.state.fleets.front().telemetry.observedTurn);
        assert(live.state.fleets.front().fuel == 123 && gone.state.fleets.front().fuel == 123);
        a.close(); b.close();
        assert(write_save_game_file(aPath, live, error) && write_save_game_file(bPath, gone, error));
        assert(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
        assert(a.readAll() == b.readAll());
        for (const auto& transit : gone.state.wormholeTransits) assert(transit.lastContact.telemetryInTransit.empty());
    }
}

void stars_propulsion_and_access_round_trip()
{
    using namespace suns;
    QTemporaryDir dir;
    QString error;
    SaveGameData save;
    save.campaignId = 21;
    save.turnToken = 34;
    save.mode = SessionMode::Host;
    save.playerTokens = {{1, 34}};
    save.state = pre_equipment_campaign(GalaxyConfig{}, {{"Engines", RacePreset::Terran, true, false, true}});
    save.pendingOrders = {1, {}};
    for (const auto& engine : propulsion_technologies()) {
        const auto hull = engine.component == ShipComponentType::SettlersDelight
            ? ShipHullType::MiniColonyShip : ShipHullType::Scout;
        save.state.shipDesigns.push_back({save.state.nextShipDesignId++, 1, engine.name, hull, {engine.component}});
        save.pendingOrders.orders.emplace_back(CreateShipDesignOrder{engine.name, hull, {engine.component}});
        save.pendingDescriptions << engine.name;
    }
    const auto path = dir.filePath("engines.suns");
    assert(write_pre_terraforming_fixture(path, save, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players.front().race.improvedFuelEfficiency);
    assert(!loaded.state.players.front().race.noRamScoopEngines);
    assert(loaded.state.players.front().race.settlerEngineAccess);
    assert(loaded.state.shipDesigns.size() == save.state.shipDesigns.size());
    for (std::size_t i = 0; i < save.state.shipDesigns.size(); ++i)
        assert(loaded.state.shipDesigns[i].components == save.state.shipDesigns[i].components);
    const auto turn = make_player_turn(save, 1);
    assert(write_pre_terraforming_fixture(path, turn, error) && read_save_game_file(path, loaded, error));
    assert(loaded.state.players.front().race.settlerEngineAccess);
    TurnOrderFileData packet{21, save.state.turn, 34, save.pendingOrders, save.pendingDescriptions};
    const auto orders = dir.filePath("engines.sunsorders");
    assert(write_turn_order_file(orders, packet, error));
    TurnOrderFileData read;
    assert(read_turn_order_file(orders, read, error));
    assert(read.orders.orders.size() == 15);
    for (std::size_t i = 0; i < read.orders.orders.size(); ++i)
        assert(std::get<CreateShipDesignOrder>(read.orders.orders[i]).components
            == std::get<CreateShipDesignOrder>(packet.orders.orders[i]).components);
    // A pre-catalog client must reject new IDs rather than reinterpret them.
    QFile file(orders);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream header(&file);
    header << quint32{12};
    file.close();
    assert(!read_turn_order_file(orders, read, error));

    save.state = make_demo_game();
    save.pendingOrders = {1, {}};
    save.pendingDescriptions.clear();
    assert(write_pre_terraforming_fixture(path, save, error));
    file.setFileName(path);
    assert(file.open(QIODevice::ReadWrite));
    auto bytes = file.readAll();
    QByteArray marker;
    QDataStream shape(&marker, QIODevice::WriteOnly);
    shape << quint32{1} << save.state.wormholeRules.width << save.state.wormholeRules.height;
    const auto offset = bytes.indexOf(marker);
    assert(offset >= 0 && bytes.indexOf(marker, offset + 1) < 0);
    bytes.remove(offset + 112, 14); // v54 has WH state but no propulsion/hull access extension.
    assert(file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size() && file.seek(4));
    QDataStream oldHeader(&file);
    oldHeader << quint32{54};
    file.close();
    assert(read_save_game_file(path, loaded, error));
    assert(!loaded.state.players.front().race.improvedFuelEfficiency);
    assert(!loaded.state.players.front().race.noRamScoopEngines);
    assert(!loaded.state.players.front().race.settlerEngineAccess);
    assert(loaded.state.shipDesigns.front().components.front() == ShipComponentType::FusionDrive);
    assert(ship_design_max_warp(loaded.state.shipDesigns.front()) == 8);
}

void stars_hulls_round_trip_and_previous_format_migration()
{
    QTemporaryDir dir;
    QString error;
    SaveGameData save;
    save.campaignId = 21; save.turnToken = 34;
    save.mode = SessionMode::Host;
    save.state = pre_equipment_campaign({}, {
        {"War", RacePreset::Terran, false, false, false, HullAccess::WarMonger, true, false},
        {"Supply", RacePreset::Terran, false, false, false, HullAccess::InnerStrength, false, true}});
    save.playerTokens = {{1, 34}, {2, 35}};
    save.pendingOrders = {1, {}};
    for (const auto& hull : reference_hulls()) {
        if (hull.type == ShipHullType::ExpeditionBase || hull.type == ShipHullType::SurveyProbe) continue; // This fixture writes the pre-v84 hull catalog.
        ShipDesign design{save.state.nextShipDesignId++, 1, hull.name, hull.type,
            std::vector<ShipComponentType>(hull.requiredEngines, ShipComponentType::QuickJump5)};
        normalize_ship_design_placement(design);
        assert(ship_design_valid(design));
        save.state.shipDesigns.push_back(design);
        save.pendingOrders.orders.emplace_back(CreateShipDesignOrder{design.name, design.hull, design.components, design.placements});
        save.pendingDescriptions << QString::fromStdString(design.name);
    }
    const auto path = dir.filePath("hulls.suns");
    assert(write_pre_terraforming_fixture(path, save, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players[0].race.hullAccess == HullAccess::WarMonger);
    assert(loaded.state.players[0].race.advancedRemoteMining && !loaded.state.players[0].race.basicRemoteMining);
    assert(loaded.state.players[1].race.hullAccess == HullAccess::InnerStrength);
    assert(!loaded.state.players[1].race.advancedRemoteMining && loaded.state.players[1].race.basicRemoteMining);
    assert(loaded.state.shipDesigns.size() == save.state.shipDesigns.size());
    for (std::size_t i = 0; i < save.state.shipDesigns.size(); ++i) {
        assert(loaded.state.shipDesigns[i].hull == save.state.shipDesigns[i].hull);
        assert(loaded.state.shipDesigns[i].placements == save.state.shipDesigns[i].placements);
    }
    assert(write_pre_terraforming_fixture(path, make_player_turn(save, 1), error));
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players.size() == 1 && loaded.state.players[0].race.advancedRemoteMining);
    assert(loaded.state.players[0].race.hullAccess == HullAccess::WarMonger);
    assert(loaded.state.shipDesigns.back().hull == ShipHullType::MetaMorph);
    const auto orders = dir.filePath("hulls.sunsorders");
    TurnOrderFileData packet{21, save.state.turn, 34, save.pendingOrders, save.pendingDescriptions};
    assert(write_turn_order_file(orders, packet, error));
    TurnOrderFileData read;
    assert(read_turn_order_file(orders, read, error));
    assert(read.orders.orders.size() == packet.orders.orders.size());
    for (std::size_t i = 0; i < read.orders.orders.size(); ++i) {
        const auto& before = std::get<CreateShipDesignOrder>(packet.orders.orders[i]);
        const auto& after = std::get<CreateShipDesignOrder>(read.orders.orders[i]);
        assert(after.hull == before.hull && after.placements == before.placements);
    }
    QFile file(orders);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream oldOrderHeader(&file); oldOrderHeader << quint32{13}; file.close();
    assert(!read_turn_order_file(orders, read, error)); // Hull IDs require order v14.
    packet.orders.orders = {CreateShipDesignOrder{"Legacy", ShipHullType::Scout, {ShipComponentType::QuickJump5}}};
    packet.descriptions = {"Legacy"};
    assert(write_turn_order_file(orders, packet, error));
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream compatibleOrderHeader(&file); compatibleOrderHeader << quint32{13}; file.close();
    assert(read_turn_order_file(orders, read, error));
    assert(std::get<CreateShipDesignOrder>(read.orders.orders.front()).hull == ShipHullType::Scout);

    save.state = make_demo_game();
    save.state.players[0].race.improvedFuelEfficiency = true;
    save.pendingOrders = {1, {}}; save.pendingDescriptions.clear();
    save.playerTokens = {{1, 34}};
    assert(write_pre_terraforming_fixture(path, save, error));
    file.setFileName(path);
    assert(file.open(QIODevice::ReadOnly));
    const auto original = file.readAll(); file.close();
    QByteArray marker;
    QDataStream shape(&marker, QIODevice::WriteOnly);
    shape << quint32{1} << save.state.wormholeRules.width << save.state.wormholeRules.height;
    const auto offset = original.indexOf(marker);
    assert(offset >= 0 && original.indexOf(marker, offset + 1) < 0);
    const auto accessOffset = offset + 112 + 4 + 4 + 3;
    const auto writeBytes = [&](const QByteArray& bytes) {
        assert(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        assert(file.write(bytes) == bytes.size()); file.close();
    };
    auto malformed = original;
    malformed[accessOffset] = char(6);
    writeBytes(malformed);
    assert(!read_save_game_file(path, loaded, error));
    malformed = original;
    malformed[accessOffset + 1] = char(1); malformed[accessOffset + 2] = char(1);
    writeBytes(malformed);
    assert(!read_save_game_file(path, loaded, error));
    auto previous = original;
    previous.remove(accessOffset, 3); // v55 retains propulsion access, without hull access.
    QDataStream previousHeader(&previous, QIODevice::ReadWrite);
    assert(previousHeader.device()->seek(4)); previousHeader << quint32{55};
    writeBytes(previous);
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players[0].race.improvedFuelEfficiency);
    assert(loaded.state.players[0].race.hullAccess == HullAccess::Standard);
    assert(!loaded.state.players[0].race.advancedRemoteMining && !loaded.state.players[0].race.basicRemoteMining);
    assert(loaded.state.shipDesigns[0].hull == ShipHullType::Scout);
    assert(ship_design_fuel_capacity(loaded.state.shipDesigns[0]) == ship_design_fuel_capacity(save.state.shipDesigns[0]));
}

void scanners_round_trip_and_version_boundaries()
{
    QTemporaryDir dir;
    QString error;
    SaveGameData save;
    save.campaignId = 21; save.turnToken = 34;
    save.mode = SessionMode::Host;
    save.state = pre_equipment_campaign({}, {{"Scanner", RacePreset::Terran, false, false, false, HullAccess::SuperStealth}});
    save.pendingOrders = {1, {}};
    save.playerTokens = {{1, 34}};
    for (const auto& scanner : scanner_technologies()) {
        if (scanner.component == ShipComponentType::GeologicalScanner) continue; // v57 fixture.
        ShipDesign design{save.state.nextShipDesignId++, 1, scanner.name, ShipHullType::StarsScout,
            {ShipComponentType::QuickJump5, scanner.component}};
        normalize_ship_design_placement(design);
        assert(ship_design_valid(design));
        save.state.shipDesigns.push_back(design);
        save.pendingOrders.orders.emplace_back(CreateShipDesignOrder{design.name, design.hull, design.components, design.placements});
        save.pendingDescriptions << QString::fromStdString(design.name);
    }
    const auto path = dir.filePath("scanners.suns");
    assert(write_pre_terraforming_fixture(path, save, error));
    SaveGameData loaded;
    if (!read_save_game_file(path, loaded, error)) {
        std::cerr << error.toStdString() << std::endl;
        assert(false);
    }
    for (std::size_t i = 0; i < save.state.shipDesigns.size(); ++i) {
        const auto& before = save.state.shipDesigns[i];
        const auto& after = loaded.state.shipDesigns[i];
        assert(after.components == before.components && after.placements == before.placements);
        assert(ship_design_ordinary_sensor_range(after) == ship_design_ordinary_sensor_range(before));
        assert(ship_design_penetrating_sensor_range(after) == ship_design_penetrating_sensor_range(before));
    }
    QFile file(path);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream header(&file); header << quint32{56}; file.close();
    assert(!read_save_game_file(path, loaded, error));
    const auto orders = dir.filePath("scanners.sunsorders");
    TurnOrderFileData packet{21, save.state.turn, 34, save.pendingOrders, save.pendingDescriptions};
    assert(write_turn_order_file(orders, packet, error));
    TurnOrderFileData read;
    assert(read_turn_order_file(orders, read, error));
    assert(read.orders.orders.size() == 16);
    for (std::size_t i = 0; i < read.orders.orders.size(); ++i)
        assert(std::get<CreateShipDesignOrder>(read.orders.orders[i]).components
            == std::get<CreateShipDesignOrder>(packet.orders.orders[i]).components);
    file.setFileName(orders);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream orderHeader(&file); orderHeader << quint32{14}; file.close();
    assert(!read_turn_order_file(orders, read, error));
    save.state = make_demo_game();
    save.pendingOrders = {1, {}}; save.pendingDescriptions.clear();
    assert(write_pre_terraforming_fixture(path, save, error));
    file.setFileName(path);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream compatible(&file); compatible << quint32{56}; file.close();
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.shipDesigns.front().components.back() == ShipComponentType::LongRangeScanner);
    assert(fleet_sensor_range(loaded.state, loaded.state.fleets.front()) == 50);
}

void mining_robots_round_trip_and_version_boundaries()
{
    QTemporaryDir dir;
    QString error;
    SaveGameData save;
    save.campaignId = 21; save.turnToken = 34;
    save.mode = SessionMode::Host;
    save.state = pre_equipment_campaign({}, {{"Miners", RacePreset::Terran, false, false, false,
        HullAccess::Standard, true}});
    save.pendingOrders = {1, {}};
    save.playerTokens = {{1, 34}};
    for (const auto& robot : mining_technologies()) {
        ShipDesign miner{save.state.nextShipDesignId++, 1, robot.name, ShipHullType::MidgetMiner,
            {ShipComponentType::QuickJump5, robot.component}};
        normalize_ship_design_placement(miner);
        assert(ship_design_valid(miner));
        save.state.shipDesigns.push_back(miner);
        save.pendingOrders.orders.emplace_back(CreateShipDesignOrder{miner.name, miner.hull, miner.components, miner.placements});
        save.pendingDescriptions << QString::fromStdString(miner.name);
    }
    const auto path = dir.filePath("robots.suns");
    assert(write_pre_terraforming_fixture(path, save, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    for (std::size_t i = 0; i < save.state.shipDesigns.size(); ++i) {
        const auto& before = save.state.shipDesigns[i];
        const auto& after = loaded.state.shipDesigns[i];
        assert(after.components == before.components && after.placements == before.placements);
        assert(ship_design_remote_mining_rate(after) == ship_design_remote_mining_rate(before));
    }
    assert(loaded.pendingOrders.orders.size() == 6);
    QFile file(path);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream header(&file); header << quint32{57}; file.close();
    assert(!read_save_game_file(path, loaded, error));
    const auto orders = dir.filePath("robots.sunsorders");
    TurnOrderFileData packet{21, save.state.turn, 34, save.pendingOrders, save.pendingDescriptions};
    assert(write_turn_order_file(orders, packet, error));
    TurnOrderFileData read;
    assert(read_turn_order_file(orders, read, error));
    for (std::size_t i = 0; i < read.orders.orders.size(); ++i) {
        const auto& before = std::get<CreateShipDesignOrder>(packet.orders.orders[i]);
        const auto& after = std::get<CreateShipDesignOrder>(read.orders.orders[i]);
        assert(after.components == before.components && after.placements == before.placements);
    }
    assert(read.orders.orders.size() == 6);
    file.setFileName(orders);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream orderHeader(&file); orderHeader << quint32{15}; file.close();
    assert(!read_turn_order_file(orders, read, error));

    // v57 has the same record layout but cannot contain appended robot IDs.
    save.state = make_demo_game();
    ShipDesign old{90, 1, "Old remote miner", ShipHullType::RemoteMiner,
        {ShipComponentType::FusionDrive, ShipComponentType::FusionDrive, ShipComponentType::RemoteMiningModule}};
    normalize_ship_design_placement(old);
    save.state.shipDesigns.push_back(old);
    save.pendingOrders = {1, {CreateShipDesignOrder{old.name, old.hull, old.components, old.placements}}};
    save.pendingDescriptions = {"Old remote miner"};
    assert(write_pre_terraforming_fixture(path, save, error));
    file.setFileName(path);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream compatible(&file); compatible << quint32{57}; file.close();
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.shipDesigns.back().components == old.components);
    assert(ship_design_remote_mining_rate(loaded.state.shipDesigns.back()) == 1.25);
    packet.orders = save.pendingOrders; packet.descriptions = save.pendingDescriptions;
    assert(write_turn_order_file(orders, packet, error));
    file.setFileName(orders);
    assert(file.open(QIODevice::ReadWrite) && file.seek(4));
    QDataStream oldOrderHeader(&file); oldOrderHeader << quint32{15}; file.close();
    assert(read_turn_order_file(orders, read, error));
    assert(std::get<CreateShipDesignOrder>(read.orders.orders.front()).components == old.components);
}

void terraforming_and_automation_round_trip()
{
    QTemporaryDir dir;
    QString error;
    SaveGameData save;
    save.campaignId = 9; save.turnToken = 10;
    save.mode = SessionMode::Host; save.playerTokens = {{1, 10}};
    save.state = generate_campaign({}, {{"Terran", RacePreset::Terran}});
    auto& planet = *std::find_if(save.state.planets.begin(), save.state.planets.end(), [](const auto& p) { return p.owner == 1; });
    planet.naturalEnvironment = PlanetEnvironment{80, 50, 20};
    planet.environment = {77, 50, 20};
    planet.productionQueue = {
        {ProductionKind::Factory, 2, 0, ProductionAutomation::None, 1, true},
        {ProductionKind::Factory, kFactoryCost, 0, ProductionAutomation::Annual, 10},
        {ProductionKind::Terraforming, kTerraformingCost, 0, ProductionAutomation::MaxTerraform, 2},
    };
    ProductionTemplate value{"Development", {planet.productionQueue[1], planet.productionQueue[2]}, true};
    save.state.players.front().productionTemplates = {value};
    save.pendingOrders = {1, {QueueProductionBatchOrder{planet.id, ProductionKind::Mine, 3, ProductionAutomation::Annual},
        SetProductionTemplateOrder{value}, ApplyProductionTemplateOrder{planet.id, value.name}}};
    save.pendingDescriptions = {"Auto mines", "Template", "Apply"};
    const auto path = dir.filePath("terraforming.suns");
    assert(write_save_game_file(path, save, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    const auto& read = *std::find_if(loaded.state.planets.begin(), loaded.state.planets.end(), [&](const auto& p) { return p.id == planet.id; });
    assert(read.environment.temperature == 77 && read.naturalEnvironment->temperature == 80);
    assert(read.productionQueue.front().autoGenerated && read.productionQueue.front().remainingCost == 2);
    assert(read.productionQueue[1].automation == ProductionAutomation::Annual && read.productionQueue[1].quantity == 10);
    assert(read.productionQueue[2].automation == ProductionAutomation::MaxTerraform);
    assert(!loaded.state.players.front().race.legacyBiologyAdaptation);
    assert(loaded.state.players.front().productionTemplates.front().defaultForNewColonies);
    assert(loaded.state.players.front().productionTemplates.front().items.size() == 2);
    const auto ordersPath = dir.filePath("terraforming.sunsorders");
    TurnOrderFileData packet{9, save.state.turn, 10, save.pendingOrders, save.pendingDescriptions};
    assert(write_turn_order_file(ordersPath, packet, error));
    TurnOrderFileData imported;
    assert(read_turn_order_file(ordersPath, imported, error));
    assert(std::get<QueueProductionBatchOrder>(imported.orders.orders[0]).quantity == 3);
    assert(std::get<SetProductionTemplateOrder>(imported.orders.orders[1]).value.items[1].automation == ProductionAutomation::MaxTerraform);
    assert(std::get<ApplyProductionTemplateOrder>(imported.orders.orders[2]).name == value.name);
    assert(write_save_game_file(path, make_player_turn(save, 1), error));
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players.front().productionTemplates.front().name == value.name);
    save.state.players.front().race.legacyBiologyAdaptation = true;
    assert(write_save_game_file(path, save, error));
    assert(read_save_game_file(path, loaded, error) && loaded.state.players.front().race.legacyBiologyAdaptation);
    save.state = pre_equipment_campaign({}, {{"Old campaign", RacePreset::Terran}});
    save.pendingOrders = {1, {}}; save.pendingDescriptions.clear();
    assert(write_pre_terraforming_fixture(path, save, error));
    assert(read_save_game_file(path, loaded, error) && loaded.state.players.front().race.legacyBiologyAdaptation);
    assert(loaded.state.players.front().productionTemplates.empty());
    // The host rejects malformed serialized annual limits instead of loading an unbounded rule.
    packet.orders = {1, {QueueProductionBatchOrder{1, ProductionKind::Factory, 0, ProductionAutomation::Annual}}};
    packet.descriptions = {"Invalid"};
    assert(write_turn_order_file(ordersPath, packet, error));
    assert(!read_turn_order_file(ordersPath, imported, error));
}

} // namespace

void equipment_catalog_round_trip()
{
    QTemporaryDir dir;
    assert(dir.isValid());
    SaveGameData value;
    value.campaignId = 1;
    value.turnToken = 10;
    value.state = generate_campaign({}, {{"Fitting"}});
    value.pendingOrders.player = 1;
    value.state.players.front().technology.levels.fill(26);
    for (const auto& equipment : equipment_technologies()) {
        auto hull = equipment.component == ShipComponentType::SurveyAutopilot
            || equipment.component == ShipComponentType::DecoyTransmitter ? ShipHullType::SurveyProbe
            : (equipment.component == ShipComponentType::ExpeditionDock || equipment.component == ShipComponentType::ExpeditionWorkshop || equipment.component >= ShipComponentType::OrbitalShipyardKit) ? ShipHullType::ExpeditionBase
            : equipment.kind == ShipComponentKind::Bomb ? ShipHullType::B52Bomber
            : equipment.kind == ShipComponentKind::Mining ? ShipHullType::Miner
            : equipment.unarmedTransportOnly ? ShipHullType::SmallFreighter : ShipHullType::Nubian;
        ShipDesign design{value.state.nextShipDesignId++, 1, equipment.name, hull, {}, {}};
        design.components.assign(hull_spec(hull).requiredEngines, ShipComponentType::QuickJump5);
        design.components.push_back(equipment.component);
        normalize_ship_design_placement(design);
        assert(ship_design_valid(design));
        value.state.shipDesigns.push_back(design);
        value.pendingOrders.orders.push_back(CreateShipDesignOrder{design.name, hull, design.components, design.placements});
        value.pendingDescriptions.push_back(QString::fromStdString(design.name));
    }
    const ShipDesign mixed{value.state.nextShipDesignId++, 1, "Mixed frigate", ShipHullType::Frigate,
        {ShipComponentType::QuickJump5, ShipComponentType::StarsFuelTank, ShipComponentType::Laser, ShipComponentType::StarsCargoPod},
        {{100, ShipComponentType::QuickJump5}, {204, ShipComponentType::StarsFuelTank},
         {202, ShipComponentType::Laser}, {203, ShipComponentType::StarsCargoPod}}};
    value.state.shipDesigns.push_back(mixed);
    value.pendingOrders.orders.push_back(CreateShipDesignOrder{"Mixed frigate II", mixed.hull, mixed.components, mixed.placements});
    value.pendingDescriptions.push_back("Save mixed frigate");
    QString error;
    const auto path = dir.filePath("equipment.suns");
    assert(write_save_game_file(path, value, error));
    SaveGameData read;
    assert(read_save_game_file(path, read, error));
    assert(read.state.shipDesigns.size() == value.state.shipDesigns.size());
    for (std::size_t index = 2; index < read.state.shipDesigns.size(); ++index) {
        assert(read.state.shipDesigns[index].components == value.state.shipDesigns[index].components);
        assert(read.state.shipDesigns[index].placements == value.state.shipDesigns[index].placements);
        assert(ship_design_mass(read.state.shipDesigns[index]) == ship_design_mass(value.state.shipDesigns[index]));
    }
    const auto packetPath = dir.filePath("equipment.sunsorders");
    TurnOrderFileData packet{1, value.state.turn, 10, value.pendingOrders, value.pendingDescriptions};
    assert(write_turn_order_file(packetPath, packet, error));
    TurnOrderFileData imported;
    assert(read_turn_order_file(packetPath, imported, error));
    assert(imported.orders.orders.size() == value.pendingOrders.orders.size());
    const auto& mixedOrder = std::get<CreateShipDesignOrder>(imported.orders.orders.back());
    assert(mixedOrder.components == mixed.components && mixedOrder.placements == mixed.placements);
    auto host = value;
    host.mode = SessionMode::Host;
    host.playerTokens = {{1, 10}};
    const auto exportPath = dir.filePath("equipment-player.suns");
    assert(write_save_game_file(exportPath, make_player_turn(host, 1), error));
    SaveGameData exported;
    assert(read_save_game_file(exportPath, exported, error));
    assert(exported.mode == SessionMode::PlayerTurn && exported.state.shipDesigns.size() == value.state.shipDesigns.size());
    assert(exported.state.shipDesigns.back().placements == mixed.placements);
    const auto next = TurnProcessor{}.process(host.state, {{1, {mixedOrder}}});
    const auto* built = find_ship_design(next, host.state.nextShipDesignId);
    assert(built && built->name == mixedOrder.name && built->placements == mixed.placements);
    // v59 has the same record shape but rejects v60 equipment IDs.
    QFile file(path);
    assert(file.open(QIODevice::ReadWrite));
    QDataStream header(&file); assert(file.seek(4)); header << quint32{59}; file.close();
    assert(!read_save_game_file(path, read, error));
    QFile packetFile(packetPath);
    assert(packetFile.open(QIODevice::ReadWrite));
    QDataStream packetHeader(&packetFile); assert(packetFile.seek(4)); packetHeader << quint32{17}; packetFile.close();
    assert(!read_turn_order_file(packetPath, imported, error));
    // A genuine v59 snapshot and v17 orders with old IDs remain readable.
    value.state = make_demo_game(); value.pendingOrders = {1, {}}; value.pendingDescriptions.clear();
    assert(write_pre_combat_fixture(path, value, error));
    assert(file.open(QIODevice::ReadWrite));
    QDataStream oldHeader(&file); assert(file.seek(4)); oldHeader << quint32{59}; file.close();
    assert(read_save_game_file(path, read, error));
    assert(ship_design_mass(read.state.shipDesigns[1]) == 85);
    packet.orders = {1, {CreateShipDesignOrder{"Legacy", ShipHullType::Scout,
        {ShipComponentType::FusionDrive, ShipComponentType::FuelTank}, {}}}};
    packet.descriptions = {"Legacy"};
    assert(write_turn_order_file(packetPath, packet, error));
    assert(packetFile.open(QIODevice::ReadWrite));
    QDataStream oldPacketHeader(&packetFile); assert(packetFile.seek(4)); oldPacketHeader << quint32{17}; packetFile.close();
    assert(read_turn_order_file(packetPath, imported, error));
}

void space_battle_round_trip()
{
    using C = ShipComponentType;
    QTemporaryDir dir;
    assert(dir.isValid());
    SaveGameData save;
    save.campaignId = 10; save.turnToken = 12; save.mode = SessionMode::Host;
    save.state = generate_campaign({}, {{"One"}, {"Two"}});
    save.playerTokens = {{1, 12}, {2, 13}};
    save.pendingOrders = {1, {}};
    save.state.wormholes.clear(); save.state.wormholeRules.spawnChancePerTurn = 0;
    save.state.shipDesigns.push_back({10, 1, "Winner", ShipHullType::Destroyer, {C::QuickJump5, C::AntiMatterPulverizer}});
    save.state.shipDesigns.push_back({20, 2, "Victim", ShipHullType::Destroyer, {C::QuickJump5}});
    save.state.nextShipDesignId = 21;
    save.state.fleets.clear();
    for (PlayerId p : {1, 2}) {
        Fleet fleet;
        fleet.id = p; fleet.owner = p; fleet.design = p * 10; fleet.name = "Fleet " + std::to_string(p);
        fleet.position = {1000, 1000}; fleet.ships = {{p * 10, 1}};
        fleet.telemetry.observedTurn = save.state.turn; fleet.telemetry.position = fleet.position;
        fleet.telemetry.ships = fleet.ships; fleet.telemetry.fuel = fleet.fuel;
        save.state.fleets.push_back(fleet);
    }
    save.state.nextFleetId = 3;
    const auto result = TurnProcessor{}.process_with_events(save.state, {});
    save.state = result.state; save.strategicMessages = result.events;
    assert(save.state.pendingFleetLossContacts.size() == 1);
    const auto path = dir.filePath("remote-battle.suns");
    QString error;
    assert(write_save_game_file(path, save, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.pendingFleetLossContacts.size() == 1);
    assert(loaded.state.pendingFleetLossContacts.front().lastContact.id == 2);
    const auto& reports = loaded.state.players.back().pendingPlayerReports;
    const auto pending = std::find_if(reports.begin(), reports.end(), [](const auto& r) { return r.battle.has_value(); });
    assert(pending != reports.end() && pending->battle->units[1].survivingShips == 0);
    assert(pending->battle->shots.front().shipsDestroyed == 1);
    const auto packet = make_player_turn(loaded, 2);
    assert(packet.state.pendingFleetLossContacts.empty() && packet.state.players.front().pendingPlayerReports.empty());
    assert(packet.state.fleets.front().id == 2);
    assert(packet.state.players.front().history.back().battleStatisticsRecorded);
    assert(packet.state.players.front().history.back().battles.reports == 0);
    auto resolved = loaded.state;
    std::vector<GameEvent> battleReports;
    for (int i = 0; i < 20 && battleReports.empty(); ++i) {
        auto next = TurnProcessor{}.process_with_events(resolved, {});
        for (const auto& e : next.events) if (e.kind == GameEventKind::SpaceBattle) battleReports.push_back(e);
        resolved = std::move(next.state);
    }
    assert(!battleReports.empty());
    save.state = resolved; save.strategicMessages = battleReports;
    assert(write_save_game_file(path, save, error) && read_save_game_file(path, loaded, error));
    assert(loaded.strategicMessages.front().battle->shots.front().armorDamage > 0);
    const auto& stats = loaded.state.players.back().history.back();
    assert(stats.battleStatisticsRecorded && stats.battles.reports == 1
        && stats.battles.ownShipsLost == 1 && stats.battles.opposingShipsLost == 0);
    auto playerPacket = make_player_turn(loaded, 2);
    playerPacket.strategicMessages.clear(); // The ledger is not needed to read saved totals.
    assert(write_save_game_file(path, playerPacket, error));
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players.size() == 1 && loaded.state.players.front().id == 2);
    assert(loaded.state.players.front().history.back().battles.ownShipsLost == 1);
    assert(loaded.strategicMessages.empty());
    loaded.state.players.front().history.back().battleStatisticsRecorded = false;
    assert(write_save_game_file(path, loaded, error));
    assert(!read_save_game_file(path, playerPacket, error)); // Unrecorded nonzero totals are corrupt.
    // A genuine v60 state keeps Stars! equipment, with no battle extension.
    save.state = make_demo_game(); save.strategicMessages.clear();
    save.playerTokens = {{1, 12}};
    save.state.shipDesigns.push_back({10, 1, "Old fitted gun", ShipHullType::Destroyer, {C::QuickJump5, C::Laser}});
    save.state.nextShipDesignId = 11;
    assert(write_pre_combat_fixture(path, save, error));
    const bool readLegacy = read_save_game_file(path, loaded, error);
    if (!readLegacy) std::cerr << error.toStdString() << '\n';
    assert(readLegacy);
    assert(loaded.state.pendingFleetLossContacts.empty());
    assert(loaded.state.shipDesigns.back().components.back() == C::Laser);
}

void operational_losses_round_trip_and_player_isolation()
{
    QTemporaryDir dir; assert(dir.isValid());
    SaveGameData save; save.campaignId = 10; save.turnToken = 12; save.mode = SessionMode::Host;
    save.state = generate_campaign({}, {{"One"}, {"Two"}});
    save.playerTokens = {{1,12},{2,13}}; save.pendingOrders = {1,{}};
    save.state.wormholes.clear(); save.state.wormholeRules.spawnChancePerTurn = 0;
    const auto planet = save.state.planets.front().id;
    const auto fleet = save.state.fleets.front().id;
    for (const auto kind : {OperationalLossKind::Ground, OperationalLossKind::Bombardment, OperationalLossKind::Mines}) {
        PendingPlayerReport packet;
        packet.kind = kind == OperationalLossKind::Ground ? PlayerReportKind::GroundInvasionLost
            : kind == OperationalLossKind::Bombardment ? PlayerReportKind::Bombardment : PlayerReportKind::MineStrike;
        packet.planet = planet; packet.fleet = fleet;
        packet.observedTurn = 1; packet.deliveryTurn = 2;
        packet.losses = OperationalLossReport{kind,5'000'000'001ULL,
            kind == OperationalLossKind::Mines ? 0ULL : 17ULL,
            kind == OperationalLossKind::Bombardment ? 3ULL : 0ULL,0,
            kind == OperationalLossKind::Mines ? 2ULL : 0ULL};
        save.state.players[0].pendingPlayerReports.push_back(packet);
    }
    auto future = save.state.players[0].pendingPlayerReports.front(); future.deliveryTurn = 20;
    save.state.players[0].pendingPlayerReports.push_back(future);
    const auto path = dir.filePath("operational.suns"); QString error; SaveGameData loaded;
    assert(write_save_game_file(path, save, error) && read_save_game_file(path, loaded, error));
    assert(loaded.state.players[0].pendingPlayerReports.size() == 4);
    assert(loaded.state.players[0].pendingPlayerReports[0].losses->ownColonistsLost == 5'000'000'001ULL);
    const auto result = TurnProcessor{}.process_with_events(loaded.state,{});
    save.state = result.state; save.strategicMessages = result.events;
    assert(write_save_game_file(path, save, error));
    const bool read = read_save_game_file(path, loaded, error);
    if (!read) std::cerr << error.toStdString() << '\n';
    assert(read);
    for (std::size_t i = 0; i < kOperationalLossKindCount; ++i) {
        const auto& value = loaded.state.players[0].history.back().operationalLosses[i];
        assert(value.recorded && value.reports == 1 && value.ownColonistsLost == 5'000'000'001ULL);
        assert(loaded.state.players[1].history.back().operationalLosses[i].reports == 0);
    }
    assert(std::count_if(loaded.strategicMessages.begin(),loaded.strategicMessages.end(),
        [](const auto& e) { return e.losses && e.losses->ownColonistsLost == 5'000'000'001ULL; }) == 3);
    auto player = make_player_turn(loaded,1); player.strategicMessages.clear();
    assert(player.state.players.size() == 1 && player.state.players.front().pendingPlayerReports.empty());
    assert(write_save_game_file(path, player, error) && read_save_game_file(path, loaded, error));
    assert(loaded.state.players.front().history.back().operationalLosses[2].ownShipsLost == 2);
    loaded.state.players.front().history.back().operationalLosses[2].recorded = false;
    assert(write_save_game_file(path, loaded, error) && !read_save_game_file(path, player, error));
    // Reject casualty payloads attached to an unrelated report kind.
    save.state.players[0].pendingPlayerReports.back().losses->kind = OperationalLossKind::Mines;
    assert(write_save_game_file(path, save, error) && !read_save_game_file(path, loaded, error));
}

void stations_defenses_and_orders_round_trip()
{
    QTemporaryDir dir; assert(dir.isValid()); QString error;
    SaveGameData save; save.campaignId=22; save.turnToken=23; save.mode=SessionMode::Host;
    save.state=generate_campaign({}, {{"One"},{"Two"}}); save.playerTokens={{1,23},{2,24}};
    save.pendingOrders.player=1;
    auto& station=save.state.orbitalStations.front(); station.hull=OrbitalStationHullType::Starbase;
    station.components={ShipComponentType::Laser,ShipComponentType::MoleSkinShield,ShipComponentType::BattleComputer};
    station.damagePercent=42.5;
    auto& planet=save.state.planets.front(); planet.defenses=87;
    StationConstruction work{{OrbitalStationHullType::Fortress,{ShipComponentType::MegaDisruptor},false,true},station.id};
    ProductionItem item{ProductionKind::OrbitalStation,100}; item.station=work; planet.productionQueue={item};
    save.state.pendingStationContacts.push_back({station,save.state.turn,save.state.turn+1});
    save.pendingOrders.orders={QueueStationOrder{planet.id,work},QueueProductionBatchOrder{planet.id,ProductionKind::ColonyDefense,10,ProductionAutomation::Annual}};
    save.pendingDescriptions={"Refit","Defenses"};
    const auto path=dir.filePath("station.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.orbitalStations.front().components==station.components);
    assert(loaded.state.orbitalStations.front().damagePercent==42.5);
    assert(loaded.state.planets.front().defenses==87);
    assert(loaded.state.planets.front().productionQueue.front().station->refitStation==station.id);
    assert(loaded.state.pendingStationContacts.front().lastContact.components==station.components);
    const auto packetPath=dir.filePath("station.sunsorders");
    TurnOrderFileData packet{22,save.state.turn,23,save.pendingOrders,save.pendingDescriptions}, imported;
    assert(write_turn_order_file(packetPath,packet,error) && read_turn_order_file(packetPath,imported,error));
    const auto& read=std::get<QueueStationOrder>(imported.orders.orders.front()).construction;
    assert(read.refitStation==station.id && read.loadout.components==work.loadout.components && !read.loadout.shipyard);
    assert(std::get<QueueProductionBatchOrder>(imported.orders.orders[1]).kind==ProductionKind::ColonyDefense);
    const auto player=make_player_turn(save,1);
    assert(player.state.pendingStationContacts.empty());
    assert(write_save_game_file(path,player,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.orbitalStations.size()==1 && loaded.state.planets.front().defenses==87);
    // A destroyed station and its actual battle packet survive host save/load;
    // the player export retains only the last confirmed station until delivery.
    auto combatSave=save; combatSave.state=make_demo_game();
    combatSave.state.players.push_back({2,"Attacker"}); combatSave.state.fleets.clear();
    combatSave.state.wormholeRules.spawnChancePerTurn=0;
    const auto designId=combatSave.state.nextShipDesignId++;
    combatSave.state.shipDesigns.push_back({designId,2,"Attack",ShipHullType::Destroyer,
        {ShipComponentType::FuelMizer,ShipComponentType::AntiMatterPulverizer,ShipComponentType::Jammer50}});
    Fleet attacker; attacker.id=combatSave.state.nextFleetId++; attacker.owner=2; attacker.design=designId;
    attacker.ships={{designId,100}}; attacker.position=combatSave.state.stars.front().position;
    attacker.telemetry.position=attacker.position; attacker.telemetry.ships=attacker.ships;
    attacker.telemetry.observedTurn=combatSave.state.turn;
    combatSave.state.fleets.push_back(attacker); combatSave.pendingOrders={1,{}}; combatSave.pendingDescriptions.clear();
    auto result=TurnProcessor{}.process_with_events(combatSave.state,{});
    combatSave.state=result.state; combatSave.strategicMessages=result.events;
    assert(combatSave.state.orbitalStations.empty() && combatSave.state.pendingStationContacts.size()==1);
    assert(write_save_game_file(path,combatSave,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.pendingStationContacts.front().lastContact.id==1);
    assert(make_player_turn(loaded,1).state.orbitalStations.size()==1);
    loaded.state.fleets.clear(); result=TurnProcessor{}.process_with_events(loaded.state,{});
    combatSave.state=result.state; combatSave.strategicMessages=result.events;
    assert(write_save_game_file(path,combatSave,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.players.front().history.back().battles.ownStationsLost==1);
    const auto battle=std::find_if(loaded.strategicMessages.begin(),loaded.strategicMessages.end(),[](const auto& e){return e.kind==GameEventKind::SpaceBattle && e.recipient==1;});
    assert(battle!=loaded.strategicMessages.end() && battle->battle);
    assert(std::any_of(battle->battle->units.begin(),battle->battle->units.end(),[](const auto& u){return u.station==1;}));
    save.state.planets.front().defenses=101;
    assert(write_save_game_file(path,save,error) && !read_save_game_file(path,loaded,error));
    save.state.planets.front().defenses=87;
    save.state.orbitalStations.front().components={ShipComponentType::FuelMizer};
    assert(write_save_game_file(path,save,error) && !read_save_game_file(path,loaded,error));
    std::get<QueueStationOrder>(packet.orders.orders[0]).construction.loadout.components=std::vector<ShipComponentType>(13,ShipComponentType::Laser);
    assert(write_turn_order_file(packetPath,packet,error) && !read_turn_order_file(packetPath,imported,error));
}

void reconnaissance_and_programs_round_trip()
{
    QTemporaryDir dir; assert(dir.isValid()); QString error;
    SaveGameData save; save.campaignId=32; save.turnToken=33; save.mode=SessionMode::Host;
    save.playerTokens={{1,33},{2,34}}; save.pendingOrders={1,{}}; save.state=make_demo_game();
    auto& s=save.state; s.wormholeRules.spawnChancePerTurn=0; s.players.push_back({2,"Hidden opponent"});
    s.players[0].technology.levels[std::size_t(ResearchField::Electronics)]=3;
    s.shipDesigns[0].components={ShipComponentType::FuelMizer,ShipComponentType::RhinoScanner}; s.shipDesigns[0].placements.clear();
    s.fleets[0].position={420,0}; s.fleets[0].telemetry.position={420,0};
    s.shipDesigns.push_back({10,2,"Secret fit",ShipHullType::SmallFreighter,{ShipComponentType::FuelMizer}}); s.nextShipDesignId=11;
    Fleet enemy; enemy.id=22; enemy.owner=2; enemy.design=10; enemy.ships={{10,3}}; enemy.position={430,0}; s.fleets.push_back(enemy); s.nextFleetId=23;
    auto result=TurnProcessor{}.process_with_events(s,{}); save.state=result.state; save.strategicMessages=result.events;
    assert(save.state.players[0].pendingEnemyContacts.size()==1);
    auto& own=save.state.fleets.front();
    const ElectronicsProgram program{EmissionMode::RadioSilence,11,false,2,4,true,true,true};
    own.electronics=program; own.telemetry.electronics=program;
    own.pendingCommands.push_back({2,4,{},{},program});
    save.pendingOrders.orders = {SetFleetElectronicsOrder{own.id,program},
        MoveFleetOrder{own.id, {425, 0}, 5, {FleetArrivalActionKind::ScanOnce}, {{{390, 0}, 5, {}}}}};
    save.pendingDescriptions = {"Burst program", "Scan and withdraw"};
    const auto path=dir.filePath("reconnaissance.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error));
    const auto good=read_save_game_file(path,loaded,error); if(!good) std::cerr<<error.toStdString()<<'\n'; assert(good);
    assert(loaded.state.players[0].pendingEnemyContacts.front().shipCount==3);
    assert(loaded.state.players[0].observedEnemyFleets.front().observation.quality==ContactQuality::Identified);
    assert(loaded.state.fleets.front().electronics.burstInterval==2 && loaded.state.fleets.front().electronics.wakeOnArrival);
    assert(loaded.state.fleets.front().electronics.wakeOnContactOrCombat);
    assert(loaded.state.fleets.front().telemetry.electronics.firstBurstTurn==4);
    assert(loaded.state.fleets.front().pendingCommands.back().electronics->activeBurst);
    TurnOrderFileData packet{32,save.state.turn,33,save.pendingOrders,save.pendingDescriptions}, imported;
    const auto orders=dir.filePath("reconnaissance.sunsorders");
    assert(write_turn_order_file(orders,packet,error) && read_turn_order_file(orders,imported,error));
    const auto& receivedProgram = std::get<SetFleetElectronicsOrder>(imported.orders.orders.front()).program;
    assert(receivedProgram.firstBurstTurn == 4 && receivedProgram.wakeOnContactOrCombat);
    const auto& receivedRoute = std::get<MoveFleetOrder>(imported.orders.orders.back());
    assert(receivedRoute.arrivalAction.kind == FleetArrivalActionKind::ScanOnce && receivedRoute.queuedWaypoints.size() == 1);
    const auto due=loaded.state.players[0].pendingEnemyContacts.front().deliveryTurn;
    loaded.state.fleets.clear(); loaded.pendingOrders={1,{}}; loaded.pendingDescriptions.clear();
    while(loaded.state.turn<due) {
        result=TurnProcessor{}.process_with_events(loaded.state,{}); loaded.state=result.state; loaded.strategicMessages=result.events;
    }
    assert(loaded.state.players[0].enemyContacts.front().shipCount==3);
    const auto evidence=std::find_if(loaded.strategicMessages.begin(),loaded.strategicMessages.end(),[](const auto& e){return e.contact.has_value();});
    assert(evidence!=loaded.strategicMessages.end() && evidence->contact->lastSeenTurn==2);
    loaded.selectedFleet = enemy.id;
    assert(write_save_game_file(path,loaded,error) && read_save_game_file(path,save,error));
    assert(save.selectedFleet == enemy.id);
    assert(std::any_of(save.strategicMessages.begin(),save.strategicMessages.end(),[](const auto& e){return e.contact && e.contact->shipCount==3;}));
    auto player=make_player_turn(save,1);
    assert(player.state.players[0].pendingEnemyContacts.empty() && player.state.players[0].observedSensorStatus.empty());
    assert(write_save_game_file(path,player,error));
    const auto playerRead=read_save_game_file(path,loaded,error); if(!playerRead) std::cerr<<error.toStdString()<<'\n'; assert(playerRead);
    assert(loaded.state.players[0].enemyContacts.front().shipCount==3 && loaded.state.fleets.front().design==0);
    player.state.players[0].enemyContacts.front().massMinimum=player.state.players[0].enemyContacts.front().massMaximum+1;
    assert(write_save_game_file(path,player,error) && !read_save_game_file(path,loaded,error));
    std::get<SetFleetElectronicsOrder>(packet.orders.orders.front()).program.burstInterval=101;
    assert(write_turn_order_file(orders,packet,error) && !read_turn_order_file(orders,imported,error));
}

void area_jammer_round_trips_in_host_and_player_turns()
{
    QTemporaryDir dir;
    assert(dir.isValid());
    QString error;
    SaveGameData host;
    host.mode = SessionMode::Host;
    host.campaignId = 138;
    host.turnToken = 139;
    host.playerTokens = {{1, 139}, {2, 140}};
    host.pendingOrders = {1, {}};
    host.state = make_demo_game();
    auto& state = host.state;
    state.wormholeRules.spawnChancePerTurn = 0;
    state.players.push_back({2, "Opposition"});
    state.players.back().technology.levels.fill(20);
    const auto designId = state.nextShipDesignId++;
    const std::vector components{ShipComponentType::QuickJump5, ShipComponentType::AreaJammer};
    state.shipDesigns.push_back({designId, 2, "Interference ship", ShipHullType::Destroyer, components});
    const Position observerPosition{130, 0};
    state.fleets.front().position = observerPosition;
    state.fleets.front().telemetry.position = observerPosition;
    Fleet jammer;
    jammer.id = state.nextFleetId++;
    jammer.owner = 2;
    jammer.design = designId;
    jammer.position = {210, 0};
    jammer.telemetry = confirmed_fleet_telemetry(state, jammer);
    state.fleets.push_back(jammer);

    const TurnProcessor processor;
    host.state = processor.process(host.state, {});
    const auto hasJam = [](const auto& statuses) {
        return std::any_of(statuses.begin(), statuses.end(), [](const auto& status) {
            return status.fleet == 1 && status.fastLinkJammed && status.interferencePercent == 40;
        });
    };
    assert(hasJam(host.state.players.front().pendingSensorStatus));
    auto firstPacket = make_player_turn(host, 1);
    assert(!hasJam(firstPacket.state.players.front().sensorStatus));
    assert(firstPacket.state.players.front().pendingSensorStatus.empty());

    const auto hostPath = dir.filePath("area-jammer.suns");
    SaveGameData loaded;
    assert(write_save_game_file(hostPath, host, error));
    const auto readHost = read_save_game_file(hostPath, loaded, error);
    if (!readHost) std::cerr << error.toStdString() << '\n';
    assert(readHost);
    assert(find_ship_design(loaded.state, designId)->components == components);
    assert(hasJam(loaded.state.players.front().pendingSensorStatus));
    assert(hasJam(loaded.state.players.front().observedSensorStatus));

    auto result = processor.process_with_events(loaded.state, {});
    host.state = std::move(result.state);
    host.strategicMessages = std::move(result.events);
    assert(hasJam(host.state.players.front().sensorStatus));
    const auto playerPath = dir.filePath("area-jammer.sunsturn");
    assert(write_save_game_file(playerPath, make_player_turn(host, 1), error));
    assert(read_save_game_file(playerPath, loaded, error));
    assert(hasJam(loaded.state.players.front().sensorStatus));
    assert(loaded.state.players.front().observedSensorStatus.empty());
    assert(loaded.state.players.front().pendingSensorStatus.empty());
    assert(!find_ship_design(loaded.state, designId));
    assert(std::any_of(loaded.strategicMessages.begin(), loaded.strategicMessages.end(), [](const auto& event) {
        return event.kind == GameEventKind::SensorInterferenceChanged && event.sensorStatus
            && event.sensorStatus->fastLinkJammed && event.turn > event.sensorStatus->observedTurn;
    }));
    assert(communication_route(loaded.state, 1, observerPosition).channel == SignalChannel::Slow);
    assert(communication_route(loaded.state, 1, {131, 0}).channel == SignalChannel::Fast);
}

void stargate_orders_round_trip()
{
    QTemporaryDir dir;
    assert(dir.isValid());
    QString error;
    SaveGameData save;
    save.campaignId = 981;
    save.turnToken = 982;
    save.mode = SessionMode::Host;
    save.state = make_demo_game();
    save.playerTokens = {{1, 982}};
    save.pendingOrders = {1, {GateFleetOrder{1, 1, 2}}};
    save.pendingDescriptions = {"Transit Jump Gate to Centauri II"};
    const auto path = dir.filePath("gates.suns");
    SaveGameData loaded;
    assert(write_save_game_file(path, save, error));
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.pendingOrders.orders.size() == 1);
    const auto gate = std::get<GateFleetOrder>(loaded.pendingOrders.orders.front());
    assert(gate.fleet == 1 && gate.source == 1 && gate.destination == 2);
    TurnOrderFileData packet{save.campaignId, save.state.turn, save.turnToken,
        save.pendingOrders, save.pendingDescriptions};
    const auto ordersPath = dir.filePath("gates.sunsorders");
    TurnOrderFileData imported;
    assert(write_turn_order_file(ordersPath, packet, error));
    assert(read_turn_order_file(ordersPath, imported, error));
    assert(std::get<GateFleetOrder>(imported.orders.orders.front()).destination == 2);
    packet.orders.orders.front() = GateFleetOrder{1, 1, 1};
    assert(write_turn_order_file(ordersPath, packet, error));
    assert(!read_turn_order_file(ordersPath, imported, error));
}

void specialist_gate_fits_and_manifests_round_trip()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId = 981; save.turnToken = 982; save.mode = SessionMode::Host;
    save.state = make_demo_game(); save.state.turn = 2; save.playerTokens = {{1, 982}};
    save.state.players[0].race.primaryTrait = PrimaryRaceTrait::StargateSpecialist;
    save.state.players[0].technology.levels.fill(26);
    save.state.orbitalStations[0].hull = OrbitalStationHullType::Fortress;
    save.state.orbitalStations[0].components = {ShipComponentType::InfinityStargate};
    set_survey_level(save.state,1,save.state.planets[0].star,SurveyLevel::DeepSurvey,save.state.turn);
    const StationConstruction work{{OrbitalStationHullType::Starbase,
        {ShipComponentType::NetworkStargate}, true, true}, 1};
    save.pendingOrders = {1, {QueueStationOrder{1, work}, GateFleetOrder{1, 1, 2}}};
    save.pendingDescriptions = {"Refit network gate", "Transit"};
    PendingPlayerReport report; report.kind = PlayerReportKind::StargateTransit;
    report.observedTurn = 1; report.deliveryTurn = 4; report.fleet = 1; report.planet = 1;
    report.position = {700, 0}; report.deliveredMinerals = {2, 3, 4}; report.deliveredColonists = 1000;
    save.state.players[0].pendingPlayerReports.push_back(report);
    GameEvent event; event.id = 123; event.turn = 1; event.observedTurn = 1; event.recipient = 1;
    event.kind = GameEventKind::StargateTransit; event.fleet = 1; event.position = report.position;
    event.deliveredMinerals = report.deliveredMinerals; event.deliveredColonists = report.deliveredColonists;
    save.strategicMessages = {event};
    const auto path = dir.filePath("specialist.suns"); SaveGameData loaded;
    assert(write_save_game_file(path, save, error) && read_save_game_file(path, loaded, error));
    assert(loaded.state.players[0].race.primaryTrait == PrimaryRaceTrait::StargateSpecialist);
    assert(station_stargate(loaded.state.orbitalStations[0])->component == ShipComponentType::InfinityStargate);
    assert(loaded.state.players[0].pendingPlayerReports.back().deliveredColonists == 1000);
    assert(loaded.strategicMessages[0].kind == GameEventKind::StargateTransit
        && loaded.strategicMessages[0].deliveredMinerals.germanium == 4);
    const auto player = make_player_turn(save, 1);
    assert(player.state.players[0].pendingPlayerReports.empty());
    assert(write_save_game_file(path, player, error) && read_save_game_file(path, loaded, error));
    assert(station_stargate(loaded.state.orbitalStations[0])->component == ShipComponentType::InfinityStargate);
    const auto orders = dir.filePath("specialist.sunsorders");
    TurnOrderFileData packet{save.campaignId, save.state.turn, save.turnToken, save.pendingOrders, save.pendingDescriptions}, imported;
    assert(write_turn_order_file(orders, packet, error) && read_turn_order_file(orders, imported, error));
    assert(std::get<QueueStationOrder>(imported.orders.orders[0]).construction.loadout.components[0] == ShipComponentType::NetworkStargate);
    QFile file(orders); assert(file.open(QIODevice::ReadWrite)); auto bytes = file.readAll();
    QDataStream patch(&bytes, QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch << quint32{27};
    assert(file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size()); file.close();
    assert(!read_turn_order_file(orders, imported, error));
    auto invalid = save;
    invalid.state.orbitalStations[0].components.push_back(ShipComponentType::JumpGate);
    assert(write_save_game_file(path, invalid, error) && !read_save_game_file(path, loaded, error));
    invalid = save; invalid.state.orbitalStations[0].hull = OrbitalStationHullType::Starbase;
    assert(write_save_game_file(path, invalid, error) && !read_save_game_file(path, loaded, error));
}

void v80_generalist_campaigns_keep_finite_gates()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId = 881; save.turnToken = 882; save.pendingOrders = {1, {}};
    save.state = make_demo_game(); save.state.orbitalStations[0].hull = OrbitalStationHullType::Starbase;
    save.state.orbitalStations[0].components = {ShipComponentType::JumpGate};
    const auto path = dir.filePath("v80.suns"); assert(write_save_game_file(path, save, error));
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); auto bytes = file.readAll();
    strip_outpost_tail(bytes);
    // v81 retained the v80 layout; v82 adds a bounded deployment tail.
    QDataStream patch(&bytes, QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch << quint32{80};
    assert(file.resize(0) && file.seek(0) && file.write(bytes) == bytes.size()); file.close();
    SaveGameData loaded; assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.players[0].race.primaryTrait == PrimaryRaceTrait::Generalist);
    const auto* gate = station_stargate(loaded.state.orbitalStations[0]);
    assert(gate && gate->rangeLy == 160 && gate->maximumMassKt == 450);
    assert(write_save_game_file(path, loaded, error) && read_save_game_file(path, save, error));
    assert(save.state.players[0].race.primaryTrait == PrimaryRaceTrait::Generalist);
}

void planetary_radars_round_trip_and_keep_queued_bootstrap()
{
    QTemporaryDir directory;
    assert(directory.isValid());
    QString error;
    SaveGameData original;
    original.galaxyConfig = GalaxyConfig{};
    original.state = make_demo_game();
    original.campaignId = 91;
    original.turnToken = 92;
    original.pendingOrders = {1, {}};
    original.state.planets[0].radar = PlanetaryRadarLevel::Full;
    original.state.planets[0].homeworld = true;
    original.state.planets[1].owner = 1;
    original.state.planets[1].population = 100;
    original.state.planets[1].radar = PlanetaryRadarLevel::None;
    original.state.planets[1].productionQueue = {
        {ProductionKind::LocalRadar, production_cost(ProductionKind::LocalRadar)},
        {ProductionKind::PlanetaryRadar, production_cost(ProductionKind::PlanetaryRadar)},
    };
    const auto path = directory.filePath("radar.suns");
    assert(write_save_game_file(path, original, error));
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.planets[0].radar == PlanetaryRadarLevel::Full);
    assert(loaded.state.planets[0].homeworld);
    assert(loaded.state.planets[1].radar == PlanetaryRadarLevel::None);
    assert(!loaded.state.planets[1].homeworld);
    assert(loaded.state.planets[1].productionQueue.size() == 2);
    assert(loaded.state.planets[1].productionQueue.front().kind == ProductionKind::LocalRadar);
    assert(loaded.state.planets[1].productionQueue.back().kind == ProductionKind::PlanetaryRadar);
}

void colony_programs_round_trip_without_mutable_template_lookups()
{
    QTemporaryDir dir;
    assert(dir.isValid());
    QString error;
    SaveGameData save;
    save.state = make_demo_game();
    save.campaignId = 701; save.turnToken = 702; save.mode = SessionMode::Host;
    save.playerTokens = {{1, 702}};
    const auto plan = colony_development_presets()[1];
    FleetArrivalAction action{FleetArrivalActionKind::Colonize};
    action.colonyPlan = plan;
    auto& fleet = save.state.fleets.front();
    fleet.design = kColonyShipDesignId; fleet.ships = {{kColonyShipDesignId, 1}};
    fleet.destination = Position{10, 10};
    fleet.arrivalAction.reset();
    fleet.waypointQueue = {{save.state.stars[1].position, 5, action}};
    fleet.routeTemplate = {{*fleet.destination, 5, {}}, fleet.waypointQueue.front()};
    fleet.telemetry.destination = fleet.destination;
    fleet.telemetry.waypointQueue = fleet.waypointQueue;
    fleet.telemetry.routeTemplate = fleet.routeTemplate;
    fleet.telemetry.ships = fleet.ships;
    FleetRouteProgram program{*fleet.destination, 5, {}, fleet.waypointQueue};
    fleet.pendingCommands.push_back({save.state.turn, save.state.turn + 4, program});
    fleet.telemetryInTransit.push_back({save.state.turn + 4, fleet.telemetry});
    MoveFleetOrder move{fleet.id, *fleet.destination, 5, {}, fleet.waypointQueue};
    save.pendingOrders = {1, {move, ColonizePlanetOrder{fleet.id, save.state.planets[1].id, plan}, SetProductionTemplateOrder{plan}}};
    save.pendingDescriptions = {"Carry industry program", "Found with industry program", "Save program"};
    const auto path = dir.filePath("colony-programs.suns");
    SaveGameData loaded;
    assert(write_save_game_file(path, save, error));
    assert(read_save_game_file(path, loaded, error));
    const auto& restored = loaded.state.fleets.front();
    assert(restored.waypointQueue.back().arrivalAction.colonyPlan == plan);
    assert(restored.routeTemplate.back().arrivalAction.colonyPlan == plan);
    assert(restored.pendingCommands.back().program.queuedWaypoints.back().arrivalAction.colonyPlan == plan);
    assert(restored.telemetry.waypointQueue.back().arrivalAction.colonyPlan == plan);
    assert(restored.telemetryInTransit.back().telemetry.routeTemplate.back().arrivalAction.colonyPlan == plan);
    assert(std::get<ColonizePlanetOrder>(loaded.pendingOrders.orders[1]).colonyPlan == plan);
    const auto player = make_player_turn(save, 1);
    assert(write_save_game_file(path, player, error));
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.state.fleets.front().waypointQueue.back().arrivalAction.colonyPlan == plan);
    TurnOrderFileData packet{save.campaignId, save.state.turn, save.turnToken, save.pendingOrders, save.pendingDescriptions};
    const auto packetPath = dir.filePath("colony-programs.sunsorders");
    TurnOrderFileData imported;
    assert(write_turn_order_file(packetPath, packet, error));
    assert(read_turn_order_file(packetPath, imported, error));
    assert(std::get<MoveFleetOrder>(imported.orders.orders[0]).queuedWaypoints.back().arrivalAction.colonyPlan == plan);
    assert(std::get<ColonizePlanetOrder>(imported.orders.orders[1]).colonyPlan == plan);
    assert(std::get<SetProductionTemplateOrder>(imported.orders.orders[2]).value == plan);
    for (int corruption = 0; corruption < 4; ++corruption) {
        auto broken = plan;
        if (corruption == 0) broken.items.front().quantity = 1001;
        if (corruption == 1) broken.items.resize(65, broken.items.front());
        if (corruption == 2) broken.items.front().station = StationConstruction{};
        if (corruption == 3) broken.items.clear();
        packet.orders.orders = {ColonizePlanetOrder{fleet.id, save.state.planets[1].id, broken}};
        packet.descriptions = {"Invalid program"};
        assert(!write_turn_order_file(packetPath, packet, error));
    }
    auto invalid = move;
    invalid.arrivalAction = action; // Colonize is no longer terminal.
    packet.orders.orders = {invalid}; packet.descriptions = {"Invalid waypoint"};
    assert(write_turn_order_file(packetPath, packet, error));
    assert(!read_turn_order_file(packetPath, imported, error));
}

void emission_pulses_and_dated_reports_round_trip()
{
    QTemporaryDir dir; QString error;
    SaveGameData save; save.campaignId=81; save.turnToken=82; save.pendingOrders={1,{}};
    save.mode=SessionMode::Host; save.playerTokens={{1,82},{2,83}};
    auto& state=save.state; state.turn=10; state.players={{1,"Receiver"},{2,"Sender"}};
    state.stars={{1,"Home",{0,0}},{2,"Far",{1000,0}}};
    for(auto id:{1U,2U}) {
        Planet p; p.id=id; p.star=id; p.owner=id; p.population=10000; p.homeworld=true;
        p.radar=PlanetaryRadarLevel::Full; state.planets.push_back(p);
    }
    state.shipDesigns={{1,1,"Listener",ShipHullType::Destroyer,{ShipComponentType::FuelMizer,ShipComponentType::MoleScanner}},
        {2,2,"Sender",ShipHullType::Destroyer,{ShipComponentType::FuelMizer,ShipComponentType::RhinoScanner}}};
    for(auto& d:state.shipDesigns) normalize_ship_design_placement(d);
    for(auto id:{1U,2U}) {
        Fleet f; f.id=id; f.owner=id; f.design=id; f.ships={{id,1}}; f.fuel=100;
        f.position={id==1?400.0:600.0,0}; state.fleets.push_back(f);
    }
    state.nextShipDesignId=3; state.nextFleetId=3;
    state.fleets[1].electronics={EmissionMode::RadioSilence,100,false,10,10,false,false};
    publish_fleet_telemetry(state,10);
    const auto path=dir.filePath("signals.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error));
    const auto ok=read_save_game_file(path,loaded,error); if(!ok) std::cerr<<error.toStdString()<<'\n'; assert(ok);
    assert(loaded.state.emissions.size()==3 && loaded.state.emissions.back().emittedTurn==10);
    assert(loaded.state.emissions.back().activity==SignalActivity::RadioTraffic);
    loaded.state.fleets.pop_back(); loaded.state.turn=12; observe_emission_pulses(loaded.state,12);
    assert(loaded.state.players[0].pendingStrategicIntel.front().emission->emittedTurn==10);
    assert(write_save_game_file(path,loaded,error) && read_save_game_file(path,save,error));
    const auto sourcePulse=std::find_if(save.state.emissions.begin(),save.state.emissions.end(),[](const auto& pulse) {
        return pulse.owner==2 && pulse.emittedTurn==10 && pulse.channel==SignalChannel::Slow;
    });
    assert(sourcePulse!=save.state.emissions.end() && sourcePulse->receipts.size()==1);
    assert(sourcePulse->receipts.front().player==1 && sourcePulse->receipts.front().fleet==1);
    assert(save.state.players[0].pendingStrategicIntel.front().observedTurn==12);
    const auto packet=make_player_turn(save,1);
    assert(packet.state.emissions.empty() && packet.state.players[0].pendingStrategicIntel.empty());
    save.state.turn=15; deliver_strategic_intel(save.state);
    save.strategicMessages=deliver_due_player_reports(save.state);
    assert(save.strategicMessages.size()==1 && save.strategicMessages.front().emission->emittedTurn==10);
    save.strategicMessages.front().emission->activity = SignalActivity::RadioTraffic;
    assert(write_save_game_file(path,save,error) && read_save_game_file(path,loaded,error));
    assert(loaded.strategicMessages.front().emission->channel==SignalChannel::Slow);
    assert(loaded.strategicMessages.front().emission->activity==SignalActivity::RadioTraffic);
    auto invalid=save; invalid.state.emissions.back().emittedTurn=99;
    assert(write_save_game_file(path,invalid,error) && !read_save_game_file(path,loaded,error));
    invalid=save; invalid.strategicMessages.front().emission->emittedTurn=99;
    assert(write_save_game_file(path,invalid,error) && !read_save_game_file(path,loaded,error));
}

void delivered_emission_evidence_survives_an_old_host_save()
{
    QTemporaryDir dir;
    QString error;
    SaveGameData host;
    host.mode = SessionMode::Host;
    host.campaignId = 81;
    host.turnToken = 82;
    host.playerTokens = {{1, 82}, {2, 83}};
    host.pendingOrders = {1, {}};
    host.state = make_demo_game();
    host.state.turn = 12;
    host.state.players.push_back({2, "Sender"});

    EmissionPulse pulse;
    pulse.id = host.state.nextEmissionId++;
    pulse.owner = 2;
    pulse.emittedTurn = 10;
    pulse.channel = SignalChannel::Slow;
    pulse.maximumRange = 600;
    pulse.activity = SignalActivity::RadioTraffic;
    host.state.emissions.push_back(pulse);

    GameEvent report;
    report.id = 1;
    report.turn = report.observedTurn = 11;
    report.recipient = 1;
    report.kind = GameEventKind::EmissionDetected;
    report.position = {10, 10};
    report.quantity = 15;
    report.emission = EmissionObservation{10, SignalChannel::Slow, SignalActivity::RadioTraffic};
    // Older host saves kept the briefing after removing the map marker.
    host.strategicMessages.push_back(report);

    const auto path = dir.filePath("received-emissions.suns");
    SaveGameData loaded;
    const auto loadedOldHost = write_save_game_file(path, host, error) && read_save_game_file(path, loaded, error);
    if (!loadedOldHost) std::cerr << error.toStdString() << '\n';
    assert(loadedOldHost);
    const auto& evidence = loaded.state.players.front().strategicIntel;
    assert(evidence.size() == 1 && evidence.front().deliveryTurn == 11);
    assert(evidence.front().emission->activity == SignalActivity::RadioTraffic);
    const auto packet = make_player_turn(loaded, 1);
    assert(packet.state.players.front().strategicIntel.empty() && packet.strategicMessages.size() == 1);

    loaded.strategicMessages.clear();
    assert(write_save_game_file(path, loaded, error) && read_save_game_file(path, host, error));
    const auto& restored = host.state.players.front().strategicIntel;
    assert(restored.size() == 1 && restored.front().deliveryTurn == 11);
    assert(restored.front().emission->activity == SignalActivity::RadioTraffic);
}

void refined_emission_archive_retains_distinct_areas()
{
    SaveGameData host;
    host.mode = SessionMode::Host;
    host.playerTokens = {{1, 85}, {2, 86}};
    host.campaignId = 84;
    host.turnToken = 85;
    host.state = make_demo_game();
    host.state.turn = 13;
    host.state.players.push_back({2, "Remote"});
    host.pendingOrders.player = 1;
    host.state.emissions = {{.id = 1, .owner = 2, .position = {12, 22}, .emittedTurn = 10,
        .channel = SignalChannel::Slow, .maximumRange = 600, .activity = SignalActivity::RadioTraffic},
        {.id = 2, .owner = 2, .position = {4, 36}, .emittedTurn = 10,
            .channel = SignalChannel::Slow, .maximumRange = 600, .activity = SignalActivity::RadioTraffic}};
    host.state.nextEmissionId = 3;
    const auto observation = EmissionObservation{10, SignalChannel::Slow, SignalActivity::RadioTraffic};
    host.strategicMessages = {{.id = 1, .turn = 11, .observedTurn = 11, .recipient = 1,
        .kind = GameEventKind::EmissionDetected, .position = {10, 30}, .quantity = 15, .emission = observation},
        {.id = 2, .turn = 12, .observedTurn = 11, .recipient = 1,
            .kind = GameEventKind::EmissionDetected, .position = {15, 25},
            .quantity = kLocalizedEmissionRadiusLy, .emission = observation},
        {.id = 3, .turn = 12, .observedTurn = 11, .recipient = 1,
            .kind = GameEventKind::EmissionDetected, .position = {5, 35},
            .quantity = kLocalizedEmissionRadiusLy, .emission = observation}};
    QBuffer buffer;
    QString error;
    SaveGameData loaded;
    assert(buffer.open(QIODevice::ReadWrite) && write_save_game(buffer, host, error) && buffer.seek(0));
    const auto loadedArchive = read_save_game(buffer, loaded, error);
    if (!loadedArchive) std::cerr << error.toStdString() << '\n';
    assert(loadedArchive);
    const auto& archive = loaded.state.players.front().strategicIntel;
    assert(archive.size() == 2);
    for (const auto center : {Position{15, 25}, Position{5, 35}}) {
        assert(std::any_of(archive.begin(), archive.end(), [&](const auto& reading) {
            return reading.position == center && reading.radius == kLocalizedEmissionRadiusLy && reading.deliveryTurn == 12;
        }));
    }
    const auto packet = make_player_turn(loaded, 1);
    assert(packet.state.emissions.empty() && packet.state.players.front().strategicIntel.empty());
    assert(packet.strategicMessages.size() == 3 && packet.strategicMessages.back().contactOwner == 0);
}

void decoy_program_and_consumed_probe_round_trip()
{
    QTemporaryDir dir;
    QString error;
    SaveGameData save;
    save.campaignId = 190;
    save.turnToken = 191;
    save.mode = SessionMode::Host;
    save.playerTokens = {{1, 191}};
    save.state = make_demo_game();
    auto& fleet = save.state.fleets.front();
    const auto position = fleet.position;
    const auto fleetId = fleet.id;
    const std::vector components{ShipComponentType::FuelMizer, ShipComponentType::DecoyTransmitter};
    const auto hull = ShipHullType::SurveyProbe;
    ShipDesign design{save.state.nextShipDesignId++, 1, "Decoy Probe", hull, components};
    normalize_ship_design_placement(design);
    save.state.shipDesigns.push_back(design);
    fleet.design = design.id;
    fleet.ships = {{design.id, 1}};
    fleet.telemetry = {};
    fleet.colonists = 0;
    fleet.minerals = {};

    const auto action = FleetArrivalAction{FleetArrivalActionKind::BroadcastDecoy};
    const auto move = MoveFleetOrder{fleetId, position, 5, action};
    const auto path = dir.filePath("decoy.sunsorders");
    TurnOrderFileData orders;
    orders.campaignId = save.campaignId;
    orders.turnToken = save.turnToken;
    orders.turn = save.state.turn;
    orders.orders = {1, {move, CreateShipDesignOrder{design.name, hull, components, design.placements}}};
    orders.descriptions = {"Broadcast Decoy", "Design a probe"};
    TurnOrderFileData imported;
    assert(write_turn_order_file(path, orders, error) && read_turn_order_file(path, imported, error));
    assert(std::get<MoveFleetOrder>(imported.orders.orders[0]).arrivalAction == action);
    assert(std::get<CreateShipDesignOrder>(imported.orders.orders[1]).components == components);
    imported.orders.orders.pop_back();
    auto result = TurnProcessor{}.process_with_events(save.state, {imported.orders});
    save.state = std::move(result.state);
    save.strategicMessages = std::move(result.events);
    save.pendingOrders = {1, {}};

    const auto hostPath = dir.filePath("decoy-host.suns");
    SaveGameData loaded;
    assert(write_save_game_file(hostPath, save, error) && read_save_game_file(hostPath, loaded, error));
    const auto pulse = std::find_if(loaded.state.emissions.begin(), loaded.state.emissions.end(),
        [](const auto& p) { return p.decoyOnly; });
    assert(pulse != loaded.state.emissions.end() && pulse->fleet == fleetId && same_position(pulse->position, position));
    assert(std::none_of(loaded.state.fleets.begin(), loaded.state.fleets.end(), [fleetId](const auto& f) { return f.id == fleetId; }));
    assert(std::any_of(loaded.strategicMessages.begin(), loaded.strategicMessages.end(), [](const auto& event) {
        return event.kind == GameEventKind::DecoyBroadcastStatus && event.quantity == 1;
    }));
    const auto playerPath = dir.filePath("decoy-player.suns");
    assert(write_save_game_file(playerPath, make_player_turn(loaded, 1), error) && read_save_game_file(playerPath, save, error));
    assert(save.state.emissions.empty());
}

void planetary_war_damage_and_reconstruction_round_trip()
{
    QTemporaryDir dir; QString error;
    SaveGameData save; save.campaignId=71; save.turnToken=72; save.state=make_demo_game();
    save.mode=SessionMode::Host; save.playerTokens={{1,72}};
    save.state.turn=5; save.pendingOrders={1,{QueueProductionBatchOrder{1,ProductionKind::ReconstructFactory,2}}};
    save.pendingDescriptions={"Reconstruct two factories"};
    auto& planet=save.state.planets.front(); planet.warDamage={4,3,1,1,3,4};
    planet.productionQueue={{ProductionKind::ReconstructFactory,2,0,ProductionAutomation::None,2},
        {ProductionKind::ReconstructMine,3}};
    auto& history=save.state.players.front().history.back();
    history.milestones.push_back({871,1,HistoryMilestoneKind::Reconstruction,planet.id});
    GameEvent event; event.id=872; event.turn=5; event.observedTurn=4; event.recipient=1;
    event.kind=GameEventKind::ProductionCompleted; event.productionKind=ProductionKind::ReconstructFactory;
    event.planet=planet.id; event.star=planet.star; save.strategicMessages={event};
    const auto path=dir.filePath("recovery.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.planets[0].warDamage==planet.warDamage);
    assert(loaded.state.planets[0].productionQueue.front().remainingCost==2);
    assert(loaded.state.planets[0].productionQueue.back().kind==ProductionKind::ReconstructMine);
    assert(loaded.strategicMessages.front().productionKind==ProductionKind::ReconstructFactory);
    assert(loaded.state.players[0].history.back().milestones.back().kind==HistoryMilestoneKind::Reconstruction);
    auto player=make_player_turn(save,1);
    assert(player.state.planets[0].warDamage==planet.warDamage);
    assert(write_save_game_file(path,player,error) && read_save_game_file(path,loaded,error));
    TurnOrderFileData packet{save.campaignId,save.state.turn,save.turnToken,save.pendingOrders,save.pendingDescriptions}, imported;
    const auto orders=dir.filePath("recovery.orders");
    assert(write_turn_order_file(orders,packet,error) && read_turn_order_file(orders,imported,error));
    const auto batch=std::get<QueueProductionBatchOrder>(imported.orders.orders.front());
    assert(batch.kind==ProductionKind::ReconstructFactory && batch.quantity==2);
    auto invalid=save; invalid.state.planets[0].warDamage.factoriesReconstructed=5;
    assert(write_save_game_file(path,invalid,error) && !read_save_game_file(path,loaded,error));
    invalid=save; invalid.state.planets[0].warDamage.lastReconstructionTurn=6;
    assert(write_save_game_file(path,invalid,error) && !read_save_game_file(path,loaded,error));
    invalid=save; invalid.state.planets[0].productionQueue.front().autoGenerated=true;
    assert(write_save_game_file(path,invalid,error) && !read_save_game_file(path,loaded,error));
    std::get<QueueProductionBatchOrder>(packet.orders.orders.front()).automation=ProductionAutomation::Annual;
    assert(write_turn_order_file(orders,packet,error) && !read_turn_order_file(orders,imported,error));
}

void contamination_and_dated_aftermath_round_trip()
{
    QTemporaryDir dir; QString error;
    SaveGameData save; save.campaignId=81; save.turnToken=82; save.mode=SessionMode::Host;
    save.playerTokens={{1,82},{2,83}}; save.state=make_demo_game(); save.state.turn=10;
    save.state.players.push_back({2,"Foreign"});
    save.pendingOrders={1,{QueueProductionBatchOrder{1,ProductionKind::CleanupContamination,2}}};
    save.pendingDescriptions={"Clean contamination"};
    auto& p=save.state.planets[0]; p.warDamage={8,4,1,0,5,6,35,7};
    p.productionQueue={{ProductionKind::CleanupContamination,3,0,ProductionAutomation::None,2}};
    auto& foreign=save.state.planets[1]; foreign.owner=2; foreign.population=500000; foreign.warDamage={14,9,0,0,5,0,87,0};
    set_survey_level(save.state,1,foreign.star,SurveyLevel::GeologicalSurvey,8);
    auto evidence=observe_planet_aftermath(foreign,false,8); evidence.receivedTurn=9;
    save.state.players[0].planetaryAftermath={evidence};
    auto pending=evidence; pending.observedTurn=9; pending.receivedTurn=0;
    PendingPlayerReport report; report.kind=PlayerReportKind::PlanetaryAftermath;
    report.planet=foreign.id; report.star=foreign.star; report.observedTurn=9; report.deliveryTurn=12; report.aftermath=pending;
    save.state.players[0].pendingPlayerReports={report};
    GameEvent event; event.id=9871; event.kind=GameEventKind::PlanetaryAftermath; event.recipient=1;
    event.planet=foreign.id; event.star=foreign.star; event.observedTurn=8; event.turn=9; event.aftermath=evidence;
    save.strategicMessages={event};
    save.state.players[0].history.back().milestones.push_back({9872,1,HistoryMilestoneKind::ContaminationCleanup,p.id});
    const auto path=dir.filePath("contamination.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error));
    const auto ok=read_save_game_file(path,loaded,error); if(!ok) std::cerr<<error.toStdString()<<'\n'; assert(ok);
    assert(loaded.state.planets[0].warDamage==p.warDamage);
    assert(loaded.state.planets[0].productionQueue[0].remainingCost==3);
    assert(loaded.state.planets[0].productionQueue[0].kind==ProductionKind::CleanupContamination);
    assert(loaded.state.players[0].planetaryAftermath[0]==evidence);
    assert(loaded.state.players[0].pendingPlayerReports[0].aftermath==pending);
    assert(loaded.strategicMessages[0].aftermath==evidence);
    const auto player=make_player_turn(save,1);
    assert(player.state.planets[0].warDamage.contamination==35 && player.state.planets[1].warDamage.contamination==0);
    assert(player.state.players[0].pendingPlayerReports.empty());
    const auto a=dir.filePath("before.sunsturn"), b=dir.filePath("after.sunsturn");
    assert(write_save_game_file(a,player,error) && read_save_game_file(a,loaded,error));
    save.state.planets[1].warDamage.contamination=99;
    assert(write_save_game_file(b,make_player_turn(save,1),error));
    QFile first(a), second(b); assert(first.open(QIODevice::ReadOnly) && second.open(QIODevice::ReadOnly));
    assert(first.readAll()==second.readAll());
    TurnOrderFileData packet{81,10,82,save.pendingOrders,save.pendingDescriptions}, imported;
    const auto orders=dir.filePath("cleanup.orders");
    assert(write_turn_order_file(orders,packet,error) && read_turn_order_file(orders,imported,error));
    assert(std::get<QueueProductionBatchOrder>(imported.orders.orders[0]).kind==ProductionKind::CleanupContamination);
    for(int invalidCase=0;invalidCase<5;++invalidCase) {
        auto invalid=save;
        if(invalidCase==0) invalid.state.planets[0].warDamage.contamination=101;
        if(invalidCase==1) invalid.state.planets[0].warDamage.lastCleanupTurn=11;
        if(invalidCase==2) invalid.state.players[0].planetaryAftermath[0].contaminationMaximum=101;
        if(invalidCase==3) invalid.state.players[0].planetaryAftermath[0].receivedTurn=11;
        if(invalidCase==4) invalid.state.players[0].pendingPlayerReports[0].aftermath->receivedTurn=10;
        assert(write_save_game_file(path,invalid,error) && !read_save_game_file(path,loaded,error));
    }
    std::get<QueueProductionBatchOrder>(packet.orders.orders[0]).automation=ProductionAutomation::Annual;
    assert(write_turn_order_file(orders,packet,error) && !read_turn_order_file(orders,imported,error));
}

void v77_reconstruction_saves_default_to_no_contamination()
{
    QTemporaryDir dir; QString error; SaveGameData save; save.state=make_demo_game();
    save.campaignId=91; save.turnToken=92; save.pendingOrders={1,{}};
    save.state.planets[0].warDamage={3,2,0,0,1,0};
    save.state.planets[0].productionQueue={{ProductionKind::ReconstructFactory,2}};
    const auto path=dir.filePath("v77.suns"); assert(write_save_game_file(path,save,error));
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); auto bytes=file.readAll(); strip_unknown_objects_tail(bytes);
    QByteArray marker; QDataStream markerStream(&marker,QIODevice::WriteOnly); markerStream<<quint32{0x53545241u};
    const auto offset=bytes.indexOf(marker); assert(offset>=0 && bytes.indexOf(marker,offset+1)<0);
    QDataStream header(bytes.mid(offset+4)); quint32 size{}; header>>size;
    const auto tail=8+14*save.state.planets.size()+8*save.state.players.size();
    // No pending/archive evidence in this fixture: only the bounded v78 tail
    // differs. Remove the actual new payload and repair its length, not just the header.
    bytes.remove(offset+8+size-tail,tail);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(offset+4)); patch<<quint32(size-tail);
    assert(patch.device()->seek(4)); patch<<quint32{77};
    assert(file.resize(0) && file.seek(0) && file.write(bytes)==bytes.size()); file.close();
    SaveGameData loaded; assert(read_save_game_file(path,loaded,error));
    assert(loaded.state.planets[0].warDamage.factoriesDestroyed==3 && loaded.state.planets[0].warDamage.contamination==0);
    assert(loaded.state.planets[0].productionQueue[0].kind==ProductionKind::ReconstructFactory);
    assert(loaded.state.players[0].planetaryAftermath.empty());
}

void unknown_objects_and_expeditions_round_trip()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=101; save.turnToken=102; save.mode=SessionMode::Host; save.playerTokens={{1,102}};
    save.state=make_demo_game(); save.state.turn=10; save.pendingOrders={1,{}};
    save.state.unknownObjects={{7,{411,7},UnknownObjectKind::AncientProbe},{8,{-300,20},UnknownObjectKind::CompactRemnant}};
    save.state.nextUnknownObjectId=9;
    const ObjectObservation known{7,{410,10},15,ObjectKnowledgeLevel::Detected,{},8,9};
    save.state.players[0].objectKnowledge={known};
    PendingPlayerReport report; report.kind=PlayerReportKind::ScientificData; report.observedTurn=10; report.deliveryTurn=14;
    report.fleet=1; report.quantity=24; report.researchField=ResearchField::Electronics; report.productionKind=ProductionKind::Research;
    report.contactPosition={411,7}; report.objectObservation=ObjectObservation{7,{411,7},0,ObjectKnowledgeLevel::Studied,UnknownObjectKind::AncientProbe,10,0};
    save.state.players[0].pendingPlayerReports={report}; save.state.players[0].fieldScience={{(5ULL<<32)|7,14}};
    GameEvent event; event.id=8123; event.kind=GameEventKind::UnknownObjectObserved; event.recipient=1;
    event.observedTurn=8; event.turn=9; event.position=known.position; event.objectObservation=known; save.strategicMessages={event};
    save.state.players[0].history.back().milestones.push_back({8124,1,HistoryMilestoneKind::UnknownObjectReported,0,ResearchField::Electronics,0,0,7});
    const auto path=dir.filePath("unknown.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error)); const auto ok=read_save_game_file(path,loaded,error);
    if(!ok) std::cerr<<error.toStdString()<<'\n'; assert(ok);
    assert(loaded.state.unknownObjects.size()==2 && loaded.state.unknownObjects[0].position==Position(411,7));
    assert(loaded.state.players[0].objectKnowledge[0]==known && loaded.strategicMessages[0].objectObservation==known);
    assert(loaded.state.players[0].pendingPlayerReports[0].objectObservation==report.objectObservation);
    assert(loaded.state.players[0].history[0].milestones.back().object==7);
    const auto first=dir.filePath("first.sunsturn"), second=dir.filePath("second.sunsturn");
    auto player=make_player_turn(save,1); assert(player.state.unknownObjects.empty() && player.state.nextUnknownObjectId==1);
    assert(player.state.players[0].pendingPlayerReports.empty() && player.state.players[0].fieldScience.empty());
    assert(write_save_game_file(first,player,error) && read_save_game_file(first,loaded,error));
    save.state.unknownObjects[0].position={900,900}; save.state.unknownObjects[0].kind=UnknownObjectKind::CompactRemnant;
    save.state.unknownObjects.pop_back(); save.state.nextUnknownObjectId=99;
    assert(write_save_game_file(second,make_player_turn(save,1),error));
    QFile a(first),b(second); assert(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly)); assert(a.readAll()==b.readAll());
    loaded.state.turn=14; const auto events=deliver_due_player_reports(loaded.state); assert(events.empty()); // Export had no pending science.
    assert(read_save_game_file(path,loaded,error)); loaded.state.turn=14;
    const auto delivered=deliver_due_player_reports(loaded.state);
    assert(known_unknown_object(loaded.state,1,7)->level==ObjectKnowledgeLevel::Studied && !delivered.empty());
    for(int n=0;n<5;++n) {
        auto bad=save;
        if(n==0) bad.state.unknownObjects[0].id=0;
        if(n==1) bad.state.players[0].objectKnowledge[0].kind=UnknownObjectKind::AncientProbe;
        if(n==2) bad.state.players[0].pendingPlayerReports[0].objectObservation->receivedTurn=10;
        if(n==3) bad.state.players[0].pendingPlayerReports[0].quantity=999;
        if(n==4) bad.state.players[0].history[0].milestones.back().object=0;
        const bool wrote=write_save_game_file(path,bad,error);
        assert(!wrote || !read_save_game_file(path,loaded,error));
    }
}
void v78_hosts_seed_unknown_objects_once_and_player_turns_keep_them_hidden()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=201; save.turnToken=202; save.mode=SessionMode::Host; save.playerTokens={{1,202}};
    save.state=generate_game({619,32,600,500,30}); save.pendingOrders={1,{}};
    const auto expected=save.state.unknownObjects; assert(!expected.empty());
    const auto path=dir.filePath("v78.suns"); assert(write_save_game_file(path,save,error));
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); auto bytes=file.readAll(); strip_unknown_objects_tail(bytes);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch<<quint32{78};
    assert(file.resize(0) && file.seek(0) && file.write(bytes)==bytes.size()); file.close();
    SaveGameData loaded; assert(read_save_game_file(path,loaded,error));
    assert(loaded.state.unknownObjects.size()==expected.size() && loaded.state.unknownObjects[0].position==expected[0].position);
    assert(write_save_game_file(path,loaded,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.unknownObjects.size()==expected.size());
    const auto playerPath=dir.filePath("v78.sunsturn"); const auto player=make_player_turn(save,1);
    assert(write_save_game_file(playerPath,player,error)); QFile turn(playerPath); assert(turn.open(QIODevice::ReadWrite));
    bytes=turn.readAll(); strip_unknown_objects_tail(bytes); QDataStream turnPatch(&bytes,QIODevice::ReadWrite);
    assert(turnPatch.device()->seek(4)); turnPatch<<quint32{78};
    assert(turn.resize(0) && turn.seek(0) && turn.write(bytes)==bytes.size()); turn.close();
    assert(read_save_game_file(playerPath,loaded,error) && loaded.state.unknownObjects.empty());
}

void interstellar_medium_round_trip_and_player_isolation()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=301; save.turnToken=302; save.mode=SessionMode::Host; save.playerTokens={{1,302}};
    save.state=make_demo_game(); save.state.turn=10; save.pendingOrders={1,{}};
    save.state.interstellarMediumEnabled=true;
    save.state.interstellarClouds={{1,{9000,9000},60,40,0.8}};
    const MediumObservation known{1,{710,10},60,40,0,1,MediumKnowledgeLevel::Detected,7,8};
    save.state.players[0].mediumKnowledge={known};
    PendingPlayerReport report; report.kind=PlayerReportKind::InterstellarMediumObserved;
    report.observedTurn=9; report.deliveryTurn=15; report.fleet=1;
    report.mediumObservation=MediumObservation{1,{711,7},60,40,0.8,0.8,MediumKnowledgeLevel::Characterized,9,0};
    save.state.players[0].pendingPlayerReports={report};
    GameEvent event; event.id=9011; event.kind=GameEventKind::InterstellarMediumObserved; event.recipient=1;
    event.observedTurn=7; event.turn=8; event.position=known.center; event.mediumObservation=known;
    save.strategicMessages={event};
    const auto path=dir.filePath("medium.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error)); const auto ok=read_save_game_file(path,loaded,error);
    if (!ok) std::cerr<<error.toStdString()<<'\n'; assert(ok);
    assert(loaded.state.interstellarClouds==save.state.interstellarClouds && loaded.state.mediumObserver==0);
    assert(loaded.state.players[0].mediumKnowledge[0]==known && loaded.strategicMessages[0].mediumObservation==known);
    assert(loaded.state.players[0].pendingPlayerReports[0].mediumObservation==report.mediumObservation);
    const auto first=dir.filePath("medium-a.sunsturn"),second=dir.filePath("medium-b.sunsturn");
    const auto player=make_player_turn(save,1);
    assert(player.state.interstellarClouds.empty() && player.state.mediumObserver==1 && player.state.players[0].pendingPlayerReports.empty());
    assert(write_save_game_file(first,player,error) && read_save_game_file(first,loaded,error));
    save.state.interstellarClouds={{1,{-9000,-9000},100,200,0.2},{2,{8000,-8000},500,300,0.9}};
    assert(write_save_game_file(second,make_player_turn(save,1),error));
    QFile a(first),b(second); assert(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly)); assert(a.readAll()==b.readAll());
    assert(read_save_game_file(path,loaded,error)); loaded.state.turn=15;
    const auto events=deliver_due_player_reports(loaded.state);
    assert(!events.empty() && loaded.state.players[0].mediumKnowledge[0].densityMaximum==0.8);
    for (int n=0;n<12;++n) {
        auto bad=save;
        if (n==0) bad.state.interstellarClouds[0].radiusX=0;
        if (n==1) bad.state.interstellarClouds[0].density=1.1;
        if (n==2) bad.state.interstellarClouds[1].id=1;
        if (n==3) bad.state.players[0].mediumKnowledge[0].receivedTurn=11;
        if (n==4) bad.state.players[0].mediumKnowledge[0].densityMinimum=1.1;
        if (n==5) bad.state.players[0].pendingPlayerReports[0].mediumObservation->receivedTurn=9;
        if (n==6) bad.state.players[0].pendingPlayerReports[0].kind=PlayerReportKind::UnknownObjectObserved;
        if (n==7) bad.state.mediumObserver=1;
        if (n==8) for (std::uint32_t id=3;id<=5;++id) bad.state.interstellarClouds.push_back({id,{5000,5000},20,20,0.5});
        if (n==9) bad.state.players[0].mediumKnowledge[0].level=MediumKnowledgeLevel::Characterized;
        if (n==10) bad.state.interstellarMediumEnabled=false;
        if (n==11) bad.state.players[0].pendingPlayerReports[0].mediumObservation.reset();
        const bool wrote=write_save_game_file(path,bad,error);
        assert(!wrote || !read_save_game_file(path,loaded,error));
    }
}
void v79_campaigns_retain_uniform_medium()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=401; save.turnToken=402; save.pendingOrders={1,{}};
    save.state=generate_game({719,32,600,500,25});
    const auto path=dir.filePath("v79.suns"); assert(write_save_game_file(path,save,error));
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); auto bytes=file.readAll(); strip_interstellar_medium_tail(bytes);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch<<quint32{79};
    assert(file.resize(0) && file.seek(0) && file.write(bytes)==bytes.size()); file.close();
    SaveGameData loaded; assert(read_save_game_file(path,loaded,error));
    assert(!loaded.state.interstellarMediumEnabled && loaded.state.interstellarClouds.empty());
    assert(write_save_game_file(path,loaded,error) && read_save_game_file(path,loaded,error));
    assert(!loaded.state.interstellarMediumEnabled && loaded.state.interstellarClouds.empty());
}

void deep_space_outposts_round_trip_and_hide_unreceived_state()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=541; save.turnToken=542; save.mode=SessionMode::Host;
    save.state=make_demo_game(); save.playerTokens={{1,542}}; save.pendingOrders={1,{}};
    save.state.players[0].technology.levels.fill(26);
    save.state.shipDesigns.push_back({100,1,"Depot constructor",ShipHullType::Scout,
        {ShipComponentType::FusionDrive,ShipComponentType::FuelDepotKit,ShipComponentType::LongRangeScanner}});
    save.state.shipDesigns.push_back({101,1,"Relay constructor",ShipHullType::Scout,
        {ShipComponentType::FusionDrive,ShipComponentType::DeepSpaceRelayKit,ShipComponentType::LongRangeScanner}});
    save.state.nextShipDesignId=102; save.state.fleets.resize(1); save.state.nextFleetId=3;
    auto& f=save.state.fleets[0]; f.position={1000,1000}; f.design=100; f.ships={{100,1}};
    f.destination.reset(); f.arrivalAction.reset(); f.waypointQueue.clear(); f.routeTemplate.clear(); f.repeatOrders=false;
    f.task=FleetTask::DeployOutpost; f.colonists=0; f.fuel=120;
    f.telemetry={}; f.telemetry.observedTurn=save.state.turn; f.telemetry.position=f.position;
    f.telemetry.ships=f.ships; f.telemetry.fuel=120;
    deploy_outposts(save.state,save.state.turn); publish_fleet_telemetry(save.state,save.state.turn);
    assert(f.outpost==OutpostKind::FuelDepot && f.telemetry.outpost==OutpostKind::None && !f.telemetryInTransit.empty());
    auto lost=f; lost.id=2; lost.design=101; lost.ships={{101,1}}; lost.outpost=OutpostKind::CommunicationsRelay;
    lost.telemetry.ships=lost.ships; lost.telemetry.outpost=lost.outpost; lost.telemetryInTransit.clear();
    save.state.pendingFleetLossContacts.push_back({lost,save.state.turn+4});
    GameEvent event; event.id=5411; event.recipient=1; event.turn=1; event.observedTurn=1;
    event.kind=GameEventKind::OutpostDeployed; event.fleet=2; event.quantity=2; event.position=lost.position;
    save.strategicMessages.push_back(event);
    FleetArrivalAction supply{FleetArrivalActionKind::SupplyOutpost}; supply.reserveFuel=75.25;
    save.pendingOrders.orders={MoveFleetOrder{1,{700,700},3,supply},SetFleetTaskOrder{1,FleetTask::DeployOutpost}};
    save.pendingDescriptions={"Deliver physical fuel","Deploy permanently"};
    const auto path=dir.filePath("outposts.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error) && read_save_game_file(path,loaded,error));
    assert(loaded.state.fleets[0].outpost==OutpostKind::FuelDepot && loaded.state.fleets[0].telemetry.outpost==OutpostKind::None);
    assert(loaded.state.fleets[0].telemetryInTransit[0].telemetry.outpost==OutpostKind::FuelDepot);
    assert(loaded.state.pendingFleetLossContacts[0].lastContact.outpost==OutpostKind::CommunicationsRelay);
    assert(loaded.strategicMessages[0].kind==GameEventKind::OutpostDeployed);
    assert(std::get<MoveFleetOrder>(loaded.pendingOrders.orders[0]).arrivalAction.reserveFuel==75.25);
    const auto orders=dir.filePath("outposts.sunsorders"); TurnOrderFileData packet{541,save.state.turn,542,save.pendingOrders,save.pendingDescriptions},received;
    assert(write_turn_order_file(orders,packet,error) && read_turn_order_file(orders,received,error));
    assert(std::get<MoveFleetOrder>(received.orders.orders[0]).arrivalAction==supply);
    assert(std::get<SetFleetTaskOrder>(received.orders.orders[1]).task==FleetTask::DeployOutpost);
    QFile ordersFile(orders); assert(ordersFile.open(QIODevice::ReadWrite)); auto oldPacket=ordersFile.readAll();
    QDataStream ordersPatch(&oldPacket,QIODevice::ReadWrite); assert(ordersPatch.device()->seek(4)); ordersPatch<<quint32{28};
    assert(ordersFile.resize(0) && ordersFile.seek(0) && ordersFile.write(oldPacket)==oldPacket.size()); ordersFile.close();
    assert(!read_turn_order_file(orders,received,error));
    // Mutating physical flags, stocks and condition cannot alter a player's export.
    auto first=make_player_turn(save,1); first.pendingOrders={1,{}}; first.pendingDescriptions.clear();
    const auto a=dir.filePath("a.sunsturn"),b=dir.filePath("b.sunsturn");
    assert(write_save_game_file(a,first,error));
    f.fuel=9; f.damagePercent=80; f.outpost=OutpostKind::None;
    auto second=make_player_turn(save,1); second.pendingOrders={1,{}}; second.pendingDescriptions.clear();
    assert(write_save_game_file(b,second,error)); QFile fa(a),fb(b); assert(fa.open(QIODevice::ReadOnly) && fb.open(QIODevice::ReadOnly));
    assert(fa.readAll()==fb.readAll());
    // The bounded extension rejects unknown kinds and structurally mobile installations.
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); const auto valid=file.readAll(); auto corrupt=valid;
    QByteArray tag; QDataStream marker(&tag,QIODevice::WriteOnly); marker<<quint32{0x4f555450u};
    const auto tail=corrupt.indexOf(tag); assert(tail>=0); corrupt[tail+16]=char(3);
    assert(file.resize(0) && file.seek(0) && file.write(corrupt)==corrupt.size()); file.close();
    assert(!read_save_game_file(path,loaded,error));
    f.outpost=OutpostKind::FuelDepot; f.destination=Position{800,800};
    assert(!write_save_game_file(path,save,error)); f.destination.reset(); f.colonists=1;
    assert(!write_save_game_file(path,save,error));
}
void v81_campaigns_migrate_without_deployed_outposts()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=811; save.turnToken=812; save.pendingOrders={1,{}}; save.state=make_demo_game();
    const auto path=dir.filePath("v81.suns"); assert(write_save_game_file(path,save,error));
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); auto bytes=file.readAll(); strip_outpost_tail(bytes);
    QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch<<quint32{81};
    assert(file.resize(0) && file.seek(0) && file.write(bytes)==bytes.size()); file.close();
    SaveGameData loaded; assert(read_save_game_file(path,loaded,error));
    for (const auto& f:loaded.state.fleets) assert(f.outpost==OutpostKind::None && f.telemetry.outpost==OutpostKind::None);
    assert(write_save_game_file(path,loaded,error) && read_save_game_file(path,loaded,error));
}
void survey_snapshots_round_trip_and_keep_hidden_terraforming_private()
{
    QTemporaryDir dir; QString error; SaveGameData save;
    save.campaignId=831; save.turnToken=832; save.mode=SessionMode::Host;
    save.playerTokens={{1,832},{2,833}}; save.pendingOrders={1,{}};
    save.state=make_demo_game(); save.state.turn=10;
    save.state.players.push_back({2,"Foreign"});
    auto& state=save.state; state.players[0].race.environmentBased=true;
    state.players[0].surveyKnowledge.clear(); state.players[0].surveyedStars.clear();
    auto& planet=state.planets[1]; planet.owner=2; planet.environment={24,50,50};
    planet.naturalEnvironment=PlanetEnvironment{20,50,50};
    state.stars[1].position={1000,0}; state.stars[1].variability={};
    set_survey_level(state,1,planet.star,SurveyLevel::GeologicalSurvey,6);
    const auto receivedHab=known_planet_habitability(state,1,planet.id);
    assert(receivedHab);
    planet.environment.temperature=67;
    state.fleets[0].position={1000,0};
    observe_current_sensor_coverage(state,9);
    state.fleets.clear();
    const auto path=dir.filePath("survey.suns"); SaveGameData loaded;
    assert(write_save_game_file(path,save,error) && read_save_game_file(path,loaded,error));
    assert(known_planet_habitability(loaded.state,1,planet.id)==receivedHab);
    assert(loaded.state.players[0].surveyKnowledge[0].planetSnapshot->environment->temperature==24);
    const auto pending=std::find_if(loaded.state.players[0].pendingSurveyReports.begin(),
        loaded.state.players[0].pendingSurveyReports.end(),[&](const auto& r){return r.star==planet.star;});
    assert(pending!=loaded.state.players[0].pendingSurveyReports.end());
    assert(pending->planetSnapshot->environment->temperature==67);
    loaded.state.planets[1].environment.temperature=99;
    loaded.state.turn=pending->deliveryTurn;
    (void)deliver_due_survey_reports(loaded.state);
    assert(make_player_view(loaded.state,1).state.planets.back().environment.temperature==67);

    const auto a=dir.filePath("survey-a.sunsturn"),b=dir.filePath("survey-b.sunsturn");
    assert(write_save_game_file(a,make_player_turn(save,1),error));
    planet.environment={90,90,90}; planet.naturalEnvironment=PlanetEnvironment{80,80,80};
    for(auto& report:state.players[0].pendingSurveyReports) report.planetSnapshot.reset();
    assert(write_save_game_file(b,make_player_turn(save,1),error));
    QFile fa(a),fb(b); assert(fa.open(QIODevice::ReadOnly) && fb.open(QIODevice::ReadOnly));
    assert(fa.readAll()==fb.readAll());

    // This is the actual v82 layout, with only the v83 bounded tail removed.
    QFile file(path); assert(file.open(QIODevice::ReadWrite)); auto bytes=file.readAll();
    strip_survey_tail(bytes);
    QDataStream version(&bytes,QIODevice::ReadWrite); assert(version.device()->seek(4)); version<<quint32{82};
    assert(file.resize(0) && file.seek(0) && file.write(bytes)==bytes.size()); file.close();
    assert(read_save_game_file(path,loaded,error));
    assert(!known_planet_habitability(loaded.state,1,planet.id));
    assert(!loaded.state.players[0].surveyKnowledge[0].planetSnapshot);
    assert(write_save_game_file(path,loaded,error) && read_save_game_file(path,loaded,error));
    // Unknown/invalid presence flags and axes fail closed.
    assert(write_save_game_file(path,save,error));
    assert(file.open(QIODevice::ReadWrite)); bytes=file.readAll();
    QByteArray tag; QDataStream marker(&tag,QIODevice::WriteOnly); marker<<quint32{0x53555256u};
    const auto tail=bytes.indexOf(tag); assert(tail>=0); bytes[tail+24]=char(2);
    assert(file.resize(0) && file.seek(0) && file.write(bytes)==bytes.size()); file.close();
    assert(!read_save_game_file(path,loaded,error));
    state.players[0].surveyKnowledge[0].planetSnapshot->environment->temperature=255;
    assert(!write_save_game_file(path,save,error));
}

void legacy_conquest_with_surviving_station_round_trips()
{
    QTemporaryDir dir; assert(dir.isValid()); QString error;
    // Recreate a state written before hostile unarmed stations blocked
    // landing. New turns cannot produce this ownership split by invasion.
    auto captured=make_demo_game(); captured.wormholeRules.spawnChancePerTurn=0;
    captured.players.push_back({2,"Defenders"});
    for(auto& player:captured.players)player.technology.researchActive=false;
    auto& planet=captured.planets[0]; planet.owner=1; planet.population=999;
    planet.productionQueue.clear();
    auto& station=captured.orbitalStations[0]; station.owner=2; station.hull=OrbitalStationHullType::Starbase;
    set_survey_level(captured,2,planet.star,SurveyLevel::GeologicalSurvey,captured.turn);
    set_survey_level(captured,1,planet.star,SurveyLevel::GeologicalSurvey,captured.turn);
    auto& fleet=captured.fleets[0]; fleet.design=kColonyShipDesignId; fleet.ships={{kColonyShipDesignId,1}};
    fleet.position=captured.stars[0].position; fleet.colonists=0;
    assert(captured.orbitalStations.size()==1 && captured.orbitalStations[0].owner==2);
    assert(!colony_has_orbital_service(captured,planet.id,1,OrbitalStationModule::Shipyard));
    SaveGameData save; save.state=captured; save.campaignId=9; save.turnToken=8; save.mode=SessionMode::Host;
    save.pendingOrders={1,{}}; save.playerTokens={{1,77},{2,88}};
    const auto path=dir.filePath("legacy-conquest.suns");
    SaveGameData loaded;
    assert(write_save_game_file(path,save,error));
    if(!read_save_game_file(path,loaded,error)) {std::cerr<<error.toStdString()<<'\n';assert(false);}
    assert(loaded.state.planets[0].owner==1 && loaded.state.orbitalStations[0].owner==2);
    // Existing v84 conquest saves also recover without changing their binary layout.
    QFile legacyFile(path); assert(legacyFile.open(QIODevice::ReadOnly)); auto legacy=legacyFile.readAll(); legacyFile.close();
    strip_engineering_tail(legacy);
    {QDataStream version(&legacy,QIODevice::ReadWrite);assert(version.device()->seek(4));version<<quint32{84};}
    assert(legacyFile.open(QIODevice::WriteOnly) && legacyFile.write(legacy)==legacy.size()); legacyFile.close();
    assert(read_save_game_file(path,loaded,error));
    assert(loaded.state.planets[0].owner==1 && loaded.state.orbitalStations[0].owner==2);
    for(const auto player:{PlayerId{1},PlayerId{2}}) {
        const auto turn=make_player_turn(save,player);
        assert(write_save_game_file(path,turn,error) && read_save_game_file(path,loaded,error));
        assert(loaded.state.orbitalStations.size()==(player==2?1U:0U));
        if(player==2)assert(loaded.state.orbitalStations[0].owner==2);
    }
    // Relaxing the surface/station ownership relation must not accept broken identities.
    for(const auto defect:{0,1,2,3}) {
        auto bad=save;
        if(defect==0)bad.state.orbitalStations[0].owner=99;
        if(defect==1)bad.state.orbitalStations[0].planet=99999;
        if(defect==2)bad.state.orbitalStations[0].id=0;
        if(defect==3)bad.state.orbitalStations.push_back(bad.state.orbitalStations[0]);
        assert(write_save_game_file(path,bad,error)); assert(!read_save_game_file(path,loaded,error));
    }

}

void blocked_landing_packets_and_messages_round_trip()
{
    auto state=make_demo_game(); state.players.push_back({2,"Defenders"});
    state.planets[0].owner=2; state.orbitalStations[0].owner=2;
    auto& fleet=state.fleets[0]; fleet.design=kColonyShipDesignId; fleet.ships={{kColonyShipDesignId,1}};
    fleet.colonists=100; fleet.electronics={EmissionMode::RadioSilence,state.turn+20};
    const auto result=TurnProcessor{}.process_with_events(state,{{1,{TransferCargoOrder{{0,fleet.id},{1,0},100,{}}}}});
    assert(result.state.planets[0].owner==2 && result.state.fleets[0].colonists==100);
    const auto hasBlocked=[](const auto& reports) {
        return std::any_of(reports.begin(),reports.end(),[](const auto& report) {
            return report.kind==PlayerReportKind::LandingBlocked;
        });
    };
    assert(hasBlocked(result.state.players[0].pendingPlayerReports));
    SaveGameData save; save.state=result.state; save.campaignId=9; save.turnToken=8;
    save.mode=SessionMode::Host; save.pendingOrders={1,{}}; save.playerTokens={{1,77},{2,88}};
    QTemporaryDir dir; assert(dir.isValid()); QString error; const auto path=dir.filePath("blocked-landing.suns");
    SaveGameData loaded;
    assert(write_save_game_file(path,save,error) && read_save_game_file(path,loaded,error));
    assert(hasBlocked(loaded.state.players[0].pendingPlayerReports));
    for(auto& report:loaded.state.players[0].pendingPlayerReports)report.deliveryTurn=loaded.state.turn;
    loaded.strategicMessages=deliver_due_player_reports(loaded.state);
    assert(std::any_of(loaded.strategicMessages.begin(),loaded.strategicMessages.end(),[](const auto& event) {
        return event.kind==GameEventKind::LandingBlocked && event.recipient==1;
    }));
    for(const auto player:{PlayerId{1},PlayerId{2}}) {
        const auto turn=make_player_turn(loaded,player);
        assert(write_save_game_file(path,turn,error) && read_save_game_file(path,save,error));
        const auto count=std::count_if(save.strategicMessages.begin(),save.strategicMessages.end(),[](const auto& event) {
            return event.kind==GameEventKind::LandingBlocked;
        });
        assert(count==(player==1?1:0));
    }
}

void scheduled_gate_routes_round_trip_pending_packets_and_private_evidence()
{
    using namespace suns;
    QTemporaryDir directory; assert(directory.isValid()); QString error;
    const auto path=directory.filePath("gates.suns"), ordersPath=directory.filePath("gates.orders");
    SaveGameData save; save.state=make_demo_game(); save.state.turn=10;
    save.campaignId=901; save.turnToken=902; save.mode=SessionMode::Host;
    save.playerTokens={{1,902}}; save.pendingOrders={1,{}};
    auto& state=save.state; state.stars.resize(2); state.planets.resize(2); state.stars[1].position={100,0};
    state.players[0].technology.levels.fill(26); state.players[0].race.primaryTrait=PrimaryRaceTrait::StargateSpecialist;
    state.orbitalStations.clear();
    for(auto& p:state.planets) {
        p.owner=1; p.population=100000; p.radar=PlanetaryRadarLevel::Full;
        state.orbitalStations.push_back({p.id,1,p.id,"Gate",OrbitalStationHullType::Starbase,
            {OrbitalStationModule::Shipyard},{ShipComponentType::JumpGate}});
    }
    state.nextOrbitalStationId=3;
    FleetArrivalAction gate{FleetArrivalActionKind::TransitStargate}; gate.gateSource=1; gate.gateDestination=2;
    auto back=gate; back.gateSource=2; back.gateDestination=1;
    back.gateAllowOverload=true; back.gateHasArrivalWaypoint=true;
    const FleetWaypoint arrival{{0,0},5,{FleetArrivalActionKind::UnloadAll}};
    auto& fleet=state.fleets[0]; fleet.destination=Position{}; fleet.arrivalAction=gate;
    fleet.waypointQueue={{{100,0},5,back},arrival}; fleet.repeatOrders=true;
    fleet.routeTemplate={{{0,0},5,gate},{{100,0},5,back},arrival};
    fleet.telemetry={}; fleet.telemetry=confirmed_fleet_telemetry(state,fleet);
    FleetRouteProgram replacement{{0,0},5,gate,{{{100,0},5,back},arrival},false,true};
    auto pulse=gate; pulse.gateResonant=true; replacement.arrivalAction=pulse;
    fleet.pendingCommands.push_back({10,13,replacement});
    for(const auto& p:state.planets)set_survey_level(state,1,p.star,SurveyLevel::DeepSurvey,state.turn);
    assert(write_save_game_file(path,save,error)); SaveGameData loaded;
    assert(read_save_game_file(path,loaded,error));
    const auto& restored=loaded.state.fleets[0];
    assert(restored.arrivalAction==gate && restored.telemetry.arrivalAction==gate);
    assert(restored.waypointQueue[0].arrivalAction==back && restored.routeTemplate[1].arrivalAction==back);
    assert(restored.pendingCommands[0].program.arrivalAction==pulse && restored.pendingCommands[0].program.repeatOrders);
    auto expected=state, actual=loaded.state;
    for(int i=0;i<5;++i) {
        expected=TurnProcessor{}.process(expected,{}); actual=TurnProcessor{}.process(actual,{});
        assert(expected.fleets[0].position==actual.fleets[0].position && expected.fleets[0].fuel==actual.fleets[0].fuel);
    }
    MoveFleetOrder route{1,{0,0},5,pulse,{{{100,0},5,back},arrival},true};
    TurnOrderFileData packet{901,10,902,{1,{route}},{"Gate programme"}}, imported;
    assert(write_turn_order_file(ordersPath,packet,error) && read_turn_order_file(ordersPath,imported,error));
    const auto& command=std::get<MoveFleetOrder>(imported.orders.orders[0]);
    assert(command.arrivalAction==pulse && command.queuedWaypoints[0].arrivalAction==back && command.repeatOrders);
    // Older packet versions reject gate flags they do not encode.
    QFile old(ordersPath); assert(old.open(QIODevice::ReadOnly)); auto bytes=old.readAll(); old.close();
    { QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch<<quint32{38}; }
    assert(old.open(QIODevice::WriteOnly)); assert(old.write(bytes)==bytes.size()); old.close();
    assert(!read_turn_order_file(ordersPath,imported,error));
    { QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch<<quint32{70}; }
    assert(old.open(QIODevice::WriteOnly)); assert(old.write(bytes)==bytes.size()); old.close();
    assert(!read_turn_order_file(ordersPath,imported,error));
    { QDataStream patch(&bytes,QIODevice::ReadWrite); assert(patch.device()->seek(4)); patch<<quint32{68}; }
    assert(old.open(QIODevice::WriteOnly)); assert(old.write(bytes)==bytes.size()); old.close();
    assert(!read_turn_order_file(ordersPath,imported,error));
    // Hidden gate loss does not modify the previously delivered player file.
    const auto a=directory.filePath("known.suns"), b=directory.filePath("hidden.suns");
    assert(write_save_game_file(a,make_player_turn(save,1),error));
    save.state.orbitalStations[1].components.clear();
    assert(write_save_game_file(b,make_player_turn(save,1),error));
    QFile first(a), second(b); assert(first.open(QIODevice::ReadOnly) && second.open(QIODevice::ReadOnly));
    assert(first.readAll()==second.readAll());
    auto invalid=packet; std::get<MoveFleetOrder>(invalid.orders.orders[0]).arrivalAction.gateDestination=1;
    assert(!write_turn_order_file(ordersPath,invalid,error));
    invalid=packet; std::get<MoveFleetOrder>(invalid.orders.orders[0]).arrivalAction.gateAllowOverload=true;
    assert(!write_turn_order_file(ordersPath,invalid,error));
}

void remote_production_warning_state_stays_on_the_host()
{
    SaveGameData host;
    host.mode = SessionMode::Host;
    host.campaignId = 42;
    host.turnToken = 17;
    host.playerTokens = {{1, 17}};
    host.pendingOrders.player = 1;
    auto& state = host.state;
    state = make_demo_game();
    state.fleets.clear();
    state.stars[0].position = {900, 0};
    state.planets[0].homeworld = false;
    state.stars[1].position = {0, 0};
    state.planets[1].owner = 1;
    state.planets[1].population = 1'000'000;
    state.planets[1].homeworld = true;
    state.planets[1].radar = PlanetaryRadarLevel::Full;
    set_survey_level(state, 1, 1, SurveyLevel::DeepSurvey, state.turn);
    ++state.turn;
    assert(communication_delay_turns(state, 1, state.stars[0].position) > 0);
    QString error;
    const auto packet = [&] {
        QBuffer bytes;
        assert(bytes.open(QIODevice::WriteOnly));
        assert(write_save_game(bytes, make_player_turn(host, 1), error));
        return bytes.data();
    };
    const auto received = packet();
    auto& remote = state.planets[0];
    remote.productionWaitingForMinerals = true;
    assert(packet() == received);
    remote.productionWaitingForMinerals = false;
    remote.productionWaitingForShipyard = true;
    assert(packet() == received);
    QBuffer bytes;
    assert(bytes.open(QIODevice::ReadWrite));
    assert(write_save_game(bytes, host, error));
    assert(bytes.seek(0));
    SaveGameData resumed;
    assert(read_save_game(bytes, resumed, error));
    assert(resumed.state.planets[0].productionWaitingForShipyard);
}

void transient_echo_round_trips_before_and_after_expiry()
{
    SaveGameData input;
    input.campaignId = 91;
    input.turnToken = 92;
    input.pendingOrders.player = 1;
    input.state = make_demo_game();
    input.state.turn = 20;
    const ObjectObservation observation{.id = 7, .position = {350, 100}, .level = ObjectKnowledgeLevel::Classified,
        .kind = UnknownObjectKind::SubspaceEcho, .observedTurn = 19, .receivedTurn = 20, .expiresTurn = 26};
    input.state.nextUnknownObjectId = 8;
    input.state.unknownObjects.push_back({.id = 7, .position = observation.position,
        .kind = UnknownObjectKind::SubspaceEcho, .expiresTurn = 26});
    input.state.players.front().objectKnowledge.push_back(observation);
    input.strategicMessages = {{.id = 1, .turn = 20, .observedTurn = 19, .recipient = 1,
        .kind = GameEventKind::UnknownObjectObserved, .position = observation.position, .objectObservation = observation}};
    const auto read = [](const SaveGameData& save) {
        QBuffer buffer;
        QString error;
        SaveGameData loaded;
        assert(buffer.open(QIODevice::ReadWrite) && write_save_game(buffer, save, error) && buffer.seek(0));
        assert(read_save_game(buffer, loaded, error));
        return loaded;
    };
    const auto loaded = read(input);
    assert(loaded.state.unknownObjects.front().expiresTurn == 26);
    assert(loaded.state.players.front().objectKnowledge.front() == observation);
    assert(loaded.strategicMessages.front().objectObservation == observation);
    input.state.turn = 25;
    advance_unknown_objects(input.state);
    ++input.state.turn;
    const auto expired = read(input);
    assert(expired.state.unknownObjects.empty());
    assert(expired.state.players.front().objectKnowledge.front() == observation);
    assert(expired.strategicMessages.front().objectObservation == observation);
}

void mini_six_evidence_and_fitting_orders_round_trip()
{
    SaveGameData host;
    host.mode = SessionMode::Host;
    host.campaignId = 300;
    host.turnToken = 11;
    host.state = make_demo_game();
    auto& state = host.state;
    state.players.push_back({2, "Foreign"});
    state.turn = 6;
    host.playerTokens = {{1, host.turnToken}, {2, 12}};
    host.pendingOrders.player = 1;
    const FleetFittingObservation fitting{22, 2, 4, {{ShipHullType::Scout,
        autoplace_ship_components(ShipHullType::Scout, {ShipComponentType::FuelMizer, ShipComponentType::ShipFittingScanner})}}};
    auto& own = state.players.front();
    own.fleetFittings = {fitting};
    PendingPlayerReport pending;
    pending.kind = PlayerReportKind::FleetFittingScanned;
    pending.observedTurn = 6;
    pending.deliveryTurn = 9;
    pending.fleet = 22;
    pending.contactOwner = 2;
    pending.quantity = 1;
    pending.fitting = fitting;
    pending.fitting->observedTurn = pending.observedTurn;
    pending.fitting->designs[0].placements = autoplace_ship_components(ShipHullType::Scout, {ShipComponentType::FuelMizer});
    own.pendingPlayerReports.push_back(pending);
    queue_player_report(state, 1, PlayerReportKind::ProductionCompleted, state.stars.front().position,
        6, state.stars.front().id, state.planets.front().id, 0, 0, ProductionKind::Terraforming, 1);
    own.pendingPlayerReports.back().terraformingHabitability = -5;
    host.strategicMessages = {{.id = 17, .turn = 5, .observedTurn = 4, .recipient = 1,
        .kind = GameEventKind::ProductionCompleted, .star = 1, .planet = 1,
        .productionKind = ProductionKind::Terraforming, .terraformingHabitability = 15},
        {.id = 18, .turn = 4, .observedTurn = 4, .recipient = 1, .kind = GameEventKind::ProductionCompleted,
            .star = 1, .planet = 1, .productionKind = ProductionKind::Terraforming}};
    const auto roundTrip = [](const SaveGameData& input) {
        SaveGameData loaded;
        QBuffer bytes;
        QString error;
        assert(bytes.open(QIODevice::ReadWrite));
        assert(write_save_game(bytes, input, error) && bytes.seek(0));
        assert(read_save_game(bytes, loaded, error));
        return loaded;
    };
    const auto restarted = roundTrip(host);
    assert(restarted.state.players.front().fleetFittings == own.fleetFittings);
    assert(restarted.state.players.front().pendingPlayerReports[0].fitting == pending.fitting);
    assert(restarted.state.players.front().pendingPlayerReports[1].terraformingHabitability == -5);
    const auto client = roundTrip(make_player_turn(host, 1));
    assert(client.state.players.front().fleetFittings == own.fleetFittings);
    assert(client.state.players.front().pendingPlayerReports.empty());
    assert(client.strategicMessages.front().terraformingHabitability == 15);
    assert(!client.strategicMessages.back().terraformingHabitability);
    const auto foreign = roundTrip(make_player_turn(host, 2));
    assert(foreign.state.players.front().fleetFittings.empty() && foreign.strategicMessages.empty());

    const CreateShipDesignOrder fit{.name = "Close survey", .hull = ShipHullType::Scout,
        .components = {ShipComponentType::FuelMizer, ShipComponentType::ShipFittingScanner},
        .placements = fitting.designs.front().placements};
    for (const bool draft : {false, true}) {
        TurnOrderFileData packet{host.campaignId, state.turn, host.turnToken, {1, {fit}}, {"Design close survey"},
            draft ? std::optional<std::uint32_t>{2} : std::nullopt};
        QBuffer bytes;
        QString error;
        assert(bytes.open(QIODevice::ReadWrite) && write_turn_orders(bytes, packet, error) && bytes.seek(0));
        TurnOrderFileData read;
        assert(read_turn_orders(bytes, read, error));
        assert(read.networkOrdersRevision == packet.networkOrdersRevision);
        const auto& design = std::get<CreateShipDesignOrder>(read.orders.orders.front());
        assert(design.components == fit.components && design.placements == fit.placements);
    }
}

void countermeasure_array_survives_design_and_order_serialization()
{
    SaveGameData host;
    host.campaignId = 301;
    host.turnToken = 17;
    host.state = make_demo_game();
    host.pendingOrders.player = 1;
    const std::vector components{ShipComponentType::FuelMizer, ShipComponentType::RhinoScanner,
        ShipComponentType::CountermeasureArray};
    const auto placements = autoplace_ship_components(ShipHullType::Frigate, components);
    assert(placements.size() == components.size());
    host.state.shipDesigns.push_back({100, 1, "Protected survey", ShipHullType::Frigate, components, placements});
    host.state.nextShipDesignId = 101;
    QBuffer bytes;
    QString error;
    assert(bytes.open(QIODevice::ReadWrite) && write_save_game(bytes, host, error) && bytes.seek(0));
    SaveGameData loaded;
    assert(read_save_game(bytes, loaded, error));
    assert(find_ship_design(loaded.state, 100)->placements == placements);
    const CreateShipDesignOrder fit{"Protected survey II", ShipHullType::Frigate, components, placements};
    const TurnOrderFileData draft{host.campaignId, host.state.turn, host.turnToken, {1, {fit}},
        {"Protected survey II"}, 7};
    QBuffer orders;
    assert(orders.open(QIODevice::ReadWrite) && write_turn_orders(orders, draft, error) && orders.seek(0));
    TurnOrderFileData read;
    assert(read_turn_orders(orders, read, error) && read.networkOrdersRevision == 7);
    assert(std::get<CreateShipDesignOrder>(read.orders.orders.front()).placements == placements);
}

void long_campaign_archive_round_trips_and_failed_replacement_keeps_the_save()
{
    QTemporaryDir directory;
    assert(directory.isValid());
    const auto path = directory.filePath("archive.suns");
    QString error;
    constexpr std::size_t count = 100'001;
    {
        SaveGameData host;
        host.mode = SessionMode::Host;
        host.state = make_demo_game();
        host.campaignId = 42;
        host.pendingOrders.player = 1;
        auto tokens = new_turn_exchange_tokens(host.state, host.mode, host.pendingOrders.player);
        host.playerTokens = std::move(tokens.players);
        host.turnToken = tokens.local;
        host.strategicMessages.resize(count);
        host.readStrategicMessageIds.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            auto& event = host.strategicMessages[i];
            event.id = i + 1;
            event.recipient = 1;
            event.turn = event.observedTurn = 1;
            host.readStrategicMessageIds.push_back(event.id);
        }
        auto& last = host.strategicMessages.back();
        last.kind = GameEventKind::EmissionDetected;
        last.emission = EmissionObservation{1, SignalChannel::Slow};
        assert(write_save_game_file(path, host, error));

        // A declined replacement must leave the last playable year on disk.
        host.strategicMessages.clear();
        host.readStrategicMessageIds.resize(1'000'001);
        assert(!write_save_game_file(path, host, error));
        assert(!error.isEmpty());
    }
    SaveGameData loaded;
    assert(read_save_game_file(path, loaded, error));
    assert(loaded.strategicMessages.size() == count);
    assert(loaded.readStrategicMessageIds.size() == count);
    for (std::size_t i = 0; i < count; ++i) {
        assert(loaded.strategicMessages[i].id == i + 1);
        assert(loaded.readStrategicMessageIds[i] == i + 1);
    }
    assert(loaded.strategicMessages.back().emission);
    assert(loaded.strategicMessages.back().emission->channel == SignalChannel::Slow);
}

int main()
{
    mini_six_evidence_and_fitting_orders_round_trip();
    transient_echo_round_trips_before_and_after_expiry();
    countermeasure_array_survives_design_and_order_serialization();
    remote_production_warning_state_stays_on_the_host();
    long_campaign_archive_round_trips_and_failed_replacement_keeps_the_save();
    scheduled_gate_routes_round_trip_pending_packets_and_private_evidence();
    legacy_conquest_with_surviving_station_round_trips();
    blocked_landing_packets_and_messages_round_trip();
    survey_snapshots_round_trip_and_keep_hidden_terraforming_private();
    deep_space_outposts_round_trip_and_hide_unreceived_state();
    v81_campaigns_migrate_without_deployed_outposts();
    specialist_gate_fits_and_manifests_round_trip();
    v80_generalist_campaigns_keep_finite_gates();
    interstellar_medium_round_trip_and_player_isolation();
    v79_campaigns_retain_uniform_medium();
    unknown_objects_and_expeditions_round_trip();
    v78_hosts_seed_unknown_objects_once_and_player_turns_keep_them_hidden();
    contamination_and_dated_aftermath_round_trip();
    v77_reconstruction_saves_default_to_no_contamination();
    planetary_war_damage_and_reconstruction_round_trip();
    emission_pulses_and_dated_reports_round_trip();
    delivered_emission_evidence_survives_an_old_host_save();
    decoy_program_and_consumed_probe_round_trip();
    refined_emission_archive_retains_distinct_areas();
    reconnaissance_and_programs_round_trip();
    area_jammer_round_trips_in_host_and_player_turns();
    stargate_orders_round_trip();
    stations_defenses_and_orders_round_trip();
    operational_losses_round_trip_and_player_isolation();
    space_battle_round_trip();
    equipment_catalog_round_trip();
    terraforming_and_automation_round_trip();
    mining_robots_round_trip_and_version_boundaries();
    scanners_round_trip_and_version_boundaries();
    stars_hulls_round_trip_and_previous_format_migration();
    stars_propulsion_and_access_round_trip();
    round_trip_preserves_communications_and_planning();
    turn_order_file_round_trip_preserves_envelope_and_orders();
    wormholes_round_trip_and_keep_player_exports_private();
    pre_wormhole_formats_remain_readable();
    moving_transit_outcomes_have_identical_undelivered_packets();
    high_warp_component_round_trips();
    heavy_transport_round_trips();
    old_format_is_rejected_cleanly();
    population_migration_and_clear_orders();
    cancellation_round_trips_in_save_and_turn_packet();
    planetary_radars_round_trip_and_keep_queued_bootstrap();
    colony_programs_round_trip_without_mutable_template_lookups();
    std::cout << "save game tests passed\n";
    return 0;
}
