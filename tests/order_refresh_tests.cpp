#include "main_window.hpp"
#include "route_program_dock.hpp"
#include <QApplication>
#include <QComboBox>
#include <QEventLoop>
#include <QDialog>
#include <QPersistentModelIndex>
#include <QGraphicsScene>
#include <QGraphicsItem>
#include <QPushButton>
#include <QSpinBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeWidget>
#include <cassert>

namespace suns {
struct MainWindowTestAccess {
    static void setup(MainWindow& w)
    {
        w.state_ = make_demo_game();
        w.pendingOrders_ = {1, {}};
        w.pendingDescriptions_.clear();
        w.selection_.star = w.state_.planets.front().star;
        w.selection_.fleet = w.state_.fleets.front().id;
        w.rebuildScene();
    }
    static auto builds(const MainWindow& w) { return w.movementPreviewBuildCount_; }
    static auto orderCount(const MainWindow& w) { return w.pendingOrders_.orders.size(); }
    static auto turn(const MainWindow& w) { return w.state_.turn; }
    static void route(MainWindow& w) { w.appendPendingOrder(MoveFleetOrder{w.state_.fleets.front().id,{25,0},5},"Route"); }
    static void research(MainWindow& w) { w.appendPendingOrder(SetResearchAllocationOrder{50}, "Research"); }
    static void allocation(MainWindow& w, int amount) { w.queueResearchAllocation(amount); }
    static void split(MainWindow& w)
    {
        setup(w);
        auto& source = w.state_.fleets.front();
        source.ships = {{kScoutDesignId, 2}};
        source.telemetry = {};
        w.rebuildScene();
        w.appendPendingOrder(SplitFleetOrder{source.id, {{kScoutDesignId, 1}}}, "Split");
    }
    static void rename(MainWindow& w) { w.appendPendingOrder(RenameFleetOrder{w.state_.fleets.front().id,"Renamed"}, "Rename"); }
    static void reloadSameTurn(MainWindow& w)
    {
        // Change received empire knowledge, not hidden physical stock that an
        // immutable old colony report may correctly conceal.
        w.state_.players.front().technology.levels[std::size_t(ResearchField::Propulsion)] += 3;
        w.rebuildScene();
    }
    static const GameState& projection(const MainWindow& w) { return w.movementPlanningPreview(); }
    static auto& scene(MainWindow& w) { return *w.scene_; }
};
}

static void settle()
{
    QEventLoop loop; QTimer::singleShot(30,&loop,&QEventLoop::quit); loop.exec();
}

int main(int argc,char** argv)
{
    QApplication app(argc,argv);
    QTemporaryDir settings;
    assert(settings.isValid());
    QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,settings.path());
    using namespace suns;
    MainWindow w; attachRouteProgramDock(w); w.installUiPolish(); w.installProductionQueue();
    MainWindowTestAccess::setup(w); w.show(); settle();
    const auto before=MainWindowTestAccess::projection(w);
    assert(before.turn == MainWindowTestAccess::turn(w));
    const auto builds=MainWindowTestAccess::builds(w);
    QGraphicsItem* marker=nullptr;
    for(auto* item:MainWindowTestAccess::scene(w).items())
        if(item->data(1).toInt()==1){ marker=item;break; }
    assert(marker);
    marker->setData(9001,QStringLiteral("order-refresh-marker"));
    auto* kind=w.findChild<QComboBox*>("productionBatchKind");
    auto* quantity=w.findChild<QSpinBox*>("productionBatchQuantity");
    auto* add=w.findChild<QPushButton*>("productionBatchAdd");
    auto* queue=w.findChild<QTreeWidget*>("productionQueueTree");
    assert(kind && quantity && add && queue);
    kind->setCurrentIndex(kind->findData(int(ProductionKind::Factory)));
    quantity->setValue(1);
    assert(add->isEnabled());
    const auto orders=MainWindowTestAccess::orderCount(w);
    add->click(); settle();
    assert(MainWindowTestAccess::orderCount(w)==orders+1 && queue->topLevelItemCount()>0);
    assert(MainWindowTestAccess::scene(w).items().contains(marker));
    assert(marker->data(9001).toString()==QStringLiteral("order-refresh-marker"));
    assert(MainWindowTestAccess::builds(w)==builds);
    const auto& unchanged=MainWindowTestAccess::projection(w);
    assert(unchanged.fleets.front().fuel==before.fleets.front().fuel);
    assert(unchanged.planets.front().population==before.planets.front().population);
    MainWindowTestAccess::research(w); settle();
    assert(MainWindowTestAccess::builds(w)==builds);
    assert(MainWindowTestAccess::scene(w).items().contains(marker));
    w.installResearch();
    auto* research = w.findChild<QDialog*>("researchDialog");
    auto* catalog = w.findChild<QTreeWidget*>("technologyCatalog");
    assert(research && catalog);
    research->show(); settle();
    const QPersistentModelIndex first(catalog->model()->index(0, 0));
    assert(first.isValid());
    auto* allocation = w.findChild<QSpinBox*>("researchAllocationSpin");
    assert(allocation && allocation->value() == 50);
    const auto committed = w.session()->receivedState().players.front().technology.researchAllocationPercent;
    const auto replacement = committed == 30 ? 40 : 30;
    MainWindowTestAccess::allocation(w, replacement); settle();
    assert(!first.isValid());
    assert(allocation->value() == replacement);
    assert(w.session()->productionState().players.front().technology.researchAllocationPercent == replacement);
    MainWindowTestAccess::allocation(w, committed); settle();
    assert(allocation->value() == committed && MainWindowTestAccess::orderCount(w) == orders + 1);
    assert(MainWindowTestAccess::builds(w) == builds);
    assert(MainWindowTestAccess::scene(w).items().contains(marker));
    assert(marker->data(9001).toString() == QStringLiteral("order-refresh-marker"));
    const QPersistentModelIndex unchangedResearch(catalog->model()->index(0, 0));
    assert(w.session()->select({2, 1})); settle();
    assert(unchangedResearch.isValid());
    assert(w.session()->select({1, 1})); settle();
    research->hide();
    MainWindowTestAccess::route(w); settle();
    const auto rows=w.selectedFleetRouteProgramRows();
    const auto summary=w.selectedFleetRouteProgramEstimate();
    assert(!rows.empty() && !summary.isEmpty());
    assert(rows.front().eta.startsWith("≈"));
    const auto routeBuilds=MainWindowTestAccess::builds(w);
    assert(routeBuilds==builds+1);
    assert((MainWindowTestAccess::projection(w).fleets.front().destination == std::optional<Position>{{25,0}}));
    add->click(); settle();
    // Geometry-only estimates do not predict future production or supplies.
    assert(w.selectedFleetRouteProgramRows().front().eta == rows.front().eta);
    assert(w.selectedFleetRouteProgramEstimate() == summary);
    assert(MainWindowTestAccess::builds(w)==routeBuilds); // Accepted current orders did not change.
    w.clearSelectedFleetRouteProgram(); settle();
    assert(MainWindowTestAccess::builds(w)==routeBuilds+1);
    assert(!MainWindowTestAccess::projection(w).fleets.front().destination);
    assert(w.selectedFleetRouteProgramRows().empty());
    // Relevant logistics input and a same-year world replacement still rebuild.
    MainWindowTestAccess::rename(w); settle();
    assert(MainWindowTestAccess::builds(w)==routeBuilds+2);
    assert(MainWindowTestAccess::projection(w).fleets.front().name=="Renamed");
    MainWindowTestAccess::reloadSameTurn(w); settle();
    assert(MainWindowTestAccess::builds(w)==routeBuilds+3);
    assert(MainWindowTestAccess::projection(w).players.front().technology.levels[std::size_t(ResearchField::Propulsion)]
        != before.players.front().technology.levels[std::size_t(ResearchField::Propulsion)]);

    // A detached scout can acquire a course without erasing the orbit markers
    // produced by its parent's earlier split.
    MainWindowTestAccess::split(w); settle();
    const auto ids = w.availableOwnedFleetsForRouteProgram();
    assert(ids.size() == 2 && w.selectFleetForRouteProgram(ids.back()));
    settle();
    QGraphicsItem* retained = nullptr;
    for (auto* item : w.routeProgramScene()->items())
        if (item->data(1).toInt() == 1) { retained = item; break; }
    assert(retained);
    retained->setData(9001, QStringLiteral("after split"));
    assert(w.appendCoordinateWaypoint({25, 0}, 5, {})); settle();
    assert(w.routeProgramScene()->items().contains(retained));
    assert(retained->data(9001).toString() == QStringLiteral("after split"));
    assert(w.selectedFleetRouteProgramRows().size() == 1);
    assert(w.removeSelectedFleetRouteProgramLeg(0)); settle();
    assert(w.selectedFleetRouteProgramRows().empty());
    assert(w.availableOwnedFleetsForRouteProgram() == ids);
}
