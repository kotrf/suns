#include "suns/orbital_habitats.hpp"
#include "suns/native_orbital.hpp"
#include "native_orbital_ui.hpp"
#include "suns/production.hpp"
#include "suns/mobile_base.hpp"
#include "main_window.hpp"
#include "application_icon.hpp"
#include "suns/interstellar_medium.hpp"
#include "suns/deep_space.hpp"
#include <QAction>
#include "suns/computer_player.hpp"
#include "suns/stations.hpp"
#include "suns/reconnaissance.hpp"
#include "suns/strategic_operations.hpp"
#include "suns/science_samples.hpp"
#include "suns/campaign.hpp"
#include "suns/exotic_materials.hpp"
#include "suns/wormholes.hpp"

#include "suns/communications.hpp"
#include "ship_designer_dialog.hpp"
#include "star_item.hpp"
#include "map_marker_items.hpp"
#include "colony_plan_combo.hpp"

#include <QBrush>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFont>
#include <QFontMetricsF>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsTextItem>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QTextBrowser>
#include <QScrollBar>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QTimer>
#include <QPolygonF>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>

#include <set>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <type_traits>
#include <utility>
#include <unordered_map>

namespace suns {

namespace {

constexpr int kMapItemStar = 1;
constexpr int kMapItemFleet = 2;

QString productionName(ProductionKind kind)
{
    switch (kind) {
    case ProductionKind::ColonyShip: return "Colony Ship";
    case ProductionKind::Factory: return "Basic factory";
    case ProductionKind::AdvancedFactory: return "Advanced factory";
    case ProductionKind::AdvancedMine: return "Advanced mine";
    case ProductionKind::UpgradeFactory: return "Upgrade factory";
    case ProductionKind::UpgradeMine: return "Upgrade mine";
    case ProductionKind::Mine: return "Mine";
    case ProductionKind::ReconstructFactory: return "Factory reconstruction";
    case ProductionKind::ReconstructMine: return "Mine reconstruction";
    case ProductionKind::CleanupContamination: return "Contamination cleanup";
    case ProductionKind::Research: return "Research";
    case ProductionKind::OrbitalStation: return "Orbital Dock";
    case ProductionKind::Terraforming: return "Terraforming";
    case ProductionKind::ColonyDefense: return "Colony Defense";
    case ProductionKind::LocalRadar: return "Local Planetary Radar";
    case ProductionKind::PlanetaryRadar: return "Planetary Radar";
    }
    return "Production";
}

QString fleetRoleName(FleetRole role)
{
    return role == FleetRole::Scout ? "Scout" : "Colony Ship";
}

QString productionSummary(const GameState& state, const Planet& planet)
{
    if (planet.productionQueue.empty()) return "Idle";

    const auto& item = planet.productionQueue.front();
    const auto total = production_item_cost(state, item);
    const auto completed = total >= item.remainingCost ? total - item.remainingCost : 0;

    QString name;
    if (item.kind == ProductionKind::Research) {
        name = "Ongoing Research";
    } else if (item.kind == ProductionKind::AdvancedFactory) {
        name = "Advanced factory";
    } else if (item.kind == ProductionKind::AdvancedMine) {
        name = "Advanced mine";
    } else if (item.kind == ProductionKind::UpgradeFactory) {
        name = "Upgrade factory";
    } else if (item.kind == ProductionKind::UpgradeMine) {
        name = "Upgrade mine";
    } else if (item.kind == ProductionKind::Factory) {
        name = "Basic factory";
    } else if (item.kind == ProductionKind::Mine) {
        name = "Mine";
    } else if (item.kind == ProductionKind::ReconstructFactory) {
        name = "Factory reconstruction";
    } else if (item.kind == ProductionKind::ReconstructMine) {
        name = "Mine reconstruction";
    } else if (item.kind == ProductionKind::CleanupContamination) {
        name = "Contamination cleanup";
    } else if (item.kind == ProductionKind::ColonyDefense) {
        name = "Colony Defense";
    } else if (item.kind == ProductionKind::LocalRadar) {
        name = "Local Planetary Radar";
    } else if (item.kind == ProductionKind::PlanetaryRadar) {
        name = "Planetary Radar";
    } else if (item.kind == ProductionKind::Terraforming) {
        name = "Terraforming";
    } else if (item.kind == ProductionKind::OrbitalStation) {
        name = item.station ? QString("%1 %2").arg(item.station->refitStation ? "Refit" : "Build").arg(station_hull_spec(item.station->loadout.hull).name) : "Orbital Dock";
    } else {
        const auto designId = item.shipDesign != 0 ? item.shipDesign : kColonyShipDesignId;
        const auto* design = find_ship_design(state, designId);
        name = design ? QString::fromStdString(design->name) : "Ship design";
    }

    if (item.automation != ProductionAutomation::None)
        return QString("%1: up to %2 / year ↻").arg(name).arg(item.quantity);
    QString summary = item.kind == ProductionKind::Research
        ? name
        : QString("%1: %2/%3").arg(name).arg(completed).arg(total);
    if (planet.productionQueue.size() > 1) {
        summary += QString(" (+%1 queued)")
                       .arg(static_cast<qulonglong>(planet.productionQueue.size() - 1));
    }
    return summary;
}

QColor starColor(StarClass stellarClass)
{
    switch (stellarClass) {
    case StarClass::BlueWhite: return QColor("#9bc5ff");
    case StarClass::White: return QColor("#e7eeff");
    case StarClass::YellowWhite: return QColor("#fff0b0");
    case StarClass::Yellow: return QColor("#ffd36b");
    case StarClass::Orange: return QColor("#ff9955");
    case StarClass::Red: return QColor("#ff6b62");
    }
    return QColor("#ffd36b");
}

QString starClassName(StarClass stellarClass)
{
    switch (stellarClass) {
    case StarClass::BlueWhite: return "blue-white";
    case StarClass::White: return "white";
    case StarClass::YellowWhite: return "yellow-white";
    case StarClass::Yellow: return "yellow";
    case StarClass::Orange: return "orange";
    case StarClass::Red: return "red";
    }
    return "yellow";
}

QString stellarVariabilitySummary(const GameState& state, const StarSystem& star, PlayerId player)
{
    const auto intel = known_stellar_variability(state, player, star.id);
    if (!intel || !intel->variable) return {};
    if (!intel->characterized) return "Variable star detected — cycle not characterized";
    return QString("Variable star — %1-turn period, ±%2% luminosity, now %3%")
        .arg(intel->periodTurns)
        .arg(intel->amplitudePercent)
        .arg(qRound(stellar_luminosity(star, state.turn) * 100.0));
}

QString turnCount(std::uint32_t turns)
{
    return QString("≈%1 turn%2").arg(turns).arg(turns == 1 ? "" : "s");
}

QString fuelValue(double fuel)
{
    return QString::number(fuel, 'f', 1);
}

const Fleet* findFleet(const GameState& state, FleetId id)
{
    for (const auto& transit : state.wormholeTransits) if (transit.lastContact.id == id
        && transit.status != WormholeTransitStatus::PresumedLost
        && transit.status != WormholeTransitStatus::EmergenceConfirmed) return &transit.lastContact;
    const auto it = std::find_if(state.fleets.begin(), state.fleets.end(), [id](const Fleet& fleet) {
        return fleet.id == id;
    });
    if (it != state.fleets.end()) return &*it;
    return nullptr;
}

QPointF fleetMapPosition(const GameState& state, const Fleet& fleet)
{
    const auto visible = fleet_player_view(state, fleet);
    return {visible.position.x, visible.position.y};
}

const StarSystem* findStarAtPosition(const GameState& state, Position position)
{
    const auto it = std::find_if(state.stars.begin(), state.stars.end(), [&](const StarSystem& star) {
        return same_position(star.position, position);
    });
    return it == state.stars.end() ? nullptr : &*it;
}

bool hasPendingMove(const PlayerOrders& pending, FleetId fleetId)
{
    return std::any_of(pending.orders.begin(), pending.orders.end(), [fleetId](const Order& order) {
        if (const auto* move = std::get_if<MoveFleetOrder>(&order)) return move->fleet == fleetId;
        return false;
    });
}

QString arrivalActionSummary(const FleetArrivalAction& action)
{
    const auto cargo = [&] {
        switch (action.cargo) {
        case FleetCargoKind::OrbitalColonists: return QString("orbital colonists");
        case FleetCargoKind::Colonists: return QString("colonists");
        case FleetCargoKind::Ironium: return QString("Ironium");
        case FleetCargoKind::Boranium: return QString("Boranium");
        case FleetCargoKind::Germanium: return QString("Germanium");
        case FleetCargoKind::All: return QString("cargo");
        case FleetCargoKind::Xenocrystal: return QString("xenocrystals");
        }
        return QString("cargo");
    };
    switch (action.kind) {
    case FleetArrivalActionKind::None:
        return "none";
    case FleetArrivalActionKind::LoadMinerals:
        return QString("load minerals; keep %1 kt; minimum aboard %2 kt").arg(action.mineralReserve).arg(action.mineralMinimum);
    case FleetArrivalActionKind::LoadAllAvailable:
        return action.cargo == FleetCargoKind::Colonists
            ? QString("load all %1, leave %2")
                  .arg(cargo())
                  .arg(static_cast<qulonglong>(action.reservePopulation))
            : QString("load all available %1").arg(cargo());
    case FleetArrivalActionKind::UnloadTransportStop:
        return QString("deliver %1 up to %2 kt (0 = all); carry surplus onward").arg(cargo()).arg(action.destinationTarget);
    case FleetArrivalActionKind::UnloadTransportLine:
        if(action.transportDestinationFleet)return QString("supply installation #%1; keep surplus aboard").arg(action.transportDestinationFleet);
        if(action.destinationTarget)return QString("top up %1 to %2 kt; keep surplus aboard").arg(cargo()).arg(action.destinationTarget);
        [[fallthrough]];
    case FleetArrivalActionKind::UnloadAll:
        return QString("unload all %1").arg(cargo());
    case FleetArrivalActionKind::Refuel:
        return "refuel";
    case FleetArrivalActionKind::Colonize:
        return "colonize";
    case FleetArrivalActionKind::LayMinefields: return "lay minefields";
    case FleetArrivalActionKind::SweepMinefields: return "sweep hostile mines";
    case FleetArrivalActionKind::BombardColony: return "bombard enemy colony";
    case FleetArrivalActionKind::FieldResearch: return "field research";
    case FleetArrivalActionKind::RecoverWreckage: return "recover wreckage";
    case FleetArrivalActionKind::ScrapFleet: return "Scrap Fleet";
    case FleetArrivalActionKind::BroadcastDecoy: return "Broadcast Decoy";
    case FleetArrivalActionKind::ScanOnce: return "Scan once";
    case FleetArrivalActionKind::RecoverSample: return "recover scientific specimen";
    case FleetArrivalActionKind::DeployOutpost: return "deploy permanent outpost";
    case FleetArrivalActionKind::SupplyOutpost: return QString("transfer fuel; keep %1 mg").arg(action.reserveFuel);
    case FleetArrivalActionKind::RemoteMining:
        return "begin remote mining";
    case FleetArrivalActionKind::EnterWormhole:
        return QString("Enter WH %1 — unknown outcome").arg(action.wormholeEndpoint);
    case FleetArrivalActionKind::MergeWithFleet:
        return "merge with fleet";
    }
    return "none";
}

QString fleetMapTooltipName(const Fleet& fleet)
{
    auto text = QString::fromStdString(fleet.name);
    if (fleet.outpost != OutpostKind::None)
        text += QString(" — %1; received fuel %2 mg, observed %3")
            .arg(QString::fromStdString(outpost_kind_name(fleet.outpost)))
            .arg(fleet.fuel, 0, 'f', 1).arg(qulonglong(fleet.telemetry.observedTurn));
    return text;
}

QString ownFleetMapTooltip(const GameState& state, const Fleet& fleet)
{
    auto text = fleetMapTooltipName(fleet);
    if (fleet.outpost != OutpostKind::None)
        text += "\nPermanently anchored; 1 mg/year upkeep. Stock is last received telemetry.";
    text += QString("\nWarp %1 (%2 ly/turn)\nFuel %3 / %4 — gross mass %5")
        .arg(fleet.outpost == OutpostKind::None ? fleet.warp : 0)
        .arg(fleet.outpost == OutpostKind::None ? warp_distance(fleet.warp) : 0, 0, 'f', 0)
        .arg(fuelValue(fleet.fuel)).arg(fuelValue(fleet_fuel_capacity(state, fleet)))
        .arg(fleet_gross_mass(state, fleet), 0, 'f', 1);
    if (fleet.destination) text += QString("\nIn transit — %1 remaining").arg(turnCount(fleet_eta(fleet)));
    if (fleet.arrivalAction) text += QString("\nArrival action: %1").arg(arrivalActionSummary(*fleet.arrivalAction));
    if (const auto range = fleet_sensor_range(state, fleet); range > 0.0)
        text += QString("\nSensor range %1").arg(range, 0, 'f', 0);
    return text;
}

bool panelOnlyOrder(const Order& order)
{
    // These orders leave immediate fleet manifests and map geometry alone.
    // The corresponding panels still need their normal planning refresh.
    return std::holds_alternative<QueueProductionOrder>(order)
        || std::holds_alternative<QueueProductionBatchOrder>(order)
        || std::holds_alternative<QueueShipDesignOrder>(order)
        || std::holds_alternative<QueueStationOrder>(order)
        || std::holds_alternative<ReorderProductionQueueOrder>(order)
        || std::holds_alternative<CancelProductionOrder>(order)
        || std::holds_alternative<SetProductionTemplateOrder>(order)
        || std::holds_alternative<ApplyProductionTemplateOrder>(order)
        || std::holds_alternative<SetColonyResearchOrder>(order)
        || std::holds_alternative<SetResearchPlanOrder>(order)
        || std::holds_alternative<SetResearchAllocationOrder>(order)
        || std::holds_alternative<SetFleetBattlePlanOrder>(order);
}

QColor fleetColor(FleetRole role, int alpha = 255)
{
    return role == FleetRole::Scout
        ? QColor(101, 166, 255, alpha)
        : QColor(195, 123, 234, alpha);
}

QGraphicsItem* addTravelLabel(
    QGraphicsScene* scene, QPointF from, QPointF to, const QString& text, const QColor& color)
{
    auto* label = scene->addSimpleText(text);
    QFont font;
    font.setPixelSize(10);
    label->setFont(font);
    label->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    label->setAcceptedMouseButtons(Qt::NoButton);
    label->setPos((from.x() + to.x()) / 2.0, (from.y() + to.y()) / 2.0);
    label->setBrush(color);
    label->setZValue(-8.0);
    return label;
}

// Winding fill draws the union in a single paint operation, including duplicate
// discs, without boolean geometry or opacity accumulating at intersections.
struct SensorCoverage {
    QPainterPath path;
    SensorCoverage() { path.setFillRule(Qt::WindingFill); }
    void add(Position center, double range) {
        if (range > 0.0) path.addEllipse(QPointF(center.x, center.y), range, range);
    }
    void draw(QGraphicsScene* scene, const QColor& fill, const char* kind,
        const QString& label, double z = -60.0) const {
        if (path.isEmpty()) return;
        auto* item = scene->addPath(path, QPen(Qt::NoPen), QBrush(fill));
        item->setZValue(z);
        item->setAcceptedMouseButtons(Qt::NoButton);
        item->setData(0, kind);
        item->setToolTip(label);
    }
};

void addBackgroundStars(QGraphicsScene* scene, std::uint64_t galaxySeed)
{
    const auto rect = scene->sceneRect();
    std::uint32_t seed = static_cast<std::uint32_t>(galaxySeed ^ (galaxySeed >> 32U) ^ 0x51A7C0DEu);
    const auto next = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return seed;
    };

    const int backgroundCount = static_cast<int>(std::clamp(rect.width() * rect.height() / 4200.0, 100.0, 260.0));
    for (int i = 0; i < backgroundCount; ++i) {
        const double xUnit = static_cast<double>(next() % 10000u) / 10000.0;
        const double yUnit = static_cast<double>(next() % 10000u) / 10000.0;
        const double size = 0.45 + static_cast<double>(next() % 110u) / 100.0;
        const int alpha = 28 + static_cast<int>(next() % 58u);

        QColor color(185, 205, 235, alpha);
        if ((i % 13) == 0) color = QColor(255, 220, 170, alpha);
        else if ((i % 9) == 0) color = QColor(170, 195, 255, alpha);

        auto* dot = scene->addEllipse(
            rect.left() + xUnit * rect.width(),
            rect.top() + yUnit * rect.height(),
            size,
            size,
            Qt::NoPen,
            QBrush(color));
        dot->setZValue(-100.0);
    }
}

QString componentSummary(const ShipDesign* design)
{
    if (!design || design->components.empty()) return "none";

    QStringList names;
    for (const auto component : design->components) {
        names.push_back(QString::fromStdString(component_spec(component).name));
    }
    return names.join(", ");
}

} // namespace

MainWindow::~MainWindow()
{
    shuttingDown_ = true;
    // Qt destroys child widgets after C++ members. Scene teardown must not
    // refresh panels that read the already destroyed planning/game state.
    if (scene_) scene_->blockSignals(true);
}

MainWindow::MainWindow(QWidget* parent)
    : MainWindow(std::make_shared<GameSession>(), parent)
{}

MainWindow::MainWindow(GameSessionPtr session, QWidget* parent)
    : QMainWindow(parent)
    , session_(session ? std::move(session) : std::make_shared<GameSession>())
    , galaxyConfig_(session_->data_.galaxyConfig)
    , state_(session_->data_.state)
    , planningRevision_(session_->data_.planningRevision)
    , movementPreviewRevision_(session_->data_.movementPreviewRevision)
    , movementPreviewPlayer_(session_->data_.movementPreviewPlayer)
    , movementPreview_(session_->data_.movementPreview)
    , movementPreviewBuildCount_(session_->data_.movementPreviewBuildCount)
    , receivedPlayerState_(session_->data_.receivedPlayerState)
    , receivedPlayerRevision_(session_->data_.receivedPlayerRevision)
    , receivedPlayerId_(session_->data_.receivedPlayerId)
    , fleetPlanningRevision_(session_->data_.fleetPlanningRevision)
    , fleetPlanningState_(session_->data_.fleetPlanningState)
    , pendingOrders_(session_->data_.pendingOrders)
    , sessionMode_(session_->data_.sessionMode)
    , empireSetups_(session_->data_.empireSetups)
    , playerTokens_(session_->data_.playerTokens)
    , inbox_(session_->data_.inbox)
    , campaignMessages_(session_->data_.campaignMessages)
    , campaignId_(session_->data_.campaignId)
    , turnToken_(session_->data_.turnToken)
    , selection_(session_->data_.selection)
    , currentDistanceSelectionKind_(session_->data_.currentDistanceSelectionKind)
    , currentDistanceSelectionId_(session_->data_.currentDistanceSelectionId)
    , previousDistanceSelectionKind_(session_->data_.previousDistanceSelectionKind)
    , previousDistanceSelectionId_(session_->data_.previousDistanceSelectionId)
    , pendingDescriptions_(session_->data_.pendingDescriptions)
    , currentSavePath_(session_->data_.currentSavePath)
    , turnMessages_(session_->data_.turnMessages)
    , readTurnMessageIds_(session_->data_.readTurnMessageIds)
{
    setWindowTitle("Suns!");
    setWindowIcon(applicationIcon());
    resize(1300, 840);

    auto* central = new QWidget(this);
    auto* layout = new QHBoxLayout(central);

    scene_ = new QGraphicsScene(this);
    scene_->setSceneRect(
        -galaxyConfig_.width / 2.0 - 55.0,
        -galaxyConfig_.height / 2.0 - 55.0,
        galaxyConfig_.width + 110.0,
        galaxyConfig_.height + 110.0);
    scene_->setBackgroundBrush(QColor("#070b12"));

    view_ = new QGraphicsView(scene_, central);
    view_->setRenderHint(QPainter::Antialiasing);
    view_->setBackgroundBrush(QColor("#070b12"));
    view_->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    layout->addWidget(view_, 1);

    auto* sidePanel = new QWidget(central);
    sidePanel->setFixedWidth(425);
    auto* sideLayout = new QVBoxLayout(sidePanel);

    sideLayout->addWidget(new QLabel("<h2>Suns!</h2>", sidePanel));

    auto* help = new QLabel(
        "Select a fleet, choose a Warp, then select a star. Design ships from hulls and fitted components, "
        "load colonists at friendly colonies, manage fuel, or attach a dynamic Load All action to a course.",
        sidePanel);
    help->setWordWrap(true);
    sideLayout->addWidget(help);

    galaxyLabel_ = new QLabel(sidePanel);
    galaxyLabel_->setWordWrap(true);
    sideLayout->addWidget(galaxyLabel_);

    seedEdit_ = new QLineEdit(QString::number(state_.galaxySeed), sidePanel);
    seedEdit_->setPlaceholderText("Unsigned 64-bit seed");
    starCountSpin_ = new QSpinBox(sidePanel);
    starCountSpin_->setRange(2, static_cast<int>(kMaximumGalaxySystems));
    starCountSpin_->setValue(static_cast<int>(state_.stars.size()));
    newGalaxyButton_ = new QPushButton("Generate / Restart Galaxy", sidePanel);
    sensorRangesCheck_ = new QCheckBox("Show sensor ranges", sidePanel);
    sensorRangesCheck_->setChecked(showSensorRanges_);

    auto* galaxyForm = new QFormLayout;
    galaxyForm->addRow("Seed", seedEdit_);
    galaxyForm->addRow("Star systems", starCountSpin_);
    sideLayout->addLayout(galaxyForm);
    sideLayout->addWidget(newGalaxyButton_);
    sideLayout->addWidget(sensorRangesCheck_);

    empireLabel_ = new QLabel(sidePanel);
    empireLabel_->setWordWrap(true);
    sideLayout->addWidget(empireLabel_);

    selectionLabel_ = new QLabel(sidePanel);
    selectionLabel_->setWordWrap(true);
    sideLayout->addWidget(selectionLabel_);

    fleetLabel_ = new QLabel(sidePanel);
    fleetLabel_->setWordWrap(true);
    sideLayout->addWidget(fleetLabel_);

    warpSpin_ = new QSpinBox(sidePanel);
    warpSpin_->setRange(1, kMaxWarp);
    warpSpin_->setValue(kScoutCruiseWarp);
    colonistLoadSpin_ = new QSpinBox(sidePanel);
    colonistLoadSpin_->setRange(0, 0);
    arrivalReserveSpin_ = new QSpinBox(sidePanel);
    arrivalReserveSpin_->setRange(1, 1000000000);
    arrivalReserveSpin_->setValue(100000);
    arrivalReserveSpin_->setGroupSeparatorShown(true);
    auto* fleetForm = new QFormLayout;
    fleetForm->addRow("Course Warp", warpSpin_);
    fleetForm->addRow("Target colonists", colonistLoadSpin_);
    fleetForm->addRow("Leave on Load All", arrivalReserveSpin_);
    sideLayout->addLayout(fleetForm);

    fleetMoveButton_ = new QPushButton("Plot selected fleet course here", sidePanel);
    fleetLoadAllButton_ = new QPushButton("Plot course + Load All on arrival", sidePanel);
    loadColonistsButton_ = new QPushButton("Set colonists aboard", sidePanel);
    sideLayout->addWidget(fleetMoveButton_);
    sideLayout->addWidget(fleetLoadAllButton_);
    sideLayout->addWidget(loadColonistsButton_);

    shipDesignCombo_ = new QComboBox(sidePanel);
    designShipButton_ = new QPushButton("Design Ship…", sidePanel);
    designShipButton_->setObjectName("openShipDesignerButton");
    buildShipButton_ = new QPushButton("Queue selected ship design", sidePanel);
    buildFactoryButton_ = new QPushButton(QString("Queue Factory (%1)").arg(kFactoryCost), sidePanel);
    buildFactoryButton_->setToolTip(
        "Minerals charged on completion: I 2 / B 1 / G 2 kt");
    buildOrbitalDockButton_ = new QPushButton(
        QString("Queue Orbital Dock (%1)").arg(kOrbitalDockCost), sidePanel);
    colonizeButton_ = new QPushButton("Colonize selected world with selected ship", sidePanel);

    auto* productionForm = new QFormLayout;
    productionForm->addRow("Ship design", shipDesignCombo_);
    sideLayout->addLayout(productionForm);
    sideLayout->addWidget(designShipButton_);
    sideLayout->addWidget(buildShipButton_);
    sideLayout->addWidget(buildFactoryButton_);
    sideLayout->addWidget(buildOrbitalDockButton_);
    sideLayout->addWidget(colonizeButton_);

    ordersLabel_ = new QLabel(sidePanel);
    ordersLabel_->setWordWrap(true);
    sideLayout->addWidget(ordersLabel_);

    endTurnButton_ = new QPushButton("End Turn", sidePanel);
    sideLayout->addWidget(endTurnButton_);
    sideLayout->addStretch(1);

    layout->addWidget(sidePanel);
    setCentralWidget(central);

    refreshShipDesignChoices();

    connect(scene_, &QGraphicsScene::selectionChanged, this, [this] {
        const auto selected = scene_->selectedItems();
        if (selected.isEmpty()) return;

        auto* item = selected.front();
        const auto kind = item->data(1).toInt();
        if (!selectWorkspaceObject(kind, item->data(0).toUInt())) return;
        rebuildScene(false);
    });

    connect(sensorRangesCheck_, &QCheckBox::toggled, this, [this](bool checked) {
        showSensorRanges_ = checked;
        rebuildScene(false);
    });
    connect(warpSpin_, &QSpinBox::valueChanged, this, [this](int) { updateControls(false); });
    connect(colonistLoadSpin_, &QSpinBox::valueChanged, this, [this](int) {
        // Dockside cargo changes are planning-time actions: the disposable
        // movement preview makes them effective immediately in this year's UI
        // and the same order is resolved before movement when End Turn is used.
        queueColonists();
    });
    connect(arrivalReserveSpin_, &QSpinBox::valueChanged, this, [this](int) { updateControls(false); });
    connect(shipDesignCombo_, &QComboBox::currentIndexChanged, this, [this](int) { updateControls(false); });
    connect(newGalaxyButton_, &QPushButton::clicked, this, [this] { newGalaxy(); });
    connect(fleetMoveButton_, &QPushButton::clicked, this, [this] { queueFleetMove(); });
    connect(fleetLoadAllButton_, &QPushButton::clicked, this, [this] { queueFleetLoadAll(); });
    connect(designShipButton_, &QPushButton::clicked, this, [this] { openShipDesigner(); });
    connect(buildShipButton_, &QPushButton::clicked, this, [this] { queueShipDesign(); });
    connect(buildFactoryButton_, &QPushButton::clicked, this, [this] { queueProduction(ProductionKind::Factory); });
    connect(buildOrbitalDockButton_, &QPushButton::clicked, this, [this] {
        openStationDesigner();
    });
    connect(loadColonistsButton_, &QPushButton::clicked, this, [this] { queueColonists(); });
    connect(colonizeButton_, &QPushButton::clicked, this, [this] { queueColonize(); });
    connect(endTurnButton_, &QPushButton::clicked, this, [this] { endTurn(); });

    connect(session_.get(), &GameSession::changed, this, [this](GameSession::Change change, QObject* origin) {
        if (origin != this && !shuttingDown_) scheduleSessionRefresh(change);
    });
    connect(this, &MainWindow::routeProgramContextChanged, this, [this] { session_->publishSelection(this); });
    connect(this, &MainWindow::controlsChanged, this, [this] { session_->publishMetadata(this); });
#ifdef SUNS_NETWORK_PLAY
    setupNetworkControls();
#endif
    rebuildScene(false);
    view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);
    statusBar()->showMessage(QString("Turn %1 — choose a fleet, Warp and destination").arg(qulonglong(state_.turn)));
}

const StarSystem* MainWindow::selectedStar() const
{
    if (!selection_.star) return nullptr;
    return find_star(state_, *selection_.star);
}

const Planet* MainWindow::selectedPlanet() const
{
    const auto* star = selectedStar();
    return star ? find_planet_at_star(receivedPlayerState(), star->id) : nullptr;
}

const Fleet* MainWindow::selectedFleet() const
{
    if (!selection_.fleet) return nullptr;
    const auto* fleet = findFleet(fleetPlanningState(), *selection_.fleet);
    if (fleet && fleet->owner == pendingOrders_.player) return fleet;
    return nullptr;
}

const Fleet* MainWindow::selectedColonyShipAtSelectedStar() const
{
    const auto* star = selectedStar();
    const auto* fleet = selectedFleet();
    if (!star || !fleet) return nullptr;
    return fleet_can_colonize(state_, *fleet) && same_position(fleet->position, star->position) ? fleet : nullptr;
}

std::optional<Fleet> MainWindow::selectedFleetPlanningView() const
{
    const auto* fleet = selectedFleet();
    if (!fleet) return std::nullopt;
    return *fleet;
}

const GameState& MainWindow::fleetPlanningState() const { return session_->plannedState(); }
const GameState& MainWindow::receivedPlayerState() const { return session_->receivedState(); }

const GameState& MainWindow::movementPlanningPreview() const
{
    // This is the current accepted order boundary, not a simulated future year.
    // Cargo, reorganization and explicit refuelling use the same cheap core
    // projection as the editor. Annual generation, services and movement happen
    // only when the turn is resolved.
    if (!movementPreview_ || movementPreviewRevision_ != planningRevision_
        || movementPreviewPlayer_ != pendingOrders_.player || movementPreview_->turn != state_.turn) {
        ++movementPreviewBuildCount_;
        movementPreview_ = fleetPlanningState();
        project_interstellar_medium(*movementPreview_, pendingOrders_.player);
        movementPreviewRevision_ = planningRevision_;
        movementPreviewPlayer_ = pendingOrders_.player;
    }
    return *movementPreview_;
}

const Planet* MainWindow::selectedFriendlyColonyForFleet() const
{
    const auto* star = selectedFleetCargoStar();
    const auto* planet = star ? find_planet_at_star(receivedPlayerState(), star->id) : nullptr;
    const auto* fleet = selectedFleet();
    if (!star || !planet || !fleet || planet->owner != fleet->owner) return nullptr;
    return same_position(fleet->position, star->position) ? planet : nullptr;
}

void MainWindow::refreshShipDesignChoices()
{
    if (!shipDesignCombo_) return;

    const auto previous = shipDesignCombo_->currentData(Qt::UserRole + 1).toString();
    const QSignalBlocker blocker(shipDesignCombo_);
    shipDesignCombo_->clear();

    int restoreIndex = -1;
    const auto planning = planned_ship_design_state(receivedPlayerState(), pendingOrders_);
    for (const auto& design : planning.shipDesigns) {
        if (design.retired || design.owner != pendingOrders_.player) continue;
        const auto index = shipDesignCombo_->count();
        const auto hull = hull_spec(design.hull);
        const auto text = QString("%1 — %2, cost %3, W%4, fuel %5, cargo %6")
                              .arg(QString::fromStdString(design.name))
                              .arg(QString::fromStdString(hull.name))
                              .arg(ship_design_cost(design))
                              .arg(ship_design_max_warp(design))
                              .arg(ship_design_fuel_capacity(design), 0, 'f', 0)
                              .arg(ship_design_cargo_capacity(design), 0, 'f', 0);
        shipDesignCombo_->addItem(text, static_cast<unsigned int>(design.id));
        shipDesignCombo_->setItemData(index, QString::fromStdString(design.name), Qt::UserRole + 1);
        const auto minerals = ship_design_mineral_cost(design);
        shipDesignCombo_->setItemData(index, QString("Minerals: I %1 / B %2 / G %3 kt; charged on completion")
            .arg(minerals.ironium).arg(minerals.boranium).arg(minerals.germanium), Qt::ToolTipRole);
        if (QString::fromStdString(design.name) == previous) restoreIndex = index;
    }

    if (restoreIndex >= 0) shipDesignCombo_->setCurrentIndex(restoreIndex);
    else if (shipDesignCombo_->count() > 0) shipDesignCombo_->setCurrentIndex(0);
}

void MainWindow::drawFleetCourses(const GameState& playerView, const std::vector<Fleet>& displayFleets)
{
    for (auto* item : fleetCourseItems_) delete item;
    fleetCourseItems_.clear();

    for (const auto& fleet : displayFleets) {
        const auto visibleFleet = fleet_player_view(state_, fleet);
        if (!visibleFleet.destination || hasPendingMove(pendingOrders_, fleet.id)) continue;
        auto routeDestination = *visibleFleet.destination;
        const auto routeStart = fleetMapPosition(state_, fleet);
        QPointF routeEnd(routeDestination.x, routeDestination.y);
        if (visibleFleet.targetFleet != 0) {
            if (const auto* target = findFleet(playerView, visibleFleet.targetFleet)) {
                routeDestination = fleet_player_view(state_, *target).position;
                routeEnd = fleetMapPosition(state_, *target);
            }
        }
        const auto routeColor = fleetColor(fleet.role, 105);
        QPen routePen(routeColor);
        routePen.setWidthF(0.8);
        routePen.setCosmetic(true);
        routePen.setStyle(selection_.fleet == fleet.id ? Qt::SolidLine : Qt::DotLine);
        auto* route = scene_->addLine(
            routeStart.x(), routeStart.y(), routeEnd.x(), routeEnd.y(), routePen);
        fleetCourseItems_.push_back(route);
        route->setZValue(-20.0);
        QString routeText = visibleFleet.targetFleet != 0
            ? QString("W%1 • intercept ETA %2").arg(visibleFleet.warp).arg(turnCount(fleet_eta(visibleFleet)))
            : QString("W%1 • ETA %2").arg(visibleFleet.warp).arg(turnCount(fleet_eta(visibleFleet)));
        if (visibleFleet.arrivalAction) routeText += QString(" • %1").arg(arrivalActionSummary(*visibleFleet.arrivalAction));
        if (visibleFleet.targetFleet != 0) routeText += QString(" • pursuing Fleet %1").arg(visibleFleet.targetFleet);
        route->setToolTip(routeText);
        const auto routeLabel = visibleFleet.targetFleet != 0
            ? QString("W%1 • intercept %2").arg(visibleFleet.warp).arg(turnCount(fleet_eta(visibleFleet)))
            : QString("W%1 • %2").arg(visibleFleet.warp).arg(turnCount(fleet_eta(visibleFleet)));
        if (selection_.fleet && *selection_.fleet == fleet.id)
            fleetCourseItems_.push_back(addTravelLabel(scene_, routeStart, routeEnd, routeLabel, fleetColor(fleet.role, 155)));
    }

    std::set<FleetId> drawnPending;
    for (auto it = pendingOrders_.orders.rbegin(); it != pendingOrders_.orders.rend(); ++it) {
        const auto* move = std::get_if<MoveFleetOrder>(&*it);
        if (!move || !drawnPending.insert(move->fleet).second) continue;
        const auto* fleet = findFleet(playerView, move->fleet);
        if (!fleet || move->clearRoute) continue;
        const auto visibleFleet = fleet_player_view(state_, *fleet);
        if (!move->targetFleet && same_position(visibleFleet.position, move->destination)
            && move->arrivalAction.kind == FleetArrivalActionKind::None && move->queuedWaypoints.empty()) continue;
        auto routeDestination = move->destination;
        const auto routeStart = fleetMapPosition(state_, *fleet);
        QPointF routeEnd(routeDestination.x, routeDestination.y);
        if (move->targetFleet != 0) {
            if (const auto* target = findFleet(playerView, move->targetFleet)) {
                routeDestination = fleet_player_view(state_, *target).position;
                routeEnd = fleetMapPosition(state_, *target);
            }
        }
        const auto routeColor = fleetColor(fleet->role, 190);
        QPen routePen(routeColor);
        routePen.setWidthF(1.0);
        routePen.setCosmetic(true);
        routePen.setStyle(selection_.fleet == fleet->id ? Qt::SolidLine : Qt::DashLine);
        auto* route = scene_->addLine(
            routeStart.x(), routeStart.y(), routeEnd.x(), routeEnd.y(), routePen);
        fleetCourseItems_.push_back(route);
        route->setZValue(-18.0);
        const auto routeWarp = move->warp == 0 ? visibleFleet.warp : move->warp;
        const auto eta = travel_turns(visibleFleet.position, routeDestination, warp_distance(routeWarp));
        QString routeText = move->targetFleet != 0
            ? QString("course W%1 • intercept ETA %2").arg(routeWarp).arg(turnCount(eta))
            : QString("course W%1 • %2").arg(routeWarp).arg(turnCount(eta));
        if (move->targetFleet != 0) routeText += QString(" • pursuing Fleet %1").arg(move->targetFleet);
        if (move->arrivalAction.kind != FleetArrivalActionKind::None) {
            routeText += QString(" • %1").arg(arrivalActionSummary(move->arrivalAction));
        }
        route->setToolTip(routeText);
        const auto routeLabel = move->targetFleet != 0
            ? QString("W%1 • intercept %2").arg(routeWarp).arg(turnCount(eta))
            : QString("W%1 • %2").arg(routeWarp).arg(turnCount(eta));
        if (selection_.fleet && *selection_.fleet == fleet->id)
            fleetCourseItems_.push_back(addTravelLabel(scene_, routeStart, routeEnd, routeLabel, fleetColor(fleet->role, 210)));
    }
}

void MainWindow::rebuildScene(bool planningStateChanged)
{
    if (planningStateChanged) ++planningRevision_;
    const auto selectionToRestore = selection_.star;

    const auto& playerView = fleetPlanningState();
    if (!selection_.fleet || !findFleet(playerView, *selection_.fleet)) {
        const auto fallback = std::find_if(playerView.fleets.begin(), playerView.fleets.end(), [this](const Fleet& fleet) {
            return fleet.owner == pendingOrders_.player;
        });
        selection_.fleet = fallback == playerView.fleets.end()
            ? std::optional<FleetId>{}
            : std::optional<FleetId>{fallback->id};
        warpControlFleetId_.reset();
        logisticsControlFleetId_.reset();
    }

    const QSignalBlocker blocker(scene_);
    fleetCourseItems_.clear(); // The scene owns the items until clear().
    scene_->clear();
    selection_.star = selectionToRestore;
    addBackgroundStars(scene_, state_.galaxySeed);

    if(!property("hideTransportLines").toBool())for(const auto& line:playerView.players.front().transportLines) {
        QPen pen(line.spec.active?QColor(70,190,190,120):QColor(130,130,130,90));
        pen.setStyle(Qt::DashLine);pen.setWidthF(1.3);pen.setCosmetic(true);
        auto* edge=scene_->addLine(line.sourcePosition.x,line.sourcePosition.y,line.destinationPosition.x,line.destinationPosition.y,pen);
        edge->setZValue(-25);edge->setData(0,"transportLine");
        const auto tooltip=QString("Transport line #%1: %2 • HQ definition, not a travel restriction").arg(line.spec.id).arg(QString::fromStdString(line.spec.name));
        edge->setToolTip(tooltip);
        if(!line.deliveryPositions.empty()) {
            auto previous=line.destinationPosition;auto positions=line.deliveryPositions;positions.push_back(line.sourcePosition);
            for(auto position:positions) {
                auto* segment=scene_->addLine(previous.x,previous.y,position.x,position.y,pen);
                segment->setZValue(-25);segment->setData(0,"transportLine");segment->setToolTip(tooltip);previous=position;
            }
        }
    }
    auto displayFleets=playerView.fleets;
    const auto& contactKnowledge=playerView.players.front().enemyContacts;
    const auto& sensorKnowledge=playerView.players.front().sensorStatus;
    std::sort(displayFleets.begin(), displayFleets.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    if (showSensorRanges_) {
        const auto* extraRanges = findChild<QAction*>("showPassiveEmissionRangesAction");
        const bool showExtraRanges = extraRanges && extraRanges->isChecked();
        SensorCoverage ordinary, penetrating, passive, emissions;
        for (const auto& planet : playerView.planets) {
            if (planet.owner != pendingOrders_.player
                || planet.radar == PlanetaryRadarLevel::None) continue;
            if (const auto* sourceStar = find_star(playerView, planet.star)) {
                const auto status = std::find_if(sensorKnowledge.begin(), sensorKnowledge.end(),
                    [&](const auto& s) { return s.colony == planet.id; });
                const auto nominal = planetary_radar_range(planet.radar);
                const auto factor = status == sensorKnowledge.end() ? 1.0
                    : 1.0 - status->interferencePercent / 100.0;
                ordinary.add(sourceStar->position, nominal * factor);
            }
        }
        for (const auto& fleet : displayFleets) {
            if (fleet.owner != pendingOrders_.player) continue;
            const auto visibleFleet = fleet_player_view(playerView, fleet);
            const auto status = std::find_if(sensorKnowledge.begin(), sensorKnowledge.end(),
                [&](const auto& s) { return s.fleet == fleet.id; });
            const auto factor = status == sensorKnowledge.end() ? 1.0
                : 1.0 - status->interferencePercent / 100.0;
            if (fleet_active_sensors(visibleFleet, playerView.turn)) {
                const auto penetratingRange = fleet_penetrating_sensor_range(playerView, visibleFleet);
                const auto detectionRange = std::max(fleet_ordinary_sensor_range(playerView, visibleFleet), penetratingRange);
                ordinary.add(visibleFleet.position, detectionRange * factor);
                penetrating.add(visibleFleet.position, penetratingRange * factor);
            }
            if (showExtraRanges && status != sensorKnowledge.end()) {
                passive.add(visibleFleet.position, status->passiveRange);
                emissions.add(visibleFleet.position, status->emissionRange);
            }
        }
        ordinary.draw(scene_, QColor(90, 165, 255, 16), "scannerCoverage",
            "Ordinary scanner coverage — ship scanners and planetary radar");
        penetrating.draw(scene_, QColor(90, 165, 255, 24), "penetratingScannerCoverage",
            "Penetrating scanner coverage — planetary survey", -59.0);
        passive.draw(scene_, QColor(185, 160, 90, 4), "passiveHullRange",
            "Passive hull detection baseline (motion and cloak affect detection)", -62.0);
        emissions.draw(scene_, QColor(175, 135, 210, 2), "emissionReceptionRange",
            "Reception of other ships' emissions", -61.0);
    }

    drawFleetCourses(playerView, displayFleets);

    // A received position can involve projecting stale telemetry. Do that once
    // per fleet, rather than copying each fleet again for every system's ring.
    std::vector<Position> fleetPositions;
    fleetPositions.reserve(displayFleets.size());
    for (const auto& fleet : displayFleets)
        fleetPositions.push_back(fleet_player_view(state_, fleet).position);

    for (const auto& star : state_.stars) {
        const bool surveyed = is_surveyed(state_, pendingOrders_.player, star.id);
        const auto* planet = find_planet_at_star(playerView, star.id);
        const bool colony = planet && planet->owner == pendingOrders_.player;

        auto* marker = new StarItem(star.id, starColor(star.stellarClass), surveyed, colony);
        marker->setData(1, kMapItemStar);
        marker->setPos(star.position.x, star.position.y);
        marker->setZValue(0.0);
        scene_->addItem(marker);
        if (selectionToRestore && *selectionToRestore == star.id) marker->setSelected(true);

        QString tooltip = QString("%1\n%2 star")
                              .arg(QString::fromStdString(star.name))
                              .arg(starClassName(star.stellarClass));
        QString mapLabel = QString::fromStdString(star.name);
        const auto variability = stellarVariabilitySummary(state_, star, pendingOrders_.player);
        if (!variability.isEmpty()) {
            tooltip += QString("\n%1").arg(variability);
        }
        if (!surveyed) {
            tooltip += "\nPlanetary parameters unknown — requires orbit or a penetrating scanner";
        } else if (planet) {
            const auto knownHabitability = known_planet_habitability(playerView, pendingOrders_.player, planet->id).value_or(0);
            const auto estimated = survey_level(state_, pendingOrders_.player, star.id) == SurveyLevel::BasicScan;
            tooltip += QString("\n%1 — habitability %2%3% — %4 capacity %5")
                           .arg(QString::fromStdString(planet->name))
                           .arg(estimated ? "~" : "")
                           .arg(knownHabitability)
                           .arg(estimated ? "estimated" : "potential")
                           .arg(static_cast<qulonglong>(std::clamp(knownHabitability, 5, 100))
                               * kPopulationPerHabitability);
            if (colony) {
                tooltip += QString("\nOutput %1 / turn — %2\nColony sensor range %3")
                               .arg(net_colony_output(playerView,*planet))
                               .arg(productionSummary(playerView, *planet))
                               .arg(planetary_radar_range(planet->radar), 0, 'f', 0);
            }
        }
        marker->setToolTip(tooltip);

        QVariantList orbitFleets;
        QStringList fleetNames;
        bool ownOrbit = false;
        bool otherOrbit = false;
        bool selectedOrbit = false;
        for (std::size_t i = 0; i < displayFleets.size(); ++i) {
            if (!same_position(fleetPositions[i], star.position)) continue;
            const auto& fleet = displayFleets[i];
            orbitFleets.push_back(static_cast<unsigned int>(fleet.id));
            fleetNames.push_back(QString::fromStdString(fleet.name));
            ownOrbit |= fleet.owner == pendingOrders_.player;
            otherOrbit |= fleet.owner != pendingOrders_.player;
            selectedOrbit |= selection_.fleet && *selection_.fleet == fleet.id;
        }
        if (!orbitFleets.isEmpty()) {
            const auto color = ownOrbit && otherOrbit ? QColor("#c58bf0")
                : ownOrbit ? QColor("#e4edf5") : QColor("#e77c7c");
            auto* orbit = new OrbitRingItem(star.id, color, selectedOrbit, marker);
            orbit->setData(2, orbitFleets);
            orbit->setToolTip(QString("%1: %2 fleet(s) in orbit\n%3\nLeft-click ring: select fleet\nRight-click: route to system")
                .arg(QString::fromStdString(star.name)).arg(orbitFleets.size()).arg(fleetNames.join("\n")));
        }
        auto* label = new QGraphicsSimpleTextItem(marker);
        QFont font;
        font.setPixelSize(11);
        label->setFont(font);
        label->setText(QFontMetricsF(font).elidedText(mapLabel, Qt::ElideRight, 150));
        label->setBrush(colony ? QColor("#8fdaa9") : surveyed ? QColor("#d1d9e6") : QColor("#727c8c"));
        label->setAcceptedMouseButtons(Qt::NoButton);
        label->setData(0, static_cast<unsigned int>(star.id));
        label->setData(1, kMapLabelStar);
        label->setData(2, colony ? 2 : surveyed ? 1 : 0);
        label->setToolTip(tooltip);
        label->setZValue(5.0);
    }

    // An orbital group is already represented by its star's ring. Deep-space
    // fleets stay at their actual reported coordinates, sharing a marker when
    // co-located rather than moving their display positions down the map.
    std::vector<std::vector<Fleet>> groups;
    for (const auto& fleet : displayFleets) {
        const auto visible = fleet_player_view(state_, fleet);
        if (findStarAtPosition(state_, visible.position)) continue;
        if (visible.outpost != OutpostKind::None)
            if (const auto* overlay=findChild<QAction*>("outpostsOverlay"); overlay && !overlay->isChecked()) continue;
        const auto group = std::find_if(groups.begin(), groups.end(), [&](const auto& candidates) {
            return same_position(candidates.front().position, visible.position);
        });
        if (group == groups.end()) groups.push_back({visible});
        else group->push_back(visible);
    }
    for (const auto& group : groups) {
        const auto& fleet = group.front();
        QVariantList fleetIds;
        QStringList fleetNames;
        bool own = false;
        bool other = false;
        bool selected = false;
        for (const auto& contact : group) {
            fleetIds.push_back(static_cast<unsigned int>(contact.id));
            fleetNames.push_back(fleetMapTooltipName(contact));
            own |= contact.owner == pendingOrders_.player;
            other |= contact.owner != pendingOrders_.player;
            selected |= selection_.fleet && *selection_.fleet == contact.id;
        }
        const bool staleOther=other && std::all_of(group.begin(),group.end(),[&](const auto& f){
            const auto c=std::find_if(contactKnowledge.begin(),contactKnowledge.end(),[&](const auto& c){return c.fleet==f.id;});
            return c!=contactKnowledge.end() && c->lastSeenTurn<state_.turn;
        });
        const auto color = own && other ? QColor("#c58bf0") : other ? QColor(staleOther?"#8b9eae":"#dd7777") : QColor("#65a6ff");
        const auto label = group.size() == 1 ? QString::fromStdString(fleet.name)
            : QString("%1 fleets").arg(group.size());
        auto* marker = new FleetMarkerItem(fleet.id, color, selected, label, [this] { queueMapLabelRefresh(); });
        marker->setPos(fleet.position.x, fleet.position.y);
        marker->setData(2, fleetIds);
        marker->setData(9,std::any_of(group.begin(),group.end(),[](const auto& f){return f.outpost!=OutpostKind::None;}));
        QString tooltip = fleetNames.join("\n");
        if (group.size() == 1 && own) tooltip = ownFleetMapTooltip(state_, fleet);
        if(group.size()==1 && other) {
            const auto evidence=std::find_if(contactKnowledge.begin(),contactKnowledge.end(),[&](const auto& c){return c.fleet==fleet.id;});
            if(evidence!=contactKnowledge.end()) {
                const auto& c=*evidence;
                tooltip+=QString("\n%1 • Empire %2 • last seen %3 (age %4)\nReported position: %5, %6 ±%7 ly\nMass estimate: %8–%9 kt%10")
                    .arg(contact_quality_name(c.quality)).arg(c.owner).arg(qulonglong(c.lastSeenTurn)).arg(qulonglong(state_.turn-c.lastSeenTurn))
                    .arg(c.position.x,0,'f',1).arg(c.position.y,0,'f',1).arg(c.uncertainty).arg(c.massMinimum,0,'f',0).arg(c.massMaximum,0,'f',0)
                    .arg(c.jammed?"\nObservation degraded by interference":"");
                if(c.quality==ContactQuality::Identified) tooltip+=QString("\n%1 ships; see Intelligence for hull classes").arg(c.shipCount);
                else tooltip+="\nShip details unknown";
            }
        }
        if (group.size() > 1) tooltip += "\nClick to choose a fleet";
        marker->setToolTip(tooltip);
        scene_->addItem(marker);
    }

    renderKnownWormholes();
    renderKnownUnknownObjects();
    renderKnownVisitors();
    renderKnownInterstellarMedium();
    renderStrategicObjects();
    // Set the active mode before positioning labels for the new markers.
    applyMapDisplayMode();
    finishSceneRefresh();
}

void MainWindow::finishSceneRefresh()
{
    refreshMapLabels();
    renderedPlanningRevision_ = planningRevision_;
    renderedFleetSelection_ = selection_.fleet;
    updateControls(false);
    session_->publishPlanning(GameSession::Change::Planning, this);
    refreshProductionQueue();
    emit routeProgramContextChanged();
}

void MainWindow::updateControls(bool refreshReceivedState)
{
    // Explicit control updates are also used after received own-state changes.
    // Share the fresh projection with the subsequent deferred panel readers.
    if (refreshReceivedState) receivedPlayerState_.reset();
    refreshCargoTransferControls();
    const auto* star = selectedStar();
    const auto& received = receivedPlayerState();
    const auto* planet = star ? find_planet_at_star(received, star->id) : nullptr;
    const auto* authoritativeFleet = selectedFleet();
    const auto visibleFleetStorage = authoritativeFleet
        ? std::optional<Fleet>{fleet_player_view(state_, *authoritativeFleet)}
        : std::nullopt;
    const auto* fleet = visibleFleetStorage ? &*visibleFleetStorage : nullptr;
    const bool surveyed = star && is_surveyed(received, pendingOrders_.player, star->id);
    const auto& movementPreview = movementPlanningPreview();
    const auto* plannedFleet = authoritativeFleet ? findFleet(movementPreview, authoritativeFleet->id) : nullptr;
    const bool instantLink = authoritativeFleet && fleet_has_instant_link(received, *authoritativeFleet)
        && fleet_telemetry_age(state_, *authoritativeFleet) == 0;
    const auto* effectiveFleet = instantLink && plannedFleet ? plannedFleet : fleet;

    galaxyLabel_->setText(QString("<b>Galaxy seed:</b> %1 &nbsp; <b>Systems:</b> %2<br>"
                                  "Map units: light-years &nbsp; Movement: Warp² / turn")
        .arg(static_cast<qulonglong>(state_.galaxySeed))
        .arg(static_cast<qulonglong>(state_.stars.size())));

    std::size_t colonies = 0;
    std::uint64_t population = 0;
    std::uint32_t output = 0;
    const auto& receivedEconomy = fleetPlanningState();
    for (const auto& candidate : receivedEconomy.planets) {
        if (candidate.owner == pendingOrders_.player) {
            ++colonies;
            population += total_colony_population(candidate);
            const auto* beforeCargo = find_planet(received, candidate.id);
            const auto mining = beforeCargo ? projected_mineral_mining(received, *beforeCargo) : MineralCargo{};
            output += net_colony_output(receivedEconomy,candidate,mining);
        }
    }

    const auto& knownFleets = received.fleets;
    const auto colonyShips = static_cast<std::size_t>(std::count_if(knownFleets.begin(), knownFleets.end(), [&](const Fleet& candidate) {
        return candidate.owner == pendingOrders_.player && fleet_can_colonize(state_, candidate);
    }));
    const auto inTransit = static_cast<std::size_t>(std::count_if(knownFleets.begin(), knownFleets.end(), [this](const Fleet& candidate) {
        return candidate.owner == pendingOrders_.player && candidate.destination.has_value();
    }));
    const auto* player = find_player(state_, pendingOrders_.player);
    const auto surveyedCount = player ? player->surveyedStars.size() : 0;
    empireLabel_->setText(QString("<b>%9</b><br>Surveyed: %1 / %2 &nbsp; Colonies: %3<br>"
                                  "Population: %4 &nbsp; Output: %5 / turn<br>"
                                  "Designs: %6 &nbsp; Colonizers: %7 &nbsp; In transit: %8")
        .arg(static_cast<qulonglong>(surveyedCount))
        .arg(static_cast<qulonglong>(state_.stars.size()))
        .arg(static_cast<qulonglong>(colonies))
        .arg(static_cast<qulonglong>(population))
        .arg(output)
        .arg(static_cast<qulonglong>(received.shipDesigns.size()))
        .arg(static_cast<qulonglong>(colonyShips))
        .arg(static_cast<qulonglong>(inTransit))
        .arg(player ? QString::fromStdString(player->name).toHtmlEscaped() : QString("Empire")));

    std::uint8_t selectedWarp = 1;
    if (fleet) {
        const auto maxWarp = fleet_max_warp(state_, *fleet);
        if (!warpControlFleetId_ || *warpControlFleetId_ != fleet->id) {
            const QSignalBlocker blocker(warpSpin_);
            warpSpin_->setRange(1, kMaxWarp);
            warpSpin_->setValue(std::clamp<int>(fleet->warp, 1, kMaxWarp));
            warpControlFleetId_ = fleet->id;
        } else {
            const QSignalBlocker blocker(warpSpin_);
            warpSpin_->setMaximum(kMaxWarp);
        }
        warpSpin_->setEnabled(maxWarp > 0);
        selectedWarp = static_cast<std::uint8_t>(warpSpin_->value());

        const auto colonistCapacity = std::max(
            0.0, fleet_cargo_capacity(state_, *fleet) - mineral_cargo_mass(effectiveFleet->minerals));
        const auto maxColonists = static_cast<int>(std::min(
            std::floor(colonistCapacity * kColonistsPerCargoUnit + 0.000001),
            static_cast<double>(std::numeric_limits<int>::max())));
        if (!logisticsControlFleetId_ || *logisticsControlFleetId_ != fleet->id) {
            const QSignalBlocker blocker(colonistLoadSpin_);
            colonistLoadSpin_->setRange(0, std::max(0, maxColonists));
            const auto plannedColonists = effectiveFleet ? effectiveFleet->colonists : fleet->colonists;
            colonistLoadSpin_->setValue(static_cast<int>(std::min<std::uint64_t>(plannedColonists,
                static_cast<std::uint64_t>(std::max(0, maxColonists)))));
            logisticsControlFleetId_ = fleet->id;
        } else {
            const QSignalBlocker blocker(colonistLoadSpin_);
            colonistLoadSpin_->setMaximum(std::max(0, maxColonists));
        }
        colonistLoadSpin_->setEnabled(maxColonists > 0 && !native_orbital_race(state_, fleet->owner));
    } else {
        warpSpin_->setEnabled(false);
        colonistLoadSpin_->setEnabled(false);
        warpControlFleetId_.reset();
        logisticsControlFleetId_.reset();
    }

    const auto selectedEta = star && fleet ? travel_turns(fleet->position, star->position, warp_distance(selectedWarp)) : 0;

    QString routeFuelLine;
    if (star && fleet && effectiveFleet) {
        auto preview = *effectiveFleet;
        preview.warp = selectedWarp;
        const auto routeDistance = distance_between(fleet->position, star->position);
        const auto fuelChange = fleet_fuel_change_for_segment(movementPreview, preview, star->position);
        const auto fuelConsumed = fleet_fuel_consumption_for_segment(movementPreview, preview, star->position);
        if (fuelChange > 0.000001) {
            routeFuelLine = QString("<br>Direct-route fuel: <b>%1</b>; current/planned fuel: %2.")
                                .arg(fuelValue(fuelChange)).arg(fuelValue(preview.fuel));
        } else if (fuelChange < -0.000001) {
            routeFuelLine = QString("<br>Ram-scoop gain on direct route: <b>+%1</b> fuel.").arg(fuelValue(-fuelChange));
        } else {
            routeFuelLine = "<br>Direct route is fuel-neutral at this Warp.";
        }
        if (fuelConsumed > preview.fuel + 0.000001)
            routeFuelLine += " <b>Current/planned fuel is below this direct-leg estimate.</b>";
        if (state_.interstellarMediumEnabled) {
            const auto bounds=fleet_segment_fuel_bounds(movementPreview,preview,routeDistance);
            routeFuelLine+=QString("<br>Received-medium estimate: direct-leg consumption %1–%2 over density 0–1; ETA may change in unsurveyed space. Annual generation, billing and refuelling are resolved on End Turn.")
                .arg(bounds.consumedMinimum,0,'f',1).arg(bounds.consumedMaximum,0,'f',1);
        }
    }

    const bool dynamicLoadTarget = surveyed && planet && fleet
        && planet->owner == fleet->owner && fleet_cargo_capacity(state_, *fleet) > 0.0;
    const QString dynamicArrivalLine = dynamicLoadTarget
        ? QString("<br><b>Load All on arrival:</b> fill free cargo from the colony while leaving at least %1. "
                  "Exact load is dynamic and resolved when the ship actually arrives.")
              .arg(arrivalReserveSpin_->value())
        : QString{};

    if (star && !surveyed) {
        const bool systemContact = survey_level(state_, pendingOrders_.player, star->id) >= SurveyLevel::SystemScan;
        QString travelLine;
        if (fleet) {
            travelLine = QString("<br>%1 at Warp %2: <b>%3</b> (%4 ly/turn).%5")
                             .arg(QString::fromStdString(fleet->name)).arg(selectedWarp)
                             .arg(turnCount(selectedEta)).arg(warp_distance(selectedWarp), 0, 'f', 0).arg(routeFuelLine);
            if (fleet_sensor_range(state_, *fleet) <= 0.0) travelLine += " This ship has no survey scanner.";
        }
        selectionLabel_->setText(QString("<hr><b>%1</b><br><b>%2</b><br>Planetary data unknown.%3<br>%4")
            .arg(QString::fromStdString(star->name))
            .arg(systemContact ? "SYSTEM CONTACT" : "UNSURVEYED")
            .arg(travelLine)
            .arg(systemContact
                    ? "Enter orbit or use a penetrating scanner to study the planet."
                    : "The system is detected as soon as it enters friendly sensor coverage."));
    } else if (star && planet) {
        const auto knownHabitability = known_planet_habitability(received, pendingOrders_.player, planet->id).value_or(0);
        const auto estimated = survey_level(state_, pendingOrders_.player, star->id) == SurveyLevel::BasicScan;
        const auto variability = stellarVariabilitySummary(state_, *star, pendingOrders_.player);
        const auto variabilityLine = variability.isEmpty()
            ? QString{}
            : QString("<br><b>%1</b>").arg(variability);
        const bool native = native_orbital_race(received, pendingOrders_.player);
        const auto habitabilityLine = QString(native ? "Orbital radiation safety: <b>%1%2%</b>%3" : "Habitability: <b>%1%2%</b>%3")
            .arg(estimated ? "~" : "")
            .arg(knownHabitability)
            .arg(variabilityLine);
        const auto knownOwner = known_planet_owner(state_, pendingOrders_.player, planet->id);
        const QString owner = knownOwner == pendingOrders_.player ? "Your colony"
            : knownOwner && *knownOwner != 0 ? QString("Empire %1 colony").arg(*knownOwner)
            : !knownOwner || estimated ? "Ownership unknown" : "Uncolonized";
        const auto artifactLine = planet->precursorArtifacts.claimed
            ? QString("<br><span style='color:#d8bd72'><b>History:</b> precursor site excavated (+%1 RP)</span>")
                  .arg(planet->precursorArtifacts.researchPoints)
            : QString{};
        QString deepSurveyLine;
        if (const auto artifactHint = known_precursor_artifact_hint(received, pendingOrders_.player, planet->id)) {
            deepSurveyLine = *artifactHint
                ? "<br><span style='color:#d8bd72'><b>Deep survey:</b> possible artificial structures</span>"
                : "<br>Deep survey complete — no unexamined unusual sites";
        }
        QString populationLine;
        if (native && planet->owner == pendingOrders_.player) {
            const auto& receivedPlanet = *planet;
            const auto* planned = find_planet(receivedEconomy, planet->id);
            const auto* station = native_orbital_station(received, receivedPlanet);
            populationLine = QString("Orbital residents received: %1 / %2; after accepted orders: %3.<br>")
                .arg(qulonglong(receivedPlanet.nativeOrbit.population))
                .arg(qulonglong(station ? native_orbital_capacity(station->hull) : 0))
                .arg(qulonglong(planned ? planned->nativeOrbit.population : receivedPlanet.nativeOrbit.population));
            if (const auto dose = native_orbital_radiation_status(received, receivedPlanet))
                populationLine += native_orbital_radiation_text(*dose).toHtmlEscaped().replace("\n", "<br>") + "<br>";
            populationLine += native_orbital_support_text(receivedEconomy, planned ? *planned : receivedPlanet)
                .toHtmlEscaped().replace("\n", "<br>") + "<br>";
            if (const auto observation = known_xenocrystal(received, pendingOrders_.player, planet->id))
                populationLine += QString("Population report: year %1 (age %2)<br>")
                    .arg(qulonglong(observation->observedTurn))
                    .arg(qulonglong(received.turn - std::min(received.turn, observation->observedTurn)));
        } else if (planet->owner == pendingOrders_.player) {
            // Compare intentions with the same received baseline. Physical
            // population may have changed while this report was in transit.
            const auto& receivedPlanet = *planet;
            const auto& plannedCargo = receivedEconomy;
            const auto predictedPlanet = std::find_if(plannedCargo.planets.begin(),
                plannedCargo.planets.end(), [planet](const Planet& candidate) {
                    return candidate.id == planet->id;
                });
            const auto afterCargo = predictedPlanet == plannedCargo.planets.end()
                ? receivedPlanet.population : predictedPlanet->population;
            const auto orderedOut = afterCargo < receivedPlanet.population ? receivedPlanet.population - afterCargo : 0;
            const auto orderedIn = afterCargo > receivedPlanet.population ? afterCargo - receivedPlanet.population : 0;
            // One scalar calculation from received conditions and validated
            // cargo. Recompute density after loading; never advance a year.
            const auto currentGrowth = projected_population_growth(received, receivedPlanet, received.turn);
            const double annualRate = receivedPlanet.population != 0
                ? static_cast<double>(currentGrowth) / static_cast<double>(receivedPlanet.population)
                : 0.0;
            const auto estimatedChange = projected_population_growth(received,
                predictedPlanet == plannedCargo.planets.end() ? receivedPlanet : *predictedPlanet, received.turn);
            const auto approximatePopulation = estimatedChange >= 0
                ? afterCargo + static_cast<std::uint64_t>(estimatedChange)
                : afterCargo - std::min(afterCargo, static_cast<std::uint64_t>(-estimatedChange));
            populationLine = QString("Radar: %1 (%2 ly, scanning + communications)<br>"
                                     "Population received: %3 / %4<br>")
                                 .arg(receivedPlanet.radar == PlanetaryRadarLevel::Full ? "Full"
                                      : receivedPlanet.radar == PlanetaryRadarLevel::Local ? "Local" : "None")
                                 .arg(planetary_radar_range(receivedPlanet.radar), 0, 'f', 0)
                                 .arg(static_cast<qulonglong>(receivedPlanet.population))
                                 .arg(static_cast<qulonglong>(population_capacity(received, receivedPlanet, received.turn)));
            if(receivedPlanet.engineering.kind==PlanetaryEngineeringKind::OrbitalHabitat) {
                const auto& orbit=predictedPlanet==plannedCargo.planets.end()?receivedPlanet:*predictedPlanet;
                populationLine+=QString("Orbital residents received: %1 / %2; after accepted orders: %3. Forecast orbital growth: +%4/year.<br>Support: %5; emergency reserve: %6 years.<br>")
                    .arg(qulonglong(receivedPlanet.habitat.population)).arg(qulonglong(kOrbitalPopulationCapacity))
                    .arg(qulonglong(orbit.habitat.population)).arg(qlonglong(projected_orbital_growth(plannedCargo,orbit,
                        projected_mineral_mining(received,receivedPlanet))))
                    .arg(QString::fromStdString(habitat_service_name(receivedPlanet.habitat.service))).arg(receivedPlanet.habitat.reserveYears);
            }
            const auto observation = known_xenocrystal(received, pendingOrders_.player, planet->id);
            if (observation && observation->colony && observation->colony->owner == pendingOrders_.player)
                populationLine += QString("Population report: year %1 (age %2)<br>")
                    .arg(qulonglong(observation->observedTurn))
                    .arg(qulonglong(received.turn - std::min(received.turn, observation->observedTurn)));
            if (orderedOut || orderedIn) {
                populationLine += QString(
                    "Queued cargo: -%1 / +%2 colonists; population after validated orders: %3 (before growth)<br>")
                    .arg(static_cast<qulonglong>(orderedOut))
                    .arg(static_cast<qulonglong>(orderedIn))
                    .arg(static_cast<qulonglong>(afterCargo));
            }
            populationLine += QString(
                "Current estimated annual growth: %1%2%<br>"
                "Simple next-year estimate: ~%3 (%4%5 people; excludes future events)<br>")
                .arg(annualRate >= 0.0 ? "+" : "")
                .arg(annualRate * 100.0, 0, 'f', 2)
                .arg(static_cast<qulonglong>(approximatePopulation))
                .arg(estimatedChange >= 0 ? "+" : "")
                .arg(static_cast<qlonglong>(estimatedChange));
        } else if (native) {
            populationLine = QString("Founding Dock capacity: %1 residents.<br>")
                .arg(qulonglong(native_orbital_capacity(OrbitalStationHullType::OrbitalDock)));
            if (const auto dose = native_orbital_radiation_status(received, pendingOrders_.player,
                planet->star, 0, native_orbital_founding_loadout()))
                populationLine += QString("Founding radiation protection %1; orbital exposure %2 / tolerance %3.<br>")
                    .arg(dose->protection).arg(dose->exposure).arg(dose->tolerance);
        } else {
            populationLine = QString("%1 population capacity: %2<br>")
                                 .arg(estimated ? "Estimated" : "Potential")
                                 .arg(static_cast<qulonglong>(std::clamp(knownHabitability, 5, 100))
                                     * kPopulationPerHabitability);
        }
        QString travelLine;
        if (fleet) {
            travelLine = QString("<br><b>Route with %1:</b> Warp %2, %3.%4%5")
                             .arg(QString::fromStdString(fleet->name)).arg(selectedWarp)
                             .arg(turnCount(selectedEta)).arg(routeFuelLine).arg(dynamicArrivalLine);
        }
        selectionLabel_->setText(QString("<hr><b>%1</b><br>%2<br>%3<br>Status: %4<br>"
                                          "%5Infrastructure: %6<br>Economic output: %7 / turn<br>"
                                          "Production: <b>%8</b>%9%10%11")
            .arg(QString::fromStdString(star->name)).arg(QString::fromStdString(planet->name))
            .arg(habitabilityLine).arg(owner).arg(populationLine).arg(planet->industry)
            .arg(net_colony_output(received,*planet)).arg(productionSummary(received, *planet)).arg(travelLine)
            .arg(artifactLine).arg(deepSurveyLine));
    } else {
        selectionLabel_->setText("<hr>Select a star system.");
    }

    const auto* logisticsColony = instantLink ? selectedFriendlyColonyForFleet() : nullptr;
    if (fleet) {
        const auto* design = fleet_design(state_, *fleet);
        QString status = "Stationary";
        if (fleet->task == FleetTask::RemoteMining) status = "Remote Mining assigned";
        else if (const auto* sent = unconfirmed_fleet_program(received, *fleet); sent && sent->task == FleetTask::RemoteMining) {
            status = "Remote Mining order sent";
        }
        if (fleet->destination) {
            const auto* destinationStar = findStarAtPosition(state_, *fleet->destination);
            status = QString("In transit to %1 — Warp %2, %3 remaining")
                         .arg(destinationStar ? QString::fromStdString(destinationStar->name) : "course target")
                         .arg(fleet->warp).arg(turnCount(fleet_eta(*fleet)));
            if (fleet->arrivalAction) status += QString("; on arrival: %1").arg(arrivalActionSummary(*fleet->arrivalAction));
        }

        const auto sensor = fleet_sensor_range(state_, *fleet);
        const auto penetratingSensor = fleet_penetrating_sensor_range(state_, *fleet);
        const auto fuelCapacity = fleet_fuel_capacity(state_, *fleet);
        const auto cargoCapacity = fleet_cargo_capacity(state_, *fleet);
        const auto cargoUsed = colonist_cargo_mass(fleet->colonists);
        const auto maxWarp = fleet_max_warp(state_, *fleet);
        const auto hullName = design ? QString::fromStdString(hull_spec(design->hull).name) : "unknown";
        QString radiationLine;
        if (fleet_radiation_hazard(state_, *fleet) > 0.0) {
            radiationLine = "<br><b>Radiating drive fitted</b> — colonist effect pending race-tolerance rules.";
        }
        const bool refuelingAvailable = logisticsColony
            && colony_has_orbital_service(
                state_, logisticsColony->id, fleet->owner, OrbitalStationModule::RefuelingDepot);
        const bool repairAvailable = logisticsColony
            && colony_has_orbital_service(
                state_, logisticsColony->id, fleet->owner, OrbitalStationModule::Shipyard);
        const QString dockedLine = logisticsColony
            ? QString("<br>Docked at <b>%1</b>: loading available; %2; %3.")
                  .arg(QString::fromStdString(logisticsColony->name))
                  .arg(refuelingAvailable
                          ? "automatic refueling active"
                          : "no automatic refueling service")
                  .arg(repairAvailable
                          ? "hull repair 20%/year"
                          : "no hull repair service")
            : "<br>Logistics: select the friendly colony under this fleet to load cargo.";

        QString movementPlanLine;
        if (effectiveFleet && (std::abs(effectiveFleet->fuel - fleet->fuel) > 0.000001
                               || effectiveFleet->colonists != fleet->colonists)) {
            movementPlanLine = QString("<br><b>Current-turn plan:</b> fuel %1, colonists %2, gross mass %3 kt.")
                                   .arg(fuelValue(effectiveFleet->fuel))
                                   .arg(static_cast<qulonglong>(effectiveFleet->colonists))
                                   .arg(fleet_gross_mass(state_, *effectiveFleet), 0, 'f', 1);
        }

        fleetLabel_->setText(QString("<hr><b>Selected fleet:</b> %1<br>Design: %2 &nbsp; Hull: %3<br>"
                                     "Warp now: %4 (safe %5) &nbsp; Planned: <b>W%6</b> = %7 ly/turn<br>"
                                     "Fuel: %8 / %9 &nbsp; Gross mass: %10 kt<br>"
                                     "Colonists: %11 &nbsp; Cargo: %12 / %13<br>"
                                     "Survey sensor: %14<br>Components: %15<br>Status: %16%17%18%19")
            .arg(QString::fromStdString(fleet->name))
            .arg(design ? QString::fromStdString(design->name) : "unknown")
            .arg(hullName).arg(fleet->warp).arg(maxWarp).arg(selectedWarp)
            .arg(warp_distance(selectedWarp), 0, 'f', 0).arg(fuelValue(fleet->fuel)).arg(fuelValue(fuelCapacity))
            .arg(fleet_gross_mass(state_, *fleet), 0, 'f', 1).arg(static_cast<qulonglong>(fleet->colonists))
            .arg(cargoUsed, 0, 'f', 1).arg(cargoCapacity, 0, 'f', 1)
            .arg(sensor <= 0.0
                    ? "none"
                    : penetratingSensor > 0.0
                        ? QString("%1 ly detection / %2 ly penetrating")
                              .arg(sensor, 0, 'f', 0).arg(penetratingSensor, 0, 'f', 0)
                        : QString("%1 ly detection").arg(sensor, 0, 'f', 0))
            .arg(componentSummary(design)).arg(status).arg(dockedLine).arg(movementPlanLine).arg(radiationLine));
    } else {
        fleetLabel_->setText("<hr><b>Selected fleet:</b> none<br>Click a ship marker on the map.");
    }

    const bool validCourse = star && fleet && fleet_warp_valid(state_, *fleet, selectedWarp);
    fleetMoveButton_->setEnabled(validCourse);
    fleetMoveButton_->setText(validCourse
        ? QString("Plot %1 course at Warp %2 (%3)").arg(QString::fromStdString(fleet->name)).arg(selectedWarp).arg(turnCount(selectedEta))
        : "Plot selected fleet course here");

    arrivalReserveSpin_->setEnabled(dynamicLoadTarget);
    fleetLoadAllButton_->setEnabled(validCourse && dynamicLoadTarget);
    fleetLoadAllButton_->setText(validCourse && dynamicLoadTarget
        ? QString("Plot course + Load All (leave %1)").arg(arrivalReserveSpin_->value())
        : "Plot course + Load All on arrival");

    const bool ownedColony = surveyed && planet != nullptr && planet->owner == pendingOrders_.player;
    const auto* buildOwner = find_player(received, pendingOrders_.player);
    buildFactoryButton_->setEnabled(ownedColony && buildOwner
        && production_kind_applicable(buildOwner->race.primaryTrait, ProductionKind::Factory));
    designShipButton_->setEnabled(true);

    // Most edits leave the catalogue untouched. Only project a separate
    // catalogue if the player is actually adding or retiring a design.
    std::optional<GameState> editedCatalog;
    if (std::any_of(pendingOrders_.orders.begin(), pendingOrders_.orders.end(), [](const Order& order) {
            return std::holds_alternative<CreateShipDesignOrder>(order)
                || std::holds_alternative<DeleteShipDesignOrder>(order);
        })) editedCatalog = planned_ship_design_state(received, pendingOrders_);
    const auto& planning = editedCatalog ? *editedCatalog : received;
    const bool stationExists = ownedColony && colony_has_orbital_service(
        planning, planet->id, pendingOrders_.player, OrbitalStationModule::Shipyard);
    shipDesignCombo_->setEnabled(stationExists && shipDesignCombo_->count() > 0);
    buildOrbitalDockButton_->setEnabled(ownedColony);
    buildOrbitalDockButton_->setObjectName("orbitalStationButton");
    buildOrbitalDockButton_->setText("Station…");
    buildOrbitalDockButton_->setToolTip("View, fit, build or refit the colony's orbital station through production");

    const auto designId = static_cast<ShipDesignId>(shipDesignCombo_->currentData().toUInt());
    const auto* buildDesign = find_ship_design(planning, designId);
    const bool shipFits = stationExists && buildDesign && shipyard_can_build(planning, *planet, *buildDesign);
    const auto massWarning = stationExists && buildDesign && !shipFits
        ? QString("Dry mass %1 kt exceeds the dock’s %2 kt per ship limit.")
            .arg(ship_design_mass(*buildDesign)).arg(kOrbitalDockShipMassKt)
        : QString{};
    if (auto* limit = findChild<QLabel*>("shipyardMassLimit")) {
        limit->setText(massWarning);
        limit->setVisible(!massWarning.isEmpty());
    }
    buildShipButton_->setEnabled(stationExists && buildDesign != nullptr
        && buildDesign->owner == pendingOrders_.player && shipFits);
    const auto shipMaterialTip = buildDesign
        ? QString("\nMinerals charged on completion: I %1 / B %2 / G %3 kt")
              .arg(ship_design_mineral_cost(*buildDesign).ironium)
              .arg(ship_design_mineral_cost(*buildDesign).boranium)
              .arg(ship_design_mineral_cost(*buildDesign).germanium)
        : QString{};
    buildShipButton_->setToolTip((!massWarning.isEmpty() ? massWarning : stationExists
        ? "Add this ship to the selected colony's production queue"
        : "Build an Orbital Dock before ships can be added to the production queue")
        + shipMaterialTip);
    const auto shipAction = buildDesign
        ? QString("Queue %1 (%2)").arg(QString::fromStdString(buildDesign->name)).arg(ship_design_cost(*buildDesign))
        : "Queue selected ship design";
    buildShipButton_->setText(buildShipButton_->property("compactColonyBuilder").toBool() ? "Ship" : shipAction);
    buildShipButton_->setToolTip(shipAction + "\n" + buildShipButton_->toolTip());

    const bool canLoad = logisticsColony && fleet && effectiveFleet && fleet_cargo_capacity(state_, *fleet) > 0.0;
    loadColonistsButton_->setEnabled(false);
    loadColonistsButton_->setText(canLoad ? "Cargo updates immediately" : "Dock at a friendly colony to load");

    const auto* colonizer = selectedColonyShipAtSelectedStar();
    colonizeButton_->setText(native_orbital_race(state_, pendingOrders_.player)
        ? "Found orbital colony with selected fleet" : "Colonize selected world with selected ship");
    colonizeButton_->setEnabled(star != nullptr
        && survey_level(state_, pendingOrders_.player, star->id) >= SurveyLevel::OrbitalSurvey
        && planet != nullptr
        && known_planet_owner(state_, pendingOrders_.player, planet->id) == PlayerId{0}
        && colonizer != nullptr && colonizer->colonists > 0);

    if (pendingOrders_.orders.empty()) ordersLabel_->setText("<b>Orders this turn:</b> none");
    else {
        auto safeDescriptions = pendingDescriptions_;
        for (auto& description : safeDescriptions) description = description.toHtmlEscaped();
        ordersLabel_->setText(QString("<b>Orders this turn (%1):</b><br>%2")
            .arg(static_cast<qulonglong>(pendingOrders_.orders.size())).arg(safeDescriptions.join("<br>")));
    }
    if (auto* browser = findChild<QTextBrowser*>("turnOrdersSummary");
        browser && browser->property("ordersMarkup").toString() != ordersLabel_->text()) {
        const auto position = browser->verticalScrollBar()->value();
        browser->setHtml(ordersLabel_->text());
        browser->setProperty("ordersMarkup", ordersLabel_->text());
        browser->verticalScrollBar()->setValue(position);
    }

    QStringList readiness;
    std::size_t remoteHumans = 0, receivedHumans = 0, computers = 0;
    if (sessionMode_ == SessionMode::Host) for (const auto& player : state_.players) {
        if (player.id == pendingOrders_.player) continue;
        if (player.controller == PlayerController::Computer) {
            ++computers;
            readiness << QString("%1: computer — automatic orders").arg(QString::fromStdString(player.name));
            continue;
        }
        ++remoteHumans;
        const bool ready = std::any_of(inbox_.begin(), inbox_.end(), [&](const PlayerOrders& orders) {
            return orders.player == player.id;
        });
        receivedHumans += ready;
        readiness << QString("%1: %2").arg(QString::fromStdString(player.name), ready ? "received" : "waiting");
    }
    endTurnButton_->setText(sessionMode_ == SessionMode::PlayerTurn ? "Export orders…"
        : remoteHumans
        ? QString("Resolve turn %1 — %2/%3 human orders").arg(qulonglong(state_.turn))
            .arg(qulonglong(receivedHumans)).arg(qulonglong(remoteHumans))
        : computers
        ? QString("End Turn %1 — %2 computer empires").arg(qulonglong(state_.turn)).arg(qulonglong(computers))
        : QString("End Turn %1").arg(qulonglong(state_.turn)));
    endTurnButton_->setToolTip(readiness.join("\n"));
#ifdef SUNS_NETWORK_PLAY
    refreshNetworkControls();
#endif
    if (researchDialog_ && researchDialog_->isVisible() && !researchDialog_->isMinimized()
        && (refreshReceivedState || researchPanelRevision_ != planningRevision_))
        refreshResearchPanel(false);
    emit controlsChanged();
}

void MainWindow::appendPendingOrder(Order order, const QString& description)
{
    const bool panelsOnly = panelOnlyOrder(order);
    const auto* move = std::get_if<MoveFleetOrder>(&order);
    const auto courseFleet = move ? std::optional<FleetId>{move->fleet} : std::nullopt;
    pendingOrders_.orders.push_back(std::move(order));
    pendingDescriptions_.push_back(description);
    if (panelsOnly) refreshAfterPanelEdit();
    else rebuildSceneForOrderEdit(courseFleet);
    statusBar()->showMessage(description);
}

void MainWindow::refreshAfterPanelEdit()
{
    // In-place replacement and removal have the same dependencies as Add.
    const auto previous = planningRevision_++;
    if (movementPreview_ && movementPreviewRevision_ == previous) movementPreviewRevision_ = planningRevision_;
    if (fleetPlanningRevision_ == previous) fleetPlanningRevision_ = planningRevision_;
    if (receivedPlayerRevision_ == previous) receivedPlayerRevision_ = planningRevision_;
    if (renderedPlanningRevision_ == previous) renderedPlanningRevision_ = planningRevision_;
    updateControls(false);
    refreshProductionQueue();
    emit routeProgramContextChanged();
    session_->publishPlanning(GameSession::Change::Panels, this);
}

void MainWindow::rebuildSceneForOrderEdit(std::optional<FleetId> courseFleet)
{
    // Pending orders cannot change the reports already received. World and
    // document rebuilds still invalidate both views.
    const auto previous = planningRevision_++;
    if (receivedPlayerRevision_ == previous) receivedPlayerRevision_ = planningRevision_;

    // A course changes lines and single-fleet tooltips, not fleet positions,
    // the stars, or sensor coverage. Other commands can interact with it
    // (for example, a merge or a gate transit), so draw the whole scene then.
    if (!courseFleet || renderedPlanningRevision_ != previous || renderedFleetSelection_ != selection_.fleet
        || !std::all_of(pendingOrders_.orders.begin(), pendingOrders_.orders.end(), [&](const Order& order) {
            // A route can change whether its own source may split. Splits of
            // unrelated fleets and existing names keep their rendered markers.
            if (const auto* split = std::get_if<SplitFleetOrder>(&order)) return split->source != *courseFleet;
            return std::holds_alternative<MoveFleetOrder>(order)
                || std::holds_alternative<RenameFleetOrder>(order) || panelOnlyOrder(order);
        })) {
        rebuildScene(false);
        return;
    }

    const auto& planned = fleetPlanningState();
    auto displayFleets = planned.fleets;
    std::sort(displayFleets.begin(), displayFleets.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    const QSignalBlocker blocker(scene_);
    drawFleetCourses(planned, displayFleets);
    const auto* edited = findFleet(planned, *courseFleet);
    for (auto* item : scene_->items()) {
        const auto kind = item->data(1).toInt();
        if (kind == kMapItemStar) {
            item->setSelected(selection_.star && item->data(0).toUInt() == *selection_.star);
        } else if (kind == kMapItemFleet && edited && edited->owner == pendingOrders_.player) {
            const auto ids = item->data(2).toList();
            if (ids.size() == 1 && ids.front().toUInt() == *courseFleet)
                item->setToolTip(ownFleetMapTooltip(state_, fleet_player_view(state_, *edited)));
        }
    }
    finishSceneRefresh();
}

void MainWindow::replacePendingFleetMove(
    FleetId fleet,
    Position destination,
    std::uint8_t warp,
    FleetArrivalAction arrivalAction,
    const QString& description)
{
    if(arrivalAction.kind==FleetArrivalActionKind::RecoverSample) {
        if(!arrivalAction.recoveryTarget)arrivalAction.recoveryTarget=science_recovery_target(receivedPlayerState(),pendingOrders_.player,destination);
        if(!arrivalAction.recoveryTarget || !sample_observation_received(receivedPlayerState(),pendingOrders_.player,arrivalAction.recoveryTarget)) {
            statusBar()->showMessage("Select one studied object in Unknown objects before ordering specimen recovery.",5000);return;
        }
    }
    stageFleetMove(MoveFleetOrder{fleet, destination, warp, arrivalAction}, description);
}

void MainWindow::openShipDesigner()
{
    if (shipDesigner_) {
        shipDesigner_->refreshAvailability(planned_ship_design_state(
            make_player_view(state_, pendingOrders_.player).state, pendingOrders_));
        if (shipDesigner_->isMinimized())
            shipDesigner_->setWindowState(shipDesigner_->windowState() & ~Qt::WindowMinimized);
        shipDesigner_->show();
        shipDesigner_->raise();
        shipDesigner_->activateWindow();
        return;
    }

    auto* dialog = new ShipDesignerDialog(planned_ship_design_state(
        make_player_view(state_, pendingOrders_.player).state, pendingOrders_),
        pendingOrders_.player, this);
    shipDesigner_ = dialog;
    const auto documentGeneration = session_->documentGeneration();
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModal(false);
    dialog->setDeleteHandler([this,documentGeneration](ShipDesignId id)->QString {
        if(documentGeneration!=session_->documentGeneration())return "This game was replaced. Reopen Ship Designer.";
        const auto planned=planned_ship_design_state(receivedPlayerState(),pendingOrders_);
        for(const auto& fleet:planned.fleets)if(fleet_ship_count(fleet,id))return "Cannot delete: existing ships use this design, including ships in mixed fleets or in flight.";
        appendPendingOrder(DeleteShipDesignOrder{id},"Delete ship design and cancel its unbuilt production references");
        rebuildScene();refreshShipDesignChoices();return {};
    });
    dialog->setSaveValidator([this, documentGeneration](const ShipDesignDraft& draft) -> QString {
        if (documentGeneration != session_->documentGeneration())
            return "This draft belongs to a replaced game. Reopen Ship Designer.";
        const auto currentPlanning=planned_ship_design_state(make_player_view(state_,pendingOrders_.player).state,pendingOrders_);
        const auto duplicateInState = std::any_of(
            currentPlanning.shipDesigns.begin(), currentPlanning.shipDesigns.end(), [&](const ShipDesign& design) {
                return !design.retired && design.owner == pendingOrders_.player && design.name == draft.name;
            });
        if (duplicateInState) {
            return "A ship design with that name already exists or is pending";
        }
        ShipDesign design;
        design.owner = pendingOrders_.player;
        design.hull = draft.hull;
        design.components = draft.components;
        // Saving is an admission boundary: recheck current received access
        // even before a deferred controls/availability refresh has run.
        const auto& planning = currentPlanning;
        if (!ship_design_available_to_player(planning, pendingOrders_.player, design))
            return "Hull or equipment unavailable. Check this empire's research, race and acquisition requirements.";
        return {};
    });
    auto* refresh = new QTimer(dialog);
    refresh->setSingleShot(true);
    connect(refresh, &QTimer::timeout, dialog, [this, dialog, documentGeneration] {
        if (documentGeneration != session_->documentGeneration()) return;
        dialog->refreshAvailability(planned_ship_design_state(
            make_player_view(state_, pendingOrders_.player).state, pendingOrders_));
    });
    connect(this, &MainWindow::controlsChanged, dialog, [dialog, refresh] {
        if (dialog->isVisible() && !refresh->isActive()) refresh->start(0);
    });
    connect(dialog, &QDialog::accepted, this, [this, dialog, documentGeneration] {
        // Peer window closure is deferred beyond the current Qt event. A Save
        // queued before replacement must never add this draft to the new world.
        if (documentGeneration != session_->documentGeneration()) return;
        const auto draft = dialog->draft();
        appendPendingOrder(
            CreateShipDesignOrder{draft.name, draft.hull, draft.components, draft.placements},
            QString("Save ship design %1")
                .arg(QString::fromStdString(draft.name)));
        refreshShipDesignChoices();
        const auto planning = planned_ship_design_state(receivedPlayerState(), pendingOrders_);
        const auto it = std::find_if(planning.shipDesigns.begin(), planning.shipDesigns.end(), [&](const ShipDesign& design) {
            return !design.retired && design.owner == pendingOrders_.player && design.name == draft.name;
        });
        if (it != planning.shipDesigns.end()) shipDesignCombo_->setCurrentIndex(shipDesignCombo_->findData(it->id));
        updateControls();
    });
    connect(dialog, &QDialog::finished, this, [this, dialog] {
        if (shipDesigner_ == dialog) shipDesigner_.clear();
        dialog->deleteLater();
    });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::queueFleetMove()
{
    const auto* star = selectedStar();
    const auto* fleet = selectedFleet();
    if (!star || !fleet) return;

    const auto warp = static_cast<std::uint8_t>(warpSpin_->value());
    if (!fleet_warp_valid(state_, *fleet, warp)) return;

    const auto eta = travel_turns(fleet->position, star->position, warp_distance(warp));
    const auto& movementPreview = movementPlanningPreview();
    const auto* plannedFleet = findFleet(movementPreview, fleet->id);
    auto preview = plannedFleet ? *plannedFleet : *fleet;
    preview.warp = warp;
    const auto routeDistance = distance_between(fleet->position, star->position);
    const auto fuelChange = fleet_fuel_change_for_segment(movementPreview, preview, star->position);
    const auto fuelConsumed = fleet_fuel_consumption_for_segment(movementPreview, preview, star->position);

    QString fuelText;
    if (fuelChange > 0.000001) {
        fuelText = QString(", fuel %1, available %2").arg(fuelValue(fuelChange)).arg(fuelValue(preview.fuel));
    } else if (fuelChange < -0.000001) {
        fuelText = QString(", scoop +%1 fuel").arg(fuelValue(-fuelChange));
    } else {
        fuelText = ", fuel-neutral";
    }
    if (fuelConsumed > preview.fuel + 0.000001) fuelText += " [CURRENT FUEL BELOW ESTIMATE]";

    replacePendingFleetMove(fleet->id, star->position, warp, {},
        QString("Plot %1 course to %2 — W%3, %4%5")
            .arg(QString::fromStdString(fleet->name)).arg(QString::fromStdString(star->name))
            .arg(warp).arg(turnCount(eta)).arg(fuelText));
}

void MainWindow::queueFleetLoadAll()
{
    const auto* star = selectedStar();
    const auto* planet = selectedPlanet();
    const auto* fleet = selectedFleet();
    if (!star || !planet || !fleet || !is_surveyed(receivedPlayerState(), pendingOrders_.player, star->id)
        || planet->owner != fleet->owner || fleet_cargo_capacity(state_, *fleet) <= 0.0) {
        return;
    }

    const auto warp = static_cast<std::uint8_t>(warpSpin_->value());
    if (!fleet_warp_valid(state_, *fleet, warp)) return;

    const auto eta = travel_turns(fleet->position, star->position, warp_distance(warp));
    const FleetArrivalAction action{
        FleetArrivalActionKind::LoadAllAvailable,
        static_cast<std::uint64_t>(arrivalReserveSpin_->value()),
    };

    replacePendingFleetMove(
        fleet->id,
        star->position,
        warp,
        action,
        QString("Plot %1 course to %2 — W%3, %4; on arrival load to capacity, leave %5 [DYNAMIC]")
            .arg(QString::fromStdString(fleet->name))
            .arg(QString::fromStdString(star->name))
            .arg(warp)
            .arg(turnCount(eta))
            .arg(arrivalReserveSpin_->value()));
}

void MainWindow::queueShipDesign()
{
    const auto* star = selectedStar();
    const auto planning = planned_ship_design_state(receivedPlayerState(), pendingOrders_);
    const auto* planet = star ? find_planet_at_star(planning, star->id) : nullptr;
    if (!star || !is_surveyed(planning, pendingOrders_.player, star->id) || !planet || planet->owner != pendingOrders_.player) return;

    const auto designId = static_cast<ShipDesignId>(shipDesignCombo_->currentData().toUInt());
    const auto* design = find_ship_design(planning, designId);
    if (!design || design->owner != pendingOrders_.player
        || !shipyard_can_build(planning, *planet, *design)) return;

    const auto* stored = find_ship_design(state_, design->id);
    const bool persisted = stored && stored->owner == pendingOrders_.player && stored->name == design->name;
    appendPendingOrder(QueueShipDesignOrder{planet->id,
            persisted ? stored->id : 0, persisted ? std::string{} : design->name},
        QString("Queue %1 at %2 — cost %3")
            .arg(QString::fromStdString(design->name)).arg(QString::fromStdString(planet->name)).arg(ship_design_cost(*design)));
}

void MainWindow::queueProduction(ProductionKind kind)
{
    const auto* star = selectedStar();
    const auto* planet = selectedPlanet();
    if (!star || !is_surveyed(receivedPlayerState(), pendingOrders_.player, star->id) || !planet || planet->owner != pendingOrders_.player) return;
    if (const auto* player = find_player(state_, pendingOrders_.player);
        player && !production_kind_applicable(player->race.primaryTrait, kind)) return;

    appendPendingOrder(QueueProductionOrder{planet->id, kind},
        QString("Queue %1 at %2").arg(productionName(kind)).arg(QString::fromStdString(planet->name)));
}

void MainWindow::queueColonists()
{
    if (native_orbital_race(state_, pendingOrders_.player)) return;
    const auto* planet = selectedFriendlyColonyForFleet();
    const auto* fleet = selectedFleet();
    if (!planet || !fleet) return;

    const auto target = static_cast<std::uint64_t>(colonistLoadSpin_->value());
    const auto description = QString("Current-year cargo: %1 colonists aboard %2 at %3")
                                 .arg(static_cast<qulonglong>(target))
                                 .arg(QString::fromStdString(fleet->name))
                                 .arg(QString::fromStdString(planet->name));

    // A fleet can have only one final cargo target for the turn. Replacing the
    // previous order avoids artificial load-then-unload sequences and makes the
    // preview represent the player's latest intent.
    for (std::size_t index = 0; index < pendingOrders_.orders.size(); ++index) {
        if (const auto* load = std::get_if<SetFleetColonistsOrder>(&pendingOrders_.orders[index]);
            load && load->fleet == fleet->id) {
            pendingOrders_.orders[index] = SetFleetColonistsOrder{planet->id, fleet->id, target};
            pendingDescriptions_[static_cast<int>(index)] = description;
            rebuildScene();
            statusBar()->showMessage(description);
            return;
        }
    }

    appendPendingOrder(SetFleetColonistsOrder{planet->id, fleet->id, target}, description);
}

void MainWindow::queueColonize()
{
    const auto* star = selectedStar();
    const auto* planet = selectedPlanet();
    const auto* ship = selectedColonyShipAtSelectedStar();
    if (!star || survey_level(state_, pendingOrders_.player, star->id) < SurveyLevel::OrbitalSurvey
        || !planet || known_planet_owner(state_, pendingOrders_.player, planet->id) != PlayerId{0}
        || !ship || ship->colonists == 0) return;
    // A modal dialog may process a session update and discard both projections.
    const auto revision = planningRevision_;
    const auto colony = *planet;
    const auto colonizer = *ship;
    if (!confirmFleetColonization(colonizer, colony, false) || planningRevision_ != revision) return;

    QDialog program(this);
    program.setObjectName("colonizePlanDialog");
    program.setWindowTitle("Colony development program");
    auto* layout = new QVBoxLayout(&program);
    auto* explanation = new QLabel(native_orbital_race(state_, colonizer.owner)
        ? "Choose the orbital colony's program. The paid construction module includes its Dock, services, full receiver and initial mineral stock. None leaves an empty queue."
        : "Choose the program carried by this Colonize order. None leaves an empty queue; no radar will be scheduled automatically.", &program);
    explanation->setWordWrap(true);
    layout->addWidget(explanation);
    auto* plan = new ColonyPlanCombo(&program,
        [this](const auto& value) { return colonyPlanApplicableForOrders(value); });
    plan->setObjectName("colonizePlanCombo");
    plan->setTemplates(colonyTemplatesForOrders());
    layout->addWidget(plan);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &program);
    buttons->button(QDialogButtonBox::Ok)->setText("Queue Colonize");
    connect(buttons, &QDialogButtonBox::accepted, &program, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &program, &QDialog::reject);
    layout->addWidget(buttons);
    if (program.exec() != QDialog::Accepted || planningRevision_ != revision) return;
    appendPendingOrder(ColonizePlanetOrder{colonizer.id, colony.id, plan->plan()},
        QString("Colonize %1 with %2 (%3 colonists; entire fleet dismantled)")
            .arg(QString::fromStdString(colony.name)).arg(QString::fromStdString(colonizer.name))
            .arg(static_cast<qulonglong>(colonizer.colonists)));
}

bool MainWindow::confirmFleetColonization(
    const Fleet& fleet, const Planet& planet, bool scheduledRoute)
{
    const auto received = make_player_view(state_, pendingOrders_.player).state;
    const bool native = native_orbital_race(received, fleet.owner);
    const bool overCapacity = native && fleet.colonists > native_orbital_capacity(OrbitalStationHullType::OrbitalDock);
    if (overCapacity && !scheduledRoute) {
        statusBar()->showMessage("The founding Dock can house at most 100,000 residents. Split off the excess before founding.", 5000);
        return false;
    }
    const auto habitability = known_planet_habitability(
        received, pendingOrders_.player, planet.id).value_or(0);
    QStringList composition;
    for (const auto& stack : fleet_ship_stacks(fleet)) {
        const auto* design = find_ship_design(state_, stack.design);
        composition << QString("%1× %2")
            .arg(stack.count)
            .arg(design ? QString::fromStdString(design->name) : QString("Design %1").arg(stack.design));
    }

    const auto salvage = fleet_colonization_salvage(state_, fleet);
    const auto supplies = native ? native_orbital_founding_kit().supplies : MineralCargo{};
    const MineralCargo delivered{
        fleet.minerals.ironium + salvage.ironium + supplies.ironium,
        fleet.minerals.boranium + salvage.boranium + supplies.boranium,
        fleet.minerals.germanium + salvage.germanium + supplies.germanium,
    };

    QMessageBox warning(this);
    warning.setIcon(QMessageBox::Warning);
    if (native) {
        warning.setObjectName("nativeOrbitalFoundingConfirmation");
        warning.setStyleSheet("QMessageBox#nativeOrbitalFoundingConfirmation { background: #0d141d; color: #d4e3f0; }");
        warning.setTextFormat(Qt::PlainText);
        warning.setWindowTitle("Confirm orbital colony founding");
        warning.setText(QString("Found an inhabited Orbital Dock at %1 with the entire fleet %2?")
            .arg(QString::fromStdString(planet.name)).arg(QString::fromStdString(fleet.name)));
        warning.setInformativeText(QString(
            "All %1 ship(s) will be dismantled and Fleet %2 will cease to exist.\n\n"
            "Ships: %3\nResidents transferred to station: %4 / 100000 capacity\n"
            "Prepaid assets: Orbital Dock, Shipyard, Refueling Depot and full receiver.\n"
            "Prepaid seed stock: I %5 / B %6 / G %7\n"
            "33% ship salvage, excluding prepaid deployment: I %8 / B %9 / G %10\n"
            "Total added to colony, including cargo: I %11 / B %12 / G %13\n\n"
            "No residents land on the surface. Fuel and production points are not recovered.%14")
            .arg(fleet_ship_count(fleet)).arg(fleet.id).arg(composition.join(", "))
            .arg(static_cast<qulonglong>(fleet.colonists))
            .arg(supplies.ironium).arg(supplies.boranium).arg(supplies.germanium)
            .arg(salvage.ironium).arg(salvage.boranium).arg(salvage.germanium)
            .arg(delivered.ironium).arg(delivered.boranium).arg(delivered.germanium)
            .arg(scheduledRoute ? "\n\nRoute preview: cargo and residents may change before arrival. Founding rechecks the world, station, cargo and housing locally."
                : ""));
        if (const auto dose = native_orbital_radiation_status(received, fleet.owner, planet.star,
            fleet.colonists, native_orbital_founding_loadout()))
            warning.setInformativeText(warning.informativeText() + "\n\n" + native_orbital_radiation_text(*dose));
        if (scheduledRoute && overCapacity)
            warning.setInformativeText(warning.informativeText()
                + "\nCurrent residents exceed the Dock's capacity. Unload or split off the excess before arrival.");
        warning.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
        warning.setDefaultButton(QMessageBox::Cancel);
        return warning.exec() == QMessageBox::Yes;
    }
    warning.setWindowTitle("Confirm fleet colonization");
    warning.setText(QString("Colonize %1 with the entire fleet %2?")
        .arg(QString::fromStdString(planet.name))
        .arg(QString::fromStdString(fleet.name)));
    warning.setInformativeText(
        QString("All %1 ship(s) will be dismantled and Fleet %2 will cease to exist.\n\n"
                "Ships: %3\n"
                "Colonists landed: %4\n"
                "Cargo deposited: I %5 / B %6 / G %7\n"
                "33% ship salvage: I %8 / B %9 / G %10\n"
                "Total added to colony: I %11 / B %12 / G %13\n\n"
                "Fuel and production points are not recovered.%14%15")
            .arg(fleet_ship_count(fleet))
            .arg(fleet.id)
            .arg(composition.join(", "))
            .arg(static_cast<qulonglong>(fleet.colonists))
            .arg(fleet.minerals.ironium, 0, 'f', 0)
            .arg(fleet.minerals.boranium, 0, 'f', 0)
            .arg(fleet.minerals.germanium, 0, 'f', 0)
            .arg(salvage.ironium, 0, 'f', 0)
            .arg(salvage.boranium, 0, 'f', 0)
            .arg(salvage.germanium, 0, 'f', 0)
            .arg(delivered.ironium, 0, 'f', 0)
            .arg(delivered.boranium, 0, 'f', 0)
            .arg(delivered.germanium, 0, 'f', 0)
            .arg(scheduledRoute
                ? "\n\nThis is a route preview; cargo and colonists may change before arrival. The fleet checks ownership and environmental suitability locally on arrival."
                : "")
            .arg(habitability < 0
                ? QString("\n\nWarning: habitability is %1%. Population will decline every year until conditions improve.").arg(habitability)
                : habitability == 0
                    ? "\n\nHabitability is 0%. Population will neither grow nor decline."
                    : ""));
    warning.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
    warning.setDefaultButton(QMessageBox::Cancel);
    return warning.exec() == QMessageBox::Yes;
}

void MainWindow::endTurn()
{
    cancelRouteProgramMapTargetPick();
#ifdef SUNS_NETWORK_PLAY
    if (session_->networkClient()) { submitNetworkOrders(); return; }
#endif
    if (sessionMode_ == SessionMode::PlayerTurn) { exportTurnOrders(); return; }
    auto submissions = inbox_;
    submissions.push_back(pendingOrders_);
    TurnResult result;
    try {
        if (!missing_human_submissions(state_, submissions).empty()) {
            statusBar()->showMessage("Waiting for orders from every remote human. An empty submission is a pass.", 6000);
            return;
        }
        result = resolve_controlled_campaign_turn(state_, std::move(submissions));
    } catch (const std::exception& error) {
        statusBar()->showMessage(QString("Cannot resolve turn: %1").arg(error.what()), 7000);
        emit routeProgramContextChanged();
        return;
    }
    inbox_.clear();
    if (sessionMode_ == SessionMode::Host)
        campaignMessages_.insert(campaignMessages_.end(), result.events.begin(), result.events.end());
    state_ = std::move(result.state);
    refreshEmpireHistory();
    rotateTurnExchangeToken();
    pendingOrders_.orders.clear();
    pendingDescriptions_.clear();
    selection_.star.reset();
    logisticsControlFleetId_.reset();
    refreshShipDesignChoices();
    rebuildScene();
    appendTurnMessages(result.events);
    updateSaveWindowTitle();
    if (sessionMode_ == SessionMode::Host && !currentSavePath_.isEmpty()) saveGameToPath(currentSavePath_);
    statusBar()->showMessage(QString("Turn %1 — orders, designs, logistics, Warp travel, arrival actions, sensors and economy resolved")
        .arg(static_cast<qulonglong>(state_.turn)));
}

bool MainWindow::newGalaxy(std::optional<GalaxyConfig> config, std::optional<std::vector<EmpireSetup>> empires)
{
    if (!empires && std::any_of(state_.players.begin(), state_.players.end(), [](const auto& player) {
        return player.race.primaryTrait != PrimaryRaceTrait::Generalist
            && player.race.primaryTrait != PrimaryRaceTrait::StargateSpecialist
            && player.race.primaryTrait != PrimaryRaceTrait::HabitatCivilization;
    })) {
        statusBar()->showMessage("This primary race trait is not playable yet. Restart is unavailable; use File → New campaign to choose a different civilization.", 5000);
        return false;
    }
    if (!empires && sessionMode_ == SessionMode::PlayerTurn && empireSetups_.empty()) {
        statusBar()->showMessage("A player turn cannot restart the host's galaxy. Use File → New campaign.", 5000);
        return false;
    }
    cancelRouteProgramMapTargetPick();
    bool ok = false;
    const auto parsedSeed = seedEdit_->text().trimmed().toULongLong(&ok);
    if (!ok) {
        statusBar()->showMessage("Invalid seed — enter an unsigned integer");
        return false;
    }

    GalaxyConfig requested = config.value_or(galaxyConfig_);
    requested.seed = static_cast<std::uint64_t>(parsedSeed);
    if (!config) requested.starCount = static_cast<std::size_t>(starCountSpin_->value());

    std::optional<GameSession::DocumentUpdate> documentUpdate;
    try {
        requested = normalized_galaxy_config(requested);
        const auto setups = empires ? *empires : empireSetups_.empty()
            ? std::vector<EmpireSetup>{{"Terrans", RacePreset::Terran}} : empireSetups_;
        auto generated = generate_campaign(requested, setups);
#ifdef SUNS_NETWORK_PLAY
        if (!leaveNetworkGame()) return false;
#endif
        documentUpdate.emplace(session_->beginDocumentUpdate(this));
        if (empires) empireSetups_ = std::move(*empires);
        sessionMode_ = generated.players.size() > 1 ? SessionMode::Host : SessionMode::Solo;
        pendingOrders_ = {1, {}};
        inbox_.clear();
        campaignMessages_.clear();
        currentSavePath_.clear();
        if (shipDesigner_) shipDesigner_->close();
        galaxyConfig_ = requested;
        state_ = std::move(generated);
        starCountSpin_->setValue(static_cast<int>(galaxyConfig_.starCount));
        historyRangeInitialized_ = false;
        resetTurnExchangeIdentity();
    } catch (const std::exception& error) {
        statusBar()->showMessage(QString("Galaxy generation failed: %1").arg(error.what()));
        return false;
    }

    pendingOrders_ = PlayerOrders{1, {}};
    resetTurnMessages();
    pendingDescriptions_.clear();
    selection_.star.reset();
    selection_.fleet = 1;
    currentDistanceSelectionKind_ = previousDistanceSelectionKind_ = 0;
    currentDistanceSelectionId_ = previousDistanceSelectionId_ = 0;
    rememberMapSelection(2, 1);
    warpControlFleetId_.reset();
    logisticsControlFleetId_.reset();

    scene_->setSceneRect(-galaxyConfig_.width / 2.0 - 55.0, -galaxyConfig_.height / 2.0 - 55.0,
        galaxyConfig_.width + 110.0, galaxyConfig_.height + 110.0);
    documentUpdate->commit();
    emit routeProgramContextChanged(true);
    refreshShipDesignChoices();
    refreshEmpireHistory();
    rebuildScene(false);
    view_->fitInView(scene_->sceneRect(), Qt::KeepAspectRatio);

    updateSaveWindowTitle();
    statusBar()->showMessage(QString("New galaxy: seed %1, %2 systems — %3 selected at Warp %4")
        .arg(static_cast<qulonglong>(state_.galaxySeed)).arg(static_cast<qulonglong>(state_.stars.size()))
        .arg(QString::fromStdString(state_.fleets.front().name))
        .arg(state_.fleets.front().warp));
    return true;
}

} // namespace suns
