#include "TestFramework.h"
#include "settlement/ConstructionTestUtil.h"
#include "settlement/FoundingCamp.h"
#include "settlement/SettlementSimulation.h"
#include "settlement/Templates.h"

#include <algorithm>
#include <memory>

using namespace olam;

// Phase 5A: population structure (ages, families, skills, births and deaths).

namespace
{

    struct Village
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

        void runDays(std::uint32_t days) { run(days * kTicksPerDay); }
    };

    std::unique_ptr<Village> found(std::uint32_t settlers, GoodAmounts goods, SimulationConfig config = {}, std::uint64_t seed = 1234)
    {
        auto v = std::make_unique<Village>();
        v->sim = SettlementSimulation(seed, config);
        v->map = test::constructionTestMap();
        if (!v->map)
            return nullptr;
        const LocalCoord center{v->map->width() / 2, v->map->height() / 2};
        const auto site = suggestCampSite(*v->map, v->resources, v->construction, center);
        if (!site)
            return nullptr;
        v->camp = establishCamp(*v->map, v->resources, v->construction, *site, {.goods = goods, .settlers = settlers});
        v->sim.spawnSettlers(*v->map, *site, settlers);
        return v;
    }

    // Instantly built small houses (a private bedroom with a double bed each) near the camp.
    int buildHouses(Village &v, int count)
    {
        int built = 0;
        for (int r = 6; r < 120 && built < count; r += 5)
        {
            for (const LocalCoord offset : {LocalCoord{r, 0}, LocalCoord{0, r}, LocalCoord{-r, 0}, LocalCoord{0, -r}})
            {
                if (built >= count)
                    break;
                const LocalCoord at{v.camp.center.x + offset.x, v.camp.center.y + offset.y};
                const BuildingTemplate t = positionTemplate(buildingTemplate(TemplateKind::SmallHouse), at, 0);
                if (!placementAllowed(checkTemplate(*v.map, v.resources, v.construction, t).worst, {.clearObstructions = true}))
                    continue;
                placeTemplate(*v.map, v.resources, v.construction, t, {.clearObstructions = true});
                v.construction.buildRoof(v.construction.rooms().roomAt(at));
                ++built;
            }
        }
        return built;
    }

} // namespace

OLAM_TEST(skills_grow_with_work_and_speed_it_up)
{
    OLAM_CHECK(skillLevel(0) == 0);
    OLAM_CHECK(skillLevel(kSkillHalfTicks) == 50);
    OLAM_CHECK(skillLevel(kSkillHalfTicks * 4) == 80);
    OLAM_CHECK(skillLevel(0xFFFFFFFFu) <= 100);
    for (std::uint32_t xp = 0; xp < 400000; xp += 10000)
        OLAM_CHECK(skillLevel(xp + 10000) >= skillLevel(xp));
    OLAM_CHECK(workSpeed(0, LifeStage::Adult) == 80 && workSpeed(100, LifeStage::Adult) == 120);
    OLAM_CHECK(workSpeed(100, LifeStage::Elder) == 90);
    OLAM_CHECK(jobSkill(Job::Woodcutter) == Skill::Woodcutting && jobSkill(Job::Hauler) == Skill::Count);
    OLAM_CHECK(taskSkill(TaskKind::Roof) == Skill::Building && taskSkill(TaskKind::Supply) == Skill::Count);
}

OLAM_TEST(ages_stages_kin_and_old_age)
{
    Settler s;
    s.born = 1 - static_cast<std::int32_t>(20 * kDaysPerYear);
    OLAM_CHECK(ageYears(s, 1) == 20);
    OLAM_CHECK(ageYears(s, 1 + kDaysPerYear - 1) == 20 && ageYears(s, 1 + kDaysPerYear) == 21);
    s.born = 5;
    OLAM_CHECK(ageYears(s, 3) == 0);
    OLAM_CHECK(lifeStage(kAdultAge - 1) == LifeStage::Child && lifeStage(kAdultAge) == LifeStage::Adult);
    OLAM_CHECK(lifeStage(kElderAge) == LifeStage::Elder);

    Settler mother;
    mother.id = SettlerId{1};
    Settler a;
    a.id = SettlerId{2};
    a.mother = mother.id;
    Settler b;
    b.id = SettlerId{3};
    b.mother = mother.id;
    Settler stranger;
    stranger.id = SettlerId{4};
    OLAM_CHECK(closeKin(mother, a) && closeKin(a, mother) && closeKin(a, b));
    OLAM_CHECK(!closeKin(a, stranger) && !closeKin(mother, stranger));

    OLAM_CHECK(oldAgeMortality(30) == 0 && oldAgeMortality(50) == 0);
    OLAM_CHECK(oldAgeMortality(60) > 0 && oldAgeMortality(70) > oldAgeMortality(60) && oldAgeMortality(80) == 1000);
}

OLAM_TEST(founders_come_as_households)
{
    auto v = found(24, test::plentyOfGoods());
    if (!v)
        return;
    OLAM_CHECK(v->sim.population() == 24);
    const PopulationCounts counts = v->sim.counts();
    OLAM_CHECK(counts.children + counts.adults + counts.elders == 24);
    OLAM_CHECK(counts.couples > 0);
    for (const Settler &s : v->sim.settlers())
    {
        const std::uint32_t age = v->sim.age(s);
        OLAM_CHECK(age <= 50);
        // Couples are mutual, of the other sex, and adults.
        if (const Settler *partner = v->sim.settler(s.partner))
        {
            OLAM_CHECK(partner->partner == s.id && partner->sex != s.sex);
            OLAM_CHECK(v->sim.stage(s) != LifeStage::Child);
        }
        // Children belong to a couple here, and their mother was at least 16 at their birth.
        if (v->sim.stage(s) == LifeStage::Child)
        {
            const Settler *mother = v->sim.settler(s.mother);
            OLAM_CHECK(mother && v->sim.settler(s.father));
            OLAM_CHECK(s.job == Job::Laborer);
            if (mother)
                OLAM_CHECK(v->sim.age(*mother) >= age + 16);
        }
        else
        {
            // Adults bring some experience.
            OLAM_CHECK(std::any_of(s.experience.begin(), s.experience.end(), [](std::uint32_t xp) { return xp > 0; }));
        }
    }
}

OLAM_TEST(children_play_instead_of_working)
{
    auto v = found(24, test::plentyOfGoods());
    if (!v)
        return;
    OLAM_CHECK(v->sim.counts().children > 0);
    v->sim.setJobTarget(Job::Woodcutter, 24);
    for (const Settler &s : v->sim.settlers())
    {
        if (v->sim.stage(s) == LifeStage::Child)
            OLAM_CHECK(s.job == Job::Laborer);
    }
    for (int hour = 0; hour < 10; ++hour)
    {
        v->run(kTicksPerHour);
        for (const Settler &s : v->sim.settlers())
        {
            if (v->sim.stage(s) != LifeStage::Child)
                continue;
            const TaskKind k = s.task.kind;
            OLAM_CHECK(k == TaskKind::None || k == TaskKind::Idle || k == TaskKind::Eat || k == TaskKind::Sleep);
        }
    }
}

OLAM_TEST(couples_with_a_home_have_children)
{
    // Everyone pairs at once; a child is certain each day the conditions hold.
    SimulationConfig config;
    config.pairChancePercent = 100;
    config.birthChancePerYear = 100 * kDaysPerYear;
    auto v = found(8, test::plentyOfGoods(), config);
    if (!v)
        return;
    OLAM_CHECK(buildHouses(*v, 4) == 4);
    std::uint32_t born = 0;
    for (int day = 0; day < 4; ++day)
    {
        v->runDays(1);
        born += v->sim.today().born + v->sim.yesterday().born;
    }
    const PopulationCounts counts = v->sim.counts();
    OLAM_CHECK(counts.couples > 0);
    OLAM_CHECK(v->sim.population() > 8);
    // Newborns know their parents, who are a couple; a mother has at most one child a year.
    std::uint32_t babies = 0;
    for (const Settler &s : v->sim.settlers())
    {
        if (v->sim.age(s) != 0 || s.born <= 1)
            continue;
        ++babies;
        const Settler *mother = v->sim.settler(s.mother);
        OLAM_CHECK(mother && mother->sex == Sex::Female && mother->partner == s.father);
        OLAM_CHECK(mother && mother->housing == HousingKind::Private);
    }
    OLAM_CHECK(babies > 0);
    for (const Settler &s : v->sim.settlers())
    {
        const auto kids = v->sim.children(s.id);
        const auto newborn = std::count_if(kids.begin(), kids.end(), [&](SettlerId id) { return v->sim.settler(id)->born > 1; });
        if (s.sex == Sex::Female)
            OLAM_CHECK(newborn <= 1);
    }

    // Without a private bedroom, no children.
    auto homeless = found(8, test::plentyOfGoods(), config);
    if (!homeless)
        return;
    homeless->runDays(3);
    OLAM_CHECK(homeless->sim.population() == 8 || homeless->sim.yesterday().arrived + homeless->sim.today().arrived > 0);
    for (const Settler &s : homeless->sim.settlers())
        OLAM_CHECK(s.born <= 1);
}

OLAM_TEST(starving_settlers_die)
{
    // No food and none to find; misery never drives them away.
    SimulationConfig barren;
    barren.forageCarryKg = 0;
    barren.leaveAfterDays = 255;
    auto v = found(3, {}, barren);
    if (!v)
        return;
    std::uint32_t died = 0;
    for (int day = 0; day < 8 && v->sim.population() > 0; ++day)
    {
        v->runDays(1);
        died += v->sim.yesterday().died;
    }
    OLAM_CHECK(died > 0);
    OLAM_CHECK(v->sim.population() < 3);
    OLAM_CHECK(std::any_of(v->sim.events().begin(), v->sim.events().end(),
                           [](const std::string &e) { return e.find("starved") != std::string::npos; }));
}

OLAM_TEST(families_and_skills_survive_saving)
{
    auto v = found(16, test::plentyOfGoods());
    if (!v)
        return;
    v->sim.setJobTarget(Job::Woodcutter, 3);
    v->run(kTicksPerDay / 2);
    const auto bytes = v->sim.serialize();
    SettlementSimulation loaded;
    OLAM_CHECK(!loaded.deserialize(bytes).has_value());
    OLAM_CHECK(loaded.hash() == v->sim.hash());
    for (const Settler &s : v->sim.settlers())
    {
        const Settler *l = loaded.settler(s.id);
        OLAM_CHECK(l && l->born == s.born && l->sex == s.sex && l->partner == s.partner && l->mother == s.mother &&
                   l->experience == s.experience);
    }
    // Woodcutters practise their trade when wood is short.
    auto w = found(8, {{Good::Food, 300}});
    if (!w)
        return;
    w->sim.setJobTarget(Job::Woodcutter, 2);
    std::uint32_t before = 0;
    for (const Settler &s : w->sim.settlers())
        before += s.experience[static_cast<std::size_t>(Skill::Woodcutting)];
    w->run(10 * kTicksPerHour);
    std::uint32_t after = 0;
    for (const Settler &s : w->sim.settlers())
        after += s.experience[static_cast<std::size_t>(Skill::Woodcutting)];
    OLAM_CHECK(w->resources.felledTreeCount() > 0);
    OLAM_CHECK(after > before);
}
