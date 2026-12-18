#pragma once

#include "core/math/Vec2.h"
#include "settlement/SettlementSimulation.h"
#include "tools/settlement_viewer/ConstructionViews.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace olam
{

    // Drawing data for settlers and ground piles (Phase 4C). No SDL: quads in map tiles, like ConstructionViews.

    // Centre of a settler in map tiles, part way to its next step.
    Vec2 settlerPosition(const Settler &settler);
    std::array<std::uint8_t, 4> jobColor(Job job);

    // Settlers in `visible` (tiles): a body in the job's colour, the load they carry, dimmed while asleep; the
    // selected one is framed. With `art` (Phase 5V) each settler is a walking character in one of its looks.
    void collectSettlerQuads(const SettlementSimulation &sim, Rect visible, float zoom, SettlerId selected, std::vector<StructureQuad> &out,
                             const LocalArt *art = nullptr);
    // Which way a settler looks: where it walks, else south.
    Facing settlerFacing(const Settler &settler);
    // Farm fields in `visible`: furrows in the colour of the crop (bare, green, golden when ripe), or crop sprites.
    void collectFieldQuads(const ConstructionState &construction, const SettlementSimulation &sim, Rect visible,
                           std::vector<StructureQuad> &out, const LocalArt *art = nullptr);
    std::array<std::uint8_t, 4> cropColor(const Crop &crop);
    // Goods on the ground waiting for haulers.
    void collectPileQuads(const SettlementSimulation &sim, Rect visible, std::vector<StructureQuad> &out, const LocalArt *art = nullptr);

    // The settler nearest a map position within `radius` tiles (invalid if none).
    SettlerId settlerNear(const SettlementSimulation &sim, Vec2 position, float radius = 0.7f);

    // Darkness over the map (alpha 0..255) at a minute of the day: night, with dusk and dawn in between.
    std::uint8_t nightAlpha(std::uint32_t minuteOfDay);
    // "Day 3 07:40".
    std::string clockText(std::uint32_t day, std::uint32_t minuteOfDay);

} // namespace olam
