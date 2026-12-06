#pragma once

#include "network_protocol.hpp"
#include "save_game.hpp"

#include <QNetworkAccessManager>
#include <QTimer>
#include <QUrl>

class QNetworkReply;
class QJsonObject;

namespace suns {

struct NetworkTurnSnapshot {
    SaveGameData save;
    std::uint32_t ordersRevision{};
};

class NetworkClient final : public QObject {
    Q_OBJECT
public:
    NetworkClient();
    ~NetworkClient() override;

    [[nodiscard]] QString connectToHost(const QString& address, const QString& invitation);
    [[nodiscard]] QString submit(TurnOrderFileData packet, std::uint32_t baseRevision);
    void refresh();
    void reloadTurn();

    [[nodiscard]] const std::optional<NetworkGameStatus>& status() const { return status_; }
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] QString address() const { return address_.toString(); }
    [[nodiscard]] bool submitting() const;
    [[nodiscard]] const NetworkTurnSnapshot* availableTurn() const;
    [[nodiscard]] std::optional<NetworkTurnSnapshot> openAvailableTurn();

signals:
    void changed();
    void submissionFinished(const QDateTime& receivedAt, quint32 ordersRevision, const QString& error);

private:
    enum class Request { Status, Turn, Orders };
    void request(Request operation, const QByteArray& orders = {}, std::uint32_t baseRevision = 0);
    void receive();
    void finish();
    void cancelRequest();
    bool applyStatus(const QJsonObject&);

    QNetworkAccessManager manager_;
    QTimer poll_;
    QNetworkReply* reply_{};
    Request operation_{Request::Status};
    QUrl address_;
    QByteArray invitation_, response_;
    bool responseTooLarge_{};
    QString error_;
    std::optional<NetworkGameStatus> status_;
    std::optional<NetworkTurnSnapshot> downloadedTurn_;
    std::uint64_t openedYear_{};
    bool reloadRequested_{};
};

} // namespace suns
