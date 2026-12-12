#include "main_window.hpp"
#include "suns/campaign.hpp"
#include "map_marker_items.hpp"
#include "suns/wormholes.hpp"
#include "suns/communications.hpp"

#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QSignalBlocker>
#include <QGraphicsView>
#include <QMenu>
#include <QIcon>
#include <QPixmap>
#include <QTimer>

#include <algorithm>
#include <limits>
#include <optional>

namespace suns {

namespace {

constexpr int kMapItemStar = 1;
constexpr int kMapItemFleet = 2;

} // namespace

QGraphicsItem* MainWindow::mapObjectAtViewportPosition(const QPoint& position) const
{
    if (!view_) return nullptr;
    QGraphicsItem* closest = nullptr;
    auto closestDistance = std::numeric_limits<qreal>::max();
    // QGraphicsView queries item shapes, not their generous painting bounds.
    // When visible discs overlap, prefer the center nearest the pointer. Equal
    // distances retain Qt's stacking order; a core wins over its own ring.
    for (auto* item : view_->items(position)) {
        const auto kind = item->data(1).toInt();
        if ((kind != kMapItemStar && kind != kMapItemFleet && kind != kMapItemOrbit)
            || item->data(0).toUInt() == 0
            || !(item->flags() & QGraphicsItem::ItemIsSelectable)) continue;
        const auto center = view_->viewportTransform().map(
            item->mapToScene(item->boundingRect().center()));
        const auto delta = center - QPointF(position);
        const auto distance = delta.x() * delta.x() + delta.y() * delta.y();
        if (distance < closestDistance
            || (distance == closestDistance && closest
                && closest->data(1).toInt() == kMapItemOrbit && kind == kMapItemStar)) {
            closest = item;
            closestDistance = distance;
        }
    }
    return closest;
}

void MainWindow::showMapFleetPicker(const QVariantList& fleets, const QPoint& position, bool target, bool quick)
{
    if (mapFleetPicker_) mapFleetPicker_->close();
    auto* menu = new QMenu(this);
    mapFleetPicker_ = menu;
    menu->setObjectName("mapFleetPicker");
    menu->addSection(target ? "Choose target fleet" : "Fleets at this location");
    const auto& contacts = fleetPlanningState().fleets;
    for (const auto& value : fleets) {
        const auto id = static_cast<FleetId>(value.toUInt());
        const auto it = std::find_if(contacts.begin(), contacts.end(),
            [id](const Fleet& fleet) { return fleet.id == id; });
        if (it == contacts.end()) continue;
        const bool own = it->owner == pendingOrders_.player;
        QPixmap swatch(8, 8);
        swatch.fill(own ? QColor("#dce9f4") : QColor("#dd7777"));
        const auto name = QString::fromStdString(it->name);
        auto* action = menu->addAction(QIcon(swatch), own ? name : QString("Empire %1 — %2").arg(it->owner).arg(name));
        action->setData(static_cast<unsigned int>(id));
        action->setCheckable(!target);
        action->setChecked(!target && selection_.fleet && *selection_.fleet == id);
        action->setEnabled(!target || selectedFleetForRouteProgram() != id);
        connect(action, &QAction::triggered, this, [this, id, target, quick, menu] {
            if (target) {
                if (!selectRouteProgramMapTarget(2, id)) return;
                cancelRouteProgramMapTargetPick();
                if (quick) emit routeProgramQuickTargetRequested(2, id);
            } else if (!selectWorkspaceObject(2, id)) return;
            menu->close();
            queueMapSelectionRebuild();
        });
    }
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->popup(view_->viewport()->mapToGlobal(position) + QPoint(5, 8));
}

void MainWindow::queueMapSelectionRebuild()
{
    // Never delete scene items while Qt is still delivering a click/selection
    // event. Multiple selection changes in one event turn share one redraw.
    if (mapSelectionRebuildPending_) return;
    mapSelectionRebuildPending_ = true;
    QTimer::singleShot(0, this, [this] {
        mapSelectionRebuildPending_ = false;
        if (shuttingDown_) return;
        refreshMapSelection();
    });
}

void MainWindow::refreshMapSelection()
{
    const bool fleetChanged = renderedFleetSelection_ != selection_.fleet;
    if (renderedPlanningRevision_ != planningRevision_ || (fleetChanged && !selectedFleet())) {
        rebuildScene(false);
        return;
    }
    // A selection can change the emphasized course and fleet labels. Star
    // markers, contacts and sensor coverage belong to the unchanged plan.
    const QSignalBlocker blocker(scene_);
    for (auto* item : scene_->items()) {
        const auto kind = item->data(1).toInt();
        if (kind == kMapItemStar) {
            item->setSelected(selection_.star && item->data(0).toUInt() == *selection_.star);
        } else if (fleetChanged && (kind == kMapItemFleet || kind == kMapItemOrbit)) {
            const bool selected = item->data(2).toList().contains(QVariant::fromValue(*selection_.fleet));
            item->setSelected(false);
            if (auto* marker = dynamic_cast<FleetMarkerItem*>(item)) marker->setFleetSelected(selected);
            if (auto* ring = dynamic_cast<OrbitRingItem*>(item)) ring->setFleetSelected(selected);
        }
    }
    if (fleetChanged) {
        const auto& planned = fleetPlanningState();
        auto fleets = planned.fleets;
        std::sort(fleets.begin(), fleets.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        drawFleetCourses(planned, fleets);
    }
    finishSceneRefresh();
}

void MainWindow::rememberMapSelection(int kind, std::uint32_t id)
{
    if ((kind != kMapItemStar && kind != kMapItemFleet) || id == 0) return;
    if (currentDistanceSelectionKind_ == kind && currentDistanceSelectionId_ == id) return;
    previousDistanceSelectionKind_ = currentDistanceSelectionKind_;
    previousDistanceSelectionId_ = currentDistanceSelectionId_;
    currentDistanceSelectionKind_ = kind;
    currentDistanceSelectionId_ = id;
}

bool MainWindow::selectWorkspaceObject(int kind, std::uint32_t id, bool refreshEditor)
{
    if (id == 0) return false;
    auto selected = selection_;
    if (kind == kMapItemStar) selected.star = static_cast<StarId>(id);
    else if (kind == kMapItemFleet) selected.fleet = static_cast<FleetId>(id);
    else return false;
    if (!session_->select(selected, this)) return false;
    rememberMapSelection(kind, id);
    if (refreshEditor) emit routeProgramContextChanged();
    return true;
}

QString MainWindow::selectedObjectDistanceSummary() const
{
    struct ObjectView {
        QString name;
        Position position;
    };
    const auto resolve = [this](int kind, std::uint32_t id) -> std::optional<ObjectView> {
        if (kind == kMapItemStar) {
            if (const auto* star = find_star(state_, static_cast<StarId>(id))) {
                return ObjectView{QString::fromStdString(star->name), star->position};
            }
        } else if (kind == kMapItemFleet) {
            if(const auto visible=knownFleetTarget(static_cast<FleetId>(id)))
                return ObjectView{QString::fromStdString(visible->name),visible->position};
        }
        return std::nullopt;
    };

    const auto current = resolve(currentDistanceSelectionKind_, currentDistanceSelectionId_);
    const auto previous = resolve(previousDistanceSelectionKind_, previousDistanceSelectionId_);
    if (!current) return "Distance: select an object";
    if (!previous) return QString("Distance: select another object after %1").arg(current->name);
    return QString("Distance: %1 ↔ %2 • %3 ly")
        .arg(previous->name, current->name)
        .arg(distance_between(previous->position, current->position), 0, 'f', 1);
}

void MainWindow::installDeferredMapSelectionHandler()
{
    if (!scene_) return;

    // The constructor historically rebuilt the scene synchronously from
    // selectionChanged. Disconnect that callback before installing the safe
    // version below. At this point selectionChanged is the only scene signal
    // connected to MainWindow.
    scene_->disconnect(this);

    connect(scene_, &QGraphicsScene::selectionChanged, this, [this] {
        if (shuttingDown_) return;

        const auto selected = scene_->selectedItems();
        if (selected.isEmpty()) return;

        const auto* item = selected.front();
        const auto kind = item->data(1).toInt();
        const auto id = static_cast<std::uint32_t>(item->data(0).toUInt());
        if (routeProgramMapTargetPickActive_) {
            const bool append=routeProgramAppendPickedWaypoint_;
            if (!selectRouteProgramMapTarget(kind, id)) return;
            cancelRouteProgramMapTargetPick();
            if(append)emit routeProgramQuickTargetRequested(kind,id);

            // Restore the source-fleet highlight after the target item caused
            // QGraphicsScene's ordinary selection to move to itself.
            queueMapSelectionRebuild();
            return;
        }
        if (!selectWorkspaceObject(kind, id, kind != kMapItemStar)) return;
        if (kind == kMapItemStar) emit routeProgramMapTargetPicked(kind, id);

        queueMapSelectionRebuild();
    });
}

} // namespace suns
