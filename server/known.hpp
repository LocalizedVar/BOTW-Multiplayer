#pragma once
// What there is in the game: its chests, by their numbers on the map, and what can lie in them. Lists: tools/gen_item_names.py.
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string_view>

namespace mp::known {

inline constexpr uint32_t kChests[] = {
#include "known_chests.inc"
};
inline constexpr std::string_view kItems[] = {
#include "known_items.inc"
};
static_assert(std::is_sorted(std::begin(kItems), std::end(kItems)));

inline bool Chest(uint32_t number) { return std::binary_search(std::begin(kChests), std::end(kChests), number); }
inline bool Item(std::string_view name) { return std::binary_search(std::begin(kItems), std::end(kItems), name); }

}  // namespace mp::known
