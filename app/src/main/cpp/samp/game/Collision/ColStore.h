//
// Created by x1y2z on 01.07.2023.
//

#pragma once

#include "../Core/Pool.h"
#include "../common.h"
#include "../Core/Rect.h"

struct ColDef {
    CRect  m_Area;
    uint32 field_10;
    uint32 field_14;
    uint32 field_18;
    uint32 field_1C;
    uint16 field_20;
    int16  m_nModelIdStart;
    int16  m_nModelIdEnd;
    uint16 m_nRefCount;
    bool   m_bActive;
    bool   m_bCollisionIsRequired;
    bool   m_bProcedural;
    bool   m_bInterior;

    static void* operator new(size_t size);
    static void  operator delete(void* data);
};
VALIDATE_SIZE(ColDef, 0x2C);

typedef CPool<ColDef> CColPool;

class CColStore {
public:
    static void Initialise();
    static int32 AddColSlot(const char* name);
    static void RequestCollision(const CVector* pos, int32 areaCode);
    static void AddCollisionNeededAtPosn(const CVector* pos);
    static void RemoveCol(int32 colSlot);

    static void LoadCollision(CVector pos, bool bIgnorePlayerVeh);

    static void EnsureCollisionIsInMemory(const CVector *pos);

    // JP-движок: индекс последнего занятого слота коллизий (слот AllSAMPCOLs —
    // sampcol.img обрабатывается последним). -1 если пул не инициализирован.
    static int32_t GetLastColSlot();

    // JP-движок: загрузка .col из готового буфера (движок сам распарсит и
    // прикрепит колмодели ко всем моделям файла). size — байты.
    static bool LoadCol(int32_t colSlot, uint8_t* data, uint32_t size);

    // Диагностика отравы слота: сырые поля ColDef (34=rangeLo, 36=rangeHi,
    // 40=loaded) и байт занятости. false — пул не инициализирован.
    struct ColSlotState {
        int16_t rangeLo;
        int16_t rangeHi;
        uint8_t loaded;
        uint8_t flag;
    };
    static bool GetColSlotState(int32_t colSlot, ColSlotState& st);

    // Сброс ColDef к состоянию «свежий слот» (как AddColSlot: диапазон
    // -1/-32768, loaded=0). После сброса движковый LoadCol пойдёт по пути
    // LoadCollisionFileFirstTime и прикрепит колы всем существующим моделям.
    static bool ResetColSlot(int32_t colSlot);
};

