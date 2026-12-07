#include "../main.h"
#include "game.h"
#include "../net/netgame.h"

#include "RW/RenderWare.h"
#include "Streaming.h"
#include "../vendor/armhook/patch.h"
#include "Timer.h"
#include "game/Models/ModelInfo.h"
#include "Collision/ColStore.h"

#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>

extern CGame* pGame;
extern CNetGame* pNetGame;
extern MaterialTextGenerator* pMaterialTextGenerator;

// Колл-гард гоняется каждый кадр (пул повторяет CreateObject для несозданных
// объектов), поэтому лог ограничиваем: одна строка на модель раз в ~5 секунд.
static void LogColThrottled(const char* szFmt, int iModel, int a1 = 0)
{
	static int nLastModel = -1;
	static uint32_t nLastFrame = 0;
	uint32_t nFrame = CTimer::GetFrameCounter();
	if (iModel != nLastModel || nFrame - nLastFrame > 300) {
		nLastModel = iModel;
		nLastFrame = nFrame;
		Log(szFmt, iModel, a1);
	}
}

// b441: ШТАТНАЯ ЗАГРУЗКА КОЛЛИЗИЙ КАСТОМНЫХ МОДЕЛЕЙ (SAMPCOL.IMG).
// Полный рекурсивный разбор движка (наш 2.11 и sampunity 2.10) показал:
//   CColStore::LoadAllCollision → CStreaming::RequestModel(25000+слот, 0x10) →
//   LoadAllRequestedModels → CStreaming::ProcessLoadingChannel →
//   CColStore::LoadCol → CFileLoader::LoadCollisionFileFirstTime →
//   IncludeModelIndex + CBaseModelInfo::SetColModel(..., true) + addCacheCol.
// Модель 25252 (слот AllSAMPCOLs) движок регистрирует сам: SAMPCOL.IMG стоит
// в InitImageList, его каталог разбирает CStreaming::LoadCdDirectory, оттуда
// cdPosn/cdSize и индекс образа (ms_aInfoForModel[model].field7).
// Наша задача — один раз штатно попросить слот и не дать движку освободить
// данные: SetColModel(..., true) ставит бит 0x80 «владение коллизией», и только
// по нему CColStore::RemoveCol освобождает CColModel (7 указателей CCollisionData),
// а LoadCollisionFile перечитывает файл. Снимаем бит 0x80 у моделей слота —
// данные .col остаются в памяти навсегда, выгрузка слота их не трогает.
// Прошлые вылеты b424-b439: наш разбор шёл мимо штатного окна CColAccel, и
// free() в CColModel::RemoveCollisionVolumes получал мусорные указатели.
// Теперь .col разбирает сам движок — кэш коллизий не портится.
static int  s_nSampColSlot = -1;   // слот AllSAMPCOLs (последний занятый)
static int  s_nSampColState = 0;   // 0 — не загружен, 1 — загружен и пришпилен
static int  s_nSampColAttempts = 0;
static uint32_t s_nSampColLastAttemptFrame = 0;
static uint32_t s_nSampColLastStripFrame = 0;

// Обход моделей, которым прикреплена коллизия нашего слота. Сырые смещения
// движка (сверены с дизасмом SetColModel 0x53067C): модель +48 = CColModel*,
// CColModel +40 = номер слота, модель +44 = слово флагов (бит 0x80 = владение).
static int SampColScan(bool bStripOwnership, int32_t colSlot)
{
    // b443: движок ходит в ms_modelInfoPtrs ЧЕРЕЗ GOT (0x8373A8), который наш
    // injectHooks перезаписывает на НАШ массив CModelInfo::ms_modelInfoPtrs
    // (ModelInfo.cpp: CHook::Write(0x8373A8, &ms_modelInfoPtrs)). Внутренний
    // массив движка 0xBD6D68 после этого пуст — читать его бессмысленно.
    CBaseModelInfo** ppModelInfo = CModelInfo::ms_modelInfoPtrs;
    int n = 0;
    for (int i = 0; i < CModelInfo::NUM_MODEL_INFOS; i++) {
        uint8_t* pModelInfo = (uint8_t*)ppModelInfo[i];
        if (!pModelInfo) continue;
        uint8_t* pColModel = *(uint8_t**)(pModelInfo + 48);
        if (!pColModel || pColModel[40] != (uint8_t)colSlot) continue;
        if (bStripOwnership) {
            uint16_t* pFlags = (uint16_t*)(pModelInfo + 44);
            if (*pFlags & 0x80) {
                *pFlags &= 0xFF7F;   // как CBaseModelInfo::SetColModel(..., false)
                n++;
            }
        } else {
            n++;
        }
    }
    return n;
}

// b447: не даём движку выгружать псевдо-модель слота кастомных коллизий.
// CStreaming::Update → CColStore::LoadCollision при смене зоны зовёт
// RemoveModel(25000+слот) для всех «ненужных» слотов, включая наш. После
// выгрузки наш Ensure тут же просил слот заново, и движок заново разбирал
// .col (3.3 МБ) на игровом потоке — отсюда периодические просадки 60→20 к/с.
// С пропуском RemoveModel слот остаётся загруженным навсегда, повторных
// разборов нет.
static void (*s_pRemoveModelOrig)(int) = nullptr;
static void RemoveModel_SampCol_hook(int iModel)
{
    if (s_nSampColSlot >= 0 && iModel == 25000 + s_nSampColSlot) {
        static int s_nSkipLog = 0;
        if (s_nSkipLog < 20) {
            s_nSkipLog++;
            Log("[SAMPCOL] RemoveModel(%d) пропущен — слот коллизий держим загруженным", iModel);
        }
        return;
    }
    if (s_pRemoveModelOrig) s_pRemoveModelOrig(iModel);
}

void InstallSampColRemoveModelHook()
{
    CHook::InlineHook(g_libGTASA + 0x3AE4EC, &RemoveModel_SampCol_hook, &s_pRemoveModelOrig);
    Log("[SAMPCOL] хук RemoveModel установлен");
}

// b458: БЕЗОПАСНАЯ ЗАМЕНА CColModel::RemoveCollisionVolumes (вход 0x3C10DC).
// Движок освобождает 4 malloc-указателя (+0x20/+0x28/+0x40/+0x48) и 7 полей
// colData, не проверяя их. При входе в мэрию один из них — мусор, и free()
// роняет игру «Pointer tag truncated» (сессии 50/52/56; было и до наших
// коллизий). Inline-хук тут НЕЛЬЗЯ: пролог начинается с CBZ (PC-относительный
// переход), трамплин ломается (b456). CHook::Redirect ставит прямой прыжок на
// вход функции, поэтому заменяем её целиком — логика 1:1 из дизасма 0x3C10DC,
// но каждый указатель проверяется: битый — в лог и обнуляется (утечка лучше
// падения). Раскладка: colData=[+0x30], флаги=[+0x29]; бит 0x02 = colData из
// CMemoryMgr (Free), иначе operator delete + CCollisionData::
// RemoveCollisionVolumes (0x3C04E4); бит 0x04 = 4 malloc-поля.
static bool ColPtrLooksOk(uint64_t v)
{
    if (v == 0) return true;   // null движок пропускает сам
    const uint64_t a = v & 0x0000FFFFFFFFFFFFull;
    // b526 (16.11.2026): ASLR кладёт libGame/libsamp и их кучу ниже
    // 0x7000000000 (замер: 0x6f7b405000, 0x6f84cce000, 0x6f9211b000). Прежнее
    // окно [0x7000000000,0x8000000000) объявляло ЖИВЫЕ цепочки planes битыми,
    // поле planes обнулялось без снятия из глобального списка — и позже
    // CCollisionData::RemoveTrianglePlanes (0x3C0B84) звал free() на мусоре
    // («Pointer tag truncated»). Валидные адреса этого устройства — 0x6f… и
    // MTE-куча 0xb400…; мусор (0xb00000007, 0xff181a1a…) отсекается.
    if (a >= 0x6000000000ull && a < 0x8000000000ull) return true;               // libsamp/libGame + куча
    if (v >= 0xb000000000000000ull && v < 0xc000000000000000ull) return true;   // MTE-куча
    return false;
}

static int s_nColGuardLogs = 0;
static void CColModel_RemoveCollisionVolumes_safe(void* pColModel)
{
    if (!pColModel) return;
    uint8_t* p = (uint8_t*)pColModel;
    uint8_t* pData = *(uint8_t**)(p + 0x30);
    if (!pData) return;

    if (!ColPtrLooksOk((uint64_t)(uintptr_t)pData)) {
        if (s_nColGuardLogs < 200) {
            s_nColGuardLogs++;
            Log("[COLGUARD] slot=%d colModel=%p БИТЫЙ colData=%016llX — пропуск",
                (int)(uint8_t)p[40], pColModel, (unsigned long long)(uintptr_t)pData);
        }
        *(void**)(p + 0x30) = nullptr;
        return;
    }

    // b460: ТРЕУГОЛЬНЫЕ ПЛОСКОСТИ. И CCollisionData::RemoveCollisionVolumes,
    // и ветка CMemoryMgr зовут CCollision::RemoveTrianglePlanes (0x3B89E0):
    // если colData[0x30] != 0, он по индексу int16[colData+4] вычисляет LinkPtr
    // и ПИШЕТ в соседние узлы списка. На мусорном указателе это SIGSEGV
    // (сессия b459: planes=0x1E61CA21FC05 → запись в 0x1e61ca245ba0 у слота 29).
    // Поэтому до любых вызовов движка проверяем сам указатель и адрес звена;
    // битые — в лог и обнуляем (RemoveTrianglePlanes тогда просто пропустит).
    {
        uint64_t planes = *(uint64_t*)(pData + 0x30);
        if (!ColPtrLooksOk(planes)) {
            if (s_nColGuardLogs < 200) {
                s_nColGuardLogs++;
                Log("[COLGUARD] slot=%d colModel=%p planes=%016llX битый — обнулено",
                    (int)(uint8_t)p[40], pColModel, (unsigned long long)planes);
            }
            *(uint64_t*)(pData + 0x30) = 0;
        } else if (planes != 0) {
            const int16_t nIdx = *(int16_t*)(pData + 4);
            const uint64_t uLink = (planes + 20ull * (uint64_t)(int64_t)nIdx + 7ull) & ~7ull;
            if (!ColPtrLooksOk(uLink)) {
                if (s_nColGuardLogs < 200) {
                    s_nColGuardLogs++;
                    Log("[COLGUARD] slot=%d colModel=%p planes=%p idx=%d → LinkPtr=%016llX вне кучи — обнулено",
                        (int)(uint8_t)p[40], pColModel, (void*)(uintptr_t)planes, (int)nIdx,
                        (unsigned long long)uLink);
                }
                *(uint64_t*)(pData + 0x30) = 0;
            }
        }
    }

    uint8_t f = p[0x29];
    if (f & 0x04) {
        static const int kOff4[4] = {0x20, 0x28, 0x40, 0x48};
        for (int k = 0; k < 4; k++) {
            uint64_t v = *(uint64_t*)(pData + kOff4[k]);
            if (!v) continue;
            if (!ColPtrLooksOk(v)) {
                if (s_nColGuardLogs < 200) {
                    s_nColGuardLogs++;
                    Log("[COLGUARD] slot=%d colModel=%p malloc-поле +0x%X битое %016llX — обнулено",
                        (int)(uint8_t)p[40], pColModel, kOff4[k], (unsigned long long)v);
                }
                *(uint64_t*)(pData + kOff4[k]) = 0;
                continue;
            }
            free((void*)(uintptr_t)v);
            *(uint64_t*)(pData + kOff4[k]) = 0;
        }
        p[0x29] = f & 0xFB;   // как движок: снять бит 0x04
        f = p[0x29];
    }

    if (f & 0x02) {
        // colData из CMemoryMgr
        CHook::CallFunction<void>(g_libGTASA + 0x3B89E0, pData);   // CCollision::RemoveTrianglePlanes
        CHook::CallFunction<void>(g_libGTASA + 0x6012FC, pData);   // CMemoryMgr::Free
    } else {
        static const int kOff7[7] = {8, 16, 24, 32, 40, 64, 72};
        for (int k = 0; k < 7; k++) {
            uint64_t v = *(uint64_t*)(pData + kOff7[k]);
            if (!v) continue;
            if (!ColPtrLooksOk(v)) {
                if (s_nColGuardLogs < 200) {
                    s_nColGuardLogs++;
                    Log("[COLGUARD] slot=%d colModel=%p поле colData +%d битое %016llX — обнулено",
                        (int)(uint8_t)p[40], pColModel, kOff7[k], (unsigned long long)v);
                }
                *(uint64_t*)(pData + kOff7[k]) = 0;
            }
        }
        CHook::CallFunction<void>(g_libGTASA + 0x3C04E4, pData);   // CCollisionData::RemoveCollisionVolumes
        CHook::CallFunction<void>(g_libGTASA + 0x7F4850, pData, (unsigned long)0x58);   // operator delete(void*, 0x58)
    }
    *(void**)(p + 0x30) = nullptr;
}

// b463: БЕЗОПАСНЫЕ ОБЩИЕ ХЕЛПЕРЫ КОЛЛИЗИЙ. Вылет 16:45.13 шёл МИМО нашей
// замены, через деструктор: CBaseModelInfo::DeleteCollisionModel →
// CColModel::~CColModel → CCollisionData::RemoveCollisionVolumes →
// RemoveTrianglePlanes → запись по мусорному указателю (0xfe1e61ca21fc0d).
// Поэтому заменяем и общие хелперы — тогда все пути освобождения коллизий
// (деструктор модели, наша RemoveCollisionVolumes, ветка CMemoryMgr) проверяют
// указатели перед free/разыменованием.

// Повтор логики CCollision::RemoveTrianglePlanes (0x3B89E0): снятие звена из
// глобального списка треугольных плоскостей + освобождение поля colData[0x30].
static void CCollision_RemoveTrianglePlanes_safe(void* pData)
{
    if (!pData) return;
    uint8_t* d = (uint8_t*)pData;
    uint64_t planes = *(uint64_t*)(d + 0x30);
    if (planes == 0) return;

    const int16_t nIdx = *(int16_t*)(d + 4);
    const uint64_t uLinkAddr = (planes + 20ull * (uint64_t)(int64_t)nIdx + 7ull) & ~7ull;
    uint64_t link = 0, vNext = 0, vPrev = 0;
    bool bOk = ColPtrLooksOk(planes) && ColPtrLooksOk(uLinkAddr);
    if (bOk) {
        link = *(uint64_t*)uLinkAddr;
        bOk = ColPtrLooksOk(link);
        if (bOk) {
            vNext = *(uint64_t*)(link + 8);
            vPrev = *(uint64_t*)(link + 16);
            bOk = ColPtrLooksOk(vNext) && ColPtrLooksOk(vPrev);
        }
    }
    if (!bOk) {
        if (s_nColGuardLogs < 200) {
            s_nColGuardLogs++;
            Log("[COLGUARD] planes-цепочка битая: planes=%016llX idx=%d — снято без unlink",
                (unsigned long long)planes, (int)nIdx);
        }
        *(uint64_t*)(d + 0x30) = 0;
        return;
    }

    // Снятие звена (как движок): вырезать из списка и вставить в голову.
    *(uint64_t*)(vPrev + 8) = vNext;
    *(uint64_t*)(vNext + 16) = vPrev;
    uint64_t* pHead = (uint64_t*)(g_libGTASA + 0x965050);
    *(uint64_t*)(link + 16) = *pHead;
    *(uint64_t*)(*pHead + 8) = link;
    *(uint64_t*)(link + 8) = g_libGTASA + 0x965040;
    *pHead = link;

    CHook::CallFunction<void>(g_libGTASA + 0x3C0B84, pData);   // CCollisionData::RemoveTrianglePlanes (free+zero)
}

// Повтор логики CCollisionData::RemoveCollisionVolumes (0x3C04E4): освободить
// 7 полей через CMemoryMgr::Free, затем planes, затем обнулить структуру.
static void CCollisionData_RemoveCollisionVolumes_safe(void* pData)
{
    if (!pData) return;
    uint8_t* d = (uint8_t*)pData;
    static const int kOff7[7] = {8, 16, 24, 32, 40, 64, 72};
    for (int k = 0; k < 7; k++) {
        uint64_t v = *(uint64_t*)(d + kOff7[k]);
        if (!v) continue;
        if (!ColPtrLooksOk(v)) {
            if (s_nColGuardLogs < 200) {
                s_nColGuardLogs++;
                Log("[COLGUARD] colData поле +%d битое %016llX — обнулено",
                    kOff7[k], (unsigned long long)v);
            }
            *(uint64_t*)(d + kOff7[k]) = 0;
            continue;
        }
        CHook::CallFunction<void>(g_libGTASA + 0x6012FC, (void*)(uintptr_t)v);   // CMemoryMgr::Free
        *(uint64_t*)(d + kOff7[k]) = 0;
    }
    CHook::CallFunction<void>(g_libGTASA + 0x3B89E0, pData);   // наш безопасный RemoveTrianglePlanes
    memset(d, 0, 0x58);   // как движок: обнулить счётчики и указатели
}

// b526: ПРЯМОЙ ПУТЬ, который шёл МИМО защит b463. IDA 0x3C0B84:
//   LDR X0,[this+0x30]; CBZ → пропуск; BL CMemoryMgr::Free (0x6012FC = B free);
//   STR XZR,[this+0x30].
// CCollision::CalculateTrianglePlanes зовёт его напрямую, поэтому битый planes
// доходил до free() и давал SIGABRT «Pointer tag truncated» (вылеты 16.11).
// Повторяем логику 1:1, но указатель проверяем до free.
static void CCollisionData_RemoveTrianglePlanes_direct_safe(void* pData)
{
    if (!pData) return;
    uint8_t* d = (uint8_t*)pData;
    uint64_t planes = *(uint64_t*)(d + 0x30);
    if (planes == 0) return;
    if (!ColPtrLooksOk(planes)) {
        if (s_nColGuardLogs < 200) {
            s_nColGuardLogs++;
            Log("[COLGUARD] planes(direct)=%016llX битый — обнулено без free",
                (unsigned long long)planes);
        }
        *(uint64_t*)(d + 0x30) = 0;
        return;
    }
    CHook::CallFunction<void>(g_libGTASA + 0x6012FC, (void*)(uintptr_t)planes);   // CMemoryMgr::Free
    *(uint64_t*)(d + 0x30) = 0;
}

void InstallCollisionDataGuards()
{
    CHook::Redirect(g_libGTASA + 0x3C04E4, &CCollisionData_RemoveCollisionVolumes_safe);
    CHook::Redirect(g_libGTASA + 0x3B89E0, &CCollision_RemoveTrianglePlanes_safe);
    CHook::Redirect(g_libGTASA + 0x3C0B84, &CCollisionData_RemoveTrianglePlanes_direct_safe);
    Log("[COLGUARD] защита хелперов коллизий установлена (0x3C04E4, 0x3B89E0, 0x3C0B84)");
}

void InstallColModelRemoveVolumesHook()
{
    // Redirect ставит прыжок на входе функции (без трамплина и оригинала).
    CHook::Redirect(g_libGTASA + 0x3C10DC, &CColModel_RemoveCollisionVolumes_safe);
    Log("[COLGUARD] безопасная замена RemoveCollisionVolumes установлена (0x3C10DC)");
}

// b462: СТОРОЖ ЗАВИСАНИЙ. 31.10.2026 GameThread завис в спине (state R) после
// двойного glDeleteTextures: игровой цикл перестал писать [PERFW], процесс жив,
// стек без root не снять. Сторож — отдельный поток: если heartbeat (инкремент в
// Render2dStuff_hook каждый кадр) не растёт, пишем [HANG] с длительностью.
volatile uint32_t g_nGameHeartbeat = 0;

static void SampWatchdogThread(void*)
{
    uint32_t last = 0;
    int nStuckSec = 0;
    while (true)
    {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const uint32_t cur = g_nGameHeartbeat;
        if (cur == last) {
            nStuckSec += 5;
            if (nStuckSec == 5 || (nStuckSec % 30) == 0)
                Log("[HANG] GameThread без прогресса %d с (heartbeat=%u)", nStuckSec, cur);
        } else {
            if (nStuckSec >= 5)
                Log("[HANG] прогресс вернулся после %d с", nStuckSec);
            nStuckSec = 0;
            last = cur;
        }
    }
}

void StartSampWatchdog()
{
    static bool bStarted = false;
    if (bStarted) return;
    bStarted = true;
    std::thread(SampWatchdogThread, nullptr).detach();
    Log("[HANG] сторож запущен");
}

// b459: диагностика драйверного вылета glDeleteTextures из RQ_Command_rqCleanup
// («Pointer tag for 0x431d6218», сессия 66, мэрия). ES2TextureContainer::
// DeleteResource (0x794A54): пролог прямолинейный (SUB/STP/STR/ADD — PC-relative
// переходов нет, Redirect безопасен по правилу проверки первых 16 байт).
// Аргументы по дизасму: this=x0, id=w1; внутри glDeleteTextures(1,&id).
// Пишем каждый id и повторы за последние 32 удаления — double-delete видно сразу.
static void ES2TextureContainer_DeleteResource_hook(void* pThis, int id)
{
    // b513 пытался сузить ключ до пары (контейнер, id) — ОТКАЧЕНО в b514:
    // движок удаляет ОБЩИЕ GL-текстуры из разных контейнеров, и после ослабления
    // guard'а пошли повторные glDeleteTextures по уже удалённому имени — у других
    // объектов пропадала текстура (игрок: «пропадает текстура при повороте»).
    // Ключ снова только по GL id, как в b462; pThis — лишь для диагностики.
    static const void* s_lastThis[64] = {};
    static unsigned s_lastIds[64] = {};
    static int s_nPos = 0;
    static int s_nCount = 0;
    static int s_nRepeatLogs = 0;

    bool bRepeat = false;
    if (id != 0) {
        for (int i = 0; i < 64; i++) {
            if (s_lastIds[i] == (unsigned)id) { bRepeat = true; break; }
        }
    }
    s_lastThis[s_nPos] = pThis;
    s_lastIds[s_nPos] = (unsigned)id;
    s_nPos = (s_nPos + 1) & 63;
    s_nCount++;

    if (bRepeat) {
        // b462: ДВОЙНОЕ УДАЛЕНИЕ — пропускаем. Именно это 16:25:43 (id=6545)
        // предшествовало зависанию GameThread (спин >3 мин). Двойной
        // glDeleteTextures портит состояние драйвера Adreno.
        if (s_nRepeatLogs < 500) {
            s_nRepeatLogs++;
            Log("[GLDEL] #%d id=%u obj=%p <<< ДУБЛЬ — удаление ПРОПУЩЕНО", s_nCount, (unsigned)id, pThis);
        }
        return;
    }

    // b513 (H6(ii)): 3000 безусловных строк за сессию съедались за первые минуты,
    // а дальше прибор слеп. Первые 50 и каждое 500-е удаление — видно и живо.
    if (s_nCount <= 50 || (s_nCount % 500) == 0) {
        Log("[GLDEL] #%d id=%u", s_nCount, (unsigned)id);
    }

    unsigned texId = (unsigned)id;
    CHook::CallFunction<void>(g_libGTASA + 0x814110, 1, &texId);   // glDeleteTextures
}

void InstallTextureDeleteLogHook()
{
    CHook::Redirect(g_libGTASA + 0x794A54, &ES2TextureContainer_DeleteResource_hook);
    Log("[GLDEL] лог DeleteResource установлен (0x794A54)");
}

void EnsureSampColLoadedOnce()
{
    if (!pNetGame) return;

    if (s_nSampColSlot < 0) {
        const int32_t nSlot = CColStore::GetLastColSlot();
        if (nSlot < 0) return;             // CD-каталог ещё не разобран
        s_nSampColSlot = nSlot;            // SAMPCOL.IMG разбирается последним
        Log("[SAMPCOL] слот кастомных коллизий = %d (colId=%d)", nSlot, 25000 + nSlot);
    }

    const int32_t colId = 25000 + s_nSampColSlot;
    CStreamingInfo& info = CStreaming::GetInfo(colId);
    const uint32_t nFrame = (uint32_t)CTimer::GetFrameCounter();

    if (s_nSampColState) {
        // Слот уже загружен штатно: держим псевдо-модель пришпиленной и следим,
        // чтобы движок не вернул бит владения (иначе RemoveCol снова начнёт
        // освобождать наши данные).
        info.m_nFlags |= 0x02 | 0x08;      // bGameRequired | bKeepInMemory
        if (nFrame - s_nSampColLastStripFrame >= 120) {
            s_nSampColLastStripFrame = nFrame;
            const int nStripped = SampColScan(true, s_nSampColSlot);
            if (nStripped > 0)
                Log("[SAMPCOL] бит владения снят у %d моделей слота %d", nStripped, s_nSampColSlot);
        }
        if (!CStreaming::IsModelLoaded(colId)) {
            // Движок всё же выгрузил слот (b447: с хуком RemoveModel такого
            // быть не должно — если увидим в логе, значит выгрузка идёт другим
            // путём). Данные остались наши, просто просим заново.
            static int s_nReloadLog = 0;
            if (s_nReloadLog < 20) {
                s_nReloadLog++;
                Log("[SAMPCOL] слот выгружен движком — перезапрос colId=%d", (int)colId);
            }
            CHook::CallFunction<void>(g_libGTASA + 0x3B0DD0, colId, 0x10);   // RequestModel
            CHook::CallFunction<void>(g_libGTASA + 0x3B2E14, 1);              // LoadAllRequestedModels
        }
        return;
    }

}

// Одна попытка штатной загрузки. Вызывается из FinishCreate, когда сервер уже
// присылает объекты: только к этому моменту model-info кастомных моделей
// гарантированно существуют (на старте игры их ещё нет — b441 сжёг 15 попыток
// подряд до появления объектов).
bool TryLoadSampColOnce(int iNeedModel)
{
    EnsureSampColLoadedOnce();          // обнаружение слота + обслуживание state==1
    if (s_nSampColState) return true;
    if (!pNetGame || s_nSampColSlot < 0) return false;

    const int32_t colId = 25000 + s_nSampColSlot;
    CStreamingInfo& info = CStreaming::GetInfo(colId);
    const uint32_t nFrame = (uint32_t)CTimer::GetFrameCounter();
    if (s_nSampColAttempts > 0 && nFrame - s_nSampColLastAttemptFrame < 120) return false;
    if (s_nSampColAttempts >= 40) return false;
    s_nSampColAttempts++;
    s_nSampColLastAttemptFrame = nFrame;

    // Диагностика нужной модели до разбора: существует ли model-info, есть ли
    // у неё CColModel и стоит ли бит владения 0x80.
    if (iNeedModel > 0 && iNeedModel < CModelInfo::NUM_MODEL_INFOS) {
        uint8_t* pMI = (uint8_t*)CModelInfo::ms_modelInfoPtrs[iNeedModel];
        uint8_t* pCM = pMI ? *(uint8_t**)(pMI + 48) : nullptr;
        Log("[SAMPCOL] попытка %d: model %d info=%p colModel=%p slotByte=%d flags=0x%04X",
            s_nSampColAttempts, iNeedModel, (void*)pMI, (void*)pCM,
            pCM ? (int)pCM[40] : -1, pMI ? (unsigned)*(uint16_t*)(pMI + 44) : 0);
    }

    CColStore::ColSlotState st;
    CColStore::GetColSlotState(s_nSampColSlot, st);
    if (st.rangeLo <= st.rangeHi || st.loaded) {
        // Слот уже разбирали (стартовый LoadAllCollision успел раньше появления
        // model-info). Повторный LoadCol пошёл бы в LoadCollisionFile, который
        // прикрепляет только моделям с битом 0x80, — сбрасываем ColDef, чтобы
        // движок снова прошёл FirstTime и прикрепил колы всем нашим моделям.
        CColStore::ResetColSlot(s_nSampColSlot);
        Log("[SAMPCOL] ColDef слота %d сброшен (lo %d hi %d loaded %d)",
            s_nSampColSlot, (int)st.rangeLo, (int)st.rangeHi, st.loaded);
    }
    if (CStreaming::IsModelLoaded(colId)) {
        // Ранее разобранный слот снимаем — разбор повторит движок.
        // b447: через ОРИГИНАЛ (наш хук RemoveModel слот не пропускает наружу).
        if (s_pRemoveModelOrig) s_pRemoveModelOrig(colId);
    }

    // b453: на время разбора .col лишаем БАЗОВЫЕ карт-модели (<15000) бита
    // владения 0x80 — FirstTime такие модели пропускает, их исходный CColModel
    // остаётся нетронутым. После разбора бит возвращаем.
    // b450 обнулял их записи в ms_modelInfoPtrs целиком — движок в
    // LoadAllRequestedModels падал (SIGSEGV 0x0, сессия 55): базовые model-info
    // нужны ему всегда.
    // AllSAMPCOLs.col содержит 72 базовых id (11682..11753 — интерьеры мэрии);
    // их перезапись нашим CColModel позже ломала выгрузку штатного слота.
    static constexpr int kBaseModelLimit = 15000;
    static CBaseModelInfo* s_savedMI[kBaseModelLimit];
    static uint16_t s_savedFlags[kBaseModelLimit];
    for (int i = 0; i < kBaseModelLimit; i++) {
        s_savedMI[i] = nullptr;
        CBaseModelInfo* mi = CModelInfo::ms_modelInfoPtrs[i];
        if (!mi) continue;
        uint16_t* pw = (uint16_t*)((uint8_t*)mi + 44);
        if (*pw & 0x80) {
            s_savedMI[i] = mi;
            s_savedFlags[i] = *pw;
            *pw &= 0xFF7F;
        }
    }

    // b486: БАЗОВЫЕ МОДЕЛИ БЕЗ КОЛА. Предметы серверного интерьера на базовых
    // id (диван/кресло/столик — 11683/11685/11692) в этом месте карты своего
    // штатного кола не имеют (интерьерный .col не выгружен), а FirstTime
    // пропускает модели без бита 0x80 — объект навсегда оставался в pending.
    // На время разбора ставим 0x80 ТОЛЬКО тем базовым моделям, у которых кола
    // НЕТ ВОВСЕ: их нечего перезаписывать (в отличие от b449), а после разбора
    // SampColScan(true) снимет бит владения — движок наш кол не освободит.
    static CBaseModelInfo* s_forcedMI[kBaseModelLimit];
    static uint16_t s_forcedFlags[kBaseModelLimit];
    for (int i = 0; i < kBaseModelLimit; i++) {
        s_forcedMI[i] = nullptr;
        CBaseModelInfo* mi = CModelInfo::ms_modelInfoPtrs[i];
        if (!mi) continue;
        uint16_t* pw = (uint16_t*)((uint8_t*)mi + 44);
        uint8_t* pcm = *(uint8_t**)((uint8_t*)mi + 48);
        if (!pcm && !(*pw & 0x80)) {
            s_forcedMI[i] = mi;
            s_forcedFlags[i] = *pw;
            *pw |= 0x80;
        }
    }

    // b457: замер кэша CColAccel до/после разбора — проверка гипотезы
    // «1433 записи addCacheCol переполняют кэш и портят кучу».
    // Адреса 2.11: m_iCacheState = 0xC23048, m_iNumColItems = 0xC23058.
    int* pCacheState = (int*)(g_libGTASA + 0xC23048);
    int* pCacheItems = (int*)(g_libGTASA + 0xC23058);
    Log("[SAMPCOL] CColAccel до: state=%d items=%d", *pCacheState, *pCacheItems);

    // Штатная последовательность движка (как CColStore::LoadAllCollision).
    CHook::CallFunction<void>(g_libGTASA + 0x3B0DD0, colId, 0x10);        // RequestModel(priority)
    CHook::CallFunction<void>(g_libGTASA + 0x3B2E14, 1);                  // LoadAllRequestedModels(true)

    Log("[SAMPCOL] CColAccel после: state=%d items=%d", *pCacheState, *pCacheItems);

    // b486: не прикрепившимся (кола так и нет) возвращаем исходные флаги —
    // бит 0x80 с пустым колом движку не оставляем.
    int nForced = 0, nForcedAttached = 0;
    for (int i = 0; i < kBaseModelLimit; i++) {
        if (!s_forcedMI[i]) continue;
        nForced++;
        uint16_t* pw = (uint16_t*)((uint8_t*)s_forcedMI[i] + 44);
        uint8_t* pcm = *(uint8_t**)((uint8_t*)s_forcedMI[i] + 48);
        if (pcm) nForcedAttached++;
        else *pw = s_forcedFlags[i];
        s_forcedMI[i] = nullptr;
    }
    if (nForced)
        Log("[SAMPCOL] b486: базовым моделям без кола выставлен 0x80: %d, получили кол: %d", nForced, nForcedAttached);

    for (int i = 0; i < kBaseModelLimit; i++) {
        if (!s_savedMI[i]) continue;
        uint16_t* pw = (uint16_t*)((uint8_t*)s_savedMI[i] + 44);
        *pw = s_savedFlags[i];
        s_savedMI[i] = nullptr;
    }

    if (!CStreaming::IsModelLoaded(colId)) {
        Log("[SAMPCOL] попытка %d: colId %d не загрузился", s_nSampColAttempts, colId);
        return false;
    }

    const int nAttached = SampColScan(false, s_nSampColSlot);
    const int nStripped = SampColScan(true, s_nSampColSlot);
    info.m_nFlags |= 0x02 | 0x08;

    if (iNeedModel > 0 && iNeedModel < CModelInfo::NUM_MODEL_INFOS) {
        uint8_t* pMI = (uint8_t*)CModelInfo::ms_modelInfoPtrs[iNeedModel];
        uint8_t* pCM = pMI ? *(uint8_t**)(pMI + 48) : nullptr;
        Log("[SAMPCOL] попытка %d после: model %d colModel=%p slotByte=%d flags=0x%04X",
            s_nSampColAttempts, iNeedModel, (void*)pCM,
            pCM ? (int)pCM[40] : -1, pMI ? (unsigned)*(uint16_t*)(pMI + 44) : 0);
    }

    if (nAttached > 0) {
        s_nSampColState = 1;
        Log("[SAMPCOL] ШТАТНО загружено: слот %d, моделей с коллизией %d, бит владения снят у %d",
            s_nSampColSlot, nAttached, nStripped);
        // b449 диагностика вылета RemoveCollisionVolumes в мэрии (free 0x418068c3):
        // если FirstTime привязал и БАЗОВЫЕ карт-модели (<15000), то при выгрузке
        // их штатного слота движок освобождает перезаписанные CColModel и падает.
        {
            int nBase = 0, nCustom = 0;
            char szSample[200];
            szSample[0] = 0;
            for (int i = 0; i < CModelInfo::NUM_MODEL_INFOS; i++) {
                uint8_t* pMI = (uint8_t*)CModelInfo::ms_modelInfoPtrs[i];
                if (!pMI) continue;
                uint8_t* pCM = *(uint8_t**)(pMI + 48);
                if (!pCM || pCM[40] != (uint8_t)s_nSampColSlot) continue;
                if (i < 15000) {
                    nBase++;
                    if (nBase <= 12) {
                        const size_t l = strlen(szSample);
                        snprintf(szSample + l, sizeof(szSample) - l, " %d", i);
                    }
                } else {
                    nCustom++;
                }
            }
            Log("[SAMPCOL] диапазоны привязки: базовые(<15000)=%d, кастомные(15000..19999)=%d; примеры базовых:%s",
                nBase, nCustom, nBase ? szSample : " -");
        }
        return true;
    }
    CColStore::ColSlotState stAfter;
    CColStore::GetColSlotState(s_nSampColSlot, stAfter);
    Log("[SAMPCOL] попытка %d: слот %d разобран, моделей с коллизией нет (ColDef lo %d hi %d loaded %d)",
        s_nSampColAttempts, s_nSampColSlot, (int)stAfter.rangeLo, (int)stAfter.rangeHi, stAfter.loaded);
    return false;
}

// b425: эталонный vptr CObject — снимаем с первого созданного объекта.
// Все объекты одного класса, поэтому затёртый vptr можно восстановить.
static void* s_pObjVtbl = nullptr;

CObject::CObject(int iModel, CVector vecPos, CVector vecRot, float fDrawDistance, uint8_t bAttached)
{
	if (!s_pObjVtbl) s_pObjVtbl = *(void**)this;   // vptr уже стоит — снимаем эталон
	m_pEntity = nullptr;
	m_dwGTAId = 0;
	m_byteMoving = 0;
	m_iModel = iModel;
	m_dwMagic = 0x0B420B42u;   // b421: метка живого объекта (см. LooksValid)
	m_nObjectID = -1;
	m_vecRotation = vecRot;

	// b315: своя дистанция отрисовки (RPC 44) — хук SetupMapEntityVisibility
	// подставит её движку на время проверки видимости этого объекта.
	m_fObjectDD = fDrawDistance;

	m_bHasMaterial = false;
	m_bHasMaterialText = false;
	m_MaterialTextIndex = -1;
	m_bForceRender = false;
	m_bAttachedToPed = false;
	m_AttachedVehicleID = 0xFFFF;
	m_AttachedObjectID = 0xFFFF;
	m_AttachedPlayerID = 0xFFFF;
	m_iAttachedIndex = -1;
	m_bSyncRotation = false;

	m_fMoveSpeed = 0.0f;
	m_bNeedRotate = false;
	m_fDistanceToTargetPoint = 0.0f;
	m_dwMoveTick = 0;

	memset(&m_Matrix, 0, sizeof(m_Matrix));
	memset(&m_matTarget, 0, sizeof(m_matTarget));
	memset(&m_vecRotationTarget, 0, sizeof(m_vecRotationTarget));
	memset(&m_vecSubRotationTarget, 0, sizeof(m_vecSubRotationTarget));
	memset(&m_vecAttachedPos, 0, sizeof(m_vecAttachedPos));
	memset(&m_vecAttachedRot, 0, sizeof(m_vecAttachedRot));

	// материалы: обязательно обнулить — неинициализированный мусор ронял SetMaterial
	memset(m_MaterialTexture, 0, sizeof(m_MaterialTexture));
	memset(m_dwMaterialColor, 0, sizeof(m_dwMaterialColor));
	memset(m_MaterialTextTexture, 0, sizeof(m_MaterialTextTexture));
	memset(m_iMaterialType, 0, sizeof(m_iMaterialType));
	memset(m_iMaterialTextAttempts, 0, sizeof(m_iMaterialTextAttempts));
	memset(m_szMaterialText, 0, sizeof(m_szMaterialText));
	memset(m_szPendingTex, 0, sizeof(m_szPendingTex));   // b483
	m_nPendingTexFrame = -1;
	memset(m_iMaterialSize, 0, sizeof(m_iMaterialSize));
	memset(m_iMaterialFontSize, 0, sizeof(m_iMaterialFontSize));
	memset(m_dwMaterialFontColor, 0, sizeof(m_dwMaterialFontColor));
	memset(m_dwMaterialBackColor, 0, sizeof(m_dwMaterialBackColor));
	memset(m_iMaterialTextAlign, 0, sizeof(m_iMaterialTextAlign));

	// JP-движок: грузим модель и создаём объект скрипт-командой (как CVehicle создаёт машины)

	// Отложенное создание (b300). Причина: сервер шлёт пачки CreateObject (RPC 44),
	// и старый путь (CStreaming::TryLoadModel) блокировал игровой кадр загрузкой
	// модели — до 3 с на объект, плюс восстановление rwObject (до 9 с) и привязка
	// коллизии (до 2 с) прямо в конструкторе. Теперь конструктор только заводит
	// объект, неблокирующе просит модель и сразу возвращается; достройка идёт из
	// CObjectPool::Process (FinishCreateIfReady, не более 8 объектов за кадр).
	m_bPendingCreate = false;
	m_nPendingStartFrame = (int)CTimer::GetFrameCounter();
	m_nLastRequestFrame = (uint32_t)m_nPendingStartFrame;
	m_vecPos = vecPos;

	if (iModel < 0 || iModel >= CModelInfo::NUM_MODEL_INFOS) {
		Log("CreateObject: model %d out of range, skip", iModel);
		return;
	}

	// Моделей, которых нет в архивах JP-движка (кастом с RN), создавать нельзя:
	// движок упадёт в GetDistanceFromCentreOfMassToBaseOfModel на пустом колмоделе
	if (CModelInfo::IsModelAbsent(iModel)) {
		Log("CreateObject: model %d нет в данных игры, skip", iModel);
		return;
	}

	// ПАРИТЕТ С SA-MP PC (b314): серверная дистанция отрисовки (RPC 44) ложится
	// в дистанцию МОДЕЛИ. Движок умеет только per-model: CRenderer::
	// SetupMapEntityVisibility (декомпиляция IDA) берёт CBaseModelInfo::
	// m_fDrawDistance (+0x38) и за неё объект не рисует (перед границей — фейд
	// ~22 ед.). PC-клиент SA-MP пишет это поле при каждом CreateObject — отсюда
	// его известное свойство: у объектов одной модели дистанция ОБЩАЯ, побеждает
	// последний созданный. Без этого стены мэрии (wall085/wall001/wall066,
	// в SAMP.ide dd=100) и столы (dd=50) исчезали дальше 100/50 м — «не все
	// объекты появляются», «мэрия работает неправильно». 0.0 = «дефолт модели»
	// (PC-клиент при нуле тоже не трогает поле). Пишем в конструкторе, ДО
	// достройки: значение общее, его сразу видят и уже стоящие объекты модели.
	if (fDrawDistance > 0.0f) {
		CBaseModelInfo* pInfo = CModelInfo::GetModelInfo(iModel);
		if (pInfo && pInfo->m_fDrawDistance != fDrawDistance) {
			Log("[OBJDD] model %d: dd %.0f -> %.0f (server)", iModel, pInfo->m_fDrawDistance, fDrawDistance);
			pInfo->m_fDrawDistance = fDrawDistance;
		}
	}

	// Модель ещё не в памяти: просим без ожидания — движок подхватит запрос сам,
	// страховка — LoadRequestedModels в CGame::Process раз в 10 с.
	if (!CStreaming::IsModelLoaded(iModel)) {
		pGame->RequestModel((uint16_t)iModel, 1);
		m_bPendingCreate = true;
		return;
	}

	FinishCreate();
}

// Достройка отложенного объекта (b300): вызывается из CObjectPool::Process,
// когда модель должна быть уже в памяти. true — слот отработан (создан/брошен).
// b432: ПРЯМАЯ ЗАГРУЗКА КОЛЛИЗИЙ SAMPCOL — без CStreaming/RemoveModel.
// Причина: движок сам «загружает» псевдо-модель SAMPCOL на старте (до появления
// кастомных model-info) и потом считает файл загруженным; повторный парсинг
// через стриминг требует RemoveModel, а снятие уже загруженного слота
// освобождает CColModel и даёт SIGABRT. Поэтому читаем AllSAMPCOLs.col из
// SAMPCOL.IMG сами (VER2: pos/size в первых 8 байтах записи) и зовём
// движковый CColStore::LoadCol (0x3C1F7C) напрямую, ровно один раз.
extern char* g_pszStorage;

int g_sampColSlotHooked = -1;   // b439: слот SAMPCOL, защищённый от RemoveCol

static bool LoadSampColDirectly(int32_t nSlot)
{
    char szPath[256];
    snprintf(szPath, sizeof(szPath), "%stexdb/SAMPCOL.IMG",
             g_pszStorage ? g_pszStorage : "/storage/emulated/0/GTA/");
    FILE* f = fopen(szPath, "rb");
    if (!f) { Log("[SAMPCOL] прямой: не открыть %s", szPath); return false; }

    unsigned char hdr[8];
    if (fread(hdr, 1, 8, f) != 8 || memcmp(hdr, "VER2", 4) != 0) {
        fclose(f);
        Log("[SAMPCOL] прямой: не VER2 (%s)", szPath);
        return false;
    }
    const uint32_t nEntries = *(const uint32_t*)(hdr + 4);
    bool bOk = false;

    for (uint32_t i = 0; i < nEntries && i < 64; i++) {
        unsigned char ent[32];
        if (fread(ent, 1, 32, f) != 32) break;
        // b433: в этом SAMPCOL.IMG имя записи лежит со смещения 8 (первые
        // 8 байт — cdPosn/cdSize). Поиск по всему блоку упирался в нули
        // между pos/size и именем — .col не находился, объекты оставались
        // без коллизии. Сначала смотрим имя по +8, затем по +0 (обычный VER2).
        char szName[25];
        memcpy(szName, ent + 8, 24);
        szName[24] = 0;
        if (!strstr(szName, ".col")) {
            memcpy(szName, ent, 24);
            szName[24] = 0;
        }
        Log("[SAMPCOL] прямой: entry '%s'", szName);
        if (!strstr(szName, ".col")) continue;

        const uint32_t dwPos  = *(const uint32_t*)(ent + 0);   // сектор 2048
        const uint32_t dwSize = *(const uint32_t*)(ent + 4);   // секторов
        if (dwPos == 0 || dwSize == 0 || dwSize > 8192) continue;

        const uint32_t cb = dwSize * 2048;
        // b434: выравнивание 4 КБ и ПОСТОЯННЫЙ буфер. Движок может хранить
        // указатели внутрь .col-буфера (вершины/полигоны); free() после LoadCol
        // оставлял висячие данные — позже при выгрузке коллизий SIGABRT
        // «Pointer tag truncated» в CColModel::RemoveCollisionVolumes.
        unsigned char* pBuf = nullptr;
        if (posix_memalign((void**)&pBuf, 4096, cb) != 0 || !pBuf)
            pBuf = (unsigned char*)malloc(cb);
        if (!pBuf) break;
        fseek(f, (long)dwPos * 2048, SEEK_SET);
        const size_t nRead = fread(pBuf, 1, cb, f);
        Log("[SAMPCOL] прямой: '%s' pos=%u size=%u прочитано %u", szName, dwPos, dwSize, (unsigned)nRead);

        if (nRead >= 1024) {
            // b439: штатный FirstTime-разбор с IncludeModelIndex (книжка слота
            // включает наши модели — как у движка). От освобождения защищает
            // хук RemoveCol для этого слота.
            g_sampColSlotHooked = nSlot;
            bOk = CHook::CallFunction<bool>(g_libGTASA + 0x555368, pBuf, (uint32_t)cb, (uint8_t)nSlot);
            Log("[SAMPCOL] прямой: FirstTime slot=%d bytes=%u -> %d (RemoveCol слота заблокирован)",
                (int)nSlot, cb, bOk ? 1 : 0);
        }
        if (!bOk)
            free(pBuf);   // b434: при успехе буфер НЕ освобождаем (см. выше)
        else
            Log("[SAMPCOL] прямой: буфер .col оставлен в памяти (%u байт)", (unsigned)cb);
        break;
    }

    fclose(f);
    return bOk;
}

// b439: точечный хук CColStore::RemoveCol — слот SAMPCOL НЕ освобождаем.
// Из IDA: RemoveCol проходит модели диапазона слота и для каждой с битом 0x80
// и colModel->slot==slot зовёт CColModel::RemoveCollisionVolumes, который
// освобождает семь указателей внутри CCollisionData. Наш .col разобран мимо
// штатного CColAccel-кэша; при выгрузке эти указатели оказываются мусором
// (SIGABRT «Pointer tag truncated»). Пропуск освобождения нашего слота
// оставляет данные в памяти (утечка ~3 МБ) вместо падения.
static void (*s_pRemoveColOrig)(int) = nullptr;
static void CColStore_RemoveCol_hook(int slot)
{
    if (slot == g_sampColSlotHooked) {
        static int s_nSkipLog = 0;
        if (s_nSkipLog < 10) {
            s_nSkipLog++;
            Log("[SAMPCOL] RemoveCol(%d) пропущен — коллизии слота держим в памяти", slot);
        }
        return;
    }
    if (s_pRemoveColOrig) s_pRemoveColOrig(slot);
}

void InstallSampColRemoveColHook()
{
    CHook::InlineHook(g_libGTASA + 0x3C1F08, &CColStore_RemoveCol_hook, &s_pRemoveColOrig);
    Log("[SAMPCOL] хук RemoveCol установлен");
}

bool CObject::FinishCreateIfReady()
{
	// b421: мусорный m_iModel (порча памяти CObject) — не отдаём его в
	// CStreaming::IsModelLoaded: индекс за пределами массива = SIGSEGV.
	if (m_iModel < 0 || m_iModel >= CModelInfo::NUM_MODEL_INFOS)
	{
		static int s_nBadModelLog = 0;
		if (s_nBadModelLog < 50) {
			s_nBadModelLog++;
			Log("[OBJBAD] FinishCreateIfReady: id=%d model=%d this=%p magic=%08X — слот бросаем",
				m_nObjectID, m_iModel, (void*)this, m_dwMagic);
		}
		m_bPendingCreate = false;
		return true;
	}
	if (!m_bPendingCreate)
		return true;

	const uint32_t nFrame = CTimer::GetFrameCounter();

	if (!CStreaming::IsModelLoaded(m_iModel)) {
		// повторяем запрос ~раз в секунду (60 кадров)
		if (nFrame - m_nLastRequestFrame >= 60) {
			m_nLastRequestFrame = nFrame;
			pGame->RequestModel((uint16_t)m_iModel, 1);
		}
		// b479: таймаут поднят с 900 кадров (~15 с) до 36000 (~10 мин).
		// При 900 объект, чья модель ещё не стримилась (игрок далеко/интерьер),
		// ВЫБРАСЫВАЛСЯ — сервер его не пересоздаёт, и объект пропадал до
		// перезахода. Теперь ждём: как только модель подгрузится — объект появится.
		if ((int)(nFrame - (uint32_t)m_nPendingStartFrame) > 36000) {
			m_bPendingCreate = false;
			Log("CreateObject: model %d не загрузился за 600 с, skip", m_iModel);
			return true;
		}
		return false;
	}

	m_bPendingCreate = false;
	FinishCreate();
	return true;
}

// b484: диагностика застрявших в pending объектов — та же последовательность
// проверок, что в FinishCreateIfReady, но без побочных эффектов (ничего не
// просим и не создаём). Нужна, чтобы по логу отличить «модель не грузится» от
// «нет коллизии» и «нет rwObject».
int CObject::GetPendingReason()
{
	if (!m_bPendingCreate) return 0;
	if (m_iModel < 0 || m_iModel >= CModelInfo::NUM_MODEL_INFOS) return 1;
	CBaseModelInfo* pMI = CModelInfo::GetModelInfo(m_iModel);
	if (!CStreaming::IsModelLoaded(m_iModel)) {
		// 5 — скрипт-проверка врёт: модель уже в памяти (rwObject есть), но
		// is_model_available возвращает false. Именно такой случай отмечен в
		// snapshothelper.cpp для кастомных моделей. Один раз на модель пишем
		// состояние стриминга — по нему видно, лежит ли DFF в архиве вообще.
		if (pMI && pMI->m_pRwObject) return 5;
		static uint8_t s_bLoggedOnce[CModelInfo::NUM_MODEL_INFOS] = {};
		if (m_iModel >= 0 && m_iModel < CModelInfo::NUM_MODEL_INFOS && !s_bLoggedOnce[m_iModel]) {
			s_bLoggedOnce[m_iModel] = 1;
			CStreamingInfo& info = CStreaming::GetInfo(m_iModel);
			Log("[OBJWAIT] model %d: IsModelLoaded=0 rwObject=%p imgId=%d loadState=%d cdPosn=%u cdSize=%u flags=0x%04X",
				m_iModel, pMI ? (void*)pMI->m_pRwObject : nullptr, (int)info.m_nImgId,
				(int)info.m_nLoadState, info.m_nCdPosn, info.m_nCdSize, (unsigned)info.m_nFlags);
		}
		return 2;
	}
	if (!pMI || !pMI->m_pRwObject) return 3;
	if (!pMI->GetColModel()) return 4;
	return 9;
}

// Хвост конструктора (b300): проверки модели, коллизия SAMPCOL, create_object.
void CObject::FinishCreate()
{
	const int iModel = m_iModel;

	CBaseModelInfo* pModelInfo = CModelInfo::GetModelInfo(iModel);
	if (!pModelInfo) {
		Log("CreateObject: model %d pModelInfo NULL, skip", iModel);
		return;
	}

	if (!pModelInfo->m_pRwObject) {
		CStreamingInfo& info = CStreaming::GetInfo(iModel);
		Log("CreateObject: model %d rwObject NULL: imgId %d cdPosn %u cdSize %u loadState %d flags %d file %s handle 0x%X",
			iModel, (int)info.m_nImgId, info.m_nCdPosn, info.m_nCdSize, (int)info.m_nLoadState, (int)info.m_nFlags,
			info.m_nImgId < TOTAL_IMG_ARCHIVES ? CStreaming::ms_files[info.m_nImgId].m_szName : "?",
			info.m_nImgId < TOTAL_IMG_ARCHIVES ? (unsigned)CStreaming::ms_files[info.m_nImgId].m_StreamHandle : 0);

		// b461: БОЛЬШЕ НЕ ТРОГАЕМ loadState движка. Наша запись NOT_LOADED ломала
		// учёт стриминга: движок освобождал атомик/геометрию модели, на которые
		// ещё ссылались сущности. Отсюда use-after-free: RpAtomicClone на
		// освобождённом m_pRwObject (0x9ad000c162e008, модель 19552, сессия b460)
		// и free мусора в RpGeometryDestroy (0x42ab5af5). Просто ждём кадры:
		// модель просим штатно, состояние движка не подменяем, блокировки нет.
		static int s_nRwNullLog = 0;
		if (s_nRwNullLog < 30) {
			s_nRwNullLog++;
			Log("CreateObject: model %d rwObject NULL — ждём штатной подгрузки (loadState не трогаем)", iModel);
		}
		pGame->RequestModel((uint16_t)iModel, 1);
		if (!m_bPendingCreate) {
			m_bPendingCreate = true;
			m_nPendingStartFrame = (int)CTimer::GetFrameCounter();
			m_nLastRequestFrame = (uint32_t)m_nPendingStartFrame;
		} else if ((int)(CTimer::GetFrameCounter() - (uint32_t)m_nPendingStartFrame) > 36000) {
			LogColThrottled("CreateObject: model %d rwObject так и не появился — пропуск", iModel);
			m_bPendingCreate = false;
		}
		return;
	}

	// b425: подгрузка SAMPCOL-коллизий СНОВА ВЫКЛЮЧЕНА.
	// b423 (без неё) — стабильно; b424 (с ней + пришпиливание) снова упал:
	// SIGSEGV в CCollision::ProcessColModels (битый CColModel у мопеда) и
	// SIGABRT в CColModel::RemoveCollisionVolumes. Значит, портит сам захват
	// общего слота AllSAMPCOLs, а не выгрузка. Пока оставляем выключенным;
	// безопасную реализацию коллизий делаем отдельно.
	if (false && !pModelInfo->GetColModel()) {
		// JP-движок: коллизии кастомных моделей лежат в SAMPCOL.IMG (AllSAMPCOLs.col)
		// и стримятся как псевдомодель 25000+слот. Слот AllSAMPCOLs — последний занятый:
		// sampcol.img обрабатывается в LoadCdDirectory последним.
		//
		// Уроки из логов (08-09.09.2026):
		// 1) Прямое LoadCol ЗАПРЕЩЕНО — метил слот «загружен», но кол не прикреплял.
		// 2) Клиентские каналы (LoadAllRequestedModels) тоже отрава: ставили
		//    loadState=1 без кола.
		// 3) ЕДИНСТВЕННЫЙ проверенный путь (сессия 46523, первый рабочий фикс):
		//    клиентский RequestModel(0x10) + движковый LoadRequestedModels
		//    (0x3B03AC) в цикле — движковый канал сам распарсит .col и прикрепит
		//    колы всем моделям файла.
		// 4) Флаки 09.09.2026: в половине сессий LoadCol идёт по «не first-time»
		//    пути (слот уже инициализирован стартовым LoadAllCollision: диапазон
		//    моделей 14544..14544) и кастомным моделям НИЧЕГО не прикрепляет.
		//    Лечим: сброс ColDef в свежее состояние (ResetColSlot) → движок идёт
		//    через LoadCollisionFileFirstTime → прикрепляет колы всем моделям.
		const int32_t colSlot = CColStore::GetLastColSlot();
		if (colSlot < 0) {
			LogColThrottled("CreateObject: model %d no col and col pool empty, skip", iModel);
			return;
		}
		const int32_t colId = 25000 + colSlot;

		// Пул объектов повторяет CreateObject каждый кадр — попытки троттлим:
		// интервал ~15 секунд (900 кадров при 60 fps). Каждая попытка блокирует
		// игровой поток до 2 секунд (прокачка движкового канала).
		static bool s_bColAttached = false;
		static int s_nColAttempts = 0;
		static uint32_t s_nColLastAttemptFrame = 0;
		const uint32_t nFrame = CTimer::GetFrameCounter();
		if (!s_bColAttached &&
			(s_nColAttempts == 0 || nFrame - s_nColLastAttemptFrame > 900)) {
			s_nColAttempts++;
			s_nColLastAttemptFrame = nFrame;

			// Диагностика (лог НЕ троттлим — попыток мало, по ним видно отраву).
			CStreamingInfo& colInfo = CStreaming::GetInfo(colId);
			CColStore::ColSlotState stBefore;
			CColStore::GetColSlotState(colSlot, stBefore);
			Log("CreateObject: model %d col missing, attempt %d: loadState %d flags 0x%02X imgId %d cdPosn %u cdSize %u; ColDef lo %d hi %d loaded %d flag 0x%02X",
				iModel, s_nColAttempts, (int)colInfo.m_nLoadState, (int)colInfo.m_nFlags,
				(int)colInfo.m_nImgId, colInfo.m_nCdPosn, colInfo.m_nCdSize,
				(int)stBefore.rangeLo, (int)stBefore.rangeHi, (int)stBefore.loaded, (int)stBefore.flag);

			if (stBefore.rangeLo <= stBefore.rangeHi || stBefore.loaded) {
				// КЛЮЧ 09.09.2026: слот уже инициализирован (стартовый LoadAllCollision
				// успел загрузить файл, когда кастомных моделей ещё не было, и оставил
				// диапазон 14544..14544). В таком состоянии LoadCol идёт по «не
				// first-time» пути и кастомным моделям НИЧЕГО не прикрепляет.
				// Сбрасываем ColDef к свежему состоянию — следующий LoadCol пойдёт
				// через LoadCollisionFileFirstTime и прикрепит колы ВСЕМ существующим.
				Log("CreateObject: colId %d slot stale (lo %d hi %d loaded %d), resetting ColDef to fresh", colId,
					(int)stBefore.rangeLo, (int)stBefore.rangeHi, (int)stBefore.loaded);
				CColStore::ResetColSlot(colSlot);
			}
			if (CStreaming::IsModelLoaded(colId)) {
				// Псевдомодель «загружена», а кола нет — снимаем и просим заново.
				CHook::CallFunction<void>(g_libGTASA + 0x3AE4EC, colId); // CStreaming::RemoveModel
			}
			CStreaming::RequestModel(colId, STREAMING_PRIORITY_REQUEST);
			for (int i = 0; i < 20 && !CStreaming::IsModelLoaded(colId); i++) {
				CStreaming::LoadRequestedModels();
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
			}

			// b424: ПРИШПИЛИВАЕМ псевдо-модель SAMPCOL в памяти. Без этого
			// движок выгружает слот коллизий при переходе интерьер↔улица
			// (CStreaming::Update → RemoveModel → RemoveCol) и освобождает
			// CColModel, на которые ещё ссылаются обычные модели → SIGABRT
			// «Pointer tag truncated» в CColModel::RemoveCollisionVolumes.
			// Ставим bGameRequired(0x02) и bKeepInMemory(0x08): второй —
			// именно то, что проверяет движковый путь выгрузки.
			colInfo.m_nFlags |= 0x02 | 0x08;
			Log("CreateObject: colId %d pinned в памяти (flags 0x%02X)", colId, (unsigned)colInfo.m_nFlags);

			CColStore::ColSlotState stAfter;
			CColStore::GetColSlotState(colSlot, stAfter);
			Log("CreateObject: model %d attempt %d done: loadState %d attached %d; ColDef lo %d hi %d loaded %d",
				iModel, s_nColAttempts, (int)colInfo.m_nLoadState, pModelInfo->GetColModel() ? 1 : 0,
				(int)stAfter.rangeLo, (int)stAfter.rangeHi, (int)stAfter.loaded);

			if (pModelInfo->GetColModel()) {
				s_bColAttached = true;
				Log("CreateObject: model %d col attached from SAMPCOL", iModel);
			}
		}

		if (!pModelInfo->GetColModel()) {
			LogColThrottled("CreateObject: model %d col still not attached (colId %d), skip", iModel, colId);
			return;
		}
		LogColThrottled("CreateObject: model %d col attached from SAMPCOL", iModel);
	}

	// b429: НЕ ПРОПУСКАЕМ объект сразу, если кол-модели ещё нет — возможно,
	// SAMPCOL как раз грузится. Держим объект в ожидании до 15 с (900 кадров),
	// FinishCreate повторяется из CObjectPool::Process каждый кадр. Раньше
	// пропуск давал «нет объектов»: за время загрузки SAMPCOL терялись сотни.
	// Если кол-модели нет, create_object падает в
	// CEntity::GetDistanceFromCentreOfMassToBaseOfModel (SIGSEGV 0x8) —
	// поэтому до её появления объект не создаём.
	if (!pModelInfo->GetColModel()) {
		// b441: загрузку кастомных коллизий запускаем ИМЕННО ЗДЕСЬ — первый
		// объект без коллизии означает, что сервер уже прислал объекты и
		// model-info кастомных моделей существуют (на старте игры их ещё нет,
		// см. TryLoadSampColOnce). Попытки троттлятся внутри (~2 с).
		extern bool TryLoadSampColOnce(int iNeedModel);
		TryLoadSampColOnce(iModel);

		if (!m_bPendingCreate) {
			m_bPendingCreate = true;
			m_nPendingStartFrame = (int)CTimer::GetFrameCounter();
			m_nLastRequestFrame = (uint32_t)m_nPendingStartFrame;
		} else if ((int)(CTimer::GetFrameCounter() - (uint32_t)m_nPendingStartFrame) > 36000) {
			// b479: было 900 кадров (~15 с) — объект выбрасывался и пропадал до
			// перезахода. Теперь ждём до 10 минут: коллизия может подгрузиться позже.
			LogColThrottled("CreateObject: model %d без коллизии 600 с — пропуск", iModel);
			m_bPendingCreate = false;
			return;
		}
		return;   // ждём, повторим в следующем кадре
	}

	ScriptCommand(&create_object, iModel, m_vecPos.x, m_vecPos.y, m_vecPos.z, &m_dwGTAId);
	m_pEntity = GamePool_Object_GetAt(m_dwGTAId);

	// b450 диагностика пары create/destroy для объекта, который падает (id 66).
	if (m_dwGTAId < 200 && m_pEntity) {
		RpAtomic* pAt = (RpAtomic*)m_pEntity->m_pRwObject;
		Log("[OBJ66] create id=%d gtaId=%u entity=%p rw=%p w0=%08X geo=%p rep=%p model=%d",
			m_nObjectID, (unsigned)m_dwGTAId, (void*)m_pEntity, (void*)pAt,
			pAt ? *(unsigned*)pAt : 0u,
			pAt ? (void*)pAt->geometry : nullptr,
			pAt ? (void*)pAt->repEntry : nullptr, iModel);
	}

	if (m_pEntity) {
		SetPos(m_vecPos.x, m_vecPos.y, m_vecPos.z);
		InstantRotate(m_vecRotation.x, m_vecRotation.y, m_vecRotation.z);
	}
}

CObject::~CObject()
{
	// b483: освободить имена текстур, которые так и не догрузились.
	for (int i = 0; i < 16; i++) {
		if (m_szPendingTex[i]) { delete[] m_szPendingTex[i]; m_szPendingTex[i] = nullptr; }
	}
	m_nPendingTexFrame = -1;
	// b444: перед уничтожением GTA-объекта проверяем, что слот пула всё ещё
	// принадлежит НАШЕМУ объекту. Если движок успел освободить/переиспользовать
	// слот, destroy_object освободил бы чужую (или уже освобождённую) геометрию —
	// двойное освобождение. Ровно это в логах b443: пачка RPC 47 DestroyObject и
	// через 1 мс free() значения 0x42ab5af5 (float 85.68) в RpGeometryDestroy.
	if (m_dwGTAId)
	{
		CEntityGTA* pCur = m_pEntity ? GamePool_Object_GetAt(m_dwGTAId) : nullptr;
		if (pCur && pCur == m_pEntity)
		{
			// b450 диагностика: следим за объектом, который стабильно фигурирует
			// в вылетах («Last rendered object: 66»): пишем rw/atomic/geometry.
			if (m_dwGTAId < 200) {
				RpAtomic* pAt = (RpAtomic*)pCur->m_pRwObject;
				Log("[OBJ66] destroy id=%d gtaId=%u entity=%p rw=%p w0=%08X geo=%p rep=%p",
					m_nObjectID, (unsigned)m_dwGTAId, (void*)pCur, (void*)pAt,
					pAt ? *(unsigned*)pAt : 0u,
					pAt ? (void*)pAt->geometry : nullptr,
					pAt ? (void*)pAt->repEntry : nullptr);
			}
			ScriptCommand(&destroy_object, m_dwGTAId);
		}
		else
		{
			static int s_nSkipLog = 0;
			if (s_nSkipLog < 100) {
				s_nSkipLog++;
				Log("[OBJDEL] id=%d gtaId=%u: слот уже не наш (entity %p, в пуле %p) — destroy_object пропущен",
					m_nObjectID, (unsigned)m_dwGTAId, (void*)m_pEntity, (void*)pCur);
			}
		}
		m_dwGTAId = 0;
	}
	m_dwMagic = 0xDEAD0B42u;   // b421: объект мёртв — LooksValid теперь false
}

// b425: если затёрт ТОЛЬКО vptr (магия и модель целы) — возвращаем эталон.
// Диагностика b424 показала: кто-то пишет 4 байта в начало CObject
// (значение 0x42ab5af5 ≈ 85.68), объект при этом жив.
bool CObject::RepairVptr()
{
	const uintptr_t vt = *(uintptr_t*)this;
	// b525 (16.11.2026): эталонный vptr — самый надёжный признак. ASLR кладёт
	// libsamp и ниже 0x7000000000 (замер: база 0x6f7b405000, vptr 0x6f7b642638),
	// и прежние абсолютные границы объявляли живой объект битым.
	if (s_pObjVtbl && vt == (uintptr_t)s_pObjVtbl) return true;
	if (vt >= 0x7000000000ull && vt < 0x8000000000ull) return true;   // цел
	if (m_dwMagic != 0x0B420B42u) return false;
	if (m_iModel < 0 || m_iModel >= CModelInfo::NUM_MODEL_INFOS) return false;
	if (!s_pObjVtbl) return false;
	*(void**)this = s_pObjVtbl;
	static int s_nFixLog = 0;
	if (s_nFixLog < 50) {
		s_nFixLog++;
		Log("[OBJFIX] vptr %llx -> %p, id=%d obj=%p model=%d",
			(unsigned long long)vt, s_pObjVtbl, m_nObjectID, (void*)this, m_iModel);
	}
	return true;
}

// b421: «жив ли объект» — см. object.h.
bool CObject::LooksValid() const
{
	const uintptr_t u = (uintptr_t)this;
	// b422: адреса кучи Android 16-значные (0xb4000079xxxxxxxx) — прежние
	// границы 0xb000000000/0xc000000000 были на 12 разрядов короче и отбрасывали
	// ВСЕ объекты (у игрока пропали объекты). Теперь 0xb000..00..c000..00.
	if (u < 0xb000000000000000ull || u >= 0xc000000000000000ull) return false;
	const uintptr_t vt = *(const uintptr_t*)this;
	// b525: сначала сверка с эталоном CObject (снят с живого объекта и не
	// зависит от ASLR); абсолютные границы оставлены запасным вариантом.
	if (!(s_pObjVtbl && vt == (uintptr_t)s_pObjVtbl)) {
		if (vt < 0x7000000000ull || vt >= 0x8000000000ull) return false; // vptr не из libsamp/libGame
	}
	if (m_dwMagic != 0x0B420B42u) return false;
	if (m_iModel < 0 || m_iModel >= CModelInfo::NUM_MODEL_INFOS) return false;
	return true;
}
void CObject::Process(float fElapsedTime)
{
	// b483: повторная догрузка текстур материалов, которые не были готовы в
	// момент SetMaterial. Раз в ~1 с (60 кадров), только пока есть очередь.
	if (m_nPendingTexFrame >= 0)
	{
		const int nFrame = (int)CTimer::GetFrameCounter();
		if (nFrame >= m_nPendingTexFrame)
		{
			bool bAnyLeft = false;
			for (int i = 0; i < 16; i++)
			{
				char* nm = m_szPendingTex[i];
				if (!nm) continue;
				const uintptr_t t = LoadTexture(nm);
				if (t) {
					m_MaterialTexture[i] = t;
					delete[] nm;
					m_szPendingTex[i] = nullptr;
				} else {
					bAnyLeft = true;
				}
			}
			m_nPendingTexFrame = bAnyLeft ? (nFrame + 60) : -1;
		}
	}

	// Прикреплён к игроку (AttachObjectToPlayer / SetPlayerAttachedObject):
	// каждый кадр вешаем объект на матрицу педа: world = R_ped * R_off, pos = ped.pos + R_ped * offset
	if (m_AttachedPlayerID != 0xFFFF && m_pEntity)
	{
		CPlayerPool* pPlayerPool = pNetGame ? pNetGame->GetPlayerPool() : nullptr;
		if (pPlayerPool)
		{
			CRemotePlayer* pPlayer = pPlayerPool->GetAt(m_AttachedPlayerID);
			CPlayerPed* pPlayerPed = pPlayer ? pPlayer->GetPlayerPed() : nullptr;
			if (pPlayerPed && pPlayerPed->m_pPed)
			{
				RwMatrix matPed = pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();

				// R_off = Rz * Ry * Rx (углы сервера в градусах)
				float rx = m_vecAttachedRot.x * (PI / 180.0f);
				float ry = m_vecAttachedRot.y * (PI / 180.0f);
				float rz = m_vecAttachedRot.z * (PI / 180.0f);
				float cx = cosf(rx), sx = sinf(rx);
				float cy = cosf(ry), sy = sinf(ry);
				float cz = cosf(rz), sz = sinf(rz);

				// Столбцы R_off
				CVector c0(cy * cz, cy * sz, -sy);
				CVector c1(sx * sy * cz - cx * sz, sx * sy * sz + cx * cz, sx * cy);
				CVector c2(cx * sy * cz + sx * sz, cx * sy * sz - sx * cz, cx * cy);

				CVector vRight(matPed.right.x, matPed.right.y, matPed.right.z);
				CVector vUp(matPed.up.x, matPed.up.y, matPed.up.z);
				CVector vAt(matPed.at.x, matPed.at.y, matPed.at.z);

				// R = R_ped * R_off
				CVector r0 = vRight * c0.x + vUp * c0.y + vAt * c0.z;
				CVector r1 = vRight * c1.x + vUp * c1.y + vAt * c1.z;
				CVector r2 = vRight * c2.x + vUp * c2.y + vAt * c2.z;

				RwMatrix matObj;
				memset(&matObj, 0, sizeof(RwMatrix));
				matObj.right = { r0.x, r0.y, r0.z };
				matObj.up    = { r1.x, r1.y, r1.z };
				matObj.at    = { r2.x, r2.y, r2.z };
				matObj.pos.x = matPed.pos.x + vRight.x * m_vecAttachedPos.x + vUp.x * m_vecAttachedPos.y + vAt.x * m_vecAttachedPos.z;
				matObj.pos.y = matPed.pos.y + vRight.y * m_vecAttachedPos.x + vUp.y * m_vecAttachedPos.y + vAt.y * m_vecAttachedPos.z;
				matObj.pos.z = matPed.pos.z + vRight.z * m_vecAttachedPos.x + vUp.z * m_vecAttachedPos.y + vAt.z * m_vecAttachedPos.z;

				// CPhysical::Remove
				((void (*)(CEntityGTA*))(*(uintptr_t*)(*(uintptr*)(m_pEntity) + (VER_x32 ? 0x10 : 0x10 * 2))))(m_pEntity);
				m_pEntity->SetMatrix((CMatrix&)matObj);
				m_pEntity->UpdateRW();
				m_pEntity->UpdateRwFrame();
				m_pEntity->Add();
			}
		}
		return;
	}
/*
	if (m_AttachedVehicleID != INVALID_VEHICLE_ID)
	{
		if (pNetGame)
		{
			CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
			if (pVehiclePool)
			{
				CVehicle* pVehicle = pVehiclePool->GetAt(m_AttachedVehicleID);
				if (pVehicle)
				{
					if (pVehicle->m_pVehicle->IsAdded()) {
						this->AttachToVehicle(pVehicle);
					}
				}
			}
		}
		return;
	}

	if (m_AttachedObjectID != INVALID_OBJECT_ID)
	{
		if (pNetGame)
		{
			CObjectPool* pObjectPool = pNetGame->GetObjectPool();
			if (pObjectPool)
			{
				CObject* pObject = pObjectPool->GetAt(m_AttachedObjectID);
				if (pObject) {
					this->AttachToObject(pObject);
				}
			}
		}

		return;
	}

	if (m_byteMoving & 1)
	{
		CVector vecSpeed = { 0.0f, 0.0f, 0.0f };
		RwMatrix matEnt;
        matEnt = m_pEntity->GetMatrix().ToRwMatrix();
		float distance = fElapsedTime * m_fMoveSpeed;
		float remaining = DistanceRemaining(&matEnt);
		uint32_t dwThisTick = GetTickCount();

		float posX = matEnt.pos.x;
		float posY = matEnt.pos.y;
		float posZ = matEnt.pos.z;

		float f1 = ((float)(dwThisTick - m_dwMoveTick)) * 0.001f * m_fMoveSpeed;
		float f2 = m_fDistanceToTargetPoint - remaining;

		if (distance >= remaining)
		{
            m_pEntity->SetVelocity(vecSpeed);
            m_pEntity->SetTurnSpeed(vecSpeed);
			matEnt.pos.x = m_matTarget.pos.x;
			matEnt.pos.y = m_matTarget.pos.y;
			matEnt.pos.z = m_matTarget.pos.z;
			if (m_bNeedRotate) {
				m_quatTarget.GetMatrix(reinterpret_cast<RwMatrix *>(&matEnt));
			}
			m_pEntity->SetMatrix((CMatrix&)matEnt);
            m_pEntity->UpdateRW();
            m_pEntity->UpdateRwFrame();

            m_pEntity->Add();
			StopMoving();
			return;
		}

		if (fElapsedTime <= 0.0f)
			return;

		float delta = 1.0f / (remaining / distance);
		matEnt.pos.x += ((m_matTarget.pos.x - matEnt.pos.x) * delta);
		matEnt.pos.y += ((m_matTarget.pos.y - matEnt.pos.y) * delta);
		matEnt.pos.z += ((m_matTarget.pos.z - matEnt.pos.z) * delta);

		distance = remaining / m_fDistanceToTargetPoint;
		float slerpDelta = 1.0f - distance;

		delta = 1.0f / fElapsedTime;
		vecSpeed.x = (matEnt.pos.x - posX) * delta * 0.02f;
		vecSpeed.y = (matEnt.pos.y - posY) * delta * 0.02f;
		vecSpeed.z = (matEnt.pos.z - posZ) * delta * 0.02f;

		if (FloatOffset(f1, f2) > 0.1f)
		{
			if (f1 > f2)
			{
				delta = (f1 - f2) * 0.1f + 1.0f;
				vecSpeed.x *= delta;
				vecSpeed.y *= delta;
				vecSpeed.z *= delta;
			}

			if (f2 > f1)
			{
				delta = 1.0f - (f2 - f1) * 0.1f;
				vecSpeed.x *= delta;
				vecSpeed.y *= delta;
				vecSpeed.z *= delta;
			}
		}

		m_pEntity->SetVelocity(vecSpeed);
        m_pEntity->ApplyMoveSpeed();

		if (m_bNeedRotate)
		{
			float fx, fy, fz;
			GetRotation(&fx, &fy, &fz);
			distance = m_vecRotationTarget.z - distance * m_vecSubRotationTarget.z;
			vecSpeed.x = 0.0f;
			vecSpeed.y = 0.0f;
			vecSpeed.z = subAngle(remaining, distance) * 0.01f;
			if (vecSpeed.z <= 0.001f)
			{
				if (vecSpeed.z < -0.001f)
					vecSpeed.z = -0.001f;
			}
			else
			{
				vecSpeed.z = 0.001f;
			}

            m_pEntity->SetTurnSpeed(vecSpeed);
            matEnt = m_pEntity->GetMatrix().ToRwMatrix();
			CQuaternion quat;
			quat.Slerp(&m_quatStart, &m_quatTarget, slerpDelta);
			quat.Normalize();
			quat.GetMatrix(reinterpret_cast<RwMatrix *>(&matEnt));
		}
		else
		{
            matEnt = m_pEntity->GetMatrix().ToRwMatrix();
		}

        // CPhysical::Remove
        ((void (*)(CEntityGTA*))(*(uintptr_t*)( *(uintptr*)(m_pEntity) + (VER_x32 ? 0x10 : 0x10*2) )))(m_pEntity);

		m_pEntity->SetMatrix((CMatrix&)matEnt);
        m_pEntity->UpdateRW();
        m_pEntity->UpdateRwFrame();

        m_pEntity->Add();
	}
 */
}

// 0.3.7
void CObject::SetRotation(CVector * vecRotation)
{
	if (m_pEntity && GamePool_Object_GetAt(m_dwGTAId))
	{
		ScriptCommand(&set_object_rotation, m_dwGTAId, vecRotation->x, vecRotation->y, vecRotation->z);
		m_vecRotation.x = vecRotation->x;
		m_vecRotation.y = vecRotation->y;
		m_vecRotation.z = vecRotation->z;
	}
}

// Converts degrees to radians
// keywords: 0.017453292 flt_8595EC
constexpr float DegreesToRadians(float angleInDegrees) {
    return angleInDegrees * PI / 180.0F;
}

void CObject::InstantRotate(float x, float y, float z)
{
    if(!m_pEntity)return;
    x = DegreesToRadians(x);
    y = DegreesToRadians(y);
    z = DegreesToRadians(z);

    // CPhysical::Remove
    ((void (*)(CEntityGTA*))(*(uintptr_t*)( *(uintptr*)(m_pEntity) + (VER_x32 ? 0x10 : 0x10*2) )))(m_pEntity);

    m_pEntity->SetOrientation(x, y, z);

    m_pEntity->UpdateRW();
    m_pEntity->UpdateRwFrame();

    m_pEntity->Add();
}

// 0.3.7
void CObject::GetRotation(float* pfX, float* pfY, float* pfZ)
{
    if (!m_pEntity) return;

    m_pEntity->m_matrix->ConvertToEulerAngles(pfX, pfY, pfZ, 21);

    *pfX = *pfX * 57.295776 * -1.0;
    *pfY = *pfY * 57.295776 * -1.0;
    *pfZ = *pfZ * 57.295776 * -1.0;
}
// 0.3.7
void CObject::RotateMatrix(CVector vecRot)
{
	m_vecRotation = vecRot;

	vecRot.x *= 0.017453292f; // x * pi/180
	vecRot.y *= 0.017453292f; // y * pi/180
	vecRot.z *= 0.017453292f; // z * pi/180

	float cosx = cos(vecRot.x);
	float sinx = sin(vecRot.x);

	float cosy = cos(vecRot.y);
	float siny = sin(vecRot.y);

	float cosz = cos(vecRot.z);
	float sinz = sin(vecRot.z);

	float sinzx = sinz * sinx;
	float coszx = cosz * sinx;

	m_matTarget.right.x = cosz * cosy - sinzx * siny;
	m_matTarget.right.y = coszx * siny + sinz * cosy;
	m_matTarget.right.z = -(siny * cosx);
	m_matTarget.up.x = -(sinz * cosx);
	m_matTarget.up.y = cosz * cosx;
	m_matTarget.up.z = sinx;
	m_matTarget.at.x = sinzx * cosy + cosz * siny;
	m_matTarget.at.y = sinz * siny - coszx * cosy;
	m_matTarget.at.z = cosy * cosx;
}
// 0.3.7
void CObject::ApplyMoveSpeed()
{
	if (m_pEntity)
	{
		float fTimeStep = *(float*)(g_libGTASA + 0xA1A364);

		RwMatrix mat;
        mat = m_pEntity->GetMatrix().ToRwMatrix();
		mat.pos.x += fTimeStep * m_pEntity->GetMoveSpeed().x;
		mat.pos.y += fTimeStep * m_pEntity->GetMoveSpeed().y;
		mat.pos.z += fTimeStep * m_pEntity->GetMoveSpeed().z;
		m_pEntity->SetMatrix((CMatrix&)mat);
	}
}
// 0.3.7
float CObject::DistanceRemaining(RwMatrix* matPos)
{
	float	fSX, fSY, fSZ;
	fSX = (matPos->pos.x - m_matTarget.pos.x) * (matPos->pos.x - m_matTarget.pos.x);
	fSY = (matPos->pos.y - m_matTarget.pos.y) * (matPos->pos.y - m_matTarget.pos.y);
	fSZ = (matPos->pos.z - m_matTarget.pos.z) * (matPos->pos.z - m_matTarget.pos.z);
	return (float)sqrt(fSX + fSY + fSZ);
}

void CObject::SetMaterial(int iModel, int iMaterialIndex, char* txdname, char* texturename, uint32_t dwColor)
{
	if (iMaterialIndex < 0 || iMaterialIndex >= 16)
		return;

	// b322: iModel == 0 — приём «matcolours»: сервер красит объект сплошным цветом,
	// подсовывая пустую модель. PC-клиент и aLyn берут для неё blanktex; у нас
	// ближайший аналог — samp/SAMPWhite (LoadTexture("white") — спец-кейс на неё,
	// см. util.cpp). Если текстуру не нашли — останется родная, но цвет всё равно
	// применится (флаги геометрии в ObjectMaterialCallBack).
	if (iModel == 0)
	{
		m_MaterialTexture[iMaterialIndex] = (uintptr_t)LoadTexture("white");
		m_dwMaterialColor[iMaterialIndex] = dwColor;
		m_iMaterialType[iMaterialIndex] = MATERIAL_TYPE_MATERIAL;
		m_bHasMaterial = true;
		return;
	}

	// Сброс материала: сервер шлёт model=65535 / txd='none' / tex='none'. Вернуть
	// исходную текстуру мы не можем (её не запоминаем) — просто перестаём красить.
	if (iModel == 65535 || texturename[0] == '\0')
	{
		m_MaterialTexture[iMaterialIndex] = 0;
		m_dwMaterialColor[iMaterialIndex] = 0;
		m_iMaterialType[iMaterialIndex] = 0;
		return;
	}

	// RwTextureDestroy здесь НЕ вызываем: текстура берётся из общей БД ресурсов
	// (CUtil::LoadTextureFromDB) и её могут держать другие объекты — уничтожение
	// чужой текстуры это классический SIGSEGV.
	m_MaterialTexture[iMaterialIndex] = (uintptr_t)LoadTexture(texturename);
	// b483: если текстура не загрузилась сейчас (texdb/модель ещё стримятся),
	// запоминаем имя и повторяем в Process. Раньше слот оставался пустым
	// навсегда — отсюда «синие» и недорисованные объекты в первой сцене.
	if (!m_MaterialTexture[iMaterialIndex] && texturename && texturename[0])
	{
		if (m_szPendingTex[iMaterialIndex])
			delete[] m_szPendingTex[iMaterialIndex];
		m_szPendingTex[iMaterialIndex] = new char[strlen(texturename) + 1];
		strcpy(m_szPendingTex[iMaterialIndex], texturename);
		m_nPendingTexFrame = (int)CTimer::GetFrameCounter();
	}
	m_dwMaterialColor[iMaterialIndex] = dwColor;
	m_iMaterialType[iMaterialIndex] = MATERIAL_TYPE_MATERIAL;
	m_bHasMaterial = true;
}

void CObject::SetMaterialText(int index, char* text, int materialSize, char* fontname, int fontSize, bool bold,
	uint32_t dwFontColor, uint32_t dwBackColor, int textAlignment)
{
	if (index < 0 || index >= 16) return;
	if (!text) return;

	if (m_MaterialTextTexture[index]) {
        RwTextureDestroy(reinterpret_cast<RwTexture *>(m_MaterialTextTexture[index]));
		m_MaterialTextTexture[index] = 0;
	}

    m_MaterialTextIndex = index;

	// b324: слот переключён на текст — старая R-текстура (m_MaterialTexture) и её
	// цвет больше не нужны, иначе ObjectMaterialCallBack тянул бы их на объект.
	m_MaterialTexture[index] = 0;
	m_dwMaterialColor[index] = 0;
	m_iMaterialType[index] = MATERIAL_TYPE_TEXT;
	m_iMaterialTextAttempts[index] = 0; // новый текст — новая попытка генерации

	if (m_szMaterialText[index] != nullptr) {
		delete[] m_szMaterialText[index];
		m_szMaterialText[index] = nullptr;
	}

	m_szMaterialText[index] = new char[2048];
	strncpy(m_szMaterialText[index], text, 2047);
	m_szMaterialText[index][2047] = '\0';

	if (textAlignment < 0 || textAlignment > 2) textAlignment = 0; // LEFT/CENTER/RIGHT

	m_iMaterialSize[index] = materialSize;
	m_iMaterialFontSize[index] = fontSize;
	m_dwMaterialFontColor[index] = dwFontColor;
	m_dwMaterialBackColor[index] = dwBackColor;
	m_iMaterialTextAlign[index] = textAlignment;
}

void CObject::ProcessMaterialText()
{
	for (int i = 0; i < 16; i++)
	{
		if (m_iMaterialType[i] == MATERIAL_TYPE_TEXT && m_MaterialTextTexture[i] == 0)
		{
			// b324: генерация — это рендер в текстуру (дорого). При неудаче нельзя
			// крутить её каждый кадр: считаем попытки и после 3-й сдаёмся (иначе
			// и шрифт уползал бы вниз: *0.75f повторялся бы бесконечно).
			if (m_iMaterialTextAttempts[i] >= 3)
			{
				m_iMaterialType[i] = 0;
				Log("[OBJTEX] генерация текстуры не удалась (slot %d)", i);
				continue;
			}

			if (m_iMaterialTextAttempts[i] == 0)
				m_iMaterialFontSize[i] = (int)(m_iMaterialFontSize[i] * 0.75f); // как в PC-клиенте/эталоне
			m_iMaterialTextAttempts[i]++;

			m_MaterialTextTexture[i] = reinterpret_cast<uintptr_t>(pMaterialTextGenerator->Generate(
                    m_szMaterialText[i], m_iMaterialSize[i], m_iMaterialFontSize[i],
                    false, m_dwMaterialFontColor[i], m_dwMaterialBackColor[i],
                    m_iMaterialTextAlign[i]));
			if (m_MaterialTextTexture[i])
				m_bHasMaterialText = true;
		}
	}
}

// b341: предикат для очереди пула (см. CObjectPool::ProcessMaterialText).
bool CObject::NeedsMaterialText()
{
	for (int i = 0; i < 16; i++)
		if (m_iMaterialType[i] == MATERIAL_TYPE_TEXT && m_MaterialTextTexture[i] == 0)
			return true;
	return false;
}

// 0.3.7
void CObject::MoveTo(float fX, float fY, float fZ, float fSpeed, float fRotX, float fRotY, float fRotZ)
{
	// Объект ещё не достроен (b300) — сущности нет, двигать нечего.
	if (!m_pEntity) return;

	RwMatrix mat;
    mat = m_pEntity->GetMatrix().ToRwMatrix();

	if (m_byteMoving & 1) {
		this->StopMoving();
		mat.pos.x = m_matTarget.pos.x;
		mat.pos.y = m_matTarget.pos.y;
		mat.pos.z = m_matTarget.pos.z;

		if (m_bNeedRotate) {
			m_quatTarget.GetMatrix(reinterpret_cast<RwMatrix *>(&mat));
		}

        // CPhysical::Remove
        ((void (*)(CEntityGTA*))(*(uintptr_t*)( *(uintptr*)(m_pEntity) + (VER_x32 ? 0x10 : 0x10*2) )))(m_pEntity);

		m_pEntity->SetMatrix((CMatrix&)mat);
        m_pEntity->UpdateRW();
        m_pEntity->UpdateRwFrame();

        m_pEntity->Add();
	}

	m_dwMoveTick = GetTickCount();
	m_fMoveSpeed = fSpeed;
	m_matTarget.pos.x = fX;
	m_matTarget.pos.y = fY;
	m_matTarget.pos.z = fZ;
	m_byteMoving |= 1;

	if (fRotX <= -999.0f || fRotY <= -999.0f || fRotZ <= -999.0f) {
		m_bNeedRotate = false;
	}
	else
	{
		m_bNeedRotate = true;

		CVector vecRot;
		RwMatrix matrix;
		this->GetRotation(&vecRot.x, &vecRot.y, &vecRot.z);
		m_vecRotationTarget.x = fixAngle(fRotX);
		m_vecRotationTarget.y = fixAngle(fRotY);
		m_vecRotationTarget.z = fixAngle(fRotZ);

		m_vecSubRotationTarget.x = subAngle(vecRot.x, fRotX);
		m_vecSubRotationTarget.y = subAngle(vecRot.y, fRotY);
		m_vecSubRotationTarget.z = subAngle(vecRot.z, fRotZ);

		this->RotateMatrix(CVector{ fRotX, fRotY, fRotZ });
        matrix = m_pEntity->GetMatrix().ToRwMatrix();
		m_quatStart.SetFromMatrix(&matrix);
		m_quatTarget.SetFromMatrix(&m_matTarget);
		m_quatStart.Normalize();
		m_quatTarget.Normalize();
	}

	m_fDistanceToTargetPoint = m_pEntity->GetDistanceFromPoint(m_matTarget.pos.x, m_matTarget.pos.y,
                                                               m_matTarget.pos.z);

	if (pNetGame) {
		CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
		if (pPlayerPool) {
			//pPlayerPool->GetLocalPlayer()->UpdateSurfing();
		}
	}

	// sub_1009F070
}
// 0.3.7
void CObject::StopMoving()
{
	if (!m_pEntity) return;

	CVector vec = { 0.0f, 0.0f, 0.0f };
	m_pEntity->SetVelocity(vec);
	m_pEntity->SetTurnSpeed(vec);

	m_byteMoving &= ~1;
}

// 0.3.7
void CObject::SetAttachedObject(uint16_t ObjectID, CVector* vecPos, CVector* vecRot, bool bSyncRotation)
{

}
// 0.3.7
void CObject::SetAttachedVehicle(uint16_t VehicleID, CVector* vecPos, CVector* vecRot)
{

} 
// 0.3.7
void CObject::AttachToVehicle(CVehicle* pVehicle)
{

}
// 0.3.7
void CObject::AttachToObject(CObject* pObject)
{
    if (GamePool_Object_GetAt(m_dwGTAId)) {
        if (!ScriptCommand(&is_object_attached, m_dwGTAId)) {
            ScriptCommand(&attach_object_to_object,
                          m_dwGTAId,
                          pObject->m_dwGTAId,
                          m_vecAttachedPos.x,
                          m_vecAttachedPos.y,
                          m_vecAttachedPos.z,
                          m_vecAttachedRot.x,
                          m_vecAttachedRot.y,
                          m_vecAttachedRot.z);
        }
    }
} 

bool CObject::AttachedToMovingEntity()
{


	return false;
}

// 0.3.7
void CObject::AttachToPlayer(uint16_t playerId, CVector* vecOffset, CVector* vecRotation, int iIndex)
{
	m_AttachedPlayerID = playerId;
	m_iAttachedIndex = iIndex;
	m_bAttachedToPed = (playerId != 0xFFFF);

	if (playerId != 0xFFFF)
	{
		if (vecOffset) m_vecAttachedPos = *vecOffset;
		if (vecRotation) m_vecAttachedRot = *vecRotation;
	}
	else
	{
		m_vecAttachedPos = CVector(0.0f, 0.0f, 0.0f);
		m_vecAttachedRot = CVector(0.0f, 0.0f, 0.0f);
	}
}

void CObject::SetPos(float x, float y, float z)
{
    if (GamePool_Object_GetAt(m_dwGTAId))
    {
        ScriptCommand(&put_object_at, m_dwGTAId, x, y, z);
    }
}