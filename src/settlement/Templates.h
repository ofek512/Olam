#pragma once

#include "settlement/ConstructionState.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace olam
{

    class ResourceState;
    class SettlementMap;

    // Premade buildings (Phase 4B.6). A template is nothing but the walls, doors, floors and furniture a player could
    // place by hand, plus the designations of its rooms, so a placed template is an ordinary blueprint: it can be
    // edited, extended and renovated like any other, and placing one equals placing its parts one by one.

    // Persisted nowhere (placed templates become plain structures), but kept append-only for stable menus.
    enum class TemplateKind : std::uint8_t
    {
        TemporaryShelter,
        SmallHouse,
        Dormitory,
        StorageShed,
        Workshop,
        Count,
    };

    constexpr std::size_t kTemplateCount = static_cast<std::size_t>(TemplateKind::Count);

    // One part, in template coordinates (or map coordinates once positioned).
    struct TemplatePart
    {
        StructureKind kind = StructureKind::Wall;
        StructureMaterial material = StructureMaterial::Timber;
        // Walls and doors: the edge's x and y (with `axis`); floors: the tile; furniture: the north-west cell.
        LocalCoord at;
        EdgeAxis axis = EdgeAxis::North;
        // Doors.
        bool flipped = false;
        // Furniture.
        FurnitureKind furniture = FurnitureKind::Bed;
        Facing facing = Facing::North;

        LocalEdge edge() const { return {at.x, at.y, axis}; }
    };

    // A room the template means to enclose, named by one of its tiles.
    struct TemplateRoom
    {
        LocalCoord tile;
        RoomFunction function = RoomFunction::Unassigned;
    };

    struct BuildingTemplate
    {
        TemplateKind kind = TemplateKind::TemporaryShelter;
        std::string_view name;
        std::string_view description;
        // Bounds in tiles; parts lie inside (walls on its outline).
        std::int32_t width = 0;
        std::int32_t height = 0;
        // Placement order: floors, walls, doors, furniture.
        std::vector<TemplatePart> parts;
        std::vector<TemplateRoom> rooms;
    };

    const BuildingTemplate &buildingTemplate(TemplateKind kind);
    // Every template, in TemplateKind order.
    std::span<const BuildingTemplate> templateCatalogue();

    // The template turned clockwise by `quarterTurns` (any integer) inside its bounds, then moved so that its
    // north-west tile is `origin`.
    BuildingTemplate positionTemplate(const BuildingTemplate &buildingTemplate, LocalCoord origin, int quarterTurns);

    // The structure a part places (stage Planned, no order).
    Structure templateStructure(const TemplatePart &part);

    struct TemplateCheck
    {
        // Per part: why it cannot be placed.
        std::vector<PlacementError> errors;
        // Per part: the same structure already stands (or is planned) there, e.g. a shared wall; it is skipped.
        std::vector<bool> shared;
        // Most severe error among the parts to place.
        PlacementError worst = PlacementError::None;
        // What the parts to place cost.
        GoodAmounts cost;
    };

    // Checks a positioned template against what is built. Unlike single parts, a template never renovates: a part
    // over anything but an identical structure is Occupied.
    TemplateCheck checkTemplate(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                const BuildingTemplate &positioned);

    struct TemplateResult
    {
        // The blueprint holding the parts (invalid for direct building or a rejected template).
        OrderId order;
        PlacementError error = PlacementError::None;
        std::size_t placed = 0;
        std::size_t shared = 0;
        // Wood of trees felled to clear the site (kg).
        float woodKg = 0.0f;
    };

    // Places every part of a positioned template, or none if any part is not placementAllowed() (a half-placed
    // house helps nobody). Plans go into `options.order`, or a new order; rooms are designated once its walls stand.
    TemplateResult placeTemplate(const SettlementMap &map, ResourceState &resources, ConstructionState &construction,
                                 const BuildingTemplate &positioned, PlacementOptions options = {});

} // namespace olam
