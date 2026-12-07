#include "../main.h"
#include "../game/game.h"
#include "../game/Camera.h"   // b326: [RCNT] — куда смотрит камера в этот момент
#include "../game/Models/ModelInfo.h" // b326: [MAYF] — общие поля модели (f24/f2C)
#include "netgame.h"
#include <time.h>       // b316: clock_gettime для замера цены достройки
#include <unistd.h>     // b321: access() — файл-триггер дампа пула
#include <stdio.h>      // b321: fprintf — файл дампа пула
#include <string.h>     // b327: strlen/strcmp/memcpy — приборы [DUPGRP]/[DUPDRAW]/[TEXCHK]
#include <dirent.h>     // b350: [CTX] — переключения контекста потоков из /proc/self/task
#include <stdlib.h>     // b350: strtoull

extern CGame *pGame;
extern CNetGame *pNetGame;  // b321: дамп пула — позиция локального игрока

// ПРИБОР (b302): счётчики из scriptrpc.cpp — приход CreateObject/DestroyObject.
extern uint32_t g_nObjCreateRpc, g_nObjCreateRepeat, g_nObjDestroyRpc;
extern uint32_t g_nObjDedupSkip;	// b329: дедуп — сколько копий-дублей не создано

// ПРИБОР (b316): счётчики из hooks.cpp — сколько сущностей за кадр доходит до
// SetupMapEntityVisibility (вся карта) и из них наши. b317: плюс гистограмма
// дистанций наших объектов. b318: плюс счётчики среза мелких/средних/крупных.
extern uint32_t g_nPerfVisCalls, g_nPerfVisOurs, g_nPerfVisSwap;
extern uint32_t g_nPerfVisDist[7];
extern uint32_t g_nPerfCut[3];
extern uint32_t g_nPerfMapCalls, g_nPerfMapCut;                    // b319
extern uint32_t g_nPerfSkipOurs, g_nPerfSkipMap, g_nPerfLodCalls;  // b320
extern float g_fPerfMultRaw, g_fPerfFarClip, g_fPerfFadeRaw;       // b319/b320
extern uint64_t g_nPerfUiNs;                                       // b321
extern uint32_t g_nPerfUiWorstMs;                                  // b321
// b341: разбивка UI-блока по частям (hooks.cpp) — объекты/снимки/мир/тдравы/ImGui
extern uint64_t g_nPerfUiObjNs, g_nPerfUiSnapNs, g_nPerfUiWorldNs, g_nPerfUiDrawNs, g_nPerfUiImGuiNs;
extern uint16_t g_nObjRenderCnt[MAX_OBJECTS];                      // b326: [RCNT]

// 0.3.7
CObjectPool::CObjectPool()
{
    for (OBJECTID ObjectID = 0; ObjectID < MAX_OBJECTS; ObjectID++)
    {
        m_bObjectSlotState[ObjectID] = false;
        m_pObjects[ObjectID] = nullptr;
    }

    m_iObjectCount = 0;

    // b308: индекс «указатель движка → ObjectID»
    memset(m_objIndex, 0, sizeof(m_objIndex));

    // b341: очередь материал-текста пуста (см. objectpool.h)
    m_nMatTextDirty = 0;
    memset(m_abMatTextQueued, 0, sizeof(m_abMatTextQueued));
}
// 0.3.7
CObjectPool::~CObjectPool()
{
    for (OBJECTID ObjectID = 0; ObjectID < MAX_OBJECTS; ObjectID++)
    {
        Delete(ObjectID);
    }
}

bool CObjectPool::New(OBJECTID ObjectID, int iModel, CVector vecPos, CVector vecRot, float fDrawDistance)
{
    // b420: ГРАНИЦА ПУЛА. Раньше индексация шла без проверки: id>=1000 писал
    // m_pObjects[id]/m_bObjectSlotState[id] мимо массива и портил соседние
    // указатели пула (проявлялось вылетами в delete/рендере/стриминге).
    if (ObjectID >= MAX_OBJECTS) {
        static int s_nBoundLog = 0;
        if (s_nBoundLog < 50) {
            s_nBoundLog++;
            Log("[OBJBOUND] CreateObject id=%d вне пула (%d) — пропуск", (int)ObjectID, MAX_OBJECTS);
        }
        return false;
    }
    if (m_pObjects[ObjectID] != nullptr) {
        Delete(ObjectID);
    }

    m_pObjects[ObjectID] = pGame->NewObject(iModel, vecPos, vecRot, fDrawDistance);
    if (!m_pObjects[ObjectID]) return false;

    m_pObjects[ObjectID]->SetObjectID((int)ObjectID);   // b421: id для логов
    m_bObjectSlotState[ObjectID] = true;

    // Модель уже была в памяти — объект создан сразу в конструкторе; заносим
    // в индекс (b308). Отложенные (m_bPendingCreate) занесёт CObjectPool::Process.
    IndexAdd(m_pObjects[ObjectID]->m_pEntity, ObjectID);
    return true;
}

bool CObjectPool::Delete(OBJECTID ObjectID)
{
    // b420: id вне пула — раньше молча игнорировался; теперь пишем в лог,
    // чтобы видеть, шлёт ли сервер такие id.
    if (ObjectID >= MAX_OBJECTS)
    {
        static int s_nDelBoundLog = 0;
        if (s_nDelBoundLog < 50) {
            s_nDelBoundLog++;
            Log("[OBJBOUND] DestroyObject id=%d вне пула (%d) — пропуск", (int)ObjectID, MAX_OBJECTS);
        }
        return false;
    }
    if (m_bObjectSlotState[ObjectID])
    {
        CObject* pObject = m_pObjects[ObjectID];
        if (pObject)
        {
            // b420: БЕЗОПАСНОЕ УДАЛЕНИЕ. delete — виртуальный вызов через vptr;
            // если слот пула испорчен (двойное удаление/порча кучи), vptr равен
            // нулю или мусору и GameThread падает. Такой слот бросаем: утечка
            // объекта лучше вылета, а строка [OBJDEL] даёт id и адреса.
            pObject->RepairVptr();   // b425: вернуть затёртый vptr
            if (!pObject->LooksValid())
            {
                static int s_nBadDelLog = 0;
                if (s_nBadDelLog < 100) {
                    s_nBadDelLog++;
                    Log("[OBJDEL] id=%d obj=%p — битый слот, удаление пропущено",
                        (int)ObjectID, (void*)pObject);
                }
                m_pObjects[ObjectID] = nullptr;
                m_bObjectSlotState[ObjectID] = false;
                return true;
            }
            IndexRemove(pObject->m_pEntity);	// b308: убрать из индекса до удаления
            delete pObject;
            m_pObjects[ObjectID] = nullptr;
            m_bObjectSlotState[ObjectID] = false;
        }
    }

    return true;
}

// ── b327: ПРИБОР [DUPGRP]/[DUPDRAW] — «конфликт двойников» на стенах мэрии ──
// Гипотеза (после b326): на стене лежат ДВА-ТРИ объекта ОДНОЙ модели почти в
// одной точке — id 236/237/239 = model 7606 @ 259.8 8.4 1505.5, причём текстуры
// подмены РАЗНЫЕ (ah_pnwainscot6 у 236/237 и wood14S у 239). Рисуются все три
// каждый кадр (56-58/сек по [RCNT]), глубина у них почти одна — значит на
// «плохом» угле победитель в буфере глубины меняется, и игрок видит, как стена
// меняет текстуру. Прибор отвечает в лоб:
//   [DUPGRP] — состав групп «одна модель, точки ближе 0.3 м» (печатается, когда
//              состав МЕНЯЕТСЯ): id@координаты + имя текстуры-подмены каждого;
//   [DUPDRAW] — порядок отрисовки внутри группы за кадр (копит рендер-хук через
//              ObjectsDupDrawAppend). Если при повороте камеры порядок
//              [236,237,239] переворачивается — механика мерцания доказана логом.
static int   s_nDupGroupOf[MAX_OBJECTS];
static int   s_nDupGroups = 0;
static int   s_nDupModel[64];
static float s_fDupPos[64][3];
static char  s_szDupCur[64][96];
static char  s_szDupPrev[64][96];
static char  s_szDupSig[64][200];
static int   s_nDupLogged = 0;
static int   s_nTexChkLogged = 0;
// b328: индекс группы переназначается при КАЖДОЙ перестройке, а строки prev/cur
// были привязаны к индексу — в лог могла попасть склейка «[старые ids] ->
// [новые ids]» двух разных групп. Теперь у группы есть ключ-ЯКОРЬ (первый id),
// при смене якоря её состояние сбрасывается. Плюс «вход из пустого» больше не
// подавляется (раньше повторные входы в кадр были не видны) — с лимитами.
static int   s_nDupAnchor[64];
static bool  s_bDupAnchorInit = false;
static int   s_nDupEnterLogged = 0;
static int   s_nDupEmptyLogged = 0;

// Имя текстуры-подмены, которую мы положили объекту. RwTexture (64-бит):
// растр +0x00, словарь +0x08, lInDictionary +0x10 (RwLLLink = 2 указателя),
// имя +0x20 (char[32]), маска +0x40, filterAddressing +0x60, refCount +0x64.
static const char* DupTexName(CObject* pO, char* szOut)
{
    szOut[0] = 0;
    if (!pO) return "-";
    for (int k = 0; k < 16; k++)
    {
        uintptr_t pT = pO->m_MaterialTexture[k];
        if (pT < 0x10000000) continue;   // пусто/мусор — не разыменовываем
        memcpy(szOut, (const void*)(pT + 0x20), 31);
        szOut[31] = 0;
        return szOut;
    }
    return "-";
}

// Зовёт рендер-хук (hooks.cpp): «этот объект отрисован в этом кадре». Только
// накопление строки — вся печать в Process, чтобы не писать лог из рендера.
void ObjectsDupDrawAppend(OBJECTID oid)
{
    // b341: [DUPDRAW] выключен — расследование «порядок двойников» закрыто (b329
    // дедуп, b340). Раньше: strlen + snprintf на КАЖДЫЙ отрисованный объект КАЖДЫЙ
    // кадр (в мэрии 400+ объектов × форматирование в 60-байтный буфер).
    // Включать обратно = поставить kDiagDupDraw = true.
    static const bool kDiagDupDraw = false;
    if (!kDiagDupDraw) return;
    if (oid >= MAX_OBJECTS) return;
    const int g = s_nDupGroupOf[oid];
    if (g < 0 || g >= s_nDupGroups) return;
    const int nLen = (int)strlen(s_szDupCur[g]);
    if (nLen < (int)sizeof(s_szDupCur[g]) - 8)
        snprintf(s_szDupCur[g] + nLen, sizeof(s_szDupCur[g]) - nLen, "%d,", (int)oid);
}

// Граница кадра: сравнить накопленный порядок с прошлым кадром и, если он
// изменился, записать. Зовётся из Process (Process идёт ПЕРЕД отрисовкой,
// поэтому к его приходу в буфере лежит порядок прошлого кадра).
static void DupDrawFlush()
{
    for (int g = 0; g < s_nDupGroups; g++)
    {
        if (strcmp(s_szDupCur[g], s_szDupPrev[g]) != 0)
        {
            const bool bPrevEmpty = (s_szDupPrev[g][0] == 0);
            const bool bCurEmpty  = (s_szDupCur[g][0] == 0);
            const char* szKind = "смена";
            bool bDoLog = false;
            if (!bPrevEmpty && !bCurEmpty)
            {
                // смена состава/порядка при обеих непустых — главный сигнал
                szKind = "смена";
                bDoLog = (s_nDupLogged < 400);
            }
            else if (bPrevEmpty && !bCurEmpty)
            {
                // b328: вход в кадр (камера повернулась обратно) — раньше молчал
                szKind = "вход";
                bDoLog = (s_nDupEnterLogged < 80);
                s_nDupEnterLogged++;
            }
            else
            {
                // группа ушла из кадра (отвернули камеру)
                szKind = "выход";
                bDoLog = (s_nDupEmptyLogged < 60);
                s_nDupEmptyLogged++;
            }
            if (bDoLog && s_nDupLogged < 400)
            {
                s_nDupLogged++;
                CCam& camD = CCamera::GetActiveCamera();
                Log("[DUPDRAW] %s m=%d pos=%.1f %.1f %.1f [%s] -> [%s] fr=%.2f %.2f %.2f",
                    szKind, s_nDupModel[g], s_fDupPos[g][0], s_fDupPos[g][1], s_fDupPos[g][2],
                    s_szDupPrev[g], s_szDupCur[g],
                    camD.Front.x, camD.Front.y, camD.Front.z);
            }
            snprintf(s_szDupPrev[g], sizeof(s_szDupPrev[g]), "%s", s_szDupCur[g]);
        }
        s_szDupCur[g][0] = 0;
    }
}

extern void EnsureSampColLoadedOnce();   // b428: одноразовая загрузка коллизий SAMPCOL

void CObjectPool::Process()
{
    EnsureSampColLoadedOnce();   // b428: кастомные коллизии — один раз на старте

    static uint32_t s_dwLastTick = 0;

    if (s_dwLastTick == 0) {
        s_dwLastTick = GetTickCount();
    }

    uint32_t dwThisTick = GetTickCount();
    float fElapsedTime = (dwThisTick - s_dwLastTick) / 1000.0f;

    // Отложенное создание (b300): достраиваем не более 8 объектов за кадр —
    // пачка CreateObject больше не блокирует кадр загрузкой моделей.
    int nFinishBudget = 8;
    int nPendingLeft = 0;
    int nOccupied = 0;
    int nFinished = 0;          // b316: сколько достроек состоялось за кадр
    uint64_t nFinishNs = 0;     // b316: суммарная цена FinishCreateIfReady
    uint64_t nFinishMaxNs = 0;  // b316: самая дорогая достройка за кадр

    for (OBJECTID i = 0; i < MAX_OBJECTS; i++)
    {
        if (!m_bObjectSlotState[i]) continue;
        nOccupied++;

        CObject* pObject = m_pObjects[i];
        // b421: проверка живости до любого обращения — битый указатель/память
        // раньше роняли GameThread в CStreaming::IsModelLoaded и в delete.
        if (pObject) pObject->RepairVptr();   // b425: вернуть затёртый vptr
        if (!pObject || !pObject->LooksValid()) {
            // b422: ТОЛЬКО ДИАГНОСТИКА. b421 бросал такой слот — и у игрока
            // пропали все объекты (проверка дала ложные срабатывания). Теперь
            // слот НЕ трогаем, просто пропускаем обработку этого кадра и пишем
            // один раз на слот: vptr/magic/model покажут, какое условие врёт.
            static int s_nBadObjLog = 0;
            static bool s_bBadLogged[MAX_OBJECTS] = {};
            if (!s_bBadLogged[i] && s_nBadObjLog < 40) {
                s_bBadLogged[i] = true;
                s_nBadObjLog++;
                const uintptr_t u = (uintptr_t)pObject;
                unsigned long long vt = 0;
                uint32_t mg = 0;
                int mdl = -999999;
                if (u >= 0xb000000000000000ull && u < 0xc000000000000000ull) {
                    vt = (unsigned long long)*(const uintptr_t*)pObject;
                    mg = pObject->GetMagic();
                    mdl = pObject->GetModel();
                }
                Log("[OBJBAD] slot %d obj=%p vptr=%llx magic=%08X model=%d — кадр пропущен (слот не тронут)",
                    (int)i, (void*)pObject, vt, mg, mdl);
            }
            continue;
        }
        if (pObject->IsPendingCreate()) {
            if (nFinishBudget > 0) {
                timespec ts0, ts1;
                clock_gettime(CLOCK_MONOTONIC, &ts0);
                bool bDone = pObject->FinishCreateIfReady();
                clock_gettime(CLOCK_MONOTONIC, &ts1);
                uint64_t ns = (uint64_t)(ts1.tv_sec - ts0.tv_sec) * 1000000000ull
                            + (uint64_t)(ts1.tv_nsec - ts0.tv_nsec);
                nFinishNs += ns;
                if (ns > nFinishMaxNs) nFinishMaxNs = ns;
                // b485: бюджет списываем ТОЛЬКО когда объект реально перестал ждать
                // (создан или слот брошен). Раньше bDone возвращался и для объектов,
                // которые остались pending (нет коллизии / rwObject): каждый такой
                // «едок» съедал 1 из 8 достроек за кадр, и всё, что дальше по слотам,
                // не обрабатывалось НИКОГДА. После b479 (таймаут 10 мин) едоки не
                // отваливаются — сцена входа оставалась пустой навсегда.
                if (bDone && !pObject->IsPendingCreate()) {
                    nFinishBudget--;
                    nFinished++;
                    // Достройка состоялась (или слот брошен): если сущность появилась,
                    // заносим в индекс (b308; для nullptr — no-op).
                    IndexAdd(pObject->m_pEntity, i);
                }
            }
            if (pObject->IsPendingCreate())
                nPendingLeft++;
            continue;
        }

        pObject->Process(fElapsedTime);
    }

    // Прибор: пишем только всплески (b316: порог снижен со 150 до 100 мс —
    // просадка при подходе к мэрии может не дотягивать до 150), не чаще раза в 60 кадров.
    static int s_nLagCooldown = 0;
    if (s_nLagCooldown > 0) s_nLagCooldown--;
    uint32_t dwFrameMs = dwThisTick - s_dwLastTick;
    // b326: позиция игрока — нужна и в [LAG] (где именно был провал кадра:
    // выход из мэрии, вход, или где-то ещё), и в [RCNT] ниже. Один раз на кадр.
    CVector vecMe(0.0f, 0.0f, 0.0f);
    bool bHaveMe = false;
    if (pNetGame && pNetGame->GetPlayerPool())
    {
        CLocalPlayer* pLPMe = pNetGame->GetPlayerPool()->GetLocalPlayer();
        if (pLPMe && pLPMe->GetPlayerPed()) {
            pLPMe->GetPlayerPed()->getPosition(&vecMe);
            bHaveMe = true;
        }
    }
    if (dwFrameMs >= 100 && s_nLagCooldown == 0) {
        s_nLagCooldown = 60;
        Log("[LAG] кадр %u мс; достроено за кадр %d; ждут модель %d; игрок %.1f %.1f %.1f",
            dwFrameMs, 8 - nFinishBudget, nPendingLeft, vecMe.x, vecMe.y, vecMe.z);
    }

    // b316: копим статистику кадров окна (5 с) — среднее, максимум, число
    // медленных кадров, цена достроек. Печатает блок [PERFW] ниже.
    static uint32_t s_nWinFrames = 0;
    static uint64_t s_nWinFrameMs = 0;
    static uint32_t s_nWinMaxMs = 0;
    static uint32_t s_nWinSlow60 = 0;
    static uint32_t s_nWinFinish = 0;
    static uint64_t s_nWinFinishNs = 0;
    static uint64_t s_nWinFinishNsMax = 0;

    s_nWinFrames++;
    s_nWinFrameMs += dwFrameMs;
    if (dwFrameMs > s_nWinMaxMs) s_nWinMaxMs = dwFrameMs;
    if (dwFrameMs >= 60) s_nWinSlow60++;
    s_nWinFinish += nFinished;
    s_nWinFinishNs += nFinishNs;
    if (nFinishMaxNs > s_nWinFinishNsMax) s_nWinFinishNsMax = nFinishMaxNs;

    // ПРИБОР (b302): раз в 5 с печатаем приход CreateObject/DestroyObject.
    // Много «повторов» = сервер пересылает уже созданные объекты, и с b301
    // каждый такой пакет пересоздаёт объект (мигание и пропажи в мэрии).
    static uint32_t s_dwChurnPrint = 0;
    if (s_dwChurnPrint == 0) s_dwChurnPrint = dwThisTick;
    if (dwThisTick - s_dwChurnPrint >= 5000) {
        s_dwChurnPrint = dwThisTick;
        if (g_nObjCreateRpc || g_nObjDestroyRpc)
            Log("[OBJCHURN] за 5с: create %u (повторов %u), destroy %u, дедуп %u; занято %d, ждут %d",
                g_nObjCreateRpc, g_nObjCreateRepeat, g_nObjDestroyRpc, g_nObjDedupSkip, nOccupied, nPendingLeft);

        // b484: ПОЧЕМУ ЖДУТ. После b479 ждущие объекты не выбрасываются 10 мин,
        // и без этого прибора не видно, какая проверка не проходит: модель не
        // загрузилась (2), нет model-info/rwObject (3), нет коллизии (4).
        // Печатаем счётчики и до 12 id моделей в каждой категории.
        if (nPendingLeft > 0)
        {
            int nWhy[10] = {};
            char szM2[176] = "", szM3[176] = "", szM4[176] = "", szM9[176] = "";
            for (OBJECTID i = 0; i < MAX_OBJECTS; i++)
            {
                if (!m_bObjectSlotState[i] || !m_pObjects[i]) continue;
                if (!m_pObjects[i]->IsPendingCreate()) continue;
                const int w = m_pObjects[i]->GetPendingReason();
                if (w < 0 || w > 9) continue;
                nWhy[w]++;
                char* dst = (w == 2) ? szM2 : (w == 3) ? szM3 : (w == 4) ? szM4 : (w == 9) ? szM9 : nullptr;
                if (dst) {
                    const size_t l = strlen(dst);
                    if (l < 150) snprintf(dst + l, sizeof(szM2) - l, " %d", m_pObjects[i]->GetModel());
                }
            }
            Log("[OBJWAIT] ждут %d: модель не загружена=%d%s; rwObject нет=%d%s; коллизии нет=%d%s; прочее=%d%s",
                nPendingLeft, nWhy[2], szM2, nWhy[3], szM3, nWhy[4], szM4, nWhy[9], szM9);
        }

        // ЗАМЕР b303/b316: СВОДКА КАДРА — печатаем всегда (1 строка / 5 с), чтобы
        // видеть просадку в мэрии цифрами: кадр сред/макс, медленные кадры,
        // рендеры на кадр, цена достроек, наши хуки.
        extern uint32_t g_nPerfObjRenders;
        extern uint64_t g_nPerfFindNs, g_nPerfMatNs;
        extern uint64_t g_nPerfDrawNs;      // b346: время внутри CObject::Render
        extern uint32_t g_nPerfDrawCnt;     // b346: число таких вызовов
        extern uint64_t g_nPerfVisEngNs;    // b347: время внутри движковой видимости
        extern uint32_t g_nPerfVisEngCnt;
        extern uint64_t g_nPerfAtomNs;      // b347: время внутри атомарной отрисовки
        extern uint32_t g_nPerfAtomCnt;     // b347: и число вызовов (жив ли хук)
        extern uint64_t g_nPerfSectNs;      // b347: время внутри отрисовки секторов
        extern uint32_t g_nPerfSectCnt;
        extern uint64_t g_nPerfGlEndNs;     // b348: время внутри эмуляции GL (endInternal)
        extern uint32_t g_nPerfGlEndCnt;    // b348: батчей GL за окно
        extern uint32_t g_nPerfGlBeginCnt;  // b348: begin за окно
        extern void* g_rqObj;               // b349: объект RenderQueue (имена команд)
        extern uint32_t g_rqCmdCnt[52];     // b349: вызовы каждой команды
        extern uint64_t g_rqCmdNs[52];      // b349: время каждой команды
        extern uint32_t g_rqAllCnt;         // b349: вызовы переигрывания очереди
        extern uint64_t g_rqAllNs;          // b349: время переигрывания
        if (s_nWinFrames) {
            Log("[PERFW] %u кадров/5с (%.0f к/с), кадр сред %.1f, макс %u мс; >=60мс: %u; рендеров/кадр %.0f; видимость %.0f выз/кадр (наших %.0f, подмен %.0f, bLOD %u); занято %d, ждут %d; достроек %u (сред %.2f, макс %.1f мс); поиск %.1f, материалы %.1f мс/с; наши-дист <30:%u 30-60:%u 60-100:%u 100-150:%u 150-250:%u 250-400:%u 400+:%u; срез мелк %u, сред %u, кр %u; карта %u (мелк срез %u), скип наш %u, карты %u; мульт %.4f, фейд %.2f, far %.0f; UI %.1f мс/с (объекты %.1f, снимки %.1f, мир %.1f, тдравы %.1f, imgui %.1f, макс %u мс)",
                s_nWinFrames, s_nWinFrames / 5.0,
                s_nWinFrames ? (double)s_nWinFrameMs / s_nWinFrames : 0.0,
                s_nWinMaxMs, s_nWinSlow60,
                s_nWinFrames ? (double)g_nPerfObjRenders / s_nWinFrames : 0.0,
                s_nWinFrames ? (double)g_nPerfVisCalls / s_nWinFrames : 0.0,
                s_nWinFrames ? (double)g_nPerfVisOurs / s_nWinFrames : 0.0,
                s_nWinFrames ? (double)g_nPerfVisSwap / s_nWinFrames : 0.0,
                g_nPerfLodCalls,
                nOccupied, nPendingLeft,
                s_nWinFinish,
                s_nWinFinish ? (double)s_nWinFinishNs / s_nWinFinish / 1e6 : 0.0,
                (double)s_nWinFinishNsMax / 1e6,
                g_nPerfFindNs / 5000000.0, g_nPerfMatNs / 5000000.0,
                g_nPerfVisDist[0], g_nPerfVisDist[1], g_nPerfVisDist[2], g_nPerfVisDist[3],
                g_nPerfVisDist[4], g_nPerfVisDist[5], g_nPerfVisDist[6],
                g_nPerfCut[0], g_nPerfCut[1], g_nPerfCut[2],
                g_nPerfMapCalls, g_nPerfMapCut, g_nPerfSkipOurs, g_nPerfSkipMap,
                (double)g_fPerfMultRaw, (double)g_fPerfFadeRaw, (double)g_fPerfFarClip,
                g_nPerfUiNs / 5000000.0,
                g_nPerfUiObjNs / 5000000.0, g_nPerfUiSnapNs / 5000000.0,
                g_nPerfUiWorldNs / 5000000.0, g_nPerfUiDrawNs / 5000000.0,
                g_nPerfUiImGuiNs / 5000000.0,
                g_nPerfUiWorstMs);
        }
        // b346: цена САМОЙ отрисовки объектов (внутри движкового CObject::Render):
        // средняя на вызов и суммарные мс/с. При renders=0 вызовов нет — строки нет.
        if (g_nPerfDrawCnt)
            Log("[DRAW] отрисовка CObject: %u вызовов за 5с, сред %.0f мкс, всего %.1f мс/с",
                g_nPerfDrawCnt,
                g_nPerfDrawCnt ? (double)g_nPerfDrawNs / g_nPerfDrawCnt / 1000.0 : 0.0,
                (double)g_nPerfDrawNs / 5000000.0);
        // b347: цена движковой проверки видимости (весь «обход мира» за кадр).
        if (g_nPerfVisEngCnt)
            Log("[VIS] движковая видимость: %u вызовов за 5с, сред %.1f мкс, всего %.1f мс/с",
                g_nPerfVisEngCnt,
                (double)g_nPerfVisEngNs / g_nPerfVisEngCnt / 1000.0,
                (double)g_nPerfVisEngNs / 5000000.0);
        // b347: атомики и секторы — вызовы и время внутри (проверка живых хуков b346).
        if (g_nPerfAtomCnt || g_nPerfSectCnt)
            Log("[ATOM] атомики: %u выз, %.1f мс/с; секторы: %u выз, %.1f мс/с",
                g_nPerfAtomCnt, (double)g_nPerfAtomNs / 5000000.0,
                g_nPerfSectCnt, (double)g_nPerfSectNs / 5000000.0);
        // b348: весь immediate-mode конвейер GL — батчи и время внутри.
        if (g_nPerfGlEndCnt || g_nPerfGlBeginCnt)
            Log("[GL] эмуляция GL: begin %u, endInternal %u за 5с, внутри end %.1f мс/с (сред %.1f мкс)",
                g_nPerfGlBeginCnt, g_nPerfGlEndCnt,
                (double)g_nPerfGlEndNs / 5000000.0,
                g_nPerfGlEndCnt ? (double)g_nPerfGlEndNs / g_nPerfGlEndCnt / 1000.0 : 0.0);
        // b349/b350: переигрывание очереди команд (рендер-поток) + топ-16 команд по времени.
        if (g_rqAllCnt)
        {
            Log("[RQ] переигрывание очереди: %u раз за 5с, всего %.1f мс/с (сред %.2f мс/раз)",
                g_rqAllCnt, (double)g_rqAllNs / 5000000.0,
                (double)g_rqAllNs / g_rqAllCnt / 1e6);
            uint32_t done[16];
            for (int k = 0; k < 16; k++) done[k] = 0xFFFFFFFFu;
            for (int k = 0; k < 16; k++)
            {
                int best = -1;
                for (int i = 0; i < 52; i++)
                {
                    bool used = false;
                    for (int j = 0; j < k; j++) if (done[j] == (uint32_t)i) used = true;
                    if (used) continue;
                    if (best < 0 || g_rqCmdNs[i] > g_rqCmdNs[best]) best = i;
                }
                if (best < 0 || g_rqCmdNs[best] == 0) break;
                done[k] = (uint32_t)best;
                const char* name = g_rqObj ? ((const char**)g_rqObj)[78 + best] : "?";
                Log("[RQ]   %s: %u выз за 5с, всего %.1f мс/с (сред %.1f мкс)",
                    name, g_rqCmdCnt[best], (double)g_rqCmdNs[best] / 5000000.0,
                    g_rqCmdCnt[best] ? (double)g_rqCmdNs[best] / g_rqCmdCnt[best] / 1000.0 : 0.0);
            }
        }
        // b350: переключения контекста потоков (по имени в /proc/self/task) — прямая
        // мера futex-пинг-понга замка очереди. GameThread* — сумма обоих потоков игры.
        {
            static unsigned long long s_prevRQ = 0, s_prevGT = 0;
            unsigned long long rq = 0, gt = 0;
            DIR* d = opendir("/proc/self/task");
            if (d) {
                struct dirent* e;
                while ((e = readdir(d))) {
                    if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
                    char path[64]; snprintf(path, sizeof path, "/proc/self/task/%s/status", e->d_name);
                    FILE* f = fopen(path, "r");
                    if (!f) continue;
                    char line[256]; bool isRQ = false, isGT = false; unsigned long long vol = 0, nvol = 0;
                    while (fgets(line, sizeof line, f)) {
                        if (!strncmp(line, "Name:", 5)) { isRQ = strstr(line, "RenderQueue") != nullptr; isGT = strstr(line, "GameThread") != nullptr; }
                        else if (!strncmp(line, "voluntary_ctxt_switches:", 24)) vol = strtoull(line + 24, nullptr, 10);
                        else if (!strncmp(line, "nonvoluntary_ctxt_switches:", 27)) nvol = strtoull(line + 27, nullptr, 10);
                    }
                    fclose(f);
                    if (isRQ) rq += vol + nvol;
                    if (isGT) gt += vol + nvol;
                }
                closedir(d);
            }
            if (rq || gt) {
                Log("[CTX] переключений контекста за 5с: рендер %llu, игра %llu",
                    rq - s_prevRQ, gt - s_prevGT);
                s_prevRQ = rq; s_prevGT = gt;
            }
        }
        g_nPerfObjRenders = 0;
        g_nPerfDrawNs = 0;
        g_nPerfDrawCnt = 0;
        g_nPerfVisEngNs = 0;
        g_nPerfVisEngCnt = 0;
        g_nPerfAtomNs = 0;
        g_nPerfAtomCnt = 0;
        g_nPerfSectNs = 0;
        g_nPerfSectCnt = 0;
        g_nPerfGlEndNs = 0;
        g_nPerfGlEndCnt = 0;
        g_nPerfGlBeginCnt = 0;
        g_rqAllCnt = 0;
        g_rqAllNs = 0;
        for (int i = 0; i < 52; i++) { g_rqCmdCnt[i] = 0; g_rqCmdNs[i] = 0; }
        g_nPerfFindNs = 0;
        g_nPerfMatNs = 0;
        g_nPerfVisCalls = 0;
        g_nPerfVisOurs = 0;
        g_nPerfVisSwap = 0;
        for (int i = 0; i < 7; i++) g_nPerfVisDist[i] = 0;
        for (int i = 0; i < 3; i++) g_nPerfCut[i] = 0;
        g_nPerfMapCalls = 0;
        g_nPerfMapCut = 0;
        g_nPerfSkipOurs = 0;
        g_nPerfSkipMap = 0;
        g_nPerfLodCalls = 0;
        g_nPerfUiNs = 0;
        g_nPerfUiWorstMs = 0;
        g_nPerfUiObjNs = 0;    // b341: разбивка UI
        g_nPerfUiSnapNs = 0;
        g_nPerfUiWorldNs = 0;
        g_nPerfUiDrawNs = 0;
        g_nPerfUiImGuiNs = 0;
        s_nWinFrames = 0;
        s_nWinFrameMs = 0;
        s_nWinMaxMs = 0;
        s_nWinSlow60 = 0;
        s_nWinFinish = 0;
        s_nWinFinishNs = 0;
        s_nWinFinishNsMax = 0;

        g_nObjCreateRpc = 0;
        g_nObjCreateRepeat = 0;
        g_nObjDestroyRpc = 0;
        g_nObjDedupSkip = 0;

        // ДАМП ПУЛА (b321): файл-триггер /storage/emulated/0/GTA/SAMP/dbg_dump.txt
        // (кладёт adb push, пока игрок стоит на месте). Пока он лежит, раз в 10 с
        // пишем obj_dump.txt — все наши объекты в радиусе 80 м от игрока: индекс,
        // модель, позиция, серверная dd, указатели сущности и геометрии
        // (m_pRwObject). Ответ на «у них флаг висит, у нас нет»: приходит ли
        // объект от сервера (строка в дампе) и есть ли у него меш (rw != null).
        static uint32_t s_dwLastDumpTick = 0;
        if (dwThisTick - s_dwLastDumpTick >= 10000 &&
            access("/storage/emulated/0/GTA/SAMP/dbg_dump.txt", F_OK) == 0)
        {
            s_dwLastDumpTick = dwThisTick;

            CVector vecMe(0.0f, 0.0f, 0.0f);
            CPlayerPed* pMePed = nullptr;
            if (pNetGame && pNetGame->GetPlayerPool())
            {
                CLocalPlayer* pLP = pNetGame->GetPlayerPool()->GetLocalPlayer();
                if (pLP) pMePed = pLP->GetPlayerPed();
            }
            if (pMePed) pMePed->getPosition(&vecMe);

            FILE* pDump = fopen("/storage/emulated/0/GTA/SAMP/obj_dump.txt", "w");
            if (pDump)
            {
                fprintf(pDump, "# b321 dump: занято %d, ждут %d; игрок %.1f %.1f %.1f\n",
                        nOccupied, nPendingLeft, vecMe.x, vecMe.y, vecMe.z);

                int nNear = 0;
                for (OBJECTID i = 0; i < MAX_OBJECTS; i++)
                {
                    if (!m_bObjectSlotState[i]) continue;
                    CObject* pO = m_pObjects[i];
                    if (!pO) continue;

                    float dx = pO->m_vecPos.x - vecMe.x;
                    float dy = pO->m_vecPos.y - vecMe.y;
                    float dz = pO->m_vecPos.z - vecMe.z;
                    if (dx * dx + dy * dy + dz * dz > 80.0f * 80.0f) continue;

                    nNear++;
                    void* pRw = pO->m_pEntity ? (void*)pO->m_pEntity->m_pRwObject : nullptr;
                    fprintf(pDump, "%d; model %d; pos %.1f %.1f %.1f; dd %.1f; pending %d; att o%u v%u; ent %p; rw %p\n",
                            (int)i, pO->GetModel(),
                            pO->m_vecPos.x, pO->m_vecPos.y, pO->m_vecPos.z,
                            (double)pO->m_fObjectDD, pO->IsPendingCreate() ? 1 : 0,
                            (unsigned)pO->m_AttachedObjectID, (unsigned)pO->m_AttachedVehicleID,
                            (void*)pO->m_pEntity, pRw);
                }
                fprintf(pDump, "# рядом (<=80 м): %d\n", nNear);
                fclose(pDump);
                Log("[OBJDUMP] obj_dump.txt: занято %d, рядом %d", nOccupied, nNear);
            }
            else
            {
                Log("[OBJDUMP] не открылся obj_dump.txt (нет прав на запись?)");
            }
        }
    }

    // b326: ПРИБОР [RCNT] — раз в секунду, пока игрок в мэрии (z 1400..1600):
    // сколько раз за секунду ОТРИСОВАЛСЯ каждый объект рядом с игроком (<=25 м),
    // и куда в этот момент смотрела камера (fr=). Объект, «пропадающий» при
    // плохом угле, покажет счётчик 0 (движковый cull) — а если счётчики полные,
    // значит стена рисуется, но другим состоянием (см. [VISCHG]/[GEOCHG]).
    // Строка [MAYF] — ОБЩИЕ поля моделей рядом стоящих объектов (f24/f2C):
    // их изменение при полных счётчиках = мерцание от общих полей модели.
    static uint32_t s_dwRcntTick = 0;
    if (dwThisTick - s_dwRcntTick >= 1000)
    {
        s_dwRcntTick = dwThisTick;

        if (bHaveMe && vecMe.z > 1400.0f && vecMe.z < 1600.0f)
        {
            static int s_nRcntLogged = 0;
            if (s_nRcntLogged < 1500)
            {
                s_nRcntLogged++;
                CCam& camAct = CCamera::GetActiveCamera();
                char szLine[1400];
                int nOff = snprintf(szLine, sizeof(szLine), "[RCNT] fr=%.2f %.2f %.2f |",
                    camAct.Front.x, camAct.Front.y, camAct.Front.z);

                int nNear = 0;
                for (OBJECTID i = 0; i < MAX_OBJECTS && nOff < (int)sizeof(szLine) - 32; i++)
                {
                    if (!m_bObjectSlotState[i]) continue;
                    CObject* pO = m_pObjects[i];
                    if (!pO) continue;
                    float dx = pO->m_vecPos.x - vecMe.x;
                    float dy = pO->m_vecPos.y - vecMe.y;
                    float dz = pO->m_vecPos.z - vecMe.z;
                    if (dx * dx + dy * dy + dz * dz > 25.0f * 25.0f) continue;
                    nNear++;
                    nOff += snprintf(szLine + nOff, sizeof(szLine) - nOff, " %d=%u",
                        (int)i, (unsigned)g_nObjRenderCnt[i]);
                }
                snprintf(szLine + nOff, sizeof(szLine) - nOff, " | рядом %d", nNear);
                Log("%s", szLine);

                int nModels = 0;
                int aModels[20];
                nOff = snprintf(szLine, sizeof(szLine), "[MAYF]");
                for (OBJECTID i = 0; i < MAX_OBJECTS && nOff < (int)sizeof(szLine) - 48; i++)
                {
                    if (!m_bObjectSlotState[i]) continue;
                    CObject* pO = m_pObjects[i];
                    if (!pO) continue;
                    float dx = pO->m_vecPos.x - vecMe.x;
                    float dy = pO->m_vecPos.y - vecMe.y;
                    float dz = pO->m_vecPos.z - vecMe.z;
                    if (dx * dx + dy * dy + dz * dz > 25.0f * 25.0f) continue;
                    const int m = pO->GetModel();
                    bool bSeen = false;
                    for (int k = 0; k < nModels; k++)
                        if (aModels[k] == m) { bSeen = true; break; }
                    if (bSeen || nModels >= 20) continue;
                    aModels[nModels++] = m;
                    CBaseModelInfo* pInfoF = CModelInfo::GetModelInfo(m);
                    if (!pInfoF) continue;
                    nOff += snprintf(szLine + nOff, sizeof(szLine) - nOff, " m%d=%08X/%08X",
                        m, *(uint32_t*)((char*)pInfoF + 0x24), *(uint32_t*)((char*)pInfoF + 0x2C));
                }
                Log("%s", szLine);
            }

            // ── b327: [DUPGRP] — группы «одна модель в одной точке» ─────────
            {
                s_nDupGroups = 0;
                for (OBJECTID i = 0; i < MAX_OBJECTS; i++) s_nDupGroupOf[i] = -1;
                OBJECTID aLive[MAX_OBJECTS];
                int nLive = 0;
                for (OBJECTID i = 0; i < MAX_OBJECTS; i++)
                    if (m_bObjectSlotState[i] && m_pObjects[i]) aLive[nLive++] = i;

                for (int a = 0; a < nLive && s_nDupGroups < 64; a++)
                {
                    const OBJECTID ia = aLive[a];
                    if (s_nDupGroupOf[ia] >= 0) continue;
                    CObject* pA = m_pObjects[ia];
                    const int mA = pA->GetModel();
                    int aMem[16]; int nMem = 0;
                    for (int b = a + 1; b < nLive && nMem < 16; b++)
                    {
                        const OBJECTID ib = aLive[b];
                        if (s_nDupGroupOf[ib] >= 0) continue;
                        CObject* pB = m_pObjects[ib];
                        if (pB->GetModel() != mA) continue;
                        const float dx = pB->m_vecPos.x - pA->m_vecPos.x;
                        const float dy = pB->m_vecPos.y - pA->m_vecPos.y;
                        const float dz = pB->m_vecPos.z - pA->m_vecPos.z;
                        if (dx * dx + dy * dy + dz * dz > 0.09f) continue;   // 0.3 м
                        aMem[nMem++] = (int)ib;
                    }
                    if (nMem == 0) continue;

                    const int g = s_nDupGroups++;
                    s_nDupGroupOf[ia] = g;
                    for (int k = 0; k < nMem; k++) s_nDupGroupOf[aMem[k]] = g;
                    s_nDupModel[g] = mA;
                    s_fDupPos[g][0] = pA->m_vecPos.x;
                    s_fDupPos[g][1] = pA->m_vecPos.y;
                    s_fDupPos[g][2] = pA->m_vecPos.z;

                    // b328: ключ группы — ЯКОРЬ. Сменился якорь => это уже другая
                    // группа в этом слоте индекса: сбрасываем строки (иначе в
                    // [DUPDRAW] попадёт склейка состава старой и новой групп).
                    if (!s_bDupAnchorInit)
                    {
                        s_bDupAnchorInit = true;
                        for (int k = 0; k < 64; k++) s_nDupAnchor[k] = -1;
                    }
                    if (s_nDupAnchor[g] != (int)ia)
                    {
                        s_nDupAnchor[g] = (int)ia;
                        s_szDupPrev[g][0] = 0;
                        s_szDupCur[g][0] = 0;
                        s_szDupSig[g][0] = 0;
                    }

                    // состав — строкой: печатаем ТОЛЬКО когда он изменился
                    char szSig[200]; char szTn[36];
                    int nS = snprintf(szSig, sizeof(szSig), "%d@%.2f,%.2f,%.2f '%s'",
                        (int)ia, pA->m_vecPos.x, pA->m_vecPos.y, pA->m_vecPos.z,
                        DupTexName(pA, szTn));
                    for (int k = 0; k < nMem && nS < (int)sizeof(szSig) - 48; k++)
                    {
                        CObject* pM = m_pObjects[aMem[k]];
                        nS += snprintf(szSig + nS, sizeof(szSig) - nS, " %d@%.2f,%.2f,%.2f '%s'",
                            aMem[k], pM->m_vecPos.x, pM->m_vecPos.y, pM->m_vecPos.z,
                            DupTexName(pM, szTn));
                    }
                    if (strcmp(szSig, s_szDupSig[g]) != 0)
                    {
                        snprintf(s_szDupSig[g], sizeof(s_szDupSig[g]), "%s", szSig);
                        if (s_nDupLogged < 400)
                        {
                            s_nDupLogged++;
                            Log("[DUPGRP] m=%d %s", mA, szSig);
                        }
                    }
                }
            }

            // ── b338: [SCR] — ЧТО игрок реально видит и ГДЕ это на экране ────
            // [LOOK] (b327) брал конус 15° и 6 объектов в порядке ID — чёрные
            // двери/столбы у КРАЯ кадра в него не попадали. [SCR] метит весь
            // экран: проекция центра каждого объекта зоны мэрии в пиксели
            // (K=1620 для 2400x1080 ≈ hfov 73°, центр 1200x540), печатает
            // id/модель/позицию/флаги(L,N,P — биты 0x20/0x10/0x08)/pl/дистанцию.
            // По логу однозначно видно, какой объект лежит в чёрной области
            // кадра. Кольцо ключей (модель, клетка 128 px) гасит повторы.
            {
                extern int ObjMatPreLitLumPublic(RpGeometry* pGeometry);
                CCamera* pCamS = reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);
                const CVector vecCamS = pCamS->m_mCameraMatrix.m_pos;
                const float cx = vecCamS.x, cy = vecCamS.y, cz = vecCamS.z;
                CCam& camS = CCamera::GetActiveCamera();
                float fx = camS.Front.x, fy = camS.Front.y, fz = camS.Front.z;
                const float fl = sqrtf(fx * fx + fy * fy + fz * fz);
                if (fl > 0.001f)
                {
                    fx /= fl; fy /= fl; fz /= fl;
                    // right = (fy,-fx,0)/|..|; up = right × front
                    float rx_, ry_;
                    const float rl = sqrtf(fy * fy + fx * fx);
                    if (rl > 0.001f) { rx_ = fy / rl; ry_ = -fx / rl; }
                    else { rx_ = 1.0f; ry_ = 0.0f; }
                    const float ux = ry_ * fz;
                    const float uy = -rx_ * fz;
                    const float uz = rx_ * fy - ry_ * fx;

                    static int s_aScrKey[512];
                    static int s_nScrKey = 0;
                    static int s_nScrLogged = 0;
                    char szSc[1000];
                    int nS = 0;
                    int nHit = 0;
                    for (OBJECTID i = 0; i < MAX_OBJECTS && nHit < 24 && nS < (int)sizeof(szSc) - 130; i++)
                    {
                        if (!m_bObjectSlotState[i]) continue;
                        CObject* pO = m_pObjects[i];
                        if (!pO) continue;
                        if (pO->m_vecPos.z < 1400.0f || pO->m_vecPos.z > 1700.0f) continue;
                        const float dx = pO->m_vecPos.x - cx;
                        const float dy = pO->m_vecPos.y - cy;
                        const float dz = pO->m_vecPos.z - cz;
                        const float df = dx * fx + dy * fy + dz * fz;
                        if (df < 3.0f) continue;                 // за спиной/вплотную
                        const float d2 = dx * dx + dy * dy + dz * dz;
                        if (d2 > 3600.0f) continue;              // 60 м
                        const float sxr = (dx * rx_ + dy * ry_) / df;
                        const float syr = (dx * ux + dy * uy + dz * uz) / df;
                        if (sxr < -1.7f || sxr > 1.7f || syr < -1.7f || syr > 1.7f) continue;
                        const int sx = 1200 + (int)(sxr * 1620.0f);
                        const int sy = 540 - (int)(syr * 1620.0f);

                        const int key = (pO->GetModel() & 0xFFFF) | ((sx >> 7) << 16) | ((sy >> 7) << 24);
                        bool bNew = true;
                        for (int k = s_nScrKey - 1; k >= 0; k--)
                            if (s_aScrKey[k] == key) { bNew = false; break; }
                        if (!bNew) continue;
                        if (s_nScrKey < 512) s_aScrKey[s_nScrKey++] = key;
                        if (s_nScrLogged >= 900) continue;
                        s_nScrLogged++;

                        int flG = -1, plG = -1;
                        RwObject* rwS = pO->m_pEntity ? (RwObject*)pO->m_pEntity->m_pRwObject : nullptr;
                        if (rwS && rwS->type == 1 && ((RpAtomic*)rwS)->geometry)
                        {
                            RpGeometry* pGeoS = ((RpAtomic*)rwS)->geometry;
                            flG = (int)pGeoS->flags;
                            plG = ObjMatPreLitLumPublic(pGeoS);
                        }
                        nHit++;
                        nS += snprintf(szSc + nS, sizeof(szSc) - nS,
                            " %d m%d@%.0f,%.0f,%.0f sc=%d,%d fl=%X pl=%d d=%.0f",
                            (int)i, pO->GetModel(), pO->m_vecPos.x, pO->m_vecPos.y, pO->m_vecPos.z,
                            sx, sy, flG, plG, sqrtf(d2));
                    }
                    if (nHit)
                        Log("[SCR] cam=%.1f %.1f %.1f fr=%.2f %.2f %.2f |%s",
                            cx, cy, cz, fx, fy, fz, szSc);
                }
            }

            // ── b327: [TEXCHK] — живость текстуры-подмены ────────────────────
            // Раз в секунду по объектам в 30 м: указатель текстуры, её растр,
            // refCount и имя. Печатаем ТОЛЬКО изменения: если при повороте
            // камеры у стены меняется указатель/имя/растр — структуру текстуры
            // переиспользовал стриминг (гипотеза H3), это и есть «стена сменила
            // текстуру», без всякой видимости.
            {
                struct TexSnap { uintptr_t pTex; uintptr_t pRaster; int nRef; char szName[32]; };
                static TexSnap s_aSnap[MAX_OBJECTS];
                static bool s_bSnapValid[MAX_OBJECTS];
                for (OBJECTID i = 0; i < MAX_OBJECTS && s_nTexChkLogged < 400; i++)
                {
                    if (!m_bObjectSlotState[i]) continue;
                    CObject* pO = m_pObjects[i];
                    if (!pO) continue;
                    float dx = pO->m_vecPos.x - vecMe.x;
                    float dy = pO->m_vecPos.y - vecMe.y;
                    float dz = pO->m_vecPos.z - vecMe.z;
                    if (dx * dx + dy * dy + dz * dz > 30.0f * 30.0f) continue;

                    uintptr_t pT = 0;
                    for (int k = 0; k < 16; k++)
                        if (pO->m_MaterialTexture[k] >= 0x10000000) { pT = pO->m_MaterialTexture[k]; break; }

                    TexSnap now;
                    now.pTex = pT; now.pRaster = 0; now.nRef = 0; now.szName[0] = 0;
                    if (pT)
                    {
                        now.pRaster = *(uintptr_t*)(pT + 0x00);
                        now.nRef = *(int*)(pT + 0x64);
                        memcpy(now.szName, (const void*)(pT + 0x20), 31);
                        now.szName[31] = 0;
                        // страж: имя обязано быть печатным (иначе это мусор,
                        // а не RwTexture — не пишем его в лог)
                        bool bAscii = (now.szName[0] != 0);
                        for (int c = 0; c < 31 && now.szName[c]; c++)
                            if ((unsigned char)now.szName[c] < 0x20 || (unsigned char)now.szName[c] > 0x7E) { bAscii = false; break; }
                        if (!bAscii) continue;
                    }

                    TexSnap& old = s_aSnap[i];
                    if (s_bSnapValid[i] &&
                        (old.pTex != now.pTex || old.pRaster != now.pRaster ||
                         old.nRef != now.nRef || strcmp(old.szName, now.szName) != 0))
                    {
                        s_nTexChkLogged++;
                        Log("[TEXCHK] id=%d m=%d tex=%p->%p rast=%p->%p ref=%d->%d '%s'->'%s'",
                            (int)i, pO->GetModel(),
                            (void*)old.pTex, (void*)now.pTex,
                            (void*)old.pRaster, (void*)now.pRaster,
                            old.nRef, now.nRef, old.szName, now.szName);
                    }
                    old = now;
                    s_bSnapValid[i] = true;
                }
            }
        }
        else
        {
            // не мэрия — групп двойников нет (хук перестаёт копить порядок)
            s_nDupGroups = 0;
        }

        for (OBJECTID i = 0; i < MAX_OBJECTS; i++) g_nObjRenderCnt[i] = 0;
    }

    // b327: граница кадра — сравнить порядок отрисовки двойников с прошлым кадром
    DupDrawFlush();

    s_dwLastTick = dwThisTick;
}

// b308: O(1)-поиск вместо линейного перебора 1000 слотов (в мэрии перебор стоил
// 101–113 мс/с — см. комментарий в objectpool.h). Открытая адресация, обратный
// сдвиг при удалении; m_pKey == nullptr — пустой слот.
void CObjectPool::IndexAdd(CPhysical* pKey, OBJECTID ObjectID)
{
    if (!pKey) return;

    uint32_t i = IndexHash(pKey) & (OBJ_INDEX_SIZE - 1);
    while (m_objIndex[i].m_pKey && m_objIndex[i].m_pKey != pKey)
        i = (i + 1) & (OBJ_INDEX_SIZE - 1);

    m_objIndex[i].m_pKey = pKey;
    m_objIndex[i].m_nID = ObjectID;
}

void CObjectPool::IndexRemove(CPhysical* pKey)
{
    if (!pKey) return;

    const uint32_t MASK = OBJ_INDEX_SIZE - 1;
    uint32_t i = IndexHash(pKey) & MASK;
    while (m_objIndex[i].m_pKey && m_objIndex[i].m_pKey != pKey)
        i = (i + 1) & MASK;
    if (!m_objIndex[i].m_pKey) return;	// не нашли — чистить нечего

    m_objIndex[i].m_pKey = nullptr;
    m_objIndex[i].m_nID = INVALID_OBJECT_ID;

    // Обратный сдвиг: элементы, чья цепочка проб обрывается дырой, подтягиваем.
    uint32_t j = i;
    for (;;) {
        j = (j + 1) & MASK;
        CPhysical* k = m_objIndex[j].m_pKey;
        if (!k) break;

        uint32_t hk = IndexHash(k) & MASK;
        // Путь элемента k от его домашнего слота hk до j пересекает дыру i?
        bool bMustMove = (j > i) ? (hk <= i || hk > j) : (hk <= i && hk > j);
        if (bMustMove) {
            m_objIndex[i] = m_objIndex[j];
            m_objIndex[j].m_pKey = nullptr;
            m_objIndex[j].m_nID = INVALID_OBJECT_ID;
            i = j;
        }
    }
}

CObject* CObjectPool::FindObjectFromGtaPtr(CPhysical* pGtaObject)
{
    OBJECTID ObjectID = FindIDFromGtaPtr(pGtaObject);
    if (ObjectID != INVALID_OBJECT_ID)
        return m_pObjects[ObjectID];

    return nullptr;
}

OBJECTID CObjectPool::FindIDFromGtaPtr(CPhysical* pGtaObject)
{
    if (!pGtaObject) return INVALID_OBJECT_ID;

    const uint32_t MASK = OBJ_INDEX_SIZE - 1;
    uint32_t i = IndexHash(pGtaObject) & MASK;

    while (m_objIndex[i].m_pKey) {
        if (m_objIndex[i].m_pKey == pGtaObject) {
            OBJECTID ObjectID = m_objIndex[i].m_nID;
            // Страховка: запись могла протухнуть (указатель движка переиспользован).
            // Сверяем с живым объектом — при промахе ведём себя как «не найден».
            CObject* pObject = m_pObjects[ObjectID];
            if (pObject && pObject->m_pEntity == pGtaObject)
                return ObjectID;
            return INVALID_OBJECT_ID;
        }
        i = (i + 1) & MASK;
    }

    return INVALID_OBJECT_ID;
}

void CObjectPool::ProcessMaterialText()
{
    // b341: очередь вместо полного скана. Раньше каждый кадр перебирались ВСЕ
    // MAX_OBJECTS слотов, и у каждого занятого объекта — 16 материалов. Теперь
    // разбираем только список «есть текст, нет текстуры» (обычно пустой):
    // SetMaterialText кладёт id сюда через MarkMaterialTextDirty().
    for (int k = 0; k < m_nMatTextDirty; )
    {
        const OBJECTID ObjectID = m_anMatTextDirty[k];

        // Слот умер (Delete) — выкинуть из очереди.
        if (!m_bObjectSlotState[ObjectID] || !m_pObjects[ObjectID])
        {
            m_abMatTextQueued[ObjectID] = false;
            m_anMatTextDirty[k] = m_anMatTextDirty[--m_nMatTextDirty];
            continue;
        }

        CObject* pObject = m_pObjects[ObjectID];
        pObject->ProcessMaterialText();

        // Текст сгенерирован (или 4-я попытка сдалась и слот обнулён) — готово.
        if (pObject->NeedsMaterialText())
        {
            k++;
            continue;
        }

        m_abMatTextQueued[ObjectID] = false;
        m_anMatTextDirty[k] = m_anMatTextDirty[--m_nMatTextDirty];
    }
}

void CObjectPool::MarkMaterialTextDirty(OBJECTID ObjectID)
{
    if (ObjectID >= MAX_OBJECTS) return;
    if (m_abMatTextQueued[ObjectID]) return;   // уже в очереди
    if (m_nMatTextDirty >= MAX_OBJECTS) return; // страховка (недостижимо: флаг выше)
    m_abMatTextQueued[ObjectID] = true;
    m_anMatTextDirty[m_nMatTextDirty++] = ObjectID;
}