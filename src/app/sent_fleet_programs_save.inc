constexpr quint32 kSentFleetProgramsMagic = 0x46505247u; // FPRG

void writeSentFleetPrograms(QDataStream& stream, const GameState& state)
{
    stream << kSentFleetProgramsMagic << quint32(state.sentFleetPrograms.size());
    for (const auto& [key, sent] : state.sentFleetPrograms) {
        stream << quint32(key.first) << quint32(key.second) << quint64(sent.sequence) << quint8(sent.task.has_value());
        if (sent.task) writeEnum(stream, *sent.task);
        else writeRouteProgram(stream, sent.route);
    }
    const auto writeReceipt = [&](const Fleet& fleet) {
        stream << quint32(fleet.id) << quint64(fleet.processedProgramSequence)
               << quint64(fleet.telemetry.processedProgramSequence);
        stream << quint32(fleet.pendingCommands.size());
        for (const auto& command : fleet.pendingCommands) stream << quint64(command.programSequence);
        stream << quint32(fleet.telemetryInTransit.size());
        for (const auto& packet : fleet.telemetryInTransit) stream << quint64(packet.telemetry.processedProgramSequence);
    };
    for (const auto& fleet : state.fleets) writeReceipt(fleet);
    for (const auto& loss : state.pendingFleetLossContacts) writeReceipt(loss.lastContact);
    for (const auto& transit : state.wormholeTransits) writeReceipt(transit.lastContact);
}

void readSentFleetPrograms(QDataStream& stream, GameState& state, bool playerTurn)
{
    quint32 magic{}, count{};
    stream >> magic;
    if (magic != kSentFleetProgramsMagic || !readCount(stream, count)) { markCorrupt(stream); return; }
    for (quint32 i = 0; i < count; ++i) {
        quint32 owner{}, fleet{};
        quint64 sequence{};
        quint8 task{};
        stream >> owner >> fleet >> sequence >> task;
        if (!owner || !fleet || !sequence || task > 1 || !find_player(state, owner)
            || (playerTurn && owner != state.mediumObserver)) { markCorrupt(stream); return; }
        SentFleetProgram sent;
        sent.sequence = sequence;
        if (task) {
            FleetTask value{};
            if (!readEnum(stream, value, quint8(FleetTask::RecoverSample))) return;
            sent.task = value;
        } else readRouteProgram(stream, sent.route);
        if (!state.sentFleetPrograms.emplace(std::pair{owner, fleet}, std::move(sent)).second) {
            markCorrupt(stream);
            return;
        }
    }
    const auto readReceipt = [&](Fleet& fleet) {
        quint32 id{}, packetCount{};
        quint64 processed{}, reported{}, sequence{};
        stream >> id >> processed >> reported;
        if (id != fleet.id || (playerTurn && processed != reported)
            || !readCount(stream, packetCount) || packetCount != fleet.pendingCommands.size()) {
            markCorrupt(stream);
            return;
        }
        fleet.processedProgramSequence = processed;
        fleet.telemetry.processedProgramSequence = reported;
        for (auto& command : fleet.pendingCommands) { stream >> sequence; command.programSequence = sequence; }
        if (!readCount(stream, packetCount) || packetCount != fleet.telemetryInTransit.size()) {
            markCorrupt(stream);
            return;
        }
        for (auto& packet : fleet.telemetryInTransit) {
            stream >> sequence;
            packet.telemetry.processedProgramSequence = sequence;
        }
    };
    for (auto& fleet : state.fleets) readReceipt(fleet);
    for (auto& loss : state.pendingFleetLossContacts) readReceipt(loss.lastContact);
    for (auto& transit : state.wormholeTransits) readReceipt(transit.lastContact);
}

void migrateSentFleetPrograms(GameState& state, std::optional<PlayerId> recipient)
{
    const auto restore = [&](Fleet& fleet) {
        if (!fleet.id || !find_player(state, fleet.owner) || (recipient && fleet.owner != *recipient)) return;
        const auto key = std::pair{fleet.owner, fleet.id};
        if (state.sentFleetPrograms.contains(key)) return;
        std::vector<PendingFleetCommand*> programs;
        for (auto& command : fleet.pendingCommands) {
            // Personal snapshots used zero for redacted delivery dates.
            if ((recipient && command.deliveryTurn) || command.electronics || command.mobileBase
                || command.probe || command.visitor || command.orbitalBase || command.mobileGate) continue;
            programs.push_back(&command);
        }
        // Legacy queues use delivery order. Recover the latest sender intent
        // by issue year and retain the stored order for commands from that year.
        std::stable_sort(programs.begin(), programs.end(), [](const auto* a, const auto* b) {
            return a->issuedTurn < b->issuedTurn;
        });
        std::uint64_t sequence{};
        for (auto* command : programs) command->programSequence = ++sequence;
        if (!programs.empty()) {
            const auto& last = *programs.back();
            state.sentFleetPrograms.emplace(key, SentFleetProgram{sequence, last.program, last.task});
        }
        if (recipient) fleet.pendingCommands.clear();
    };
    for (auto& fleet : state.fleets) restore(fleet);
    if (recipient) return;
    const auto restoreContact = [&](Fleet& contact) {
        if (std::none_of(state.fleets.begin(), state.fleets.end(), [&](const auto& fleet) {
                return fleet.id == contact.id && fleet.owner == contact.owner;
            })) restore(contact);
    };
    for (auto& loss : state.pendingFleetLossContacts) restoreContact(loss.lastContact);
    for (auto& transit : state.wormholeTransits) restoreContact(transit.lastContact);
}
