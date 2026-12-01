// Screen Space Overlay canvases have no camera, so they cannot be redirected into the HUD texture like NEO's UI cameras.
// We create one camera of our own ("UnityVR_HudCamera") that renders only the UI layers into the HUD texture, and switch
// every root Overlay canvas to Screen Space Camera on it (sorting order is kept). New canvases are picked up by the
// periodic scan. Engine level: works the same on Unity 5.x .. 6, IL2CPP or Mono.
#include "overlay.h"
#include "../unity/unity.h"
#include "../common/log.h"
#include <vector>

namespace uxr::overlay {
using namespace uxr::unity;

namespace {
struct {
    bool ok = false, tried = false;
    Class *GameObject;
    const MethodInfo *goCtor, *addComponent, *goGetLayer, *dontDestroy;
    const MethodInfo *camSetClear, *camSetBg, *camSetMask, *camSetDepth, *camSetNear, *camSetFar;
    const MethodInfo *cvSetMode, *cvSetCamera, *cvSetPlane;
} K;

Handle g_cam;
std::vector<Handle> g_done;   // canvases we converted
int g_mask = 0;

bool Resolve() {
    if (K.tried) return K.ok;
    K.tried = true;
    K.GameObject = FindClass("UnityEngine", "GameObject", "UnityEngine.CoreModule.dll");
    if (!K.GameObject || !M.Canvas) return false;
    K.goCtor = api.class_get_method_from_name(K.GameObject, ".ctor", 1);
    K.addComponent = FindMethod(K.GameObject, "AddComponent", 1);
    K.goGetLayer = FindMethod(K.GameObject, "get_layer", 0);
    K.dontDestroy = FindMethod(M.Object, "DontDestroyOnLoad", 1);
    K.camSetClear = FindMethod(M.Camera, "set_clearFlags", 1);
    K.camSetBg = FindMethod(M.Camera, "set_backgroundColor", 1);
    K.camSetMask = FindMethod(M.Camera, "set_cullingMask", 1);
    K.camSetDepth = FindMethod(M.Camera, "set_depth", 1);
    K.camSetNear = FindMethod(M.Camera, "set_nearClipPlane", 1);
    K.camSetFar = FindMethod(M.Camera, "set_farClipPlane", 1);
    K.cvSetMode = FindMethod(M.Canvas, "set_renderMode", 1);
    K.cvSetCamera = FindMethod(M.Canvas, "set_worldCamera", 1);
    K.cvSetPlane = FindMethod(M.Canvas, "set_planeDistance", 1);
    K.ok = K.goCtor && K.addComponent && K.goGetLayer && K.camSetClear && K.camSetBg && K.camSetMask && K.camSetDepth &&
           K.cvSetMode && K.cvSetCamera;
    if (!K.ok) LOGW("overlay: required UnityEngine methods missing; Overlay canvases stay on the monitor");
    return K.ok;
}

void SetCamMask(Object* cam, int mask) { void* a[] = {&mask}; Invoke(K.camSetMask, cam, a); }

Object* MakeCamera(Object* hudRT) {
    String* name = api.string_new("UnityVR_HudCamera");
    Object* go = api.object_new(K.GameObject);
    void* ca[] = {name};
    Exception* ex = nullptr;
    api.runtime_invoke(K.goCtor, go, ca, &ex);
    if (ex) { LOGE("overlay: GameObject ctor threw"); return nullptr; }
    if (K.dontDestroy) { void* a[] = {go}; Invoke(K.dontDestroy, nullptr, a); }
    void* ta[] = {TypeObject(M.Camera)};
    Object* cam = Invoke(K.addComponent, go, ta);
    if (!cam) { LOGE("overlay: AddComponent(Camera) failed"); return nullptr; }
    int clear = 3;                       // Depth only: other UI cameras may share the HUD texture
    // UI canvases sit 1 m in front (plane distance 1). The culling mask is the canvases' layers, and games put canvases on
    // world layers too (Shadows: 'gui' on Default) - so the camera lives far outside any level and sees only 2 m.
    float depth = 100.f, nearc = 0.01f, farc = 2.0f;
    Color bg{0, 0, 0, 0};
    void* a1[] = {&clear};  Invoke(K.camSetClear, cam, a1);
    void* a2[] = {&bg};     Invoke(K.camSetBg, cam, a2);
    void* a3[] = {&depth};  Invoke(K.camSetDepth, cam, a3);
    if (K.camSetNear) { void* a[] = {&nearc}; Invoke(K.camSetNear, cam, a); }
    if (K.camSetFar) { void* a[] = {&farc}; Invoke(K.camSetFar, cam, a); }
    SetCamMask(cam, 0);
    I.Camera_set_targetTexture(cam, hudRT);
    if (Object* tr = Invoke(M.Component_get_transform, cam))
        if (const MethodInfo* setPos = FindMethod(M.Transform, "set_position", 1)) {
            Vec3 away{0.f, -50000.f, 0.f};
            void* a[] = {&away};
            Invoke(setPos, tr, a);
        }
    LOGI("overlay: created HUD camera [%p] -> HUD texture (at y=-50000, far clip 2 m)", cam);
    return cam;
}
} // namespace

Object* Camera() { return g_cam.get(); }

int Convert(Object* hudRT, bool enabled) {
    if (!enabled || !hudRT || !Resolve()) return 0;
    if (Object* c = g_cam.get(); !c || *(void**)((char*)c + il2cpp::cachedPtrOffset) == nullptr) {
        g_done.clear();
        g_mask = 0;
        Object* cam = MakeCamera(hudRT);
        if (!cam) { K.ok = false; return 0; }
        g_cam.set(cam);
    }
    Object* cam = g_cam.get();
    if (I.Camera_get_targetTexture(cam) != hudRT) I.Camera_set_targetTexture(cam, hudRT);  // HUD texture recreated
    int converted = 0;
    for (Object* cv : FindObjectsOfType(M.Canvas)) {
        bool root = false;
        int mode = -1;
        InvokeValue(M.Canvas_get_isRootCanvas, cv, root);
        if (!root) continue;
        InvokeValue(M.Canvas_get_renderMode, cv, mode);
        if (mode != 0) continue;   // only Screen Space Overlay
        int layer = 5;
        if (Object* go = Invoke(M.Component_get_gameObject, cv)) InvokeValue(K.goGetLayer, go, layer);
        g_mask |= 1 << (layer & 31);
        int newMode = 1;           // ScreenSpaceCamera
        float plane = 1.0f;
        void* a1[] = {cam};       Invoke(K.cvSetCamera, cv, a1);
        if (K.cvSetPlane) { void* a[] = {&plane}; Invoke(K.cvSetPlane, cv, a); }
        void* a2[] = {&newMode};  Invoke(K.cvSetMode, cv, a2);
        LOGI("overlay: canvas '%s' (layer %d) Overlay -> HUD camera", Name(cv).c_str(), layer);
        Handle h; h.set(cv); g_done.push_back(h);
        converted++;
    }
    if (converted) SetCamMask(cam, g_mask);
    return converted;
}

} // namespace uxr::overlay
