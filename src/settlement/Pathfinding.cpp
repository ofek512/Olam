#include "settlement/Pathfinding.h"

#include "settlement/ConstructionState.h"
#include "settlement/SettlementMap.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <queue>
#include <tuple>

namespace olam
{

    namespace
    {

        constexpr std::array<LocalCoord, 4> kSteps = {{{0, -1}, {1, 0}, {0, 1}, {-1, 0}}};

        // The edge between two adjacent tiles.
        LocalEdge edgeBetween(LocalCoord a, LocalCoord b)
        {
            if (a.x == b.x)
                return {a.x, std::max(a.y, b.y), EdgeAxis::North};
            return {std::max(a.x, b.x), a.y, EdgeAxis::West};
        }

        int distanceToRect(LocalCoord tile, const TileRect &rect)
        {
            const int dx = tile.x < rect.min.x ? rect.min.x - tile.x : (tile.x > rect.max.x ? tile.x - rect.max.x : 0);
            const int dy = tile.y < rect.min.y ? rect.min.y - tile.y : (tile.y > rect.max.y ? tile.y - rect.max.y : 0);
            return dx + dy;
        }

    } // namespace

    bool walkable(const SettlementMap &map, LocalCoord tile)
    {
        if (!map.isValid(tile))
            return false;
        switch (map.terrain().water[map.index(tile)])
        {
        case LocalWater::None:
        case LocalWater::Brook:
        case LocalWater::Marsh:
        case LocalWater::Seasonal:
            return true;
        default:
            return false;
        }
    }

    bool canStep(const SettlementMap &map, const ConstructionState &construction, LocalCoord from, LocalCoord to)
    {
        if (!walkable(map, to))
            return false;
        const Structure *s = construction.structure(construction.edgeAt(edgeBetween(from, to)));
        return !(s && s->kind == StructureKind::Wall && s->stage == ConstructionStage::Completed);
    }

    std::optional<std::vector<LocalCoord>> PathFinder::find(const SettlementMap &map, const ConstructionState &construction,
                                                            LocalCoord start, TileRect goal)
    {
        m_expanded = 0;
        if (goal.contains(start))
            return std::vector<LocalCoord>{};
        if (!map.isValid(start))
            return std::nullopt;

        // The window: the bounding box of start and goal plus a margin, inside the map.
        const int x0 = std::max(0, std::min(start.x, goal.min.x) - kWindowMargin);
        const int y0 = std::max(0, std::min(start.y, goal.min.y) - kWindowMargin);
        const int x1 = std::min(map.width() - 1, std::max(start.x, goal.max.x) + kWindowMargin);
        const int y1 = std::min(map.height() - 1, std::max(start.y, goal.max.y) + kWindowMargin);
        const int w = x1 - x0 + 1;
        const int h = y1 - y0 + 1;
        if (w > kMaxWindowSide || h > kMaxWindowSide || w <= 0 || h <= 0)
            return std::nullopt;
        const auto cells = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        if (m_stamp.size() < cells)
        {
            m_cost.resize(cells);
            m_from.resize(cells);
            m_closed.resize(cells);
            m_stamp.assign(cells, 0);
            m_search = 0;
        }
        if (++m_search == 0)
        {
            std::fill(m_stamp.begin(), m_stamp.end(), 0u);
            m_search = 1;
        }
        const auto indexOf = [&](LocalCoord t) { return static_cast<std::uint32_t>((t.y - y0) * w + (t.x - x0)); };
        const auto tileOf = [&](std::uint32_t i) { return LocalCoord{x0 + static_cast<int>(i) % w, y0 + static_cast<int>(i) / w}; };
        const auto touch = [&](std::uint32_t i)
        {
            if (m_stamp[i] != m_search)
            {
                m_stamp[i] = m_search;
                m_cost[i] = ~0u;
                m_closed[i] = 0;
            }
        };

        // (estimated total, heuristic, tile index), smallest first: ties go to the tile nearer the goal, then to the
        // lower index.
        using Entry = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        const std::uint32_t first = indexOf(start);
        touch(first);
        m_cost[first] = 0;
        open.emplace(static_cast<std::uint32_t>(distanceToRect(start, goal)), static_cast<std::uint32_t>(distanceToRect(start, goal)), first);
        while (!open.empty())
        {
            const std::uint32_t i = std::get<2>(open.top());
            open.pop();
            if (m_closed[i])
                continue;
            m_closed[i] = 1;
            const LocalCoord tile = tileOf(i);
            if (goal.contains(tile))
            {
                std::vector<LocalCoord> path;
                for (std::uint32_t at = i; at != first;)
                {
                    const LocalCoord t = tileOf(at);
                    path.push_back(t);
                    const LocalCoord step = kSteps[m_from[at]];
                    at = indexOf({t.x - step.x, t.y - step.y});
                }
                std::reverse(path.begin(), path.end());
                return path;
            }
            if (++m_expanded > kMaxExpanded)
                break;
            for (std::uint8_t d = 0; d < kSteps.size(); ++d)
            {
                const LocalCoord next{tile.x + kSteps[d].x, tile.y + kSteps[d].y};
                if (next.x < x0 || next.x > x1 || next.y < y0 || next.y > y1 || !canStep(map, construction, tile, next))
                    continue;
                const std::uint32_t j = indexOf(next);
                touch(j);
                const std::uint32_t cost = m_cost[i] + 1;
                if (m_closed[j] || cost >= m_cost[j])
                    continue;
                m_cost[j] = cost;
                m_from[j] = d;
                const auto remaining = static_cast<std::uint32_t>(distanceToRect(next, goal));
                open.emplace(cost + remaining, remaining, j);
            }
        }
        return std::nullopt;
    }

} // namespace olam
