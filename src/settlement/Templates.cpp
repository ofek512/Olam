#include "settlement/Templates.h"

#include "core/debug/Assert.h"
#include "settlement/ResourceState.h"
#include "settlement/SettlementMap.h"

#include <algorithm>
#include <array>

namespace olam
{

    namespace
    {

        // Builds a template part by part. Doors swing into the building.
        struct Builder
        {
            BuildingTemplate t;

            Builder(TemplateKind kind, std::string_view name, std::string_view description, int width, int height)
            {
                t.kind = kind;
                t.name = name;
                t.description = description;
                t.width = width;
                t.height = height;
            }

            void floors(StructureMaterial material)
            {
                for (int y = 0; y < t.height; ++y)
                {
                    for (int x = 0; x < t.width; ++x)
                        t.parts.push_back({StructureKind::Floor, material, {x, y}});
                }
            }

            void wall(LocalEdge edge, StructureMaterial material) { t.parts.push_back({StructureKind::Wall, material, {edge.x, edge.y}, edge.axis}); }

            // Walls around the bounds, leaving out `openings` (filled by door()).
            void outline(StructureMaterial material, std::initializer_list<LocalEdge> openings)
            {
                const auto add = [&](LocalEdge edge)
                {
                    if (std::find(openings.begin(), openings.end(), edge) == openings.end())
                        wall(edge, material);
                };
                for (int x = 0; x < t.width; ++x)
                {
                    add({x, 0, EdgeAxis::North});
                    add({x, t.height, EdgeAxis::North});
                }
                for (int y = 0; y < t.height; ++y)
                {
                    add({0, y, EdgeAxis::West});
                    add({t.width, y, EdgeAxis::West});
                }
            }

            // A timber door swinging towards the first tile of edgeTiles() with `flipped` (north or west).
            void door(LocalEdge edge, bool flipped)
            {
                TemplatePart part{StructureKind::Door, StructureMaterial::Timber, {edge.x, edge.y}, edge.axis};
                part.flipped = flipped;
                t.parts.push_back(part);
            }

            void furniture(FurnitureKind kind, LocalCoord cell, Facing facing = Facing::North)
            {
                TemplatePart part{StructureKind::Furniture, furnitureMaterials(kind).front(), cell};
                part.furniture = kind;
                part.facing = facing;
                t.parts.push_back(part);
            }

            void room(LocalCoord tile, RoomFunction function) { t.rooms.push_back({tile, function}); }
        };

        // Costs (default table, thatched roofs) in the comments let the founding supplies be checked by eye: about
        // 4000 kg of wood buys a shelter and one house or dormitory.
        std::array<BuildingTemplate, kTemplateCount> makeCatalogue()
        {
            std::array<BuildingTemplate, kTemplateCount> catalogue;

            // 3 x 2 tiles, sleeps 4: wood ~1240 kg, thatch ~270 kg.
            {
                Builder b(TemplateKind::TemporaryShelter, "Temporary shelter", "A small timber hut with bedrolls: first roof for 4 settlers",
                          3, 2);
                b.floors(StructureMaterial::PackedEarth);
                b.outline(StructureMaterial::Timber, {{1, 2, EdgeAxis::North}});
                b.door({1, 2, EdgeAxis::North}, true);
                for (int x : {1, 4, 7, 10})
                    b.furniture(FurnitureKind::Bedroll, {x, 0});
                b.room({0, 0}, RoomFunction::Dormitory);
                catalogue[static_cast<std::size_t>(TemplateKind::TemporaryShelter)] = std::move(b.t);
            }
            // 4 x 3 tiles: a bedroom for a couple and a kitchen, joined by a door. Wood ~2250 kg, thatch ~490 kg,
            // stone 150 kg for the hearth.
            {
                Builder b(TemplateKind::SmallHouse, "Small timber house", "Bedroom for a couple and a kitchen: a family home", 4, 3);
                b.floors(StructureMaterial::PackedEarth);
                b.outline(StructureMaterial::Timber, {{3, 3, EdgeAxis::North}});
                b.wall({2, 0, EdgeAxis::West}, StructureMaterial::Timber);
                b.wall({2, 2, EdgeAxis::West}, StructureMaterial::Timber);
                b.door({3, 3, EdgeAxis::North}, true);
                b.door({2, 1, EdgeAxis::West}, false);
                b.furniture(FurnitureKind::DoubleBed, {1, 0});
                b.furniture(FurnitureKind::StorageChest, {5, 0});
                b.furniture(FurnitureKind::CookingHearth, {13, 0});
                b.furniture(FurnitureKind::Chair, {11, 4});
                b.furniture(FurnitureKind::Table, {10, 5});
                b.room({0, 0}, RoomFunction::Bedroom);
                b.room({2, 0}, RoomFunction::Kitchen);
                catalogue[static_cast<std::size_t>(TemplateKind::SmallHouse)] = std::move(b.t);
            }
            // 6 x 3 tiles, sleeps 12 on bedrolls along both long walls. Wood ~2440 kg, thatch ~820 kg.
            {
                Builder b(TemplateKind::Dormitory, "Communal dormitory", "A long hall of bedrolls: cheap beds for 12, little privacy", 6,
                          3);
                b.floors(StructureMaterial::PackedEarth);
                b.outline(StructureMaterial::Timber, {{0, 1, EdgeAxis::West}});
                b.door({0, 1, EdgeAxis::West}, false);
                for (int x : {1, 5, 9, 13, 17, 21})
                {
                    b.furniture(FurnitureKind::Bedroll, {x, 0}, Facing::North);
                    b.furniture(FurnitureKind::Bedroll, {x, 8}, Facing::South);
                }
                b.room({0, 0}, RoomFunction::Dormitory);
                catalogue[static_cast<std::size_t>(TemplateKind::Dormitory)] = std::move(b.t);
            }
            // 3 x 2 tiles of shelves and chests: stores 1200 kg. Wood ~1380 kg, thatch 240 kg.
            {
                Builder b(TemplateKind::StorageShed, "Storage shed", "Shelves and chests that keep goods dry", 3, 2);
                b.floors(StructureMaterial::PackedEarth);
                b.outline(StructureMaterial::Timber, {{1, 2, EdgeAxis::North}});
                b.door({1, 2, EdgeAxis::North}, true);
                for (int x : {0, 4, 8})
                    b.furniture(FurnitureKind::Shelf, {x, 0});
                b.furniture(FurnitureKind::StorageChest, {0, 7});
                b.furniture(FurnitureKind::StorageChest, {10, 7});
                b.room({0, 0}, RoomFunction::Storage);
                catalogue[static_cast<std::size_t>(TemplateKind::StorageShed)] = std::move(b.t);
            }
            // 4 x 3 tiles with two workbenches. Wood ~1970 kg, thatch 480 kg.
            {
                Builder b(TemplateKind::Workshop, "Basic workshop", "Two workbenches for artisans", 4, 3);
                b.floors(StructureMaterial::PackedEarth);
                b.outline(StructureMaterial::Timber, {{1, 3, EdgeAxis::North}});
                b.door({1, 3, EdgeAxis::North}, true);
                b.furniture(FurnitureKind::Workbench, {1, 0});
                b.furniture(FurnitureKind::Workbench, {9, 0});
                b.furniture(FurnitureKind::StorageChest, {13, 11});
                b.room({0, 0}, RoomFunction::Workshop);
                catalogue[static_cast<std::size_t>(TemplateKind::Workshop)] = std::move(b.t);
            }
            return catalogue;
        }

        const std::array<BuildingTemplate, kTemplateCount> &catalogue()
        {
            static const std::array<BuildingTemplate, kTemplateCount> templates = makeCatalogue();
            return templates;
        }

        // One clockwise quarter turn of a template `height` tiles high: corner (x, y) goes to (height - y, x).
        LocalCoord turnCorner(LocalCoord corner, int height) { return {height - corner.y, corner.x}; }
        LocalCoord turnTile(LocalCoord tile, int height) { return {height - 1 - tile.y, tile.x}; }

        LocalEdge turnEdge(LocalEdge edge, int height)
        {
            const LocalCoord a = turnCorner({edge.x, edge.y}, height);
            const LocalCoord b = turnCorner(edgeEnd(edge), height);
            return {std::min(a.x, b.x), std::min(a.y, b.y), a.y == b.y ? EdgeAxis::North : EdgeAxis::West};
        }

        BuildingTemplate turnOnce(const BuildingTemplate &t)
        {
            BuildingTemplate turned = t;
            turned.width = t.height;
            turned.height = t.width;
            const int cellsHigh = t.height * kCellsPerTile;
            for (TemplatePart &part : turned.parts)
            {
                switch (part.kind)
                {
                case StructureKind::Floor:
                    part.at = turnTile(part.at, t.height);
                    break;
                case StructureKind::Furniture:
                {
                    // The footprint [x, x + w) x [y, y + h) turns into [H - y - h, H - y) x [x, x + w).
                    const CellSize size = footprint(furnitureInfo(part.furniture), part.facing);
                    part.at = {cellsHigh - part.at.y - size.h, part.at.x};
                    part.facing = static_cast<Facing>((static_cast<int>(part.facing) + 1) % static_cast<int>(Facing::Count));
                    break;
                }
                default:
                {
                    // A door keeps swinging towards the same (turned) tile.
                    const auto tiles = edgeTiles(part.edge());
                    const LocalCoord swing = turnTile(part.flipped ? tiles[0] : tiles[1], t.height);
                    const LocalEdge edge = turnEdge(part.edge(), t.height);
                    part.at = {edge.x, edge.y};
                    part.axis = edge.axis;
                    part.flipped = part.kind == StructureKind::Door && swing == edgeTiles(edge)[0];
                    break;
                }
                }
            }
            for (TemplateRoom &room : turned.rooms)
                room.tile = turnTile(room.tile, t.height);
            return turned;
        }

    } // namespace

    const BuildingTemplate &buildingTemplate(TemplateKind kind)
    {
        OLAM_ASSERT(kind < TemplateKind::Count);
        return catalogue()[static_cast<std::size_t>(kind)];
    }

    std::span<const BuildingTemplate> templateCatalogue() { return catalogue(); }

    BuildingTemplate positionTemplate(const BuildingTemplate &buildingTemplate, LocalCoord origin, int quarterTurns)
    {
        BuildingTemplate positioned = buildingTemplate;
        for (int turn = 0; turn < ((quarterTurns % 4) + 4) % 4; ++turn)
            positioned = turnOnce(positioned);
        for (TemplatePart &part : positioned.parts)
        {
            const std::int32_t scale = part.kind == StructureKind::Furniture ? kCellsPerTile : 1;
            part.at = {part.at.x + origin.x * scale, part.at.y + origin.y * scale};
        }
        for (TemplateRoom &room : positioned.rooms)
            room.tile = {room.tile.x + origin.x, room.tile.y + origin.y};
        return positioned;
    }

    Structure templateStructure(const TemplatePart &part)
    {
        Structure s;
        s.kind = part.kind;
        s.material = part.material;
        s.stage = ConstructionStage::Planned;
        s.tile = part.at;
        s.axis = part.axis;
        s.flipped = part.flipped;
        s.furniture = part.furniture;
        s.facing = part.facing;
        return s;
    }

    TemplateCheck checkTemplate(const SettlementMap &map, const ResourceState &resources, const ConstructionState &construction,
                                const BuildingTemplate &positioned)
    {
        TemplateCheck check;
        check.errors.reserve(positioned.parts.size());
        check.shared.reserve(positioned.parts.size());
        for (const TemplatePart &part : positioned.parts)
        {
            PlacementError error = PlacementError::None;
            bool shared = false;
            const Structure *existing = nullptr;
            if (isEdgeStructure(part.kind))
                existing = construction.structure(construction.edgeAt(part.edge()));
            else if (part.kind == StructureKind::Floor)
                existing = construction.structure(construction.floorAt(part.at));
            if (existing)
            {
                shared = existing->kind == part.kind && existing->material == part.material;
                error = shared ? PlacementError::None : PlacementError::Occupied;
            }
            else if (isEdgeStructure(part.kind))
                error = construction.checkEdge(map, resources, part.kind, part.material, part.edge());
            else if (part.kind == StructureKind::Floor)
                error = construction.checkFloor(map, resources, part.material, part.at);
            else
                error = construction.checkFurniture(map, resources, part.furniture, part.material, part.at, part.facing);
            check.errors.push_back(error);
            check.shared.push_back(shared);
            if (shared)
                continue;
            check.cost += construction.cost(templateStructure(part));
            if (error != PlacementError::None && (check.worst == PlacementError::None || error < check.worst))
                check.worst = error;
        }
        return check;
    }

    TemplateResult placeTemplate(const SettlementMap &map, ResourceState &resources, ConstructionState &construction,
                                 const BuildingTemplate &positioned, PlacementOptions options)
    {
        TemplateResult result;
        const TemplateCheck check = checkTemplate(map, resources, construction, positioned);
        result.error = check.worst;
        if (!placementAllowed(check.worst, options))
            return result;
        result.error = PlacementError::None;
        if (options.stage < ConstructionStage::Completed && !options.order.isValid())
            options.order = construction.createOrder();
        result.order = options.stage < ConstructionStage::Completed ? options.order : OrderId{};
        for (std::size_t i = 0; i < positioned.parts.size(); ++i)
        {
            if (check.shared[i])
            {
                ++result.shared;
                continue;
            }
            const TemplatePart &part = positioned.parts[i];
            options.flipped = part.flipped;
            options.facing = part.facing;
            PlacementResult placed;
            if (isEdgeStructure(part.kind))
                placed = construction.placeEdge(map, resources, part.kind, part.material, part.edge(), options);
            else if (part.kind == StructureKind::Floor)
                placed = construction.placeFloor(map, resources, part.material, part.at, options);
            else
                placed = construction.placeFurniture(map, resources, part.furniture, part.material, part.at, options);
            result.woodKg += placed.woodKg;
            result.placed += placed.error == PlacementError::None ? 1 : 0;
        }
        for (const TemplateRoom &room : positioned.rooms)
            construction.planRoomFunction(result.order, room.tile, room.function);
        return result;
    }

} // namespace olam
