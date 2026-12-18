#include "tools/settlement_viewer/LocalArt.h"

#include "core/files/FileSystem.h"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>

#ifndef OLAM_SOURCE_ASSET_DIR
#define OLAM_SOURCE_ASSET_DIR "assets"
#endif

namespace olam
{

    namespace
    {

        // Atlas width; it grows downwards up to the maximum.
        constexpr int kAtlasWidth = 1024;
        constexpr int kAtlasMaxHeight = 4096;
        constexpr int kMaxSpriteSide = 512;
        constexpr int kMaxFrames = 64;
        // Each sprite is surrounded by a copy of its edge pixels, so filtering never picks up a neighbour.
        constexpr int kPadding = 1;

        // "Wattle and daub" -> "wattle_and_daub".
        std::string keyName(std::string_view text)
        {
            std::string out;
            for (const char c : text)
                out += c == ' ' || c == '-' ? '_' : static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            return out;
        }

        // Whitespace separated tokens; "double quoted" tokens may hold spaces. Nullopt for an unterminated quote.
        std::optional<std::vector<std::string>> tokenize(std::string_view line)
        {
            std::vector<std::string> tokens;
            std::size_t i = 0;
            while (i < line.size())
            {
                if (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')
                {
                    ++i;
                    continue;
                }
                if (line[i] == '#')
                    break;
                if (line[i] == '"')
                {
                    const std::size_t end = line.find('"', i + 1);
                    if (end == std::string_view::npos)
                        return std::nullopt;
                    tokens.emplace_back(line.substr(i + 1, end - i - 1));
                    i = end + 1;
                    continue;
                }
                std::size_t end = i;
                while (end < line.size() && line[end] != ' ' && line[end] != '\t' && line[end] != '\r')
                    ++end;
                tokens.emplace_back(line.substr(i, end - i));
                i = end;
            }
            return tokens;
        }

        std::optional<int> toInt(const std::string &text)
        {
            int value = 0;
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc{} || end != text.data() + text.size())
                return std::nullopt;
            return value;
        }

        struct Entry
        {
            std::string key;
            std::string file;
            int x = 0;
            int y = 0;
            int w = 0;
            int h = 0;
            int frames = 1;
            int dx = 0;
            int dy = 0;
        };

        // One sprite's pixels before packing.
        struct Pixels
        {
            int w = 0;
            int h = 0;
            std::vector<std::uint8_t> rgba;
        };

        Pixels cut(const Image &image, int x, int y, int w, int h)
        {
            Pixels p{w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4)};
            for (int row = 0; row < h; ++row)
            {
                const std::size_t from = (static_cast<std::size_t>(y + row) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4;
                std::memcpy(p.rgba.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(w) * 4, image.rgba.data() + from,
                            static_cast<std::size_t>(w) * 4);
            }
            return p;
        }

        // Shelf packing in input order. Returns the atlas height, or 0 if it does not fit.
        int pack(const std::vector<Pixels> &sprites, std::vector<SpriteRect> &rects)
        {
            int x = 0;
            int y = 0;
            int shelf = 0;
            rects.clear();
            for (const Pixels &p : sprites)
            {
                const int w = p.w + 2 * kPadding;
                const int h = p.h + 2 * kPadding;
                if (x + w > kAtlasWidth)
                {
                    x = 0;
                    y += shelf;
                    shelf = 0;
                }
                rects.push_back({x + kPadding, y + kPadding, p.w, p.h});
                x += w;
                shelf = std::max(shelf, h);
            }
            const int height = y + shelf;
            return height <= kAtlasMaxHeight ? std::max(height, 1) : 0;
        }

        void blit(LocalSpriteAtlas &atlas, const SpriteRect &r, const Pixels &p)
        {
            // Rows and columns clamped into the sprite fill the padding with its edge pixels.
            for (int y = -kPadding; y < p.h + kPadding; ++y)
            {
                const int sy = std::clamp(y, 0, p.h - 1);
                for (int x = -kPadding; x < p.w + kPadding; ++x)
                {
                    const int sx = std::clamp(x, 0, p.w - 1);
                    const std::size_t to = (static_cast<std::size_t>(r.y + y) * static_cast<std::size_t>(atlas.width) + static_cast<std::size_t>(r.x + x)) * 4;
                    const std::size_t from = (static_cast<std::size_t>(sy) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(sx)) * 4;
                    std::memcpy(atlas.rgba.data() + to, p.rgba.data() + from, 4);
                }
            }
        }

        LocalSpriteAtlas buildAtlas(const std::vector<Pixels> &sprites, std::vector<std::string> &problems)
        {
            LocalSpriteAtlas atlas;
            std::vector<SpriteRect> rects;
            const int height = pack(sprites, rects);
            if (height == 0)
            {
                problems.push_back(std::format("art does not fit a {} x {} atlas", kAtlasWidth, kAtlasMaxHeight));
                return buildAtlas({sprites.front()}, problems);
            }
            atlas.width = kAtlasWidth;
            atlas.height = height;
            atlas.rgba.assign(static_cast<std::size_t>(atlas.width) * static_cast<std::size_t>(atlas.height) * 4, 0);
            for (std::size_t i = 0; i < sprites.size(); ++i)
                blit(atlas, rects[i], sprites[i]);
            atlas.rects = std::move(rects);
            return atlas;
        }

        constexpr std::array<Facing, 4> kFacings{Facing::North, Facing::East, Facing::South, Facing::West};

    } // namespace

    std::string artName(StructureMaterial material) { return keyName(toString(material)); }
    std::string artName(FurnitureKind kind)
    {
        // Fixed names (not the display names, which may change).
        constexpr std::string_view kNames[kFurnitureCount] = {"bedroll", "bed",   "double_bed",     "table",     "chair",
                                                              "storage_chest", "shelf", "cooking_hearth", "workbench", "altar"};
        return std::string(kNames[static_cast<std::size_t>(kind)]);
    }
    std::string artName(Good good) { return keyName(toString(good)); }
    std::string artName(CropStage stage) { return keyName(toString(stage)); }
    std::string artName(Facing facing) { return keyName(toString(facing)); }

    LocalArt::LocalArt()
    {
        std::vector<std::string> ignored;
        m_atlas = buildAtlas({Pixels{4, 4, std::vector<std::uint8_t>(64, 255)}}, ignored);
        resolve();
    }

    LocalArt LocalArt::load(const std::filesystem::path &table, std::vector<std::string> &problems)
    {
        if (!files::exists(table))
            return LocalArt{};
        const auto text = files::readTextFile(table);
        if (!text)
        {
            problems.push_back(std::format("cannot read '{}'", table.string()));
            return LocalArt{};
        }
        const std::filesystem::path base = table.parent_path();
        return parse(*text,
                     [&](const std::string &file, std::string &error)
                     { return loadPng(base / std::filesystem::path(std::u8string(file.begin(), file.end())), error); },
                     problems);
    }

    LocalArt LocalArt::parse(std::string_view table, const ImageLoader &loadImage, std::vector<std::string> &problems)
    {
        std::vector<Entry> entries;
        int lineNumber = 0;
        std::size_t start = 0;
        while (start <= table.size())
        {
            const std::size_t end = std::min(table.find('\n', start), table.size());
            const std::string_view line = table.substr(start, end - start);
            start = end + 1;
            ++lineNumber;
            const auto tokens = tokenize(line);
            if (!tokens)
            {
                problems.push_back(std::format("line {}: unterminated quote", lineNumber));
                continue;
            }
            if (tokens->empty())
                continue;
            const std::vector<std::string> &t = *tokens;
            Entry e;
            bool ok = t.size() == 6 || (t.size() == 10 && t[6] == "frames");
            if (ok)
            {
                e.key = t[0];
                e.file = t[1];
                const std::optional<int> numbers[] = {toInt(t[2]), toInt(t[3]), toInt(t[4]), toInt(t[5])};
                ok = std::all_of(std::begin(numbers), std::end(numbers), [](const auto &n) { return n.has_value(); });
                if (ok)
                {
                    e.x = *numbers[0];
                    e.y = *numbers[1];
                    e.w = *numbers[2];
                    e.h = *numbers[3];
                }
                if (ok && t.size() == 10)
                {
                    const auto frames = toInt(t[7]);
                    const auto dx = toInt(t[8]);
                    const auto dy = toInt(t[9]);
                    ok = frames && dx && dy && *frames >= 1 && *frames <= kMaxFrames;
                    if (ok)
                    {
                        e.frames = *frames;
                        e.dx = *dx;
                        e.dy = *dy;
                    }
                }
                ok = ok && e.w >= 1 && e.h >= 1 && e.w <= kMaxSpriteSide && e.h <= kMaxSpriteSide;
            }
            if (!ok)
            {
                problems.push_back(std::format("line {}: expected '<key> <png> <x> <y> <w> <h> [frames <n> <dx> <dy>]'", lineNumber));
                continue;
            }
            entries.push_back(std::move(e));
        }

        LocalArt art;
        std::vector<Pixels> sprites;
        sprites.push_back(Pixels{4, 4, std::vector<std::uint8_t>(64, 255)});
        std::map<std::string, std::optional<Image>> images;
        for (const Entry &e : entries)
        {
            if (art.m_keys.contains(e.key))
            {
                problems.push_back(std::format("'{}' is defined twice; the first is used", e.key));
                continue;
            }
            auto found = images.find(e.file);
            if (found == images.end())
            {
                std::string error;
                found = images.emplace(e.file, loadImage(e.file, error)).first;
                if (!found->second)
                    problems.push_back(std::format("'{}': {}", e.key, error.empty() ? "cannot load " + e.file : error));
            }
            if (!found->second)
                continue;
            const Image &image = *found->second;
            const int lastX = e.x + (e.frames - 1) * e.dx;
            const int lastY = e.y + (e.frames - 1) * e.dy;
            if (std::min(e.x, lastX) < 0 || std::min(e.y, lastY) < 0 || std::max(e.x, lastX) + e.w > image.width ||
                std::max(e.y, lastY) + e.h > image.height)
            {
                problems.push_back(std::format("'{}': area outside the {} x {} image {}", e.key, image.width, image.height, e.file));
                continue;
            }
            art.m_keys.emplace(e.key, ArtSprite{static_cast<int>(sprites.size()), e.frames});
            for (int f = 0; f < e.frames; ++f)
                sprites.push_back(cut(image, e.x + f * e.dx, e.y + f * e.dy, e.w, e.h));
        }
        art.m_atlas = buildAtlas(sprites, problems);
        if (art.m_atlas.rects.size() != sprites.size())
            art.m_keys.clear();
        art.resolve();
        return art;
    }

    ArtSprite LocalArt::find(std::string_view key) const
    {
        const auto it = m_keys.find(key);
        return it == m_keys.end() ? ArtSprite{} : it->second;
    }

    int LocalArt::furniture(FurnitureKind kind, Facing facing) const
    {
        const auto &sprites = m_furniture[index(kind)];
        const int own = sprites[index(facing)];
        return own != kNoSprite ? own : sprites[4];
    }

    ArtSprite LocalArt::settlerWalk(int variant, Facing facing) const
    {
        if (m_settlers.empty())
            return {};
        return m_settlers[static_cast<std::size_t>(variant) % m_settlers.size()].walk[index(facing)];
    }

    int LocalArt::settlerSleep(int variant) const
    {
        if (m_settlers.empty())
            return kNoSprite;
        return m_settlers[static_cast<std::size_t>(variant) % m_settlers.size()].sleep;
    }

    void LocalArt::resolve()
    {
        for (std::size_t m = 0; m < kMaterialCount; ++m)
        {
            const std::string name = artName(static_cast<StructureMaterial>(m));
            m_floor[m] = find("floor." + name).first;
            m_wall[m] = find("wall." + name).first;
            m_door[m] = find("door." + name).first;
            m_roof[m] = find("roof." + name).first;
        }
        for (std::size_t k = 0; k < kFurnitureCount; ++k)
        {
            const std::string name = "furniture." + artName(static_cast<FurnitureKind>(k));
            for (const Facing facing : kFacings)
                m_furniture[k][index(facing)] = find(name + "." + artName(facing)).first;
            m_furniture[k][4] = find(name).first;
        }
        for (std::size_t g = 0; g < kGoodCount; ++g)
            m_good[g] = find("good." + artName(static_cast<Good>(g))).first;
        for (std::size_t s = 0; s < m_crop.size(); ++s)
            m_crop[s] = find("crop." + artName(static_cast<CropStage>(s))).first;

        // Variants 0, 1, 2, ... until the first without a south walk.
        m_settlers.clear();
        for (int v = 0;; ++v)
        {
            const std::string name = std::format("settler.{}.", v);
            const ArtSprite south = find(name + "walk.south");
            if (!south.valid())
                break;
            SettlerLook look;
            for (const Facing facing : kFacings)
            {
                const ArtSprite walk = find(name + "walk." + artName(facing));
                look.walk[index(facing)] = walk.valid() ? walk : south;
            }
            look.sleep = find(name + "sleep").first;
            m_settlers.push_back(look);
        }
    }

    std::filesystem::path defaultArtTable()
    {
        const std::filesystem::path local = std::filesystem::path("assets") / "local_art.txt";
        if (files::exists(local))
            return local;
        return std::filesystem::path(OLAM_SOURCE_ASSET_DIR) / "local_art.txt";
    }

} // namespace olam
