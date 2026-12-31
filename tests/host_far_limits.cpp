// host_far_limits.cpp: how much one view of the park may hold (the port's fix farlimits). CRenderList::AddEntry keeps every
// mesh node in view in a list and transforms its vertices into the render memory's scratch space, and RenderByTexture puts
// every face set of one texture page and blending mode into one primitive. The original has room for 4096 nodes and 65536
// vertices, which its camera never needs: a node that finds no scratch space is left out without a word, and one too many
// nodes give up the whole view. The launcher's Zoom out further and Free camera show the whole park at once, where about a
// thousand scenery objects need more, so objects vanished, others as the camera moved. With the port's fixes
// (include/tb_rendermemory.h, include/tb_resource_display.h, src/engine/RenderList.cpp):
//   - a view the original holds: every node kept, one primitive for the page (both builds);
//   - 3000 nodes of 60 vertices, 180000 in all: every node kept (the original keeps the first 1092 and leaves out the rest);
//   - 6000 nodes of 4 vertices: every node kept (the original refuses the 4097th);
//   - 1500 face sets of 100 vertices on one page: every face set drawn once and no primitive with more vertices
//     than a face's 16-bit numbers reach;
//   - 6000 nodes of 12 face sets, 72000 in all: the face sets past the work array are left out, nothing is written past it;
//   - four times the primitives, vertices and indices of a park of 292 rides, shops and features seen whole: all find room in
//     the render memory's pools (the original's hold about a fifth of that park once).
// The program runs the real CRenderList::AddEntry and RenderByTexture and the real CRenderMemory; the primitives, the math
// unit and the texture pages are stand-ins. Made in both builds: without the port's fixes it checks that the original's limits
// are the ones above. Exits nonzero on a failure.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

#include "MapWho.h"
#include "Wavelet.h"
#include "m3d2.h"
#include "platform/arena.h"
#include "platform/msl.h"
#include "tb_drawprimitive.h"
#include "tb_error.h"
#include "tb_matrix.h"
#include "tb_rendermemory.h"
#include "tb_resource_display.h"
#include "tb_resource_texture.h"
#include "tb_textureentry.h"

namespace {

int gFailures = 0;
int gChecks = 0;

void Check(bool ok, const char* what, long value = -1) {
    ++gChecks;
    if (ok) return;
    ++gFailures;
    std::printf("FAIL %s (%ld)\n", what, value);
}

long gErrors = 0;       // errors pushed
long gAsserts = 0;
int32_t gTransformed = 0;   // vertices given to the math unit

// The primitives RenderByTexture made this view, and what went into them.
struct Drawn {
    SPrimitive primitive;
    int32_t sets = 0;
    int32_t executed = 0;
};
std::deque<Drawn> gDrawn;
struct Placed {
    const tag_sNode* node;
    int32_t faceSet;
};
std::vector<Placed> gPlaced;
Drawn* gCurrent = nullptr;

void* TestMalloc(uint32_t size) { return std::malloc(size); }
void TestFree(void*& block) {
    std::free(block);
    block = nullptr;
}

}  // namespace

// ---- Stand-ins of what the two files call ------------------------------------------------
TbMallocFn gMalloc = TestMalloc;
TbFreeFn gFree = TestFree;
CErrorHandler gei_ErrorHandler;
void CErrorHandler::Push(int32_t, int32_t) { ++gErrors; }
void msl_assertion_failed(const char*, const char*, int32_t) { ++gAsserts; }

uint32_t gRenderEntryFlags = 0;
namespace {
alignas(16) unsigned char gMapStore[sizeof(CMapWho)];
}
CMapWho* gei_MapWho = reinterpret_cast<CMapWho*>(gMapStore);
CRenderMemory* gei_RenderMemory = nullptr;
CDisplay gei_Display;
CDisplay::CDisplay() {}
CTextureSettings gei_TextureSettings;
CTextureSettings::CTextureSettings() {}

CDrawPrimitive::CDrawPrimitive() {}
CDrawPrimitive::~CDrawPrimitive() {}
int32_t CDrawPrimitive::ExecuteCurrentPrimitive(float) {
    if (gCurrent == nullptr) {
        Check(false, "a primitive is executed that was not started");
        return 1;
    }
    ++gCurrent->executed;
    gCurrent = nullptr;
    return 1;
}
namespace {
class TestDraw : public CDrawPrimitive {
public:
    int32_t Init() override { return 1; }
    int32_t SetBlendingMode(int32_t) override { return 1; }
    int32_t SetTexture(int32_t, void*) override { return 1; }
    int32_t Execute(SPrimitive*) override { return 1; }
    int32_t ExecuteShadow(SPrimitive*) override { return 1; }
    int32_t SetFogParameters(float, float, uint32_t) override { return 1; }
    int32_t BeginDraw() override { return 1; }
    int32_t EndDraw() override { return 1; }
    int32_t DrawTestPoly() override { return 1; }
    int32_t DrawFilledBox(float, float, float, float, int32_t, CTextureBase*) override { return 1; }
};
TestDraw gDraw;
}  // namespace
CDrawPrimitive* gei_DrawPrimitive = &gDraw;

int32_t SRenderListEntry::GetFaceSetBlendMode(sFaceSet*, CTextureEntry*) { return 0x1256; }
SPrimitive* SRenderListEntry::SetupPrimitive(int32_t, int32_t* extra) {
    Check(gCurrent == nullptr, "a primitive is started while another is open");
    gDrawn.emplace_back();
    gCurrent = &gDrawn.back();
    std::memset(static_cast<void*>(&gCurrent->primitive), 0, sizeof(SPrimitive));
    *extra = 0x20;
    return &gCurrent->primitive;
}
// The real one adds the face set's vertices to the primitive and names them with 16 bits.
int32_t SRenderListEntry::CalcRenderEntry(SPrimitive* primitive, int32_t faceSet, int32_t) {
    const sFaceSet& set = mNode->mFaceSets[faceSet];
    primitive->mVertexCount += set.mF0A - set.mF08 + 1;
    primitive->mIndexCount += 3;
    if (gCurrent != nullptr) ++gCurrent->sets;
    gPlaced.push_back({mNode, faceSet});
    return 1;
}

CTransformBase::~CTransformBase() {}
namespace {
class TestMath : public CTransformBase {
public:
    ~TestMath() override {}
    // Writes the node's vertices, so that a list that hands out too much memory is found.
    void Transform(sMatrix*, void* out, sVertexPosnSet*, int32_t stride, int32_t, int32_t count) override {
        std::memset(out, 0x5a, static_cast<size_t>(stride) * static_cast<size_t>(count));
        gTransformed += count;
    }
    void Transform(sMatrix*, void*, void*, int32_t, int32_t, int32_t, int32_t) override {}
    float Project(void*, int32_t, int32_t, int32_t) override { return 0.0f; }
    void Light(SFVF_TLCTEX*, tag_sNode*, sFaceSet*, int32_t) override {}
    void TransformUV(STMCoordinateSet*, sUVSet*, int32_t, int32_t, int32_t) override {}
    void MultMatrix(const float*, const float*, float*) override {}
};
TestMath gMath;
}  // namespace
CTransformBase* gei_MathUnit = &gMath;

// ---- The views ---------------------------------------------------------------------------
namespace {

// A node with `vertices` positions and `sets` face sets of `each` vertices, without a texture (all on one page).
tag_sNode* MakeNode(uint16_t vertices, uint16_t sets, uint16_t each) {
    auto* node = static_cast<tag_sNode*>(tpw::ArenaAllocZeroed(sizeof(tag_sNode)));
    auto* list = static_cast<sFaceSet*>(tpw::ArenaAllocZeroed(sets * sizeof(sFaceSet)));
    node->mVertexCount = vertices;
    node->mFaceSetCount = sets;
    node->mFaceSets = list;
    for (int32_t i = 0; i < sets; ++i) {
        list[i].mF08 = static_cast<uint16_t>(i * each);
        list[i].mF0A = static_cast<uint16_t>(i * each + each - 1);
    }
    return node;
}

struct View {
    int32_t kept = 0;       // nodes the list holds
    int32_t refused = 0;    // AddEntry calls that gave up
    int32_t rendered = 0;
};

View ShowView(CRenderList& list, CRenderMemory& memory, tag_sNode* node, int32_t nodes) {
    gErrors = 0;
    gTransformed = 0;
    gDrawn.clear();
    gPlaced.clear();
    gCurrent = nullptr;
    list.Reset();
    memory.Reset(3);
    CMatrix view;
    View result;
    for (int32_t i = 0; i < nodes; ++i) {
        if (list.AddEntry(view, view, nullptr, node, 0) == 0) ++result.refused;
    }
    result.kept = list.mCount;
    result.rendered = list.RenderByTexture();
    return result;
}

int32_t LargestPrimitive() {
    int32_t largest = 0;
    for (const Drawn& drawn : gDrawn) {
        if (drawn.primitive.mVertexCount > largest) largest = drawn.primitive.mVertexCount;
        Check(drawn.executed == 1, "every primitive is executed once", drawn.executed);
    }
    return largest;
}

// What a primitive of the measured park brings: 4638 of them took 4.10 MB of vertices and 325698 bytes of indices (Lost
// Kingdom, 292 rides, shops and features, Zoom out further 800, Cloud shadows on).
constexpr int32_t kParkPrimitives = 4638;
constexpr int32_t kPrimitiveVertexBytes = 28 * 0x20;
constexpr int32_t kPrimitiveIndices = 36;

// Fills the static pool with `primitives` of them as the draw primitive does, one record each, and answers how many found
// room by the rule of SRenderListEntry::CalcRenderEntry (nothing past the pool's two ends).
int32_t FillPool(CRenderMemory& memory, int32_t primitives) {
    memory.Reset(3);
    int32_t fitted = 0;
    for (int32_t i = 0; i < primitives; ++i) {
        SRenderLoadInfo* record = memory.LoadInfo(CRenderMemory::kStatic);
        uint8_t* vertexEnd = record->mData + kPrimitiveVertexBytes;
        uint16_t* indexEnd = reinterpret_cast<uint16_t*>(record->mIndexData) + kPrimitiveIndices;
        if (vertexEnd > memory.GetVertexEndPosition() || indexEnd > memory.GetIndexEndPosition()) continue;
        std::memset(record->mData, 0x5a, kPrimitiveVertexBytes);
        std::memset(record->mIndexData, 0x5a, kPrimitiveIndices * sizeof(uint16_t));
        memory.SaveInfo(reinterpret_cast<char*>(vertexEnd), indexEnd);
        ++fitted;
    }
    memory.Reset(3);
    return fitted;
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // a crash (writing past the work array) keeps the failures already printed
    auto list = std::make_unique<CRenderList>();
    CRenderMemory memory;
    Check(memory.Init() == 1, "the render memory is made");
    gei_RenderMemory = &memory;

    // A view the original holds.
    tag_sNode* small = MakeNode(60, 3, 20);
    View view = ShowView(*list, memory, small, 500);
    Check(view.kept == 500 && view.refused == 0 && view.rendered == 1, "500 nodes: all kept", view.kept);
    Check(gPlaced.size() == 1500, "500 nodes: every face set drawn", static_cast<long>(gPlaced.size()));
    Check(gDrawn.size() == 1, "500 nodes: one primitive", static_cast<long>(gDrawn.size()));
    Check(gTransformed == 30000, "500 nodes: every vertex transformed", gTransformed);

    // More vertices than the original's scratch space.
    view = ShowView(*list, memory, small, 3000);
    Check(view.refused == 0, "3000 nodes of 60 vertices: none refused", view.refused);
#ifdef TPW_TEST_PORT_FIX
    Check(view.kept == 3000, "3000 nodes of 60 vertices: all kept", view.kept);
    Check(gPlaced.size() == 9000, "3000 nodes of 60 vertices: every face set drawn", static_cast<long>(gPlaced.size()));
#else
    Check(view.kept == 0x10000 / 60, "3000 nodes of 60 vertices: the original keeps the first 65536 vertices", view.kept);
#endif

    // More nodes than the original's list.
    view = ShowView(*list, memory, MakeNode(4, 1, 4), 6000);
#ifdef TPW_TEST_PORT_FIX
    Check(view.kept == 6000 && view.refused == 0 && gErrors == 0, "6000 nodes: all kept", view.kept);
#else
    Check(view.kept == 4096 && view.refused == 6000 - 4096, "6000 nodes: the original keeps 4096", view.kept);
#endif

    // Many face sets on one page.
    view = ShowView(*list, memory, MakeNode(4, 1, 100), 1500);
    Check(view.kept == 1500, "1500 face sets on one page: all kept", view.kept);
    Check(gPlaced.size() == 1500, "1500 face sets on one page: each drawn once", static_cast<long>(gPlaced.size()));
    int32_t total = 0;
    for (const Drawn& drawn : gDrawn) total += drawn.primitive.mVertexCount;
    Check(total == 150000, "1500 face sets on one page: every vertex", total);
#ifdef TPW_TEST_PORT_FIX
    Check(LargestPrimitive() <= 0xc000, "1500 face sets on one page: 16 bits name every vertex of a primitive", LargestPrimitive());
#else
    Check(LargestPrimitive() == 150000, "1500 face sets on one page: the original makes one primitive", LargestPrimitive());
#endif

#ifdef TPW_TEST_PORT_FIX
    // More face sets than the work array: the ones past it are left out.
    tag_sNode* many = MakeNode(4, 12, 4);
    view = ShowView(*list, memory, many, 6000);
    Check(view.kept == 6000 && view.rendered == 1, "72000 face sets: all nodes kept", view.kept);
    Check(static_cast<int32_t>(gPlaced.size()) == kMaxRenderFaces, "72000 face sets: the work array's are drawn",
          static_cast<long>(gPlaced.size()));
    Check(LargestPrimitive() <= 0xc000, "72000 face sets: 16 bits name every vertex", LargestPrimitive());
#endif

    // The pools the face sets are drawn from.
    const int32_t fitted = FillPool(memory, 4 * kParkPrimitives);
#ifdef TPW_TEST_PORT_FIX
    Check(fitted == 4 * kParkPrimitives, "four times the measured park: every primitive finds room in the pool", fitted);
#else
    Check(fitted == 0x10000 / (kPrimitiveIndices * 2), "four times the measured park: the original's 64 KB of indices", fitted);
#endif

    Check(gAsserts == 0, "no assertion", gAsserts);
    memory.Close();
    std::printf("host_far_limits: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures == 0 ? 0 : 1;
}
