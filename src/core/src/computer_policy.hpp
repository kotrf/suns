#pragma once

#include "suns/computer_player.hpp"

namespace suns::computer_detail {
bool idle(const Fleet&);
bool confirmed_idle(const Fleet&, std::uint64_t issuedTurn);
void budget_initial_depot_service(const GameState&, Fleet&);
double leg_fuel(const GameState&, const Fleet&, Position);
bool transport_reserved(const PlayerView&, const ComputerTurnPlan&, FleetId);
void plan_transport_lines(const PlayerView&, ComputerTurnPlan&, std::string&);
const Planet* colony_at(const GameState&, PlayerId, Position);
std::optional<std::uint8_t> route_warp(const GameState&, Fleet, const std::vector<Position>&);
std::uint64_t review_turn(const GameState&, const Fleet&);
void explain(std::string&, const std::string&);
bool military_fleet(const GameState&, const Fleet&);
bool hostile_intel(const PlayerView&);
bool colony_threatened(const PlayerView&, Position);
// A defensive beam must reach the initial one-unit gap and damage hulls.
inline double defensive_beam_score(const ShipComponentSpec& beam)
{
    return beam.shieldOnly || !beam.weaponRange ? 0 : beam.weaponPower * (1 + 0.2 * beam.weaponRange);
}
std::optional<ShipDesign> guard_design(const GameState&, const Planet&);
void plan_military(const PlayerView&, ComputerTurnPlan&, std::string&);
void plan_battle_plans(const PlayerView&, PlayerOrders&);
std::optional<GateFleetOrder> gate_staging_order(
    const GameState&, const Fleet&, Position target, bool requireRefueling = false, const PlayerOrders* pending = nullptr);
void plan_gate_construction(const PlayerView&, ComputerTurnPlan&, std::string&);
void plan_native_civilization(const PlayerView&, ComputerTurnPlan&, std::string&);
} // namespace suns::computer_detail
