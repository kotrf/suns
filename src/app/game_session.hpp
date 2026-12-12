#pragma once

#include "save_game.hpp"
#include "suns/campaign.hpp"
#include <QObject>
#include <QStringList>
#include <memory>
#include <set>
#include <utility>

class QDateTime;
class QLockFile;
class QTimer;

namespace suns {

class NetworkClient;

// Stable IDs only; the selected planet is resolved from its star in this game.
struct WorkspaceSelectionContext {
    std::optional<StarId> star;
    std::optional<FleetId> fleet{1};
    bool operator==(const WorkspaceSelectionContext&) const = default;
};

// Canonical document data. MainWindow is a controller/view, never its owner.
// Mutable access is confined to that controller; reference/tool views consume
// receivedState rather than authoritative host data.
class GameSession final : public QObject {
    Q_OBJECT
public:
    enum class Change { Planning, Panels, Selection, Messages, MessageAge, Metadata, Document };
    Q_ENUM(Change)
    GameSession();
    ~GameSession() override;
    const GameState& state() const { return data_.state; }
    const GameState& receivedState() const;
    const GameState& plannedState() const;
    const GameState& productionState() const;
    bool select(WorkspaceSelectionContext selection, QObject* origin = nullptr);
    const PlayerOrders& pendingOrders() const { return data_.pendingOrders; }
    const WorkspaceSelectionContext& selection() const { return data_.selection; }
    const QStringList& pendingDescriptions() const { return data_.pendingDescriptions; }
    std::uint64_t revision() const { return data_.planningRevision; }
    // Runtime document incarnation, independent of campaign IDs, turns and edits.
    std::uint64_t documentGeneration() const { return documentGeneration_; }
    SaveGameData snapshot() const;
    TurnOrderFileData pendingTurnOrders() const;

#ifdef SUNS_NETWORK_PLAY
    NetworkClient* networkClient() const { return network_.get(); }
#endif

signals:
    void changed(suns::GameSession::Change change, QObject* origin);
#ifdef SUNS_NETWORK_PLAY
    void networkChanged();
    void networkSubmissionFinished(const QDateTime& receivedAt, const QString& error);
    void networkDraftFailed(const QString& error);
#endif

private:
    friend class MainWindow;
    class DocumentUpdate {
    public:
        DocumentUpdate(const DocumentUpdate&) = delete;
        DocumentUpdate& operator=(const DocumentUpdate&) = delete;
        DocumentUpdate(DocumentUpdate&& other) noexcept
            : session_(std::exchange(other.session_, nullptr)), origin_(other.origin_) {}
        ~DocumentUpdate() { commit(); }
        void commit();
    private:
        friend class GameSession;
        DocumentUpdate(GameSession* session, QObject* origin) : session_(session), origin_(origin) {}
        GameSession* session_;
        QObject* origin_;
    };
    DocumentUpdate beginDocumentUpdate(QObject* origin);
    unsigned documentUpdateDepth_{};
    std::uint64_t documentGeneration_{};
    struct Data {
        GalaxyConfig galaxyConfig;
        GameState state;
        std::uint64_t planningRevision{};
        PlayerOrders pendingOrders{1, {}};
        SessionMode sessionMode{SessionMode::Solo};
        std::vector<EmpireSetup> empireSetups;
        std::map<PlayerId, std::uint64_t> playerTokens;
        std::vector<PlayerOrders> inbox;
        std::vector<GameEvent> campaignMessages;
        std::uint64_t campaignId{}, turnToken{};
        WorkspaceSelectionContext selection;
        int currentDistanceSelectionKind{}, previousDistanceSelectionKind{};
        std::uint32_t currentDistanceSelectionId{}, previousDistanceSelectionId{};
        QStringList pendingDescriptions;
        QString currentSavePath;
        std::vector<GameEvent> turnMessages;
        std::set<std::uint64_t> readTurnMessageIds;
        // Derived received/accepted views are shared too. Selection never
        // invalidates them; no world/year simulation is performed here.
        mutable std::uint64_t movementPreviewRevision{std::uint64_t(-1)};
        mutable PlayerId movementPreviewPlayer{};
        mutable std::optional<GameState> movementPreview;
        mutable std::uint64_t movementPreviewBuildCount{};
        mutable std::optional<GameState> receivedPlayerState;
        mutable std::uint64_t receivedPlayerRevision{std::uint64_t(-1)};
        mutable PlayerId receivedPlayerId{};
        mutable std::optional<GameState> productionState;
        mutable std::uint64_t productionRevision{std::uint64_t(-1)};
        mutable std::uint64_t fleetPlanningRevision{std::uint64_t(-1)};
        mutable std::optional<GameState> fleetPlanningState;
        mutable std::vector<PlannedBaseCargoTransfer> fleetPlanningBaseTransfers;
    } data_;
    void resetExchangeIdentity();
    void rotateTurnToken();
    void publishPlanning(Change, QObject* origin);
    void publishSelection(QObject* origin);
    void publishMetadata(QObject* origin);
    void publishMessages(QObject* origin, bool ageOnly = false);
    void replaceDocument(QObject* origin);
#ifdef SUNS_NETWORK_PLAY
    void setNetworkClient(std::unique_ptr<NetworkClient>);
    void setNetworkOrdersRevision(std::optional<std::uint32_t>);
    QString submitNetworkDraft(std::uint32_t baseRevision);
    bool lockNetworkDraft(const SaveGameData&, QString& error);
    bool saveNetworkDraft(QString& error, bool force = false);
    bool writeNetworkDraft(const TurnOrderFileData&, QString& error) const;
    QString restoreNetworkDraft(SaveGameData&, std::optional<std::uint32_t>& baseRevision) const;
    std::unique_ptr<NetworkClient> network_;
    QTimer* networkDraftTimer_{};
    std::unique_ptr<QLockFile> networkDraftLock_;
    QString networkDraftPath_;
    std::optional<std::uint32_t> networkOrdersRevision_;
    bool networkDraftDirty_{};
    bool networkReceiptUpdatesDraft_{};
#endif
    std::uint64_t publishedRevision_{};
    WorkspaceSelectionContext publishedSelection_;
    std::array<std::uint64_t, 4> publishedSelectionHistory_{};
    QString publishedMetadata_;
};
using GameSessionPtr = std::shared_ptr<GameSession>;
} // namespace suns
