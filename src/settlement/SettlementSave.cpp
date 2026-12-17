#include "settlement/SettlementSave.h"

#include "core/serialization/ByteReader.h"
#include "core/serialization/ByteWriter.h"
#include "settlement/ConstructionState.h"
#include "settlement/ResourceState.h"
#include "settlement/SettlementMap.h"

#include <format>

namespace olam
{

    namespace
    {

        constexpr std::uint32_t kMagic = 0x54534C4F; // "OLST"
        // Version 1 (Phase 4B.7) had no settlers; it still loads.
        constexpr std::uint32_t kVersion = 2;
        // Larger embedded blobs mean a corrupt file.
        constexpr std::uint32_t kMaxBlobBytes = 256u << 20;

        void writeBlob(ByteWriter &writer, std::span<const std::uint8_t> blob)
        {
            writer.write(static_cast<std::uint32_t>(blob.size()));
            for (const std::uint8_t byte : blob)
                writer.write(byte);
        }

        bool readBlob(ByteReader &reader, std::vector<std::uint8_t> &blob)
        {
            std::uint32_t size = 0;
            if (!reader.read(size) || size > kMaxBlobBytes)
                return false;
            blob.resize(size);
            for (std::uint8_t &byte : blob)
            {
                if (!reader.read(byte))
                    return false;
            }
            return true;
        }

        bool readHeader(ByteReader &reader, SettlementSaveHeader &header, std::uint32_t &version)
        {
            std::uint32_t magic = 0;
            reader.read(magic);
            reader.read(version);
            reader.read(header.worldSeed);
            reader.read(header.site.x);
            reader.read(header.site.y);
            reader.read(header.width);
            reader.read(header.height);
            return !reader.failed() && magic == kMagic && version >= 1 && version <= kVersion;
        }

    } // namespace

    std::vector<std::uint8_t> serializeSettlement(const SettlementMap &map, const ResourceState &resources,
                                                  const ConstructionState &construction, const FoundingCamp &camp,
                                                  const SettlementSimulation &simulation)
    {
        ByteWriter writer;
        writer.write(kMagic);
        writer.write(kVersion);
        writer.write(map.worldSeed());
        writer.write(map.site().x);
        writer.write(map.site().y);
        writer.write(static_cast<std::int32_t>(map.width()));
        writer.write(static_cast<std::int32_t>(map.height()));
        writer.write(camp.established);
        writer.write(camp.center.x);
        writer.write(camp.center.y);
        writer.write(camp.stockpile);
        writer.write(camp.campfire);
        writer.write(camp.settlers);
        writeBlob(writer, resources.serialize(map));
        writeBlob(writer, construction.serialize(map));
        writeBlob(writer, simulation.serialize());
        return writer.takeBytes();
    }

    std::optional<std::string> deserializeSettlement(const SettlementMap &map, std::span<const std::uint8_t> bytes,
                                                     ResourceState &resources, ConstructionState &construction, FoundingCamp &camp,
                                                     SettlementSimulation &simulation, std::uint64_t seed)
    {
        ByteReader reader(bytes);
        SettlementSaveHeader header;
        std::uint32_t version = 0;
        if (!readHeader(reader, header, version))
            return "not a settlement save (or an unsupported version)";
        if (header.worldSeed != map.worldSeed() || !(header.site == map.site()) || header.width != map.width() ||
            header.height != map.height())
            return std::format("save belongs to settlement ({}, {}) of world {}", header.site.x, header.site.y, header.worldSeed);

        FoundingCamp loadedCamp;
        reader.read(loadedCamp.established);
        reader.read(loadedCamp.center.x);
        reader.read(loadedCamp.center.y);
        reader.read(loadedCamp.stockpile);
        reader.read(loadedCamp.campfire);
        reader.read(loadedCamp.settlers);
        std::vector<std::uint8_t> resourceBlob;
        std::vector<std::uint8_t> constructionBlob;
        std::vector<std::uint8_t> simulationBlob;
        if (reader.failed() || !readBlob(reader, resourceBlob) || !readBlob(reader, constructionBlob) ||
            (version >= 2 && !readBlob(reader, simulationBlob)))
            return "truncated settlement save";
        if (loadedCamp.established && !map.isValid(loadedCamp.center))
            return "camp off the map";

        // Both loads leave their state untouched on failure, and advance its revision on success (renderers and the
        // HUD watch revisions): check the resources on a copy first, so a bad blob changes nothing at all.
        if (auto error = ResourceState{}.deserialize(map, resourceBlob))
            return "resources: " + *error;
        SettlementSimulation loadedSimulation(seed, simulation.config());
        if (version >= 2)
        {
            if (auto error = loadedSimulation.deserialize(simulationBlob))
                return "settlers: " + *error;
        }
        else if (loadedCamp.established)
        {
            loadedSimulation.spawnSettlers(map, loadedCamp.center, loadedCamp.settlers);
        }
        if (auto error = construction.deserialize(map, constructionBlob))
            return "construction: " + *error;
        resources.deserialize(map, resourceBlob);
        camp = loadedCamp;
        simulation = std::move(loadedSimulation);
        return std::nullopt;
    }

    std::optional<SettlementSaveHeader> readSettlementHeader(std::span<const std::uint8_t> bytes)
    {
        ByteReader reader(bytes);
        SettlementSaveHeader header;
        std::uint32_t version = 0;
        if (!readHeader(reader, header, version))
            return std::nullopt;
        return header;
    }

    std::filesystem::path settlementSavePath(const std::filesystem::path &directory, std::uint64_t worldSeed, WorldCoord site)
    {
        return directory / std::format("{}_{}_{}.olamsettlement", worldSeed, site.x, site.y);
    }

} // namespace olam
