// host_sky_colours.cpp: the colours of the sky's cloud layers. CSky::InitColors samples sky_rgb.tga on a 16 by 16 grid, one
// colour for each grid point of the four layers. The loader has converted the picture to the game's texel format by then:
// 16-bit words (red, green, blue, alpha from the top) in the host's order (platform/upixels.cpp). Read as the Mac's
// big-endian bytes they gave blue for red, alpha for green and red for blue, so a light blue sky came out yellow (Lost
// Kingdom), or magenta where the picture has no alpha (Theme Park Inc's Land of Invention): tpw-port #141. Here pictures
// in a TGA's byte order go through the real converter into the real InitColors (cut from src/engine/tb_sky.cpp) and each
// grid point must have its own pixel's colour. Run by ctest ("sky_colours"). Exits nonzero on a failure.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "platform/upixels.h"
#include "tb_resource_texture.h"
#include "tb_sky.h"
#include "tb_textureentry.h"

CTextureSettings::CTextureSettings() {}
CTextureSettings gei_TextureSettings;
void* CTextureEntry::GetData() { return mData; }   // the picture is never compressed here

namespace {

constexpr int32_t kWidth = 48, kHeight = 32;   // not square: a row taken for a column shows
int gFailures = 0;

struct Pixel { uint8_t red, green, blue, alpha; };

// The colour InitColors gives for a pixel in the 16-bit format: the top four bits of each channel, then 8; opaque.
uint32_t Colour16(Pixel p) {
    return (p.red & 0xf0u) << 24 | (p.green & 0xf0u) << 16 | (p.blue & 0xf0u) << 8 | 0x080808ffu;
}
uint32_t Colour32(Pixel p) {
    return static_cast<uint32_t>(p.red) << 24 | static_cast<uint32_t>(p.green) << 16 | static_cast<uint32_t>(p.blue) << 8 | p.alpha;
}

// Puts `picture` through the converter as a TGA of `bytes` bytes a pixel into the game's texture format `format` and checks
// the sky's colours.
void Check(const char* what, const std::vector<Pixel>& picture, int32_t bytes, int32_t format) {
    std::vector<uint8_t> file;
    for (const Pixel& p : picture) {
        file.insert(file.end(), {p.blue, p.green, p.red});
        if (bytes == 4) file.push_back(p.alpha);
    }
    std::vector<uint32_t> texels(picture.size());
    SamsUtilities::UPixels source(bytes == 4 ? SamsUtilities::kPixels32BGRA : SamsUtilities::kPixels24BGR, file.data(), kWidth,
                                  kHeight, -1, nullptr);
    SamsUtilities::UPixels converted(format == 4 ? SamsUtilities::kPixels16RGBA : SamsUtilities::kPixels32RGBA, texels.data(),
                                     kWidth, kHeight, -1, nullptr);
    source.SetAlphaDefault(255);
    converted.Convert(source, true);

    // Zeroed memory for both objects: their constructors need the rest of the engine, and InitColors does not.
    auto* entry = static_cast<CTextureEntry*>(std::calloc(1, sizeof(CTextureEntry)));
    auto* sky = static_cast<CSky*>(std::calloc(1, sizeof(CSky)));
    if (entry == nullptr || sky == nullptr) std::abort();
    entry->mWidth = entry->mPitch = kWidth;
    entry->mHeight = kHeight;
    entry->mData = texels.data();
    sky->mColorTexture = entry;
    gei_TextureSettings.mFormat = format;
    sky->InitColors();

    int wrong = 0;
    for (int32_t layer = 0; layer < 4; ++layer) {
        for (int32_t row = 0; row < 16; ++row) {
            for (int32_t column = 0; column < 16; ++column) {
                Pixel p = picture[static_cast<size_t>((1 + row * 2) * kWidth + 1 + column * 3)];
                if (bytes == 3) p.alpha = 255;
                const uint32_t want = format == 4 ? Colour16(p) : Colour32(p);
                const uint32_t got = sky->mColors[layer][column * 16 + row];
                if (got != want && wrong++ == 0) {
                    std::printf("  layer %d row %d column %d: 0x%08x, not 0x%08x\n", static_cast<int>(layer), static_cast<int>(row),
                                static_cast<int>(column), static_cast<unsigned>(got), static_cast<unsigned>(want));
                }
            }
        }
    }
    std::printf("%s: %s (%d of 1024 colours wrong)\n", wrong == 0 ? "ok" : "FAILED", what, wrong);
    if (wrong != 0) ++gFailures;
    std::free(sky);
    std::free(entry);
}

}  // namespace

int main() {
    const size_t count = static_cast<size_t>(kWidth) * kHeight;
    const std::vector<Pixel> blue(count, Pixel{46, 210, 247, 255});      // about Lost Kingdom's sky
    const std::vector<Pixel> clear(count, Pixel{178, 236, 255, 0});      // about Land of Invention's, whose alpha is 0
    std::vector<Pixel> varied(count);
    uint32_t seed = 1;
    for (Pixel& p : varied) {
        seed = seed * 1664525u + 1013904223u;
        p = {static_cast<uint8_t>(seed >> 24), static_cast<uint8_t>(seed >> 16), static_cast<uint8_t>(seed >> 8),
             static_cast<uint8_t>(seed >> 12)};
    }
    Check("a light blue sky, 24-bit picture", blue, 3, 4);
    Check("a light blue sky, 32-bit picture with no alpha", clear, 4, 4);
    Check("every grid point its own colour, 24-bit picture", varied, 3, 4);
    Check("every grid point its own colour, 32-bit picture", varied, 4, 4);
    Check("the 32-bit texture format", varied, 4, 5);
    if (gFailures != 0) {
        std::fprintf(stderr, "FAILED: %d checks\n", gFailures);
        return 1;
    }
    std::printf("sky colours: OK\n");
    return 0;
}
