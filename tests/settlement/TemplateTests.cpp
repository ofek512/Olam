#include "TestFramework.h"
#include "settlement/ConstructionTestUtil.h"
#include "settlement/Templates.h"

#include <algorithm>
#include <set>
#include <vector>

using namespace olam;

namespace
{

    // The largest template (6 x 3) fits in every orientation.
    constexpr int kArea = 6;

    struct Site
    {
        const SettlementMap *map = nullptr;
        LocalCoord at;
    };

    std::optional<Site> site()
    {
        const SettlementMap *map = test::constructionTestMap();
        OLAM_CHECK(map != nullptr);
        if (!map)
            return std::nullopt;
        const auto area = test::findClearArea(*map, kArea + 4, kArea);
        OLAM_CHECK(area.has_value());
        if (!area)
            return std::nullopt;
        return Site{map, *area};
    }

    std::size_t countFunction(const ConstructionState &construction, RoomFunction function)
    {
        std::size_t count = 0;
        for (const RoomId id : construction.rooms().roomIds())
            count += construction.rooms().room(id)->function == function ? 1 : 0;
        return count;
    }

} // namespace

OLAM_TEST(templates_are_well_formed_in_every_orientation)
{
    const auto s = site();
    if (!s)
        return;
    for (const BuildingTemplate &t : templateCatalogue())
    {
        OLAM_CHECK(buildingTemplate(t.kind).name == t.name && !t.rooms.empty());
        // Four quarter turns are the identity.
        const BuildingTemplate full = positionTemplate(t, {}, 4);
        for (std::size_t i = 0; i < t.parts.size(); ++i)
        {
            OLAM_CHECK(full.parts[i].at == t.parts[i].at && full.parts[i].axis == t.parts[i].axis);
            OLAM_CHECK(full.parts[i].facing == t.parts[i].facing && full.parts[i].flipped == t.parts[i].flipped);
        }
        for (int turns = 0; turns < 4; ++turns)
        {
            // Built directly, every part goes up, its rooms enclose and get their designated functions working.
            ResourceState resources;
            ConstructionState construction;
            const BuildingTemplate positioned = positionTemplate(t, s->at, turns);
            OLAM_CHECK(positioned.width == (turns % 2 == 0 ? t.width : t.height));
            const TemplateResult result = placeTemplate(*s->map, resources, construction, positioned);
            OLAM_CHECK(result.error == PlacementError::None && result.placed == t.parts.size() && !result.order.isValid());
            OLAM_CHECK(construction.structureCount() == t.parts.size());
            OLAM_CHECK(construction.rooms().roomCount() == t.rooms.size() && construction.rooms().buildingCount() == 1);
            for (const TemplateRoom &room : positioned.rooms)
            {
                const RoomId id = construction.rooms().roomAt(room.tile);
                const RoomStatus status = evaluateRoom(construction, id);
                OLAM_CHECK(status.function == room.function && status.functional && status.missing.empty());
            }
            // Doors swing into the building.
            for (const TemplatePart &part : positioned.parts)
            {
                if (part.kind != StructureKind::Door)
                    continue;
                const LocalCoord swing = edgeTiles(part.edge())[part.flipped ? 0 : 1];
                OLAM_CHECK(construction.rooms().roomAt(swing).isValid());
            }
        }
    }
    // Housing differs as it should: the dormitory sleeps many with little privacy, the house a couple in private.
    ResourceState resources;
    ConstructionState construction;
    placeTemplate(*s->map, resources, construction, positionTemplate(buildingTemplate(TemplateKind::Dormitory), s->at, 0));
    const RoomStatus dorm = evaluateRoom(construction, construction.rooms().roomAt(s->at));
    construction.removeInRect({s->at.x - 1, s->at.y - 1}, {s->at.x + kArea + 1, s->at.y + kArea + 1});
    placeTemplate(*s->map, resources, construction, positionTemplate(buildingTemplate(TemplateKind::SmallHouse), s->at, 0));
    const RoomStatus bedroom = evaluateRoom(construction, construction.rooms().roomAt(s->at));
    OLAM_CHECK(dorm.sleepers == 12 && bedroom.sleepers == 2 && bedroom.privacy > dorm.privacy);
}

OLAM_TEST(template_equals_manual_placement)
{
    const auto s = site();
    if (!s)
        return;
    const BuildingTemplate positioned = positionTemplate(buildingTemplate(TemplateKind::SmallHouse), s->at, 1);

    ResourceState templateResources;
    ConstructionState fromTemplate;
    const TemplateResult result = placeTemplate(*s->map, templateResources, fromTemplate, positioned, {.stage = ConstructionStage::Planned});
    OLAM_CHECK(result.order.isValid() && result.placed == positioned.parts.size());
    OLAM_CHECK(fromTemplate.pendingRoomFunctionCount() == positioned.rooms.size());

    // The same parts placed one by one with the ordinary calls give the very same state.
    ResourceState manualResources;
    ConstructionState manual;
    const OrderId order = manual.createOrder();
    for (const TemplatePart &part : positioned.parts)
    {
        const PlacementOptions plan{.stage = ConstructionStage::Planned, .order = order, .flipped = part.flipped, .facing = part.facing};
        if (isEdgeStructure(part.kind))
            manual.placeEdge(*s->map, manualResources, part.kind, part.material, part.edge(), plan);
        else if (part.kind == StructureKind::Floor)
            manual.placeFloor(*s->map, manualResources, part.material, part.at, plan);
        else
            manual.placeFurniture(*s->map, manualResources, part.furniture, part.material, part.at, plan);
    }
    for (const TemplateRoom &room : positioned.rooms)
        manual.planRoomFunction(order, room.tile, room.function);
    OLAM_CHECK(manual.hash() == fromTemplate.hash());
    OLAM_CHECK(manual.orderCost(order) == checkTemplate(*s->map, manualResources, ConstructionState{}, positioned).cost);

    // Built in debug mode, both name their rooms once the walls stand.
    for (ConstructionState *construction : {&fromTemplate, &manual})
    {
        ResourceState resources;
        test::addStockpile(*s->map, resources, *construction);
        construction->debugCompleteOrder(*s->map, resources, order);
        OLAM_CHECK(construction->pendingRoomFunctionCount() == 0);
        OLAM_CHECK(countFunction(*construction, RoomFunction::Bedroom) == 1 && countFunction(*construction, RoomFunction::Kitchen) == 1);
    }
    OLAM_CHECK(manual.hash() == fromTemplate.hash());
}

OLAM_TEST(templates_are_placed_whole_or_not_at_all)
{
    const auto s = site();
    if (!s)
        return;
    ResourceState resources;
    ConstructionState construction;
    const BuildingTemplate shed = positionTemplate(buildingTemplate(TemplateKind::StorageShed), s->at, 0);
    // A stone wall in the way: nothing is placed, and the planned order is left empty.
    construction.placeEdge(*s->map, resources, StructureKind::Wall, StructureMaterial::RoughStone, {s->at.x, s->at.y, EdgeAxis::North});
    const OrderId order = construction.createOrder();
    const TemplateResult blocked =
        placeTemplate(*s->map, resources, construction, shed, {.stage = ConstructionStage::Planned, .order = order});
    OLAM_CHECK(blocked.error == PlacementError::Occupied && blocked.placed == 0);
    OLAM_CHECK(construction.structureCount() == 1 && construction.order(order)->components.empty());
    construction.cancelOrder(order);
    construction.removeInRect(s->at, s->at);

    // Built next to an identical building, the shared wall is reused instead of rejected.
    OLAM_CHECK(placeTemplate(*s->map, resources, construction, shed).error == PlacementError::None);
    const BuildingTemplate neighbour = positionTemplate(buildingTemplate(TemplateKind::StorageShed), {s->at.x + 3, s->at.y}, 0);
    const TemplateCheck check = checkTemplate(*s->map, resources, construction, neighbour);
    OLAM_CHECK(check.worst == PlacementError::None && std::count(check.shared.begin(), check.shared.end(), true) == 2);
    const TemplateResult terraced = placeTemplate(*s->map, resources, construction, neighbour, {.stage = ConstructionStage::Planned});
    OLAM_CHECK(terraced.shared == 2 && terraced.placed == neighbour.parts.size() - 2);
    // Cancelling the blueprint drops its room plans with it.
    OLAM_CHECK(construction.pendingRoomFunctionCount() == 1);
    construction.cancelOrder(terraced.order);
    OLAM_CHECK(construction.pendingRoomFunctionCount() == 0 && construction.rooms().roomCount() == 1);
}
