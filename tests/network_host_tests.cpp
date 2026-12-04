#include "host_campaign.hpp"
#include "network_client.hpp"
#include "suns/campaign.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#ifdef SUNS_NETWORK_PLAY
#include "main_window.hpp"
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#endif

#include <iostream>
#include <stdexcept>

using namespace suns;
namespace {

void check(bool passed, const char* expected)
{
    if (!passed) throw std::runtime_error(expected);
}

template<class Predicate>
void eventually(Predicate predicate, const char* expected)
{
    QElapsedTimer deadline;
    deadline.start();
    while (!predicate() && deadline.elapsed() < 12000) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    check(predicate(), expected);
}

SaveGameData makeHostSave()
{
    SaveGameData save;
    save.mode = SessionMode::Host;
    save.campaignId = 431;
    save.galaxyConfig = galaxy_preset(GalaxySize::Tiny, GalaxyDensity::Normal, 719);
    const EmpireSetup computer{.name = "Computer", .controller = PlayerController::Computer};
    save.state = generate_campaign(save.galaxyConfig, {{"Alpha"}, {"Beta"}, computer});
    const auto tokens = new_turn_exchange_tokens(save.state, save.mode, 1);
    save.turnToken = tokens.local;
    save.playerTokens = tokens.players;
    save.pendingOrders = {1, {SetResearchAllocationOrder{17}}};
    save.pendingDescriptions = {"Local draft"};
    save.inbox = {{2, {}}};
    return save;
}

class HostProcess {
public:
    HostProcess(const QString& program, const QString& work) : program_(program), directory_(work + "/host")
    {
        const auto save = work + "/initial.suns";
        QString error;
        check(write_save_game_file(save, makeHostSave(), error), "write initial host game");
        QProcess init;
        init.start(program_, {"init", directory_, save});
        check(init.waitForFinished(12000) && init.exitCode() == 0, "initialize network host");
        for (const auto& line : init.readAllStandardOutput().split('\n')) {
            const auto parts = line.split(' ');
            if (parts.size() >= 3 && parts.front() == "Player")
                codes_.emplace(parts[1].toUInt(), parts[2]);
        }
        check(codes_.size() == 2 && code(1).size() == 64 && code(2).size() == 64,
            "distinct invitations for both human players");
        check(code(1) != code(2), "unique invitations");
    }

    ~HostProcess() { stop(); }

    void start()
    {
        const auto port = url_.isEmpty() ? 0 : QUrl(url_).port();
        process_.start(program_, {"serve", directory_, "--port", QString::number(port)});
        check(process_.waitForStarted(10000), "start suns-host");
        eventually([&] { return process_.canReadLine() || process_.state() == QProcess::NotRunning; }, "host startup");
        const auto line = process_.readLine().trimmed();
        if (!line.startsWith("Listening on "))
            throw std::runtime_error("suns-host failed to listen: " + process_.readAllStandardError().toStdString());
        url_ = QString::fromUtf8(line.sliced(13));
        check(QUrl(url_).port() > 0, "host reported its assigned port");
    }

    void stop()
    {
        if (process_.state() == QProcess::NotRunning) return;
        process_.kill();
        process_.waitForFinished(10000);
    }

    void checkExclusive() const
    {
        QProcess duplicate;
        duplicate.start(program_, {"serve", directory_, "--port", "0"});
        check(duplicate.waitForFinished(10000) && duplicate.exitCode() != 0,
            "a second process cannot serve the same campaign directory");
    }

    QString address() const { return url_; }
    QByteArray code(PlayerId player) const { return codes_.at(player); }
    QString campaignPath() const { return directory_ + "/campaign.snet"; }
private:
    QString program_, directory_, url_;
    std::map<PlayerId, QByteArray> codes_;
    QProcess process_;
};

struct Reply {
    int status{};
    QByteArray bytes;
    QByteArray ordersRevision;
    QJsonObject json() const { return QJsonDocument::fromJson(bytes).object(); }
};

QNetworkReply* send(QNetworkAccessManager& manager, const HostProcess& host, const QByteArray& code,
    const char* path, const QByteArray& orders = {}, unsigned revision = 0)
{
    QNetworkRequest request(QUrl(host.address() + QLatin1String(path)));
    if (!code.isEmpty()) request.setRawHeader("Authorization", "Bearer " + code);
    if (orders.isEmpty()) return manager.get(request);
    request.setRawHeader(kOrdersRevisionHeader, QByteArray::number(revision));
    request.setRawHeader("Content-Type", kBinaryContentType);
    return manager.put(request, orders);
}

Reply receive(QNetworkReply* reply)
{
    eventually([&] { return reply->isFinished(); }, "HTTP response");
    auto value = Reply{reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
        reply->readAll(), reply->rawHeader(kOrdersRevisionHeader)};
    reply->deleteLater();
    return value;
}

SaveGameData readTurn(const Reply& response, PlayerId player)
{
    QBuffer buffer;
    buffer.setData(response.bytes);
    buffer.open(QIODevice::ReadOnly);
    SaveGameData save;
    QString error;
    check(response.status == 200 && read_save_game(buffer, save, error), "decode private .sunsturn");
    check(save.mode == SessionMode::PlayerTurn && save.pendingOrders.player == player
        && save.state.players.size() == 1 && save.state.players.front().id == player
        && save.galaxyConfig.seed == 0 && save.playerTokens.empty() && save.inbox.empty(),
        "player snapshot keeps host state private");
    return save;
}

QByteArray encodeOrders(const SaveGameData& turn, std::optional<std::uint8_t> research = {})
{
    TurnOrderFileData packet{turn.campaignId, turn.state.turn, turn.turnToken, {turn.pendingOrders.player, {}}, {}};
    if (research) {
        packet.orders.orders.push_back(SetResearchAllocationOrder{*research});
        packet.descriptions.push_back("Research allocation");
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QString error;
    check(write_turn_orders(buffer, packet, error), "encode .sunsorders");
    return bytes;
}

QString submissionTime(const Reply& reply)
{
    const auto time = reply.json().value("receivedAt").toString();
    check(reply.status == 200 && QDateTime::fromString(time, Qt::ISODateWithMs).isValid(),
        "accepted receipt with valid timestamp");
    return time;
}

void hostRoundtrip(const QString& program)
{
    QTemporaryDir directory;
    check(directory.isValid(), "network test directory");
    HostProcess host(program, directory.path());
    host.start();
    host.checkExclusive();
    QNetworkAccessManager http;
    const auto get = [&](PlayerId player, const char* path) {
        return receive(send(http, host, host.code(player), path));
    };
    const auto put = [&](PlayerId player, const QByteArray& body, unsigned revision) {
        return receive(send(http, host, host.code(player), kNetworkOrdersPath, body, revision));
    };
    check(receive(send(http, host, {}, kNetworkTurnPath)).status == 401, "turn requires an invitation");
    check(get(1, "/api/v1/turn?player=2").status == 404 && get(1, "/campaign.snet").status == 404,
        "host save and other player endpoints are absent");
    const auto initial = get(1, kNetworkTurnPath);
    check(initial.ordersRevision == "0", "turn download includes the revision of the initial plan");
    auto first = readTurn(initial, 1);
    const auto second = readTurn(get(2, kNetworkTurnPath), 2);
    const auto start = first.state.turn;
    check(first.campaignId != 431 && first.pendingOrders.orders.empty() && second.pendingOrders.orders.empty(),
        "fresh network identity and explicit submissions");
    const auto pass = encodeOrders(second);
    check(put(1, pass, 0).status == 403, "first invitation cannot submit for second player");
    auto foreign = first;
    foreign.campaignId = 431;
    check(put(1, encodeOrders(foreign), 0).status == 409, "another campaign cannot submit");
    check(put(1, "not a Suns! packet", 0).status == 400, "invalid orders rejected");

    const auto original = encodeOrders(first, 24);
    const auto time = submissionTime(put(1, original, 0));
    host.stop();
    host.start();
    const auto restored = get(2, kNetworkStatusPath).json();
    const auto rows = restored.value("players").toArray();
    check(rows.size() == 2 && rows[0].toObject().value("receivedAt").toString() == time
        && rows[1].toObject().value("receivedAt").isNull(), "readiness and accepted timestamp survive host restart");
    check(submissionTime(put(1, original, 0)) == time, "identical retry returns the stored receipt");
    const auto replacement = encodeOrders(first, 67);
    const auto replacementTime = submissionTime(put(1, replacement, 1));
    const auto replacementTurn = get(1, kNetworkTurnPath);
    check(replacementTurn.ordersRevision == "2"
        && std::get<SetResearchAllocationOrder>(readTurn(replacementTurn, 1).pendingOrders.orders.at(0)).percent == 67,
        "turn response carries the revision of the orders it contains");
    check(put(1, original, 0).status == 409, "a delayed retry cannot roll back a newer revision");

    auto* firstFinal = send(http, host, host.code(2), kNetworkOrdersPath, pass);
    auto* repeatedFinal = send(http, host, host.code(2), kNetworkOrdersPath, pass);
    const auto finalTime = submissionTime(receive(firstFinal));
    check(submissionTime(receive(repeatedFinal)) == finalTime, "concurrent final submissions share a receipt");
    eventually([&] { return get(1, kNetworkStatusPath).json().value("year").toString().toULongLong() > start; },
        "submitted humans and Computer resolve the year");
    const auto next = readTurn(get(1, kNetworkTurnPath), 1);
    check(next.state.turn == start + 1 && next.turnToken != first.turnToken
        && next.state.players.front().technology.researchAllocationPercent == 67,
        "one new year uses the accepted replacement");
    check(readTurn(get(2, kNetworkTurnPath), 2).state.turn == start + 1, "second player gets the new year");
    check(put(1, original, 0).status == 409 && submissionTime(put(1, replacement, 1)) == replacementTime,
        "closed-year nonfinal orders reject and the final receipt is repeatable");
    host.stop();
    host.start();
    check(submissionTime(put(2, pass, 0)) == finalTime && readTurn(get(1, kNetworkTurnPath), 1).state.turn == start + 1,
        "retry after the completed year's restart does not advance the campaign");
    host.stop();
    HostCampaign saved(host.campaignPath());
    QString error;
    check(saved.load(error) && saved.hostSave().state.turn == start + 1
        && saved.hostSave().state.players[2].computer.initialized, "campaign and computer state committed");
}

void resumesBeforeResolution(const QString& program)
{
    QTemporaryDir directory;
    check(directory.isValid(), "recovery test directory");
    HostProcess host(program, directory.path());
    std::uint64_t year{};
    {
        HostCampaign accepted(host.campaignPath());
        QString error;
        check(accepted.load(error), "load campaign to stage the durable all-submitted boundary");
        year = accepted.hostSave().state.turn;
        for (const auto player : {1U, 2U}) {
            const auto packet = encodeOrders(make_player_turn(accepted.hostSave(), player));
            check(accepted.submit(player, packet, 0).httpStatus == 200, "durably accept orders without running the resolver");
        }
        check(accepted.ready() && accepted.hostSave().state.turn == year, "all orders saved before computing next year");
        auto computed = resolve_network_year(accepted.hostSave(), accepted.submittedOrders());
        const auto parkedFile = host.campaignPath() + ".saved";
        check(QFile::rename(host.campaignPath(), parkedFile) && QDir().mkpath(host.campaignPath()),
            "simulate a result that cannot be written");
        check(!accepted.commitYear(computed, error) && accepted.ready() && accepted.hostSave().state.turn == year,
            "a storage failure keeps the old year and accepted orders");
        check(QDir().rmdir(host.campaignPath()) && QFile::rename(parkedFile, host.campaignPath()),
            "restore the saved complete submission set");
    }
    host.start();
    QNetworkAccessManager http;
    eventually([&] {
        return receive(send(http, host, host.code(2), kNetworkStatusPath)).json().value("year").toString().toULongLong()
            == year + 1;
    }, "restart resolves a saved complete set of orders");
    check(readTurn(receive(send(http, host, host.code(1), kNetworkTurnPath)), 1).state.turn == year + 1,
        "recovered year is available as a personal turn");
}

#ifdef SUNS_NETWORK_PLAY
void connectWindow(MainWindow& window, const HostProcess& host, PlayerId player, bool shouldOpen = true)
{
    const auto session = window.session();
    const auto generation = session->documentGeneration();
    eventually([&] { return window.findChild<QAction*>("connectToNetworkHostAction") != nullptr; }, "File menu installed");
    auto* connect = window.findChild<QAction*>("connectToNetworkHostAction");
    check(connect != nullptr, "File menu has Connect to host");
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &window, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    timeout.start(10000);
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit*>("networkHostAddress")->setText(host.address());
        dialog->findChild<QLineEdit*>("networkInvitationCode")->setText(QString::fromLatin1(host.code(player)));
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    connect->trigger();
    if (shouldOpen) {
        check(session->networkClient() && session->pendingOrders().player == player
            && session->documentGeneration() != generation, "desktop loads its signed-in player's turn");
    } else {
        check(session->documentGeneration() == generation, "blocked connection preserves the active document");
    }
}

QString draftPath(const TurnOrderFileData& draft)
{
    const auto name = QString("network-drafts/%1-p%2-y%3.sunsorders")
        .arg(QString::number(qulonglong(draft.campaignId), 16)).arg(draft.orders.player).arg(qulonglong(draft.turn));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(name);
}

void checkPortableExport(MainWindow& window, const TurnOrderFileData& draft, const QString& path)
{
    auto* action = window.findChild<QAction*>("exportTurnOrdersAction");
    check(action != nullptr, "File menu has Export pending orders");
    QTimer::singleShot(0, &window, [&] {
        if (auto* file = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            file->selectFile(path);
            QMetaObject::invokeMethod(file, "accept", Qt::DirectConnection);
        }
    });
    action->trigger();

    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "portable export wrote an orders file");
    QDataStream stream(&file);
    quint32 magic{}, version{};
    stream >> magic >> version;
    check(magic == 0x534F5244u && version == 64, "File export uses the PBEM v64 format");
    TurnOrderFileData exported;
    QString error;
    check(read_turn_order_file(path, exported, error) && !exported.networkOrdersRevision
        && exported.descriptions == draft.descriptions && exported.turnToken == draft.turnToken,
        "portable file keeps the orders and turn identity without draft metadata");
}

template<class Choose>
void answerMessageBox(QAction& action, Choose choose)
{
    QTimer answer;
    answer.setSingleShot(true);
    bool clicked{};
    QObject::connect(&answer, &QTimer::timeout, &answer, [&] {
        if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            try {
                if (auto* button = choose(*dialog)) {
                    clicked = true;
                    button->click();
                    return;
                }
            } catch (const std::exception& e) {
                std::cerr << e.what() << '\n';
            }
            dialog->reject();
        }
    });
    answer.start(0);
    action.trigger();
    check(clicked, "the action opened its confirmation with the expected button");
}

void desktopRoundtrip(const QString& program)
{
    QTemporaryDir directory;
    check(directory.isValid(), "desktop network test directory");
    HostProcess host(program, directory.path());
    host.start();
    MainWindow first, second;
    first.installUiPolish();
    second.installUiPolish();
    connectWindow(first, host, 1);
    connectWindow(second, host, 2);
    const auto firstSession = first.session();
    const auto secondSession = second.session();
    const auto year = firstSession->state().turn;
    check(secondSession->state().turn == year && firstSession->pendingOrders().orders.empty(),
        "two desktop clients open the same planning year without an automatic pass");
    const auto home = firstSession->state().fleets.front().position;
    check(first.appendCoordinateWaypoint({home.x + 10, home.y}, 3, {}), "edit fleet route in the network client");
    auto* submitFirst = first.findChild<QAction*>("endTurnAction");
    auto* submitSecond = second.findChild<QAction*>("endTurnAction");
    auto* firstNet = firstSession->networkClient();
    auto* secondNet = secondSession->networkClient();
    check(submitFirst->text() == "Submit orders" && submitFirst->isEnabled(), "network Submit orders command");
    submitFirst->trigger();
    eventually([&] { return firstNet->status()->ordersRevision == 1; }, "desktop gets first order receipt");
    const auto signedTime = firstNet->status()->players.front().receivedAt;
    check(signedTime.isValid(), "desktop readiness shows dated acceptance");
    submitFirst->trigger();
    check(firstNet->submitting(), "repeat the unchanged plan after updating its base revision");
    eventually([&] { return !firstNet->submitting(); }, "repeat submission got its receipt");
    check(firstNet->error().isEmpty() && firstNet->status()->ordersRevision == 1
        && firstNet->status()->players.front().receivedAt == signedTime,
        "saving the new draft base does not change the order packet sent on retry");
    host.stop();
    check(first.appendCoordinateWaypoint({home.x + 20, home.y}, 3, {}), "edit unsent draft after disconnect");
    submitFirst->trigger();
    eventually([&] { return !firstNet->error().isEmpty() && !firstNet->submitting(); }, "client reports disconnected submission");
    const auto draft = firstSession->pendingTurnOrders();
    const auto secondDraftPath = draftPath(secondSession->pendingTurnOrders());
    host.start();
    connectWindow(first, host, 1);
    firstNet = firstSession->networkClient();
    check(firstNet->status()->players.front().receivedAt == signedTime
        && firstSession->pendingDescriptions() == draft.descriptions, "reconnect restores both readiness and unsent draft");

    secondNet->refresh();
    submitSecond->trigger(); // An explicit empty submission is a pass.
    eventually([&] { return firstNet->availableTurn() && secondNet->availableTurn(); }, "both clients download the committed year");
    check(firstSession->state().turn == year && firstSession->pendingDescriptions() == draft.descriptions,
        "background download keeps the open turn and unsent edits");
    first.findChild<QPushButton*>("networkOpenTurnButton")->click();
    second.findChild<QPushButton*>("networkOpenTurnButton")->click();
    check(firstSession->state().turn == year + 1 && secondSession->state().turn == year + 1,
        "both players explicitly open the next year");
    const auto path = draftPath(draft);
    TurnOrderFileData saved;
    QString error;
    check(read_turn_order_file(path, saved, error) && saved.descriptions == draft.descriptions
        && saved.networkOrdersRevision == 1, "opening a newer year leaves the previous draft and its receipt revision on disk");
    first.close();
    second.close();
    QFile::remove(path);
    QFile::remove(secondDraftPath);
}

void desktopRevisionConflict(const QString& program)
{
    QTemporaryDir directory;
    check(directory.isValid(), "revision test directory");
    HostProcess host(program, directory.path());
    host.start();
    MainWindow window;
    window.installUiPolish();
    window.installVisitors();
    connectWindow(window, host, 1);
    const auto session = window.session();
    auto* network = session->networkClient();
    auto* submit = window.findChild<QAction*>("endTurnAction");
    const auto home = session->state().fleets.front().position;
    QNetworkAccessManager http;
    const auto turn = session->snapshot();
    const auto submitFromOtherClient = [&](std::uint8_t percent, std::uint32_t revision) {
        const auto response = receive(send(http, host, host.code(1), kNetworkOrdersPath, encodeOrders(turn, percent), revision));
        check(response.status == 200, "the other client submitted its plan using the current revision");
    };
    const auto waitForRevision = [&](std::uint32_t revision) {
        network->refresh();
        eventually([&] { return network->status()->ordersRevision == revision; }, "the client received the newer host status");
    };
    const auto hostResearchPercent = [&] {
        const auto current = readTurn(receive(send(http, host, host.code(1), kNetworkTurnPath)), 1);
        return std::get<SetResearchAllocationOrder>(current.pendingOrders.orders.at(0)).percent;
    };

    check(window.appendCoordinateWaypoint({home.x + 10, home.y}, 3, {}), "edit the original revision-zero plan");
    submitFromOtherClient(67, 0);
    waitForRevision(1);
    check(session->pendingTurnOrders().networkOrdersRevision == 0, "status polling does not rebase the open draft");
    answerMessageBox(*submit, [](QMessageBox& dialog) { return dialog.button(QMessageBox::Cancel); });
    check(hostResearchPercent() == 67 && !network->submitting(), "cancel leaves the newer plan accepted on the host");

    auto* demo = window.findChild<QAction*>("visitorDemoAction");
    check(demo && window.appendCoordinateWaypoint({home.x + 20, home.y}, 3, {}), "edit just before switching to the demo");
    const auto draft = session->pendingTurnOrders();
    const auto path = draftPath(draft);
    answerMessageBox(*demo, [](QMessageBox& dialog) { return dialog.button(QMessageBox::Yes); });
    check(!session->networkClient() && session->snapshot().mode == SessionMode::Solo
        && session->state().turn == 60 && submit->isEnabled() && submit->text().startsWith("End Turn"),
        "demo detaches the network game and restores local turn processing");
    TurnOrderFileData saved;
    QString error;
    check(read_turn_order_file(path, saved, error) && saved.descriptions == draft.descriptions
        && saved.networkOrdersRevision == 0, "demo saved the newest edits and their original revision before switching");
    submit->trigger();
    check(session->state().turn == 61, "End Turn advances the local demo");

    connectWindow(window, host, 1);
    network = session->networkClient();
    check(network->status()->ordersRevision == 1 && session->pendingTurnOrders().networkOrdersRevision == 0
        && session->pendingDescriptions() == draft.descriptions, "reconnect keeps the saved draft's original revision");
    saved.networkOrdersRevision.reset();
    check(write_turn_order_file(path, saved, error), "write a pre-revision local draft");
    connectWindow(window, host, 1);
    network = session->networkClient();
    check(!session->pendingTurnOrders().networkOrdersRevision, "a legacy draft does not inherit the latest host revision");

    answerMessageBox(*submit, [](QMessageBox& dialog) { return dialog.findChild<QPushButton*>("loadHostOrders"); });
    eventually([&] { return network->availableTurn() != nullptr; }, "download an updated plan for the same year");
    auto* open = window.findChild<QPushButton*>("networkOpenTurnButton");
    check(open && open->text() == "Open host orders", "same-year download identifies the host orders");
    open->click();
    check(session->pendingTurnOrders().networkOrdersRevision == 1
        && std::get<SetResearchAllocationOrder>(session->pendingOrders().orders.at(0)).percent == 67,
        "opening the host orders replaces the stale draft and loads its revision");

    check(window.appendCoordinateWaypoint({home.x + 30, home.y}, 3, {}), "edit the freshly downloaded plan");
    submitFromOtherClient(54, 1);
    waitForRevision(2);
    answerMessageBox(*submit, [&](QMessageBox& dialog) {
        submitFromOtherClient(51, 2);
        waitForRevision(3);
        return dialog.findChild<QPushButton*>("replaceHostOrders");
    });
    eventually([&] { return !network->submitting(); }, "stale confirmation received its response");
    check(!network->error().isEmpty() && hostResearchPercent() == 51
        && session->pendingTurnOrders().networkOrdersRevision == 1,
        "confirmation is limited to the revision shown when the dialog opened");
    answerMessageBox(*submit, [](QMessageBox& dialog) { return dialog.findChild<QPushButton*>("replaceHostOrders"); });
    eventually([&] { return session->pendingTurnOrders().networkOrdersRevision == 4; }, "explicit replacement got its own receipt");
    check(hostResearchPercent() == 67 && read_turn_order_file(path, saved, error) && saved.networkOrdersRevision == 4,
        "confirmed replacement updates and saves the draft base");
    window.close();
    QFile::remove(path);
}

void desktopDraftOwnership(const QString& program)
{
    QTemporaryDir directory;
    check(directory.isValid(), "concurrent desktop test directory");
    HostProcess host(program, directory.path());
    host.start();
    MainWindow second;
    second.installUiPolish();
    connectWindow(second, host, 2);
    auto* secondNetwork = second.session()->networkClient();
    TurnOrderFileData draft;
    {
        MainWindow first;
        first.installUiPolish();
        connectWindow(first, host, 1);
        const auto session = first.session();
        const auto home = session->state().fleets.front().position;
        check(first.appendCoordinateWaypoint({home.x + 10, home.y}, 3, {}), "edit the first instance's plan");
        const auto path = draftPath(session->pendingTurnOrders());
        eventually([&] { return QFile::exists(path); }, "the first instance autosaved the route");

        connectWindow(second, host, 1, false);
        check(second.session()->networkClient() == secondNetwork && second.session()->pendingOrders().player == 2
            && second.statusBar()->currentMessage().contains("open in another Suns! session"),
            "duplicate editor is blocked while the second instance keeps its own slot");

        draft = session->pendingTurnOrders();
        checkPortableExport(first, draft, directory.filePath("portable.sunsorders"));
        TurnOrderFileData saved;
        QString error;
        check(read_turn_order_file(path, saved, error) && saved.descriptions == draft.descriptions
            && saved.networkOrdersRevision == 0, "the first instance still owns the revisioned draft");
        check(first.appendCoordinateWaypoint({home.x + 20, home.y}, 3, {}), "edit immediately before closing");
        draft = session->pendingTurnOrders();
        check(first.close(), "close preserves the final edit before releasing the draft");
    }
    connectWindow(second, host, 1);
    check(second.session()->pendingDescriptions() == draft.descriptions
        && second.session()->pendingTurnOrders().networkOrdersRevision == 0,
        "the next instance restores the most recent edits and their revision");
    second.close();
    QFile::remove(draftPath(draft));
}
#endif
} // namespace

int main(int argc, char** argv)
{
#ifdef SUNS_NETWORK_PLAY
    QApplication app(argc, argv);
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
#else
    QCoreApplication app(argc, argv);
#endif
    QStandardPaths::setTestModeEnabled(true);
    try {
        check(app.arguments().size() == 2, "suns-host executable path");
        const auto program = app.arguments()[1];
        hostRoundtrip(program);
        resumesBeforeResolution(program);
#ifdef SUNS_NETWORK_PLAY
        desktopRoundtrip(program);
        desktopRevisionConflict(program);
        desktopDraftOwnership(program);
#endif
        std::cout << "Suns! network host tests passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
