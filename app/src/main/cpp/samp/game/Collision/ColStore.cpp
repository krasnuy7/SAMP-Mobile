//
// Created by x1y2z on 01.07.2023.
//

#include "ColStore.h"
#include "../vendor/armhook/patch.h"
#include "game/constants.h"

void CColStore::RequestCollision(const CVector *pos, int32 areaCode) {

}

void CColStore::RemoveCol(int32 colSlot)
{
   CHook::CallFunction<void>(g_libGTASA + 0x3C1E4C, colSlot);
}

void CColStore::AddCollisionNeededAtPosn(const CVector *pos) {
   CHook::CallFunction<void>(g_libGTASA + 0x3C2120, pos);
}

void CColStore::LoadCollision(CVector pos, bool bIgnorePlayerVeh)
{
   CHook::CallFunction<void>(g_libGTASA + 0x3C2340, pos, bIgnorePlayerVeh);
}

void CColStore::EnsureCollisionIsInMemory(const CVector* pos)
{
   CHook::CallFunction<void>(g_libGTASA + 0x3C26B8, pos);
}

void CColStore::Initialise()
{
    CHook::CallFunction<void>(g_libGTASA + 0x3C1828);
}

// JP-движок: пул слотов коллизий ms_pColPool лежит в BSS движка (0x9681E0).
// Раскладка пула: [0] = массив ColDef (255 x 44 байта), [8] = 255 байт флагов
// занятости (бит 7 снят = слот занят), [16] = число занятых слотов.
int32_t CColStore::GetLastColSlot()
{
    uintptr_t pool = *(uintptr_t*)(g_libGTASA + 0x9681E0);
    if (!pool) return -1;
    uint8_t* colDefs = *(uint8_t**)(pool);
    uint8_t* flags   = *(uint8_t**)(pool + 8);
    if (!colDefs || !flags) return -1;

    int32_t last = -1;
    for (int32_t slot = 0; slot < 255; slot++) {
        if (!(flags[slot] & 0x80)) last = slot;
    }
    return last;
}

// JP-движок: CColStore::LoadCol (0x3C1F7C) — парсит буфер .col
// (LoadCollisionFileFirstTime) и прикрепляет колмодели к CBaseModelInfo.
bool CColStore::LoadCol(int32_t colSlot, uint8_t* data, uint32_t size)
{
    return CHook::CallFunction<bool>(g_libGTASA + 0x3C1F7C, colSlot, data, size);
}

// Диагностика: сырое состояние ColDef слота (см. ColStore.h).
// Разметка записи сверена с дизасмом AddColSlot (0x3C1964): поле 40=0,
// слово 34 = 0x8000FFFF => rangeLo=-1, rangeHi=-32768 у свежего слота.
bool CColStore::GetColSlotState(int32_t colSlot, ColSlotState& st)
{
    uintptr_t pool = *(uintptr_t*)(g_libGTASA + 0x9681E0);
    if (!pool) return false;
    uint8_t* colDefs = *(uint8_t**)(pool);
    uint8_t* flags   = *(uint8_t**)(pool + 8);
    if (!colDefs || !flags) return false;
    if (colSlot < 0 || colSlot >= 255) return false;

    uint8_t* def = colDefs + colSlot * 44;
    st.rangeLo = *(int16_t*)(def + 34);
    st.rangeHi = *(int16_t*)(def + 36);
    st.loaded  = def[40];
    st.flag    = flags[colSlot];
    return true;
}

// Сброс ColDef к свежему состоянию — тот же машинный код, что пишет
// AddColSlot (stur w9, [x21, #34] при w9 = 0x8000FFFF; strb wzr, [x21, #40]).
bool CColStore::ResetColSlot(int32_t colSlot)
{
    uintptr_t pool = *(uintptr_t*)(g_libGTASA + 0x9681E0);
    if (!pool) return false;
    uint8_t* colDefs = *(uint8_t**)(pool);
    if (!colDefs) return false;
    if (colSlot < 0 || colSlot >= 255) return false;

    uint8_t* def = colDefs + colSlot * 44;
    *(uint32_t*)(def + 34) = 0x8000FFFFu; // rangeLo=-1, rangeHi=-32768
    def[40] = 0;                           // loaded=0
    return true;
}