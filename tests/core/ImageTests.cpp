#include "TestFramework.h"

#include "core/image/Image.h"

#include <array>
#include <cstdint>
#include <string>

using namespace olam;

namespace
{

    // A 2 x 2 RGBA PNG: red, half-transparent green / transparent blue, dark blue-grey.
    constexpr std::array<std::uint8_t, 81> kTinyPng = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xB6, 0x0D, 0x24, 0x00, 0x00, 0x00, 0x18, 0x49,
        0x44, 0x41, 0x54, 0x78, 0x9C, 0x63, 0xF8, 0xCF, 0xC0, 0xF0, 0x9F, 0xE1, 0x3F, 0x43, 0x03, 0x03, 0x88, 0xE6, 0x12,
        0x91, 0xFB, 0x0F, 0x00, 0x37, 0x80, 0x05, 0xB8, 0x4A, 0xB0, 0xC6, 0xE4, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4E,
        0x44, 0xAE, 0x42, 0x60, 0x82};

} // namespace

OLAM_TEST(image_decodes_rgba_png)
{
    std::string error;
    const auto image = decodePng(kTinyPng, error);
    OLAM_CHECK(image.has_value());
    if (!image)
        return;
    OLAM_CHECK(image->width == 2);
    OLAM_CHECK(image->height == 2);
    OLAM_CHECK(image->rgba.size() == std::size_t{16});
    const std::array<std::uint8_t, 16> expected = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 10, 20, 30, 255};
    for (std::size_t i = 0; i < expected.size(); ++i)
        OLAM_CHECK(image->rgba[i] == expected[i]);
}

OLAM_TEST(image_rejects_bad_data)
{
    std::string error;
    const std::array<std::uint8_t, 8> garbage = {1, 2, 3, 4, 5, 6, 7, 8};
    OLAM_CHECK(!decodePng(garbage, error).has_value());
    OLAM_CHECK(!error.empty());
    // A truncated PNG.
    error.clear();
    OLAM_CHECK(!decodePng(std::span(kTinyPng).first(40), error).has_value());
    OLAM_CHECK(!error.empty());
    error.clear();
    OLAM_CHECK(!loadPng("does/not/exist.png", error).has_value());
    OLAM_CHECK(!error.empty());
}
