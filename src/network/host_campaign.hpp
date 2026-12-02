#pragma once

#include "save_game.hpp"

#include <QByteArray>
#include <QJsonObject>

namespace suns {

struct NetworkInvitation {
    PlayerId player{};
    QString name;
    QByteArray code;
};

struct NetworkOrderReceipt {
    std::uint32_t revision{};
    qint64 receivedAt{};
    bool replay{};
};

struct NetworkSubmissionResult {
    int httpStatus{};
    QString error;
    NetworkOrderReceipt receipt;
};

struct NetworkTurnPacket {
    QByteArray bytes;
    std::uint32_t ordersRevision{};
};

struct ResolvedNetworkYear {
    SaveGameData save;
    QByteArray encodedSave;
    qint64 resolvedAt{};
};

// Every accepted submission and the result of a completed year are atomic
// replacements of one file. The caller holds the campaign directory lock.
class HostCampaign {
public:
    explicit HostCampaign(QString filePath);

    bool initialize(SaveGameData save, std::vector<NetworkInvitation>& invitations, QString& error);
    bool load(QString& error);
    [[nodiscard]] std::optional<NetworkInvitation> replaceInvitation(PlayerId player, QString& error);

    [[nodiscard]] PlayerId authenticate(const QByteArray& code) const;
    [[nodiscard]] QJsonObject status(PlayerId player, const QString& notice = {}) const;
    [[nodiscard]] NetworkTurnPacket playerTurn(PlayerId player, QString& error) const;
    [[nodiscard]] NetworkSubmissionResult submit(PlayerId player, const QByteArray& bytes, std::uint32_t revision);
    [[nodiscard]] bool ready() const;
    [[nodiscard]] const SaveGameData& hostSave() const { return host_; }
    [[nodiscard]] std::vector<PlayerOrders> submittedOrders() const;
    [[nodiscard]] bool commitYear(ResolvedNetworkYear& year, QString& error);

private:
    struct OrderRecord {
        std::uint32_t revision{};
        qint64 receivedAt{};
        QByteArray bytes;
    };
    using Records = std::map<PlayerId, OrderRecord>;
    using Invites = std::map<PlayerId, QByteArray>;

    bool persist(const QByteArray& save, qint64 resolvedAt, const Invites& invites, const Records& pending,
        const Records& previous, QString& error) const;

    QString path_;
    SaveGameData host_;
    QByteArray encodedHost_;
    qint64 resolvedAt_{};
    Invites invites_;
    Records pending_;
    Records previous_; // The prior year's final receipts store digests instead of payloads.
};

[[nodiscard]] ResolvedNetworkYear resolve_network_year(SaveGameData host, std::vector<PlayerOrders> orders);

} // namespace suns
