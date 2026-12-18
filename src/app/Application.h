#pragma once

#include "core/input/Input.h"
#include "core/time/FrameTimer.h"
#include "core/time/SimulationClock.h"
#include "core/ui/UiContext.h"
#include "platform/sdl/SdlPlatform.h"
#include "render/camera/Camera2D.h"
#include "settlement/ConstructionState.h"
#include "settlement/FoundingCamp.h"
#include "settlement/LocalTypes.h"
#include "settlement/ResourceState.h"
#include "settlement/SettlementConfig.h"
#include "tools/settlement_viewer/ConstructionTool.h"
#include "tools/settlement_viewer/ConstructionViews.h"
#include "tools/settlement_viewer/LocalViews.h"
#include "tools/settlement_viewer/SettlementHud.h"
#include "tools/world_viewer/WorldViews.h"
#include "world/World.h"
#include "world/WorldConfig.h"
#include "worldgen/WorldGenerator.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace olam
{

    class Renderer;
    class SettlementDebugRenderer;
    class SettlementMap;
    class WorldDebugRenderer;

    struct ApplicationConfig
    {
        WindowConfig window;
        WorldConfig world;
        // Random seed when empty.
        std::optional<std::uint64_t> seed;
        // World file to load at startup instead of generating.
        std::optional<std::filesystem::path> loadPath;
        double simulationTicksPerSecond = 20.0;
        int maxSimulationTicksPerFrame = 5;
    };

    class Application
    {
    public:
        explicit Application(ApplicationConfig config = {});
        ~Application();
        Application(const Application &) = delete;
        Application &operator=(const Application &) = delete;

        bool initialize();
        void run();
        void shutdown();

    private:
        // World map, or the active settlement's local map.
        enum class Mode
        {
            World,
            Local,
        };

        void processInput();
        void processWorldInput();
        void processLocalInput();
        // Construction tools while build mode is on (B); `mapClick` is a left click not taken by the HUD.
        void processBuildInput(bool mapClick);
        void update(double deltaTime);
        void simulationTick();
        void render();

        Camera2D &activeCamera() { return m_mode == Mode::Local ? m_localCamera : m_camera; }
        void updateCamera(double deltaTime);
        bool generateWorld(std::uint64_t seed);
        bool loadWorldFile(const std::filesystem::path &path);
        // Loads (or reloads) the local-map art table (Phase 5V).
        void loadArt();
        void saveCurrentWorld();
        void onWorldChanged();
        void selectView(WorldView view);
        void selectLocalView(LocalView view);
        // Founds (or reopens) the settlement on the pinned, else hovered, world tile. A saved settlement of that site
        // is restored unless `fresh`.
        void foundSettlement(bool fresh);
        // Phase 4B.7: the founding camp around a local tile; false (with a status) if it cannot go there.
        bool placeCamp(LocalCoord center);
        // Saves the active settlement (and the world it belongs to), or reloads its save.
        void saveSettlement();
        bool loadSettlement();
        std::filesystem::path settlementPath() const;
        // Developer stand-in for hauling: gathered goods go to the stockpile nearest `tile` (if any); returns its id.
        StockpileId storeGathered(LocalCoord tile, const GoodAmounts &goods);
        // Resets the per-settlement viewer state after a settlement was founded or loaded.
        void enterSettlement();
        // Seed of the active settlement's simulation.
        std::uint64_t simulationSeed() const;
        // Speed steps 1, 2, 4, 8; 0 pauses.
        void setSpeed(std::uint32_t speed);
        // Developer test harvest on the pinned, else hovered, local tile: gather forage (all with `all`) or fell a tree.
        void testHarvest(bool all);
        // Roof of the room on the pinned, else hovered, local tile: cycles its mode, or its material with `material`.
        void cycleRoof(bool material);
        // Mouse position on the local map, in tiles.
        Vec2 localMouse() const;
        // The pinned local tile, else the hovered one if it is on the map.
        std::optional<LocalCoord> targetTile() const;
        // How the build tools place: blueprints, or instant developer building (Shift clears obstructions).
        PlacementOptions buildOptions() const;
        // Construction order of the wall, door or floor under the mouse.
        OrderId orderUnderMouse() const;
        // Developer lifecycle keys on the selected order: confirm, deliver, complete, cancel.
        void processOrderInput();
        // Confirm (and allocate), deliver, complete or cancel the selected order, from a key or the HUD.
        void orderAction(HudAction action);
        // Builds the roofs the stockpiles can pay for over rooms touching these structures; returns how many.
        int roofRoomsAround(const std::vector<Structure> &structures);
        // Carries out the HUD's commands.
        void applyHud(const std::vector<HudCommand> &commands);
        // Room and stockpile on the pinned tile.
        RoomId selectedRoom() const;
        StockpileId selectedStockpile() const;
        void toggleInstantBuild();
        void cycleRoomOverlay();
        void setStatus(std::string message);
        void drawOverlay();
        void drawLocalOverlay();

        ApplicationConfig m_config;
        SdlPlatform m_platform;
        std::unique_ptr<Renderer> m_renderer;
        Input m_input;
        FrameTimer m_frameTimer;
        SimulationClock m_simulationClock;
        Camera2D m_camera;

        WorldGenerator m_worldGenerator;
        std::unique_ptr<World> m_world;
        std::unique_ptr<WorldDebugRenderer> m_worldRenderer;
        WorldView m_view = WorldView::Terrain;
        ViewOptions m_viewOptions;
        std::optional<WorldCoord> m_pinnedTile;
        std::vector<std::string> m_statsLines;
        std::optional<std::filesystem::path> m_lastSavePath;

        Mode m_mode = Mode::World;
        SettlementConfig m_settlementConfig;
        std::unique_ptr<SettlementMap> m_settlement;
        std::unique_ptr<SettlementDebugRenderer> m_settlementRenderer;
        Camera2D m_localCamera;
        LocalView m_localView = LocalView::Terrain;
        bool m_localHillshade = true;
        std::optional<LocalCoord> m_localPinned;
        // Gathering state of the active settlement and what test harvests collected (kg).
        ResourceState m_resourceState;
        std::array<float, static_cast<std::size_t>(ForageKind::Count)> m_gatheredKg{};
        float m_woodKg = 0.0f;
        // Structures of the active settlement and the developer construction tools.
        ConstructionState m_construction;
        // The founding camp; until it is placed the player chooses its site.
        FoundingConfig m_foundingConfig;
        FoundingCamp m_camp;
        // The settlers' daily life (Phase 4C-4F), ticked `m_speed` times per simulation tick once the camp exists.
        SettlementSimulation m_sim;
        SettlerId m_selectedSettler;
        std::uint32_t m_speed = 1;
        ConstructionTool m_buildTool;
        bool m_buildMode = false;
        bool m_instantBuild = false;
        RoomOverlay m_roomOverlay = RoomOverlay::Roofs;
        // Game HUD of the local map, laid out during input handling and drawn at the end of the frame.
        UiContext m_ui;
        HudState m_hud;
        // Blueprint the order keys act on; new plans extend it while `m_extendOrder` (until confirmed).
        OrderId m_selectedOrder;
        bool m_extendOrder = false;
        std::vector<std::string> m_siteWarnings;
        std::string m_status;
        double m_statusSeconds = 0.0;

        bool m_running = false;
        bool m_showDebugOverlay = true;
        bool m_showStats = false;
    };

} // namespace olam
