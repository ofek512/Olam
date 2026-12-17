#pragma once

#include "core/types/StrongId.h"
#include "settlement/ConstructionState.h"
#include "settlement/Goods.h"
#include "settlement/RoomFunctions.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace olam
{

    // Settlers of the local settlement (Phase 4C-4F): individual people with a position, a job, a task, needs, a
    // bed and a standard of living. Simulated by SettlementSimulation; no SDL.

    struct SettlerTag;
    using SettlerId = StrongId<SettlerTag>;

    // Time: the settlement advances in fixed ticks, 20 per real second at normal speed, so a day lasts six real
    // minutes. Walking and working are faster than "real" time, as in other colony games.
    constexpr std::uint32_t kTicksPerHour = 300;
    constexpr std::uint32_t kTicksPerDay = 24 * kTicksPerHour;
    constexpr std::uint32_t kDaysPerYear = 48;
    // Needs run from 0 (none) to kNeedFull.
    constexpr std::int32_t kNeedFull = 100000;

    // What a settler is employed as. Laborers do whatever is most needed; specialists do their job first and help
    // out when it has nothing to do. Persisted: append only, never reorder.
    enum class Job : std::uint8_t
    {
        Laborer,
        Builder,
        Hauler,
        Woodcutter,
        Forager,
        Quarrier,
        // Phase 4D: sows and harvests fields.
        Farmer,
        Count,
    };

    constexpr std::size_t kJobCount = static_cast<std::size_t>(Job::Count);
    std::string_view toString(Job job);
    std::string_view describe(Job job);

    // What a settler is doing. Tasks are not saved: a loaded settler picks a new one.
    enum class TaskKind : std::uint8_t
    {
        None,
        Idle,
        Sleep,
        Eat,
        // Work on a structure of a construction order.
        Build,
        // Build a room's roof.
        Roof,
        // Carry an order's reserved goods from a stockpile to its site.
        Supply,
        // Carry goods (a ground pile, or what the settler holds) to a stockpile.
        Store,
        Fell,
        Forage,
        Quarry,
        // Sow or harvest a field.
        Farm,
        Count,
    };

    std::string_view toString(TaskKind kind);

    struct Task
    {
        TaskKind kind = TaskKind::None;
        // Stage within the task, e.g. 0 walking to the source, 1 working there, 2 walking to the destination.
        std::uint8_t step = 0;
        // Ticks of work left at the current step.
        std::uint32_t timer = 0;
        StructureId structure;
        OrderId order;
        StockpileId stockpile;
        RoomId room;
        FieldId field;
        // Tree, forage patch, quarry, ground pile or sleeping spot.
        LocalCoord target;
        // Supply: goods claimed at the stockpile (not picked up yet).
        GoodAmounts load;
        // Quarry: stone or clay.
        Good good = Good::Stone;
        // Forage: patches visited on this trip.
        std::uint8_t visits = 0;
    };

    // Standard of living (Phase 4F), each part 0..100. It will later feed into needs for goods and wealth (Victoria 3);
    // for now housing, food, sleep and the services of working rooms.
    struct LivingStandard
    {
        std::uint8_t housing = 0;
        std::uint8_t food = 0;
        std::uint8_t rest = 0;
        // Bonus from working kitchens, dining halls, shrines and infirmaries.
        std::uint8_t services = 0;
        std::uint8_t total = 0;
    };

    // Housing part from where a settler sleeps: the camp (no bed), a communal or a private room with its comfort.
    std::uint8_t housingScore(HousingKind housing, std::uint8_t comfort);
    // Weighted total: housing 40 %, food 35 %, rest 25 %, plus services, at most 100.
    LivingStandard scoreLiving(std::uint8_t housing, std::uint8_t food, std::uint8_t rest, std::uint8_t services);

    struct Settler
    {
        SettlerId id;
        std::string name;
        Job job = Job::Laborer;
        LocalCoord tile;
        // Remaining steps of the current walk; `progress` (0..255) is how far towards path[pathIndex].
        std::vector<LocalCoord> path;
        std::uint32_t pathIndex = 0;
        std::uint16_t progress = 0;
        Task task;
        GoodAmounts carrying;
        std::int32_t food = kNeedFull;
        std::int32_t rest = kNeedFull;
        bool asleep = false;
        // Assigned bed (a piece of furniture and one of its sleeping places); invalid: sleeps at the camp.
        StructureId bed;
        std::uint8_t bedSlot = 0;
        HousingKind housing = HousingKind::None;
        std::uint8_t comfort = 0;
        // Today's tallies for the standard of living: summed food level, ticks asleep in a bed and in the open.
        std::uint64_t foodSum = 0;
        std::uint32_t foodSamples = 0;
        std::uint32_t sleptInBed = 0;
        std::uint32_t sleptRough = 0;
        LivingStandard standard;
        // Consecutive days with a miserable standard of living; settlers leave after a few.
        std::uint8_t unhappyDays = 0;
        // Consecutive failed walks (a settler walled in is moved out after a few).
        std::uint8_t failedPaths = 0;
        // Tick before which an idle settler does not look for work again.
        std::uint64_t idleUntil = 0;

        bool walking() const { return pathIndex < path.size(); }
    };

    // A deterministic name from a number (syllables, no external data).
    std::string settlerName(std::uint64_t value);

} // namespace olam
