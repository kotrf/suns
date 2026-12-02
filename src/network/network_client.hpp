#pragma once

#include "network_protocol.hpp"
#include "save_game.hpp"

#include <QNetworkAccessManager>
#include <QTimer>
#include <QUrl>

class QNetworkReply;
class QJsonObject;

namespace suns {

class NetworkClient final : public QObject {
    Q_OBJECT
public:
    NetworkClient();
    ~NetworkClient() override;

    [[nodiscard]] QString connectToHost(const QString& address, const QString& invitation);
    [[nodiscard]] QString submit(const TurnOrderFileData& packet);
    void refresh();

    [[nodiscard]] const std::optional<NetworkGameStatus>& status() const { return status_; }
    [[nodiscard]] QString error() const { return error_; }
    [[nodiscard]] QString address() const { return address_.toString(); }
    [[nodiscard]] bool submitting() const;
    [[nodiscard]] const SaveGameData* availableTurn() const;
    [[nodiscard]] std::optional<SaveGameData> openAvailableTurn();

signals:
    void changed();
    void submissionFinished(const QDateTime& receivedAt, const QString& error);

private:
    enum class Request { Status, Turn, Orders };
    void request(Request operation, const QByteArray& orders = {});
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
    std::optional<SaveGameData> downloadedTurn_;
    std::uint64_t openedYear_{};
};

} // namespace suns
