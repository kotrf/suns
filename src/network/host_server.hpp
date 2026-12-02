#pragma once

#include "host_campaign.hpp"

#include <QObject>
#include <QTcpServer>

class QThread;

namespace suns {

class NetworkHost final : public QObject {
public:
    explicit NetworkHost(HostCampaign& campaign);
    ~NetworkHost() override;

    bool listen(quint16 port, QString& error);
    quint16 port() const { return server_.serverPort(); }

private:
    void acceptConnections();
    void startResolution();
    void commitResolution();
    QString notice() const;

    HostCampaign& campaign_;
    QTcpServer server_;
    int connections_{};
    QThread* worker_{};
    std::optional<ResolvedNetworkYear> completed_;
    QString resolutionError_;
};

} // namespace suns
