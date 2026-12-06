#include "host_campaign.hpp"

#include "network_protocol.hpp"
#include "suns/computer_player.hpp"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTimeZone>

#include <limits>
#include <stdexcept>
#include <utility>

namespace suns {
namespace {
constexpr quint32 kHostFileMagic = 0x534E4554; // SNET
constexpr quint32 kHostFileVersion = 1;
constexpr qsizetype kInvitationLength = 64;
constexpr qsizetype kDigestLength = 32;

QByteArray digest(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

bool equalDigest(const QByteArray& left, const QByteArray& right)
{
    if (left.size() != kDigestLength || right.size() != kDigestLength) return false;
    unsigned difference = 0;
    for (qsizetype i = 0; i < kDigestLength; ++i)
        difference |= static_cast<unsigned char>(left[i]) ^ static_cast<unsigned char>(right[i]);
    return difference == 0;
}

NetworkInvitation makeInvitation(const Player& player)
{
    QByteArray secret;
    for (int i = 0; i < 8; ++i) {
        const auto word = QRandomGenerator::system()->generate();
        secret.append(reinterpret_cast<const char*>(&word), sizeof(word));
    }
    return {player.id, QString::fromStdString(player.name), secret.toHex()};
}

QString timestamp(qint64 msecs)
{
    return QDateTime::fromMSecsSinceEpoch(msecs, QTimeZone::utc()).toString(Qt::ISODateWithMs);
}

QByteArray encodeSave(const SaveGameData& save, QString& error)
{
    QByteArray bytes;
    QBuffer device(&bytes);
    if (!device.open(QIODevice::WriteOnly) || !write_save_game(device, save, error)) return {};
    if (bytes.size() > kMaxNetworkTurnBytes) {
        error = "The save exceeds the network host's save size limit.";
        return {};
    }
    return bytes;
}

bool decodeOrders(const QByteArray& bytes, TurnOrderFileData& packet, QString& error)
{
    QBuffer device;
    device.setData(bytes);
    return device.open(QIODevice::ReadOnly) && read_turn_orders(device, packet, error);
}

void rotateHostTokens(SaveGameData& save)
{
    auto tokens = new_turn_exchange_tokens(save.state, SessionMode::Host, save.pendingOrders.player);
    save.turnToken = tokens.local;
    save.playerTokens = std::move(tokens.players);
}
} // namespace

HostCampaign::HostCampaign(QString filePath) : path_(std::move(filePath)) {}

bool HostCampaign::initialize(SaveGameData save, std::vector<NetworkInvitation>& invitations, QString& error)
{
    if (QFile::exists(path_)) {
        error = "This directory already contains a network campaign.";
        return false;
    }
    if (save.mode != SessionMode::Host || !save.state.turn || save.playerTokens.empty()) {
        error = "Initialization needs a Suns! host save with at least one human player.";
        return false;
    }
    // Imported planning data is a draft. Network submissions start at the
    // imported year with fresh campaign and player identities.
    save.campaignId = new_exchange_id();
    save.pendingOrders.orders.clear();
    save.pendingDescriptions.clear();
    save.inbox.clear();
    rotateHostTokens(save);
    auto encoded = encodeSave(save, error);
    if (encoded.isEmpty()) return false;

    Invites invites;
    std::vector<NetworkInvitation> created;
    for (const auto& player : save.state.players) {
        if (player.controller != PlayerController::Human) continue;
        auto invitation = makeInvitation(player);
        invites.emplace(player.id, digest(invitation.code));
        created.push_back(std::move(invitation));
    }
    if (!persist(encoded, 0, invites, {}, {}, error)) return false;
    host_ = std::move(save);
    encodedHost_ = std::move(encoded);
    invites_ = std::move(invites);
    invitations = std::move(created);
    return true;
}

bool HostCampaign::persist(const QByteArray& save, qint64 resolvedAt, const Invites& invites,
    const Records& pending, const Records& previous, QString& error) const
{
    error.clear();
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
#ifdef Q_OS_UNIX
    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
        error = file.errorString();
        return false;
    }
#endif
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_4);
    stream << kHostFileMagic << kHostFileVersion << resolvedAt << save;
    stream << quint32(invites.size());
    for (const auto& [player, hash] : invites) stream << quint32(player) << hash;
    for (const auto* records : {&pending, &previous}) {
        stream << quint32(records->size());
        for (const auto& [player, record] : *records)
            stream << quint32(player) << quint32(record.revision) << record.receivedAt << record.bytes;
    }
    if (stream.status() != QDataStream::Ok || !file.commit()) {
        error = QString("Cannot save the network campaign: %1").arg(file.errorString());
        return false;
    }
    return true;
}

bool HostCampaign::load(QString& error)
{
    QFile file(path_);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QString("Cannot open network campaign %1: %2").arg(path_, file.errorString());
        return false;
    }
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_6_4);
    const auto invalid = [&] {
        error = "The network campaign is damaged or uses an unsupported host format.";
        return false;
    };
    quint32 magic{}, version{};
    qint64 resolvedAt{};
    QByteArray encoded;
    stream >> magic >> version;
    if (magic != kHostFileMagic || version != kHostFileVersion) return invalid();
    stream >> resolvedAt >> encoded;
    if (stream.status() != QDataStream::Ok || resolvedAt < 0 || encoded.isEmpty()
        || encoded.size() > kMaxNetworkTurnBytes) return invalid();

    SaveGameData host;
    QBuffer device(&encoded);
    if (!device.open(QIODevice::ReadOnly) || !read_save_game(device, host, error)) return false;
    if (host.mode != SessionMode::Host || !host.state.turn || host.playerTokens.empty() || !host.pendingOrders.orders.empty()
        || !host.inbox.empty()) return invalid();
    Invites invites;
    quint32 count{};
    stream >> count;
    if (count != host.playerTokens.size()) return invalid();
    for (quint32 i = 0; i < count; ++i) {
        quint32 player{};
        QByteArray hash;
        stream >> player >> hash;
        if (hash.size() != kDigestLength || !host.playerTokens.contains(player)
            || !invites.emplace(player, std::move(hash)).second) return invalid();
    }
    Records pending;
    Records previous;
    for (auto* records : {&pending, &previous}) {
        stream >> count;
        if (count > invites.size()) return invalid();
        for (quint32 i = 0; i < count; ++i) {
            quint32 player{}, revision{};
            OrderRecord record;
            stream >> player >> revision >> record.receivedAt >> record.bytes;
            record.revision = revision;
            if (stream.status() != QDataStream::Ok || !invites.contains(player)
                || !revision || record.receivedAt <= 0) return invalid();
            if (records == &pending) {
                TurnOrderFileData packet;
                if (record.bytes.size() > kMaxNetworkOrderBytes || !decodeOrders(record.bytes, packet, error)
                    || !validate_turn_submission(host, packet, player).isEmpty()) return invalid();
            } else if (record.bytes.size() != kDigestLength) {
                return invalid();
            }
            if (!records->emplace(player, std::move(record)).second) return invalid();
        }
    }
    if (stream.status() != QDataStream::Ok || !stream.atEnd()
        || (resolvedAt ? previous.size() != invites.size() : !previous.empty())) return invalid();
    host_ = std::move(host);
    encodedHost_ = std::move(encoded);
    resolvedAt_ = resolvedAt;
    invites_ = std::move(invites);
    pending_ = std::move(pending);
    previous_ = std::move(previous);
    return true;
}

std::optional<NetworkInvitation> HostCampaign::replaceInvitation(PlayerId player, QString& error)
{
    if (!invites_.contains(player)) {
        error = "Choose a human player in this network campaign.";
        return {};
    }
    const auto invitation = makeInvitation(*find_player(host_.state, player));
    auto invites = invites_;
    invites.at(player) = digest(invitation.code);
    if (!persist(encodedHost_, resolvedAt_, invites, pending_, previous_, error)) return {};
    invites_ = std::move(invites);
    return invitation;
}

PlayerId HostCampaign::authenticate(const QByteArray& code) const
{
    if (code.size() != kInvitationLength) return 0;
    const auto hash = digest(code);
    PlayerId match{};
    for (const auto& [id, expected] : invites_)
        if (equalDigest(hash, expected)) match = id;
    return match;
}

QJsonObject HostCampaign::status(PlayerId player, const QString& notice) const
{
    QJsonArray players;
    for (const auto& empire : host_.state.players) {
        if (empire.controller != PlayerController::Human) continue;
        const auto received = pending_.find(empire.id);
        players.push_back(QJsonObject{
            {"id", qint64(empire.id)},
            {"name", QString::fromStdString(empire.name)},
            {"receivedAt", received == pending_.end() ? QJsonValue::Null : QJsonValue(timestamp(received->second.receivedAt))},
        });
    }
    const auto own = pending_.find(player);
    return {
        {"version", kNetworkProtocolVersion},
        {"campaign", QString::number(qulonglong(host_.campaignId))},
        {"year", QString::number(qulonglong(host_.state.turn))},
        {"player", qint64(player)},
        {"ordersRevision", own == pending_.end() ? 0 : qint64(own->second.revision)},
        {"resolvedAt", resolvedAt_ ? QJsonValue(timestamp(resolvedAt_)) : QJsonValue::Null},
        {"acceptingOrders", !ready()},
        {"notice", notice},
        {"players", players},
    };
}

NetworkTurnPacket HostCampaign::playerTurn(PlayerId player, QString& error) const
{
    auto save = make_player_turn(host_, player);
    std::uint32_t revision{};
    if (const auto accepted = pending_.find(player); accepted != pending_.end()) {
        TurnOrderFileData packet;
        if (!decodeOrders(accepted->second.bytes, packet, error)) return {};
        save.pendingOrders = std::move(packet.orders);
        save.pendingDescriptions = std::move(packet.descriptions);
        revision = accepted->second.revision;
    }
    return {encodeSave(save, error), revision};
}

bool HostCampaign::ready() const
{
    return !invites_.empty() && pending_.size() == invites_.size();
}

NetworkSubmissionResult HostCampaign::submit(PlayerId player, const QByteArray& bytes, std::uint32_t revision)
{
    TurnOrderFileData packet;
    QString error;
    if (bytes.isEmpty() || bytes.size() > kMaxNetworkOrderBytes)
        return {400, "The order packet has an invalid size.", {}};
    if (!decodeOrders(bytes, packet, error)) return {400, error, {}};
    if (packet.orders.player != player)
        return {403, "This invitation cannot submit orders for another player.", {}};

    // A lost response may be retried after the year committed, including
    // after a restart. Return the original final receipt without a new write.
    if (packet.campaignId == host_.campaignId && packet.turn == host_.state.turn - 1) {
        if (const auto previous = previous_.find(player); previous != previous_.end()
            && equalDigest(digest(bytes), previous->second.bytes)) {
            return {200, {}, {previous->second.revision, previous->second.receivedAt, true}};
        }
    }
    if (const auto reason = validate_turn_submission(host_, packet, player); !reason.isEmpty())
        return {409, reason, {}};
    const auto existing = pending_.find(player);
    if (existing != pending_.end() && existing->second.bytes == bytes)
        return {200, {}, {existing->second.revision, existing->second.receivedAt, true}};
    if (ready()) return {409, "This year's orders are locked for resolution.", {}};
    const auto currentRevision = existing == pending_.end() ? 0 : existing->second.revision;
    if (revision != currentRevision)
        return {409, "An updated submission is already on the host. Review it before replacing.", {}};
    if (currentRevision == std::numeric_limits<std::uint32_t>::max())
        return {409, "This submission cannot be revised again this year.", {}};
    const auto when = QDateTime::currentMSecsSinceEpoch();
    auto pending = pending_;
    pending.insert_or_assign(player, OrderRecord{currentRevision + 1, when, bytes});
    if (!persist(encodedHost_, resolvedAt_, invites_, pending, previous_, error)) {
        qWarning().noquote() << error;
        return {503, "The host could not save your submission. Try again.", {}};
    }
    pending_ = std::move(pending);
    return {200, {}, {currentRevision + 1, when, false}};
}

std::vector<PlayerOrders> HostCampaign::submittedOrders() const
{
    std::vector<PlayerOrders> submissions;
    submissions.reserve(pending_.size());
    for (const auto& [player, record] : pending_) {
        TurnOrderFileData packet;
        QString error;
        if (!decodeOrders(record.bytes, packet, error))
            throw std::runtime_error(error.toStdString());
        submissions.push_back(std::move(packet.orders));
    }
    return submissions;
}

bool HostCampaign::commitYear(ResolvedNetworkYear& year, QString& error)
{
    Records previous;
    for (const auto& [player, record] : pending_)
        previous.emplace(player, OrderRecord{record.revision, record.receivedAt, digest(record.bytes)});
    if (!persist(year.encodedSave, year.resolvedAt, invites_, {}, previous, error)) return false;
    host_ = std::move(year.save);
    encodedHost_ = std::move(year.encodedSave);
    resolvedAt_ = year.resolvedAt;
    previous_ = std::move(previous);
    pending_.clear();
    return true;
}

ResolvedNetworkYear resolve_network_year(SaveGameData host, std::vector<PlayerOrders> orders)
{
    auto result = resolve_controlled_campaign_turn(host.state, std::move(orders));
    host.state = std::move(result.state);
    host.strategicMessages.insert(host.strategicMessages.end(), result.events.begin(), result.events.end());
    rotateHostTokens(host);
    QString error;
    auto encoded = encodeSave(host, error);
    if (encoded.isEmpty()) throw std::runtime_error(error.toStdString());
    return {std::move(host), std::move(encoded), QDateTime::currentMSecsSinceEpoch()};
}

} // namespace suns
