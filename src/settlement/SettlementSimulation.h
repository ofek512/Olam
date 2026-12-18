#pragma once

#include "settlement/Pathfinding.h"
#include "settlement/Population.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace olam
{

    class ByteWriter;
    class ResourceState;
    class SettlementMap;

    // The good a forage patch yields: deadwood is wood, reeds thatch, the rest food.
    Good forageGood(ForageKind kind);

    // Balancing numbers (Phase 4C-4F): plain data so they can come from configuration later.
    struct SimulationConfig
    {
        // Fixed point: 256 per tile. 64 per tick walks 5 tiles per real second at normal speed.
        std::uint16_t walkSpeed = 64;
        // Kilograms a settler carries.
        std::uint32_t carryKg = 50;
        std::uint32_t forageCarryKg = 20;
        // Ticks per unit of builder work (a timber wall needs 60 units).
        std::uint32_t ticksPerWork = 2;
        std::uint32_t fellTicks = 300;
        std::uint32_t forageTicks = 30;
        std::uint32_t quarryTicks = 200;
        // Fields (Phase 4D): ticks of sowing or harvesting per tile, days from sowing to harvest, and the harvest per
        // tile: `yieldBaseKg` plus up to `yieldFertileKg` more on the most fertile ground.
        std::uint32_t farmTicksPerTile = 6;
        std::uint32_t growDays = 6;
        std::uint32_t yieldBaseKg = 1;
        std::uint32_t yieldFertileKg = 3;
        // Roofers' ticks per roof tile.
        std::uint32_t roofTicksPerTile = 4;
        // A meal: kilograms of food, and the share of a full stomach it fills.
        std::uint32_t mealKg = 1;
        std::int32_t mealFood = 70000;
        // Hours of the working day (from, to); the rest is for sleeping.
        std::uint32_t workStartHour = 6;
        std::uint32_t workEndHour = 21;
        // Stock levels the laborers gather towards: wood, thatch, stone, clay (kg), and days of food.
        GoodAmounts targetStock{{Good::Wood, 1500}, {Good::Thatch, 500}, {Good::Stone, 500}, {Good::Clay, 300}};
        std::uint32_t targetFoodDays = 10;
        // Specialist gatherers stop once a good's stock reaches this many times its target.
        std::uint32_t specialistStockFactor = 4;
        // Immigration (Phase 4E): newcomers come at dawn when beds are free, food lasts this many days and the
        // average standard of living reaches `immigrationStandard`.
        std::uint32_t immigrationFoodDays = 7;
        std::uint8_t immigrationStandard = 40;
        std::uint32_t maxImmigrantsPerDay = 4;
        // Settlers below this standard for `leaveAfterDays` days leave.
        std::uint8_t miserableStandard = 25;
        std::uint8_t leaveAfterDays = 3;
        // Phase 5A: families. Each day a single adult finds a partner with this chance (percent, of similar age and
        // not close kin).
        std::uint32_t pairChancePercent = 15;
        // A couple has a child with this chance a year when the mother (16 to 44) has a private bedroom, food lasts
        // `birthFoodDays` and her standard of living reaches `birthStandard`; at most one child a year.
        std::uint32_t birthChancePerYear = 35;
        std::uint32_t birthFoodDays = 5;
        std::uint8_t birthStandard = 40;
        // Settlers starving (fed below 5 % on average) this many days in a row die.
        std::uint8_t starveDays = 3;
    };

    // The crop of a field (Phase 4D): sown, growing for SimulationConfig::growDays, harvested, sown again.
    enum class CropStage : std::uint8_t
    {
        Fallow,
        Growing,
        Ripe,
        Count,
    };

    std::string_view toString(CropStage stage);

    struct Crop
    {
        CropStage stage = CropStage::Fallow;
        // Growing: 0..1000.
        std::uint16_t growth = 0;
    };

    // What the settlement made and used in a day (Phase 4D).
    struct DailyLedger
    {
        std::uint32_t day = 0;
        GoodAmounts gathered;
        GoodAmounts eaten;
        // Taken out of storage for construction and roofs.
        GoodAmounts built;
        std::uint32_t arrived = 0;
        std::uint32_t left = 0;
        // Phase 5A.
        std::uint32_t born = 0;
        std::uint32_t died = 0;
    };

    // Settlers by stage of life.
    struct PopulationCounts
    {
        std::uint32_t children = 0;
        std::uint32_t adults = 0;
        std::uint32_t elders = 0;
        std::uint32_t couples = 0;
    };

    // The local settlement's people and their daily life: a fixed-tick simulation over the map, its natural resources
    // and the construction state (Phase 4C-4F). Phase 5A: settlers age, pair up, have children and die. Settlers walk (A*), sleep, eat from the stockpiles, haul materials and
    // build the player's blueprints, gather wood, food, thatch, stone and clay, and judge their standard of living,
    // which draws newcomers or drives settlers away. Deterministic: settlers act in id order and every random choice
    // hashes the seed, the tick and the settler, so there is no generator state to save.
    class SettlementSimulation
    {
    public:
        explicit SettlementSimulation(std::uint64_t seed = 0, SimulationConfig config = {});

        const SimulationConfig &config() const { return m_config; }

        // The founding settlers, around the camp at `center` (also where newcomers arrive and the homeless sleep):
        // households of couples (some with children) and single adults.
        void spawnSettlers(const SettlementMap &map, LocalCoord center, std::uint32_t count);
        LocalCoord campCenter() const { return m_camp; }

        // One tick.
        void tick(const SettlementMap &map, ResourceState &resources, ConstructionState &construction);

        std::uint64_t ticks() const { return m_tick; }
        // Day 1 starts at 6:00 of tick 0.
        std::uint32_t day() const;
        std::uint32_t minuteOfDay() const;
        bool workingHours() const;

        std::span<const Settler> settlers() const { return m_settlers; }
        const Settler *settler(SettlerId id) const;
        std::size_t population() const { return m_settlers.size(); }
        // Phase 5A: age and stage of life today, and the settlement's make-up.
        std::uint32_t age(const Settler &settler) const { return ageYears(settler, day()); }
        LifeStage stage(const Settler &settler) const { return lifeStage(settler, day()); }
        PopulationCounts counts() const;
        // A settler's living children.
        std::vector<SettlerId> children(SettlerId parent) const;

        // Specialists wanted per job; the other settlers are laborers. Lowest ids are assigned first.
        void setJobTarget(Job job, std::uint32_t count);
        std::uint32_t jobTarget(Job job) const { return m_jobTargets[static_cast<std::size_t>(job)]; }
        std::uint32_t jobCount(Job job) const;

        // Goods lying on the ground (felled wood, cleared sites), waiting to be hauled to a stockpile.
        const std::map<std::uint32_t, GoodAmounts> &piles() const { return m_piles; }
        GoodAmounts pileAt(LocalCoord tile) const;
        GoodAmounts pilesTotal() const;

        // The crop of a field (fallow for an unknown field), and what harvesting it now would yield.
        Crop crop(FieldId field) const;
        std::uint32_t expectedYield(const Field &field) const;

        const DailyLedger &today() const { return m_today; }
        const DailyLedger &yesterday() const { return m_yesterday; }

        // Sleeping places in working bedrooms and dormitories, and settlers who have one.
        std::uint32_t bedCount() const { return m_beds; }
        std::uint32_t housedCount() const;
        // Mean standard of living (0 without settlers).
        std::uint8_t averageStandard() const;
        // Days the stored, unreserved food lasts at the current population.
        std::uint32_t foodDays(const ConstructionState &construction) const;

        // Recent events (arrivals, departures, shortages), newest last.
        const std::vector<std::string> &events() const { return m_events; }

        std::uint64_t hash() const;
        // Versioned binary form (tasks and walks are not kept: settlers choose again after loading).
        std::vector<std::uint8_t> serialize() const;
        std::optional<std::string> deserialize(std::span<const std::uint8_t> bytes);

    private:
        Settler *settlerMut(SettlerId id);
        Settler &spawn(const SettlementMap &map, LocalCoord near, Sex sex, std::int32_t born);
        // A household of at most `room` people arriving near `near` (a single adult, or a couple with children);
        // returns how many came. `salt` varies the rolls.
        std::uint32_t spawnHousehold(const SettlementMap &map, LocalCoord near, std::uint32_t room, std::uint64_t salt);
        // Removes a settler (death or leaving): drops what they carry and widows the partner.
        void removeSettler(SettlerId id);
        // Dawn, Phase 5A: deaths, couples and births.
        void lifeEvents(const SettlementMap &map, const ConstructionState &construction);
        // Work ticks for `baseTicks` at the settler's skill, and practising it.
        std::uint32_t workTicks(const Settler &settler, Skill skill, std::uint32_t baseTicks) const;
        static void practise(Settler &settler, Skill skill, std::uint32_t ticks);
        void act(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, Settler &settler);
        void updateNeeds(Settler &settler);
        // Advances along the path; returns whether the settler is still walking.
        bool walk(const SettlementMap &map, const ConstructionState &construction, Settler &settler);
        // Starts a walk to `goal`; false (and the task is dropped) if there is no way.
        bool walkTo(const SettlementMap &map, const ConstructionState &construction, Settler &settler, TileRect goal);
        void chooseTask(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction, Settler &settler);
        bool chooseWork(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction, Settler &settler,
                        Job job);
        void runTask(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, Settler &settler);
        void finish(Settler &settler, std::uint64_t idleTicks = 0);
        // Turns the task into carrying what the settler holds to the nearest stockpile.
        void storeCarried(Settler &settler);

        // Work finders; each fills the settler's task and returns whether it found something.
        bool findBuild(const ConstructionState &construction, Settler &settler) const;
        bool findRoof(const ConstructionState &construction, Settler &settler) const;
        bool findSupply(const ConstructionState &construction, Settler &settler) const;
        bool findPile(const ConstructionState &construction, Settler &settler) const;
        bool findTree(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction, Settler &settler) const;
        // Forage patches yielding `want` (food, thatch from reeds, wood from deadwood).
        bool findForage(const SettlementMap &map, const ResourceState &resources, Settler &settler, LocalCoord near, int radius,
                        Good want) const;
        bool findQuarry(const SettlementMap &map, const ConstructionState &construction, Settler &settler, Good good);
        bool findFarm(const ConstructionState &construction, Settler &settler) const;
        // Stock levels gathered towards (food scales with the population).
        GoodAmounts stockTargets() const;

        // Bed assignment and working room services, after construction or population changes.
        void assignBeds(const ConstructionState &construction);
        // Dawn: standards of living, departures, arrivals, regrowth, the ledger.
        void dawn(const SettlementMap &map, ResourceState &resources, const ConstructionState &construction);
        void reassignJobs();
        void addPile(LocalCoord tile, const GoodAmounts &goods);
        void event(std::string text);
        // A random number below `bound` for a purpose, from the seed, the tick and `salt`.
        std::uint32_t roll(std::uint64_t purpose, std::uint64_t salt, std::uint32_t bound) const;
        bool blocked(std::uint64_t key) const;
        void block(std::uint64_t key);
        void write(ByteWriter &writer) const;

        SimulationConfig m_config;
        std::uint64_t m_seed = 0;
        std::uint64_t m_tick = 0;
        LocalCoord m_camp;
        std::vector<Settler> m_settlers;
        std::uint32_t m_nextSettlerId = 1;
        std::array<std::uint32_t, kJobCount> m_jobTargets{};
        std::map<std::uint32_t, GoodAmounts> m_piles;
        // Field id -> crop.
        std::map<std::uint32_t, Crop> m_crops;
        DailyLedger m_today;
        DailyLedger m_yesterday;
        std::vector<std::string> m_events;
        // Derived (not saved): beds, services bonus, quarry spots, targets that could not be reached.
        std::uint32_t m_beds = 0;
        std::uint8_t m_services = 0;
        bool m_noBedsReported = false;
        std::uint64_t m_bedsRevision = ~0ull;
        std::size_t m_bedsPopulation = 0;
        std::map<std::uint8_t, LocalCoord> m_quarries;
        std::map<std::uint64_t, std::uint64_t> m_blocked;
        PathFinder m_paths;
    };

} // namespace olam
