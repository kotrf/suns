#include "route_program_dock.hpp"

#include "main_window.hpp"
#include "colony_plan_combo.hpp"

#include <QBrush>
#include <QColor>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGroupBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPen>
#include <QProgressBar>
#include <QPushButton>
#include <QSizePolicy>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QSignalBlocker>
#include <QShortcut>
#include <QStyle>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>

namespace suns {

namespace {

constexpr int kRouteOverlayDataKey = 73;

class WarpSelector final : public QProgressBar {
public:
    explicit WarpSelector(QWidget* parent = nullptr) : QProgressBar(parent)
    {
        setObjectName("routeWarpSelector");
        setRange(1, kMaxWarp);
        setValue(1);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumHeight(23);
        connect(this, &QProgressBar::valueChanged, this, [this] { updateAppearance(); });
        updateAppearance();
    }

    void setSafeWarp(int warp)
    {
        safeWarp_ = std::clamp(warp, 0, static_cast<int>(kMaxWarp));
        updateAppearance();
    }

    void setDamageRate(double damageRate)
    {
        damageRate_ = std::max(0.0, damageRate);
        updateAppearance();
    }

    void setGateAvailable(bool available, int conventionalWarp)
    {
        const int limit = available ? kRouteStargateSpeed : kMaxWarp;
        if (limit == maximum()) return;
        const QSignalBlocker blocked(this);
        const auto previous = value();
        setMaximum(limit);
        setValue(previous > limit ? conventionalWarp : previous);
        updateAppearance();
    }

    void setGateWarning(const QString& warning)
    {
        gateWarning_ = warning;
        updateAppearance();
    }

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (!isEnabled() || event->button() != Qt::LeftButton) {
            QProgressBar::mousePressEvent(event);
            return;
        }
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (isEnabled() && event->button() == Qt::LeftButton) {
            selectAt(event->position().x());
            event->accept();
        } else QProgressBar::mouseReleaseEvent(event);
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        switch (event->key()) {
        case Qt::Key_Left:
        case Qt::Key_Down: setValue(std::max(minimum(), value() - 1)); return;
        case Qt::Key_Right:
        case Qt::Key_Up: setValue(std::min(maximum(), value() + 1)); return;
        case Qt::Key_Home: setValue(minimum()); return;
        case Qt::Key_End: setValue(maximum()); return;
        default: QProgressBar::keyPressEvent(event); return;
        }
    }

private:
    void selectAt(double x)
    {
        const auto width = std::max(1, contentsRect().width());
        const auto fraction = std::clamp(
            (x - contentsRect().left()) / static_cast<double>(width), 0.0, 1.0);
        setValue(std::clamp(
            minimum() + static_cast<int>(std::lround(fraction * (maximum() - minimum()))),
            minimum(), maximum()));
    }

    void updateAppearance()
    {
        const bool gate = value() == kRouteStargateSpeed;
        const bool unsafe = gate ? !gateWarning_.isEmpty() : damageRate_ > 1e-8;
        if (property("unsafe").toBool() != unsafe) {
            setProperty("unsafe", unsafe);
            style()->unpolish(this);
            style()->polish(this);
        }
        if (gate) {
            setFormat("Use Stargate");
            setToolTip(unsafe ? gateWarning_ : QString("One movement year. Overload can damage the fleet."));
            return;
        }
        const auto damageText=damageRate_<0.01 ? QString("<0.01") : QString::number(damageRate_,'f',2);
        setFormat(unsafe
            ? QString("W%1 • +%2% damage/turn").arg(value()).arg(damageText)
            : QString("W%1 • base W%2").arg(value()).arg(safeWarp_));
        auto tooltip = unsafe
            ? QString("Hull risk at the reported position: base rating W%1, selected W%2. Conditions along the route can change the risk.")
                  .arg(safeWarp_).arg(value())
            : QString("Selected W%1; base rating W%2. No local risk in received profiles. Conditions along the route can change the risk.")
                  .arg(value()).arg(safeWarp_);
        if (maximum() == kRouteStargateSpeed) tooltip += "\nMove past Warp 10 to use the stargate.";
        setToolTip(tooltip);
    }

    int safeWarp_{1};
    double damageRate_{};
    QString gateWarning_;
};

void drawRouteOverlay(MainWindow& window, std::optional<Position> coordinateDraft = std::nullopt)
{
    auto* scene = window.routeProgramScene();
    if (!scene) return;

    // Route-table and panel updates can ask for the very same overlay. Keep
    // the items and only invalidate the pieces whose geometry changed.
    QGraphicsEllipseItem* marker = nullptr;
    std::vector<QGraphicsLineItem*> segments;
    for (auto* item : scene->items(Qt::AscendingOrder)) {
        if (!item->data(kRouteOverlayDataKey).toBool()) continue;
        if (auto* line = qgraphicsitem_cast<QGraphicsLineItem*>(item)) segments.push_back(line);
        else marker = qgraphicsitem_cast<QGraphicsEllipseItem*>(item);
    }
    if (coordinateDraft) {
        if (!marker) {
            marker = scene->addEllipse(-5, -5, 10, 10, QPen(QColor("#96d7ff"), 1.5));
            marker->setFlag(QGraphicsItem::ItemIgnoresTransformations);
            marker->setAcceptedMouseButtons(Qt::NoButton);
            marker->setData(kRouteOverlayDataKey, true);
            marker->setToolTip("New coordinate waypoint — press Add waypoint to confirm");
            marker->setZValue(12);
        }
        marker->setPos(coordinateDraft->x, coordinateDraft->y);
    } else {
        delete marker;
    }

    const auto points = window.selectedFleetRouteProgramPolyline();
    const auto segmentCount = points.empty() ? 0 : points.size() - 1;
    for (std::size_t i = segmentCount; i < segments.size(); ++i) delete segments[i];

    QPen pen(QColor(110, 190, 255, 175));
    pen.setWidthF(0.8);
    pen.setCosmetic(true);
    pen.setStyle(Qt::SolidLine);

    for (std::size_t i = 0; i < segmentCount; ++i) {
        const auto& from = points[i];
        const auto& to = points[i + 1];
        const QLineF geometry(from.x, from.y, to.x, to.y);
        if (i < segments.size()) {
            if (segments[i]->line() != geometry) segments[i]->setLine(geometry);
            continue;
        }
        auto* line = scene->addLine(geometry, pen);
        line->setData(kRouteOverlayDataKey, true);
        line->setZValue(-10.0);
        line->setAcceptedMouseButtons(Qt::NoButton);
    }
}

FleetArrivalAction actionFromControls(
    QComboBox* actionCombo, QComboBox* cargoCombo, QSpinBox* reserveSpin, QDoubleSpinBox* fuelReserveSpin, ColonyPlanCombo* colonyPlan)
{
    FleetArrivalAction action;
    action.kind = static_cast<FleetArrivalActionKind>(actionCombo->currentData().toInt());
    action.reservePopulation = static_cast<std::uint64_t>(std::max(0, reserveSpin->value()));
    action.cargo = static_cast<FleetCargoKind>(cargoCombo->currentData().toInt());
    if (action.kind == FleetArrivalActionKind::Colonize) action.colonyPlan = colonyPlan->plan();
    if (action.kind == FleetArrivalActionKind::SupplyOutpost) action.reserveFuel = fuelReserveSpin->value();
    return action;
}

} // namespace

void attachRouteProgramDock(MainWindow& window)
{
    auto* dock = new QDockWidget("Fleet Route Program", &window);
    dock->setObjectName("fleetRouteProgramDock");
    dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    auto* panel = new QWidget(dock);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    panel->setObjectName("routeProgramPanel");

    const auto helpText = QString(
        "Select the fleet to program, click New waypoint, then click any point, star or another fleet on the map. "
        "Choose speed and an arrival action, then add the waypoint. Use Stargate is the last speed when both orbits have owned gates. "
        "Check the overload warning before committing a jump. Esc cancels map-target mode. "
        "For a faster order, right-click a star or fleet to append it immediately with the current settings. "
        "Selecting a system lists it and all visible orbiting fleets in Destination; enemies are red.\n\n"
        "Select a route row to change that leg's Warp. New waypoint leaves editing and starts map picking. "
        "The table shows nominal ETA from distance / Warp²; actual fuel use and arrival outcomes resolve on End Turn. "
        "Each leg keeps its own Warp and arrival action. Friendly moving targets are resolved every turn. Merge absorbs the pursuing fleet into the target fleet. "
        "Mining, mine laying/sweeping, bombardment, field research and wreck recovery are persistent final-waypoint tasks. They begin on arrival without another command. Stop/new travel cancels work without changing emissions. Load and unload use the real surface stockpile on arrival. Repeat Orders repeats the whole route; terminal actions cannot be repeated. "
        "Colonization dismantles the entire fleet and recovers 33% of its ship minerals. Dockside loading and refuelling are in Fleet Logistics.");
    auto* headingRow = new QHBoxLayout;
    auto* heading = new QLabel("Program orders for one fleet", panel);
    heading->setObjectName("routeProgramHeading");
    auto* helpButton = new QToolButton(panel);
    helpButton->setObjectName("routeProgramHelpButton");
    helpButton->setText("?");
    helpButton->setToolTip(helpText);
    helpButton->setAccessibleName("Route Program help");
    headingRow->addWidget(heading);
    headingRow->addStretch(1);
    headingRow->addWidget(helpButton);
    layout->addLayout(headingRow);

    auto* sourceFleetCombo = new QComboBox(panel);
    sourceFleetCombo->setObjectName("routeSourceFleetCombo");
    auto* sourceForm = new QFormLayout;
    sourceForm->addRow("Fleet to program", sourceFleetCombo);
    layout->addLayout(sourceForm);

    auto* routeGroup = new QGroupBox("Current program", panel);
    routeGroup->setObjectName("routeSummaryGroup");
    auto* routeLayout = new QVBoxLayout(routeGroup);
    routeLayout->setContentsMargins(6, 6, 6, 6);
    routeLayout->setSpacing(3);
    auto* workStatus = new QLabel(routeGroup);
    workStatus->setObjectName("routeWorkStatus");
    workStatus->setTextFormat(Qt::PlainText);
    workStatus->setWordWrap(true);
    routeLayout->addWidget(workStatus);
    const auto refreshWorkStatus = [&window, workStatus] {
        const auto text = window.selectedFleetRouteWorkStatus();
        if (workStatus->text() != text) workStatus->setText(text);
        workStatus->setVisible(!text.isEmpty());
    };
    QObject::connect(&window, &MainWindow::routeProgramContextChanged, panel, refreshWorkStatus);
    refreshWorkStatus();

    auto* routeTree = new QTreeWidget(routeGroup);
    routeTree->setObjectName("routeProgramQueue");
    routeTree->setColumnCount(5);
    routeTree->setHeaderLabels({"#", "Destination", "Speed", "ETA ≈", "Fuel ≈"});
    routeTree->headerItem()->setToolTip(3, "Nominal travel years: distance / Warp², rounded up per leg. Actual timing resolves on End Turn.");
    routeTree->headerItem()->setToolTip(4, "Approximate fuel cost in mg per leg, at its Warp and the current received/planned cargo. Assumes open space; actual costs resolve on End Turn.");
    routeTree->setRootIsDecorated(false);
    routeTree->setAlternatingRowColors(true);
    routeTree->setSelectionMode(QAbstractItemView::SingleSelection);
    routeTree->setSelectionBehavior(QAbstractItemView::SelectRows);
    routeTree->header()->setStretchLastSection(false);
    routeTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    routeTree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    routeTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    routeTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    routeTree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    routeTree->setTextElideMode(Qt::ElideMiddle);
    routeTree->setFixedHeight(100);
    routeLayout->addWidget(routeTree);
    auto* selectedAction = new QLabel("Select a waypoint to view its arrival action.", routeGroup);
    selectedAction->setObjectName("routeSelectedArrivalAction");
    selectedAction->setWordWrap(true);
    selectedAction->setTextFormat(Qt::PlainText);
    routeLayout->addWidget(selectedAction);
    QObject::connect(routeTree, &QTreeWidget::itemSelectionChanged, panel, [=] {
        const auto selected = routeTree->selectedItems();
        selectedAction->setText(selected.isEmpty()
            ? "Select a waypoint to view its arrival action."
            : QString("On arrival: %1").arg(selected.front()->data(0, Qt::UserRole).toString()));
    });
    auto* routeButtons = new QHBoxLayout;
    auto* moveUpButton = new QPushButton("Move up", routeGroup);
    auto* moveDownButton = new QPushButton("Move down", routeGroup);
    auto* removeButton = new QPushButton("Remove", routeGroup);
    auto* newWaypointButton = new QPushButton("New waypoint", routeGroup);
    newWaypointButton->setObjectName("routeNewWaypointButton");
    newWaypointButton->setToolTip("Click a point, star or another fleet on the map to add a waypoint; Esc cancels");
    routeButtons->addWidget(moveUpButton);
    routeButtons->addWidget(moveDownButton);
    routeButtons->addWidget(removeButton);
    routeButtons->addWidget(newWaypointButton);
    moveUpButton->setEnabled(false);
    moveDownButton->setEnabled(false);
    removeButton->setEnabled(false);
    routeLayout->addLayout(routeButtons);
    auto* estimateButton = new QPushButton("Route estimate…", routeGroup);
    estimateButton->setObjectName("routeEstimateButton");
    routeLayout->addWidget(estimateButton);
    QObject::connect(estimateButton, &QPushButton::clicked, panel, [&window] {
        QMessageBox dialog(&window);
        dialog.setWindowTitle("Route estimate");
        dialog.setTextFormat(Qt::RichText);
        dialog.setObjectName("routeEstimateDialog");
        dialog.setText(window.selectedFleetRouteProgramEstimate());
        dialog.exec();
    });
    layout->addWidget(routeGroup);

    auto* waypointGroup = new QGroupBox("Add waypoint", panel);
    waypointGroup->setObjectName("routeWaypointGroup");
    auto* waypointLayout = new QVBoxLayout(waypointGroup);
    waypointLayout->setContentsMargins(6, 6, 6, 6);
    waypointLayout->setSpacing(3);

    auto* warpSelector = new WarpSelector(waypointGroup);
    warpSelector->setStyleSheet(R"(
        QProgressBar#routeWarpSelector {
            color: #eef6ff;
            background: #0b131d;
            border: 1px solid #3b5870;
            border-radius: 3px;
            text-align: center;
        }
        QProgressBar#routeWarpSelector::chunk { background: #409bc5; }
        QProgressBar#routeWarpSelector[unsafe="true"]::chunk { background: #c94747; }
    )");
    auto* warpHelpButton = new QToolButton(waypointGroup);
    warpHelpButton->setText("?");
    warpHelpButton->setAccessibleName("Unsafe Warp explanation");
    warpHelpButton->setToolTip("Why does the Warp selector turn red?");
    auto* warpRow = new QWidget(waypointGroup);
    auto* warpRowLayout = new QHBoxLayout(warpRow);
    warpRowLayout->setContentsMargins(0, 0, 0, 0);
    warpRowLayout->addWidget(warpSelector, 1);
    warpRowLayout->addWidget(warpHelpButton);
    auto* targetTypeCombo = new QComboBox(waypointGroup);
    targetTypeCombo->setObjectName("routeTargetTypeCombo");
    targetTypeCombo->addItem("Selected star", 0);
    targetTypeCombo->addItem("Friendly fleet", 1);
    targetTypeCombo->addItem("Enemy fleet position", 2);
    targetTypeCombo->addItem("Map coordinates", 3);
    auto* targetFleetCombo = new QComboBox(waypointGroup);
    targetFleetCombo->setObjectName("routeTargetFleetCombo");
    targetFleetCombo->setEnabled(false);
    // Destination/map picking drives these compatibility selectors. Unmanaged
    // visible children otherwise appear at (0,0) over the group title.
    targetTypeCombo->hide();
    targetFleetCombo->hide();
    auto* destinationCombo = new QComboBox(waypointGroup);
    destinationCombo->setObjectName("routeDestinationCombo");
    destinationCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    destinationCombo->setMinimumContentsLength(12);
    destinationCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    destinationCombo->setToolTip(
        "Choose the system, any friendly fleet, or map coordinates. Enemy fleet positions are red.");
    auto* actionCombo = new QComboBox(waypointGroup);
    actionCombo->setObjectName("routeArrivalActionCombo");
    actionCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    actionCombo->setMinimumContentsLength(16);
    actionCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    actionCombo->addItem("No action", static_cast<int>(FleetArrivalActionKind::None));
    actionCombo->addItem("Load all available", static_cast<int>(FleetArrivalActionKind::LoadAllAvailable));
    actionCombo->addItem("Unload all of selected cargo", static_cast<int>(FleetArrivalActionKind::UnloadAll));
    actionCombo->addItem("Colonize world", static_cast<int>(FleetArrivalActionKind::Colonize));
    actionCombo->addItem("Remote Mining (persistent)", static_cast<int>(FleetArrivalActionKind::RemoteMining));
    actionCombo->addItem("Merge with fleet", static_cast<int>(FleetArrivalActionKind::MergeWithFleet));
    actionCombo->addItem("Lay minefields (persistent)", static_cast<int>(FleetArrivalActionKind::LayMinefields));
    actionCombo->addItem("Sweep hostile mines (persistent)", static_cast<int>(FleetArrivalActionKind::SweepMinefields));
    actionCombo->addItem("Bombard enemy colony (persistent)", static_cast<int>(FleetArrivalActionKind::BombardColony));
    actionCombo->addItem("Field research (persistent)", static_cast<int>(FleetArrivalActionKind::FieldResearch));
    actionCombo->addItem("Recover wreckage (persistent)", static_cast<int>(FleetArrivalActionKind::RecoverWreckage));
    actionCombo->addItem("Scrap Fleet (dismantle all ships)", static_cast<int>(FleetArrivalActionKind::ScrapFleet));
    actionCombo->addItem("Broadcast Decoy (expends probe)", static_cast<int>(FleetArrivalActionKind::BroadcastDecoy));
    actionCombo->addItem("Scan once", static_cast<int>(FleetArrivalActionKind::ScanOnce));
    actionCombo->addItem("Refuel at depot", int(FleetArrivalActionKind::Refuel));
    actionCombo->addItem("Deploy outpost (permanent)", int(FleetArrivalActionKind::DeployOutpost));
    actionCombo->addItem("Transfer fuel to fleet / outpost", int(FleetArrivalActionKind::SupplyOutpost));
    actionCombo->addItem("Recover scientific specimen", int(FleetArrivalActionKind::RecoverSample));
    actionCombo->addItem("Stargate hop (use Add gate step…)",int(FleetArrivalActionKind::TransitStargate));
    actionCombo->addItem("Mineral load policy (edit in Logistics)",int(FleetArrivalActionKind::LoadMinerals));
    actionCombo->addItem("Unload for transport line (edit in Logistics)",int(FleetArrivalActionKind::UnloadTransportLine));
    actionCombo->addItem("Multi-stop delivery visit (edit in Logistics)",int(FleetArrivalActionKind::UnloadTransportStop));
    if (auto* model=qobject_cast<QStandardItemModel*>(actionCombo->model()))
        model->item(actionCombo->count()-1)->setEnabled(false);
    const auto workTip = [&](FleetArrivalActionKind kind, const QString& text) {
        actionCombo->setItemData(actionCombo->findData(int(kind)), text, Qt::ToolTipRole);
    };
    workTip(FleetArrivalActionKind::RemoteMining, "Extracted minerals go to the planet's surface stockpile.");
    workTip(FleetArrivalActionKind::LayMinefields, "Requires a mine layer. Lays at the final waypoint every year until stopped; the new field affects later movement years.");
    workTip(FleetArrivalActionKind::SweepMinefields, "Requires beams. Sweeps hostile fields within 10 ly of their boundary after movement; it does not protect the approach this year.");
    workTip(FleetArrivalActionKind::BombardColony, "Requires bombs and a known enemy colony. Starts after arrival/combat, repeats until stopped; friendly or empty worlds are never bombed.");
    workTip(FleetArrivalActionKind::FieldResearch, "Requires a scanner and active sensors when collecting data. One study per empire/objective: star Energy 12; deep planet Biology 12 (artifact site 32); wormhole Propulsion 24. Rewards wait for report delivery. The order does not change emissions.");
    workTip(FleetArrivalActionKind::RecoverWreckage, "Requires a scanner, cargo space and reported wreckage within 10 ly. Recovers one nearest specimen per year; only unfamiliar technology yields science. Targets can expire before arrival.");
    workTip(FleetArrivalActionKind::ScrapFleet, "Dismantles every ship at the final waypoint; no repeat. Deep-space material recovery: 0–50%, weighted towards 50%. Orbital recovery: 75% above your populated colony, 50% at other planets; both retain a 20% chance of losing another 5–15 percentage points. Cargo minerals survive intact. Unload passengers/samples/xenocrystals first. Requires transmissions or local colony exchange for the final packet; fixed bases use Decommission.");
    workTip(FleetArrivalActionKind::BroadcastDecoy, "Expends a lone Survey Probe fitted with a Decoy Transmitter at the final waypoint. "
        "Creates one false signal area. The probe needs transmissions or local colony exchange for its final report. "
        "Materials are recovered using the normal dismantling rules.");
    workTip(FleetArrivalActionKind::ScanOnce, "Uses fitted scanners once at this waypoint. The fleet then follows its next waypoint "
        "under its emission policy. Passive and radio-silent fleets buffer the results until their next permitted upload.");
    workTip(FleetArrivalActionKind::RecoverWreckage, "Requires a scanner and cargo capacity. Within 10 ly, collects one nearest wreck per year. Mineral salvage fills only free shared hold space; the remainder stays. Scientific wrecks may yield unfamiliar technology. Wrecks expire after 20 years.");
    workTip(FleetArrivalActionKind::DeployOutpost, "One ship with one paid kit, no colonists, at least 5 ly from stars and 1 ly from another installation. Permanent; last waypoint only, no repeat.");
    workTip(FleetArrivalActionKind::SupplyOutpost, "Choose a friendly fleet in Destination to follow it and transfer fuel on arrival, keeping the specified donor reserve. At a coordinate waypoint, supplies an owned outpost. Actual fuel and tank space are checked on arrival.");
    auto* cargoCombo = new QComboBox(waypointGroup);
    cargoCombo->setObjectName("routeCargoCombo");
    cargoCombo->addItem("Orbital colonists",static_cast<int>(FleetCargoKind::OrbitalColonists));
    cargoCombo->addItem("Colonists", static_cast<int>(FleetCargoKind::Colonists));
    cargoCombo->addItem("Ironium", static_cast<int>(FleetCargoKind::Ironium));
    cargoCombo->addItem("Boranium", static_cast<int>(FleetCargoKind::Boranium));
    cargoCombo->addItem("Germanium", static_cast<int>(FleetCargoKind::Germanium));
    cargoCombo->addItem("All cargo", static_cast<int>(FleetCargoKind::All));
    cargoCombo->addItem("Xenocrystal (1 kt/unit)", static_cast<int>(FleetCargoKind::Xenocrystal));
    cargoCombo->setEnabled(false);
    auto* reserveSpin = new QSpinBox(waypointGroup);
    reserveSpin->setObjectName("routeReserveSpin");
    reserveSpin->setRange(0, 2'000'000'000);
    reserveSpin->setValue(1000);
    reserveSpin->setEnabled(false);

    auto* fuelReserveSpin = new QDoubleSpinBox(waypointGroup);
    fuelReserveSpin->setObjectName("routeFuelReserveSpin");
    fuelReserveSpin->setRange(0, 1e12); fuelReserveSpin->setDecimals(2); fuelReserveSpin->setSuffix(" mg");
    fuelReserveSpin->setValue(100); fuelReserveSpin->setEnabled(false);
    auto* form = new QFormLayout;
    form->setVerticalSpacing(3);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow("Destination", destinationCombo);
    form->addRow("Speed", warpRow);
    auto* gateWarning = new QLabel(waypointGroup);
    gateWarning->setObjectName("routeGateWarning");
    gateWarning->setWordWrap(true);
    gateWarning->setStyleSheet("color: #ff9f85");
    gateWarning->hide();
    form->addRow(gateWarning);
    form->addRow("On arrival", actionCombo);
    auto* colonyPlan = new ColonyPlanCombo(waypointGroup,
        [&window](const auto& value) { return window.colonyPlanApplicableForOrders(value); });
    colonyPlan->setObjectName("routeColonyPlanCombo");
    colonyPlan->setTemplates(window.colonyTemplatesForOrders());
    auto* planRow = new QWidget(waypointGroup);
    auto* planLayout = new QHBoxLayout(planRow);
    planLayout->setContentsMargins(0, 0, 0, 0);
    planLayout->addWidget(colonyPlan, 1);
    auto* editPlans = new QToolButton(planRow);
    editPlans->setText("Edit…");
    editPlans->setObjectName("routeEditColonyPlans");
    editPlans->setToolTip("Open Colony Development Templates in a separate window");
    planLayout->addWidget(editPlans);
    form->addRow("Colony plan", planRow);
    QObject::connect(editPlans, &QToolButton::clicked, panel, [&window] { window.openColonyTemplates(); });
    actionCombo->setToolTip("Select a route row to edit its arrival order, or New waypoint to choose an action before adding a destination. Persistent work must be on the final waypoint; Stop cancels work and travel without changing emissions.");
    form->addRow("Cargo", cargoCombo);
    form->addRow("Leave population", reserveSpin);
    form->addRow("Keep tanker fuel", fuelReserveSpin);
    waypointLayout->addLayout(form);

    auto* pickTargetButton = new QPushButton("Pick target on map…", waypointGroup);
    pickTargetButton->setObjectName("routePickTargetButton");
    pickTargetButton->setCheckable(true);
    pickTargetButton->setToolTip(
        "Keep the source fleet selected while choosing any point, star or another fleet on the map");
    waypointLayout->addWidget(pickTargetButton);
    auto* pickedTargetLabel = new QLabel(
        "Tip: New waypoint lets you choose any point on the map.", waypointGroup);
    pickedTargetLabel->setObjectName("routePickedTargetLabel");
    pickedTargetLabel->setWordWrap(true);
    pickedTargetLabel->hide();
    waypointLayout->addWidget(pickedTargetLabel);

    auto* appendButton = new QPushButton("Add waypoint", waypointGroup);
    appendButton->setObjectName("routeAddButton");
    appendButton->setToolTip("Append the selected destination with its Warp and On arrival order.");
    auto* waypointActions = new QHBoxLayout;
    waypointActions->setSpacing(4);
    waypointActions->addWidget(appendButton, 1);
    auto* gateButton = new QPushButton("Add gate step…", waypointGroup);
    gateButton->setObjectName("routeAddGateButton");
    gateButton->setToolTip("Append an approach and autonomous gate hop using received owned gates; unavailable transit waits and retries.");
    QObject::connect(gateButton,&QPushButton::clicked,panel,[&window] { window.openStargateRouteDialog(); });
    waypointLayout->addWidget(gateButton);
    auto* alternativesButton = new QPushButton("Compare routes…", waypointGroup);
    alternativesButton->setObjectName("routeAlternativesButton");
    alternativesButton->setToolTip("Compare the direct route and coarse cloud bypasses to the selected star, then append your choice.");
    waypointLayout->addWidget(alternativesButton);
    auto* workHereButton = new QPushButton("Start work here", waypointGroup);
    workHereButton->setObjectName("routeWorkHereButton");
    workHereButton->setToolTip("Use the selected work at this stationary fleet's reported position. Remote Mining sends a task without adding a waypoint. Normal command delay applies; emissions stay unchanged.");
    waypointActions->addWidget(workHereButton, 1);
    waypointLayout->addLayout(waypointActions);
    layout->addWidget(waypointGroup);

    auto* repeatCheck = new QCheckBox("Repeat Orders", panel);
    repeatCheck->setToolTip("Restart the complete route after its final waypoint");
    auto* programActions = new QHBoxLayout;
    programActions->addWidget(repeatCheck);

    auto* clearButton = new QPushButton("Stop work / route", panel);
    clearButton->setObjectName("routeStopButton");
    clearButton->setToolTip("Stop travel and persistent work when this command arrives. Emission settings stay unchanged.");
    programActions->addWidget(clearButton);
    layout->addLayout(programActions);

    layout->addStretch(1);

    dock->setWidget(panel);
    window.addDockWidget(Qt::RightDockWidgetArea, dock);

    const auto updateCargoControls = [=, &window] {
        const auto action = static_cast<FleetArrivalActionKind>(actionCombo->currentData().toInt());
        fuelReserveSpin->setEnabled(window.selectedFleetForRouteProgram() != 0 && action == FleetArrivalActionKind::SupplyOutpost);
        fuelReserveSpin->setVisible(action == FleetArrivalActionKind::SupplyOutpost);
        form->labelForField(fuelReserveSpin)->setVisible(action == FleetArrivalActionKind::SupplyOutpost);
        planRow->setVisible(action == FleetArrivalActionKind::Colonize);
        form->labelForField(planRow)->setVisible(action == FleetArrivalActionKind::Colonize);
        colonyPlan->setEnabled(window.selectedFleetForRouteProgram() != 0 && action == FleetArrivalActionKind::Colonize);
        auto cargo = static_cast<FleetCargoKind>(cargoCombo->currentData().toInt());
        if (action == FleetArrivalActionKind::LoadAllAvailable && cargo == FleetCargoKind::All) {
            const QSignalBlocker blocker(cargoCombo);
            cargoCombo->setCurrentIndex(
                cargoCombo->findData(static_cast<int>(FleetCargoKind::Colonists)));
            cargo = FleetCargoKind::Colonists;
        }
        const auto transfersCargo = action == FleetArrivalActionKind::LoadAllAvailable
            || action == FleetArrivalActionKind::UnloadAll;
        workHereButton->setEnabled(window.selectedFleetForRouteProgram() != 0
            && (arrival_work_task(action).has_value() || action == FleetArrivalActionKind::ScrapFleet
                || action == FleetArrivalActionKind::BroadcastDecoy || action == FleetArrivalActionKind::ScanOnce));
        workHereButton->setText(action == FleetArrivalActionKind::ScrapFleet ? "Scrap here"
            : action == FleetArrivalActionKind::BroadcastDecoy ? "Broadcast here"
            : action == FleetArrivalActionKind::ScanOnce ? "Scan here"
            : action == FleetArrivalActionKind::RemoteMining ? "Start mining here" : "Start work here");
        cargoCombo->setEnabled(transfersCargo);
        reserveSpin->setEnabled(
            action == FleetArrivalActionKind::LoadAllAvailable && (cargo == FleetCargoKind::Colonists || cargo==FleetCargoKind::OrbitalColonists));
    };
    QObject::connect(actionCombo, &QComboBox::currentIndexChanged, panel, [=](int) { updateCargoControls(); });
    QObject::connect(cargoCombo, &QComboBox::currentIndexChanged, panel, [=](int) { updateCargoControls(); });
    const auto coordinateTarget = std::make_shared<std::optional<Position>>();
    QObject::connect(targetTypeCombo, &QComboBox::currentIndexChanged, panel, [=](int) {
        const auto targetType = targetTypeCombo->currentData().toInt();
        const bool fleetTarget = targetType == 1 || targetType == 2;
        const bool friendlyFleetTarget = targetType == 1;
        targetFleetCombo->setEnabled(fleetTarget);
        appendButton->setText(targetType == 2
            ? "Add enemy position"
            : fleetTarget ? "Add fleet target" : "Add waypoint");
        const auto currentAction = static_cast<FleetArrivalActionKind>(actionCombo->currentData().toInt());
        // Picking a destination must not opt into a destructive merge or
        // replace an already chosen fuel transfer. Only discard actions that
        // cannot apply to the new target type.
        if ((friendlyFleetTarget && currentAction != FleetArrivalActionKind::None
                && currentAction != FleetArrivalActionKind::MergeWithFleet
                && currentAction != FleetArrivalActionKind::SupplyOutpost)
            || targetType == 2
            || (!friendlyFleetTarget && currentAction == FleetArrivalActionKind::MergeWithFleet)) {
            actionCombo->setCurrentIndex(
                actionCombo->findData(static_cast<int>(FleetArrivalActionKind::None)));
        }
    });
    const auto applyDestinationChoice = [=] {
        const auto index = destinationCombo->currentIndex();
        if (index < 0) return;
        const auto kind = destinationCombo->itemData(index, Qt::UserRole).toInt();
        const auto id = destinationCombo->itemData(index, Qt::UserRole + 1).toUInt();
        targetTypeCombo->setCurrentIndex(
            targetTypeCombo->findData(kind == 4 ? 3 : kind == 3 ? 2 : kind == 2 ? 1 : 0));
        if (kind == 2 || kind == 3) {
            targetFleetCombo->setCurrentIndex(
                targetFleetCombo->findData(static_cast<quint32>(id)));
        }
    };
    const auto rebuildDestinationChoices =
        [=, &window](int preferredKind, std::uint32_t preferredId) {
            const QSignalBlocker blocker(destinationCombo);
            destinationCombo->clear();
            const auto options = window.routeProgramTargetsAtSelectedSystem();
            for (const auto& option : options) {
                destinationCombo->addItem(option.label);
                const auto index = destinationCombo->count() - 1;
                destinationCombo->setItemData(index, option.kind, Qt::UserRole);
                destinationCombo->setItemData(
                    index, static_cast<quint32>(option.id), Qt::UserRole + 1);
                if (option.enemy) {
                    destinationCombo->setItemData(
                        index, QBrush(QColor("#e05252")), Qt::ForegroundRole);
                }
            }

            auto preferredIndex = -1;
            for (auto index = 0; index < destinationCombo->count(); ++index) {
                const auto kind = destinationCombo->itemData(index, Qt::UserRole).toInt();
                const auto id = destinationCombo->itemData(index, Qt::UserRole + 1).toUInt();
                if (kind == preferredKind
                    && (preferredKind == 1 || id == preferredId)) {
                    preferredIndex = index;
                    break;
                }
            }
            if ((preferredKind == 2 || preferredKind == 3)
                && preferredId != 0 && preferredIndex < 0) {
                destinationCombo->addItem(QString(preferredKind == 3
                    ? "Enemy fleet — %1" : "Fleet — %1")
                    .arg(window.routeProgramMapTargetName(2, preferredId)));
                preferredIndex = destinationCombo->count() - 1;
                destinationCombo->setItemData(preferredIndex, preferredKind, Qt::UserRole);
                destinationCombo->setItemData(
                    preferredIndex, static_cast<quint32>(preferredId), Qt::UserRole + 1);
                if (preferredKind == 3) {
                    destinationCombo->setItemData(
                        preferredIndex, QBrush(QColor("#e05252")), Qt::ForegroundRole);
                }
            }
            if (preferredKind == 4 && *coordinateTarget) {
                const auto position = **coordinateTarget;
                destinationCombo->addItem(QString("Coordinates (%1, %2)")
                    .arg(position.x, 0, 'f', 1).arg(position.y, 0, 'f', 1));
                preferredIndex = destinationCombo->count() - 1;
                destinationCombo->setItemData(preferredIndex, 4, Qt::UserRole);
            }
            destinationCombo->setCurrentIndex(
                preferredIndex >= 0 ? preferredIndex
                                    : (destinationCombo->count() > 0 ? 0 : -1));
            applyDestinationChoice();
        };
    QObject::connect(destinationCombo, &QComboBox::currentIndexChanged, panel,
        [=](int) { applyDestinationChoice(); });
    // These controls describe an unsent waypoint, not a global arrival policy.
    // Keep the complete draft under its source FleetId, and switch it before
    // another UI action can run (the map itself may redraw later).
    struct WaypointDraft {
        int warp{1};
        FleetArrivalAction action{FleetArrivalActionKind::None, 1000};
        int targetType{};
        FleetId targetFleet{};
        std::optional<Position> coordinate;
    };
    struct EditorState {
        FleetId fleet{};
        std::unordered_map<FleetId, WaypointDraft> drafts;
        bool editingLeg{};
        FleetArrivalAction draftAction{FleetArrivalActionKind::None, 1000};
        int draftWarp{1};
    };
    const auto editor = std::make_shared<EditorState>();
    const auto selectedRouteIndex = [&window, routeTree]() -> std::optional<std::size_t> {
        if (routeTree->property("fleetId").toUInt() != window.selectedFleetForRouteProgram()) return {};
        const auto selected = routeTree->selectedItems();
        if (selected.isEmpty()) return {};
        const auto row = routeTree->indexOfTopLevelItem(selected.front());
        return row >= 0 ? std::optional{static_cast<std::size_t>(row)} : std::nullopt;
    };
    const auto refreshSpeed = [=, &window] {
        const auto row = editor->editingLeg ? selectedRouteIndex() : std::nullopt;
        const auto action = row ? window.selectedFleetRouteProgramLegAction(*row) : std::nullopt;
        const bool gateStep = action && action->gateAllowOverload;
        const auto targetType = targetTypeCombo->currentData().toInt();
        const bool fleetTarget = targetType == 1 || targetType == 2;
        std::optional<RouteProgramGateOption> gate;
        if (row || (!editor->editingLeg && (targetType == 0 || (targetType == 3 && *coordinateTarget))))
            gate = window.selectedFleetGateOptionForRouteProgram(row, targetType == 3 ? *coordinateTarget : std::nullopt);
        warpSelector->setGateAvailable(gate.has_value() || gateStep, window.selectedFleetSuggestedWarpForRouteProgram());
        const bool useGate = warpSelector->value() == kRouteStargateSpeed;
        auto warning = gate ? gate->warning : QString("The planned jump needs two received owned gates.");
        if (gateStep && gate && gate->blocked) warning += " The route will wait at the gate.";
        if (!useGate) warning.clear();
        warpSelector->setGateWarning(warning);
        gateWarning->setText(warning);
        gateWarning->setVisible(!warning.isEmpty());
        const auto maxWarp = window.selectedFleetMaxWarpForRouteProgram();
        const bool canMove = window.selectedFleetForRouteProgram() != 0 && maxWarp > 0;
        warpSelector->setSafeWarp(maxWarp);
        warpSelector->setDamageRate(useGate ? 0 : window.selectedFleetOverdriveDamageForRouteProgram(
            static_cast<std::uint8_t>(warpSelector->value())));
        warpSelector->setEnabled(canMove);
        appendButton->setEnabled(canMove && !editor->editingLeg && destinationCombo->currentIndex() >= 0
            && (!fleetTarget || targetFleetCombo->currentIndex() >= 0) && (!useGate || (gate && !gate->blocked)));
        alternativesButton->setEnabled(canMove && !useGate);
    };
    QObject::connect(destinationCombo, &QComboBox::currentIndexChanged, panel, refreshSpeed);
    const auto syncEditor = [=, &window](bool resetDrafts) {
        colonyPlan->setTemplates(window.colonyTemplatesForOrders());
        const auto fleet = window.selectedFleetForRouteProgram();
        const auto sources = window.availableOwnedFleetsForRouteProgram();
        if (resetDrafts || fleet != editor->fleet) window.cancelRouteProgramMapTargetPick();
        if (resetDrafts) {
            editor->drafts.clear();
            editor->fleet = 0;
        } else if (editor->fleet != 0 && !editor->editingLeg) {
            editor->drafts[editor->fleet] = {
                editor->editingLeg ? editor->draftWarp : warpSelector->value(),
                actionFromControls(actionCombo, cargoCombo, reserveSpin, fuelReserveSpin, colonyPlan),
                targetTypeCombo->currentData().toInt(),
                static_cast<FleetId>(targetFleetCombo->currentData().toUInt()), *coordinateTarget};
        }
        std::erase_if(editor->drafts, [&](const auto& entry) {
            return std::find(sources.begin(), sources.end(), entry.first) == sources.end();
        });

        const QSignalBlocker sourceBlocker(sourceFleetCombo);
        sourceFleetCombo->clear();
        const auto localSources = window.ownedFleetsAtSelectedSystem();
        const auto addHeading = [sourceFleetCombo](const QString& text) {
            const auto index = sourceFleetCombo->count();
            sourceFleetCombo->addItem(text);
            if (auto* model = qobject_cast<QStandardItemModel*>(sourceFleetCombo->model()))
                model->item(index)->setFlags(Qt::NoItemFlags);
        };
        const auto addSource = [sourceFleetCombo, &window](FleetId source, bool inOrbit) {
            sourceFleetCombo->addItem(window.fleetSourceNameForRouteProgram(source, inOrbit),
                static_cast<quint32>(source));
            const auto index = sourceFleetCombo->count() - 1;
            sourceFleetCombo->setItemData(index, sourceFleetCombo->itemText(index), Qt::ToolTipRole);
        };
        const auto heading = window.selectedSystemFleetHeading();
        addHeading(heading);
        for (const auto source : localSources) addSource(source, true);
        if (sources.size() > localSources.size() && !window.routeProgramTargetsAtSelectedSystem().empty())
            addHeading("Other fleets");
        for (const auto source : sources)
            if (std::find(localSources.begin(), localSources.end(), source) == localSources.end()) addSource(source, false);
        sourceFleetCombo->setToolTip(heading
            + "\nOrbiting fleets appear first. Choosing a system keeps the current source fleet.");
        if (auto* context = window.findChild<QLabel*>("fleetSystemContext"))
            context->setText(heading);
        sourceFleetCombo->setCurrentIndex(sourceFleetCombo->findData(static_cast<quint32>(fleet)));
        sourceFleetCombo->setPlaceholderText(sources.empty() ? "No friendly fleets" : "Select a fleet");
        sourceFleetCombo->setEnabled(!sources.empty());

        if (resetDrafts || fleet != editor->fleet) {
            const QSignalBlocker rowBlocker(routeTree);
            routeTree->clearSelection();
            routeTree->setCurrentItem(nullptr);
            editor->editingLeg = false;
            auto draft = WaypointDraft{};
            draft.warp = window.selectedFleetSuggestedWarpForRouteProgram();
            if (const auto found = editor->drafts.find(fleet); found != editor->drafts.end()) {
                draft = found->second;
            }
            const QSignalBlocker actionBlocker(actionCombo);
            const QSignalBlocker cargoBlocker(cargoCombo);
            const QSignalBlocker reserveBlocker(reserveSpin);
            const QSignalBlocker fuelBlocker(fuelReserveSpin);
            const QSignalBlocker targetTypeBlocker(targetTypeCombo);
            const QSignalBlocker targetBlocker(targetFleetCombo);
            const QSignalBlocker warpBlocker(warpSelector);
            actionCombo->setCurrentIndex(actionCombo->findData(static_cast<int>(draft.action.kind)));
            cargoCombo->setCurrentIndex(cargoCombo->findData(static_cast<int>(draft.action.cargo)));
            reserveSpin->setValue(static_cast<int>(draft.action.reservePopulation));
            fuelReserveSpin->setValue(draft.action.reserveFuel);
            colonyPlan->setPlan(draft.action.colonyPlan);
            targetTypeCombo->setCurrentIndex(targetTypeCombo->findData(draft.targetType));
            *coordinateTarget = draft.coordinate;
            targetFleetCombo->clear();
            for (const auto target : window.availableFleetTargetsForRouteProgram()) {
                targetFleetCombo->addItem(window.fleetTargetNameForRouteProgram(target),
                    static_cast<quint32>(target));
            }
            targetFleetCombo->setCurrentIndex(targetFleetCombo->findData(static_cast<quint32>(draft.targetFleet)));
            if (draft.warp == kRouteStargateSpeed)
                warpSelector->setGateAvailable(true, window.selectedFleetSuggestedWarpForRouteProgram());
            warpSelector->setValue(draft.warp);
            editor->draftWarp = draft.warp;
            editor->fleet = fleet;
            if (draft.targetType == 1 && draft.targetFleet != 0) {
                pickedTargetLabel->setText(QString("Target: <b>%1</b>")
                    .arg(window.routeProgramMapTargetName(2, draft.targetFleet).toHtmlEscaped()));
            } else if (draft.targetType == 3 && draft.coordinate) {
                pickedTargetLabel->setText(QString("Target: coordinates (%1, %2)")
                    .arg(draft.coordinate->x, 0, 'f', 1).arg(draft.coordinate->y, 0, 'f', 1));
            } else {
                pickedTargetLabel->setText(
                    "Tip: New waypoint lets you choose any point on the map.");
            }
        }
        const auto targetType = targetTypeCombo->currentData().toInt();
        const auto preferredKind = targetType == 3 ? 4 : targetType == 2 ? 3 : targetType == 1 ? 2 : 1;
        const auto preferredId = preferredKind == 2 || preferredKind == 3
            ? static_cast<std::uint32_t>(targetFleetCombo->currentData().toUInt())
            : 0U;
        rebuildDestinationChoices(preferredKind, preferredId);
        const auto currentTargetType = targetTypeCombo->currentData().toInt();
        const bool fleetTarget = currentTargetType == 1 || currentTargetType == 2;
        targetFleetCombo->setEnabled(fleet != 0 && fleetTarget && targetFleetCombo->count() > 0);
        appendButton->setText(currentTargetType == 2
            ? "Add enemy position"
            : fleetTarget ? "Add fleet target" : "Add waypoint");
        updateCargoControls();
        clearButton->setEnabled(fleet != 0);
        repeatCheck->setEnabled(fleet != 0);
        {
            const QSignalBlocker repeatBlocker(repeatCheck);
            repeatCheck->setChecked(window.selectedFleetRepeatOrdersForRouteProgram());
        }
        actionCombo->setEnabled(fleet != 0);
        targetTypeCombo->setEnabled(fleet != 0);
        destinationCombo->setEnabled(fleet != 0 && destinationCombo->count() > 0);
        pickTargetButton->setEnabled(fleet != 0);
        if (fleet == 0) {
            cargoCombo->setEnabled(false);
            reserveSpin->setEnabled(false);
        }
        if (editor->editingLeg) {
            const auto index = selectedRouteIndex();
            const auto action = index ? window.selectedFleetRouteProgramLegAction(*index) : std::nullopt;
            actionCombo->setEnabled(action && !action->gateAllowOverload);
            updateCargoControls();
            destinationCombo->setEnabled(false);
            pickTargetButton->setEnabled(false);
        }
        refreshSpeed();
        waypointGroup->setTitle(editor->editingLeg ? "Edit waypoint — Speed / On arrival" : "Add waypoint");
    };
    QObject::connect(&window, &MainWindow::routeProgramContextChanged, panel, syncEditor);
    syncEditor(false);

    QObject::connect(pickTargetButton, &QPushButton::clicked, panel,
        [&window, pickTargetButton](bool enabled) {
            if (enabled) {
                if (!window.beginRouteProgramMapTargetPick()) {
                    const QSignalBlocker blocker(pickTargetButton);
                    pickTargetButton->setChecked(false);
                }
            } else {
                window.cancelRouteProgramMapTargetPick();
            }
        });
    QObject::connect(&window, &MainWindow::routeProgramMapTargetPickChanged, panel,
        [pickTargetButton, pickedTargetLabel](bool active) {
            const QSignalBlocker blocker(pickTargetButton);
            pickTargetButton->setChecked(active);
            pickTargetButton->setText(active ? "Cancel target picking" : "Pick target on map…");
            if (active) {
                pickedTargetLabel->show();
                pickedTargetLabel->setText(
                    "Click any point, star or another fleet on the map. Esc cancels.");
            } else if (pickedTargetLabel->text().startsWith("Click any point")) {
                pickedTargetLabel->setText("Target picking canceled; current target unchanged.");
            }
        });
    auto* cancelTargetShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), panel);
    QObject::connect(cancelTargetShortcut, &QShortcut::activated, panel,
        [&window] { window.cancelRouteProgramMapTargetPick(); });
    QObject::connect(dock, &QDockWidget::visibilityChanged, panel,
        [&window](bool visible) {
            if (!visible) window.cancelRouteProgramMapTargetPick();
        });

    QObject::connect(warpHelpButton, &QToolButton::clicked, panel, [&window] {
        QMessageBox::information(
            &window,
            "Fleet speed",
            "Every fleet has a base safe Warp rating set by the least tolerant fitted engine. "
            "Cloud density shifts safe Warp by up to one: down for conventional engines, up for scoops. "
            "You may still order any speed through Warp 10. Above the safe limit the selector turns red: "
            "fuel use rises sharply and hull damage accumulates on every turn spent moving. "
            "The exact damage rate is determined by the fitted engine; at 100% damage the fleet is immobilized. "
            "A friendly orbital shipyard repairs 20% damage per year. "
            "The selector shows the local risk from the received position; actual movement resolves on End Turn. "
            "Use Stargate is available past Warp 10 between owned orbital gates. It allows a jump outside the safe distance or mass. "
            "The warning uses the current planned load. A jump that brings hull damage to 100% destroys the fleet.");
    });

    const auto syncRouteSelection = [=, &window] {
        const auto row = selectedRouteIndex();
        const auto rows = window.selectedFleetRouteProgramRows();
        const QSignalBlocker warpBlocker(warpSelector);
        if (row && *row < rows.size()) {
            if (!editor->editingLeg) {
                editor->draftWarp = warpSelector->value();
                editor->draftAction = actionFromControls(actionCombo, cargoCombo, reserveSpin, fuelReserveSpin, colonyPlan);
            }
            editor->editingLeg = true;
            if (rows[*row].stargate) warpSelector->setGateAvailable(true, window.selectedFleetSuggestedWarpForRouteProgram());
            warpSelector->setValue(rows[*row].stargate ? kRouteStargateSpeed : rows[*row].warp);
            if (const auto selected = window.selectedFleetRouteProgramLegAction(*row)) {
                const QSignalBlocker actionBlocker(actionCombo);
                const QSignalBlocker cargoBlocker(cargoCombo);
                const QSignalBlocker reserveBlocker(reserveSpin);
                const QSignalBlocker fuelBlocker(fuelReserveSpin);
                actionCombo->setCurrentIndex(actionCombo->findData(static_cast<int>(selected->kind)));
                cargoCombo->setCurrentIndex(cargoCombo->findData(static_cast<int>(selected->cargo)));
                reserveSpin->setValue(static_cast<int>(selected->reservePopulation));
                fuelReserveSpin->setValue(selected->reserveFuel);
                colonyPlan->setPlan(selected->colonyPlan);
            }
        } else if (editor->editingLeg) {
            editor->editingLeg = false;
            if (editor->draftWarp == kRouteStargateSpeed)
                warpSelector->setGateAvailable(true, window.selectedFleetSuggestedWarpForRouteProgram());
            warpSelector->setValue(editor->draftWarp);
            const QSignalBlocker actionBlocker(actionCombo);
            const QSignalBlocker cargoBlocker(cargoCombo);
            const QSignalBlocker reserveBlocker(reserveSpin);
            const QSignalBlocker fuelBlocker(fuelReserveSpin);
            actionCombo->setCurrentIndex(actionCombo->findData(static_cast<int>(editor->draftAction.kind)));
            cargoCombo->setCurrentIndex(cargoCombo->findData(static_cast<int>(editor->draftAction.cargo)));
            reserveSpin->setValue(static_cast<int>(editor->draftAction.reservePopulation));
            fuelReserveSpin->setValue(editor->draftAction.reserveFuel);
            colonyPlan->setPlan(editor->draftAction.colonyPlan);
        }
        syncEditor(false);
    };
    QObject::connect(routeTree, &QTreeWidget::itemSelectionChanged, panel, syncRouteSelection);
    const auto editLegAction = [=, &window](int) {
            if (!editor->editingLeg) return;
            const auto row = selectedRouteIndex();
            if (!row) return;
            if (!window.setSelectedFleetRouteProgramLegAction(*row,
                    actionFromControls(actionCombo, cargoCombo, reserveSpin, fuelReserveSpin, colonyPlan))) {
                if (const auto original = window.selectedFleetRouteProgramLegAction(*row)) {
                    const QSignalBlocker blocked(actionCombo);
                    actionCombo->setCurrentIndex(actionCombo->findData(static_cast<int>(original->kind)));
                    const QSignalBlocker cargoBlocked(cargoCombo), reserveBlocked(reserveSpin), fuelBlocked(fuelReserveSpin), planBlocked(colonyPlan);
                    cargoCombo->setCurrentIndex(cargoCombo->findData(static_cast<int>(original->cargo)));
                    reserveSpin->setValue(int(original->reservePopulation));
                    fuelReserveSpin->setValue(original->reserveFuel);
                    colonyPlan->setPlan(original->colonyPlan);
                    updateCargoControls();
                }
            }
        };
    QObject::connect(actionCombo, &QComboBox::currentIndexChanged, panel, editLegAction);
    QObject::connect(cargoCombo, &QComboBox::currentIndexChanged, panel, editLegAction);
    QObject::connect(reserveSpin, &QSpinBox::valueChanged, panel, editLegAction);
    QObject::connect(fuelReserveSpin, &QDoubleSpinBox::valueChanged, panel, editLegAction);
    QObject::connect(colonyPlan, &QComboBox::currentIndexChanged, panel, editLegAction);
    const auto leaveLegEditing = [=] {
        routeTree->clearSelection();
        routeTree->setCurrentItem(nullptr);
        syncRouteSelection();
    };
    // A picked map destination belongs to a new draft. Leave the selected
    // row before target-type changes can emit action edits or refresh the
    // route synchronously; that refresh would also overwrite the picked target.
    QObject::connect(&window, &MainWindow::routeProgramMapTargetPicked, panel,
        [=, &window](int kind, std::uint32_t id) {
            leaveLegEditing();
            rebuildDestinationChoices(kind, id);
            refreshSpeed();
            pickedTargetLabel->show();
            pickedTargetLabel->setText(QString("Target: <b>%1</b>")
                .arg(window.routeProgramMapTargetName(kind, id).toHtmlEscaped()));
        });
    QObject::connect(&window, &MainWindow::routeProgramMapPositionPicked, panel,
        [=, &window](double x, double y) {
            leaveLegEditing();
            *coordinateTarget = Position{x, y};
            rebuildDestinationChoices(4, 0);
            pickedTargetLabel->show();
            pickedTargetLabel->setText(QString("Target: coordinates (%1, %2)")
                .arg(x, 0, 'f', 1).arg(y, 0, 'f', 1));
            syncEditor(false);
            drawRouteOverlay(window, *coordinateTarget);
        });
    QObject::connect(newWaypointButton, &QPushButton::clicked, panel, [=, &window] {
        leaveLegEditing();
        window.beginRouteProgramMapTargetPick(true);
    });
    const auto refreshRouteTable = [=, &window, lastRouteSignature = std::make_shared<QString>()] {
        const auto selectedFleet = window.selectedFleetForRouteProgram();
        const auto rows = window.selectedFleetRouteProgramRows();
        QString signature = QString::number(selectedFleet) + ':';
        for (const auto& row : rows) {
            signature += QString("%1\x1f%2\x1f%3\x1f%4\x1f%5\x1f%6\x1f%7\x1f%8\x1f%9\x1e")
                .arg(row.destination, row.arrivalAction).arg(row.warp).arg(row.active).arg(row.stargate)
                .arg(row.eta, row.etaTooltip, row.fuel, row.fuelTooltip);
        }
        if (signature == *lastRouteSignature) return;
        const auto previousRow = routeTree->property("fleetId").toUInt() == selectedFleet
            && !routeTree->selectedItems().isEmpty() ? routeTree->currentIndex().row() : -1;
        {
            const QSignalBlocker blocker(routeTree);
            routeTree->clear();
            routeTree->setProperty("fleetId", static_cast<quint32>(selectedFleet));
            for (std::size_t index = 0; index < rows.size(); ++index) {
                const auto& row = rows[index];
                auto* item = new QTreeWidgetItem(routeTree, {
                    row.active ? QString("%1 ▶").arg(static_cast<qulonglong>(index + 1))
                               : QString::number(static_cast<qulonglong>(index + 1)),
                    row.destination, row.stargate ? QString("Use Stargate") : QString("W%1").arg(row.warp), row.eta, row.fuel,
                });
                item->setData(0, Qt::UserRole, row.arrivalAction);
                item->setToolTip(0, row.active
                    ? "Current route leg; edits replace the fleet program when delivered" : "Select to edit this leg's speed");
                item->setToolTip(1, row.destination + "\nOn arrival: " + row.arrivalAction);
                item->setToolTip(3, row.etaTooltip);
                item->setToolTip(4, row.fuelTooltip);
                if (!row.stargate && row.warp > window.selectedFleetMaxWarpForRouteProgram())
                    item->setForeground(2, QColor("#ff8787"));

            }
            if (previousRow >= 0 && !rows.empty()) routeTree->setCurrentItem(routeTree->topLevelItem(
                std::clamp(previousRow, 0, static_cast<int>(rows.size()) - 1)));
        }
        *lastRouteSignature = signature;
        syncRouteSelection();
        const auto selected = routeTree->selectedItems();
        selectedAction->setText(selected.isEmpty() ? "Select a waypoint to view its arrival action."
            : QString("On arrival: %1").arg(selected.front()->data(0, Qt::UserRole).toString()));
    };
    QObject::connect(&window, &MainWindow::routeProgramContextChanged, panel, refreshRouteTable);
    QObject::connect(warpSelector, &QProgressBar::valueChanged, panel,
        [=, &window](int warp) {
            if (editor->editingLeg)
                if (const auto row = selectedRouteIndex(); row
                    && !window.setSelectedFleetRouteProgramLegWarp(*row, static_cast<std::uint8_t>(warp))) syncRouteSelection();
            refreshSpeed();
        });
    refreshRouteTable();
    const auto appendCurrentTarget =
        [=, &window] {
            window.cancelRouteProgramMapTargetPick();
            const auto source = static_cast<FleetId>(sourceFleetCombo->currentData().toUInt());
            if (source == 0 || source != window.selectedFleetForRouteProgram()) return;
            const auto warp = static_cast<std::uint8_t>(warpSelector->value());
            const auto action = actionFromControls(actionCombo, cargoCombo, reserveSpin, fuelReserveSpin, colonyPlan);
            const auto targetType = targetTypeCombo->currentData().toInt();
            const bool appended = targetType == 3
                ? (*coordinateTarget && window.appendCoordinateWaypoint(**coordinateTarget, warp, action))
                : targetType != 0 ? window.appendFleetTargetWaypoint(
                    static_cast<FleetId>(targetFleetCombo->currentData().toUInt()), warp, action)
                : window.appendSelectedStarWaypoint(warp, action);
            if (!appended) return;

            // Edits immediately after adding a destination belong to that
            // leg, including a quick right-click on the map. Do not leave
            // Colonize/Warp editing an unsent draft until the refresh timer.
            refreshRouteTable();
            const bool separateArrival = warp == kRouteStargateSpeed && action.kind != FleetArrivalActionKind::None;
            auto* added = routeTree->topLevelItem(routeTree->topLevelItemCount() - (separateArrival ? 2 : 1));
            if (!added) return;
            routeTree->setCurrentItem(added);
            routeTree->scrollToItem(added);
            drawRouteOverlay(window);
        };
    QObject::connect(appendButton, &QPushButton::clicked, panel, appendCurrentTarget);
    QObject::connect(alternativesButton, &QPushButton::clicked, panel, [=, &window] {
        if (targetTypeCombo->currentData().toInt()!=0) {
            QMessageBox::information(&window,"Route alternatives","Choose a star destination to compare routes."); return;
        }
        window.appendSelectedStarWaypoint(static_cast<std::uint8_t>(warpSelector->value()),
            actionFromControls(actionCombo,cargoCombo,reserveSpin,fuelReserveSpin,colonyPlan),true);
        refreshRouteTable();
    });
    QObject::connect(workHereButton, &QPushButton::clicked, panel, [=, &window] {
        window.startSelectedFleetWorkHere(actionFromControls(actionCombo, cargoCombo, reserveSpin, fuelReserveSpin, colonyPlan));
    });
    QObject::connect(&window, &MainWindow::routeProgramQuickTargetRequested, panel,
        [appendCurrentTarget](int, std::uint32_t) {
            appendCurrentTarget();
        });
    QObject::connect(moveUpButton, &QPushButton::clicked, panel, [&window, routeTree, selectedRouteIndex] {
        if (const auto row = selectedRouteIndex(); row && window.moveSelectedFleetRouteProgramLeg(*row, -1)) {
            routeTree->setCurrentItem(routeTree->topLevelItem(static_cast<int>(*row) - 1));
        }
    });
    QObject::connect(moveDownButton, &QPushButton::clicked, panel, [&window, routeTree, selectedRouteIndex] {
        if (const auto row = selectedRouteIndex(); row && window.moveSelectedFleetRouteProgramLeg(*row, 1)) {
            routeTree->setCurrentItem(routeTree->topLevelItem(static_cast<int>(*row) + 1));
        }
    });
    QObject::connect(removeButton, &QPushButton::clicked, panel, [&window, selectedRouteIndex] {
        if (const auto row = selectedRouteIndex()) window.removeSelectedFleetRouteProgramLeg(*row);
    });

    QObject::connect(repeatCheck, &QCheckBox::clicked, panel, [&window, sourceFleetCombo](bool enabled) {
        const auto source = static_cast<FleetId>(sourceFleetCombo->currentData().toUInt());
        if (source == 0 || source != window.selectedFleetForRouteProgram()) return;
        window.setSelectedFleetRepeatOrdersForRouteProgram(enabled);
    });

    QObject::connect(clearButton, &QPushButton::clicked, panel, [&window, sourceFleetCombo] {
        const auto source = static_cast<FleetId>(sourceFleetCombo->currentData().toUInt());
        if (source == 0 || source != window.selectedFleetForRouteProgram()) return;
        window.clearSelectedFleetRouteProgram();
    });

    QObject::connect(sourceFleetCombo, &QComboBox::currentIndexChanged, panel,
        [&window, sourceFleetCombo](int) {
            window.cancelRouteProgramMapTargetPick();
            window.selectFleetForRouteProgram(
                static_cast<FleetId>(sourceFleetCombo->currentData().toUInt()));
        });

    // Refresh must survive moving this panel into the shared fleet dock.
    auto* timer = new QTimer(panel);
    timer->setObjectName("routeProgramRefreshTimer");
    timer->setSingleShot(true);
    timer->setInterval(0);
    QObject::connect(timer, &QTimer::timeout, panel,
        [&window, routeTree, moveUpButton, moveDownButton, removeButton,
            refreshSpeed, clearButton, repeatCheck,
            targetTypeCombo, targetFleetCombo,
            refreshRouteTable, editor, newWaypointButton, coordinateTarget,
            lastTargets = std::vector<FleetId>{}]() mutable {
            const auto selectedFleet = window.selectedFleetForRouteProgram();
            const auto targets = window.availableFleetTargetsForRouteProgram();
            if (targets != lastTargets) {
                const auto previous = static_cast<FleetId>(targetFleetCombo->currentData().toUInt());
                const QSignalBlocker blocker(targetFleetCombo);
                targetFleetCombo->clear();
                for (const auto target : targets) {
                    targetFleetCombo->addItem(
                        window.fleetTargetNameForRouteProgram(target), static_cast<quint32>(target));
                }
                const auto previousIndex = targetFleetCombo->findData(static_cast<quint32>(previous));
                targetFleetCombo->setCurrentIndex(previousIndex);
                lastTargets = targets;
            }
            const auto targetType = targetTypeCombo->currentData().toInt();
            const bool wantsFleetTarget = targetType == 1 || targetType == 2;
            targetFleetCombo->setEnabled(wantsFleetTarget && !targets.empty());
            refreshSpeed();
            clearButton->setEnabled(selectedFleet != 0);
            repeatCheck->setEnabled(selectedFleet != 0);
            {
                const QSignalBlocker blocker(repeatCheck);
                repeatCheck->setChecked(window.selectedFleetRepeatOrdersForRouteProgram());
            }
            refreshRouteTable();
            newWaypointButton->setEnabled(selectedFleet != 0);
            const auto selectedRow = routeTree->currentIndex().row();
            const auto rowCount = routeTree->topLevelItemCount();
            moveUpButton->setEnabled(selectedRow > 0);
            moveDownButton->setEnabled(selectedRow >= 0 && selectedRow + 1 < rowCount);
            removeButton->setEnabled(selectedRow >= 0);
            drawRouteOverlay(window, !editor->editingLeg && targetType == 3 ? *coordinateTarget : std::nullopt);
        });
    const auto scheduleRefresh = [timer] { timer->start(); };
    QObject::connect(&window, &MainWindow::routeProgramContextChanged, timer, scheduleRefresh);
    QObject::connect(&window, &MainWindow::routeProgramMapTargetPickChanged, timer, scheduleRefresh);
    QObject::connect(destinationCombo, &QComboBox::currentIndexChanged, timer, scheduleRefresh);
    QObject::connect(targetTypeCombo, &QComboBox::currentIndexChanged, timer, scheduleRefresh);
    QObject::connect(targetFleetCombo, &QComboBox::currentIndexChanged, timer, scheduleRefresh);
    QObject::connect(warpSelector, &QProgressBar::valueChanged, timer, scheduleRefresh);
    QObject::connect(routeTree, &QTreeWidget::itemSelectionChanged, timer, scheduleRefresh);
    QObject::connect(newWaypointButton, &QPushButton::clicked, timer, scheduleRefresh);
    timer->start();

    drawRouteOverlay(window);
}

} // namespace suns
