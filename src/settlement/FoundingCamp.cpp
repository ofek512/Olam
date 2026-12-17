#include "settlement/FoundingCamp.h"

#include "settlement/ResourceState.h"
#include "settlement/SettlementMap.h"

#include <algorithm>
#include <cstdlib>

namespace olam
{

    namespace
    {

        constexpr int kMaxSearchRadius = 256;

        // The more severe of two errors (lower values are more severe; None is no error).
        PlacementError worse(PlacementError a, PlacementError b)
        {
            if (a == PlacementError::None)
                return b;
            if (b == PlacementError::None)
                return a;
            return std::min(a, b);
        }

    } // namespace

    LocalCoord campfireCell(LocalCoord center)
    {
        const CellSize size = footprint(furnitureInfo(FurnitureKind::CookingHearth), Facing::North);
        return {(center.x + 2) * kCellsPerTile + (kCellsPerTile - size.w) / 2, center.y * kCellsPerTile + (kCellsPerTile - size.h) / 2};
    }

    PlacementError checkCampSite(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                 LocalCoord center)
    {
        const PlacementError stockpile =
            construction.checkStockpile(map, resources, {center.x - 1, center.y - 1}, {center.x + 1, center.y + 1});
        const FurnitureKind fire = FurnitureKind::CookingHearth;
        const PlacementError campfire =
            construction.checkFurniture(map, resources, fire, furnitureMaterials(fire).front(), campfireCell(center), Facing::North);
        return worse(stockpile, campfire);
    }

    std::optional<LocalCoord> suggestCampSite(const SettlementMap &map, const ResourceState &resources,
                                              const ConstructionState &construction, LocalCoord near)
    {
        for (int r = 0; r <= kMaxSearchRadius; ++r)
        {
            for (int dy = -r; dy <= r; ++dy)
            {
                for (int dx = -r; dx <= r; ++dx)
                {
                    if (std::max(std::abs(dx), std::abs(dy)) != r)
                        continue;
                    const LocalCoord center{near.x + dx, near.y + dy};
                    const PlacementError error = checkCampSite(map, resources, construction, center);
                    if (error == PlacementError::None || isClearable(error))
                        return center;
                }
            }
        }
        return std::nullopt;
    }

    FoundingCamp establishCamp(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, LocalCoord center,
                               const FoundingConfig &config)
    {
        FoundingCamp camp;
        const PlacementError error = checkCampSite(map, resources, construction, center);
        if (error != PlacementError::None && !isClearable(error))
            return camp;
        const StockpileResult stockpile =
            construction.createStockpile(map, resources, {center.x - 1, center.y - 1}, {center.x + 1, center.y + 1}, true);
        if (!stockpile.id.isValid())
            return camp;
        construction.debugAddGoods(stockpile.id, config.goods);
        const FurnitureKind fire = FurnitureKind::CookingHearth;
        const PlacementResult campfire =
            construction.placeFurniture(map, resources, fire, furnitureMaterials(fire).front(), campfireCell(center),
                                        {.stage = ConstructionStage::Completed, .clearObstructions = true});
        camp.established = true;
        camp.center = center;
        camp.stockpile = stockpile.id;
        camp.campfire = campfire.id;
        camp.settlers = config.settlers;
        return camp;
    }

    Housing housingOf(std::uint32_t settlers, std::uint32_t beds)
    {
        const std::uint32_t housed = std::min(settlers, beds);
        return {housed, settlers - housed};
    }

} // namespace olam
