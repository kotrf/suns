#include "host_server.hpp"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QLockFile>
#include <QTextStream>

#include <exception>
#include <limits>

namespace {
void printInvitation(const suns::NetworkInvitation& invitation, QTextStream& output)
{
    output << "Player " << invitation.player << ' ' << invitation.code << ' '
           << invitation.name.simplified() << Qt::endl;
}
}

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName("suns-host");
    QCommandLineParser parser;
    parser.setApplicationDescription("Host one Suns! campaign\n\n"
        "  suns-host init <directory> <host.suns>\n"
        "  suns-host serve <directory> [--port 8765]\n"
        "  suns-host invite <directory> <player-id>");
    parser.addHelpOption();
    const QCommandLineOption portOption({"p", "port"}, "Loopback HTTP port.", "port", "8765");
    parser.addOption(portOption);
    parser.addPositionalArgument("command", "init, serve or invite");
    parser.addPositionalArgument("directory", "The host's private campaign directory");
    parser.addPositionalArgument("source", "Host save for init, or human player ID for invite", "[source]");
    parser.process(application);

    QTextStream output(stdout);
    QTextStream errors(stderr);
    const auto fail = [&](const QString& message) {
        errors << message << Qt::endl;
        return 1;
    };
    const auto args = parser.positionalArguments();
    if (args.size() < 2) parser.showHelp(1);
    const auto& command = args[0];
    if ((command == "serve" && args.size() != 2)
        || ((command == "init" || command == "invite") && args.size() != 3)
        || (command != "serve" && command != "init" && command != "invite"))
        parser.showHelp(1);
    QDir directory(args[1]);
    if (command == "init" && !directory.exists()) QDir().mkpath(directory.absolutePath());
    if (!directory.exists()) return fail("The campaign directory could not be opened.");

    QLockFile lock(directory.filePath("campaign.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return fail("The campaign directory is in use or cannot be locked.");
    suns::HostCampaign campaign(directory.filePath("campaign.snet"));
    QString error;
    try {
        if (command == "init") {
            suns::SaveGameData save;
            if (!suns::read_save_game_file(args[2], save, error)) return fail(error);
            std::vector<suns::NetworkInvitation> invitations;
            if (!campaign.initialize(std::move(save), invitations, error)) return fail(error);
            for (const auto& invitation : invitations) printInvitation(invitation, output);
            return 0;
        }
        if (!campaign.load(error)) return fail(error);
        if (command == "invite") {
            bool ok{};
            const auto id = args[2].toUInt(&ok);
            if (!ok || !id) return fail("Enter a human player ID.");
            const auto invitation = campaign.replaceInvitation(id, error);
            if (!invitation) return fail(error);
            printInvitation(*invitation, output);
            return 0;
        }
        bool ok{};
        const auto port = parser.value(portOption).toUInt(&ok);
        if (!ok || port > std::numeric_limits<quint16>::max()) return fail("Enter a port from 0 to 65535.");
        suns::NetworkHost host(campaign);
        if (!host.listen(quint16(port), error)) return fail(error);
        output << "Listening on http://127.0.0.1:" << host.port() << Qt::endl;
        return application.exec();
    } catch (const std::exception& e) {
        return fail(QString::fromUtf8(e.what()));
    }
}
