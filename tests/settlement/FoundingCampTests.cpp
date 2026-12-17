#include "TestFramework.h"
#include "settlement/ConstructionTestUtil.h"
#include "settlement/FoundingCamp.h"
#include "settlement/SettlementSave.h"
#include "settlement/Templates.h"

#include <vector>

using namespace olam;

namespace
{

    LocalCoord mapCenter(const SettlementMap &map) { return {map.width() / 2, map.height() / 2}; }

    // A template planned as a blueprint at the first spot it fits, scanning outwards from `near`.
    OrderId planNear(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, TemplateKind kind, LocalCoord near)
    {
        for (int r = 4; r < 120; r += 2)
        {
            for (const LocalCoord offset : {LocalCoord{r, 0}, LocalCoord{0, r}, LocalCoord{-r, 0}, LocalCoord{0, -r}})
            {
                const BuildingTemplate positioned = positionTemplate(buildingTemplate(kind), {near.x + offset.x, near.y + offset.y}, 0);
                // Blueprints may stand on trees and shrubs: they are cleared when building begins.
                const PlacementOptions plan{.stage = ConstructionStage::Planned};
                if (!placementAllowed(checkTemplate(map, resources, construction, positioned).worst, plan))
                    continue;
                return placeTemplate(map, resources, construction, positioned, plan).order;
            }
        }
        return {};
    }

    // Confirms, allocates and builds an order, then roofs its rooms; false if the stockpiles cannot pay for all of it.
    bool buildFromStock(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, OrderId order)
    {
        construction.confirmOrder(order);
        if (!construction.allocateMaterials(order).empty())
            return false;
        std::vector<LocalCoord> tiles;
        for (const StructureId id : construction.order(order)->components)
        {
            const Structure &s = *construction.structure(id);
            if (s.kind == StructureKind::Floor)
                tiles.push_back(s.tile);
        }
        construction.debugCompleteOrder(map, resources, order);
        bool roofed = true;
        for (const LocalCoord tile : tiles)
        {
            const RoomId room = construction.rooms().roomAt(tile);
            const Room *r = construction.rooms().room(room);
            if (r && !r->roofComplete())
                roofed = construction.buildRoof(room) && roofed;
        }
        return roofed && !construction.order(order);
    }

    std::uint32_t beds(const ConstructionState &construction)
    {
        std::uint32_t total = 0;
        for (const RoomId id : construction.rooms().roomIds())
            total += evaluateRoom(construction, id).sleepers;
        return total;
    }

} // namespace

OLAM_TEST(founding_camp_is_made_where_the_player_chooses)
{
    const SettlementMap *map = test::constructionTestMap();
    if (!map)
        return;
    ResourceState resources;
    ConstructionState construction;
    const auto suggested = suggestCampSite(*map, resources, construction, mapCenter(*map));
    OLAM_CHECK(suggested.has_value());
    if (!suggested)
        return;
    // Deterministic, and on usable ground.
    OLAM_CHECK(suggestCampSite(*map, resources, construction, mapCenter(*map)) == suggested);
    const PlacementError error = checkCampSite(*map, resources, construction, *suggested);
    OLAM_CHECK(error == PlacementError::None || isClearable(error));
    // Water and the map border are refused.
    const auto wet = test::findTile(*map, [&](LocalCoord t) { return map->terrain().water[map->index(t)] != LocalWater::None; });
    OLAM_CHECK(wet.has_value());
    if (wet)
    {
        const PlacementError wetError = checkCampSite(*map, resources, construction, *wet);
        OLAM_CHECK(wetError == PlacementError::Water || wetError == PlacementError::OutOfBounds);
        OLAM_CHECK(!establishCamp(*map, resources, construction, *wet).established && construction.stockpiles().count() == 0);
    }
    OLAM_CHECK(checkCampSite(*map, resources, construction, {0, 0}) == PlacementError::OutOfBounds);

    const FoundingConfig config;
    const FoundingCamp camp = establishCamp(*map, resources, construction, *suggested, config);
    OLAM_CHECK(camp.established && camp.center == *suggested && camp.settlers == config.settlers);
    const Stockpile *stockpile = construction.stockpiles().stockpile(camp.stockpile);
    OLAM_CHECK(stockpile && stockpile->stored == config.goods && stockpile->contains(*suggested));
    const Structure *fire = construction.structure(camp.campfire);
    OLAM_CHECK(fire && fire->furniture == FurnitureKind::CookingHearth && fire->stage == ConstructionStage::Completed);
    // Nothing can go on top of it, and no settler has a bed yet.
    OLAM_CHECK(checkCampSite(*map, resources, construction, *suggested) == PlacementError::Occupied);
    const Housing housing = housingOf(camp.settlers, beds(construction));
    OLAM_CHECK(housing.housed == 0 && housing.homeless == config.settlers);
    OLAM_CHECK(housingOf(4, 10).homeless == 0 && housingOf(4, 10).housed == 4);
}

OLAM_TEST(founding_supplies_build_first_shelters_but_not_everything)
{
    const SettlementMap *map = test::constructionTestMap();
    if (!map)
        return;
    ResourceState resources;
    ConstructionState construction;
    const LocalCoord site = suggestCampSite(*map, resources, construction, mapCenter(*map)).value_or(mapCenter(*map));
    const FoundingCamp camp = establishCamp(*map, resources, construction, site);
    OLAM_CHECK(camp.established);

    // A temporary shelter and a small house, roofs included, fit the founding supplies.
    const OrderId shelter = planNear(*map, resources, construction, TemplateKind::TemporaryShelter, site);
    OLAM_CHECK(shelter.isValid() && buildFromStock(*map, resources, construction, shelter));
    const OrderId house = planNear(*map, resources, construction, TemplateKind::SmallHouse, site);
    OLAM_CHECK(house.isValid() && buildFromStock(*map, resources, construction, house));
    OLAM_CHECK(beds(construction) == 4 + 2);
    OLAM_CHECK(housingOf(camp.settlers, beds(construction)).homeless == camp.settlers - 6);

    // A dormitory as well is beyond them: it waits for gathered wood.
    const OrderId dormitory = planNear(*map, resources, construction, TemplateKind::Dormitory, site);
    OLAM_CHECK(dormitory.isValid());
    construction.confirmOrder(dormitory);
    const GoodAmounts missing = construction.allocateMaterials(dormitory);
    OLAM_CHECK(missing[Good::Wood] > 0);
    // Adding what is missing (as gathering would) finishes it.
    construction.debugAddGoods(camp.stockpile, missing + GoodAmounts{{Good::Wood, 2000}, {Good::Thatch, 1000}});
    OLAM_CHECK(buildFromStock(*map, resources, construction, dormitory));
    OLAM_CHECK(housingOf(camp.settlers, beds(construction)).homeless == 0);
}

OLAM_TEST(settlement_saves_round_trip)
{
    const SettlementMap *map = test::constructionTestMap();
    if (!map)
        return;
    ResourceState resources;
    ConstructionState construction;
    const LocalCoord site = suggestCampSite(*map, resources, construction, mapCenter(*map)).value_or(mapCenter(*map));
    const FoundingCamp camp = establishCamp(*map, resources, construction, site);
    const OrderId shelter = planNear(*map, resources, construction, TemplateKind::TemporaryShelter, site);
    buildFromStock(*map, resources, construction, shelter);
    planNear(*map, resources, construction, TemplateKind::StorageShed, site);
    if (!map->forage().kind.empty())
        resources.harvestForage(*map, 0, 1.0f);

    SettlementSimulation sim(77);
    sim.spawnSettlers(*map, camp.center, camp.settlers);
    sim.setJobTarget(Job::Woodcutter, 2);
    for (int i = 0; i < 500; ++i)
        sim.tick(*map, resources, construction);
    const std::vector<std::uint8_t> bytes = serializeSettlement(*map, resources, construction, camp, sim);
    const auto header = readSettlementHeader(bytes);
    OLAM_CHECK(header && header->worldSeed == map->worldSeed() && header->site == map->site() && header->width == map->width());

    ResourceState loadedResources;
    ConstructionState loadedConstruction;
    FoundingCamp loadedCamp;
    SettlementSimulation loadedSim;
    OLAM_CHECK(!deserializeSettlement(*map, bytes, loadedResources, loadedConstruction, loadedCamp, loadedSim).has_value());
    OLAM_CHECK(loadedSim.hash() == sim.hash() && loadedSim.population() == camp.settlers && loadedSim.jobTarget(Job::Woodcutter) == 2);
    OLAM_CHECK(loadedConstruction.hash() == construction.hash() && loadedConstruction.pendingRoomFunctionCount() == 1);
    OLAM_CHECK(loadedResources.serialize(*map) == resources.serialize(*map));
    OLAM_CHECK(loadedCamp.established && loadedCamp.center == camp.center && loadedCamp.stockpile == camp.stockpile &&
               loadedCamp.campfire == camp.campfire && loadedCamp.settlers == camp.settlers);
    OLAM_CHECK(serializeSettlement(*map, loadedResources, loadedConstruction, loadedCamp, loadedSim) == bytes);

    // A save of another settlement, or a damaged one, is refused and changes nothing.
    auto foreign = bytes;
    foreign[8] ^= 0x01; // world seed
    ConstructionState untouched;
    FoundingCamp untouchedCamp;
    SettlementSimulation untouchedSim;
    ResourceState untouchedResources;
    OLAM_CHECK(deserializeSettlement(*map, foreign, untouchedResources, untouched, untouchedCamp, untouchedSim).has_value());
    auto truncated = bytes;
    truncated.resize(bytes.size() - 7);
    OLAM_CHECK(deserializeSettlement(*map, truncated, untouchedResources, untouched, untouchedCamp, untouchedSim).has_value());
    OLAM_CHECK(untouchedSim.population() == 0);
    OLAM_CHECK(untouched.structureCount() == 0 && !untouchedCamp.established && untouchedResources.changedForageCount() == 0);
    OLAM_CHECK(!readSettlementHeader(std::vector<std::uint8_t>{1, 2, 3}).has_value());
    OLAM_CHECK(settlementSavePath("saves", 12345, {7, 9}) == std::filesystem::path("saves") / "12345_7_9.olamsettlement");
}
