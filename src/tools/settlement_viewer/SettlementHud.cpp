#include "tools/settlement_viewer/SettlementHud.h"

#include "settlement/FoundingCamp.h"
#include "tools/settlement_viewer/PopulationViews.h"

#include <algorithm>
#include <format>
#include <string>

namespace olam
{

    namespace
    {

        constexpr float kPad = 8.0f;
        constexpr float kButtonH = 28.0f;
        constexpr float kGap = 6.0f;
        constexpr float kSidePanelW = 600.0f;

        float line() { return UiContext::lineHeight(); }

        HudCommand command(HudAction action)
        {
            HudCommand c;
            c.action = action;
            return c;
        }

        std::string serviceText(const RoomStatus &status)
        {
            switch (status.service)
            {
            case RoomService::Housing:
                return std::format("sleeps {}", status.serviceCapacity);
            case RoomService::Storage:
                return std::format("stores {} kg", status.serviceCapacity);
            case RoomService::Food:
                return std::format("{} cooking place(s)", status.serviceCapacity);
            case RoomService::Production:
                return std::format("{} work place(s)", status.serviceCapacity);
            case RoomService::Amenity:
                return std::format("seats {}", status.serviceCapacity);
            case RoomService::Faith:
                return std::format("{} worshippers", status.serviceCapacity);
            case RoomService::Health:
                return std::format("{} patient bed(s)", status.serviceCapacity);
            case RoomService::None:
            case RoomService::Count:
                break;
            }
            return "no service";
        }

        std::string functionTooltip(const RoomFunctionInfo &info)
        {
            std::string text = std::format("{}\n{}", info.name, info.description);
            for (const FurnitureRequirement &requirement : info.required)
            {
                if (requirement.count > 0)
                    text += std::format("\nNeeds {}", requirement.what);
            }
            if (info.service != RoomService::None)
                text += std::format("\nProvides {}", toString(info.service));
            return text;
        }

        std::string furnitureTooltip(const ConstructionState &construction, const FurnitureInfo &info, StructureMaterial material)
        {
            const double cell = 2.0 / kCellsPerTile;
            std::string text = std::format("{}\n{}\nSize {:.1f} x {:.1f} m\nCost {}", info.name, info.description, info.width * cell,
                                           info.depth * cell, describeGoods(construction.costs().furnitureCost(info.kind, material)));
            std::string uses;
            for (const RoomFunction function : functionsUsing(info.kind))
                uses += (uses.empty() ? "" : ", ") + std::string(toString(function));
            return text + "\nUsed in " + uses;
        }

        std::string structureTooltip(const ConstructionState &construction, StructureKind kind, StructureMaterial material)
        {
            const StructureProperties &p = structureProperties(kind, material);
            return std::format("{} ({})\nCost {}\nIntegrity {}  insulation {}  work {}", toString(kind), toString(material),
                               describeGoods(construction.costs().structure(kind, material)), p.maxIntegrity, p.insulation,
                               p.workRequired);
        }

        // Left to right row of buttons of one width.
        struct Row
        {
            float x;
            float y;
            float w;

            Rect next()
            {
                const Rect r{x, y, w, kButtonH};
                x += w + kGap;
                return r;
            }
        };

        // What a template's parts cost, and its roof if every tile is thatched.
        std::string templateTooltip(const ConstructionState &construction, const BuildingTemplate &t, double tileMeters)
        {
            GoodAmounts parts;
            for (const TemplatePart &part : t.parts)
                parts += construction.cost(templateStructure(part));
            const auto tiles = static_cast<std::uint32_t>(t.width * t.height);
            const GoodAmounts roof = construction.costs().roof(roofMaterials().front()) * tiles;
            std::string rooms;
            for (const TemplateRoom &room : t.rooms)
                rooms += (rooms.empty() ? "" : ", ") + std::string(toString(room.function));
            return std::format("{}\n{}\n{} x {} tiles ({:.0f} x {:.0f} m): {}\nCost {}\nRoof {}\nA blueprint like any other: edit or extend it",
                               t.name, t.description, t.width, t.height, t.width * tileMeters, t.height * tileMeters, rooms,
                               describeGoods(parts), describeGoods(roof));
        }

        void topBar(UiContext &ui, const HudModel &model, const HudState &state)
        {
            const Vec2 view = ui.viewport();
            ui.panel({0.0f, 0.0f, view.x, kHudTopBar});
            const SettlementTotals &t = state.totals;
            float x = kPad;
            const float y = (kHudTopBar - UiContext::kGlyph * UiContext::kTextScale) * 0.5f;
            for (std::size_t g = 0; g < kGoodCount; ++g)
            {
                const auto good = static_cast<Good>(g);
                ui.fill({x, y, 14.0f, 14.0f}, goodColor(good));
                x += 20.0f;
                const std::string text = std::format("{} {}", toString(good), t.available[good]);
                ui.text({x, y}, text);
                x += UiContext::textWidth(text) + 18.0f;
            }
            const std::string beds = std::format("Beds {} private, {} shared", t.privateBeds, t.communalBeds);
            const std::string rooms = std::format("Rooms {} ({} working)   Buildings {}", t.rooms, t.workingRooms, t.buildings);
            // The longest text that fits; the settlers' housing goes last.
            std::vector<std::string> candidates = {beds + "   " + rooms, beds};
            UiColor color = UiContext::kDim;
            if (model.sim && model.sim->population() > 0)
            {
                // Phase 4C-4F: the clock and how the people live.
                const SettlementSimulation &sim = *model.sim;
                const auto population = static_cast<std::uint32_t>(sim.population());
                const std::string clock = clockText(sim.day(), sim.minuteOfDay()) +
                                          (model.speed == 0 ? " paused" : std::format(" x{}", model.speed));
                const std::string people = std::format("Pop {}: {} housed, {} at camp", population, sim.housedCount(),
                                                       population - std::min(population, sim.housedCount()));
                const std::string living = std::format("Living {}", sim.averageStandard());
                candidates = {clock + "   " + people + "   " + living + "   " + rooms, clock + "   " + people + "   " + living,
                              clock + "   " + people, clock};
                color = sim.housedCount() < population ? UiContext::kWarning : UiContext::kGood;
            }
            else if (model.settlers > 0)
            {
                const Housing h = housingOf(model.settlers, t.privateBeds + t.communalBeds);
                const std::string settlers = std::format("Settlers {}: {} housed, {} at camp", model.settlers, h.housed, h.homeless);
                candidates = {settlers + "   " + beds + "   " + rooms, settlers + "   " + beds, settlers};
                color = h.homeless > 0 ? UiContext::kWarning : UiContext::kGood;
            }
            for (const std::string &text : candidates)
            {
                const float right = view.x - kPad - UiContext::textWidth(text);
                if (right > x)
                {
                    ui.text({right, y}, text, color);
                    break;
                }
            }
        }

        // Until the camp is placed, a banner asks where the settlers should stop.
        void campBanner(UiContext &ui, const HudModel &model, std::vector<HudCommand> &out)
        {
            if (!model.campPending)
                return;
            const Vec2 view = ui.viewport();
            const std::string first = std::format("Your {} settlers have arrived. Where do they make camp?", model.settlers);
            const std::string second = "Click the map to place the supply stockpile and campfire.";
            const float w = std::max(UiContext::textWidth(first), UiContext::textWidth(second)) + kPad * 2.0f;
            const float h = kPad * 2.0f + line() * 2.0f + kButtonH + kGap;
            const Rect r{(view.x - w) * 0.5f, kHudTopBar + 12.0f, w, h};
            ui.panel(r);
            ui.text({r.x + kPad, r.y + kPad}, first);
            ui.text({r.x + kPad, r.y + kPad + line()}, second, UiContext::kDim);
            if (ui.button({r.x + (w - 400.0f) * 0.5f, r.y + kPad + line() * 2.0f + kGap, 400.0f, kButtonH}, "Camp near the centre",
                          false, true, "The nearest usable spot to the map centre [Enter]"))
                out.push_back(command(HudAction::PlaceCampDefault));
        }

        void bottomBar(UiContext &ui, const HudModel &model, HudState &state, std::vector<HudCommand> &out)
        {
            const Vec2 view = ui.viewport();
            ui.panel({0.0f, view.y - kHudBottomBar, view.x, kHudBottomBar});
            const BuildTool tool = model.tool.tool();
            const bool structural = tool == BuildTool::Wall || tool == BuildTool::Door || tool == BuildTool::Floor;
            Row row{kPad, view.y - kHudBottomBar + (kHudBottomBar - kButtonH) * 0.5f, 160.0f};
            if (ui.button(row.next(), "Structure", model.buildMode && state.menu == HudMenu::Structure, true,
                          "Walls, doors and floors [B, then 1-3]"))
            {
                state.menu = state.menu == HudMenu::Structure && model.buildMode ? HudMenu::None : HudMenu::Structure;
                HudCommand c = command(HudAction::SelectTool);
                c.tool = structural ? tool : BuildTool::Wall;
                out.push_back(c);
            }
            if (ui.button(row.next(), "Furniture", model.buildMode && state.menu == HudMenu::Furniture, true,
                          "Beds, tables, storage, hearths, workbenches and altars:\nwhat makes a room work"))
            {
                state.menu = state.menu == HudMenu::Furniture && model.buildMode ? HudMenu::None : HudMenu::Furniture;
                HudCommand c = command(HudAction::SelectFurniture);
                c.furniture = model.tool.furniture();
                out.push_back(c);
            }
            if (ui.button(row.next(), "Templates", model.buildMode && state.menu == HudMenu::Templates, true,
                          "Premade buildings: a shelter, house, dormitory, shed, workshop.\nPlaced as ordinary blueprints you can "
                          "edit and extend."))
            {
                state.menu = state.menu == HudMenu::Templates && model.buildMode ? HudMenu::None : HudMenu::Templates;
                HudCommand c = command(HudAction::SelectTemplate);
                c.buildingTemplate = model.tool.buildingTemplate();
                out.push_back(c);
            }
            if (ui.button(row.next(), "Stockpile", model.buildMode && tool == BuildTool::Stockpile, true,
                          "Drag a rectangle to mark storage ground.\nGoods live in stockpiles; blueprints reserve them there."))
            {
                state.menu = HudMenu::None;
                HudCommand c = command(HudAction::SelectTool);
                c.tool = BuildTool::Stockpile;
                out.push_back(c);
            }
            if (ui.button(row.next(), "Remove", model.buildMode && tool == BuildTool::Remove, true,
                          "Click or drag to remove [4].\nBlueprint mode: finished work gets a demolition blueprint\n(builders "
                          "salvage half its cost); instant mode removes it at once."))
            {
                state.menu = HudMenu::None;
                HudCommand c = command(HudAction::SelectTool);
                c.tool = BuildTool::Remove;
                out.push_back(c);
            }
            if (ui.button(row.next(), "People", state.menu == HudMenu::People, true,
                          "Jobs, the economy and the settlement's news.\nSettlers haul, build and gather by themselves."))
                state.menu = state.menu == HudMenu::People ? HudMenu::None : HudMenu::People;
            row.x += kGap * 3.0f;
            if (ui.button(row.next(), model.instantBuild ? "Instant" : "Blueprint", model.instantBuild, true,
                          "Blueprints are planned, supplied from stockpiles and built\nby the settlers. Instant building is a free "
                          "developer shortcut [I]."))
                out.push_back(command(HudAction::ToggleInstant));
            row.w = 238.0f;
            if (ui.button(row.next(), std::format("Overlay: {}", toString(model.overlay)), false, true,
                          "Show roofs, rooms in colour, or neither [O]"))
                out.push_back(command(HudAction::CycleOverlay));
            if (model.buildMode)
            {
                row.w = 128.0f;
                if (ui.button(row.next(), "Done", false, true, "Leave build mode [Esc]"))
                {
                    if (state.menu != HudMenu::People)
                        state.menu = HudMenu::None;
                    out.push_back(command(HudAction::LeaveBuildMode));
                }
                std::string hint;
                if (tool == BuildTool::Template)
                    hint = std::format("{}  [R] turn  click to place", olam::buildingTemplate(model.tool.buildingTemplate()).name);
                else if (tool == BuildTool::Furniture)
                    hint = std::format("{} ({}), facing {}  [R] turn", furnitureInfo(model.tool.furniture()).name,
                                       toString(model.tool.material()), toString(model.tool.facing()));
                else if (const auto kind = model.tool.kind())
                    hint = std::format("{} ({})  drag on the map", toString(*kind), toString(model.tool.material()));
                else
                    hint = std::format("{}  drag on the map", toString(tool));
                const float x = view.x - kPad - UiContext::textWidth(hint);
                if (x > row.x)
                    ui.text({x, row.y + 6.0f}, hint, UiContext::kDim);
            }
        }

        // Material buttons of the current tool, with their costs in the tooltips.
        void materialRow(UiContext &ui, const HudModel &model, Row row, std::vector<HudCommand> &out)
        {
            const auto kind = model.tool.kind();
            if (!kind)
                return;
            for (const StructureMaterial material : model.tool.materials())
            {
                const std::string tooltip = *kind == StructureKind::Furniture
                                                ? furnitureTooltip(model.construction, furnitureInfo(model.tool.furniture()), material)
                                                : structureTooltip(model.construction, *kind, material);
                if (ui.button(row.next(), toString(material), model.tool.material() == material, true, tooltip))
                {
                    HudCommand c = command(HudAction::SelectMaterial);
                    c.material = material;
                    out.push_back(c);
                }
            }
        }

        void buildMenu(UiContext &ui, const HudModel &model, HudState &state, std::vector<HudCommand> &out)
        {
            if (state.menu == HudMenu::None || state.menu == HudMenu::People || !model.buildMode)
                return;
            const Vec2 view = ui.viewport();
            const float rows = state.menu == HudMenu::Furniture ? 3.0f : 2.0f;
            const float h = rows * (kButtonH + kGap) + kPad * 2.0f - kGap;
            const float top = view.y - kHudBottomBar - h - 4.0f;
            const float w = std::min(view.x - kSidePanelW - kPad * 3.0f, 1000.0f);
            ui.panel({kPad, top, std::max(w, 400.0f), h});
            Row first{kPad * 2.0f, top + kPad, 176.0f};
            if (state.menu == HudMenu::Structure)
            {
                constexpr BuildTool kTools[] = {BuildTool::Wall, BuildTool::Door, BuildTool::Floor};
                constexpr std::string_view kLabels[] = {"Wall [1]", "Door [2]", "Floor [3]"};
                for (std::size_t i = 0; i < std::size(kTools); ++i)
                {
                    const auto kind = static_cast<StructureKind>(i);
                    const std::string tooltip = structureTooltip(model.construction, kind, structureMaterials(kind).front());
                    if (ui.button(first.next(), kLabels[i], model.tool.tool() == kTools[i], true, tooltip))
                    {
                        HudCommand c = command(HudAction::SelectTool);
                        c.tool = kTools[i];
                        out.push_back(c);
                    }
                }
                if (ui.button(first.next(), "Field", model.tool.tool() == BuildTool::Field, true,
                              "Drag a farm field on fertile open ground (trees are cleared).\nFarmers and laborers sow it; the "
                              "harvest is the settlement's lasting food."))
                {
                    HudCommand c = command(HudAction::SelectTool);
                    c.tool = BuildTool::Field;
                    out.push_back(c);
                }
                materialRow(ui, model, {kPad * 2.0f, top + kPad + kButtonH + kGap, 272.0f}, out);
                return;
            }
            if (state.menu == HudMenu::Templates)
            {
                // Short labels: the full name is in the tooltip.
                constexpr std::string_view kLabels[kTemplateCount] = {"Shelter", "House", "Dormitory", "Shed", "Workshop"};
                first.w = 176.0f;
                for (const BuildingTemplate &t : templateCatalogue())
                {
                    const bool current = model.tool.tool() == BuildTool::Template && model.tool.buildingTemplate() == t.kind;
                    if (ui.button(first.next(), kLabels[static_cast<std::size_t>(t.kind)], current, true,
                                  templateTooltip(model.construction, t, model.tileMeters)))
                    {
                        HudCommand c = command(HudAction::SelectTemplate);
                        c.buildingTemplate = t.kind;
                        out.push_back(c);
                    }
                }
                Row second{kPad * 2.0f, top + kPad + kButtonH + kGap, 272.0f};
                if (ui.button(second.next(), std::format("Turn [R]: {}", model.tool.templateTurns() * 90), false, true,
                              "Quarter turn clockwise"))
                    out.push_back(command(HudAction::Rotate));
                return;
            }

            first.w = 160.0f;
            for (std::size_t c = 0; c < static_cast<std::size_t>(FurnitureCategory::Count); ++c)
            {
                const auto category = static_cast<FurnitureCategory>(c);
                if (ui.button(first.next(), toString(category), state.category == category))
                    state.category = category;
            }
            Row items{kPad * 2.0f, top + kPad + kButtonH + kGap, 176.0f};
            for (const FurnitureInfo &info : furnitureCatalogue())
            {
                if (info.category != state.category)
                    continue;
                const bool current = model.tool.tool() == BuildTool::Furniture && model.tool.furniture() == info.kind;
                if (ui.button(items.next(), info.name, current, true,
                              furnitureTooltip(model.construction, info, furnitureMaterials(info.kind).front())))
                {
                    HudCommand c = command(HudAction::SelectFurniture);
                    c.furniture = info.kind;
                    out.push_back(c);
                }
            }
            Row last{kPad * 2.0f, top + kPad + (kButtonH + kGap) * 2.0f, 272.0f};
            if (model.tool.tool() == BuildTool::Furniture)
            {
                materialRow(ui, model, last, out);
                last.x += (last.w + kGap) * static_cast<float>(model.tool.materials().size());
                if (ui.button(last.next(), std::format("Turn [R]: {}", toString(model.tool.facing())), false, true,
                              "Quarter turn clockwise. Beds face where the pillow is."))
                    out.push_back(command(HudAction::Rotate));
            }
        }

        // Bottom-right panels stack upwards from the bar.
        struct Stack
        {
            float bottom;

            Rect take(float h)
            {
                bottom -= h + 4.0f;
                return {0.0f, bottom, 0.0f, h};
            }
        };

        Rect sideRect(const UiContext &ui, Stack &stack, float h)
        {
            Rect r = stack.take(h);
            r.x = ui.viewport().x - kSidePanelW - kPad;
            r.w = kSidePanelW;
            return r;
        }

        bool closeButton(UiContext &ui, Rect panel)
        {
            return ui.button({panel.x + panel.w - kButtonH - 4.0f, panel.y + 4.0f, kButtonH, kButtonH}, "x", false, true, "Close");
        }

        void roomPanel(UiContext &ui, const HudModel &model, Stack &stack, std::vector<HudCommand> &out)
        {
            const ConstructionState &construction = model.construction;
            const Room *room = construction.rooms().room(model.room);
            if (!room)
                return;
            const RoomStatus status = evaluateRoom(construction, model.room);
            const BuildingSummary building = summarizeBuilding(construction, room->building);
            const float functionRows = 3.0f;
            const float h = kPad * 2.0f + line() * 4.0f + (kButtonH + kGap) * (functionRows + 1.0f) + line() + kButtonH;
            const Rect r = sideRect(ui, stack, h);
            ui.panel(r);
            if (closeButton(ui, r))
                out.push_back(command(HudAction::CloseSelection));
            float y = r.y + kPad;
            const float x = r.x + kPad;
            ui.text({x, y}, std::format("Room #{}: {}   in {} #{}", model.room.value, toString(room->function), building.name,
                                        room->building.value));
            y += line();
            if (status.functional)
                ui.text({x, y}, "Working: " + serviceText(status), UiContext::kGood);
            else if (room->function == RoomFunction::Unassigned)
                ui.text({x, y},
                        status.suggested != RoomFunction::Unassigned ? std::format("Unassigned: suits a {}", toString(status.suggested))
                                                                     : "Unassigned: choose a use below",
                        UiContext::kDim);
            else
                ui.text({x, y}, std::format("Not working: needs {}", status.missing.empty() ? "?" : status.missing.front()),
                        UiContext::kWarning);
            y += line();
            const double area = static_cast<double>(status.tiles) * model.tileMeters * model.tileMeters;
            ui.text({x, y}, std::format("{} tiles ({:.0f} m2)  comfort {}  privacy {}", status.tiles, area, status.comfort, status.privacy));
            y += line();
            std::string furniture = std::format("condition {}  furnishing {}  furniture {}", status.condition, status.furnishing,
                                                status.furniture);
            if (status.unfinishedFurniture > 0)
                furniture += std::format(" (+{} unfinished)", status.unfinishedFurniture);
            if (status.crowding > 0)
                furniture += std::format("  crowded by {}", status.crowding);
            ui.text({x, y}, furniture, status.crowding > 0 ? UiContext::kWarning : UiContext::kText);
            y += line();

            // Designations, three per row.
            const float bw = (r.w - kPad * 2.0f - kGap * 2.0f) / 3.0f;
            std::size_t i = 0;
            for (const RoomFunctionInfo &info : roomFunctionCatalogue())
            {
                const Rect b{x + static_cast<float>(i % 3) * (bw + kGap), y + static_cast<float>(i / 3) * (kButtonH + kGap), bw, kButtonH};
                if (ui.button(b, info.name, room->function == info.function, true, functionTooltip(info)))
                {
                    HudCommand c = command(HudAction::SetRoomFunction);
                    c.function = info.function;
                    out.push_back(c);
                }
                ++i;
            }
            y += functionRows * (kButtonH + kGap);

            // Roof: mode and material, then what it still needs.
            ui.text({x, y + 6.0f}, "Roof");
            Row roof{x + 80.0f, y, 104.0f};
            for (int m = 0; m < static_cast<int>(RoofMode::Count); ++m)
            {
                const auto mode = static_cast<RoofMode>(m);
                if (ui.button(roof.next(), toString(mode), room->roof.mode == mode, true, "Automatic roofs need walls close enough to carry them"))
                {
                    HudCommand c = command(HudAction::SetRoofMode);
                    c.roofMode = mode;
                    out.push_back(c);
                }
            }
            roof.x += kGap;
            for (const StructureMaterial material : roofMaterials())
            {
                const std::string tooltip = std::format("{} roof\nCost per tile {}", toString(material),
                                                        describeGoods(construction.costs().roof(material)));
                if (ui.button(roof.next(), toString(material), room->roof.material == material, true, tooltip))
                {
                    HudCommand c = command(HudAction::SetRoofMaterial);
                    c.material = material;
                    out.push_back(c);
                }
            }
            y += kButtonH + kGap;
            if (room->roofComplete())
            {
                ui.text({x, y + 6.0f}, std::format("{} roof built", toString(room->roof.material)), UiContext::kGood);
            }
            else if (room->roofed())
            {
                const GoodAmounts cost = construction.roofCost(model.room);
                const bool affordable = construction.stockpiles().totalAvailable().covers(cost);
                ui.text({x, y + 6.0f}, "Needs " + describeGoods(cost), affordable ? UiContext::kText : UiContext::kWarning);
                if (ui.button({r.x + r.w - 180.0f - kPad, y, 180.0f, kButtonH}, "Build roof", false, affordable,
                              "Roofers take the goods from the nearest stockpiles (debug)"))
                    out.push_back(command(HudAction::BuildRoof));
            }
            else
            {
                ui.text({x, y + 6.0f}, room->roof.mode == RoofMode::Disabled ? "Open to the sky" : "No roof: too wide for its walls",
                        UiContext::kDim);
            }
        }

        void orderPanel(UiContext &ui, const HudModel &model, Stack &stack, std::vector<HudCommand> &out)
        {
            const ConstructionState &construction = model.construction;
            const ConstructionOrder *order = construction.order(model.order);
            if (!order)
                return;
            const GoodAmounts shortfall = construction.orderShortfall(model.order);
            const float h = kPad * 2.0f + line() * 5.0f + kButtonH;
            const Rect r = sideRect(ui, stack, h);
            ui.panel(r);
            const float x = r.x + kPad;
            float y = r.y + kPad;
            const ConstructionStage stage = construction.orderStage(model.order);
            std::size_t renovations = 0;
            std::size_t demolitions = 0;
            for (const StructureId id : order->components)
            {
                const Structure &s = *construction.structure(id);
                demolitions += s.demolition ? 1 : 0;
                renovations += s.replaces.isValid() && !s.demolition ? 1 : 0;
            }
            std::string title = std::format("Blueprint #{}: {}, {} part(s)", model.order.value, toString(stage), order->components.size());
            if (renovations > 0 || demolitions > 0)
                title += std::format(" ({} renovated, {} torn down)", renovations, demolitions);
            ui.text({x, y}, title);
            y += line();
            ui.text({x, y}, "Cost      " + describeGoods(construction.orderCost(model.order)));
            y += line();
            ui.text({x, y}, "Reserved  " + describeGoods(construction.stockpiles().reservedFor(model.order)), UiContext::kDim);
            y += line();
            ui.text({x, y}, "On site   " + describeGoods(order->onSite), UiContext::kDim);
            y += line();
            ui.text({x, y}, shortfall.empty() ? "Supplies covered" : "Missing   " + describeGoods(shortfall),
                    shortfall.empty() ? UiContext::kGood : UiContext::kWarning);
            y += line();
            Row row{x, y, (r.w - kPad * 2.0f - kGap * 3.0f) / 4.0f};
            if (ui.button(row.next(), "Confirm", false, stage == ConstructionStage::Planned,
                          "Finish planning and reserve materials [Enter]"))
                out.push_back(command(HudAction::ConfirmOrder));
            if (ui.button(row.next(), "Deliver", false, stage == ConstructionStage::AwaitingMaterials,
                          "Haul reserved goods to the site (debug) [V]"))
                out.push_back(command(HudAction::DeliverOrder));
            if (ui.button(row.next(), "Build", false, true, "Build every supplied part now (debug) [C]"))
                out.push_back(command(HudAction::CompleteOrder));
            if (ui.button(row.next(), "Cancel", false, true, "Remove unfinished parts; goods go back [X]"))
                out.push_back(command(HudAction::CancelOrder));
        }

        void stockpilePanel(UiContext &ui, const HudModel &model, Stack &stack, std::vector<HudCommand> &out)
        {
            const Stockpiles &stockpiles = model.construction.stockpiles();
            const Stockpile *stockpile = stockpiles.stockpile(model.stockpile);
            if (!stockpile)
                return;
            const GoodAmounts reserved = stockpiles.reserved(model.stockpile);
            const float h = kPad * 2.0f + line() * (1.0f + static_cast<float>(kGoodCount)) + kButtonH;
            const Rect r = sideRect(ui, stack, h);
            ui.panel(r);
            if (closeButton(ui, r))
                out.push_back(command(HudAction::CloseSelection));
            const float x = r.x + kPad;
            float y = r.y + kPad;
            ui.text({x, y}, std::format("Stockpile #{} ({} x {} tiles)", model.stockpile.value, stockpile->max.x - stockpile->min.x + 1,
                                        stockpile->max.y - stockpile->min.y + 1));
            y += line();
            for (std::size_t g = 0; g < kGoodCount; ++g)
            {
                const auto good = static_cast<Good>(g);
                ui.fill({x, y + 2.0f, 14.0f, 14.0f}, goodColor(good));
                std::string text = std::format("{:<7}{:>6} kg", toString(good), stockpile->stored[good]);
                if (reserved[good] > 0)
                    text += std::format("   {} reserved", reserved[good]);
                ui.text({x + 22.0f, y}, text, stockpile->stored[good] > 0 ? UiContext::kText : UiContext::kDim);
                y += line();
            }
            Row row{x, y, 260.0f};
            if (ui.button(row.next(), "+500 kg each", false, true, "Developer stand-in for gathering"))
                out.push_back(command(HudAction::AddGoods));
            if (ui.button(row.next(), "Remove", false, true, "Developer: its goods are lost"))
                out.push_back(command(HudAction::RemoveStockpile));
        }

        // Jobs (left), the economy and the news (right), above the bottom bar.
        void peoplePanel(UiContext &ui, const HudModel &model, const HudState &state, std::vector<HudCommand> &out)
        {
            if (state.menu != HudMenu::People || !model.sim)
                return;
            const SettlementSimulation &sim = *model.sim;
            const Vec2 view = ui.viewport();
            const float rows = static_cast<float>(kJobCount) + 1.0f;
            const float h = kPad * 2.0f + rows * (kButtonH + 4.0f) + line() * 2.0f;
            const float w = std::min(view.x - kSidePanelW - kPad * 3.0f, 1240.0f);
            const Rect r{kPad, view.y - kHudBottomBar - h - 4.0f, std::max(w, 600.0f), h};
            ui.panel(r);
            const float x = r.x + kPad;
            float y = r.y + kPad;
            ui.text({x, y}, std::format("Jobs ({} settlers)", sim.population()));
            y += line();
            for (std::size_t j = 0; j < kJobCount; ++j)
            {
                const auto job = static_cast<Job>(j);
                ui.fill({x, y + 7.0f, 14.0f, 14.0f}, jobColor(job));
                const std::uint32_t count = sim.jobCount(job);
                if (job == Job::Laborer)
                {
                    ui.text({x + 22.0f, y + 6.0f}, std::format("{:<11}{:>3}  (everyone else)", toString(job), count));
                }
                else
                {
                    const std::uint32_t target = sim.jobTarget(job);
                    ui.text({x + 22.0f, y + 6.0f}, std::format("{:<11}{:>3} / {}", toString(job), count, target));
                    const float bx = x + 22.0f + UiContext::textWidth("Quarrier     99 / 99") + kGap;
                    if (ui.button({bx, y, kButtonH, kButtonH}, "-", false, target > 0, describe(job)))
                    {
                        HudCommand c = command(HudAction::SetJobTarget);
                        c.job = job;
                        c.value = target - 1;
                        out.push_back(c);
                    }
                    if (ui.button({bx + kButtonH + 4.0f, y, kButtonH, kButtonH}, "+", false, true, describe(job)))
                    {
                        HudCommand c = command(HudAction::SetJobTarget);
                        c.job = job;
                        c.value = target + 1;
                        out.push_back(c);
                    }
                }
                y += kButtonH + 4.0f;
            }
            // Speed.
            Row speeds{x, y + 4.0f, 64.0f};
            ui.text({x, speeds.y + 6.0f}, "Speed");
            speeds.x += UiContext::textWidth("Speed ") + kGap;
            for (const std::uint32_t speed : {0u, 1u, 2u, 4u, 8u})
            {
                const std::string label = speed == 0 ? "||" : std::format("x{}", speed);
                if (ui.button(speeds.next(), label, model.speed == speed, true, "Pause [Space], slower [-], faster [=]"))
                {
                    HudCommand c = command(HudAction::SetSpeed);
                    c.value = speed;
                    out.push_back(c);
                }
            }

            // Economy: yesterday's ledger and the stores.
            const float ex = r.x + 640.0f;
            if (ex + 300.0f > r.x + r.w)
                return;
            float ey = r.y + kPad;
            const DailyLedger &ledger = sim.yesterday();
            ui.text({ex, ey}, std::format("Yesterday (day {})", ledger.day));
            ey += line();
            ui.text({ex, ey}, "Gathered " + describeGoods(ledger.gathered), UiContext::kGood);
            ey += line();
            ui.text({ex, ey}, "Eaten    " + describeGoods(ledger.eaten));
            ey += line();
            ui.text({ex, ey}, "Building " + describeGoods(ledger.built));
            ey += line();
            const std::uint32_t days = sim.foodDays(model.construction);
            ui.text({ex, ey}, std::format("Food lasts {} day(s)   on the ground {}", days, describeGoods(sim.pilesTotal())),
                    days < 5 ? UiContext::kWarning : UiContext::kText);
            ey += line();
            ui.text({ex, ey}, std::format("Living standard {}   beds {}   arrived {}  left {}", sim.averageStandard(), sim.bedCount(),
                                          ledger.arrived, ledger.left));
            ey += line();
            // Phase 5A: the people.
            const PopulationCounts people = sim.counts();
            ui.text({ex, ey}, std::format("Year {}  {} adults, {} children, {} elders, {} couples   born {}  died {}",
                                          (sim.day() - 1) / kDaysPerYear + 1, people.adults, people.children, people.elders, people.couples,
                                          ledger.born, ledger.died));
            ey += line() * 1.5f;
            const auto &events = sim.events();
            for (std::size_t i = events.size() > 4 ? events.size() - 4 : 0; i < events.size(); ++i)
            {
                ui.text({ex, ey}, events[i], UiContext::kDim);
                ey += line();
            }
        }

        void fieldPanel(UiContext &ui, const HudModel &model, Stack &stack, std::vector<HudCommand> &out)
        {
            const Field *field = model.construction.field(model.field);
            if (!field || !model.sim)
                return;
            const Crop crop = model.sim->crop(model.field);
            const float h = kPad * 2.0f + line() * 3.0f + kButtonH;
            const Rect r = sideRect(ui, stack, h);
            ui.panel(r);
            if (closeButton(ui, r))
                out.push_back(command(HudAction::CloseSelection));
            const float x = r.x + kPad;
            float y = r.y + kPad;
            ui.text({x, y}, std::format("Field #{} ({} x {} tiles), fertility {}", model.field.value, field->max.x - field->min.x + 1,
                                        field->max.y - field->min.y + 1, field->fertility));
            y += line();
            std::string state = std::format("Crop {}", toString(crop.stage));
            if (crop.stage == CropStage::Growing)
                state += std::format(", {}% grown", crop.growth / 10);
            ui.fill({x, y + 2.0f, 14.0f, 14.0f}, cropColor(crop));
            ui.text({x + 22.0f, y}, state, crop.stage == CropStage::Ripe ? UiContext::kGood : UiContext::kText);
            y += line();
            ui.text({x, y}, std::format("Harvest about {} kg of food every {} days", model.sim->expectedYield(*field),
                                        model.sim->config().growDays),
                    UiContext::kDim);
            y += line();
            if (ui.button({x, y, 260.0f, kButtonH}, "Remove field", false, true, "The crop is lost"))
                out.push_back(command(HudAction::RemoveField));
        }

        void settlerPanel(UiContext &ui, const HudModel &model, Stack &stack, std::vector<HudCommand> &out)
        {
            const Settler *s = model.sim ? model.sim->settler(model.settler) : nullptr;
            if (!s)
                return;
            const SettlementSimulation &sim = *model.sim;
            const float h = kPad * 2.0f + line() * 11.0f;
            const Rect r = sideRect(ui, stack, h);
            ui.panel(r);
            if (closeButton(ui, r))
                out.push_back(command(HudAction::CloseSelection));
            const float x = r.x + kPad;
            float y = r.y + kPad;
            const LifeStage stage = sim.stage(*s);
            ui.fill({x, y + 2.0f, 14.0f, 14.0f}, jobColor(s->job));
            ui.text({x + 22.0f, y}, std::format("{}, {}", s->name, stage == LifeStage::Child ? std::string_view("child") : toString(s->job)));
            y += line();
            // Phase 5A: who they are.
            ui.text({x, y}, std::format("{}{}, {} years", stage == LifeStage::Elder ? "Elder, " : "", toString(s->sex), sim.age(*s)));
            y += line();
            const auto nameOf = [&](SettlerId id) { const Settler *o = sim.settler(id); return o ? o->name : std::string("(gone)"); };
            std::string family;
            if (s->partner.isValid())
                family = "Partner " + nameOf(s->partner);
            if (s->mother.isValid() || s->father.isValid())
                family += std::string(family.empty() ? "" : "   ") + "Parents " + nameOf(s->mother) + " & " + nameOf(s->father);
            const std::vector<SettlerId> kids = sim.children(s->id);
            if (!kids.empty())
                family += std::string(family.empty() ? "" : "   ") + std::format("{} child(ren)", kids.size());
            ui.text({x, y}, family.empty() ? std::string("No family here") : family, UiContext::kDim);
            y += line();
            std::string skills = "Skills";
            for (std::size_t k = 0; k < kSkillCount; ++k)
                skills += std::format(" {} {}", toString(static_cast<Skill>(k)).substr(0, 5), s->skill(static_cast<Skill>(k)));
            ui.text({x, y}, skills, UiContext::kDim);
            y += line();
            std::string doing = std::string(toString(s->task.kind));
            if (s->walking())
                doing += " (walking)";
            if (!s->carrying.empty())
                doing += ", carrying " + describeGoods(s->carrying);
            ui.text({x, y}, "Now " + doing);
            y += line();
            const int food = s->food * 100 / kNeedFull;
            const int rest = s->rest * 100 / kNeedFull;
            ui.text({x, y}, std::format("Fed {}%   rested {}%", food, rest), food < 30 || rest < 20 ? UiContext::kWarning : UiContext::kText);
            y += line();
            std::string bed = "Sleeps at the camp";
            if (s->bed.isValid())
                bed = std::format("{} bed (room comfort {})", s->housing == HousingKind::Private ? "Private" : "Shared", s->comfort);
            ui.text({x, y}, bed, s->bed.isValid() ? UiContext::kText : UiContext::kWarning);
            y += line();
            const LivingStandard &l = s->standard;
            ui.text({x, y}, std::format("Living standard {}", l.total), l.total < 30 ? UiContext::kWarning : UiContext::kGood);
            y += line();
            ui.text({x, y}, std::format("housing {}  food {}  rest {}  services +{}", l.housing, l.food, l.rest, l.services), UiContext::kDim);
            y += line();
            if (s->unhappyDays > 0)
            {
                ui.text({x, y}, std::format("Miserable for {} day(s): may leave", s->unhappyDays), UiContext::kWarning);
                y += line();
            }
            if (s->starvingDays > 0)
                ui.text({x, y}, std::format("Starving for {} day(s)", s->starvingDays), UiContext::kWarning);
        }

    } // namespace

    SettlementTotals computeTotals(const ConstructionState &construction)
    {
        SettlementTotals totals;
        totals.revision = construction.revision();
        totals.available = construction.stockpiles().totalAvailable();
        totals.reserved = construction.stockpiles().totalStored() - totals.available;
        const RoomIndex &rooms = construction.rooms();
        totals.rooms = static_cast<std::uint32_t>(rooms.roomCount());
        totals.buildings = static_cast<std::uint32_t>(rooms.buildingCount());
        for (const RoomId id : rooms.roomIds())
        {
            const RoomStatus status = evaluateRoom(construction, id);
            if (!status.functional)
                continue;
            ++totals.workingRooms;
            const HousingKind housing = roomFunctionInfo(status.function).housing;
            if (housing == HousingKind::Private)
                totals.privateBeds += status.sleepers;
            else if (housing == HousingKind::Communal)
                totals.communalBeds += status.sleepers;
        }
        return totals;
    }

    std::vector<HudCommand> buildSettlementHud(UiContext &ui, const HudModel &model, HudState &state)
    {
        std::vector<HudCommand> out;
        if (state.totals.revision != model.construction.revision())
            state.totals = computeTotals(model.construction);
        topBar(ui, model, state);
        if (model.campPending)
        {
            campBanner(ui, model, out);
            return out;
        }
        bottomBar(ui, model, state, out);
        buildMenu(ui, model, state, out);
        peoplePanel(ui, model, state, out);
        Stack stack{ui.viewport().y - kHudBottomBar};
        settlerPanel(ui, model, stack, out);
        fieldPanel(ui, model, stack, out);
        roomPanel(ui, model, stack, out);
        stockpilePanel(ui, model, stack, out);
        if (model.buildMode)
            orderPanel(ui, model, stack, out);
        return out;
    }

} // namespace olam
