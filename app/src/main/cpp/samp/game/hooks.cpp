#include <GLES2/gl2.h>
#include <dlfcn.h>      // b286: настоящий GL берётся через dlopen/dlsym
#include <time.h>       // b303: clock_gettime для замера [PERFR]
#include <pthread.h>    // b350: батчирование замка RenderQueue (pthread_mutex_*)
#include <dirent.h>     // b361: сэмплер сна — /proc/self/task
#include "../main.h"
#include "../vendor/armhook/patch.h"
#include "game.h"
#include "../net/netgame.h"
#include "../gui/gui.h"
#include "Textures/TextureDatabase.h"
#include "Textures/TextureDatabaseEntry.h"
#include "Textures/TextureDatabaseRuntime.h"
#include "Scene.h"
#include "sprite2d.h"
#include "Entity/PlayerPedGta.h"
#include "Pools.h"
#include "java/jniutil.h"
#include "game/Models/ModelInfo.h"
#include "MatrixLink.h"
#include "MatrixLinkList.h"
#include "game/Collision/Collision.h"
#include "TxdStore.h"
#include "util/CUtil.h"
#include "util.h"          // b385: LoadTexture (подменная текстура ключа drwtex2)
#include "Coronas.h"
#include "Streaming.h"
#include "References.h"
#include "VisibilityPlugins.h"
#include "game/Animation/AnimManager.h"
#include "FileLoader.h"
#include "Renderer.h"
#include "CrossHair.h"
#include "World.h"
#include "java/jniutil.h"
#include "Widgets/TouchInterface.h"
#include "game/BuildingRemoval.h"
#include <sys/stat.h>                  // b343: FxFlags — stat fx.ini раз в секунду
#include "vendor/inih/cpp/INIReader.h" // b343: живой A/B-пульт эффектов

#include "graphics/ES2VertexBuffer.h"
#include "graphics/RQ_Commands.h"
#include "graphics/RQShader.h"
#include "Mobile/MobileMenu/MobileMenu.h"
#include "Mobile/MobileSettings/MobileSettings.h"
///skip for now later if above is already converted
extern UI* pUI;
extern CGame* pGame;
extern CNetGame *pNetGame;
extern MaterialTextGenerator* pMaterialTextGenerator;
extern CJavaWrapper *pJavaWrapper;

static void (*CFont_PrintString)(float posX, float posY, uint16_t* text);

uint8_t byteInternalPlayer = 0;
CPedGTA* dwCurPlayerActor = 0;
uint8_t byteCurPlayer = 0;

extern "C" uintptr_t get_lib()
{
    return g_libGTASA;
}



// 0.3.7
PLAYERID FindPlayerIDFromGtaPtr(CEntityGTA* pEntity)
{
    if (pEntity == nullptr) return INVALID_PLAYER_ID;

    CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
    CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();

    PLAYERID PlayerID = pPlayerPool->FindRemotePlayerIDFromGtaPtr((CPedGTA*)pEntity);
    if (PlayerID != INVALID_PLAYER_ID) return PlayerID;

    VEHICLEID VehicleID = pVehiclePool->FindIDFromGtaPtr((CVehicleGTA*)pEntity);
    if (VehicleID != INVALID_VEHICLE_ID)
    {
        for (PLAYERID i = 0; i < MAX_PLAYERS; i++)
        {
            CRemotePlayer* pRemotePlayer = pPlayerPool->GetAt(i);
            if (pRemotePlayer && pRemotePlayer->CurrentVehicleID() == VehicleID) {
                return i;
            }
        }
    }

    return INVALID_PLAYER_ID;
}
// 0.3.7
PLAYERID FindActorIDFromGtaPtr(CPedGTA* pPed)
{
    if (pPed) {
        //return pNetGame->GetActorPool()->FindIDFromGtaPtr(pPed);
    }

    return INVALID_PLAYER_ID;
}

/* =============================================================================== */

void RenderEffects() {
//	RenderEffects();
    CHook::CallFunction<void>(g_libGTASA + 0x5C9E04);
    CHook::CallFunction<void>(g_libGTASA + 0x5EC7BC);
//    CRopes::Render();
//    CGlass::Render();
    CHook::CallFunction<void>(g_libGTASA + 0x5D32E4);
    CVisibilityPlugins::RenderReallyDrawLastObjects();
    CCoronas::Render();

    // FIXME
    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);
    auto g_fx = *(uintptr_t *) (g_libGTASA + 0xA5BC20);
    CHook::CallFunction<void>(g_libGTASA + 0x4D5020, &g_fx, TheCamera.m_pRwCamera, false);

    CHook::CallFunction<void>(g_libGTASA + 0x5FA3B8);
    CHook::CallFunction<void>(g_libGTASA + 0x6F4AA0);
    CHook::CallFunction<void>(g_libGTASA + 0x5CD7EC);
    //   CClouds::VolumetricCloudsRender();
////    if (CHeli::NumberOfSearchLights || CTheScripts::NumberOfScriptSearchLights) {
////        CHeli::Pre_SearchLightCone();
////        CHeli::RenderAllHeliSearchLights();
////        CTheScripts::RenderAllSearchLights();
////        CHeli::Post_SearchLightCone();
////    }
    CHook::CallFunction<void>(g_libGTASA + 0x702670);
////    if (CReplay::Mode != MODE_PLAYBACK && !CPad::GetPad(0)->DisablePlayerControls) {
////        FindPlayerPed()->DrawTriangleForMouseRecruitPed();
////    }
    CHook::CallFunction<void>(g_libGTASA + 0x5EEFA8);
//    //CVehicleRecording::Render();
    CHook::CallFunction<void>(g_libGTASA + 0x5DE58C);
//    //CRenderer::RenderFirstPersonVehicle();
    CHook::CallFunction<void>(g_libGTASA + 0x5E2C9C);

    //DebugModules::Render3D();
}

void MainLoop();

// ЗАМЕР b321: цена ВСЕГО нашего 2D-слоя за окно 5 с — от конца движкового
// MainLoop до конца хука: пул объектов, текстдравы, мировой слой ImGui,
// ImGui-виджеты (кнопки, чат, диалоги). Это ровно то, чего нет в стоковом
// клиенте, и главный подозреваемый в отставании от sampunity (у них
// интерфейс — Java-слой поверх SurfaceView). Печатает [PERFW].
// Объявлено ДО Render2dStuff_hook: он эти счётчики наполняет.
uint64_t g_nPerfUiNs = 0;
uint32_t g_nPerfUiWorstMs = 0;

// b341: разбивка UI-блока по частям — чтобы видеть, КУДА уходит UI-время
// (в мэрии 64-95 мс/с), а не только сколько его всего. Печатает [PERFW].
uint64_t g_nPerfUiObjNs = 0;     // ObjectPool::Process + ProcessMaterialText
uint64_t g_nPerfUiSnapNs = 0;    // TextDrawPool::SnapshotProcess
uint64_t g_nPerfUiWorldNs = 0;   // UI::renderWorldLayer (ники, 3D-надписи)
uint64_t g_nPerfUiDrawNs = 0;    // TextDrawPool::Draw + приборы экрана
uint64_t g_nPerfUiImGuiNs = 0;   // UI::render (кнопки, чат, диалоги)

// b341: разница двух меток в наносекундах (для разбивки UI-блока).
static inline uint64_t PerfNs(const timespec& a, const timespec& b)
{
    return (uint64_t)(b.tv_sec - a.tv_sec) * 1000000000ull + (uint64_t)(b.tv_nsec - a.tv_nsec);
}

void FxFlags_Tick();   // b343: перечитывает GTA/SAMP/fx.ini (раз в секунду)
void FxFlags_Load();   // b343

// ============================================================================
// b371: ОКНО НАШЕГО СЛОЯ. Пока оно открыто, хук замка очереди (qm_lock_hook,
// ниже) НЕ скипает замок — наш слой берёт его как в движке, и сброс кольца
// (его делает поток RQ под этим же замком) не может угодить внутрь пакета
// слоя. Так лечится мерцание: без замка публикация P=W попадала в сброс, и
// опубликованные, но ещё не разобранные команды слоя пропадали на один кадр.
// Замок берут ТОЛЬКО пакеты нашего слоя (2–8 за кадр); тысячи пакетов движка
// по-прежнему идут без замка — 60 к/с это не задевает (b363).
// Счётчик ставит/снимает сам игровой поток (вложенность — счётчик, а не флаг).
// ============================================================================
int      g_qmOurHold = 0;      // >0 — сейчас рисуется наш слой (__atomic_*)
uint64_t g_qmOurReal = 0;      // сколько замков взято по-настоящему в нашем слое
static inline void qmOurLayerBegin() { __atomic_add_fetch(&g_qmOurHold, 1, __ATOMIC_RELAXED); }
static inline void qmOurLayerEnd()   { __atomic_sub_fetch(&g_qmOurHold, 1, __ATOMIC_RELAXED); }

// b372: ВОРОТА СБРОСА КОЛЬЦА — лечение чёрных текстур при повороте камеры.
// Подробный разбор и протокол — ниже, у qm_setsafe_hook; здесь состояние и
// счётчики (объявлены вверху: их печатает прибор [FLKW] из Render2dStuff_hook).
//   g_qmResetGate — 1 = поток RQ прямо сейчас обнуляет кольцо (P=W=R=начало);
//                   пачка GT, увидев это, берёт НАСТОЯЩИЙ замок вместо скипа.
//   g_qmGateNs    — когда поставлены (страховка: снять, если залипли > 5 мс).
static int      g_qmResetGate = 0;
static uint64_t g_qmGateNs = 0;
static uint64_t g_qmGateBack = 0;      // GT ушёл на настоящий замок из-за ворот
static uint64_t g_qmGateWaits = 0;     // сбросов, где пришлось ждать пачку GT
static uint64_t g_qmGateWaitNs = 0, g_qmGateWaitMaxNs = 0;
static uint64_t g_qmGateRedrain = 0;   // команд добирано в воротах (иначе пропали бы)
static uint64_t g_qmGateTimeout = 0;   // предохранитель сработал (ждали > 3 мс)
static uint64_t g_qmGateOff = 0;       // 1 = ворота ВЫКЛ (серия отказов)
static int      g_qmGateConsec = 0;    // отказов подряд
// b373: ПРЯМОЙ ДЕТЕКТОР ПОТЕРИ. Сброс обнуляет R=P=W=начало, поэтому всё, что
// осталось в кольце к моменту SetSafe, будет СТЁРТО. Штатный дренаж сброса должен
// был всё разобрать, но у него есть выход по CanGameRender — тогда команды
// (в т.ч. вызовы текстур объектов) пропадут ровно на один кадр. Считаем байты
// [R,P) НА ВХОДЕ в ворота: pend>0 = стёрли бы; наш добор их вытаскивает.
static uint64_t g_qmSetsafe = 0;       // сколько раз движок доходил до сброса кольца
static uint64_t g_qmPendHit = 0;       // сбросов, где в кольце ЧТО-ТО висело
static uint64_t g_qmPendBytes = 0;     // сколько байт висело (суммарно)
static uint64_t g_qmPendMax = 0;       // максимум за один сброс
static uint64_t g_qmInFlight = 0;      // b373: сбросов, когда пачка GT была В ПОЛЁТЕ
                                       // (экспозиция гонки; считается в ОБОИХ плечах)

// b405: признак «GL-поток уже рисует». Нужен прибору [TEXD]: RwRasterLock
// внутри зовёт emu_glReadPixels и требует ТЕКУЩИЙ GL-контекст. Вызов из
// NvUtilInit_hook (старт, контекста нет) уронил бы игру на запуске.
static int s_nGlReady = 0;

void(*Render2dStuff)();
extern void EnsureSampColLoadedOnce();   // b428: одноразовая загрузка коллизий SAMPCOL
extern volatile uint32_t g_nGameHeartbeat;   // b462: сторож зависаний
static int g_bUiEarly = 0;   // b493: копия g_fxFlags.uiearly (сам FxFlags объявлен ниже хука)
static int g_bUiEnd = 0;     // b494: копия g_fxFlags.uiend
static int g_bRqPerf = 0;    // b577: копия g_fxFlags.rqperf — тихий лог [FLKQ]/[FLKW]/[RQW] в релизе
void Render2dStuff_hook()
{
    ++g_nGameHeartbeat;
    // b491: РЕШАЮЩИЙ ПРИБОР «потеря команды в кольце». GT и RQ считают байты
    // команд (g_gtAppBytes — из W в этом хуке, g_rqAppBytes — в ProcessAll).
    // Перед показом движок зовёт RenderQueue::Finish() и ЖДЁТ разбора очереди
    // (ShowRaster 0x778440), поэтому за кадр счётчики обязаны сойтись. Если
    // разница GT-RQ скачком выросла — GT записал команды, которых RQ не видел
    // (сброс кольца съел), и это ровно кадр с пропажей нашего слоя. Если
    // разница ровная — команда исполнена, кадр теряется на показе/GL.
    {
        static long long s_nPrevDiff = 0;
        static bool s_bDiffInit = false;
        const long long nGt = (long long)__atomic_load_n(&g_gtAppBytes, __ATOMIC_RELAXED);
        const long long nRq = (long long)__atomic_load_n(&g_rqAppBytes, __ATOMIC_RELAXED);
        const long long nDiff = nGt - nRq;
        if (s_bDiffInit)
        {
            const long long nDelta = nDiff - s_nPrevDiff;
            // b539 (18.11.2026): прибор b491 шумит — счётчики GT/RQ расходятся
            // примерно на 0.9 МБ КАЖДЫЙ кадр (видно в логе подряд), признака
            // потери в этом нет. Пока не переделан — молчим, иначе лог растёт
            // на сотни мегабайт за сессию.
            (void)nDelta;
        }
        s_nPrevDiff = nDiff;
        s_bDiffInit = true;
    }
    s_nGlReady = 1;   // b405: дальше FxFlags_Load может трогать растр
    FxFlags_Tick();   // b343: живой переключатель эффектов (fx.ini)
    // b428: грузим кастомные коллизии ДО обработки сетевых RPC этого кадра
    // (MainLoop создаёт объекты/пикапы — им нужна уже готовая коллизия).
    EnsureSampColLoadedOnce();
    Render2dStuff();

    // b493: ЭКСПЕРИМЕНТ uiearly — наш слой СРАЗУ после движкового Render2dStuff(),
    // а не в самом конце кадра. Различает «позиция слоя относительно показа»
    // и «текстура/состояние GL».
    if (g_bUiEarly && !g_bUiEnd && pUI)
    {
        qmOurLayerBegin();
        pUI->render();
        qmOurLayerEnd();

        // b530 (16.11.2026): ТЕКСТДРАВЫ — та же страховка, что b495/b496 дали
        // ImGui-слою. Серверные текстдравы (бейдж SAMP/LEGACY, иконки, 3D-текст)
        // рисуются движковыми 2D-примитивами ПОЗДНО, после MainLoop; в движении
        // их пакет иногда попадает за команду показа кадра — и они исчезают на
        // кадр, хотя наш ImGui-слой (двойная отрисовка) остаётся. Ранняя копия
        // идёт до MainLoop (состояние прошлого кадра — для статичных надписей
        // это неважно), поздняя остаётся поверх мирового слоя, как было.
        if (pNetGame && pNetGame->GetTextDrawPool())
        {
            qmOurLayerBegin();
            pNetGame->GetTextDrawPool()->Draw();
            qmOurLayerEnd();
        }
    }

    MainLoop();

    // ЗАМЕР b321: сколько ВЕСЬ наш 2D-слой добавляет к кадру движка —
    // от конца MainLoop до конца хука. См. g_nPerfUiNs.
    timespec tsOur2d0;
    clock_gettime(CLOCK_MONOTONIC, &tsOur2d0);

    // ПРИБОР (b306): следим за байтом паузы движка — тот же, что читает
    // CGame::IsGamePaused (0xA1A378). Пока он 1, наши тач-события уходят
    // мимо UI (см. AND_TouchEvent_hook). Печатаем только переходы.
    {
        static uint8_t s_bLastPauseByte = 255;
        uint8_t bPauseNow = *(uint8_t*)(g_libGTASA + 0xA1A378);
        if (bPauseNow != s_bLastPauseByte) {
            s_bLastPauseByte = bPauseNow;
            Log("[PAUSE] байт паузы движка 0xA1A378 = %u", (unsigned)bPauseNow);
        }
    }

    // b341: тайм-метки частей UI-блока (печатает [PERFW], см. g_nPerfUi*Ns).
    // Стартуют от начала окна: если блок пропущен (пауза), части не растут.
    timespec tsUiObj = tsOur2d0, tsUiSnap = tsOur2d0, tsUiWorld = tsOur2d0, tsUiDraw = tsOur2d0;

    if (pNetGame && pGame && !pGame->IsGamePaused())
    {
        CObjectPool* pObjectPool = pNetGame->GetObjectPool();
        if (pObjectPool) {
            pObjectPool->Process();
            pObjectPool->ProcessMaterialText();
        }
        clock_gettime(CLOCK_MONOTONIC, &tsUiObj);
        g_nPerfUiObjNs += PerfNs(tsOur2d0, tsUiObj);

        CTextDrawPool* pTextDrawPool = pNetGame->GetTextDrawPool();
        // Снимки превью (стиль 5) должны создаваться и ПРИ ОТКРЫТОМ инвентаре:
        // select-mode включается ДО того, как сервер присылает слоты, а при
        // переключении страниц стрелками слоты пересоздаются — раньше снимки
        // делались только после закрытия select-mode (диалог trade/exit),
        // и превью предметов не появлялись до этого момента.
        if (pTextDrawPool) {
            pTextDrawPool->SnapshotProcess();
        }
        clock_gettime(CLOCK_MONOTONIC, &tsUiSnap);
        g_nPerfUiSnapNs += PerfNs(tsUiObj, tsUiSnap);

        // Мировой слой ImGui — ники игроков и 3D-надписи (Create3DTextLabel) —
        // ОБЯЗАН уйти в кадр ДО текстдравов, иначе он висит поверх инвентаря.
        // Эти надписи привязаны к мировым координатам, т.е. принадлежат
        // 3D-проходу: в PC-клиенте 0.3.7 они рисуются раньше текстдравов, и
        // панель инвентаря их перекрывает. Подробности — у UI::renderWorldLayer.
        if (pUI) {
            qmOurLayerBegin();   // b371: окно нашего слоя — замок очереди берём как в движке
            pUI->renderWorldLayer();
            qmOurLayerEnd();
        }
        clock_gettime(CLOCK_MONOTONIC, &tsUiWorld);
        g_nPerfUiWorldNs += PerfNs(tsUiSnap, tsUiWorld);

        // Рисуем обычные текстовые надписи (спидометр, бензин и т.п.).
        // Раньше Draw() никто не вызывал — весь текст с сервера был невидим.
        // (В клиенте Black Russia этот вызов стоит здесь же, после Render2dStuff.)
        if (pTextDrawPool) {
            pTextDrawPool->Draw();
        }

        // ЗАМЕР b201 — ЧТО ВИДНО НА ЭКРАНЕ (см. textdraw.cpp). Строго после
        // Draw(): кадр уже собран, и чтение экрана отвечает числами на вопрос,
        // который до сих пор решался только словами игрока, — нарисовано ли
        // превью модели. Три чтения за прогон, не чаще раза в секунду.
        extern void ProbeScreenTextDraws();
        ProbeScreenTextDraws();

        // ЗАМЕР b205 — ЧТО ВООБЩЕ НА ЭКРАНЕ: мировой кадр или чернота. Отвечает
        // на вопрос, который до сих пор решался словами игрока: «персонажа не
        // видно, потому что его нет» или «не видно, потому что экран чёрный».
        // active=0 в строке = игрок ещё не заспавнен, то есть это экран выбора.
        bool bLocalActive = false;
        if (pNetGame && pNetGame->GetPlayerPool() && pNetGame->GetPlayerPool()->GetLocalPlayer())
        {
            bLocalActive = pNetGame->GetPlayerPool()->GetLocalPlayer()->m_bIsActive;
        }
        extern void ProbeClassSelectionScreen(bool bLocalActive);
        ProbeClassSelectionScreen(bLocalActive);

        clock_gettime(CLOCK_MONOTONIC, &tsUiDraw);
        g_nPerfUiDrawNs += PerfNs(tsUiWorld, tsUiDraw);
    }

    // ImGui-слой (мобильные кнопки, чат, диалоги) рисуем всегда: в клиенте,
    // с которого переносим вид, кнопки управления видны и при открытом
    // инвентаре. Раньше слой отключался в select-mode, и кнопки исчезали.
    // Ники и 3D-надписи сюда больше НЕ входят — они ушли выше, под текстдравы.
    // b493: при uiearly слой уже нарисован выше — этот блок (с приборами)
    // пропускаем, чтобы не рисовать дважды.
    if (pUI && !g_bUiEnd)
    {
        // b365: ПРИБОР «мерцание нашего слоя». Кольцо очереди вокруг нашего
        // слоя: если указатель записи W (+1128) не сдвинулся за время render(),
        // значит движок не взял НИ ОДНОЙ нашей команды — и слой пропал не
        // из-за вершин (бит 0x10). Остальные биты считает renderDrawData
        // (gui/imguiwrapper.cpp), там же рисуются канарейки и плашка.
        static uint64_t s_nFlkFrame = 0;
        uint64_t q = *(volatile uint64_t*)(g_libGTASA + 0xD13A98);
        uint64_t w0 = 0, w1 = 0, qP = 0, qEnd = 0;
        if (q) {
            w0   = *(volatile uint64_t*)(q + 1128);   // W — пишет наш поток
            qP   = *(volatile uint64_t*)(q + 1120);   // P — опубликовано потоку отрисовки
            qEnd = *(volatile uint64_t*)(q + 1048);
        }
        g_flkBits = 0;
        s_nFlkFrame++;
        // b366: сколько байт команд дописал игровой поток (разница W между кадрами).
        // b368: скачок назад = ОБХОД КОЛЬЦА, и его теперь считаем правильно по
        // геометрии (beg/end), а не пропускаем. Пропуск и давал в b366 ровно
        // двойное расхождение с RQ: кольцо 1 МБ при ~30 МБ/с обходится ~30 раз
        // в секунду, то есть примерно каждая вторая выборка «раз в секунду»
        // попадала на обход и теряла целую секунду байт.
        static uint64_t s_gtWPrev = 0;
        if (w0)
        {
            if (s_gtWPrev)
            {
                if (w0 >= s_gtWPrev) g_gtAppBytes += (w0 - s_gtWPrev);
                else
                {
                    uint64_t qBeg = *(volatile uint64_t*)(q + 1040);
                    if (qEnd > qBeg && s_gtWPrev >= qBeg && w0 <= qEnd)
                        g_gtAppBytes += (qEnd - s_gtWPrev) + (w0 - qBeg);   // хвост + начало
                }
            }
            s_gtWPrev = w0;
        }
        // b367: раз в секунду — ГЕОМЕТРИЯ кольца очереди (начало/конец/P/W). Нужна,
        // чтобы понять счётчик [FLKB]: если кольцо маленькое и за кадр обходится
        // целиком, мой счётчик «скачок назад пропускаем» теряет половину байт.
        // b577: печать и счётчики ворот — только при rqperf=1 (прибор); в релизе тихо.
        if (q && g_bRqPerf)
        {
            static uint64_t s_nQMs = 0;
            timespec tsQ;
            clock_gettime(CLOCK_MONOTONIC, &tsQ);
            uint64_t nQMs = (uint64_t)tsQ.tv_sec * 1000ull + (uint64_t)tsQ.tv_nsec / 1000000ull;
            if (nQMs - s_nQMs > 1000)
            {
                s_nQMs = nQMs;
                uint64_t qBeg = *(volatile uint64_t*)(q + 1040);
                Log("[FLKQ] кольцо beg=%llx end=%llx размер=%llu P=%llx W=%llx незабранных=%lld",
                    (unsigned long long)qBeg, (unsigned long long)qEnd,
                    (unsigned long long)(qEnd - qBeg),
                    (unsigned long long)qP, (unsigned long long)w0,
                    (long long)(w0 - qP));
                // b369: что делало КОЛЬЦО за время нашего слоя за эту секунду.
                // b370: бит 0x800/счётчик «с затиранием» — обход кольца, при
                // котором читатель R остался внутри только что записанного нами
                // куска (значит мы переписали непрочитанные команды). Если секунды
                // с мерцанием на видео совпадут с ненулевым «с затиранием» —
                // корень найден, и лечить надо не вершины, а этот обход.
                Log("[FLKW] за секунду: обходов внутри слоя=%u, из них с затиранием=%u, наши не опубликованы=%u, байт слоя=%u (кусок=%d) | b371 замков взято=%llu (0 = скип всё ещё активен!)",
                    g_flkWrapInLayer, g_flkRewindLost, g_flkNoPublish, g_flkLayerBytes, g_flkChunk,
                    (unsigned long long)g_qmOurReal);
                // b372: ворота сброса кольца — сколько сбросов ждали пачку GT, сколько
                // команд спасено добором, сколько раз GT ушёл на настоящий замок.
                Log("[RQW] b372 ворота: сбросов=%llu в полёте=%llu с ожиданием=%llu (сред=%.1fмкс макс=%.0fмкс) добирано команд=%llu | висело в кольце: %llu раз, %llu байт, макс %llu | GT на замок=%llu | отказов=%llu выкл=%llu",
                    (unsigned long long)g_qmSetsafe, (unsigned long long)g_qmInFlight,
                    (unsigned long long)g_qmGateWaits,
                    g_qmGateWaits ? (double)g_qmGateWaitNs / (double)g_qmGateWaits / 1e3 : 0.0,
                    (double)g_qmGateWaitMaxNs / 1e3,
                    (unsigned long long)g_qmGateRedrain,
                    (unsigned long long)g_qmPendHit, (unsigned long long)g_qmPendBytes,
                    (unsigned long long)g_qmPendMax,
                    (unsigned long long)g_qmGateBack,
                    (unsigned long long)g_qmGateTimeout, (unsigned long long)g_qmGateOff);
                g_flkWrapInLayer = 0; g_flkNoPublish = 0; g_flkLayerBytes = 0; g_flkRewindLost = 0;
                g_qmOurReal = 0;
                g_qmGateWaits = g_qmGateWaitNs = g_qmGateWaitMaxNs = 0;
                g_qmGateRedrain = g_qmGateBack = g_qmGateTimeout = 0;
                g_qmSetsafe = g_qmPendHit = g_qmPendBytes = g_qmPendMax = g_qmInFlight = 0;
            }
        }
        // b370: РЕЗКИЙ ЗАМЕР — ровно вокруг нашего слоя. Прежний w0 читался в
        // НАЧАЛЕ кадра, поэтому «обход кольца» ловился почти на каждом кадре
        // (кольцо 1 МБ обходится ~30 раз в секунду) и ничего не различал. Теперь
        // W, P и R берём ПРЯМО ПЕРЕД render(): обход между этими двумя чтениями
        // случился именно тогда, когда мы писали свой слой.
        uint64_t wA = 0, pA = 0, rA = 0;
        if (q) {
            wA = *(volatile uint64_t*)(q + 1128);
            pA = *(volatile uint64_t*)(q + 1120);
            rA = *(volatile uint64_t*)(q + 1112);
        }
        qmOurLayerBegin();   // b371: окно нашего слоя — замок очереди берём как в движке
        pUI->render();
        qmOurLayerEnd();
        if (q) {
            w1 = *(volatile uint64_t*)(q + 1128);
            if (w1 == wA) g_flkBits |= 0x10;
            // b370: обход кольца во время нашего слоя + ГЛАВНОЕ — затёр ли он
            // непрочитанное. Читатель R должен был уже пройти начало кольца; если
            // он остался ВНУТРИ только что записанного нами куска [beg..w1), мы
            // переписали команды, которых поток отрисовки ещё не прочитал, и он
            // прочитает мусор. Это подозреваемый корень мерцания: бит 0x800.
            if (w1 < wA) {
                g_flkBits |= 0x200; g_flkWrapInLayer++;
                uint64_t qBeg = *(volatile uint64_t*)(q + 1040);
                if (rA >= qBeg && rA < w1) { g_flkBits |= 0x800; g_flkRewindLost++; }
            }
            else         { g_flkLayerBytes += (unsigned)(w1 - wA); }
            // b369: наши команды остались НЕопубликованными (P != W) — слой
            // ушёл в кольцо, но поток отрисовки его не увидит (бит 0x400).
            uint64_t wP1 = *(volatile uint64_t*)(q + 1120);
            if (wP1 != w1) { g_flkBits |= 0x400; g_flkNoPublish++; }
        }
        if (g_flkBits)
        {
            static uint64_t s_nLastFlkLogMs = 0;
            timespec tsFlk;
            clock_gettime(CLOCK_MONOTONIC, &tsFlk);
            uint64_t nFlkMs = (uint64_t)tsFlk.tv_sec * 1000ull + (uint64_t)tsFlk.tv_nsec / 1000000ull;
            if (g_flkBits != g_flkLastBits || nFlkMs - s_nLastFlkLogMs > 1000)
            {
                s_nLastFlkLogMs = nFlkMs;
                Log("[FLK] f=%llu bits=%03X rawZ=%g useZ=%g rawR=%g useR=%g disp=%dx%d vtx=%d cmds=%d wA=%llx->%llx rA=%llx pA=%llx end=%llx fix=%d",
                    (unsigned long long)s_nFlkFrame, g_flkBits,
                    g_flkRawZ, g_flkUseZ, g_flkRawR, g_flkUseR,
                    g_flkDispW, g_flkDispH, g_flkVtx, g_flkCmds,
                    (unsigned long long)wA, (unsigned long long)w1,
                    (unsigned long long)rA, (unsigned long long)pA,
                    (unsigned long long)qEnd, g_flkFixMode);
            }
            g_flkLastBits = g_flkBits;
            g_flkHold = 120;   // ~2 с: иначе пропажу одного кадра на видео не поймать
        }
        g_flkP = qP; g_flkW = w0; g_flkEnd = qEnd;
        if (g_flkHold > 0) g_flkHold--;
    }
    {
        timespec tsUiImGui;
        clock_gettime(CLOCK_MONOTONIC, &tsUiImGui);
        g_nPerfUiImGuiNs += PerfNs(tsUiDraw, tsUiImGui);
    }

    // ЗАМЕР b321: закрываем окно нашего 2D-слоя. Худший кадр окна — отдельно:
    // если средняя цена мала, а максимум велик, виноват не слой, а разовый
    // всплеск (достройка модели, чтение экрана и т.п.).
    timespec tsOur2d1;
    clock_gettime(CLOCK_MONOTONIC, &tsOur2d1);
    uint64_t nUiNs = (uint64_t)(tsOur2d1.tv_sec - tsOur2d0.tv_sec) * 1000000000ull
                   + (uint64_t)(tsOur2d1.tv_nsec - tsOur2d0.tv_nsec);
    g_nPerfUiNs += nUiNs;
    uint32_t nUiMs = (uint32_t)(nUiNs / 1000000ull);
    if (nUiMs > g_nPerfUiWorstMs) g_nPerfUiWorstMs = nUiMs;
}

// b494: ОТРИСОВКА СЛОЯ В КОНЦЕ КАДРА, ДО ПОКАЗА. DoRWStuffEndOfFrame (0x49807C)
// вызывает RsCameraShowRaster → _rwOpenGLRasterShowRaster: RenderQueue::Finish()
// (ждёт разбора очереди) → команда swap. Рисуем наш ImGui-слой ПЕРЕД оригиналом:
// он попадает в кольцо после ВСЕХ движковых 2D-команд (поверх текстдравов!) и
// ГАРАНТИРОВАННО до команды показа. Это закрывает гонку «слой попал после swap»
// (опыт b493 uiearly: 0 пропаж за 28.6 с против 4–7, но слой был под текстдравами).
void (*DoRWStuffEndOfFrame_orig)(bool) = nullptr;
void DoRWStuffEndOfFrame_hook(bool a1)
{
    if (g_bUiEnd && pUI)
    {
        qmOurLayerBegin();
        pUI->render();
        qmOurLayerEnd();
    }
    if (DoRWStuffEndOfFrame_orig) DoRWStuffEndOfFrame_orig(a1);
}

/* =============================================================================== */

/* =============================================================================== */

void(*CRadar_DrawRadarGangOverlay)(uint32_t unk);
void CRadar_DrawRadarGangOverlay_hook(uint32_t unk)
{
    if (pNetGame)
    {
        CGangZonePool *pGangZonePool = pNetGame->GetGangZonePool();
        	if (pGangZonePool) {
        	pGangZonePool->Draw(unk);
        }
    }
}

int (*CRadar__SetCoordBlip)(int r0, float X, float Y, float Z, int r4, int r5, char *name);
int CRadar__SetCoordBlip_hook(int r0, float X, float Y, float Z, int r4, int r5, char *name)
{
    if (pNetGame && !strncmp(name, "CODEWAY", 7))
    {
        float findZ = CWorld::FindGroundZForCoord(X, Y) + 1.5f;
        CVector pos = { X, Y, findZ - 1.5f };

        RakNet::BitStream bsSend;
        bsSend.Write(X);
        bsSend.Write(Y);
        bsSend.Write(findZ);
        pNetGame->GetRakClient()->RPC(&RPC_MapMarker, &bsSend, HIGH_PRIORITY, RELIABLE, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
    }

    return CRadar__SetCoordBlip(r0, X, Y, Z, r4, r5, name);
}

void (*CRadar_ClearBlip)(uint32_t a2);
void CRadar_ClearBlip_hook(uint32_t a2)
{
    uintptr_t dwRetAddr = 0;
    GET_LR(dwRetAddr);

    if ((uint16_t)a2 > 249) {
        LOGI("[CRadar::ClearBlip]: Invalid blip ID (%d) called from 0x%X", (uint16_t)a2, dwRetAddr);
        return;
    }
    CRadar_ClearBlip(a2);
}

/* =============================================================================== */

typedef struct {
    CVector     vecPosObject;
    CQuaternion m_qRotation;
    int32       wModelIndex;
    union {
        struct { // CFileObjectInstanceType
            uint32 m_nAreaCode : 8;
            uint32 m_bRedundantStream : 1;
            uint32 m_bDontStream : 1; // Merely assumed, no countercheck possible.
            uint32 m_bUnderwater : 1;
            uint32 m_bTunnel : 1;
            uint32 m_bTunnelTransition : 1;
            uint32 m_nReserved : 19;
        };
        uint32 m_nInstanceType;
    };
    int32 m_nLodInstanceIndex; // -1 - without LOD model
} stLoadObjectInstance;
VALIDATE_SIZE(stLoadObjectInstance, (VER_x32 ? 0x28 : 0x28));

CEntityGTA* (*CFileLoader__LoadObjectInstance)(CFileObjectInstance *pObject, const char *pName);
CEntityGTA* CFileLoader__LoadObjectInstance_hook(CFileObjectInstance *pObject, const char *pName)
{
    CEntityGTA* pEntity = CFileLoader__LoadObjectInstance(pObject, pName);

    // СНОС СТАНДАРТНЫХ ЗДАНИЙ по списку от сервера (RPC 43 RemoveBuildingForPlayer).
    // Через эту функцию проходит КАЖДЫЙ объект карты: строковый
    // CFileLoader::LoadObjectInstance (0x4918f4) разбирает строку IPL через sscanf и
    // вызывает структурный (0x491984) — проверено дизассемблером, вызов там один.
    // Значит здесь ловятся и те здания, которые подгружаются стримингом УЖЕ ПОСЛЕ
    // того, как сервер прислал снос (в пулах их на тот момент ещё не было).
    //
    // Порядок именно такой — сначала движок создаёт объект, потом мы его прячем.
    // Подменять модель на 19300 или возвращать nullptr рискованно: вызывающий код
    // движка может не ожидать NULL. Прятанье уже написано в RemoveBuildingByPtr.
    if (pEntity && CBuildingRemoval::IsRemoved((uint32_t)pObject->m_nModelId, pObject->m_vecPosition))
    {
        static int s_nHidden = 0;
        if ((s_nHidden++ % 10) == 0)
            Log("[BUILDREM] стриминг: спрятано #%d, модель %d в %.1f %.1f %.1f",
                s_nHidden, pObject->m_nModelId,
                pObject->m_vecPosition.x, pObject->m_vecPosition.y, pObject->m_vecPosition.z);

        CBuildingRemoval::RemoveBuildingByPtr(pEntity);
    }

    return pEntity;
}

extern int iBuildingToRemoveCount;
extern std::list<REMOVE_BUILDING_DATA> RemoveBuildingData;

int g_iLastRenderedObject;
void(*CEntity_Render)(CEntityGTA*);
void CEntity_Render_hook(CEntityGTA* thiz) {
    g_iLastRenderedObject = thiz->m_nModelIndex;
    CEntity_Render(thiz);
}

/* =============================================================================== */

/* =============================================================================== */

// b343/b344/b346: ПУЛЬТ (переключатели эффектов и отрисовки). Объявлен здесь —
// выше CObject::Render и хука видимости: его читают оба (renders — в
// CObject_Render_hook, world — в SetupMapEntityVisibility_hook).
// Сама загрузка/тик (FxFlags_Load/FxFlags_Tick) — ниже, вместе с обёртками эффектов.
struct FxFlags {
    bool effects;     // _Z13RenderEffectsv — весь блок после мира (короны, частицы, прожекторы, MobileRender и т.д.)
    bool coronas;     // CCoronas::Render — спрайты-короны (лампы, солнце, фары)
    bool coronarefl;  // CCoronas::RenderReflections — отражения короны в воде
    bool rain;        // CWeather::RenderRainStreaks — полосы дождя
    bool water;       // CWaterLevel::RenderWater — вода
    bool particles;   // Fx_c::Render — частицы
    bool postfx;      // CPostEffects::MobileRender — полноэкранные пост-эффекты
    bool mirrors;     // b345: CMirrors::RenderReflBuffer/RenderMirrorBuffer — ПОВТОРНЫЙ рендер сцены в буфер отражений (витрины/стёкла)
    bool rtshadow;    // b345: CRealTimeShadowManager::DoShadowThisFrame — реальные тени (машины, педы)
    bool mblur;       // b345: CCamera::RenderMotionBlur — смаз скорости
    bool clouds;      // b353: CClouds::Render — весь проход неба/облаков (у sampunity своя реализация)
    bool skypolys;    // b353: CClouds::RenderSkyPolys — полигоны неба (полосы горизонта)
    bool fog;         // b353: CClouds::MovingFog_Update + MovingFogRender — движущийся туман
    bool blights;     // b353: CBrightLights::Render — световые конусы фонарей (ночью)
    bool carshadow;   // b353: CShadows::StoreCarLightShadow — пятна света фар на асфальте
    bool partadd;     // b353: FxSystem_c::AddParticle (обе перегрузки) — СОЗДАНИЕ частиц (у sampunity RET)
    bool bottom;      // b354: CClouds::RenderBottomFromHeight — «юбка» неба/моря под горизонтом (в RenderScene зовётся вне гейта TypeOfMirror)
    bool shadrt;      // b354: СТАТИЧНЫЕ тени: emu_BindShadowRenderTarget + CShadows::RenderStatic/StoredShadows + полноэкранный emu_ResolveShadowTarget (dword_8A7760 жёстко=2 — работает каждый кадр)
    bool plant;       // b354: CPlantMgr::Render — трава/растительность
    bool carshfx;     // b354: CCarFXRenderer::PreRenderUpdate — подготовка эффектов машин (каждый кадр)
    bool breakm;      // b354: BreakManager_c::Render — ломаемые объекты (стёкла/заборы), в RenderScene зовётся 2× за кадр
    bool mothings;    // b354: CMovingThings::Render_BeforeClouds — движущиеся объекты (до облаков)
    bool renders;     // b346: ЭКСПЕРИМЕНТ — сама отрисовка CObject::Render (0 = объекты не рисуются, подготовка кадра — вся)
    bool atomic;      // b346: ЭКСПЕРИМЕНТ — AtomicDefaultRenderCallBack (все атомики по умолчанию: пропы, объекты, педы)
    bool sector;      // b346: ЭКСПЕРИМЕНТ — _rpSectorDefaultRenderCallBack (статичная карта: земля, дороги, кварталы)
    float world;      // b344: ЭКСПЕРИМЕНТ — срез мира по дистанции: не рисуем дальше world метров (0 = выкл)
    float cut1;       // b357: предел дистанции НАШИХ объектов, радиус модели <2 м (0 = не резать). Было жёстко 80
    float cut2;       // b357: то же, радиус 2..6 м (было 160)
    float cut3;       // b357: то же, радиус 6..12 м (было 280)
    float mapcut1;    // b357: КАРТА, радиус <2 м (мелкий декор; было жёстко 120)
    float mapcut2;    // b357: КАРТА, радиус 2..6 м (кусты/деревья; 0 = не резать — как было)
    float mapcut3;    // b357: КАРТА, радиус 6..12 м (0 = не резать)
    int rqbatch;      // b350: отпускать замок очереди раз в N команд (0 = как в оригинале, на каждой)
    int rqperf;       // b351: приборы команд RenderQueue (0 = снять обёртки, нулевая цена)
    int res;          // b355: МАСШТАБ РАЗРЕШЕНИЯ 3D-РЕНДЕРА (движковый MOB_RES, 0..100). -1 = не трогать
    int mqskip;       // b358: скип холостых eglMakeCurrent в цикле RenderQueue (1 = вкл, 0 = как раньше)
    int mqperf;       // b358: печать [MC] раз в секунду (вызовы/скипы/средняя цена реального)
    int rqwperf;      // b359: приборы шва GameThread↔RenderQueue — [RQW]/[RQL] раз в 2 с
    int rqsleep;      // b359: подмена сна 30 мкс в цикле RenderQueue на это значение (0 = не трогать)
    int rqlockfree;   // b362: снять замок очереди с игрового потока (1 = GT не берёт замок, 0 = как раньше)
    int rqourlock;    // b371: НАШ слой держит НАСТОЯЩИЙ замок очереди (1 = вкл, умолчание).
                      // Зачем: сброс кольца делает RQ под замком (R=W=P=начало), и без
                      // замка наша публикация P=W может угодить ВНУТРЬ этого сброса —
                      // опубликованные, но ещё не разобранные команды слоя пропадают
                      // (ровно один кадр). Держим замок только на 2–8 пакетов слоя.
    int rqresetgate;  // b372: ВОРОТА СБРОСА КОЛЬЦА (1 = вкл, умолчание). Сброс кольца
                      // (R=W=P=начало в RunThread @0x78CF90) идёт под настоящим замком,
                      // а пачка GT пишет буфер БЕЗ замка — сброс внутрь этой записи
                      // теряет команду движка ровно на кадр = ЧЁРНЫЙ КАДР у всех
                      // объектов (замер 16.10: rqlockfree=0 → 3 мигания/80 с,
                      // rqlockfree=1 → 155). Ворота закрывают эту гонку (Деккер).
    int flkdbg;       // b365: ПРИБОР мерцания слоя — канарейки (2 квада) + красная плашка + строка [FLK]
    int flkfix;       // b365: ЛЕЧЕНИЕ на ходу: 0 = как было, 1 = зажим z/rhw, 2 = константы z=0/rhw=1
    int flkdup;       // b368: ДИАГНОСТИКА — рисовать наш слой ДВА раза за кадр (проверка «теряется ОТДЕЛЬНАЯ команда слоя»)
    int flkblue;      // b368: синяя заливка нашего слоя (проверка b367 «кто рисует видимый слой»; по умолчанию выкл)
    int flkchunk;     // b369: ЛЕЧЕНИЕ — резать наш слой на куски по N вершин (0 = как было, ~230 КБ одной командой)
    int objlightfix;  // b374: ЛЕЧЕНИЕ ОБЪЕКТНОГО СВЕТА ВНЕ ЗОНЫ МЭРИИ (1 = вкл, умолчание).
                      // Снимает ту же лотерею «текущей» нормали (N=0 + L=1), что лечили
                      // в мэрии (b337-b339), но для ЛЮБОЙ такой геометрии в ЛЮБОЙ точке —
                      // не только в зоне z 1400-1700. Так лечение работает и на чужом
                      // сервере, где кастомный маппинг стоит в других координатах.
                      // 0 = ровно старое поведение (только зона мэрии) — для A/B.
    int objpaint;     // b375: ДИАГНОСТИКА — красить в ЗЕЛЁНЫЙ prelit всех, кого лечит
                      // objlightfix (класс pre). По цвету стены видно, ПОПАЛ ли объект
                      // под лечение: зелёная стена + всё равно чёрная под углом = наше
                      // снятие флага света не доходит до конвейера; стена НЕ зелёная =
                      // её класс (L=0 / native / статичная карта) лечением не покрыт.
                      // 0 = выкл (умолчание). Переключается на ходу.
                      // b419: ключ objlightskip живёт ОТДЕЛЬНОЙ статикой в этом файле
                      // (см. s_szLightSkip у FxObjLightSkip): в FxFlags есть позиционный
                      // инициализатор, и новое поле его сдвигает.
    int objhide;      // b376: ДИАГНОСТИКА — НЕ рисовать объекты выбранного КЛАССА
                      // геометрии (класс берётся РОДНОЙ — карта в util.cpp):
                      //   0 = выкл; 1 = pre (N=0 L=1 P=1); 2 = nat (native);
                      //   3 = non (N=0 L=1 без prelit); 4 = l0 (N=0 L=0);
                      //   5 = n1 (N=1); 6 = все N=0 (1|2|3|4); 7 = все L=1 (1|2|3|5).
                      // Чёрная стена исчезла при значении N ⇒ её класс N.
                      // Переключается на ходу (карта классов заполняется за 1-2 кадра).
    int objfixall;    // b377: ЛЕЧЕНИЕ — добивка на КЛУМПЫ и пропущенные атомики.
                      // Замер тюрьмы (16.10): чёрная плита = класс nat (objhide=2 её
                      // убирает), но лечение её не берёт: путь B хука лечит только
                      // одиночный атомик (rwObject->type==1), а объект-клумп без
                      // серверного материала не лечится ВООБЩЕ — у его геометрий
                      // остаётся N=0 L=1 и работает лотерея «текущей» нормали.
                      // 1 = обойти ВСЕ атомики кадра объекта и вылечить каждую
                      // геометрию класса N=0 L=1 (умолчание); 0 = выкл (A/B).
                      // Переключается на ходу.
    int objhidemodel; // b378: ДИАГНОСТИКА — НЕ рисовать объекты с этим номером МОДЕЛИ
                      // (0 = выкл). Точнее, чем срез по классу: прячет ровно те
                      // объекты, что нашёл [LFX] рядом с игроком (тюрьма: 1575, 2707).
                      // Переключается на ходу.
    int objprobe;     // b379: ДИАГНОСТИКА — подробный снимок объектов этой МОДЕЛИ
                      // (0 = выкл). Печатает [OBD]: позиция, тип, число материалов,
                      // имя текстуры материала, RGBA, флаги геометрии и радиус
                      // мировой ограничивающей сферы атомика (размер объекта).
                      // Нужен для модели 2691 — чёрной плиты в тюрьме.
    int objmatforce;  // b380: ДИАГНОСТИКА — принудительно белый НЕПРОЗРАЧНЫЙ цвет
                      // материала у объектов этой модели (0 = выкл). Нужен, чтобы
                      // понять, что за объект 2691: [OBD] показал у него цвет
                      // материала ЧЁРНЫЙ с альфой 0x60 (rgba=60000000) — при таком
                      // цвете объект чёрный в любом случае (цвет умножается на
                      // текстуру). Ставим белый — и видно, что на нём за текстура.
                      // ВНИМАНИЕ: цвет материала НЕ восстанавливается (перезаход).
    int objmatalpha;  // b381: ДИАГНОСТИКА — принудительная АЛЬФА материала у объектов
                      // этой модели (0 = выкл), значение берётся из objmatalphaval.
                      // Проверяет ГЛАВНУЮ гипотезу: у плиты 2691 серверная альфа
                      // (0x50/0x60/0x90) должна делать её полупрозрачной, но у нас она
                      // рисуется сплошной чёрной. objmatalpha=2691 + objmatalphaval=0:
                      // плита пропала ⇒ движок альфу УЧИТЫВАЕТ, и причина чёрного —
                      // что-то другое (цвет RGB=0); плита на месте ⇒ на этом пути
                      // отрисовки альфа материала НЕ работает вообще.
    int objmatalphaval; // b381: значение альфы 0..255 для objmatalpha (умолчание 0).
    int objwatch;     // b382: ДИАГНОСТИКА — модель под наблюдением РИСОВАЛЬЩИКА
                      // (0 = выкл, умолчание 2691). Атомики и геометрии её
                      // объектов запоминаются в CObject_Render_hook, и прибор
                      // [DRW] (хук _rxOpenGLDefaultAllInOneRenderCB @0x743c88)
                      // печатает КАЖДУЮ их отрисовку: цвет/альфу материала, имя
                      // текстуры, флаги геометрии и глобальный флаг света — то,
                      // что реально уходит в GL. Нужен потому, что кадры omf
                      // доказали: правки материала в CObject::Render до GL НЕ
                      // доходят (команда очереди читает материал ПОЗЖЕ, уже
                      // после ObjectMaterialRestore). Переключается на ходу.
    char drwtex[24];  // b384: ПРАВКА НА ОТРИСОВКЕ (то, чего не могли b380/b381 —
                      // их правки смывал ObjectMaterialRestore раньше, чем очередь
                      // доходила до рисования). Подстрока имени текстуры: правим
                      // только материалы, в чьём имени она встречается ("" = все).
    int  drwrgb;      // b384: -1 = не трогать цвет, иначе 0xRRGGBB
    int  drwalpha;    // b384: -1 = не трогать альфу, иначе 0..255 (0 = движок
                      // пропустит отрисовку материала вовсе — это его родное
                      // правило, см. разбор _rxOpenGLDefaultAllInOneRenderCB)
    int  drwlitoff;   // b385: 1 = на время отрисовки совпавших материалов снять
                      // глобальный свет (rwOpenGLLightingEnabled, +0xD1071C) и
                      // вернуть назад сразу после. Проверка «чёрное от света»:
                      // b384 доказал, что ЦВЕТ материала ни при чём (магента во
                      // всех 462 материалах/с — ноль изменений на экране), значит
                      // остаются текстура и результат света (нормали).
    char drwtex2[24]; // b385: подменить текстуру совпавших материалов на эту
                      // (имя из наших баз, грузится один раз при смене ключа).
                      // Проверка «чёрное от самой текстуры»: если с белой
                      // текстурой плита станет видна — виновата текстура сервера
                      // (не декодировалась/чёрная), а не свет.
    int  drwcoef;     // b386: правка КОЭФФИЦИЕНТОВ материала (float по +24, +28,
                      // +32). 0 = не трогать; 1 = все три в 1.0; 2 = только +32
                      // в 1.0; 3 = только +24 в 1.0. По IDA: RpMaterialCreate
                      // ставит 1.0 во ВСЕ три, а
                      // _rwOpenGLLightsSetMaterialProperties считает
                      //   ДИФФУЗ = (float(+32)/255 · R, ·G, ·B, A/255)
                      //   ОКРУЖЕНИЕ = openglAmbientLight · (float(+24)/255 · RGB)
                      // — то есть цвет материала умножается на float(+32). Если он
                      // 0, материал чёрный при ЛЮБОМ цвете и любой текстуре (ровно
                      // то, что мы видим у плиты).
    int  objmatcolor; // b387: РЕЖИМ ЦВЕТА СЕРВЕРНЫХ МАТЕРИАЛОВ (materialcolor из
                      // SetObjectMaterial). 0 = не применять вовсе (ровно так
                      // делает aLyn: в его ObjectMaterialCallBack строки записи
                      // цвета ЗАКОММЕНТИРОВАНЫ — он меняет только текстуру, и все
                      // карты мобильных серверов нарисованы под это поведение);
                      // 1 = применять как раньше (PC-путь, ARGB байт-в-байт);
                      // 2 = УМОЛЧАНИЕ: пропускать «заглушки» — цвета, у которых
                      // ВСЕ три байта RGB нули (мапперский инструмент шлёт так
                      // «только альфу»: 0x30000000/0x40000000/0x50000000/0x60000000/
                      // 0x90000000), остальное применять как есть. Данные реального
                      // сервера ([OBJMAT]): 808× col=0, 64× FFFFFFFF, десятки
                      // alpha-only 0xNN000000 и единицы настоящих цветов (FFB89351,
                      // FFA9A9A9). Чёрный RGB + MODULATE = чёрная стена: ровно
                      // плита тюрьмы (модель 19480, col=0x30000000, текстура
                      // 'grey-80-percent'), которую aLyn рисует нормально.
                      // b388: пропуск записи САМ ПО СЕБЕ не лечил — цвет
                      // материала хранимый, и чёрное в нём оставалось (игрок:
                      // «стена была правильной [окно режима 0], потом стала
                      // чёрной и не меняется, сколько камерой ни двигай»).
                      // Теперь исходный цвет модели запоминается при первом
                      // появлении материала и ВОЗВРАЩАЕТСЯ, когда серверный
                      // цвет пропущен (util.cpp, ObjMatColorGet/Put).
    int  maplightfix; // b389: ЛЕЧЕНИЕ СТАТИЧНОЙ КАРТЫ/ИНТЕРЬЕРА — та же лотерея
                      // «текущей» нормали, что у серверных объектов (b337/b374):
                      // геометрия БЕЗ нормалей (N=0) с ВКЛЮЧЁННЫМ светом (L=1)
                      // рисуется GL-освещением по нормали, оставшейся от
                      // ПРЕДЫДУЩЕГО атомика кадра. Под одним углом камеры стена
                      // чёрная, под другим — нормальная, в покое кадр стабилен.
                      // Наш ObjMatWhitenDarkPreLit видит ТОЛЬКО CObject; геометрия
                      // статичной карты (интерьеры вроде тюрьмы LSPD, земля,
                      // кварталы) через него НЕ проходит вовсе — это и есть
                      // оставшийся чёрный кандидат (док §14.107 п.4в).
                      // Здесь, в AtomicDefaultRenderCallBack (живой хук, b238;
                      // b346 НЕ встал — Duplicate hook), однократно снимаем флаг
                      // света у такой геометрии: включается детерминированный
                      // prelit-путь. PRELIT НЕ трогаем — запечённая тень остаётся.
                      // 0 = выкл (A/B), 1 = снимать свет у N=0 L=1 (умолчание 1).
                      // Ключ живой: применяется на лету; снятый флаг не
                      // откатывается — чистый A/B только перезапуском игры.
    int  objn1unlit;  // b390: ЛЕЧЕНИЕ N=1 — объекты С НОРМАЛЯМИ, но БЕЗ prelit
                      // (N=1 + L=1 + P=0) рисуются GL-освещением, а свет в
                      // custom-мапах вне обычной карты (тюрьма LSPD на z≈1500)
                      // практически НУЛЕВОЙ: замер 23.10 — принудительный
                      // magenta-цвет дал лишь ~10 % яркости (только ambient),
                      // drwcoef=1 не помог, objhide=5 (срез всей N=1) убрал
                      // чёрное начисто. Лечение: снять ТОЛЬКО флаг света, как
                      // в ветке «non» (b374) для N=0 P=0 — рендер уходит на
                      // цвет материала (текстура как есть), prelit нет и не
                      // нужно. 1 = лечить (умолчание), 0 = выкл (A/B).
                      // ИТОГ ЖИВОГО ТЕСТА 23.10: ГИПОТЕЗА ОПРОВЕРГНУТА. У N=1 P=0
                      // НЕТ массива prelit — unlit-путь берёт его как «чёрный»:
                      // лавка под солнцем и объект у стены стали ЧЁРНЫМИ (игрок:
                      // «объект который прикреплен к стене так же стал черный»),
                      // magenta при этом тоже чёрный ⇒ цвет материала unlit-путь
                      // игнорирует. Умолчание сменено на 0.
    int  n1amb;       // b391: УСИЛЕНИЕ ОКРУЖАЮЩЕГО КОЭФФИЦИЕНТА у N=1 P=0 при
                      // отрисовке (DrwProbeDraw): pMat+24 *= n1amb/100. Замер
                      // 23.10 установил: у стен тюрьмы ambient ≈ 0.1 от
                      // материала (magenta-стена светилась ~10 %), солнце даёт
                      // только диффуз — отвёрнутые от него стены чёрные. Если
                      // 10 % — это именно ambient, ×8 даст ~80 % яркости.
                      // 0 = выкл, 100 = как есть, 800 = ×8.
    int  drwn1;       // b391: ПРИБОР — печатать [DRW] у ВСЕХ отрисовок класса
                      // N=1 P=0 (без ключа objwatch): модель, текстура, цвет,
                      // коэффициенты. Нужен, чтобы увидеть сами боковые стены
                      // (их номера моделей и данные материалов). 0 = выкл.
    int  n1prelit;    // b392: ЛЕЧЕНИЕ N=1 P=0 БЕЛЫМ PRELIT. Замер b391 доказал:
                      // у чёрных стен ambient-коэффициент ×8 НЕ помог ⇒
                      // openglAmbientLight в движке = 0 (в GL он собирается из
                      // ambient-RpLight, default 0). По IDA: при выключенном
                      // свете движок для геометрии БЕЗ флага 0x8 (PRELIT) сам
                      // ставит цвет rwOpenGLOpaqueBlack — потому b390 и дал
                      // чёрное. При флаге 0x8 цвета берутся из geometry+64
                      // (preLitLum, 4 байта на вершину). Лечение: выделить
                      // белый массив штатным аллокатором движка (RwEngineInstance
                      // +584), записать в +64, ВЫСТАВИТЬ 0x8 и СНЯТЬ 0x20 (свет)
                      // → текстура рисуется как есть, без чёрного. 1 = лечить.
    int  drwn1pad;    // (выравнивание/резерв под следующий опыт)
    int  drwblk;      // b401: ПРИБОР — ИНВЕНТАРЬ отрисовок: одна строка [BLK] на
                      // каждую пачку (resEntry) за сессию (до 120): модель, флаги
                      // вызова a4 и живые, цвет ПЕРВОГО материала, имя его
                      // текстуры и ПЕРВЫЙ пиксель prelit. Нужен чёрной лавке
                      // тюрьмы: чёрного МАТЕРИАЛА у неё нет ([DRW] чёрных
                      // материалов ловит только 19303, и это не она), класс-4
                      // срез её прячет ⇒ она L=0 — значит чернота из prelit или
                      // нативного буфера. У виновной модели pl0 будет тёмным
                      // (или native=0/pl0=BEEF — массив отсутствует). 0 = выкл.
    int  l0prelit;    // b404: ЛЕЧЕНИЕ L=0 P=0 (не-native) — белый prelit вместо
                      // движкового opaqueBlack. При свете ВЫКЛ и флаге 0x8 СНЯТ
                      // _rxOpenGLDefaultAllInOneRenderCB @0x743c88 ставит
                      // rwOpenGLOpaqueBlack — такая геометрия чёрная ВСЕГДА, и
                      // наши ветки её не покрывали (в зоне мэрии не трогаем, вне
                      // зоны снимаем свет — тот же чёрный путь). Гейт: зона мэрии
                      // ИЛИ вне обычной карты (z>=1000 / z<=-300 / |x|,|y|>=3500).
                      // Native не трогаем — у него цвета в нативном буфере.
                      // 0 = выкл, 1 = лечить (ключ на телефоне; после живого
                      // подтверждения — умолчание 1).
    int  natwhite;    // b406: ПРОБА «белые цвета вершин» у нативных объектов.
                      // Повод — чёрная лавка LVPD (модель 2119 'Metal3_128'),
                      // замер b405 24.10: материал форсирован в КРАСНЫЙ, а текстура
                      // подменена на SAMPWhite — лавка всё равно чёрная, свет
                      // глобально выключен ([DRW] свет=0). Значит цвет берётся не
                      // из материала/текстуры, а из ЦВЕТОВ ВЕРШИН. По IDA:
                      // у геометрии с флагом 0x01000000 (native) sub_742020
                      // @0x742020 отдаёт готовый нативный буфер (geometry+136),
                      // а _rpGeometryNativeRead @0x740ff8 читает цвета прямо из
                      // файла (атрибут 3); наш белый prelit (b394) на этот путь
                      // НЕ влияет. Проба: в хуке отрисовки отключить атрибут
                      // цвета 3 и поставить постоянный белый (попытка b406/b407
                      // через GOT настоящего GL НЕ работала: ArrayState::Draw ->
                      // SetupVertexState -> RQVertexBuffer::Set привязывают
                      // массивы заново внутри базовой отрисовки, IDA 0x73b4dc,
                      // 0x73bcac). b408 делает правку иначе — перекрашивает
                      // САМИ БАЙТЫ цвета в буфере вершин в emu_ArraysVertex
                      // (см. NatColourPatch). 0 = выкл, 1 = только когда
                      // >= 90% вершин чёрные, 2 = у всех нативных (A/B).
                      // Переключается на ходу.
    int  uiearly;     // b493: ЭКСПЕРИМЕНТ — рисовать наш ImGui-слой СРАЗУ после
                      // движкового Render2dStuff(), а не в самом конце кадра.
                      // Проверка гипотезы «пропажа зависит от позиции слоя
                      // относительно конца кадра/показа». 0 = как было (умолчание).
    int  uiend;       // b494: ЛЕЧЕНИЕ — рисовать слой в DoRWStuffEndOfFrame ДО
                      // оригинального показа: после всех текстдравов (слой поверх
                      // инвентаря) и ГАРАНТИРОВАННО до команды swap. 1 = вкл.
};
extern FxFlags g_fxFlags;   // определение — ниже, у FxFlags_Load

void (*CObject_Render)(CObjectGta* thiz);

// ЗАМЕР b303: цена нашего рендер-хука (поиск объекта в пуле + материалы).
// Копится за окно 5 с, печатает CObjectPool::Process (только если заметно:
// больше 100 мс за окно). Нужно, чтобы понять, сколько fps хук ест в мэрии.
uint32_t g_nPerfObjRenders = 0;
uint64_t g_nPerfFindNs = 0;
uint64_t g_nPerfMatNs = 0;
// b346: ЗАМЕР — сколько времени кадр проводит ВНУТРИ движковой отрисовки объектов
// (CObject::Render). Печатает [DRAW] раз в 5 с.
uint64_t g_nPerfDrawNs = 0;
uint32_t g_nPerfDrawCnt = 0;
// b347: ПРИБОР — цена атомарной отрисовки и отрисовки секторов: сколько раз
// вызваны и сколько времени проводят ВНУТРИ движка. Проверяет, живые ли вообще
// хуки atomic/sector из b346 (ноль эффекта мог быть и из-за мёртвого хука).
uint64_t g_nPerfAtomNs = 0;
uint32_t g_nPerfAtomCnt = 0;
uint64_t g_nPerfSectNs = 0;
uint32_t g_nPerfSectCnt = 0;
// b348: ПРИБОР — эмуляция GL: emu_glBegin/emu_glEndInternal — ЕДИНСТВЕННЫЙ путь
// всего рисования движка (функций emu_glDraw* в движке нет; батч рисуется при
// emu_glEndInternal). Считаем батчи и время «внутри GL» за окно.
uint64_t g_nPerfGlEndNs = 0;
uint32_t g_nPerfGlEndCnt = 0;
uint32_t g_nPerfGlBeginCnt = 0;

// b326: ПРИБОР [RCNT] — отрисовки объекта за текущую секунду (печатает
// CObjectPool::Process раз в секунду, пока игрок в мэрии). Объект, «пропадающий»
// при плохом угле камеры, покажет здесь 0 — это отличает «стена исчезла» от
// «стена рисуется, но другим состоянием».
uint16_t g_nObjRenderCnt[MAX_OBJECTS] = {0};

// b327: [DUPDRAW] — копим порядок отрисовки внутри групп «одна модель в одной
// точке» (см. objectpool.cpp). Определение там же; здесь только отметка.
extern void ObjectsDupDrawAppend(OBJECTID oid);

// b376: прибор objhide — сопоставление РОДНОГО класса геометрии выбору ключа.
// 1=pre 2=nat 3=non 4=l0 5=n1 6=все N=0 (1|2|3|4) 7=все L=1 (1|2|3|5).
// Класс берётся из карты util.cpp (ObjGeomClassPublic): у вылеченных объектов
// живые флаги уже без света, родной класс помнит карта.
static bool ObjHideClassMatch(RpGeometry* pGeo, int sel)
{
    if (!pGeo) return false;
    int cls = ObjGeomClassPublic(pGeo);
    if (sel == 6) return (cls >= 1 && cls <= 4);
    if (sel == 7) return (cls == 1 || cls == 2 || cls == 3 || cls == 5);
    return cls == sel;
}

struct ObjHideProbe { int nSel; bool bHit; };
static RwObject* ObjHideProbeCB(RwObject* pObj, void* pData)
{
    ObjHideProbe* p = (ObjHideProbe*)pData;
    if (pObj->type == 1 && ObjHideClassMatch(((RpAtomic*)pObj)->geometry, p->nSel))
        p->bHit = true;
    return pObj;
}

// b377: добивка лечения на клумпы. Обходим все атомики кадра объекта; у каждой
// геометрии класса «N=0 + L=1» (та самая лотерея «текущей» нормали) снимаем флаг
// света и забеливаем тёмный prelit — ровно то же, что делает путь B для одиночных
// атомиков, только для всех. Снимок родных флагов — до правки: после рендера
// ObjectMaterialRestore вернёт их (b338), чтобы лечение не утекло на двойников.
struct ObjFixAllProbe { CObject* pObj; int nAtom; int nFixed; };
static void ObjFixAllAtomic(RpAtomic* pAt, ObjFixAllProbe* p)
{
    if (!pAt || !pAt->geometry) return;
    p->nAtom++;
    uint32_t uiF = pAt->geometry->flags;
    if ((uiF & rpGEOMETRYLIGHT) && !(uiF & rpGEOMETRYNORMALS))
    {
        p->nFixed++;
        ObjMatSaveGeometryPublic(pAt->geometry);
        ObjMatWhitenDarkPreLit(pAt->geometry, p->pObj);
    }
}
static RwObject* ObjFixAllCB(RwObject* pObj, void* pData)
{
    ObjFixAllProbe* p = (ObjFixAllProbe*)pData;
    if (pObj->type == 1)
        ObjFixAllAtomic((RpAtomic*)pObj, p);
    return pObj;
}
// [OHD] — одна строка на объект-клумп, у которого реально была работа: по ней
// видно, клумп ли чёрная стена (nAtom > 1) и сколько геометрий он принёс.
static void ObjFixAllLog(OBJECTID oidRc, CObject* pObject, RwObject* rwObject, ObjFixAllProbe* p)
{
    static int s_nLogged = 0;
    static uintptr_t s_aSeen[400];           // один раз на объект-клумп
    if (s_nLogged >= 40) return;
    uintptr_t key = (uintptr_t)rwObject ^ ((uintptr_t)oidRc << 20);
    for (int i = 0; i < s_nLogged; i++)
        if (s_aSeen[i] == key) return;
    if (s_nLogged < 400) s_aSeen[s_nLogged] = key;
    s_nLogged++;
    Log("[OHD] клумп id=%d m=%d атомиков=%d вылечено=%d pos=%.0f %.0f %.0f",
        (int)oidRc, pObject->GetModel(), p->nAtom, p->nFixed,
        pObject->m_vecPos.x, pObject->m_vecPos.y, pObject->m_vecPos.z);
}

// b379: прибор objprobe — подробный снимок объекта выбранной модели (тюрьма:
// 2691 — чёрная плита, скрытие которой возвращает камере нормальный вид).
// Печатает не чаще раза в секунду, всего до 20 строк.
// b395: (1) смена модели на ходу СБРАСЫВАЕТ счётчик — раньше 20 строк прошлой
// модели «запирали» прибор до перезапуска игры (так и вышло с 10252 → 19087);
// (2) objprobe=-1 — снимок ВСЕХ отрисованных объектов: строка на объект
// (повторно не печатаем, до 240 строк, без ограничения частоты). Нужен, чтобы
// за ОДИН заход опознать чёрную панель камеры: модель, тип, РОДНОЙ класс
// геометрии, позиция, радиус и материал. Прибор по одной модели — как был.
static void ObjProbeLog(OBJECTID oidRc, CObject* pObject, RwObject* rwObject)
{
    static uint32_t s_dwLast = 0;
    static int s_nLogged = 0;
    static int s_nProbeModel = -12345;
    static uintptr_t s_aSeen[400];           // b395: только для режима «все»
    static int s_nSeen = 0;
    if (g_fxFlags.objprobe != s_nProbeModel)
    {
        s_nProbeModel = g_fxFlags.objprobe;
        s_nLogged = 0;
        s_dwLast = 0;
        s_nSeen = 0;
    }
    const bool bAll = (g_fxFlags.objprobe < 0);
    if (bAll)
    {
        // b396: только объекты РЯДОМ С ИГРОКОМ (40 м). Иначе список «всех»
        // заполняется городом на спавне (сотни объектов) и до комнаты, которую
        // разглядываем (тюрьма z≈1500), не доходит — упёрлись в потолок 240.
        if (!pGame) return;
        CPlayerPed* pMe = pGame->FindPlayerPed();
        if (!pMe || !pMe->m_pPed) return;
        const CVector& vecMe = pMe->m_pPed->GetPosition();
        const float dx = pObject->m_vecPos.x - vecMe.x;
        const float dy = pObject->m_vecPos.y - vecMe.y;
        const float dz = pObject->m_vecPos.z - vecMe.z;
        if (dx * dx + dy * dy + dz * dz > 40.0f * 40.0f) return;
        for (int i = 0; i < s_nSeen; i++)
            if (s_aSeen[i] == (uintptr_t)oidRc) return;
        if (s_nSeen < 400) s_aSeen[s_nSeen++] = (uintptr_t)oidRc;
        if (s_nLogged >= 400) return;
        s_nLogged++;
    }
    else
    {
        uint32_t dwNow = GetTickCount();
        if (s_nLogged >= 20 || dwNow - s_dwLast < 1000) return;
        s_dwLast = dwNow;
        s_nLogged++;
    }

    RpAtomic* pAt = (rwObject->type == 1)
        ? (RpAtomic*)rwObject
        : (RpAtomic*)pObject->m_pEntity->m_pRwAtomic;
    RpGeometry* pG = pAt ? pAt->geometry : nullptr;
    char szTex[32];
    szTex[0] = 0;
    uint32_t dwRGBA = 0;
    int nMat = 0;
    if (pG)
    {
        nMat = pG->matList.numMaterials;
        if (pG->matList.materials && nMat > 0 && pG->matList.materials[0])
        {
            RpMaterial* pM = pG->matList.materials[0];
            dwRGBA = ((uint32_t)pM->color.alpha << 24) | ((uint32_t)pM->color.red << 16)
                   | ((uint32_t)pM->color.green << 8) | (uint32_t)pM->color.blue;
            if (pM->texture)
            {
                uintptr_t pT = (uintptr_t)pM->texture;
                if (pT > 0x10000000) { memcpy(szTex, (const void*)(pT + 0x20), 31); szTex[31] = 0; }
            }
        }
    }
    Log("[OBD] id=%d m=%d тип=%d кл=%d pos=%.1f %.1f %.1f мат=%d tex='%s' rgba=%08X fl=0x%X радиус=%.1f центр=%.1f %.1f %.1f",
        (int)oidRc, pObject->GetModel(), (int)rwObject->type,
        pG ? ObjGeomClassPublic(pG) : 0,
        pObject->m_vecPos.x, pObject->m_vecPos.y, pObject->m_vecPos.z,
        nMat, szTex[0] ? szTex : "-", dwRGBA, pG ? (unsigned)pG->flags : 0,
        pAt ? pAt->boundingSphere.radius : -1.0f,
        pAt ? pAt->boundingSphere.center.x : 0.0f,
        pAt ? pAt->boundingSphere.center.y : 0.0f,
        pAt ? pAt->boundingSphere.center.z : 0.0f);
}

// b380: прибор objmatforce — принудительно белый НЕПРОЗРАЧНЫЙ цвет материала
// у объектов выбранной модели. [OBD] показал у плиты 2691 цвет материала ЧЁРНЫЙ
// с альфой 0x60 (rgba=60000000): цвет материала УМНОЖАЕТСЯ на текстуру, поэтому
// при нулевых каналах объект чёрный при любом свете и любом порядке отрисовки —
// это не лотерея нормалей. Белый цвет покажет САМУ текстуру: станет видно, что
// это за объект (подсветка/вывеска/картинка) и как его правильно рисовать.
// Цвет ставим ПОСЛЕ нашей подмены материала и ПЕРЕД отрисовкой; вернуть родной
// обязан наш же ObjectMaterialRestore (материал к этому моменту уже сохранён).
static int ObjMatForceAtomic(RpAtomic* pAt, int nOid, bool bLog, int nAlpha)
{
    if (!pAt || !pAt->geometry || !pAt->geometry->matList.materials) return 0;
    RpGeometry* pG = pAt->geometry;
    int n = 0;
    for (int i = 0; i < pG->matList.numMaterials; i++)
    {
        RpMaterial* pM = pG->matList.materials[i];
        if (!pM) continue;
        if (bLog)
        {
            uint32_t dwRGBA = ((uint32_t)pM->color.alpha << 24) | ((uint32_t)pM->color.red << 16)
                            | ((uint32_t)pM->color.green << 8) | (uint32_t)pM->color.blue;
            if (nAlpha < 0)
                Log("[OMF] id=%d слот=%d было rgba=%08X -> БЕЛЫЙ непрозрачный", nOid, i, dwRGBA);
            else
                Log("[OMF] id=%d слот=%d было rgba=%08X -> альфа=%d", nOid, i, dwRGBA, nAlpha);
        }
        if (nAlpha < 0)
        {
            pM->color.red = 255; pM->color.green = 255; pM->color.blue = 255; pM->color.alpha = 255;
        }
        else
        {
            pM->color.alpha = (uint8_t)nAlpha;   // b381: RGB не трогаем — только прозрачность
        }
        n++;
    }
    return n;
}

struct ObjMatForceProbe { int nOid; int nAtom; int nMat; bool bLog; int nAlpha; };

static RwObject* ObjMatForceCB(RwObject* pObj, void* pData)
{
    ObjMatForceProbe* p = (ObjMatForceProbe*)pData;
    if (pObj->type == 1)
    {
        p->nAtom++;
        p->nMat += ObjMatForceAtomic((RpAtomic*)pObj, p->nOid, p->bLog, p->nAlpha);
    }
    return pObj;
}

// Печатать [OMF] по каждому объекту модели — но не чаще одного раза на id
// (объект рисуется каждый кадр; 32 записей хватает на разбор).
static bool ObjMatForceNeedLog(int nOid)
{
    static int s_aLogged[32];
    static int s_nLogged = 0;
    for (int i = 0; i < s_nLogged; i++)
        if (s_aLogged[i] == nOid) return false;
    if (s_nLogged >= 32) return false;
    s_aLogged[s_nLogged++] = nOid;
    return true;
}

// ═══ b382/b383: ПРИБОР РИСОВАЛЬЩИКА — что РЕАЛЬНО уходит в GL ════════════════
// Почему b380 (белый непрозрачный материал) не изменил НИ ПИКСЕЛЯ (кадры
// omf_0_base и omf_1_white различаются на 0.02%): команда очереди хранит
// УКАЗАТЕЛЬ на RpMaterial, а сам цвет/текстуру рисовальщик читает в момент
// отрисовки — на потоке RenderQueue, то есть ПОСЛЕ того, как
// CObject_Render_hook вернул ObjectMaterialRestore() родные значения
// (hooks.cpp, конец хука). Значит до GL доходят РОДНЫЕ значения материала,
// а серверные — нет. Это же объясняет чёрную стену у sampunity: у них та же
// схема «применил → отрисовал → вернул».
//
// _rxOpenGLDefaultAllInOneRenderCB @0x743c88 (IDA) — сам вызов отрисовки пачки
// (у нас — на потоке RenderQueue):
//   result+50 (u16)     — сколько материалов в пачке;
//   запись материала i  — по смещению result+132+i*88; указатель на RpMaterial
//                         лежит в записи по -8; у материала: +0 — RwTexture
//                         (имя по +0x20), +8..+11 — RGBA цвета, +11 — альфа;
//   a4                  — флаги геометрии (0x8 = PRELIT, 0x20 = LIGHT).
// Движок по этой альфе решает: 0 — НЕ рисовать вовсе, !=255 — включить блендинг
// и AlphaModulate. Цвет материала применяется ТОЛЬКО когда включён свет
// (rwOpenGLLightingEnabled, g_libGTASA+0xD1071C) — иначе берутся вершины.
// Печатаем: у объектов модели objwatch — каждую отрисовку их атомиков; у всех
// прочих — только материал с альфой != 255 (признак плиты: серверный цвет
// 0x60000000 = rgba 00 00 00 60) или с чёрным rgb. Не чаще 10 строк/с.
// b383: прибор живёт ВНУТРИ уже стоящего хука рисовальщика (второй хук на тот же
// адрес shadowhook не ставит) — см. DrwProbeDraw ниже.
static uintptr_t s_aDrwWatch[16];   // атомики и геометрии объекта под наблюдением
static int       s_nDrwWatch = 0;

static RwObject* DrwWatchCB(RwObject* pObj, void* pData)
{
    (void)pData;
    if (s_nDrwWatch >= 16) return pObj;
    if (pObj->type == 1 && ((RpAtomic*)pObj)->geometry)
    {
        uintptr_t a = (uintptr_t)pObj;
        uintptr_t g = (uintptr_t)((RpAtomic*)pObj)->geometry;
        for (int i = 0; i < s_nDrwWatch; i++)
            if (s_aDrwWatch[i] == a || s_aDrwWatch[i] == g) return pObj;
        s_aDrwWatch[s_nDrwWatch++] = a;
        if (s_nDrwWatch < 16) s_aDrwWatch[s_nDrwWatch++] = g;
    }
    return pObj;
}

static unsigned int s_nDrwCalls = 0, s_nDrwMats = 0, s_nDrwAlpha = 0, s_nDrwRgb0 = 0;
static unsigned int s_nDrwLogLeft = 10;
static uint32_t     s_dwDrwLast = 0;

// b385: подмена текстуры на отрисовке. Текстуру грузим ОДИН раз при смене ключа
// (в FxFlags_Tick, там же где читается ini), а на отрисовке только подставляем
// указатель — LoadTexture в потоке очереди недопустим (он грузит/декодит).
static uintptr_t s_pDrwTex2     = 0;
static char      s_szDrwTex2Cur[24] = {0};
// b385: снятие глобального света на время вызова рисовальщика. -1 = не снимали.
static int s_nDrwLitPrev = -1;

// b403: ПОЗИЦИЯ ПОСЛЕДНЕГО ОБЪЕКТА CObject::Render — для прибора [BLK].
// В самом DrwProbeDraw есть только атомик, координат в нём нет. Поэтому
// CObject_Render_hook запоминает атомик, id и позицию объекта, а [BLK] сверяет:
// атомик отрисовки совпал с запомненным — координаты достоверны (это рисовался
// наш объект), не совпал — печатаем «?» (рисуется карта/пед/машина, и координаты
// были бы от СТАРОГО объекта — хуже, чем ничего).
static uintptr_t g_pBlkAtomic = 0;
static int       g_nBlkObjId  = -1;
static CVector   g_vBlkPos;

// b383: прибор зовётся ИЗ УЖЕ СТОЯЩЕГО хука рисовальщика (b382 пытался поставить
// свой второй хук на тот же адрес 0x743c88 и получил «встал=0»: shadowhook
// отказывает на занятом адресе — там с 10.09 висит краш-фикс
// rxOpenGLDefaultAllInOneRenderCB_hook, hooks.cpp ~3995, — а код возврата тогда
// терялся; урок записан в patch.h). Аргументы здесь родные, из того хука:
//   resEntry — пачка материалов (в IDA он назван result),
//   object   — RpAtomic, чью геометрию рисуем,
//   a4       — флаги геометрии.
static void DrwProbeDraw(void* resEntry, uintptr_t object, unsigned int a4,
                         void** ppMat, unsigned char* pSave, int nMax, int* pnSaved)
{
    *pnSaved = 0;
    // b513 (08.11.2026, H4): прибор [DRW]/[BLK] не работает, если ни один его
    // ключ не включён. Раньше цикл по материалам (memcpy имени + посимвольный
    // скан) и строка «[DRW] за секунду» шли на КАЖДЫЙ atomic-вызов даже при
    // пустых ключах. objwatch по умолчанию теперь 0 (было 2691) — в релизе
    // прибор молчит; при включённом ключе работает как раньше.
    const bool bProbe = (g_fxFlags.drwrgb >= 0 || g_fxFlags.drwalpha >= 0 ||
                         g_fxFlags.drwlitoff != 0 || g_fxFlags.drwcoef > 0 ||
                         g_fxFlags.n1amb > 0 || g_fxFlags.drwtex[0] != 0 ||
                         g_fxFlags.drwtex2[0] != 0 || g_fxFlags.drwblk != 0 ||
                         g_fxFlags.drwn1 != 0 || g_fxFlags.objwatch > 0 ||
                         s_nDrwWatch > 0);
    if (!bProbe)
        return;
    if (resEntry)
    {
        unsigned int nMat = *(const unsigned short*)((const unsigned char*)resEntry + 50);
        if (nMat > 0 && nMat < 1024)
        {
            s_nDrwCalls++;
            s_nDrwMats += nMat;
            // b384: ПРАВКА НА ОТРИСОВКЕ (ключи drwtex/drwrgb/drwalpha). Живёт
            // ровно на время одного вызова рисовальщика: материалы принадлежат
            // пачке (resEntry), но у однотипных объектов общая геометрия
            // ([OBJGEOM]), поэтому сохраняем байты цвета и возвращаем их сразу
            // после базовой отрисовки — иначе испортили бы соседние объекты.
            const bool bFix = (g_fxFlags.drwrgb >= 0 || g_fxFlags.drwalpha >= 0 ||
                               g_fxFlags.drwlitoff != 0 || g_fxFlags.drwcoef > 0 ||
                               g_fxFlags.n1amb > 0 ||
                               (g_fxFlags.drwtex2[0] && s_pDrwTex2));
            // b391: класс N=1 P=0 (нормали есть, prelit нет) — ровно чёрные
            // боковые стены тюрьмы. a4 — флаги геометрии этого вызова.
            const bool bN1P0 = (a4 & 0x10u) != 0 && (a4 & 0x8u) == 0;
            // b401: прибор drwblk — ИНВЕНТАРЬ отрисовок. Одна строка [BLK] на
            // ПАЧКУ (resEntry) за сессию, до 120 строк. Печатаем то, что решает
            // «чёрное или нет»: a4 вызова, живые флаги геометрии, цвет и текстуру
            // ПЕРВОГО материала и ПЕРВЫЙ пиксель prelit. Сброс при смене ключа.
            if (g_fxFlags.drwblk)
            {
                static uintptr_t s_aBlk[160];
                static int s_nBlk = 0;
                static int s_nBlkLeft = 120;
                static int s_nBlkMode = -1;
                if (s_nBlkMode != g_fxFlags.drwblk)
                {
                    s_nBlkMode = g_fxFlags.drwblk;
                    s_nBlk = 0;
                    s_nBlkLeft = 120;
                }
                bool bDup = false;
                for (int i = 0; i < s_nBlk; i++)
                    if (s_aBlk[i] == (uintptr_t)resEntry) { bDup = true; break; }
                if (!bDup && s_nBlk < 160 && s_nBlkLeft > 0)
                {
                    s_aBlk[s_nBlk++] = (uintptr_t)resEntry;
                    s_nBlkLeft--;
                    RpGeometry* pGB = object ? RpAtomicGetGeometry((RpAtomic*)object) : 0;
                    const unsigned int nLiveB = pGB ? pGB->flags : 0;
                    unsigned char* pMat0 = *(unsigned char**)((const unsigned char*)resEntry + 124);
                    char szTex0[24]; szTex0[0] = 0;
                    unsigned int dwMat0 = 0;
                    if (pMat0)
                    {
                        const unsigned char* pT0 = *(const unsigned char**)pMat0;
                        if (pT0)
                        {
                            memcpy(szTex0, pT0 + 0x20, 23); szTex0[23] = 0;
                            for (int c = 0; c < 23; c++)
                                if ((unsigned char)szTex0[c] < 0x20 || (unsigned char)szTex0[c] > 0x7E) { szTex0[c] = 0; break; }
                        }
                        dwMat0 = (unsigned)pMat0[8] | ((unsigned)pMat0[9] << 8) |
                                 ((unsigned)pMat0[10] << 16) | ((unsigned)pMat0[11] << 24);
                    }
                    unsigned int nPl0 = 0xDEADBEEFu;   // prelit-массива нет
                    if (pGB && (pGB->flags & rpGEOMETRYPRELIT) && pGB->preLitLum)
                    {
                        const RwRGBA* pl0 = pGB->preLitLum;
                        nPl0 = (unsigned)pl0->red | ((unsigned)pl0->green << 8) |
                               ((unsigned)pl0->blue << 16) | ((unsigned)pl0->alpha << 24);
                    }
                    // b403: id и координаты объекта — по ним лавка тюрьмы
                    // опознаётся близостью к игроку, а не перебором моделей.
                    char szPos[56];
                    if (object && (uintptr_t)object == g_pBlkAtomic)
                        snprintf(szPos, sizeof(szPos), "id=%d pos=%.1f %.1f %.1f",
                                 g_nBlkObjId, g_vBlkPos.x, g_vBlkPos.y, g_vBlkPos.z);
                    else
                        snprintf(szPos, sizeof(szPos), "id=? pos=?");
                    Log("[BLK] res=%p модель=%d a4=%X live=%X мат0=%08X '%s' pl0=%08X native=%d %s",
                        resEntry, g_iLastRenderedObject, a4, nLiveB, dwMat0, szTex0, nPl0,
                        (pGB && (pGB->flags & 0x01000000)) ? 1 : 0, szPos);
                }
            }
            // «своя» ли это отрисовка: пачка, сам атомик или его геометрия
            // совпали с тем, что отложил CObject_Render_hook (ключ objwatch).
            bool bWatch = false;
            for (int i = 0; i < s_nDrwWatch; i++)
            {
                uintptr_t w = s_aDrwWatch[i];
                if ((uintptr_t)resEntry == w || object == w) { bWatch = true; break; }
                if (object && (uintptr_t)RpAtomicGetGeometry((RpAtomic*)object) == w)
                { bWatch = true; break; }
            }
            // b391: прибор по классу — печатаем весь N=1 P=0 (лимит строк тот же).
            if (g_fxFlags.drwn1 && bN1P0) bWatch = true;
            char szM[256];
            int nS = 0, nShown = 0;
            szM[0] = 0;
            // Указатель материала — по +124+i*88 (та же раскладка, что в краш-фиксе
            // этого файла; в IDA это запись +132+i*88 минус 8).
            for (unsigned int i = 0; i < nMat; i++)
            {
                unsigned char* pMat = *(unsigned char**)((const unsigned char*)resEntry + 124 + i * 88);
                // b541 (18.11.2026): СТРАЖ. Ключ drwcoef=-1 (кривая правка fx.ini)
                // держал прибор «правка на отрисовке» включённым на КАЖДОЙ отрисовке;
                // 18.11 в потоке рендера он прочитал мусорный указатель материала →
                // SIGSEGV (последняя модель 560). Окно — как у стража b526:
                // настоящие указатели движка лежат в 0x6..0x8.
                if (!pMat || (uintptr_t)pMat < 0x6000000000ull || (uintptr_t)pMat >= 0x8000000000ull)
                    break;   // как движок: мусорный/нулевой материал — конец пачки
                char szTex[24]; szTex[0] = 0;
                const unsigned char* pTex = *(const unsigned char**)pMat;
                if (pTex)
                {
                    memcpy(szTex, pTex + 0x20, 23); szTex[23] = 0;
                    for (int c = 0; c < 23; c++)
                        if ((unsigned char)szTex[c] < 0x20 || (unsigned char)szTex[c] > 0x7E) { szTex[c] = 0; break; }
                }
                // b384: правка — до чтения значений движком, только по совпадению
                // имени текстуры (пустое drwtex = все материалы).
                if (bFix && *pnSaved < nMax &&
                    (!g_fxFlags.drwtex[0] || (szTex[0] && strstr(szTex, g_fxFlags.drwtex))))
                {
                    unsigned char* pSaveOne = pSave + (*pnSaved) * 24;
                    memcpy(pSaveOne, pMat, 8);          // b385: текстура (8 байт)
                    memcpy(pSaveOne + 8, pMat + 8, 4);   // b385: цвет+альфа
                    memcpy(pSaveOne + 12, pMat + 24, 12); // b386: коэффициенты
                    ppMat[*pnSaved] = pMat;
                    (*pnSaved)++;
                    if (g_fxFlags.drwtex2[0] && s_pDrwTex2)
                        *(uintptr_t*)pMat = s_pDrwTex2;
                    if (g_fxFlags.drwrgb >= 0)
                    {
                        pMat[8]  = (unsigned char)((g_fxFlags.drwrgb >> 16) & 0xFF);
                        pMat[9]  = (unsigned char)((g_fxFlags.drwrgb >> 8) & 0xFF);
                        pMat[10] = (unsigned char)(g_fxFlags.drwrgb & 0xFF);
                    }
                    if (g_fxFlags.drwalpha >= 0)
                        pMat[11] = (unsigned char)g_fxFlags.drwalpha;
                    // b386: коэффициенты (+24 окружение, +28, +32 диффуз).
                    if (g_fxFlags.drwcoef == 1)      { *(float*)(pMat+24) = 1.0f; *(float*)(pMat+28) = 1.0f; *(float*)(pMat+32) = 1.0f; }
                    else if (g_fxFlags.drwcoef == 2) { *(float*)(pMat+32) = 1.0f; }
                    else if (g_fxFlags.drwcoef == 3) { *(float*)(pMat+24) = 1.0f; }
                    // b391: усилить ОКРУЖЕНИЕ у N=1 P=0 (чёрные боковые стены).
                    // Значение возвращает DrwProbeUndo (24-байтная запись уже
                    // содержит +24/+28/+32), поэтому умножение живёт один вызов.
                    if (g_fxFlags.n1amb > 0 && bN1P0)
                        *(float*)(pMat + 24) *= (float)g_fxFlags.n1amb / 100.0f;
                    // b385: снять свет на время вызова — один раз на вызов.
                    if (g_fxFlags.drwlitoff && s_nDrwLitPrev < 0)
                    {
                        int* pLit = (int*)(g_libGTASA + 0xD1071C);
                        s_nDrwLitPrev = *pLit;
                        *pLit = 0;
                    }
                }
                unsigned int a = pMat[11];
                bool bBlack = (pMat[8] | pMat[9] | pMat[10]) == 0;
                if (a != 255) s_nDrwAlpha++;
                if (bBlack) s_nDrwRgb0++;
                if (!bWatch && a == 255 && !bBlack) continue;
                if (nShown >= 3 || s_nDrwLogLeft == 0 || nS >= 200) continue;
                nShown++; s_nDrwLogLeft--;
                nS += snprintf(szM + nS, sizeof(szM) - nS, " [%u]%p r=%02X%02X%02X%02X '%s' коэф=%.2f/%.2f/%.2f",
                               i, (const void*)pMat, pMat[8], pMat[9], pMat[10], a, szTex,
                               (double)*(const float*)(pMat + 24), (double)*(const float*)(pMat + 28),
                               (double)*(const float*)(pMat + 32));
                if (nS < 0 || nS > (int)sizeof(szM) - 4) nS = (int)sizeof(szM) - 4;
            }
            if (nShown)
            {
                // b399: живые флаги геометрии в момент отрисовки — отделить
                // «флаги откатились» (live=76) от «движок рисует из старого
                // инстанса» (live=1E, а a4=76). lock — lockedSinceLastInst
                // (сколько ещё не перестроено): после лечения должен стать 0.
                unsigned int nLive = 0;
                int nLock = -1;
                if (object)
                {
                    RpGeometry* pGLive = RpAtomicGetGeometry((RpAtomic*)object);
                    if (pGLive) { nLive = pGLive->flags; nLock = (int)pGLive->lockedSinceLastInst; }
                }
                Log("[DRW] res=%p атом=%p модель=%d a4=%X live=%X lock=%d свет=%d мой=%d правка=%d светснят=%d tex2='%s'%s",
                    resEntry, (void*)object, g_iLastRenderedObject,
                    a4, nLive, nLock, (int)*(const int*)(g_libGTASA + 0xD1071C), (int)bWatch, *pnSaved,
                    (int)(s_nDrwLitPrev >= 0), g_fxFlags.drwtex2, szM);
            }
        }
    }
    uint32_t dwNow = GetTickCount();
    if (dwNow - s_dwDrwLast >= 1000)
    {
        s_dwDrwLast = dwNow;
        Log("[DRW] за секунду: вызовов=%u материалов=%u альфа!=255=%u rgb=0=%u",
            s_nDrwCalls, s_nDrwMats, s_nDrwAlpha, s_nDrwRgb0);
        s_nDrwCalls = s_nDrwMats = s_nDrwAlpha = s_nDrwRgb0 = 0;
        s_nDrwLogLeft = 10;
    }
}

// b384: вернуть материалам то, что было до правки (см. выше). b385: запись стала
// 12 байт — 8 байт текстуры + 4 байта цвета; b386: 24 байта — плюс 12 байт
// коэффициентов (+24/+28/+32). Свет возвращает сам хук (s_nDrwLitPrev).
static void DrwProbeUndo(int n, void** ppMat, unsigned char* pSave)
{
    for (int i = 0; i < n; i++)
        if (ppMat[i])
        {
            unsigned char* pSaveOne = pSave + i * 24;
            memcpy(ppMat[i], pSaveOne, 8);
            memcpy((unsigned char*)ppMat[i] + 8, pSaveOne + 8, 4);
            memcpy((unsigned char*)ppMat[i] + 24, pSaveOne + 12, 12);
        }
}

void CObject_Render_hook(CObjectGta* thiz)
{
    CObjectGta *object = thiz;
    if(pNetGame && object != 0)
    {
        timespec tsA, tsB, tsC;
        clock_gettime(CLOCK_MONOTONIC, &tsA);
        // b341: ОДИН поиск в хеш-индексе вместо двух. Было: FindObjectFromGtaPtr
        // (внутри — FindIDFromGtaPtr + доступ к m_pObjects) И следом ещё один
        // FindIDFromGtaPtr — двойной обход на КАЖДЫЙ отрисованный объект (в мэрии
        // 400+ объектов/кадр). Теперь один обход: id + GetAt по нему.
        CObjectPool* pPoolRc = pNetGame->GetObjectPool();
        CObject* pObject = nullptr;
        // b326: отметка отрисовки этого объекта в текущей секунде (см. [RCNT]).
        OBJECTID oidRc = (OBJECTID)-1;   // b328: id объекта для приборов ниже
        bool bHideThis = false;          // b376: вердикт objhide (считается ниже, где виден rwObject)
        if (pPoolRc)
        {
            oidRc = pPoolRc->FindIDFromGtaPtr(object);
            if (oidRc < MAX_OBJECTS)
            {
                pObject = pPoolRc->GetAt(oidRc);
                g_nObjRenderCnt[oidRc]++;
                ObjectsDupDrawAppend(oidRc);   // b327: [DUPDRAW] порядок двойников
            }
        }
        clock_gettime(CLOCK_MONOTONIC, &tsB);
        g_nPerfObjRenders++;
        g_nPerfFindNs += (uint64_t)(tsB.tv_sec - tsA.tv_sec) * 1000000000ull
                       + (uint64_t)(tsB.tv_nsec - tsA.tv_nsec);
        if(pObject && pObject->m_pEntity)
        {
            RwObject* rwObject = (RwObject*)pObject->m_pEntity->m_pRwObject;
            if(rwObject)
            {
                // b403: запомнить атомик, id и позицию — их читает прибор [BLK]
                // (объявлены перед DrwProbeDraw). Дёшево: три записи на объект.
                g_pBlkAtomic = (uintptr_t)rwObject;
                g_nBlkObjId  = (oidRc < MAX_OBJECTS) ? (int)oidRc : -1;
                g_vBlkPos    = pObject->m_vecPos;
                // b328: [OBJGEOM] — один раз на объект (при первой отрисовке):
                // модель и указатель её геометрии. Нужен, чтобы решить, можно ли
                // применять материалы ОДИН раз при создании: если геометрия у
                // каждого объекта своя (клон) — можно (и покадровый путь не нужен);
                // если общая — нельзя (у двойников мэрии текстуры РАЗНЫЕ).
                if (oidRc < MAX_OBJECTS)
                {
                    static uintptr_t s_aGeomLogged[MAX_OBJECTS] = {0};
                    RpAtomic* pAtG = (RpAtomic*)(pObject->m_pEntity->m_pRwAtomic);
                    if (!pAtG) pAtG = (RpAtomic*)rwObject;
                    uintptr_t pGeoG = (pAtG && pAtG->geometry) ? (uintptr_t)pAtG->geometry : 0;
                    if (pGeoG && s_aGeomLogged[oidRc] != pGeoG)
                    {
                        s_aGeomLogged[oidRc] = pGeoG;
                        Log("[OBJGEOM] id=%d m=%d geom=%llX", (int)oidRc, pObject->GetModel(),
                            (unsigned long long)pGeoG);
                    }
                }

                // b376: прибор objhide — вердикт для среза отрисовки ниже (там
                // rwObject уже не в области видимости). Класс — РОДНОЙ (карта
                // «геометрия → класс» в util.cpp, заполняется лечением).
                if (g_fxFlags.objhide)
                {
                    ObjHideProbe probe = { g_fxFlags.objhide, false };
                    if (rwObject->type == 1
                        && ObjHideClassMatch(((RpAtomic*)rwObject)->geometry, probe.nSel))
                        probe.bHit = true;
                    if (!probe.bHit && rwObject->parent)
                        RwFrameForAllObjects((RwFrame*)rwObject->parent, ObjHideProbeCB, &probe);
                    bHideThis = probe.bHit;
                }

                // ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): кольцо-маркер 1317 — состояние
                // модели и текстуры материала раз в 2 секунды (см. util.cpp).
                if(pObject->GetModel() == 1317)
                    RwFrameForAllObjects((RwFrame*)rwObject->parent, (RwObject *(*)(RwObject *, void *))Object1317ProbeCallBack, pObject);

                // SetObjectMaterial
                if(pObject->m_bHasMaterial || pObject->m_bHasMaterialText)
                {
                    RwFrameForAllObjects((RwFrame*)rwObject->parent, (RwObject *(*)(RwObject *, void *))ObjectMaterialCallBack, pObject);
                    //RpAtomic* atomic = (RpAtomic*)object->m_pRwAtomic;
                    //RpGeometryForAllMaterials(atomic->geometry, ObjectMaterialCallBack, (void*)pObject);
                }
                else if (rwObject->type == 1) // только атомик — не клумп/сектор
                {
                    // b335/b336 (09.10.2026): объект БЕЗ материала от сервера —
                    // колбэк выше не вызывается, а тёмный prelit у N=0 у таких
                    // объектов тоже красит их в чёрный (корнизы 19866, рамы
                    // 18762..18981 — «одна сторона нормально, другая чёрная»).
                    // Забеливаем prelit напрямую (внутри — только зона мэрии,
                    // z 1400-1700); заливка один раз на геометрию (кольцо внутри),
                    // снятие флага света — на каждом вызове.
                    //
                    // b338: СНАЧАЛА снимок родных флагов — ObjectMaterialRestore
                    // после рендера вернёт их, и снятие света не утечёт на
                    // экземпляры той же модели вне зоны мэрии.
                    RpAtomic* pAtW = (RpAtomic*)rwObject;
                    if (pAtW->geometry)
                    {
                        ObjMatSaveGeometryPublic(pAtW->geometry);
                        ObjMatWhitenDarkPreLit(pAtW->geometry, pObject);
                    }
                }
                // SetObjectMaterialText
                if(pObject->m_bHasMaterialText)
                {
                    RwFrameForAllObjects((RwFrame*)rwObject->parent, (RwObject *(*)(RwObject *, void *))ObjectMaterialTextCallBack, pObject);
                    //RpAtomic* atomic = (RpAtomic*)object->m_pRwAtomic;
                    //RpGeometryForAllMaterials(atomic->geometry, ObjectMaterialTextCallBack, (void*)pObject);
                }

                // b377: ДОБИВКА НА КЛУМПЫ. Пути выше лечат только одиночный атомик
                // (rwObject->type == 1) либо атомики объекта С серверным материалом.
                // Объект-клумп без материала не лечится вообще — у его геометрий
                // остаётся N=0 L=1, и работает лотерея «текущей» нормали GL: стена
                // чёрная почти под любым углом (замер тюрьмы 16.10: прибор objhide=2
                // убрал чёрную плиту ⇒ её класс nat). Идём по ВСЕМ атомикам кадра
                // объекта и лечим каждую геометрию класса N=0 L=1 тем же
                // ObjMatWhitenDarkPreLit (внутри — гейт objlightfix, снимок флагов
                // для возврата после рендера). Геометрии с нормалями и уже
                // вылеченные (L=0) не трогаем — цена нулевая.
                if (g_fxFlags.objfixall)
                {
                    ObjFixAllProbe probe = { pObject, 0, 0 };
                    if (rwObject->type == 1)
                    {
                        ObjFixAllAtomic((RpAtomic*)rwObject, &probe);
                    }
                    else if (rwObject->parent)
                    {
                        RwFrameForAllObjects((RwFrame*)rwObject->parent, ObjFixAllCB, &probe);
                        if (probe.nAtom > 1 && probe.nFixed > 0)
                            ObjFixAllLog(oidRc, pObject, rwObject, &probe);
                    }
                }

                // b378: прибор objhidemodel — прячем объект по номеру модели.
                if (g_fxFlags.objhidemodel > 0 && pObject->GetModel() == g_fxFlags.objhidemodel)
                    bHideThis = true;

                // b379: прибор objprobe — подробный снимок объекта выбранной модели.
                // b395: отрицательное значение — снимок ВСЕХ объектов за кадр.
                if (g_fxFlags.objprobe != 0
                    && (g_fxFlags.objprobe < 0 || pObject->GetModel() == g_fxFlags.objprobe))
                    ObjProbeLog(oidRc, pObject, rwObject);

                // b382: запомнить атомики/геометрию объекта под наблюдением
                // рисовальщика — прибор [DRW] узнаёт его отрисовку по этим адресам.
                if (g_fxFlags.objwatch > 0 && pObject->GetModel() == g_fxFlags.objwatch)
                {
                    if (rwObject->type == 1)
                        DrwWatchCB(rwObject, nullptr);
                    else if (rwObject->parent)
                        RwFrameForAllObjects((RwFrame*)rwObject->parent, DrwWatchCB, nullptr);
                }

                // b380/b381: приборы objmatforce (белый непрозрачный материал) и
                // objmatalpha (принудительная альфа) — диагностика плиты 2691.
                {
                    int nHits = 0, nForceAlpha = -1;
                    if (g_fxFlags.objmatforce > 0 && pObject->GetModel() == g_fxFlags.objmatforce)
                    { nHits = 1; nForceAlpha = -1; }
                    else if (g_fxFlags.objmatalpha > 0 && pObject->GetModel() == g_fxFlags.objmatalpha)
                    { nHits = 1; nForceAlpha = g_fxFlags.objmatalphaval; }

                    if (nHits)
                    {
                        ObjMatForceProbe mf = { (int)oidRc, 0, 0, ObjMatForceNeedLog((int)oidRc), nForceAlpha };
                        if (rwObject->type == 1)
                        {
                            mf.nAtom++;
                            mf.nMat += ObjMatForceAtomic((RpAtomic*)rwObject, mf.nOid, mf.bLog, mf.nAlpha);
                        }
                        else if (rwObject->parent)
                            RwFrameForAllObjects((RwFrame*)rwObject->parent, ObjMatForceCB, &mf);
                        if (mf.bLog)
                            Log("[OMF] id=%d m=%d атомиков=%d материалов=%d -> %s",
                                mf.nOid, pObject->GetModel(), mf.nAtom, mf.nMat,
                                mf.nAlpha < 0 ? "белый" : "альфа");
                    }
                }
            }


        }

        clock_gettime(CLOCK_MONOTONIC, &tsC);
        g_nPerfMatNs += (uint64_t)(tsC.tv_sec - tsB.tv_sec) * 1000000000ull
                      + (uint64_t)(tsC.tv_nsec - tsB.tv_nsec);

        // b346: ЭКСПЕРИМЕНТ — срез САМОЙ отрисовки (renders=0 в fx.ini). Вся
        // подготовка выше (поиск, материалы, подсветка) выполняется как обычно,
        // а движковый вызов не делается. Сравнение fps при renders=0/1 и [DRAW]
        // покажут, сколько кадра съедает отрисовка (150+ вызовов/кадр), а сколько —
        // подготовка. [DRAW] печатает среднюю цену одного вызова.
        // b376: прибор objhide — объект выбранного КЛАССА геометрии не рисуем.
        // Так опознаётся чёрная стена: при каком классе она исчезнет — тот и её.
        // Проверяются все атомики кадра объекта (клумпы тоже), класс — родной
        // (вердикт посчитан выше, в блоке с rwObject).
        if (g_fxFlags.renders && !bHideThis)
        {
            if (!g_fxFlags.rqperf)
            {
                CObject_Render(object);   // b357: прибор снят — прямой вызов
            }
            else
            {
                timespec tsD, tsE;
                clock_gettime(CLOCK_MONOTONIC, &tsD);
                CObject_Render(object);
                clock_gettime(CLOCK_MONOTONIC, &tsE);
                g_nPerfDrawNs += (uint64_t)(tsE.tv_sec - tsD.tv_sec) * 1000000000ull
                               + (uint64_t)(tsE.tv_nsec - tsD.tv_nsec);
                g_nPerfDrawCnt++;
            }
        }

        // b322: вернуть материалам и геометрии исходные текстуры, цвета, флаги и
        // surfaceProps, которые ObjectMaterialCallBack подменил на время рендера
        // (геометрия общая у клонов одной модели — состояние нельзя оставлять).
        ObjectMaterialRestore();
    }

    //((void (*)(void))(g_libGTASA + (VER_x32 ? 0x005D1F98 + 1 : 0x6F6664)))();
    //((void (*)(void))(g_libGTASA + 0x5D1F5C + 1))();
}

/*((void (*)(void))(g_libGTASA + 0x5D1F48 + 1))();
				CObject_Render(thiz);
				// ActivateDirectional
				((void (*)(void))(g_libGTASA + 0x5D1F5C + 1))();*/
/* =============================================================================== */

// b315: ПЕР-ОБЪЕКТНАЯ дистанция отрисовки. Движок решает видимость объекта в
// CRenderer::SetupMapEntityVisibility (дизасм IDA: x0=CEntity*, x1=CBaseModelInfo*,
// s0=дистанция до камеры, w0=флаг LOD) и читает дистанцию МОДЕЛИ: [x1+0x38]
// (m_fDrawDistance). По ней же считает фейд (~22 ед. до границы).
// Проблема: дистанция у модели ОБЩАЯ, а сервер задаёт её КАЖДОМУ объекту (RPC 44).
// При пересылке пачек (destroy/create при входе в зону) у модели остаётся значение
// последнего созданного объекта: в мэрии модель 19475 осела на 50 м, 19445 скакала
// 300<->400 — «не все объекты появляются» / «мэрия работает неправильно».
// Фикс: на время вызова подменяем dd модели дистанцией ЭТОГО объекта (m_fObjectDD,
// из конструктора CObject) и возвращаем как было — движок сам делает и cull, и
// фейд по правильной дистанции. Стоимость — O(1) поиск в индексе пула (b308).
int (*SetupMapEntityVisibility)(void* pEntity, CBaseModelInfo* pInfo, float fDist, bool bIsLod);

// b343-b346: struct FxFlags и g_fxFlags перенесены ВЫШЕ — к объявлению хука
// CObject::Render (его читают и CObject_Render_hook, и SetupMapEntityVisibility_hook).

// b316: прибор — сколько сущностей за кадр доходит до проверки видимости (вся
// карта) и сколько из них наши. b317: плюс гистограмма дистанций наших объектов
// и разовые пробы радиуса модели — чтобы настроить отсечение мелких/дальних.
uint32_t g_nPerfVisCalls = 0;
uint32_t g_nPerfVisOurs = 0;        // наших объектов прошло проверку (все)
uint32_t g_nPerfVisSwap = 0;        // из них с подменой dd (b315)
uint32_t g_nPerfVisDist[7] = {0};   // <30, 30-60, 60-100, 100-150, 150-250, 250-400, 400+
uint32_t g_nPerfCut[3] = {0};       // b318: срезано мелких / средних / крупных
uint32_t g_nPerfMapCalls = 0;       // b319: вызовов по карте (не наши)
uint32_t g_nPerfMapCut = 0;         // b319: карта — мелкий декор срезан (dd применён)
uint32_t g_nPerfSkipOurs = 0;       // b320: ранних скипов движка — наших
uint32_t g_nPerfSkipMap = 0;        // b320: ранних скипов движка — карта
uint32_t g_nPerfLodCalls = 0;       // b320: из вызовов — с bIsLod=1 (проверка теории)
float g_fPerfMultRaw = -1.0f;       // b319: сырой множитель дистанции (для [ENV])
float g_fPerfFarClip = -1.0f;       // b319: ms_fFarClipPlane (для [ENV])
float g_fPerfFadeRaw = -1.0f;       // b320: FadeDistMult (для [ENV])

// b318: срез мелких/средних наших объектов по радиусу модели — мелкий декор не
// тянем издалека (радиусы живые: 0.1-1.5 м — лампы/растения, 69-88 м — корпуса
// мэрии). Структуры (радиус >= kCutR3) и карта не трогаются. Фейд даёт сам
// движок: он плавно гасит объект за 22 ед. до dd.
// b357: САМИ ПРЕДЕЛЫ переехали в fx.ini (cut1/cut2/cut3, mapcut1/mapcut2/mapcut3) —
// крутятся на ходу без пересборки. Здесь остались только ГРАНИЦЫ радиусов.
static const float kCutR1 = 2.0f;    // совсем мелочь (лампы, растения)
static const float kCutR2 = 6.0f;    // средний декор
static const float kCutR3 = 12.0f;   // крупное; радиус >= kCutR3 (структуры) не режем
// b319: предел для мелкого декора КАРТЫ (радиус < kCutR1) — теперь mapcut1 (умолч. 120).
static const float kMapCutD = 120.0f;   // b357: справка, живое значение — mapcut1

// b319: множитель дистанции из настройки игры — TheCamera+0xF4 (0x9F86F8+0xF4).
// В SetupMapEntityVisibility видимость = dd * mult (дизасм: v5 = v4 * dword_9F87EC).
// Значение при настройке 55% — 0.8453 (замер b319); мусор/ноль/NaN трактуем как
// 1.0 (завышает порог скипа — безопасная сторона).
static float GetDDMult()
{
    float fMult = *(float*)(g_libGTASA + 0x9F86F8 + 0xF4);
    g_fPerfMultRaw = fMult;
    g_fPerfFarClip = *(float*)(g_libGTASA + 0xA0D6D0);
    if (!(fMult > 0.05f) || fMult > 2.0f) fMult = 1.0f;
    return fMult;
}

// b320: запас к порогу скипа. Движок (дизасм 0x4b68b8) держит объект и за dd:
// добавление в рендер-лист до dist < v5 + 22*FadeDistMult (для dd>213), запись
// в LOD-список до dist < v5 + 44*FadeDistMult + 10. Берём верхнюю границу плюс
// запас 12. При FadeDistMult=1.0 (0x87A1BC) получается 66.
static float GetSkipMargin()
{
    float fFade = *(float*)(g_libGTASA + 0x87A1BC);
    g_fPerfFadeRaw = fFade;
    if (!(fFade > 0.05f) || fFade > 4.0f) fFade = 1.0f;
    return fFade * 44.0f + 10.0f + 12.0f;
}

// b325: MarkModelHidden УБРАН. Поля pInfo+0x26 (альфа модели) и pInfo+0x2C.бит0
// живут НА МОДЕЛИ и ОБЩИЕ для всех её экземпляров. При повороте камеры меняется
// состав дальних сущностей во frustum: далёкий собрат модели то попадает под наш
// скип, то нет — и запись в общие поля то ставилась, то снималась, переключая
// состояние ближних экземпляров (пол мэрии 19552, панели 2791/2774: «сплошной ↔
// с альфой»). Эталон sampunity при повороте не мигает (тест игрока 08.10.2026) —
// значит источник наш. Скип остаётся чистым «не рисовать»: return 0 без записи
// в модель (как если бы сущность была за пределами рендера).

// b317: разовая проба радиуса модели. Цепочка из IDA: pInfo+0x30 -> bound-структура,
// в ней +0x18 центр (CEntity::GetBoundCentre 0x48be9c) и +0x24 радиус (запас far clip
// в SetupMapEntityVisibility 0x4b68b8). Радиус нужен, чтобы отсекать мелкий декор,
// не трогая стены.
static void ProbeModelRadius(int iModel, CBaseModelInfo* pInfo)
{
    static int s_nProbed[60];
    static int s_nProbedCount = 0;
    if (s_nProbedCount >= 60) return;
    for (int i = 0; i < s_nProbedCount; i++)
        if (s_nProbed[i] == iModel) return;
    s_nProbed[s_nProbedCount++] = iModel;

    float fRadius = -1.0f;
    void* pBound = *(void**)((char*)pInfo + 0x30);
    if (pBound) fRadius = *(float*)((char*)pBound + 0x24);
    Log("[MODR] model %d: bound %p, radius %.2f, dd %.0f", iModel, pBound, fRadius, pInfo->m_fDrawDistance);
}

// b341: сторож [VISCHG] выключен — расследование b325/b326 закрыто (мерцание снято
// b325 (MarkModelHidden) и b338/b340 NATFIX). Раньше звался на КАЖДЫЙ визибилити-
// вызов наших объектов в мэрии (сотни/кадр): чтения полей модели + сравнение.
// Включать обратно = поставить true.
static const bool kDiagVisChg = false;

// b326: ПРИБОР [VISCHG] — сторож ОБЩИХ полей модели (pInfo+0x24 и +0x2C: альфа
// модели (+0x26) и биты скрытия (+0x2C), которые писал наш убранный в b325
// MarkModelHidden). Поля принадлежат МОДЕЛИ, а не объекту: клоны одной модели
// делят их, поэтому запись от дальнего клона переключает вид ближних — ровно
// этот класс бага снял b325 со своей стороны. Здесь ловим, не пишет ли туда
// движок САМ (его фейд у границы дистанции): тогда при повороте камеры состав
// дальних клонов во frustum меняется — и ближние стены мерцают. Пишем каждое
// изменение, случившееся внутри вызова движка, для объектов мэрии рядом.
static void ProbeVisModelFields(CObject* pObject, CBaseModelInfo* pInfo, float fDist,
                                uint32_t u24Before, uint32_t u2CBefore, int nResult)
{
    if (!pObject || !pInfo) return;
    if (fDist > 60.0f) return;
    if (!(pObject->m_vecPos.z > 1400.0f && pObject->m_vecPos.z < 1600.0f)) return;

    const uint32_t u24After = *(uint32_t*)((char*)pInfo + 0x24);
    const uint32_t u2CAfter = *(uint32_t*)((char*)pInfo + 0x2C);
    if (u24After == u24Before && u2CAfter == u2CBefore) return;

    static int s_nVisChgLogged = 0;
    if (s_nVisChgLogged >= 3000) return;
    s_nVisChgLogged++;

    Log("[VISCHG] m=%d pos=%.1f %.1f %.1f d=%.1f f24 %08X->%08X f2C %08X->%08X res=%d",
        pObject->GetModel(),
        pObject->m_vecPos.x, pObject->m_vecPos.y, pObject->m_vecPos.z,
        fDist, u24Before, u24After, u2CBefore, u2CAfter, nResult);
}

// b347: ПРИБОР — сколько времени кадр проводит ВНУТРИ движковой проверки видимости.
// Все вызовы движка в хуке ниже идут через VisEngineTimed (макрос после хука).
uint64_t g_nPerfVisEngNs = 0;
uint32_t g_nPerfVisEngCnt = 0;
int VisEngineTimed(void* pEntity, CBaseModelInfo* pInfo, float fDist, bool bIsLod)
{
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int r = SetupMapEntityVisibility(pEntity, pInfo, fDist, bIsLod);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_nPerfVisEngNs += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull
                     + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    g_nPerfVisEngCnt++;
    return r;
}
// b357: таймер — только когда включены приборы (rqperf=1). В рабочем режиме
// вызов идёт напрямую: без 2×clock_gettime на каждый из ~1800 визибилити-вызовов
// кадра (b347-v2). Снят #undef после хука — ниже.
#define SetupMapEntityVisibility (g_fxFlags.rqperf ? VisEngineTimed : SetupMapEntityVisibility)

int SetupMapEntityVisibility_hook(void* pEntity, CBaseModelInfo* pInfo, float fDist, bool bIsLod)
{
    g_nPerfVisCalls++;
    // b326: снимок ОБЩИХ полей модели ДО вызова движка (см. ProbeVisModelFields)
    const uint32_t u24Entry = pInfo ? *(uint32_t*)((char*)pInfo + 0x24) : 0;
    const uint32_t u2CEntry = pInfo ? *(uint32_t*)((char*)pInfo + 0x2C) : 0;
    CObject* pProbeObj = nullptr;   // b326: наш объект для [VISCHG], если нашли
    if (bIsLod) g_nPerfLodCalls++;   // b320: проверка теории «bIsLod=1 у всей карты»

    // b344: ЭКСПЕРИМЕНТ — принудительный срез мира по дистанции (world=N, fx.ini).
    // Гипотеза: fps упирается в CPU-поток рендера (RenderQueue ~170 мкс на draw
    // call, 202 рендера/кадр = 36 мс), значит число объектов в кадре — рычаг.
    // Возврат 0 = «невидим» — та же семантика, что у скипа b320 ниже. 0 = выкл.
    if (g_fxFlags.world > 0.5f && fDist > g_fxFlags.world)
        return 0;
    if (pNetGame && pInfo)
    {
        CObjectPool* pPool = pNetGame->GetObjectPool();
        if (pPool)
        {
            // Для объектов не из нашего пула (карта, здания) вернёт nullptr.
            CObject* pObject = pPool->FindObjectFromGtaPtr((CPhysical*)pEntity);
            if (pObject)
            {
                pProbeObj = pObject;   // b326: для [VISCHG] на выходе
                g_nPerfVisOurs++;
                // b317: гистограмма дистанций (для настройки отсечения по размеру)
                int nB = (fDist < 30.0f) ? 0 : (fDist < 60.0f) ? 1 : (fDist < 100.0f) ? 2
                       : (fDist < 150.0f) ? 3 : (fDist < 250.0f) ? 4 : (fDist < 400.0f) ? 5 : 6;
                g_nPerfVisDist[nB]++;
                ProbeModelRadius(pObject->GetModel(), pInfo);

                // b318: срез по размеру модели. Радиус: pInfo+0x30 -> +0x24
                // (проверено [MODR] в b317: 0.09-169, живые значения). Битый или
                // нулевой радиус — не режем (fail-open).
                void* pBound = *(void**)((char*)pInfo + 0x30);
                float fRadius = pBound ? *(float*)((char*)pBound + 0x24) : 0.0f;
                float fCap = 0.0f;
                if (fRadius > 0.05f) {   // b357: пределы живые (fx.ini cut1/cut2/cut3, 0 = не резать)
                    if (fRadius < kCutR1) fCap = g_fxFlags.cut1;
                    else if (fRadius < kCutR2) fCap = g_fxFlags.cut2;
                    else if (fRadius < kCutR3) fCap = g_fxFlags.cut3;
                }
                // Настоящая дистанция объекта: своя (RPC 44) или текущая у модели.
                const float fDDTrue = (pObject->m_fObjectDD > 0.0f) ? pObject->m_fObjectDD
                                                                    : pInfo->m_fDrawDistance;

                // b320: за границей всего, что движок мог бы нарисовать, не зовём
                // движок вовсе — он вернул бы «невидим» и ничего не сделал. Движок
                // рисует до v5 = dd*mult (фейд-полоса до +22 при dd>213) и до
                // v5 + 54 ведёт LOD-список — порог берём с запасом GetSkipMargin.
                // b319 гейтил скип по !bIsLod, но вызывающие (SetupEntityVisibility
                // 0x4b63ec, SetupBigBuildingVisibility 0x4b6c20) передают bIsLod=1
                // для обычной карты — гейт убивал скип целиком (замер: скип 0 при
                // ~1600 выз/кадр). Дист в вызывающем завышается правилом «300» при
                // dd*mult>300 — такие dd не скипаем.
                {
                    const float fMult = GetDDMult();
                    const float fEffDD = (fCap > 0.0f && fDDTrue > fCap) ? fCap : fDDTrue;
                    if (fEffDD > 0.05f && fDDTrue * fMult <= 300.0f
                        && fDist > fEffDD * fMult + GetSkipMargin())
                    {
                        g_nPerfSkipOurs++;
                        return 0;   // b325: без записи в модель (общие поля!)
                    }
                }

                if (fCap > 0.0f && fDDTrue > fCap)
                {
                    if (fRadius < kCutR1) g_nPerfCut[0]++;
                    else if (fRadius < kCutR2) g_nPerfCut[1]++;
                    else g_nPerfCut[2]++;
                    const float fSaved = pInfo->m_fDrawDistance;
                    pInfo->m_fDrawDistance = fCap;
                    const int nResult = SetupMapEntityVisibility(pEntity, pInfo, fDist, bIsLod);
                    if (kDiagVisChg) ProbeVisModelFields(pObject, pInfo, fDist, u24Entry, u2CEntry, nResult); // b326/b341
                    pInfo->m_fDrawDistance = fSaved;
                    return nResult;
                }

                if (pObject->m_fObjectDD > 0.0f && pInfo->m_fDrawDistance != pObject->m_fObjectDD)
                {
                    g_nPerfVisSwap++;
                    const float fSaved = pInfo->m_fDrawDistance;
                    pInfo->m_fDrawDistance = pObject->m_fObjectDD;
                    const int nResult = SetupMapEntityVisibility(pEntity, pInfo, fDist, bIsLod);
                    if (kDiagVisChg) ProbeVisModelFields(pObject, pInfo, fDist, u24Entry, u2CEntry, nResult); // b326/b341
                    pInfo->m_fDrawDistance = fSaved;
                    return nResult;
                }
            }
            else
            {
                // b320: КАРТА (не наш объект). b357: предел по размеру модели ЖИВОЙ:
                // радиус <2 м — mapcut1 (было жёстко 120), 2..6 — mapcut2, 6..12 —
                // mapcut3 (0 = не резать). Всё за границей возможной отрисовки — без
                // вызова движка (тот же скип, что и для наших выше; гейт !bIsLod
                // снят — см. комментарий в скипе наших).
                g_nPerfMapCalls++;
                if (pInfo->m_fDrawDistance > 0.05f)
                {
                    const float fMultM = GetDDMult();
                    void* pBoundM = *(void**)((char*)pInfo + 0x30);
                    const float fRadiusM = pBoundM ? *(float*)((char*)pBoundM + 0x24) : 0.0f;
                    float fMapCap = 0.0f;
                    if (fRadiusM > 0.05f) {
                        if (fRadiusM < kCutR1) fMapCap = g_fxFlags.mapcut1;
                        else if (fRadiusM < kCutR2) fMapCap = g_fxFlags.mapcut2;
                        else if (fRadiusM < kCutR3) fMapCap = g_fxFlags.mapcut3;
                    }
                    const bool bCap = (fMapCap > 0.05f && pInfo->m_fDrawDistance > fMapCap);
                    const float fEffDD = bCap ? fMapCap : pInfo->m_fDrawDistance;
                    if (pInfo->m_fDrawDistance * fMultM <= 300.0f
                        && fDist > fEffDD * fMultM + GetSkipMargin())
                    {
                        g_nPerfSkipMap++;
                        return 0;   // b325: без записи в модель (общие поля!)
                    }
                    if (bCap)
                    {
                        if (fRadiusM < kCutR1) g_nPerfMapCut++;   // [PERFW]: «мелк срез» — как раньше
                        const float fSaved = pInfo->m_fDrawDistance;
                        pInfo->m_fDrawDistance = fMapCap;
                        const int nResult = SetupMapEntityVisibility(pEntity, pInfo, fDist, bIsLod);
                        pInfo->m_fDrawDistance = fSaved;
                        return nResult;
                    }
                }
            }
        }
    }
    const int nResultFinal = SetupMapEntityVisibility(pEntity, pInfo, fDist, bIsLod);
    if (kDiagVisChg) ProbeVisModelFields(pProbeObj, pInfo, fDist, u24Entry, u2CEntry, nResultFinal); // b326/b341
    return nResultFinal;
}
#undef SetupMapEntityVisibility

/* =============================================================================== */

/* =============================================================================== */

bool NotifyEnterVehicle(CVehicleGTA *_pVehicle)
{
    if(!pNetGame) {
        return false;
    }

    CVehiclePool *pVehiclePool = pNetGame->GetVehiclePool();
    if(!pVehiclePool) {
        return false;
    }

    CVehicle *pVehicle = nullptr;
    VEHICLEID VehicleID = pVehiclePool->FindIDFromGtaPtr(_pVehicle);

    if(VehicleID <= 0 || VehicleID >= MAX_VEHICLES) {
        return false;
    }

    if(!pVehiclePool->GetSlotState(VehicleID)) {
        return false;
    }

    pVehicle = pVehiclePool->GetAt(VehicleID);
    if(!pVehicle) {
        return false;
    }

    CLocalPlayer *pLocalPlayer = pNetGame->GetPlayerPool()->GetLocalPlayer();

    if(pLocalPlayer) {
        Log("Vehicle ID: %d", VehicleID);
        pLocalPlayer->SendEnterVehicleNotification(VehicleID, false);
    }

    return true;
}

int (*TaskEnterVehicle)(uintptr_t a1, uintptr_t a2);
int TaskEnterVehicleHook(uintptr_t a1, uintptr_t a2)
{
    if(!NotifyEnterVehicle((CVehicleGTA*)a1)) {
        return false;
    }

    // CTask::operator new
    uintptr_t pTask = ((uintptr_t (*)(void))(g_libGTASA + (VER_x32 ? 0x4D6A70:0x5D7414)))();

    // CTaskComplexEnterCarAsDriver::CTaskComplexEnterCarAsDriver
    ((void (__fastcall *)(uintptr_t, uintptr_t))(g_libGTASA + (VER_x32 ? 0x4F6FE0:0x6007E0)))(pTask, a1);

    // CTaskManager::SetTask
    ((int (__fastcall *)(uintptr_t, uintptr_t, int, int))(g_libGTASA + (VER_x32 ? 0x53397A:0x64E084)))(a2, pTask, 3, 0);

    return true;
}

void (*CTaskComplexLeaveCar)(uintptr_t** thiz, CVehicleGTA* pVehicle, int iTargetDoor, int iDelayTime, bool bSensibleLeaveCar, bool bForceGetOut);
void CTaskComplexLeaveCar_hook(uintptr_t** thiz, CVehicleGTA* pVehicle, int iTargetDoor, int iDelayTime, bool bSensibleLeaveCar, bool bForceGetOut)
{
    uintptr_t dwRetAddr = 0;
    __asm__ volatile ("mov %0, lr" : "=r" (dwRetAddr));
    dwRetAddr -= g_libGTASA;

    if (dwRetAddr == 0x409A42+1 || dwRetAddr == 0x40A818+1)
    {
        if (pNetGame)
        {
            if ((CVehicleGTA*)GamePool_FindPlayerPed()->pVehicle == pVehicle)
            {
                CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
                VEHICLEID VehicleID = pVehiclePool->FindIDFromGtaPtr((CVehicleGTA*)GamePool_FindPlayerPed()->pVehicle);
                if (VehicleID != INVALID_VEHICLE_ID)
                {
                    CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
                    CLocalPlayer* pLocalPlayer = pNetGame->GetPlayerPool()->GetLocalPlayer();
                    if (pVehicle && pLocalPlayer)
                    {
                        if (pVehicle->IsATrainPart())
                        {
                            RwMatrix mat = pVehicle->m_pVehicle->GetMatrix().ToRwMatrix();
                            pLocalPlayer->GetPlayerPed()->RemoveFromVehicleAndPutAt(mat.pos.x + 2.5f, mat.pos.y + 2.5f, mat.pos.z);
                        }
                        else
                        {
                            pLocalPlayer->SendExitVehicleNotification(VehicleID);
                        }
                    }
                }
            }
        }
    }

    (*CTaskComplexLeaveCar)(thiz, pVehicle, iTargetDoor, iDelayTime, bSensibleLeaveCar, bForceGetOut);
}

/* =============================================================================== */

uint32_t CRadar__GetRadarTraceColor(uint32_t color, uint8_t bright, uint8_t friendly)
{
    return TranslateColorCodeToRGBA(color);
}

#if VER_x32
uint32_t CHudColours__GetIntColour(uint32 colour_id)
{
	return TranslateColorCodeToRGBA(colour_id);
}
#else
uint32_t CHudColours__GetIntColour(uintptr* thiz, uint8 colour_id)
{
    return TranslateColorCodeToRGBA(colour_id);
}
#endif

/* =============================================================================== */

void (*AND_TouchEvent)(int type, int num, int posX, int posY);
void AND_TouchEvent_hook(int type, int num, int posX, int posY)
{
    // b544 (18.11.2026): ДВИЖЕНИЕ ПАЛЬЦА. В этом движке JNI-обёртки шлют
    // AND_TouchEvent(2) И на TouchStart, И на TouchMove (IDA: implOnTouchStart
    // 0x7D330C и implOnTouchMove 0x7D3324 обе передают тип 2), а тип 1 — только
    // на TouchEnd. Тип 3 (move) не приходит НИКОГДА. Поэтому свайп приходил
    // потоком push: ScrollPanel::touchMoveEvent не звался, и списки (TAB-список
    // игроков, чат, диалоги) не листались. Отличаем move по уже нажатой и
    // сдвинувшейся точке; push/pop — как раньше.
    static bool s_bTouchDown = false;
    static int  s_nTouchId = -1;
    static int  s_nTouchX = 0, s_nTouchY = 0;
    // b546 (18.11.2026): жест, начатый НА ЧАТЕ, движку не отдаём — прокрутка
    // истории больше не крутит камеру персонажа.
    static bool s_bUiOwnsTouch = false;

    if (pGame->IsGamePaused())
    {
        // ПРИБОР (b306): тач пришёл, а движок в паузе — UI его не увидит,
        // клавиатура чата не откроется. Не чаще раза в 2 секунды.
        static uint32_t s_dwLastPauseTouchLog = 0;
        uint32_t dwNow = GetTickCount();
        if (dwNow - s_dwLastPauseTouchLog > 2000) {
            s_dwLastPauseTouchLog = dwNow;
            Log("[PAUSE] тач type=%d при паузе движка — ушёл мимо UI", type);
        }
        if (type == 1) { s_bTouchDown = false; s_nTouchId = -1; }
        else if (type == 2) {
            if (!s_bTouchDown || s_nTouchId != num) { s_bTouchDown = true; s_nTouchId = num; }
            s_nTouchX = posX; s_nTouchY = posY;
        }
        return AND_TouchEvent(type, num, posX, posY);
    }

    if (pUI != nullptr)
    {
        if (type == 2)
        {
            const bool bMove = s_bTouchDown && s_nTouchId == num &&
                               (posX != s_nTouchX || posY != s_nTouchY);
            // b546: на первом касании решаем, кому принадлежит жест.
            if (!s_bTouchDown)
            {
                s_bUiOwnsTouch = (pUI->chat() && pUI->chat()->visible() &&
                                  pUI->chat()->contains(ImVec2((float)posX, (float)posY)));
            }
            pUI->touchEvent(ImVec2(posX, posY), bMove ? TouchType::move : TouchType::push);
            s_bTouchDown = true;
            s_nTouchId = num;
            s_nTouchX = posX;
            s_nTouchY = posY;
        }
        else if (type == 3)
        {
            pUI->touchEvent(ImVec2(posX, posY), TouchType::move);
            s_nTouchX = posX;
            s_nTouchY = posY;
        }
        else if (type == 1)
        {
            pUI->touchEvent(ImVec2(posX, posY), TouchType::pop);
            s_bTouchDown = false;
            s_nTouchId = -1;
        }

        // b546: жест начался на чате — движку его не отдаём (камера стоит).
        if (s_bUiOwnsTouch)
        {
            if (type == 1) s_bUiOwnsTouch = false;
            return;
        }

        if (pUI->keyboard()->visible() || pUI->dialog()->visible()) {
            AND_TouchEvent(1, 0, 0, 0);
            return;
        }
        else
        {
            if (pNetGame && pNetGame->GetTextDrawPool())
             {
                if (!pNetGame->GetTextDrawPool()->onTouchEvent(type, num, posX, posY)) {
                   return AND_TouchEvent(1, 0, 0, 0);
                }
             }
        }
    }

    if (pGame->IsGameInputEnabled())
        AND_TouchEvent(type, num, posX, posY);
    else
        AND_TouchEvent(1, 0, 0, 0);
}

/* =============================================================================== */

/* =============================================================================== */

/* =============================================================================== */



/* =============================================================================== */

extern CPlayerPed* g_pCurrentFiredPed;
extern BULLET_DATA* g_pCurrentBulletData;

extern int g_iLagCompensationMode;

void SendBulletSync(CVector* vecOrigin, CVector* a2, CColPoint *colPoint, CEntityGTA** ppEntity)
{
    CMatrix mat1, mat2;

    static BULLET_DATA bulletData;
    memset(&bulletData, 0, sizeof(BULLET_DATA));

    bulletData.vecOrigin.x = vecOrigin->x;
    bulletData.vecOrigin.y = vecOrigin->y;
    bulletData.vecOrigin.z = vecOrigin->z;

    bulletData.vecPos.x = colPoint->m_vecPoint.x;
    bulletData.vecPos.y = colPoint->m_vecPoint.y;
    bulletData.vecPos.z = colPoint->m_vecPoint.z;

    if (ppEntity)
    {
        CEntityGTA* pEntity = *ppEntity;
        if (pEntity)
        {
            if (g_iLagCompensationMode != 0)
            {
                bulletData.vecOffset.x = colPoint->m_vecPoint.x - pEntity->m_matrix->m_pos.x;
                bulletData.vecOffset.y = colPoint->m_vecPoint.y - pEntity->m_matrix->m_pos.y;
                bulletData.vecOffset.z = colPoint->m_vecPoint.z - pEntity->m_matrix->m_pos.z;
            }
            else
            {
                memset(&mat1, 0, sizeof(CMatrix));
                memset(&mat2, 0, sizeof(CMatrix));
                // RwMatrixOrthoNormalize
                auto entMat = pEntity->GetMatrix().ToRwMatrix();
                RwMatrixOrthoNormalize(reinterpret_cast<RwMatrix *>(&mat2), &entMat);
                // RwMatrixInvert
                Invert(mat1, mat2);

                ProjectMatrix(&bulletData.vecOffset, &mat1, &colPoint->m_vecPoint);
            }

            bulletData.pEntity = pEntity;
        }
        else bulletData.vecOffset = 0;
    }

    pGame->FindPlayerPed()->ProcessBulletData(&bulletData);
}
extern bool g_customFire;
int64(*CWeapon__FireInstantHit)(CWeapon* thiz, CPedGTA* pFiringEntity, CVector* vecOrigin, CVector* muzzlePosn, CEntityGTA* targetEntity,
                                CVector* target, CVector* originForDriveBy, bool arg6, bool muzzle);
int64 CWeapon__FireInstantHit_hook(CWeapon* thiz, CPedGTA* pFiringEntity, CVector* vecOrigin, CVector* muzzlePosn, CEntityGTA* targetEntity,
                                   CVector* target, CVector* originForDriveBy, bool arg6, bool muzzle)
{

    if (pNetGame && pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed()->m_pPed)		// CWeapon::Fire
    {
        if(pFiringEntity != GamePool_FindPlayerPed())
            return muzzle;

        if(pNetGame)
        {
            pNetGame->GetPlayerPool()->ApplyCollisionChecking();
        }

        if(pGame)
        {
            CPlayerPed *pPlayerPed = pGame->FindPlayerPed();
            if(pPlayerPed)
                pPlayerPed->FireInstant();
        }

        if(pNetGame)
        {
            pNetGame->GetPlayerPool()->ResetCollisionChecking();
        }

        return muzzle;
    }


    return CWeapon__FireInstantHit(thiz, pFiringEntity, vecOrigin, muzzlePosn, targetEntity,
                                   target, originForDriveBy, arg6, muzzle);
}
bool g_bForceWorldProcessLineOfSight = false;
uint32_t (*CWeapon__ProcessLineOfSight)(CVector *vecOrigin, CVector *vecEnd, CVector *vecPos, CPedGTA **ppEntity, CWeapon *pWeaponSlot, CPedGTA **ppEntity2, bool b1, bool b2, bool b3, bool b4, bool b5, bool b6, bool b7);
uint32_t CWeapon__ProcessLineOfSight_hook(CVector *vecOrigin, CVector *vecEnd, CVector *vecPos, CPedGTA **ppEntity, CWeapon *pWeaponSlot, CPedGTA **ppEntity2, bool b1, bool b2, bool b3, bool b4, bool b5, bool b6, bool b7)
{
    uintptr_t dwRetAddr = 0;
    GET_LR(dwRetAddr);

    Log("dwRetAddr CWeapon__ProcessLineOfSight_hook 0x%llx", dwRetAddr);

    if(dwRetAddr >= 0x6FA408 && dwRetAddr <= 0x6FAE44)
        g_bForceWorldProcessLineOfSight = true;


    return CWeapon__ProcessLineOfSight(vecOrigin, vecEnd, vecPos, ppEntity, pWeaponSlot, ppEntity2, b1, b2, b3, b4, b5, b6, b7);
}

uint32_t(*CWorld__ProcessLineOfSight)(CVector*, CVector*, CColPoint *colPoint, CEntityGTA**, bool, bool, bool, bool, bool, bool, bool, bool);
uint32_t CWorld__ProcessLineOfSight_hook(CVector* vecOrigin, CVector* vecEnd, CColPoint *colPoint, CEntityGTA** ppEntity,
                                         bool b1, bool b2, bool b3, bool b4, bool b5, bool b6, bool b7, bool b8)
{
    uintptr_t dwRetAddr = 0;
    GET_LR(dwRetAddr);

    if(dwRetAddr == 0x6FB42C || g_bForceWorldProcessLineOfSight)
    {
        g_bForceWorldProcessLineOfSight = false;
        //LOGI("CWorld_ProcessLineOfSight iLagCompensationMode: %d", g_iLagCompensationMode);
        static CVector vecPosPlusOffset;

        if (g_iLagCompensationMode != 2)
        {
            if (g_pCurrentFiredPed != pGame->FindPlayerPed())
            {
                if (g_pCurrentBulletData && g_pCurrentBulletData->pEntity)
                {
                    if (*(uintptr_t*)(g_pCurrentBulletData->pEntity) != g_libGTASA+0x81E628) // CPlaceable
                    {
                        if (g_iLagCompensationMode)
                        {
                            vecPosPlusOffset.x = g_pCurrentBulletData->pEntity->GetPosition().x + g_pCurrentBulletData->vecOffset.x;
                            vecPosPlusOffset.y = g_pCurrentBulletData->pEntity->GetPosition().y + g_pCurrentBulletData->vecOffset.y;
                            vecPosPlusOffset.z = g_pCurrentBulletData->pEntity->GetPosition().z + g_pCurrentBulletData->vecOffset.z;
                        }
                        else
                        {
                            //Log("vecPosPlusOffset %f %f %f", vecPosPlusOffset.x, vecPosPlusOffset.y, vecPosPlusOffset.z);
                            //Log("pEntity->GetMatrix().m_up %f %f %f", g_pCurrentBulletData->pEntity->GetMatrix().m_up.x, g_pCurrentBulletData->pEntity->GetMatrix().m_up.y, g_pCurrentBulletData->pEntity->GetMatrix().m_up.z);
                            //Log("g_pCurrentBulletData->vecOffset %f %f %f", g_pCurrentBulletData->vecOffset.x, g_pCurrentBulletData->vecOffset.y, g_pCurrentBulletData->vecOffset.z);
                            ProjectMatrix((CVector*)&vecPosPlusOffset, &g_pCurrentBulletData->pEntity->GetMatrix(), &g_pCurrentBulletData->vecOffset);
                            //vecPosPlusOffset.x = pEntity->GetMatrix().m_up.x * g_pCurrentBulletData->vecOffset.z + pEntity->GetMatrix().m_forward.x * g_pCurrentBulletData->vecOffset.y + pEntity->GetMatrix().m_right.x * g_pCurrentBulletData->vecOffset.x + pEntity->GetMatrix().m_pos.x;
                            //vecPosPlusOffset.y = pEntity->GetMatrix().m_up.y * g_pCurrentBulletData->vecOffset.z + pEntity->GetMatrix().m_forward.y * g_pCurrentBulletData->vecOffset.y + pEntity->GetMatrix().m_right.y * g_pCurrentBulletData->vecOffset.x + pEntity->GetMatrix().m_pos.y;
                            //vecPosPlusOffset.z = pEntity->GetMatrix().m_up.z * g_pCurrentBulletData->vecOffset.z + pEntity->GetMatrix().m_forward.z * g_pCurrentBulletData->vecOffset.y + pEntity->GetMatrix().m_right.z * g_pCurrentBulletData->vecOffset.x + pEntity->GetMatrix().m_pos.z;
                        }

                        vecEnd->x = vecPosPlusOffset.x - vecOrigin->x + vecPosPlusOffset.x;
                        vecEnd->y = vecPosPlusOffset.y - vecOrigin->y + vecPosPlusOffset.y;
                        vecEnd->z = vecPosPlusOffset.z - vecOrigin->z + vecPosPlusOffset.z;
                    }
                }
            }
        }

        uint32_t result = CWorld__ProcessLineOfSight(vecOrigin, vecEnd, colPoint, ppEntity, b1, b2, b3, b4, b5, b6, b7, b8);

        if (g_iLagCompensationMode == 2)
        {
            if (g_pCurrentFiredPed == pGame->FindPlayerPed()) {
                SendBulletSync(vecOrigin, vecEnd, colPoint, ppEntity);
            }
            return result;
        }

        if (g_pCurrentFiredPed)
        {
            if (g_pCurrentFiredPed != pGame->FindPlayerPed())
            {
                if (g_pCurrentBulletData)
                {
                    if (g_pCurrentBulletData->pEntity == nullptr)
                    {
                        CPedGTA* pLocalPed = GamePool_FindPlayerPed();
                        if (*ppEntity == GamePool_FindPlayerPed() ||
                            pLocalPed->IsInVehicle() && *ppEntity == pLocalPed->pVehicle)
                        {
                            result = 0;
                            *ppEntity = nullptr;
                            colPoint->m_vecPoint.x = 0.0f;
                            colPoint->m_vecPoint.y = 0.0f;
                            colPoint->m_vecPoint.z = 0.0f;
                            return result;
                        }
                    }
                }
            }
            else {
                SendBulletSync(vecOrigin, vecEnd, colPoint, ppEntity);
            }
        }

        return result;
    }

    return CWorld__ProcessLineOfSight(vecOrigin, vecEnd, colPoint, ppEntity, b1, b2, b3, b4, b5, b6, b7, b8);
}

// 0.3.7
uint32_t(*CWeapon__FireSniper)(CWeapon* thiz, CPedGTA* pFiringEntity, CEntityGTA* victim, CVector* target);
uint32_t CWeapon__FireSniper_hook(CWeapon* thiz, CPedGTA* pFiringEntity, CEntityGTA* victim, CVector* target)
{
    if (pFiringEntity == GamePool_FindPlayerPed())
    {
        if (pGame)
        {
            CPlayerPed* pPlayerPed = pGame->FindPlayerPed();
            if (pPlayerPed) {
                pPlayerPed->FireInstant();
            }
        }
    }

    return true;
}
// 0.3.7
bool(*CBulletInfo_AddBullet)(CEntityGTA* creator, int weaponType, CVector pos, CVector velocity);
bool CBulletInfo_AddBullet_hook(CEntityGTA* creator, int weaponType, CVector pos, CVector velocity)
{
    velocity.x *= 50.0f;
    velocity.y *= 50.0f;
    velocity.z *= 50.0f;

    CBulletInfo_AddBullet(creator, weaponType, pos, velocity);

    // CBulletInfo::Update
    CHook::CallFunction<void>("_ZN11CBulletInfo6UpdateEv");
    return true;
}

#pragma pack(push, 1)
struct CPedDamageResponseCalculator
{
    CPedGTA* m_pDamager;
    float m_fDamageFactor;
    int m_pedPieceType;
    int m_weaponType;
};
#pragma pack(pop)
// 0.3.7
bool ComputeDamageResponse(CPedDamageResponseCalculator* calculator, CPedGTA* pPed)
{
    CPedGTA* pGamePed = GamePool_FindPlayerPed();
    bool isLocalPed = false;

    if (!pNetGame) return false;

    CPedGTA* pDamager = calculator->m_pDamager;
    //if (pDamager != pGamePed && IsValidGamePed(pGamePed)) /* CCivilianPed */
    //	return true;

    if (pPed == pGamePed) {
        isLocalPed = true;
    }
    else if (pDamager != pGamePed) {
        return false;
    }

    CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
    CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
    PLAYERID PlayerID;

    if (isLocalPed)
    {
        PlayerID = FindPlayerIDFromGtaPtr(pDamager);
        pLocalPlayer->SendTakeDamageEvent(PlayerID,
                                          calculator->m_fDamageFactor,
                                          calculator->m_weaponType,
                                          calculator->m_pedPieceType);
    }
    else
    {
        PlayerID = FindPlayerIDFromGtaPtr(pPed);
        if (PlayerID != INVALID_PLAYER_ID)
        {
            pLocalPlayer->SendGiveDamageEvent(PlayerID,
                                              calculator->m_fDamageFactor,
                                              calculator->m_weaponType,
                                              calculator->m_pedPieceType);
            if (pPlayerPool->GetAt(PlayerID)->IsNPC())
                return true;
        }
        else
        {
            PLAYERID ActorID = FindActorIDFromGtaPtr(pPed);
            if (ActorID != INVALID_PLAYER_ID) {
                pLocalPlayer->SendGiveDamageEvent(ActorID,
                                                  calculator->m_fDamageFactor,
                                                  calculator->m_weaponType,
                                                  calculator->m_pedPieceType);
                return true;
            }
        }
    }


    // :check_friendly_fire
    if (!pNetGame->m_pNetSet->bFriendlyFire)
        return false;
    uint8_t byteTeam = pPlayerPool->GetLocalPlayer()->m_byteTeam;
    if (byteTeam == NO_TEAM ||
        PlayerID == INVALID_PLAYER_ID ||
        pPlayerPool->GetAt(PlayerID)->m_byteTeam != byteTeam) {
        return false;
    }

    return true;
}

#include "CFirstPersonCamera.hpp"
//#include "CHandlingDefault.h"

void (*CCam__Process)(uintptr_t thiz);

void CCam__Process_hook(uintptr_t thiz)
{
    if (!CFirstPersonCamera::IsEnabled()) {
        CCam__Process(thiz);
        return;
    }

    CVector vecSavedSpeed;
    CVehicle* pVeh = nullptr;

    float v6 = *(float*)(g_libGTASA + 0x879434);

    if (pNetGame && (*(uint16_t*)(thiz + 14) == 16 || *(uint16_t*)(thiz + 14) == 18)) {
        if (auto playerPool = pNetGame->GetPlayerPool()) {
            if (auto localPlayer = playerPool->GetLocalPlayer()) {
                CPlayerPed* pPed = localPlayer->GetPlayerPed();
                CVehicleGTA* contactVeh = (CVehicleGTA*)pPed->GetEntityUnderPlayer();
                VEHICLEID vehicleId = pNetGame->GetVehiclePool()->FindIDFromGtaPtr(contactVeh);
                CVehicle* pVeh = pNetGame->GetVehiclePool()->GetAt(vehicleId);

                if (pVeh && pVeh->m_pVehicle) {
                    CVector vecSavedSpeed = pVeh->m_pVehicle->m_vecMoveSpeed;

                    pVeh->m_pVehicle->m_vecMoveSpeed.x *= 6.0f;
                    pVeh->m_pVehicle->m_vecMoveSpeed.y *= 6.0f;
                    pVeh->m_pVehicle->m_vecMoveSpeed.z *= 6.0f;

                    CCam__Process(thiz);

                    pVeh->m_pVehicle->m_vecMoveSpeed = vecSavedSpeed;

                    *(float*)(g_libGTASA + 0x879434) = 200.0f;
                }
            }
        }
    }

    CCam__Process(thiz);

    if (pVeh && pVeh->m_pVehicle) {
        pVeh->m_pVehicle->m_vecMoveSpeed = vecSavedSpeed;
        *(float*)(g_libGTASA + 0x879434) = v6;
    }

    if (*(uint16_t*)(thiz + 14) == 4 || *(uint16_t*)(thiz + 14) == 53) {
        if (auto playerPool = pNetGame->GetPlayerPool()) {
            if (auto localPlayer = playerPool->GetLocalPlayer()) {
                CPlayerPed* pPed = localPlayer->GetPlayerPed();
                if (pPed) {

                    *(uint32_t*)(g_libGTASA + 0x9F86F8 + 128) = 0xFFFFFFFFFFFFFFFFLL;
                    *(uint8_t*)(g_libGTASA + 0x9F86F8 + 48) = 0;

                    CFirstPersonCamera::ProcessCameraOnFoot(thiz, pPed);
                }
            }
        }
    }

    if (*(uint16_t*)(thiz + 14) == 16 || *(uint16_t*)(thiz + 14) == 18) {
        if (auto playerPool = pNetGame->GetPlayerPool()) {
            if (auto localPlayer = playerPool->GetLocalPlayer()) {
                CPlayerPed* pPed = localPlayer->GetPlayerPed();
                if (pPed) {
#if VER_x32
                    *(uint32_t*)(g_libGTASA + 0x00951FA8 + 120) = 0xFFFFFFFF;
                    *(uint32_t*)(g_libGTASA + 0x00951FA8 + 124) = 0xFFFFFFFF;
                    *(uint8_t*)(g_libGTASA + 0x00951FA8 + 40) = 0;
#else
                    *(uint32_t*)(g_libGTASA + 0x9F86F8 + 128) = 0xFFFFFFFFFFFFFFFFLL;
                    *(uint8_t*)(g_libGTASA + 0x9F86F8 + 48) = 0;
#endif
                    CFirstPersonCamera::ProcessCameraInVeh(thiz, pPed, pVeh);
                }
            }
        }
    }
}

// 0.3.7
void (*CPedDamageResponseCalculator__ComputeDamageResponse)(CPedDamageResponseCalculator* thiz, CPedGTA* pPed, uintptr_t* a3, uint32_t a4);
void CPedDamageResponseCalculator__ComputeDamageResponse_hook(CPedDamageResponseCalculator* thiz, CPedGTA* pPed, uintptr_t *a3, uint32_t a4)
{
    if (thiz == nullptr || pPed == nullptr || a3 == nullptr) return;

    if (ComputeDamageResponse(thiz, pPed))
        return;

    CPedDamageResponseCalculator__ComputeDamageResponse(thiz, pPed, a3, a4);
}

void (*CRenderer_RenderEverythingBarRoads)();
void CRenderer_RenderEverythingBarRoads_hook() {

    CRenderer_RenderEverythingBarRoads();

    //if (pNetGame) {
    //	CObjectPool* pObjectPool = pNetGame->GetObjectPool();
    //	if (pObjectPool) {
    //		for (OBJECTID i = 0; i < MAX_OBJECTS; i++) {
    //			CObject* pObject = pObjectPool->GetAt(i);
    //			if (pObject && pObject->m_bForceRender) {
    ///                // CEntity::PreRender
    //               ((void (*)(CEntityGTA*))(*(void**)(pObject->m_pEntity + (VER_x32 ? 0x48:0x48*2))))(pObject->m_pEntity);

    //               // CRenderer::RenderOneNonRoad
    //               // СВЕРЕНО 12.09.2026 по таблице символов libGame.so (llvm-nm -D -S):
    //               //   arm64 _ZN9CRenderer16RenderOneNonRoadEP7CEntity = 0x4B5430, размер 344.
    //               // Прежние числа в этой строке неверны: 0x4F56E0 лежит ВНУТРИ
    //               //   CEventHandler::ComputeDraggedOutCarResponse, а 0x41030C — внутри
    //               //   CRunningScript::ReadTextLabelFromScript. Ни то, ни другое не рендер.
    //               ((void (*)(CEntityGTA*))(g_libGTASA + 0x4B5430))(pObject->m_pEntity);
    //			}
    //		}
    //	}
}

#include "CFPSFix.h"
#include "Pickups.h"
#include "TimeCycle.h"
#include "game/Pipelines/CustomCar/CustomCarEnvMapPipeline.h"
#include "game/Pipelines/CustomBuilding/CustomBuildingDNPipeline.h"
#include "COcclusion.h"
#include "RealTimeShadowManager.h"

#include "game/Widgets/WidgetGta.h"

CFPSFix g_fps;

void (*ANDRunThread)(void* a1);
void ANDRunThread_hook(void* a1)
{
    g_fps.PushThread(gettid());

    ANDRunThread(a1);
}

static constexpr float ar43 = 4.0f/3.0f;
float *ms_fAspectRatio;
void (*DrawCrosshair)(uintptr_t* thiz);
void DrawCrosshair_hook(uintptr_t* thiz)
{
    float save1 = CCamera::m_f3rdPersonCHairMultX;
    CCamera::m_f3rdPersonCHairMultX = 0.530f - (*ms_fAspectRatio - ar43) * 0.01125f;

    float save2 = CCamera::m_f3rdPersonCHairMultY;
    CCamera::m_f3rdPersonCHairMultY = 0.400f + (*ms_fAspectRatio - ar43) * 0.03600f;

    DrawCrosshair(thiz);

    CCamera::m_f3rdPersonCHairMultX = save1;
    CCamera::m_f3rdPersonCHairMultY = save2;
}

int g_iCounterVehicleCamera = 0;
int (*CPad__CycleCameraModeDownJustDown)(void*);
int CPad__CycleCameraModeDownJustDown_hook(void* thiz)
{
    CPedGTA* pPed = GamePool_FindPlayerPed();
    if (!pPed)
        return 0;

    static uint32_t lastTick = GetTickCount();
    bool bPressed = false;

    if (bIsTouchCameraButt && GetTickCount() - lastTick >= 250)
    {
        bIsTouchCameraButt = false;
        bPressed = true;
        lastTick = GetTickCount();
    }

    if (pPed->bInVehicle)
    {
        if (bPressed)
        {
            g_iCounterVehicleCamera++;
        }

        if (g_iCounterVehicleCamera == 6)
        {
            CFirstPersonCamera::SetEnabled(true);
            return 0;
        }
        else if (g_iCounterVehicleCamera >= 7)
        {
            g_iCounterVehicleCamera = 0;
            CFirstPersonCamera::SetEnabled(false);
            return 1;
        }
        else
        {
            CFirstPersonCamera::SetEnabled(false);
        }

        return bPressed;
    }

    return 0;
}

int (*RwFrameAddChild)(int a1, int a2);
int RwFrameAddChild_hook(int a1, int a2)
{
    if(a1 == 0 || a2 == 0) return 0;
    return RwFrameAddChild(a1, a2);
}

int iLastTouchedWidgetId = -1;

int iLastReleasedWidgetId = -1;

int (*CTouchInterface__IsReleased)(int iWidgetId, int iUnk, int iEnableWidget);
int CTouchInterface__IsReleased_hook(int iWidgetId, int iUnk, int iEnableWidget)
{
    uintptr_t dwRetAddr = 0;
    __asm__ volatile ("mov %0, lr" : "=r" (dwRetAddr));
    dwRetAddr -= g_libGTASA;

    int iReleased = CTouchInterface__IsReleased(iWidgetId, iUnk, iEnableWidget);
    if(iReleased && iEnableWidget)
    {
        iLastReleasedWidgetId = iWidgetId;
    }

    return iReleased;
}



int (*CCustomRoadsignMgr_RenderRoadsignAtomic)(int a1, int a2);
int CCustomRoadsignMgr_RenderRoadsignAtomic_hook(int a1, int a2)
{
    if ( a1 )
        return CCustomRoadsignMgr_RenderRoadsignAtomic(a1, a2);
}


RpClump* (*RpClumpForAllAtomics_orig)(RpClump* clump, RpAtomicCallBack callback, void* data);
RpClump* RpClumpForAllAtomics_hook(RpClump* clump, RpAtomicCallBack callback, void* data) {
    // --- CRASH FIX ---
    if (!clump || (uintptr_t) clump < 0x1000) {
        return nullptr;
    }

    return 0;
}

int (*CPed_UpdatePosition)(CPedGTA* a1);
int CPed_UpdatePosition_hook(CPedGTA* a1)
{
    int result; // r0

    if ( GamePool_FindPlayerPed() == a1 )
        result = CPed_UpdatePosition(a1);
    return result;
}

void (*CCamera__Process)(uintptr_t thiz);
void CCamera__Process_hook(uintptr_t thiz)
{
    //if(pGame->GetCamera())
    //pGame->GetCamera()->Update();

    CCamera__Process(thiz);
}

extern CJavaWrapper* pJavaWrapper;
void (*MainMenuScreen__OnExit)();
void MainMenuScreen__OnExit_hook()
{
    pGame->bIsGameExiting = true;

    pNetGame->GetRakClient()->Disconnect(0);

    pJavaWrapper->exitGame();
}

void (*rqVertexBufferSelect)(unsigned int **result);
void rqVertexBufferSelect_hook(unsigned int **result)
{
    uint32_t buffer = *(uint32_t *)*result;
    *result += 4;
    if ( buffer )
    {
        glBindBuffer(34962, *(uint32_t *)(buffer + 8));
        *(uint32_t*)(g_libGTASA + 0x6B8AF0) = 0;
    }
    else
    {
        glBindBuffer(34962, 0);
    }
}

uintptr_t* (*rpMaterialListDeinitialize)(RpMaterialList* matList);
uintptr_t* rpMaterialListDeinitialize_hook(RpMaterialList* matList)
{
    if(!matList || !matList->materials)
        return nullptr;

    return rpMaterialListDeinitialize(matList);
}

void (*rqVertexBufferDelete)(unsigned int **result);
void rqVertexBufferDelete_hook(unsigned int **result)
{
    uint32_t* buffer = *(uint32_t **)*result;
    *result += 4;
    glDeleteBuffers(1, reinterpret_cast<const GLuint *>(buffer + 2));
    buffer[2] = 0;
    if ( buffer )
        (*(void (**)(uint32_t *))(*buffer + 4))(buffer);
}

void rotate_ped_if_local(unsigned int *a1, unsigned int *a2)
{
    if ( GamePool_FindPlayerPed() == (CPedGTA*)a2 )
        *(uint32_t *)(a2 + 0x560) = *a1;
}

// ЗАМЕР b237 (19.09.2026) — ОДНА И ТА ЖЕ ГЕОМЕТРИЯ В ДВУХ КАДРАХ.
//
// b236 закрыл конвейер: у клона (его рисует снимок в иконку) и у живого педа
// игрока колбэк отрисовки атомика ОДИН И ТОТ ЖЕ, а геометрия вообще общая — Rw
// при клонировании атомика отдаёт геометрию по ссылке. Значит различие между
// иконкой и миром надо искать не в объекте, а в ГЛОБАЛЬНОМ СОСТОЯНИИ эмулятора
// на момент отрисовки.
//
// Здесь мы ловим отрисовку именно нашего педа (по геометрии, которую запоминает
// snapshothelper) и в обоих случаях — в мире и в снимке — печатаем это состояние
// (см. PedLogDrawState в snapshothelper.cpp). Ничего не меняем.
extern RpGeometry* g_pPedProbeGeom;
extern void PedLogDrawState(const char* szTag, void* pAtomic, void* pResEntry, unsigned char nType, unsigned nFlags);
extern void PedLogDrawStateExit(const char* szTag);   // b240 — то же состояние, но ПОСЛЕ отрисовки
extern void PedLogCaller(const char* szTag, void* pReturn);
extern void PedLogSkinSummary(const char* szTag, float* pMatrices, int nCount);   // b239
extern bool g_bInPedSnapshot;   // определение — snapshothelper.cpp
extern bool g_bPedDrawProbe;    // b247 — «сейчас рисуется атомик нашего педа»
extern void PedLogDeepDrawState(const char* szTag, bool bSnapshot);    // b247/b248
extern void PedLogArrayState(const char* szTag, bool bSnapshot, void* pState, unsigned uMode); // b275
extern void PedDepthGuardEnter();   // b282 — автостраж теста глубины в снимке (сам себя ограничивает снимком)
extern void PedDepthGuardLeave();   // b282 — возврат после закрытия камеры снимка
extern void PedDepthGuardAfterDraw();  // b282b — замер «пережил ли тест отдачу геометрии»
extern void PedLogDeepDrawSummary(const char* szTag, bool bSnapshot);  // b247/b248

// ЗАМЕР b247/b248/b249 — САМАЯ ГЛУБОКАЯ ТОЧКА: момент, когда эмулятор отдаёт
// вершинные массивы в GL. Печатает только snapshothelper.cpp и только пока
// поднят g_bPedDrawProbe, поэтому на обычный кадр влияния нет.
//
// b247 замерено: скинированный пед НЕ проходит через emu_ArraysDrawCurrent
// (0 вызовов и в снимке, и в мире). Дизасм объясняет почему и заодно указывает
// правильную точку: все три «пути» — тонкие заглушки в одну-две инструкции,
// и КАЖДАЯ уходит хвостовым переходом в одну и ту же реализацию:
//   emu_ArraysDrawCurrent(mode)  @0x73b708 (20 байт) -> ArrayState::Draw
//   emu_ArraysDrawStored(this,m) @0x73b4d8 (4 байта!) -> ArrayState::Draw
//   ...StoredSeparate(...)       @0x73b5d8 (12 байт) -> ArrayState::DrawWithIndex
// Поэтому вешаем хук на РЕАЛИЗАЦИИ, а не на заглушки: одна точка ловит и
// Current, и Stored сразу, и она длиннее любой заглушки.
//
// b248 ПАДАЛО (SIGSEGV в GameThread) по моей ошибке: у emu_ArraysDrawStored
// первый аргумент — указатель (мангал `y` = 64 бита), а я объявил его
// unsigned char и обрезал адрес. Урок: тип параметра в хуке обязан совпадать
// с манглом буква в букву — иначе callee получает мусорный указатель.
// b250 — ХУКИ НА РЕАЛИЗАЦИИ СНЯТЫ. b249 (два хука на ArrayState::Draw и
// ArrayState::DrawWithIndex) валил игру на СТАРТЕ: 2 запуска — 2 падения,
// DEEPDRAW = 0 строк. Первое падение — SIGSEGV, fault addr 0x0, поток
// RenderQueue, кадры RQ_Command_rqBuildShader <- RenderQueue::ProcessAll <-
// RenderQueue::RunThread <- GraphicsThread; второе — fault 0xf32a9dd0 в
// GameThread. Падало за 0,15 с после загрузки файлов, ДО отрисовки мира.
// Объяснение, сходящееся со всеми признаками: `_ZN10ArrayState4DrawEj` —
// НЕ экспортируемый символ (в libGame.so экспортированы только C-заглушки
// emu_ArraysDraw*), shadowhook_hook_sym_name его не находит, возвращает ошибку,
// а мы её не проверяем: `orig` остаётся nullptr, и первый же вызов хука
// (в b249 он идёт сразу — до печати DEEPDRAW, поэтому её и нет) прыгает на
// адрес 0.
// ВЫВОД: hook по имени применим только к экспортируемым символам; для C++
// реализаций нужен путь через адрес (CHook::InlineHook(Ptr,...)) со снятой
// базой g_libGTASA. Если глубокая точка понадобится снова — идти только так.

// ЗАМЕР b238 — КТО ЗОВЁТ БАЗОВУЮ ОТРИСОВКУ ПЕДА.
//
// В мире атомик педа рисуется дважды за кадр (b237): один раз через
// AtomicDefaultRenderCallBack (0x7468fc, флаги 0x1000012), второй — через
// CVisibilityPlugins::RenderPedCB (0x605440, флаги 0x1000036). Дизасм RenderPedCB
// показал, что сам он не рисует: он проверяет условия и зовёт
// AtomicDefaultRenderCallBack (четыре точки вызова). Значит вопрос «чем проходы
// отличаются» сводится к вопросу «кто их заказывает». Печатаем адрес возврата
// зовущего (тег [PEDCALL]) и опознаём его через dladdr — это и будет ответ.
//
// Свой хук на этот колбэк НЕ ставим: он в этом файле уже есть (строка ниже,
// AtomicDefaultRenderCallBack_hook — предохранитель от пустой геометрии), и он же
// зарегистрирован. Замер встроен прямо в него.

// 006778B0
int (*rxOpenGLDefaultAllInOneRenderCB)(RwResEntry* resEntry, uintptr_t object, uint8_t type, uint32_t flags);
int rxOpenGLDefaultAllInOneRenderCB_hook(RwResEntry* resEntry, uintptr_t object, uint8_t type, uint32_t flags)
{
    // Тот же предохранитель, что и в CCustomBuildingDNPipeline__CustomPipeRenderCB_hook
    // ниже: в оригинале _rxOpenGLDefaultAllInOneRenderCB его нет, но при пустом
    // res entry движок разыменовывает мусор, а вызывающий
    // (AtomicDefaultRenderCallBack) всё равно получает успех от RxPipelineExecute.
    if(!resEntry || !flags)
        return 0;

    // JP-движок: у кастомных моделей бывают материалы с текстурой без растра
    // (RwTextureCreate от неудавшегося RwRasterCreate). Движок в
    // _rxOpenGLDefaultAllInOneRenderCB разыменовывает texture->raster без проверки
    // → SIGSEGV fault 0x40 (воспроизведено 10.09: модели 2829/19859 при фейде-ине).
    // Раскладка res entry взята из дизасма libGame (743ca4..743cec):
    // numMeshes (u16) на +50, материалы через каждые 88 байт начиная с +124.
    uint16_t numMeshes = *(uint16_t*)((uint8_t*)resEntry + 50);
    // b512 (08.11.2026, H12): та же граница, что у прибора на :1260 (nMat < 1024).
    // Без неё повреждённый res entry даёт до 65535 обходов и записей по мусорным
    // адресам — предохранитель от краша сам мог устроить краш.
    if (numMeshes >= 1024)
        numMeshes = 0;
    for (uint16_t i = 0; i < numMeshes; i++)
    {
        RpMaterial* mat = *(RpMaterial**)((uint8_t*)resEntry + 124 + i * 88);
        if (mat && mat->texture && !mat->texture->raster)
        {
            Log("AllInOneRender: model %d material %d texture has NULL raster, dropping",
                g_iLastRenderedObject, (int)i);
            mat->texture = nullptr;
        }
    }

    // ЗАМЕР b237: наш пед — и в мире, и в снимке (см. snapshothelper.cpp).
    const bool bPedProbe = (g_pPedProbeGeom != nullptr) &&
        (object != 0) && (RpAtomicGetGeometry(reinterpret_cast<RpAtomic*>(object)) == g_pPedProbeGeom);
    // ЗАМЕР b240: точка входа читает состояние ПРЕДЫДУЩЕЙ отрисовки — эмулятор
    // раскладывает атрибуты этой только внутри базовой отрисовки. Оставляем её
    // для пары вход/выход, но судить по ней нельзя (разбор — PedLogDrawStateExit).
    if (bPedProbe)
        PedLogDrawState(g_bInPedSnapshot ? "СНИМОК" : "МИР",
                        reinterpret_cast<void*>(object), resEntry, type, flags);

    // b247: пока рисуется наш пед — взводим флаг, по которому глубокие хуки
    // (emu_ArraysDraw*_hook) печатают состояние в момент отдачи батчей.
    const bool bProbeWasOn = g_bPedDrawProbe;
    if (bPedProbe) g_bPedDrawProbe = true;

    // b383: ПРИБОР РИСОВАЛЬЩИКА [DRW] — здесь, в единственном хуке на этот
    // адрес: что РЕАЛЬНО уходит в GL (rgba/текстура/флаги) в момент отрисовки.
    // Ставится ДО базовой отрисовки — материал читается внутри неё.
    // b384: здесь же правка на отрисовке (ключи drwtex/drwrgb/drwalpha) — окно
    // вокруг одного вызова, поэтому сохраняем и возвращаем байты цвета.
    void* pDrwMat[32];
    unsigned char pDrwSave[32 * 24];   // b385/b386: 8 текстура + 4 цвет + 12 коэффициентов
    int nDrwSaved = 0;
    DrwProbeDraw(resEntry, object, flags, pDrwMat, pDrwSave, 32, &nDrwSaved);

    // b408: проба «белый атрибут» из b406/b407 ОТСЮДА УБРАНА — она не могла
    // работать: ArrayState::Draw -> SetupVertexState -> RQVertexBuffer::Set
    // заново привязывает массивы уже ВНУТРИ базовой отрисовки (IDA 0x73b4dc,
    // 0x73bcac), поверх нашего disable(3). Настоящая правка живёт в
    // emu_ArraysVertex_hook (см. ниже) — на буфере, прочитанном из файла.
    const int nRet = rxOpenGLDefaultAllInOneRenderCB(resEntry, object, type, flags);

    if (nDrwSaved)
        DrwProbeUndo(nDrwSaved, pDrwMat, pDrwSave);
    // b385: вернуть глобальный свет, если прибор его снимал (drwlitoff).
    if (s_nDrwLitPrev >= 0)
    {
        *(int*)(g_libGTASA + 0xD1071C) = s_nDrwLitPrev;
        s_nDrwLitPrev = -1;
    }

    if (bPedProbe)
    {
        g_bPedDrawProbe = bProbeWasOn;
        PedLogDeepDrawSummary(g_bInPedSnapshot ? "СНИМОК" : "МИР", g_bInPedSnapshot);
    }

    // ЗАМЕР b240: вот ЭТО состояние — то, с которым кадр ушёл на GPU.
    if (bPedProbe)
        PedLogDrawStateExit(g_bInPedSnapshot ? "СНИМОК-ПОСЛЕ" : "МИР-ПОСЛЕ");

    return nRet;
}

// 00677CB4
int (*CCustomBuildingDNPipeline__CustomPipeRenderCB)(RwResEntry* resEntry, uintptr_t object, uint8_t type, uint32_t flags);
int CCustomBuildingDNPipeline__CustomPipeRenderCB_hook(RwResEntry* resEntry, uintptr_t object, uint8_t type, uint32_t flags)
{
    if(!resEntry || !flags)
        return 0;

    return CCustomBuildingDNPipeline__CustomPipeRenderCB(resEntry, object, type, flags);
}




float float_4DD9E8;
float ms_fTimeStep;
float fMagic = 50.0f / 30.0f;
void (*CTaskSimpleUseGun__SetMoveAnim)(uintptr_t *thiz, uintptr_t *a2);
void CTaskSimpleUseGun__SetMoveAnim_hook(uintptr_t *thiz, uintptr_t *a2)
{
    ms_fTimeStep = *(float*)(g_libGTASA + 0x96B500);
    float_4DD9E8 = *(float*)(g_libGTASA + 0x4DD9E8);
    float_4DD9E8 = (fMagic) * (0.1f / ms_fTimeStep);
    CTaskSimpleUseGun__SetMoveAnim(thiz, a2);
}

int (*CAnimManager_UncompressAnimation)(int result);
int CAnimManager_UncompressAnimation_hook(int result)
{
    if ( result )
        return CAnimManager_UncompressAnimation(result);
    return 0;
}

void readVehiclesAudioSettings();

void (*CVehicleModelInfo__SetupCommonData)();



extern VehicleAudioPropertiesStruct VehicleAudioProperties[20000];

int (*CRadar__DrawRadarSprite)(unsigned int iconID, float x, float y, unsigned int alpha);
int CRadar__DrawRadarSprite_hook(unsigned int iconID, float x, float y, unsigned int alpha)
{
    if(iconID == 4)
    {
        return 0;
    }
    return CRadar__DrawRadarSprite(iconID, x, y, alpha);
}

bool m_bUseSquareRadar = true; // todo: move to settings.ini
void(*DrawRadarMask)();
void DrawRadarMask_hook()
{
    //the bss for this has been detached
    //CHook::UnFuck(g_libGTASA + (VER_x32? 0x444510 : 0x710A20));
    // if(m_bUseSquareRadar)
    //      *(float*)(g_libGTASA + (VER_x32? 0x444510 : 0x710A20)) = 0.0001f;
    //  else
    //      *(float*)(g_libGTASA + (VER_x32? 0x444510 : 0x710A20)) = 1.5708f;

    DrawRadarMask();
//#if !VER_x32
    //   *(float*)(g_libGTASA + 0x710A20) = 1.5708f;
//#endif
}

static char szLastBufferedName[40];
int (*cHandlingDataMgr__FindExactWord)(uintptr_t *thiz, char* line, char* nameTable, int entrySize, int entryCount);
int cHandlingDataMgr__FindExactWord_hook(uintptr_t *thiz, char* line, char* nameTable, int entrySize, int entryCount)
{
    strncpy(&szLastBufferedName[0], line, entrySize);
    Log("Handling Data: line %s, nameTable %s, entrySize %d, entryCount %d", line, nameTable, entrySize, entryCount);
    return cHandlingDataMgr__FindExactWord(thiz, line, nameTable, entrySize, entryCount);
}

float (*CRadar__LimitRadarPoint)(float* pos);
float CRadar__LimitRadarPoint_hook(float* pos)
{
    float r, angle;
    r = sqrtf(pos[0] * pos[0] + pos[1] * pos[1]);

    if (m_bUseSquareRadar)
    {
        if (r > 1.0)
        {
            if (pos[0] > -1.0f && pos[0] < 1.0f && pos[1] > -1.0f && pos[1] < 1.0f)
                r = 0.99f;
            else
            {
                angle = atan2f(pos[1], pos[0]) * 57.295779513f + 180.0f;
                if (angle <= 45.0f || angle > 315.0f)
                {
                    pos[0] = 1.0f;
                    pos[1] = sinf(angle / 57.295779513f) * 1.4142135623f;
                }
                else if (angle > 45 && angle <= 135)
                {
                    pos[0] = cosf(angle / 57.295779513f) * 1.4142135623f;
                    pos[1] = 1.0f;
                }
                else if (angle > 135 && angle <= 225)
                {
                    pos[0] = -1.0f;
                    pos[1] = sinf(angle / 57.295779513f) * 1.4142135623f;
                }
                else
                {
                    pos[0] = cosf(angle / 57.295779513f) * 1.4142135623f;
                    pos[1] = -1.0f;
                }

                pos[0] *= (-1.0f);
                pos[1] *= (-1.0f);
            }
        }
        return r;
    }

    return CRadar__LimitRadarPoint(pos);
}

void (*CVisibilityPlugins_RenderEntity_orig)(CEntityGTA* entity, float alpha);
void CVisibilityPlugins_RenderEntity_hook(CEntityGTA* entity, float alpha)
{
    if (!entity || !entity->m_pRwObject)
        return;

    CVisibilityPlugins_RenderEntity_orig(entity, alpha);
}

// b518 (09.11.2026): ОККЛЮЗИЯ ОТКЛЮЧЕНА. Реверс пути видимости:
// CRenderer::SetupMapEntityVisibility (0x4b68b8) -> CEntity::IsEntityOccluded
// (0x5dd07c) -> COcclusion::aActiveOccluders / CActiveOccluder::IsPointBehindOccluder.
// Живой замер [CULL]: объекты у лотка на экране (on=1), но движок помечает их
// occ=1 (res=2) при определённом угле камеры — и они пропадают. Для кастомной
// карты сервера активные окклюдеры (постройки старой карты) накрывают новые
// объекты. Возврат 0 = «не окклюдирован»: объекты больше не прячутся от угла.
// Плата — overdraw (окклюзия больше не экономит отрисовку за стенами), поэтому
// после b518 обязателен замер FPS.
bool (*CEntity_IsEntityOccluded_orig)(void* thiz);
bool CEntity_IsEntityOccluded_hook(void* thiz)
{
    (void)thiz;
    return false;
}

RpAtomic* (*AtomicDefaultRenderCallBack_orig)(RpAtomic* atomic);
RpAtomic* AtomicDefaultRenderCallBack_hook(RpAtomic* atomic)
{
    if (!atomic || (uintptr_t)atomic < 0x1000)
    {
        return atomic;
    }
    if (!atomic->geometry || (uintptr_t)atomic->geometry < 0x1000)
    {
        return atomic;
    }
    if (!atomic || !atomic->geometry)
    {
        return atomic;
    }

    // b513 (H7): счётчик вызовов перенесён из мёртвого второго хука
    // fxCut_AtomicDefaultRender (:6552 не встаёт на занятый адрес). Прибор
    // rqperf печатает его из objectpool.cpp — теперь снова живой.
    g_nPerfAtomCnt++;

    // b389: ЛЕЧЕНИЕ СТАТИЧНОЙ КАРТЫ/ИНТЕРЬЕРА (ключ fx.ini maplightfix, см.
    // комментарий у поля). Геометрия БЕЗ нормалей (N=0) с ВКЛЮЧЁННЫМ светом (L=1)
    // рисуется GL-освещением по нормали, оставшейся от ПРЕДЫДУЩЕГО атомика кадра:
    // под одним углом камеры стена чёрная, под другим — нормальная (ровно симптом
    // мэрии b337, но там мы ловили только CObject). Здесь ловим ВСЮ такую
    // геометрию, включая статичную карту и интерьеры: однократно снимаем флаг
    // света — включается детерминированный prelit-путь. PRELIT не трогаем, чтобы
    // сохранить запечённую тень (урок b335).
    // [MAPFX] — одна строка на каждую исправленную геометрию (первые 80 за
    // сессию): флаги, размер и ЦЕНТР сферы в мире. По центру сразу видно, тюрьма
    // это (z≈1500) или что-то другое.
    if (g_fxFlags.maplightfix)
    {
        RpGeometry* pGeomFix = atomic->geometry;
        const unsigned int nFlagsBefore = (unsigned int)pGeomFix->flags;
        if (!(nFlagsBefore & rpGEOMETRYNORMALS) && (nFlagsBefore & rpGEOMETRYLIGHT))
        {
            static const RpGeometry* s_apMapFxLogged[80];
            static int s_nMapFxLogged = 0;
            bool bSeen = false;
            for (int i = 0; i < s_nMapFxLogged; i++)
                if (s_apMapFxLogged[i] == pGeomFix) { bSeen = true; break; }
            if (!bSeen)
            {
                if (s_nMapFxLogged < 80) s_apMapFxLogged[s_nMapFxLogged++] = pGeomFix;
                const float* pC = &atomic->boundingSphere.center.x;
                Log("[MAPFX] геом=%p флаги=0x%X->0x%X P=%d вершин=%d мат=%d центр=%.0f %.0f %.0f",
                    (void*)pGeomFix, nFlagsBefore, nFlagsBefore & ~(unsigned)rpGEOMETRYLIGHT,
                    (nFlagsBefore & rpGEOMETRYPRELIT) ? 1 : 0,
                    (int)pGeomFix->numVertices, (int)pGeomFix->matList.numMaterials,
                    pC[0], pC[1], pC[2]);
            }
            pGeomFix->flags = nFlagsBefore & ~(unsigned)rpGEOMETRYLIGHT;
        }
    }

    // ЗАМЕР b238 (19.09.2026) — кто заказывает базовую отрисовку нашего педа.
    // См. комментарий у extern'ов выше: печатаем зовущего через dladdr.
    if (g_pPedProbeGeom != nullptr && RpAtomicGetGeometry(atomic) == g_pPedProbeGeom)
    {
        static unsigned s_nADRCCalls = 0;
        if (g_bInPedSnapshot || s_nADRCCalls < 8)
        {
            s_nADRCCalls++;
            PedLogCaller(g_bInPedSnapshot ? "СНИМОК-базовый" : "МИР-базовый", __builtin_return_address(0));
        }
    }

    return AtomicDefaultRenderCallBack_orig(atomic);
}

void (*CVehicle_DoHeadLightReflection)(
        CVehicleGTA* thiz,
        CMatrix* mat,
        uint32 flags,
        uint8 left,
        uint8 right
);

void (*CVehicle_DoHeadLightReflectionTwin)(
        CVehicleGTA* thiz,
        CMatrix* mat
);

void (*CVehicle_DoHeadLightReflectionSingle)(
        CVehicleGTA* thiz,
        CMatrix* mat,
        uint8 side
);


void (*CVehicle_DoReverseLightEffect)(
        CVehicleGTA* thiz,
        int mode,
        CMatrix* mat,
        uint8 r,
        uint8 g,
        uint32 intensity,
        uint8 a
);

void CVehicle_DoHeadLightReflection_hook(
        CVehicleGTA* thiz,
        CMatrix* mat,
        uint32 flags,
        uint8 left,
        uint8 right)
{
    if (!thiz || !mat)
        return;

    CVehicle_DoHeadLightReflection(thiz, mat, flags, left, right);
}

void CVehicle_DoHeadLightReflectionTwin_hook(
        CVehicleGTA* thiz,
        CMatrix* mat)
{
    if (!thiz || !mat)
        return;

    CVehicle_DoHeadLightReflectionTwin(thiz, mat);
}

void CVehicle_DoHeadLightReflectionSingle_hook(
        CVehicleGTA* thiz,
        CMatrix* mat,
        uint8 side)
{
    if (!thiz || !mat)
        return;

    CVehicle_DoHeadLightReflectionSingle(thiz, mat, side);
}

void CVehicle_DoReverseLightEffect_hook(
        CVehicleGTA* thiz,
        int mode,
        CMatrix* mat,
        uint8 r,
        uint8 g,
        uint32 intensity,
        uint8 a)
{
    r = 220;
    g = 220;
    intensity *= 2;

    CVehicle_DoReverseLightEffect(thiz, mode, mat, r, g, intensity, a);
}

void (*CAEWeatherAudioEntity__UpdateParameter)(uintptr_t thiz, uintptr_t a1, uint16_t a2);
void CAEWeatherAudioEntity__UpdateParameter_hook(uintptr_t thiz, uintptr_t a1, uint16_t a2)
{
    uint32_t* pArea = (uint32_t*)(g_libGTASA + 0xA00238);
    uint32_t old = *pArea;
    if (pGame->m_sound.bDisableInteriorAmbient) *pArea = 1;
    CAEWeatherAudioEntity__UpdateParameter(thiz, a1, a2);
    *pArea = old;
}

/* =============================================================================== */

void InstallHuaweiCrashFixHooks()
{
    CHook::InstallPLT(g_libGTASA + 0x677498, (uintptr_t)rqVertexBufferSelect_hook, (uintptr_t*)&rqVertexBufferSelect);
    CHook::InstallPLT(g_libGTASA + 0x679B14, (uintptr_t)rqVertexBufferDelete_hook, (uintptr_t*)&rqVertexBufferDelete);
    //CHook::InstallPLT(g_libGTASA + 0x677B6C, (uintptr_t)rqSetAlphaTest_hook, (uintptr_t*)&rqSetAlphaTest);
}



void InstallWeaponFireHooks()
{
    //CHook::InstallPLT(g_libGTASA + 0x6716D0, (uintptr_t)CWeapon_FireInstantHit_hook, (uintptr_t*)&CWeapon_FireInstantHit);
    //CHook::InstallPLT(g_libGTASA + 0x671F10, (uintptr_t)CWorld_ProcessLineOfSight_hook, (uintptr_t*)&CWorld_ProcessLineOfSight);
    //CHook::InstallPLT(g_libGTASA + 0x670A10, (uintptr_t)CWeapon_FireSniper_hook, (uintptr_t*)&CWeapon_FireSniper);
    //CHook::InstallPLT(g_libGTASA + 0x66EAC4, (uintptr_t)CBulletInfo_AddBullet_hook, (uintptr_t*)&CBulletInfo_AddBullet);
}

void ReadSettingFile();
void ApplyFPSPatch(uint8_t fps);
void (*NvUtilInit)();
void NvUtilInit_hook() {
    Log("NvUtilInit");
    g_pszStorage = "/storage/emulated/0/GTA/";

    LOGI("Storage located at %s", g_pszStorage);
    NvUtilInit();
    // b342: ЖЁСТКИЕ 60 к/с (просьба игрока: «стабильно 60, не больше не меньше,
    // как у sampunity»). Было 120 — на 60-герцовом экране лимитер 120 давал
    // неровный ход кадров (движок мог отдать лишний кадр между герцовками) и
    // лишний нагрев. 60 = ровно один кадр на герцовку.
    ApplyFPSPatch(60);
    ReadSettingFile();
    FxFlags_Load();   // b343: живые переключатели эффектов

}

struct stFile
{
    int isFileExist;
    FILE *f;
};

char lastFile[123];

stFile* NvFOpen(const char *r1)
{
    LOGI("NvFOpen %s", r1);
    strcpy(lastFile, r1);
    g_pszStorage = "/storage/emulated/0/GTA/";
    static char path[255]{};
    memset(path, 0, sizeof(path));

    if (strstr(r1, "emulated") != NULL)
    {
        // text contains "emulated"
        sprintf(path, "%s", r1);
    }
    else {

        sprintf(path, "%s%s", g_pszStorage, r1);
    }

    if(!strncmp(r1, "data/script/mainv1.scm", 22))
    {
        sprintf(path, "%sSAMP/main.scm", g_pszStorage);
        Log("Loading mainv1", path);
        Log("Loading %s", path);
    }
    // ----------------------------
    if(!strncmp(r1, "data/script/scriptv1.img", 24))
    {
        sprintf(path, "%sSAMP/script.img", g_pszStorage);
        Log("Loading script.img..");
        Log("Loading %s", path);
    }
    // ----------------------------
    if(!strncmp(r1, "data/peds.ide", 13))
    {
        sprintf(path, "%sSAMP/peds.ide", g_pszStorage);
        Log("Loading peds.ide..");
        Log("Loading %s", path);
    }
    // ----------------------------
    if(!strncmp(r1, "data/vehicles.ide", 17))
    {
        sprintf(path, "%sSAMP/vehicles.ide", g_pszStorage);
        Log("Loading vehicles.ide..");
        Log("Loading %s", path);
    }

    if (!strncmp(r1, "data/gta.dat", 12))
    {
        sprintf(path, "%sSAMP/gta.dat", g_pszStorage);
        Log("Loading gta.dat..");
        Log("Loading %s", path);
    }

    if (!strncmp(r1, "data/handling.cfg", 17))
    {
        sprintf(path, "%sSAMP/handling.cfg", g_pszStorage);
        Log("Loading handling.cfg..");
        Log("Loading %s", path);
    }

    if (!strncmp(r1, "data/weapon.dat", 15))
    {
        sprintf(path, "%sSAMP/weapon.dat", g_pszStorage);
        Log("Loading weapon.dat..");
        Log("Loading %s", path);
    }





#if VER_x32
    auto *st = (stFile*)malloc(8);
#else
    auto *st = (stFile*)malloc(0x10);
#endif
    st->isFileExist = false;

    FILE *f  = fopen(path, "rb");

    if(f)
    {
        st->isFileExist = true;
        st->f = f;
        return st;
    }
    else
    {
        Log("NVFOpen hook | Error: file not found (%s)", path);
        free(st);
        return nullptr;
    }
}

bool g_bPlaySAMP = false;

void MainMenu_OnStartSAMP()
{
    if(g_bPlaySAMP) return;
    //InitInMenu();
    pGame->StartGame();

    CHook::CallFunction<void>(g_libGTASA + 0x718FCC); //  Menu_NewGame();



    // CHook::CallFunction<void>(g_libGTASA + 0x5509AC);
    g_bPlaySAMP = true;
}

unsigned int (*MainMenuScreen__Update)(uintptr_t thiz, float a2);
unsigned int MainMenuScreen__Update_hook(uintptr_t thiz, float a2)
{
    unsigned int ret = MainMenuScreen__Update(thiz, a2);
    MainMenu_OnStartSAMP();
    return ret;
}

void (*StartGameScreen__OnNewGameCheck)();
void StartGameScreen__OnNewGameCheck_hook()
{
    // отключить кнопку начать игру
    if(g_bPlaySAMP)
        return;

    StartGameScreen__OnNewGameCheck();
}

void (*CTaskSimpleUseGun__RemoveStanceAnims)(uintptr* thiz, void* ped, float a3);
void CTaskSimpleUseGun__RemoveStanceAnims_hook(uintptr* thiz, void* ped, float a3)
{
    if(!thiz)
        return;

    uintptr* m_pAnim = (uintptr*)(thiz + 0x2c);
    if(m_pAnim) {
        if (!((uintptr *)(m_pAnim + 0x14)))
            return;
    }
    CTaskSimpleUseGun__RemoveStanceAnims(thiz, ped, a3);
}

int (*CCollision__ProcessVerticalLine)(float *a1, float *a2, int a3, int a4, int *a5, int a6, int a7, int a8);
int CCollision__ProcessVerticalLine_hook(float *a1, float *a2, int a3, int a4, int *a5, int a6, int a7, int a8)
{
    int result; // r0

    if (a3)
        result = CCollision__ProcessVerticalLine(a1, a2, a3, a4, a5, a6, a7, a8);
    else
        result = 0;
    return result;
}



int (*CTaskSimpleGetUp__ProcessPed)(uintptr_t* thiz, CPedGTA* ped);
int CTaskSimpleGetUp__ProcessPed_hook(uintptr_t* thiz, CPedGTA* ped)
{
    //return false;
    if(!ped)return 0;
    int res = 0;
    try {
        res = CTaskSimpleGetUp__ProcessPed(thiz, ped);
    }
    catch(...) {
        return 0;
    }

    return res;
}

int64 getmip()
{
    return 1;
}

uint64_t* RQCommand_rqSetAlphaTest(uint64_t *result)
{
    *result += 8;
    return result;
}

int64 GetInputType(void)
{
    return 0LL;
}

static bool IsHudClockText(const uint16_t* text)
{
    if (!text) {
        return false;
    }

    if (text[0] < '0' || text[0] > '9') return false;
    if (text[1] < '0' || text[1] > '9') return false;
    if (text[2] != ':') return false;
    if (text[3] < '0' || text[3] > '9') return false;
    if (text[4] < '0' || text[4] > '9') return false;
    if (text[5] != 0) return false;

    return true;
}

static bool ShouldHideHudClock(float posX, float posY, const uint16_t* text)
{
    if (!IsHudClockText(text)) {
        return false;
    }

    if (!RsGlobal) {
        return true;
    }

    const float screenW = static_cast<float>(RsGlobal->maximumWidth);
    const float screenH = static_cast<float>(RsGlobal->maximumHeight);
    if (screenW <= 0.0f || screenH <= 0.0f) {
        return true;
    }

    const bool inTopRight = (posX >= screenW * 0.6f) && (posY <= screenH * 0.25f);
    return inTopRight;
}

static void CFont_PrintString_hook(float posX, float posY, uint16_t* text)
{
    if (ShouldHideHudClock(posX, posY, text)) {
        return;
    }

    CFont_PrintString(posX, posY, text);
}

int(*CAnimBlendNode__FindKeyFrame)(int, float, int, int);
int CAnimBlendNode__FindKeyFrame_hook(int a1, float a2, int a3, int a4)
{
    if (*(uintptr_t*)(a1 + 16))
    {
        return CAnimBlendNode__FindKeyFrame(a1, a2, a3, a4);
    }
    else return 0;
}

RwFrame* CClumpModelInfo_GetFrameFromId_Post(RwFrame* pFrameResult, RpClump* pClump, int id)
{
    if (pFrameResult)
        return pFrameResult;

    uintptr_t calledFrom = 0;
    __asm__ volatile ("mov %0, lr" : "=r" (calledFrom));
    calledFrom -= g_libGTASA;

    if (calledFrom == 0x00515708                // CVehicle::SetWindowOpenFlag
        || calledFrom == 0x00515730             // CVehicle::ClearWindowOpenFlag
        || calledFrom == 0x00338698             // CVehicleModelInfo::GetOriginalCompPosition
        || calledFrom == 0x00338B2C)            // CVehicleModelInfo::CreateInstance
        return nullptr;

    for (uint i = 2; i < 40; i++)
    {
        RwFrame* pNewFrameResult = nullptr;
        uint     uiNewId = id + (i / 2) * ((i & 1) ? -1 : 1);

        pNewFrameResult = ((RwFrame * (*)(RpClump * pClump, int id))(g_libGTASA + (VER_2_1 ? 0x003856D0 : 0x00335CC0) + 1))(pClump, i);

        if (pNewFrameResult)
        {
            return pNewFrameResult;
        }
    }

    return nullptr;
}
RwFrame* (*CClumpModelInfo_GetFrameFromId)(RpClump*, int);
RwFrame* CClumpModelInfo_GetFrameFromId_hook(RpClump* a1, int a2)
{
    return CClumpModelInfo_GetFrameFromId_Post(CClumpModelInfo_GetFrameFromId(a1, a2), a1, a2);
}

// ВАЖНО: второй аргумент движка — RwCamera* (64-битный указатель), НЕ int.
// С `int a2` хук обрезал камеру до 32 бит при вызове оригинала (та же ошибка,
// что в CPad__DuckJustDown).
void (*FxEmitterBP_c__Render)(uintptr_t* a1, uintptr_t camera, int a3, float a4, char a5);
void FxEmitterBP_c__Render_hook(uintptr_t* a1, uintptr_t camera, int a3, float a4, char a5)
{
    if(!a1 || !camera) return;
    uintptr_t* temp = *((uintptr_t**)a1 + 3);
    if (!temp)
    {
        return;
    }
    FxEmitterBP_c__Render(a1, camera, a3, a4, a5);
}

// Прибор FX-пула: движок НЕ проверяет результат FxRwMatrixCreate (в
// FxEmitterBP_c::Render @0x4d8fdc сразу читает [x0+0xC]). Если пул матриц
// исчерпан, получаем NULL и падение в Render (SEGV 0x40 — ровно этот случай).
void* (*FxManager_FxRwMatrixCreate)(void* self);
void* FxManager_FxRwMatrixCreate_hook(void* self)
{
    void* m = FxManager_FxRwMatrixCreate(self);
    if (!m) Log("[FXPOOL] FxRwMatrixCreate вернул NULL — пул матриц FX исчерпан");
    return m;
}

uint64_t(*CWorld_ProcessPedsAfterPreRender)();
uint64_t CWorld_ProcessPedsAfterPreRender_hook()
{
    uint64_t res = CWorld_ProcessPedsAfterPreRender();
    if (pNetGame && pNetGame->GetPlayerPool())
    {
        for (int i = 0; i < MAX_PLAYERS; i++)
        {
            CPlayerPed* pPed = nullptr;
            if (pNetGame->GetPlayerPool()->GetLocalPlayerID() == i)
            {
                pPed = pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed();
            }
            else
            {
                if (pNetGame->GetPlayerPool()->GetSlotState(i))
                {
                    pPed = pNetGame->GetPlayerPool()->GetAt(i)->GetPlayerPed();
                }
            }
            if (!pPed) continue;
            else
            {
                pPed->ProcessAttach();
            }
        }
    }

    return res;
}

bool (*RwResourcesFreeResEntry)(void* entry);
bool RwResourcesFreeResEntry_hook(void* entry)
{
    bool result;
    if (entry) result = RwResourcesFreeResEntry(entry);
    else result = false;
    return result;
}

static uint32_t dwRLEDecompressSourceSize = 0;

size_t (*OS_FileRead)(OSFile a1, void *buffer, size_t numBytes);
size_t OS_FileRead_hook(OSFile a1, void *buffer, size_t numBytes)
{
    //dwRLEDecompressSourceSize = numBytes;

    return OS_FileRead(a1, buffer, numBytes);
}

void (*RLEDecompress)(uint8_t* pDest, size_t uiDestSize, uint8_t const* pSrc, size_t uiSegSize, uint32_t uiEscape);
void RLEDecompress_hook(uint8_t* pDest, size_t uiDestSize, const uint8_t* pSrc, size_t uiSegSize, uint32_t uiEscape) {

    if (!pDest || !pSrc || uiDestSize == 0 || uiSegSize == 0) {
        // Обработка некорректных входных данных или размеров
        // Здесь можно сгенерировать исключение или вернуть код ошибки
        return;
    }

    const uint8_t* pTempSrc = pSrc;
    const uint8_t* const pEndOfDest = pDest + uiDestSize;
    const uint8_t* const pEndOfSrc = pSrc + dwRLEDecompressSourceSize; // Предполагается, что dwRLEDecompressSourceSize определено правильно

    try {
        while (pDest < pEndOfDest && pTempSrc < pEndOfSrc) {
            if (*pTempSrc == uiEscape) {
                if (pTempSrc + 1 >= pEndOfSrc || pTempSrc[1] == 0 || pTempSrc + 2 + uiSegSize > pEndOfSrc) {
                    // Обработка ошибки, неверное значение ucCurSeg или недостаточно данных в исходном буфере
                    throw std::runtime_error("rled error 1");
                }

                uint8_t ucCurSeg = pTempSrc[1];
                while (ucCurSeg--) {
                    if (pDest + uiSegSize > pEndOfDest) {
                        // Обработка ошибки, недостаточно места в целевом буфере
                        throw std::runtime_error("rled error 2");
                    }
                    memcpy(pDest, pTempSrc + 2, uiSegSize);
                    pDest += uiSegSize;
                }
                pTempSrc += 2 + uiSegSize;
            } else {
                if (pDest + uiSegSize > pEndOfDest || pTempSrc + uiSegSize > pEndOfSrc) {
                    // Обработка ошибки, недостаточно данных в исходном буфере или недостаточно места в целевом буфере
                    throw std::runtime_error("rled error 3");
                }
                memcpy(pDest, pTempSrc, uiSegSize);
                pDest += uiSegSize;
                pTempSrc += uiSegSize;
            }
        }

        dwRLEDecompressSourceSize = 0;
    } catch (const std::exception& e) {
        Log("%s", e.what());
    }
}

void* g_pSprintButton = nullptr;
void (*CWidgetButtonSprint_Constructor)(void* thiz, char const* name, void* pos);
void (*CWidgetButtonSprint_Destructor)(void* thiz);
void (*CWidgetButton_Draw)(void* thiz);
void (*CWidgetButtonSprint_Update)(void* thiz);
void CWidgetButtonSprint_Constructor_hook(void* thiz, char const* name, void* pos)
{
    g_pSprintButton = thiz;
    CWidgetButtonSprint_Constructor(thiz, name, pos);
}
void CWidgetButtonSprint_Destructor_hook(void* thiz)
{
    if (thiz == g_pSprintButton)
        g_pSprintButton = nullptr;
    CWidgetButtonSprint_Destructor(thiz);
}
void CWidgetButton_Draw_hook(void* thiz)
{
    if (thiz == g_pSprintButton)
    {
        if (pGame)
        {
            CPlayerPed* pPed = pGame->FindPlayerPed();
            if (pPed && pPed->IsInVehicle())
            {
                return;
            }
        }
    }
    CWidgetButton_Draw(thiz);
}
void CWidgetButtonSprint_Update_hook(void* thiz)
{
    if (pGame)
    {
        CPlayerPed* pPed = pGame->FindPlayerPed();
        if (pPed && pPed->IsInVehicle())
        {
            return;
        }
    }
    CWidgetButtonSprint_Update(thiz);
}



float (*CDraw__SetFOV)(float thiz, float a2);
float CDraw__SetFOV_hook(float thiz, float a2)
{
    float tmp = (float)((float)((float)(*(float *)&*(float *)(g_libGTASA + 0xC6DC70) - 1.3333) * 11.0) / 0.44444) + thiz;
    if(tmp > 100) tmp = 100.0;
    *(float *)(g_libGTASA + 0x88309C) = tmp;
    return thiz;
}

void(*CStreaming__Init2)();
void CStreaming__Init2_hook()
{
    CStreaming__Init2();
    auto &msAvailable = CStreaming::ms_memoryAvailable;
    msAvailable = 0x20000000;
}

int(*mpg123_param)(void* mh, int key, long val, int ZERO, double fval);
int mpg123_param_hook(void* mh, int key, long val, int ZERO, double fval)
{
    // 0x2000 = MPG123_SKIP_ID3V2
    // 0x200  = MPG123_FUZZY
    // 0x100  = MPG123_SEEKBUFFER
    // 0x40   = MPG123_GAPLESS
    return mpg123_param(mh, key, val | (0x2000 | 0x200 | 0x100 | 0x40), ZERO, fval);
}

void InjectHooks()
{
    Log("InjectHooks");
#if !VER_x32 // mb all.. wtf crash x64?
    CHook::RET("_ZN11CPlayerInfo14LoadPlayerSkinEv");
    CHook::RET("_ZN11CPopulation10InitialiseEv");
#endif
    CModelInfo::injectHooks(); //
    CTimer::InjectHooks(); //
    CPools::InjectHooks(); //
    CStreaming::InjectHooks();
    CTouchInterface::InjectHooks(); //
    CWidgetGta::InjectHooks();
    CGame::InjectHooks();
    CSprite2d::InjectHooks();
    CStreamingInfo::InjectHooks();
    RQShader::InjectHooks();
    CRenderer::InjectHooks();
    // ПРАВКА 15.09.2026 (b199): CWorld::InjectHooks() здесь НЕ вызывался НИКОГДА —
    // ни в этой сборке, ни в базе (git HEAD). Из-за этого не выполнялся
    // CHook::InstallPLT(g_libGTASA + 0x8466D0, &CWorld::ProcessPedsAfterPreRender)
    // (World.cpp), движок звал свою родную функцию, а наша была мертва — и вместе с ней
    // CPlayerPool::ProcessAttachedObjects() и CPlayerPed::ProcessAttach(). Симптом:
    // предмет, повешенный RPC 113, виден, но за игроком не летит — застывает там, где
    // его создали. Сборка это подтверждала напрямую: с -Wl,--gc-sections все три
    // функции отсутствовали в libsamp.so, хотя в .o лежали.
    CWorld::InjectHooks();
}

void (*CPlaceable_InitMatrixArray)(void);
void CPlaceable_InitMatrixArray_hook(void)
{
    // CMatrixLinkList::Init
    ((void (*)(uintptr_t, size_t))(g_libGTASA + 0x4AC048))(g_libGTASA + 0xA01668, 10000);
}
int (*_RwTextureDestroy)(int a1);
int _RwTextureDestroy_hook(int a1)
{
    int result; // r0

    if ( (unsigned int)(a1 + 1) >= 2 )
        result = _RwTextureDestroy(a1);
    else
        result = 0;
    return result;
}



void (*EmuShader_Select)(
        void* thiz,
        bool isNewSelection
);
// ЗАМЕР b233 — НОМЕР ШЕЙДЕРА. Эмулятор строит источник шейдера ИЗ НОМЕРА:
// emu_ShaderGetCurSource (0x73f508) берёт объект текущего шейдера
// (*(*(g+0x83E1A8))), читает номер по смещению 0xC и зовёт
// RQShader::BuildSource(номер, &vs, &fs) — то есть вариант шейдера целиком
// описывается номером. Печатаем слова объекта, чтобы сравнить отрисовку педа
// в снимке с той, что идёт в мире: у скинированной модели вариант шейдера
// обязан отличаться от неккинированной, и если в снимке берётся «мировой»
// вариант, разница будет видна как разные слова при снимок=1 и снимок=0.
// ПРАВКА b234 (19.09.2026): в мире НЕ пишем вовсе. В b233 запись «смена шейдера»
// дала 277 241 строку за сессию (лог 43 МБ) и утопила вывод; при этом мировые
// номера оттуда УЖЕ сняты и лежат в _diag/lc_b233.txt — повторять их незачем.
// Осталось только то, что нужно: вызовы ВНУТРИ снимка педа (их за снимок единицы).
extern bool g_bInPedSnapshot;
void EmuShader_Select_hook(
        void* thiz,
        bool isNewSelection
){
    if (!thiz)
        return;

    static void* pLast = nullptr;
    const bool bChanged = (thiz != pLast);
    if (bChanged)
        pLast = thiz;

    if (g_bInPedSnapshot)
    {
        const uint32_t* pW = reinterpret_cast<const uint32_t*>(thiz);
        Log("[SHAD] id=%08x %08x %08x %08x (смена=%d new=%d снимок=%d) obj=%p",
            pW[0], pW[1], pW[2], pW[3],
            bChanged ? 1 : 0, isNewSelection ? 1 : 0, g_bInPedSnapshot ? 1 : 0, thiz);
    }

    EmuShader_Select(thiz, isNewSelection);
}

// ЗАМЕР b235 (19.09.2026) — КТО ВООБЩЕ КОРМИТ ЭМУЛЯТОР ПАЛИТРОЙ КОСТЕЙ.
// emu_SkinSetMatrices(float* матрицы, int костей) — 0x73fba4, PLT 0x812490:
// единственный вход скелета в эмулятор. Вопрос, на который отвечает замер:
// зовут ли её В МИРЕ. Если мир рисует скинированную модель через неё — у нас и
// у мира один путь, и разница не в скининге. Если в мире её НЕ зовут вовсе —
// значит мир гнёт кожу НА ПРОЦЕССОРЕ (RW сам считает вершины), а наш снимок —
// единственное место, где включается GPU-скининг эмулятора. Это и был бы корень
// всей линии иконки: снимок и мир рисуют одну модель РАЗНЫМИ путями.
// Печатаем мало, иначе лог утонет: первые 3 мировых вызова, дальше каждый 500-й.
void (*emu_SkinSetMatrices)(float*, int) = nullptr;
static unsigned s_nSkinWorldCalls = 0;

void emu_SkinSetMatrices_hook(
        float* pMatrices,
        int nCount
){
    if (g_bInPedSnapshot)
    {
        Log("[SKINCALL] СНИМОК костей=%d матрицы=%p",
            nCount, reinterpret_cast<void*>(pMatrices));
        // b239: содержимое буфера, а не факт вызова (см. PedLogSkinSummary).
        PedLogSkinSummary("СНИМОК", pMatrices, nCount);
    }
    else
    {
        s_nSkinWorldCalls++;
        if (s_nSkinWorldCalls <= 3 || (s_nSkinWorldCalls % 500) == 0)
        {
            Log("[SKINCALL] МИР вызов №%u костей=%d матрицы=%p",
                s_nSkinWorldCalls, nCount, reinterpret_cast<void*>(pMatrices));
            PedLogSkinSummary("МИР", pMatrices, nCount);
        }
    }

    emu_SkinSetMatrices(pMatrices, nCount);
}

// ЗАМЕР b242 (19.09.2026) — КОЛЬЦО СТАДИРОВАНИЯ: КТО РАСКЛАДЫВАЕТ АТРИБУТЫ.
//
// §14.41(д) дал измеренную разницу: у снимка в таблице атрибутов включена
// НОРМАЛЬ (освещение считается по вершинам, у скелетной сетки нормали расходятся
// по граням — отсюда «острые углы» и «недорисованное» лицо), а у мирового педа
// включён ЦВЕТ ВЕРШИНЫ, а нормаль выключена. При этом атомик, геометрия,
// resEntry, колбэк, тип и слово флагов у обеих отрисовок совпадают — значит
// раскладку пишет кто-то третий, и его надо поймать на месте, а не вычислять по
// дизассемблеру.
//
// Таблицу (RwOpenGLVertexArray, база *(0x83E370), строка = база + 0x48 +
// индекс*0x14) пишут ровно четыре функции эмулятора:
//   emu_ArraysReset        0x73B2D8 — обнуляет таблицу; это ЕДИНСТВЕННЫЙ способ
//                                     выключить атрибут: emu_ArraysVertexAttrib
//                                     умеет только включать (пишет 1 в +0x48);
//   emu_ArraysVertex       0x73B34C — буфер вершин: указатель, число, шаг;
//   emu_ArraysVertexAttrib 0x73B380 — строка атрибута: индекс, размер, тип,
//                                     нормализация, смещение (+0x4C..+0x58);
//   emu_ArraysStore        0x73B3E8 — снимает копию (ArrayState, 0xE0 байт).
// Держим кольцо из 16 последних вызовов — только запись чисел, без логов, — и
// печатаем его в точке отрисовки педа (PedDumpStageRing зовётся из
// PedLogDrawState, snapshothelper.cpp). Кольцо снимается ДО отрисовки, поэтому
// в логе оказывается ровно то стадирование, которым эта отрисовка и нарисована,
// без догадок про порядок вызовов.
enum { STAGE_RING = 16 };
struct StageRingEntry { unsigned nKind; unsigned nA, nB, nC, nD, nE; };
static StageRingEntry s_stageRing[STAGE_RING];
static unsigned s_stageRingPos   = 0;
static unsigned s_stageRingTotal = 0;

static inline void StageRingPush(unsigned nKind, unsigned nA, unsigned nB,
                                 unsigned nC, unsigned nD, unsigned nE)
{
    StageRingEntry* p = &s_stageRing[s_stageRingPos % STAGE_RING];
    p->nKind = nKind; p->nA = nA; p->nB = nB;
    p->nC = nC; p->nD = nD; p->nE = nE;
    s_stageRingPos++;
    s_stageRingTotal++;
}

void PedDumpStageRing(const char* szTag)
{
    Log("[STAGE] %s всего вызовов стадирования=%u, показываю последние %d:",
        szTag, s_stageRingTotal, (int)STAGE_RING);
    const unsigned nFrom = (s_stageRingTotal > STAGE_RING) ? (s_stageRingPos - STAGE_RING) : 0;
    for (unsigned i = nFrom; i < s_stageRingPos; i++)
    {
        const StageRingEntry* p = &s_stageRing[i % STAGE_RING];
        switch (p->nKind)
        {
            case 1:
                Log("[STAGE]   RESET");
                break;
            case 2:
                Log("[STAGE]   VERTEX буфер=0x%08X n=%u шаг=%u arg3=%u",
                    p->nA, p->nB, p->nC, p->nD);
                break;
            case 3:
                Log("[STAGE]   ATTRIB индекс=%u размер=%u тип_gl=0x%X норм=%u смещ=%u",
                    p->nA, p->nB, p->nC, p->nD, p->nE);
                break;
            case 4:
                Log("[STAGE]   STORE arg0=%u arg1=%u", p->nA, p->nB);
                break;
        }
    }
}

void (*emu_ArraysReset)(void) = nullptr;
void (*emu_ArraysVertex)(void*, unsigned, unsigned, unsigned) = nullptr;
void (*emu_ArraysVertexAttrib)(unsigned, int, unsigned, unsigned char, int) = nullptr;
void (*emu_ArraysStore)(unsigned char, unsigned char) = nullptr;

// b408: ЦВЕТА ВЕРШИН NATIVE-ГЕОМЕТРИИ. Повод — чёрная лавка LVPD (2119
// 'Metal3_128'): ни цвет материала, ни подмена текстуры её не берут, значит
// чёрные байты сидят в буфере вершин. По IDA (_rpGeometryNativeRead @0x740ff8)
// native-поток читается из файла ОДИН раз: на каждый атрибут идёт
// emu_ArraysVertexAttrib(id,size,type,normalized,offset), затем весь буфер
// вершин уходит в emu_ArraysVertex(src, байт, вершин, шаг) @0x7415f4, и
// хранится он там же (потом emu_ArraysStore -> geometry+136). Движок сам правит
// эти байты встроенными костылями modelNightBoost/modelForceColorAlpha — значит
// и нам можно: здесь, ДО сохранения, перекрашиваем RGB цвета в белый.
// Гейт безопасный: трогаем буфер только, если почти все вершины чёрные
// (R=G=B=0) — у настоящих моделей (педы, машины) цвета не чёрные, их не
// задеваем. Альфа сохраняется (у прозрачных декалей она своя).
// b410: таблица раскладки атрибутов — ПОТОКОВАЯ. Замер b409: почти все
// native-чтения видели «цвета нет (3:-1 6:-1)», хотя атрибуты читаются прямо
// перед вершинами. Причина — гонка: таблица была общая на процесс, и чужой
// emu_ArraysReset (геометрия грузится и из потока стриминга, и из главного)
// затирал записи между emu_ArraysVertexAttrib и emu_ArraysVertex. b408
// «срабатывал» только при удачном тайминге (3 буфера из многих). Теперь у
// каждого потока своя таблица: Reset чистит только свою, атрибуты и вершины
// одной геометрии всегда идут в одном потоке.
static thread_local int s_nNatAttrSize[8];
static thread_local int s_nNatAttrType[8];
static thread_local int s_nNatAttrOff[8];

// b412: ЧЬЯ ГЕОМЕТРИЯ У ЭТОГО native-ЧТЕНИЯ. Прибор [OBJGEOM] печатает
// geom= для каждого объекта (id=131 m=1800 geom=B4000077A0C0BCE0), а
// _rpGeometryNativeRead получает тот же RpGeometry* вторым аргументом.
// Значит по geom= в строке [NATW] можно точно сказать, чей это буфер —
// без этого пришлось бы гадать, попал ли в лог чёрный объект.
// b412: и счётчик атрибутов, объявленных после Reset: 0 = в файле нет
// раскладки (attrCount==0), и тогда движок рисует по НУЛЕВЫМ дескрипторам
// (emu_ArraysReset @0x73b2d8 обнуляет весь staticState 0xD0E568, +0xE0).
static thread_local uintptr_t s_nNatGeom = 0;
static thread_local int s_nNatAttrsSeen = 0;

// _rpGeometryNativeRead(a1=RwStream*, a2=RpGeometry*) возвращает RpGeometry*
// (или 0 при ошибке чтения) — IDA 0x740ff8.
static uintptr_t (*rpGeometryNativeRead_orig)(void*, void*) = nullptr;
static uintptr_t rpGeometryNativeRead_hook(void* a1, void* a2)
{
    const uintptr_t nPrevGeom = s_nNatGeom;
    const int nPrevAttrs = s_nNatAttrsSeen;
    s_nNatGeom = (uintptr_t)a2;
    s_nNatAttrsSeen = 0;
    uintptr_t r = 0;
    if (rpGeometryNativeRead_orig)
        r = rpGeometryNativeRead_orig(a1, a2);
    s_nNatGeom = nPrevGeom;      // вложенные чтения не ломаем
    s_nNatAttrsSeen = nPrevAttrs;
    return r;
}

void emu_ArraysReset_hook(void)
{
    // b411: ПРИБОР — видно ли вообще, что Reset зовётся перед атрибутами
    static int s_nResetLog = 0;
    if (s_nResetLog++ < 10)
        Log("[ATTR] b411: Reset поток=%d (до него в таблице 3:+%d t%X 6:+%d t%X)",
            (int)gettid(), s_nNatAttrOff[3], (unsigned)s_nNatAttrType[3],
            s_nNatAttrOff[6], (unsigned)s_nNatAttrType[6]);
    for (int i = 0; i < 8; i++) { s_nNatAttrSize[i] = 0; s_nNatAttrType[i] = 0; s_nNatAttrOff[i] = -1; }
    s_nNatAttrsSeen = 0;         // b412
    StageRingPush(1, 0, 0, 0, 0, 0);
    emu_ArraysReset();
}

// b408/b409: вызвать из emu_ArraysVertex_hook, передав адрес возврата (адрес
// вызывающего в движке): правка только для вызова из _rpGeometryNativeRead.
// b409: пишем КАЖДОЕ native-чтение (даже когда ничего не правим) — молчание
// b408 не дало понять, был ли чёрным буфер лавки 2119.
static void NatColourPatch(void* pBuffer, unsigned nVerts, unsigned nStride, uintptr_t nRetAddr)
{
    if (!g_fxFlags.natwhite || !pBuffer || !g_libGTASA) return;
    const uintptr_t nOff = nRetAddr - g_libGTASA;
    if (nOff < 0x740ff8 || nOff >= 0x741664) return;   // не native-чтение

    // b412: порядок вывода. Прежний лимит «первые 40 строк» съедали модели,
    // загрузившиеся при спавне, а чёрная лавка 1800 (позиция 236 -9 1500)
    // грузится позже — её строки в лог не попадали. Теперь пишем ПЕРВОЕ
    // чтение каждой геометрии (до 512 разных), а повторные — молча считаем.
    // Привязка к модели: geom= совпадает с geom= из [OBJGEOM].
    static uintptr_t s_apLoggedGeom[512];
    static int s_nLoggedGeom = 0;
    static int s_nSkipped = 0;
    const uintptr_t pGeom = s_nNatGeom;
    bool bLog = false;
    if (pGeom)
    {
        bool bKnown = false;
        for (int i = 0; i < s_nLoggedGeom; i++)
            if (s_apLoggedGeom[i] == pGeom) { bKnown = true; break; }
        if (!bKnown && s_nLoggedGeom < 512) { s_apLoggedGeom[s_nLoggedGeom++] = pGeom; bLog = true; }
        else if (bKnown) bLog = false;
        else if (s_nSkipped < 1000) { s_nSkipped++; bLog = true; }
    }
    else
    {
        // хук чтения не встал — старое поведение по лимиту
        static int s_nNoGeom = 0;
        bLog = (s_nNoGeom++ < 40);
    }

    // Раскладка, объявленная файлом (id:тип/размер@смещение). Пусто = в потоке
    // НЕТ атрибутов (attrCount==0) — тогда движок рисует по нулевым дескрипторам.
    char szSig[128];
    int o = 0;
    for (int i = 0; i < 8; i++)
        if (s_nNatAttrOff[i] >= 0 && o < (int)sizeof(szSig) - 24)
            o += snprintf(szSig + o, sizeof(szSig) - (size_t)o, "%d:%X/%d@%d ",
                          i, (unsigned)s_nNatAttrType[i], s_nNatAttrSize[i], s_nNatAttrOff[i]);
    szSig[o] = 0;

    if (nStride < 4 || nStride > 1024 || nVerts == 0 || nVerts > 200000)
    {
        if (bLog)
            Log("[NATW] b412: geom=%llX native %p вершин=%u шаг=%u — РАЗМЕРЫ НЕ ГОДЯТСЯ, пропуск",
                (unsigned long long)pGeom, pBuffer, nVerts, nStride);
        return;
    }
    // Атрибут цвета: сначала 3 (основной), если он не байтовый — 6 (второй).
    // b409: b408 брал 3 без проверки типа и молча выходил, не дойдя до 6.
    int nAttr = -1;
    for (int k = 0; k < 2 && nAttr < 0; k++)
    {
        const int id = (k == 0) ? 3 : 6;
        if (s_nNatAttrOff[id] >= 0 && s_nNatAttrOff[id] + 3 <= (int)nStride &&
            s_nNatAttrType[id] == 0x1401)   // GL_UNSIGNED_BYTE
            nAttr = id;
    }
    if (nAttr < 0)
    {
        if (bLog)
            Log("[NATW] b412: geom=%llX %p вершин=%u шаг=%u поток=%d атрибутов=%d [%s] — цвета нет/не байтовый",
                (unsigned long long)pGeom, pBuffer, nVerts, nStride, (int)gettid(),
                s_nNatAttrsSeen, szSig[0] ? szSig : "нет");
        return;
    }
    const int nOfs = s_nNatAttrOff[nAttr];
    unsigned char* p = (unsigned char*)pBuffer;
    const unsigned char* c0 = p + nOfs;   // снимок ДО правки
    const unsigned int dw0 = (unsigned)c0[0] | ((unsigned)c0[1] << 8) |
                             ((unsigned)c0[2] << 16) | ((unsigned)c0[3] << 24);
    // сколько вершин чёрные (R=G=B=0) — по выборке до 64
    const unsigned nStep = nVerts > 64 ? nVerts / 64 : 1;
    unsigned nSampled = 0, nBlack = 0;
    for (unsigned v = 0; v < nVerts; v += nStep)
    {
        const unsigned char* c = p + (size_t)v * nStride + nOfs;
        nSampled++;
        if (c[0] == 0 && c[1] == 0 && c[2] == 0) nBlack++;
    }
    // b412: natwhite=2 — красить ВСЕГДА, когда атрибут цвета байтовый (A/B:
    // отделить «цвета тёмные, но не ровно чёрные» от «правка не влияет вовсе»).
    const bool bForce = (g_fxFlags.natwhite >= 2);
    const bool bPatch = bForce || (nBlack * 10 >= nSampled * 9);   // >= 90% чёрных
    if (bPatch)
        for (unsigned v = 0; v < nVerts; v++)
        {
            unsigned char* c = p + (size_t)v * nStride + nOfs;
            c[0] = 255; c[1] = 255; c[2] = 255;
        }
    if (bLog)
        Log("[NATW] b412: geom=%llX %p вершин=%u шаг=%u атр%d +%d поток=%d атрибутов=%d [%s] первый=%08X чёрных %u/%u -> %s",
            (unsigned long long)pGeom, pBuffer, nVerts, nStride, nAttr, nOfs, (int)gettid(),
            s_nNatAttrsSeen, szSig, dw0, nBlack, nSampled,
            bPatch ? (bForce ? "БЕЛЫЙ(force)" : "БЕЛЫЙ") : "не тронут");
}

void emu_ArraysVertex_hook(void* pBuffer, unsigned nA, unsigned nB, unsigned nC)
{
    StageRingPush(2, (unsigned)(uintptr_t)pBuffer, nA, nB, nC, 0);
    // b408: правка цвета вершин у native-геометрии (до сохранения буфера)
    NatColourPatch(pBuffer, nB, nC, (uintptr_t)__builtin_return_address(0));

    // ЗАМЕР b269 (19.09.2026) — ЧТО ЛЕЖИТ В САМОМ БУФЕРЕ ВЕРШИН.
    //
    // Замер b222 (градиентная текстура R=u G=v) дал точный портрет дефекта: у
    // клона едут КООРДИНАТЫ ТЕКСТУРЫ, и ровно там, где вершина размазана по
    // нескольким костям — торс и штаны рассыпаются на плитки разных цветов, а
    // кисти рук (одна кость) ровные и однотонные, без единого разрыва. Игрок
    // 19.09.2026 подтвердил это же словами: «у штанов смещение ушло, а у
    // туловища и головы осталось».
    //
    // Плитки вместо градиента — подпись ЧУЖИХ ДАННЫХ на месте UV. У вершины на
    // одной кости вес постоянен, и «UV, прочитанные из весов», дают ровный цвет;
    // у вершины на нескольких костях веса плавают — и цвет плывёт ступенями.
    // Отсюда единственное подозрение, которое бьёт в этот портрет: атрибут
    // текстурных координат читает не те четыре байта, где лежат UV, а соседнюю
    // четвёрку (веса или индексы костей).
    //
    // Здесь это проверяется НАПРЯМУЮ: печатаем сырые байты первых вершин из того
    // самого буфера, который эмулятор получил на отрисовке нашего педа, отдельно
    // для МИРА и для СНИМКА. Если у мира на смещении UV лежат короткие целые
    // 0..512, а у снимка — байты 0/255 или float 1.0000, версия доказана, и
    // лечится она в раскладке атрибутов, а не в костях. Прибор только читает
    // память движка и ничего не меняет, поэтому кадр игрока он не портит.
    if (g_bPedDrawProbe && pBuffer)
    {
        static int s_nVtxDump[2] = { 0, 0 };
        const int nWin = g_bInPedSnapshot ? 1 : 0;
        if (s_nVtxDump[nWin] < 2)
        {
            s_nVtxDump[nWin]++;
            const char* szWin = g_bInPedSnapshot ? "СНИМОК" : "МИР";
            Log("[VTXBUF] %s вызов№%d буфер=%p значения=%u/%u шаг=%u",
                szWin, s_nVtxDump[nWin], pBuffer, nA, nB, nC);
            if (nC >= 16 && nC <= 64)
            {
                const unsigned char* p = (const unsigned char*)pBuffer;
                for (int v = 0; v < 2; v++)
                {
                    const unsigned char* pv = p + (size_t)v * nC;
                    char szHex[3 * 64 + 1];
                    int o = 0;
                    for (unsigned k = 0; k < nC && o < (int)sizeof(szHex) - 4; k++)
                        o += snprintf(szHex + o, sizeof(szHex) - (size_t)o, "%02X ", pv[k]);
                    szHex[o] = 0;
                    unsigned short u12 = 0, u14 = 0;
                    float f12 = 0.0f, f16 = 0.0f;
                    memcpy(&u12, pv + 12, 2);
                    memcpy(&u14, pv + 14, 2);
                    memcpy(&f12, pv + 12, 4);
                    memcpy(&f16, pv + 16, 4);
                    Log("[VTXBUF] %s в%d: %s| смещ12 как 2xu16=(%u %u) как float=%.4f | смещ16 как float=%.4f",
                        szWin, v, szHex, (unsigned)u12, (unsigned)u14, f12, f16);
                }
            }
        }
    }

    emu_ArraysVertex(pBuffer, nA, nB, nC);
}

void emu_ArraysVertexAttrib_hook(unsigned nIndex, int nSize, unsigned nType,
                                 unsigned char bNormalized, int nOffset)
{
    StageRingPush(3, nIndex, (unsigned)nSize, nType, (unsigned)bNormalized, (unsigned)nOffset);
    // b408: запомнить раскладку атрибутов собираемой геометрии (нужен +offset
    // цвета для правки вершин в emu_ArraysVertex_hook)
    if (nIndex < 8) { s_nNatAttrSize[nIndex] = nSize; s_nNatAttrType[nIndex] = (int)nType; s_nNatAttrOff[nIndex] = nOffset; }
    s_nNatAttrsSeen++;   // b412: атрибуты этого потока после последнего Reset
    // b411: ПРИБОР — зовётся ли этот хук вообще (b409/b410 видели -1)
    static int s_nAttrLog = 0;
    if (s_nAttrLog++ < 12)
        Log("[ATTR] b411: id=%u size=%d тип=%X norm=%u off=%d поток=%d",
            nIndex, nSize, nType, (unsigned)bNormalized, nOffset, (int)gettid());
    emu_ArraysVertexAttrib(nIndex, nSize, nType, bNormalized, nOffset);
}

void emu_ArraysStore_hook(unsigned char nA, unsigned char nB)
{
    StageRingPush(4, nA, nB, 0, 0, 0);
    emu_ArraysStore(nA, nB);
}

// ================== ЗАМЕР b275 — ГДЕ РИСУЕТСЯ ПЕД ==========================
//
// b247 замерено: скинированный пед НЕ проходит через emu_ArraysDrawCurrent.
// Кольцо [STAGE] добавляет к этому второе: счётчик стадирования при отрисовке
// нашего клона НЕ РАСТЁТ (443008 и до, и после) — значит вершины педа в момент
// отрисовки не раскладываются заново, а берутся из уже собранного объекта.
//
// Кто рисует — видно из дизасма (libGame 0x73b4d8):
//     emu_ArraysDrawStored(this, mode)   — 4 байта: b ArrayState::Draw
//     emu_ArraysDrawStoredSeparate(...)  — b ArrayState::DrawWithIndex
//     ArrayState::Draw(this, mode) @0x73b4dc:
//         SetupVertexState(this, this, this+0x0C != 0)
//         SetupDrawState(this)
//         RQDrawNonIndexed / RQDrawIndexed
// То есть раскладка вершин, буферы и число вершин отрисовки лежат в САМОМ
// объекте ArrayState, и вход в него один — ArrayState::Draw. Он же вызывается
// для каждой отрисовки в игре, поэтому:
//   * ставим хук ПО АДРЕСУ (g_libGTASA + 0x73b4dc) — по имени нельзя, символ не
//     экспортирован (урок b249/b250: хук по имени молча не встаёт и роняет игру);
//   * печатаем ТОЛЬКО пока поднят g_bPedDrawProbe, то есть внутри отрисовки
//     нашего педа (в мире и в снимке — обоих ловит bPedProbe по общей геометрии);
//   * orig проверяем на ноль, иначе первый же вызов прыгнул бы на 0.
typedef void (*ArrayStateDraw_t)(void*, unsigned);
static ArrayStateDraw_t ArrayState_Draw_orig = nullptr;

void ArrayState_Draw_hook(void* pThis, unsigned uMode)
{
    if (g_bPedDrawProbe && pThis)
        PedLogArrayState(g_bInPedSnapshot ? "СНИМОК" : "МИР", g_bInPedSnapshot, pThis, uMode);

    // b282 — ДО команд этой отрисовки: если в снимке тест глубины выключен,
    // включить. Порядок важен: emu_glEnable применяет состояние сразу (ApplyQueued
    // внутри самого вызова), а батч этой геометрии встаёт в очередь ПОСЛЕ нас.
    // b282b: у СКИНИРОВАННОГО педа этот хук не срабатывает вовсе (замер b276 —
    // пед идёт индексным путём), поэтому тот же страж стоит и в
    // emu_ArraysDrawStoredSeparate_hook ниже. Здесь он остаётся для НЕиндексной
    // геометрии: если она тоже попадёт в кадр снимка, её глубина тоже закрыта.
    PedDepthGuardEnter();

    if (ArrayState_Draw_orig)
        ArrayState_Draw_orig(pThis, uMode);

    PedDepthGuardAfterDraw();   // b282b — состояние, с которым батч ушёл в очередь
}

// b276 (19.09.2026) — ПОЧЕМУ b275 НЕ НАПЕЧАТАЛ НИ ОДНОЙ СТРОКИ [ASTATE].
//
// Хук на ArrayState::Draw (0x73b4dc) встал и не падает, но у скинированного
// педа он НЕ СРАБАТЫВАЕТ НИ РАЗУ: пед идёт по ИНДЕКСНОМУ пути, а он уходит
// хвостом в ДРУГУЮ реализацию — ArrayState::DrawWithIndex (0x73b5e8), и её
// b275 не перехватил. Отсюда ноль строк [ASTATE] при живых [SHAD]/[EMUFOG]:
// флаг g_bPedDrawProbe поднимался, а печатать было некому.
//
// Идём через ЭКСПОРТИРУЕМУЮ заглушку, а не по адресу реализации: мангл задаёт
// типы аргументов точно, и врать в них нельзя (урок b248 — объявил указатель
// как unsigned char, обрезал адрес, получил SIGSEGV в GameThread).
// Мангл снят прямо с libGame.so: _Z28emu_ArraysDrawStoredSeparateyyjjj
//   -> emu_ArraysDrawStoredSeparate(unsigned long long, unsigned long long,
//                                   unsigned, unsigned, unsigned)
// Заглушка 12 байт и уходит в DrawWithIndex хвостовым переходом, поэтому
// пробрасываем ВСЕ ПЯТЬ аргументов как есть.
//
// Первый аргумент — ещё не доказано, что это ArrayState*: печатаем оба
// указателя сырой строкой [ASTUB] и зовём замер на том, который похож на
// адрес кучи (иначе PedLogArrayState разыменует счётчик и уронит игру).
typedef void (*ArraysDrawStoredSeparate_t)(uintptr_t, uintptr_t, unsigned, unsigned, unsigned);
static ArraysDrawStoredSeparate_t emu_ArraysDrawStoredSeparate_orig = nullptr;

void emu_ArraysDrawStoredSeparate_hook(uintptr_t a1, uintptr_t a2, unsigned b1, unsigned b2, unsigned b3)
{
    if (g_bPedDrawProbe)
    {
        static int s_nRaw = 0;
        if (s_nRaw < 8)
        {
            s_nRaw++;
            Log("[ASTUB] %s a1=%p a2=%p b1=%u b2=%u b3=%u",
                g_bInPedSnapshot ? "СНИМОК" : "МИР", (void*)a1, (void*)a2, b1, b2, b3);
            const uintptr_t uMin = 0x10000;
            if (a1 > uMin)
                PedLogArrayState(g_bInPedSnapshot ? "СНИМОК-a1" : "МИР-a1", g_bInPedSnapshot, (void*)a1, b1);
            if (a2 > uMin)
                PedLogArrayState(g_bInPedSnapshot ? "СНИМОК-a2" : "МИР-a2", g_bInPedSnapshot, (void*)a2, b2);
        }
    }

    // b282b — главное место стража: скинированный пед идёт ИМЕННО ЭТИМ путём
    // (замер b276: ArrayState::Draw у него не срабатывает). Ставим состояние в
    // очередь до команд этой отрисовки и читаем его же после — по паре
    // [DEPTHGUARD]/[DEPTHAFTER] видно, отменил ли движок нашу правку.
    PedDepthGuardEnter();

    if (emu_ArraysDrawStoredSeparate_orig)
        emu_ArraysDrawStoredSeparate_orig(a1, a2, b1, b2, b3);

    PedDepthGuardAfterDraw();
}

// ЗАМЕР b236 (19.09.2026) — ИДЁТ ЛИ НАШ ПЕД ЧЕРЕЗ КОНВЕЙЕР ПОСТРОЕК.
//
// emu_SetSecondVertexColor(unsigned char включить, float значение) — 0x733a68:
// сеттер «второго цвета вершины» (бит 20 слова флагов g+0x83E1B8, коэффициент —
// по g+0x83E1C8). Дизасм: во ВСЁМ движке его зовут ровно из одного места —
// CCustomBuildingDNPipeline::CustomPipeRenderCB (0x360e78), колбэк конвейера
// ПОСТРОЕК (день/ночь: эмиссив, ambient и второй цвет вершины).
//
// Почему это важно. В шейдере эмулятора (полный текст снят в b235) стоит
//     InterpColor = mix(GlobalColor, Color2, ColorInterp);
//     Out_Color = vec4((Out_LightingColor.xyz + InterpColor.xyz * 1.5)
//                      * MaterialDiffuse.xyz, ...);
// то есть второй цвет вершины ДОБАВЛЯЕТСЯ к освещению — это ровно та добавка,
// которую мы мерили как «клин» (b151: при сплошной серой текстуре 128 кадр
// выходил неоднородным, 128 -> до 222, добавка 0..0.73). Пока источник добавки
// искали в лампах и материалах, дизасм b166 закрыл лампы, но не этого зовущего.
//
// Печатаем мало, иначе лог утонет: во время снимка — все вызовы, в мире —
// первые 5 и дальше каждый 500-й.
void (*emu_SetSecondVertexColor)(unsigned char, float) = nullptr;
static unsigned s_nSecColorWorld = 0;

void emu_SetSecondVertexColor_hook(
        unsigned char bEnable,
        float fValue
){
    if (g_bInPedSnapshot)
    {
        Log("[SECCOLOR] СНИМОК включить=%u значение=%.4f", (unsigned)bEnable, fValue);
    }
    else
    {
        // b256 — ПЕЧАТЬ МИРА СНЯТА. Замер b255: 3 029 000 вызовов за одно
        // открытие инвентаря, каждый 500-й печатался — это ~6000 строк шума на
        // сессию, и они выдавливают наши собственные строки из буфера logcat
        // ровно в тот момент, когда их читают. Печатать тут нечего: во всех
        // напечатанных строках включить=0 значение=0.0000, то есть ветка мертва
        // и её вклад уже измерен раньше (b151/b166 — добавка идёт не отсюда).
        // Счётчик оставлен; [SECCOLOR] СНИМОК печатается как раньше.
        s_nSecColorWorld++;
    }

    emu_SetSecondVertexColor(bEnable, fValue);
}

// ================== b286 — ГЛУБИНА ЦЕЛИ: ЗАМЕР И ПОЧИНКА НА РЕНДЕР-ПОТОКЕ ==========
//
// b285 доказал, что из потока снимка делать нечего: там нет текущего
// GL-контекста ([REALGL] поднял все символы, но ни один запрос не вернул
// значения — fbo=-1, функция=0xFFFFFFFF), поэтому [DEPTHFIX] всегда видел
// «привязан экран (fbo=0)». Настоящий GL живёт в РЕНДЕР-потоке, а он исполняет
// очередь команд движка — значит и замер, и правка должны стоять в обработчике
// очереди, а не в коде снимка.
//
// Точка одна: RQ_Command_rqTargetCreate (libGame 0x794448) — здесь цель получает
// цветовой renderbuffer, renderbuffer глубины и FBO. Её дизасм (b284):
//   запись цели: +0x00 -> вспомогательный объект (у него +0x08 ширина, +0x0C
//                высота — оттуда движок берёт размер хранилищ),
//                +0x08 тип цвета, +0x0C ПОЛЕ, +0x10 родитель,
//                +0x18 имя цветового renderbuffer, +0x1C имя renderbuffer'а
//                ГЛУБИНЫ, +0x20 имя FBO;
//   хранилище глубины создаётся ТОЛЬКО если поле +0x0C равно 1 или 2. Иначе имя
//   renderbuffer'у глубины движок выдаёт, glRenderbufferStorage не зовёт, но
//   glFramebufferRenderbuffer(ГЛУБИНА) всё равно привязывает — а полноту FBO
//   (glCheckFramebufferStatus) не проверяет никто, результат отброшен.
// Отсюда гипотеза b284: у цели снимка рабочей глубины нет, тест глубины в ней
// инертен, и «порванная» голова целыми треугольниками — следствие этого.
//
// Здесь она и проверяется, и лечится. Замер честный: у привязанного FBO читается
// тип и имя привязки глубины, у renderbuffer'а — ширина хранилища (0 = хранилища
// нет), плюс полнота FBO. Если хранилища нет — досоздаём его этим же живым GL и
// привязываем К ЭТОМУ FBO (чужой renderbuffer не трогаем), после чего читаем всё
// заново. В лог идёт одна строка БЫЛО/СТАЛО.
//
// Печатаем не всё подряд: строку получают только подозрительные цели (у глубины
// нет хранилища либо поле +0x0C вне 0..2) и первые сорок — иначе лог утонет.
typedef void     (*Tgt_GetIntegerv_t)(unsigned, int*);
typedef void     (*Tgt_BindFbo_t)(unsigned, unsigned);
typedef void     (*Tgt_BindRb_t)(unsigned, unsigned);
typedef void     (*Tgt_GetFbAttach_t)(unsigned, unsigned, unsigned, int*);
typedef void     (*Tgt_GetRbParam_t)(unsigned, unsigned, int*);
typedef void     (*Tgt_GenRb_t)(int, unsigned*);
typedef void     (*Tgt_RbStorage_t)(unsigned, unsigned, int, int);
typedef void     (*Tgt_FbRb_t)(unsigned, unsigned, unsigned, unsigned);
typedef unsigned (*Tgt_CheckFbo_t)(unsigned);

static Tgt_GetIntegerv_t s_pGetIntegerv = nullptr;
static Tgt_BindFbo_t     s_pBindFbo     = nullptr;
static Tgt_BindRb_t      s_pBindRb      = nullptr;
static Tgt_GetFbAttach_t s_pGetFbAttach = nullptr;
static Tgt_GetRbParam_t  s_pGetRbParam  = nullptr;
static Tgt_GenRb_t       s_pGenRb       = nullptr;
static Tgt_RbStorage_t   s_pRbStorage   = nullptr;
static Tgt_FbRb_t        s_pFbRb        = nullptr;
static Tgt_CheckFbo_t    s_pCheckFbo    = nullptr;
static bool              s_bToolsTried  = false;
static unsigned          s_nTargetsSeen = 0;
static unsigned          s_nFixesLogged = 0;   // b287 — счётчик для приглушённой печати

static bool TargetDepthTools()
{
    if (s_bToolsTried)
        return s_pGetIntegerv && s_pBindFbo && s_pBindRb && s_pGetFbAttach && s_pGetRbParam && s_pGenRb && s_pRbStorage && s_pFbRb;

    s_bToolsTried = true;
    void* h = dlopen("libGLESv2.so", RTLD_NOW);
    if (!h) h = dlopen("libGLESv2.so.2", RTLD_NOW);
    if (!h)
    {
        Log("[TGT] libGLESv2 не открылась — глубину не трогаем");
        return false;
    }
    s_pGetIntegerv = (Tgt_GetIntegerv_t)dlsym(h, "glGetIntegerv");
    s_pBindFbo     = (Tgt_BindFbo_t)dlsym(h, "glBindFramebuffer");
    s_pBindRb      = (Tgt_BindRb_t)dlsym(h, "glBindRenderbuffer");
    s_pGetFbAttach = (Tgt_GetFbAttach_t)dlsym(h, "glGetFramebufferAttachmentParameteriv");
    s_pGetRbParam  = (Tgt_GetRbParam_t)dlsym(h, "glGetRenderbufferParameteriv");
    s_pGenRb       = (Tgt_GenRb_t)dlsym(h, "glGenRenderbuffers");
    s_pRbStorage   = (Tgt_RbStorage_t)dlsym(h, "glRenderbufferStorage");
    s_pFbRb        = (Tgt_FbRb_t)dlsym(h, "glFramebufferRenderbuffer");
    s_pCheckFbo    = (Tgt_CheckFbo_t)dlsym(h, "glCheckFramebufferStatus");

    Log("[TGT] инструменты GL (рендер-поток): getIntegerv=%d bindFbo=%d bindRb=%d attach=%d genRb=%d storage=%d fbRb=%d checkFbo=%d rbParam=%d",
        s_pGetIntegerv != nullptr, s_pBindFbo != nullptr, s_pBindRb != nullptr,
        s_pGetFbAttach != nullptr, s_pGenRb != nullptr, s_pRbStorage != nullptr,
        s_pFbRb != nullptr, s_pCheckFbo != nullptr, s_pGetRbParam != nullptr);

    return s_pGetIntegerv && s_pBindFbo && s_pBindRb && s_pGetFbAttach && s_pGetRbParam && s_pGenRb && s_pRbStorage && s_pFbRb;
}

// Разбор одной цели: что у неё с глубиной и, если хранилища нет, досоздать его.
static void TargetDepthCheck(void* pRec)
{
    if (!pRec) return;

    const int      nField   = *(int*)((char*)pRec + 0x0C);
    const int      nColorT  = *(int*)((char*)pRec + 0x08);
    void* const    pParent  = *(void**)((char*)pRec + 0x10);
    const unsigned uColorRb = *(unsigned*)((char*)pRec + 0x18);
    const unsigned uDepthRb = *(unsigned*)((char*)pRec + 0x1C);
    const unsigned uFbo     = *(unsigned*)((char*)pRec + 0x20);

    // Размер цели — оттуда же, откуда его берёт движок: запись +0x00 ->
    // вспомогательный объект, у него +0x08 ширина и +0x0C высота.
    int nW = 0, nH = 0;
    void* pHelp = *(void**)((char*)pRec + 0x00);
    if (pHelp)
    {
        nW = *(int*)((char*)pHelp + 0x08);
        nH = *(int*)((char*)pHelp + 0x0C);
    }

    s_nTargetsSeen++;

    if (!TargetDepthTools() || !uFbo)
    {
        Log("[TGT] цель=%p поле+C=%d цвет=%d родитель=%p размер=%dx%d цв_rb=%u глуб_rb=%u fbo=%u (GL нет — только запись)",
            pRec, nField, nColorT, pParent, nW, nH, uColorRb, uDepthRb, uFbo);
        return;
    }

    int nPrevFbo = 0;
    s_pGetIntegerv(GL_FRAMEBUFFER_BINDING, &nPrevFbo);
    s_pBindFbo(GL_FRAMEBUFFER, uFbo);

    const unsigned uStatusBefore = s_pCheckFbo ? s_pCheckFbo(GL_FRAMEBUFFER) : 0;

    int nAttachType = 0, nAttachName = 0;
    s_pGetFbAttach(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &nAttachType);
    if (nAttachType == GL_RENDERBUFFER)
        s_pGetFbAttach(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &nAttachName);

    int nDepthW = 0, nDepthH = 0;
    if (nAttachName)
    {
        s_pBindRb(GL_RENDERBUFFER, (unsigned)nAttachName);
        s_pGetRbParam(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &nDepthW);
        s_pGetRbParam(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &nDepthH);
    }

    // Размер, которым будем создавать хранилище: свой из записи, а если его нет —
    // от цветового renderbuffer'а (у него хранилище есть всегда: движок его создал).
    int nUseW = nW, nUseH = nH;
    if ((nUseW <= 0 || nUseH <= 0) && uColorRb)
    {
        s_pBindRb(GL_RENDERBUFFER, uColorRb);
        s_pGetRbParam(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &nUseW);
        s_pGetRbParam(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &nUseH);
    }

    unsigned uStatusAfter = uStatusBefore;
    int      nDepthWAfter = nDepthW, nDepthHAfter = nDepthH;
    bool     bFixed = false;

    if (nAttachType == GL_RENDERBUFFER && nDepthW == 0 && nUseW > 0 && nUseH > 0)
    {
        unsigned uNewRb = 0;
        s_pGenRb(1, &uNewRb);
        s_pBindRb(GL_RENDERBUFFER, uNewRb);
        s_pRbStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, nUseW, nUseH);
        s_pFbRb(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, uNewRb);
        s_pGetRbParam(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &nDepthWAfter);
        s_pGetRbParam(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &nDepthHAfter);
        if (s_pCheckFbo) uStatusAfter = s_pCheckFbo(GL_FRAMEBUFFER);
        bFixed = (nDepthWAfter > 0);
    }

    // b287 — печать приглушена. Строку получают первые сорок целей (виден весь
    // набор при старте), первые пять починок и дальше каждая пятидесятая. Было
    // «любая подозрительная цель», а подозрительны они ВСЕ (поле +0x0C — флаги
    // растра), то есть ~41 строка на каждое открытие инвентаря, и наши же
    // строки выдавливали себя из буфера logcat.
    if (bFixed) s_nFixesLogged++;
    if (s_nTargetsSeen <= 40 || (bFixed && (s_nFixesLogged <= 5 || (s_nFixesLogged % 50) == 0)))
    {
        Log("[TGT] цель=%p поле+C=%d цвет=%d родитель=%p размер=%dx%d цв_rb=%u глуб_rb=%u fbo=%u | БЫЛО: привязка=%s имя=%d хранилище=%dx%d полный=0x%X | СТАЛО: хранилище=%dx%d полный=0x%X%s",
            pRec, nField, nColorT, pParent, nW, nH, uColorRb, uDepthRb, uFbo,
            nAttachType == GL_RENDERBUFFER ? "rb" : (nAttachType == GL_NONE ? "нет" : "не-rb"),
            nAttachName, nDepthW, nDepthH, uStatusBefore,
            nDepthWAfter, nDepthHAfter, uStatusAfter,
            bFixed ? "  <<< ДОСОЗДАЛИ ГЛУБИНУ" : "");
    }

    // Состояние вернуть как было: движок сам восстанавливает FBO в конце, а мы
    // своим связыванием его перебили.
    s_pBindFbo(GL_FRAMEBUFFER, (unsigned)nPrevFbo);
}

typedef void (*RQTargetCreate_t)(char**);
static RQTargetCreate_t RQ_Command_rqTargetCreate_orig = nullptr;

void RQ_Command_rqTargetCreate_hook(char** pParam)
{
    // Запись цели берём ДО движка: он сам сдвигает указатель очереди на 8 и
    // дальше читает поля уже у себя.
    void* pRec = (pParam && *pParam) ? *(void**)(*pParam) : nullptr;

    if (RQ_Command_rqTargetCreate_orig)
        RQ_Command_rqTargetCreate_orig(pParam);

    TargetDepthCheck(pRec);
}

void (*TidyUpModelInfo2_orig)(CEntityGTA* pEntity, bool bForce);

void TidyUpModelInfo2_hook(CEntityGTA* pEntity, bool bForce)
{
    if (!pEntity || (uintptr_t)pEntity < 0x1000)
    {
        return; // If the entity is invalid, do nothing.
    }
    TidyUpModelInfo2_orig(pEntity, bForce);
}

int (*CTextureDatabaseRuntime__GetEntry)(TextureDatabaseRuntime *a1,const char *name, bool *hasSibling);
int CTextureDatabaseRuntime__GetEntry_hook(TextureDatabaseRuntime *a1, const char *name, bool *hasSibling)
{
    int result; // r0

    if (a1)
        result = CTextureDatabaseRuntime__GetEntry(a1, name, hasSibling);
    else
        result = -1;
    return result;
}
void InstallCrashFixHooks()
{
    // some crashfixes
    CHook::InstallPLT(g_libGTASA + 0x845C20, &CCustomRoadsignMgr_RenderRoadsignAtomic_hook, &CCustomRoadsignMgr_RenderRoadsignAtomic);
    CHook::InstallPLT(g_libGTASA + 0x83F7F0, &_RwTextureDestroy_hook, &_RwTextureDestroy);
    //CHook::InlineHook("ZN4CPed14UpdatePositionEv", (uintptr_t)CPed_UpdatePosition_hook, (uintptr_t*)&CPed_UpdatePosition);
    CHook::InstallPLT(g_libGTASA + 0x845D08, &RwFrameAddChild_hook, &RwFrameAddChild);
    //GlossPltHook(g_libGTASA,"_Z20RpClumpForAllAtomicsP7RpClumpPFP8RpAtomicS2_PvES3__ptr", &CTextureDatabaseRuntime__GetEntry_hook, &CTextureDatabaseRuntime__GetEntry,NULL);


    //CHook::InlineHook(g_libGTASA + 0x38BCF8, (uintptr_t)CustomPipeRenderCB_hook, (uintptr_t*)&CustomPipeRenderCB);

    CHook::InstallPLT(g_libGTASA + 0x848CD0, &rpMaterialListDeinitialize_hook, &rpMaterialListDeinitialize);
    //CHook::InstallPLT(g_libGTASA + (VER_x32 ? 0x6778A8:0x84D188), (uintptr_t)rxOpenGLDefaultAllInOneRenderCB_hook, (uintptr_t*)&rxOpenGLDefaultAllInOneRenderCB);
    //CHook::InstallPLT(g_libGTASA + (VER_x32 ? 0x677CAC:0x84D988), (uintptr_t)CustomPipeRenderCB_hook, (uintptr_t*)&CustomPipeRenderCB);
    CHook::InlineHook("_ZN9EmuShader6SelectEb", &EmuShader_Select_hook, &EmuShader_Select);
    CHook::InlineHook("_Z19emu_SkinSetMatricesPfi", &emu_SkinSetMatrices_hook, &emu_SkinSetMatrices);
    // b242: кольцо стадирования — четыре функции, которые пишут таблицу атрибутов.
    CHook::InlineHook("_Z15emu_ArraysResetv", &emu_ArraysReset_hook, &emu_ArraysReset);
    CHook::InlineHook("_Z16emu_ArraysVertexPvjjj", &emu_ArraysVertex_hook, &emu_ArraysVertex);
    CHook::InlineHook("_Z22emu_ArraysVertexAttribjijhi", &emu_ArraysVertexAttrib_hook, &emu_ArraysVertexAttrib);
    CHook::InlineHook("_Z15emu_ArraysStorehh", &emu_ArraysStore_hook, &emu_ArraysStore);
    // b275: единственная точка, где раскладка вершин отрисовки применяется —
    // ArrayState::Draw (символ не экспортирован, поэтому хук по адресу).
    CHook::InlineHook(g_libGTASA + 0x73b4dc, &ArrayState_Draw_hook, &ArrayState_Draw_orig);
    // b412: чей буфер сейчас читается — аргумент RpGeometry* native-чтения
    // (_rpGeometryNativeRead @0x740ff8). Нужен только прибору [NATW], чтобы
    // привязать строку к модели через geom= из [OBJGEOM]. Символа в таблице
    // экспорта нет — хук по адресу.
    CHook::InlineHook(g_libGTASA + 0x740ff8, &rpGeometryNativeRead_hook, &rpGeometryNativeRead_orig);
    // b382/b383: хук рисовальщика (_rxOpenGLDefaultAllInOneRenderCB @0x743c88)
    // здесь НЕ ставится: он уже занят краш-фиксом ниже по файлу
    // (rxOpenGLDefaultAllInOneRenderCB_hook, по имени символа) — shadowhook
    // отказывает на занятом адресе, отчего b382 и получил «встал=0». Прибор
    // [DRW] b383 встроен прямо в тот хук; проверка установки — там же.
    // b276: пед рисуется ИНДЕКСНЫМ путём — эта заглушка уходит в
    // ArrayState::DrawWithIndex (0x73b5e8), без неё [ASTATE] молчит.
    CHook::InlineHook("_Z28emu_ArraysDrawStoredSeparateyyjjj", &emu_ArraysDrawStoredSeparate_hook, &emu_ArraysDrawStoredSeparate_orig);
    CHook::InlineHook("_Z24emu_SetSecondVertexColorhf", &emu_SetSecondVertexColor_hook, &emu_SetSecondVertexColor);
    // (AtomicDefaultRenderCallBack уже перехвачен ниже — второй хук на ту же
    // функцию ставить нельзя, поэтому замер b238 сидит внутри существующего.)

    CHook::InlineHook("_ZN12CAnimManager19UncompressAnimationEP19CAnimBlendHierarchy", &CAnimManager_UncompressAnimation_hook,&CAnimManager_UncompressAnimation);

    //more crashfix
    CHook::InlineHook(g_libGTASA + 0x496798, &TidyUpModelInfo2_hook, &TidyUpModelInfo2_orig);

    // b286: единственная точка, где цель получает renderbuffer'ы и FBO, — и там же
    // живой GL (обработчик очереди исполняется в рендер-потоке). Поэтому и замер
    // глубины цели снимка, и её починка стоят здесь, а не в коде снимка (b285
    // показал, что оттуда GL недоступен).
    CHook::InlineHook(g_libGTASA + 0x794448, &RQ_Command_rqTargetCreate_hook, &RQ_Command_rqTargetCreate_orig);
    // b447: слот кастомных коллизий (25252) не должен выгружаться: иначе
    // CStreaming::Update → LoadCollision → RemoveModel снимает его, наш Ensure
    // просит заново, и движок каждый раз заново разбирает .col (3.3 МБ) на
    // игровом потоке — отсюда просадки 60→20 к/с. Хук ставится ДО инициализации
    // игры, чтобы и стартовый LoadAllCollision не снял слот.
    extern void InstallSampColRemoveModelHook();
    InstallSampColRemoveModelHook();
    // b458: безопасная замена CColModel::RemoveCollisionVolumes через Redirect
    // (прямой прыжок на входе, без трамплина — пролог с CBZ). Каждый указатель
    // проверяется; битый обнуляется вместо free (лечение вылета в мэрии).
    extern void InstallColModelRemoveVolumesHook();
    InstallColModelRemoveVolumesHook();
    // b463: безопасные общие хелперы (деструктор модели ходит мимо замены выше).
    extern void InstallCollisionDataGuards();
    InstallCollisionDataGuards();
    // b459: лог удалений текстур (диагностика драйверного glDeleteTextures).
    extern void InstallTextureDeleteLogHook();
    InstallTextureDeleteLogHook();
    // b462: сторож зависаний GameThread.
    extern void StartSampWatchdog();
    StartSampWatchdog();


}
void InitGui();
bool (*CGame__InitialiseRenderWare)();
bool CGame__InitialiseRenderWare_hook() {
    Log("Loading SAMP texture database..");
    CGame__InitialiseRenderWare();

    TextureDatabaseRuntime::Load("samp", false, TextureDatabaseFormat::DF_Default);

    InitGui();
    return true;
}
void InstallUrezHooks()
{
    CHook::UnFuck(g_libGTASA + 0x24E4C4);
    *(char*)(g_libGTASA + 0x24E4C4 + 12) = 'd';
    *(char*)(g_libGTASA + 0x24E4C4 + 13) = 'x';
    *(char*)(g_libGTASA + 0x24E4C4 + 14) = 't';

    CHook::UnFuck(g_libGTASA + 0x246D17);
    *(char*)(g_libGTASA + 0x246D17 + 12) = 'd';
    *(char*)(g_libGTASA + 0x246D17+ 13) = 'x';
    *(char*)(g_libGTASA + 0x246D17 + 14) = 't';
}
void InstallSpecialHooks()
{
    InjectHooks();

   InstallUrezHooks();

    CHook::InlineHook("_ZN5CGame20InitialiseRenderWareEv", &CGame__InitialiseRenderWare_hook, &CGame__InitialiseRenderWare);
    CHook::InstallPLT(g_libGTASA + 0x83DE90, &StartGameScreen__OnNewGameCheck_hook, &StartGameScreen__OnNewGameCheck);
    CHook::InlineHook("_Z10NvUtilInitv", &NvUtilInit_hook, &NvUtilInit);

    CHook::RET("_ZN12CCutsceneMgr16LoadCutsceneDataEPKc"); // LoadCutsceneData
    CHook::RET("_ZN12CCutsceneMgr10InitialiseEv");			// CCutsceneMgr::Initialise

    CHook::Redirect(g_libGTASA+0x7D624C, &NvFOpen);

    CHook::InlineHook("_ZN14MainMenuScreen6UpdateEf", &MainMenuScreen__Update_hook, &MainMenuScreen__Update);

    CHook::RET("_ZN4CPed31RemoveWeaponWhenEnteringVehicleEi"); // CPed::RemoveWeaponWhenEnteringVehicle

    //CHook::InstallPLT(g_libGTASA + (VER_x32 ? 0x6701D4 : 0x840708), &RLEDecompress_hook, &RLEDecompress);

    // CHook::InlineHook("_Z11OS_FileReadPvS_i", &OS_FileRead_hook, &OS_FileRead);

    // Краш SIGSEGV fault 0x40 на кастомных моделях (текстура без растра в материале):
    // хук чистит такие материалы до рендера движка (см. rxOpenGLDefaultAllInOneRenderCB_hook)
    CHook::InlineHook("_Z32_rxOpenGLDefaultAllInOneRenderCBP10RwResEntryPvhj", &rxOpenGLDefaultAllInOneRenderCB_hook, &rxOpenGLDefaultAllInOneRenderCB);
    // b383: проверка установки — именно здесь, где хук и ставится (в b382 эта
    // строка стояла в другом установщике, до этой, и печатала ложный «встал=0»).
    // Внутри этого хука теперь живёт прибор рисовальщика [DRW] (ключ objwatch).
    Log("[DRW] b383: хук рисовальщика (краш-фикс по имени) встал=%d, модель под наблюдением=%d",
        (int)(rxOpenGLDefaultAllInOneRenderCB != nullptr), g_fxFlags.objwatch);
    // b250: хуки на реализации ArrayState::Draw / DrawWithIndex, поставленные
    // здесь в b249, СНЯТЫ — они валили игру на старте (разбор — в комментарии
    // у места их объявления выше).
    //CHook::InlineHook("_ZN25CCustomBuildingDNPipeline18CustomPipeRenderCBEP10RwResEntryPvhj", &CCustomBuildingDNPipeline__CustomPipeRenderCB_hook, &CCustomBuildingDNPipeline__CustomPipeRenderCB);

    CHook::InlineHook("_Z27AtomicDefaultRenderCallBackP8RpAtomic", &AtomicDefaultRenderCallBack_hook, &AtomicDefaultRenderCallBack_orig);
    CHook::InlineHook("_ZN18CVisibilityPlugins12RenderEntityEPvf", &CVisibilityPlugins_RenderEntity_hook, &CVisibilityPlugins_RenderEntity_orig);
    // b518: окклюзия выключена — объекты не пропадают на угле камеры (см. комментарий у хука).
    CEntity_IsEntityOccluded_orig = nullptr;
    CHook::InlineHook("_ZN7CEntity16IsEntityOccludedEv", &CEntity_IsEntityOccluded_hook, &CEntity_IsEntityOccluded_orig);
    Log("[OCC] b518: CEntity::IsEntityOccluded %s", CEntity_IsEntityOccluded_orig ? "hooked -> всегда 0 (окклюзия выкл)" : "НЕ встал");
    CHook::InstallPLT(g_libGTASA+0x846B00, &CPlaceable_InitMatrixArray_hook, &CPlaceable_InitMatrixArray);

}
RwFrame * (*CClumpModelInfo__GetFrameFromId)(RpClump * a1, int32 a2);
RwFrame * CClumpModelInfo__GetFrameFromId_hook(RpClump * a1, int32 a2)
{

    uintptr_t dwRetAddr = 0;
    GET_LR(dwRetAddr);

    if(!CClumpModelInfo__GetFrameFromId(a1, a2))
    {
        if(dwRetAddr > 0x6E4248)
        {
            if(dwRetAddr == 0x6E427C || dwRetAddr ==0x6E42B0)
                return CClumpModelInfo__GetFrameFromId(a1, a2);
        }
        else if(dwRetAddr == 0x53513C|| dwRetAddr == 0x5342FC)
            return CClumpModelInfo__GetFrameFromId(a1, a2);

        RwFrame * address = CClumpModelInfo__GetFrameFromId(a1, 2);
        if(!address)
        {
            for(int i = 3; i < 39; ++i)
            {

                RwFrame *  address = CClumpModelInfo__GetFrameFromId(a1, i);
                if(address) return address;
            }
        }

        return 0;
    }

    return CClumpModelInfo__GetFrameFromId(a1, a2);
}

uintptr (*CAudioEngine__Service)(uintptr_t a1);
uintptr CAudioEngine__Service_hook(uintptr_t a1)
{

    if(!a1) return 0;
    return CAudioEngine__Service(a1);
}
uintptr (*CAEVehicleAudioEntity__GetAccelAndBrake)(uintptr * a1, uintptr  *  a2);
uintptr CAEVehicleAudioEntity__GetAccelAndBrake_hook(uintptr  *  a1, uintptr *  a2)
{
    if(!a1 || !a2) return 0;
    return CAEVehicleAudioEntity__GetAccelAndBrake(a1, a2);
}

int (*GetMeshPriority)(RpMesh const* rpMesh);
int GetMeshPriority_hook(RpMesh const* rpMesh)
{
    if(rpMesh)
    {
        RpMaterial* rpMeshMat = rpMesh->material;
        if(rpMeshMat)
        {
            if(rpMeshMat->texture)
            {
                if(!rpMeshMat->texture->raster)
                    return 0;
            }
        }
    }

    return GetMeshPriority(rpMesh);
}
int (*CUpsideDownCarCheck__IsCarUpsideDown)(int thiz, uintptr_t a2);
int CUpsideDownCarCheck__IsCarUpsideDown_hook(int thiz, uintptr_t a2)
{
    if(*(uintptr_t*)(a2 + 18))
        return CUpsideDownCarCheck__IsCarUpsideDown(thiz, a2);

    return 0;
}
// ============================================================================
// b343: ЖИВОЙ ПУЛЬТ ЭФФЕКТОВ (A/B на телефоне без пересборки).
// Зачем: у мэрии (взгляд вдоль улицы) fps 23 — надо по одному выключать
// тяжёлые подсистемы рендера и мерить fps/gpubusy, не собирая APK на каждый
// тест. Файл /storage/emulated/0/GTA/SAMP/fx.ini (секция [fx];
// 1 = включено — поведение как раньше, 0 = срезать). Перечитывается раз в
// секунду: можно переключать прямо на ходу, игрок стоит на месте.
// Все хуки — тонкие обёртки: выключено → сразу return, включено → оригинал.
// ВАЖНО: struct FxFlags и g_fxFlags объявлены ВЫШЕ (перед хуком видимости) —
// флаг world проверяется прямо в SetupMapEntityVisibility_hook.
// ============================================================================

// b355 (11.10.2026): РАЗРЕШЕНИЕ 3D — главный GPU-рычаг, найден в движке (IDA):
// Idle @0x498E90 КАЖДЫЙ КАДР читает dword_8A76C0 (это и есть MOB_RES из настроек)
// и считает: w = (ScreenW-640)*RES/100 + 640, h = ScreenH*w/ScreenW, оба &~3,
// затем emu_SetAltRenderTarget(w,h) @0x73a014 — мир рисуется в буфер МЕНЬШЕГО
// размера и растягивается на экран, а UI/чат/текстдравы после flush — НАТИВНО.
// Значит: пишем в 0x8A76C0 на ходу → разрешение меняется без перезахода.
// Для сравнения: sampunity рисует игру в 438x960 BGR_565 (16 бит!) и растягивает
// композитором — у нас тот же приём, но UI остаётся чётким.
// res: -1 = не трогать (как в настройках игрока), 0..100 = движковый масштаб
// (0 → ширина 640 из 1080, это -63% пикселей; 100 → нативно).
// b358: инициализатор ПЕРЕПИСАН ПОЛНОСТЬЮ — прежний список был сдвинут (25 bool,
// затем 0.0f, 256, 1, -1 ложились на world/cut1/cut2/cut3, а rqbatch/rqperf/res
// оставались нулями: res=0 = принудительно мыльная картинка, если fx.ini нет).
// Теперь значения совпадают с умолчаниями FxFlags_Load (для случая без fx.ini).
// b499: ПРИБОР ПЛАВНОСТИ ПАССАЖИРА (fx.ini pasdbg=1). Живёт отдельной статикой,
// а не полем FxFlags: у структуры позиционный инициализатор, новое поле сдвигает
// весь список (та же ловушка, что у objlightskip).
int g_nPasDbg = 0;
// b499: A/B для пассажира (живые, по умолчанию всё как сейчас = 1).
int g_nPasRot = 4;   // b503: РАБОЧЕЕ УМОЛЧАНИЕ — 4.
                     // 0 = не крутить машину пассажира покадровым slerp (UpdateVehicleRotation)
                     // 1 = старое поведение (slerp 0.75 = 25% к цели за кадр)
                     // 2 = ОГРАНИЧЕНИЕ ШАГА: не больше pasdeg градусов за кадр
                     // 3 = b500: интерполяция по приходу пакетов (на пачках пакетов
                     //     всё равно проскакивает — оставлено для A/B)
                     // 4 = b501/b503: сглаживание по времени, не зависит от FPS и от
                     //     пачек пакетов: доля за кадр = 1 - exp(-dt/tau), tau=150 мс.
                     //     Замер: пик поворота пассажира 2.4-3.8°/кадр против 1.7-2.9°
                     //     у водителя (до лечения было 8-15°).
int g_nPasVel = 1;   // 0 = не ставить скорость пакета напрямую (SetVelocity в UpdateInCarMatrixAndSpeed)
int g_nPasPos = 1;   // 0 = не применять позиционную коррекцию синка (UpdateInCarTargetPosition)
int g_nPasDeg = 3;   // b499: предел поворота за кадр, градусы (для pasrot=2)
int g_nPasTau = 150; // b503: постоянная времени сглаживания поворота, мс (pasrot=4).
                     // Игрок выбрал «мягче»: 150 мс вместо 100 (ещё плавнее, поворот
                     // чуть позже доворачивает).

FxFlags g_fxFlags = { true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, 0.0f /*world*/, 80.0f, 160.0f, 280.0f /*cut1..3*/, 120.0f, 0.0f, 0.0f /*mapcut1..3*/, 256, 0, -1 /*rqbatch,rqperf,res*/, 1, 0 /*b358: mqskip,mqperf*/, 0, 0, 1 /*b359-b363: rqwperf,rqsleep,rqlockfree (b363: 1 = рабочий режим — замер мэрия 27.4→59.9 к/с)*/, 1 /*b371: rqourlock=1 — наш слой держит настоящий замок*/, 1 /*b372: rqresetgate=1 — ворота сброса кольца*/, 0, 0 /*b497: flkdbg=0 (прибор ВЫКЛ по умолчанию — игрок принимал красный квадрат за дефект; включать только для опытов), flkfix=0 (лечение выключено)*/, 0, 0 /*b368: flkdup=0 (двойной рисунок выкл), flkblue=0 (синяя заливка выкл)*/, 0 /*b369: flkchunk=0 (куски выключены — как было)*/, 1 /*b374: objlightfix=1 — лечение света N=0+L=1 вне зоны мэрии ВКЛ*/, 0 /*b375: objpaint=0 — зелёная покраска ВЫКЛ (диагностика по требованию)*/, 0 /*b376: objhide=0 — срез по классу ВЫКЛ*/, 1 /*b377: objfixall=1 — добивка лечения на клумпы ВКЛ*/, 0, 0 /*b378/b379 умолчания: objhidemodel=0, objprobe=0*/, 0 /*b380: objmatforce=0 — белый материал ВЫКЛ (диагностика)*/, 0, 0 /*b381: objmatalpha=0, objmatalphaval=0 — принудительная альфа ВЫКЛ*/, 0 /*b513: objwatch=0 — прибор [DRW] выключен по умолчанию (было 2691, плита тюрьмы; включать ключом при опытах)*/, "" /*b384: drwtex — подстрока имени текстуры, ""=все*/, -1 /*b384: drwrgb — цвет не трогать*/, -1 /*b384: drwalpha — альфу не трогать*/, 0 /*b385: drwlitoff=0 — свет не снимать*/, "" /*b385: drwtex2 — текстуру не подменять*/, 0 /*b386: drwcoef=0 — коэффициенты материала не трогать*/, 2 /*b387: objmatcolor=2 — цвет серверных материалов: RGB=0-заглушки пропускать*/, 0 /*b389: maplightfix=0 — ВЫКЛ до проверки статичной карты (A/B: включим, когда игрок в тюрьме, и сравним кадр)*/, 0 /*b390: objn1unlit=0 — ОПРОВЕРГНУТО 23.10: снятие света у N=1 P=0 даёт ЧЁРНЫЙ unlit-путь (нет массива prelit) — лавка и объект у стены почернели; оставлено ключом для A/B*/, 0 /*b391: n1amb=0 — усиление ambient у N=1 P=0 выключено до живого замера*/, 0 /*b391: drwn1=0 — прибор по классу N=1 P=0 выключен*/, 1 /*b392: n1prelit=1 — белый prelit у N=1 P=0 ВНЕ КАРТЫ (подтверждено 24.10: стены тюрем LSPD/LVPD)*/, 0 /*drwn1pad*/, 0 /*b401: drwblk=0*/, 1 /*b404: l0prelit=1 — L=0 P=0 не-native в зоне мэрии/вне карты*/, 0 /*b406: natwhite=0 — проба белых цветов native выкл (лавка LVPD 2119 ещё не подтверждена)*/, 1 /*b496: uiearly=1 — ДВОЙНАЯ отрисовка слоя (рано + поздно): ранняя копия гарантирует кадр, поздняя — укладку поверх текстдравов. Лечит пропажу слоя на кадр (b493 опыт: 0 пропаж)*/, 0 /*b494: uiend=0 — слой в DoRWStuffEndOfFrame (опыт, не включать: хук по имени не встал)*/ };  // b343-b414 (объявление — выше)

// b374: ключ objlightfix нужен МОДУЛЮ util.cpp — ObjMatWhitenDarkPreLit зовётся
// на каждый объект кадра, а g_fxFlags — деталь этого файла. Чтение одного int.
bool FxObjLightFix()
{
    return g_fxFlags.objlightfix != 0;
}

// b390: ключ objn1unlit — util.cpp снимает флаг света у серверных объектов
// с нормалями (N=1) и без prelit (P=0): в custom-мапах вне обычной карты свет
// там практически нулевой, и стена рисуется сплошной чёрной.
bool FxObjN1Unlit()
{
    return g_fxFlags.objn1unlit != 0;
}

// b419: ключ objlightskip — модели, которые НЕ трогаем световыми фиксами вовсе
// (список через запятую в fx.ini, умолчание "19172"). Разбор кэшируется: список
// меняется только вместе с перечитыванием fx.ini, поэтому сравниваем указатель
// на строку и пересобираем массив чисел при изменении.
static char s_szLightSkip[64] = "19172";
static int  s_aLightSkip[16];
static int  s_nLightSkip = 0;
static const char* s_pLightSkipSrc = nullptr;

bool FxObjLightSkip(int iModel)
{
    if (s_szLightSkip[0] == 0) return false;
    if (s_pLightSkipSrc != s_szLightSkip)
    {
        s_pLightSkipSrc = s_szLightSkip;
        s_nLightSkip = 0;
        const char* p = s_szLightSkip;
        while (*p && s_nLightSkip < 16)
        {
            while (*p == ' ' || *p == ',') p++;
            if (!*p) break;
            char* pEnd = nullptr;
            long v = strtol(p, &pEnd, 10);
            if (pEnd == p) { p++; continue; }   // не число — пропускаем символ
            s_aLightSkip[s_nLightSkip++] = (int)v;
            p = pEnd;
        }
    }
    for (int i = 0; i < s_nLightSkip; i++)
        if (s_aLightSkip[i] == iModel) return true;
    return false;
}

// b392: ключ n1prelit — util.cpp даёт геометрии N=1 P=0 белый prelit-массив и
// уводит её в unlit-путь (текстура как есть) — чёрные стены custom-мапов.
// b394: значения: 0 = выкл, 1 = только ВНЕ обычной карты (z>=1000 / z<=-300 /
// |x|,|y|>=3500 — там движковый свет вырождается), 2 = везде (опыт).
int FxObjN1PrelitLevel()
{
    return g_fxFlags.n1prelit;
}

bool FxObjN1Prelit()
{
    return g_fxFlags.n1prelit != 0;
}

// b404: ключ l0prelit — util.cpp даёт белый prelit геометрии L=0 P=0 (не-native)
// в зоне мэрии или вне обычной карты: движок для неё ставит rwOpenGLOpaqueBlack,
// и наши ветки её не покрывали (см. шапку ObjMatWhitenDarkPreLit).
bool FxObjL0Prelit()
{
    return g_fxFlags.l0prelit != 0;
}

// b375: ключ objpaint — util.cpp красит prelit класса pre в зелёный (диагностика).
bool FxObjPaint()
{
    return g_fxFlags.objpaint != 0;
}

// b376: ключ objhide — util.cpp помнит родной класс геометрии для среза по классу.
bool FxObjHide()
{
    return g_fxFlags.objhide != 0;
}

// b387: режим цвета серверных материалов (0=aLyn/не красить, 1=всё как было,
// 2=пропускать RGB=0-заглушки). Читается из util.cpp (ObjectMaterialCallBack).
int FxObjMatColor();
int FxObjMatColor()
{
    return g_fxFlags.objmatcolor;
}

// b377: ключ objfixall — добивка лечения на все атомики кадра объекта (клумпы).
bool FxObjFixAll()
{
    return g_fxFlags.objfixall != 0;
}

// b481: переключатель принудительной догрузки текстур (фикс b418).
// tdbforce=0 отключает GetEntry+LoadFullTexture в CUtil::LoadTextureFromDB —
// A/B-проверка, не провоцирует ли именно она CHECK кучи при RPC 84
// (SetObjectMaterial). По умолчанию 1 — поведение как было.
bool g_tdbForceLoad = true;

void FxFlags_Load()
{
    INIReader reader("/storage/emulated/0/GTA/SAMP/fx.ini");
    if (reader.ParseError() < 0) {
        static bool s_bLogged = false;
        if (!s_bLogged) { s_bLogged = true; Log("[FX] fx.ini нет — все эффекты ВКЛ (как обычно)"); }
        return;
    }
    FxFlags old = g_fxFlags;
    g_tdbForceLoad       = reader.GetBoolean("fx", "tdbforce",   true);
    g_fxFlags.effects    = reader.GetBoolean("fx", "effects",    true);
    g_fxFlags.coronas    = reader.GetBoolean("fx", "coronas",    true);
    g_fxFlags.coronarefl = reader.GetBoolean("fx", "coronarefl", true);
    g_fxFlags.rain       = reader.GetBoolean("fx", "rain",       true);
    g_fxFlags.water      = reader.GetBoolean("fx", "water",      true);
    g_fxFlags.particles  = reader.GetBoolean("fx", "particles",  true);
    g_fxFlags.postfx     = reader.GetBoolean("fx", "postfx",     true);
    g_fxFlags.mirrors    = reader.GetBoolean("fx", "mirrors",    true);
    g_fxFlags.rtshadow   = reader.GetBoolean("fx", "rtshadow",   true);
    g_fxFlags.mblur      = reader.GetBoolean("fx", "mblur",      true);
    g_fxFlags.renders    = reader.GetBoolean("fx", "renders",    true);
    g_fxFlags.atomic     = reader.GetBoolean("fx", "atomic",     true);
    g_fxFlags.sector     = reader.GetBoolean("fx", "sector",     true);
    g_fxFlags.clouds     = reader.GetBoolean("fx", "clouds",     true);
    g_fxFlags.skypolys   = reader.GetBoolean("fx", "skypolys",   true);
    g_fxFlags.fog        = reader.GetBoolean("fx", "fog",        true);
    g_fxFlags.blights    = reader.GetBoolean("fx", "blights",    true);
    g_fxFlags.carshadow  = reader.GetBoolean("fx", "carshadow",  true);
    g_fxFlags.partadd    = reader.GetBoolean("fx", "partadd",    true);
    g_fxFlags.bottom     = reader.GetBoolean("fx", "bottom",     true);
    g_fxFlags.shadrt     = reader.GetBoolean("fx", "shadrt",     true);
    g_fxFlags.plant      = reader.GetBoolean("fx", "plant",      true);
    g_fxFlags.carshfx    = reader.GetBoolean("fx", "carshfx",    true);
    g_fxFlags.breakm     = reader.GetBoolean("fx", "breakm",     true);
    g_fxFlags.mothings   = reader.GetBoolean("fx", "mothings",   true);
    g_fxFlags.world      = (float)reader.GetReal("fx", "world",  0.0);
    g_fxFlags.cut1       = (float)reader.GetReal("fx", "cut1",    80.0);
    g_fxFlags.cut2       = (float)reader.GetReal("fx", "cut2",   160.0);
    g_fxFlags.cut3       = (float)reader.GetReal("fx", "cut3",   280.0);
    g_fxFlags.mapcut1    = (float)reader.GetReal("fx", "mapcut1", 120.0);
    g_fxFlags.mapcut2    = (float)reader.GetReal("fx", "mapcut2",   0.0);
    g_fxFlags.mapcut3    = (float)reader.GetReal("fx", "mapcut3",   0.0);
    g_fxFlags.rqbatch    = (int)reader.GetInteger("fx", "rqbatch", 256);
    g_fxFlags.rqperf     = (int)reader.GetInteger("fx", "rqperf", 0);   // b575: в релизе обёртки СНЯТЫ (0 = нулевая цена); 1 — только для замеров
    g_fxFlags.res        = (int)reader.GetInteger("fx", "res", -1);
    g_fxFlags.mqskip     = (int)reader.GetInteger("fx", "mqskip", 1);   // b358
    g_fxFlags.mqperf     = (int)reader.GetInteger("fx", "mqperf", 0);   // b358
    g_fxFlags.rqwperf    = (int)reader.GetInteger("fx", "rqwperf", 0);  // b359
    g_fxFlags.rqsleep    = (int)reader.GetInteger("fx", "rqsleep", 0);  // b359
    g_fxFlags.rqlockfree = (int)reader.GetInteger("fx", "rqlockfree", 1); // b362/b363: 1 = умолчание (мэрия 27.4→59.9 к/с); 0 — только для A/B
    g_fxFlags.rqourlock  = (int)reader.GetInteger("fx", "rqourlock", 1);  // b371: 1 = наш слой берёт настоящий замок (лечение мерцания); 0 = A/B
    g_fxFlags.rqresetgate= (int)reader.GetInteger("fx", "rqresetgate", 1); // b372: 1 = ворота сброса кольца (лечение чёрных текстур); 0 = A/B
    g_fxFlags.flkdbg     = (int)reader.GetInteger("fx", "flkdbg", 0);     // b497: прибор мерцания слоя ВЫКЛ по умолчанию (красный квадрат — не дефект)
    g_fxFlags.flkfix     = (int)reader.GetInteger("fx", "flkfix", 0);     // b365: лечение (0/1/2)
    g_fxFlags.flkdup     = (int)reader.GetInteger("fx", "flkdup", 0);     // b368: двойной рисунок слоя за кадр
    g_fxFlags.flkblue    = (int)reader.GetInteger("fx", "flkblue", 0);    // b368: синяя заливка слоя (проверка b367)
    g_fxFlags.flkchunk   = (int)reader.GetInteger("fx", "flkchunk", 0);   // b369: резать наш слой на куски по N вершин (0 = выкл)
    g_fxFlags.objlightfix= (int)reader.GetInteger("fx", "objlightfix", 1); // b374: 1 = лечение света N=0+L=1 ВНЕ зоны мэрии (любая точка, любой сервер); 0 = как было
    // b419: СПИСОК ИСКЛЮЧЕНИЙ ДЛЯ ВСЕЙ ХИРУРГИИ СВЕТА (модели через запятую).
    // Живой случай 28.10: SAMPPicture1 (19172) — серверная «картина-флаг». В DFF
    // она задумана ОСВЕЩАЕМОЙ (fl=0x36 L=1 N=1 P=0), но z≈1502 = «вне карты», и
    // b392 давал ей белый prelit + снимал свет → объект уходил в unlit-путь и был
    // чёрным/невидимым (у sampunity он просто освещён и виден). Хранится статикой
    // этого файла (не в FxFlags — там позиционный инициализатор).
    {
        std::string sSkip = reader.Get("fx", "objlightskip", "19172");
        strncpy(s_szLightSkip, sSkip.c_str(), sizeof(s_szLightSkip) - 1);
        s_szLightSkip[sizeof(s_szLightSkip) - 1] = 0;
    }
    g_fxFlags.objpaint   = (int)reader.GetInteger("fx", "objpaint", 0);    // b375: 1 = красить prelit класса pre в ЗЕЛЁНЫЙ (диагностика «попал ли объект под лечение»)
    g_fxFlags.objhide    = (int)reader.GetInteger("fx", "objhide", 0);     // b376: 1..7 = не рисовать объекты этого КЛАССА геометрии (опознание чёрной стены)
    g_fxFlags.objfixall  = (int)reader.GetInteger("fx", "objfixall", 1);   // b377: 1 = лечить ВСЕ атомики кадра объекта (клумпы), 0 = только одиночные (как было)
    g_fxFlags.objhidemodel = (int)reader.GetInteger("fx", "objhidemodel", 0); // b378: >0 = не рисовать объекты этой модели (диагностика)
    g_fxFlags.objprobe   = (int)reader.GetInteger("fx", "objprobe", 0);    // b379: >0 = печатать [OBD] по объектам этой модели (диагностика)
    g_fxFlags.objmatforce= (int)reader.GetInteger("fx", "objmatforce", 0); // b380: >0 = принудительно белый непрозрачный материал объектов этой модели (диагностика 2691)
    g_fxFlags.objmatalpha = (int)reader.GetInteger("fx", "objmatalpha", 0);      // b381: >0 = принудительная альфа материала объектов этой модели (диагностика 2691)
    g_fxFlags.objmatalphaval = (int)reader.GetInteger("fx", "objmatalphaval", 0); // b381: значение альфы 0..255 для objmatalpha
    g_fxFlags.objwatch   = (int)reader.GetInteger("fx", "objwatch", 0);     // b382/b513: >0 = модель под наблюдением рисовальщика [DRW]; умолчание 0 (H4: прибор не работает без ключей)
    // b384: правка материала В МОМЕНТ ОТРИСОВКИ (там, где очередь уже дошла до
    // рисования и ObjectMaterialRestore не помеха). drwtex — подстрока имени
    // текстуры ("" = все материалы), drwrgb — 0xRRGGBB или -1, drwalpha — 0..255
    // или -1. Живёт только на время одной отрисовки.
    {
        std::string sDrwTex = reader.Get("fx", "drwtex", "");
        strncpy(g_fxFlags.drwtex, sDrwTex.c_str(), sizeof(g_fxFlags.drwtex) - 1);
        g_fxFlags.drwtex[sizeof(g_fxFlags.drwtex) - 1] = 0;
    }
    g_fxFlags.drwrgb     = (int)reader.GetInteger("fx", "drwrgb", -1);
    g_fxFlags.drwalpha   = (int)reader.GetInteger("fx", "drwalpha", -1);
    // b385: drwlitoff — снять свет на время отрисовки; drwtex2 — подменить
    // текстуру. Подменную текстуру грузим здесь (не в потоке очереди!) и только
    // когда имя сменилось — на отрисовке остаётся подстановка указателя.
    g_fxFlags.drwlitoff  = (int)reader.GetInteger("fx", "drwlitoff", 0);
    g_fxFlags.drwcoef    = (int)reader.GetInteger("fx", "drwcoef", 0);   // b386
    g_fxFlags.objmatcolor = (int)reader.GetInteger("fx", "objmatcolor", 2); // b387
    g_fxFlags.maplightfix = (int)reader.GetInteger("fx", "maplightfix", 0); // b389: 1 = снять свет с N=0 L=1 у статичной карты/интерьеров
    g_fxFlags.objn1unlit = (int)reader.GetInteger("fx", "objn1unlit", 0);   // b390: 1 = снять свет у серверных объектов N=1 P=0 (ОПРОВЕРГНУТ 23.10: unlit-путь без prelit = чёрный; умолчание 0)
    g_fxFlags.n1amb      = (int)reader.GetInteger("fx", "n1amb", 0);        // b391: усиление ambient-коэффициента у N=1 P=0 в процентах (0 = выкл)
    g_fxFlags.drwn1      = (int)reader.GetInteger("fx", "drwn1", 0);        // b391: прибор [DRW] по классу N=1 P=0
    g_fxFlags.n1prelit   = (int)reader.GetInteger("fx", "n1prelit", 1);     // b392: белый prelit + unlit у N=1 P=0 (b414: умолчание 1 — подтверждено живой игрой)
    g_fxFlags.drwblk     = (int)reader.GetInteger("fx", "drwblk", 0);       // b401: прибор [BLK] — инвентарь отрисовок (модель, a4, live, мат0, pl0)
    g_fxFlags.l0prelit   = (int)reader.GetInteger("fx", "l0prelit", 1);     // b404: белый prelit у L=0 P=0 (не-native) в зоне мэрии/вне карты (b414: умолчание 1)
    g_fxFlags.natwhite   = (int)reader.GetInteger("fx", "natwhite", 0);     // b406: 1/2 = белый цвет вершин у native (проба чёрной лавки)
    g_fxFlags.uiearly    = (int)reader.GetInteger("fx", "uiearly", 1);      // b496: 1 = ДВОЙНАЯ отрисовка слоя (лечение пропажи на кадр); 0 = только поздно, как было
    g_fxFlags.uiend      = (int)reader.GetInteger("fx", "uiend", 0);        // b494: 1 = слой в DoRWStuffEndOfFrame до показа
    {
        int nPasOld = g_nPasDbg;
        g_nPasDbg = (int)reader.GetInteger("fx", "pasdbg", 0);              // b499: прибор плавности пассажира [PAS]
        if (nPasOld != g_nPasDbg && g_nPasDbg)
            Log("[PAS] прибор плавности пассажира ВКЛ (pasdbg=1)");
    }
    {
        int nOldRot = g_nPasRot, nOldVel = g_nPasVel, nOldPos = g_nPasPos, nOldDeg = g_nPasDeg, nOldTau = g_nPasTau;
        g_nPasRot = (int)reader.GetInteger("fx", "pasrot", 4);   // b503: умолчание — 4 (плавный поворот пассажира)
        g_nPasVel = (int)reader.GetInteger("fx", "pasvel", 1);   // b499 A/B
        g_nPasPos = (int)reader.GetInteger("fx", "paspos", 1);   // b499 A/B
        g_nPasDeg = (int)reader.GetInteger("fx", "pasdeg", 3);   // b499: предел гр/кадр для pasrot=2
        g_nPasTau = (int)reader.GetInteger("fx", "pastau", 150); // b503: постоянная времени, мс (pasrot=4)
        if (nOldRot != g_nPasRot || nOldVel != g_nPasVel || nOldPos != g_nPasPos ||
            nOldDeg != g_nPasDeg || nOldTau != g_nPasTau)
            Log("[PAS] A/B: rot=%d vel=%d pos=%d deg=%d tau=%d",
                g_nPasRot, g_nPasVel, g_nPasPos, g_nPasDeg, g_nPasTau);
    }
    {
        std::string sTex2 = reader.Get("fx", "drwtex2", "");
        if (sTex2.size() > sizeof(g_fxFlags.drwtex2) - 1) sTex2.resize(sizeof(g_fxFlags.drwtex2) - 1);
        strncpy(g_fxFlags.drwtex2, sTex2.c_str(), sizeof(g_fxFlags.drwtex2) - 1);
        g_fxFlags.drwtex2[sizeof(g_fxFlags.drwtex2) - 1] = 0;
        if (strcmp(s_szDrwTex2Cur, g_fxFlags.drwtex2) != 0)
        {
            strncpy(s_szDrwTex2Cur, g_fxFlags.drwtex2, sizeof(s_szDrwTex2Cur) - 1);
            s_szDrwTex2Cur[sizeof(s_szDrwTex2Cur) - 1] = 0;
            s_pDrwTex2 = g_fxFlags.drwtex2[0] ? LoadTexture(g_fxFlags.drwtex2) : 0;
            Log("[DRW] b385: подменная текстура '%s' -> %p", g_fxFlags.drwtex2, (void*)s_pDrwTex2);

            // b387: ПРИБОР [TEXD] — что же реально лежит в текстуре. Вопрос
            // «чёрная плита от текстуры или от света» решается только здесь:
            // печатаем поля растра (RwTexture.raster@+0 -> RwRaster: cpPixels+8,
            // width+24, height+28, depth+32, stride+36, cType+44, cFlags+45,
            // cFormat+46) и первые 32 байта пикселей. Сравниваем 'grey-80-percent'
            // против 'SAMPWhite' (она на экране белая — эталон).
            if (s_pDrwTex2)
            {
                uintptr_t pRas = *(uintptr_t*)s_pDrwTex2;
                if (pRas)
                {
                    uint8_t* pPix = *(uint8_t**)(pRas + 8);
                    const int w = *(int*)(pRas + 24);
                    const int h = *(int*)(pRas + 28);
                    const int d = *(int*)(pRas + 32);
                    const int stride = *(int*)(pRas + 36);
                    Log("[TEXD] b387: '%s' текстура=%p растр=%p пиксели=%p %dx%d глуб=%d шаг=%d тип=%u флаги=%02X формат=%02X",
                        g_fxFlags.drwtex2, (void*)s_pDrwTex2, (void*)pRas, (void*)pPix, w, h, d, stride,
                        (unsigned)*(unsigned char*)(pRas + 44), (unsigned)*(unsigned char*)(pRas + 45),
                        (unsigned)*(unsigned char*)(pRas + 46));
                    if (pPix)
                    {
                        char szHex[3 * 32 + 1];
                        int nPos = 0;
                        for (int b = 0; b < 32; b++)
                            nPos += snprintf(szHex + nPos, sizeof(szHex) - nPos, "%02X ", (unsigned)pPix[b]);
                        Log("[TEXD] b387: пиксели[0..31]: %s", szHex);
                    }
                    else if (!s_nGlReady)
                        // b405: стартовый вызов (NvUtilInit) — GL-контекста ещё
                        // нет, блокировка невозможна. Читаем позже, на тике
                        // рендера (достаточно ещё раз тронуть fx.ini).
                        Log("[TEXD] b405: '%s' GL-поток ещё не рисовал — блокировку пропускаю", g_fxFlags.drwtex2);
                    else
                    {
                        // b405 (24.10.2026): РАСТР НЕ ЗАБЛОКИРОВАН — пиксели живут
                        // только в GL-памяти, и вопрос «текстура ЧЁРНАЯ по замыслу
                        // сервера или наша ошибка» без чтения пикселей не решить.
                        // Блокируем растр сами: движковый RwRasterLock (IDA 0x76bb84,
                        // символ _Z12RwRasterLockP8RwRasterhi; Unlock @0x76b538),
                        // режим READWRITE=3 — тогда драйвер обязан скачать данные
                        // (внутри _rwOpenGLRasterLock @0x774cf0 через emu_glReadPixels,
                        // ровно как в снимке иконки). Считаем средний цвет и альфу,
                        // сразу разблокируем — текстура снова живёт на устройстве.
                        typedef unsigned char* (*RasterLock_t)(void*, unsigned char, int);
                        typedef void (*RasterUnlock_t)(void*);
                        RasterLock_t pLock = (RasterLock_t)(g_libGTASA + 0x76bb84);
                        RasterUnlock_t pUnlock = (RasterUnlock_t)(g_libGTASA + 0x76b538);
                        Log("[TEXD] b405: '%s' пробую блокировку растра %p", g_fxFlags.drwtex2, (void*)pRas);
                        unsigned char* pPx = pLock((void*)pRas, 0, 3);
                        if (pPx)
                        {
                            const int bpp = (d == 32) ? 4 : ((d == 24) ? 3 : 4);
                            const int stepX = (w > 16) ? (w / 16) : 1;
                            const int stepY = (h > 16) ? (h / 16) : 1;
                            unsigned long long sr = 0, sg = 0, sb = 0, sa = 0;
                            int nSmp = 0, aMin = 255, aMax = 0;
                            for (int yy = 0; yy < h; yy += stepY)
                                for (int xx = 0; xx < w; xx += stepX)
                                {
                                    const unsigned char* q = pPx + yy * stride + xx * bpp;
                                    const unsigned bb = q[0], gg = q[1], rr = q[2];
                                    const unsigned aa = (bpp == 4) ? q[3] : 255;
                                    sr += rr; sg += gg; sb += bb; sa += aa;
                                    if ((int)aa < aMin) aMin = (int)aa;
                                    if ((int)aa > aMax) aMax = (int)aa;
                                    nSmp++;
                                }
                            if (nSmp > 0)
                                Log("[TEXD] b405: '%s' средний RGB=%d,%d,%d альфа=%d (мин %d макс %d, сэмплов %d)",
                                    g_fxFlags.drwtex2, (int)(sr / nSmp), (int)(sg / nSmp), (int)(sb / nSmp),
                                    (int)(sa / nSmp), aMin, aMax, nSmp);
                            else
                                Log("[TEXD] b405: '%s' блокировка ок, но сэмплов 0", g_fxFlags.drwtex2);
                        }
                        else
                            Log("[TEXD] b405: '%s' RwRasterLock вернул null — пиксели недоступны", g_fxFlags.drwtex2);
                        pUnlock((void*)pRas);
                    }
                }
                else Log("[TEXD] b387: у текстуры нет растра");
            }
        }
    }
    Log("[FX] effects=%d coronas=%d coronarefl=%d rain=%d water=%d particles=%d postfx=%d mirrors=%d rtshadow=%d mblur=%d clouds=%d skypolys=%d fog=%d blights=%d carshadow=%d partadd=%d bottom=%d shadrt=%d plant=%d carshfx=%d breakm=%d mothings=%d renders=%d atomic=%d sector=%d world=%.0f cut=%.0f/%.0f/%.0f mapcut=%.0f/%.0f/%.0f rqbatch=%d rqperf=%d res=%d mq=%d/%d rqw=%d/%d/%d/%d gate=%d objlf=%d opaint=%d ohide=%d ofixall=%d ohidem=%d oprobe=%d omatf=%d omalfa=%d/%d omcol=%d maplfix=%d n1unlit=%d n1amb=%d drwn1=%d n1pre=%d flk=%d/%d/%d/%d chunk=%d dbg=%d/%d/%d/%d",
        (int)g_fxFlags.effects, (int)g_fxFlags.coronas, (int)g_fxFlags.coronarefl,
        (int)g_fxFlags.rain, (int)g_fxFlags.water, (int)g_fxFlags.particles, (int)g_fxFlags.postfx,
        (int)g_fxFlags.mirrors, (int)g_fxFlags.rtshadow, (int)g_fxFlags.mblur,
        (int)g_fxFlags.clouds, (int)g_fxFlags.skypolys, (int)g_fxFlags.fog,
        (int)g_fxFlags.blights, (int)g_fxFlags.carshadow, (int)g_fxFlags.partadd,
        (int)g_fxFlags.bottom, (int)g_fxFlags.shadrt, (int)g_fxFlags.plant,
        (int)g_fxFlags.carshfx, (int)g_fxFlags.breakm, (int)g_fxFlags.mothings,
        (int)g_fxFlags.renders, (int)g_fxFlags.atomic, (int)g_fxFlags.sector,
        g_fxFlags.world, g_fxFlags.cut1, g_fxFlags.cut2, g_fxFlags.cut3,
        g_fxFlags.mapcut1, g_fxFlags.mapcut2, g_fxFlags.mapcut3,
        g_fxFlags.rqbatch, g_fxFlags.rqperf, g_fxFlags.res,
        g_fxFlags.mqskip, g_fxFlags.mqperf,
        g_fxFlags.rqwperf, g_fxFlags.rqsleep, g_fxFlags.rqlockfree, g_fxFlags.rqourlock,
        g_fxFlags.rqresetgate, (int)g_fxFlags.objlightfix, (int)g_fxFlags.objpaint, (int)g_fxFlags.objhide, (int)g_fxFlags.objfixall, g_fxFlags.objhidemodel, g_fxFlags.objprobe, g_fxFlags.objmatforce, g_fxFlags.objmatalpha, g_fxFlags.objmatalphaval, g_fxFlags.objmatcolor, g_fxFlags.maplightfix, g_fxFlags.objn1unlit, g_fxFlags.n1amb, g_fxFlags.drwn1, g_fxFlags.n1prelit,
        g_fxFlags.flkdbg, g_fxFlags.flkfix, g_fxFlags.flkdup, g_fxFlags.flkblue, g_fxFlags.flkchunk,
        *(int*)(g_libGTASA + 0x8A7760), *(int*)(g_libGTASA + 0x8A7698), *(int*)(g_libGTASA + 0x8A77B0), *(int*)(g_libGTASA + 0x8A76C0));
    if (old.effects != g_fxFlags.effects || old.coronas != g_fxFlags.coronas ||
        old.coronarefl != g_fxFlags.coronarefl || old.rain != g_fxFlags.rain ||
        old.water != g_fxFlags.water || old.particles != g_fxFlags.particles ||
        old.postfx != g_fxFlags.postfx || old.world != g_fxFlags.world ||
        old.cut1 != g_fxFlags.cut1 || old.cut2 != g_fxFlags.cut2 ||
        old.cut3 != g_fxFlags.cut3 || old.mapcut1 != g_fxFlags.mapcut1 ||
        old.mapcut2 != g_fxFlags.mapcut2 || old.mapcut3 != g_fxFlags.mapcut3 ||
        old.mirrors != g_fxFlags.mirrors || old.rtshadow != g_fxFlags.rtshadow ||
        old.mblur != g_fxFlags.mblur ||
        old.clouds != g_fxFlags.clouds || old.skypolys != g_fxFlags.skypolys ||
        old.fog != g_fxFlags.fog || old.blights != g_fxFlags.blights ||
        old.carshadow != g_fxFlags.carshadow || old.partadd != g_fxFlags.partadd ||
        old.bottom != g_fxFlags.bottom || old.shadrt != g_fxFlags.shadrt ||
        old.plant != g_fxFlags.plant || old.carshfx != g_fxFlags.carshfx ||
        old.breakm != g_fxFlags.breakm || old.mothings != g_fxFlags.mothings ||
        old.renders != g_fxFlags.renders || old.atomic != g_fxFlags.atomic ||
        old.sector != g_fxFlags.sector || old.rqbatch != g_fxFlags.rqbatch ||
        old.rqperf != g_fxFlags.rqperf || old.res != g_fxFlags.res ||
        old.mqskip != g_fxFlags.mqskip || old.mqperf != g_fxFlags.mqperf ||
        old.rqwperf != g_fxFlags.rqwperf || old.rqsleep != g_fxFlags.rqsleep ||
        old.rqlockfree != g_fxFlags.rqlockfree ||
        old.rqourlock != g_fxFlags.rqourlock ||
        old.rqresetgate != g_fxFlags.rqresetgate ||
        old.objlightfix != g_fxFlags.objlightfix ||
        old.objpaint != g_fxFlags.objpaint ||
        old.objhide != g_fxFlags.objhide ||
        old.objfixall != g_fxFlags.objfixall ||
        old.objhidemodel != g_fxFlags.objhidemodel ||
        old.objprobe != g_fxFlags.objprobe ||
        old.objmatforce != g_fxFlags.objmatforce ||
        old.objmatalpha != g_fxFlags.objmatalpha ||
        old.objmatalphaval != g_fxFlags.objmatalphaval ||
        old.flkdbg != g_fxFlags.flkdbg || old.flkfix != g_fxFlags.flkfix ||
        old.flkdup != g_fxFlags.flkdup || old.flkblue != g_fxFlags.flkblue ||
        old.flkchunk != g_fxFlags.flkchunk ||
        old.drwblk != g_fxFlags.drwblk ||
        old.l0prelit != g_fxFlags.l0prelit)
        Log("[FX] ИЗМЕНЕНО на ходу");
}

void FxFlags_Tick()
{
    static uint64_t s_nLastMs = 0;
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t nNowMs = (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
    // b368: тик ускорен с 1 с до 250 мс — прибор [FLKB] должен видеть провал
    // одной команды (16 мс), а на секундном окне он тонет в шуме.
    if (nNowMs - s_nLastMs < 250) return;
    s_nLastMs = nNowMs;
    // b365: ключи прибора мерцания читаем КАЖДЫЙ тик (а не в FxFlags_Load) —
    // так они работают и когда fx.ini нет вовсе (умолчания структуры).
    g_flkDbgOn = g_fxFlags.flkdbg;
    g_flkFixMode = g_fxFlags.flkfix;
    g_flkDup = g_fxFlags.flkdup;      // b368: двойной рисунок нашего слоя за кадр
    g_flkBlue = g_fxFlags.flkblue;    // b368: синяя заливка слоя (проверка b367)
    g_flkChunk = g_fxFlags.flkchunk;  // b369: резать наш слой на куски по N вершин (0 = как было)
    g_bUiEarly = g_fxFlags.uiearly;   // b493: рисовать слой сразу после Render2dStuff (опыт)
    g_bUiEnd   = g_fxFlags.uiend;     // b494: рисовать слой в DoRWStuffEndOfFrame до показа
    g_bRqPerf  = g_fxFlags.rqperf;    // b577: приборы RenderQueue — только для замеров
    // b366: сверяем, сколько байт команд дописал ИГРОВОЙ поток и сколько
    // переиграл поток RenderQueue. Если GT систематически больше RQ — наши
    // команды остаются в кольце (кадр показывается без хвоста очереди).
    // b368: окно сжато до 250 мс — потеря кадра (~16 мс) на секундном окне
    // тонет в шуме, а на четвертьсекундном видна как провал.
    if (g_flkDbgOn)
    {
        static unsigned long long s_gtPrev = 0, s_rqPrev = 0;
        static uint64_t s_nKBMs = 0;
        unsigned long long nGt = __atomic_load_n(&g_gtAppBytes, __ATOMIC_RELAXED);
        unsigned long long nRq = __atomic_load_n(&g_rqAppBytes, __ATOMIC_RELAXED);
        if (nNowMs - s_nKBMs >= 250)
        {
            s_nKBMs = nNowMs;
            Log("[FLKB] за 250 мс: GT дописал %llu байт, RQ переиграл %llu байт, разница %lld",
                nGt - s_gtPrev, nRq - s_rqPrev, (long long)(nGt - s_gtPrev) - (long long)(nRq - s_rqPrev));
            s_gtPrev = nGt; s_rqPrev = nRq;
        }
    }
    // b355: держим масштаб разрешения 3D принудительно (движок читает 0x8A76C0
    // каждый кадр в Idle @0x498E90). res = -1 → не трогаем, как в настройках игрока.
    if (g_fxFlags.res >= 0)
        *(int*)(g_libGTASA + 0x8A76C0) = g_fxFlags.res;
    struct stat st;
    static long s_nMtime = -1, s_nSize = -1;   // -1: первый тик всегда перечитывает
    if (stat("/storage/emulated/0/GTA/SAMP/fx.ini", &st) != 0) return;
    if (st.st_mtime == s_nMtime && st.st_size == s_nSize) return;
    s_nMtime = st.st_mtime; s_nSize = st.st_size;
    FxFlags_Load();
}

void (*fxCut_CoronasRender)();
void fxCut_CoronasRender_hook() { if (!g_fxFlags.coronas) return; fxCut_CoronasRender(); }
void (*fxCut_CoronasRenderReflections)();
void fxCut_CoronasRenderReflections_hook() { if (!g_fxFlags.coronarefl) return; fxCut_CoronasRenderReflections(); }
void (*fxCut_RenderEffects)();
void fxCut_RenderEffects_hook() { if (!g_fxFlags.effects) return; fxCut_RenderEffects(); }
void (*fxCut_RenderRainStreaks)();
void fxCut_RenderRainStreaks_hook() { if (!g_fxFlags.rain) return; fxCut_RenderRainStreaks(); }
void (*fxCut_RenderWater)();
void fxCut_RenderWater_hook() { if (!g_fxFlags.water) return; fxCut_RenderWater(); }
void (*fxCut_FxRender)(void*, unsigned char);
void fxCut_FxRender_hook(void* cam, unsigned char a2) { if (!g_fxFlags.particles) return; fxCut_FxRender(cam, a2); }
void (*fxCut_MobileRender)();
void fxCut_MobileRender_hook() { if (!g_fxFlags.postfx) return; fxCut_MobileRender(); }
// b345: тяжёлые проходы, которые гейтит sampunity, а мы — нет (их список хуков, libsamp.so)
void (*fxCut_MirrorReflBuffer)(void*, bool);
void fxCut_MirrorReflBuffer_hook(void* thiz, bool a1) { if (!g_fxFlags.mirrors) return; fxCut_MirrorReflBuffer(thiz, a1); }
void (*fxCut_MirrorBuffer)(void*, bool);
void fxCut_MirrorBuffer_hook(void* thiz, bool a1) { if (!g_fxFlags.mirrors) return; fxCut_MirrorBuffer(thiz, a1); }
void (*fxCut_DoShadowThisFrame)(void*, void*);
void fxCut_DoShadowThisFrame_hook(void* thiz, void* pPhysical) { if (!g_fxFlags.rtshadow) return; fxCut_DoShadowThisFrame(thiz, pPhysical); }
void (*fxCut_RenderMotionBlur)(void*);
void fxCut_RenderMotionBlur_hook(void* thiz) { if (!g_fxFlags.mblur) return; fxCut_RenderMotionBlur(thiz); }

// b353: небо/свет — ровно те проходы, которые sampunity срезает или пишет
// заново (их список в libsamp.so: CClouds целиком своя, MovingFog_Update =
// nullsub, CBrightLights — свой рендер конусов, StoreCarLightShadow — свой,
// FxSystem_c::AddParticle — RET, частицы не создаются вовсе).
// Обёртки неба объявлены с 4 запасными GP-аргументами и передают их дальше
// как есть: x0..x3 доходят до оригинала при любой его сигнатуре (статической
// или с this) — это подтверждено дизасмом (у них всех мангл ...Ev, т.е. без
// float-аргументов; лишние регистры оригинал просто не читает).
void (*fxCut_CloudsRender)(void*, void*, void*, void*);
void fxCut_CloudsRender_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.clouds) return; fxCut_CloudsRender(a0, a1, a2, a3); }
void (*fxCut_RenderSkyPolys)(void*, void*, void*, void*);
void fxCut_RenderSkyPolys_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.skypolys) return; fxCut_RenderSkyPolys(a0, a1, a2, a3); }
void (*fxCut_MovingFogUpdate)(void*, void*, void*, void*);
void fxCut_MovingFogUpdate_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.fog) return; fxCut_MovingFogUpdate(a0, a1, a2, a3); }
void (*fxCut_MovingFogRender)(void*, void*, void*, void*);
void fxCut_MovingFogRender_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.fog) return; fxCut_MovingFogRender(a0, a1, a2, a3); }
void (*fxCut_BrightLightsRender)(void*, void*, void*, void*);
void fxCut_BrightLightsRender_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.blights) return; fxCut_BrightLightsRender(a0, a1, a2, a3); }
// StoreCarLightShadow — статический (дизасм: x0 = pCar, читается [x0+1844]).
// Раскладка: pCar,id,tex,pos — GP (x0..x3); 4 float — s0..s3; r,g,b — GP
// (x4..x6); последний float — s4. Порядок ниже — ровно из мангл-имени.
void (*fxCut_StoreCarLightShadow)(void*, int, void*, void*, float, float, float, float, unsigned char, unsigned char, unsigned char, float);
void fxCut_StoreCarLightShadow_hook(void* pCar, int id, void* tex, void* pos, float f1, float f2, float f3, float f4, unsigned char r, unsigned char g, unsigned char b, float f5)
{ if (!g_fxFlags.carshadow) return; fxCut_StoreCarLightShadow(pCar, id, tex, pos, f1, f2, f3, f4, r, g, b, f5); }
// AddParticle — нестатический (дизасм: this используется — [x0+16], [x0+152]).
// Раскладка из мангл-имени с this впереди: this,pos,vel — GP; life — s0;
// md — GP; size,rot,rotSpeed — s1..s3; loc — GP. Гейт возвращает nullptr —
// «частица не создана» (у sampunity здесь RET всей функции).
void* (*fxCut_AddParticleV)(void*, void*, void*, float, void*, float, float, float, unsigned char);
void* fxCut_AddParticleV_hook(void* self, void* pos, void* vel, float life, void* md, float size, float rot, float rotSpd, unsigned char loc)
{ if (!g_fxFlags.partadd) return nullptr; return fxCut_AddParticleV(self, pos, vel, life, md, size, rot, rotSpd, loc); }
void* (*fxCut_AddParticleM)(void*, void*, void*, float, void*, float, float, float, unsigned char);
void* fxCut_AddParticleM_hook(void* self, void* mat, void* pos, float life, void* md, float size, float rot, float rotSpd, unsigned char loc)
{ if (!g_fxFlags.partadd) return nullptr; return fxCut_AddParticleM(self, mat, pos, life, md, size, rot, rotSpd, loc); }

// b354: проходы, которые не гейтил НИ ОДИН флаг, а в RenderScene они каждый
// кадр (дизасм _Z11RenderSceneb @0x498610). Главный подозреваемый «базы»
// 21.5 мс из fxcut — блок СТАТИЧНЫХ теней: dword_8A7760 жёстко = 2
// (MobileSettings::Initialize — единственный писатель), значит каждый кадр
// идут bind shadow-RT → RenderStaticShadows + RenderStoredShadows (геометрия
// ВСЕХ статичных теней района!) → полноэкранный resolve. Плюс мелочи:
// RenderBottomFromHeight, CPlantMgr, CCarFXRenderer, BreakManager (2×),
// CMovingThings. Обёртки — 4 запасных GP (x0..x3), Resolve — 4 запасных FP
// (s0..s3): лишние регистры оригинал не читает, любой this/аргумент доходит.
void (*fxCut_RenderBottomFromHeight)(void*, void*, void*, void*);
void fxCut_RenderBottomFromHeight_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.bottom) return; fxCut_RenderBottomFromHeight(a0, a1, a2, a3); }
void (*fxCut_BindShadowRenderTarget)(void*, void*, void*, void*);
void fxCut_BindShadowRenderTarget_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.shadrt) return; fxCut_BindShadowRenderTarget(a0, a1, a2, a3); }
void (*fxCut_ResolveShadowTarget)(float, float, float, float);
void fxCut_ResolveShadowTarget_hook(float a0, float a1, float a2, float a3) { if (!g_fxFlags.shadrt) return; fxCut_ResolveShadowTarget(a0, a1, a2, a3); }
void (*fxCut_RenderStaticShadows)(bool, void*, void*, void*);
void fxCut_RenderStaticShadows_hook(bool a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.shadrt) return; fxCut_RenderStaticShadows(a0, a1, a2, a3); }
void (*fxCut_RenderStoredShadows)(bool, void*, void*, void*);
void fxCut_RenderStoredShadows_hook(bool a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.shadrt) return; fxCut_RenderStoredShadows(a0, a1, a2, a3); }
void (*fxCut_PlantMgrRender)(void*, void*, void*, void*);
void fxCut_PlantMgrRender_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.plant) return; fxCut_PlantMgrRender(a0, a1, a2, a3); }
void (*fxCut_CarFXPreRender)(void*, void*, void*, void*);
void fxCut_CarFXPreRender_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.carshfx) return; fxCut_CarFXPreRender(a0, a1, a2, a3); }
void (*fxCut_BreakManagerRender)(void*, unsigned char, void*, void*);
void fxCut_BreakManagerRender_hook(void* self, unsigned char a0, void* a1, void* a2) { if (!g_fxFlags.breakm) return; fxCut_BreakManagerRender(self, a0, a1, a2); }
void (*fxCut_MovingThingsRender)(void*, void*, void*, void*);
void fxCut_MovingThingsRender_hook(void* a0, void* a1, void* a2, void* a3) { if (!g_fxFlags.mothings) return; fxCut_MovingThingsRender(a0, a1, a2, a3); }

// b346: ЭКСПЕРИМЕНТ — два уровня среза геометрии. atomic — AtomicDefaultRenderCallBack
// (каждый атомик с родным колбэком: пропы, объекты, педы), sector —
// _rpSectorDefaultRenderCallBack (статичная карта: земля, дороги, кварталы).
// Вместе с renders=0 это даёт «нулевую геометрию» — разделяет стоимость отрисовки
// и подготовки кадра.
RpAtomic* (*fxCut_AtomicDefaultRender)(RpAtomic*);
RpAtomic* fxCut_AtomicDefaultRender_hook(RpAtomic* atomic)
{
    g_nPerfAtomCnt++;   // b347: счётчик вызовов — видно, живой ли хук вообще
    if (!g_fxFlags.atomic) return atomic;
    if (!g_fxFlags.rqperf) return fxCut_AtomicDefaultRender(atomic);   // b357: прибор снят
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    RpAtomic* r = fxCut_AtomicDefaultRender(atomic);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_nPerfAtomNs += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull
                   + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    return r;
}
RpWorldSector* (*fxCut_SectorRender)(RpWorldSector*);
RpWorldSector* fxCut_SectorRender_hook(RpWorldSector* sector)
{
    g_nPerfSectCnt++;   // b347: счётчик вызовов — видно, живой ли хук вообще
    if (!g_fxFlags.sector) return sector;
    // b389: ПРИБОР статичной карты — сектор БЕЗ МАССИВА НОРМАЛЕЙ (normals==NULL)
    // рисуется ровно той же лотереей «текущей» нормали, что и N=0-геометрия
    // атомиков: освещение идёт по нормали предыдущего сектора. Наша правка
    // флагов атомиков такой сектор НЕ лечит (у сектора нет RpGeometry). Одна
    // строка на сектор (первые 40): размер и центр — по центру видно, тюрьма
    // это (z≈1500) или нет.
    if (g_fxFlags.maplightfix && sector && !sector->normals)
    {
        static const RpWorldSector* s_apMapFxS[40];
        static int s_nMapFxS = 0;
        bool bSeen = false;
        for (int i = 0; i < s_nMapFxS; i++)
            if (s_apMapFxS[i] == sector) { bSeen = true; break; }
        if (!bSeen)
        {
            if (s_nMapFxS < 40) s_apMapFxS[s_nMapFxS++] = sector;
            Log("[MAPFXS] сектор=%p БЕЗ НОРМАЛЕЙ вершин=%d треуг=%d центр=%.0f %.0f %.0f",
                (void*)sector, (int)sector->numVertices, (int)sector->numTriangles,
                (sector->boundingBox.inf.x + sector->boundingBox.sup.x) * 0.5f,
                (sector->boundingBox.inf.y + sector->boundingBox.sup.y) * 0.5f,
                (sector->boundingBox.inf.z + sector->boundingBox.sup.z) * 0.5f);
        }
    }
    if (!g_fxFlags.rqperf) return fxCut_SectorRender(sector);   // b357: прибор снят
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    RpWorldSector* r = fxCut_SectorRender(sector);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_nPerfSectNs += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull
                   + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    return r;
}

// b348: ПРИБОР (не срез) — сколько батчей GL и сколько времени внутри эмуляции.
void (*perf_emu_glBegin)(unsigned int);
void perf_emu_glBegin_hook(unsigned int mode) { g_nPerfGlBeginCnt++; perf_emu_glBegin(mode); }
void (*perf_emu_glEndInternal)();
void perf_emu_glEndInternal_hook()
{
    if (!g_fxFlags.rqperf) { perf_emu_glEndInternal(); return; }   // b357: прибор снят
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    perf_emu_glEndInternal();
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_nPerfGlEndNs += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull
                    + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    g_nPerfGlEndCnt++;
}

// b349: ПРИБОР RenderQueue — рендер-поток «переигрывает» очередь команд (52 команды:
// rqDrawIndexed, rqSelectShader, …). Меряем: (1) всё переигрывание в ProcessAll,
// (2) время по КАЖДОЙ команде — подменяем таблицу обработчиков (первые 52 QWORD
// объекта RenderQueue, имена — по смещению 78+id из конструктора).
void* g_rqObj = nullptr;            // объект очереди (для имён команд)
uint32_t g_rqCmdCnt[52];
uint64_t g_rqCmdNs[52];
uint32_t g_rqAllCnt = 0;
uint64_t g_rqAllNs = 0;
static bool g_rqPatched = false;
static void (*g_rqOrig[52])(void**);

#define RQ_WRAP(N) \
    static void rqW##N(void** p) { \
        timespec t0, t1; clock_gettime(CLOCK_MONOTONIC, &t0); \
        g_rqOrig[N](p); \
        clock_gettime(CLOCK_MONOTONIC, &t1); \
        g_rqCmdNs[N] += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull \
                      + (uint64_t)(t1.tv_nsec - t0.tv_nsec); \
        g_rqCmdCnt[N]++; \
    }
RQ_WRAP(0) RQ_WRAP(1) RQ_WRAP(2) RQ_WRAP(3) RQ_WRAP(4) RQ_WRAP(5) RQ_WRAP(6) RQ_WRAP(7)
RQ_WRAP(8) RQ_WRAP(9) RQ_WRAP(10) RQ_WRAP(11) RQ_WRAP(12) RQ_WRAP(13) RQ_WRAP(14) RQ_WRAP(15)
RQ_WRAP(16) RQ_WRAP(17) RQ_WRAP(18) RQ_WRAP(19) RQ_WRAP(20) RQ_WRAP(21) RQ_WRAP(22) RQ_WRAP(23)
RQ_WRAP(24) RQ_WRAP(25) RQ_WRAP(26) RQ_WRAP(27) RQ_WRAP(28) RQ_WRAP(29) RQ_WRAP(30) RQ_WRAP(31)
RQ_WRAP(32) RQ_WRAP(33) RQ_WRAP(34) RQ_WRAP(35) RQ_WRAP(36) RQ_WRAP(37) RQ_WRAP(38) RQ_WRAP(39)
RQ_WRAP(40) RQ_WRAP(41) RQ_WRAP(42) RQ_WRAP(43) RQ_WRAP(44) RQ_WRAP(45) RQ_WRAP(46) RQ_WRAP(47)
RQ_WRAP(48) RQ_WRAP(49) RQ_WRAP(50) RQ_WRAP(51)
#undef RQ_WRAP

static void (*const g_rqWrap[52])(void**) = {
    rqW0, rqW1, rqW2, rqW3, rqW4, rqW5, rqW6, rqW7, rqW8, rqW9,
    rqW10, rqW11, rqW12, rqW13, rqW14, rqW15, rqW16, rqW17, rqW18, rqW19,
    rqW20, rqW21, rqW22, rqW23, rqW24, rqW25, rqW26, rqW27, rqW28, rqW29,
    rqW30, rqW31, rqW32, rqW33, rqW34, rqW35, rqW36, rqW37, rqW38, rqW39,
    rqW40, rqW41, rqW42, rqW43, rqW44, rqW45, rqW46, rqW47, rqW48, rqW49,
    rqW50, rqW51
};

// ============================================================================
// b362/b363 (12.10.2026): ЗАМОК ОЧЕРЕДИ РЕНДЕРА НА КАЖДУЮ КОМАНДУ — снять с игрового потока.
// b361 доказал адресно: GT спит на futex'е ЗАМКА очереди (*(base+0xD13A98)+1068).
// Протокол из IDA (все адреса — от базы libGTASA), СВЕРЕНО ДИЗАСМОМ 12.10:
//   GT на КАЖДУЮ команду: QueueCommand(RQCommand,uint) @0x78D348 —
//   lock(0x78D370)/unlock(0x78D388) [проверка места P+size+7 ≤ end], затем
//   counter++ и конструктор токена @0x78C514 — внутри НЕГО БЕРЁТСЯ тот же замок
//   (BL @0x78D3C0 → ctor → tail-B в std::mutex::lock: в хуке виден адрес
//   возврата самого QueueCommand), запись 4-байтовой команды в W (q+1128), W+=4.
//   Вариант QueueCommand(RQCommand) @0x78D2F8 — БЕЗ проверки места, тоже
//   counter++ → ctor (BL @0x78D320, замок берётся). Отпускает замок ВСЕГДА
//   ApplyQueued @0x78D244: P(q+1120)=W (plain store) → unlock(0x78D278, через
//   очередь из токена) → token=0 → если W+1024 > end(q+1048): STLRB флаг
//   (q+1064)=1 и ждать семафор места (0xD13AA0). В хуке сайты замка — это АДРЕС
//   ВОЗВРАТА = BL-сайт+4 → 0x78D324 / 0x78D374 / 0x78D3C4 (подтверждено
//   гистограммой [MLK]: сумма по трём сайтам ровно равна GT n).
//   RQ держит тот же замок, пока переигрывает [R(q+1112), P); своп W=R=P=base
//   бывает ТОЛЬКО в ветке флага q+1064 — и GT в этот момент СТОИТ на семафоре
//   места (флаг ставится непосредственно перед ожиданием, STLRB), а W после
//   сна ПЕРЕЧИТЫВАЕТ. Значит GT может писать в кольцо БЕЗ замка: публикацию
//   делаем release-записью P, чтение команд у RQ прикрываем acquire-барьером
//   в цикле — порядок «данные → P → данные» обеспечен.
// Фикс (ключ rqlockfree): хуки на GOT-слоты замка (0x84E770/0x84E778) пропускают
// замок ТОЛЬКО для сайтов токен-цикла, сравнение по site = LR-4:
// lock — 0x78D320 (ctor в 1-арг), 0x78D370 (проверка), 0x78D3C0 (ctor во 2-арг);
// unlock — 0x78D388 (парный проверке), 0x78C570 (Token::Reset), 0x78C5A8 (~Token);
// главный отпуск (BL @0x78D278 внутри ApplyQueued) делает наш apply-хук. И только
// когда: rqlockfree=1, зовущий — GameThread, замок ТОЧНО тот (m == q+1068),
// кольцо RQ живое (<200 мс с последнего ProcessAll), замок не трогают чужие
// потоки (g_qmOthers). Скип считается счётчиком глубины — «ворота» могут
// открыться/закрыться в любой момент, пары lock/unlock остаются сбалансированы
// (Reset и деструктор токена обязаны быть в списке: иначе unlock без lock).
// ApplyQueued-хук (GOT 0x8401B8) на скипнутой паре сам делает P=W с release,
// token=0 и, если тесно, ставит флаг и ждёт семафор — ровно как оригинал.
// [MLK] (под rqwperf) — прибор: кто и с какого сайта берёт замок, сколько ждёт.
// ЗАМЕР b362 (m362.sh, rqlockfree=0): GT n≈845 тыс/2с, «ждали» 5374 раза =
// 829–915 мс на 2 с (41 % стены GT) ⇒ «сон GT ~10 мс/кадр» из b359 = ЭТОТ
// futex-пинг-понг (средняя потеря 154 мкс на столкновение — пробуждение futex).
// ============================================================================
static inline uint64_t mcNowNs();   // определение ниже (b358)
static int      g_qmOthers = 0;             // чужие потоки внутри замка очереди (__atomic_*)
// b371: g_qmOurHold / g_qmOurReal — объявлены выше, у Render2dStuff_hook (окно слоя).
static uint64_t g_rqLastNs = 0;             // время последнего ProcessAll (гейт «RQ живой»)
static int              g_qmSkipDepth = 0;  // b362: глубина скинутых пар lock/unlock.
                                            // Меняется ТОЛЬКО игровым потоком (гейт по tid),
                                            // читается любым — гонки чтения безвредны.
static uint64_t g_mlkLock[3] = {}, g_mlkSlow[3] = {}, g_mlkSlowNs[3] = {}, g_mlkMaxNs[3] = {};
static uint64_t g_mlkSkipLock = 0, g_mlkSkipUnlock = 0;
struct MlkSite { uint64_t lr; uint64_t n; };
static MlkSite g_mlkSite[8]; static int g_mlkSiteUsed = 0;

static inline void* qmLockPtr()   // адрес std::mutex очереди (q + 1068), 0 пока очереди нет
{
    uint64_t rq = *(volatile uint64_t*)(g_libGTASA + 0xD13A98);
    return rq ? (void*)(rq + 1068) : nullptr;
}

// b489: ПРИБОР «НАШ СЛОЙ ИСПОЛНИЛСЯ?». id 14 = rqDrawIndexed (конструктор
// RenderQueue 0x78c5bc: таблица обработчиков, [this+0x70] = rqDrawIndexed).
// Раскладка данных команды: [u32 mode][u32 count][u64 offset] (0x79052c).
// Наш слой — ОДИН крупный draw (несколько тысяч индексов); мелкие draw движка
// и текстур материалов сюда не попадают. Запоминаем кадр (g_nGameHeartbeat,
// он растёт раз в кадр на GT) каждого крупного draw; если следующий пришёл с
// пропуском кадра — пишем [FLKD]. Если таких пропусков НЕТ, а видео мигает —
// команда исполняется, а кадр теряется на показе (swap).
static uint32_t g_nFlkLastBigFrame = 0;
static uint32_t g_nFlkBigDraws = 0;
static uint32_t g_nFlkGapFrames = 0;
static uint32_t g_nFlkAllDraws = 0;
static uint32_t g_nFlkMaxCount = 0;
static uint32_t g_nFlkStatMs = 0;
static void FlkNoteBigDraw(uint64_t cmdPtr)
{
    if (!g_bRqPerf) return;   // b577: [FLKD] — прибор; в релизе (rqperf=0) не пишем
    const uint32_t nIdx = *(const uint32_t*)(cmdPtr + 8);   // count индексов
    g_nFlkAllDraws++;
    if (nIdx > g_nFlkMaxCount) g_nFlkMaxCount = nIdx;
    // b490: сводка раз в 5 с — проверка, что прибор ВИДИТ команды и наш порог
    // (>=4000 индексов) вообще достижим, а не «пропусков нет = прибор слеп».
    {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        const uint32_t nMs = (uint32_t)(ts.tv_sec * 1000ull + ts.tv_nsec / 1000000ull);
        if (g_nFlkStatMs == 0) g_nFlkStatMs = nMs;
        else if (nMs - g_nFlkStatMs >= 5000)
        {
            g_nFlkStatMs = nMs;
            Log("[FLKD] id14 за 5с: команд %u, макс count %u, крупных(>=4000) %u, пропусков кадров %u",
                g_nFlkAllDraws, g_nFlkMaxCount, g_nFlkBigDraws, g_nFlkGapFrames);
            g_nFlkAllDraws = 0;
            g_nFlkMaxCount = 0;
            g_nFlkBigDraws = 0;
            g_nFlkGapFrames = 0;
        }
    }
    if (nIdx < 4000) return;                                // мелкий draw — не наш слой
    g_nFlkBigDraws++;
    const uint32_t nFrame = __atomic_load_n(&g_nGameHeartbeat, __ATOMIC_RELAXED);
    if (g_nFlkLastBigFrame && nFrame > g_nFlkLastBigFrame + 1)
    {
        g_nFlkGapFrames++;
        static uint32_t s_nLastLogMs = 0;
        timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        uint32_t nMs = (uint32_t)(ts.tv_sec * 1000ull + ts.tv_nsec / 1000000ull);
        if (nMs - s_nLastLogMs >= 500)
        {
            s_nLastLogMs = nMs;
            Log("[FLKD] крупный draw: кадр %u, предыдущий %u — пропуск %u кадр(ов) (всего %u, draw %u)",
                nFrame, g_nFlkLastBigFrame, nFrame - g_nFlkLastBigFrame - 1,
                g_nFlkGapFrames, g_nFlkBigDraws);
        }
    }
    g_nFlkLastBigFrame = nFrame;
}

// b350: БАТЧИРОВАНИЕ ЗАМКА — главный эксперимент. Оригинальный ProcessAll делает
// unlock+lock на КАЖДОЙ из ~7600 команд кадра — это futex-пинг-понг с игровым
// потоком: по профилю simpleperf 28.6 % времени рендер-потока уходит в ядро
// (пробуждение ожидающего потока). Отпускаем замок раз в N команд (rqbatch).
// Поведение очереди при этом ровно как в оригинале: курсор и конец очереди
// перечитываются на каждом витке (игровой поток может дописывать команды).
static int (*pOS_CanGameRender)() = nullptr;
static bool g_rqWrapped = false;   // b351: текущее состояние таблицы (обёртки вкл/выкл)
bool (*rq_ProcessAll)(void* thiz);
bool rq_ProcessAll_hook(void* thiz)
{
    // b362: отметка «рендер-поток жив и переигрывает очередь» — гейт скипа замка
    // у игрового потока (если RQ давно не заходил — замок снова честный).
    __atomic_store_n(&g_rqLastNs, mcNowNs(), __ATOMIC_RELAXED);
    // b372: страховка от «залипших» ворот сброса. Движок снимает их сам на unlock
    // блока сброса (сайт 0x78D070); если по любой причине не снял — снимаем здесь,
    // иначе GT навсегда остался бы на настоящем замке (просадка fps, не краш).
    if (__atomic_load_n(&g_qmResetGate, __ATOMIC_RELAXED)
        && mcNowNs() - __atomic_load_n(&g_qmGateNs, __ATOMIC_RELAXED) > 5000000ull)
        __atomic_store_n(&g_qmResetGate, 0, __ATOMIC_RELAXED);
    if (!g_rqPatched)
    {
        g_rqPatched = true;
        g_rqObj = thiz;
        void** tbl = (void**)thiz;   // таблица обработчиков: первые 52 QWORD
        for (int i = 0; i < 52; i++)
            g_rqOrig[i] = (void (*)(void**))tbl[i];
    }
    // b351: приборы команд — включаются/снимаются на ходу флагом rqperf (0 = нулевая цена).
    // Подмена таблицы безопасна: обе точки диспетчеризации — на этом же (рендер) потоке.
    if (g_rqObj && g_rqWrapped != (g_fxFlags.rqperf != 0))
    {
        void** tbl = (void**)g_rqObj;
        for (int i = 0; i < 52; i++)
            tbl[i] = g_rqWrapped ? (void*)g_rqOrig[i] : (void*)g_rqWrap[i];
        g_rqWrapped = !g_rqWrapped;
        Log("[RQ] приборы команд %s", g_rqWrapped ? "ВКЛ" : "ВЫКЛ");
    }
    int batch = g_fxFlags.rqbatch;
    if (batch > 0)
    {
        if (!pOS_CanGameRender)
        {
            void* h = dlopen("libGame.so", RTLD_LAZY);
            if (h) pOS_CanGameRender = (int (*)())dlsym(h, "_Z16OS_CanGameRenderv");
            if (!pOS_CanGameRender)   // нет символа — тихо возвращаемся к оригиналу
            {
                Log("[RQ] OS_CanGameRender НЕ найден — батч выключен");
                g_fxFlags.rqbatch = 0;
            }
        }
        if (pOS_CanGameRender)
        {
            char* b = (char*)thiz;
            void** tbl = (void**)b;
            pthread_mutex_t* mtx = (pthread_mutex_t*)(b + 1068);   // std::mutex очереди
            volatile uint64_t* pcur = (volatile uint64_t*)(b + 139 * 8);   // курсор чтения
            volatile uint64_t* pend = (volatile uint64_t*)(b + 140 * 8);   // конец очереди
            // b352: БЫСТРЫЙ ПУТЬ — очередь пуста (курсор == конец) — выходим БЕЗ замка.
            // Замер 10.10 вечер: при ВЫРЕЗАННОМ кадре переигрывание всё равно 528 мс/с
            // (23330 вызовов ProcessAll за 5с, ~110 мкс каждый на пустой очереди) — это
            // холостые вызовы рендер-потока, каждый лез в мьютекс мимо игрового потока.
            // Гонка безопасна: end пишет игровой поток ПОД замком (unlock = release);
            // если прочитаем устаревший end — просто вернёмся, следующий вызов (30 мкс)
            // увидит данные; если end свежий — ниже берём замок и acquire даёт порядок.
            if (*pcur == *pend) return 0;
            uint64_t v2 = *pcur, v3 = *pend;
            timespec t0, t1;
            if (g_fxFlags.rqperf) clock_gettime(CLOCK_MONOTONIC, &t0);   // b357: прибор по флагу
            pthread_mutex_lock(mtx);
            int n = 0;
            while (*pcur < *pend)
            {
                // b362: порядок публикации — release у GT (ApplyQueued), здесь acquire:
                // прочитав свежий P, до чтения самой команды обязан пройти барьер.
                __atomic_thread_fence(__ATOMIC_ACQUIRE);
                if (pOS_CanGameRender() & 1)
                {
                    uint64_t c = *pcur;
                    unsigned short id = *(unsigned short*)c;
                    // b464: КОЛЬЦО МОГЛО БЫТЬ ПОРВАНО сбросом (P=W=R в RunThread
                    // против писателей). Тогда id — мусор, tbl[id] вне 52 команд
                    // = случайный указатель, вызов уходил в драйвер и падал
                    // (SIGSEGV в libGLESv2_adreno через rq_ProcessAll_hook,
                    // 16:50.10 после ДУБЛЬ-пропуска). Валидируем id и шаг.
                    if (id >= 52) {
                        static int s_nBadId = 0;
                        if (s_nBadId < 50) {
                            s_nBadId++;
                            Log("[RQGUARD] битый id=%u в кольце c=%llx P=%llx W=%llx — обход прерван",
                                (unsigned)id, (unsigned long long)c,
                                (unsigned long long)*pcur, (unsigned long long)*pend);
                        }
                        break;
                    }
                    void* p = (void*)(c + 4);
                    ((void (*)(void**))tbl[id])(&p);
                    if (id == 14) FlkNoteBigDraw(c);   // b489: наш слой исполнился?
                    const uint64_t np = (uint64_t)p;
                    const uint64_t qBeg = *(volatile uint64_t*)(b + 1040);
                    const uint64_t qEnd = *(volatile uint64_t*)(b + 1048);
                    if (np <= c || np > qEnd || np < qBeg) {
                        static int s_nBadStep = 0;
                        if (s_nBadStep < 50) {
                            s_nBadStep++;
                            Log("[RQGUARD] битый шаг команды id=%u c=%llx -> %llx (beg=%llx end=%llx) — обход прерван",
                                (unsigned)id, (unsigned long long)c, (unsigned long long)np,
                                (unsigned long long)qBeg, (unsigned long long)qEnd);
                        }
                        break;
                    }
                    *pcur = np;
                    g_rqAppBytes += np - c;   // b366: сверка с игровым потоком
                }
                else
                {
                    pthread_mutex_unlock(mtx); pthread_mutex_lock(mtx);
                }
                if (++n >= batch) { n = 0; pthread_mutex_unlock(mtx); pthread_mutex_lock(mtx); }
            }
            pthread_mutex_unlock(mtx);
            if (g_fxFlags.rqperf)   // b357: прибор по флагу
            {
                clock_gettime(CLOCK_MONOTONIC, &t1);
                g_rqAllNs += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull
                           + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
                g_rqAllCnt++;
            }
            return v2 < v3;
        }
    }
    if (!g_fxFlags.rqperf) return rq_ProcessAll(thiz);   // b357: прибор снят — прямой вызов
    timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    bool r = rq_ProcessAll(thiz);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    g_rqAllNs += (uint64_t)(t1.tv_sec - t0.tv_sec) * 1000000000ull
               + (uint64_t)(t1.tv_nsec - t0.tv_nsec);
    g_rqAllCnt++;
    return r;
}

// ============================================================================
// b358 (12.10.2026): ХОЛОСТОЙ eglMakeCurrent В ЦИКЛЕ RENDERQUEUE — 22% CPU ПРОЦЕССА.
// Найдено профилем simpleperf (полный кадр у мэрии, 25 с, 151 тыс. сэмплов): поток
// RenderQueue — 53% всего CPU процесса, GameThread — 34%; в RQ из 53%: ~24% обработка
// команд драйвером и ~22% — eglMakeCurrent. В IDA цикл RenderQueue::RunThread @0x78CF90
// КАЖДУЮ итерацию зовёт OS_ThreadMakeCurrent() (BL по GOT-слоту 0x8401A0):
//   пока CanGameRender: makeCurrent → ProcessAll → … → usleep(30 мкс); итераций до ~30 тыс/с.
// Контекст у RQ-потока НИКТО не отбирает: драйвер GPU (libGLESv2_adreno/libEGL) живёт
// ТОЛЬКО в RQ (у GameThread и main — ноль, проверено по dso профиля); UnmakeCurrent
// зовётся лишь при выходе из цикла (0x78D0C8) и один раз в Initialize (0x78D16C);
// третий и последний вызов makeCurrent — один раз из OS_ApplicationInitRenderQueue.
// Значит все вызовы после первого УДАЧНОГО на этом же потоке — холостые, но каждый
// лезет в драйвер (~15 мкс и его внутренние замки) — чистое сжигание ядра.
// Фикс: скипаем вызов, ТОЛЬКО если EGL сам подтверждает, что тот же контекст и та же
// поверхность УЖЕ текущие на этом потоке (eglGetCurrentContext/eglGetCurrentSurface —
// быстрый TLS-поиск в libEGL, ~0.1 мкс, в драйвер не ходит), и при этом совпадают
// (display,surface,context)+поток последнего удачного вызова; раз в 2 с — контрольный
// реальный вызов. Если libEGL не нашлась — каждый вызов настоящий (как раньше).
// mqskip=0 → всё как раньше (для замера), mqperf=1 → печать [MC] раз в секунду.
// Оригинал возвращает EGL_TRUE(1) при успехе, иначе код ошибки (eglGetError).
// ============================================================================
static uint64_t (*OS_ThreadMakeCurrent_orig)() = nullptr;
static uint64_t (*OS_ThreadUnmakeCurrent_orig)() = nullptr;
static uint8_t  g_mcValid = 0;                  // 1 = контекст сделан текущим на g_mcTid
static uint64_t g_mcTid = 0;
static uint64_t g_mcTuple[3] = { 0, 0, 0 };     // display, surface, context
static uint64_t g_mcLastRealNs = 0;
static uint64_t g_mcCalls = 0, g_mcSkips = 0, g_mcRealCnt = 0, g_mcRealNs = 0;
static uint64_t g_mcCheckNo = 0;                // вызовы, где EGL сказал «не текущий»
static int      s_mcResolveTries = 0;

// b358.1: спрашиваем у EGL, тот ли контекст уже текущий — тогда скип ГАРАНТИРОВАННО
// безопасен (makeCurrent тем же контекстом на том же потоке — no-op по спецификации
// EGL). Если контекст увели на другой поток, он перестаёт быть текущим у нас, и
// проверка это увидит → пойдёт настоящий вызов. RTLD_NOLOAD — не грузим libEGL сами.
static uint64_t (*pEglGetCurrentContext)() = nullptr;
static uint64_t (*pEglGetCurrentSurface)(int) = nullptr;
static void mcResolveEgl()
{
    void* h = dlopen("libEGL.so", RTLD_NOW | RTLD_NOLOAD);
    if (!h) return;
    pEglGetCurrentContext = (uint64_t(*)())dlsym(h, "eglGetCurrentContext");
    pEglGetCurrentSurface = (uint64_t(*)(int))dlsym(h, "eglGetCurrentSurface");
    if (pEglGetCurrentContext)
        Log("[MC] eglGetCurrentContext найден — скип по проверке «уже текущий»");
}

static inline uint64_t mcNowNs()
{
    timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t OS_ThreadMakeCurrent_hook()
{
    g_mcCalls++;
    if (!pEglGetCurrentContext && s_mcResolveTries < 4) { s_mcResolveTries++; mcResolveEgl(); }
    uint64_t dpy  = *(uint64_t*)(g_libGTASA + 0xD19158);   // egl-глобалы движка (IDA)
    uint64_t surf = *(uint64_t*)(g_libGTASA + 0xD19160);
    uint64_t ctx  = *(uint64_t*)(g_libGTASA + 0xD19168);
    uint64_t tid  = (uint64_t)gettid();
    uint64_t now  = mcNowNs();
    // b358.1: доказуемая проверка — тот же контекст уже текущий на ЭТОМ потоке?
    int sameCurrent = 0;
    if (pEglGetCurrentContext && ctx)
    {
        sameCurrent = (pEglGetCurrentContext() == ctx) &&
                      (!pEglGetCurrentSurface || pEglGetCurrentSurface(0x3059 /*EGL_DRAW*/) == surf);
    }
    if (g_fxFlags.mqskip && sameCurrent && g_mcValid && tid == g_mcTid &&
        dpy == g_mcTuple[0] && surf == g_mcTuple[1] && ctx == g_mcTuple[2] &&
        now - g_mcLastRealNs < 2000000000ull)   // раз в 2 с — контрольный вызов
    {
        g_mcSkips++;
        return 1;   // EGL_TRUE, как у оригинала при успехе
    }
    if (g_fxFlags.mqskip && !sameCurrent) g_mcCheckNo++;
    uint64_t r  = OS_ThreadMakeCurrent_orig();
    uint64_t t1 = mcNowNs();
    g_mcRealCnt++;
    g_mcRealNs += t1 - now;
    g_mcLastRealNs = t1;
    if (r == 1)   // успех — запоминаем поток и кортеж
    {
        g_mcValid = 1; g_mcTid = tid;
        g_mcTuple[0] = dpy; g_mcTuple[1] = surf; g_mcTuple[2] = ctx;
    }
    if (g_fxFlags.mqperf)
    {
        static uint64_t s_lastMs = 0;
        uint64_t ms = t1 / 1000000ull;
        if (ms - s_lastMs >= 1000)
        {
            s_lastMs = ms;
            Log("[MC] вызовов=%llu скип=%llu реальных=%llu проверка_нет=%llu средн.реал=%.1f мкс",
                (unsigned long long)g_mcCalls, (unsigned long long)g_mcSkips,
                (unsigned long long)g_mcRealCnt, (unsigned long long)g_mcCheckNo,
                g_mcRealCnt ? (double)g_mcRealNs / (double)g_mcRealCnt / 1000.0 : 0.0);
        }
    }
    return r;
}

uint64_t OS_ThreadUnmakeCurrent_hook()
{
    g_mcValid = 0;   // контекст снят — следующий makeCurrent обязан быть настоящим
    return OS_ThreadUnmakeCurrent_orig();
}

// ============================================================================
// b359 (12.10.2026): ГДЕ ЖДЁТ GameThread — прямой замер шва GT↔RenderQueue.
// IDA: RenderQueue::Initialize @0x78D144 создаёт ДВА семафора:
//   qword_D13AA0 (libGTASA+0xD13AA0) — «место в очереди»: GT ждёт в
//     QueueCommand/ApplyQueued/Flush, когда кольцо команд заполнено;
//   qword_D13AA8 (libGTASA+0xD13AA8) — «кадр отыгран»: GT зовёт
//     RenderQueue::Finish (из _rwOpenGLRasterShowRaster @0x778440) — ставит
//     флаг 1065 и ЖДЁТ; поток RenderQueue в цикле RunThread @0x78CF90, увидев
//     флаг, делает ProcessAll → OS_SemaphorePost(0xD13AA8).
// Значит: ожидание GT на 0xD13AA8 = ХВОСТ кадра (RQ доигрывает команды, в
// очередь которых входит и сам своп), а интервал между входами в это ожидание
// = настоящий период кадра движка. «Оборачиваемость» = пост − вход в ожидание:
// сколько всего прошло от «GT запросил» до «RQ отдал».
// Плюс [RQL]: цикл RQ спит ровно OS_ThreadSleep(30 мкс) @0x78D0B0 — считаем
// итерации/с, период и ФАКТИЧЕСКИЙ сон (разница период−сон = работа итерации).
// Хуки по GOT-слотам (как b358): 0x83F4F8 Wait, 0x83F4E8 Post, 0x83F4F0 Sleep.
// Фильтр строго по хэндлу наших двух семафоров — сон/семафоры загрузчиков не трогаем.
// rqsleep=N>0 — подменяем 30 мкс (A/B «реже поллинг»); 0 = поведение как было.
// rqwperf=1 — печать [RQW]/[RQL] раз в 2 с. Оба ключа по умолчанию выключены.
// ============================================================================
static uint64_t (*OS_SemaphoreWait_orig)(void*) = nullptr;
static uint64_t (*OS_SemaphorePost_orig)(void*) = nullptr;
static uint64_t (*OS_ThreadSleep_orig)(int)    = nullptr;   // оригинал = обёртка usleep
static uint64_t (*OS_ApplicationTick_orig)(float) = nullptr; // b360: тик приложения (a1 = дельта от ОС)

static uint64_t g_w8N = 0, g_w8SumNs = 0, g_w8MaxNs = 0;                     // ожидание Finish
static uint64_t g_w8EnterNs = 0, g_w8LastEnterNs = 0;                       // входы в ожидание
static uint64_t g_w8PeriodSumNs = 0, g_w8PeriodMaxNs = 0, g_w8PeriodN = 0;  // период кадра
static uint64_t g_w8TurnSumNs = 0, g_w8TurnMaxNs = 0, g_w8TurnN = 0;        // пост − вход
static uint64_t g_w0N = 0, g_w0SumNs = 0, g_w0MaxNs = 0;                    // ожидание места
static uint64_t g_p8N = 0, g_p0N = 0;                                       // посты RQ
static uint64_t g_s30N = 0, g_s30SleptNs = 0, g_s30LastNs = 0;              // цикл RQ
static uint64_t g_s30PeriodSumNs = 0, g_s30PeriodN = 0;
static int      g_w8Tid = 0, g_s30Tid = 0;

// b360: перепись снов GT — кто (аргумент + место вызова) и сколько реально спит.
// Гипотеза из IDA: лимитер кадра DoGameState @0x3682B4 в состоянии 10 поллит
// OS_ThreadSleep(100 мкс), пока «мкс с начала кадра + a1*100000 > 1000000/предел».
// [SLP] покажет: строку с арг=100 и лр=+0x3686CC (лимитер) и живой предел.
static uint64_t g_tickN = 0; static double g_tickSumA1 = 0.0, g_tickMinA1 = 1e9, g_tickMaxA1 = -1e9;
struct SleepRow { uint64_t key; uint64_t n; uint64_t sumNs; int tid; };
static SleepRow g_slpTab[32]; static int g_slpUsed = 0;

uint64_t OS_SemaphoreWait_hook(void* sem)
{
    uint64_t s8 = *(uint64_t*)(g_libGTASA + 0xD13AA8);
    uint64_t s0 = *(uint64_t*)(g_libGTASA + 0xD13AA0);
    int is8 = (s8 && sem == (void*)s8), is0 = (s0 && sem == (void*)s0);
    uint64_t now = 0;
    if ((is8 || is0) && g_fxFlags.rqwperf) now = mcNowNs();
    uint64_t r = OS_SemaphoreWait_orig(sem);
    if ((is8 || is0) && g_fxFlags.rqwperf)
    {
        uint64_t t1 = mcNowNs(), d = t1 - now;
        if (is8)
        {
            g_w8N++; g_w8SumNs += d; if (d > g_w8MaxNs) g_w8MaxNs = d;
            g_w8Tid = (int)gettid(); g_w8LastEnterNs = now;
            if (g_w8EnterNs)
            {
                uint64_t p = now - g_w8EnterNs;
                g_w8PeriodSumNs += p; g_w8PeriodN++;
                if (p > g_w8PeriodMaxNs) g_w8PeriodMaxNs = p;
            }
            g_w8EnterNs = now;
        }
        else { g_w0N++; g_w0SumNs += d; if (d > g_w0MaxNs) g_w0MaxNs = d; }
        static uint64_t s_lastMs = 0;
        uint64_t ms = t1 / 1000000ull;
        if (ms - s_lastMs >= 2000)
        {
            s_lastMs = ms;
            Log("[RQW] кадр-ждём n=%llu сред=%.2fмс макс=%.2fмс | период GT сред=%.2fмс макс=%.2fмс | очередь-ждём n=%llu сред=%.2fмс макс=%.2fмс | посты 8=%llu 0=%llu | оборот сред=%.2fмс макс=%.2fмс tid=%d",
                (unsigned long long)g_w8N,
                g_w8N ? (double)g_w8SumNs / (double)g_w8N / 1e6 : 0.0, (double)g_w8MaxNs / 1e6,
                g_w8PeriodN ? (double)g_w8PeriodSumNs / (double)g_w8PeriodN / 1e6 : 0.0, (double)g_w8PeriodMaxNs / 1e6,
                (unsigned long long)g_w0N,
                g_w0N ? (double)g_w0SumNs / (double)g_w0N / 1e6 : 0.0, (double)g_w0MaxNs / 1e6,
                (unsigned long long)g_p8N, (unsigned long long)g_p0N,
                g_w8TurnN ? (double)g_w8TurnSumNs / (double)g_w8TurnN / 1e6 : 0.0, (double)g_w8TurnMaxNs / 1e6,
                g_w8Tid);
            Log("[RQL] итераций/с=%.0f период сред=%.0fмкс спал сред=%.0fмкс работа/итер=%.0fмкс tid=%d",
                g_s30N / 2.0,
                g_s30PeriodN ? (double)g_s30PeriodSumNs / (double)g_s30PeriodN / 1000.0 : 0.0,
                g_s30N ? (double)g_s30SleptNs / (double)g_s30N / 1000.0 : 0.0,
                g_s30N ? ((g_s30PeriodN ? (double)g_s30PeriodSumNs / (double)g_s30PeriodN : 0.0) -
                          (double)g_s30SleptNs / (double)g_s30N) / 1000.0 : 0.0,
                g_s30Tid);
            g_w8N = g_w8SumNs = g_w8MaxNs = 0;
            g_w8PeriodSumNs = g_w8PeriodMaxNs = g_w8PeriodN = 0;
            g_w8TurnSumNs = g_w8TurnMaxNs = g_w8TurnN = 0;
            g_w0N = g_w0SumNs = g_w0MaxNs = 0;
            g_p8N = g_p0N = 0;
            g_s30N = g_s30SleptNs = 0; g_s30PeriodSumNs = g_s30PeriodN = 0;
            // b360: топ-3 сна за 2 с (аргумент + адрес вызова) и живой предел кадра
            for (int pass = 0; pass < 3; pass++)
            {
                int best = -1;
                for (int i = 0; i < g_slpUsed; i++)
                    if (g_slpTab[i].n && (best < 0 || g_slpTab[i].sumNs > g_slpTab[best].sumNs)) best = i;
                if (best < 0) break;
                Log("[SLP] арг=%lluмкс лр=+0x%llX n=%llu сон=%.0fмс/2с tid=%d",
                    (unsigned long long)(g_slpTab[best].key >> 32),
                    (unsigned long long)(g_slpTab[best].key & 0xFFFFFFFFull),
                    (unsigned long long)g_slpTab[best].n,
                    (double)g_slpTab[best].sumNs / 1e6, g_slpTab[best].tid);
                g_slpTab[best].n = 0; g_slpTab[best].sumNs = 0;
            }
            for (int i = 0; i < g_slpUsed; i++) { g_slpTab[i].n = 0; g_slpTab[i].sumNs = 0; }
            Log("[SLP] предел=%d 8A7B48=%d a1: n=%llu мин=%.4f сред=%.4f макс=%.4f",
                *(int*)(g_libGTASA + 0xCD0828), *(int*)(g_libGTASA + 0x8A7B48),
                (unsigned long long)g_tickN, g_tickN ? g_tickMinA1 : 0.0,
                g_tickN ? g_tickSumA1 / (double)g_tickN : 0.0, g_tickN ? g_tickMaxA1 : 0.0);
            g_tickN = 0; g_tickSumA1 = 0.0; g_tickMinA1 = 1e9; g_tickMaxA1 = -1e9;
            // b362: [MLK] — кто и как долго ждёт на замке очереди (GT/RQ/чужие)
            Log("[MLK] замок qm: GT n=%llu скип l/u=%llu/%llu ждали n=%llu %.1fмс макс=%.0fмкс | RQ n=%llu ждали n=%llu %.1fмс макс=%.0fмкс | чужие n=%llu внутри=%d глуб=%d",
                (unsigned long long)g_mlkLock[0], (unsigned long long)g_mlkSkipLock, (unsigned long long)g_mlkSkipUnlock,
                (unsigned long long)g_mlkSlow[0], g_mlkSlowNs[0] / 1e6, g_mlkMaxNs[0] / 1e3,
                (unsigned long long)g_mlkLock[1], (unsigned long long)g_mlkSlow[1], g_mlkSlowNs[1] / 1e6, g_mlkMaxNs[1] / 1e3,
                (unsigned long long)g_mlkLock[2], __atomic_load_n(&g_qmOthers, __ATOMIC_RELAXED), g_qmSkipDepth);
            for (int pass = 0; pass < 3; pass++)
            {
                int best = -1;
                for (int i = 0; i < g_mlkSiteUsed; i++)
                    if (g_mlkSite[i].n && (best < 0 || g_mlkSite[i].n > g_mlkSite[best].n)) best = i;
                if (best < 0) break;
                Log("[MLK] сайт замка лр=+0x%llX n=%llu", (unsigned long long)g_mlkSite[best].lr,
                    (unsigned long long)g_mlkSite[best].n);
                g_mlkSite[best].n = 0;
            }
            g_mlkLock[0] = g_mlkLock[1] = g_mlkLock[2] = 0;
            g_mlkSlow[0] = g_mlkSlow[1] = g_mlkSlow[2] = 0;
            g_mlkSlowNs[0] = g_mlkSlowNs[1] = g_mlkSlowNs[2] = 0;
            g_mlkMaxNs[0] = g_mlkMaxNs[1] = g_mlkMaxNs[2] = 0;
            g_mlkSkipLock = g_mlkSkipUnlock = 0;
        }
    }
    return r;
}

uint64_t OS_SemaphorePost_hook(void* sem)
{
    uint64_t s8 = *(uint64_t*)(g_libGTASA + 0xD13AA8);
    uint64_t s0 = *(uint64_t*)(g_libGTASA + 0xD13AA0);
    int is8 = (s8 && sem == (void*)s8), is0 = (s0 && sem == (void*)s0);
    uint64_t t = 0;
    if ((is8 || is0) && g_fxFlags.rqwperf) t = mcNowNs();
    uint64_t r = OS_SemaphorePost_orig(sem);
    if (is8 && g_fxFlags.rqwperf)
    {
        g_p8N++;
        if (g_w8LastEnterNs && t > g_w8LastEnterNs)
        {
            uint64_t d = t - g_w8LastEnterNs;
            if (d < 200000000ull)   // пара «вход→пост» не старше 200 мс
            {
                g_w8TurnSumNs += d; g_w8TurnN++;
                if (d > g_w8TurnMaxNs) g_w8TurnMaxNs = d;
            }
            g_w8LastEnterNs = 0;
        }
    }
    else if (is0 && g_fxFlags.rqwperf) g_p0N++;
    return r;
}

uint64_t OS_ThreadSleep_hook(int us)
{
    int orig = us;
    if (orig == 30 && g_fxFlags.rqsleep > 0) us = g_fxFlags.rqsleep;   // b359 A/B: реже поллинг
    if (g_fxFlags.rqwperf)
    {
        // b360: перепись — ключ = (запрошенные мкс << 32) | адрес возврата в движке
        uint64_t lrOff = (uint64_t)((uintptr_t)__builtin_return_address(0) - g_libGTASA) & 0xFFFFFFFFull;
        uint64_t key = ((uint64_t)(uint32_t)orig << 32) | lrOff;
        SleepRow* row = nullptr;
        for (int i = 0; i < g_slpUsed; i++) if (g_slpTab[i].key == key) { row = &g_slpTab[i]; break; }
        if (!row && g_slpUsed < 32) { row = &g_slpTab[g_slpUsed++]; row->key = key; row->n = 0; row->sumNs = 0; }
        uint64_t t0 = mcNowNs();
        uint64_t r = OS_ThreadSleep_orig(us);
        uint64_t t1 = mcNowNs();
        int tid = (int)gettid();
        if (row) { row->n++; row->sumNs += t1 - t0; row->tid = tid; }
        if (orig == 30)
        {
            g_s30N++; g_s30SleptNs += t1 - t0; g_s30Tid = tid;
            if (g_s30LastNs) { g_s30PeriodSumNs += t0 - g_s30LastNs; g_s30PeriodN++; }
            g_s30LastNs = t1;
        }
        return r;
    }
    return OS_ThreadSleep_orig(us);
}

// b360: тик приложения — запоминаем a1 (дельту кадра, которую движку даёт ОС):
// именно она входит в условие лимитера как a1*100000.
uint64_t OS_ApplicationTick_hook(float a1)
{
    if (g_fxFlags.rqwperf)
    {
        g_tickN++; g_tickSumA1 += a1;
        if (a1 < g_tickMinA1) g_tickMinA1 = a1;
        if (a1 > g_tickMaxA1) g_tickMaxA1 = a1;
    }
    return OS_ApplicationTick_orig(a1);
}

// ============================================================================
// b361: КТО УСЫПЛЯЕТ GameThread — сэмплер изнутри процесса.
// b360 показал: GT спит 35 % кадра, но НЕ через OS_ThreadSleep ([SLP] его не
// видит) ⇒ это futex/nanosleep напрямую. Из-под shell /proc/TID/syscall не
// читается (чужой uid), а ИЗНУТРИ процесса — читается: номер сисколла и его
// аргументы (для futex arg0 = адрес слова ожидания = КАКОЙ замок/семафор).
// Поток-сэмплер раз в ~3 мс читает stat и syscall для GT и RQ, копит топ
// (сисколл, uaddr) и раз в 2 с печатает [WCH]. Под тем же ключом rqwperf.
// Адреса подписываются: замок очереди RQ (*(base+0xD13A98)+1068), семафор
// Finish (base+0xD13AA8), семафор очереди (base+0xD13AA0).
// ============================================================================
static int g_wchTidGT = 0, g_wchTidRQ = 0;
static uint64_t g_wchCnt[2][3] = {};   // [GT/RQ][R/S/D]
struct WchRow { int tid; long nr; uint64_t uaddr; uint64_t n; };
static WchRow g_wchTab[16];
static int g_wchUsed = 0;
static uint64_t g_wchLastMs = 0;

static void wchFindTids()
{
    DIR* d = opendir("/proc/self/task");
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)))
    {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char p[80]; snprintf(p, sizeof(p), "/proc/self/task/%s/comm", e->d_name);
        FILE* f = fopen(p, "r"); if (!f) continue;
        char nm[40] = {0};
        if (!fgets(nm, sizeof(nm), f)) nm[0] = 0;
        fclose(f);
        char* nl = strchr(nm, '\n'); if (nl) *nl = 0;
        if (!strcmp(nm, "GameThread") && !g_wchTidGT) g_wchTidGT = atoi(e->d_name);
        if (!strcmp(nm, "RenderQueue") && !g_wchTidRQ) g_wchTidRQ = atoi(e->d_name);
    }
    closedir(d);
}

static void wchOne(int tid, int which)
{
    char p[80];
    // b362: СНАЧАЛА syscall (пока поток ещё спит), ПОТОМ stat. Прежний порядок был
    // stat→syscall: между чтениями поток успевал проснуться и syscall отдавал -1 —
    // короткие сны (в т.ч. наш futex-сон на замке) не попадали в перепись вовсе.
    // И nanosleep (101) ключуем БЕЗ адреса: timespec лежит на стеке, каждый вызов
    // новый адрес — строка дробилась на десятки.
    snprintf(p, sizeof(p), "/proc/self/task/%d/syscall", tid);
    FILE* f = fopen(p, "r");
    long nr = -1; unsigned long a0 = 0;
    if (f) { if (fscanf(f, "%ld %lx", &nr, &a0) != 2) nr = -1; fclose(f); }
    if (nr == 101) a0 = 0;
    snprintf(p, sizeof(p), "/proc/self/task/%d/stat", tid);
    f = fopen(p, "r");
    char st = '?';
    if (f)
    {
        char buf[512]; size_t r = fread(buf, 1, sizeof(buf) - 1, f); buf[r] = 0; fclose(f);
        char* rp = strrchr(buf, ')');
        if (rp && rp[1] == ' ') st = rp[2];
    }
    g_wchCnt[which][(st == 'R') ? 0 : (st == 'S') ? 1 : 2]++;
    if (nr < 0) return;
    for (int i = 0; i < g_wchUsed; i++)
        if (g_wchTab[i].tid == tid && g_wchTab[i].nr == nr && g_wchTab[i].uaddr == a0) { g_wchTab[i].n++; return; }
    if (g_wchUsed < 16)
    {
        g_wchTab[g_wchUsed].tid = tid; g_wchTab[g_wchUsed].nr = nr;
        g_wchTab[g_wchUsed].uaddr = a0; g_wchTab[g_wchUsed].n = 1;
        g_wchUsed++;
    }
}

static const char* wchLabel(uint64_t uaddr)
{
    uint64_t rq = *(uint64_t*)(g_libGTASA + 0xD13A98);
    uint64_t s8 = *(uint64_t*)(g_libGTASA + 0xD13AA8);
    uint64_t s0 = *(uint64_t*)(g_libGTASA + 0xD13AA0);
    if (rq && uaddr == rq + 1068) return " ЗАМОК-ОЧЕРЕДИ";
    if (s8 && uaddr == s8) return " семафор-Finish";
    if (s0 && uaddr == s0) return " семафор-очереди";
    if (uaddr >= g_libGTASA && uaddr < g_libGTASA + 0x2000000ull) return " в-модуле";
    return "";
}

static void wchDump()
{
    uint64_t rq = *(uint64_t*)(g_libGTASA + 0xD13A98);
    Log("[WCH] GT R=%llu S=%llu D=%llu | RQ R=%llu S=%llu D=%llu | замок-очереди=0x%llX",
        (unsigned long long)g_wchCnt[0][0], (unsigned long long)g_wchCnt[0][1], (unsigned long long)g_wchCnt[0][2],
        (unsigned long long)g_wchCnt[1][0], (unsigned long long)g_wchCnt[1][1], (unsigned long long)g_wchCnt[1][2],
        rq ? (unsigned long long)(rq + 1068) : 0ull);
    for (int pass = 0; pass < 3; pass++)
    {
        int best = -1;
        for (int i = 0; i < g_wchUsed; i++)
            if (g_wchTab[i].n && (best < 0 || g_wchTab[i].n > g_wchTab[best].n)) best = i;
        if (best < 0) break;
        Log("[WCH] %s сон: сис=%ld u=0x%llX%s n=%llu",
            g_wchTab[best].tid == g_wchTidGT ? "GT" : "RQ",
            g_wchTab[best].nr, (unsigned long long)g_wchTab[best].uaddr,
            wchLabel(g_wchTab[best].uaddr), (unsigned long long)g_wchTab[best].n);
        g_wchTab[best].n = 0;
    }
    g_wchUsed = 0;
    memset(g_wchCnt, 0, sizeof(g_wchCnt));
}

static void* wchSamplerThread(void*)
{
    while (true)
    {
        if (!g_fxFlags.rqwperf)
        {
            if (!g_wchTidGT) wchFindTids();
            usleep(200000);
            continue;
        }
        if (!g_wchTidGT || !g_wchTidRQ) wchFindTids();
        if (g_wchTidGT) wchOne(g_wchTidGT, 0);
        if (g_wchTidRQ) wchOne(g_wchTidRQ, 1);
        uint64_t ms = mcNowNs() / 1000000ull;
        if (g_wchLastMs == 0) g_wchLastMs = ms;
        if (ms - g_wchLastMs >= 2000) { g_wchLastMs = ms; wchDump(); }
        usleep(3000);
    }
    return nullptr;
}

// ============================================================================
// b362/b363: хуки замка очереди рендера (см. подробный блок выше, у rq_ProcessAll_hook).
// GOT-слоты движка (по байтам PLT-заглушек): 0x84E770 → std::mutex::lock,
// 0x84E778 → std::mutex::unlock, 0x8401B8 → RenderQueue::ApplyQueued.
// Правило парности (b363 — сайты сверены дизасмом IDA): скип ТОЛЬКО у GT-цикла,
// сравнение по site = LR-4 (BL на сайте → адрес возврата = сайт+4):
// lock — 0x78D320 (ctor в QueueCommand(RQCommand)), 0x78D370 (проверка места),
// 0x78D3C0 (ctor в QueueCommand(RQCommand,uint));
// unlock — 0x78D388 (парный проверке), 0x78C570 (Token::Reset), 0x78C5A8 (~Token);
// главный отпуск (BL @0x78D278 внутри ApplyQueued) делает наш apply-хук.
// Любой другой сайт замка (в т.ч. чужие потоки) идёт в оригинал.
// ============================================================================
static void (*qm_lock_orig)(void*) = nullptr;
static void (*qm_unlock_orig)(void*) = nullptr;
static void (*qm_apply_orig)(void*, uint64_t*) = nullptr;
static pthread_key_t g_qmClsKey; static int g_qmClsKeyOk = 0;

// Класс потока: 0 = GameThread, 1 = RenderQueue, 2 = прочий. Решение кэшируется
// на потоке (pthread_getspecific — дешёвый TLS, без сисколлов), и только когда
// оба tid уже известны сэмплеру — поэтому класс потока СТАБИЛЕН, а значит
// счётчик «чужих» (g_qmOthers) всегда сбалансирован lock/unlock парами.
static inline int qmCls()
{
    if (g_qmClsKeyOk)
    {
        void* v = pthread_getspecific(g_qmClsKey);
        if (v) return (int)(uintptr_t)v - 1;
    }
    int tid = (int)gettid();
    int c = -1;
    if (g_wchTidGT && tid == g_wchTidGT) c = 0;
    else if (g_wchTidRQ && tid == g_wchTidRQ) c = 1;
    else if (g_wchTidGT && g_wchTidRQ) c = 2;   // оба известны, а этот — чужой
    if (c < 0) return 2;                        // ещё не знаем кто есть кто — решим позже
    if (g_qmClsKeyOk) pthread_setspecific(g_qmClsKey, (void*)(uintptr_t)(c + 1));
    return c;
}

static void qm_lock_hook(void* m)
{
    if (m != qmLockPtr()) { qm_lock_orig(m); return; }
    uint64_t lr = ((uintptr_t)__builtin_return_address(0) - g_libGTASA) & 0xFFFFFFFFull;
    uint64_t site = lr - 4;   // b363: BL на сайте → LR = сайт+4 (сайты сверены дизасмом)
    int cls = qmCls();
    uint64_t t0 = g_fxFlags.rqwperf ? mcNowNs() : 0;
    bool elide = g_fxFlags.rqlockfree && cls == 0
              && (site == 0x78D320ull || site == 0x78D370ull || site == 0x78D3C0ull)
              && __atomic_load_n(&g_qmOthers, __ATOMIC_RELAXED) == 0;
    // b371: ЛЕЧЕНИЕ МЕРЦАНИЯ. Наш слой (2–8 пакетов по ~150–230 КБ) — самый
    // крупный писатель кольца: он же чаще всех доводит W до конца и вызывает
    // СБРОС кольца (R=W=P=начало, под замком, в потоке RQ). Без замка у GT
    // публикация (P=W) и сами записи могут попасть ВНУТРЬ этого сброса, и
    // опубликованные, но ещё не разобранные команды слоя пропадают — ровно
    // один кадр, и только у нас (движковый HUD мельче и успевает разобраться).
    // Поэтому в окне нашего слоя замок берём КАК В ДВИЖКЕ. Цена — только эти
    // несколько пакетов за кадр (у движка их тысячи; там скип остаётся).
    if (elide && g_fxFlags.rqourlock
        && __atomic_load_n(&g_qmOurHold, __ATOMIC_RELAXED) > 0)
    {
        elide = false;
        g_qmOurReal++;
    }    if (elide)
    {
        uint64_t rq = __atomic_load_n(&g_rqLastNs, __ATOMIC_RELAXED);
        elide = rq && (mcNowNs() - rq) < 200000000ull;   // кольцо живое (<200 мс)
    }
    if (elide)
    {
        // b372: ЗАЯВКА «пачка GT пишет кольцо» — СТРОГО ДО чтения ворот (протокол
        // Деккера с потребителем, см. qm_setsafe_hook). Обе стороны seq_cst, поэтому
        // «оба промахнулись» невозможно: либо сброс увидит заявку и подождёт, либо
        // эта пачка увидит ворота и возьмёт НАСТОЯЩИЙ замок (его держит сброс).
        __atomic_add_fetch(&g_qmSkipDepth, 1, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&g_qmResetGate, __ATOMIC_SEQ_CST))
        {
            __atomic_sub_fetch(&g_qmSkipDepth, 1, __ATOMIC_RELAXED);
            elide = false;
            g_qmGateBack++;
        }
    }
    if (!elide)
    {
        if (cls == 2) __atomic_add_fetch(&g_qmOthers, 1, __ATOMIC_RELAXED);
        qm_lock_orig(m);
    }
    if (g_fxFlags.rqwperf)
    {
        g_mlkLock[cls]++;
        if (elide) g_mlkSkipLock++;
        if (t0)
        {
            uint64_t d = mcNowNs() - t0;
            if (d > 2000) { g_mlkSlow[cls]++; g_mlkSlowNs[cls] += d; if (d > g_mlkMaxNs[cls]) g_mlkMaxNs[cls] = d; }
        }
        int i = 0;
        for (; i < g_mlkSiteUsed; i++) if (g_mlkSite[i].lr == lr) { g_mlkSite[i].n++; break; }
        if (i == g_mlkSiteUsed && g_mlkSiteUsed < 8) { g_mlkSite[g_mlkSiteUsed].lr = lr; g_mlkSite[g_mlkSiteUsed].n = 1; g_mlkSiteUsed++; }
    }
}

static void qm_unlock_hook(void* m)
{
    if (m != qmLockPtr()) { qm_unlock_orig(m); return; }
    int cls = qmCls();
    if (cls == 0 && g_qmSkipDepth > 0)   // скип — только у самого GT (парность!)
    {
        uint64_t site = (((uintptr_t)__builtin_return_address(0) - g_libGTASA) & 0xFFFFFFFFull) - 4;
        // 0x78D388 — парный проверке; 0x78C570/0x78C5A8 — Reset/~Token; 0x78D278 —
        // отпуск внутри ApplyQueued (страховка, если apply-хук когда-то уйдёт в оригинал).
        if (site == 0x78D388ull || site == 0x78D278ull || site == 0x78C570ull || site == 0x78C5A8ull)
        {
            __atomic_sub_fetch(&g_qmSkipDepth, 1, __ATOMIC_RELAXED);
            if (g_fxFlags.rqwperf) g_mlkSkipUnlock++;
            return;
        }
    }
    // b372: сброс кольца закончен — снимаем ворота. Единственный unlock сразу после
    // P=W=R=начало (BL @0x78D070 в блоке сброса RunThread) → site = LR-4 = 0x78D070.
    else if (cls == 1 && __atomic_load_n(&g_qmResetGate, __ATOMIC_RELAXED))
    {
        uint64_t site = (((uintptr_t)__builtin_return_address(0) - g_libGTASA) & 0xFFFFFFFFull) - 4;
        if (site == 0x78D070ull) __atomic_store_n(&g_qmResetGate, 0, __ATOMIC_RELAXED);
    }
    qm_unlock_orig(m);
    if (cls == 2) __atomic_sub_fetch(&g_qmOthers, 1, __ATOMIC_RELAXED);
}

// Скипнутая публикация: P = W (release), token = 0, и — если тесно — флаг
// переполнения и ожидание места РОВНО как в оригинале ApplyQueued @0x78D244.
static void qm_apply_hook(void* q, uint64_t* token)
{
    if ((char*)q + 1068 == (char*)qmLockPtr() && g_qmSkipDepth > 0 && qmCls() == 0
        && token && (void*)(*token) == q)
    {
        uint64_t w = *(volatile uint64_t*)((char*)q + 1128);
        __atomic_store_n((uint64_t*)((char*)q + 1120), w, __ATOMIC_RELEASE);
        __atomic_sub_fetch(&g_qmSkipDepth, 1, __ATOMIC_RELAXED);   // b372: заявка снята
        *token = 0;
        if (w + 1024 > *(uint64_t*)((char*)q + 1048))
        {
            __atomic_store_n((uint8_t*)((char*)q + 1064), 1, __ATOMIC_RELEASE);
            if (OS_SemaphoreWait_orig) OS_SemaphoreWait_orig(*(void**)(g_libGTASA + 0xD13AA0));
        }
        return;
    }
    qm_apply_orig(q, token);
}

// ============================================================================
// b372 (16.10.2026): ЧЁРНЫЕ ТЕКСТУРЫ ПРИ ПОВОРОТЕ КАМЕРЫ — ГОНКА СО СБРОСОМ КОЛЬЦА.
// Жалоба игрока (тюрьма): «при повороте срабатывает чёрное» — вся сцена на 1 кадр
// тёмная, потом сама возвращается (кадр ev_3873: стена плоская чёрная, текстуры
// живы только на руке педа). Замер A/B (blackab.sh, камеру крутили adb-swipe'ом,
// 80 с на плечо, метрика «мигнувшая чернота»): rqlockfree=0 → 3 мигания, пик 0.60 %
// экрана; rqlockfree=1 → 155 миганий, 125 кадров с пятном >1.5 %, пик 2.75 %.
// Значит источник — НАШ скип замка, а не текстуры/материалы.
//
// МЕХАНИЗМ. Сброс кольца живёт в RenderQueue::RunThread @0x78CF90 (блок при флаге
// flush, IDA 16.10):
//   0x78D010 lock(q+1068)  → добор очереди [R,P) (0x78D018–0x78D050)
//   → 0x78D054 RQIndexBuffer::SetSafe → 0x78D058 RQVertexBuffer::SetSafe
//   → 0x78D064/68/6C  P=W=R=начало (q[130]) → 0x78D070 unlock → post семафора 0.
// Пачка GT (QueueCommand: замок ctor 0x78D320/0x78D3C0 … ApplyQueued) пишет буфер
// БЕЗ замка (наш скип). Если сброс попадает ВНУТРЬ этой записи, W уезжает на начало,
// а хвост пачки ложится по старым адресам → команда движка (загрузка/привязка
// текстуры и т.п.) теряется ровно на кадр → чёрный кадр у ВСЕХ объектов сразу.
// Крупнейший писатель кольца — наш слой (2–8 пакетов по 150–230 КБ за кадр), он же
// чаще всех доводит W до конца и ВЫЗЫВАЕТ сброс — потому и «срабатывает при повороте».
//
// ЛЕЧЕНИЕ — ворота сброса (протокол Деккера, seq_cst с ОБЕИХ сторон):
//   производитель (GT, скип замка): g_qmSkipDepth++ (seq_cst) ПОТОМ читает ворота;
//     если ворота стоят — откат заявки и берём НАСТОЯЩИЙ замок (сброс его держит);
//   потребитель (RQ, блок сброса, под настоящим замком): ставит ворота (seq_cst),
//     ждёт g_qmSkipDepth == 0 (не дольше 3 мс), добирает опубликованное [R,P) —
//     и ТОЛЬКО ПОТОМ движок обнуляет кольцо.
// Total order seq_cst гарантирует: либо GT увидит ворота, либо RQ увидит заявку.
// Ворота снимаются на unlock блока сброса (сайт 0x78D070) + страховка по времени
// (5 мс) в начале ProcessAll. Стоимость в норме — ноль: замок берётся только те
// ~12 раз/с, когда кольцо и так переполнилось.
// rqresetgate=0 — выключить (для A/B). Прибор — строка [FLKW], поля gate=…
// ============================================================================
static inline void* qmQueuePtr()   // сам объект RenderQueue (без +1068)
{
    uint64_t rq = *(volatile uint64_t*)(g_libGTASA + 0xD13A98);
    return rq ? (void*)rq : nullptr;
}

// Добор очереди ПОД УЖЕ ВЗЯТЫМ замком — ровно цикл движка 0x78D018–0x78D050
// (обработчик из таблицы объекта + запись нового курсора чтения). Нужен здесь
// потому, что после нашего ожидания в кольце появляются опубликованные команды,
// которые сброс иначе просто обнулил бы (потеря = тот же чёрный кадр).
static uint64_t qmDrainLocked(void* q)
{
    if (!q || !pOS_CanGameRender) return 0;
    void** tbl = (void**)q;
    volatile uint64_t* pcur = (volatile uint64_t*)((char*)q + 139 * 8);   // R
    volatile uint64_t* pend = (volatile uint64_t*)((char*)q + 140 * 8);   // P
    uint64_t n = 0, lim = mcNowNs() + 4000000ull;
    while (*pcur < *pend)
    {
        if (mcNowNs() > lim) break;                    // сброс не задерживаем дольше 4 мс
        if (!(pOS_CanGameRender() & 1)) continue;      // как движок: ждём «можно рисовать»
        __atomic_thread_fence(__ATOMIC_ACQUIRE);       // порядок «данные → P» (release у GT)
        uint64_t c = *pcur;
        unsigned short id = *(unsigned short*)c;
        void* p = (void*)(c + 4);
        if (id >= 52) break;                           // мусор — не рискуем
        ((void (*)(void**))tbl[id])(&p);
        if (id == 14) FlkNoteBigDraw(c);               // b489: учёт и в доборе сброса
        *pcur = (uint64_t)p;
        g_rqAppBytes += (uint64_t)p - c;               // b366: сверка с игровым потоком
        n++;
    }
    return n;
}

// Ворота сброса. SetSafe(индекс) вызывается движком РОВНО из одного места — из
// блока сброса RunThread (BL @0x78D054, IDA: xref единственный), там же и под
// настоящим замком очереди, на потоке RQ. Больше нас этот хук нигде не касается.
static uint64_t (*qm_setsafe_orig)() = nullptr;
static uint64_t qm_setsafe_hook()
{
    uint64_t site = (((uintptr_t)__builtin_return_address(0) - g_libGTASA) & 0xFFFFFFFFull) - 4;
    if (site == 0x78D054ull)
    {
        g_qmSetsafe++;
        // b373: сколько опубликованного ещё висит в кольце (сброс его сотрёт).
        // Считаем ВСЕГДА (в обоих плечах опыта): при выключенных воротах это и есть
        // прямой счётчик потерь, при включённых — то, что спасает добор.
        void* q = qmQueuePtr();
        uint64_t r0 = __atomic_load_n((uint64_t*)((char*)q + 1112), __ATOMIC_RELAXED);
        uint64_t p0 = __atomic_load_n((uint64_t*)((char*)q + 1120), __ATOMIC_RELAXED);
        // b492: ТОЧНЫЙ ДЕТЕКТОР ПОТЕРИ. Сброс обнулит W=P=R=начало; всё, что
        // GT записал ПОСЛЕ P (W>P), дренаж не видел и не исполнит — эти байты
        // будут стёрты. Ловим сам момент: сброс при недописанной команде.
        {
            const uint64_t w0 = __atomic_load_n((uint64_t*)((char*)q + 1128), __ATOMIC_RELAXED);
            if (w0 > p0)
            {
                static uint64_t s_nUnpub = 0, s_nUnpubBytes = 0, s_nUnpubMax = 0;
                s_nUnpub++; s_nUnpubBytes += w0 - p0;
                if (w0 - p0 > s_nUnpubMax) s_nUnpubMax = w0 - p0;
                if (s_nUnpub <= 200)
                    Log("[FLKB] СБРОС при недописанной команде: W-P=%llu байт (P=%llx W=%llx R=%llx) — эти байты стёрты",
                        (unsigned long long)(w0 - p0),
                        (unsigned long long)p0, (unsigned long long)w0,
                        (unsigned long long)r0);
            }
        }
        uint64_t pend = (p0 > r0) ? (p0 - r0) : 0;
        if (pend)
        {
            g_qmPendHit++;
            g_qmPendBytes += pend;
            if (pend > g_qmPendMax) g_qmPendMax = pend;
        }
        if (__atomic_load_n(&g_qmSkipDepth, __ATOMIC_SEQ_CST) > 0) g_qmInFlight++;
    }
    if (g_fxFlags.rqresetgate && !g_qmGateOff && site == 0x78D054ull)
    {
        __atomic_store_n(&g_qmResetGate, 1, __ATOMIC_SEQ_CST);   // 1) ворота — ДО чтения заявок
        uint64_t t0 = mcNowNs();
        __atomic_store_n(&g_qmGateNs, t0, __ATOMIC_RELAXED);
        while (__atomic_load_n(&g_qmSkipDepth, __ATOMIC_SEQ_CST) > 0)   // 2) ждём пачки GT
        {
            if (mcNowNs() - t0 > 3000000ull)
            {
                g_qmGateTimeout++;
                if (++g_qmGateConsec > 50)   // серия отказов — ворота нерабочие, снимаем совсем
                {
                    g_qmGateOff = 1;
                    Log("[RQW] b372: ворота сброса ВЫКЛ (серия отказов %llu)",
                        (unsigned long long)g_qmGateTimeout);
                }
                break;
            }
#if defined(__aarch64__)
            __asm__ __volatile__("yield");
#endif
        }
        if (__atomic_load_n(&g_qmSkipDepth, __ATOMIC_RELAXED) == 0) g_qmGateConsec = 0;
        uint64_t d = mcNowNs() - t0;
        if (d > 2000)
        {
            g_qmGateWaits++;
            g_qmGateWaitNs += d;
            if (d > g_qmGateWaitMaxNs) g_qmGateWaitMaxNs = d;
        }
        g_qmGateRedrain += qmDrainLocked(qmQueuePtr());   // 3) добор: сброс не должен терять
    }
    return qm_setsafe_orig();
}

void InstallMiscHooks()
{

    CHook::InlineHook("_ZN15CClumpModelInfo14GetFrameFromIdEP7RpClumpi", &CClumpModelInfo__GetFrameFromId_hook, &CClumpModelInfo__GetFrameFromId);

    CHook::Redirect("_Z10GetTexturePKc", &CUtil::GetTexture);

    CHook::InlineHook("_ZN22TextureDatabaseRuntime8GetEntryEPKcRb", &CTextureDatabaseRuntime__GetEntry_hook, &CTextureDatabaseRuntime__GetEntry);
    CHook::InlineHook("_ZN19CUpsideDownCarCheck15IsCarUpsideDownEPK8CVehicle", &CUpsideDownCarCheck__IsCarUpsideDown_hook, &CUpsideDownCarCheck__IsCarUpsideDown);

    CHook::InlineHook("_ZN12CAudioEngine7ServiceEv", &CAudioEngine__Service_hook, &CAudioEngine__Service);

    CHook::InlineHook("_ZN21CAEVehicleAudioEntity16GetAccelAndBrakeER14cVehicleParams", &CAEVehicleAudioEntity__GetAccelAndBrake_hook, &CAEVehicleAudioEntity__GetAccelAndBrake);

    CHook::InlineHook("_ZN13FxEmitterBP_c6RenderEP8RwCamerajfh", &FxEmitterBP_c__Render_hook,
                      &FxEmitterBP_c__Render);
    // Прибор FX-пула: лог, если FxRwMatrixCreate вернул NULL.
    CHook::InlineHook("_ZN11FxManager_c16FxRwMatrixCreateEv", &FxManager_FxRwMatrixCreate_hook,
                      &FxManager_FxRwMatrixCreate);

    CHook::InlineHook("_Z15GetMeshPriorityPK6RpMesh", &GetMeshPriority_hook, &GetMeshPriority);

    // b343: живой A/B-пульт эффектов (fx.ini) — блок FxFlags выше
    CHook::InlineHook("_Z13RenderEffectsv", &fxCut_RenderEffects_hook, &fxCut_RenderEffects);
    CHook::InlineHook("_ZN8CCoronas6RenderEv", &fxCut_CoronasRender_hook, &fxCut_CoronasRender);
    CHook::InlineHook("_ZN8CCoronas17RenderReflectionsEv", &fxCut_CoronasRenderReflections_hook, &fxCut_CoronasRenderReflections);
    CHook::InlineHook("_ZN8CWeather17RenderRainStreaksEv", &fxCut_RenderRainStreaks_hook, &fxCut_RenderRainStreaks);
    CHook::InlineHook("_ZN11CWaterLevel11RenderWaterEv", &fxCut_RenderWater_hook, &fxCut_RenderWater);
    CHook::InlineHook("_ZN4Fx_c6RenderEP8RwCamerah", &fxCut_FxRender_hook, &fxCut_FxRender);
    CHook::InlineHook("_ZN12CPostEffects12MobileRenderEv", &fxCut_MobileRender_hook, &fxCut_MobileRender);
    // b345: тяжёлые проходы (отражения = повторный рендер сцены, реальные тени, смаз)
    CHook::InlineHook("_ZN8CMirrors16RenderReflBufferEb", &fxCut_MirrorReflBuffer_hook, &fxCut_MirrorReflBuffer);
    CHook::InlineHook("_ZN8CMirrors18RenderMirrorBufferEb", &fxCut_MirrorBuffer_hook, &fxCut_MirrorBuffer);
    CHook::InlineHook("_ZN22CRealTimeShadowManager17DoShadowThisFrameEP9CPhysical", &fxCut_DoShadowThisFrame_hook, &fxCut_DoShadowThisFrame);
    CHook::InlineHook("_ZN7CCamera16RenderMotionBlurEv", &fxCut_RenderMotionBlur_hook, &fxCut_RenderMotionBlur);
    // b353: небо/свет/частицы — цели из списка вырезанного у sampunity
    fxCut_CloudsRender = nullptr; fxCut_RenderSkyPolys = nullptr;
    fxCut_MovingFogUpdate = nullptr; fxCut_MovingFogRender = nullptr;
    fxCut_BrightLightsRender = nullptr; fxCut_StoreCarLightShadow = nullptr;
    fxCut_AddParticleV = nullptr; fxCut_AddParticleM = nullptr;
    CHook::InlineHook("_ZN7CClouds6RenderEv", &fxCut_CloudsRender_hook, &fxCut_CloudsRender);
    CHook::InlineHook("_ZN7CClouds14RenderSkyPolysEv", &fxCut_RenderSkyPolys_hook, &fxCut_RenderSkyPolys);
    CHook::InlineHook("_ZN7CClouds16MovingFog_UpdateEv", &fxCut_MovingFogUpdate_hook, &fxCut_MovingFogUpdate);
    CHook::InlineHook("_ZN7CClouds15MovingFogRenderEv", &fxCut_MovingFogRender_hook, &fxCut_MovingFogRender);
    CHook::InlineHook("_ZN13CBrightLights6RenderEv", &fxCut_BrightLightsRender_hook, &fxCut_BrightLightsRender);
    CHook::InlineHook("_ZN8CShadows19StoreCarLightShadowEP8CVehicleiP9RwTextureP7CVectorffffhhhf", &fxCut_StoreCarLightShadow_hook, &fxCut_StoreCarLightShadow);
    CHook::InlineHook("_ZN10FxSystem_c11AddParticleEP5RwV3dS1_fP11FxPrtMult_cfffh", &fxCut_AddParticleV_hook, &fxCut_AddParticleV);
    CHook::InlineHook("_ZN10FxSystem_c11AddParticleEP11RwMatrixTagP5RwV3dfP11FxPrtMult_cfffh", &fxCut_AddParticleM_hook, &fxCut_AddParticleM);
    if (!fxCut_CloudsRender) Log("[HOOK] CClouds::Render НЕ встал (символ не найден)");
    if (!fxCut_RenderSkyPolys) Log("[HOOK] CClouds::RenderSkyPolys НЕ встал");
    if (!fxCut_MovingFogUpdate) Log("[HOOK] CClouds::MovingFog_Update НЕ встал");
    if (!fxCut_MovingFogRender) Log("[HOOK] CClouds::MovingFogRender НЕ встал");
    if (!fxCut_BrightLightsRender) Log("[HOOK] CBrightLights::Render НЕ встал");
    if (!fxCut_StoreCarLightShadow) Log("[HOOK] CShadows::StoreCarLightShadow НЕ встал");
    if (!fxCut_AddParticleV) Log("[HOOK] FxSystem_c::AddParticle(vec) НЕ встал");
    if (!fxCut_AddParticleM) Log("[HOOK] FxSystem_c::AddParticle(mat) НЕ встал");
    // b354: остальные проходы кадра — цели «базы» 21.5 мс из теста fxcut
    fxCut_RenderBottomFromHeight = nullptr; fxCut_BindShadowRenderTarget = nullptr;
    fxCut_ResolveShadowTarget = nullptr; fxCut_RenderStaticShadows = nullptr;
    fxCut_RenderStoredShadows = nullptr; fxCut_PlantMgrRender = nullptr;
    fxCut_CarFXPreRender = nullptr; fxCut_BreakManagerRender = nullptr;
    fxCut_MovingThingsRender = nullptr;
    CHook::InlineHook("_ZN7CClouds22RenderBottomFromHeightEv", &fxCut_RenderBottomFromHeight_hook, &fxCut_RenderBottomFromHeight);
    CHook::InlineHook("_Z26emu_BindShadowRenderTargetv", &fxCut_BindShadowRenderTarget_hook, &fxCut_BindShadowRenderTarget);
    CHook::InlineHook("_Z23emu_ResolveShadowTargetf", &fxCut_ResolveShadowTarget_hook, &fxCut_ResolveShadowTarget);
    CHook::InlineHook("_ZN8CShadows19RenderStaticShadowsEb", &fxCut_RenderStaticShadows_hook, &fxCut_RenderStaticShadows);
    CHook::InlineHook("_ZN8CShadows19RenderStoredShadowsEb", &fxCut_RenderStoredShadows_hook, &fxCut_RenderStoredShadows);
    CHook::InlineHook("_ZN9CPlantMgr6RenderEv", &fxCut_PlantMgrRender_hook, &fxCut_PlantMgrRender);
    CHook::InlineHook("_ZN14CCarFXRenderer15PreRenderUpdateEv", &fxCut_CarFXPreRender_hook, &fxCut_CarFXPreRender);
    CHook::InlineHook("_ZN14BreakManager_c6RenderEh", &fxCut_BreakManagerRender_hook, &fxCut_BreakManagerRender);
    CHook::InlineHook("_ZN13CMovingThings19Render_BeforeCloudsEv", &fxCut_MovingThingsRender_hook, &fxCut_MovingThingsRender);
    if (!fxCut_RenderBottomFromHeight) Log("[HOOK] CClouds::RenderBottomFromHeight НЕ встал");
    if (!fxCut_BindShadowRenderTarget) Log("[HOOK] emu_BindShadowRenderTarget НЕ встал");
    if (!fxCut_ResolveShadowTarget) Log("[HOOK] emu_ResolveShadowTarget НЕ встал");
    if (!fxCut_RenderStaticShadows) Log("[HOOK] CShadows::RenderStaticShadows НЕ встал");
    if (!fxCut_RenderStoredShadows) Log("[HOOK] CShadows::RenderStoredShadows НЕ встал");
    if (!fxCut_PlantMgrRender) Log("[HOOK] CPlantMgr::Render НЕ встал");
    if (!fxCut_CarFXPreRender) Log("[HOOK] CCarFXRenderer::PreRenderUpdate НЕ встал");
    if (!fxCut_BreakManagerRender) Log("[HOOK] BreakManager_c::Render НЕ встал");
    if (!fxCut_MovingThingsRender) Log("[HOOK] CMovingThings::Render_BeforeClouds НЕ встал");
    // b346/b513 (H7): срез геометрии — секторы статичной карты. Второй хук на
    // _Z27AtomicDefaultRenderCallBackP8RpAtomic СНЯТ: символ уже занят краш-фиксом
    // (:4726), shadowhook отказывает на занятом адресе, и в логе навсегда было
    // «НЕ встал» — ложный отказ, мешавший проверке установок. Счётчик вызовов
    // перенесён в AtomicDefaultRenderCallBack_hook (см. :3110).
    fxCut_SectorRender = nullptr;
    CHook::InlineHook("_Z30_rpSectorDefaultRenderCallBackP13RpWorldSector", &fxCut_SectorRender_hook, &fxCut_SectorRender);
    // b347: если символ не найден, shadowhook молча ничего не делает — логируем
    if (!fxCut_SectorRender) Log("[HOOK] _rpSectorDefaultRenderCallBack НЕ встал (символ не найден)");
    // b348: прибор эмуляции GL (весь путь рисования движка)
    perf_emu_glBegin = nullptr; perf_emu_glEndInternal = nullptr;
    CHook::InlineHook("_Z11emu_glBeginj", &perf_emu_glBegin_hook, &perf_emu_glBegin);
    CHook::InlineHook("_Z17emu_glEndInternalv", &perf_emu_glEndInternal_hook, &perf_emu_glEndInternal);
    if (!perf_emu_glBegin) Log("[HOOK] emu_glBegin НЕ встал (символ не найден)");
    if (!perf_emu_glEndInternal) Log("[HOOK] emu_glEndInternal НЕ встал (символ не найден)");
    // b349: прибор переигрывания очереди команд рендера
    rq_ProcessAll = nullptr;
    CHook::InlineHook("_ZN11RenderQueue10ProcessAllEv", &rq_ProcessAll_hook, &rq_ProcessAll);
    if (!rq_ProcessAll) Log("[HOOK] RenderQueue::ProcessAll НЕ встал (символ не найден)");
    else Log("[RQ] b352: быстрый путь пустой очереди ВКЛ (без замка)");
    // b358: холостой eglMakeCurrent в цикле RenderQueue::RunThread (см. блок выше).
    // GOT-слоты движка (IDA): 0x8401A0 → OS_ThreadMakeCurrent, 0x84E7C8 → OS_ThreadUnmakeCurrent.
    OS_ThreadMakeCurrent_orig = nullptr; OS_ThreadUnmakeCurrent_orig = nullptr;
    CHook::InstallPLT(g_libGTASA + 0x8401A0, (uintptr_t)OS_ThreadMakeCurrent_hook,   (uintptr_t*)&OS_ThreadMakeCurrent_orig);
    CHook::InstallPLT(g_libGTASA + 0x84E7C8, (uintptr_t)OS_ThreadUnmakeCurrent_hook, (uintptr_t*)&OS_ThreadUnmakeCurrent_orig);
    if (!OS_ThreadMakeCurrent_orig) Log("[HOOK] OS_ThreadMakeCurrent НЕ встал");
    else Log("[MC] b358: скип холостых makeCurrent (mqskip=%d)", (int)g_fxFlags.mqskip);

    // b359: шов GT↔RenderQueue — семафоры Finish/очереди и сон 30 мкс (см. блок выше).
    // GOT-слоты движка (IDA): 0x83F4F8 → OS_SemaphoreWait, 0x83F4E8 → OS_SemaphorePost,
    // 0x83F4F0 → OS_ThreadSleep.
    OS_SemaphoreWait_orig = nullptr; OS_SemaphorePost_orig = nullptr; OS_ThreadSleep_orig = nullptr;
    CHook::InstallPLT(g_libGTASA + 0x83F4F8, (uintptr_t)OS_SemaphoreWait_hook, (uintptr_t*)&OS_SemaphoreWait_orig);
    CHook::InstallPLT(g_libGTASA + 0x83F4E8, (uintptr_t)OS_SemaphorePost_hook, (uintptr_t*)&OS_SemaphorePost_orig);
    CHook::InstallPLT(g_libGTASA + 0x83F4F0, (uintptr_t)OS_ThreadSleep_hook,   (uintptr_t*)&OS_ThreadSleep_orig);
    if (!OS_SemaphoreWait_orig || !OS_SemaphorePost_orig || !OS_ThreadSleep_orig)
        Log("[HOOK] b359: семафоры/сон НЕ встали");
    else Log("[RQW] b359: приборы шва GT↔RQ (rqwperf=%d, rqsleep=%d)",
             (int)g_fxFlags.rqwperf, (int)g_fxFlags.rqsleep);
    // b360: тик приложения — живой a1 и перепись снов (см. блок выше).
    // GOT-слот движка (IDA): 0x8401D8 → OS_ApplicationTick.
    OS_ApplicationTick_orig = nullptr;
    CHook::InstallPLT(g_libGTASA + 0x8401D8, (uintptr_t)OS_ApplicationTick_hook, (uintptr_t*)&OS_ApplicationTick_orig);
    if (!OS_ApplicationTick_orig) Log("[HOOK] b360: OS_ApplicationTick НЕ встал");
    else Log("[SLP] b360: перепись снов + a1 (rqwperf=%d)", (int)g_fxFlags.rqwperf);
    // b361: поток-сэмплер сна (см. блок выше) — стартует один раз, молчит без rqwperf
    {
        pthread_t th;
        if (pthread_create(&th, nullptr, wchSamplerThread, nullptr) == 0) pthread_detach(th);
        else Log("[WCH] b361: поток-сэмплер НЕ создан");
    }
    // b362: замок очереди рендера — прибор [MLK] + скип у игрового потока (см. блок выше).
    // GOT-слоты (по байтам PLT-заглушек): 0x84E770 → std::mutex::lock,
    // 0x84E778 → std::mutex::unlock, 0x8401B8 → RenderQueue::ApplyQueued.
    pthread_key_create(&g_qmClsKey, nullptr); g_qmClsKeyOk = 1;
    qm_lock_orig = nullptr; qm_unlock_orig = nullptr; qm_apply_orig = nullptr;
    CHook::InstallPLT(g_libGTASA + 0x84E770, (uintptr_t)qm_lock_hook,   (uintptr_t*)&qm_lock_orig);
    CHook::InstallPLT(g_libGTASA + 0x84E778, (uintptr_t)qm_unlock_hook, (uintptr_t*)&qm_unlock_orig);
    CHook::InstallPLT(g_libGTASA + 0x8401B8, (uintptr_t)qm_apply_hook,  (uintptr_t*)&qm_apply_orig);
    if (!qm_lock_orig || !qm_unlock_orig || !qm_apply_orig)
        Log("[HOOK] b362: замок очереди НЕ встал");
    else Log("[MLK] b362: прибор замка очереди + скип у GT (rqlockfree=%d)", (int)g_fxFlags.rqlockfree);
    // b372: ВОРОТА СБРОСА КОЛЬЦА — лечение чёрных текстур при повороте (см. блок выше).
    // GOT-слот 0x84E7B8 → RQIndexBuffer::SetSafe (PLT-заглушка 0x813AF0, из движка
    // вызывается ровно один раз — из блока сброса RunThread @0x78D054).
    qm_setsafe_orig = nullptr;
    CHook::InstallPLT(g_libGTASA + 0x84E7B8, (uintptr_t)qm_setsafe_hook, (uintptr_t*)&qm_setsafe_orig);
    if (!qm_setsafe_orig) Log("[HOOK] b372: ворота сброса НЕ встали (SetSafe не найден)");
    else Log("[RQW] b372: ворота сброса кольца (rqresetgate=%d)", (int)g_fxFlags.rqresetgate);

}
#include <EGL/egl.h>
#include <GLES2/gl2.h>   // If using OpenGL ES 2.0 or 3.0

// b520 (H11): проверка установок функциональных хуков. Раньше проверялся
// только DoRWStuffEndOfFrame; если хук не встал, функция молча не работала
// (нет чата/кнопок/сноса зданий) и в логе не было ни строки. Теперь после
// таблицы установок каждый ключевой orig проверяется и печатается [HOOK].
template <typename T>
static void CheckHookInstalled(const char* szName, T pOrig)
{
    if (pOrig == nullptr)
        Log("[HOOK] %s НЕ встал (символ/адрес)", szName);
}

void InstallHooks()
{
    CHook::InlineHook("_Z13Render2dStuffv", &Render2dStuff_hook, &Render2dStuff);
    // b494: хук конца кадра — наш слой рисуется до оригинального показа
    CHook::InlineHook("_Z19DoRWStuffEndOfFrameb", &DoRWStuffEndOfFrame_hook, &DoRWStuffEndOfFrame_orig);
    if (!DoRWStuffEndOfFrame_orig) Log("[HOOK] b494: DoRWStuffEndOfFrame НЕ найден — uiend не сработает");
    else Log("[HOOK] b494: DoRWStuffEndOfFrame hooked (uiend=%d)", g_bUiEnd);
    //CHook::InlineHook("_Z13RenderEffectsv", &RenderEffects_hook, &RenderEffects);
    CHook::InlineHook("_Z14AND_TouchEventiiii", &AND_TouchEvent_hook, &AND_TouchEvent);

    CHook::Redirect("_ZN11CHudColours12GetIntColourEh", &CHudColours__GetIntColour); // dangerous
    CHook::Redirect("_ZN6CRadar19GetRadarTraceColourEjhh", &CRadar__GetRadarTraceColor); // dangerous
    CHook::InlineHook("_ZN6CRadar12SetCoordBlipE9eBlipType7CVectorj12eBlipDisplayPc",
                      &CRadar__SetCoordBlip_hook, &CRadar__SetCoordBlip);
    CHook::InlineHook("_ZN6CRadar20DrawRadarGangOverlayEb", &CRadar_DrawRadarGangOverlay_hook, &CRadar_DrawRadarGangOverlay);

#if  0
    CHook::InlineHook(g_libGTASA + 0x005AA200 + 1, &CFont_PrintString_hook, &CFont_PrintString);
#else
    CHook::InlineHook(g_libGTASA + 0x5D6EC4, &CFont_PrintString_hook, &CFont_PrintString);
#endif

    //?they removef the exit button
    //CHook::InlineHook("_ZN14MainMenuScreen6OnExitEv", &MainMenuScreen__OnExit_hook, &MainMenuScreen__OnExit);

    CHook::InlineHook("_ZN17CTaskSimpleUseGun17RemoveStanceAnimsEP4CPedf", &CTaskSimpleUseGun__RemoveStanceAnims_hook, &CTaskSimpleUseGun__RemoveStanceAnims);

    // Bullet sync
    //CHook::InlineHook("_ZN7CWeapon14FireInstantHitEP7CEntityP7CVectorS3_S1_S3_S3_bb", &CWeapon__FireInstantHit_hook, &CWeapon__FireInstantHit);
    CHook::InstallPLT(g_libGTASA+0x844688, &CWeapon__FireInstantHit_hook, &CWeapon__FireInstantHit);
    CHook::InstallPLT(g_libGTASA+0x84D150, &CWeapon__FireSniper_hook, &CWeapon__FireSniper);
    CHook::InlineHook("_ZN6CWorld18ProcessLineOfSightERK7CVectorS2_R9CColPointRP7CEntitybbbbbbbb", &CWorld__ProcessLineOfSight_hook, &CWorld__ProcessLineOfSight);
    CHook::InlineHook("_ZN28CPedDamageResponseCalculator21ComputeDamageResponseEP4CPedR18CPedDamageResponseb", &CPedDamageResponseCalculator__ComputeDamageResponse_hook, &CPedDamageResponseCalculator__ComputeDamageResponse);
    CHook::InlineHook("_ZN7CWeapon18ProcessLineOfSightERK7CVectorS2_R9CColPointRP7CEntity11eWeaponTypeS6_bbbbbbb", &CWeapon__ProcessLineOfSight_hook, &CWeapon__ProcessLineOfSight);
    CHook::InlineHook("_ZN11CBulletInfo9AddBulletEP7CEntity11eWeaponType7CVectorS3_", &CBulletInfo_AddBullet_hook, &CBulletInfo_AddBullet);

    // Снос стандартных зданий сервером (RPC 43): без этого хука сносились только те
    // здания, что уже стоят в мире, а подгружаемые стримингом возвращались обратно.
    CHook::InlineHook("_ZN11CFileLoader18LoadObjectInstanceEP19CFileObjectInstancePKc", &CFileLoader__LoadObjectInstance_hook, &CFileLoader__LoadObjectInstance);

    CHook::InlineHook("_ZN6CRadar9ClearBlipEi", &CRadar_ClearBlip_hook, &CRadar_ClearBlip);

    CHook::InlineHook("_ZN10CCollision19ProcessVerticalLineERK8CColLineRK7CMatrixR9CColModelR9CColPointRfbbP15CStoredCollPoly", &CCollision__ProcessVerticalLine_hook, &CCollision__ProcessVerticalLine);

    CHook::InlineHook("_ZN16CTaskSimpleGetUp10ProcessPedEP4CPed", &CTaskSimpleGetUp__ProcessPed_hook, &CTaskSimpleGetUp__ProcessPed); // CTaskSimpleGetUp::ProcessPed
    CHook::InlineHook("_ZN7CObject6RenderEv", &CObject_Render_hook, & CObject_Render);
    // b315: пер-объектная дистанция отрисовки (см. SetupMapEntityVisibility_hook)
    CHook::InlineHook("_ZN9CRenderer24SetupMapEntityVisibilityEP7CEntityP14CBaseModelInfofb", &SetupMapEntityVisibility_hook, &SetupMapEntityVisibility);

    CHook::InlineHook("_ZN4CCam7ProcessEv", CCam__Process_hook, &CCam__Process);

    CHook::Redirect("_Z19PlayerIsEnteringCarv", &PlayerIsEnteringCar);
    if(*(uint8_t *)(g_libGTASA + 0xD13C60))
    {
        CHook::Redirect("_ZNK14TextureListing11GetMipCountEv", &getmip);
    }
    /*
    if (!eglGetProcAddress("glAlphaFuncQCOM")) {
        // If "glAlphaFuncQCOM" is not available, try "glAlphaFunc"

        if (eglGetProcAddress("glAlphaFunc")) {
            // If "glAlphaFunc" is found, store the address in the global library
            *((void**)(g_libGTASA + 0xD13CD8)) = (void*)eglGetProcAddress("glAlphaFunc");
        } else {
            // If neither function is available, hook the fallback symbol
            CHook::Redirect("_Z25RQ_Command_rqSetAlphaTestRPc", &RQCommand_rqSetAlphaTest);
        }
    }
     */

    CHook::Redirect("_ZN4CHID12GetInputTypeEv", &GetInputType);

    //CHook::InlineHook("_ZN9CRenderer24RenderEverythingBarRoadsEv", &CRenderer_RenderEverythingBarRoads_hook, &CRenderer_RenderEverythingBarRoads);

#if VER_x32
    CHook::InlineHook("_ZN14CAnimBlendNode12FindKeyFrameEf", &CAnimBlendNode__FindKeyFrame_hook, &CAnimBlendNode__FindKeyFrame);
    CHook::InlineHook("_ZN15CClumpModelInfo14GetFrameFromIdEP7RpClumpi", &CClumpModelInfo_GetFrameFromId_hook, &CClumpModelInfo_GetFrameFromId);
#endif


    CHook::InlineHook("_Z23RwResourcesFreeResEntryP10RwResEntry", &RwResourcesFreeResEntry_hook,
                      &RwResourcesFreeResEntry);

    ms_fAspectRatio = (float *) (g_libGTASA + 0xC6DC70);
    CHook::InlineHook("_ZN4CHud14DrawCrossHairsEv", &DrawCrosshair_hook, &DrawCrosshair);

    // retexture
    //CHook::InlineHook("_ZN7CEntity6RenderEv", &CEntity_Render_hook, &CEntity_Render);
    CHook::InstallPLT(g_libGTASA + 0x841A88, &CEntity_Render_hook, &CEntity_Render);

    //CHook::InlineHook("_ZN26CAEGlobalWeaponAudioEntity21ServiceAmbientGunFireEv", &TaskEnterVehicleHook, &TaskEnterVehicle);
    //idk what uses of this but skip for now
    // CHook::Write(g_libGTASA + 0x5DF790, 0x90000AA9);
    //CHook::Write(g_libGTASA + 0x5DF794, 0xBD48D521);


    CHook::InlineHook("_ZN5CDraw6SetFOVEfb", &CDraw__SetFOV_hook, &CDraw__SetFOV);
    CHook::InlineHook("_ZN10CStreaming5Init2Ev", &CStreaming__Init2_hook, &CStreaming__Init2);

    //CHook::InlineHook("mpg123_param", &mpg123_param_hook, &mpg123_param);

    CHook::InlineHook("_ZN4CPad27CycleCameraModeDownJustDownEv",
                      CPad__CycleCameraModeDownJustDown_hook, &CPad__CycleCameraModeDownJustDown);

    //CHook::InlineHook("_ZN4CCam7ProcessEv", CCam__Process_hook, &CCam__Process);


    CHook::NOP(g_libGTASA + 0x716AD0, 1); // Game - SocialClub

    //CHook::InlineHook("_ZN6CRadar9ClearBlipEi", CRadar__ClearBlip_hook, &CRadar__ClearBlip);
    CHook::InlineHook("_ZN6CRadar13DrawRadarMaskEv", &DrawRadarMask_hook, &DrawRadarMask);
    CHook::InlineHook("_ZN6CRadar15LimitRadarPointER9CVector2D", &CRadar__LimitRadarPoint_hook, &CRadar__LimitRadarPoint);
    CHook::InlineHook("_ZN6CRadar15DrawRadarSpriteEtffh", (uintptr_t) CRadar__DrawRadarSprite_hook,
                      (uintptr_t *) &CRadar__DrawRadarSprite);

    // b303: здесь был ПОВТОРНЫЙ InlineHook("_ZN7CObject6RenderEv") — тот же хук уже
    // стоит выше по этой же функции. ShadowHook строит цепочку, и наш хук мог
    // зваться на каждый отрисованный объект ДВАЖДЫ. Убрано.

    //CHook::InlineHook("_Z16_rxPacketDestroyP8RxPacket", rxPacketDestroy_hook, rxPacketDestroy);

    //CHook::InlineHook("_ZN18CVisibilityPlugins19InitAlphaEntityListEv", CVisibilityPlugins__InitAlphaEntityList_hook, CVisibilityPlugins__InitAlphaEntityList);

    //CHook::InlineHook("_ZN9CRenderer9ScanWorldEv", CRenderer__ScanWorld_hook, CRenderer__ScanWorld);

    //CHook::InlineHook("_ZN16cHandlingDataMgr13FindExactWordEPcS0_ii", &cHandlingDataMgr__FindExactWord_hook, &cHandlingDataMgr__FindExactWord);
    //CHook::Redirect("_ZN16cHandlingDataMgr22ConvertDataToGameUnitsEP13tHandlingData", &cHandlingDataMgr__ConvertDataToGameUnits);
    //CHook::InlineHook("_ZN21CAEWeatherAudioEntity16UpdateParametersEP8CAESounds", &CAEWeatherAudioEntity__UpdateParameter_hook, &CAEWeatherAudioEntity__UpdateParameter);
    // b520 (H11): проверки установок — что не встало, видно в логе сразу.
    CheckHookInstalled("Render2dStuff", Render2dStuff);
    CheckHookInstalled("AND_TouchEvent", AND_TouchEvent);
    CheckHookInstalled("CFileLoader::LoadObjectInstance", CFileLoader__LoadObjectInstance);
    CheckHookInstalled("CObject::Render", CObject_Render);
    CheckHookInstalled("CRenderer::SetupMapEntityVisibility", SetupMapEntityVisibility);
    CheckHookInstalled("CWeapon::FireInstantHit", CWeapon__FireInstantHit);
    CheckHookInstalled("CWeapon::FireSniper", CWeapon__FireSniper);
    CheckHookInstalled("CWorld::ProcessLineOfSight", CWorld__ProcessLineOfSight);
    CheckHookInstalled("CWeapon::ProcessLineOfSight", CWeapon__ProcessLineOfSight);
    CheckHookInstalled("CBulletInfo::AddBullet", CBulletInfo_AddBullet);
    CheckHookInstalled("CEntity::Render", CEntity_Render);
    CheckHookInstalled("CStreaming::Init2", CStreaming__Init2);
    CheckHookInstalled("CHud::DrawCrossHairs", DrawCrosshair);
    CheckHookInstalled("CDraw::SetFOV", CDraw__SetFOV);
    CheckHookInstalled("CCam::Process", CCam__Process);
    CheckHookInstalled("CTaskSimpleUseGun::RemoveStanceAnims", CTaskSimpleUseGun__RemoveStanceAnims);
    CheckHookInstalled("CRadar::SetCoordBlip", CRadar__SetCoordBlip);
    CheckHookInstalled("CRadar::DrawRadarGangOverlay", CRadar_DrawRadarGangOverlay);
    CheckHookInstalled("CRadar::ClearBlip", CRadar_ClearBlip);
    CheckHookInstalled("CRadar::DrawRadarMask", DrawRadarMask);
    CheckHookInstalled("CRadar::LimitRadarPoint", CRadar__LimitRadarPoint);
    CheckHookInstalled("CRadar::DrawRadarSprite", CRadar__DrawRadarSprite);
    CheckHookInstalled("CPad::CycleCameraModeDownJustDown", CPad__CycleCameraModeDownJustDown);
    CheckHookInstalled("RwResourcesFreeResEntry", RwResourcesFreeResEntry);

    HookCPad();
    InstallCrashFixHooks();
    InstallMiscHooks();
}