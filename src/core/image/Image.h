#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace olam
{

    // An 8-bit RGBA image, rows tightly packed from the top.
    struct Image
    {
        int width = 0;
        int height = 0;
        std::vector<std::uint8_t> rgba;

        bool empty() const { return width <= 0 || height <= 0; }
    };

    // Decodes a PNG (any bit depth / colour type) to RGBA with stb_image. Art files are external input: on failure
    // returns nullopt and sets `error`. Only for our own asset files, never for untrusted data.
    std::optional<Image> decodePng(std::span<const std::uint8_t> bytes, std::string &error);
    std::optional<Image> loadPng(const std::filesystem::path &path, std::string &error);

} // namespace olam
