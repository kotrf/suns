#include "main_window.hpp"
#include "route_program_dock.hpp"
#include "suns/stations.hpp"
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <cassert>

namespace suns {
struct MainWindowTestAccess {
    static void install(MainWindow& w, bool specialist) {
        w.state_ = make_demo_game(); w.state_.stars.resize(2); w.state_.planets.resize(2);
        auto& p = w.state_.players[0]; p.technology.levels.fill(26);
        p.race.primaryTrait = specialist ? PrimaryRaceTrait::StargateSpecialist : PrimaryRaceTrait::Generalist;
        w.state_.stars[1].position = {5000, 0};
        w.state_.planets[1].owner = 1; w.state_.planets[1].population = 100'000;
        w.state_.planets[1].radar = PlanetaryRadarLevel::Full;
        w.state_.orbitalStations.clear();
        for (auto id : {1U, 2U}) w.state_.orbitalStations.push_back({id, 1, id, "Infinity gate",
            OrbitalStationHullType::Fortress, {OrbitalStationModule::Shipyard}, {ShipComponentType::InfinityStargate}});
        w.state_.nextOrbitalStationId = 3;
        for(const auto& planet:w.state_.planets)set_survey_level(w.state_,1,planet.star,SurveyLevel::DeepSurvey,w.state_.turn);
        auto& f = w.state_.fleets[0]; f.design = kColonyShipDesignId; f.ships = {{kColonyShipDesignId, 1}};
        f.colonists = 1000; f.telemetry.colonists = 1000; f.telemetry.ships = f.ships;
        w.pendingOrders_ = {1, {}}; w.pendingDescriptions_.clear();
        w.selection_.fleet = 1; w.selection_.star = 1; w.rebuildScene();
    }
    static const std::vector<Order>& orders(const MainWindow& w) { return w.pendingOrders_.orders; }
    static GameState snapshot(const MainWindow& w) { return w.state_; }
    static void movingRemote(MainWindow& w) {
        remote(w);
        auto& f=w.state_.fleets[0]; f.position={5060,0}; f.destination=Position{5000,0}; f.warp=1;
        f.telemetry.position=f.position; f.telemetry.destination=f.destination; f.telemetry.warp=1;
        w.state_.stars.push_back({3,"Beyond the receiving gate",{0,25}});
        ++w.planningRevision_; w.rebuildScene();
    }
    static void transit(MainWindow& w) { w.openGateTransit(); }
    static void star(MainWindow& w, StarId id) { w.selection_.star=id; }
    static void advance(MainWindow& w) { w.endTurn(); }
    static void fitting(MainWindow& w) { w.openStationDesigner(); }
    static void hideDestinationGate(MainWindow& w, bool deliver) {
        w.state_.orbitalStations[1].components.clear();
        if(deliver) set_survey_level(w.state_,1,2,SurveyLevel::DeepSurvey,w.state_.turn);
        ++w.planningRevision_; w.rebuildScene();
    }
    static void setJumpDistance(MainWindow& w, double distance) {
        w.state_.stars[1].position = {distance, 0};
        w.state_.orbitalStations[1].components = {ShipComponentType::JumpGate};
        set_survey_level(w.state_, 1, 2, SurveyLevel::DeepSurvey, w.state_.turn);
        w.selection_.star = 2;
        ++w.planningRevision_;
        w.rebuildScene();
    }
    static void remote(MainWindow& w) {
        auto& f=w.state_.fleets[0]; f.position={5000,0}; f.telemetry.position=f.position;
        f.telemetry.observedTurn=w.state_.turn;
        w.state_.planets[1].radar=PlanetaryRadarLevel::None;
        set_survey_level(w.state_,1,2,SurveyLevel::DeepSurvey,w.state_.turn);
        w.selection_.star=2; ++w.planningRevision_; w.rebuildScene();
    }
};

void use_stargate_at_the_end_of_the_speed_control(MainWindow& window)
{
    attachRouteProgramDock(window);
    MainWindowTestAccess::install(window, true);
    MainWindowTestAccess::setJumpDistance(window, 240);
    assert(window.selectRouteProgramMapTarget(1, 2));
    const auto gate = window.selectedFleetGateOptionForRouteProgram();
    assert(gate && gate->source == 1 && gate->destination == 2 && !gate->blocked);
    auto* speed = window.findChild<QProgressBar*>("routeWarpSelector");
    auto* warning = window.findChild<QLabel*>("routeGateWarning");
    auto* add = window.findChild<QPushButton*>("routeAddButton");
    const auto press = [&](Qt::Key key) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(speed, &event);
    };
    assert(speed && warning && add && speed->maximum() == kRouteStargateSpeed);
    press(Qt::Key_End);
    assert(speed->format() == "Use Stargate" && !warning->isHidden());
    assert(warning->text().contains("distance 240.0 ly / 160 ly") && warning->text().contains("+12.5"));
    assert(add->isEnabled());
    add->click();
    auto order = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).back());
    assert(order.arrivalAction.kind == FleetArrivalActionKind::TransitStargate && order.arrivalAction.gateAllowOverload);
    assert(order.arrivalAction.gateSource == 1 && order.arrivalAction.gateDestination == 2);
    assert(order.destination == Position{} && order.warp <= kMaxWarp);
    const auto row = window.selectedFleetRouteProgramRows().front();
    assert(row.stargate && row.eta == "≈1" && row.nominalFuelCost == 0.0);

    press(Qt::Key_Left);
    const auto flight = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).back());
    assert(flight.warp == kMaxWarp && flight.arrivalAction.kind == FleetArrivalActionKind::None);
    assert((flight.destination == Position{240, 0}));
    press(Qt::Key_End);
    assert(std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).back()).arrivalAction.gateAllowOverload);

    QString error;
    for (const auto revision : {std::optional<std::uint32_t>{}, std::optional<std::uint32_t>{4}}) {
        const TurnOrderFileData packet{1, 1, 1, {1, {order}}, {"Use Stargate"}, revision};
        QBuffer data;
        assert(data.open(QIODevice::ReadWrite) && write_turn_orders(data, packet, error));
        TurnOrderFileData loaded;
        assert(data.seek(0) && read_turn_orders(data, loaded, error) && loaded.networkOrdersRevision == revision);
        assert(std::get<MoveFleetOrder>(loaded.orders.orders.front()).arrivalAction == order.arrivalAction);
    }

    // An existing arrival order stays at the receiving world after conversion.
    MainWindowTestAccess::install(window, true);
    MainWindowTestAccess::setJumpDistance(window, 20);
    const FleetArrivalAction unload{FleetArrivalActionKind::UnloadAll, 0, FleetCargoKind::Colonists};
    assert(window.appendSelectedStarWaypoint(5, unload));
    const auto state = MainWindowTestAccess::snapshot(window);
    const auto control = TurnProcessor{}.process(state, {{1, MainWindowTestAccess::orders(window)}});
    assert(control.fleets.front().colonists == 0);
    assert(window.setSelectedFleetRouteProgramLegWarp(0, kRouteStargateSpeed));
    order = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).back());
    assert(order.arrivalAction.gateHasArrivalWaypoint && order.queuedWaypoints.size() == 1);
    assert((order.queuedWaypoints.front().destination == Position{20, 0}));
    assert(order.queuedWaypoints.front().arrivalAction == unload);
    assert(window.setSelectedFleetRepeatOrdersForRouteProgram(true));
    assert(window.setSelectedFleetRouteProgramLegWarp(0, 5));
    const auto& restoredOrder = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).back());
    assert(restoredOrder.arrivalAction == unload && restoredOrder.queuedWaypoints.empty() && !restoredOrder.repeatOrders);
    const auto restored = TurnProcessor{}.process(state, {{1, MainWindowTestAccess::orders(window)}});
    assert(restored.fleets.front().position == control.fleets.front().position);
    assert(restored.fleets.front().colonists == control.fleets.front().colonists);

    // Removing the generated row leaves an independently added arrival order at the same destination.
    MainWindowTestAccess::install(window, true);
    MainWindowTestAccess::setJumpDistance(window, 20);
    assert(window.appendSelectedStarWaypoint(kRouteStargateSpeed, unload));
    assert(window.selectedFleetRouteProgramLegAction(0)->gateHasArrivalWaypoint);
    const TurnOrderFileData linked{1, 1, 1, {1, MainWindowTestAccess::orders(window)}, {"Use Stargate"}, 4};
    QBuffer draft;
    assert(draft.open(QIODevice::ReadWrite) && write_turn_orders(draft, linked, error));
    TurnOrderFileData imported;
    assert(draft.seek(0) && read_turn_orders(draft, imported, error) && imported.networkOrdersRevision == 4);
    assert(std::get<MoveFleetOrder>(imported.orders.orders.front()).arrivalAction.gateHasArrivalWaypoint);
    assert(window.appendSelectedStarWaypoint(5, unload));
    assert(window.removeSelectedFleetRouteProgramLeg(1));
    assert(!window.selectedFleetRouteProgramLegAction(0)->gateHasArrivalWaypoint);
    assert(window.setSelectedFleetRouteProgramLegWarp(0, 5));
    const auto& separate = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).back());
    assert(separate.arrivalAction.kind == FleetArrivalActionKind::None && separate.queuedWaypoints.size() == 1);
    assert(separate.queuedWaypoints.front().arrivalAction == unload);

    MainWindowTestAccess::install(window, true);
    MainWindowTestAccess::setJumpDistance(window, 120);
    MainWindowTestAccess::hideDestinationGate(window, true);
    assert(speed->maximum() == kMaxWarp);
}

void stargate_speed_keeps_the_return_trip_repeating(MainWindow& window)
{
    MainWindowTestAccess::install(window, true);
    MainWindowTestAccess::setJumpDistance(window, 20);
    assert(window.appendSelectedStarWaypoint(5, {}));
    MainWindowTestAccess::star(window, 1);
    assert(window.appendSelectedStarWaypoint(5, {}));
    assert(window.setSelectedFleetRepeatOrdersForRouteProgram(true));
    assert(window.setSelectedFleetRouteProgramLegWarp(0, kRouteStargateSpeed));
    assert(window.selectedFleetRepeatOrdersForRouteProgram());
    assert(window.setSelectedFleetRepeatOrdersForRouteProgram(false));
    assert(window.setSelectedFleetRepeatOrdersForRouteProgram(true));

    auto state = MainWindowTestAccess::snapshot(window);
    const TurnOrderFileData packet{1, state.turn, 1, {1, MainWindowTestAccess::orders(window)}, {"Repeat gate route"}};
    TurnOrderFileData loaded;
    QString error;
    QBuffer data;
    assert(data.open(QIODevice::ReadWrite) && write_turn_orders(data, packet, error));
    assert(data.seek(0) && read_turn_orders(data, loaded, error));
    std::vector<PlayerOrders> orders{loaded.orders};
    for (int year = 0; year < 4; ++year) {
        state = TurnProcessor{}.process(state, orders);
        orders.clear();
        assert(state.fleets.front().repeatOrders);
        assert(state.fleets.front().position == state.stars[year % 2 == 0 ? 1 : 0].position);
    }

    assert(window.removeSelectedFleetRouteProgramLeg(1));
    assert(!window.selectedFleetRepeatOrdersForRouteProgram());
}
}
int main(int argc, char** argv)
{
    QApplication app(argc, argv); suns::MainWindow window;
    using namespace suns;
    MainWindowTestAccess::install(window, true);
    QTimer::singleShot(0, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(d && d->objectName() == "stargateTransitDialog");
        auto* summary = d->findChild<QLabel*>("stargateTransitSummary");
        auto* destinations = d->findChild<QComboBox*>("stargateDestinations");
        assert(summary && summary->text().contains("Unlimited") && summary->text().contains("Stargate Specialist"));
        assert(destinations && destinations->count() == 1 && destinations->currentData().toUInt() == 2);
        d->accept();
    });
    MainWindowTestAccess::transit(window);
    assert(std::holds_alternative<GateFleetOrder>(MainWindowTestAccess::orders(window).front()));
    QTimer::singleShot(0, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(d && d->objectName() == "stationDesignerDialog");
        auto* table = d->findChild<QTableWidget*>("stationFittingTable"); bool replaced = false;
        for (int row = 0; row < table->rowCount(); ++row) {
            auto* c = qobject_cast<QComboBox*>(table->cellWidget(row, 1));
            if (c->currentData().toInt() != int(ShipComponentType::InfinityStargate)) continue;
            const auto index = c->findData(int(ShipComponentType::NetworkStargate));
            assert(index >= 0); c->setCurrentIndex(index); replaced = true;
        }
        assert(replaced);
        assert(d->findChild<QLabel*>("stationFitPreview")->text().contains("750 ly / 1200 kt"));
        assert(d->findChild<QPushButton*>("queueStationFit")->isEnabled());
        d->accept();
    });
    MainWindowTestAccess::fitting(window);
    const auto& refit = std::get<QueueStationOrder>(MainWindowTestAccess::orders(window).back());
    assert(refit.construction.refitStation == 1);
    assert(refit.construction.loadout.components.front() == ShipComponentType::NetworkStargate);
    MainWindowTestAccess::install(window, true);
    QTimer::singleShot(0, [&] {
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(d && d->objectName()=="stargateRouteDialog");
        assert(d->findChild<QComboBox*>("routeGateSource")->count()==2);
        assert(d->findChild<QComboBox*>("routeGateDestination")->currentData().toUInt()==2);
        d->accept();
    });
    window.openStargateRouteDialog();
    assert(std::holds_alternative<MoveFleetOrder>(MainWindowTestAccess::orders(window).front()));
    assert(window.appendStargateRouteStep(2,1,5));
    const auto rows=window.selectedFleetRouteProgramRows();
    assert(rows.size()==2 && rows[0].destination.contains("[gate]") && rows[0].eta=="≈0" && rows[1].eta=="—");
    assert(rows[0].etaTooltip.contains("approach time to the source gate only"));
    assert(rows[0].arrivalAction.contains("wait and retry"));
    assert(window.setSelectedFleetRouteProgramLegWarp(0,4));
    assert(window.selectedFleetRouteProgramLegAction(0)->gateDestination==2);
    const auto forecast=window.selectedFleetRouteProgramEstimate();
    assert(forecast.contains("Nominal travel time") && !forecast.contains("projected gate hop completed"));
    MainWindowTestAccess::hideDestinationGate(window,false);
    assert(window.selectedFleetRouteProgramEstimate()==forecast);
    MainWindowTestAccess::hideDestinationGate(window,true);
    // Even newly received gate loss changes validation, not the cheap approach geometry.
    const auto unavailableGateRows=window.selectedFleetRouteProgramRows();
    assert(unavailableGateRows[0].eta=="≈0" && unavailableGateRows[1].eta=="—");
    assert(!window.appendStargateRouteStep(1,2,5));
    assert(window.removeSelectedFleetRouteProgramLeg(1) && window.clearSelectedFleetRouteProgram());
    // A receiving-system No action point can complete in the real hop year,
    // while the UI intentionally leaves everything after a gate unknown.
    for (const bool middle:{false,true}) for (const bool repeat:{false,true}) {
        MainWindowTestAccess::install(window,true);
        assert(window.appendStargateRouteStep(1,2,5));
        MainWindowTestAccess::star(window,2);
        assert(window.appendSelectedStarWaypoint(5,{}));
        if(middle) assert(window.appendStargateRouteStep(2,1,5));
        if(repeat) assert(window.setSelectedFleetRepeatOrdersForRouteProgram(true));
        const auto forecastRows=window.selectedFleetRouteProgramRows();
        assert(forecastRows.size()==(middle?3:2) && forecastRows[0].eta=="≈0" && forecastRows[1].eta=="—");
        if(middle) assert(forecastRows[2].eta=="—");
        const auto resolved=TurnProcessor{}.process(MainWindowTestAccess::snapshot(window),
            {PlayerOrders{1,MainWindowTestAccess::orders(window)}});
        assert((resolved.fleets[0].position==Position{5000,0}));
        assert(resolved.fleets[0].repeatOrders==repeat);
        if(!middle && !repeat) assert(!resolved.fleets[0].destination);
    }
    MainWindowTestAccess::install(window,true); MainWindowTestAccess::remote(window);
    QTimer::singleShot(0,[&] {
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()); assert(d);
        auto* targets=d->findChild<QComboBox*>("stargateDestinations");
        assert(targets->count()==1 && targets->currentData().toUInt()==1); d->accept();
    });
    MainWindowTestAccess::transit(window);
    const auto& deferred=std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).front());
    assert(deferred.arrivalAction.gateSource==2 && deferred.arrivalAction.gateDestination==1);
    const auto originalEta=window.selectedFleetRouteProgramRows()[0].eta;
    assert(originalEta=="≈0"); // Delivery delay and gate operation are deliberately not predicted.
    MainWindowTestAccess::advance(window);
    const auto stillApproaching=window.selectedFleetRouteProgramRows();
    assert(stillApproaching[0].eta==originalEta);
    const auto afterIssue=MainWindowTestAccess::snapshot(window);
    assert(!afterIssue.fleets[0].pendingCommands.empty()
        && afterIssue.fleets[0].pendingCommands.front().deliveryTurn>afterIssue.turn);
    assert(stillApproaching[0].etaTooltip.contains("Command delivery"));
    assert(window.appendStargateRouteStep(1,2,5));
    const auto& extended=std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).front());
    assert(extended.arrivalAction.gateSource==2 && extended.arrivalAction.gateDestination==1);
    assert(extended.queuedWaypoints.size()==1 && extended.queuedWaypoints[0].arrivalAction.gateDestination==2);
    // Sent gate programmes must outrank old active-route telemetry as well as idle telemetry.
    MainWindowTestAccess::install(window,true); MainWindowTestAccess::movingRemote(window);
    assert(window.appendStargateRouteStep(2,1,5));
    MainWindowTestAccess::advance(window);
    const auto sent=MainWindowTestAccess::snapshot(window);
    assert(sent.fleets[0].telemetry.destination && !sent.fleets[0].pendingCommands.empty());
    MainWindowTestAccess::star(window,3);
    assert(window.appendSelectedStarWaypoint(5,{}));
    const auto& revised=std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).front());
    assert(revised.queuedWaypoints.size()==2);
    assert(revised.queuedWaypoints[0].arrivalAction.gateSource==2
        && revised.queuedWaypoints[0].arrivalAction.gateDestination==1);
    const auto run=[&](GameState state, bool edited) {
        const PlayerOrders orders{1,MainWindowTestAccess::orders(window)};
        for(int year=0;year<120;++year) {
            state=TurnProcessor{}.process(state,edited && year==0?std::vector<PlayerOrders>{orders}:std::vector<PlayerOrders>{});
            if(!state.fleets[0].destination && state.fleets[0].pendingCommands.empty()) return state;
        }
        assert(false && "Gate programme must finish without further headquarters commands"); return state;
    };
    const auto control=run(sent,false), delivered=run(sent,true);
    assert(control.fleets[0].position==Position{});
    assert((delivered.fleets[0].position==Position{0,25}) && delivered.fleets[0].fuel<control.fleets[0].fuel);
    assert(!delivered.fleets[0].fuelStalled && delivered.fleets[0].fuel>0);
    // A more recent sent Stop also outranks the older sent gate programme.
    MainWindowTestAccess::install(window,true); MainWindowTestAccess::movingRemote(window);
    assert(window.appendStargateRouteStep(2,1,5)); MainWindowTestAccess::advance(window);
    assert(window.clearSelectedFleetRouteProgram()); MainWindowTestAccess::advance(window);
    MainWindowTestAccess::star(window,3); assert(window.appendSelectedStarWaypoint(5,{}));
    const auto& afterStop=std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).front());
    assert(afterStop.queuedWaypoints.empty() && afterStop.arrivalAction.kind==FleetArrivalActionKind::None
        && (afterStop.destination==Position{0,25}));
    MainWindowTestAccess::install(window, false);
    QTimer::singleShot(0, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); assert(d);
        assert(d->findChild<QComboBox*>("stargateDestinations")->count() == 0);
        assert(!d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
        d->reject();
    });
    MainWindowTestAccess::transit(window);
    assert(MainWindowTestAccess::orders(window).empty());
    use_stargate_at_the_end_of_the_speed_control(window);
    stargate_speed_keeps_the_return_trip_repeating(window);
}
