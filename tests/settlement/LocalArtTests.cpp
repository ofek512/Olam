#include "TestFramework.h"
#include "settlement/ConstructionTestUtil.h"
#include "tools/settlement_viewer/ConstructionViews.h"
#include "tools/settlement_viewer/LocalArt.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace olam;

namespace
{

    // A 64 x 32 image whose pixel (x, y) is (x, y, 7, 255), so atlas pixels show where they were cut from.
    Image testImage()
    {
        Image image{64, 32, {}};
        for (int y = 0; y < image.height; ++y)
        {
            for (int x = 0; x < image.width; ++x)
            {
                image.rgba.push_back(static_cast<std::uint8_t>(x));
                image.rgba.push_back(static_cast<std::uint8_t>(y));
                image.rgba.push_back(7);
                image.rgba.push_back(255);
            }
        }
        return image;
    }

    LocalArt::ImageLoader testLoader()
    {
        return [](const std::string &file, std::string &error) -> std::optional<Image>
        {
            if (file == "sheet.png" || file == "with space.png")
                return testImage();
            error = "no such file";
            return std::nullopt;
        };
    }

    // The atlas pixel at (x, y) of a sprite.
    const std::uint8_t *atlasPixel(const LocalArt &art, int sprite, int x, int y)
    {
        const SpriteRect &r = art.atlas().rects[static_cast<std::size_t>(sprite)];
        return art.atlas().rgba.data() + (static_cast<std::size_t>(r.y + y) * static_cast<std::size_t>(art.atlas().width) + static_cast<std::size_t>(r.x + x)) * 4;
    }

} // namespace

OLAM_TEST(art_names_are_lower_case_keys)
{
    OLAM_CHECK(artName(StructureMaterial::WattleAndDaub) == "wattle_and_daub");
    OLAM_CHECK(artName(StructureMaterial::WoodPlank) == "wood_plank");
    OLAM_CHECK(artName(FurnitureKind::DoubleBed) == "double_bed");
    OLAM_CHECK(artName(FurnitureKind::CookingHearth) == "cooking_hearth");
    OLAM_CHECK(artName(Good::Food) == "food");
    OLAM_CHECK(artName(CropStage::Ripe) == "ripe");
    OLAM_CHECK(artName(Facing::West) == "west");
}

OLAM_TEST(empty_art_has_only_the_white_sprite)
{
    const LocalArt art;
    OLAM_CHECK(art.empty());
    OLAM_CHECK(art.atlas().rects.size() == 1);
    OLAM_CHECK(*atlasPixel(art, kWhiteSprite, 0, 0) == 255);
    OLAM_CHECK(art.floor(StructureMaterial::Timber) == kNoSprite);
    OLAM_CHECK(art.settlerVariants() == 0);
    OLAM_CHECK(!art.settlerWalk(0, Facing::South).valid());

    std::vector<std::string> problems;
    const LocalArt missing = LocalArt::load("no/such/local_art.txt", problems);
    OLAM_CHECK(missing.empty() && problems.empty());
}

OLAM_TEST(art_table_cuts_sprites_and_frames)
{
    const std::string table = R"(# comment line
floor.wood_plank   sheet.png 16 0 16 16
wall.timber        "with space.png" 0 16 16 16   # trailing comment
settler.0.walk.south sheet.png 0 0 8 8 frames 4 8 0
settler.0.walk.east  sheet.png 0 8 8 8 frames 4 8 0
settler.1.walk.south sheet.png 32 0 8 8
furniture.bed        sheet.png 48 0 8 16
furniture.bed.east   sheet.png 48 16 16 8
good.wood            sheet.png 56 0 8 8
crop.ripe            sheet.png 40 16 8 8
)";
    std::vector<std::string> problems;
    const LocalArt art = LocalArt::parse(table, testLoader(), problems);
    OLAM_CHECK(problems.empty());
    OLAM_CHECK(art.entryCount() == 9);
    // White + 1 + 1 + 4 + 4 + 1 + 1 + 1 + 1 + 1 sprites.
    OLAM_CHECK(art.atlas().rects.size() == 16);

    const int floor = art.floor(StructureMaterial::WoodPlank);
    OLAM_CHECK(floor > kWhiteSprite);
    OLAM_CHECK(art.atlas().rects[static_cast<std::size_t>(floor)].w == 16);
    // Pixels come from the right place of the image.
    OLAM_CHECK(atlasPixel(art, floor, 3, 5)[0] == 16 + 3 && atlasPixel(art, floor, 3, 5)[1] == 5);
    OLAM_CHECK(art.wall(StructureMaterial::Timber) > kWhiteSprite);
    OLAM_CHECK(art.floor(StructureMaterial::Timber) == kNoSprite);

    // Two looks; the second has only a south walk, used for every facing.
    OLAM_CHECK(art.settlerVariants() == 2);
    const ArtSprite south = art.settlerWalk(0, Facing::South);
    OLAM_CHECK(south.frames == 4);
    OLAM_CHECK(atlasPixel(art, south.frame(2), 0, 0)[0] == 16);
    OLAM_CHECK(south.frame(5) == south.frame(1));
    // A missing facing falls back to the south walk.
    OLAM_CHECK(art.settlerWalk(0, Facing::North).first == south.first);
    OLAM_CHECK(art.settlerWalk(0, Facing::East).first != south.first);
    OLAM_CHECK(art.settlerWalk(1, Facing::West).frames == 1);
    // Variants wrap around.
    OLAM_CHECK(art.settlerWalk(2, Facing::South).first == south.first);
    OLAM_CHECK(art.settlerSleep(0) == kNoSprite);

    // Furniture: the facing's own sprite, else the general one.
    OLAM_CHECK(art.furniture(FurnitureKind::Bed, Facing::East) != art.furniture(FurnitureKind::Bed, Facing::North));
    OLAM_CHECK(art.furniture(FurnitureKind::Bed, Facing::South) == art.furniture(FurnitureKind::Bed, Facing::North));
    OLAM_CHECK(art.furniture(FurnitureKind::Table, Facing::North) == kNoSprite);
    OLAM_CHECK(art.good(Good::Wood) > kWhiteSprite && art.good(Good::Stone) == kNoSprite);
    OLAM_CHECK(art.crop(CropStage::Ripe) > kWhiteSprite && art.crop(CropStage::Growing) == kNoSprite);
}

OLAM_TEST(art_table_reports_problems_and_keeps_the_rest)
{
    const std::string table = R"(floor.timber sheet.png 0 0 16
floor.thatch missing.png 0 0 16 16
floor.rough_stone sheet.png 60 0 16 16
settler.0.walk.south sheet.png 0 0 16 16 frames 8 16 0
floor.wood_plank sheet.png 0 0 16 16
floor.wood_plank sheet.png 16 0 16 16
wall.timber "sheet.png 0 0 16 16
door.timber sheet.png 0 0 16 16 frames 0 0 0
)";
    std::vector<std::string> problems;
    const LocalArt art = LocalArt::parse(table, testLoader(), problems);
    // Too few numbers, a missing file, an area off the image, frames off the image, a duplicate, an unterminated
    // quote and zero frames.
    OLAM_CHECK(problems.size() == 7);
    OLAM_CHECK(art.entryCount() == 1);
    OLAM_CHECK(art.floor(StructureMaterial::WoodPlank) > kWhiteSprite);
    OLAM_CHECK(atlasPixel(art, art.floor(StructureMaterial::WoodPlank), 0, 0)[0] == 0);
    OLAM_CHECK(art.settlerVariants() == 0);
}

OLAM_TEST(structure_quads_use_art_when_available)
{
    const SettlementMap *map = test::constructionTestMap();
    if (!map)
        return;
    const auto area = test::findClearArea(*map, 2, 2);
    if (!area)
        return;
    ResourceState resources;
    ConstructionState construction;
    construction.placeFloor(*map, resources, StructureMaterial::WoodPlank, *area);
    construction.placeEdge(*map, resources, StructureKind::Wall, StructureMaterial::Timber, {area->x, area->y, EdgeAxis::North});
    construction.placeEdge(*map, resources, StructureKind::Wall, StructureMaterial::RoughStone, {area->x, area->y, EdgeAxis::West});

    std::vector<std::string> problems;
    const LocalArt art = LocalArt::parse("floor.wood_plank sheet.png 0 0 16 16\nwall.timber sheet.png 16 0 16 16\n", testLoader(), problems);
    std::vector<StructureQuad> plain;
    std::vector<StructureQuad> quads;
    const Rect visible{static_cast<float>(area->x) - 4.0f, static_cast<float>(area->y) - 4.0f, 8.0f, 8.0f};
    collectStructureQuads(construction, visible, 16.0f, plain);
    collectStructureQuads(construction, visible, 16.0f, quads, RoomOverlay::Roofs, &art);
    OLAM_CHECK(std::none_of(plain.begin(), plain.end(), [](const StructureQuad &q) { return q.sprite != kNoSprite; }));
    OLAM_CHECK(quads.size() == plain.size());
    // The floor and the timber wall get sprites; the stone wall without art stays a flat colour.
    OLAM_CHECK(quads[0].sprite == art.floor(StructureMaterial::WoodPlank));
    const auto textured = std::count_if(quads.begin(), quads.end(), [](const StructureQuad &q) { return q.sprite > kWhiteSprite; });
    OLAM_CHECK(textured == 2);
    // The timber wall runs east-west: a thin horizontal band of its texture.
    const auto wall = std::find_if(quads.begin(), quads.end(), [&](const StructureQuad &q) { return q.sprite == art.wall(StructureMaterial::Timber); });
    OLAM_CHECK(wall != quads.end() && wall->uv0.x == 0.0f && wall->uv1.x == 1.0f && wall->uv1.y - wall->uv0.y < 0.5f);
}
