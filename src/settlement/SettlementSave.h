#pragma once

#include "settlement/FoundingCamp.h"
#include "settlement/SettlementSimulation.h"
#include "world/WorldCoord.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace olam
{

    class ConstructionState;
    class ResourceState;
    class SettlementMap;

    // Saved settlements (Phase 4B.7). The local map is regenerated from the world, so a save holds the site, the
    // founding camp and what play changed: the ResourceState and ConstructionState blobs, each bound to the map, and
    // (version 2, Phase 4C) the settlers' simulation.

    // Which map a save belongs to.
    struct SettlementSaveHeader
    {
        std::uint64_t worldSeed = 0;
        WorldCoord site;
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    std::vector<std::uint8_t> serializeSettlement(const SettlementMap &map, const ResourceState &resources,
                                                  const ConstructionState &construction, const FoundingCamp &camp,
                                                  const SettlementSimulation &simulation);
    // Error message on a corrupt buffer or one for another map; the outputs change only on success. A version 1 save
    // (before settlers) gets the camp's settlers anew, seeded with `seed`.
    std::optional<std::string> deserializeSettlement(const SettlementMap &map, std::span<const std::uint8_t> bytes,
                                                     ResourceState &resources, ConstructionState &construction, FoundingCamp &camp,
                                                     SettlementSimulation &simulation, std::uint64_t seed = 0);
    // Nullopt if the buffer is not a settlement save.
    std::optional<SettlementSaveHeader> readSettlementHeader(std::span<const std::uint8_t> bytes);

    // "<directory>/<seed>_<x>_<y>.olamsettlement".
    std::filesystem::path settlementSavePath(const std::filesystem::path &directory, std::uint64_t worldSeed, WorldCoord site);

} // namespace olam
