#include "main_window.hpp"
#include "route_program_dock.hpp"
#include "star_item.hpp"
#include "map_marker_items.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QGraphicsView>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsLineItem>
#include <QGraphicsEllipseItem>
#include <QGraphicsPathItem>
#include <QMouseEvent>
#include <QMenu>
#include <QKeyEvent>
#include <QLabel>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>

#include <cassert>

namespace suns {
struct MainWindowTestAccess {
    static void setup(MainWindow& window)
    {
        window.state_ = make_demo_game();
        window.state_.stars.resize(3);
        window.state_.planets.resize(3);
        window.state_.stars[1].name = "Kochab";
        window.state_.stars[1].position = {-80, -55};
        window.state_.stars[2].name = "Perrin";
        window.state_.stars[2].position = {-65, -55};
        window.selection_.star = 1;
        window.selection_.fleet = 1;
        window.pendingOrders_ = {1, {}};
        window.pendingDescriptions_.clear();
        window.rebuildScene();
        emit window.routeProgramContextChanged(true);
    }
    static void orbits(MainWindow& window, bool deepSpace = false)
    {
        setup(window);
        auto own = window.state_.fleets.front();
        own.id = 2;
        own.name = "Second scout";
        own.position = deepSpace ? Position{35, 30} : Position{-80, -55};
        own.telemetry.position = own.position;
        window.state_.fleets.push_back(own);
        own.id = 3;
        own.owner = 2;
        own.name = "Other empire";
        window.state_.fleets.push_back(own);
        if (!deepSpace) {
            own.id = 4;
            own.position = {-65, -55};
            own.telemetry.position = own.position;
            window.state_.fleets.push_back(own);
        }
        window.rebuildScene();
        emit window.routeProgramContextChanged(true);
    }
    static void deepFleet(MainWindow& window)
    {
        setup(window);
        window.state_.fleets.front().position = {20, 25};
        window.state_.fleets.front().telemetry.position = {20, 25};
        window.rebuildScene();
    }
    static void foreignContact(MainWindow& window)
    {
        setup(window);
        window.state_.turn = 5;
        auto foreign = window.state_.fleets.front();
        foreign.id = 12;
        foreign.owner = 2;
        foreign.name = "Private foreign name";
        foreign.position = {700, 600};
        foreign.telemetry.position = foreign.position;
        window.state_.fleets.push_back(foreign);
        window.state_.players.front().enemyContacts = {{
            .fleet = foreign.id, .owner = foreign.owner, .position = {35, 30}, .uncertainty = 1.5,
            .quality = ContactQuality::Confirmed, .observedTurn = 3, .lastSeenTurn = 3,
            .deliveryTurn = 4, .sourceFleet = 1, .massMinimum = 40, .massMaximum = 80
        }};
        window.rebuildScene();
    }
    static void identifyForeignContact(MainWindow& window)
    {
        auto& contact = window.state_.players.front().enemyContacts.front();
        contact.quality = ContactQuality::Identified;
        contact.uncertainty = 0;
        contact.shipCount = 2;
        contact.hulls = {ShipHullType::Frigate};
        window.rebuildScene();
    }
    static void receiveFitting(MainWindow& window)
    {
        window.state_.players.front().fleetFittings = {{12, 2, 2, {
            {ShipHullType::Scout, autoplace_ship_components(ShipHullType::Scout,
                {ShipComponentType::FuelMizer, ShipComponentType::RhinoScanner})},
        }}};
        window.rebuildScene();
    }
    static void loseForeignContact(MainWindow& window)
    {
        window.state_.players.front().enemyContacts.front().lost = true;
        window.rebuildScene();
    }
    static void labels(MainWindow& window) { window.refreshMapLabels(); }
    static void passiveScanner(MainWindow& window)
    {
        auto& fleet = window.state_.fleets.front();
        fleet.electronics.mode = EmissionMode::Passive;
        fleet.telemetry.electronics = fleet.electronics;
        window.rebuildScene();
    }
    static void dense(MainWindow& window)
    {
        setup(window);
        for (int i = 0; i < 64; ++i)
            window.state_.stars.push_back({static_cast<StarId>(i + 4), "Dense system " + std::to_string(i),
                {40.0 + (i % 8) * 15.0, -60.0 + (i / 8) * 15.0}, StarClass::White});
        window.rebuildScene();
    }
    static StarId selectedStar(MainWindow& window) { return window.selection_.star.value_or(0); }
    static QGraphicsView* view(MainWindow& window) { return window.view_; }
    static const PlayerOrders& orders(MainWindow& window) { return window.pendingOrders_; }
    static const GameState& state(MainWindow& window) { return window.state_; }
    static void advance(MainWindow& window) { window.endTurn(); }
    static int selectionKind(MainWindow& window) { return window.currentDistanceSelectionKind_; }
    static void habitability(MainWindow& window, int hiddenHab)
    {
        setup(window);
        window.state_.players.front().surveyedStars = {1, 2};
        window.state_.players.front().surveyKnowledge.clear();
        window.state_.planets[1].observedHabitability = -50;
        window.state_.planets[2].habitability = hiddenHab;
        window.rebuildScene();
        window.applyMapDisplayMode();
    }
};
} // namespace suns

static void click(suns::MainWindow& window, QPointF scenePosition, Qt::MouseButton button,
    QEvent::Type pressType = QEvent::MouseButtonPress)
{
    auto* view = suns::MainWindowTestAccess::view(window);
    const auto position = view->mapFromScene(scenePosition);
    assert(view->viewport()->rect().contains(position));
    const auto global = view->viewport()->mapToGlobal(position);
    QMouseEvent press(pressType, QPointF(position), QPointF(global),
        button, button, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(position), QPointF(global),
        button, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &release);
    QApplication::processEvents();
    QApplication::processEvents();
}

static void enlargeMarkers(suns::MainWindow& window)
{
    for (auto* item : window.routeProgramScene()->items()) {
        if (auto* star = dynamic_cast<suns::StarItem*>(item)) star->setVisualStyle(Qt::yellow, 2);
    }
}

static int sensorRanges(suns::MainWindow& window, const char* kind)
{
    int count = 0;
    for (auto* item : window.routeProgramScene()->items()) {
        if (item->data(0).toString() != kind) continue;
        assert(dynamic_cast<QGraphicsPathItem*>(item));
        assert(!item->toolTip().isEmpty());
        assert(item->acceptedMouseButtons() == Qt::NoButton);
        ++count;
    }
    return count;
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QTemporaryDir settingsDirectory;
    assert(settingsDirectory.isValid());
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settingsDirectory.path());
    using namespace suns;
    StarItem geometry(42, Qt::yellow, false, false);
    assert(geometry.shape().contains({0, 0}));
    assert(!geometry.shape().contains({30, 30}));
    geometry.setVisualStyle(Qt::yellow, 2);
    assert(geometry.shape().contains({6, 0}));
    assert(!geometry.shape().contains({0, 20}));
    MainWindow window;
    window.installDeferredMapSelectionHandler();
    attachRouteProgramDock(window);
    window.installUiPolish();
    window.installFleetReadabilityPolish();
    window.installFleetOperationsPanel();
    MainWindowTestAccess::setup(window);
    window.resize(1300, 840);
    window.show();
    QApplication::processEvents();
    auto* view = MainWindowTestAccess::view(window);

    auto* sensors = window.findChild<QAction*>("showSensorRangesAction");
    auto* extraRanges = window.findChild<QAction*>("showPassiveEmissionRangesAction");
    assert(sensors && sensors->isChecked() && extraRanges && !extraRanges->isChecked());
    assert(sensorRanges(window, "scannerCoverage") == 1);
    assert(sensorRanges(window, "passiveHullRange") == 0);
    assert(sensorRanges(window, "emissionReceptionRange") == 0);
    extraRanges->trigger();
    assert(sensorRanges(window, "passiveHullRange") == 1);
    assert(sensorRanges(window, "emissionReceptionRange") == 1);
    sensors->trigger();
    for (const auto* kind : {"scannerCoverage", "penetratingScannerCoverage", "passiveHullRange", "emissionReceptionRange"})
        assert(sensorRanges(window, kind) == 0);
    sensors->trigger();
    MainWindowTestAccess::passiveScanner(window);
    assert(sensorRanges(window, "scannerCoverage") == 1);
    assert(sensorRanges(window, "passiveHullRange") == 1);
    assert(sensorRanges(window, "emissionReceptionRange") == 1);
    extraRanges->trigger();
    assert(sensorRanges(window, "passiveHullRange") == 0);
    assert(sensorRanges(window, "emissionReceptionRange") == 0);

    for (const auto zoom : {0.5, 1.0, 2.5}) {
        MainWindowTestAccess::setup(window);
        view->resetTransform();
        view->scale(zoom, zoom);
        view->centerOn(-72.5, -55);
        // The later-painted Perrin used to steal clicks on Kochab through its
        // invisible 76x76 bounding rectangle. Its label also overlaps Kochab's.
        for (int attempt = 0; attempt < 3; ++attempt) {
            click(window, {-80, -55}, Qt::LeftButton);
            assert(MainWindowTestAccess::selectedStar(window) == 2);
            click(window, {-65, -55}, Qt::LeftButton);
            assert(MainWindowTestAccess::selectedStar(window) == 3);
        }
        // Decorative glows, labels and scanner circles are not selectable.
        click(window, {-80, -40}, Qt::LeftButton);
        assert(MainWindowTestAccess::selectedStar(window) == 3);
        // Screen-sized discs overlap at low zoom. At every zoom, a point three
        // screen pixels toward the neighbor must still select the nearer star.
        enlargeMarkers(window);
        click(window, {-80 + 3 / zoom, -55}, Qt::LeftButton);
        assert(MainWindowTestAccess::selectedStar(window) == 2);
        enlargeMarkers(window);
        click(window, {-65 - 3 / zoom, -55}, Qt::LeftButton);
        assert(MainWindowTestAccess::selectedStar(window) == 3);
        enlargeMarkers(window);
        click(window, {-80 + 3 / zoom, -55}, Qt::LeftButton, QEvent::MouseButtonDblClick);
        assert(MainWindowTestAccess::selectedStar(window) == 2);
        if (zoom == 2.5 && app.arguments().contains("--capture"))
            view->viewport()->grab().save("/tmp/suns-selection-kochab.png");

        // Target picking must use the same geometry and retain the source fleet.
        assert(window.beginRouteProgramMapTargetPick());
        click(window, {-80, -55}, Qt::LeftButton);
        assert(!window.routeProgramMapTargetPickActive());
        assert(window.selectedFleetForRouteProgram() == 1);
        assert(MainWindowTestAccess::selectedStar(window) == 2);
        assert(window.beginRouteProgramMapTargetPick());
        click(window, {-80, -55}, Qt::LeftButton); // already-selected destination
        assert(!window.routeProgramMapTargetPickActive());

        MainWindowTestAccess::setup(window);
        click(window, {-80, -55}, Qt::RightButton);
        assert(MainWindowTestAccess::orders(window).orders.size() == 1);
        const auto& route = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).orders.front());
        assert(same_position(route.destination, {-80, -55}));
        enlargeMarkers(window);
        click(window, {-65 - 3 / zoom, -55}, Qt::RightButton);
        const auto& appended = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).orders.front());
        assert(appended.queuedWaypoints.size() == 1);
        assert(same_position(appended.queuedWaypoints.back().destination, {-65, -55}));
    }
    // New waypoint adds one leg immediately, without mutating the physical
    // world. Coordinates must be transformed through the current zoom.
    auto* newWaypoint = window.findChild<QPushButton*>("routeNewWaypointButton");
    auto* addWaypoint = window.findChild<QPushButton*>("routeAddButton");
    auto* destination = window.findChild<QComboBox*>("routeDestinationCombo");
    auto* warp = window.findChild<QProgressBar*>("routeWarpSelector");
    auto* routeTree = window.findChild<QTreeWidget*>("routeProgramQueue");
    assert(newWaypoint && addWaypoint && destination && warp && routeTree);
    for (const auto zoom : {0.5, 1.0, 2.5}) {
        MainWindowTestAccess::setup(window);
        view->resetTransform();
        view->scale(zoom, zoom);
        view->centerOn(0, 0);
        const QPointF point{23.4, -25.8};
        const auto expected = view->mapToScene(view->mapFromScene(point));
        click(window, point, Qt::LeftButton); // ordinary empty clicks do not plot
        assert(MainWindowTestAccess::orders(window).orders.empty());
        newWaypoint->click();
        assert(window.routeProgramMapTargetPickActive());
        assert(view->viewport()->cursor().shape() == Qt::CrossCursor);
        warp->setValue(5);
        click(window, point, Qt::LeftButton);
        assert(!window.routeProgramMapTargetPickActive());
        assert(window.selectedFleetForRouteProgram() == 1);
        assert(MainWindowTestAccess::selectedStar(window) == 1);
        assert(MainWindowTestAccess::orders(window).orders.size()==1);
        assert(!MainWindowTestAccess::state(window).fleets.front().destination);
        assert(destination->currentData().toInt() == 4);
        assert(destination->currentText().contains("Coordinates"));
        if (zoom == 1.0 && app.arguments().contains("--capture"))
            window.grab().save("/tmp/suns-coordinate-waypoint-added.png");
        auto route = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).orders.front());
        assert(same_position(route.destination, {expected.x(), expected.y()}));
        assert(route.targetFleet == 0 && route.warp == 5);
        assert(route.arrivalAction.kind == FleetArrivalActionKind::None);
        assert(routeTree->selectedItems().size() == 1);

        // Leaving leg editing starts another pick and preserves the first leg.
        newWaypoint->click();
        assert(window.routeProgramMapTargetPickActive());
        warp->setValue(4);
        const QPointF second{-25, 21};
        const auto next = view->mapToScene(view->mapFromScene(second));
        click(window, second, Qt::LeftButton);
        route = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).orders.front());
        assert(route.warp == 5 && route.queuedWaypoints.size() == 1);
        assert(same_position(route.queuedWaypoints.front().destination, {next.x(), next.y()}));
        assert(route.queuedWaypoints.front().warp == 4);
        assert(route.queuedWaypoints.front().targetFleet == 0);
        if (zoom == 1.0 && app.arguments().contains("--capture"))
            window.grab().save("/tmp/suns-coordinate-waypoint-route.png");

        const auto previousDestination = destination->currentText();
        newWaypoint->click();
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &escape);
        assert(!window.routeProgramMapTargetPickActive());
        assert(destination->currentText() == previousDestination);
        assert(MainWindowTestAccess::orders(window).orders.size() == 1);
    }

    // Manual Pick target retains each source's coordinate draft. Changing
    // source cancels picking; a new game clears drafts even if IDs are reused.
    auto* manualPickButton=window.findChild<QPushButton*>("routePickTargetButton");assert(manualPickButton);
    MainWindowTestAccess::orbits(window);
    view->resetTransform();
    view->centerOn(0, 0);
    manualPickButton->click();
    click(window, {-30, 27}, Qt::LeftButton);
    const auto firstDraft = destination->currentText();
    newWaypoint->click();
    assert(window.routeProgramMapTargetPickActive());
    assert(window.selectFleetForRouteProgram(2));
    assert(!window.routeProgramMapTargetPickActive());
    assert(destination->currentData().toInt() != 4);
    manualPickButton->click();
    click(window, {41, -32}, Qt::LeftButton);
    const auto secondDraft = destination->currentText();
    assert(firstDraft != secondDraft);
    assert(window.selectFleetForRouteProgram(1));
    assert(destination->currentText() == firstDraft);
    assert(window.selectFleetForRouteProgram(2));
    assert(destination->currentText() == secondDraft);
    newWaypoint->click();
    MainWindowTestAccess::setup(window);
    assert(!window.routeProgramMapTargetPickActive());
    assert(destination->currentData().toInt() != 4);

    // A map-chosen coordinate is an ordinary move, executed by the real turn.
    MainWindowTestAccess::setup(window);
    view->resetTransform();
    view->centerOn(0, 0);
    newWaypoint->click();
    warp->setValue(5);
    assert(!window.appendCoordinateWaypoint({15, 12}, 5, {FleetArrivalActionKind::Colonize}));
    assert(!window.appendCoordinateWaypoint({15, 12}, 5, {FleetArrivalActionKind::MergeWithFleet}));
    assert(MainWindowTestAccess::orders(window).orders.empty());
    const auto arrival = view->mapToScene(view->mapFromScene(QPointF{15, 12}));
    click(window, {15, 12}, Qt::LeftButton);
    MainWindowTestAccess::advance(window);
    assert(same_position(MainWindowTestAccess::state(window).fleets.front().position,
        {arrival.x(), arrival.y()}));
    assert(!MainWindowTestAccess::state(window).fleets.front().destination);

    // Fleet selection still resolves its own visible marker, not the nearby
    // colony, and survives the deferred redraw through the normal state API.
    MainWindowTestAccess::deepFleet(window);
    view->resetTransform();
    view->centerOn(0, 0);
    QPointF fleetCenter;
    bool foundFleet = false;
    for (auto* item : window.routeProgramScene()->items()) {
        if (item->data(1).toInt() != 2 || item->data(0).toUInt() != 1) continue;
        fleetCenter = item->sceneBoundingRect().center();
        foundFleet = true;
        break;
    }
    assert(foundFleet);
    assert(fleetCenter == QPointF(20, 25));
    click(window, fleetCenter, Qt::LeftButton);
    assert(window.selectedFleetForRouteProgram() == 1);
    assert(MainWindowTestAccess::selectionKind(window) == 2);

    // A foreign marker inspects the reported contact and cannot become a route source.
    MainWindowTestAccess::foreignContact(window);
    view->resetTransform();
    view->centerOn(35, 30);
    click(window, {35, 30}, Qt::LeftButton);
    assert(window.session()->selection().fleet == 12);
    assert(window.selectedFleetForRouteProgram() == 0);
    auto* contactSummary = window.findChild<QLabel*>("fleetContactSummary");
    auto* fleetOrders = window.findChild<QWidget*>("fleetOrdersScrollArea");
    assert(contactSummary && contactSummary->isVisible() && fleetOrders && !fleetOrders->isVisible());
    assert(contactSummary->text().contains("Confirmed") && contactSummary->text().contains("Empire 2"));
    assert(contactSummary->text().contains("35.0, 30.0") && contactSummary->text().contains("40–80 kt"));
    assert(!contactSummary->text().contains("Private foreign name") && !contactSummary->text().contains("Hull classes"));
    click(window, {-80, -55}, Qt::RightButton);
    assert(MainWindowTestAccess::orders(window).orders.empty());

    MainWindowTestAccess::identifyForeignContact(window);
    QApplication::processEvents();
    assert(window.session()->selection().fleet == 12);
    assert(contactSummary->text().contains("Ships: 2") && contactSummary->text().contains("Frigate"));

    auto* fitting = window.findChild<QPushButton*>("viewContactFitting");
    assert(fitting && fitting->isHidden());
    MainWindowTestAccess::receiveFitting(window);
    assert(fitting->isVisible());
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<QDialog*>("receivedFleetFittingDialog");
        assert(dialog && dialog->isVisible());
        const auto* date = dialog->findChild<QLabel*>("receivedFleetFittingDate");
        const auto* table = dialog->findChild<QTreeWidget*>("receivedFleetFittingSlots");
        assert(date && date->text().contains("year 2"));
        assert(table && table->topLevelItemCount() == 1);
        const auto* design = table->topLevelItem(0);
        assert(design->text(0).contains("Scout"));
        bool scanner = false;
        for (int row = 0; row < design->childCount(); ++row)
            scanner |= design->child(row)->text(1).contains("Rhino");
        assert(scanner);
        dialog->reject();
    });
    fitting->click();

    auto* fleetSource = window.findChild<QComboBox*>("routeSourceFleetCombo");
    assert(fleetSource && fleetSource->findData(1u) >= 0 && fleetSource->findData(12u) == -1);
    fleetSource->setCurrentIndex(fleetSource->findData(1u));
    assert(window.selectedFleetForRouteProgram() == 1);
    assert(!contactSummary->isVisible() && fleetOrders->isVisible());
    click(window, {35, 30}, Qt::LeftButton);
    assert(window.session()->selection().fleet == 12);

    MainWindowTestAccess::loseForeignContact(window);
    QApplication::processEvents();
    assert(window.selectedFleetForRouteProgram() == 1);
    assert(!contactSummary->isVisible() && fleetOrders->isVisible());

    // Occupied systems have one ring, regardless of fleet count. Clicking the
    // core keeps system selection; clicking the annulus opens a fleet picker.
    for (const auto zoom : {0.5, 1.0, 2.5, 8.0}) {
        MainWindowTestAccess::orbits(window);
        view->resetTransform();
        view->scale(zoom, zoom);
        view->centerOn(-80, -55);
        int rings = 0;
        int separateFleets = 0;
        for (auto* item : window.routeProgramScene()->items()) {
            if (item->data(1).toInt() == kMapItemOrbit) ++rings;
            if (item->data(1).toInt() == 2) ++separateFleets;
        }
        assert(rings == 3 && separateFleets == 0);
        click(window, {-80, -55}, Qt::LeftButton);
        assert(MainWindowTestAccess::selectedStar(window) == 2);
        assert(!window.findChild<QMenu*>("mapFleetPicker"));
        click(window, {-80, -55 - 10 / zoom}, Qt::LeftButton);
        auto* menu = window.findChild<QMenu*>("mapFleetPicker");
        assert(menu && menu->isVisible());
        QAction* second = nullptr;
        bool listedEnemy = false;
        for (auto* action : menu->actions()) {
            if (action->data().toUInt() == 2) second = action;
            if (action->data().toUInt() == 3) listedEnemy = true;
        }
        assert(second && listedEnemy);
        second->trigger();
        QApplication::processEvents();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        assert(window.selectedFleetForRouteProgram() == 2);
        assert(MainWindowTestAccess::selectionKind(window) == 2);

        if (zoom == 1.0) {
            click(window, {-80, -65}, Qt::LeftButton);
            menu = window.findChild<QMenu*>("mapFleetPicker");
            assert(menu && menu->isVisible());
            for (auto* action : menu->actions()) if (action->data().toUInt() == 3) action->trigger();
            QApplication::processEvents();
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            assert(window.session()->selection().fleet == 3);
            assert(window.selectedFleetForRouteProgram() == 0);
            assert(contactSummary->isVisible() && contactSummary->text().contains("Empire 2"));
        }

        MainWindowTestAccess::orbits(window);
        assert(window.beginRouteProgramMapTargetPick());
        click(window, {-80, -55 - 10 / zoom}, Qt::LeftButton);
        menu = window.findChild<QMenu*>("mapFleetPicker");
        assert(menu && menu->isVisible());
        for (auto* action : menu->actions()) if (action->data().toUInt() == 2) action->trigger();
        QApplication::processEvents();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        assert(!window.routeProgramMapTargetPickActive());
        assert(window.selectedFleetForRouteProgram() == 1);

        MainWindowTestAccess::orbits(window);
        click(window, {-80, -55 - 10 / zoom}, Qt::RightButton);
        assert(MainWindowTestAccess::orders(window).orders.size() == 1);
        const auto& move = std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).orders.front());
        assert(same_position(move.destination, {-80, -55}));
        assert(window.selectedFleetForRouteProgram() == 1);
        bool actualRouteOrigin = false;
        for (auto* item : window.routeProgramScene()->items()) {
            if (item->zValue() != -18) continue;
            if (auto* line = dynamic_cast<QGraphicsLineItem*>(item)) {
                assert(line->line().p1() == QPointF(0, 0));
                actualRouteOrigin = true;
            }
        }
        assert(actualRouteOrigin);
    }

    // Co-located deep-space fleets remain individually selectable and usable
    // as quick-route targets, with the original source fleet preserved.
    MainWindowTestAccess::orbits(window, true);
    view->resetTransform();
    view->centerOn(35, 30);
    click(window, {35, 30}, Qt::RightButton);
    auto* menu = window.findChild<QMenu*>("mapFleetPicker");
    assert(menu && menu->isVisible());
    for (auto* action : menu->actions()) if (action->data().toUInt() == 2) action->trigger();
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    assert(window.selectedFleetForRouteProgram() == 1);
    assert(std::get<MoveFleetOrder>(MainWindowTestAccess::orders(window).orders.front()).targetFleet == 2);

    QGraphicsSimpleTextItem* hoverLabel = nullptr;
    for (auto* item : window.routeProgramScene()->items()) {
        if (item->data(1).toInt() != 2) continue;
        for (auto* child : item->childItems())
            if (auto* label = dynamic_cast<QGraphicsSimpleTextItem*>(child)) hoverLabel = label;
    }
    assert(hoverLabel);
    const auto movePointer = [&](const QPoint& position) {
        QMouseEvent move(QEvent::MouseMove, QPointF(position),
            QPointF(view->viewport()->mapToGlobal(position)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &move);
        QApplication::processEvents();
    };
    const auto hoverPosition = view->mapFromScene(35, 30);
    // Course edits retain the map marker and therefore its current hover.
    // Begin the check by moving off the marker, as the player would.
    movePointer(hoverPosition + QPoint(40, 40));
    assert(!hoverLabel->isVisible());
    movePointer(hoverPosition);
    assert(hoverLabel->isVisible());
    movePointer(hoverPosition + QPoint(40, 40));
    assert(!hoverLabel->isVisible());

    // Switching fleets keeps the marker, while updating its label even without a hover.
    hoverLabel->setData(9001, "original");
    assert(window.selectFleetForRouteProgram(2));
    assert(window.routeProgramScene()->items().contains(hoverLabel));
    assert(hoverLabel->data(9001).toString() == "original" && hoverLabel->isVisible());
    assert(window.selectFleetForRouteProgram(1));
    assert(!hoverLabel->isVisible());

    // Dense-map labels are placed without covering each other, and both glyphs
    // and text keep their screen dimensions when zoom changes.
    MainWindowTestAccess::dense(window);
    view->resetTransform();
    view->scale(0.5, 0.5);
    view->centerOn(0, 0);
    MainWindowTestAccess::labels(window);
    std::vector<QRectF> visibleLabels;
    int allLabels = 0;
    QGraphicsSimpleTextItem* selectedLabel = nullptr;
    StarItem* selectedMarker = nullptr;
    for (auto* item : window.routeProgramScene()->items()) {
        if (item->data(1).toInt() != kMapLabelStar) continue;
        ++allLabels;
        if (item->data(0).toUInt() == 1) {
            selectedLabel = dynamic_cast<QGraphicsSimpleTextItem*>(item);
            selectedMarker = dynamic_cast<StarItem*>(item->parentItem());
        }
        if (!item->isVisible()) continue;
        const auto area = item->deviceTransform(view->viewportTransform()).mapRect(item->boundingRect());
        for (const auto& previous : visibleLabels) assert(!area.intersects(previous));
        visibleLabels.push_back(area);
    }
    assert(selectedLabel && selectedLabel->isVisible() && selectedMarker);
    assert(!visibleLabels.empty() && visibleLabels.size() < static_cast<std::size_t>(allLabels));
    const auto labelSize = selectedLabel->deviceTransform(view->viewportTransform()).mapRect(selectedLabel->boundingRect()).size();
    const auto markerSize = selectedMarker->deviceTransform(view->viewportTransform()).mapRect(selectedMarker->boundingRect()).size();
    view->scale(8, 8);
    assert(selectedLabel->deviceTransform(view->viewportTransform()).mapRect(selectedLabel->boundingRect()).size() == labelSize);
    assert(selectedMarker->deviceTransform(view->viewportTransform()).mapRect(selectedMarker->boundingRect()).size() == markerSize);
    window.installMapDisplayModes();
    auto* mode = window.findChild<QComboBox*>("mapDisplayModeCombo");
    assert(mode);
    const auto markerWidth = [&window](StarId id) {
        for (auto* item : window.routeProgramScene()->items())
            if (auto* star = dynamic_cast<StarItem*>(item); star && star->data(0).toUInt() == id)
                return star->shape().boundingRect().width();
        assert(false);
        return qreal{};
    };
    MainWindowTestAccess::habitability(window, 100);
    const auto spectralWidth = markerWidth(1);
    mode->setCurrentIndex(mode->findData(1));
    const auto homeWidth = markerWidth(1);
    assert(homeWidth > spectralWidth && markerWidth(2) > spectralWidth);
    assert(homeWidth > markerWidth(2));
    const auto unknownWidth = markerWidth(3);
    MainWindowTestAccess::habitability(window, -100);
    assert(markerWidth(3) == unknownWidth); // Hidden hab cannot change the marker.
    for (const auto zoom : {0.5, 1.0, 2.5}) {
        view->resetTransform();
        view->scale(zoom, zoom);
        view->centerOn(-72.5, -55);
        assert(markerWidth(1) == homeWidth);
        click(window, {-80, -55}, Qt::LeftButton);
        assert(MainWindowTestAccess::selectedStar(window) == 2);
        assert(markerWidth(1) == homeWidth);
        click(window, {-65, -55}, Qt::LeftButton);
        assert(MainWindowTestAccess::selectedStar(window) == 3);
        assert(markerWidth(1) == homeWidth);
    }
    mode->setCurrentIndex(mode->findData(0));
    assert(markerWidth(1) == spectralWidth);

    if (app.arguments().contains("--capture")) {
        window.installPlanetPolish();
        window.installProductionQueue();
        window.installFleetReadabilityPolish();
        window.installFleetPortraitPolish();
        window.installMiningInfrastructure();
        window.installCommunicationStatus();
        window.installTurnMessages();
        window.installResearch();
        window.installEmpireHistory();
        window.installWormholes();
        window.installPanelLayoutFixes();
        MainWindowTestAccess::orbits(window);
        window.resetPanelLayout();
        window.resize(1300, 840);
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
        view->resetTransform();
        view->scale(2.5, 2.5);
        view->centerOn(-30, -20);
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
        MainWindowTestAccess::labels(window);
        window.grab().save("/tmp/suns-compact-workspace.png");
        click(window, {-80, -59}, Qt::LeftButton);
        menu = window.findChild<QMenu*>("mapFleetPicker");
        assert(menu && menu->isVisible());
        menu->grab().save("/tmp/suns-compact-picker.png");
        menu->close();
        QApplication::processEvents();
        window.resize(1100, 720);
        window.resetPanelLayout();
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
        view->resetTransform();
        view->scale(1.5, 1.5);
        view->centerOn(-30, -20);
        for (int i = 0; i < 8; ++i) QApplication::processEvents();
        window.grab().save("/tmp/suns-compact-workspace-small.png");
    }
    window.close();
}
