#include "tools/settlement_viewer/PopulationViews.h"

#include "tools/settlement_viewer/LocalArt.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace olam
{

    namespace
    {

        bool inside(Vec2 p, Rect r) { return p.x >= r.x - 1.0f && p.y >= r.y - 1.0f && p.x <= r.x + r.w + 1.0f && p.y <= r.y + r.h + 1.0f; }

        constexpr std::array<std::uint8_t, 4> kWhite{255, 255, 255, 255};

        // A settler drawn with art: a shadow, the character standing on its position, its load overhead.
        void artSettlerQuads(const LocalArt &art, const Settler &s, Vec2 p, float zoom, bool selected, bool child, std::vector<StructureQuad> &out)
        {
            const int variant = static_cast<int>(s.id.value % static_cast<std::uint32_t>(art.settlerVariants()));
            // A tile tall (a little more from afar so it stays visible); children smaller.
            const float size = std::max(1.0f, 10.0f / std::max(zoom, 0.01f)) * (child ? 0.7f : 1.0f);
            if (selected)
                out.push_back({{p.x - size * 0.45f, p.y + size * 0.05f, size * 0.9f, size * 0.3f}, {255, 255, 80, 200}});
            out.push_back({{p.x - size * 0.3f, p.y + size * 0.1f, size * 0.6f, size * 0.18f}, {0, 0, 0, 70}});
            const Rect body{p.x - size * 0.5f, p.y - size * 0.75f, size, size};
            const int sleep = art.settlerSleep(variant);
            if (s.asleep && sleep != kNoSprite)
            {
                out.push_back({body, kWhite, sleep});
                return;
            }
            const ArtSprite walk = art.settlerWalk(variant, settlerFacing(s));
            // Two frames per step walked.
            const std::uint32_t frame = s.walking() ? s.pathIndex * 2 + s.progress / 128 : 0;
            const std::array<std::uint8_t, 4> tint = s.asleep ? std::array<std::uint8_t, 4>{140, 140, 170, 255} : kWhite;
            out.push_back({body, tint, walk.frame(frame)});
            if (!s.carrying.empty())
            {
                const auto heaviest = static_cast<Good>(std::max_element(s.carrying.kg.begin(), s.carrying.kg.end()) - s.carrying.kg.begin());
                const Rect load{p.x - size * 0.2f, body.y - size * 0.3f, size * 0.4f, size * 0.4f};
                if (const int sprite = art.good(heaviest); sprite != kNoSprite)
                    out.push_back({load, kWhite, sprite});
                else
                    out.push_back({load, goodColor(heaviest)});
            }
        }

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

    Facing settlerFacing(const Settler &s)
    {
        if (!s.walking())
            return Facing::South;
        const LocalCoord next = s.path[s.pathIndex];
        const int dx = next.x - s.tile.x;
        const int dy = next.y - s.tile.y;
        if (std::abs(dx) > std::abs(dy))
            return dx > 0 ? Facing::East : Facing::West;
        return dy < 0 ? Facing::North : Facing::South;
    }

    void collectSettlerQuads(const SettlementSimulation &sim, Rect visible, float zoom, SettlerId selected, std::vector<StructureQuad> &out,
                             const LocalArt *art)
    {
        out.clear();
        if (art && art->settlerVariants() > 0)
        {
            // Back to front, so settlers further south stand in front.
            std::vector<std::pair<Vec2, const Settler *>> shown;
            for (const Settler &s : sim.settlers())
            {
                const Vec2 p = settlerPosition(s);
                if (inside(p, visible))
                    shown.emplace_back(p, &s);
            }
            std::stable_sort(shown.begin(), shown.end(), [](const auto &a, const auto &b) { return a.first.y < b.first.y; });
            for (const auto &[p, s] : shown)
                artSettlerQuads(*art, *s, p, zoom, s->id == selected, sim.stage(*s) == LifeStage::Child, out);
            return;
        }
        // At least a few pixels, so settlers stay visible from afar.
        const float size = std::max(0.55f, 5.0f / std::max(zoom, 0.01f));
        for (const Settler &s : sim.settlers())
        {
            const Vec2 p = settlerPosition(s);
            if (!inside(p, visible))
                continue;
            // Children are smaller (Phase 5A).
            const float grown = sim.stage(s) == LifeStage::Child ? 0.65f : 1.0f;
            const float body = (s.asleep ? size * 0.75f : size) * grown;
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
                           std::vector<StructureQuad> &out, const LocalArt *art)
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
            const Crop &state = sim.crop(id);
            if (const int sprite = art ? art->crop(state.stage) : kNoSprite; sprite != kNoSprite)
            {
                // A crop sprite on every visible tile.
                const int x0 = std::max(f.min.x, static_cast<int>(std::floor(visible.x)));
                const int y0 = std::max(f.min.y, static_cast<int>(std::floor(visible.y)));
                const int x1 = std::min(f.max.x, static_cast<int>(std::ceil(visible.x + visible.w)));
                const int y1 = std::min(f.max.y, static_cast<int>(std::ceil(visible.y + visible.h)));
                for (int ty = y0; ty <= y1; ++ty)
                    for (int tx = x0; tx <= x1; ++tx)
                        out.push_back({{static_cast<float>(tx), static_cast<float>(ty), 1.0f, 1.0f}, kWhite, sprite});
                continue;
            }
            // A row of crop per tile row, with a strip of bare furrow between.
            const std::array<std::uint8_t, 4> crop = cropColor(state);
            for (int row = 0; row < f.max.y - f.min.y + 1; ++row)
                out.push_back({{x, y + static_cast<float>(row) + 0.15f, w, 0.7f}, crop});
        }
    }

    void collectPileQuads(const SettlementSimulation &sim, Rect visible, std::vector<StructureQuad> &out, const LocalArt *art)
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
                if (const int sprite = art ? art->good(static_cast<Good>(g)) : kNoSprite; sprite != kNoSprite)
                    out.push_back({{x, p.y + 0.5f - side * 0.5f, side, side}, kWhite, sprite});
                else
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
