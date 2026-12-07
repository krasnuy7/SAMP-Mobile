#include "BuildingRemoval.h"
#include "../main.h"
#include "../net/netgame.h"
#include "game/Entity/Building.h"
#include "game/Entity/Dummy.h"
#include "game/Entity/Object.h"
#include "game/COcclusion.h"
#include "Pools.h"
#include "util/CUtil.h"
#include <cmath>
#include <unordered_set>

extern CNetGame* pNetGame;

/* ===============================================================================
   СНОС СТАНДАРТНЫХ ЗДАНИЙ (серверный RemoveBuildingForPlayer, RPC 43)

   Зачем этот блок. Сервер сносит штатные объекты карты и ставит на их место свои
   (типовой приём RP-геймодов). В базе обработчик RPC 43 (net/scriptrpc.cpp,
   ScrRemoveBuilding) вызывает RemoveBuilding(), а тот — ПУСТАЯ ЗАГЛУШКА: всё тело
   закомментировано (game/util.cpp). Класс CBuildingRemoval при этом написан
   целиком, но БЕЗ ЕДИНОГО ВЫЗОВА: m_TotalRemovedObjects никто не увеличивал,
   m_RemoveBuildings никто не заполнял. Хук CFileLoader::LoadObjectInstance, который
   должен ловить ещё не подгруженные здания, тоже закомментирован (game/hooks.cpp).
   Итог: снос не работал вообще, стандартные здания оставались на месте, а
   серверные объекты торчали из их текстур.

   Теперь работают оба пути, и оба нужны:
     1) AddRemoval() + ProcessRemoveBuilding() — сносит то, что УЖЕ стоит в мире;
     2) хук LoadObjectInstance — ловит то, что подгрузится ПОЗЖЕ, при стриминге.
   =============================================================================== */

namespace {
// Быстрый отсев по номеру модели. Хук LoadObjectInstance вызывается на КАЖДЫЙ
// объект карты (десятки тысяч за загрузку), поэтому линейный проход по 1200
// записям на каждый объект — лишняя работа; по набору отсеиваем за O(1).
std::unordered_set<uint32_t> g_RemovedModels;
// Модель -1 в записи сноса означает «снести всё в радиусе» — в набор её не кладём.
bool g_bRemoveAllModels = false;

void LogRemovalLimitOnce() {
    static bool bLogged = false;
    if (!bLogged) {
        bLogged = true;
        Log("[BUILDREM] список сносов переполнен (%d), дальше записи игнорируются",
            CBuildingRemoval::MAX_REMOVALS);
    }
}

// Свои ли это объекты. Серверные объекты (RPC 44 CreateObject) лежат в ТОМ ЖЕ пуле
// объектов движка, что и статичные объекты карты. Серверный RemoveBuildingForPlayer
// их не трогает — иначе снос здания утащил бы под землю серверный объект, поставленный
// рядом с ним (в т.ч. тот самый памятник, который ставится на место снесённого).
bool IsServerObject(CEntityGTA* pEntity) {
    if (!pNetGame) return false;
    CObjectPool* pObjectPool = pNetGame->GetObjectPool();
    if (!pObjectPool) return false;
    return pObjectPool->FindObjectFromGtaPtr(static_cast<CPhysical*>(pEntity)) != nullptr;
}
} // namespace

void CBuildingRemoval::AddRemoval(uint32_t modelId, const CVector& pos, float radius) {
    if (m_TotalRemovedObjects >= MAX_REMOVALS) {
        LogRemovalLimitOnce();
        return;
    }

    RemoveBuildingInfo& entry = m_RemoveBuildings[m_TotalRemovedObjects++];
    entry.modelId  = modelId;
    entry.position = pos;
    entry.radius   = radius;

    if (modelId == static_cast<uint32_t>(-1)) g_bRemoveAllModels = true;
    else                                      g_RemovedModels.insert(modelId);
}

bool CBuildingRemoval::IsRemoved(uint32_t modelId, const CVector& pos) {
    // Самый частый случай — сервер вообще ничего не сносил: выходим сразу.
    if (m_TotalRemovedObjects == 0) return false;
    if (!g_bRemoveAllModels && g_RemovedModels.find(modelId) == g_RemovedModels.end()) return false;

    for (int i = 0; i < m_TotalRemovedObjects; i++) {
        const RemoveBuildingInfo& entry = m_RemoveBuildings[i];
        if (entry.modelId != modelId && entry.modelId != static_cast<uint32_t>(-1)) continue;
        if (GetDistanceBetween3DPoints(&pos, &entry.position) <= entry.radius) return true;
    }
    return false;
}

void CBuildingRemoval::RemoveBuildingByPtr(CEntityGTA* pEntity) {
    if (!pEntity) return;

    // Move entity underground
    CVector newPos = pEntity->GetPosition();
    newPos.z -= 2000.0f;
    pEntity->SetPosn(newPos);

    // Set removal flags
    pEntity->m_bRemoveFromWorld = true;
    pEntity->m_nAreaCode = AREA_CODE_1;
    pEntity->m_bUsesCollision = false;

    // Handle matrix position
    if (pEntity->m_matrix) {
        CVector& matrixPos = pEntity->m_matrix->GetPosition();
        matrixPos.z -= 2000.0f;
    }
}

bool CBuildingRemoval::IsEntityValidForRemoval(CEntityGTA* entity) {
    if (!entity) return false;

    // Check if already removed or not visible
    if (entity->m_bRemoveFromWorld || !entity->m_bIsVisible) {
        return false;
    }

    // VTable validation for additional safety (optional but recommended)
    auto vtable = *reinterpret_cast<uintptr_t*>(entity);
    vtable -= g_libGTASA;


    if (vtable == 0x81E628) return false;


    return true;
}

float CBuildingRemoval::GetDistanceBetween3DPoints(const CVector* point1, const CVector* point2) {
    if (!point1 || !point2) return NAN; // Return NAN or max float

    float dx = point1->x - point2->x;
    float dy = point1->y - point2->y;
    float dz = point1->z - point2->z;

    return sqrt(dx * dx + dy * dy + dz * dz);
}

void CBuildingRemoval::RemoveOccluders(const CVector& position, float radius) {
    for (int32_t i = 0; i < COcclusion::NumOccludersOnMap; i++) {
        COccluder& occluder = COcclusion::aOccluders[i];

        CVector occluderPos;
        occluderPos.x = (float)occluder.iCenterX * 0.25f;
        occluderPos.y = (float)occluder.iCenterY * 0.25f;
        occluderPos.z = (float)occluder.iCenterZ * 0.25f;

        if (GetDistanceBetween3DPoints(&position, &occluderPos) < radius) {
            occluder.iCenterX = 0;
            occluder.iCenterY = 0;
            occluder.iCenterZ = 0;

            occluder.iLength = 0;
            occluder.iWidth = 0;
            occluder.iHeight = 0;

            occluder.iRotX = 0;
            occluder.iRotY = 0;
            occluder.iRotZ = 0;
        }
    }
}

void CBuildingRemoval::ProcessRemoveBuilding(uint32_t modelId, const CVector& pos, float radius) {
    // Remove occluders with larger radius for safety
    RemoveOccluders(pos, 500.0f);

    // Use template function for all pools
    int nRemoved = 0;
    nRemoved += RemoveBuildingsInPool(GetBuildingPool(), modelId, pos, radius);
    nRemoved += RemoveBuildingsInPool(GetDummyPool(), modelId, pos, radius);
    nRemoved += RemoveBuildingsInPool(GetObjectPoolGta(), modelId, pos, radius);

    Log("[BUILDREM] снос модели %u в %.1f %.1f %.1f r=%.1f: убрано уже стоящих %d",
        modelId, pos.x, pos.y, pos.z, radius, nRemoved);
}

// Template implementation for pool processing
template <typename PoolT>
int CBuildingRemoval::RemoveBuildingsInPool(PoolT* pool, uint32_t uiModel, const CVector& pos, float radius) {
    if (!pool) return 0;

    int nRemoved = 0;
    for (int i = 0; i < pool->GetSize(); i++) {
        auto* entity = pool->GetAt(i);
        if (!IsEntityValidForRemoval(entity)) continue;

        // Check model match (or -1 for all models)
        if (entity->m_nModelIndex == uiModel || uiModel == static_cast<uint32_t>(-1)) {
            float distance = GetDistanceBetween3DPoints(&pos, &entity->GetPosition());
            if (distance <= radius) {
                // Серверные объекты (CreateObject) — не наше дело, см. IsServerObject().
                if (IsServerObject(entity)) continue;
                RemoveBuildingByPtr(entity);
                nRemoved++;
            }
        }
    }
    return nRemoved;
}

// Explicit template instantiations
template int CBuildingRemoval::RemoveBuildingsInPool<CPool<CBuilding>>(CPool<CBuilding>*, uint32_t, const CVector&, float);
template int CBuildingRemoval::RemoveBuildingsInPool<CPool<CDummy>>(CPool<CDummy>*, uint32_t, const CVector&, float);
template int CBuildingRemoval::RemoveBuildingsInPool<CPool<CObjectGta>>(CPool<CObjectGta>*, uint32_t, const CVector&, float);