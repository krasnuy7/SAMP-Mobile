//
// Created by x1y2z on 07.03.2023.
//

#pragma once

#include "PedModelInfo.h"
#include "AtomicModelInfo.h"
#include "VehicleModelInfo.h"
#include "game/Core/Store.h"
#include "game/constants.h"


class CModelInfo {
public:
    static constexpr int32 NUM_MODEL_INFOS = TOTAL_DFF_MODEL_IDS;

    // b445/b446: СТРАЖА И ЗАПАС ЗА МАССИВОМ.
    // CColStore::RemoveCol и CModelInfo::GetModelInfo(name, lo, hi) перебирают
    // модели диапазона ColDef. IncludeModelIndex сравнивает ЗНАКОВО (дизасм
    // 0x3C20C8: LDRSH + B.GE), поэтому lo навсегда остаётся -1; а hi пишется
    // из id чанка .col БЕЗ ограничения 20000 (int16, максимум 32767) — движок
    // читает ms_modelInfoPtrs[-1] и ms_modelInfoPtrs[i] вплоть до 32767.
    // В оригинале за массивом движка лежат нули/мелкие int, поэтому это
    // переживалось. У нас массив — отдельная переменная libsamp: [-1] и
    // индексы 20000..32767 попадали в соседние данные → разыменование мусора
    // (SIGSEGV 0xff000000000030 в сессии 42, 0x7b8d… в сессии 43).
    // Даём движку нулевую стражу спереди на весь int16-диапазон (-32768..-1)
    // и физический запас до 32767. Логи b447 показали реальные диапазоны слота
    // вида lo=-15773 hi=22967 — стража в 8 записей их не закрывала.
    static constexpr int32 NUM_MODEL_SLOTS = 32768;
    struct Storage {
        CBaseModelInfo* guard[NUM_MODEL_SLOTS];
        CBaseModelInfo* ptrs[NUM_MODEL_SLOTS];
    };
    static inline Storage m_Storage{};
    static inline CBaseModelInfo* (&ms_modelInfoPtrs)[NUM_MODEL_SLOTS] = m_Storage.ptrs;

    static void injectHooks();

    static constexpr int32_t NUM_PED_MODEL_INFOS = 315;
    static inline CStore<CPedModelInfo, NUM_PED_MODEL_INFOS> ms_pedModelInfoStore;

    static inline CStore<CAtomicModelInfo, 20000> ms_atomicModelInfoStore;

    static constexpr int32 NUM_VEHICLE_MODEL_INFOS = 270;
    static inline CStore<CVehicleModelInfo, NUM_VEHICLE_MODEL_INFOS> ms_vehicleModelInfoStore;

    static CPedModelInfo *AddPedModel(int index);

    static CAtomicModelInfo *AddAtomicModel(int index);
    static CDamageAtomicModelInfo* AddDamageAtomicModel(int32 index);
    static CVehicleModelInfo *AddVehicleModel(int index);

    // Модели в таблице нет вовсе. Диапазон 15000..19999 SA-MP-серверы занимают своими
    // объектами, которых в файлах GTA нет — ms_modelInfoPtrs[id] остаётся nullptr.
    // Диапазон 20000+ (свой кастом) не трогаем: там таблица заполняется по мере скачивания.
    static bool IsModelAbsent(int index)
    {
        return index >= 0 && index < NUM_MODEL_INFOS && ms_modelInfoPtrs[index] == nullptr;
    }

    static CBaseModelInfo* GetModelInfo(int index) { return ms_modelInfoPtrs[index]; }
    static auto GetPedModelInfo(int32_t index) { return GetModelInfo(index)->AsPedModelInfoPtr(); }
    static auto GetVehicleModelInfo(int32_t index) { return GetModelInfo(index)->AsVehicleModelInfoPtr(); }
    static void SetModelInfo(int index, CBaseModelInfo* pInfo) { ms_modelInfoPtrs[index] = pInfo; }

    static void Initialise();
};

