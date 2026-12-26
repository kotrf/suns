#pragma once

#include "suns/game_state.hpp"
#include "suns/turn_processor.hpp"
#include "suns/campaign.hpp"
#include "save_game.hpp"
#include "game_session.hpp"

#include <QCheckBox>
#include <QByteArray>
#include <QComboBox>
#include <QMainWindow>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

class QCloseEvent;
class QDialog;
class QEvent;
class QGraphicsItem;
class QGraphicsScene;
class QGraphicsView;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QObject;
class QPushButton;
class QProgressBar;
class QSpinBox;
class QDockWidget;
class QTreeWidget;
class QWidget;
class QTextBrowser;

namespace suns {

class ShipDesignerDialog;
class TechnologyCatalogDialog;

// Display-only selector value. Orders still use Warp 1–10 and a gate action.
inline constexpr std::uint8_t kRouteStargateSpeed = kMaxWarp + 1;

struct RouteProgramGateOption {
    PlanetId source{}, destination{};
    QString warning;
    bool blocked{};
};

struct RouteProgramDisplayRow {
    QString destination;
    QString arrivalAction;
    std::uint8_t warp{};
    bool active{};
    QString eta;
    QString etaTooltip;
    QString fuel;
    QString fuelTooltip;
    std::optional<double> nominalFuelCost;
    bool stargate{};
};

struct RouteProgramTargetOption {
    QString label;
    int kind{};
    std::uint32_t id{};
    bool enemy{};
};

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    explicit MainWindow(GameSessionPtr session, QWidget* parent = nullptr);
    [[nodiscard]] GameSessionPtr session() const { return session_; }
    ~MainWindow() override;

    // Route-program dock API. Kept outside the main map implementation so the
    // increasingly rich fleet-program UI can evolve independently.
    [[nodiscard]] FleetId selectedFleetForRouteProgram() const;
    [[nodiscard]] std::uint8_t selectedFleetMaxWarpForRouteProgram() const;
    [[nodiscard]] std::uint8_t selectedFleetSuggestedWarpForRouteProgram() const;
    [[nodiscard]] double selectedFleetOverdriveDamageForRouteProgram(std::uint8_t warp) const;
    [[nodiscard]] std::optional<RouteProgramGateOption> selectedFleetGateOptionForRouteProgram(
        std::optional<std::size_t> leg = {}, std::optional<Position> draftCoordinates = {}) const;
    [[nodiscard]] bool selectedFleetRepeatOrdersForRouteProgram() const;
    [[nodiscard]] QString selectedFleetRouteWorkStatus() const;
    [[nodiscard]] QString selectedFleetRouteProgramEstimate() const;
    [[nodiscard]] std::vector<RouteProgramDisplayRow> selectedFleetRouteProgramRows() const;
    [[nodiscard]] std::vector<Position> selectedFleetRouteProgramPolyline() const;
    [[nodiscard]] std::vector<FleetId> availableFleetTargetsForRouteProgram() const;
    [[nodiscard]] std::vector<FleetId> availableOwnedFleetsForRouteProgram() const;
    [[nodiscard]] std::vector<FleetId> ownedFleetsAtSelectedSystem() const;
    [[nodiscard]] QString fleetSourceNameForRouteProgram(FleetId fleet, bool markProgram = false) const;
    [[nodiscard]] QString selectedSystemFleetHeading() const;
    [[nodiscard]] QString fleetTargetNameForRouteProgram(FleetId fleet) const;
    [[nodiscard]] std::vector<RouteProgramTargetOption> routeProgramTargetsAtSelectedSystem() const;
    bool selectFleetForRouteProgram(FleetId fleet);
    [[nodiscard]] QGraphicsScene* routeProgramScene() const { return scene_; }
    bool appendSelectedStarWaypoint(std::uint8_t warp, FleetArrivalAction arrivalAction, bool compareRoutes = false);
    bool appendCoordinateWaypoint(Position destination, std::uint8_t warp, FleetArrivalAction arrivalAction);
    bool startSelectedFleetWorkHere(FleetArrivalAction arrivalAction);
    void openStargateRouteDialog();
    bool appendStargateRouteStep(PlanetId source, PlanetId destination, std::uint8_t warp, bool resonant = false);
    bool appendFleetTargetWaypoint(
        FleetId targetFleet, std::uint8_t warp, FleetArrivalAction arrivalAction);
    bool beginRouteProgramMapTargetPick(bool appendWaypoint = false);
    void cancelRouteProgramMapTargetPick();
    [[nodiscard]] bool routeProgramMapTargetPickActive() const;
    [[nodiscard]] QString routeProgramMapTargetName(int kind, std::uint32_t id) const;
    bool selectRouteProgramMapTarget(int kind, std::uint32_t id);
    bool setSelectedFleetRepeatOrdersForRouteProgram(bool enabled);
    bool moveSelectedFleetRouteProgramLeg(std::size_t index, int direction);
    bool removeSelectedFleetRouteProgramLeg(std::size_t index);
    [[nodiscard]] std::optional<FleetArrivalAction> selectedFleetRouteProgramLegAction(std::size_t index) const;
    bool setSelectedFleetRouteProgramLegAction(std::size_t index, FleetArrivalAction action);
    bool setSelectedFleetRouteProgramLegWarp(std::size_t index, std::uint8_t warp);
    bool clearSelectedFleetRouteProgram();

    // Dockside cargo editor entrypoint. Implemented separately from the map UI
    // so logistics can evolve without further inflating main_window.cpp.
    void openCargoManifestDialog();
    void openMergeFleetsDialog();
    void openSplitFleetDialog();
    void openRenameFleetDialog();
    void openFleetSummaryDialog();
    void openFleetBattlePlan();
    void openColonyTemplates();
    [[nodiscard]] std::vector<ProductionTemplate> colonyTemplatesForOrders() const;
    [[nodiscard]] bool colonyPlanApplicableForOrders(const ProductionTemplate& plan) const;

    // Replace the constructor's legacy synchronous scene-selection callback
    // with a deferred rebuild. Rebuilding QGraphicsScene while Qt is still
    // delivering selectionChanged may destroy the item currently being clicked.
    void installDeferredMapSelectionHandler();

    // Responsive Full-HD layout, visual theme and map navigation controls.
    // Installed after all docks have been attached.
    void installUiPolish();

    // Frequently switched map-reading modes: physical stellar colour,
    // habitability heatmap and colony population marker size.
    void installMapDisplayModes();

    // Procedural orbital portraits, compact planet geology presentation and
    // reference material moved out of the always-visible command console.
    void installPlanetPolish();

    // Harden side-panel resizing after all command/dock content is installed.
    // Adds recovery UI and enables horizontal scrolling when narrow panels
    // cannot display a technical line without clipping it.
    void installPanelLayoutFixes();
    void installFleetOperationsPanel();
    void installStrategicOperations();
    void renderStrategicObjects();
    void installColonyWorkspace();
    void refreshColonyWorkspace();
    void setMapExpanded(bool expanded);
    void resetPanelLayout();

    // Finish the information-dashboard pass: fleet fuel/cargo gauges, distinct
    // mineral colours, popup/dialog contrast and conventional menu ordering.
    void installFleetReadabilityPolish();

    // Add a compact, recognisable fleet portrait derived from the actual ship
    // design rather than a rigid role label. Custom hull/component fits therefore
    // receive correspondingly different silhouettes.
    void installFleetPortraitPolish();

    // Add buildable mines and expose the marginal extraction benefit of the
    // next mine on the currently selected colony.
    void installMiningInfrastructure();

    // Show delayed telemetry, estimated position and commands physically in flight.
    void installCommunicationStatus();

    // Player briefing backed by typed, fog-of-war-safe core events.
    void installTurnMessages();

    // Empire research allocation and ordered technology plan.
    void installResearch();

    // Player-owned turn history, presented without exposing other empires.
    void installEmpireHistory();
    void installWormholes();
    bool queueWormholeApproach(WormholeEndpointId endpoint, bool enter);
    void installUnknownObjects();
    void installScienceSamples();
    void installExoticMaterials();
    void installVisitors();
    void refreshVisitors();
    void renderKnownVisitors();
    void startVisitorDemo(VisitorProfile profile = VisitorProfile::Freight);
    void installSurveyProbes();
    void refreshSurveyProbes();
    bool queueUnknownObjectRecovery(UnknownObjectId);
    void installInterstellarMedium();
    void installOutposts();
    void installMobileBases();
    void installOrbitalBases();
    void installTransportLines();
    void installPlanetaryEngineering();
    bool queueUnknownObjectApproach(UnknownObjectId,bool study);

    // Ordered colony build list with current costs and move controls.
    void installProductionQueue();

signals:
    void controlsChanged();
    // Editor context updates immediately, even while map redraw is deferred.
    void routeProgramContextChanged(bool resetDrafts = false);
    void routeProgramMapTargetPicked(int kind, std::uint32_t id);
    void routeProgramMapPositionPicked(double x, double y);
    void routeProgramQuickTargetRequested(int kind, std::uint32_t id);
    void routeProgramMapTargetPickChanged(bool active);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    friend struct MainWindowTestAccess;
    static constexpr int workspaceLayoutVersion = 6;
    void rebuildScene(bool planningStateChanged = true);
    void rebuildSceneForOrderEdit(std::optional<FleetId> courseFleet = {});
    void refreshAfterPanelEdit();
    void drawFleetCourses(const GameState&, const std::vector<Fleet>&);
    void finishSceneRefresh();
    void refreshDockOnContextChange(QDockWidget* dock, std::function<void()> refresh);
    void scheduleSessionRefresh(GameSession::Change change);
    [[nodiscard]] const GameState& receivedPlayerState() const;
    [[nodiscard]] QGraphicsItem* mapObjectAtViewportPosition(const QPoint& position) const;
    void queueMapSelectionRebuild();
    void refreshMapSelection();
    void showMapFleetPicker(const QVariantList& fleets, const QPoint& position, bool target, bool quick);
    void queueMapLabelRefresh();
    void refreshMapLabels();
    void updateControls(bool refreshReceivedState = true);
    [[nodiscard]] const GameState& movementPlanningPreview() const;
    [[nodiscard]] const GameState& fleetPlanningState() const;
    void refreshShipDesignChoices();
    void openShipDesigner();
    void openTechnologyCatalog();
    void openEmpireHistory();
    void queueFleetMove();
    void queueFleetLoadAll();
    void queueShipDesign();
    void queueProduction(ProductionKind kind);
    void openStationDesigner();
    void openStationDetails();
    void openGateTransit();
    void openReconnaissance();
    [[nodiscard]] std::optional<Fleet> knownFleetTarget(FleetId) const;
    void queueColonists();
    void queueColonize();
    void endTurn();
    bool newGalaxy(std::optional<GalaxyConfig> config = std::nullopt,
        std::optional<std::vector<EmpireSetup>> empires = std::nullopt);
    void newCampaign();
    void openRaceDesigner();
    void openComputerDecisions();
    void exportPlayerTurns();
    [[nodiscard]] SaveGameData campaignSnapshot() const;
    [[nodiscard]] bool installSaveMenuBootstrap();
    void saveGame();
    void saveGameAs();
    void openGame();
    bool saveGameToPath(const QString& path);
    bool loadGameFromPath(const QString& path);
    void installGame(SaveGameData loaded, const QString& path);
#ifdef SUNS_NETWORK_PLAY
    void setupNetworkControls();
    void connectToNetworkHost();
    void refreshNetworkControls();
    void showNetworkStatus();
    void openNetworkTurn(std::unique_ptr<NetworkClient> joining = {});
    void submitNetworkOrders();
    bool preserveNetworkDraft();
    bool leaveNetworkGame();
#endif
    void exportTurnOrders();
    void importTurnOrders();
    void resetTurnExchangeIdentity();
    void rotateTurnExchangeToken();
    void updateSaveWindowTitle();
    void zoomMap(double factor);
    void fitGalaxyView();
    void applyMapDisplayMode();
    void refreshPlanetPolish();
    void appendTurnMessages(const std::vector<GameEvent>& events);
    void resetTurnMessages();
    void refreshTurnMessages(bool ageOnly = false);
    void displayTurnMessage(QListWidgetItem* item, bool markRead);
    void updateTurnMessagesSummary();
    void openResearchDialog();
    void refreshResearchPanel(bool refreshReceivedState = true);
    void refreshEmpireHistory();
    void refreshWormholes();
    void renderKnownWormholes();
    void refreshUnknownObjects();
    void refreshScienceSamples();
    void refreshExoticMaterials();
    void refreshExoticMaterialControls();
    void renderKnownUnknownObjects();
    void refreshInterstellarMedium();
    void refreshOutposts();
    void renderKnownInterstellarMedium();
    void queueResearchPlan();
    void queueResearchAllocation(int percent);
    void addResearchPlanItem();
    void moveSelectedResearchPlanItem(int direction);
    void removeSelectedResearchPlanItem();
    void refreshProductionQueue();
    void refreshProductionControls();
    void moveSelectedProductionItem(int direction);
    void removeSelectedProductionItem();
    std::vector<ProductionItem> plannedProductionQueue(const Planet& planet) const;
    void rememberMapSelection(int kind, std::uint32_t id);
    bool selectWorkspaceObject(int kind, std::uint32_t id, bool refreshEditor = true);
    [[nodiscard]] QString selectedObjectDistanceSummary() const;
    [[nodiscard]] bool confirmFleetColonization(
        const Fleet& fleet, const Planet& planet, bool scheduledRoute);

    [[nodiscard]] const StarSystem* selectedStar() const;
    [[nodiscard]] const Planet* selectedPlanet() const;
    [[nodiscard]] const Fleet* selectedFleet() const;
    [[nodiscard]] const StarSystem* selectedFleetCargoStar(QString* unavailableReason = nullptr) const;
    [[nodiscard]] std::optional<Position> selectedFleetCargoLocation(QString* unavailableReason = nullptr) const;
    void refreshCargoTransferControls();
    [[nodiscard]] std::optional<Fleet> selectedFleetPlanningView() const;
    [[nodiscard]] const Fleet* selectedColonyShipAtSelectedStar() const;
    [[nodiscard]] const Planet* selectedFriendlyColonyForFleet() const;
    [[nodiscard]] QString selectedPlanetPanelSummary() const;
    [[nodiscard]] QString selectedFleetPanelSummary() const;
    [[nodiscard]] QString selectedFleetContactSummary() const;
    [[nodiscard]] const FleetFittingObservation* selectedFleetFitting() const;
    void refreshFleetCompositionTable();
    [[nodiscard]] QString fleetLocationName(Position position) const;
    void refreshFleetSummary();
    bool appendRouteWaypoint(
        Position destination,
        FleetId targetFleet,
        std::uint8_t warp,
        FleetArrivalAction arrivalAction);
    bool stageSelectedFleetRoute(
        const Fleet& fleet, MoveFleetOrder route, const QString& statusMessage);
    void stageFleetMove(MoveFleetOrder route, const QString& description);

    void appendPendingOrder(Order order, const QString& description);
    void replacePendingFleetMove(
        FleetId fleet,
        Position destination,
        std::uint8_t warp,
        FleetArrivalAction arrivalAction,
        const QString& description);

    // Controller aliases into the shared owner preserve the existing view API;
    // they never hold independent canonical state, pending orders or selection.
    GameSessionPtr session_;
    GalaxyConfig& galaxyConfig_;
    GameState& state_;
    std::uint64_t& planningRevision_;
    std::uint64_t renderedPlanningRevision_{std::uint64_t(-1)};
    std::optional<FleetId> renderedFleetSelection_;
    std::vector<QGraphicsItem*> fleetCourseItems_;
    std::uint64_t& movementPreviewRevision_;
    PlayerId& movementPreviewPlayer_;
    std::optional<GameState>& movementPreview_;
    std::uint64_t& movementPreviewBuildCount_;
    std::optional<GameState>& receivedPlayerState_;
    std::uint64_t& receivedPlayerRevision_;
    PlayerId& receivedPlayerId_;
    std::uint64_t& fleetPlanningRevision_;
    std::optional<GameState>& fleetPlanningState_;
    PlayerOrders& pendingOrders_;
    SessionMode& sessionMode_;
    std::vector<EmpireSetup>& empireSetups_;
    std::map<PlayerId, std::uint64_t>& playerTokens_;
    std::vector<PlayerOrders>& inbox_;
    std::vector<GameEvent>& campaignMessages_;
    std::uint64_t& campaignId_;
    std::uint64_t& turnToken_;
    WorkspaceSelectionContext& selection_;
    std::optional<FleetId> warpControlFleetId_;
    std::optional<FleetId> logisticsControlFleetId_;
    int& currentDistanceSelectionKind_;
    std::uint32_t& currentDistanceSelectionId_;
    int& previousDistanceSelectionKind_;
    std::uint32_t& previousDistanceSelectionId_;
    QStringList& pendingDescriptions_;
    QString& currentSavePath_;
    int mapDisplayMode_{};
    bool showSensorRanges_{true};
    bool mapSelectionRebuildPending_{};
    bool mapLabelsRefreshPending_{};
    QPointer<QMenu> mapFleetPicker_;
    bool routeProgramMapTargetPickActive_{};
    bool routeProgramAppendPickedWaypoint_{};
    bool mapDisplayApplyPending_{};
    bool planetPolishRefreshPending_{};
    bool shuttingDown_{};
    bool sessionRefreshPending_{};
    bool sessionPlanningRefresh_{};
    bool sessionPanelsRefresh_{};
    bool sessionSelectionRefresh_{};
    bool sessionMessagesRefresh_{};
    bool sessionMessageAgeRefresh_{};
    bool sessionMetadataRefresh_{};
    bool sessionDocumentRefresh_{};
    bool mapExpanded_{};
    bool mapMenuWasVisible_{};
    bool mapStatusWasVisible_{};
    Qt::WindowStates mapPreviousWindowState_;
    QByteArray mapWorkspaceState_;
    QByteArray mapWorkspaceGeometry_;
    bool saveMenuBootstrap_{installSaveMenuBootstrap()};
    std::vector<GameEvent>& turnMessages_;
    std::set<std::uint64_t>& readTurnMessageIds_;
    std::set<QString> hiddenTurnMessageClasses_;
    std::size_t hiddenTurnMessagesCount_{};
    std::optional<std::uint64_t> oldestVisibleReportTurn_;
    std::map<std::uint64_t, std::size_t> hiddenReportsByTurn_;
    struct ReportNames {
        std::map<FleetId, std::string> fleets;
        std::map<PlanetId, std::string> planets;
        std::map<ShipDesignId, std::string> designs;
        bool operator==(const ReportNames&) const = default;
    } reportNames_;
    QPointer<ShipDesignerDialog> shipDesigner_;
    QPointer<TechnologyCatalogDialog> technologyCatalog_;
    QPointer<QDialog> colonyTemplatesDialog_;

    QGraphicsScene* scene_{};
    QGraphicsView* view_{};
    QLabel* galaxyLabel_{};
    QLabel* selectionLabel_{};
    QLabel* fleetLabel_{};
    QLabel* empireLabel_{};
    QLabel* ordersLabel_{};
    QLineEdit* seedEdit_{};
    QSpinBox* starCountSpin_{};
    QSpinBox* warpSpin_{};
    QSpinBox* colonistLoadSpin_{};
    QSpinBox* arrivalReserveSpin_{};
    QComboBox* shipDesignCombo_{};
    QCheckBox* sensorRangesCheck_{};
    QPushButton* newGalaxyButton_{};
    QPushButton* fleetMoveButton_{};
    QPushButton* fleetLoadAllButton_{};
    QPushButton* designShipButton_{};
    QPushButton* buildShipButton_{};
    QPushButton* buildFactoryButton_{};
    QPushButton* buildOrbitalDockButton_{};
    QPushButton* loadColonistsButton_{};
    QPushButton* colonizeButton_{};
    QPushButton* endTurnButton_{};
#ifdef SUNS_NETWORK_PLAY
    QPushButton* networkStatusButton_{};
    QPushButton* networkOpenTurnButton_{};
#endif
    QDockWidget* turnMessagesDock_{};
    QDialog* historyDialog_{};
    QPointer<QDialog> fleetSummaryDialog_;
    QComboBox* historyMetric_{};
    QComboBox* historyScope_{};
    QComboBox* historyCompare_{};
    QComboBox* historyRange_{};
    QSpinBox* historyFirstTurn_{};
    QSpinBox* historyLastTurn_{};
    QLabel* historySummary_{};
    QWidget* historyChart_{};
    bool historyRangeInitialized_{};
    int historyScopeKind_{};
    QListWidget* turnMessagesList_{};
    QLabel* turnMessagesSummary_{};
    QComboBox* turnMessageAgeFilter_{};
    QComboBox* turnMessageTypeFilter_{};
    QComboBox* turnMessagePlanetFilter_{};
    QTextBrowser* turnMessageBody_{};
    QPushButton* turnMessageHideSimilarButton_{};
    QPushButton* turnMessageShowOnMapButton_{};
    QPushButton* turnMessageRestoreHiddenButton_{};
    QWidget* planetEnvironmentPanel_{};
    QProgressBar* planetTemperatureBar_{};
    QProgressBar* planetGravityBar_{};
    QProgressBar* planetRadiationBar_{};
    QProgressBar* planetPopulationBar_{};
    QTreeWidget* fleetCompositionTree_{};
    QDialog* researchDialog_{};
    std::uint64_t researchPanelRevision_{std::uint64_t(-1)};
    QLabel* researchSummary_{};
    QLabel* researchUnlock_{};
    QProgressBar* researchProgress_{};
    QTreeWidget* researchPlanTree_{};
    QComboBox* researchAddCombo_{};
    QPushButton* researchAddButton_{};
    QPushButton* researchMoveUpButton_{};
    QPushButton* researchMoveDownButton_{};
    QPushButton* researchRemoveButton_{};
    QSpinBox* researchAllocationSpin_{};
    QTreeWidget* productionQueueTree_{};
    QLabel* productionQueueSummary_{};
    QLabel* productionMineralDetails_{};
    QPushButton* productionMoveUpButton_{};
    QPushButton* productionMoveDownButton_{};
    QPushButton* productionRemoveButton_{};
    std::optional<PlanetId> productionQueuePlanet_;
    std::uint64_t productionQueueRevision_{std::uint64_t(-1)};
    std::optional<StarId> productionQueueStar_;
    bool productionQueueCompact_{};
    struct ProductionControlState {
        bool friendlyColony{};
        bool canTerraform{};
        bool canBuildDefenses{};
        bool orbitalRecovery{};
        std::uint64_t ruinedFactories{};
        std::uint64_t ruinedMines{};
        std::uint32_t cleanupUnits{};
        std::uint32_t upgradeFactories{}, upgradeMines{};
    } productionControls_;
};

} // namespace suns
