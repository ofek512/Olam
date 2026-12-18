#include "core/image/Image.h"

#include "core/files/FileSystem.h"

#include <climits>
#include <cstring>

#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_FAILURE_USERMSG
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace olam
{

    std::optional<Image> decodePng(std::span<const std::uint8_t> bytes, std::string &error)
    {
        if (bytes.empty() || bytes.size() > static_cast<std::size_t>(INT_MAX))
        {
            error = "empty or oversized file";
            return std::nullopt;
        }
        int w = 0;
        int h = 0;
        int channels = 0;
        stbi_uc *pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 4);
        if (!pixels)
        {
            error = stbi_failure_reason() ? stbi_failure_reason() : "decoding failed";
            return std::nullopt;
        }
        Image image;
        image.width = w;
        image.height = h;
        image.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
        std::memcpy(image.rgba.data(), pixels, image.rgba.size());
        stbi_image_free(pixels);
        return image;
    }

    std::optional<Image> loadPng(const std::filesystem::path &path, std::string &error)
    {
        const auto bytes = files::readBinaryFile(path);
        if (!bytes)
        {
            error = "cannot read '" + path.string() + "'";
            return std::nullopt;
        }
        auto image = decodePng(*bytes, error);
        if (!image)
            error = "'" + path.string() + "': " + error;
        return image;
    }

} // namespace olam
