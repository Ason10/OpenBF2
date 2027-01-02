
// Native renderer console bindings for fog, presentation and editor capture/LOD settings.
// [INFERRED] companion source placement. Availability follows the owning renderer or
// post-processing singleton; only the bindings declared below are published.

#ifdef BF2_IMAGE_RENDDX9
#include "../../RendDX9Abi/PluginAbi.h"
#if BF2_PLUGIN_ABI_NATIVE
#include "../Core/ConsoleObjectMacro.h"
#include "../Core/ConsoleObjects.h"
#include "../../RendDX9Abi/PluginEntry.h"
#include "../Core/IBase.h"
#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
#include "../Geom/Terrain.h"
#include "../IO/File/FileManager.h"
#endif
#include "../Core/Types.h"
#include "../Math/Vec3.h"
#include "RendDX9Base.h"
#include "PostProductionFrameWork.h"

namespace dice {
namespace hfe {
namespace dx9rend {

extern IBase* g_PostProductionFrameWorkOwner;     // BF2Render.cpp - ds:0x1023F7C0
extern void*  g_rendererBase;                     // RendDX9Init.cpp - dword_1023B970
extern IBase* g_Renderer;                         // BF2Render.cpp - dword_1023D098
extern void*  g_textureManager;                   // TextureManager.cpp

// TextureManager.cpp - the texture set of a level: "<base>_<set>.dds" is used where it exists.
const char* textureManagerGetFileSuffix();
void textureManagerSetFileSuffix(const char* suffix);
#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
void textureManagerRefreshFileSuffix();
// [CHOSEN, not recovered] The first texture that could not be saved since the last call, "" for none: 1.50 drops the
// answer of most saves.
std::string textureManagerTakeFailedSave();
#endif

// BF2Render.cpp - Renderer::makeTopWorldScreen (0x1002C5F0) and the two forced-lod
// setters (0x1002D480 / 0x1002D4A0) with the renderer dwords their GET arms read (+0x7DC / +0x7E0).
void rendererMakeTopWorldScreen(unsigned int resolution, renddx9abi::HostString name,
                                Vec3 position, float orthoExtent);
void rendererSetSkinnedMeshLod(int lod);
void rendererSetBundledMeshLod(int lod);
int  rendererGetSkinnedMeshLod();
int  rendererGetBundledMeshLod();
// BF2Render.cpp - drawHud's arms (0x1005CCC0) over the renderer byte +0x6B1.
bool rendererGetDrawHud();
void rendererSetDrawHud(bool on);
int rendererGetDrawFps();
void rendererSetDrawFps(int value);
#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
// PostProductionFrameWork.cpp
bool postProductionGetDrawFog();
void postProductionSetDrawFog(bool on);
#endif

namespace {

#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
// [CHOSEN, not recovered] The parts of the world the editor's Render menu shows and hides.
template <DrawPart part> bool getDrawPart()        { return rendererGetDrawPart(part); }
template <DrawPart part> void setDrawPart(bool on) { rendererSetDrawPart(part, on); }
#endif

// Stands in for the original's file-scope list (the static at 0x10241668).
const char kRendererConsoleTag[] = "dx9rend.renderer";


// Boolean presentation properties: zero arguments reads, one writes.
// Require an active renderer; changing vsync resets its device.

bool getVSync()                     { return rendererGetVSync(g_rendererBase); }
void setVSync(bool value)           { rendererSetVSync(g_rendererBase, value); }
bool getPresentAsync()              { return rendererGetPresentAsync(g_rendererBase); }
void setPresentAsync(bool value)    { rendererSetPresentAsync(g_rendererBase, value); }
bool getPresentSpinIfBusy()         { return rendererGetPresentSpinIfBusy(g_rendererBase); }
void setPresentSpinIfBusy(bool value) { rendererSetPresentSpinIfBusy(g_rendererBase, value); }

// fogColor - ctor 0x100586B0 (type "Vec3"). Read arm 0x100588D0 -> the stored,
// normalised colour times 255. Write arm 0x10058930 -> divided by 255 on the way in.
Vec3 getFogColor()
{
    Vec3 v;
    postProductionGetFogColor255(&v.x);
    return v;
}

void setFogColor(const Vec3& v)
{
    postProductionSetFogColor255(&v.x);
}

// waterFogColor - ctor 0x10058950 (type "Vec3"). Read arm 0x10058AF1 -> 0x1004F700, write arm
// 0x10058B3D -> 0x1004F690, which stores the one colour into both water-fog colour slots.
Vec3 getWaterFogColor()
{
    Vec3 v;
    postProductionGetWaterFogColor255(&v.x);
    return v;
}

void setWaterFogColor(const Vec3& v)
{
    postProductionSetWaterFogColor255(&v.x);
}

#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
// The original editor's renderer.water... commands, which a level's Water.con holds. They reach the terrain, and answer
// zeros without one, as in EditorRendDX9.dll. 1.50's RendDX9.dll names them too; how it uses them is not recovered.
using geom::terrain;

Vec4 getWaterFogRange()
{
    Vec4 v;
    postProductionGetWaterFogRange(&v.x);
    return v;
}

void setWaterFogRange(const Vec4& v) { postProductionSetWaterFogRange(&v.x); }

// [CHOSEN, not recovered] The deep range alone, so that both ranges can be put back after waterFogStartEndAndBase.
Vec4 getDeepWaterFogRange()
{
    Vec4 v;
    postProductionGetDeepWaterFogRange(&v.x);
    return v;
}

void setDeepWaterFogRange(const Vec4& v) { postProductionSetDeepWaterFogRange(&v.x); }

Vec3 getWaterColor()
{
    Vec3 v;
    const float* const record = terrain() ? terrain()->m_waterRecord : 0;
    v.x = record ? record[0] : 0.0f;
    v.y = record ? record[1] : 0.0f;
    v.z = record ? record[2] : 0.0f;
    return v;
}

void setWaterColor(const Vec3& v)
{
    if (!terrain())
        return;
    terrain()->m_waterRecord[0] = v.x;
    terrain()->m_waterRecord[1] = v.y;
    terrain()->m_waterRecord[2] = v.z;
}

Vec4 getWaterSpecularColor()
{
    Vec4 v = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (terrain())
        terrain()->getWaterSpecularColor(&v);
    return v;
}

void setWaterSpecularColor(const Vec4& v)
{
    if (terrain())
        terrain()->setWaterSpecularColor(v.x, v.y, v.z, v.w);
}

float getWaterSpecularPower() { return terrain() ? terrain()->getWaterSpecularPower() : 0.0f; }

void setWaterSpecularPower(float power)
{
    if (terrain())
        terrain()->setWaterSpecularPower(power);
}

float getWaterAnimSpeed() { return terrain() ? terrain()->getWaterAnimSpeed() : 0.0f; }

void setWaterAnimSpeed(float speed)
{
    if (terrain())
        terrain()->setWaterAnimSpeed(speed);
}

Vec2 getWaterScroll()
{
    Vec2 v = { 0.0f, 0.0f };
    if (terrain())
        terrain()->getWaterScroll(&v);
    return v;
}

void setWaterScroll(const Vec2& v)
{
    if (terrain())
        terrain()->setWaterScroll(v.x, v.y);
}

std::string getWaterNormalMap()
{
    return terrain() ? std::string(terrain()->getWaterNormalMap().c_str()) : std::string();
}

// setupWater reads the texture only when none is held, so the old one goes first. A name without a file is left alone:
// the water would be drawn without its texture.
void setWaterNormalMap(const std::string& name)
{
    if (!terrain() || name == getWaterNormalMap())
        return;
    const std::string path = "common/textures/" + name + (terrain()->m_water3D ? ".dds" : ".txt");
    if (!::dice::hfe::fileManager->fileExists(renddx9abi::HostString(path)))
        return;
    terrain()->releaseWater();
    terrain()->setWaterNormalMap(vc71::string(name.c_str()));
}
#endif

Vec3 getTVColor()
{
    Vec3 value;
    postProductionGetTVColor(&value.x);
    return value;
}

void setTVColor(const Vec3& value) { postProductionSetTVColor(&value.x); }


// Native capture adapter. The renderer's compatibility path captures at a fixed 2048 square.

void consoleMakeTopWorldScreen(U32 resolution, const std::string& name, const Vec3& position,
                               float orthoExtent)
{
    rendererMakeTopWorldScreen(resolution, renddx9abi::HostString(name), position, orthoExtent);
}

BF2_CONSOLE_OBJECT("renderer", 2, 0)

// in the shipped static-initialiser order, ahead of fogColor.
BF2_CONSOLE_PROPERTY_FN(vsync, bool, g_rendererBase != 0,
                        getVSync(), setVSync, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(presentAsync, bool, g_rendererBase != 0,
                        getPresentAsync(), setPresentAsync, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(presentSpinIfBusy, bool, g_rendererBase != 0,
                        getPresentSpinIfBusy(), setPresentSpinIfBusy, kRendererConsoleTag)

BF2_CONSOLE_METHOD_4_STATIC_ACTIVE(makeTopWorldScreen, consoleMakeTopWorldScreen, g_Renderer != 0,
                                   U32, std::string, Vec3, float, kRendererConsoleTag)

BF2_CONSOLE_PROPERTY_FN(tvInterference, float, g_PostProductionFrameWorkOwner != 0,
                        postProductionGetTVInterference(), postProductionSetTVInterference,
                        kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(tvGranularity, float, g_PostProductionFrameWorkOwner != 0,
                        postProductionGetTVGranularity(), postProductionSetTVGranularity,
                        kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(tvAmbient, float, g_PostProductionFrameWorkOwner != 0,
                        postProductionGetTVAmbient(), postProductionSetTVAmbient,
                        kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(tvColor, Vec3, g_PostProductionFrameWorkOwner != 0,
                        getTVColor(), setTVColor, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(tvEnabled, bool, g_PostProductionFrameWorkOwner != 0,
                        postProductionGetTVEnabled(), postProductionSetTVEnabled,
                        kRendererConsoleTag)

BF2_CONSOLE_PROPERTY_FN(fogColor, Vec3, g_PostProductionFrameWorkOwner != 0,
                        getFogColor(), setFogColor, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterFogColor, Vec3, g_PostProductionFrameWorkOwner != 0,
                        getWaterFogColor(), setWaterFogColor, kRendererConsoleTag)

BF2_CONSOLE_PROPERTY_FN(forceSkinnedMeshLod, int, g_Renderer != 0,
                        rendererGetSkinnedMeshLod(), rendererSetSkinnedMeshLod, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(forceBundledMeshLod, int, g_Renderer != 0,
                        rendererGetBundledMeshLod(), rendererSetBundledMeshLod, kRendererConsoleTag)

// drawHud - ctor 0x1005CB70 (type "bool"), active while g_Renderer exists (0x1005B930).
BF2_CONSOLE_PROPERTY_FN(drawHud, bool, g_Renderer != 0,
                        rendererGetDrawHud(), rendererSetDrawHud, kRendererConsoleTag)

#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
BF2_CONSOLE_PROPERTY_FN(drawTerrain, bool, g_Renderer != 0,
                        getDrawPart<DrawTerrain>(), setDrawPart<DrawTerrain>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawSky, bool, g_Renderer != 0,
                        getDrawPart<DrawSky>(), setDrawPart<DrawSky>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawRoads, bool, g_Renderer != 0,
                        getDrawPart<DrawRoads>(), setDrawPart<DrawRoads>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawStaticMeshes, bool, g_Renderer != 0,
                        getDrawPart<DrawStaticMeshes>(), setDrawPart<DrawStaticMeshes>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawBundledMeshes, bool, g_Renderer != 0,
                        getDrawPart<DrawBundledMeshes>(), setDrawPart<DrawBundledMeshes>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawOvergrowth, bool, g_Renderer != 0,
                        getDrawPart<DrawOvergrowth>(), setDrawPart<DrawOvergrowth>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawParticles, bool, g_Renderer != 0,
                        getDrawPart<DrawParticles>(), setDrawPart<DrawParticles>, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(drawFog, bool, g_Renderer != 0,
                        postProductionGetDrawFog(), postProductionSetDrawFog, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterFogStartEndAndBase, Vec4, g_PostProductionFrameWorkOwner != 0,
                        getWaterFogRange(), setWaterFogRange, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(deepWaterFogRange, Vec4, g_PostProductionFrameWorkOwner != 0,
                        getDeepWaterFogRange(), setDeepWaterFogRange, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterColor, Vec3, g_Renderer != 0, getWaterColor(), setWaterColor, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterSpecularColor, Vec4, g_Renderer != 0,
                        getWaterSpecularColor(), setWaterSpecularColor, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterSpecularPower, float, g_Renderer != 0,
                        getWaterSpecularPower(), setWaterSpecularPower, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterAnimSpeed, float, g_Renderer != 0,
                        getWaterAnimSpeed(), setWaterAnimSpeed, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterScroll, Vec2, g_Renderer != 0, getWaterScroll(), setWaterScroll, kRendererConsoleTag)
BF2_CONSOLE_PROPERTY_FN(waterNormalMap, std::string, g_Renderer != 0,
                        getWaterNormalMap(), setWaterNormalMap, kRendererConsoleTag)
#endif

BF2_CONSOLE_OBJECT("renderer", 1, 0)
BF2_CONSOLE_PROPERTY_FN(drawFps, int, g_Renderer != 0,
                        rendererGetDrawFps(), rendererSetDrawFps, kRendererConsoleTag)

void setCustomTextureSuffix(const std::string& suffix) { textureManagerSetFileSuffix(suffix.c_str()); }

BF2_CONSOLE_OBJECT("texturemanager", 2, 0)
BF2_CONSOLE_PROPERTY_FN(customTextureSuffix, std::string, g_textureManager != 0,
                        std::string(textureManagerGetFileSuffix()), setCustomTextureSuffix, kRendererConsoleTag)
#if defined(BF2_IMAGE_EDITOR) && BF2_IMAGE_EDITOR
// The original editor's line that shows a set chosen after the level was loaded.
BF2_CONSOLE_METHOD_0_ACTIVE(updateCustomTextures, textureManagerRefreshFileSuffix, g_textureManager != 0,
                            kRendererConsoleTag)
BF2_CONSOLE_METHOD_0_RET_ACTIVE(takeFailedSave, textureManagerTakeFailedSave, std::string, g_textureManager != 0,
                                kRendererConsoleTag)
#endif

} // anonymous namespace

bool registerRendererConsoleObjects()
{
    return mainConsoleObjects->registerConsoleObjects(
        consoleBindingList(kRendererConsoleTag));
}

bool unregisterRendererConsoleObjects()
{
    return mainConsoleObjects->unregisterConsoleObjects(
        consoleBindingList(kRendererConsoleTag));
}

} // namespace dx9rend
} // namespace hfe
} // namespace dice

#endif // BF2_PLUGIN_ABI_NATIVE
#endif // BF2_IMAGE_RENDDX9
