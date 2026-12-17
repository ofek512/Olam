#include "TestFramework.h"
#include "settlement/ConstructionTestUtil.h"
#include "settlement/Templates.h"
#include "tools/settlement_viewer/ConstructionTool.h"

#include <algorithm>
#include <vector>

using namespace olam;

namespace
{

    struct Site
    {
        const SettlementMap *map = nullptr;
        LocalCoord at;
    };

    std::optional<Site> site(int w, int h)
    {
        const SettlementMap *map = test::constructionTestMap();
        OLAM_CHECK(map != nullptr);
        if (!map)
            return std::nullopt;
        const auto area = test::findClearArea(*map, w, h);
        OLAM_CHECK(area.has_value());
        if (!area)
            return std::nullopt;
        return Site{map, *area};
    }

    // Completed timber walls around a w x h block, with a partition along column `split` (0: none).
    void buildRoom(const Site &s, ResourceState &resources, ConstructionState &construction, int w, int h, int split = 0)
    {
        for (const LocalEdge edge : test::outlineEdges(s.at, w, h))
            construction.placeEdge(*s.map, resources, StructureKind::Wall, StructureMaterial::Timber, edge);
        for (int y = 0; split > 0 && y < h; ++y)
            construction.placeEdge(*s.map, resources, StructureKind::Wall, StructureMaterial::Timber, {s.at.x + split, s.at.y + y, EdgeAxis::West});
    }

    constexpr std::uint32_t kTimberWall = 120;

} // namespace

OLAM_TEST(renovations_replace_finished_work_only_when_built)
{
    const auto s = site(3, 2);
    if (!s)
        return;
    ResourceState resources;
    ConstructionState construction;
    buildRoom(*s, resources, construction, 3, 2);
    const StockpileId stock = test::addStockpile(*s->map, resources, construction);
    const RoomId room = construction.rooms().roomAt(s->at);
    const LocalEdge north{s->at.x, s->at.y, EdgeAxis::North};
    const StructureId old = construction.edgeAt(north);

    // Plan a stone wall over the timber one: the timber wall stays and the room stays enclosed meanwhile.
    const OrderId order = construction.createOrder();
    const PlacementResult stone = construction.placeEdge(*s->map, resources, StructureKind::Wall, StructureMaterial::RoughStone, north,
                                                         {.stage = ConstructionStage::Planned, .order = order});
    OLAM_CHECK(stone.error == PlacementError::None && construction.edgeAt(north) == old);
    OLAM_CHECK(construction.replacementOf(old) == stone.id && construction.structure(stone.id)->replaces == old);
    OLAM_CHECK(construction.orderAt(north) == order);
    OLAM_CHECK(construction.orderCost(order) == (GoodAmounts{{Good::Stone, 600}}));
    // One renovation per structure; an identical wall is no renovation.
    OLAM_CHECK(construction.checkEdge(*s->map, resources, StructureKind::Door, StructureMaterial::Timber, north) == PlacementError::Occupied);
    OLAM_CHECK(construction.checkEdge(*s->map, resources, StructureKind::Wall, StructureMaterial::Timber,
                                      {s->at.x + 1, s->at.y, EdgeAxis::North}) == PlacementError::Occupied);
    // Both the old wall and its renovation are listed (and drawn), the renovation after it.
    const auto listed = construction.structuresInRect(s->at, s->at);
    const auto at = std::find(listed.begin(), listed.end(), old);
    OLAM_CHECK(at != listed.end() && at + 1 != listed.end() && *(at + 1) == stone.id);

    // Built: the stone wall takes the place, the room keeps its identity, the builders salvage half the timber.
    const std::uint32_t woodBefore = construction.stockpiles().stockpile(stock)->stored[Good::Wood];
    construction.debugCompleteOrder(*s->map, resources, order);
    OLAM_CHECK(!construction.order(order) && !construction.structure(old));
    OLAM_CHECK(construction.edgeAt(north) == stone.id && construction.structure(stone.id)->material == StructureMaterial::RoughStone);
    OLAM_CHECK(!construction.structure(stone.id)->replaces.isValid() && !construction.replacementOf(stone.id).isValid());
    OLAM_CHECK(construction.rooms().roomAt(s->at) == room && construction.rooms().roomCount() == 1);
    OLAM_CHECK(construction.stockpiles().stockpile(stock)->stored[Good::Wood] == woodBefore + kTimberWall / 2);

    // Floors and doors renovate the same way: a plank floor over packed earth, a door into a wall.
    construction.placeFloor(*s->map, resources, StructureMaterial::PackedEarth, s->at);
    const OrderId next = construction.createOrder();
    const PlacementOptions plan{.stage = ConstructionStage::Planned, .order = next};
    OLAM_CHECK(construction.placeFloor(*s->map, resources, StructureMaterial::WoodPlank, s->at, plan).error == PlacementError::None);
    const LocalEdge south{s->at.x + 1, s->at.y + 2, EdgeAxis::North};
    OLAM_CHECK(construction.placeEdge(*s->map, resources, StructureKind::Door, StructureMaterial::Timber, south, plan).error ==
               PlacementError::None);
    OLAM_CHECK(construction.rooms().room(room)->doors == 0);
    construction.debugCompleteOrder(*s->map, resources, next);
    OLAM_CHECK(construction.structure(construction.floorAt(s->at))->material == StructureMaterial::WoodPlank);
    OLAM_CHECK(construction.structure(construction.edgeAt(south))->kind == StructureKind::Door);
    OLAM_CHECK(construction.rooms().roomAt(s->at) == room && construction.rooms().room(room)->doors == 1);
}

OLAM_TEST(demolition_goes_through_a_blueprint)
{
    const auto s = site(4, 2);
    if (!s)
        return;
    ResourceState resources;
    ConstructionState construction;
    buildRoom(*s, resources, construction, 4, 2, 1);
    test::addStockpile(*s->map, resources, construction);
    OLAM_CHECK(construction.rooms().roomCount() == 2);
    const RoomId larger = construction.rooms().roomAt({s->at.x + 2, s->at.y});

    // Planning the partition's demolition costs nothing and changes nothing yet.
    const OrderId order = construction.createOrder();
    for (int y = 0; y < 2; ++y)
    {
        const StructureId wall = construction.edgeAt({s->at.x + 1, s->at.y + y, EdgeAxis::West});
        const PlacementResult planned = construction.planDemolition(wall, order);
        OLAM_CHECK(planned.error == PlacementError::None && construction.structure(planned.id)->demolition);
        OLAM_CHECK(requiredWork(*construction.structure(planned.id)) == requiredWork(*construction.structure(wall)) / 2);
        // Not twice.
        OLAM_CHECK(construction.planDemolition(wall, order).error == PlacementError::Occupied);
    }
    OLAM_CHECK(construction.orderCost(order).empty() && construction.rooms().roomCount() == 2);
    const GoodAmounts storedBefore = construction.stockpiles().totalStored();

    // Built: the walls come down, the rooms merge (the larger keeps its id), half the timber comes back.
    construction.debugCompleteOrder(*s->map, resources, order);
    OLAM_CHECK(!construction.order(order) && construction.rooms().roomCount() == 1);
    OLAM_CHECK(construction.rooms().roomAt(s->at) == larger);
    OLAM_CHECK(!construction.edgeAt({s->at.x + 1, s->at.y, EdgeAxis::West}).isValid());
    OLAM_CHECK(construction.stockpiles().totalStored()[Good::Wood] == storedBefore[Good::Wood] + kTimberWall);
}

OLAM_TEST(renovations_can_be_called_off_or_removed_with_their_structure)
{
    const auto s = site(3, 2);
    if (!s)
        return;
    ResourceState resources;
    ConstructionState construction;
    buildRoom(*s, resources, construction, 3, 2);
    const LocalEdge north{s->at.x, s->at.y, EdgeAxis::North};
    const StructureId old = construction.edgeAt(north);

    // The remove tool while planning: finished work gets a demolition, a second click calls it off.
    ConstructionTool tool;
    tool.selectTool(BuildTool::Remove);
    const Vec2 onWall{static_cast<float>(s->at.x) + 0.5f, static_cast<float>(s->at.y) + 0.05f};
    const OrderId order = construction.createOrder();
    const PlacementOptions plan{.stage = ConstructionStage::Planned, .order = order};
    const ToolResult planned = tool.commit(*s->map, resources, construction, onWall, plan);
    OLAM_CHECK(planned.demolitions == 1 && planned.removed == 0 && construction.replacementOf(old).isValid());
    const ToolResult calledOff = tool.commit(*s->map, resources, construction, onWall, plan);
    OLAM_CHECK(calledOff.removed == 1 && !construction.replacementOf(old).isValid() && construction.structure(old));
    // Its order lost its only part and closed.
    OLAM_CHECK(!construction.order(order));

    // Removing the structure itself (developer) takes its pending renovation along and prunes that order.
    const OrderId next = construction.createOrder();
    construction.placeEdge(*s->map, resources, StructureKind::Door, StructureMaterial::Timber, north,
                           {.stage = ConstructionStage::Planned, .order = next});
    construction.placeFloor(*s->map, resources, StructureMaterial::PackedEarth, s->at, {.stage = ConstructionStage::Planned, .order = next});
    const std::size_t before = construction.structureCount();
    OLAM_CHECK(tool.commit(*s->map, resources, construction, onWall, {}).removed == 1);
    OLAM_CHECK(construction.structureCount() == before - 2 && !construction.structure(old));
    OLAM_CHECK(construction.order(next)->components.size() == 1);
    // A rectangle removal does the same without counting the renovation twice.
    construction.cancelOrder(next);
    const std::size_t walls = construction.structureCount();
    construction.planDemolition(construction.edgeAt({s->at.x, s->at.y, EdgeAxis::West}), {});
    OLAM_CHECK(construction.structureCount() == walls + 1);
    OLAM_CHECK(construction.removeInRect(s->at, {s->at.x + 2, s->at.y + 1}) == walls && construction.structureCount() == 0);
}

OLAM_TEST(a_house_is_extended_without_demolishing_it)
{
    const auto s = site(7, 3);
    if (!s)
        return;
    ResourceState resources;
    ConstructionState construction;
    test::addStockpile(*s->map, resources, construction);
    // A premade small house (bedroom and kitchen), built.
    placeTemplate(*s->map, resources, construction, positionTemplate(buildingTemplate(TemplateKind::SmallHouse), s->at, 0));
    const RoomId bedroom = construction.rooms().roomAt(s->at);
    const RoomId kitchen = construction.rooms().roomAt({s->at.x + 2, s->at.y});
    const BuildingId house = construction.rooms().room(bedroom)->building;
    std::vector<StructureId> original;
    for (const StructureId id : construction.structuresInRect(s->at, {s->at.x + 3, s->at.y + 2}))
        original.push_back(id);

    // Extension blueprint: a second bedroom east of the kitchen, entered through a door renovated into the old wall.
    const OrderId order = construction.createOrder();
    const PlacementOptions plan{.stage = ConstructionStage::Planned, .order = order};
    const LocalCoord annex{s->at.x + 4, s->at.y};
    for (const LocalEdge edge : test::outlineEdges(annex, 2, 3))
    {
        if (construction.edgeAt(edge).isValid())
            continue;
        construction.placeEdge(*s->map, resources, StructureKind::Wall, StructureMaterial::Timber, edge, plan);
    }
    construction.placeEdge(*s->map, resources, StructureKind::Door, StructureMaterial::Timber, {annex.x, annex.y + 1, EdgeAxis::West}, plan);
    construction.placeFurniture(*s->map, resources, FurnitureKind::Bed, StructureMaterial::Timber, test::tileCell(annex), plan);
    construction.planRoomFunction(order, annex, RoomFunction::Bedroom);
    construction.debugCompleteOrder(*s->map, resources, order);

    // Three rooms in one building; the old rooms, their designations and every untouched part survive.
    OLAM_CHECK(construction.rooms().roomCount() == 3 && construction.rooms().buildingCount() == 1);
    OLAM_CHECK(construction.rooms().roomAt(s->at) == bedroom && construction.rooms().roomAt({s->at.x + 2, s->at.y}) == kitchen);
    OLAM_CHECK(construction.rooms().room(bedroom)->building == house);
    OLAM_CHECK(construction.rooms().room(construction.rooms().roomAt(annex))->function == RoomFunction::Bedroom);
    std::size_t kept = 0;
    for (const StructureId id : original)
        kept += construction.structure(id) ? 1 : 0;
    // Only the wall that became the door was replaced.
    OLAM_CHECK(kept == original.size() - 1);
    const BuildingSummary summary = summarizeBuilding(construction, house);
    OLAM_CHECK(summary.rooms == 3 && summary.privateSleepers == 3);
}

OLAM_TEST(renovations_and_room_plans_round_trip)
{
    // A 4 x 2 room, and a storage shed planned below it.
    const auto s = site(4, 5);
    if (!s)
        return;
    ResourceState resources;
    ConstructionState construction;
    buildRoom(*s, resources, construction, 4, 2, 2);
    const OrderId order = construction.createOrder();
    construction.placeEdge(*s->map, resources, StructureKind::Wall, StructureMaterial::RoughStone, {s->at.x, s->at.y, EdgeAxis::North},
                           {.stage = ConstructionStage::Planned, .order = order});
    construction.planDemolition(construction.edgeAt({s->at.x + 2, s->at.y, EdgeAxis::West}), order);
    const OrderId shed = construction.createOrder();
    placeTemplate(*s->map, resources, construction, positionTemplate(buildingTemplate(TemplateKind::StorageShed), {s->at.x, s->at.y + 3}, 0),
                  {.stage = ConstructionStage::Planned, .order = shed});
    OLAM_CHECK(construction.pendingRoomFunctionCount() == 1);

    const auto bytes = construction.serialize(*s->map);
    ConstructionState loaded;
    OLAM_CHECK(!loaded.deserialize(*s->map, bytes).has_value());
    OLAM_CHECK(loaded.hash() == construction.hash() && loaded.serialize(*s->map) == bytes);
    OLAM_CHECK(loaded.replacementOf(construction.edgeAt({s->at.x, s->at.y, EdgeAxis::North})).isValid());
    OLAM_CHECK(loaded.pendingRoomFunctionCount() == 1);
    // The loaded state goes on like the original.
    test::addStockpile(*s->map, resources, construction);
    test::addStockpile(*s->map, resources, loaded);
    construction.debugCompleteOrder(*s->map, resources, order);
    loaded.debugCompleteOrder(*s->map, resources, order);
    OLAM_CHECK(loaded.hash() == construction.hash() && loaded.rooms().roomCount() == 1);
}
