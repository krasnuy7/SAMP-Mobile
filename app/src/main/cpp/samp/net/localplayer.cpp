#include "../main.h"
#include "../game/game.h"
#include "netgame.h"
#include "localplayer.h"
#include "../gui/gui.h"
#include "java/jniutil.h"

// voice
#include "../voice/MicroIcon.h"
#include "../voice/SpeakerList.h"
#include "game/Tasks/TaskTypes/TaskComplexEnterCarAsDriver.h"
#include "../vendor/armhook/patch.h"   // CHook — зовём движковые PLT-функции из прибора [CLASSPED]
#include "../game/World.h"             // CColStore::HasCollisionLoaded + CWorld::FindGroundZFor3DCoord (b207)

extern UI* pUI;
extern CGame *pGame;
extern CNetGame *pNetGame;
extern CJavaWrapper *pJavaWrapper;
//extern CVoice* pVoice;

extern int iNetModeNormalOnFootSendRate;
extern int iNetModeNormalInCarSendRate;
extern int iNetModeFiringSendRate;
extern int iNetModeSendMultiplier;

bool m_bWasInCar = false;

extern bool bUsedPlayerSlots[];

// b499: ПРИБОР ПЛАВНОСТИ ПАССАЖИРА (fx.ini pasdbg=1) — счётчики из remoteplayer.cpp.
extern int g_nPasDbg;
extern int g_nPasSync;
extern int g_nPasCorr;
extern int g_nPasSnap;
extern uint32_t g_nPasSyncMaxGap;
extern float g_fPasErrSum;
extern float g_fPasErrMax;

uint32_t dwEnterVehTimeElasped = -1;
bool bFirstSpawn = true;
bool g_bLockEnterVehicleWidget = false;
uint32_t count = 0;

bool g_bPendingExitShoot = false;
uint32_t g_dwLastCtrlBackTick = 0;

bool IsLongTimeDead()
{
    if(pGame->FindPlayerPed()->IsDead()){
        if ((GetTickCount()-count) > 5000) {
            return true;
        }
    }
    return false;
}

CLocalPlayer::CLocalPlayer()
{
    Log("CLocalPlayer::CLocalPlayer()");
	ResetAllSyncAttributes();

	m_bInRCMode = false;

	m_surfData.bIsActive = false;
	m_surfData.pSurfInst = 0;
	m_surfData.bIsVehicle = false;
	m_surfData.vecOffsetPos = CVector {0.0f, 0.0f, 0.0f};

	m_statsData.dwLastMoney = 0;
	m_statsData.dwLastDrunkLevel = 0;

	m_pPlayerPed = pGame->FindPlayerPed();
	m_bIsActive = false;
	m_bIsWasted = false;
	
	m_iDisplayZoneTick = 0;
	m_dwLastSendTick = GetTickCount();
	m_dwLastSendSpecTick = GetTickCount();
	m_dwLastSendSyncTick = GetTickCount();
    count = GetTickCount();
	m_dwLastUpdateInCarData = GetTickCount();
	m_dwLastSendAimSyncTick = GetTickCount();
	m_dwLastStatsUpdateTick = GetTickCount();
	m_dwLastPerformStuffAnimTick = GetTickCount();
	m_dwLastUpdateOnFootData = GetTickCount();
	m_bIsSpectating = false;
	m_byteSpectateType = SPECTATE_TYPE_NONE;
	m_SpectateID = 0xFFFFFFFF;
	m_bSpawnDialogShowed = false;

	for (int i = 0; i < 13; i++)
	{
		m_byteLastWeapon[i] = 0;
		m_dwLastAmmo[i] = 0;
	}

	m_byteTeam = NO_TEAM;
}

CLocalPlayer::~CLocalPlayer()
{

}
extern int g_iLagCompensationMode;
extern bool DriveBy;

// b502: единый прибор движения машины для ВОДИТЕЛЯ ([DRV]) и ПАССАЖИРА ([PAS]).
// Один и тот же набор метрик, чтобы честно сравнить: у водителя физика локальная,
// у пассажира — сетевой синк. Состояние у режима своё; сбрасывается при простое
// дольше секунды (вышли из машины) и при смене режима.
struct PasDbgState
{
    bool     bInit;
    CVector  vecPrevPos;
    CVector  vecPrevFwd;
    uint32_t dwWinStart;
    uint32_t dwLastCall;
    uint32_t nFrames, nZero, nSpikes;
    float    fSumStep, fMaxStep, fSumYaw, fMaxYaw;
    float    fPrevAvgStep;
    float    fPedMin, fPedMax;
    int      nLastSync, nLastCorr, nLastSnap;
};

static void PasDbg_Frame(CPlayerPed* pPed, CVehicleGTA* pVeh, bool bDriver)
{
    static PasDbgState s_st[2];      // 0 = пассажир, 1 = водитель
    static int s_nLastMode = -1;
    int nMode = bDriver ? 1 : 0;
    uint32_t dwNow = GetTickCount();

    if (s_nLastMode != nMode)
    {
        s_st[0].bInit = false;
        s_st[1].bInit = false;
        s_nLastMode = nMode;
    }

    PasDbgState& s = s_st[nMode];
    if (s.bInit && dwNow - s.dwLastCall > 1000)
        s.bInit = false;   // секунда без вызовов — вышли из машины
    s.dwLastCall = dwNow;

    CVector vecPos = pVeh->GetPosition();
    CVector vecFwd = pVeh->GetForwardVector();

    if (!s.bInit)
    {
        s.bInit = true;
        s.dwWinStart = dwNow;
        s.vecPrevPos = vecPos;
        s.vecPrevFwd = vecFwd;
        s.nFrames = s.nZero = s.nSpikes = 0;
        s.fSumStep = s.fMaxStep = s.fSumYaw = s.fMaxYaw = 0.0f;
        s.fPrevAvgStep = 0.0f;
        s.fPedMin = 1.0e9f; s.fPedMax = 0.0f;
        s.nLastSync = g_nPasSync; s.nLastCorr = g_nPasCorr; s.nLastSnap = g_nPasSnap;
        return;
    }

    float fPedDist = (pPed->m_pPed->GetPosition() - vecPos).Magnitude();
    if (fPedDist < s.fPedMin) s.fPedMin = fPedDist;
    if (fPedDist > s.fPedMax) s.fPedMax = fPedDist;

    float fStep = (vecPos - s.vecPrevPos).Magnitude();
    float fSpeed = pVeh->GetMoveSpeed().Magnitude();
    float fYaw = (atan2f(vecFwd.y, vecFwd.x) - atan2f(s.vecPrevFwd.y, s.vecPrevFwd.x)) * 57.295776f;
    if (fYaw > 180.0f) fYaw -= 360.0f;
    else if (fYaw < -180.0f) fYaw += 360.0f;
    if (fYaw < 0.0f) fYaw = -fYaw;

    s.nFrames++;
    s.fSumStep += fStep;
    if (fStep > s.fMaxStep) s.fMaxStep = fStep;
    if (fStep == 0.0f && fSpeed > 2.0f) s.nZero++;
    if (s.fPrevAvgStep > 0.0001f && fStep > s.fPrevAvgStep * 2.0f && fStep > 0.02f) s.nSpikes++;
    s.fSumYaw += fYaw;
    if (fYaw > s.fMaxYaw) s.fMaxYaw = fYaw;
    s.vecPrevPos = vecPos;
    s.vecPrevFwd = vecFwd;

    if (dwNow - s.dwWinStart >= 1000)
    {
        uint32_t dwElapsed = dwNow - s.dwWinStart;
        float fFps = s.nFrames ? (s.nFrames * 1000.0f / (float)dwElapsed) : 0.0f;
        float fAvgStep = s.nFrames ? s.fSumStep / s.nFrames : 0.0f;
        float fAvgYaw = s.nFrames ? s.fSumYaw / s.nFrames : 0.0f;
        int nPackets = bDriver ? 0 : (g_nPasSync - s.nLastSync);
        int nCorr = bDriver ? 0 : (g_nPasCorr - s.nLastCorr);
        int nSnap = bDriver ? 0 : (g_nPasSnap - s.nLastSnap);
        uint32_t dwGap = bDriver ? 0 : g_nPasSyncMaxGap;

        Log("%s кадров %u (%.1f к/с), шаг ср %.4f макс %.4f м/кадр, стоп-кадров %u, рывков>2x %u, поворот ср %.2f макс %.2f гр/кадр, "
            "пакетов синка %d (пауза макс %u мс), коррекций скорости %d (ошибка ср %.3f макс %.3f м), телепортов %d, пед-машина %.2f..%.2f м, VEH %d",
            bDriver ? "[DRV]" : "[PAS]",
            s.nFrames, fFps, fAvgStep, s.fMaxStep, s.nZero, s.nSpikes,
            fAvgYaw, s.fMaxYaw, nPackets, dwGap, nCorr,
            nCorr ? g_fPasErrSum / nCorr : 0.0f, g_fPasErrMax, nSnap, s.fPedMin, s.fPedMax,
            (int)pNetGame->GetVehiclePool()->FindIDFromGtaPtr(pVeh));

        s.fPrevAvgStep = fAvgStep;
        s.nFrames = s.nZero = s.nSpikes = 0;
        s.fSumStep = s.fMaxStep = s.fSumYaw = s.fMaxYaw = 0.0f;
        s.fPedMin = 1.0e9f; s.fPedMax = 0.0f;
        s.dwWinStart = dwNow;
        s.nLastSync = g_nPasSync; s.nLastCorr = g_nPasCorr; s.nLastSnap = g_nPasSnap;
        g_nPasSyncMaxGap = 0; g_fPasErrSum = 0.0f; g_fPasErrMax = 0.0f;
    }
}

bool CLocalPlayer::Process()
{
	//UpdateVoice();

	if (m_bIsActive && m_pPlayerPed != nullptr)
	{
		// local player is dead
		if (!m_bIsWasted && m_pPlayerPed->GetActionTrigger() == ACTION_DEATH || m_pPlayerPed->IsDead())
		{
			ToggleSpectating(false);
			if(m_pPlayerPed->GetDanceStyle() != -1) m_pPlayerPed->StopDancing();
			if(m_pPlayerPed->IsCellphoneEnabled()) m_pPlayerPed->ToggleCellphone(0);
			if(m_pPlayerPed->IsPissing()) m_pPlayerPed->StopPissing();
			if(m_pPlayerPed->GetStuff() != eStuffType::STUFF_TYPE_NONE) m_pPlayerPed->DropStuff();
			m_pPlayerPed->TogglePlayerControllable(true);
			if (m_bInRCMode)
			{
				m_bInRCMode = false;
				m_pPlayerPed->m_pPed->Add();
			}

			if (m_pPlayerPed->IsInVehicle() && !m_pPlayerPed->IsAPassenger())
			{
				SendInCarFullSyncData(); // for explosion
				m_LastVehicle = pNetGame->GetVehiclePool()->FindIDFromGtaPtr(m_pPlayerPed->GetGtaVehicle());
			}
			m_pPlayerPed->ExtinguishFire();
            m_pPlayerPed->SetHealth(0.0f);
            m_pPlayerPed->SetDead();
			SendWastedNotification();
			m_bIsActive = false;
			m_bIsWasted = true;
			pGame->EnableZoneNames(false);
			return true;
		}

		uint16_t wKeys, lrAnalog, udAnalog;
		wKeys = m_pPlayerPed->GetKeys(&lrAnalog, &udAnalog, false);

		uint32_t dwThisTick = GetTickCount();

		// ПРИБОР (b306): переходы «пешком / за рулём / пассажир» — чтобы в логе
		// рядом с [PAUSE]/[CHAT]/[KBD] увидеть, что происходит в момент бага
		// «у пассажира пропадает чат».
		{
			static int s_nLastVehState = -1;
			int nVehState = 0;
			if (m_pPlayerPed->IsInVehicle())
				nVehState = m_pPlayerPed->IsAPassenger() ? 2 : 1;
			if (nVehState != s_nLastVehState) {
				s_nLastVehState = nVehState;
				Log("[VEH] теперь %s", nVehState == 0 ? "пешком" : (nVehState == 1 ? "за рулём" : "ПАССАЖИР"));
			}
		}

		if(m_pPlayerPed->GetDanceStyle() != -1)
		{
			m_pPlayerPed->ProcessDancing();
			if(LocalPlayerKeys.bKeys[ePadKeys::KEY_SECONDARY_ATTACK] || m_pPlayerPed->IsInVehicle()
				|| m_pPlayerPed->IsInJetpackMode())
			{ 
				m_pPlayerPed->StopDancing();
			}
		}

		// HANDLE I GOT MY HANDS UP BUT DON'T WANT TO ANYMORE
		if(m_pPlayerPed->HasHandsUp())
		{ 
			if(LocalPlayerKeys.bKeys[ePadKeys::KEY_SECONDARY_ATTACK] || m_pPlayerPed->IsInVehicle()
				|| m_pPlayerPed->IsInJetpackMode())
			{ 
				m_pPlayerPed->TogglePlayerControllable(true);
			}
		}

		// HANDLE PHONE LOCAL PED
		if(m_pPlayerPed->IsCellphoneEnabled()) 
		{
			if(LocalPlayerKeys.bKeys[ePadKeys::KEY_SECONDARY_ATTACK] || m_pPlayerPed->IsInVehicle()
				|| m_pPlayerPed->IsInJetpackMode())
			{ 
				m_pPlayerPed->ToggleCellphone(0);
			}
		}

		// HANDLE URINATING LOCAL PED
		if(m_pPlayerPed->IsPissing())
		{ 
			if(LocalPlayerKeys.bKeys[ePadKeys::KEY_SECONDARY_ATTACK] || m_pPlayerPed->IsInVehicle()
				|| m_pPlayerPed->IsInJetpackMode())
			{ 
				m_pPlayerPed->StopPissing();
			} 
		}

		// HANDLE STUFF LOCAL PED
		if(m_pPlayerPed->GetStuff() != eStuffType::STUFF_TYPE_NONE)
		{
			if((dwThisTick - m_dwLastPerformStuffAnimTick) > 3500)
				m_bPerformingStuffAnim = false;

			if(!m_bPerformingStuffAnim && LocalPlayerKeys.bKeys[ePadKeys::KEY_FIRE]) 
			{
				if(m_pPlayerPed->ApplyStuff())
				{
					m_dwLastPerformStuffAnimTick = dwThisTick;
					m_bPerformingStuffAnim = true;
				}
			}

			if(LocalPlayerKeys.bKeys[ePadKeys::KEY_SECONDARY_ATTACK] || m_pPlayerPed->IsInVehicle()
				|| m_pPlayerPed->IsInJetpackMode())
			{
				m_pPlayerPed->DropStuff();
			}
		}

		// HANDLE DRUNK
		m_pPlayerPed->ProcessDrunk();

		if (dwEnterVehTimeElasped != -1 &&
			(dwThisTick - dwEnterVehTimeElasped) > 5000 &&
			!m_pPlayerPed->IsInVehicle())
		{
			CCamera::SetBehindPlayer();
			dwEnterVehTimeElasped = -1;
		}
		if (dwThisTick >= m_iDisplayZoneTick) {
			pGame->EnableZoneNames(pNetGame->m_pNetSet->bZoneNames);
		}
		pGame->UpdateCheckpoints();
		if ((dwThisTick - m_dwLastStatsUpdateTick) > 1000) {
			SendStatsUpdate();
			m_dwLastStatsUpdateTick = dwThisTick;
		}
		UpdateSurfing();
		CheckWeapons();
		uint8_t byteInterior = pGame->GetActiveInterior();
		if (byteInterior != m_byteCurInterior) {
			UpdateRemoteInterior(byteInterior);
		}
		UpdateCameraTarget();
		// PLAYER DATA UPDATES
		if (m_bIsSpectating) {
			ProcessSpectating();
			m_bPassengerDriveByMode = false;
		}
		// DRIVER CONDITIONS
		else if (m_pPlayerPed->IsInVehicle() && !m_pPlayerPed->IsAPassenger())
		{
            MaybeSendExitVehicle();

			g_bLockEnterVehicleWidget = false;

            ProcessDriveByExitHead();
            

            CVehicleGTA* pGtaVehicle = m_pPlayerPed->GetGtaVehicle();
			m_nLastVehicle = pNetGame->GetVehiclePool()->FindIDFromGtaPtr(pGtaVehicle);

			// b502: прибор [DRV] — те же метрики, что [PAS], но у локального водителя.
			if (g_nPasDbg && pGtaVehicle)
				PasDbg_Frame(m_pPlayerPed, pGtaVehicle, true);

			//m_pPlayerPed->RemoveWeaponWhenEnteringVehicle();
			MoveHeadWithCamera();
			ProcessInCarWorldBounds();

			if ((dwThisTick - m_dwLastSendAimSyncTick) > 500)
			{
				m_dwLastSendAimSyncTick = dwThisTick;
				SendAimSyncData();
			}

			CVehiclePool *pVehiclePool = pNetGame->GetVehiclePool();
			CVehicle *pVehicle = nullptr;

			if (pVehiclePool) {
				m_CurrentVehicle = pVehiclePool->FindIDFromGtaPtr(m_pPlayerPed->GetGtaVehicle());
			}

			pVehicle = pVehiclePool->GetAt(m_CurrentVehicle);
			if (pVehicle && !m_bInRCMode && pVehicle->IsRCVehicle())
			{
				m_pPlayerPed->m_pPed->Remove();
				m_bInRCMode = true;
			}

			if (m_bInRCMode && !pVehicle)
			{
				m_pPlayerPed->SetHealth(0.0f);
				m_pPlayerPed->SetDead();
			}
			
			if (m_bInRCMode && pVehicle && pVehicle->GetHealth() == 0.0f)
			{
				m_pPlayerPed->SetHealth(0.0f);
				m_pPlayerPed->SetDead();
			}

			if ((dwThisTick - m_dwLastSendTick) > GetOptimumInCarSendRate())
			{
				m_dwLastSendTick = GetTickCount();
				SendInCarFullSyncData();
				UpdateVehicleDamage(m_CurrentVehicle);
			}

			m_bPassengerDriveByMode = false;
		}
		// ONFOOT CONDITIONS
		else if (m_pPlayerPed->GetActionTrigger() == ACTION_NORMAL || m_pPlayerPed->GetActionTrigger() == ACTION_SCOPE)
		{
			if ((dwThisTick - m_dwLastSendTick) > GetOptimumOnFootSendRate())
			{
				m_dwLastSendTick = GetTickCount();
                g_bLockEnterVehicleWidget = true;
                if(m_bWasInCar)
                {
                    m_bWasInCar = false;
                }

                MoveHeadWithCamera();

                if (m_bInRCMode)
                {
                    m_bInRCMode = false;
                    m_pPlayerPed->m_pPed->Add();
                }

                HandlePassengerEntry();
                ProcessOnFootWorldBounds();

                if (m_CurrentVehicle != 0xFFFF)
                {
                    m_LastVehicle = m_CurrentVehicle;
                    m_CurrentVehicle = 0xFFFF;
                }

                ProcessSurfing();
                MaybeSendEnterVehicle();
				SendOnFootFullSyncData();
			}

            if((dwThisTick - m_dwLastSendTick) < 1000)
            {
                if(IS_TARGETING(m_pPlayerPed->m_pPed) && IS_FIRING(m_pPlayerPed->m_pPed))
                {
                    if(g_iLagCompensationMode == 2)
                    {
                        if((dwThisTick - m_dwLastSendAimSyncTick) > iNetModeFiringSendRate)
                        {
                            SendAimSyncData();
                            m_dwLastSendAimSyncTick = dwThisTick;
                        }
                    }
                    else if((dwThisTick - m_dwLastSendAimSyncTick) > 500)
                    {
                        SendAimSyncData();
                        m_dwLastSendAimSyncTick = dwThisTick;
                    }
                }
                else
                {
                    if((dwThisTick - m_dwLastSendAimSyncTick) > 1000)
                    {
                        SendAimSyncData();
                        m_dwLastSendAimSyncTick = dwThisTick;
                    }
                }
            }

			m_bPassengerDriveByMode = false;
		}
		// PASSENGER CONDITIONS
		else if (m_pPlayerPed->GetActionTrigger() == ACTION_INCAR && m_pPlayerPed->IsAPassenger())
		{
            MaybeSendExitVehicle();
			g_bLockEnterVehicleWidget = false;

            CVehicleGTA* pGtaVehicle = m_pPlayerPed->GetGtaVehicle();
			m_nLastVehicle = pNetGame->GetVehiclePool()->FindIDFromGtaPtr(pGtaVehicle);

			// b499: ПРИБОР ПЛАВНОСТИ ПАССАЖИРА. Раз в секунду печатаем [PAS]:
			// реальное движение машины по кадрам (шаг, рывки, поворот), приход
			// сетевых пакетов водителя и коррекции скорости, которые делает наш
			// ApplyInCar-синк. По этим числам видно, дёргается ли САМА машина,
			// или рвётся камера/пед.
			if (g_nPasDbg && pGtaVehicle)
			{
				static bool     s_bInit = false;
				static CVector  s_vecPrevPos;
				static CVector  s_vecPrevFwd;
				static uint32_t s_dwWinStart = 0;
				static uint32_t s_nFrames = 0, s_nZero = 0, s_nSpikes = 0;
				static float    s_fSumStep = 0.0f, s_fMaxStep = 0.0f;
				static float    s_fSumYaw = 0.0f, s_fMaxYaw = 0.0f;
				static float    s_fPrevAvgStep = 0.0f;
				static float    s_fPedMin = 1.0e9f, s_fPedMax = 0.0f;
				static int      s_nLastSync = 0, s_nLastCorr = 0, s_nLastSnap = 0;

				CVector vecPos = pGtaVehicle->GetPosition();
				CVector vecFwd = pGtaVehicle->GetForwardVector();
				float fPedDist = (m_pPlayerPed->m_pPed->GetPosition() - vecPos).Magnitude();
				if (fPedDist < s_fPedMin) s_fPedMin = fPedDist;
				if (fPedDist > s_fPedMax) s_fPedMax = fPedDist;

				uint32_t dwNow = GetTickCount();
				if (!s_bInit)
				{
					s_bInit = true;
					s_dwWinStart = dwNow;
					s_vecPrevPos = vecPos;
					s_vecPrevFwd = vecFwd;
				}
				else
				{
					float fStep = (vecPos - s_vecPrevPos).Magnitude();
					float fSpeed = pGtaVehicle->GetMoveSpeed().Magnitude();
					float fYaw = (atan2f(vecFwd.y, vecFwd.x) - atan2f(s_vecPrevFwd.y, s_vecPrevFwd.x)) * 57.295776f;
					if (fYaw > 180.0f) fYaw -= 360.0f;
					else if (fYaw < -180.0f) fYaw += 360.0f;
					if (fYaw < 0.0f) fYaw = -fYaw;

					s_nFrames++;
					s_fSumStep += fStep;
					if (fStep > s_fMaxStep) s_fMaxStep = fStep;
					if (fStep == 0.0f && fSpeed > 2.0f) s_nZero++;
					if (s_fPrevAvgStep > 0.0001f && fStep > s_fPrevAvgStep * 2.0f && fStep > 0.02f) s_nSpikes++;
					s_fSumYaw += fYaw;
					if (fYaw > s_fMaxYaw) s_fMaxYaw = fYaw;
					s_vecPrevPos = vecPos;
					s_vecPrevFwd = vecFwd;
				}

				if (dwNow - s_dwWinStart >= 1000)
				{
					uint32_t dwElapsed = dwNow - s_dwWinStart;
					float fFps = s_nFrames ? (s_nFrames * 1000.0f / (float)dwElapsed) : 0.0f;
					float fAvgStep = s_nFrames ? s_fSumStep / s_nFrames : 0.0f;
					float fAvgYaw = s_nFrames ? s_fSumYaw / s_nFrames : 0.0f;
					int nPackets = g_nPasSync - s_nLastSync;
					int nCorr = g_nPasCorr - s_nLastCorr;
					int nSnap = g_nPasSnap - s_nLastSnap;

					Log("[PAS] кадров %u (%.1f к/с), шаг ср %.4f макс %.4f м/кадр, стоп-кадров %u, рывков>2x %u, поворот ср %.2f макс %.2f гр/кадр, "
					    "пакетов синка %d (пауза макс %u мс), коррекций скорости %d (ошибка ср %.3f макс %.3f м), телепортов %d, пед-машина %.2f..%.2f м, VEH %d",
					    s_nFrames, fFps, fAvgStep, s_fMaxStep, s_nZero, s_nSpikes,
					    fAvgYaw, s_fMaxYaw, nPackets, g_nPasSyncMaxGap, nCorr,
					    nCorr ? g_fPasErrSum / nCorr : 0.0f, g_fPasErrMax, nSnap, s_fPedMin, s_fPedMax,
					    (int)pNetGame->GetVehiclePool()->FindIDFromGtaPtr(pGtaVehicle));

					s_fPrevAvgStep = fAvgStep;
					s_nFrames = s_nZero = s_nSpikes = 0;
					s_fSumStep = s_fMaxStep = s_fSumYaw = s_fMaxYaw = 0.0f;
					s_fPedMin = 1.0e9f; s_fPedMax = 0.0f;
					s_dwWinStart = dwNow;
					s_nLastSync = g_nPasSync; s_nLastCorr = g_nPasCorr; s_nLastSnap = g_nPasSnap;
					g_nPasSyncMaxGap = 0; g_fPasErrSum = 0.0f; g_fPasErrMax = 0.0f;
					(void)fFps;
				}
			}

			MoveHeadWithCamera();

			if (m_bInRCMode)
			{
				m_bInRCMode = false;
				m_pPlayerPed->m_pPed->Add();
			}

			//GTA_CONTROLSET *controls = GameGetInternalKeys();

			if(!m_bPassengerDriveByMode && LocalPlayerKeys.bKeys[KEY_CTRL_BACK]) {
				// NOT IN DRIVEBY MODE AND HORN HELD
				if(m_pPlayerPed->GetCurrentWeapon() == WEAPON_MICRO_UZI || m_pPlayerPed->GetCurrentWeapon() == WEAPON_MP5 || m_pPlayerPed->GetCurrentWeapon() == WEAPON_TEC9) {
					if(m_pPlayerPed->StartPassengerDriveByMode()) {
						m_bPassengerDriveByMode = true;
					}
				}
			}

			if (dwThisTick - m_dwLastSendTick > GetOptimumInCarSendRate())
			{
				m_dwLastSendTick = GetTickCount();
				SendPassengerFullSyncData();
			}
		}
	}

	// HANDLE !IsActive spectating
	if (m_bIsSpectating && !m_bIsActive)
	{
		if (m_bSpawnDialogShowed)
		{
			m_bSpawnDialogShowed = false;
			if(pUI) pUI->spawn()->setVisible(false);
		}

		ProcessSpectating();
		return true;
	}

	// HANDLE NEEDS TO RESPAWN AFTER DEATH
	if (m_bIsWasted
		&& m_pPlayerPed->GetActionTrigger() != ACTION_WASTED
		&& m_pPlayerPed->GetActionTrigger() != ACTION_DEATH)
	{
        m_pPlayerPed->FlushAttach();

		//if (sub_100AC660(_this->m_pPlayerPed))
		//	sub_100AC670(_this->m_pPlayerPed, 0);

		if (IsClearedToSpawn() && pNetGame->GetGameState() == GAMESTATE_CONNECTED)
		{
			if (m_pPlayerPed->GetHealth() > 0.0f) {
				Spawn();
			}
		}
		else
		{
			m_bIsWasted = false;
			HandleClassSelection();
		}

		return true;
	}

	if (m_pPlayerPed->GetActionTrigger() != ACTION_WASTED &&
		m_pPlayerPed->GetActionTrigger() != ACTION_DEATH &&
		pNetGame->GetGameState() == GAMESTATE_CONNECTED &&
		!m_bIsActive &&
		!m_bIsSpectating)
	{
		ProcessClassSelection();
	}

	return true;
}

void CLocalPlayer::ProcessClassSelection()
{
	// КАМЕРУ ЗДЕСЬ БОЛЬШЕ НЕ ДЕРЖИМ (b210). В b209 придержка жила ровно на этом месте —
	// и гасла вместе с этим кодом, потому что ProcessClassSelection() зовётся только пока
	// !m_bIsActive. Замер b209: камера честно стояла на скине 55 с (26 одинаковых проб),
	// а в 17:36:51.528 пришёл ответ сервера на RequestSpawn -> CLocalPlayer::Spawn() ->
	// m_bIsActive = true -> экран выбора выключился, и камера осталась без присмотра.
	// Теперь придержка висит на КАЖДОМ КАДРЕ (CCamera::HoldServerCamera из
	// CWorld::ProcessPedsAfterPreRender), взводится серверной командой камеры (RPC
	// 157/158) и снимается ровно в Spawn(). Подробности и цифры — game/Camera.cpp.

	// ВРЕМЕННАЯ ДИАГНОСТИКА (удалить): мог ли движок нарисовать фигуру игрока на экране
	// выбора. Персонажа тут показывать больше нечем — превью-текстдравов сервер не
	// прислал (в логе b203 все 20 TD с моделью 0), значит «серверный скин» = его же
	// мировой пед, которого сервер телепортировал в класс-точку и заморозил.
	// С b210 здесь только «железо» педа: геометрия (objRw/rwType/atomics/clumpA) и
	// таблица стриминга движка по модели. Камеру с этого прибора сняли — её пишет
	// [CAMDBG] из World.cpp, и не раз в 2 с, а каждый кадр (см. комментарий выше).
	{
		// Троттлинг ПО ВРЕМЕНИ, а не по числу вызовов: первый прогон b204 упёрся
		// в потолок «40 строк» (это ~2 минуты) и замолчал РОВНО перед телепортом педа
		// (RPC 12 пришёл в 16:38:43.9, последняя строка — 16:38:42.3). Теперь строка
		// раз в 2 секунды, потолок 400 строк (~13 минут) — хватает на весь заход.
		static uint32_t s_dwLastClassProbe = 0;
		static int s_nClassProbeCount = 0;
		const uint32_t dwClassProbeNow = GetTickCount();
		if (s_nClassProbeCount < 400 && (dwClassProbeNow - s_dwLastClassProbe) >= 2000)
		{
			s_dwLastClassProbe = dwClassProbeNow;
			s_nClassProbeCount++;
			if (m_pPlayerPed && m_pPlayerPed->m_pPed)
			{
				CPedGTA* pPed = m_pPlayerPed->m_pPed;
				RwMatrix matPed = pPed->GetMatrix().ToRwMatrix();

				void* pObjRw = (void*)pPed->m_pRwObject;
				int rwType = pObjRw ? (int)*(uint8_t*)pObjRw : -1;
				int clumpAtomics = -1, clumpAlpha = -1;
				if (pObjRw && rwType == 2) {
					clumpAtomics = CHook::CallFunction<int>(g_libGTASA + 0x80D410, pObjRw);
					clumpAlpha = CHook::CallFunction<int>(g_libGTASA + 0x7FBE90, pObjRw);
				}

				// Та же таблица стриминга движка, что и в приборе пикапов (Pickups.cpp):
				// int16 по смещению 0 == -1 означает «модели нет» — рендер сущность пропустит.
				const int mdl = (int)pPed->m_nModelIndex;
				int16_t engBlock = -1;
				uint8_t engFlags = 0, engState = 0xFF;
				if (mdl > 0) {
					uint8_t* pEngineInfo = *(uint8_t**)(g_libGTASA + 0x837B40);
					if (pEngineInfo) {
						uint8_t* e = pEngineInfo + mdl * 0x14;
						engBlock = *(int16_t*)e;
						engFlags = e[6];
						engState = e[0x10];
					}
				}

				// КАМЕРНУЮ ПОЛОВИНУ ПРИБОРА УБРАЛ b210: её теперь пишет [CAMDBG] из
				// CWorld::ProcessPedsAfterPreRender — каждый кадр и, что важнее, в окне
				// спавна, куда [CLASSPED] не достаёт (он гаснет вместе с m_bIsActive).
				// Здесь остаётся только то, чего у [CAMDBG] нет: таблица стриминга
				// движка по модели педа, то есть ответ на «нарисовать эту фигуру движок
				// вообще может?». b208: modM — матрица, которой РИСУЕТСЯ пед
				// (RwFrameGetMatrix); если она расходится с pos — движок рисует фигуру
				// не там, где она «числится».
				RwMatrix* pModProbe = pPed->GetModellingMatrix();
				Log("[CLASSPED] model=%d pos=%.2f %.2f %.2f modM=%.2f %.2f %.2f objRw=%p atomics=%d clumpA=%d engBlock=%d engFlags=0x%x engState=%d visible=%d",
					mdl, matPed.pos.x, matPed.pos.y, matPed.pos.z,
					pModProbe ? pModProbe->pos.x : -9999.0f,
					pModProbe ? pModProbe->pos.y : -9999.0f,
					pModProbe ? pModProbe->pos.z : -9999.0f,
					pObjRw, clumpAtomics, clumpAlpha,
					(int)engBlock, (int)engFlags, (int)engState, (int)pPed->m_bIsVisible);
			}
		}
	}

	if (!m_bSpawnDialogShowed)
	{
		if (pUI) pUI->spawn()->setVisible(true);
		RequestClass(m_iSelectedClass);
		m_bSpawnDialogShowed = true;
	}
}

void CLocalPlayer::ResetAllSyncAttributes()
{
	m_bHasSpawnInfo = false;
	m_bWaitingForSpawnRequestReply = false;
	m_iSelectedClass = 0;
	m_byteCurInterior = 0;
	m_LastVehicle = 0xFFFF;
	m_bInRCMode = false;

	memset(&m_SpawnInfo, 0, sizeof(PLAYER_SPAWN_INFO));
	memset(&m_ofSync, 0, sizeof(ONFOOT_SYNC_DATA));
	memset(&m_icSync, 0, sizeof(INCAR_SYNC_DATA));
	memset(&m_TrailerData, 0, sizeof(TRAILER_SYNC_DATA));
	memset(&m_psSync, 0, sizeof(PASSENGER_SYNC_DATA));
	memset(&m_aimSync, 0, sizeof(AIM_SYNC_DATA));

	m_dwAnimation = 0;
	m_dwLastWeaponsUpdateTick = GetTickCount();
	m_byteCurrentWeapon = 0;

	/* voice */
	m_iVCState = VOICE_CHANNEL_STATE_CLOSED;
	m_dwVCOpenRequestTick = GetTickCount();

	m_CurrentVehicle = INVALID_VEHICLE_ID;
	m_LastVehicle = INVALID_VEHICLE_ID;
	m_nLastVehicle = INVALID_VEHICLE_ID;
	m_bWasInCar = false;
}
// 0.3.7 ( ศใํ๎๐ F4-class-reselect)
void CLocalPlayer::ToggleSpectating(bool bToggle)
{
	if (m_bIsSpectating && !bToggle) {
		Spawn();
	}

	m_bIsSpectating = bToggle;
	m_byteSpectateType = SPECTATE_TYPE_NONE;
	m_bSpectateProcessed = false;
	m_SpectateID = 0xFFFFFFFF;
}

void CLocalPlayer::ProcessSpectating()
{
	RakNet::BitStream bsSpectatorSync;
	SPECTATOR_SYNC_DATA spSync;
	RwMatrix matPos;

	uint16_t lrAnalog, udAnalog;
	uint16_t wKeys = m_pPlayerPed->GetKeys(&lrAnalog, &udAnalog);
    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);
    matPos = TheCamera.GetMatrix().ToRwMatrix();

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();

	if (!pPlayerPool || !pVehiclePool) return;

	spSync.vecPos.x = matPos.pos.x;
	spSync.vecPos.y = matPos.pos.y;
	spSync.vecPos.z = matPos.pos.z;
	spSync.lrAnalog = lrAnalog;
	spSync.udAnalog = udAnalog;
	spSync.wKeys = wKeys;

	if ((GetTickCount() - m_dwLastSendSpecTick) > GetOptimumOnFootSendRate())
	{
		m_dwLastSendSpecTick = GetTickCount();
		bsSpectatorSync.Write((uint8_t)ID_SPECTATOR_SYNC);
		bsSpectatorSync.Write((char*)&spSync, sizeof(SPECTATOR_SYNC_DATA));
		pNetGame->GetRakClient()->Send(&bsSpectatorSync, HIGH_PRIORITY, UNRELIABLE, 0);

		if ((GetTickCount() - m_dwLastSendAimSyncTick) > (GetOptimumOnFootSendRate() * 2))
		{
			m_dwLastSendAimSyncTick = GetTickCount();
			SendAimSyncData();
		}
	}

	pGame->DisplayHUD(false);

	m_pPlayerPed->SetHealth(100.0f);
	GetPlayerPed()->m_pPed->SetPosn(spSync.vecPos.x, spSync.vecPos.y, spSync.vecPos.z + 20.0f);

	// handle spectate player left the server
	if (m_byteSpectateType == SPECTATE_TYPE_PLAYER &&
		!pPlayerPool->GetSlotState(m_SpectateID))
	{
		m_byteSpectateType = SPECTATE_TYPE_NONE;
		m_bSpectateProcessed = false;
	}

	// handle spectate player is no longer active (ie Died)
	if (m_byteSpectateType == SPECTATE_TYPE_PLAYER &&
		pPlayerPool->GetSlotState(m_SpectateID) &&
		(!pPlayerPool->GetAt(m_SpectateID)->IsActive() ||
			pPlayerPool->GetAt(m_SpectateID)->GetState() == PLAYER_STATE_WASTED))
	{
		m_byteSpectateType = SPECTATE_TYPE_NONE;
		m_bSpectateProcessed = false;
	}

	if (m_bSpectateProcessed) return;

	if (m_byteSpectateType == SPECTATE_TYPE_NONE)
	{
		GetPlayerPed()->RemoveFromVehicleAndPutAt(0.0f, 0.0f, 10.0f);
        CCamera::SetPosition(50.0f, 50.0f, 50.0f, 0.0f, 0.0f, 0.0f);
        CCamera::LookAtPoint(60.0f, 60.0f, 50.0f, 2);
		m_bSpectateProcessed = true;
	}
	else if (m_byteSpectateType == SPECTATE_TYPE_PLAYER)
	{
		uint32_t dwGTAId = 0;
		CPlayerPed* pPlayerPed = 0;

		if (pPlayerPool->GetSlotState(m_SpectateID))
		{
			pPlayerPed = pPlayerPool->GetAt(m_SpectateID)->GetPlayerPed();
			if (pPlayerPed)
			{
				dwGTAId = pPlayerPed->m_dwGTAId;
                CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);

                TheCamera.TakeControl(pPlayerPed->m_pPed, static_cast<eCamMode>(m_byteSpectateMode), eSwitchType::JUMPCUT, 1);
				//pGame->GetCamera()->AttachToEntity(m_pPlayerPed);
				m_bSpectateProcessed = true;
			}
		}
	}
	else if (m_byteSpectateType == SPECTATE_TYPE_VEHICLE)
	{
		CVehicle* pVehicle = nullptr;
		uint32_t dwGTAId = 0;
		
		pVehicle = pVehiclePool->GetAt((VEHICLEID)m_SpectateID);
		if (pVehicle)
		{
			dwGTAId = pVehicle->m_dwGTAId;
            CCamera &TheCamera = *reinterpret_cast<CCamera *>(g_libGTASA + 0x9F86F8);

            TheCamera.TakeControl(pVehicle->m_pVehicle, static_cast<eCamMode>(m_byteSpectateMode), eSwitchType::JUMPCUT, 1);
			//pGame->GetCamera()->AttachToEntity(pVehicle);
			m_bSpectateProcessed = true;
		}
	}
}

bool CLocalPlayer::Spawn()
{
	if (!m_bHasSpawnInfo) {
		return false;
	}

	// voice
	SpeakerList::Show();
	MicroIcon::Show();

	if (m_bSpawnDialogShowed == true)
	{
		m_bSpawnDialogShowed = false;
		if (pUI) pUI->spawn()->setVisible(false);
	}


    CCamera::SetBehindPlayer();
	pGame->DisplayHUD(true);
	m_pPlayerPed->TogglePlayerControllable(true);

	if (!bFirstSpawn) {
		m_pPlayerPed->SetInitialState();
	}
	else {
		bFirstSpawn = false;
	}

	pGame->RefreshStreamingAt(m_SpawnInfo.vecPos.x, m_SpawnInfo.vecPos.y);

	if (m_pPlayerPed->IsCuffed()) {
	//	m_pPlayerPed->ToggleCuffed(false);
	}

	m_pPlayerPed->RestartIfWastedAt(&m_SpawnInfo.vecPos, m_SpawnInfo.fRotation);
	m_pPlayerPed->SetModelIndex(m_SpawnInfo.iSkin);
	m_pPlayerPed->ClearWeapons();
	m_pPlayerPed->ResetDamageEntity();

	//ApplySpecialAction(0);

	//_this->field_2DE = 0;

	if (m_SpawnInfo.iSpawnWeapons[2] != -1) {
		m_pPlayerPed->GiveWeapon(m_SpawnInfo.iSpawnWeapons[2],
			m_SpawnInfo.iSpawnWeaponsAmmo[2]);
	}

	if (m_SpawnInfo.iSpawnWeapons[1] != -1) {
		m_pPlayerPed->GiveWeapon(m_SpawnInfo.iSpawnWeapons[1],
			m_SpawnInfo.iSpawnWeaponsAmmo[1]);
	}

	if (m_SpawnInfo.iSpawnWeapons[0] != -1) {
		m_pPlayerPed->GiveWeapon(m_SpawnInfo.iSpawnWeapons[0],
			m_SpawnInfo.iSpawnWeaponsAmmo[0]);
	}

	pGame->DisableTrainTraffic();

	m_pPlayerPed->m_pPed->SetPosn(m_SpawnInfo.vecPos.x,
		m_SpawnInfo.vecPos.y, m_SpawnInfo.vecPos.z + 0.5f);

	m_pPlayerPed->SetTargetRotation(m_SpawnInfo.fRotation);

	// ПРАВКА b210: игрок появился в мире — серверную камеру отпускаем ровно здесь.
	// До этой строки её держала HoldServerCamera (каждый кадр из
	// CWorld::ProcessPedsAfterPreRender), а не экран выбора: тот гаснет вместе с
	// m_bIsActive как раз в этот миг. Именно этот переход игрок и описал как «камера
	// резко ушла, уходит когда закончила свою работу».
	CCamera::ClearServerCamera();

	m_bIsWasted = false;
	m_bIsActive = true;
	m_bWaitingForSpawnRequestReply = false;
	m_surfData.bIsActive = false;

	RakNet::BitStream bsSendSpawn;
	pNetGame->GetRakClient()->RPC(&RPC_Spawn, &bsSendSpawn, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);

	m_iDisplayZoneTick = GetTickCount() + 1000;

	return true;
}
// 0.3.7
void CLocalPlayer::HandleClassSelection()
{
	m_bClearedToSpawn = false;
	if (m_pPlayerPed) {
		m_pPlayerPed->SetInitialState();
		m_pPlayerPed->SetHealth(100.0f);
		m_pPlayerPed->TogglePlayerControllable(false);
	}
}
// 0.3.7
void CLocalPlayer::SendWastedNotification()
{
	uint8_t byteDeathReason;
	PLAYERID WhoWasResponsible = INVALID_PLAYER_ID;
	RakNet::BitStream bsPlayerDeath;
	byteDeathReason = m_pPlayerPed->FindDeathReasonAndResponsiblePlayer(&WhoWasResponsible);
	bsPlayerDeath.Write(byteDeathReason);
	bsPlayerDeath.Write(WhoWasResponsible);
    Log("SendWastedNotification %d %d", byteDeathReason, WhoWasResponsible);
	pNetGame->GetRakClient()->RPC(&RPC_Death, &bsPlayerDeath, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}
// 0.3.7 (ํๅ๒ extKeys ่ this->field_104 = 1)
void CLocalPlayer::SendOnFootFullSyncData()
{
	RakNet::BitStream bsPlayerSync;
	RwMatrix matPlayer;
	CVector vecMoveSpeed;
	uint16_t lrAnalog, udAnalog;
	uint8_t exKeys = m_pPlayerPed->GetAdditionalKeys();
	uint16_t wKeys = m_pPlayerPed->GetKeys(&lrAnalog, &udAnalog);
	if (wKeys & 1024) Log("OnFoot sync: wKeys=0x%04x (KEY_WALK/ALT)", wKeys);

	ONFOOT_SYNC_DATA ofSync;

    matPlayer = m_pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();
    vecMoveSpeed = m_pPlayerPed->m_pPed->GetMoveSpeed();
	
	ofSync.lrAnalog = lrAnalog;
	ofSync.udAnalog = udAnalog;
	ofSync.wKeys = wKeys;
	ofSync.vecPos.x = matPlayer.pos.x;
	ofSync.vecPos.y = matPlayer.pos.y;
	ofSync.vecPos.z = matPlayer.pos.z;

	ofSync.quat.SetFromMatrix(&matPlayer);
	ofSync.quat.Normalize();

	if (FloatOffset(ofSync.quat.w, m_ofSync.quat.w) < 0.00001 &&
		FloatOffset(ofSync.quat.x, m_ofSync.quat.x) < 0.00001 &&
		FloatOffset(ofSync.quat.y, m_ofSync.quat.y) < 0.00001 &&
		FloatOffset(ofSync.quat.z, m_ofSync.quat.z) < 0.00001)
	{
		ofSync.quat.Set(m_ofSync.quat);
	}

	ofSync.byteHealth = (uint8_t)m_pPlayerPed->GetHealth();
	ofSync.byteArmour = (uint8_t)m_pPlayerPed->GetArmour();

	ofSync.byteCurrentWeapon = (exKeys << 6) | ofSync.byteCurrentWeapon & 0x3F;
	ofSync.byteCurrentWeapon ^= (ofSync.byteCurrentWeapon ^ m_pPlayerPed->GetCurrentWeapon()) & 0x3F;
	ofSync.byteSpecialAction = GetSpecialAction();
	ofSync.vecMoveSpeed.x = vecMoveSpeed.x;
	ofSync.vecMoveSpeed.y = vecMoveSpeed.y;
	ofSync.vecMoveSpeed.z = vecMoveSpeed.z;

    ofSync.vecSurfOffsets.x = 0.0f;
    ofSync.vecSurfOffsets.y = 0.0f;
    ofSync.vecSurfOffsets.z = 0.0f;
    ofSync.wSurfID = 0;
	if(m_surfData.bIsActive){
		if(m_surfData.bIsVehicle && m_surfData.dwSurfVehID != INVALID_VEHICLE_ID){
			CVehicle* pVeh = (CVehicle*)m_surfData.pSurfInst;
			ofSync.vecSurfOffsets.x = m_surfData.vecOffsetPos.x;
			ofSync.vecSurfOffsets.y = m_surfData.vecOffsetPos.y;
			ofSync.vecSurfOffsets.z = m_surfData.vecOffsetPos.z;
			ofSync.wSurfID = m_surfData.dwSurfVehID;
		}
	}

	ofSync.dwAnimation = 0;
	//_this->field_104 = 1;

	// ТАЙМЕР 500 мс — НЕ ОПТИМИЗАЦИЯ, А ОБЯЗАТЕЛЬНЫЙ «ЖИВОЙ» ПАКЕТ.
	//
	// Здесь он был закомментирован (и в базе тоже), и из-за этого стоящий на
	// месте игрок не отправлял НИЧЕГО: memcmp видел те же самые байты и молчал.
	// Сервер считает игрока активным по ID_PLAYER_SYNC, поэтому после 2-3 секунд
	// покоя он уходил в AFK, и команда из чата не проходила, пока не двинешься.
	// Ниже, в ветке машины, ровно эта же проверка с теми же 500 мс стоит и НЕ
	// закомментирована — образец берём оттуда.
	const uint32_t dwOnFootGap = GetTickCount() - m_dwLastUpdateOnFootData;
	if (dwOnFootGap > 500 || memcmp(&m_ofSync, &ofSync, sizeof(ONFOOT_SYNC_DATA)))
	{
		m_dwLastUpdateOnFootData = GetTickCount();

		// ВРЕМЕННАЯ ДИАГНОСТИКА (удалить): доказывает, что стоящий на месте игрок
		// всё равно шлёт sync. Пишем каждый 10-й холостой пакет, чтобы не сорить.
		if (dwOnFootGap > 500) {
			static int s_nIdleSyncLogged = 0;
			if ((s_nIdleSyncLogged++ % 10) == 0)
				Log("[AFK] холостой sync #%d: пауза %u мс, позиция %.2f %.2f %.2f",
					s_nIdleSyncLogged, dwOnFootGap, ofSync.vecPos.x, ofSync.vecPos.y, ofSync.vecPos.z);
		}

		bsPlayerSync.Write((uint8_t)ID_PLAYER_SYNC);
		bsPlayerSync.Write((char*)&ofSync, sizeof(ONFOOT_SYNC_DATA));
		pNetGame->GetRakClient()->Send(&bsPlayerSync, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 1);
        m_ofSync = ofSync;
	}
}

void CLocalPlayer::SendInCarFullSyncData()
{
	CPlayerPed* pPlayerPed = m_pPlayerPed;

	if (!pPlayerPed) return;

	INCAR_SYNC_DATA icSync;
	memset(&icSync, 0, sizeof(INCAR_SYNC_DATA));

	CVehiclePool *pVehiclePool = pNetGame->GetVehiclePool();
	if(!pVehiclePool) return;

	icSync.VehicleID = pVehiclePool->FindIDFromGtaPtr(m_pPlayerPed->GetGtaVehicle());
	if(icSync.VehicleID == INVALID_VEHICLE_ID) return;

	CVehicle *pVehicle = m_pPlayerPed->GetCurrentVehicle();
	if(!pVehicle) return;

	uint16_t lrAnalog, udAnalog;
	uint8_t exKeys = m_pPlayerPed->GetAdditionalKeys();
	uint16_t wKeys = m_pPlayerPed->GetKeys(&lrAnalog, &udAnalog);

	icSync.lrAnalog = lrAnalog;
	icSync.udAnalog = udAnalog;
	icSync.wKeys = wKeys;

	RwMatrix mat;
	CVector vecMoveSpeed;
    pVehicle->m_pVehicle->GetMatrix(&mat);
    vecMoveSpeed = pVehicle->m_pVehicle->GetMoveSpeed();

    icSync.quat.SetFromMatrix(&mat);
    icSync.quat.Normalize();

    if (	FloatOffset(icSync.quat.w, m_icSync.quat.w) < 0.00001f
            &&	FloatOffset(icSync.quat.x, m_icSync.quat.x) < 0.00001f
            &&	FloatOffset(icSync.quat.y, m_icSync.quat.y) < 0.00001f
            &&	FloatOffset(icSync.quat.z, m_icSync.quat.z) < 0.00001f)
    {
        icSync.quat.Set(m_icSync.quat);
    }

    icSync.vecPos = mat.pos;

	icSync.vecMoveSpeed.x = vecMoveSpeed.x;
	icSync.vecMoveSpeed.y = vecMoveSpeed.y;
	icSync.vecMoveSpeed.z = vecMoveSpeed.z;

	icSync.fCarHealth = pVehicle->GetHealth();
	icSync.bytePlayerHealth = m_pPlayerPed->GetHealth();
	icSync.bytePlayerArmour = m_pPlayerPed->GetArmour();

	icSync.byteCurrentWeapon = (exKeys << 6) | icSync.byteCurrentWeapon & 0x3F;
	icSync.byteCurrentWeapon ^= (icSync.byteCurrentWeapon ^ m_pPlayerPed->GetCurrentWeapon()) & 0x3F;

	icSync.TrailerID = INVALID_VEHICLE_ID;

	CVehicle *pTrailer = pVehicle->GetTrailer();
	if(pTrailer && pTrailer->m_pVehicle && pTrailer->GetTractor() == pVehicle)
	{
		pVehicle->SetTrailer(pTrailer);
		icSync.TrailerID = pVehiclePool->FindIDFromGtaPtr(pTrailer->m_pVehicle);
	}
	else pVehicle->SetTrailer(NULL);

	if (pVehicle->m_pVehicle->GetModelId() == TRAIN_PASSENGER_LOCO ||
		pVehicle->m_pVehicle->GetModelId() == TRAIN_FREIGHT_LOCO ||
		pVehicle->m_pVehicle->GetModelId() == TRAIN_TRAM)
	{
		icSync.fTrainSpeed = pVehicle->GetTrainSpeed();
	}
	else if(pVehicle->GetVehicleSubtype() == VEHICLE_SUBTYPE_BIKE ||
		pVehicle->GetVehicleSubtype() == VEHICLE_SUBTYPE_PUSHBIKE)
	{
		icSync.fTrainSpeed = pVehicle->GetBikeLean();
	}
	else if (pVehicle->m_pVehicle->GetModelId() == HYDRA)
	{
		icSync.fTrainSpeed = pVehicle->GetHydraThrusters();
	}
	else
	{
		icSync.fTrainSpeed = 0.0f;
	}

	icSync.byteSirenOn = 0;
	if(pVehicle->SirenEnabled()) icSync.byteSirenOn = 1;

	if(pVehicle->GetVehicleSubtype() == VEHICLE_SUBTYPE_PLANE)
	{
		if(pVehicle->IsLandingGearNotUp()) icSync.byteLandingGearState = 1;
		else icSync.byteLandingGearState = 0;
	}

    if(icSync.TrailerID != INVALID_VEHICLE_ID)
        SendTrailerData(icSync.TrailerID);

	//if (IsNeedSyncDataSend(&m_icSync, &icSync, sizeof(INCAR_SYNC_DATA)))
	if( (GetTickCount() - m_dwLastUpdateInCarData) > 500 || memcmp(&m_icSync, &icSync, sizeof(INCAR_SYNC_DATA)))
	{
		RakNet::BitStream bsVehicleSync;
		bsVehicleSync.Write((uint8_t) ID_VEHICLE_SYNC);
		bsVehicleSync.Write((char *) &icSync, sizeof(INCAR_SYNC_DATA));
		pNetGame->GetRakClient()->Send(&bsVehicleSync, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 0);

		memcpy(&m_icSync, &icSync, sizeof(INCAR_SYNC_DATA));
	}

	//if (pVehicle->HasTurret() || GetTickCount() - m_dwLastSendAimSyncTick > 1000)
	//{
	//	m_dwLastSendAimSyncTick = GetTickCount();
	//	SendAimSyncData();
	//}

}

void CLocalPlayer::SendTrailerData(VEHICLEID vehicleId)
{
	TRAILER_SYNC_DATA trSync;
	memset(&trSync, 0, sizeof(TRAILER_SYNC_DATA));

	CVehiclePool *pVehiclePool = pNetGame->GetVehiclePool();
	if(!pVehiclePool) return;
	
	CVehicle* pTrailer = pVehiclePool->GetAt(vehicleId);
	if(pTrailer)
	{
		RwMatrix matTrailer = pTrailer->m_pVehicle->GetMatrix().ToRwMatrix();
        CQuaternion syncQuat;
        syncQuat.SetFromMatrix(&matTrailer);
        trSync.quat = syncQuat;
		
		trSync.trailerId = vehicleId;

		trSync.vecPos.x = matTrailer.pos.x;
		trSync.vecPos.y = matTrailer.pos.y;
		trSync.vecPos.z = matTrailer.pos.z;

        trSync.vecMoveSpeed = pTrailer->m_pVehicle->GetMoveSpeed();
        trSync.vecTurnSpeed = pTrailer->m_pVehicle->GetTurnSpeed();

		//if(IsNeedSyncDataSend(&m_TrailerData, &trSync, sizeof(TRAILER_SYNC_DATA)))
		//{
			RakNet::BitStream bsTrailerSync;
			bsTrailerSync.Write((uint8_t)ID_TRAILER_SYNC);
			bsTrailerSync.Write((char*)&trSync, sizeof (TRAILER_SYNC_DATA));
			pNetGame->GetRakClient()->Send(&bsTrailerSync,HIGH_PRIORITY,UNRELIABLE_SEQUENCED,0);

			memcpy(&m_TrailerData, &trSync, sizeof(TRAILER_SYNC_DATA));
		//}
	}
}

void CLocalPlayer::SendPassengerFullSyncData()
{
	RakNet::BitStream bsData;
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	uint16_t lrAnalog, udAnalog;
	uint8_t exKeys = m_pPlayerPed->GetAdditionalKeys();
	uint16_t wkeys = m_pPlayerPed->GetKeys(&lrAnalog, &udAnalog);

	PASSENGER_SYNC_DATA psSync;
	memset(&psSync, 0, sizeof(PASSENGER_SYNC_DATA));

    CVehicleGTA* pGtaVehicle = m_pPlayerPed->GetGtaVehicle();
	psSync.VehicleID = pVehiclePool->FindIDFromGtaPtr(pGtaVehicle);
	if (psSync.VehicleID == INVALID_VEHICLE_ID) return;

	psSync.lrAnalog = lrAnalog;
	psSync.udAnalog = udAnalog;
	psSync.wKeys = wkeys;
	psSync.byteCurrentWeapon = (exKeys << 6) | psSync.byteCurrentWeapon & 0x3F;
	psSync.byteCurrentWeapon ^= (psSync.byteCurrentWeapon ^ m_pPlayerPed->GetCurrentWeapon()) & 0x3F;
	psSync.bytePlayerHealth = m_pPlayerPed->GetHealth();
	psSync.bytePlayerArmour = m_pPlayerPed->GetArmour();
	psSync.byteSeatFlags ^= (psSync.byteSeatFlags ^ m_pPlayerPed->GetVehicleSeatID()) & 0x3F;
	uint8_t byteUnk = psSync.byteSeatFlags & 0x7F;
	//if(m_pPlayerPed->IsCuffed()) byteUnk = psSync.byteSeatFlags | 0x80;
	psSync.byteSeatFlags = (byteUnk ^ (m_pPlayerPed->IsInPassengerDriveByMode() << 6)) & 0x40 ^ byteUnk;

    psSync.vecPos = m_pPlayerPed->m_pPed->GetPosition();

	if (IsNeedSyncDataSend(&m_psSync, &psSync, sizeof(PASSENGER_SYNC_DATA)))
	{
		bsData.Write((char)ID_PASSENGER_SYNC);
		bsData.Write((char*)& psSync, sizeof(PASSENGER_SYNC_DATA));
		pNetGame->GetRakClient()->Send(&bsData, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 1);
		memcpy(&m_psSync, &psSync, sizeof(PASSENGER_SYNC_DATA));
	}

	if(m_bPassengerDriveByMode)	SendAimSyncData();
}
// 0.3.7
void CLocalPlayer::SendAimSyncData()
{
	AIM_SYNC_DATA aimSync;

	CAMERA_AIM* caAim = m_pPlayerPed->GetCurrentAim();

	aimSync.byteCamMode = m_pPlayerPed->GetCameraMode();
	aimSync.vecAimf.x = caAim->f1x;
	aimSync.vecAimf.y = caAim->f1y;
	aimSync.vecAimf.z = caAim->f1z;
	aimSync.vecAimPos.x = caAim->pos1x;
	aimSync.vecAimPos.y = caAim->pos1y;
	aimSync.vecAimPos.z = caAim->pos1z;
	aimSync.fAimZ = m_pPlayerPed->GetAimZ();
	aimSync.aspect_ratio = GameGetAspectRatio() * 255.0;
	aimSync.byteCamExtZoom = static_cast<unsigned char>(m_pPlayerPed->GetCameraExtendedZoom() * 63.0f) & 63;

    CWeapon* pwstWeapon = m_pPlayerPed->GetCurrentWeaponSlot();
	if (pwstWeapon->dwState == 2)
		aimSync.byteWeaponState = WEAPONSTATE_RELOADING;
	else
		aimSync.byteWeaponState = (pwstWeapon->dwAmmoInClip > 1) ? WEAPONSTATE_FIRING : pwstWeapon->dwAmmoInClip;

	if ((GetTickCount() - m_dwLastSendSyncTick) > 500 || memcmp(&m_aimSync, &aimSync, sizeof(AIM_SYNC_DATA)))
	{
		m_dwLastSendSyncTick = GetTickCount();
		RakNet::BitStream bsAimSync;
		bsAimSync.Write((char)ID_AIM_SYNC);
		bsAimSync.Write((char*)&aimSync, sizeof(AIM_SYNC_DATA));
		pNetGame->GetRakClient()->Send(&bsAimSync, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 1);
		memcpy(&m_aimSync, &aimSync, sizeof(AIM_SYNC_DATA));
	}
}

void CLocalPlayer::SendStatsUpdate()
{
	if(m_statsData.dwLastMoney != pGame->GetLocalMoney() ||
	   m_statsData.dwLastDrunkLevel != m_pPlayerPed->GetDrunkLevel())
	{
		m_statsData.dwLastMoney = pGame->GetLocalMoney();
		m_statsData.dwLastDrunkLevel = m_pPlayerPed->GetDrunkLevel();

		RakNet::BitStream bsStats;
		bsStats.Write((uint8_t)ID_STATS_UPDATE);
		bsStats.Write(m_statsData.dwLastMoney);
		bsStats.Write(m_statsData.dwLastDrunkLevel);
		pNetGame->GetRakClient()->Send(&bsStats, HIGH_PRIORITY, UNRELIABLE, 0);
	}
}

void CLocalPlayer::CheckWeapons()
{
	if (m_pPlayerPed->IsInVehicle()) return;

	//uint8_t byteCurWep = m_pPlayerPed->GetCurrentWeapon();
	bool bMSend = false;

	for (int i = 0; i < 13; i++) {

		if (m_byteLastWeapon[i] != m_pPlayerPed->m_pPed->m_aWeapons[i].dwType ||
			m_dwLastAmmo[i] != m_pPlayerPed->m_pPed->m_aWeapons[i].dwAmmo)
		{
			m_byteLastWeapon[i] = m_pPlayerPed->m_pPed->m_aWeapons[i].dwType;
			m_dwLastAmmo[i] = m_pPlayerPed->m_pPed->m_aWeapons[i].dwAmmo;

			bMSend = true;
			break;
		}

	}
	if (bMSend) {
		RakNet::BitStream bsWeapons;
		bsWeapons.Write((BYTE) ID_WEAPONS_UPDATE);

		for (int i = 0; i < 13; i++) {

			bsWeapons.Write((uint8_t) i);
			bsWeapons.Write((uint8_t) m_byteLastWeapon[i]);
			bsWeapons.Write((uint16_t) m_dwLastAmmo[i]);
		}
		pNetGame->GetRakClient()->Send(&bsWeapons, HIGH_PRIORITY, RELIABLE, 0);
	}
}
// 0.3.7
void CLocalPlayer::UpdateRemoteInterior(uint8_t byteInterior)
{
	m_byteCurInterior = byteInterior;
	RakNet::BitStream bsUpdateInterior;
	bsUpdateInterior.Write(byteInterior);
	pNetGame->GetRakClient()->RPC(&RPC_SetInteriorId, &bsUpdateInterior, HIGH_PRIORITY, RELIABLE, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}

void CLocalPlayer::UpdateCameraTarget()
{

}

void CLocalPlayer::ProcessSurfing() {


}
void CLocalPlayer::UpdateSurfing() {

}

void CLocalPlayer::MoveHeadWithCamera()
{

}
extern bool bNeedEnterVehicle;
// 0.3.7
/*bool CLocalPlayer::EnterVehicleAsPassenger()
{
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();

	// CTouchInterface::IsDoubleTapped
	//int isHeldDown = ((int (*)(int, bool, int))(g_libGTASA + 0x2B2068 + 1))(0, true, 1);
	//if (!isHeldDown) return false;
	//if (!bNeedEnterVehicle) return false;

	VEHICLEID ClosetVehicleID = pVehiclePool->FindNearestToLocalPlayerPed();
	CVehicle* pVehicle = pVehiclePool->GetAt(ClosetVehicleID);
	if (!pVehicle) return false;

	if (pVehicle->GetDistanceFromLocalPlayerPed() < 8.0f)
	{
		if (m_pPlayerPed->GetCurrentWeapon() == WEAPON_PARACHUTE) {
			m_pPlayerPed->SetArmedWeapon(0, false);
		}

		m_pPlayerPed->EnterVehicle(pVehicle->m_dwGTAId, true);
		SendEnterVehicleNotification(ClosetVehicleID, true);
		bNeedEnterVehicle = false;
		return true;
	}
	bNeedEnterVehicle = false;
	return false;
}*/

bool CLocalPlayer::HandlePassengerEntry()
{
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();

	// CTouchInterface::IsDoubleTapped
	//int isHeldDown = ((int (*)(int, bool, int))(g_libGTASA + 0x2B2068 + 1))(0, true, 1);
	//if (!isHeldDown) return false;

	if (!bNeedEnterVehicle) return false;
	VEHICLEID ClosetVehicleID = pVehiclePool->FindNearestToLocalPlayerPed();
	CVehicle* pVehicle = pVehiclePool->GetAt(ClosetVehicleID);
	if (!pVehicle) return false;

	if (pVehicle->m_pVehicle->GetDistanceFromLocalPlayerPed() < 8.0f)
	{
		if (m_pPlayerPed->GetCurrentWeapon() == WEAPON_PARACHUTE) {
			m_pPlayerPed->SetArmedWeapon(0, false);
		}

		m_pPlayerPed->EnterVehicle(pVehicle->m_dwGTAId, true);
		SendEnterVehicleNotification(ClosetVehicleID, true);
		bNeedEnterVehicle = false;
		Log("[VEH] кнопка G: сажаю пассажиром в авто %d", (int)ClosetVehicleID);
	}
	bNeedEnterVehicle = false;
	return true;
}

bool CLocalPlayer::GbuttonEnterVehicleAsPassenger()
{
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!bNeedEnterVehicle) return false;
	VEHICLEID ClosetVehicleID = pVehiclePool->FindNearestToLocalPlayerPed();
	CVehicle* pVehicle = pVehiclePool->GetAt(ClosetVehicleID);
	if (!pVehicle) return false;

	if (pVehicle->m_pVehicle->GetDistanceFromLocalPlayerPed() < 8.0f)
	{
		if (m_pPlayerPed->GetCurrentWeapon() == WEAPON_PARACHUTE) {
			m_pPlayerPed->SetArmedWeapon(0, false);
		}

		m_pPlayerPed->EnterVehicle(pVehicle->m_dwGTAId, true);
		SendEnterVehicleNotification(ClosetVehicleID, true);
		bNeedEnterVehicle = false;
		return true;
	}
	bNeedEnterVehicle = false;
	return false;
}


bool CLocalPlayer::EnterVehicleAsDriver()
{
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	VEHICLEID ClosetVehicleID = pVehiclePool->FindNearestToLocalPlayerPed();
	CVehicle* pVehicle = pVehiclePool->GetAt(ClosetVehicleID);
	if (!pVehicle) return false;

	if (pVehicle->m_pVehicle->GetDistanceFromLocalPlayerPed() < 8.0f)
	{
		if (m_pPlayerPed->GetCurrentWeapon() == WEAPON_PARACHUTE) {
			m_pPlayerPed->SetArmedWeapon(0, false);
		}

		m_pPlayerPed->EnterVehicle(pVehicle->m_dwGTAId, false);
		//SendEnterVehicleNotification(ClosetVehicleID, false);
		return true;
	}

	return false;
}

/*bool g_bForceEnterVehicle = false;

void CLocalPlayer::HandlePassengerEntry()
{
	if (bNeedEnterVehicle == true)
	{
		//GbuttonEnterVehicleAsPassenger();
		EnterVehicleAsPassenger();
		//bNeedEnterVehicle = false;
		return;
	}
	static uint32_t dwTimeElapsed = GetTickCount();
	static int iReleasedCount = 0;

	// íàæàòà êíîïêà ïîñàäêè â àâòî?
	int isReleased = ((int (*)(int, int, int))(g_libGTASA + 0x2B0D5C + 1))(0, 0, true);

	// êíîïêà íàæàòà â ïåðâûé ðàç?
	if (isReleased == true && iReleasedCount == 0)
	{
		dwTimeElapsed = GetTickCount();
		iReleasedCount = 1;
		return;
	}

	// óâåëè÷èâàåì ñ÷åò÷èê
	if (isReleased) iReleasedCount++;

	// âðåìÿ íà äàáë-êëèê ïðîøëî
	if (GetTickCount() - dwTimeElapsed > 300)
	{
		// ïðîèçâåäåíî 2 íàæàòèÿ çà 500ìñ
		if (iReleasedCount == 2)
		{
			EnterVehicleAsPassenger();
		}
		else if (iReleasedCount == 1)
		{
			//EnterVehicleAsDriver();
			g_bForceEnterVehicle = true;
		}

		// îáíóëÿåì ñ÷åò÷èêè
		dwTimeElapsed = GetTickCount();
		iReleasedCount = 0;
	}
}*/

void CLocalPlayer::ProcessOnFootWorldBounds()
{
	if(pGame->GetActiveInterior() != 0) return; // can't enforce inside interior

	/*if(m_pPlayerPed->EnforceWorldBoundries(
			pNetGame->m_pNetSet->fWorldBounds[0], pNetGame->m_pNetSet->fWorldBounds[1],
			pNetGame->m_pNetSet->fWorldBounds[2], pNetGame->m_pNetSet->fWorldBounds[3]))
	{
		m_pPlayerPed->SetArmedWeapon(0, 0);
		pGame->DisplayGameText("Stay within the ~r~world boundries", 1000, 5);
	}*/
}

void CLocalPlayer::ProcessInCarWorldBounds()
{
	/*CVehiclePool *pVehiclePool = pNetGame->GetVehiclePool();
	if(pVehiclePool)
	{
		if(pGame->GetActiveInterior() != 0) return; // can't enforce inside interior

		VEHICLEID vehicleId = pVehiclePool->FindIDFromGtaPtr(m_pPlayerPed->GetGtaVehicle());
		if(vehicleId != INVALID_VEHICLE_ID)
		{
			CVehicle *pVehicle = pVehiclePool->GetAt(vehicleId);
			if(pVehicle)
			{
				if(pVehicle->EnforceWorldBoundries(
						pNetGame->m_pNetSet->fWorldBounds[0], pNetGame->m_pNetSet->fWorldBounds[1],
						pNetGame->m_pNetSet->fWorldBounds[2], pNetGame->m_pNetSet->fWorldBounds[3]))
				{
					pGame->DisplayGameText("Stay within the ~r~world boundries", 1000, 5);
				}
			}
		}
	}*/
}
// 0.3.7
bool CLocalPlayer::CompareOnFootSyncKeys(uint16_t wKeys, uint16_t lrAnalog, uint16_t udAnalog)
{
	return wKeys != m_ofSync.wKeys || udAnalog != m_ofSync.udAnalog || lrAnalog != m_ofSync.lrAnalog;
}
// 0.3.7
int CLocalPlayer::GetOptimumOnFootSendRate()
{
	if(!m_pPlayerPed) return 1000;

	if(pNetGame->m_bLanMode) return 15;
	else
	{
		int iNumPlayersInRange = 0;
		for(int i = 2; i < 120; i++)
			if(bUsedPlayerSlots[i]) iNumPlayersInRange++;

		return (iNetModeNormalOnFootSendRate + iNumPlayersInRange);
	}
}
// 0.3.7
int CLocalPlayer::GetOptimumInCarSendRate()
{
	if(!m_pPlayerPed) return 1000;

	if(pNetGame->m_bLanMode) return 15;
	else
	{
		int iNumPlayersInRange = 0;
		for(int i = 0; i < 120; i++)
			if(bUsedPlayerSlots[i]) iNumPlayersInRange++;

		return (iNetModeNormalInCarSendRate + iNumPlayersInRange);
	}
}

void CLocalPlayer::UpdateVehicleDamage(VEHICLEID vehicleID)
{

}
// 0.3.7
void CLocalPlayer::SendNextClass()
{
	RwMatrix matPlayer;

	if (!m_bSpawnDialogShowed) return;

	m_bClearedToSpawn = false;
    matPlayer = m_pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();

	if (m_iSelectedClass == (pNetGame->m_pNetSet->iSpawnsAvailable - 1)) m_iSelectedClass = 0;
	else m_iSelectedClass++;

	pGame->PlaySound(1052, matPlayer.pos.x, matPlayer.pos.y, matPlayer.pos.z);
	RequestClass(m_iSelectedClass);
}
// 0.3.7
void CLocalPlayer::SendPrevClass()
{
	RwMatrix matPlayer;

	if (!m_bSpawnDialogShowed) return;

	m_bClearedToSpawn = false;
    matPlayer = m_pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();

	if (m_iSelectedClass == 0) m_iSelectedClass = (pNetGame->m_pNetSet->iSpawnsAvailable - 1);
	else m_iSelectedClass--;

	pGame->PlaySound(1053, matPlayer.pos.x, matPlayer.pos.y, matPlayer.pos.z);
	RequestClass(m_iSelectedClass);
}
// 0.3.7
void CLocalPlayer::SendSpawn()
{
	if (!m_bSpawnDialogShowed) return;

	RequestSpawn();
	m_bWaitingForSpawnRequestReply = true;
}
// 0.3.7
void CLocalPlayer::RequestClass(int iClass)
{
	RakNet::BitStream bsClassRequest;
	bsClassRequest.Write(iClass);
	pNetGame->GetRakClient()->RPC(&RPC_RequestClass, &bsClassRequest, HIGH_PRIORITY, RELIABLE, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}
// 0.3.7
void CLocalPlayer::RequestSpawn()
{
	RakNet::BitStream bsSpawnRequest;
	pNetGame->GetRakClient()->RPC(&RPC_RequestSpawn, &bsSpawnRequest, HIGH_PRIORITY, RELIABLE, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}

void CLocalPlayer::ApplySpecialAction(uint8_t byteSpecialAction)
{
	if(!m_pPlayerPed) return;

	m_pPlayerPed->iSpecialAction = byteSpecialAction;

	if(byteSpecialAction != SPECIAL_ACTION_USECELLPHONE && m_pPlayerPed->IsCellphoneEnabled())
		m_pPlayerPed->ToggleCellphone(0);
	if(byteSpecialAction != SPECIAL_ACTION_USEJETPACK && m_pPlayerPed->IsInJetpackMode())
		m_pPlayerPed->StopJetpack();
	if(byteSpecialAction != SPECIAL_ACTION_HANDSUP && m_pPlayerPed->HasHandsUp())
		m_pPlayerPed->TogglePlayerControllable(true);
	if(m_pPlayerPed->GetDanceStyle() != -1)
	{
		if((byteSpecialAction != SPECIAL_ACTION_DANCE1 ||
			byteSpecialAction != SPECIAL_ACTION_DANCE2 ||
			byteSpecialAction != SPECIAL_ACTION_DANCE3 ||
			byteSpecialAction != SPECIAL_ACTION_DANCE4))
		{
			m_pPlayerPed->StopDancing();
		}
	}
	if(byteSpecialAction != SPECIAL_ACTION_PISSING && m_pPlayerPed->IsPissing())
		m_pPlayerPed->StopPissing();
	if(m_pPlayerPed->GetStuff() != eStuffType::STUFF_TYPE_NONE)
	{
		if(byteSpecialAction != SPECIAL_ACTION_DRINK_BEER ||
			byteSpecialAction != SPECIAL_ACTION_SMOKE_CIGGY ||
			byteSpecialAction != SPECIAL_ACTION_DRINK_WINE ||
			byteSpecialAction != SPECIAL_ACTION_DRINK_SPRUNK)
		{
			m_pPlayerPed->DropStuff();
		}
	}

	switch(byteSpecialAction)
	{
		default:
		case SPECIAL_ACTION_NONE:
			// ~
		break;

		case SPECIAL_ACTION_USECELLPHONE:
			m_pPlayerPed->ToggleCellphone(1);
		break;

		case SPECIAL_ACTION_STOPUSECELLPHONE:
			if(m_pPlayerPed->IsCellphoneEnabled()) m_pPlayerPed->ToggleCellphone(0);
		break;

		case SPECIAL_ACTION_USEJETPACK:
			if(!m_pPlayerPed->IsInJetpackMode()) m_pPlayerPed->StartJetpack();
		break;

		case SPECIAL_ACTION_HANDSUP:
			m_pPlayerPed->HandsUp();
		break;

		case SPECIAL_ACTION_PISSING:
			m_pPlayerPed->StartPissing();
		break;

		case SPECIAL_ACTION_DANCE1:
			m_pPlayerPed->StartDancing(1);
		break;

		case SPECIAL_ACTION_DANCE2:
			m_pPlayerPed->StartDancing(2);
		break;

		case SPECIAL_ACTION_DANCE3:
			m_pPlayerPed->StartDancing(3);
		break;

		case SPECIAL_ACTION_DANCE4:
			m_pPlayerPed->StartDancing(4);
		break;

		case SPECIAL_ACTION_DRINK_BEER:
			m_pPlayerPed->GiveStuff(eStuffType::STUFF_TYPE_BEER);
		break;

		case SPECIAL_ACTION_SMOKE_CIGGY:
			m_pPlayerPed->GiveStuff(eStuffType::STUFF_TYPE_CIGGI);
		break;

		case SPECIAL_ACTION_DRINK_WINE:
			m_pPlayerPed->GiveStuff(eStuffType::STUFF_TYPE_DYN_BEER);
		break;

		case SPECIAL_ACTION_DRINK_SPRUNK:
			m_pPlayerPed->GiveStuff(eStuffType::STUFF_TYPE_PINT_GLASS);
		break;
	}
}
// 0.3.7
void CLocalPlayer::SetSpawnInfo(PLAYER_SPAWN_INFO* pSpawnInfo)
{
	memcpy(&m_SpawnInfo, pSpawnInfo, sizeof(PLAYER_SPAWN_INFO));
	m_bHasSpawnInfo = true;
}
// 0.3.7
void CLocalPlayer::HandleClassSelectionOutcome(bool bOutcome)
{
	if (bOutcome)
	{
		if (m_pPlayerPed)
		{
			m_pPlayerPed->ClearWeapons();
			m_pPlayerPed->SetModelIndex(m_SpawnInfo.iSkin);

			// ПРАВКА b207 (15.09.2026): педа ставим ТУДА, КУДА СМОТРИТ СЕРВЕРНАЯ КАМЕРА.
			// b206 ставил его в SpawnInfo.vecPos — и это замером ОПРОВЕРГНУТО: камера
			// сервера на выборе класса стоит 1981.04 1191.06 27.83 и смотрит в
			// 1985.14 1195.11 27.64 (Лас-Вентурас, 5.77 м от камеры), а vecPos =
			// 1575.41 -1241.40 277.88 — Лос-Сантос, 4 км от камеры. Пед встал туда,
			// и его по-прежнему не видно. Точка взгляда из RPC 158 — единственная
			// «цель», которую сервер вообще называет на этом экране (позицию педа он
			// не присылает: RPC 12 в логе только после клика SELECT).
			if (!m_bIsActive && m_pPlayerPed->m_pPed)
			{
				RwMatrix matOld = m_pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();

				const bool bHaveLook = CCamera::HasServerLookAt();
				const CVector vecLook = CCamera::GetServerLookAt();
				const CVector vecWhere = bHaveLook ? vecLook : m_SpawnInfo.vecPos;

				// Центр стриминга — в точку постановки: без него под педом нет ни
				// земли, ни моделей вокруг (и мир вокруг камеры тоже не подгружен).
				pGame->RefreshStreamingAt(vecWhere.x, vecWhere.y);

				// Z. Если коллизия уже подгружена — берём землю движка, ровно как это
				// делает сам движок для маркера (CColStore::HasCollisionLoaded →
				// CWorld::FindGroundZFor3DCoord). Иначе опускаемся на 0.75 м ниже
				// точки взгляда: сервер целится стоящему педу в грудь.
				float fZ = vecWhere.z;
				int nGround = 0;
				if (bHaveLook)
				{
					const CVector vecProbe = vecWhere;
					if (CColStore::HasCollisionLoaded(vecProbe, 0))
					{
						bool bFound = false;
						CEntityGTA* pEnt = nullptr;
						const float fEngineZ = CWorld::FindGroundZFor3DCoord(
							vecWhere.x, vecWhere.y, vecWhere.z + 1.0f, &bFound, &pEnt);
						if (bFound && fEngineZ > 0.0f && fabsf(fEngineZ - vecWhere.z) <= 20.0f)
						{
							fZ = fEngineZ;
							nGround = 1;
						}
					}
					if (!nGround) fZ = vecWhere.z - 0.75f;
				}

				// Разворот: пед обязан стоять ЛИЦОМ к камере, иначе игрок увидит
				// затылок и скажет «скина не видно». Заголовок в SA считается как
				// atan2(-dx, dy) по вектору от педа к цели (game/Entity/Placeable.cpp:87).
				CCamera& TheCam = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);
				RwMatrix matCamNow = TheCam.m_mCameraMatrix.ToRwMatrix();
				const float fFace = atan2f(-(matCamNow.pos.x - vecWhere.x),
					matCamNow.pos.y - vecWhere.y);

				// ПРАВКА b208: НАСТОЯЩАЯ телепортация вместо голого SetPosn.
				// Замер b207 доказал, что голого SetPosn НЕ ХВАТАЕТ: пед честно стоял
				// в 5.8 м прямо перед камерой (srcFront=5.8), модель с геометрией
				// (atomics=1, clumpA=255, visible=1) — а кадр от этого не изменился
				// НИ НА ПИКСЕЛЬ: лев/прав половины в b206 (пед за 4 км) и в b207 (пед
				// в 5.8 м) совпали до процента. Значит дело не в месте, а в том, что
				// движок про переезд не знает.
				// Порядок ниже — родной движковый (CPhysical::Teleport): снять с мира,
				// переставить, перелить матрицу в RwFrame, вернуть в мир. Голый SetPosn
				// не делает ни UpdateRW, ни CWorld::Add, поэтому сущность остаётся
				// приписана СТАРОМУ сектору (пед числился в Лос-Сантосе, а стоял в
				// Лас-Вентурасе) — в обходе секторов у камеры её просто нет.
				CPedGTA* pPed = m_pPlayerPed->m_pPed;
				RwMatrix* pModOld = pPed->GetModellingMatrix();
				const float fModOldX = pModOld ? pModOld->pos.x : -9999.0f;
				const float fModOldY = pModOld ? pModOld->pos.y : -9999.0f;
				const float fModOldZ = pModOld ? pModOld->pos.z : -9999.0f;

				CWorld::Remove((CEntityGTA*)pPed);
				pPed->SetPosn(vecWhere.x, vecWhere.y, fZ);
				m_pPlayerPed->SetTargetRotation(fFace);
				pPed->UpdateRW();
				pPed->UpdateRwFrame();
				CWorld::Add((CEntityGTA*)pPed);

				RwMatrix* pModNew = pPed->GetModellingMatrix();
				Log("[CLASSPOS] пед -> %s %.2f %.2f %.2f (земля=%d) разворот к камере=%.1f (сервер давал %.1f) skin=%d",
					bHaveLook ? "ТОЧКА ВЗГЛЯДА камеры" : "SpawnInfo.vecPos",
					vecWhere.x, vecWhere.y, fZ, nGround, fFace, m_SpawnInfo.fRotation,
					(int)m_SpawnInfo.iSkin);
				Log("[CLASSPOS2] камера сейчас %.2f %.2f %.2f (пед был %.2f %.2f %.2f)",
					matCamNow.pos.x, matCamNow.pos.y, matCamNow.pos.z,
					matOld.pos.x, matOld.pos.y, matOld.pos.z);
				Log("[CLASSPOS3] кадр рендера (modM) был %.2f %.2f %.2f -> стал %.2f %.2f %.2f",
					fModOldX, fModOldY, fModOldZ,
					pModNew ? pModNew->pos.x : -9999.0f,
					pModNew ? pModNew->pos.y : -9999.0f,
					pModNew ? pModNew->pos.z : -9999.0f);
			}
		}

		m_bClearedToSpawn = true;
	}
}

uint8_t CLocalPlayer::GetSpecialAction()
{
	if(!m_pPlayerPed) return SPECIAL_ACTION_NONE;

	if(m_pPlayerPed->IsCrouching())
		return SPECIAL_ACTION_DUCK;

	if(m_pPlayerPed->IsEnteringVehicle() != 0)
		return SPECIAL_ACTION_ENTER_VEHICLE;

	if(m_pPlayerPed->IsExitingVehicle())
		return SPECIAL_ACTION_EXIT_VEHICLE;

	if(m_pPlayerPed->IsSitTask())
		return SPECIAL_ACTION_SITTING;

	if(m_pPlayerPed->IsInJetpackMode())
		return SPECIAL_ACTION_USEJETPACK;

	if(m_pPlayerPed->IsCuffed())
		return SPECIAL_ACTION_CUFFED;

	if(m_pPlayerPed->IsCarry())
		return SPECIAL_ACTION_CARRY;

	if(m_pPlayerPed->GetDanceStyle() != -1)
	{
		switch(m_pPlayerPed->GetDanceStyle())
		{
			case 0:
				return SPECIAL_ACTION_DANCE1;
				break;
			case 1:
				return SPECIAL_ACTION_DANCE2;
				break;
			case 2:
				return SPECIAL_ACTION_DANCE3;
				break;
			case 3:
				return SPECIAL_ACTION_DANCE4;
				break;
		}
	}

	if(m_pPlayerPed->HasHandsUp())
		return SPECIAL_ACTION_HANDSUP;

	if(m_pPlayerPed->IsCellphoneEnabled())
		return SPECIAL_ACTION_USECELLPHONE;

	if(m_pPlayerPed->IsPissing())
		return SPECIAL_ACTION_PISSING;

	if(m_pPlayerPed->GetStuff() == eStuffType::STUFF_TYPE_BEER)
		return SPECIAL_ACTION_DRINK_BEER;

	if(m_pPlayerPed->GetStuff() == eStuffType::STUFF_TYPE_DYN_BEER)
		return SPECIAL_ACTION_DRINK_WINE;

	if(m_pPlayerPed->GetStuff() == eStuffType::STUFF_TYPE_PINT_GLASS)
		return SPECIAL_ACTION_DRINK_SPRUNK;

	if(m_pPlayerPed->GetStuff() == eStuffType::STUFF_TYPE_CIGGI)
		return SPECIAL_ACTION_SMOKE_CIGGY;

	return SPECIAL_ACTION_NONE;
}
// 0.3.7
uint32_t CLocalPlayer::GetPlayerColorAsARGB()
{
	return (TranslateColorCodeToRGBA(pNetGame->GetPlayerPool()->GetLocalPlayerID()) >> 8) | 0xFF000000;
}
// 0.3.7
uint32_t CLocalPlayer::GetPlayerColorAsRGBA()
{
	return TranslateColorCodeToRGBA(pNetGame->GetPlayerPool()->GetLocalPlayerID());
}
// 0.3.7
bool CLocalPlayer::IsNeedSyncDataSend(const void* data1, const void* data2, size_t size)
{
	if (GetTickCount() - m_dwLastSendSyncTick <= 500 && !memcmp(data1, data2, size)) {
		return false;
	}

	m_dwLastSendSyncTick = GetTickCount();
	return true;
}
// 0.3.7
void CLocalPlayer::SendEnterVehicleNotification(VEHICLEID VehicleID, bool bPassenger)
{
	uint8_t bytePassenger = 0;

	if(bPassenger)
		bytePassenger = 1;
	RakNet::BitStream bsSend;
	bsSend.Write(VehicleID);
	bsSend.Write(bytePassenger);
	pNetGame->GetRakClient()->RPC(&RPC_EnterVehicle, &bsSend, HIGH_PRIORITY, RELIABLE_SEQUENCED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}
// 0.3.7
void CLocalPlayer::SpectatePlayer(PLAYERID PlayerID)
{
	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();

	if (pPlayerPool && pPlayerPool->GetSlotState(PlayerID))
	{
		CRemotePlayer* pRemotePlayer = pPlayerPool->GetAt(PlayerID);
		if (pRemotePlayer->GetState() != PLAYER_STATE_NONE &&
			pRemotePlayer->GetState() != PLAYER_STATE_WASTED)
		{
			m_byteSpectateType = SPECTATE_TYPE_PLAYER;
			m_SpectateID = PlayerID;
			m_bSpectateProcessed = false;
		}
	}
}

void CLocalPlayer::SpectateVehicle(VEHICLEID VehicleID)
{
	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();

	if (pVehiclePool && pVehiclePool->GetSlotState(VehicleID))
	{
		m_byteSpectateType = SPECTATE_TYPE_VEHICLE;
		m_SpectateID = VehicleID;
		m_bSpectateProcessed = false;
	}
}
// 0.3.7
void CLocalPlayer::SetPlayerColor(uint32_t dwColor)
{
	SetRadarColor(pNetGame->GetPlayerPool()->GetLocalPlayerID(), dwColor);
}
// 0.3.7
void CLocalPlayer::SendExitVehicleNotification(VEHICLEID VehicleID)
{
	RakNet::BitStream bsSend;

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (pVehicle)
	{
		if (!m_pPlayerPed->IsAPassenger())
			m_LastVehicle = VehicleID;

		if (pVehicle->IsATrainPart())
            CCamera::SetBehindPlayer();

		if (!pVehicle->IsRCVehicle())
		{
			bsSend.Write(VehicleID);
			pNetGame->GetRakClient()->RPC(&RPC_ExitVehicle, &bsSend, HIGH_PRIORITY, RELIABLE_SEQUENCED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
		}
	}
}
// 0.3.7
void CLocalPlayer::SendTakeDamageEvent(PLAYERID PlayerID, float fDamageFactor, int weaponType, int pedPieceType)
{
	fDamageFactor *= 0.33f;

	RakNet::BitStream bsSend;
	bsSend.Write(true);
	bsSend.Write(PlayerID);
	bsSend.Write(fDamageFactor);
	bsSend.Write(weaponType);
	bsSend.Write(pedPieceType);

	pNetGame->GetRakClient()->RPC(&RPC_PlayerGiveTakeDamage, &bsSend, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}
// 0.3.7
void CLocalPlayer::SendGiveDamageEvent(PLAYERID PlayerID, float fDamageFactor, int weaponType, int pedPieceType)
{
	fDamageFactor *= 0.33f;

	RakNet::BitStream bsSend;
	bsSend.Write(false);
	bsSend.Write(PlayerID);
	bsSend.Write(fDamageFactor);
	bsSend.Write(weaponType);
	bsSend.Write(pedPieceType);

	pNetGame->GetRakClient()->RPC(&RPC_PlayerGiveTakeDamage, &bsSend, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}
// 0.3.7
void CLocalPlayer::SendGiveDamageActorEvent(PLAYERID ActorID, float fDamageFactor, int weaponType, int pedPieceType)
{
	RakNet::BitStream bsSend;
	bsSend.Write(false);
	bsSend.Write(ActorID);
	bsSend.Write(fDamageFactor);
	bsSend.Write(weaponType);
	bsSend.Write(pedPieceType);

	pNetGame->GetRakClient()->RPC(&RPC_GiveDamageActor, &bsSend, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}

void CLocalPlayer::GiveTakeDamage(bool bGiveOrTake, uint16_t wPlayerID, float damage_amount, uint32_t weapon_id, uint32_t bodypart)
{
	RakNet::BitStream bitStream;

	bitStream.Write((bool)bGiveOrTake);
	bitStream.Write((uint16_t)wPlayerID);
	bitStream.Write((float)damage_amount);
	bitStream.Write((uint32_t)weapon_id);
	bitStream.Write((uint32_t)bodypart);

	pNetGame->GetRakClient()->RPC(&RPC_PlayerGiveTakeDamage, &bitStream, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}

void CLocalPlayer::GiveActorDamage(PLAYERID wPlayerID, float damage_amount, uint32_t weapon_id, uint32_t bodypart)
{
	RakNet::BitStream bitStream;
	bitStream.Write((uint16_t)wPlayerID);
	bitStream.Write((float)damage_amount);
	bitStream.Write((uint32_t)weapon_id);
	bitStream.Write((uint32_t)bodypart);

	int RPC_GiveActorDamage = 177;
	pNetGame->GetRakClient()->RPC(&RPC_GiveActorDamage, &bitStream, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}

/*
void CLocalPlayer::UpdateVoice()
{
	if (!pVoice || !pUI) return;
	VoiceButton* vbutton = pUI->voicebutton();

	switch (m_iVCState)
	{
	case VOICE_CHANNEL_STATE_CLOSED:
		if (vbutton->recording()) {
			// îòïðàâëÿåì çàïðîñ íà îòêðûòèå êàíàëà
			SendVCOpenRequest();
		}
		break;

	case VOICE_CHANNEL_STATE_WAIT_ACCEPT:
		// æäåì îòâåòà áîëüøå 2 ñåêóíä? 
		if (!vbutton->recording() || GetTickCount() - m_dwVCOpenRequestTick > 2000) {
			SendVCClose();
		}
		break;

	case VOICE_CHANNEL_STATE_ACCEPTED:
		if (vbutton->recording()) {
			SendVCData();
		}
		else {
			SendVCClose();
		}
		break;
	}
}
*/

/*
void CLocalPlayer::VoiceChannelAccept()
{
	m_iVCState = VOICE_CHANNEL_STATE_ACCEPTED;
}*/

/*
void CLocalPlayer::VoiceChannelClose()
{
	pUI->voicebutton()->setRecording(false);
	m_iVCState = VOICE_CHANNEL_STATE_CLOSED;
}
*/

/*
void CLocalPlayer::SendVCOpenRequest()
{
	RakNet::BitStream bsData;
	bsData.Write((char)ID_VOICE_CHANNEL_OPEN_REQUEST);
	pNetGame->GetRakClient()->Send(&bsData, HIGH_PRIORITY, RELIABLE_ORDERED, 0);

	m_dwVCOpenRequestTick = GetTickCount();
	m_iVCState = VOICE_CHANNEL_STATE_WAIT_ACCEPT;
}*/

/*
void CLocalPlayer::SendVCData()
{
	unsigned char voiceData[MAX_VOICE_PACKET_SIZE];
	int size = pVoice->Frame(voiceData, sizeof(voiceData));
	if (size == -1) return;

	RakNet::BitStream bsData;
	bsData.Write((char)ID_VOICE_DATA);
	bsData.Write(size);
	bsData.Write((char*)voiceData, size);
	pNetGame->GetRakClient()->Send(&bsData, MEDIUM_PRIORITY, UNRELIABLE_SEQUENCED, 0);
}*/

/*
void CLocalPlayer::SendVCClose()
{
	RakNet::BitStream bsData;
	bsData.Write((char)ID_VOICE_CHANNEL_CLOSE);
	pNetGame->GetRakClient()->Send(&bsData, HIGH_PRIORITY, RELIABLE_ORDERED, 0);

	VoiceChannelClose();
}
*/

uint32_t CLocalPlayer::GetCurrentAnimationIndexFlag()
{
	uint32_t dwAnim = 0;

	float fBlendData = 4.0f;

	int iAnimIdx = m_pPlayerPed->GetCurrentAnimationIndex();

	uint32_t hardcodedBlend = 0b00000100;	// 4
	hardcodedBlend <<= 16;

	uint32_t hardcodedFlags = 0;

	if (iAnimIdx)
	{
		hardcodedFlags = 0b00010001;
	}
	else
	{
		hardcodedFlags = 0b10000000;
		iAnimIdx = 1189;
	}

	hardcodedFlags <<= 24;

	uint16_t usAnimidx = (uint16_t)iAnimIdx;

	dwAnim = (uint32_t)usAnimidx;
	dwAnim |= hardcodedBlend;
	dwAnim |= hardcodedFlags;

	return dwAnim;
}

void CLocalPlayer::SendBulletSyncData(PLAYERID byteHitID, uint8_t byteHitType, CVector vecHitPos)
{
    if (!m_pPlayerPed) return;
    switch (byteHitType)
    {
        case BULLET_HIT_TYPE_NONE:
            break;
        case BULLET_HIT_TYPE_PLAYER:
            if (!pNetGame->GetPlayerPool()->GetSlotState((PLAYERID)byteHitID)) return;
            break;

    }
	uint8_t byteCurrWeapon = m_pPlayerPed->GetCurrentWeapon(), byteShotWeapon;
    //uint8_t byteCurrWeapon = m_pPlayerPed->GetCurrentWeapon(), byteShotWeapon;

    RwMatrix matPlayer;
    BULLET_SYNC blSync;

    matPlayer = m_pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();

    blSync.hitId = byteHitID;
    blSync.hitType = byteHitType;

    if (byteHitType == BULLET_HIT_TYPE_PLAYER)
    {
        float fDistance = pNetGame->GetPlayerPool()->GetAt((PLAYERID)byteHitID)->GetPlayerPed()->m_pPed->GetDistanceFromLocalPlayerPed();
        if (byteCurrWeapon != 0 && fDistance < 1.0f)
            byteShotWeapon = 0;
        else
            byteShotWeapon = byteCurrWeapon;
    }
    else
    {
        byteShotWeapon = m_pPlayerPed->GetCurrentWeapon();
    }
    blSync.weapId = byteShotWeapon;

    blSync.hitPos[0] = vecHitPos.x;
    blSync.hitPos[1] = vecHitPos.y;
    blSync.hitPos[2] = vecHitPos.z;

    blSync.offsets[0] = 0.0f;
    blSync.offsets[1] = 0.0f;
    blSync.offsets[2] = 0.0f;

	Log("SendBulletSync: %d, %d, %d, %f, %f, %f, %f, %f, %f", blSync.hitId, blSync.hitType, blSync.weapId,
		 blSync.hitPos[0], blSync.hitPos[1], blSync.hitPos[2], blSync.offsets[0], blSync.offsets[1], blSync.offsets[2]);

    RakNet::BitStream bsBulletSync;
    bsBulletSync.Write((uint8_t)ID_BULLET_SYNC);
    bsBulletSync.Write((const char*)& blSync, sizeof(BULLET_SYNC));
    pNetGame->GetRakClient()->Send(&bsBulletSync, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 0);
}

int CLocalPlayer::GetOptimumUnoccupiedSendRate()
{
	if(!m_pPlayerPed) return 1000;

	if(m_pPlayerPed->GetGtaVehicle()) // ramming an unoccupied vehicle
		return GetOptimumInCarSendRate();
	else return GetOptimumOnFootSendRate(); // pushing an unoccupied vehicle
}

bool CLocalPlayer::ProcessUnoccupiedSync(VEHICLEID vehicleId, CVehicle *pVehicle)
{
	if((GetTickCount() - m_dwLastSendTick) > (unsigned int)GetOptimumUnoccupiedSendRate())
	//if(vehicleId <= 2000 && pVehicle)
	{
		CPlayerPool *pPlayerPool = pNetGame->GetPlayerPool();
		CVehiclePool *pVehiclePool = pNetGame->GetVehiclePool();
		if(!pPlayerPool || !pVehiclePool) return false;

        CVehicleGTA *pVehicleType = pVehicle->m_pVehicle;
		if(pVehicleType && m_pPlayerPed && !pVehicle->IsATrainPart() &&
		   !pVehicle->IsATrailer() && !pVehicle->GetTractor())
		{
			CPedGTA *pDriver = pVehicleType->pDriver;
			if(pDriver && pDriver->IsInVehicle() ||
			   pVehicle->m_pVehicle->GetDistanceFromLocalPlayerPed() > 90.0f /*||
			   pVehicle->m_pVehicle->IsStationary()*/)
			{
				return false;
			}

			float fDistance = 0.0f, fSmallest = 1000000.0f;
			PLAYERID iClosestPlayerId = 0;

			for(int i = 0; i < 7; i++)
			{
				CPedGTA *pPassenger = pVehicleType->m_apPassengers[i];
				if(pPassenger && pPassenger->m_nPedType == (ePedType)0)
				{
					if(pPassenger == m_pPlayerPed->m_pPed) goto sync;
					return false;
				}
			}

			for(PLAYERID i = 0; i < MAX_PLAYERS; i++)
			{
				CPlayerPed* pPlayerPed;

				if(i == pPlayerPool->GetLocalPlayerID())
					pPlayerPed = m_pPlayerPed;
				else
				{
					CRemotePlayer* pTmpPlayer = pPlayerPool->GetAt(i);
					if(pTmpPlayer) pPlayerPed = pTmpPlayer->GetPlayerPed();
				}

				if(pVehicle && pPlayerPed && pPlayerPed->m_pPed->IsAdded())
				{
					fDistance = pPlayerPed->GetDistanceFromVehicle(pVehicle);
					if(i)
					{
						if(fDistance < fSmallest)
						{
							fSmallest = fDistance;
							iClosestPlayerId = i;
						}
					}
					else fSmallest = fDistance;
				}
			}

			if(iClosestPlayerId == pPlayerPool->GetLocalPlayerID() && fSmallest <= 90.0f)
			{
				sync:
				SendUnoccupiedData(vehicleId, pVehicle);
                m_dwLastSendTick = GetTickCount();
				return true;
			}
		}
	}

	return false;
}

void CompressNormalVector(CVector *vecOut, CVector vecIn)
{
	vecOut->x = (short)(vecIn.x * 10000.0);
	vecOut->y = (short)(vecIn.y * 10000.0);
	vecOut->z = (short)(vecIn.z * 10000.0);
}

void CLocalPlayer::SendUnoccupiedData(VEHICLEID vehicleId, CVehicle *pVehicle)
{
	RakNet::BitStream bsUnoccupiedSync;
	CVector vecMoveSpeed, vecTurnSpeed;
	RwMatrix matVehicle;
	UNOCCUPIED_SYNC_DATA unSync;

    matVehicle = pVehicle->m_pVehicle->GetMatrix().ToRwMatrix();

	CompressNormalVector(&unSync.vecRoll, matVehicle.right);
	CompressNormalVector(&unSync.vecDirection, matVehicle.up);

    unSync.vehicleId = vehicleId;

	unSync.byteSeatId = m_pPlayerPed->GetVehicleSeatID();

    unSync.vecMoveSpeed = pVehicle->m_pVehicle->GetMoveSpeed();
    unSync.vecTurnSpeed = pVehicle->m_pVehicle->GetTurnSpeed();

	unSync.vecPos.x = matVehicle.pos.x;
	unSync.vecPos.y = matVehicle.pos.y;
	unSync.vecPos.z = matVehicle.pos.z;

	unSync.fCarHealth = pVehicle->GetHealth();

	if(IsNeedSyncDataSend(&m_UnoccupiedData, &unSync, sizeof(UNOCCUPIED_SYNC_DATA)))
	{
		bsUnoccupiedSync.Write((uint8_t)ID_UNOCCUPIED_SYNC);
		bsUnoccupiedSync.Write((char*)&unSync, sizeof(UNOCCUPIED_SYNC_DATA));
		pNetGame->GetRakClient()->Send(&bsUnoccupiedSync, HIGH_PRIORITY, UNRELIABLE_SEQUENCED, 0);

		memcpy(&m_UnoccupiedData, &unSync, sizeof(UNOCCUPIED_SYNC_DATA));
	}
}

void CLocalPlayer::ProcessDriveByExitHead()
{
    CPlayerPed* pPed = m_pPlayerPed;
    if(!pPed) return;

    // ئەگەر پلەیر سەرنشینە و لە سەیارەیە
    if(pPed->IsInVehicle() && pPed->IsAPassenger())
    {
        // ئەگەر چەکەی هەیە
        uint8_t wep = pPed->GetCurrentWeapon();
        if(wep == WEAPON_UNARMED) return;

        // Drive-by mode چالاک بکە
        ScriptCommand(&set_driveby_mode, pPed->m_dwGTAId, 1); // چالاککردنی aim mode
        ScriptCommand(&set_ped_driveby_anim, pPed->m_dwGTAId, wep); // animation drive-by بەپێی چەکە

        // کەمێ سەری دەر بکاتە دەرەوە
        CVector pos = pPed->m_pPed->GetPosition();
        pos.z += 0.1f; // کەمێ سەری دەربهێنێ
        pPed->m_pPed->SetPosn(pos.x, pos.y, pos.z);

        // flag aim دانێ بۆ تەقەکردن
        g_bPendingExitShoot = true;
    }
    else
    {
        // ئەگەر دەرچووە → Drive-by mode داڕشتنەوە
        ScriptCommand(&set_driveby_mode, pPed->m_dwGTAId, 0);
        g_bPendingExitShoot = false;
    }
}


void CLocalPlayer::MaybeSendExitVehicle() {
    static bool oldExitVehicleState = false;
    bool exitVehicleState = m_pPlayerPed->m_pPed->IsExitingVehicle();

    if(exitVehicleState && !oldExitVehicleState) {
        auto vehicleId = pNetGame->GetVehiclePool()->FindIDFromGtaPtr(m_pPlayerPed->m_pPed->pVehicle);

        if(vehicleId != INVALID_VEHICLE_ID) {
            RakNet::BitStream bsSend;

            bsSend.Write(vehicleId);
            pNetGame->GetRakClient()->RPC(&RPC_ExitVehicle, &bsSend, HIGH_PRIORITY, RELIABLE_SEQUENCED, 0, false, UNASSIGNED_NETWORK_ID, NULL);
        }

    }
    oldExitVehicleState = exitVehicleState;
}

void CLocalPlayer::MaybeSendEnterVehicle() {
    static bool oldEnterVehicleState = false;

    CTaskComplexEnterCarAsDriver* task
            = static_cast<CTaskComplexEnterCarAsDriver*>(m_pPlayerPed->m_pPed->GetTaskManager().CTaskManager::FindActiveTaskByType(TASK_COMPLEX_ENTER_CAR_AS_DRIVER));

    bool enterVehicleState = task != nullptr;

    if(enterVehicleState && !oldEnterVehicleState) {
        auto vehicleId = pNetGame->GetVehiclePool()->FindIDFromGtaPtr(task->GetTarget());

        if(vehicleId != INVALID_VEHICLE_ID)
            SendEnterVehicleNotification(vehicleId, false);
    }
    oldEnterVehicleState = enterVehicleState;
}