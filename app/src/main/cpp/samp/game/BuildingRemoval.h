#pragma once

#include "game/Core/Vector.h"
#include "game/Entity/CEntityGTA.h"

struct RemoveBuildingInfo {
    uint32_t modelId;
    CVector position;
    float radius;
};

class CBuildingRemoval {
public:
    static constexpr int MAX_REMOVALS = 1200;
    static inline RemoveBuildingInfo m_RemoveBuildings[MAX_REMOVALS];
    static inline int m_TotalRemovedObjects = 0;

public:
    // Запомнить снос, пришедший от сервера (RPC 43 RemoveBuildingForPlayer).
    // Нужен ДО разбора пулов: часть зданий на этот момент ещё не подгружена, их
    // поймает хук CFileLoader::LoadObjectInstance в момент подгрузки.
    static void AddRemoval(uint32_t modelId, const CVector& pos, float radius);

    // Нужно ли снести объект этой модели в этой точке (проверка по списку сносов).
    static bool IsRemoved(uint32_t modelId, const CVector& pos);

    static void ProcessRemoveBuilding(uint32_t modelId, const CVector& pos, float radius);
    static void RemoveOccluders(const CVector& position, float radius);

    static void RemoveBuildingByPtr(CEntityGTA* pEntity);
    static bool IsEntityValidForRemoval(CEntityGTA* entity);
    static float GetDistanceBetween3DPoints(const CVector* point1, const CVector* point2);

    // Helper template for pool processing. Возвращает число снесённых объектов.
    template <typename PoolT>
    static int RemoveBuildingsInPool(PoolT* pool, uint32_t uiModel, const CVector& pos, float radius);
};