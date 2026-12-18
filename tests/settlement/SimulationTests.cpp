#include "TestFramework.h"
#include "settlement/ConstructionTestUtil.h"
#include "settlement/FoundingCamp.h"
#include "settlement/SettlementSimulation.h"
#include "settlement/Templates.h"

#include <algorithm>
#include <limits>
#include <vector>

using namespace olam;

namespace
{

    // A founded settlement: camp, stockpile and settlers on the wooded test map.
    struct Colony
    {
        const SettlementMap *map = nullptr;
        ResourceState resources;
        ConstructionState construction;
        FoundingCamp camp;
        SettlementSimulation sim;

        void run(std::uint32_t ticks)
        {
            for (std::uint32_t i = 0; i < ticks; ++i)
                sim.tick(*map, resources, construction);
        }

        // Runs until `done` holds (checked each hour), at most `maxTicks`; returns the ticks run.
        template <typename Done>
        std::uint32_t runUntil(Done done, std::uint32_t maxTicks)
        {
            std::uint32_t ticks = 0;
            while (ticks < maxTicks && !done())
            {
                run(kTicksPerHour);
                ticks += kTicksPerHour;
            }
            return ticks;
        }

        GoodAmounts stored() const { return construction.stockpiles().totalStored(); }
    };

    std::unique_ptr<Colony> found(std::uint32_t settlers = 12, GoodAmounts goods = defaultFoundingGoods(), SimulationConfig config = {})
    {
        auto colony = std::make_unique<Colony>();
        colony->sim = SettlementSimulation(1234, config);
        colony->map = test::constructionTestMap();
        OLAM_CHECK(colony->map != nullptr);
        if (!colony->map)
            return nullptr;
        const LocalCoord center{colony->map->width() / 2, colony->map->height() / 2};
        const auto site = suggestCampSite(*colony->map, colony->resources, colony->construction, center);
        OLAM_CHECK(site.has_value());
        if (!site)
            return nullptr;
        colony->camp = establishCamp(*colony->map, colony->resources, colony->construction, *site, {.goods = goods, .settlers = settlers});
        colony->sim.spawnSettlers(*colony->map, *site, settlers);
        return colony;
    }

    // A template blueprint near the camp, confirmed.
    OrderId planNear(Colony &c, TemplateKind kind)
    {
        const LocalCoord near = c.camp.center;
        for (int r = 5; r < 80; r += 2)
        {
            for (const LocalCoord offset : {LocalCoord{r, 0}, LocalCoord{0, r}, LocalCoord{-r, 0}, LocalCoord{0, -r}})
            {
                const BuildingTemplate positioned = positionTemplate(buildingTemplate(kind), {near.x + offset.x, near.y + offset.y}, 0);
                const PlacementOptions plan{.stage = ConstructionStage::Planned};
                if (!placementAllowed(checkTemplate(*c.map, c.resources, c.construction, positioned).worst, plan))
                    continue;
                const OrderId order = placeTemplate(*c.map, c.resources, c.construction, positioned, plan).order;
                c.construction.confirmOrder(order);
                return order;
            }
        }
        return {};
    }

} // namespace

OLAM_TEST(paths_go_around_walls_and_water_and_through_doors)
{
    const SettlementMap *map = test::constructionTestMap();
    if (!map)
        return;
    const auto area = test::findClearArea(*map, 5, 5);
    OLAM_CHECK(area.has_value());
    if (!area)
        return;
    ResourceState resources;
    ConstructionState construction;
    PathFinder paths;
    const LocalCoord inside{area->x + 2, area->y + 2};
    const LocalCoord outside{area->x - 3, area->y + 2};
    const auto open = paths.find(*map, construction, outside, TileRect::of(inside));
    OLAM_CHECK(open && open->size() == 5 && open->back() == inside);
    // Already there: an empty path.
    OLAM_CHECK(paths.find(*map, construction, inside, TileRect::of(inside))->empty());

    // A closed room cannot be entered; a door opens it, and only a completed wall blocks.
    for (const LocalEdge edge : test::outlineEdges({area->x + 1, area->y + 1}, 3, 3))
        construction.placeEdge(*map, resources, StructureKind::Wall, StructureMaterial::Timber, edge);
    OLAM_CHECK(!paths.find(*map, construction, outside, TileRect::of(inside)).has_value());
    construction.placeEdge(*map, resources, StructureKind::Door, StructureMaterial::Timber, {area->x + 1, area->y + 2, EdgeAxis::West});
    const auto viaDoor = paths.find(*map, construction, outside, TileRect::of(inside));
    OLAM_CHECK(viaDoor && viaDoor->size() == 5);
    OLAM_CHECK(paths.find(*map, construction, outside, TileRect::of(inside)) == viaDoor);
    for (std::size_t i = 0; i + 1 < viaDoor->size(); ++i)
        OLAM_CHECK(canStep(*map, construction, (*viaDoor)[i], (*viaDoor)[i + 1]));

    // Deep water is never entered.
    const auto deep = test::findTile(*map, [&](LocalCoord t)
                                     {
                                         const LocalWater w = map->terrain().water[map->index(t)];
                                         return w == LocalWater::River || w == LocalWater::Lake || w == LocalWater::Creek;
                                     });
    if (deep)
    {
        OLAM_CHECK(!walkable(*map, *deep));
        OLAM_CHECK(!paths.find(*map, construction, outside, TileRect::of(*deep)).has_value());
    }
    // Too far for the search window.
    OLAM_CHECK(!paths.find(*map, construction, {2, 2}, TileRect::of({map->width() - 3, map->height() - 3})).has_value() ||
               map->width() <= PathFinder::kMaxWindowSide);
}

OLAM_TEST(living_standard_weighs_housing_food_and_rest)
{
    OLAM_CHECK(housingScore(HousingKind::None, 90) == 10);
    OLAM_CHECK(housingScore(HousingKind::Private, 60) > housingScore(HousingKind::Communal, 60));
    OLAM_CHECK(housingScore(HousingKind::Private, 100) == 100);
    const LivingStandard camp = scoreLiving(housingScore(HousingKind::None, 0), 100, 40, 0);
    const LivingStandard home = scoreLiving(housingScore(HousingKind::Private, 60), 100, 100, 8);
    OLAM_CHECK(camp.total == (10 * 40 + 100 * 35 + 40 * 25) / 100);
    OLAM_CHECK(home.total > camp.total && home.services == 8);
    OLAM_CHECK(scoreLiving(100, 100, 100, 50).total == 100);
    OLAM_CHECK(settlerName(7) == settlerName(7) && !settlerName(7).empty());
}

OLAM_TEST(settlers_live_through_a_day_at_the_camp)
{
    auto c = found();
    if (!c)
        return;
    OLAM_CHECK(c->sim.population() == 12 && c->sim.day() == 1 && c->sim.minuteOfDay() == 6 * 60);
    // Every settler stands on walkable ground near the camp.
    for (const Settler &s : c->sim.settlers())
        OLAM_CHECK(walkable(*c->map, s.tile) && std::abs(s.tile.x - c->camp.center.x) <= 16);

    // Through the evening they gather (nothing to build); at night they sleep at the camp.
    c->run(16 * kTicksPerHour);
    OLAM_CHECK(!c->sim.workingHours());
    c->run(kTicksPerHour);
    const auto asleep = std::count_if(c->sim.settlers().begin(), c->sim.settlers().end(), [](const Settler &s) { return s.asleep; });
    OLAM_CHECK(asleep >= 10);
    OLAM_CHECK(c->sim.housedCount() == 0);

    // A new day: they ate from the stores and their standard of living reflects the camp.
    c->run(kTicksPerDay - 17 * kTicksPerHour + 1);
    OLAM_CHECK(c->sim.day() == 2);
    OLAM_CHECK(c->sim.yesterday().eaten[Good::Food] >= 10);
    // The stores were full, so nobody went gathering.
    OLAM_CHECK(c->sim.yesterday().gathered.total() == 0);
    for (const Settler &s : c->sim.settlers())
        OLAM_CHECK(s.standard.housing == 10 && s.standard.food > 50);
    OLAM_CHECK(c->sim.averageStandard() > 30 && c->sim.averageStandard() < 70);
}

OLAM_TEST(settlers_supply_and_build_a_blueprint)
{
    auto c = found();
    if (!c)
        return;
    const OrderId order = planNear(*c, TemplateKind::TemporaryShelter);
    OLAM_CHECK(order.isValid());
    const GoodAmounts cost = c->construction.orderCost(order);
    const GoodAmounts before = c->stored();

    // Laborers haul the reserved timber and build; the order closes and the room becomes a dormitory.
    const std::uint32_t ticks = c->runUntil([&]() { return !c->construction.order(order); }, 3 * kTicksPerDay);
    OLAM_CHECK(!c->construction.order(order));
    OLAM_CHECK(ticks < 2 * kTicksPerDay);
    OLAM_CHECK(c->construction.rooms().roomCount() == 1);
    const RoomId room = c->construction.rooms().roomIds().front();
    OLAM_CHECK(c->construction.rooms().room(room)->function == RoomFunction::Dormitory);
    // Its cost left the stockpile (nothing was lost on the way); trees cleared on the site gave wood.
    OLAM_CHECK(c->stored()[Good::Thatch] <= before[Good::Thatch] - cost[Good::Thatch]);
    OLAM_CHECK(c->sim.today().built.total() + c->sim.yesterday().built.total() >= cost.total());

    // Builders roof it, and the four beds are given out.
    c->runUntil([&]() { return c->construction.rooms().room(room)->roofComplete() && c->sim.housedCount() == 4; }, kTicksPerDay);
    OLAM_CHECK(c->construction.rooms().room(room)->roofComplete());
    OLAM_CHECK(c->sim.bedCount() == 4 && c->sim.housedCount() == 4);
    // Housed settlers sleep in their beds at night.
    c->runUntil([&]() { return !c->sim.workingHours() && c->sim.minuteOfDay() >= 23 * 60; }, kTicksPerDay);
    const auto inBed = std::count_if(c->sim.settlers().begin(), c->sim.settlers().end(), [&](const Settler &s)
                                     { return s.asleep && s.bed.isValid() && c->construction.rooms().roomAt(s.tile) == room; });
    OLAM_CHECK(inBed >= 3);
}

OLAM_TEST(gatherers_fill_the_stockpiles)
{
    // Few supplies: laborers gather what runs shortest; specialists follow their trade.
    auto c = found(8, {{Good::Food, 300}});
    if (!c)
        return;
    c->sim.setJobTarget(Job::Woodcutter, 2);
    c->sim.setJobTarget(Job::Forager, 2);
    c->sim.setJobTarget(Job::Quarrier, 1);
    OLAM_CHECK(c->sim.jobCount(Job::Woodcutter) == 2 && c->sim.jobCount(Job::Laborer) == 3);
    // The laborers most skilled at a job take it (Phase 5A); lowering a target sends the newest back.
    const auto woodcutting = [](const Settler &s) { return s.experience[static_cast<std::size_t>(Skill::Woodcutting)]; };
    std::uint32_t leastWoodcutter = std::numeric_limits<std::uint32_t>::max();
    SettlerId firstWoodcutter;
    for (const Settler &s : c->sim.settlers())
    {
        if (s.job != Job::Woodcutter)
            continue;
        leastWoodcutter = std::min(leastWoodcutter, woodcutting(s));
        if (!firstWoodcutter.isValid())
            firstWoodcutter = s.id;
    }
    for (const Settler &s : c->sim.settlers())
    {
        if (s.job == Job::Laborer && c->sim.stage(s) != LifeStage::Child)
            OLAM_CHECK(woodcutting(s) <= leastWoodcutter);
    }
    c->run(10 * kTicksPerHour);
    const GoodAmounts stored = c->stored();
    OLAM_CHECK(stored[Good::Wood] > 0);
    OLAM_CHECK(c->resources.felledTreeCount() > 0);
    OLAM_CHECK(stored[Good::Stone] + stored[Good::Clay] > 0 || c->sim.today().gathered[Good::Stone] + c->sim.today().gathered[Good::Clay] == 0);
    OLAM_CHECK(c->sim.today().gathered.total() >= stored[Good::Wood] / 2);
    c->sim.setJobTarget(Job::Woodcutter, 1);
    OLAM_CHECK(c->sim.jobCount(Job::Woodcutter) == 1 && c->sim.settler(firstWoodcutter)->job == Job::Woodcutter);
}

OLAM_TEST(beds_food_and_standing_draw_newcomers_and_misery_drives_settlers_away)
{
    // Instant dormitory (12 beds) for 4 settlers with plenty of food: newcomers arrive at dawn.
    auto c = found(4, test::plentyOfGoods());
    if (!c)
        return;
    const LocalCoord at = [&]()
    {
        for (int r = 5; r < 80; r += 2)
        {
            const BuildingTemplate t = positionTemplate(buildingTemplate(TemplateKind::Dormitory), {c->camp.center.x + r, c->camp.center.y}, 0);
            if (placementAllowed(checkTemplate(*c->map, c->resources, c->construction, t).worst, {.clearObstructions = true}))
                return LocalCoord{c->camp.center.x + r, c->camp.center.y};
        }
        return LocalCoord{};
    }();
    placeTemplate(*c->map, c->resources, c->construction, positionTemplate(buildingTemplate(TemplateKind::Dormitory), at, 0),
                  {.clearObstructions = true});
    c->construction.buildRoof(c->construction.rooms().roomAt(at));
    c->runUntil([&]() { return c->sim.day() >= 4; }, 4 * kTicksPerDay);
    OLAM_CHECK(c->sim.population() > 4 && c->sim.population() <= 12);
    OLAM_CHECK(c->sim.yesterday().arrived + c->sim.today().arrived > 0 || c->sim.population() > 4);
    OLAM_CHECK(!c->sim.events().empty());

    // No food, and none to be found: hungry settlers sleeping rough grow miserable and leave, one a day.
    SimulationConfig barren;
    barren.forageCarryKg = 0;
    auto poor = found(3, {}, barren);
    if (!poor)
        return;
    poor->runUntil([&]() { return poor->sim.population() < 3; }, 8 * kTicksPerDay);
    OLAM_CHECK(poor->sim.population() < 3);
    OLAM_CHECK(poor->sim.settlers().empty() || poor->sim.settlers().front().standard.total < 40);
}

OLAM_TEST(simulation_is_deterministic_and_round_trips)
{
    const auto run = []()
    {
        auto c = found();
        if (!c)
            return std::uint64_t{0};
        planNear(*c, TemplateKind::StorageShed);
        c->sim.setJobTarget(Job::Woodcutter, 2);
        c->run(kTicksPerDay / 2);
        return c->sim.hash() ^ c->construction.hash();
    };
    const std::uint64_t first = run();
    OLAM_CHECK(first != 0 && run() == first);

    auto c = found();
    if (!c)
        return;
    c->sim.setJobTarget(Job::Forager, 3);
    c->run(kTicksPerDay + kTicksPerHour);
    const auto bytes = c->sim.serialize();
    SettlementSimulation loaded;
    OLAM_CHECK(!loaded.deserialize(bytes).has_value());
    OLAM_CHECK(loaded.hash() == c->sim.hash() && loaded.serialize() == bytes);
    OLAM_CHECK(loaded.population() == c->sim.population() && loaded.jobTarget(Job::Forager) == 3 && loaded.day() == c->sim.day());
    auto truncated = bytes;
    truncated.resize(bytes.size() / 2);
    OLAM_CHECK(loaded.deserialize(truncated).has_value() && loaded.hash() == c->sim.hash());
    // A loaded settlement goes on (settlers pick new tasks).
    loaded.tick(*c->map, c->resources, c->construction);
    OLAM_CHECK(loaded.ticks() == c->sim.ticks() + 1);
}

OLAM_TEST(fields_are_sown_grown_and_harvested)
{
    auto c = found(6);
    if (!c)
        return;
    // A 6 x 6 field on the fertile ground nearest the camp (trees cleared).
    FieldId field;
    LocalCoord best;
    int bestDistance = std::numeric_limits<int>::max();
    for (int y = 8; y + 6 < c->map->height() - 8; y += 3)
    {
        for (int x = 8; x + 6 < c->map->width() - 8; x += 3)
        {
            const int d = std::abs(x - c->camp.center.x) + std::abs(y - c->camp.center.y);
            const PlacementError error = c->construction.checkField(*c->map, c->resources, {x, y}, {x + 5, y + 5});
            if (d < bestDistance && (error == PlacementError::None || isClearable(error)))
            {
                best = {x, y};
                bestDistance = d;
            }
        }
    }
    OLAM_CHECK(bestDistance < std::numeric_limits<int>::max());
    if (bestDistance < std::numeric_limits<int>::max())
        field = c->construction.createField(*c->map, c->resources, best, {best.x + 5, best.y + 5}, true).id;
    OLAM_CHECK(field.isValid());
    if (!field.isValid())
        return;
    const Field &f = *c->construction.field(field);
    OLAM_CHECK(f.tiles() == 36 && f.fertility >= kMinFieldFertility);
    // Nothing can be built on it.
    OLAM_CHECK(c->construction.checkFloor(*c->map, c->resources, StructureMaterial::PackedEarth, f.min) == PlacementError::Occupied);
    OLAM_CHECK(c->construction.checkStockpile(*c->map, c->resources, f.min, f.min) == PlacementError::Occupied);

    c->sim.setJobTarget(Job::Farmer, 2);
    c->runUntil([&]() { return c->sim.crop(field).stage == CropStage::Growing; }, kTicksPerDay);
    OLAM_CHECK(c->sim.crop(field).stage == CropStage::Growing);
    // A few days later it is ripe, harvested and its food hauled in.
    const std::uint32_t harvest = c->sim.expectedYield(f);
    OLAM_CHECK(harvest >= 36);
    std::uint32_t gathered = 0;
    c->runUntil([&]()
                {
                    gathered = std::max(gathered, c->sim.today().gathered[Good::Food]);
                    return gathered >= harvest;
                },
                (c->sim.config().growDays + 3) * kTicksPerDay);
    OLAM_CHECK(gathered >= harvest);
    // Fields are construction data and round trip with it; crops with the simulation.
    ConstructionState loaded;
    OLAM_CHECK(!loaded.deserialize(*c->map, c->construction.serialize(*c->map)).has_value());
    OLAM_CHECK(loaded.field(field) && loaded.field(field)->fertility == f.fertility && loaded.hash() == c->construction.hash());
    SettlementSimulation sim;
    OLAM_CHECK(!sim.deserialize(c->sim.serialize()).has_value());
    OLAM_CHECK(sim.crop(field).stage == c->sim.crop(field).stage);
    // Infertile or occupied ground is refused.
    OLAM_CHECK(c->construction.checkField(*c->map, c->resources, f.min, f.max) == PlacementError::Occupied);
}
