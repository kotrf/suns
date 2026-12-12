#pragma once

#include "suns/game_state.hpp"
#include <algorithm>

namespace suns::detail {

// For numeric lookups in repeated sweeps. Unrecognized IDs have zero ratings.
const ShipComponentSpec& component_ratings(ShipComponentType type);

// Maxima are independent of stack counts and repeated designs. Avoid building
// a normalized ship list for every transmitter, receiver and candidate fleet.
template<class Rating>
double best_fleet_rating(const GameState& state, const Fleet& fleet, Rating rating)
{
    double best = 0;
    const auto consider = [&](ShipDesignId id) {
        if (const auto* design = find_ship_design(state, id))
            best = std::max(best, rating(*design));
    };
    if (fleet.ships.empty() && fleet.design) consider(fleet.design);
    for (const auto& stack : fleet.ships)
        if (stack.design && stack.count) consider(stack.design);
    return best;
}

} // namespace suns::detail
