// host_splash_sizes.cpp: the start-up and loading pictures at every size the game can run at (the port's fix smallres). CSplash
// is the real one of src/engine/tb_splash.cpp, and the sizes are those of include/UI_Base.h: the options panel's stops, the
// launcher's presets at every shape, a screen's own size and any height kept from --resolution. The file loader is a stand-in
// that has the folders a game disc has (640, 800 and 1024) with made-up pictures; OpenGL, the clock and the log are stand-ins
// too, and an assertion is noted instead of ending the program. At every size a picture must load, the text laid over it must be
// where the original has it, it must fill the 4:3 box, and nothing may assert; the original's own sizes must keep their folders;
// and with a folder or all of them missing the game must go on and say so in its log. No window and no game file. Run by ctest
// ("splash_sizes"); made only with the port's fixes, the original has only its three sizes. Exits nonzero on a failure.
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "platform/interfacelib.h"
#include "platform/msl.h"
#include "platform/opengl.h"
#include "platform/samsutils.h"
#include "tb_drawprimitive.h"
#include "tb_loaders.h"
#include "tb_resource_display.h"
#include "tb_resource_system.h"
#include "tb_splash.h"
#include "UI_Base.h"
#include "Wavelet.h"

namespace {

int gFailures = 0;
int gChecks = 0;
std::set<int32_t> gFolders;             // the folders of data:init: that exist
std::vector<std::string> gLoaded;       // the pictures that loaded, by name
std::vector<std::string> gLog;
int gAssertions = 0;
int gLivePictures = 0;
uint64_t gMicroseconds = 0;
float gZoomX = 0.0f, gZoomY = 0.0f;
int32_t gDrawnWidth = 0, gDrawnHeight = 0, gDraws = 0;

constexpr int32_t kTextRows = 8;        // the height of a text picture (legal.tga, welcome_english.tga)
constexpr unsigned char kTextByte = 0xab;

void Check(bool ok, const std::string& what) {
    ++gChecks;
    if (ok) return;
    ++gFailures;
    std::printf("FAIL %s\n", what.c_str());
}

void FreePicture(void*& block) {
    if (block != nullptr) --gLivePictures;
    std::free(block);
    block = nullptr;
}

}  // namespace

// ---- stand-ins for what tb_splash.cpp calls ----

CSystem::CSystem() {}
CDisplay::CDisplay() {}
CSystem gei_System;
CDisplay gei_Display;
CDrawPrimitive* gei_DrawPrimitive = nullptr;
TbFreeFn gFree = FreePicture;
int16_t gUIUnitWidth = 0x800;
bool gPortPackPictures = false;

void SystemTask() {}
uint64_t SamsUtilities::UTimer::GetAbsolute() { return gMicroseconds += 500000; }
int32_t RenderSystem_FlipScreen() { return 1; }
void RenderSystem_ClearViewport() {}
void msl_assertion_failed(const char*, const char*, int32_t) { ++gAssertions; }
void SamsUtilities::UDebug(const char* format, ...) {
    char line[600];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    gLog.push_back(line);
}

void* TGALoadAndConvert(char* name, int32_t* width, int32_t* height, int32_t, lARGBType*, int32_t bytesPerPixel) {
    int32_t folder = 0;
    char file[64] = "";
    if (std::sscanf(name, "data:init:%d:%63s", &folder, file) != 2 || gFolders.count(folder) == 0) return nullptr;
    const std::string picture = file;
    const bool text = picture == "legal.tga" || picture == "welcome_english.tga";
    if (!text && picture != "welcome.tga" && picture != "splash_english.tga") return nullptr;
    *width = folder;
    *height = text ? kTextRows : folder * 3 / 4;
    const size_t bytes = static_cast<size_t>(*width) * static_cast<size_t>(*height) * static_cast<size_t>(bytesPerPixel);
    void* pixels = std::calloc(bytes, 1);
    if (pixels == nullptr) return nullptr;
    if (text) std::memset(pixels, kTextByte, bytes);
    ++gLivePictures;
    gLoaded.push_back(name);
    return pixels;
}

extern "C" {
void glPushAttrib(GLbitfield) {}
void glPopAttrib() {}
void glDisable(GLenum) {}
void glPixelStorei(GLenum, GLint) {}
void glRasterPos3f(GLfloat, GLfloat, GLfloat) {}
void glPixelZoom(GLfloat x, GLfloat y) {
    gZoomX = x;
    gZoomY = y;
}
void glDrawPixels(GLsizei width, GLsizei height, GLenum, GLenum, const void*) {
    gDrawnWidth = width;
    gDrawnHeight = height;
    ++gDraws;
}
GLenum glGetError() { return 0; }
void glClearColor(GLfloat, GLfloat, GLfloat, GLfloat) {}
void glClear(GLbitfield) {}
}

namespace {

// Runs one splash at a size, the program's first or a later one, with its frames and its end.
struct Shown {
    int32_t mResult = 0;
    int mAssertions = 0;
    int32_t mWidth = 0, mHeight = 0;   // the picture kept, 0 x 0 for none
    int32_t mTextTop = -1;             // the text's first row counted from the top of the screen, -1 for none
    int32_t mDraws = 0;
    float mBoxWidth = 0.0f, mBoxHeight = 0.0f;   // what it covers on the screen
};
Shown Show(int32_t width, int32_t height, bool first) {
    gei_Display.mWidth = width;
    gei_Display.mHeight = height;
    gUIUnitWidth = UI_UnitWidthFor(width, height);
    gLoaded.clear();
    gLog.clear();
    gAssertions = 0;
    gSplashFirst = first ? 1 : 0;
    char language[] = "english", path[] = "data:init:";
    Shown shown;
    {
        CSplash splash;
        shown.mResult = splash.Init(language, path, 0);
        const CDrawToBackBuffer* back = splash.mBackBuffer;
        if (back != nullptr && back->mps_Data != nullptr) {
            shown.mWidth = back->mWidth;
            shown.mHeight = back->mHeight;
            const unsigned char* pixels = static_cast<const unsigned char*>(back->mps_Data);
            for (int32_t row = 0; row < back->mHeight; ++row)   // (rows from the bottom up)
                if (pixels[static_cast<size_t>(row) * static_cast<size_t>(back->mWidth) * 4] == kTextByte)
                    shown.mTextTop = back->mHeight - 1 - row;
        }
        gSplashFirst = 1;   // (no progress bar, which draws through the renderer)
        gDraws = 0;
        gZoomX = gZoomY = 0.0f;
        splash.InterpolateSplash();
        shown.mDraws = gDraws;
        shown.mBoxWidth = gZoomX * static_cast<float>(gDrawnWidth);
        shown.mBoxHeight = gZoomY * static_cast<float>(gDrawnHeight);
        splash.Close();
    }
    shown.mAssertions = gAssertions;
    return shown;
}

std::string Named(int32_t width, int32_t height, bool first) {
    return std::to_string(width) + " x " + std::to_string(height) + (first ? ", the first splash" : ", a later splash");
}

std::set<std::pair<int32_t, int32_t>> gSeen;
std::vector<std::string> gBroken;

void CheckSize(int32_t width, int32_t height) {
    if (!gSeen.insert({width, height}).second) return;
    const int failures = gFailures;
    for (const bool first : {true, false}) {
        const std::string name = Named(width, height, first);
        const Shown shown = Show(width, height, first);
        Check(shown.mAssertions == 0, name + ": an assertion, the game stops");
        Check(shown.mResult == 1, name + ": Init's answer");
        Check(shown.mWidth > 0, name + ": no picture");
        Check(gLoaded.size() == (first ? 3u : 2u), name + ": " + std::to_string(gLoaded.size()) + " pictures loaded");
        Check(gLog.empty(), name + ": a line in the log");
        if (shown.mWidth == 0) continue;
        // The original's places for the text's bottom row's line: 408 and 224 of 480, and the same parts of 600 and 768.
        const float place = static_cast<float>(shown.mTextTop) / static_cast<float>(shown.mHeight);
        const float wanted = first ? 408.0f / 480.0f : 224.0f / 480.0f;
        Check(std::fabs(place - wanted) < 0.005f, name + ": the text is at " + std::to_string(place));
        // The picture fills the 4:3 box (the whole screen when it is no wider than 4:3).
        const bool wide = width * 3 > height * 4;
        const float box = static_cast<float>(wide && gUIUnitWidth > 0x800 ? UI_PillarboxWidth(height) : width);
        Check(shown.mDraws == 1 && std::fabs(shown.mBoxWidth - box) < 1.0f && std::fabs(shown.mBoxHeight - static_cast<float>(height)) < 1.0f,
              name + ": the picture covers " + std::to_string(shown.mBoxWidth) + " x " + std::to_string(shown.mBoxHeight));
        // Between two of the original's sizes the picture is scaled down, never up.
        if (box > 640.0f && box <= 1024.0f)
            Check(static_cast<float>(shown.mWidth) >= box, name + ": a picture " + std::to_string(shown.mWidth) + " wide is scaled up");
    }
    if (gFailures != failures) gBroken.push_back(std::to_string(width) + "x" + std::to_string(height));
}

void CheckFolder(int32_t width, int32_t height, int32_t folder) {
    Show(width, height, false);
    const std::string wanted = "data:init:" + std::to_string(folder) + ":welcome.tga";
    Check(!gLoaded.empty() && gLoaded[0] == wanted, Named(width, height, false) + ": not " + wanted);
}

}  // namespace

int main() {
    gFolders = {640, 800, 1024};

    // The original's own sizes keep their folders, and a larger or smaller screen the 640 one.
    CheckFolder(640, 480, 640);
    CheckFolder(800, 600, 800);
    CheckFolder(1024, 768, 1024);
    CheckFolder(512, 384, 640);
    CheckFolder(1280, 1024, 640);
    CheckFolder(1600, 1200, 640);
    CheckFolder(1360, 768, 1024);
    CheckFolder(1280, 720, 1024);

    // Every stop of the options panel and of the launcher's Settings, with the screens people have.
    const int32_t screens[][2] = {{1280, 720}, {1152, 648}, {1024, 600}, {1080, 720}, {960, 720}, {1152, 720}, {1152, 768}, {1280, 768},
                                  {1360, 768}, {1366, 768}, {1280, 800}, {1280, 960}, {1280, 1024}, {1440, 900}, {1600, 900}, {1680, 1050},
                                  {1920, 1080}, {1920, 1200}, {1470, 956}, {2056, 1329}, {2560, 1440}, {2560, 1600}, {2736, 1824},
                                  {3440, 1440}, {3840, 2160}, {5120, 2880}, {1080, 1920}, {720, 1280}, {800, 1280}};
    for (const auto& screen : screens) {
        CheckSize(screen[0], screen[1]);
        for (int32_t shape = 0; shape < kUISizeShapeCount; ++shape) {
            UISizeStop stops[kUISizeStopLimit];
            for (const bool filled : {false, true}) {   // (Fill Around Camera's full screen has the screen's shape)
                const int32_t count = UI_SizeStops(shape, screen[0], screen[1], screen[0], screen[1], stops, filled ? screen[0] : 0,
                                                   filled ? screen[1] : 0);
                for (int32_t i = 0; i < count; ++i) CheckSize(stops[i].mWidth, stops[i].mHeight);
            }
        }
        // The presets of the launcher's --resolution, at this screen's shape.
        for (int32_t preset = 1; preset <= kUISizePresetCount; ++preset) {
            int32_t width = 0, height = 0;
            UI_PresetSize(preset, UI_SizeAspect(screen[0], screen[1]), width, height);
            CheckSize(width, height);
        }
    }
    for (int32_t shape = 0; shape < kUISizeShapeCount; ++shape)
        for (int32_t preset = 1; preset <= kUISizePresetCount; ++preset) {
            int32_t width = 0, height = 0;
            UI_PresetSize(preset, UI_ShapeAspect(shape), width, height);
            CheckSize(width, height);
        }

    // Any height a saved size can have, at the shapes from 5:4 to 21:9.
    const float shapes[] = {1.25f, 4.0f / 3.0f, 1.5f, 1.6f, 16.0f / 9.0f, 64.0f / 27.0f};
    for (const float shape : shapes)
        for (int32_t height = 384; height <= 1100; ++height) CheckSize(UI_WideScreenWidth(height, shape), height);

    // A game folder without the pictures' folder for the size: the 640 pictures, their text where it belongs, and a line in the log.
    gFolders = {640};
    for (const bool first : {true, false}) {
        const Shown shown = Show(1280, 720, first);
        const std::string name = Named(1280, 720, first) + " with only the 640 folder";
        Check(shown.mAssertions == 0 && shown.mResult == 1, name + ": the game stops");
        Check(shown.mWidth == 640 && shown.mHeight == 480, name + ": not the 640 picture");
        Check(shown.mTextTop == (first ? 408 : 224), name + ": the text is on row " + std::to_string(shown.mTextTop));
        Check(gLog.size() == 1 && gLog[0].find("data:init:1024:welcome.tga") != std::string::npos, name + ": the log");
    }
    // No picture at all: the game goes on without one.
    gFolders.clear();
    for (const auto& size : {std::pair<int32_t, int32_t>{1280, 720}, {640, 480}})
        for (const bool first : {true, false}) {
            const Shown shown = Show(size.first, size.second, first);
            const std::string name = Named(size.first, size.second, first) + " with no pictures";
            Check(shown.mAssertions == 0 && shown.mResult == 1, name + ": the game stops");
            Check(shown.mWidth == 0 && shown.mDraws == 0, name + ": something was drawn");
            Check(!gLog.empty() && gLog.back().find("no picture is shown") != std::string::npos, name + ": the log");
        }
    Check(gLivePictures == 0, std::to_string(gLivePictures) + " pictures were not freed");

    if (!gBroken.empty()) {
        std::printf("%d of %d sizes are broken:", static_cast<int>(gBroken.size()), static_cast<int>(gSeen.size()));
        for (const std::string& size : gBroken) std::printf(" %s", size.c_str());
        std::printf("\n");
    }
    std::printf("splash_sizes: %d sizes, %d checks, %d failures\n", static_cast<int>(gSeen.size()), gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
