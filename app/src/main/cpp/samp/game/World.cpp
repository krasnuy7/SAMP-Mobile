//
// Created by x1y2z on 13.05.2023.
//

#include "World.h"
#include "../vendor/armhook/patch.h"
#include "main.h"
#include "game/game.h"
#include "net/netgame.h"

//CRepeatSector CWorld::ms_aRepeatSectors[MAX_REPEAT_SECTORS_Y][MAX_REPEAT_SECTORS_X];
//CPtrListDoubleLink CWorld::ms_listMovingEntityPtrs;

CSector* GetSector(int32 x, int32 y) {
    static CSector(&ms_aSectors)[MAX_SECTORS_Y][MAX_SECTORS_X] = *(CSector(*)[MAX_SECTORS_Y][MAX_SECTORS_X])(g_libGTASA + 0xA1A908);

    const auto x1 = std::clamp<int32>(x, 0, MAX_SECTORS_X - 1);
    const auto y1 = std::clamp<int32>(y, 0, MAX_SECTORS_Y - 1);

    return &ms_aSectors[y1][x1];
}

CRepeatSector* GetRepeatSector(int32 x, int32 y) {
    static CRepeatSector(&ms_aRepeatSectors)[MAX_REPEAT_SECTORS_Y][MAX_REPEAT_SECTORS_X] = *(CRepeatSector(*)[MAX_REPEAT_SECTORS_Y][MAX_REPEAT_SECTORS_X])(g_libGTASA + 0xA52D08);

    return &ms_aRepeatSectors[y % MAX_REPEAT_SECTORS_Y][x % MAX_REPEAT_SECTORS_X];
}

// ПРАВКА 15.09.2026: указатель на РОДНУЮ движковую CWorld::ProcessPedsAfterPreRender
// (GOT-слот g_libGTASA + 0x8466D0, тело — .text 0x4cda24, JUMP_SLOT на
// _ZN6CWorld25ProcessPedsAfterPreRenderEv, сверено по .rela.plt libGame.so).
// Родная функция обходит пул педов и у каждого зовёт CPedIntelligence::ProcessAfterPreRender();
// эту работу надо СОХРАНИТЬ — иначе, поставив свой хук, мы бы её молча выключили.
// Трёхаргументный InstallPLT отдаёт оригинал до подмены слота.
void (*CWorld__ProcessPedsAfterPreRender_Orig)();

void CWorld::InjectHooks() {

    CHook::InstallPLT(g_libGTASA + 0x8466D0, &ProcessPedsAfterPreRender, &CWorld__ProcessPedsAfterPreRender_Orig);
}

bool CWorld::ProcessLineOfSight(const CVector* origin, const CVector* target, CColPoint* outColPoint, CEntityGTA** outEntity, bool buildings, bool vehicles, bool peds, bool objects, bool dummies, bool doSeeThroughCheck, bool doCameraIgnoreCheck, bool doShootThroughCheck) {
    // assert(!origin.HasNanOrInf() && !target.HasNanOrInf()); // We're getting random nan/inf's from somewhere, so let's try to root cause it...
    return CHook::CallFunction<bool>(g_libGTASA + 0x4C94BC, origin, target, outColPoint, outEntity, buildings, vehicles, peds, objects, dummies, doSeeThroughCheck, doCameraIgnoreCheck, doShootThroughCheck);
}
float CWorld::FindGroundZForCoord(float x, float y) {
    return CHook::CallFunction<float>(g_libGTASA + 0x4D0480, x, y);
}

// ПРАВКА 14.09.2026: 3D-вариант (g_libGTASA + 0x4D0510). Нужен там, где важна не
// «земля в клетке», а поверхность ПОД конкретной точкой: у маркеров иконок серверная
// Z — это уровень, который он решил отметить, и он не обязан совпадать с покрытием
// (у Мэрии иконка стоит на крыльце). Движок этой же функцией доводит Z маркеров.
float CWorld::FindGroundZFor3DCoord(float x, float y, float z, bool* pOutFound, CEntityGTA** ppEntity) {
    return CHook::CallFunction<float>(g_libGTASA + 0x4D0510, x, y, z, pOutFound, ppEntity);
}

// ПРАВКА 14.09.2026: CColStore::HasCollisionLoaded(const CVector&, int) — тот самый
// «сектор подгружен?», которым движок закрывает запрос земли (см. World.h).
bool CColStore::HasCollisionLoaded(const CVector& pos, int areaCode) {
    return CHook::CallFunction<bool>(g_libGTASA + 0x3C2AC0, &pos, areaCode);
}

bool CWorld::GetIsLineOfSightClear(const CVector& origin, const CVector& target, bool buildings, bool vehicles, bool peds, bool objects, bool dummies, bool doSeeThroughCheck, bool doCameraIgnoreCheck) {
    return CHook::CallFunction<bool>(g_libGTASA + 0x4C7E48, &origin, &target, buildings, vehicles, peds, objects, dummies, doSeeThroughCheck, doCameraIgnoreCheck);
}

void CWorld::Add(CEntityGTA *entity) {
    ((void(*)(CEntityGTA*))(g_libGTASA + 0x4C7DB8))(entity);
}

void CWorld::Remove(CEntityGTA *entity) {
    ((void (*)(CEntityGTA*))(g_libGTASA + 0x4C7B8C)) (entity);
}

extern CNetGame *pNetGame;

// b328: для прибора [TRANS] — определены в Timer.cpp и netgame.cpp.
extern bool g_bUiHiddenByPause;
extern uint32_t g_nLoadingScreenCalls;

// ПРАВКА b210 (15.09.2026). ПРИБОР [CAMDBG] — траектория камеры по кадрам.
// До него камеру мерил [CLASSPED], но только пока шёл экран выбора (!m_bIsActive) — и
// поэтому ровно тот момент, о котором говорит игрок («камера дошла до скина, а потом
// резко ушла»), в лог не попал ни разу: в b209 прибор замолчал в 17:36:51.046, а спавн
// случился в 17:36:51.528. Здесь меряем ВСЕГДА, пока состояние «подключён», раз в 250 мс,
// и печатаем разом все доводы: где камера и куда смотрит, что велел сервер, взведена ли
// придержка, где пед числится (pos) и где он реально рисуется (modM), активен ли игрок.
// По этой строке видно одно из двух: (а) камера уехала от серверной точки, пока держалась
// (значит придержка не успела/не сработала) или (б) камера уехала ПОСЛЕ того, как
// придержка снялась вместе с act=1 — то есть строго в момент появления в мире.
static void ProbeCameraTrajectory()
{
    static uint32_t s_dwLast = 0;
    static int s_nCount = 0;
    // b326: кап поднят 1500 -> 12000: в сессии b324 (замер мерцания) строки
    // кончились к 12:20, и кадры 12:36 (момент мерцания) остались без камеры.
    if (s_nCount >= 12000)
        return;

    const uint32_t dwNow = GetTickCount();
    if ((dwNow - s_dwLast) < 250)
        return;
    s_dwLast = dwNow;
    s_nCount++;

    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);
    RwMatrix matCam = TheCamera.m_mCameraMatrix.ToRwMatrix();
    CCam& activeCam = CCamera::GetActiveCamera();
    const CVector vecSrv = CCamera::GetServerCameraPos();
    const CVector vecLook = CCamera::GetServerLookAt();

    int bActive = -1, mdl = -1;
    float px = -9999.0f, py = -9999.0f, pz = -9999.0f;
    float mx = -9999.0f, my = -9999.0f, mz = -9999.0f;

    CPlayerPool* pPool = pNetGame->GetPlayerPool();
    if (pPool)
    {
        auto* pLocal = pPool->GetLocalPlayer();
        if (pLocal)
        {
            bActive = pLocal->m_bIsActive ? 1 : 0;
            if (pLocal->GetPlayerPed() && pLocal->GetPlayerPed()->m_pPed)
            {
                CPedGTA* pPedDbg = pLocal->GetPlayerPed()->m_pPed;
                RwMatrix matPedDbg = pPedDbg->GetMatrix().ToRwMatrix();
                px = matPedDbg.pos.x; py = matPedDbg.pos.y; pz = matPedDbg.pos.z;
                mdl = (int)pPedDbg->m_nModelIndex;
                RwMatrix* pModDbg = pPedDbg->GetModellingMatrix();
                if (pModDbg)
                {
                    mx = pModDbg->pos.x; my = pModDbg->pos.y; mz = pModDbg->pos.z;
                }
            }
        }
    }

    Log("[CAMDBG] act=%d held=%d frz=%d cam=%.2f %.2f %.2f fr=%.2f %.2f %.2f mode=%d srv=%.2f %.2f %.2f look=%.2f %.2f %.2f ped=%.2f %.2f %.2f mod=%.2f %.2f %.2f mdl=%d",
        bActive, (int)CCamera::IsServerCameraHeld(), (int)CCamera::IsPlayerFrozen(),
        matCam.pos.x, matCam.pos.y, matCam.pos.z,
        activeCam.Front.x, activeCam.Front.y, activeCam.Front.z, (int)activeCam.m_nMode,
        vecSrv.x, vecSrv.y, vecSrv.z, vecLook.x, vecLook.y, vecLook.z,
        px, py, pz, mx, my, mz, mdl);
}

// ПРАВКА b328. ПРИБОР [TRANS] — что происходит с HUD в момент ПЕРЕХОДА
// (главный случай: выход из мэрии — «чат и миникарта пропадают на секунду,
// пока появляется мир»). Окно 12 с открывается на любом из событий: смена
// интерьера (CGame::currArea — его пишет движок через слот 0x8376C0), смена
// паузы (m_UserPause), смена состояния сети, телепорт педа (>30 м за кадр).
// Раз в ~120 мс пишем всё, что МОЖЕТ спрятать экран:
//   up/cp     — CTimer::m_UserPause / m_CodePause (0xA1A378/79); пауза гасит
//               ВЕСЬ корень UI (StartUserPause -> setVisible(false), см. Timer.cpp);
//   hud/радар — bDisplayHud (0x9F13E8) / bScriptDontDisplayRadar (0xA65E5C);
//   впаузе    — CWidget::m_bInsidePause (0xA62DC8);
//   фейд      — CDraw::FadeValue/R/G/B (0xC6DC7F/0xC6DC7C..E): DoFade рисует
//               прямоугольник на весь экран по этим байтам;
//   fadeout/justload — StillToFadeOut (0xCCE76D) / JustLoadedDontFadeInYet (0xCCE76C);
//   нашUIскрыт — флаг из Timer.cpp (наш StartUserPause спрятал корень UI);
//   загрузок  — счётчик вызовов ProcessLoadingScreen (netgame.cpp): он зовёт
//               DisplayHUD(false) — если на переходе он отработал, HUD гасит он;
//   z         — наши 2D-квады: *NearScreenZ / *RecipNearClip (0x8375B0/0x8375B8).
static void ProbeTransition()
{
    static uint8_t  s_bPrevArea = 0xEE;
    static int      s_nPrevPause = -1;
    static int      s_nPrevState = -1;
    static float    s_fPrevPed[3] = {0.0f, 0.0f, 0.0f};
    static bool     s_bHavePrevPed = false;
    static uint32_t s_dwUntil = 0;
    static uint32_t s_dwLast = 0;
    static int      s_nLines = 0;
    static int      s_nWindows = 0;

    const uint8_t bArea = (uint8_t)CGame::currArea;
    const int nPause = (int)*(uint8_t*)(g_libGTASA + 0xA1A378);
    const int nState = pNetGame ? (int)pNetGame->GetGameState() : -1;

    float fPed[3] = {0.0f, 0.0f, 0.0f};
    bool bHavePed = false;
    CPlayerPool* pPoolT = pNetGame ? pNetGame->GetPlayerPool() : nullptr;
    if (pPoolT)
    {
        auto* pLocalT = pPoolT->GetLocalPlayer();
        if (pLocalT && pLocalT->GetPlayerPed() && pLocalT->GetPlayerPed()->m_pPed)
        {
            RwMatrix matPedT = pLocalT->GetPlayerPed()->m_pPed->GetMatrix().ToRwMatrix();
            fPed[0] = matPedT.pos.x; fPed[1] = matPedT.pos.y; fPed[2] = matPedT.pos.z;
            bHavePed = true;
        }
    }

    bool bTeleport = false;
    if (bHavePed && s_bHavePrevPed)
    {
        const float dx = fPed[0] - s_fPrevPed[0];
        const float dy = fPed[1] - s_fPrevPed[1];
        const float dz = fPed[2] - s_fPrevPed[2];
        if (dx * dx + dy * dy + dz * dz > 900.0f) bTeleport = true;   // >30 м за кадр
    }
    if (bHavePed)
    {
        s_fPrevPed[0] = fPed[0]; s_fPrevPed[1] = fPed[1]; s_fPrevPed[2] = fPed[2];
        s_bHavePrevPed = true;
    }

    const uint32_t dwNow = GetTickCount();
    if (bArea != s_bPrevArea
        || (s_nPrevPause >= 0 && nPause != s_nPrevPause)
        || (s_nPrevState >= 0 && nState != s_nPrevState)
        || bTeleport)
    {
        if (s_nWindows < 40)
        {
            s_nWindows++;
            Log("[TRANS] >>> окно: area %d->%d пауза %d->%d сост %d->%d телепорт=%d ped=%.1f %.1f %.1f",
                (int)s_bPrevArea, (int)bArea, s_nPrevPause, nPause, s_nPrevState, nState,
                (int)bTeleport, fPed[0], fPed[1], fPed[2]);
        }
        s_dwUntil = dwNow + 12000;
        s_nLines = 0;
    }
    s_bPrevArea = bArea;
    s_nPrevPause = nPause;
    s_nPrevState = nState;

    if (dwNow > s_dwUntil || s_nLines >= 120 || (dwNow - s_dwLast) < 120)
        return;
    s_dwLast = dwNow;
    s_nLines++;

    float* pNearT = *reinterpret_cast<float**>(g_libGTASA + 0x8375B0);
    float* pRecipT = *reinterpret_cast<float**>(g_libGTASA + 0x8375B8);
    CCamera& camT = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);

    Log("[TRANS] area=%d сост=%d up=%d cp=%d hud=%d радар=%d впаузе=%d фейд=%d rgb=%02X%02X%02X fadeout=%d justload=%d нашUIскрыт=%d загрузок=%u z=%.4f/%.4f cam=%.1f %.1f %.1f ped=%.1f %.1f %.1f",
        (int)bArea, nState, nPause, (int)*(uint8_t*)(g_libGTASA + 0xA1A379),
        (int)*(uint8_t*)(g_libGTASA + 0x9F13E8), (int)*(uint8_t*)(g_libGTASA + 0xA65E5C),
        (int)*(uint8_t*)(g_libGTASA + 0xA62DC8),
        (int)*(uint8_t*)(g_libGTASA + 0xC6DC7F),
        (int)*(uint8_t*)(g_libGTASA + 0xC6DC7C), (int)*(uint8_t*)(g_libGTASA + 0xC6DC7D),
        (int)*(uint8_t*)(g_libGTASA + 0xC6DC7E),
        (int)*(uint8_t*)(g_libGTASA + 0xCCE76D), (int)*(uint8_t*)(g_libGTASA + 0xCCE76C),
        (int)g_bUiHiddenByPause, (unsigned)g_nLoadingScreenCalls,
        pNearT ? *pNearT : -999.0f, pRecipT ? *pRecipT : -999.0f,
        camT.m_mCameraMatrix.m_pos.x, camT.m_mCameraMatrix.m_pos.y, camT.m_mCameraMatrix.m_pos.z,
        fPed[0], fPed[1], fPed[2]);
}

void CWorld::ProcessPedsAfterPreRender() {
    // ДИАГНОСТИКА (временно, снять перед релизом): доказательство, что хук вообще зовут.
    // До b199 его не было: CWorld::InjectHooks() не вызывался НИОТКУДА, поэтому движок
    // всё время звал свою родную функцию, а наша (вместе с ProcessAttach) была мертва —
    // линкер с -Wl,--gc-sections просто выбрасывал недостижимые функции из libsamp.so.
    static bool s_bHookAliveLogged = false;
    if (!s_bHookAliveLogged)
    {
        s_bHookAliveLogged = true;
        Log("[ATTACH] hook ProcessPedsAfterPreRender ЖИВ");
    }

    // Родная работа движка — всегда, ровно как было до нас (она не смотрит на
    // bSkipProcessThisFrame, и мы не должны её из-за этого терять).
    if (CWorld__ProcessPedsAfterPreRender_Orig)
    {
        CWorld__ProcessPedsAfterPreRender_Orig();
    }

    if (CTimer::bSkipProcessThisFrame)
        return;

    if (pNetGame)
    {
        // b328: прибор перехода (выход из мэрии — что гасит HUD).
        ProbeTransition();

        // ПРАВКА b210: серверная камера держится ЗДЕСЬ, а не на экране выбора — раз в
        // кадр, пока идёт игра (придержка внутри себя знает, взведена ли она и не
        // разъехалась ли камера; возвращает не чаще 2 раз в секунду).
        if (pNetGame->GetGameState() == GAMESTATE_CONNECTED)
        {
            CCamera::HoldServerCamera();
            ProbeCameraTrajectory();
        }

        CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
        if (pPlayerPool)
        {
            pPlayerPool->ProcessAttachedObjects();
        }

        // b193: здесь же (раз в кадр, с внутренним троттлингом) доводим до земли
        // маркеры иконок, под которыми появилась коллизия. См. netgame.cpp.
        pNetGame->UpdateMapIconCylinders();
    }
}
