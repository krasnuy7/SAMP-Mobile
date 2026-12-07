//
// Created by x1y2z on 08.11.2023.
//

#include "Pickups.h"
#include "game.h"
#include "net/netgame.h"
#include "net/pickuppool.h"
#include "../vendor/armhook/patch.h"
#include "World.h"
#include "Pickup.h"
#include "Camera.h"
#include "game/Models/ModelInfo.h"
#include "Streaming.h"
#include "TxdStore.h"

extern CNetGame* pNetGame;
extern CGame* pGame;

// Пикап в мире — это обычный CObject, и движок создаёт его геометрию только если модель
// УЖЕ в памяти. Если модель не загружена, объект получается пустым (m_pRwObject == nullptr):
// в мире он есть, взаимодействует, но рисовать нечего — игрок его не видит. Нашли
// 14.09.2026 на пикапе 19134 у NPC: сервер прислал пикап, объект создался, а на экране ничего.
//
// Кто создаёт объект: и наш цикл ниже, и движковый CPickup::Update @0x403674 (он сам зовёт
// GiveUsAPickUpObject @0x40392c + CWorld::Add @0x403938, и только когда игрок достаточно
// близко). Поэтому хозяин не важен — важно, что модель запрошена ДО создания. Пустой объект
// снимается сразу и в этом же проходе создаётся заново, уже с геометрией.

// Просим модель у стриминга. Опкод request_model ставит флаг MISSION_REQUIRED — такую
// модель движок не выгружает при нехватке памяти.
// Проверяем ГЕОМЕТРИЮ (pInfo->m_pRwObject), а НЕ «модель загружена»: наша
// CStreaming::IsModelLoaded читает собственную таблицу ms_aInfoForModel внутри libsamp.so
// и ничего не знает о том, что движок успел модель выгрузить. Из-за этой проверки наш
// цикл 14.09.2026 создавал ПУСТЫЕ объекты: «[PICKUP] создан объект idx=0 model=1272 rw=0x0».
static void RequestPickupModel(int16 iModel)
{
    if (!pGame || iModel <= 0 || iModel >= CModelInfo::NUM_MODEL_INFOS)
        return;

    // Просим модель ЧЕРЕЗ СТРИМИНГ ДВИЖКА (CStreaming::RequestModel @0x3b0dd0 +
    // LoadRequestedModels @0x3b03ac). Наша CStreaming — своя реализация со СВОЕЙ
    // таблицей ms_aInfoForModel внутри libsamp.so (Streaming.h:190), а движковый
    // рендер сущностей смотрит в СВОЮ таблицу (g_libGTASA+0x837b40): если там модель
    // не отмечена, сущность пропускается целиком. Отсюда поведение пикапа 19134:
    // виден, пока мир грузится, и пропадает после полной загрузки.
    // Флаг 2 = MISSION_REQUIRED — такую модель движок не выгружает.
    CHook::CallFunction<void>(g_libGTASA + 0x3B0DD0, (int)iModel, 2);
    CHook::CallFunction<void>(g_libGTASA + 0x3B03AC);

    CBaseModelInfo* pInfo = CModelInfo::ms_modelInfoPtrs[iModel];
    if (pInfo && pInfo->m_pRwObject)
        return;

    Log("[PICKUP] подгружаю модель %d для пикапа (rw=%p)", (int)iModel,
        pInfo ? (void*)pInfo->m_pRwObject : nullptr);
    pGame->RequestModel((uint16_t)iModel, 1);
    pGame->LoadRequestedModels();
}

void CPickups::InjectHooks() {
}

void CPickups::Update() {
    static std::array<CPickup, MAX_NUM_PICKUPS>& aPickUps = *(std::array<CPickup, MAX_NUM_PICKUPS>*)(g_libGTASA + 0x983B00);

    // Позиция игрока — по ней решаем, создавать ли объект (как это делает движок).
    CVector vecPlayerPos;
    bool bHavePlayerPos = false;
    if (pNetGame && pNetGame->GetPlayerPool() && pNetGame->GetPlayerPool()->GetLocalPlayer()) {
        auto pLocal = pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed();
        if (pLocal && pLocal->m_pPed) {
            vecPlayerPos = pLocal->m_pPed->GetPosition();
            bHavePlayerPos = true;
        }
    }

    auto start = 620 * (CTimer::GetFrameCounter() % 32) / 32;
    auto end   = 620 * (CTimer::GetFrameCounter() % 32 + 1) / 32;
    for (auto i = start; i < end; i++) {
        auto& pickup = aPickUps[i];
        if (pickup.m_nPickupType == PICKUP_NONE)
            continue;

        if (pickup.m_nFlags.bVisible = pickup.IsVisible()) {
            if (!pickup.m_nFlags.bDisabled) {
                // Пустой объект (геометрии нет) — движок успел создать его раньше, чем модель
                // оказалась в памяти. Такой объект невидим: снимаем СРАЗУ и в этом же проходе
                // создаём заново, уже с запрошенной моделью. Раньше ждали два прохода (~1 с
                // пустоты) — при обходе 620 пикапов кусками по 32 кадра это заметно глазом.
                if (pickup.m_pObject && !pickup.m_pObject->m_pRwObject) {
                    Log("[PICKUP] у объекта idx=%d model=%d нет геометрии — снимаю и создаю заново",
                        i, (int)pickup.m_nModelIndex);
                    pickup.GetRidOfObjects();
                }

                // Объект создаём только рядом с игроком — ровно так же, как движковый
                // CPickups::Update @0x402ec0: ближе 100 м создаёт объект, дальше 100 м
                // снимает его с мира и удаляет. Без этого гейта мы бы каждый проход
                // пересоздавали объекты всем 620 пикапам, а движок их тут же удалял.
                if (!pickup.m_pObject && (!bHavePlayerPos || DistanceBetweenPoints(pickup.GetPosn(), vecPlayerPos) < 100.0f)) {
                    // Модель просим ДО создания объекта, иначе движок сделает пустой объект.
                    RequestPickupModel(pickup.m_nModelIndex);

                    pickup.GiveUsAPickUpObject(&pickup.m_pObject, -1);

                    if (auto& obj = pickup.m_pObject; obj) {
                        CWorld::Add(obj);
                        // mdlRw печатаем, чтобы в логе было видно: геометрия была в памяти
                        // УЖЕ НА МОМЕНТ создания (иначе объект снова пустой).
                        CBaseModelInfo* pInfoNew = (pickup.m_nModelIndex >= 0 && pickup.m_nModelIndex < CModelInfo::NUM_MODEL_INFOS)
                                                   ? CModelInfo::ms_modelInfoPtrs[pickup.m_nModelIndex] : nullptr;
                        Log("[PICKUP] создан объект idx=%d model=%d rw=%p mdlRw=%p flags=0x%x",
                            i, (int)pickup.m_nModelIndex, (void*)obj->m_pRwObject,
                            pInfoNew ? (void*)pInfoNew->m_pRwObject : nullptr, obj->m_nObjectFlags);
                    } else {
                        Log("[PICKUP] объект idx=%d model=%d НЕ создан", i, (int)pickup.m_nModelIndex);
                    }
                }
            }

            // ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): ловим сам момент появления/исчезновения
            // объекта пикапа. Нужна, чтобы понять, КТО его создаёт: наш цикл (тогда была бы
            // строка «создан объект») или движковый CPickups::Update @0x402ec0 (тогда объекта
            // нет при первой проверке, а через кадр он уже есть). Плюс видно, у кого из
            // клиентов объект пропадает — у стрелки у NPC он «исчезал после прогрузки мира».
            static void* pLastObj[MAX_NUM_PICKUPS] = { nullptr };
            if (pLastObj[i] != (void*)pickup.m_pObject) {
                pLastObj[i] = (void*)pickup.m_pObject;
                Log("[PICKUP] idx=%d model=%d объект %s (ptr=%p)",
                    i, (int)pickup.m_nModelIndex,
                    pickup.m_pObject ? "ПОЯВИЛСЯ" : "исчез", (void*)pickup.m_pObject);
            }

            if (pickup.Update()) {
               // Движок сообщил «пикап подобран» — передаём в SAMP-пул, чтобы
               // клиент отправил RPC_PickedUpPickup серверу (раньше было
               // закомментировано — серверные входы/квесты/сердечки не работали).
               // Проверка pNetGame обязательна: Update() гоняется игровым циклом
               // и при дисконнекте/ините pNetGame может быть nullptr/висячим.
               if (pNetGame) {
                   CPickupPool* pPickups = pNetGame->GetPickupPool();
                   if (pPickups) pPickups->PickedUp(i);
               }
            }
        } else {
            pickup.GetRidOfObjects();
        }
    }

    // ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): раз в секунду печатаем пикапы в радиусе
    // 60 м — модель, тип, создан ли объект (m_pObject) и есть ли эта модель в игре.
    // Нужно, чтобы отличить «модель-заглушка, рисовать нечего» от «объект вообще не
    // создан». Смотреть в логе строки [PICKUP].
    static int iPickupDiagTick = 0;
    if (++iPickupDiagTick >= 60 && pNetGame && pNetGame->GetPlayerPool())
    {
        iPickupDiagTick = 0;

        auto pLocalPed = pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed()->m_pPed;
        if (pLocalPed)
        {
            CVector vecPlayer = pLocalPed->GetPosition();
            int iShown = 0;

            for (int i = 0; i < MAX_NUM_PICKUPS && iShown < 8; i++)
            {
                auto& p = aPickUps[i];
                if (p.m_nPickupType == PICKUP_NONE) continue;

                CVector vecPos = p.GetPosn();
                if (DistanceBetweenPoints(vecPos, vecPlayer) > 60.0f) continue;

                CBaseModelInfo* pInfo = (p.m_nModelIndex >= 0 && p.m_nModelIndex < CModelInfo::NUM_MODEL_INFOS)
                                        ? CModelInfo::ms_modelInfoPtrs[p.m_nModelIndex] : nullptr;

                // ЗОНД — текстура. Спрашиваем НАСТОЯЩЕЕ хранилище текстур движка:
                // CTxdStore::ms_pTxdPool -> TxdDef{m_pRwDictionary, name[20], dbname[20]}
                // (name/dbname есть ТОЛЬКО на мобиле). Это надёжнее, чем поле m_pRwObject
                // у TXD-псевдомодели в таблице моделей: прошлый зонд txdRw дал 0 у ОБОИХ
                // пикапов, включая стоковую аптечку, — то есть подозрителен сам.
                // Если словарь пуст, а имя пустое — у модели нет своей текстуры в ассетах
                // сервера, и белый цвет на экране это норма, а не наш баг.
                void* pTxdRw = nullptr;
                void* pTxdDict = nullptr;
                char szTxdName[21] = { 0 };
                if (pInfo && pInfo->m_nTxdIndex >= 0) {
                    int txdId = TXDToModelId(pInfo->m_nTxdIndex);
                    CBaseModelInfo* pTxdInfo = (txdId > 0 && txdId < CModelInfo::NUM_MODEL_INFOS)
                                               ? CModelInfo::ms_modelInfoPtrs[txdId] : nullptr;
                    if (pTxdInfo) pTxdRw = (void*)pTxdInfo->m_pRwObject;

                    TxdDef* pTxd = (CTxdStore::ms_pTxdPool && pInfo->m_nTxdIndex >= 0)
                                   ? CTxdStore::ms_pTxdPool->GetAt(pInfo->m_nTxdIndex) : nullptr;
                    if (pTxd) {
                        pTxdDict = (void*)pTxd->m_pRwDictionary;
                        for (int k = 0; k < 20; k++) szTxdName[k] = pTxd->name[k];
                    }
                }

                // ГЛАВНЫЙ зонд: таблица стриминга ДВИЖКА (g_libGTASA+0x837b40), 0x14 байт
                // на модель. Именно её читает рендер сущностей (CStreaming::RenderEntity
                // @0x3b515c): int16 по смещению 0, равный -1, означает «модели нет» —
                // сущность пропускается целиком. +0x10 — состояние загрузки, +6 — флаги.
                int16_t engBlock = -1;
                uint8_t engFlags = 0, engState = 0xFF;
                if (p.m_nModelIndex >= 0) {
                    uint8_t* pEngineInfo = *(uint8_t**)(g_libGTASA + 0x837B40);
                    if (pEngineInfo) {
                        uint8_t* e = pEngineInfo + (int)p.m_nModelIndex * 0x14;
                        engBlock = *(int16_t*)e;
                        engFlags = e[6];
                        engState = e[0x10];
                    }
                }

                // Состояние геометрии: сколько атомиков в клумпе и его альфа. Спрашиваем
                // САМ движок — CVisibilityPlugins::GetClumpAlpha (PLT 0x7fbe90) и
                // RpClumpGetNumAtomics (PLT 0x80d410). Альфа 0 = объект прозрачный,
                // атомиков 0 = рисовать нечего. rwType 2 = это действительно клумп.
                void* pObjRw = p.m_pObject ? (void*)p.m_pObject->m_pRwObject : nullptr;
                int rwType = pObjRw ? (int)*(uint8_t*)pObjRw : -1;
                int clumpAtomics = -1, clumpAlpha = -1;
                if (pObjRw && rwType == 2) {
                    clumpAtomics = CHook::CallFunction<int>(g_libGTASA + 0x80D410, pObjRw);
                    clumpAlpha = CHook::CallFunction<int>(g_libGTASA + 0x7FBE90, pObjRw);
                }

                Log("[PICKUP] idx=%d model=%d type=%d objRw=%p rwType=%d atomics=%d clumpA=%d"
                    " engBlock=%d engFlags=0x%x engState=%d"
                    " mdlRw=%p mdlRef=%d objFlags=0x%x"
                    " ent28=0x%x ent64=0x%x objType=%d mdlAlpha=%d txd=%d txdRw=%p txdDict=%p txdName='%s' drawDist=%.1f"
                    " pos=%.1f %.1f %.1f",
                    i, (int)p.m_nModelIndex, (int)p.m_nPickupType,
                    pObjRw, rwType, clumpAtomics, clumpAlpha,
                    (int)engBlock, (int)engFlags, (int)engState,
                    pInfo ? (void*)pInfo->m_pRwObject : nullptr,
                    pInfo ? (int)pInfo->m_nRefCount : -1,
                    p.m_pObject ? p.m_pObject->m_nObjectFlags : 0,
                    // ent28 — CEntityGTA::m_nFlags (0x28), ent64 — второе поле флагов (0x64):
                    // движок в GiveUsAPickUpObject @0x4032ac правит именно их, и от них зависит,
                    // попадёт ли объект в список отрисовки.
                    p.m_pObject ? (int)p.m_pObject->m_nFlags : -1,
                    p.m_pObject ? *(uint32_t*)((uintptr_t)p.m_pObject + 0x64) : 0,
                    p.m_pObject ? (int)p.m_pObject->m_nObjectType : -1,
                    pInfo ? (int)pInfo->m_nAlpha : -1,
                    pInfo ? (int)pInfo->m_nTxdIndex : -1,
                    pTxdRw,
                    pTxdDict,
                    szTxdName,
                    pInfo ? pInfo->m_fDrawDistance : 0.0f,
                    vecPos.x, vecPos.y, vecPos.z);

                iShown++;
            }
        }
    }
}
