#include "settlement/SettlementSimulation.h"

#include "core/random/Pcg32.h"
#include "core/random/Seed.h"
#include "core/serialization/ByteReader.h"
#include "core/serialization/ByteWriter.h"
#include "settlement/ResourceState.h"
#include "settlement/SettlementMap.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <limits>
#include <set>
#include <utility>

namespace olam
{

    namespace
    {

        constexpr std::uint32_t kMagic = 0x4D534C4F; // "OLSM"
        // Version 2 (Phase 5A): sex, birth day, family, skills; born and died in the ledger.
        constexpr std::uint32_t kVersion = 2;
        constexpr std::size_t kMaxEvents = 8;
        constexpr std::uint32_t kMaxSettlers = 100000;
        // Ticks an idle settler waits before looking for work again, and a target that could not be reached is
        // left alone.
        constexpr std::uint64_t kIdleTicks = 60;
        constexpr std::uint64_t kBlockTicks = 600;
        // Search radii (tiles).
        constexpr int kTreeRadius = 250;
        constexpr int kForageRadius = 60;
        constexpr int kForageNextRadius = 12;
        constexpr int kQuarryRadius = 200;
        constexpr std::uint8_t kMinTreeGrowth = 60;
        constexpr std::uint8_t kForageVisits = 5;

        // Purposes of random rolls.
        enum : std::uint64_t
        {
            kRollSpawn = 1,
            kRollName,
            kRollIdle,
            kRollStroll,
            kRollImmigrants,
            kRollCamp,
            kRollHousehold,
            kRollAge,
            kRollSex,
            kRollSkill,
            kRollPair,
            kRollBirth,
            kRollDeath,
        };

        std::uint32_t tileKey(LocalCoord tile) { return (static_cast<std::uint32_t>(tile.y) << 16) | static_cast<std::uint32_t>(tile.x); }
        LocalCoord keyTile(std::uint32_t key) { return {static_cast<std::int32_t>(key & 0xFFFFu), static_cast<std::int32_t>(key >> 16)}; }

        int distance(LocalCoord a, LocalCoord b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); }

        TileRect expand(TileRect r, int by) { return {{r.min.x - by, r.min.y - by}, {r.max.x + by, r.max.y + by}}; }

        // Where a builder can stand to work on a structure: on or next to it (a wall can be raised from outside).
        TileRect workRect(const Structure &s)
        {
            switch (s.kind)
            {
            case StructureKind::Floor:
                return expand(TileRect::of(s.tile), 1);
            case StructureKind::Furniture:
            {
                const CellRect cells = furnitureCells(s);
                return expand({cellTile(cells.min), cellTile({cells.max.x - 1, cells.max.y - 1})}, 1);
            }
            default:
            {
                const auto [a, b] = edgeTiles(s.edge());
                return expand({{std::min(a.x, b.x), std::min(a.y, b.y)}, {std::max(a.x, b.x), std::max(a.y, b.y)}}, 1);
            }
            }
        }

        LocalCoord siteTile(const Structure &s) { return s.kind == StructureKind::Furniture ? cellTile(s.tile) : s.tile; }

        TileRect stockpileRect(const Stockpile &s) { return {s.min, s.max}; }

        // Fills a load of at most `capacity` kg from `goods`, good by good.
        GoodAmounts fill(const GoodAmounts &goods, std::uint32_t capacity)
        {
            GoodAmounts load;
            for (std::size_t g = 0; g < kGoodCount && capacity > 0; ++g)
            {
                const std::uint32_t amount = std::min(goods.kg[g], capacity);
                load.kg[g] = amount;
                capacity -= amount;
            }
            return load;
        }

        // Tiles in rings of growing radius around `center`, each row by row, until `visit` returns true.
        template <typename Visit>
        bool rings(LocalCoord center, int maxRadius, Visit visit)
        {
            for (int r = 0; r <= maxRadius; ++r)
            {
                for (int dy = -r; dy <= r; ++dy)
                {
                    const bool edgeRow = dy == -r || dy == r;
                    for (int dx = -r; dx <= r; dx += edgeRow ? 1 : 2 * r)
                    {
                        if (visit(LocalCoord{center.x + dx, center.y + dy}))
                            return true;
                        if (r == 0)
                            break;
                    }
                }
            }
            return false;
        }

        std::uint64_t key(TaskKind kind, std::uint64_t id) { return (static_cast<std::uint64_t>(kind) << 56) | id; }

        void writeGoods(ByteWriter &writer, const GoodAmounts &goods)
        {
            for (const std::uint32_t kg : goods.kg)
                writer.write(kg);
        }

        void readGoods(ByteReader &reader, GoodAmounts &goods)
        {
            for (std::uint32_t &kg : goods.kg)
                reader.read(kg);
        }

        void writeLedger(ByteWriter &writer, const DailyLedger &ledger)
        {
            writer.write(ledger.born);
            writer.write(ledger.died);
            writer.write(ledger.day);
            writeGoods(writer, ledger.gathered);
            writeGoods(writer, ledger.eaten);
            writeGoods(writer, ledger.built);
            writer.write(ledger.arrived);
            writer.write(ledger.left);
        }

        void readLedger(ByteReader &reader, DailyLedger &ledger, std::uint32_t version)
        {
            if (version >= 2)
            {
                reader.read(ledger.born);
                reader.read(ledger.died);
            }
            reader.read(ledger.day);
            readGoods(reader, ledger.gathered);
            readGoods(reader, ledger.eaten);
            readGoods(reader, ledger.built);
            reader.read(ledger.arrived);
            reader.read(ledger.left);
        }

    } // namespace

    std::string_view toString(CropStage stage)
    {
        switch (stage)
        {
        case CropStage::Fallow:
            return "fallow";
        case CropStage::Growing:
            return "growing";
        case CropStage::Ripe:
            return "ripe";
        case CropStage::Count:
            break;
        }
        return "?";
    }

    Good forageGood(ForageKind kind)
    {
        if (kind == ForageKind::Deadwood)
            return Good::Wood;
        return kind == ForageKind::Reeds ? Good::Thatch : Good::Food;
    }

    SettlementSimulation::SettlementSimulation(std::uint64_t seed, SimulationConfig config) : m_config(std::move(config)), m_seed(seed)
    {
        m_today.day = 1;
    }

    std::uint32_t SettlementSimulation::day() const
    {
        return static_cast<std::uint32_t>((m_tick + 6 * kTicksPerHour) / kTicksPerDay) + 1;
    }

    std::uint32_t SettlementSimulation::minuteOfDay() const
    {
        return static_cast<std::uint32_t>((m_tick + 6 * kTicksPerHour) % kTicksPerDay * 1440 / kTicksPerDay);
    }

    bool SettlementSimulation::workingHours() const
    {
        const std::uint32_t hour = minuteOfDay() / 60;
        return hour >= m_config.workStartHour && hour < m_config.workEndHour;
    }

    const Settler *SettlementSimulation::settler(SettlerId id) const
    {
        const auto it = std::lower_bound(m_settlers.begin(), m_settlers.end(), id, [](const Settler &s, SettlerId v) { return s.id < v; });
        return it != m_settlers.end() && it->id == id ? &*it : nullptr;
    }

    Settler *SettlementSimulation::settlerMut(SettlerId id)
    {
        return const_cast<Settler *>(std::as_const(*this).settler(id));
    }

    std::uint32_t SettlementSimulation::jobCount(Job job) const
    {
        return static_cast<std::uint32_t>(std::count_if(m_settlers.begin(), m_settlers.end(), [&](const Settler &s) { return s.job == job; }));
    }

    void SettlementSimulation::setJobTarget(Job job, std::uint32_t count)
    {
        if (job == Job::Laborer || job >= Job::Count)
            return;
        m_jobTargets[static_cast<std::size_t>(job)] = std::min<std::uint32_t>(count, kMaxSettlers);
        reassignJobs();
    }

    void SettlementSimulation::reassignJobs()
    {
        // Children have no job.
        for (Settler &s : m_settlers)
        {
            if (stage(s) == LifeStage::Child)
                s.job = Job::Laborer;
        }
        // Too many: the newest specialists go back to laboring. Too few: the laborers most skilled at the job take it
        // (the oldest first among equals).
        for (std::size_t j = 1; j < kJobCount; ++j)
        {
            const auto job = static_cast<Job>(j);
            std::uint32_t count = jobCount(job);
            for (auto it = m_settlers.rbegin(); it != m_settlers.rend() && count > m_jobTargets[j]; ++it)
            {
                if (it->job == job)
                {
                    it->job = Job::Laborer;
                    --count;
                }
            }
        }
        for (std::size_t j = 1; j < kJobCount; ++j)
        {
            const auto job = static_cast<Job>(j);
            std::uint32_t count = jobCount(job);
            const Skill skill = jobSkill(job);
            while (count < m_jobTargets[j])
            {
                Settler *best = nullptr;
                for (Settler &s : m_settlers)
                {
                    if (s.job != Job::Laborer || stage(s) == LifeStage::Child)
                        continue;
                    if (!best || (skill != Skill::Count && s.experience[static_cast<std::size_t>(skill)] > best->experience[static_cast<std::size_t>(skill)]))
                        best = &s;
                }
                if (!best)
                    break;
                best->job = job;
                ++count;
            }
        }
    }

    PopulationCounts SettlementSimulation::counts() const
    {
        PopulationCounts counts;
        for (const Settler &s : m_settlers)
        {
            switch (stage(s))
            {
            case LifeStage::Child:
                ++counts.children;
                break;
            case LifeStage::Adult:
                ++counts.adults;
                break;
            case LifeStage::Elder:
                ++counts.elders;
                break;
            }
            if (s.partner.isValid() && s.id < s.partner)
                ++counts.couples;
        }
        return counts;
    }

    std::vector<SettlerId> SettlementSimulation::children(SettlerId parent) const
    {
        std::vector<SettlerId> out;
        for (const Settler &s : m_settlers)
        {
            if (s.mother == parent || s.father == parent)
                out.push_back(s.id);
        }
        return out;
    }

    std::uint32_t SettlementSimulation::workTicks(const Settler &s, Skill skill, std::uint32_t baseTicks) const
    {
        const std::uint8_t level = skill == Skill::Count ? 0 : s.skill(skill);
        return std::max<std::uint32_t>(1, baseTicks * 100 / workSpeed(level, stage(s)));
    }

    void SettlementSimulation::practise(Settler &s, Skill skill, std::uint32_t ticks)
    {
        if (skill == Skill::Count)
            return;
        std::uint32_t &xp = s.experience[static_cast<std::size_t>(skill)];
        xp = static_cast<std::uint32_t>(std::min<std::uint64_t>(std::numeric_limits<std::uint32_t>::max(), static_cast<std::uint64_t>(xp) + ticks));
    }

    GoodAmounts SettlementSimulation::pileAt(LocalCoord tile) const
    {
        const auto it = m_piles.find(tileKey(tile));
        return it != m_piles.end() ? it->second : GoodAmounts{};
    }

    Crop SettlementSimulation::crop(FieldId field) const
    {
        const auto it = m_crops.find(field.value);
        return it != m_crops.end() ? it->second : Crop{};
    }

    std::uint32_t SettlementSimulation::expectedYield(const Field &field) const
    {
        return field.tiles() * (m_config.yieldBaseKg * 255 + m_config.yieldFertileKg * field.fertility) / 255;
    }

    GoodAmounts SettlementSimulation::pilesTotal() const
    {
        GoodAmounts total;
        for (const auto &[k, goods] : m_piles)
            total += goods;
        return total;
    }

    void SettlementSimulation::addPile(LocalCoord tile, const GoodAmounts &goods)
    {
        if (!goods.empty())
            m_piles[tileKey(tile)] += goods;
    }

    std::uint32_t SettlementSimulation::housedCount() const
    {
        return static_cast<std::uint32_t>(std::count_if(m_settlers.begin(), m_settlers.end(), [](const Settler &s) { return s.bed.isValid(); }));
    }

    std::uint8_t SettlementSimulation::averageStandard() const
    {
        if (m_settlers.empty())
            return 0;
        std::uint32_t sum = 0;
        for (const Settler &s : m_settlers)
            sum += s.standard.total;
        return static_cast<std::uint8_t>(sum / m_settlers.size());
    }

    std::uint32_t SettlementSimulation::foodDays(const ConstructionState &construction) const
    {
        // About 1.4 kg a day each (a meal a little more often than once a day).
        const std::uint64_t perDay = std::max<std::uint64_t>(1, m_settlers.size() * 14);
        return static_cast<std::uint32_t>(construction.stockpiles().totalAvailable()[Good::Food] * 10 / perDay);
    }

    void SettlementSimulation::event(std::string text)
    {
        m_events.push_back(std::format("Day {}: {}", day(), text));
        if (m_events.size() > kMaxEvents)
            m_events.erase(m_events.begin());
    }

    std::uint32_t SettlementSimulation::roll(std::uint64_t purpose, std::uint64_t salt, std::uint32_t bound) const
    {
        Pcg32 rng(deriveSeed(m_seed ^ (m_tick * 0x9E3779B97F4A7C15ull), purpose * 0x100000001B3ull + salt));
        return rng.nextBounded(std::max<std::uint32_t>(bound, 1));
    }

    bool SettlementSimulation::blocked(std::uint64_t k) const
    {
        const auto it = m_blocked.find(k);
        return it != m_blocked.end() && it->second > m_tick;
    }

    void SettlementSimulation::block(std::uint64_t k)
    {
        m_blocked[k] = m_tick + kBlockTicks;
        // Forget expired entries now and then.
        if (m_blocked.size() > 256)
            std::erase_if(m_blocked, [&](const auto &entry) { return entry.second <= m_tick; });
    }

    Settler &SettlementSimulation::spawn(const SettlementMap &map, LocalCoord near, Sex sex, std::int32_t born)
    {
        Settler s;
        s.id = SettlerId{m_nextSettlerId++};
        s.sex = sex;
        s.born = born;
        s.name = settlerName(deriveSeed(m_seed, kRollName * 0x1000000ull + s.id.value));
        s.tile = near;
        rings(near, 12, [&](LocalCoord t)
              {
                  if (!walkable(map, t))
                      return false;
                  s.tile = t;
                  return true;
              });
        // Arrivals are rested and fed, and start out content enough.
        s.standard = scoreLiving(housingScore(HousingKind::None, 0), 100, 60, 0);
        m_settlers.push_back(std::move(s));
        return m_settlers.back();
    }

    std::uint32_t SettlementSimulation::spawnHousehold(const SettlementMap &map, LocalCoord near, std::uint32_t room, std::uint64_t salt)
    {
        if (room == 0)
            return 0;
        const auto today = static_cast<std::int32_t>(day());
        const auto rollIn = [&](std::uint64_t purpose, std::uint64_t k, std::uint32_t lo, std::uint32_t hi)
        { return lo + roll(purpose, salt * 64 + k, hi - lo + 1); };
        // Born this many years ago, at some day of that year.
        const auto bornAgo = [&](std::uint32_t years, std::uint64_t k)
        { return today - static_cast<std::int32_t>(years * kDaysPerYear + roll(kRollAge, salt * 64 + 32 + k, kDaysPerYear)); };
        // Adults bring some experience of every kind of work.
        const auto skilled = [&](Settler &s, std::uint64_t k)
        {
            for (std::size_t i = 0; i < kSkillCount; ++i)
                s.experience[i] = roll(kRollSkill, salt * 64 + k * 8 + i, 25000);
        };
        const auto place = [&](std::uint64_t k)
        {
            return LocalCoord{near.x + static_cast<int>(roll(kRollSpawn, salt * 64 + k * 2, 7)) - 3,
                              near.y + static_cast<int>(roll(kRollSpawn, salt * 64 + k * 2 + 1, 7)) - 3};
        };

        // Nearly half are couples, a third of those with children; the others single adults.
        if (room >= 2 && roll(kRollHousehold, salt, 100) < 45)
        {
            const std::uint32_t herAge = rollIn(kRollAge, 1, 18, 38);
            const std::uint32_t hisAge = std::max<std::uint32_t>(18, herAge + rollIn(kRollAge, 2, 0, 8) - 2);
            Settler &her = spawn(map, place(1), Sex::Female, bornAgo(herAge, 1));
            skilled(her, 1);
            const SettlerId mother = her.id;
            Settler &him = spawn(map, place(2), Sex::Male, bornAgo(hisAge, 2));
            skilled(him, 2);
            const SettlerId father = him.id;
            him.partner = mother;
            settlerMut(mother)->partner = father;
            std::uint32_t people = 2;
            const std::uint32_t kids = roll(kRollHousehold, salt + 1, 3) == 0 ? std::min<std::uint32_t>(room - 2, rollIn(kRollHousehold, 3, 1, 2)) : 0;
            for (std::uint32_t k = 0; k < kids && herAge >= 18; ++k)
            {
                const std::uint32_t age = rollIn(kRollAge, 4 + k, 0, std::min<std::uint32_t>(12, herAge - 17));
                Settler &child = spawn(map, place(4 + k), roll(kRollSex, salt * 64 + k, 2) == 0 ? Sex::Female : Sex::Male, bornAgo(age, 4 + k));
                child.mother = mother;
                child.father = father;
                Settler *m = settlerMut(mother);
                m->lastBirth = std::max(m->lastBirth, child.born);
                ++people;
            }
            return people;
        }
        Settler &single = spawn(map, place(1), roll(kRollSex, salt * 64, 2) == 0 ? Sex::Female : Sex::Male, bornAgo(rollIn(kRollAge, 1, 16, 40), 1));
        skilled(single, 1);
        return 1;
    }

    void SettlementSimulation::spawnSettlers(const SettlementMap &map, LocalCoord center, std::uint32_t count)
    {
        m_camp = center;
        std::uint32_t spawned = 0;
        for (std::uint64_t household = 0; spawned < count; ++household)
            spawned += spawnHousehold(map, center, count - spawned, household);
        reassignJobs();
        event(std::format("{} settlers made camp", count));
    }

    void SettlementSimulation::removeSettler(SettlerId id)
    {
        const auto it = std::find_if(m_settlers.begin(), m_settlers.end(), [&](const Settler &s) { return s.id == id; });
        if (it == m_settlers.end())
            return;
        addPile(it->tile, it->carrying);
        if (Settler *partner = settlerMut(it->partner))
            partner->partner = {};
        m_settlers.erase(it);
    }

    void SettlementSimulation::tick(const SettlementMap &map, ResourceState &resources, ConstructionState &construction)
    {
        ++m_tick;
        // Beds follow construction and the population, re-checked twice an in-game hour at most.
        if (m_tick % 150 == 1 && (construction.revision() != m_bedsRevision || m_settlers.size() != m_bedsPopulation))
            assignBeds(construction);
        // Confirmed blueprints reserve what the stockpiles can now give; free parts (packed earth, demolitions) are
        // ready at once.
        if (m_tick % 150 == 75)
        {
            for (const OrderId order : construction.orderIds())
            {
                const ConstructionStage stage = construction.orderStage(order);
                if (stage == ConstructionStage::Planned || stage == ConstructionStage::Count)
                    continue;
                construction.allocateMaterials(order);
                construction.assignDelivered(order);
            }
        }
        if (m_tick % kTicksPerDay == 0)
            dawn(map, resources, construction);
        for (Settler &s : m_settlers)
            act(map, resources, construction, s);
    }

    void SettlementSimulation::updateNeeds(Settler &s)
    {
        s.food = std::max<std::int32_t>(0, s.food - kNeedFull / static_cast<std::int32_t>(kTicksPerDay));
        if (s.asleep)
        {
            const bool inBed = s.task.kind == TaskKind::Sleep && s.task.structure.isValid();
            const std::int32_t full = kNeedFull / static_cast<std::int32_t>(8 * kTicksPerHour);
            s.rest = std::min(kNeedFull, s.rest + (inBed ? full : full * 7 / 10));
            ++(inBed ? s.sleptInBed : s.sleptRough);
        }
        else
        {
            s.rest = std::max<std::int32_t>(0, s.rest - kNeedFull / static_cast<std::int32_t>(16 * kTicksPerHour));
        }
        s.foodSum += static_cast<std::uint64_t>(s.food);
        ++s.foodSamples;
    }

    void SettlementSimulation::act(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, Settler &s)
    {
        updateNeeds(s);
        if (s.walking() && walk(map, construction, s))
            return;
        if (s.task.kind == TaskKind::None)
        {
            if (s.idleUntil > m_tick)
                return;
            chooseTask(map, resources, construction, s);
        }
        if (s.task.kind != TaskKind::None && !s.walking())
            runTask(map, resources, construction, s);
    }

    bool SettlementSimulation::walk(const SettlementMap &map, const ConstructionState &construction, Settler &s)
    {
        s.progress = static_cast<std::uint16_t>(s.progress + m_config.walkSpeed);
        while (s.progress >= 256 && s.walking())
        {
            const LocalCoord next = s.path[s.pathIndex];
            if (!canStep(map, construction, s.tile, next))
            {
                // A wall went up on the way: find another way from here.
                s.path.clear();
                s.pathIndex = 0;
                s.progress = 0;
                if (s.task.step > 0)
                    --s.task.step;
                return false;
            }
            s.tile = next;
            ++s.pathIndex;
            s.progress = static_cast<std::uint16_t>(s.progress - 256);
        }
        if (s.walking())
            return true;
        s.path.clear();
        s.pathIndex = 0;
        s.progress = 0;
        return false;
    }

    bool SettlementSimulation::walkTo(const SettlementMap &map, const ConstructionState &construction, Settler &s, TileRect goal)
    {
        auto path = m_paths.find(map, construction, s.tile, goal);
        if (!path)
        {
            // Walled in (by a wall raised from inside): after a few failures the settler climbs out.
            if (++s.failedPaths >= 3)
            {
                s.failedPaths = 0;
                rings(s.tile, 30, [&](LocalCoord t)
                      {
                          if (!walkable(map, t) || construction.rooms().roomAt(t).isValid())
                              return false;
                          s.tile = t;
                          return true;
                      });
            }
            return false;
        }
        s.failedPaths = 0;
        s.path = std::move(*path);
        s.pathIndex = 0;
        s.progress = 0;
        return true;
    }

    void SettlementSimulation::finish(Settler &s, std::uint64_t idleTicks)
    {
        s.task = {};
        s.asleep = false;
        s.idleUntil = m_tick + idleTicks;
    }

    void SettlementSimulation::storeCarried(Settler &s)
    {
        s.task = {};
        s.task.kind = TaskKind::Store;
        s.task.step = 2;
    }


    void SettlementSimulation::chooseTask(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                          Settler &s)
    {
        // Hungry, and there is food in store; before bed a lower hunger is enough (supper).
        const bool bedtime = !workingHours() || s.rest < kNeedFull * 15 / 100;
        if (s.food < kNeedFull * (bedtime ? 60 : 35) / 100)
        {
            StockpileId best;
            int bestDistance = std::numeric_limits<int>::max();
            for (const StockpileId id : construction.stockpiles().ids())
            {
                const Stockpile &p = *construction.stockpiles().stockpile(id);
                const int d = distance(p.center(), s.tile);
                if (construction.stockpiles().available(id)[Good::Food] >= m_config.mealKg && d < bestDistance)
                {
                    best = id;
                    bestDistance = d;
                }
            }
            if (best.isValid())
            {
                s.task = {};
                s.task.kind = TaskKind::Eat;
                s.task.stockpile = best;
                return;
            }
        }
        // Night, or exhausted: to bed (or the camp).
        if (bedtime)
        {
            s.task = {};
            s.task.kind = TaskKind::Sleep;
            const Structure *bed = construction.structure(s.bed);
            if (bed && bed->stage == ConstructionStage::Completed)
            {
                s.task.structure = s.bed;
                s.task.target = cellTile(bed->tile);
            }
            else
            {
                s.task.target = {m_camp.x + static_cast<int>(roll(kRollCamp, s.id.value * 2, 9)) - 4,
                                 m_camp.y + static_cast<int>(roll(kRollCamp, s.id.value * 2 + 1, 9)) - 4};
            }
            return;
        }
        if (!s.carrying.empty())
        {
            storeCarried(s);
            return;
        }
        // Children play near their mother (or the camp).
        if (stage(s) == LifeStage::Child)
        {
            const Settler *mother = settler(s.mother);
            const LocalCoord home = mother ? mother->tile : m_camp;
            s.task = {};
            s.task.kind = TaskKind::Idle;
            s.task.timer = static_cast<std::uint32_t>(kIdleTicks) + roll(kRollIdle, s.id.value, 120);
            s.task.target = {home.x + static_cast<int>(roll(kRollStroll, s.id.value * 2 + 1, 7)) - 3,
                             home.y + static_cast<int>(roll(kRollStroll, s.id.value * 2 + 2, 7)) - 3};
            return;
        }
        if (chooseWork(map, resources, construction, s, s.job) ||
            (s.job != Job::Laborer && chooseWork(map, resources, construction, s, Job::Laborer)))
            return;
        // Nothing to do: idle a while, sometimes strolling around the camp.
        s.task = {};
        s.task.kind = TaskKind::Idle;
        s.task.timer = static_cast<std::uint32_t>(kIdleTicks) + roll(kRollIdle, s.id.value, 60);
        s.task.step = roll(kRollStroll, s.id.value, 2) == 0 ? 0 : 1;
        s.task.target = {m_camp.x + static_cast<int>(roll(kRollStroll, s.id.value * 2 + 1, 13)) - 6,
                         m_camp.y + static_cast<int>(roll(kRollStroll, s.id.value * 2 + 2, 13)) - 6};
    }

    GoodAmounts SettlementSimulation::stockTargets() const
    {
        GoodAmounts target = m_config.targetStock;
        target[Good::Food] = std::max<std::uint32_t>(50, static_cast<std::uint32_t>(m_settlers.size() * 14 * m_config.targetFoodDays / 10));
        return target;
    }

    bool SettlementSimulation::chooseWork(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                          Settler &s, Job job)
    {
        // Specialists stop gathering a good once the stores hold several times the target, and help out instead.
        const GoodAmounts stock = construction.stockpiles().totalAvailable() + pilesTotal();
        const GoodAmounts target = stockTargets();
        const auto plenty = [&](Good good) { return stock[good] >= target[good] * m_config.specialistStockFactor; };
        switch (job)
        {
        case Job::Builder:
            return findBuild(construction, s) || findRoof(construction, s);
        case Job::Hauler:
            return findSupply(construction, s) || findPile(construction, s);
        case Job::Woodcutter:
            return !plenty(Good::Wood) && findTree(map, resources, construction, s);
        case Job::Forager:
        {
            const bool thatch = stock[Good::Thatch] * 2 < target[Good::Thatch] && stock[Good::Food] * 2 > target[Good::Food];
            const auto forage = [&](Good good) { return !plenty(good) && findForage(map, resources, s, s.tile, kForageRadius, good); };
            return forage(thatch ? Good::Thatch : Good::Food) || forage(thatch ? Good::Food : Good::Thatch);
        }
        case Job::Quarrier:
        {
            const bool clay = static_cast<std::uint64_t>(stock[Good::Clay]) * target[Good::Stone] <
                              static_cast<std::uint64_t>(stock[Good::Stone]) * target[Good::Clay];
            const auto quarry = [&](Good good) { return !plenty(good) && findQuarry(map, construction, s, good); };
            return quarry(clay ? Good::Clay : Good::Stone) || quarry(clay ? Good::Stone : Good::Clay);
        }
        case Job::Farmer:
            return findFarm(construction, s) || (!plenty(Good::Food) && findForage(map, resources, s, s.tile, kForageRadius, Good::Food));
        case Job::Laborer:
        {
            if (findSupply(construction, s) || findBuild(construction, s) || findRoof(construction, s) || findPile(construction, s))
                return true;
            // Fields left unsown waste the season.
            if (!plenty(Good::Food) && findFarm(construction, s))
                return true;
            // Then the goods below target, the scarcest first; one that cannot be found (no reeds nearby) gives way to
            // the next.
            std::vector<std::pair<std::uint64_t, Good>> short_;
            for (const Good good : {Good::Food, Good::Wood, Good::Thatch, Good::Stone, Good::Clay})
            {
                const std::uint64_t ratio = target[good] > 0 ? static_cast<std::uint64_t>(stock[good]) * 1000 / target[good] : 1000;
                if (ratio < 1000)
                    short_.emplace_back(ratio, good);
            }
            std::sort(short_.begin(), short_.end());
            for (const auto &[ratio, good] : short_)
            {
                bool found = false;
                switch (good)
                {
                case Good::Wood:
                    found = findTree(map, resources, construction, s) || findForage(map, resources, s, s.tile, kForageRadius, Good::Wood);
                    break;
                case Good::Food:
                case Good::Thatch:
                    found = findForage(map, resources, s, s.tile, kForageRadius, good);
                    break;
                case Good::Stone:
                case Good::Clay:
                    found = findQuarry(map, construction, s, good);
                    break;
                case Good::Count:
                    break;
                }
                if (found)
                    return true;
            }
            return false;
        }
        case Job::Count:
            break;
        }
        return false;
    }

    bool SettlementSimulation::findBuild(const ConstructionState &construction, Settler &s) const
    {
        StructureId best;
        OrderId bestOrder;
        int bestDistance = std::numeric_limits<int>::max();
        for (const OrderId order : construction.orderIds())
        {
            for (const StructureId id : construction.order(order)->components)
            {
                const Structure &part = *construction.structure(id);
                if (part.stage != ConstructionStage::ReadyToBuild && part.stage != ConstructionStage::UnderConstruction)
                    continue;
                if (blocked(key(TaskKind::Build, id.value)))
                    continue;
                const bool claimed = std::any_of(m_settlers.begin(), m_settlers.end(), [&](const Settler &o)
                                                 { return o.id != s.id && o.task.kind == TaskKind::Build && o.task.structure == id; });
                const int d = distance(siteTile(part), s.tile);
                if (!claimed && d < bestDistance)
                {
                    best = id;
                    bestOrder = order;
                    bestDistance = d;
                }
            }
        }
        if (!best.isValid())
            return false;
        s.task = {};
        s.task.kind = TaskKind::Build;
        s.task.structure = best;
        s.task.order = bestOrder;
        return true;
    }

    bool SettlementSimulation::findRoof(const ConstructionState &construction, Settler &s) const
    {
        const RoomIndex &rooms = construction.rooms();
        const GoodAmounts available = construction.stockpiles().totalAvailable();
        RoomId best;
        int bestDistance = std::numeric_limits<int>::max();
        for (const RoomId id : rooms.roomIds())
        {
            const Room &room = *rooms.room(id);
            if (!room.roofed() || room.roofComplete() || !available.covers(construction.roofCost(id)) ||
                blocked(key(TaskKind::Roof, id.value)))
                continue;
            const bool claimed = std::any_of(m_settlers.begin(), m_settlers.end(), [&](const Settler &o)
                                             { return o.id != s.id && o.task.kind == TaskKind::Roof && o.task.room == id; });
            const int d = distance(room.min, s.tile);
            if (!claimed && d < bestDistance)
            {
                best = id;
                bestDistance = d;
            }
        }
        if (!best.isValid())
            return false;
        s.task = {};
        s.task.kind = TaskKind::Roof;
        s.task.room = best;
        return true;
    }

    bool SettlementSimulation::findSupply(const ConstructionState &construction, Settler &s) const
    {
        const Stockpiles &stockpiles = construction.stockpiles();
        // Orders in turn (the oldest first, so blueprints finish one after another), each from its nearest stockpile.
        for (const OrderId order : construction.orderIds())
        {
            if (blocked(key(TaskKind::Supply, order.value)))
                continue;
            StockpileId best;
            GoodAmounts bestLoad;
            int bestDistance = std::numeric_limits<int>::max();
            for (const StockpileId stockpile : stockpiles.reservingFor(order))
            {
                GoodAmounts left = stockpiles.reservation(stockpile, order);
                for (const Settler &o : m_settlers)
                {
                    if (o.task.kind == TaskKind::Supply && o.task.step <= 1 && o.task.order == order && o.task.stockpile == stockpile)
                        left -= o.task.load;
                }
                const int d = distance(stockpiles.stockpile(stockpile)->center(), s.tile);
                if (!left.empty() && d < bestDistance)
                {
                    best = stockpile;
                    bestLoad = fill(left, m_config.carryKg);
                    bestDistance = d;
                }
            }
            if (!best.isValid())
                continue;
            s.task = {};
            s.task.kind = TaskKind::Supply;
            s.task.order = order;
            s.task.stockpile = best;
            s.task.load = bestLoad;
            return true;
        }
        return false;
    }

    bool SettlementSimulation::findPile(const ConstructionState &construction, Settler &s) const
    {
        if (construction.stockpiles().count() == 0)
            return false;
        std::uint32_t best = 0;
        bool found = false;
        int bestDistance = std::numeric_limits<int>::max();
        for (const auto &[k, goods] : m_piles)
        {
            if (goods.empty() || blocked(key(TaskKind::Store, k)))
                continue;
            const bool claimed = std::any_of(m_settlers.begin(), m_settlers.end(), [&](const Settler &o)
                                             { return o.id != s.id && o.task.kind == TaskKind::Store && o.task.step < 2 && tileKey(o.task.target) == k; });
            const int d = distance(keyTile(k), s.tile);
            if (!claimed && d < bestDistance)
            {
                best = k;
                found = true;
                bestDistance = d;
            }
        }
        if (!found)
            return false;
        s.task = {};
        s.task.kind = TaskKind::Store;
        s.task.target = keyTile(best);
        return true;
    }

    bool SettlementSimulation::findTree(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                        Settler &s) const
    {
        // Trees near the stockpiles, so the wood need not travel far.
        const StockpileId nearest = construction.stockpiles().nearest(s.tile);
        const LocalCoord origin = nearest.isValid() ? construction.stockpiles().stockpile(nearest)->center() : m_camp;
        const auto &trees = map.trees();
        return rings(origin, kTreeRadius, [&](LocalCoord t)
                     {
                         if (!map.isValid(t))
                             return false;
                         const TreeId tree = map.terrain().treeId[map.index(t)];
                         if (!tree.isValid() || trees.growth[tree.index()] < kMinTreeGrowth || resources.treeFelled(map, tree))
                             return false;
                         // Not inside buildings, and not one somebody is already felling.
                         if (construction.rooms().roomAt(t).isValid() || construction.floorAt(t).isValid() ||
                             blocked(key(TaskKind::Fell, tileKey(t))))
                             return false;
                         if (std::any_of(m_settlers.begin(), m_settlers.end(),
                                         [&](const Settler &o) { return o.id != s.id && o.task.kind == TaskKind::Fell && o.task.target == t; }))
                             return false;
                         s.task = {};
                         s.task.kind = TaskKind::Fell;
                         s.task.target = t;
                         return true;
                     });
    }

    bool SettlementSimulation::findForage(const SettlementMap &map, const ResourceState &resources, Settler &s, LocalCoord near,
                                          int radius, Good want) const
    {
        const std::uint8_t visits = s.task.kind == TaskKind::Forage ? s.task.visits : 0;
        return rings(near, radius, [&](LocalCoord t)
                     {
                         if (!map.isValid(t))
                             return false;
                         const auto f = map.forageAt(t);
                         if (!f || resources.forageRemaining(map, *f) < 1.0f)
                             return false;
                         const Good good = forageGood(map.forage().kind[*f]);
                         if (good != want || blocked(key(TaskKind::Forage, tileKey(t))))
                             return false;
                         if (std::any_of(m_settlers.begin(), m_settlers.end(),
                                         [&](const Settler &o) { return o.id != s.id && o.task.kind == TaskKind::Forage && o.task.target == t; }))
                             return false;
                         s.task = {};
                         s.task.kind = TaskKind::Forage;
                         s.task.target = t;
                         s.task.visits = visits;
                         return true;
                     });
    }

    bool SettlementSimulation::findQuarry(const SettlementMap &map, const ConstructionState &construction, Settler &s, Good good)
    {
        const LocalResource resource = good == Good::Clay ? LocalResource::Clay : LocalResource::Stone;
        const auto spot = static_cast<std::uint8_t>(good);
        // Deposits do not run out (yet), so one known spot serves every quarrier.
        auto it = m_quarries.find(spot);
        if (it == m_quarries.end() || blocked(key(TaskKind::Quarry, tileKey(it->second))))
        {
            const StockpileId nearest = construction.stockpiles().nearest(s.tile);
            const LocalCoord origin = nearest.isValid() ? construction.stockpiles().stockpile(nearest)->center() : m_camp;
            LocalCoord found;
            const bool any = rings(origin, kQuarryRadius, [&](LocalCoord t)
                                   {
                                       if (!walkable(map, t) || map.terrain().resource[map.index(t)] != resource ||
                                           blocked(key(TaskKind::Quarry, tileKey(t))))
                                           return false;
                                       found = t;
                                       return true;
                                   });
            if (!any)
                return false;
            it = m_quarries.insert_or_assign(spot, found).first;
        }
        s.task = {};
        s.task.kind = TaskKind::Quarry;
        s.task.target = it->second;
        s.task.good = good;
        return true;
    }

    bool SettlementSimulation::findFarm(const ConstructionState &construction, Settler &s) const
    {
        FieldId best;
        int bestDistance = std::numeric_limits<int>::max();
        for (const FieldId id : construction.fieldIds())
        {
            const CropStage stage = crop(id).stage;
            if (stage == CropStage::Growing || blocked(key(TaskKind::Farm, id.value)))
                continue;
            const bool claimed = std::any_of(m_settlers.begin(), m_settlers.end(), [&](const Settler &o)
                                             { return o.id != s.id && o.task.kind == TaskKind::Farm && o.task.field == id; });
            const int d = distance(construction.field(id)->center(), s.tile);
            if (!claimed && d < bestDistance)
            {
                best = id;
                bestDistance = d;
            }
        }
        if (!best.isValid())
            return false;
        s.task = {};
        s.task.kind = TaskKind::Farm;
        s.task.field = best;
        return true;
    }

    void SettlementSimulation::runTask(const SettlementMap &map, ResourceState &resources, ConstructionState &construction, Settler &s)
    {
        Task &task = s.task;
        // Starts the walk of an even step; on failure the target is left alone for a while.
        const auto go = [&](TileRect goal, std::uint64_t blockKey)
        {
            if (walkTo(map, construction, s, goal))
            {
                ++task.step;
                return true;
            }
            if (blockKey != 0)
                block(blockKey);
            if (!s.carrying.empty() && task.kind != TaskKind::Store)
                storeCarried(s);
            else
                finish(s, kIdleTicks / 3);
            return false;
        };

        switch (task.kind)
        {
        case TaskKind::Idle:
            if (task.step == 0)
            {
                if (!walkable(map, task.target) || !walkTo(map, construction, s, TileRect::of(task.target)))
                    s.failedPaths = 0;
                task.step = 1;
                return;
            }
            if (task.timer > 0)
                --task.timer;
            else
                finish(s);
            return;

        case TaskKind::Sleep:
            if (task.step == 0)
            {
                // No way to the bed or the camp spot: sleep where one stands.
                if (!walkTo(map, construction, s, TileRect::of(task.target)))
                    task.structure = {};
                task.step = 1;
                return;
            }
            s.asleep = true;
            // Up in the morning when rested; a nap by day ends sooner.
            if (workingHours() && s.rest >= kNeedFull * 9 / 10)
                finish(s);
            return;

        case TaskKind::Eat:
        {
            const Stockpile *p = construction.stockpiles().stockpile(task.stockpile);
            if (!p)
            {
                finish(s);
                return;
            }
            if (task.step == 0)
            {
                go(stockpileRect(*p), 0);
                return;
            }
            // Up to two meals, until no longer hungry.
            for (int meal = 0; meal < 2 && s.food < kNeedFull * 6 / 10; ++meal)
            {
                const GoodAmounts got = construction.withdraw(task.stockpile, {{Good::Food, m_config.mealKg}});
                if (got.empty())
                    break;
                m_today.eaten += got;
                s.food = std::min(kNeedFull, s.food + m_config.mealFood);
            }
            finish(s);
            return;
        }

        case TaskKind::Build:
        {
            const Structure *part = construction.structure(task.structure);
            if (!part || (part->stage != ConstructionStage::ReadyToBuild && part->stage != ConstructionStage::UnderConstruction))
            {
                finish(s);
                return;
            }
            if (task.step == 0)
            {
                go(workRect(*part), key(TaskKind::Build, task.structure.value));
                return;
            }
            if (part->stage == ConstructionStage::ReadyToBuild)
            {
                const LocalCoord site = siteTile(*part);
                const float wood = construction.beginConstruction(map, resources, task.structure).value_or(0.0f);
                // Felled trees and cleared logs stay on the site for haulers.
                addPile(site, {{Good::Wood, static_cast<std::uint32_t>(wood + 0.5f)}});
                return;
            }
            // Skill sets the pace: a unit of work every ticksPerWork ticks at 100 % speed.
            task.timer += workSpeed(s.skill(Skill::Building), stage(s));
            if (task.timer >= 100 * m_config.ticksPerWork)
            {
                task.timer -= 100 * m_config.ticksPerWork;
                construction.addWork(task.structure, 1);
                practise(s, Skill::Building, m_config.ticksPerWork);
                const Structure *after = construction.structure(task.structure);
                if (!after || after->stage == ConstructionStage::Completed)
                    finish(s);
            }
            return;
        }

        case TaskKind::Roof:
        {
            const Room *room = construction.rooms().room(task.room);
            if (!room || !room->roofed() || room->roofComplete())
            {
                finish(s);
                return;
            }
            if (task.step == 0)
            {
                if (go(expand({room->min, room->max}, 1), key(TaskKind::Roof, task.room.value)))
                    task.timer = workTicks(s, Skill::Building,
                                           (static_cast<std::uint32_t>(room->tiles.size()) - room->roofBuiltTiles) * m_config.roofTicksPerTile);
                return;
            }
            if (task.timer > 0)
            {
                --task.timer;
                practise(s, Skill::Building, 1);
                return;
            }
            // Roofers take the thatch and timber from the stockpiles as they finish (a simplification: no hauling).
            const GoodAmounts cost = construction.roofCost(task.room);
            if (construction.buildRoof(task.room))
                m_today.built += cost;
            finish(s);
            return;
        }

        case TaskKind::Supply:
            switch (task.step)
            {
            case 0:
            {
                const Stockpile *p = construction.stockpiles().stockpile(task.stockpile);
                if (!p || !construction.order(task.order))
                {
                    finish(s);
                    return;
                }
                go(stockpileRect(*p), key(TaskKind::Supply, task.order.value));
                return;
            }
            case 1:
            {
                const GoodAmounts got = construction.pickUp(task.order, task.stockpile, task.load);
                task.load = {};
                if (got.empty())
                {
                    finish(s);
                    return;
                }
                s.carrying += got;
                m_today.built += got;
                task.step = 2;
            }
                [[fallthrough]];
            case 2:
                if (!construction.order(task.order))
                {
                    storeCarried(s);
                    return;
                }
                go(expand(TileRect::of(construction.orderSite(task.order)), 1), key(TaskKind::Supply, task.order.value));
                return;
            default:
                if (construction.dropOff(task.order, s.carrying))
                {
                    s.carrying = {};
                    finish(s);
                }
                else
                {
                    storeCarried(s);
                }
                return;
            }

        case TaskKind::Store:
            switch (task.step)
            {
            case 0:
                go(expand(TileRect::of(task.target), 1), key(TaskKind::Store, tileKey(task.target)));
                return;
            case 1:
            {
                const auto it = m_piles.find(tileKey(task.target));
                if (it == m_piles.end())
                {
                    if (s.carrying.empty())
                    {
                        finish(s);
                        return;
                    }
                }
                else
                {
                    const GoodAmounts load = fill(it->second, m_config.carryKg);
                    it->second -= load;
                    if (it->second.empty())
                        m_piles.erase(it);
                    s.carrying += load;
                }
                task.step = 2;
            }
                [[fallthrough]];
            case 2:
            {
                const StockpileId nearest = construction.stockpiles().nearest(s.tile);
                if (!nearest.isValid())
                {
                    // Nowhere to store it: put it down.
                    addPile(s.tile, s.carrying);
                    s.carrying = {};
                    finish(s, kIdleTicks);
                    return;
                }
                task.stockpile = nearest;
                go(stockpileRect(*construction.stockpiles().stockpile(nearest)), 0);
                return;
            }
            default:
                if (construction.storeGoods(task.stockpile, s.carrying) || s.carrying.empty())
                {
                    s.carrying = {};
                    finish(s);
                }
                else
                {
                    // The stockpile went away meanwhile.
                    task.step = 2;
                }
                return;
            }

        case TaskKind::Fell:
        {
            const TreeId tree = map.terrain().treeId[map.index(task.target)];
            if (!tree.isValid() || resources.treeFelled(map, tree))
            {
                finish(s);
                return;
            }
            if (task.step == 0)
            {
                if (go(expand(TileRect::of(task.target), 1), key(TaskKind::Fell, tileKey(task.target))))
                    task.timer = workTicks(s, Skill::Woodcutting, m_config.fellTicks);
                return;
            }
            if (task.timer > 0)
            {
                --task.timer;
                practise(s, Skill::Woodcutting, 1);
                return;
            }
            const auto wood = static_cast<std::uint32_t>(resources.fellTree(map, tree) + 0.5f);
            m_today.gathered[Good::Wood] += wood;
            addPile(task.target, {{Good::Wood, wood}});
            // Carry the first load away at once; haulers and laborers bring the rest.
            const LocalCoord at = task.target;
            s.task = {};
            s.task.kind = TaskKind::Store;
            s.task.target = at;
            s.task.step = 1;
            return;
        }

        case TaskKind::Forage:
        {
            const auto f = map.forageAt(task.target);
            if (task.step == 0)
            {
                if (!f)
                {
                    finish(s);
                    return;
                }
                if (go(expand(TileRect::of(task.target), 1), key(TaskKind::Forage, tileKey(task.target))))
                    task.timer = workTicks(s, Skill::Foraging, m_config.forageTicks);
                return;
            }
            if (task.timer > 0)
            {
                --task.timer;
                practise(s, Skill::Foraging, 1);
                return;
            }
            Good good = Good::Food;
            if (f)
            {
                good = forageGood(map.forage().kind[*f]);
                const auto room = static_cast<std::uint32_t>(m_config.forageCarryKg - std::min<std::uint64_t>(s.carrying.total(), m_config.forageCarryKg));
                const auto take = static_cast<std::uint32_t>(std::min(resources.forageRemaining(map, *f), static_cast<float>(room)));
                if (take >= 1)
                {
                    resources.harvestForage(map, *f, static_cast<float>(take));
                    s.carrying[good] += take;
                    m_today.gathered[good] += take;
                }
            }
            ++task.visits;
            // More patches nearby until the basket is full.
            if (s.carrying.total() < m_config.forageCarryKg && task.visits < kForageVisits &&
                findForage(map, resources, s, s.task.target, kForageNextRadius, good))
                return;
            if (s.carrying.empty())
                finish(s);
            else
                storeCarried(s);
            return;
        }

        case TaskKind::Quarry:
            if (task.step == 0)
            {
                if (go(expand(TileRect::of(task.target), 1), key(TaskKind::Quarry, tileKey(task.target))))
                    task.timer = workTicks(s, Skill::Quarrying, m_config.quarryTicks);
                return;
            }
            if (task.timer > 0)
            {
                --task.timer;
                practise(s, Skill::Quarrying, 1);
                return;
            }
            s.carrying[task.good] += m_config.carryKg;
            m_today.gathered[task.good] += m_config.carryKg;
            storeCarried(s);
            return;

        case TaskKind::Farm:
        {
            const Field *field = construction.field(task.field);
            const CropStage stage = crop(task.field).stage;
            if (!field || stage == CropStage::Growing)
            {
                finish(s);
                return;
            }
            if (task.step == 0)
            {
                if (go({field->min, field->max}, key(TaskKind::Farm, task.field.value)))
                    task.timer = workTicks(s, Skill::Farming, field->tiles() * m_config.farmTicksPerTile);
                return;
            }
            if (task.timer > 0)
            {
                --task.timer;
                practise(s, Skill::Farming, 1);
                return;
            }
            Crop &c = m_crops[task.field.value];
            if (stage == CropStage::Fallow)
            {
                c = {CropStage::Growing, 0};
                finish(s);
                return;
            }
            // Harvest: the food is heaped at the field for carrying; the farmer takes the first load.
            const std::uint32_t food = expectedYield(*field);
            c = {};
            m_today.gathered[Good::Food] += food;
            addPile(field->center(), {{Good::Food, food}});
            const LocalCoord at = field->center();
            s.task = {};
            s.task.kind = TaskKind::Store;
            s.task.target = at;
            s.task.step = 0;
            return;
        }

        case TaskKind::None:
        case TaskKind::Count:
            break;
        }
    }

    void SettlementSimulation::assignBeds(const ConstructionState &construction)
    {
        m_bedsRevision = construction.revision();
        m_bedsPopulation = m_settlers.size();

        struct Slot
        {
            StructureId piece;
            std::uint8_t slot;
            HousingKind housing;
            std::uint8_t comfort;
        };
        struct HousingRoom
        {
            RoomId id;
            HousingKind housing;
            std::uint8_t comfort;
            std::uint32_t sleepers;
            std::uint32_t serving;
        };
        std::vector<HousingRoom> housingRooms;
        std::array<bool, static_cast<std::size_t>(RoomService::Count)> services{};
        for (const RoomId id : construction.rooms().roomIds())
        {
            const RoomStatus status = evaluateRoom(construction, id);
            if (!status.functional)
                continue;
            services[static_cast<std::size_t>(status.service)] = true;
            const RoomFunctionInfo &info = roomFunctionInfo(status.function);
            if (status.service == RoomService::Housing && status.sleepers > 0)
                housingRooms.push_back({id, info.housing, status.comfort, status.sleepers, info.serving});
        }
        int bonus = 0;
        for (const RoomService service : {RoomService::Food, RoomService::Amenity, RoomService::Faith, RoomService::Health})
            bonus += services[static_cast<std::size_t>(service)] ? 4 : 0;
        m_services = static_cast<std::uint8_t>(bonus);

        // The best beds first: private rooms, then by comfort.
        std::sort(housingRooms.begin(), housingRooms.end(), [](const HousingRoom &a, const HousingRoom &b)
                  {
                      if ((a.housing == HousingKind::Private) != (b.housing == HousingKind::Private))
                          return a.housing == HousingKind::Private;
                      return a.comfort != b.comfort ? a.comfort > b.comfort : a.id < b.id;
                  });
        std::vector<Slot> slots;
        for (const HousingRoom &room : housingRooms)
        {
            std::uint32_t left = room.sleepers;
            std::set<std::uint32_t> seen;
            for (const LocalCoord tile : construction.rooms().room(room.id)->tiles)
            {
                for (const StructureId piece : construction.furnitureOnTile(tile))
                {
                    if (left == 0 || !seen.insert(piece.value).second)
                        continue;
                    const Structure &s = *construction.structure(piece);
                    if (s.stage != ConstructionStage::Completed || (room.serving & furnitureBit(s.furniture)) == 0)
                        continue;
                    for (std::uint8_t k = 0; k < furnitureInfo(s.furniture).sleepers && left > 0; ++k, --left)
                        slots.push_back({piece, k, room.housing, room.comfort});
                }
            }
        }
        m_beds = static_cast<std::uint32_t>(slots.size());

        // Phase 5A: couples first, together in one piece (a double bed) where they can, then single adults, then
        // children; within each, in id order. Deterministic, so the same settlers keep the same beds.
        for (Settler &s : m_settlers)
        {
            s.bed = {};
            s.housing = HousingKind::None;
            s.comfort = 0;
        }
        std::vector<bool> taken(slots.size(), false);
        const auto give = [&](Settler &s, std::size_t i)
        {
            taken[i] = true;
            s.bed = slots[i].piece;
            s.bedSlot = slots[i].slot;
            s.housing = slots[i].housing;
            s.comfort = slots[i].comfort;
        };
        const auto nextFree = [&]()
        {
            const auto it = std::find(taken.begin(), taken.end(), false);
            return static_cast<std::size_t>(it - taken.begin());
        };
        for (Settler &s : m_settlers)
        {
            Settler *partner = settlerMut(s.partner);
            if (!partner || s.sex != Sex::Female || s.bed.isValid())
                continue;
            // Two free places of one piece, the best first.
            std::size_t pair = slots.size();
            for (std::size_t i = 0; i + 1 < slots.size() && pair == slots.size(); ++i)
            {
                if (!taken[i] && !taken[i + 1] && slots[i].piece == slots[i + 1].piece)
                    pair = i;
            }
            if (pair < slots.size())
            {
                give(s, pair);
                give(*partner, pair + 1);
                continue;
            }
            for (Settler *one : {&s, partner})
            {
                if (const std::size_t i = nextFree(); i < slots.size())
                    give(*one, i);
            }
        }
        for (const bool children : {false, true})
        {
            for (Settler &s : m_settlers)
            {
                if (s.bed.isValid() || (stage(s) == LifeStage::Child) != children)
                    continue;
                const std::size_t i = nextFree();
                if (i >= slots.size())
                    break;
                give(s, i);
            }
        }
    }

    void SettlementSimulation::lifeEvents(const SettlementMap &map, const ConstructionState &construction)
    {
        const auto today = static_cast<std::int32_t>(day());

        // Deaths: starvation, and old age (oldAgeMortality).
        std::vector<std::pair<SettlerId, std::string>> deaths;
        for (const Settler &s : m_settlers)
        {
            const std::uint32_t years = age(s);
            if (s.starvingDays >= m_config.starveDays)
            {
                deaths.emplace_back(s.id, std::format("{} starved to death", s.name));
                continue;
            }
            if (const std::uint32_t perYear = oldAgeMortality(years); perYear > 0 && roll(kRollDeath, s.id.value, 1000 * kDaysPerYear) < perYear)
                deaths.emplace_back(s.id, std::format("{} died of old age at {}", s.name, years));
        }
        for (const auto &[id, text] : deaths)
        {
            event(text);
            removeSettler(id);
            ++m_today.died;
        }

        // Someone comes of age.
        for (const Settler &s : m_settlers)
        {
            const std::int64_t days = static_cast<std::int64_t>(today) - s.born;
            if (days == static_cast<std::int64_t>(kAdultAge * kDaysPerYear))
                event(std::format("{} came of age", s.name));
        }

        // Couples: a single adult (16 to 54) finds a single partner of the other sex, the closest in age within 12
        // years and not close kin.
        for (Settler &s : m_settlers)
        {
            const std::uint32_t years = age(s);
            if (s.partner.isValid() || s.sex != Sex::Female || years < 16 || years >= kElderAge ||
                roll(kRollPair, s.id.value, 100) >= m_config.pairChancePercent)
                continue;
            Settler *best = nullptr;
            std::uint32_t bestGap = 13;
            for (Settler &o : m_settlers)
            {
                const std::uint32_t other = age(o);
                const std::uint32_t gap = other > years ? other - years : years - other;
                if (o.sex == Sex::Male && !o.partner.isValid() && other >= 16 && other < kElderAge && gap < bestGap && !closeKin(s, o))
                {
                    best = &o;
                    bestGap = gap;
                }
            }
            if (!best)
                continue;
            s.partner = best->id;
            best->partner = s.id;
            event(std::format("{} and {} became a couple", s.name, best->name));
        }

        // Births: couples with a private bedroom, food in store and a decent life.
        const bool fed = foodDays(construction) >= m_config.birthFoodDays;
        std::vector<SettlerId> mothers;
        for (const Settler &s : m_settlers)
        {
            const std::uint32_t years = age(s);
            const bool rested = s.lastBirth == 0 || today - s.lastBirth >= static_cast<std::int32_t>(kDaysPerYear);
            if (fed && s.sex == Sex::Female && s.partner.isValid() && years >= 16 && years <= 44 && rested &&
                s.housing == HousingKind::Private && s.standard.total >= m_config.birthStandard && m_settlers.size() + mothers.size() < kMaxSettlers &&
                roll(kRollBirth, s.id.value, 100 * kDaysPerYear) < m_config.birthChancePerYear)
                mothers.push_back(s.id);
        }
        for (const SettlerId id : mothers)
        {
            Settler *mother = settlerMut(id);
            const LocalCoord at = mother->tile;
            const SettlerId father = mother->partner;
            mother->lastBirth = today;
            const std::string names = std::format("{} and {}", mother->name, settler(father) ? settler(father)->name : std::string("?"));
            Settler &child = spawn(map, at, roll(kRollSex, id.value, 2) == 0 ? Sex::Female : Sex::Male, today);
            child.mother = id;
            child.father = father;
            event(std::format("{} was born to {}", child.name, names));
            ++m_today.born;
        }
    }

    void SettlementSimulation::dawn(const SettlementMap &map, ResourceState &resources, const ConstructionState &construction)
    {
        assignBeds(construction);
        // Yesterday as each settler lived it.
        for (Settler &s : m_settlers)
        {
            const std::uint64_t meanFood = s.foodSamples > 0 ? s.foodSum / s.foodSamples : static_cast<std::uint64_t>(s.food);
            // Fed above 60 % on average counts as well fed.
            const auto food = static_cast<std::uint8_t>(std::min<std::uint64_t>(100, meanFood * 100 / (kNeedFull * 6 / 10)));
            const std::uint32_t night = 8 * kTicksPerHour;
            const std::uint32_t slept = s.sleptInBed + s.sleptRough;
            const auto rest = static_cast<std::uint8_t>(std::min<std::uint32_t>(100, (s.sleptInBed * 100 + s.sleptRough * 40) / std::max(slept, night)));
            s.standard = scoreLiving(housingScore(s.housing, s.comfort), food, rest, m_services);
            s.unhappyDays = s.standard.total < m_config.miserableStandard ? static_cast<std::uint8_t>(std::min(255, s.unhappyDays + 1)) : 0;
            s.starvingDays = meanFood < static_cast<std::uint64_t>(kNeedFull / 20) ? static_cast<std::uint8_t>(std::min(255, s.starvingDays + 1)) : 0;
            s.foodSum = 0;
            s.foodSamples = 0;
            s.sleptInBed = 0;
            s.sleptRough = 0;
        }

        lifeEvents(map, construction);

        // The most miserable leave, one household a day: with their partner and young children.
        const auto leaving = std::find_if(m_settlers.begin(), m_settlers.end(),
                                          [&](const Settler &s) { return s.unhappyDays >= m_config.leaveAfterDays && stage(s) != LifeStage::Child; });
        if (leaving != m_settlers.end())
        {
            const SettlerId id = leaving->id;
            const SettlerId partner = leaving->partner;
            std::vector<SettlerId> going{id};
            if (partner.isValid())
                going.push_back(partner);
            for (const Settler &s : m_settlers)
            {
                if (stage(s) == LifeStage::Child && (s.mother == id || s.father == id || (partner.isValid() && (s.mother == partner || s.father == partner))))
                    going.push_back(s.id);
            }
            event(going.size() > 1 ? std::format("{} left the settlement with {} of their family (standard of living {})", leaving->name,
                                                 going.size() - 1, leaving->standard.total)
                                   : std::format("{} left the settlement (standard of living {})", leaving->name, leaving->standard.total));
            for (const SettlerId gone : going)
                removeSettler(gone);
            m_today.left += static_cast<std::uint32_t>(going.size());
        }
        reassignJobs();

        // Newcomers, if there are beds, food and a good name.
        const auto population = static_cast<std::uint32_t>(m_settlers.size());
        const std::uint32_t freeBeds = m_beds > population ? m_beds - population : 0;
        if (population > 0 && freeBeds > 0 && foodDays(construction) >= m_config.immigrationFoodDays &&
            averageStandard() >= m_config.immigrationStandard)
        {
            const std::uint32_t most = std::min(freeBeds, m_config.maxImmigrantsPerDay);
            const std::uint32_t room = 1 + roll(kRollImmigrants, population, most);
            // Households: a couple may bring children.
            std::uint32_t count = 0;
            for (std::uint64_t household = 0; count < room; ++household)
                count += spawnHousehold(map, m_camp, room - count, 1000 + m_tick / kTicksPerDay * 16 + household);
            reassignJobs();
            m_today.arrived += count;
            event(std::format("{} newcomer(s) arrived: free beds, food and a good standard of living", count));
        }
        else if (population > 0 && freeBeds == 0 && averageStandard() >= m_config.immigrationStandard)
        {
            // Said once, until beds come free again.
            if (!m_noBedsReported)
                event("Newcomers would come, but there are no free beds");
            m_noBedsReported = true;
        }
        if (freeBeds > 0)
            m_noBedsReported = false;
        if (population > 0 && foodDays(construction) < 3)
            event(std::format("Food runs short: {} day(s) left", foodDays(construction)));

        // Crops grow; those of fields that are gone are forgotten.
        std::erase_if(m_crops, [&](const auto &entry) { return !construction.field(FieldId{entry.first}); });
        for (auto &[id, c] : m_crops)
        {
            if (c.stage != CropStage::Growing)
                continue;
            c.growth = static_cast<std::uint16_t>(std::min<std::uint32_t>(1000, c.growth + 1000 / std::max<std::uint32_t>(1, m_config.growDays)));
            if (c.growth >= 1000)
                c.stage = CropStage::Ripe;
        }
        resources.regrow(map, 1.0f / static_cast<float>(kDaysPerYear));
        m_yesterday = m_today;
        m_today = {};
        m_today.day = day();
    }

    void SettlementSimulation::write(ByteWriter &writer) const
    {
        writer.write(m_seed);
        writer.write(m_tick);
        writer.write(m_camp.x);
        writer.write(m_camp.y);
        writer.write(m_nextSettlerId);
        for (const std::uint32_t target : m_jobTargets)
            writer.write(target);
        writer.write(static_cast<std::uint32_t>(m_settlers.size()));
        for (const Settler &s : m_settlers)
        {
            writer.write(s.id);
            writer.write(std::string_view(s.name));
            writer.write(s.job);
            writer.write(s.tile.x);
            writer.write(s.tile.y);
            writeGoods(writer, s.carrying);
            writer.write(s.food);
            writer.write(s.rest);
            writer.write(s.bed);
            writer.write(s.bedSlot);
            writer.write(s.foodSum);
            writer.write(s.foodSamples);
            writer.write(s.sleptInBed);
            writer.write(s.sleptRough);
            writer.write(s.standard.housing);
            writer.write(s.standard.food);
            writer.write(s.standard.rest);
            writer.write(s.standard.services);
            writer.write(s.standard.total);
            writer.write(s.unhappyDays);
            writer.write(s.sex);
            writer.write(s.born);
            writer.write(s.partner);
            writer.write(s.mother);
            writer.write(s.father);
            writer.write(s.lastBirth);
            writer.write(s.starvingDays);
            for (const std::uint32_t xp : s.experience)
                writer.write(xp);
        }
        writer.write(static_cast<std::uint32_t>(m_piles.size()));
        for (const auto &[k, goods] : m_piles)
        {
            writer.write(k);
            writeGoods(writer, goods);
        }
        writeLedger(writer, m_today);
        writeLedger(writer, m_yesterday);
        writer.write(static_cast<std::uint32_t>(m_crops.size()));
        for (const auto &[id, c] : m_crops)
        {
            writer.write(id);
            writer.write(c.stage);
            writer.write(c.growth);
        }
    }

    std::uint64_t SettlementSimulation::hash() const
    {
        ByteWriter writer;
        write(writer);
        return writer.hash();
    }

    std::vector<std::uint8_t> SettlementSimulation::serialize() const
    {
        ByteWriter writer;
        writer.write(kMagic);
        writer.write(kVersion);
        write(writer);
        return writer.takeBytes();
    }

    std::optional<std::string> SettlementSimulation::deserialize(std::span<const std::uint8_t> bytes)
    {
        ByteReader reader(bytes);
        std::uint32_t magic = 0;
        std::uint32_t version = 0;
        reader.read(magic);
        reader.read(version);
        if (reader.failed() || magic != kMagic)
            return "not a settlement simulation";
        if (version < 1 || version > kVersion)
            return "unsupported settlement simulation version " + std::to_string(version);
        SettlementSimulation loaded(0, m_config);
        reader.read(loaded.m_seed);
        reader.read(loaded.m_tick);
        reader.read(loaded.m_camp.x);
        reader.read(loaded.m_camp.y);
        reader.read(loaded.m_nextSettlerId);
        for (std::uint32_t &target : loaded.m_jobTargets)
            reader.read(target);
        std::uint32_t count = 0;
        reader.read(count);
        if (reader.failed() || count > kMaxSettlers)
            return "corrupt settlement simulation";
        for (std::uint32_t i = 0; i < count && !reader.failed(); ++i)
        {
            Settler s;
            reader.read(s.id);
            reader.read(s.name);
            reader.read(s.job);
            reader.read(s.tile.x);
            reader.read(s.tile.y);
            readGoods(reader, s.carrying);
            reader.read(s.food);
            reader.read(s.rest);
            reader.read(s.bed);
            reader.read(s.bedSlot);
            reader.read(s.foodSum);
            reader.read(s.foodSamples);
            reader.read(s.sleptInBed);
            reader.read(s.sleptRough);
            reader.read(s.standard.housing);
            reader.read(s.standard.food);
            reader.read(s.standard.rest);
            reader.read(s.standard.services);
            reader.read(s.standard.total);
            reader.read(s.unhappyDays);
            if (version >= 2)
            {
                reader.read(s.sex);
                reader.read(s.born);
                reader.read(s.partner);
                reader.read(s.mother);
                reader.read(s.father);
                reader.read(s.lastBirth);
                reader.read(s.starvingDays);
                for (std::uint32_t &xp : s.experience)
                    reader.read(xp);
            }
            else
            {
                // Version 1 settlers had no age or sex: single adults of 18 to 39 from their id.
                Pcg32 rng(deriveSeed(loaded.m_seed, s.id.value));
                s.sex = rng.nextBounded(2) == 0 ? Sex::Female : Sex::Male;
                s.born = 1 - static_cast<std::int32_t>((18 + rng.nextBounded(22)) * kDaysPerYear);
            }
            if (reader.failed())
                break;
            const bool ascending = loaded.m_settlers.empty() || loaded.m_settlers.back().id < s.id;
            if (!s.id.isValid() || s.id.value >= loaded.m_nextSettlerId || !ascending || s.job >= Job::Count || s.food < 0 ||
                s.food > kNeedFull || s.rest < 0 || s.rest > kNeedFull || s.sex >= Sex::Count)
                return "corrupt settler";
            loaded.m_settlers.push_back(std::move(s));
        }
        reader.read(count);
        for (std::uint32_t i = 0; i < count && !reader.failed(); ++i)
        {
            std::uint32_t k = 0;
            GoodAmounts goods;
            reader.read(k);
            readGoods(reader, goods);
            loaded.m_piles[k] = goods;
        }
        readLedger(reader, loaded.m_today, version);
        readLedger(reader, loaded.m_yesterday, version);
        reader.read(count);
        for (std::uint32_t i = 0; i < count && !reader.failed(); ++i)
        {
            std::uint32_t id = 0;
            Crop c;
            reader.read(id);
            reader.read(c.stage);
            reader.read(c.growth);
            if (!reader.failed() && (c.stage >= CropStage::Count || c.growth > 1000))
                return "corrupt crop";
            loaded.m_crops[id] = c;
        }
        if (reader.failed())
            return "truncated settlement simulation";
        // Partners and parents must be settlers of this save (a partner's partner is the settler).
        for (const Settler &s : loaded.m_settlers)
        {
            const Settler *partner = loaded.settler(s.partner);
            if (s.partner.isValid() && (!partner || partner->partner != s.id))
                return "corrupt couple";
            if (s.mother.value >= loaded.m_nextSettlerId || s.father.value >= loaded.m_nextSettlerId)
                return "corrupt family";
        }
        *this = std::move(loaded);
        return std::nullopt;
    }

} // namespace olam
