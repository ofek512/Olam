#include "settlement/Population.h"

#include <algorithm>
#include <array>

namespace olam
{

    std::string_view toString(Job job)
    {
        switch (job)
        {
        case Job::Laborer:
            return "Laborer";
        case Job::Builder:
            return "Builder";
        case Job::Hauler:
            return "Hauler";
        case Job::Woodcutter:
            return "Woodcutter";
        case Job::Forager:
            return "Forager";
        case Job::Quarrier:
            return "Quarrier";
        case Job::Farmer:
            return "Farmer";
        case Job::Count:
            break;
        }
        return "?";
    }

    std::string_view describe(Job job)
    {
        switch (job)
        {
        case Job::Laborer:
            return "Does whatever is most needed: hauling, building, gathering what runs short";
        case Job::Builder:
            return "Builds blueprints and roofs first";
        case Job::Hauler:
            return "Carries materials to building sites and goods to stockpiles first";
        case Job::Woodcutter:
            return "Fells trees near the stockpiles for wood";
        case Job::Forager:
            return "Gathers berries, mushrooms, greens and herbs (food) and reeds (thatch)";
        case Job::Quarrier:
            return "Cuts stone and digs clay from deposits";
        case Job::Farmer:
            return "Sows and harvests the fields: the settlement's lasting food";
        case Job::Count:
            break;
        }
        return "";
    }

    std::string_view toString(Sex sex) { return sex == Sex::Male ? "male" : "female"; }

    std::string_view toString(LifeStage stage)
    {
        switch (stage)
        {
        case LifeStage::Child:
            return "child";
        case LifeStage::Adult:
            return "adult";
        case LifeStage::Elder:
            return "elder";
        }
        return "?";
    }

    std::string_view toString(Skill skill)
    {
        switch (skill)
        {
        case Skill::Building:
            return "Building";
        case Skill::Woodcutting:
            return "Woodcutting";
        case Skill::Foraging:
            return "Foraging";
        case Skill::Quarrying:
            return "Quarrying";
        case Skill::Farming:
            return "Farming";
        case Skill::Count:
            break;
        }
        return "?";
    }

    Skill jobSkill(Job job)
    {
        switch (job)
        {
        case Job::Builder:
            return Skill::Building;
        case Job::Woodcutter:
            return Skill::Woodcutting;
        case Job::Forager:
            return Skill::Foraging;
        case Job::Quarrier:
            return Skill::Quarrying;
        case Job::Farmer:
            return Skill::Farming;
        default:
            return Skill::Count;
        }
    }

    Skill taskSkill(TaskKind kind)
    {
        switch (kind)
        {
        case TaskKind::Build:
        case TaskKind::Roof:
            return Skill::Building;
        case TaskKind::Fell:
            return Skill::Woodcutting;
        case TaskKind::Forage:
            return Skill::Foraging;
        case TaskKind::Quarry:
            return Skill::Quarrying;
        case TaskKind::Farm:
            return Skill::Farming;
        default:
            return Skill::Count;
        }
    }

    std::uint8_t skillLevel(std::uint32_t experience)
    {
        const std::uint64_t xp = experience;
        return static_cast<std::uint8_t>(xp * 100 / (xp + kSkillHalfTicks));
    }

    std::uint32_t workSpeed(std::uint8_t level, LifeStage stage)
    {
        const std::uint32_t speed = 80 + std::min<std::uint32_t>(level, 100) * 40 / 100;
        return stage == LifeStage::Elder ? speed * 3 / 4 : speed;
    }

    std::uint32_t ageYears(const Settler &settler, std::uint32_t today)
    {
        const std::int64_t days = static_cast<std::int64_t>(today) - settler.born;
        return days > 0 ? static_cast<std::uint32_t>(days / kDaysPerYear) : 0;
    }

    LifeStage lifeStage(std::uint32_t age)
    {
        if (age < kAdultAge)
            return LifeStage::Child;
        return age >= kElderAge ? LifeStage::Elder : LifeStage::Adult;
    }

    std::uint32_t oldAgeMortality(std::uint32_t age)
    {
        return age < 50 ? 0 : std::min<std::uint32_t>(1000, (age - 50) * (age - 50) * 1000 / 900);
    }

    bool closeKin(const Settler &a, const Settler &b)
    {
        const auto parentOf = [](const Settler &parent, const Settler &child) { return child.mother == parent.id || child.father == parent.id; };
        const bool siblings = (a.mother.isValid() && a.mother == b.mother) || (a.father.isValid() && a.father == b.father);
        return parentOf(a, b) || parentOf(b, a) || siblings;
    }

    std::string_view toString(TaskKind kind)
    {
        switch (kind)
        {
        case TaskKind::None:
            return "nothing";
        case TaskKind::Idle:
            return "idling";
        case TaskKind::Sleep:
            return "sleeping";
        case TaskKind::Eat:
            return "eating";
        case TaskKind::Build:
            return "building";
        case TaskKind::Roof:
            return "roofing";
        case TaskKind::Supply:
            return "delivering materials";
        case TaskKind::Store:
            return "storing goods";
        case TaskKind::Fell:
            return "felling a tree";
        case TaskKind::Forage:
            return "foraging";
        case TaskKind::Quarry:
            return "quarrying";
        case TaskKind::Farm:
            return "farming";
        case TaskKind::Count:
            break;
        }
        return "?";
    }

    std::uint8_t housingScore(HousingKind housing, std::uint8_t comfort)
    {
        switch (housing)
        {
        case HousingKind::Private:
            return static_cast<std::uint8_t>(std::min(100, 55 + comfort * 45 / 100));
        case HousingKind::Communal:
            return static_cast<std::uint8_t>(std::min(100, 35 + comfort / 3));
        case HousingKind::None:
            break;
        }
        // Sleeping at the camp.
        return 10;
    }

    LivingStandard scoreLiving(std::uint8_t housing, std::uint8_t food, std::uint8_t rest, std::uint8_t services)
    {
        LivingStandard s{housing, food, rest, services, 0};
        const int total = (housing * 40 + food * 35 + rest * 25) / 100 + services;
        s.total = static_cast<std::uint8_t>(std::clamp(total, 0, 100));
        return s;
    }

    std::string settlerName(std::uint64_t value)
    {
        constexpr std::array<std::string_view, 16> kFirst = {"A", "Be", "Ca", "Da", "E", "Fa", "Ga", "Ha",
                                                              "I", "Ka", "La", "Ma", "Na", "O", "Ra", "Sa"};
        constexpr std::array<std::string_view, 16> kMiddle = {"ri", "len", "do", "ma", "sha", "ti", "lo", "ve",
                                                               "na", "ro", "mi", "da", "ke", "lia", "be", "tho"};
        constexpr std::array<std::string_view, 8> kLast = {"", "n", "r", "s", "l", "th", "a", "m"};
        std::string name(kFirst[value % kFirst.size()]);
        name += kMiddle[(value >> 4) % kMiddle.size()];
        name += kLast[(value >> 8) % kLast.size()];
        return name;
    }

} // namespace olam
