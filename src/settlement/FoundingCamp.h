#pragma once

#include "settlement/ConstructionState.h"

#include <cstdint>
#include <optional>

namespace olam
{

    class ResourceState;
    class SettlementMap;

    // The founding camp (Phase 4B.7), after Manor Lords: settlers arrive without housing, with a small supply
    // stockpile and a campfire on a spot the player picks. Settlers are not simulated before Phase 4C; only their
    // number is kept, so the housing still needed can be shown.

    struct FoundingConfig
    {
        // Starting supplies: enough for first shelters, not wealth.
        GoodAmounts goods = defaultFoundingGoods();
        std::uint32_t settlers = 12;
    };

    struct FoundingCamp
    {
        bool established = false;
        // Centre tile of the 3 x 3 supply stockpile; the campfire stands on the tile east of it.
        LocalCoord center;
        StockpileId stockpile;
        StructureId campfire;
        std::uint32_t settlers = 0;
    };

    // North-west cell of the campfire (a hearth) of a camp around `center`: centred on the tile east of the stockpile.
    LocalCoord campfireCell(LocalCoord center);

    // Why the camp cannot be made around `center` (None if it can). Trees and shrubs (clearable errors) are cleared
    // when it is established.
    PlacementError checkCampSite(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                 LocalCoord center);
    // The site nearest `near` where the camp can be made (rings of growing radius, row by row: deterministic).
    std::optional<LocalCoord> suggestCampSite(const SettlementMap &map, const ResourceState &resources,
                                              const ConstructionState &construction, LocalCoord near);
    // Clears the site and makes the stockpile (holding the founding goods) and the campfire, both free; a camp that
    // is not `established` if the site is not usable.
    FoundingCamp establishCamp(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, LocalCoord center,
                               const FoundingConfig &config = {});

    // Settlers with a working bed, and those still sleeping at the camp.
    struct Housing
    {
        std::uint32_t housed = 0;
        std::uint32_t homeless = 0;
    };

    Housing housingOf(std::uint32_t settlers, std::uint32_t beds);

} // namespace olam
