#pragma once

#include "core/image/Image.h"
#include "settlement/Construction.h"
#include "settlement/Furniture.h"
#include "settlement/Goods.h"
#include "settlement/SettlementSimulation.h"
#include "tools/settlement_viewer/LocalSprites.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace olam
{

    // Art for the local map from image files (Phase 5V). A sprite table (assets/local_art.txt) names areas of PNG
    // files for things in the settlement; LocalArt packs them into one atlas. Purely presentation: the simulation
    // never sees sprites, and anything without art falls back to flat colours. No SDL.
    //
    // Table lines: `<key> <png> <x> <y> <w> <h> [frames <n> <dx> <dy>]`, the png relative to the table's directory
    // (quoted if it has spaces); `#` starts a comment. Frame i of an animation is at (x + i * dx, y + i * dy).
    // Keys (see docs/ART.md):
    //   floor.<material>  wall.<material>  door.<material>  roof.<material>
    //   furniture.<kind>[.<facing>]   good.<good>   crop.<stage>
    //   settler.<variant>.walk.<facing> (frames; variants 0, 1, 2, ... give settlers different looks)
    //   settler.<variant>.sleep

    // Sprite 0 of every art atlas: a white block, drawn tinted for untextured quads.
    constexpr int kWhiteSprite = 0;
    constexpr int kNoSprite = -1;

    // Atlas sprites of one table entry: `frames` consecutive ids from `first`.
    struct ArtSprite
    {
        int first = kNoSprite;
        int frames = 0;

        bool valid() const { return first >= 0; }
        int frame(std::uint32_t i) const { return frames > 0 ? first + static_cast<int>(i % static_cast<std::uint32_t>(frames)) : first; }
    };

    // Key names: lower case with underscores ("wood_plank", "double_bed").
    std::string artName(StructureMaterial material);
    std::string artName(FurnitureKind kind);
    std::string artName(Good good);
    std::string artName(CropStage stage);
    std::string artName(Facing facing);

    class LocalArt
    {
    public:
        // Returns the image for a png path from the table, or nullopt (with an error) if it cannot be loaded.
        using ImageLoader = std::function<std::optional<Image>(const std::string &file, std::string &error)>;

        // Only the white sprite.
        LocalArt();

        // Reads the table file; a missing table gives empty art. Problems (bad lines, missing files, areas outside
        // their image) are reported and the affected entries skipped.
        static LocalArt load(const std::filesystem::path &table, std::vector<std::string> &problems);
        static LocalArt parse(std::string_view table, const ImageLoader &loadImage, std::vector<std::string> &problems);

        // True if no entry loaded (everything is drawn in flat colours).
        bool empty() const { return m_keys.empty(); }
        std::size_t entryCount() const { return m_keys.size(); }
        const LocalSpriteAtlas &atlas() const { return m_atlas; }

        ArtSprite find(std::string_view key) const;

        int floor(StructureMaterial material) const { return m_floor[index(material)]; }
        int wall(StructureMaterial material) const { return m_wall[index(material)]; }
        int door(StructureMaterial material) const { return m_door[index(material)]; }
        int roof(StructureMaterial material) const { return m_roof[index(material)]; }
        // The facing's own sprite, else the kind's general one.
        int furniture(FurnitureKind kind, Facing facing) const;
        int good(Good good) const { return m_good[index(good)]; }
        int crop(CropStage stage) const { return m_crop[index(stage)]; }

        // Looks for settlers; each settler keeps one (by id).
        int settlerVariants() const { return static_cast<int>(m_settlers.size()); }
        ArtSprite settlerWalk(int variant, Facing facing) const;
        int settlerSleep(int variant) const;

    private:
        template <typename E>
        static std::size_t index(E e)
        {
            return static_cast<std::size_t>(e);
        }

        void resolve();

        struct SettlerLook
        {
            std::array<ArtSprite, 4> walk;
            int sleep = kNoSprite;
        };

        LocalSpriteAtlas m_atlas;
        std::map<std::string, ArtSprite, std::less<>> m_keys;
        std::array<int, kMaterialCount> m_floor{};
        std::array<int, kMaterialCount> m_wall{};
        std::array<int, kMaterialCount> m_door{};
        std::array<int, kMaterialCount> m_roof{};
        std::array<std::array<int, 5>, kFurnitureCount> m_furniture{};
        std::array<int, kGoodCount> m_good{};
        std::array<int, static_cast<std::size_t>(CropStage::Count)> m_crop{};
        std::vector<SettlerLook> m_settlers;
    };

    // The art table: `assets/local_art.txt` under the working directory, else under the source tree.
    std::filesystem::path defaultArtTable();

} // namespace olam
