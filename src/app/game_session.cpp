#include "game_session.hpp"
#include "suns/communications.hpp"
#include "suns/production.hpp"
#include <algorithm>

#ifdef SUNS_NETWORK_PLAY
#include "network_client.hpp"
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QStandardPaths>
#endif

namespace suns {
GameSession::GameSession() : QObject(nullptr)
{
    data_.state = generate_campaign(data_.galaxyConfig, {{"Terrans", RacePreset::Terran}});
    resetExchangeIdentity();
#ifdef SUNS_NETWORK_PLAY
    networkDraftTimer_ = new QTimer(this);
    networkDraftTimer_->setSingleShot(true);
    networkDraftTimer_->setInterval(750);
    connect(networkDraftTimer_, &QTimer::timeout, this, [this] {
        QString error;
        if (!saveNetworkDraft(error)) emit networkDraftFailed(error);
    });
#endif
}
GameSession::~GameSession() = default;

void GameSession::resetExchangeIdentity()
{
    data_.campaignId = new_exchange_id();
    rotateTurnToken();
}
void GameSession::rotateTurnToken()
{
    auto tokens = new_turn_exchange_tokens(data_.state, data_.sessionMode, data_.pendingOrders.player);
    data_.turnToken = tokens.local;
    data_.playerTokens = std::move(tokens.players);
}

TurnOrderFileData GameSession::pendingTurnOrders() const
{
    TurnOrderFileData packet{data_.campaignId, data_.state.turn, data_.turnToken, data_.pendingOrders, data_.pendingDescriptions};
#ifdef SUNS_NETWORK_PLAY
    packet.networkOrdersRevision = networkOrdersRevision_;
#endif
    return packet;
}

#ifdef SUNS_NETWORK_PLAY
namespace {
QString networkDraftPath(std::uint64_t campaign, PlayerId player, std::uint64_t year)
{
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (directory.isEmpty()) return {};
    return QDir(directory).filePath(QString("network-drafts/%1-p%2-y%3.sunsorders")
        .arg(QString::number(qulonglong(campaign), 16)).arg(player).arg(qulonglong(year)));
}
}

void GameSession::setNetworkClient(std::unique_ptr<NetworkClient> network)
{
    networkDraftTimer_->stop();
    networkDraftDirty_ = false;
    setNetworkOrdersRevision({});
    network_ = std::move(network);
    if (network_) {
        connect(network_.get(), &NetworkClient::changed, this, &GameSession::networkChanged);
        connect(network_.get(), &NetworkClient::submissionFinished, this,
            [this](const QDateTime& receivedAt, quint32 revision, const QString& error) {
                QString draftError;
                if (std::exchange(networkReceiptUpdatesDraft_, false) && error.isEmpty()) {
                    networkOrdersRevision_ = revision;
                    networkDraftDirty_ = true;
                    saveNetworkDraft(draftError);
                }
                emit networkSubmissionFinished(receivedAt, error);
                if (!draftError.isEmpty()) emit networkDraftFailed(draftError);
            });
    } else {
        networkDraftLock_.reset();
        networkDraftPath_.clear();
    }
    emit networkChanged();
}

void GameSession::setNetworkOrdersRevision(std::optional<std::uint32_t> revision)
{
    networkOrdersRevision_ = revision;
    networkReceiptUpdatesDraft_ = false; // A receipt for the replaced plan cannot rebase this one.
}

QString GameSession::submitNetworkDraft(std::uint32_t baseRevision)
{
    const auto error = network_->submit(pendingTurnOrders(), baseRevision);
    if (error.isEmpty()) networkReceiptUpdatesDraft_ = true;
    return error;
}

bool GameSession::lockNetworkDraft(const SaveGameData& turn, QString& error)
{
    const auto path = networkDraftPath(turn.campaignId, turn.pendingOrders.player, turn.state.turn);
    if (path == networkDraftPath_ && networkDraftLock_) return true;
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) {
        error = "Could not create the local network drafts directory.";
        return false;
    }
    auto lock = std::make_unique<QLockFile>(path + ".lock");
    lock->setStaleLockTime(0); // A live editor may hold the turn for days.
    if (!lock->tryLock(0)) {
        error = lock->error() == QLockFile::LockFailedError
            ? "This network draft is open in another Suns! session. Close that session and try again."
            : "Could not lock the local network draft.";
        return false;
    }
    networkDraftLock_ = std::move(lock);
    networkDraftPath_ = path;
    return true;
}

bool GameSession::saveNetworkDraft(QString& error, bool force)
{
    if (!network_ || data_.sessionMode != SessionMode::PlayerTurn || (!force && !networkDraftDirty_))
        return true;
    if (!writeNetworkDraft(pendingTurnOrders(), error)) return false;
    networkDraftTimer_->stop();
    networkDraftDirty_ = false;
    return true;
}

bool GameSession::writeNetworkDraft(const TurnOrderFileData& packet, QString& error) const
{
    const auto path = networkDraftPath(packet.campaignId, packet.orders.player, packet.turn);
    if (!networkDraftLock_ || path != networkDraftPath_) {
        error = "Could not save the network draft for the open turn.";
        return false;
    }
    return write_turn_order_file(path, packet, error);
}

QString GameSession::restoreNetworkDraft(SaveGameData& turn, std::optional<std::uint32_t>& baseRevision) const
{
    if (!QFileInfo::exists(networkDraftPath_)) return {};
    TurnOrderFileData draft;
    QString error;
    if (!read_turn_order_file(networkDraftPath_, draft, error)) return error;
    if (draft.campaignId != turn.campaignId || draft.turn != turn.state.turn
        || draft.turnToken != turn.turnToken || draft.orders.player != turn.pendingOrders.player)
        return "The local draft belongs to a different campaign snapshot.";
    turn.pendingOrders = std::move(draft.orders);
    turn.pendingDescriptions = std::move(draft.descriptions);
    baseRevision = draft.networkOrdersRevision;
    return {};
}
#endif

SaveGameData GameSession::snapshot() const
{
    SaveGameData save;
    save.campaignId = data_.campaignId;
    save.turnToken = data_.turnToken;
    save.galaxyConfig = data_.galaxyConfig;
    save.state = data_.state;
    save.pendingOrders = data_.pendingOrders;
    save.pendingDescriptions = data_.pendingDescriptions;
    save.mode = data_.sessionMode;
    save.playerTokens = data_.playerTokens;
    save.inbox = data_.inbox;
    save.strategicMessages = data_.sessionMode == SessionMode::Host ? data_.campaignMessages : data_.turnMessages;
    return save;
}
const GameState& GameSession::receivedState() const
{
    if (!data_.receivedPlayerState || data_.receivedPlayerRevision != data_.planningRevision
        || data_.receivedPlayerId != data_.pendingOrders.player || data_.receivedPlayerState->turn != data_.state.turn) {
        data_.receivedPlayerState = make_player_view(data_.state, data_.pendingOrders.player).state;
        data_.productionState.reset();
        data_.receivedPlayerRevision = data_.planningRevision;
        data_.receivedPlayerId = data_.pendingOrders.player;
    }
    return *data_.receivedPlayerState;
}
const GameState& GameSession::productionState() const
{
    // Production and Research use the same ordered replay. Start from the
    // received snapshot because replaying on plannedState would apply cargo twice.
    const auto& received = receivedState();
    if (!data_.productionState || data_.productionRevision != data_.planningRevision) {
        data_.productionState = planned_production_state(received, data_.pendingOrders);
        data_.productionRevision = data_.planningRevision;
    }
    return *data_.productionState;
}
const GameState& GameSession::plannedState() const
{
    if (!data_.fleetPlanningState || data_.fleetPlanningRevision != data_.planningRevision) {
        auto received = receivedState();
        for (auto& fleet : received.fleets) {
            if (fleet.owner != data_.pendingOrders.player) continue;
            if (data_.sessionMode == SessionMode::PlayerTurn) {
                if (const auto* sent = unconfirmed_fleet_program(received, fleet))
                    fleet.pendingCommands.push_back({.program = sent->route, .task = sent->task});
                continue;
            }
            const auto original = std::find_if(data_.state.fleets.begin(), data_.state.fleets.end(),
                [&](const auto& candidate) { return candidate.id == fleet.id; });
            if (original != data_.state.fleets.end() && original->owner == data_.pendingOrders.player)
                fleet.pendingCommands = original->pendingCommands; // Sent owner intent, never live physical manifests.
        }
        data_.fleetPlanningState = projected_cargo_order_state(std::move(received),data_.pendingOrders,&data_.fleetPlanningBaseTransfers);
        auto& planned = *data_.fleetPlanningState;
        std::vector<std::pair<std::size_t, FleetTelemetry>> telemetry;
        {
            // All queries see the same finished plan. Install the derived
            // manifests afterwards so the communications scope is immutable.
            const CommunicationQueryScope communicationScope(planned);
            for (std::size_t index = 0; index < planned.fleets.size(); ++index) {
                const auto& fleet = planned.fleets[index];
                if (fleet.owner != data_.pendingOrders.player || fleet_telemetry_age(planned, fleet) != 0
                    || !fleet_has_instant_link(planned, fleet)) continue;
                auto current = fleet;
                current.telemetry = {};
                telemetry.emplace_back(index, confirmed_fleet_telemetry(planned, current));
            }
        }
        for (auto& [index, manifest] : telemetry)
            planned.fleets[index].telemetry = std::move(manifest);
        data_.fleetPlanningRevision = data_.planningRevision;
    }
    return *data_.fleetPlanningState;
}
bool GameSession::select(WorkspaceSelectionContext value, QObject* origin)
{
    if (value.star && value.star != data_.selection.star && !find_star(data_.state, *value.star)) return false;
    if (value.fleet && value.fleet != data_.selection.fleet) {
        const auto& planned = plannedState();
        const auto missing = missing_fleet_contacts(data_.state, data_.pendingOrders.player);
        if (std::none_of(planned.fleets.begin(), planned.fleets.end(), [&](const auto& f) { return f.id == *value.fleet; })
            && std::none_of(missing.begin(), missing.end(), [&](const auto& f) { return f.id == *value.fleet; })) return false;
    }
    const auto remember = [&](int kind, std::uint32_t id) {
        if (kind == data_.currentDistanceSelectionKind && id == data_.currentDistanceSelectionId) return;
        data_.previousDistanceSelectionKind = data_.currentDistanceSelectionKind;
        data_.previousDistanceSelectionId = data_.currentDistanceSelectionId;
        data_.currentDistanceSelectionKind = kind; data_.currentDistanceSelectionId = id;
    };
    if (value.fleet && value.fleet != data_.selection.fleet) remember(2, *value.fleet);
    else if (value.star && value.star != data_.selection.star) remember(1, *value.star);
    data_.selection = value;
    publishSelection(origin);
    return true;
}
void GameSession::publishPlanning(Change change, QObject* origin)
{
    if (documentUpdateDepth_) return;
    if (publishedRevision_ != data_.planningRevision) {
        publishedRevision_ = data_.planningRevision;
#ifdef SUNS_NETWORK_PLAY
        if (change != Change::Document && network_ && data_.sessionMode == SessionMode::PlayerTurn) {
            networkDraftDirty_ = true;
            networkDraftTimer_->start();
        }
#endif
        emit changed(change, origin);
    }
    publishSelection(origin);
    publishMetadata(origin);
}
void GameSession::publishSelection(QObject* origin)
{
    if (documentUpdateDepth_) return;
    const std::array<std::uint64_t, 4> history{std::uint64_t(data_.currentDistanceSelectionKind), data_.currentDistanceSelectionId,
        std::uint64_t(data_.previousDistanceSelectionKind), data_.previousDistanceSelectionId};
    if (publishedSelection_ == data_.selection && publishedSelectionHistory_ == history) return;
    publishedSelection_ = data_.selection;
    publishedSelectionHistory_ = history;
    emit changed(Change::Selection, origin);
}
void GameSession::publishMetadata(QObject* origin)
{
    if (documentUpdateDepth_) return;
    // Small document/header fields only, not a hash/copy of the campaign.
    auto stamp = QString("%1/%2/%3/%4/%5/%6/%7/%8/")
        .arg(qulonglong(data_.campaignId)).arg(qulonglong(data_.turnToken))
        .arg(qulonglong(data_.state.turn)).arg(int(data_.sessionMode))
        .arg(data_.pendingOrders.player).arg(qulonglong(data_.inbox.size()))
        .arg(qulonglong(data_.playerTokens.size())).arg(data_.currentSavePath);
    for (const auto& orders : data_.inbox) stamp += QString("%1:%2;").arg(orders.player).arg(qulonglong(orders.orders.size()));
    if (stamp == publishedMetadata_) return;
    publishedMetadata_ = std::move(stamp);
    emit changed(Change::Metadata, origin);
}
void GameSession::publishMessages(QObject* origin, bool ageOnly)
{
    if (!documentUpdateDepth_) emit changed(ageOnly ? Change::MessageAge : Change::Messages, origin);
}
GameSession::DocumentUpdate GameSession::beginDocumentUpdate(QObject* origin)
{
    ++documentUpdateDepth_;
    return DocumentUpdate(this, origin);
}
void GameSession::DocumentUpdate::commit()
{
    auto* session = std::exchange(session_, nullptr);
    if (session && --session->documentUpdateDepth_ == 0) session->replaceDocument(origin_);
}
void GameSession::replaceDocument(QObject* origin)
{
    ++documentGeneration_; // Even reopening the same file invalidates its old editor drafts.
    ++data_.planningRevision; // Receivers may immediately query the replacement's received view.
    publishPlanning(Change::Document, origin);
}
} // namespace suns
