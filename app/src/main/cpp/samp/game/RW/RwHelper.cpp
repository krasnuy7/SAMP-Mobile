//
// Created by x1y2z on 20.04.2023.
//

#include "RenderWare.h"

RwObject* GetFirstObjectCallback(RwObject* object, void* data) {
    *(RwObject**)(data) = object;
    return nullptr;
}

RwObject* GetFirstObject(RwFrame* frame) {
    RwObject* obj{};
    RwFrameForAllObjects(frame, GetFirstObjectCallback, &obj);
    return obj;
}

RpAtomic* GetFirstAtomic(RpClump* clump) {
    RpAtomic* atomic{};
    RpClumpForAllAtomics(clump, GetFirstAtomicCallback, &atomic);
    return atomic;
}

RpAtomic* GetFirstAtomicCallback(RpAtomic* atomic, void* data) {
    *(RpAtomic**)(data) = atomic;
    return nullptr;
}

RpHAnimHierarchy* GetAnimHierarchyFromSkinClump(RpClump* clump) {
    if(clump) {
        RpHAnimHierarchy *anim{};
        RpClumpForAllAtomics(clump, SkinAtomicGetHAnimHierarchCB, &anim);
        return anim;
    }
}

// name not from Android
RpAtomic* SkinAtomicGetHAnimHierarchCB(RpAtomic* atomic, void* data) {
    // Иерархия есть не на каждом атомике клона. Раньше колбэк писал результат и
    // возвращал nullptr НЕЗАВИСИМО от того, нашли иерархию или нет, — обход
    // вставал на первом атомике, и если скин-иерархии на нём не было,
    // GetAnimHierarchyFromSkinClump возвращал nullptr, хотя на следующем
    // атомике иерархия есть. Теперь: нашли — останавливаемся (нужна первая),
    // не нашли — идём к следующему.
    RpHAnimHierarchy* hier = RpSkinAtomicGetHAnimHierarchy(atomic);
    if (hier) {
        *(RpHAnimHierarchy**)(data) = hier;
        return nullptr;
    }
    return atomic;
}

RpAtomic* AtomicRemoveAnimFromSkinCB(RpAtomic* atomic, void* data) {
    if (RpSkinGeometryGetSkin(RpAtomicGetGeometry(atomic))) {
        if (RpHAnimHierarchy* hier = RpSkinAtomicGetHAnimHierarchy(atomic)) {
            RtAnimAnimation*& currAnim = hier->currentAnim->pCurrentAnim;
            if (currAnim) {
                RtAnimAnimationDestroy(currAnim);
            }
            currAnim = nullptr;
        }
    }
    return atomic;
}

RpClump* RpClumpGetBoundingSphere(RpClump* clump, RwSphere* sphere, bool bUseLTM) {
    return ((RpClump * (__cdecl*)(RpClump*, RwSphere*, bool))(g_libGTASA + 0x5FF7F4))(clump, sphere, bUseLTM);
}