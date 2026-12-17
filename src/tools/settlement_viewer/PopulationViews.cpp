#include "tools/settlement_viewer/PopulationViews.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace olam
{

    namespace
    {

        bool inside(Vec2 p, Rect r) { return p.x >= r.x - 1.0f && p.y >= r.y - 1.0f && p.x <= r.x + r.w + 1.0f && p.y <= r.y + r.h + 1.0f; }

    } // namespace

    Vec2 settlerPosition(const Settler &s)
    {
        Vec2 at{static_cast<float>(s.tile.x) + 0.5f, static_cast<float>(s.tile.y) + 0.5f};
        if (s.walking())
        {
            const LocalCoord next = s.path[s.pathIndex];
            const float t = static_cast<float>(s.progress) / 256.0f;
            at.x += static_cast<float>(next.x - s.tile.x) * t;
            at.y += static_cast<float>(next.y - s.tile.y) * t;
        }
        return at;
    }

    std::array<std::uint8_t, 4> jobColor(Job job)
    {
        switch (job)
        {
        case Job::Builder:
            return {230, 150, 50, 255};
        case Job::Hauler:
            return {80, 160, 230, 255};
        case Job::Woodcutter:
            return {120, 85, 45, 255};
        case Job::Forager:
            return {110, 200, 90, 255};
        case Job::Quarrier:
            return {160, 160, 170, 255};
        case Job::Laborer:
        case Job::Count:
            break;
        }
        return {235, 225, 200, 255};
    }

    void collectSettlerQuads(const SettlementSimulation &sim, Rect visible, float zoom, SettlerId selected, std::vector<StructureQuad> &out)
    {
        out.clear();
        // At least a few pixels, so settlers stay visible from afar.
        const float size = std::max(0.55f, 5.0f / std::max(zoom, 0.01f));
        for (const Settler &s : sim.settlers())
        {
            const Vec2 p = settlerPosition(s);
            if (!inside(p, visible))
                continue;
            const float body = s.asleep ? size * 0.75f : size;
            if (s.id == selected)
            {
                const float frame = body + std::max(0.2f, 3.0f / std::max(zoom, 0.01f));
                out.push_back({{p.x - frame * 0.5f, p.y - frame * 0.5f, frame, frame}, {255, 255, 80, 255}});
            }
            // A dark outline, then the body in the job's colour.
            out.push_back({{p.x - body * 0.5f, p.y - body * 0.5f, body, body}, {25, 25, 30, 230}});
            std::array<std::uint8_t, 4> color = jobColor(s.job);
            if (s.asleep)
                color = {static_cast<std::uint8_t>(color[0] / 2), static_cast<std::uint8_t>(color[1] / 2), static_cast<std::uint8_t>(color[2] / 2), 255};
            const float inner = body * 0.7f;
            out.push_back({{p.x - inner * 0.5f, p.y - inner * 0.5f, inner, inner}, color});
            // What it carries: the heaviest good as a small block at the shoulder.
            if (!s.carrying.empty())
            {
                const auto heaviest = std::max_element(s.carrying.kg.begin(), s.carrying.kg.end()) - s.carrying.kg.begin();
                const float load = body * 0.45f;
                out.push_back({{p.x + body * 0.2f, p.y - body * 0.65f, load, load}, goodColor(static_cast<Good>(heaviest))});
            }
        }
    }

    std::array<std::uint8_t, 4> cropColor(const Crop &crop)
    {
        const auto mix = [](int a, int b, int t) { return static_cast<std::uint8_t>(a + (b - a) * t / 1000); };
        switch (crop.stage)
        {
        case CropStage::Growing:
            // Young green to golden.
            return {mix(110, 200, crop.growth), mix(160, 180, crop.growth), mix(60, 70, crop.growth), 220};
        case CropStage::Ripe:
            return {225, 190, 70, 230};
        case CropStage::Fallow:
        case CropStage::Count:
            break;
        }
        return {125, 90, 60, 200};
    }

    void collectFieldQuads(const ConstructionState &construction, const SettlementSimulation &sim, Rect visible,
                           std::vector<StructureQuad> &out)
    {
        out.clear();
        for (const FieldId id : construction.fieldIds())
        {
            const Field &f = *construction.field(id);
            const auto x = static_cast<float>(f.min.x);
            const auto y = static_cast<float>(f.min.y);
            const auto w = static_cast<float>(f.max.x - f.min.x + 1);
            const auto h = static_cast<float>(f.max.y - f.min.y + 1);
            if (x > visible.x + visible.w || y > visible.y + visible.h || x + w < visible.x || y + h < visible.y)
                continue;
            out.push_back({{x, y, w, h}, {105, 75, 50, 210}});
            // A row of crop per tile row, with a strip of bare furrow between.
            const std::array<std::uint8_t, 4> crop = cropColor(sim.crop(id));
            for (int row = 0; row < f.max.y - f.min.y + 1; ++row)
                out.push_back({{x, y + static_cast<float>(row) + 0.15f, w, 0.7f}, crop});
        }
    }

    void collectPileQuads(const SettlementSimulation &sim, Rect visible, std::vector<StructureQuad> &out)
    {
        out.clear();
        for (const auto &[key, goods] : sim.piles())
        {
            const Vec2 p{static_cast<float>(key & 0xFFFFu), static_cast<float>(key >> 16)};
            if (goods.empty() || !inside(p, visible))
                continue;
            float x = p.x + 0.15f;
            for (std::size_t g = 0; g < kGoodCount; ++g)
            {
                if (goods.kg[g] == 0)
                    continue;
                // Bigger heaps for more goods (up to half a tile).
                const float side = std::min(0.5f, 0.2f + static_cast<float>(goods.kg[g]) / 1000.0f);
                out.push_back({{x, p.y + 0.5f - side * 0.5f, side, side}, goodColor(static_cast<Good>(g))});
                x += side + 0.05f;
            }
        }
    }

    SettlerId settlerNear(const SettlementSimulation &sim, Vec2 position, float radius)
    {
        SettlerId best;
        float bestDistance = radius * radius;
        for (const Settler &s : sim.settlers())
        {
            const Vec2 p = settlerPosition(s);
            const float d = (p.x - position.x) * (p.x - position.x) + (p.y - position.y) * (p.y - position.y);
            if (d <= bestDistance)
            {
                best = s.id;
                bestDistance = d;
            }
        }
        return best;
    }

    std::uint8_t nightAlpha(std::uint32_t minuteOfDay)
    {
        constexpr int kNight = 150;
        const int m = static_cast<int>(minuteOfDay % 1440);
        // Dusk 19:00-21:30, dawn 4:30-7:00.
        if (m >= 21 * 60 + 30 || m < 4 * 60 + 30)
            return kNight;
        if (m >= 19 * 60)
            return static_cast<std::uint8_t>(kNight * (m - 19 * 60) / 150);
        if (m < 7 * 60)
            return static_cast<std::uint8_t>(kNight * (7 * 60 - m) / 150);
        return 0;
    }

    std::string clockText(std::uint32_t day, std::uint32_t minuteOfDay)
    {
        return std::format("Day {} {:02}:{:02}", day, minuteOfDay / 60, minuteOfDay % 60);
    }

} // namespace olam
