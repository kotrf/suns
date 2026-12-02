#include "host_server.hpp"

#include "network_protocol.hpp"

#include <QDebug>
#include <QJsonDocument>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <QTimeZone>

#include <algorithm>
#include <exception>
#include <functional>
#include <memory>

namespace suns {
namespace {
constexpr qsizetype kHeaderLimit = 16 * 1024;
constexpr int kConnectionLimit = 32;
constexpr int kConnectionDeadlineMs = 30'000;

struct Request {
    QByteArray method;
    QByteArray path;
    QByteArray authorization;
    QByteArray contentType;
    QByteArray revision;
    qsizetype contentLength{};
};

struct Response {
    int status{200};
    QByteArray type{"application/json"};
    QByteArray body;
    std::optional<std::uint32_t> ordersRevision;
};

Response jsonResponse(int status, const QJsonObject& contents)
{
    return {status, "application/json", QJsonDocument(contents).toJson(QJsonDocument::Compact)};
}

Response reject(int status, const QString& error)
{
    return jsonResponse(status, {{"error", error}});
}

const char* statusReason(int status)
{
    switch (status) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 411: return "Length Required";
    case 413: return "Content Too Large";
    case 415: return "Unsupported Media Type";
    case 417: return "Expectation Failed";
    case 431: return "Request Header Fields Too Large";
    case 503: return "Service Unavailable";
    default: return "Internal Server Error";
    }
}

bool digits(const QByteArray& bytes)
{
    return !bytes.isEmpty() && std::all_of(bytes.begin(), bytes.end(), [](unsigned char ch) {
        return ch >= '0' && ch <= '9';
    });
}

std::optional<Response> parseHeader(QByteArray bytes, Request& request)
{
    const auto lines = bytes.chopped(1).split('\n');
    const auto first = lines.front().chopped(1).split(' ');
    if (!lines.front().endsWith('\r') || first.size() != 3
        || (first[2] != "HTTP/1.1" && first[2] != "HTTP/1.0"))
        return reject(400, "Expected an HTTP/1.1 request.");
    request.method = first[0];
    request.path = first[1];

    bool haveLength = false;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const auto& line = lines[i];
        const auto colon = line.indexOf(':');
        if (colon <= 0 || !line.endsWith('\r')) return reject(400, "Malformed HTTP header.");
        const auto name = line.first(colon).toLower();
        if (!std::all_of(name.begin(), name.end(), [](unsigned char ch) {
                return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-';
            })) return reject(400, "Malformed HTTP header name.");
        const auto value = line.sliced(colon + 1, line.size() - colon - 2).trimmed();
        if (std::any_of(value.begin(), value.end(), [](unsigned char ch) { return ch < 32 || ch == 127; }))
            return reject(400, "Malformed HTTP header value.");
        if (name == "transfer-encoding") return reject(400, "Send a Content-Length with the order packet.");
        if (name == "expect") return reject(417, "Send the order packet without an Expect header.");
        if (name == "content-length") {
            bool ok{};
            const auto length = value.toULongLong(&ok);
            if (haveLength || !digits(value) || !ok) return reject(400, "Invalid Content-Length.");
            if (length > kMaxNetworkOrderBytes) return reject(413, "The order packet is too large.");
            request.contentLength = qsizetype(length);
            haveLength = true;
        }
        if (name == "authorization" || name == "content-type" || name == "x-suns-orders-revision") {
            auto& field = name == "authorization" ? request.authorization
                : name == "content-type" ? request.contentType : request.revision;
            if (!field.isNull() || value.isEmpty()) return reject(400, "Invalid repeated or empty HTTP header.");
            field = value;
        }
    }
    if (request.method == "PUT" && !haveLength) return reject(411, "The order packet needs a Content-Length.");
    if (request.method != "PUT" && request.contentLength)
        return reject(400, "Only an order submission can contain a request body.");
    return {};
}

// One bounded request per connection. The loopback listener sits behind an
// HTTPS proxy for remote clients. It accepts fixed-length order packets.
class HttpConnection final : public QObject {
public:
    using Dispatch = std::function<Response(const Request&, const QByteArray&)>;
    HttpConnection(QTcpSocket* socket, Dispatch dispatch, QObject* parent)
        : QObject(parent), socket_(socket), dispatch_(std::move(dispatch))
    {
        socket_->setParent(this);
        socket_->setReadBufferSize(64 * 1024);
        connect(socket_, &QTcpSocket::disconnected, this, &QObject::deleteLater);
        connect(socket_, &QTcpSocket::readyRead, this, [this] { receive(); });
        QTimer::singleShot(kConnectionDeadlineMs, this, [this] { socket_->abort(); });
    }

    void receive()
    {
        if (responded_) return;
        buffer_ += socket_->readAll();
        if (!haveHeader_) {
            const auto end = buffer_.indexOf("\r\n\r\n");
            const auto headerBytes = end < 0 ? buffer_.size() : end + 4;
            if (headerBytes > kHeaderLimit) {
                respond(reject(431, "HTTP request headers are too large."));
                return;
            }
            if (end < 0) return;
            if (auto error = parseHeader(buffer_.first(end + 2), request_)) {
                respond(std::move(*error));
                return;
            }
            buffer_.remove(0, end + 4);
            haveHeader_ = true;
        }
        if (buffer_.size() > request_.contentLength) respond(reject(400, "Unexpected data after the HTTP request."));
        else if (buffer_.size() == request_.contentLength) respond(dispatch_(request_, buffer_));
    }

private:
    void respond(Response response)
    {
        responded_ = true;
        QByteArray header = "HTTP/1.1 " + QByteArray::number(response.status) + ' ' + statusReason(response.status);
        header += "\r\nConnection: close\r\nCache-Control: no-store\r\n";
        if (response.status == 401) header += "WWW-Authenticate: Bearer\r\n";
        header += "Content-Type: " + response.type + "\r\n";
        if (response.ordersRevision)
            header += QByteArray(kOrdersRevisionHeader) + ": " + QByteArray::number(*response.ordersRevision) + "\r\n";
        header += "Content-Length: " + QByteArray::number(response.body.size()) + "\r\n\r\n";
        socket_->write(header);
        socket_->write(response.body);
        socket_->disconnectFromHost();
    }

    QTcpSocket* socket_;
    Dispatch dispatch_;
    QByteArray buffer_;
    Request request_;
    bool haveHeader_{}, responded_{};
};
} // namespace

NetworkHost::NetworkHost(HostCampaign& campaign) : campaign_(campaign)
{
    connect(&server_, &QTcpServer::newConnection, this, [this] { acceptConnections(); });
}

NetworkHost::~NetworkHost()
{
    if (worker_) worker_->wait();
}

bool NetworkHost::listen(quint16 port, QString& error)
{
    if (!server_.listen(QHostAddress::LocalHost, port)) {
        error = server_.errorString();
        return false;
    }
    QTimer::singleShot(0, this, [this] { startResolution(); });
    return true;
}

void NetworkHost::acceptConnections()
{
    while (auto* socket = server_.nextPendingConnection()) {
        if (connections_ >= kConnectionLimit) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        ++connections_;
        auto* client = new HttpConnection(socket, [this](const Request& request, const QByteArray& bytes) {
            if (request.path != kNetworkStatusPath && request.path != kNetworkTurnPath && request.path != kNetworkOrdersPath)
                return reject(404, "Unknown Suns! network endpoint. Check the address and API version.");
            const auto player = request.authorization.startsWith("Bearer ")
                ? campaign_.authenticate(request.authorization.sliced(7)) : PlayerId{};
            if (!player) return reject(401, "Invalid invitation code for this host.");
            if (request.method == "GET" && request.path == kNetworkStatusPath)
                return jsonResponse(200, campaign_.status(player, notice()));
            if (request.method == "GET" && request.path == kNetworkTurnPath) {
                QString error;
                auto turn = campaign_.playerTurn(player, error);
                if (!turn.bytes.isEmpty()) return Response{200, kBinaryContentType, std::move(turn.bytes), turn.ordersRevision};
                qWarning().noquote() << error;
                return reject(500, "The host could not prepare your turn.");
            }
            if (request.method != "PUT" || request.path != kNetworkOrdersPath)
                return reject(405, "This operation does not support that HTTP method.");
            if (request.contentType != kBinaryContentType) return reject(415, "Expected a Suns! order packet.");
            bool ok{};
            const auto revision = request.revision.toUInt(&ok);
            if (!ok || !digits(request.revision)) return reject(400, "Missing or invalid order revision.");
            const auto result = campaign_.submit(player, bytes, revision);
            if (result.httpStatus != 200)
                return jsonResponse(result.httpStatus, {{"error", result.error}, {"status", campaign_.status(player, notice())}});
            if (campaign_.ready()) QTimer::singleShot(0, this, [this] { startResolution(); });
            return jsonResponse(200, {
                {"status", campaign_.status(player, notice())},
                {"receivedAt", QDateTime::fromMSecsSinceEpoch(result.receipt.receivedAt, QTimeZone::utc()).toString(Qt::ISODateWithMs)},
                {"revision", qint64(result.receipt.revision)},
                {"replay", result.receipt.replay},
            });
        }, this);
        connect(client, &QObject::destroyed, this, [this] { --connections_; });
        client->receive();
    }
}

QString NetworkHost::notice() const
{
    if (!resolutionError_.isEmpty()) return resolutionError_;
    if (campaign_.ready()) return "The host is calculating the next year.";
    return {};
}

void NetworkHost::startResolution()
{
    if (!campaign_.ready() || worker_ || completed_ || !resolutionError_.isEmpty()) return;
    struct Result {
        std::optional<ResolvedNetworkYear> year;
        QString error;
    };
    auto output = std::make_shared<Result>();
    worker_ = QThread::create([this, output] {
        try {
            // Complete pending orders are frozen. HTTP reads can still serve
            // the old year while the worker reads that immutable snapshot.
            output->year = resolve_network_year(campaign_.hostSave(), campaign_.submittedOrders());
        } catch (const std::exception& e) {
            output->error = QString::fromUtf8(e.what());
        }
    });
    worker_->setParent(this);
    connect(worker_, &QThread::finished, this, [this, output] {
        worker_->deleteLater();
        worker_ = nullptr;
        if (!output->year) {
            qWarning().noquote() << "Turn resolution failed." << output->error;
            resolutionError_ = "Turn resolution failed. The host retained the submitted orders.";
            return;
        }
        completed_ = std::move(output->year);
        commitResolution();
    });
    worker_->start();
}

void NetworkHost::commitResolution()
{
    QString error;
    if (!campaign_.commitYear(*completed_, error)) {
        qWarning().noquote() << error;
        resolutionError_ = "The host could not save the new year and will retry.";
        QTimer::singleShot(5000, this, [this] { commitResolution(); });
        return;
    }
    completed_.reset();
    resolutionError_.clear();
    qInfo() << "Resolved year" << campaign_.hostSave().state.turn;
}

} // namespace suns
