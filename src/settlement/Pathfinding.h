#pragma once

#include "settlement/LocalTypes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace olam
{

    class ConstructionState;
    class SettlementMap;

    // Walking on the local map (Phase 4C). Walkers step between the four neighbours of a tile. Deep water (creeks,
    // rivers, lakes, ocean) cannot be entered; brooks, marshes and seasonal beds can be waded. A completed wall
    // blocks the edge it stands on; doors, unfinished walls and furniture do not.
    bool walkable(const SettlementMap &map, LocalCoord tile);
    // Whether a walker can step from `from` to the adjacent tile `to`.
    bool canStep(const SettlementMap &map, const ConstructionState &construction, LocalCoord from, LocalCoord to);

    // Tile rectangle, inclusive corners.
    struct TileRect
    {
        LocalCoord min;
        LocalCoord max;

        bool contains(LocalCoord tile) const { return tile.x >= min.x && tile.x <= max.x && tile.y >= min.y && tile.y <= max.y; }
        static TileRect of(LocalCoord tile) { return {tile, tile}; }
    };

    // A* over the tile grid, with unit step costs and the Manhattan distance to the goal rectangle as heuristic.
    // The search is confined to a window around the start and the goal and to a number of expanded tiles, so a path
    // never costs more than that whatever the map size; scratch buffers are reused between searches. Ties break on
    // the tile index, so results are deterministic.
    class PathFinder
    {
    public:
        // Tiles around the start and goal searched beyond their bounding box.
        static constexpr int kWindowMargin = 48;
        // Longest side of the search window (tiles); farther goals are unreachable.
        static constexpr int kMaxWindowSide = 1024;
        static constexpr std::size_t kMaxExpanded = 250000;

        // Steps from `start` (excluded) to the first tile inside `goal`: empty when the start already is inside,
        // nullopt when no path exists within the limits.
        std::optional<std::vector<LocalCoord>> find(const SettlementMap &map, const ConstructionState &construction, LocalCoord start,
                                                    TileRect goal);

        // Tiles expanded by the last search.
        std::size_t lastExpanded() const { return m_expanded; }

    private:
        std::vector<std::uint32_t> m_cost;
        // Step (0..3) that reached each tile.
        std::vector<std::uint8_t> m_from;
        // Search number that last touched each tile, so buffers need no clearing.
        std::vector<std::uint32_t> m_stamp;
        std::vector<std::uint8_t> m_closed;
        std::uint32_t m_search = 0;
        std::size_t m_expanded = 0;
    };

} // namespace olam
