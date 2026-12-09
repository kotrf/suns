#include "main_window.hpp"
#include "route_program_dock.hpp"
#include "save_game.hpp"
#include "suns/communications.hpp"
#include "suns/strategic_operations.hpp"
#include "native_orbital_fixture.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QLabel>
#include <QListWidget>
#include <QGraphicsTextItem>
#include <QGraphicsLineItem>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTreeWidget>
#include <algorithm>
#include <cassert>
#include <cmath>

namespace suns {
struct MainWindowTestAccess {
    static bool load(MainWindow& w, const QString& path) { return w.loadGameFromPath(path); }
    static void install(MainWindow& w, const GameState& s, StarId star = 2) {
        w.state_ = s; w.pendingOrders_ = {1, {}}; w.pendingDescriptions_.clear();
        w.selection_.fleet = 1; w.selection_.star = star;
        w.rebuildScene(); emit w.routeProgramContextChanged(true);
    }
    static PlayerOrders orders(const MainWindow& w) { return w.pendingOrders_; }
    static QStringList descriptions(const MainWindow& w) { return w.pendingDescriptions_; }
    static QString fleetSummary(const MainWindow& w) { return w.selectedFleetPanelSummary(); }
    static QString planetSummary(const MainWindow& w) { return w.selectedPlanetPanelSummary(); }
    static void installReport(MainWindow& w, const GameState& s, const GameEvent& report) {
        install(w, s); w.selection_ = {}; w.resetTurnMessages(); w.appendTurnMessages({report});
        w.view_->setSceneRect(-1'000, -1'000, 2'000, 2'000);
        w.view_->resetTransform(); w.view_->scale(4, 4);
    }
    static QPointF mapCenter(const MainWindow& w) { return w.view_->mapToScene(w.view_->viewport()->rect().center()); }
    static std::optional<FleetId> selectedFleet(const MainWindow& w) { return w.selection_.fleet; }
    static const GameEvent& report(const MainWindow& w) { return w.turnMessages_.front(); }
};
}

namespace {
using namespace suns;
void settle() { QApplication::processEvents(); QApplication::processEvents(); }
QString workStatus(const MainWindow& window) {
    const auto* label = window.findChild<QLabel*>("routeWorkStatus");
    assert(label && label->isHidden() == label->text().isEmpty());
    return label->text();
}
GameState fixture(double distance = 10, bool inOrbit = true) {
    auto s = make_demo_game();
    s.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Construction)] = 2;
    s.players.front().technology.levels[static_cast<std::size_t>(ResearchField::Electronics)] = 1;
    s.shipDesigns.push_back({90, 1, "Test miner", ShipHullType::MiniMiner,
        {ShipComponentType::QuickJump5, ShipComponentType::RoboMiniMiner}});
    auto& p = s.planets[1]; p.owner = 0; p.population = 0; p.minerals = {};
    p.observedConcentration = MineralCargo{100, 50, 25};
    s.stars[1].position = {distance, 0};
    auto& f = s.fleets.front(); f.design = 90; f.ships = {{90, 1}};
    f.position = inOrbit ? s.stars[1].position : s.stars[0].position;
    f.destination.reset(); f.waypointQueue.clear(); f.pendingCommands.clear();
    f.task = FleetTask::None; f.fuel = fleet_fuel_capacity(s, f);
    f.electronics = {EmissionMode::Passive, 0};
    f.telemetry = {}; f.telemetry.observedTurn = s.turn; f.telemetry.position = f.position;
    f.telemetry.ships = f.ships; f.telemetry.fuel = f.fuel; f.telemetry.warp = f.warp;
    f.telemetry.electronics = f.electronics;
    set_survey_level(s, 1, 2, SurveyLevel::OrbitalSurvey, s.turn);
    return s;
}
const Fleet& miner(const GameState& s) {
    return *std::find_if(s.fleets.begin(), s.fleets.end(), [](const auto& f) { return f.id == 1; });
}
void chooseMining(MainWindow& w) {
    auto* combo = w.findChild<QComboBox*>("routeArrivalActionCombo"); assert(combo);
    combo->setCurrentIndex(combo->findData(int(FleetArrivalActionKind::RemoteMining))); settle();
}
void mining_report_points_to_its_world()
{
    auto state = test::native_orbital_miner_fixture();
    state.stars[1].position = {20, 25};
    state.planets[1].observedConcentration = MineralCargo{100, 50, 25};
    auto& fleet = state.fleets.front(); fleet.position = {20, 25}; fleet.task = FleetTask::RemoteMining;
    fleet.telemetry = {}; fleet.telemetry = confirmed_fleet_telemetry(state, fleet);
    const auto mining = TurnProcessor{}.process_with_events(state, {});
    const auto report = std::find_if(mining.events.begin(), mining.events.end(), [](const auto& e) { return e.kind == GameEventKind::RemoteMiningOutput; });
    assert(report != mining.events.end() && report->fleet == 1 && report->star == 2);
    auto moved = TurnProcessor{}.process(mining.state, {{1, {MoveFleetOrder{1, {60, 25}, 5}}}});
    moved = TurnProcessor{}.process(moved, {});
    assert(same_position(moved.fleets.front().position, {60, 25}));
    MainWindow window; attachRouteProgramDock(window); window.installUiPolish(); window.installTurnMessages();
    window.resize(1'100, 800); window.show(); settle();
    MainWindowTestAccess::installReport(window, moved, *report); settle();
    auto* list = window.findChild<QListWidget*>("turnMessagesList");
    auto* button = window.findChild<QPushButton*>("showTurnMessageOnMap");
    assert(list && list->count() == 1 && button); list->setCurrentRow(0); button->click(); settle();
    const auto body = window.findChild<QTextBrowser*>("turnMessageBody")->toPlainText();
    assert(body.contains("Remote mining at") && body.contains("world's mineral stockpile"));
    const auto center = MainWindowTestAccess::mapCenter(window);
    assert(std::hypot(center.x()-20, center.y()-25) < 1);
    assert(MainWindowTestAccess::report(window).fleet == 1);
    auto withoutStar = *report; withoutStar.star = 0;
    MainWindowTestAccess::installReport(window, moved, withoutStar); settle();
    list->setCurrentRow(0); button->click(); settle();
    const auto fallback = MainWindowTestAccess::mapCenter(window);
    assert(std::hypot(fallback.x()-20, fallback.y()-25) < 1);
    auto arrival = *report; arrival.kind = GameEventKind::FleetArrived;
    MainWindowTestAccess::installReport(window, moved, arrival); settle();
    list->setCurrentRow(0); button->click(); settle();
    const auto fleetCenter = MainWindowTestAccess::mapCenter(window);
    assert(std::hypot(fleetCenter.x()-60, fleetCenter.y()-25) < 1);
    assert(MainWindowTestAccess::selectedFleet(window) == std::optional<FleetId>{1});
}
void nativeOrbitalMining(MainWindow& w)
{
    auto s = test::native_orbital_miner_fixture();
    MainWindowTestAccess::install(w, s, 1); settle(); chooseMining(w);
    auto* here = w.findChild<QPushButton*>("routeWorkHereButton"); assert(here);
    here->click(); settle();
    auto orders = MainWindowTestAccess::orders(w);
    assert(orders.orders.size() == 1 && std::holds_alternative<SetRemoteMiningOrder>(orders.orders.front()));
    const auto active = TurnProcessor{}.process(s, {orders});
    assert(active.planets.front().minerals.ironium + active.planets.front().nativeOrbit.mineralUnitsPaid == 108);
    MainWindowTestAccess::install(w, active, 1); settle();
    assert(MainWindowTestAccess::planetSummary(w).contains("Remote mining estimate — I 8.00"));
    if (QApplication::arguments().contains("--capture")) { w.show(); settle(); w.grab().save("/tmp/suns-owned-native-mining.png"); }
    auto route = s; route.fleets.front().position = {-25, 0}; route.fleets.front().telemetry.position = {-25, 0};
    MainWindowTestAccess::install(w, route, 1); settle();
    assert(w.appendSelectedStarWaypoint(5, {FleetArrivalActionKind::RemoteMining}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {FleetArrivalActionKind::RemoteMining}));

    // A hidden replacement by an enemy surface colony does not change HQ's
    // admission or displayed rate until new observations arrive. Execution
    // checks the real ownership and rejects the work at the hostile world.
    auto hidden = s; hidden.players.push_back({2, "Other"});
    destroy_native_orbital_population(hidden, hidden.orbitalStations.front().id);
    hidden.orbitalStations.clear(); hidden.planets.front().owner = 2; hidden.planets.front().population = 25'000;
    hidden.fleets.front().telemetry.task = FleetTask::RemoteMining;
    MainWindowTestAccess::install(w, hidden, 1); settle();
    assert(MainWindowTestAccess::fleetSummary(w).contains("I 8.00"));
    assert(w.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
    auto denied = TurnProcessor{}.process(hidden, {MainWindowTestAccess::orders(w)});
    assert(denied.fleets.front().task == FleetTask::None);
    assert(denied.players.front().history.back().remoteExtraction.ironium == 0);
    auto hiddenRoute = hidden; hiddenRoute.fleets.front().position = {-25, 0};
    hiddenRoute.fleets.front().telemetry.position = {-25, 0}; hiddenRoute.fleets.front().telemetry.task = FleetTask::None;
    MainWindowTestAccess::install(w, hiddenRoute, 1); settle();
    assert(w.appendSelectedStarWaypoint(5, {FleetArrivalActionKind::RemoteMining}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {FleetArrivalActionKind::RemoteMining}));
    set_survey_level(hidden, 1, 1, SurveyLevel::DeepSurvey, hidden.turn);
    MainWindowTestAccess::install(w, hidden, 1); settle();
    assert(!w.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
    assert(!w.appendSelectedStarWaypoint(5, {FleetArrivalActionKind::RemoteMining}));
}

void stopThenMineCancelsSentNavigation(MainWindow& w) {
    // An old six-year packet remains in flight when a scheduled relay resumes
    // transmission and suddenly makes new commands instantaneous.
    auto s = fixture(800);
    s.fleets[0].electronics = {}; s.fleets[0].telemetry.electronics = {};
    s.players[0].technology.levels[static_cast<std::size_t>(ResearchField::Electronics)] = 24;
    s.shipDesigns.push_back({91, 1, "Resume relay", ShipHullType::Scout,
        {ShipComponentType::QuickJump5, ShipComponentType::PeerlessScanner}});
    auto relay = s.fleets.front(); relay.id = 2; relay.design = 91; relay.ships = {{91, 1}};
    relay.position = {400, 0}; relay.electronics = {EmissionMode::RadioSilence, s.turn + 1};
    relay.fuel = fleet_fuel_capacity(s, relay); relay.telemetry.position = relay.position;
    relay.telemetry.ships = relay.ships; relay.telemetry.fuel = relay.fuel;
    relay.telemetry.electronics = relay.electronics;
    s.fleets.push_back(relay); s.nextFleetId = 3;
    const auto delay = communication_delay_turns(s, 1, miner(s).position);
    assert(delay == 6);
    const TurnProcessor processor;
    auto boundary = processor.process(s, {{1, {MoveFleetOrder{1, {1000, 0}, 5}}}});
    assert(boundary.turn == s.turn + 1 && communication_delay_turns(boundary, 1, miner(boundary).position) == 0);
    assert(!miner(boundary).destination && miner(boundary).pendingCommands.size() == 1);
    const auto oldDelivery = miner(boundary).pendingCommands.front().deliveryTurn;
    assert(oldDelivery == s.turn + delay);

    assert(same_position(fleet_player_view(boundary, miner(boundary)).position, s.stars[1].position));
    assert(known_planet_owner(boundary, 1, boundary.planets[1].id) == std::optional<PlayerId>{0});
    MainWindowTestAccess::install(w, boundary); settle();
    auto* stop = w.findChild<QPushButton*>("routeStopButton"); assert(stop);
    auto* here = w.findChild<QPushButton*>("routeWorkHereButton"); assert(here);
    stop->click(); settle(); chooseMining(w); here->click(); settle();
    const auto orders = MainWindowTestAccess::orders(w);
    assert(orders.orders.size() == 2);
    assert(w.selectedFleetRouteProgramPolyline().size() < 2);
    auto started = processor.process(boundary, {orders});
    assert(miner(started).task == FleetTask::RemoteMining && !miner(started).destination);
    assert(miner(started).pendingCommands.empty());
    assert(workStatus(w) == "Queued work · Remote mining");
    for (; started.turn <= oldDelivery + 2; started = processor.process(started, {})) {
        assert(same_position(miner(started).position, s.stars[1].position));
        assert(miner(started).task == FleetTask::RemoteMining && !miner(started).destination);
        assert(miner(started).electronics.mode == EmissionMode::Standard);
        assert(started.planets[1].minerals.ironium > 0);
    }

    // Control: dropping Stop reproduces the original failure beyond the old
    // delivery boundary, despite successful mining in the intervening years.
    auto droppedStop = processor.process(boundary, {{1, {SetRemoteMiningOrder{1, true}}}});
    while (droppedStop.turn <= oldDelivery) droppedStop = processor.process(droppedStop, {});
    assert(!same_position(miner(droppedStop).position, s.stars[1].position));
    assert(miner(droppedStop).task == FleetTask::None);

    // A Stop already sent on the old slow link must not arrive later and
    // cancel the new work either. Start reissues its cancellation first.
    MoveFleetOrder stopOrder{1, s.stars[1].position, 5}; stopOrder.clearRoute = true;
    auto stopping = processor.process(s, {{1, {MoveFleetOrder{1, {1000, 0}, 5}, stopOrder}}});
    assert(miner(stopping).pendingCommands.size() == 2);
    MainWindowTestAccess::install(w, stopping); settle(); chooseMining(w); here->click(); settle();
    auto resumed = processor.process(stopping, {MainWindowTestAccess::orders(w)});
    assert(miner(resumed).pendingCommands.empty());
    for (; resumed.turn <= oldDelivery + 2; resumed = processor.process(resumed, {})) {
        assert(miner(resumed).task == FleetTask::RemoteMining && !miner(resumed).destination);
        assert(same_position(miner(resumed).position, s.stars[1].position));
    }

    // Last-click Stop still cancels both new mining intent and old traffic.
    MainWindowTestAccess::install(w, boundary); settle(); stop->click(); settle();
    chooseMining(w); here->click(); settle(); stop->click(); settle();
    const auto stoppedOrders = MainWindowTestAccess::orders(w);
    assert(stoppedOrders.orders.size() == 1 && std::get<MoveFleetOrder>(stoppedOrders.orders[0]).clearRoute);
    auto stopped = processor.process(boundary, {stoppedOrders});
    for (; stopped.turn <= oldDelivery + 2; stopped = processor.process(stopped, {})) {
        assert(miner(stopped).task == FleetTask::None && !miner(stopped).destination);
        assert(miner(stopped).pendingCommands.empty());
        assert(same_position(miner(stopped).position, s.stars[1].position));
    }
}
}

int main(int argc, char** argv) {
    QApplication app(argc, argv); QTemporaryDir dir; assert(dir.isValid());
    QCoreApplication::setOrganizationName("SunsRemoteMiningEditorTests");
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, dir.path());
    MainWindow w; attachRouteProgramDock(w);
    auto* here = w.findChild<QPushButton*>("routeWorkHereButton"); assert(here);
    auto* tree = w.findChild<QTreeWidget*>("routeProgramQueue"); assert(tree);
    const TurnProcessor processor;

    // The real button submits a native task, creates no waypoint, and mines on
    // the next annual mining phase with no extra stationary "arrival" year.
    auto s = fixture(); assert(communication_delay_turns(s, 1, miner(s).position) == 0);
    MainWindowTestAccess::install(w, s); settle(); chooseMining(w); here->click(); settle();
    auto orders = MainWindowTestAccess::orders(w);
    assert(orders.orders.size() == 1 && std::holds_alternative<SetRemoteMiningOrder>(orders.orders[0]));
    assert(std::get<SetRemoteMiningOrder>(orders.orders[0]).enabled);
    assert(tree->topLevelItemCount() == 0 && w.selectedFleetRouteProgramPolyline().size() < 2);
    assert(workStatus(w) == "Queued work · Remote mining");
    auto next = processor.process(s, {orders});
    assert(miner(next).task == FleetTask::RemoteMining && !miner(next).destination);
    assert(next.planets[1].minerals.ironium == 4 && next.planets[1].minerals.boranium == 2);
    assert(mineral_cargo_mass(miner(next).minerals) == 0);
    assert(miner(next).electronics.mode == EmissionMode::Passive);
    next = processor.process(next, {}); assert(next.planets[1].minerals.ironium == 8);

    // Repeated clicks replace intent. Stop -> Start -> Stop -> Start must honor
    // the last action even when Stop had occupied an earlier order slot.
    here->click(); settle(); assert(MainWindowTestAccess::orders(w).orders.size() == 1);
    assert(w.clearSelectedFleetRouteProgram());
    next = processor.process(s, {MainWindowTestAccess::orders(w)});
    assert(miner(next).task == FleetTask::None && next.planets[1].minerals.ironium == 0);
    assert(w.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
    assert(w.clearSelectedFleetRouteProgram());
    assert(w.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
    orders = MainWindowTestAccess::orders(w);
    assert(orders.orders.size() == 2 && std::get<MoveFleetOrder>(orders.orders[0]).clearRoute);
    assert(std::holds_alternative<SetRemoteMiningOrder>(orders.orders[1]));
    assert(workStatus(w) == "Queued work · Remote mining");
    assert(processor.process(s, {orders}).planets[1].minerals.ironium == 4);

    // Existing save/order serialization carries the UI's actual native order.
    TurnOrderFileData packet; packet.campaignId = 1; packet.turn = s.turn; packet.turnToken = 1;
    packet.orders = orders; packet.descriptions = MainWindowTestAccess::descriptions(w);
    assert(packet.descriptions.size() == int(orders.orders.size()));
    QString error; const auto path = dir.filePath("mining.sunsorders");
    assert(write_turn_order_file(path, packet, error)); TurnOrderFileData restored;
    assert(read_turn_order_file(path, restored, error));
    assert(processor.process(s, {restored.orders}).planets[1].minerals.ironium == 4);

    // The dropdown alone is a draft; Add waypoint stores its arrival action.
    s = fixture(10, false);
    s.fleets.front().electronics = {};
    s.fleets.front().telemetry.electronics = {};
    MainWindowTestAccess::install(w, s); settle(); chooseMining(w);
    auto* add = w.findChild<QPushButton*>("routeAddButton"); assert(add);
    auto* destinations = w.findChild<QComboBox*>("routeDestinationCombo"); assert(destinations);
    const auto destinationIndex = destinations->findData(2u, Qt::UserRole + 1);
    assert(destinationIndex >= 0 && destinations->itemData(destinationIndex).toInt() == 1);
    destinations->setCurrentIndex(destinationIndex); settle(); assert(add->isEnabled());
    add->click(); settle(); orders = MainWindowTestAccess::orders(w);
    assert(orders.orders.size() == 1);
    assert(std::get<MoveFleetOrder>(orders.orders[0]).arrivalAction.kind == FleetArrivalActionKind::RemoteMining);
    assert(tree->topLevelItemCount() == 1 && workStatus(w).isEmpty());
    next = processor.process(s, {orders});
    for (int turn = 0; turn < 20 && miner(next).task != FleetTask::RemoteMining; ++turn)
        next = processor.process(next, {});
    assert(miner(next).task == FleetTask::RemoteMining && same_position(miner(next).position, s.stars[1].position));
    assert(next.planets[1].minerals.ironium == 0); // Travel does not grant a mining year.
    // Route geometry remains visible and mouse-transparent, without map numbers.
    int routeSegments = 0;
    for (auto* item : w.routeProgramScene()->items()) {
        if (!item->data(73).toBool()) continue;
        assert(!dynamic_cast<QGraphicsTextItem*>(item));
        if (dynamic_cast<QGraphicsLineItem*>(item)) ++routeSegments;
        assert(item->acceptedMouseButtons() == Qt::NoButton);
    }
    assert(routeSegments == 1);

    // The action remains visible after its waypoint is consumed, and through
    // subsequent mining years. Draft travel and Stop leave that report intact.
    MainWindowTestAccess::install(w, next, 1); settle();
    assert(tree->topLevelItemCount() == 0 && workStatus(w) == "Active order · Remote mining");
    next = processor.process(next, {});
    MainWindowTestAccess::install(w, next, 1); settle();
    assert(next.planets[1].minerals.ironium == 4 && workStatus(w) == "Active order · Remote mining");
    assert(w.appendSelectedStarWaypoint(5, {})); settle();
    assert(tree->topLevelItemCount() == 1 && workStatus(w) == "Active order · Remote mining");
    assert(w.clearSelectedFleetRouteProgram()); settle();
    assert(tree->topLevelItemCount() == 0);
    assert(workStatus(w) == "Active order · Remote mining\nStop queued for End Turn");
    next = processor.process(next, {MainWindowTestAccess::orders(w)});
    MainWindowTestAccess::install(w, next); settle();
    assert(miner(next).task == FleetTask::None && workStatus(w).isEmpty());

    // Editing an existing leg also preserves mining through command delay.
    s = fixture(410, false); s.fleets[0].position = {400, 0}; s.fleets[0].telemetry.position = {400, 0};
    assert(communication_delay_turns(s, 1, miner(s).position) > 1);
    MainWindowTestAccess::install(w, s); settle();
    assert(w.appendSelectedStarWaypoint(5, {}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {FleetArrivalActionKind::RemoteMining}));
    next = processor.process(s, {MainWindowTestAccess::orders(w)});
    assert(miner(next).task == FleetTask::None && !miner(next).pendingCommands.empty());
    for (int turn = 0; turn < 30 && miner(next).task != FleetTask::RemoteMining; ++turn)
        next = processor.process(next, {});
    assert(miner(next).task == FleetTask::RemoteMining && next.planets[1].minerals.ironium == 0);
    assert(processor.process(next, {}).planets[1].minerals.ironium == 4);

    // A remote stationary command waits for physical delivery; no forecast or
    // direct mutation starts it early. It still works with passive emissions.
    MainWindow player;
    attachRouteProgramDock(player);
    const auto playerTurnPath = dir.filePath("miner.sunsturn");
    const auto hostPath = dir.filePath("miner-host.suns");
    const auto openPlayerTurn = [&](const GameState& boundary, bool awaitingReport = true) {
        SaveGameData host;
        host.mode = SessionMode::Host;
        host.campaignId = 1;
        host.turnToken = 1;
        host.playerTokens = {{1, 1}};
        host.state = boundary;
        host.pendingOrders = {1, {}};
        assert(submit_electronics_command(host.state, 1, 1, {}));
        QString saveError;
        assert(write_save_game_file(hostPath, host, saveError));
        SaveGameData restored;
        assert(read_save_game_file(hostPath, restored, saveError));
        const auto packet = make_player_turn(restored, 1);
        const auto& exported = miner(packet.state);
        assert(exported.task == miner(boundary).telemetry.task && exported.telemetryInTransit.empty());
        assert(exported.pendingCommands.empty());
        assert(bool(unconfirmed_fleet_program(packet.state, exported)) == awaitingReport);
        assert(write_save_game_file(playerTurnPath, packet, saveError));
        assert(MainWindowTestAccess::load(player, playerTurnPath));
        settle();
        QFile file(playerTurnPath);
        assert(file.open(QIODevice::ReadOnly));
        return file.readAll();
    };
    s = fixture(1000); const auto delay = communication_delay_turns(s, 1, miner(s).position); assert(delay > 1);
    MainWindowTestAccess::install(w, s); settle(); chooseMining(w); here->click(); settle();
    const auto startMining = MainWindowTestAccess::orders(w);
    auto farther = s;
    farther.fleets.front().position = {2'000, 0}; // The physical position has not been reported.
    assert(communication_delay_turns(farther, 1, miner(farther).position) > delay);
    next = processor.process(s, {startMining});
    farther = processor.process(farther, {startMining});
    assert(miner(next).task == FleetTask::None && !miner(next).pendingCommands.empty());
    assert(next.planets[1].minerals.ironium == 0);
    MainWindowTestAccess::install(w, next); settle();
    assert(workStatus(w) == "Work order sent · Remote mining");
    openPlayerTurn(next);
    assert(workStatus(player) == workStatus(w));
    for (int turn = 0; turn < 30 && miner(next).task != FleetTask::RemoteMining; ++turn) {
        assert(next.planets[1].minerals.ironium == 0);
        next = processor.process(next, {});
        farther = processor.process(farther, {});
    }
    // Commands arriving at the new planning boundary do not rewrite the
    // elapsed year. The next mining phase produces normally.
    assert(miner(next).task == FleetTask::RemoteMining && next.planets[1].minerals.ironium == 0);
    assert(processor.process(next, {}).planets[1].minerals.ironium == 4);
    MainWindowTestAccess::install(w, next); settle();
    assert(miner(next).telemetry.task == FleetTask::None && workStatus(w) == "Work order sent · Remote mining");
    assert(miner(next).pendingCommands.empty() && !miner(farther).pendingCommands.empty());
    const auto receivedFromNearer = openPlayerTurn(next);
    const auto receivedFromFarther = openPlayerTurn(farther);
    assert(workStatus(player) == workStatus(w) && receivedFromNearer == receivedFromFarther);
    // Passive mining continues, and its status reaches the player after the
    // radio resumes and the resulting telemetry packet makes the trip back.
    next = processor.process(next, {{1, {SetFleetElectronicsOrder{1, {}}}}});
    for (int turn = 0; turn < 30 && miner(next).telemetry.task != FleetTask::RemoteMining; ++turn)
        next = processor.process(next, {});
    const auto reportedYear = miner(next).telemetry.observedTurn;
    assert(miner(next).telemetry.task == FleetTask::RemoteMining && reportedYear < next.turn);
    MainWindowTestAccess::install(w, next); settle();
    assert(workStatus(w) == QString("Last reported order (year %1) · Remote mining").arg(qulonglong(reportedYear)));
    assert(w.clearSelectedFleetRouteProgram()); settle();
    next = processor.process(next, {MainWindowTestAccess::orders(w)});
    MainWindowTestAccess::install(w, next); settle();
    assert(workStatus(w).startsWith("Last reported order") && workStatus(w).endsWith("Stop sent · awaiting report"));
    openPlayerTurn(next);
    assert(workStatus(player) == workStatus(w));
    // Starting again before delivery resends the outstanding Stop ahead of
    // the new task, including when the order is drafted from a personal file.
    assert(player.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
    const auto restart = MainWindowTestAccess::orders(player);
    assert(restart.orders.size() == 2 && std::get<MoveFleetOrder>(restart.orders.front()).clearRoute);
    assert(std::get<SetRemoteMiningOrder>(restart.orders.back()).enabled);
    for (int turn = 0; turn < 30 && miner(next).task != FleetTask::None; ++turn)
        next = processor.process(next, {});
    assert(miner(next).task == FleetTask::None && miner(next).telemetry.task == FleetTask::RemoteMining);
    openPlayerTurn(next);
    assert(workStatus(player).endsWith("Stop sent · awaiting report"));
    for (int turn = 0; turn < 30 && miner(next).telemetry.task != FleetTask::None; ++turn)
        next = processor.process(next, {});
    assert(miner(next).telemetry.task == FleetTask::None);
    openPlayerTurn(next, false);
    assert(workStatus(player).isEmpty());

    // Reject unsupported hulls, owned/unknown worlds, deep space and a moving
    // fleet even after a Stop has been queued, without staging invalid orders.
    for (int kind = 0; kind < 5; ++kind) {
        auto bad = fixture(); auto& f = bad.fleets.front();
        if (kind == 0) { f.design = 1; f.ships = {{1, 1}}; f.telemetry.ships = f.ships; }
        if (kind == 1) { bad.planets[1].owner = 1; set_survey_level(bad, 1, 2, SurveyLevel::OrbitalSurvey, bad.turn); }
        if (kind == 2) { bad.players[0].surveyKnowledge.clear(); bad.players[0].surveyedStars.clear(); }
        if (kind == 3) { f.position = {300, 300}; f.telemetry.position = f.position; }
        if (kind == 4) { f.destination = Position{30, 0}; f.telemetry.destination = f.destination; }
        MainWindowTestAccess::install(w, bad); settle();
        if (kind == 4) assert(w.clearSelectedFleetRouteProgram());
        const auto count = MainWindowTestAccess::orders(w).orders.size();
        assert(!w.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
        assert(MainWindowTestAccess::orders(w).orders.size() == count);
    }

    // Admission uses received ownership, not a host-only change since the
    // survey. The real host still validates physical ownership on delivery.
    auto hidden = fixture(); hidden.players.push_back({2, "Other"}); hidden.planets[1].owner = 2;
    assert(known_planet_owner(hidden, 1, hidden.planets[1].id) == std::optional<PlayerId>{0});
    MainWindowTestAccess::install(w, hidden); settle();
    assert(w.startSelectedFleetWorkHere({FleetArrivalActionKind::RemoteMining}));
    assert(processor.process(hidden, {MainWindowTestAccess::orders(w)}).planets[1].minerals.ironium == 0);
    hidden = fixture(10, false); hidden.players.push_back({2, "Other"}); hidden.planets[1].owner = 2;
    MainWindowTestAccess::install(w, hidden); settle();
    assert(w.appendSelectedStarWaypoint(5, {FleetArrivalActionKind::RemoteMining}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {}));
    assert(w.setSelectedFleetRouteProgramLegAction(0, {FleetArrivalActionKind::RemoteMining}));

    for (const auto owner : {PlayerId{1}, PlayerId{2}}) {
        auto colony = fixture(10, false); colony.players.push_back({2, "Other"});
        colony.planets[1].owner = owner;
        set_survey_level(colony, 1, 2, SurveyLevel::OrbitalSurvey, colony.turn);
        MainWindowTestAccess::install(w, colony); settle();
        assert(!w.appendSelectedStarWaypoint(5, {FleetArrivalActionKind::RemoteMining}));
        assert(w.appendSelectedStarWaypoint(5, {}));
        assert(!w.setSelectedFleetRouteProgramLegAction(0, {FleetArrivalActionKind::RemoteMining}));
    }

    // Unknown ownership may be attempted on arrival, with the host deciding
    // from physical truth then. Changing hidden ownership cannot change UI
    // admission, either when appending or when editing a pre-existing leg.
    for (const auto owner : {PlayerId{0}, PlayerId{2}}) {
        auto unknown = fixture(10, false); unknown.players.push_back({2, "Other"});
        unknown.planets[1].owner = owner;
        unknown.players[0].surveyKnowledge.clear(); unknown.players[0].surveyedStars.clear();
        MainWindowTestAccess::install(w, unknown); settle();
        assert(w.appendSelectedStarWaypoint(5, {FleetArrivalActionKind::RemoteMining}));
        assert(w.setSelectedFleetRouteProgramLegAction(0, {}));
        assert(w.setSelectedFleetRouteProgramLegAction(0, {FleetArrivalActionKind::RemoteMining}));
    }
    stopThenMineCancelsSentNavigation(w);
    nativeOrbitalMining(w);
    mining_report_points_to_its_world();
}
