#include "network_client.hpp"

#include <QBuffer>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <algorithm>
#include <limits>
#include <set>
#include <utility>

namespace suns {
namespace {
std::optional<NetworkGameStatus> parseStatus(const QJsonObject& values)
{
    NetworkGameStatus status;
    status.campaign = values.value("campaign").toString().toULongLong();
    status.year = values.value("year").toString().toULongLong();
    const auto player = values.value("player").toInteger();
    const auto revision = values.value("ordersRevision").toInteger(-1);
    if (values.value("version").toInt() != kNetworkProtocolVersion || !status.campaign || !status.year
        || player <= 0 || player > std::numeric_limits<PlayerId>::max()
        || revision < 0 || revision > std::numeric_limits<std::uint32_t>::max()
        || !values.value("acceptingOrders").isBool() || !values.value("players").isArray())
        return {};
    status.player = PlayerId(player);
    status.ordersRevision = std::uint32_t(revision);
    status.acceptingOrders = values.value("acceptingOrders").toBool();
    status.notice = values.value("notice").toString();
    const auto resolvedAt = values.value("resolvedAt");
    status.resolvedAt = QDateTime::fromString(resolvedAt.toString(), Qt::ISODateWithMs);
    if (!resolvedAt.isNull() && !status.resolvedAt.isValid()) return {};
    std::set<PlayerId> players;
    for (const auto& value : values.value("players").toArray()) {
        const auto row = value.toObject();
        const auto id = row.value("id").toInteger();
        const auto received = row.value("receivedAt");
        const auto receivedAt = QDateTime::fromString(received.toString(), Qt::ISODateWithMs);
        if (id <= 0 || id > std::numeric_limits<PlayerId>::max() || !row.value("name").isString()
            || (!received.isNull() && !receivedAt.isValid()) || !players.insert(PlayerId(id)).second)
            return {};
        status.players.push_back({PlayerId(id), row.value("name").toString(), receivedAt});
    }
    if (!players.contains(status.player)) return {};
    return status;
}
} // namespace

NetworkClient::NetworkClient()
{
    poll_.setInterval(5000);
    connect(&poll_, &QTimer::timeout, this, &NetworkClient::refresh);
}

NetworkClient::~NetworkClient()
{
    cancelRequest();
}

QString NetworkClient::connectToHost(const QString& address, const QString& invitation)
{
    const QUrl url(address.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
        || url.hasFragment() || url.hasQuery())
        return "Enter the host's HTTP or HTTPS address.";
    const bool loopback = url.host() == "localhost" || QHostAddress(url.host()).isLoopback();
    if (url.scheme() != "https" && (url.scheme() != "http" || !loopback))
        return "Use HTTPS for remote hosts. HTTP is available on loopback.";
    const auto code = invitation.trimmed().toLatin1();
    if (code.size() != 64 || std::any_of(code.begin(), code.end(), [](unsigned char ch) {
            return !(ch >= '0' && ch <= '9') && !(ch >= 'a' && ch <= 'f');
        })) return "Enter the 64-character invitation code from your host.";
    poll_.stop();
    cancelRequest();
    status_.reset();
    downloadedTurn_.reset();
    openedYear_ = 0;
    reloadRequested_ = false;
    error_.clear();
    address_ = url;
    invitation_ = code;
    refresh();
    return {};
}

QString NetworkClient::submit(TurnOrderFileData packet, std::uint32_t baseRevision)
{
    if (!status_ || !status_->acceptingOrders || status_->year != packet.turn
        || status_->campaign != packet.campaignId || status_->player != packet.orders.player)
        return "The host is no longer accepting orders for this turn.";
    if (submitting()) return "A submission is already in progress.";
    QByteArray bytes;
    QBuffer device(&bytes);
    QString error;
    // The wire packet stays unchanged on a retry after a receipt, even
    // though the saved draft's base revision may have been updated.
    packet.networkOrdersRevision.reset();
    if (!device.open(QIODevice::WriteOnly) || !write_turn_orders(device, packet, error)) return error;
    if (bytes.size() > kMaxNetworkOrderBytes) return "Your order packet exceeds the host's size limit.";
    cancelRequest();
    request(Request::Orders, bytes, baseRevision);
    emit changed();
    return {};
}

bool NetworkClient::submitting() const
{
    return reply_ && operation_ == Request::Orders;
}

const NetworkTurnSnapshot* NetworkClient::availableTurn() const
{
    return downloadedTurn_ && status_ && downloadedTurn_->save.state.turn == status_->year
        && downloadedTurn_->ordersRevision == status_->ordersRevision ? &*downloadedTurn_ : nullptr;
}

std::optional<NetworkTurnSnapshot> NetworkClient::openAvailableTurn()
{
    if (!availableTurn()) return {};
    openedYear_ = downloadedTurn_->save.state.turn;
    reloadRequested_ = false;
    auto result = std::move(downloadedTurn_);
    downloadedTurn_.reset();
    if (!poll_.isActive()) poll_.start();
    return result;
}

void NetworkClient::refresh()
{
    if (!reply_ && !address_.isEmpty()) request(Request::Status);
}

void NetworkClient::reloadTurn()
{
    if (!status_ || submitting()) return;
    cancelRequest();
    downloadedTurn_.reset();
    reloadRequested_ = true;
    request(Request::Turn);
    emit changed();
}

void NetworkClient::request(Request operation, const QByteArray& orders, std::uint32_t baseRevision)
{
    operation_ = operation;
    response_.clear();
    responseTooLarge_ = false;
    auto url = address_;
    auto path = url.path();
    while (path.endsWith('/')) path.chop(1);
    path += QLatin1String(operation == Request::Status ? kNetworkStatusPath
        : operation == Request::Turn ? kNetworkTurnPath : kNetworkOrdersPath);
    url.setPath(path);
    QNetworkRequest request(url);
    request.setTransferTimeout(15'000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Authorization", "Bearer " + invitation_);
    if (operation == Request::Orders) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, kBinaryContentType);
        request.setRawHeader(kOrdersRevisionHeader, QByteArray::number(baseRevision));
        reply_ = manager_.put(request, orders);
    } else {
        reply_ = manager_.get(request);
    }
    reply_->setReadBufferSize(64 * 1024);
    connect(reply_, &QNetworkReply::readyRead, this, &NetworkClient::receive);
    connect(reply_, &QNetworkReply::finished, this, &NetworkClient::finish);
}

void NetworkClient::receive()
{
    if (!reply_ || responseTooLarge_) return;
    const auto limit = operation_ == Request::Turn ? kMaxNetworkTurnBytes : kMaxNetworkStatusBytes;
    const auto bytes = reply_->readAll();
    if (bytes.size() > limit - response_.size()) {
        responseTooLarge_ = true;
        // Defer abort because it can emit finished synchronously.
        QTimer::singleShot(0, reply_, [reply = reply_] { reply->abort(); });
        return;
    }
    response_ += bytes;
}

void NetworkClient::cancelRequest()
{
    if (!reply_) return;
    auto* reply = std::exchange(reply_, nullptr);
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

bool NetworkClient::applyStatus(const QJsonObject& values)
{
    auto incoming = parseStatus(values);
    if (!incoming) {
        error_ = "Unsupported or invalid Suns! network status. Use a compatible host and client.";
        return false;
    }
    if (status_ && (status_->campaign != incoming->campaign || status_->player != incoming->player
        || status_->year > incoming->year)) {
        error_ = "The game on this host changed. Reconnect to open it.";
        return false;
    }
    status_ = std::move(incoming);
    if (downloadedTurn_ && std::pair{downloadedTurn_->save.state.turn, downloadedTurn_->ordersRevision}
            < std::pair{status_->year, status_->ordersRevision})
        downloadedTurn_.reset();
    return true;
}

void NetworkClient::finish()
{
    if (!reply_) return;
    // Qt closes some failed replies before emitting finished.
    if (reply_->isOpen()) receive();
    auto* reply = std::exchange(reply_, nullptr);
    reply->deleteLater();
    const auto completed = operation_;
    const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    error_.clear();
    QDateTime receivedAt;
    quint32 acceptedRevision{};
    if (responseTooLarge_) {
        error_ = "The host's response exceeds the size limit.";
    } else if (code != 200 || reply->error() != QNetworkReply::NoError) {
        const auto info = QJsonDocument::fromJson(response_).object();
        if (info.value("status").isObject()) applyStatus(info.value("status").toObject());
        if (error_.isEmpty()) error_ = info.value("error").toString();
        if (error_.isEmpty()) {
            error_ = code >= 300 && code < 400 ? "The host redirected the request. Enter its final address."
                : code ? QString("The host returned HTTP %1.").arg(code) : reply->errorString();
        }
    } else if (completed == Request::Turn) {
        QBuffer device(&response_);
        SaveGameData save;
        bool hasRevision{};
        const auto revision = reply->rawHeader(kOrdersRevisionHeader).toUInt(&hasRevision);
        if (!hasRevision) {
            error_ = "The host did not send a turn revision. Use a compatible host and client.";
        } else if (device.open(QIODevice::ReadOnly) && read_save_game(device, save, error_)) {
            if (!status_ || save.mode != SessionMode::PlayerTurn || save.campaignId != status_->campaign
                || save.pendingOrders.player != status_->player || save.state.turn < status_->year)
                error_ = "The host returned a turn for a different campaign, player, or year.";
            else downloadedTurn_ = NetworkTurnSnapshot{std::move(save), revision};
        }
    } else {
        const auto values = QJsonDocument::fromJson(response_).object();
        if (completed == Request::Status) applyStatus(values);
        else if (applyStatus(values.value("status").toObject())) {
            receivedAt = QDateTime::fromString(values.value("receivedAt").toString(), Qt::ISODateWithMs);
            const auto revision = values.value("revision").toInteger();
            if (!receivedAt.isValid() || revision <= 0 || revision > std::numeric_limits<quint32>::max())
                error_ = "The host returned an invalid order receipt.";
            else acceptedRevision = quint32(revision);
        }
    }
    response_.clear();
    if (completed == Request::Orders) emit submissionFinished(receivedAt, acceptedRevision, error_);
    if (error_.isEmpty() && status_ && !reply_) {
        if (downloadedTurn_ && !availableTurn()) request(Request::Status);
        else if ((status_->year > openedYear_ || reloadRequested_) && !availableTurn()) request(Request::Turn);
    }
    emit changed();
}

} // namespace suns
