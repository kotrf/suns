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

void migrateSentFleetPrograms(GameState& state, PlayerId player)
{
    // Older personal snapshots could already include redacted outgoing intent.
    for (auto& fleet : state.fleets) {
        if (fleet.owner != player) continue;
        for (const auto& command : fleet.pendingCommands) {
            if (command.deliveryTurn || command.electronics || command.mobileBase || command.probe
                || command.visitor || command.orbitalBase || command.mobileGate) continue;
            state.sentFleetPrograms[{player, fleet.id}] = {1, command.program, command.task};
        }
        fleet.pendingCommands.clear();
    }
}
