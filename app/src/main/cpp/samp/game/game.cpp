#include "../main.h"
#include "game.h"
#include "../vendor/armhook/patch.h"
#include "Streaming.h"
#include "MemoryMgr.h"
#include "CFileMgr.h"
#include "game/Textures/TextureDatabaseRuntime.h"
#include "Scene.h"
#include "TxdStore.h"
#include "VisibilityPlugins.h"
#include "net/netgame.h"
#include "CrossHair.h"
#include "Pickups.h"
#include "game/Models/ModelInfo.h"
#include "game/Collision/Collision.h"
#include "World.h"

void ApplySAMPPatchesInGame();
void InitScripting();

bool bUsedPlayerSlots[PLAYER_PED_SLOTS];

uint16_t *szGameTextMessage;

bool CGame::bIsGameExiting = false;

// Отслеживает, удалён ли нативный чекпоинт (0x04C4) при выключении SetPlayerCheckpoint
static bool bNativeCheckpointDeleted = true;

inline int FindFirstFreePlayerPedSlot()
{
    for (uint8_t x = 2; x < PLAYER_PED_SLOTS; ++x) {
        if (!bUsedPlayerSlots[x]) {
            Log("Found free slot: %d", x);
            return x;
        }
    }
    Log("No free slot found!");
    // Return -1 or an appropriate error code if no free slot is found
    return -1;
}

CGame::CGame()
{
	m_pGamePlayer = nullptr;
	m_bCheckpointsEnabled = false;
	m_bRaceCheckpointsEnabled = false;
	m_dwRaceCheckpointHandle = 0;
	m_dwCheckpointHandle = 0;
	m_dwCheckpointMarker = 0;
	m_dwRaceCheckpointMarker = 0;
	// Собственное смещение модели цилиндра: низ модели не совпадает с точкой A.
	// Подобрано игроком на живой игре 14.09.2026 (команда /cpz, шаг 0.2):
	// при -0.4 низ цилиндра лёг на асфальт. Значение общее для /cp и для
	// маркеров иконок (/gps) — геометрия у них одна.
	m_fCylinderZOffset = -0.4f;

	m_bClockEnabled = false;
	m_bInputEnable = true;

    m_sound.bMissionAudioLoaded = false;
    m_sound.bDisableInteriorAmbient = false;

	memset(bUsedPlayerSlots, 0, sizeof(bUsedPlayerSlots));
	memset(m_bPreloadedVehicleModels, 0, sizeof(m_bPreloadedVehicleModels));
}

CGame::~CGame()
{

}

void ApplyGlobalPatches();
void InstallHooks();
void CGame::StartGame()
{
	Log("Starting game..");

	// OnNewGameCheck
    //(( void (*)())(g_libGTASA + (VER_x32 ? 0x002A7270 + 1 : 0x365EA0)))();

	//*(int*)(g_libGTASA + 0xA987C8) = 8;
	//*(char*)(g_libGTASA + 0x96B514) = 0;
	//*(short*)(g_libGTASA + 0x6E00C0) = 0;
	//*(int*)(g_libGTASA + 0x6E0098) = 0;
	//*(char*)(g_libGTASA + 0x6E00D9) = 0;

    InstallHooks();
    ApplyGlobalPatches();

	GameAimSyncInit();
	InitScripting();
}

void InstallSAMPHooks();
void InstallWidgetHooks();

void CGame::Initialize()
{
	Log("CGame initializing..");

    ApplySAMPPatchesInGame();
	GameResetRadarColors();

    szGameTextMessage = new uint16_t[1076];
}
// 0.3.7
void CGame::SetMaxStats()
{
    CHook::CallFunction<void>("_ZN6CCheat18VehicleSkillsCheatEv");
    CHook::CallFunction<void>("_ZN6CCheat17WeaponSkillsCheatEv");

    // CStats::SetStatValue nop
    CHook::RET("_ZN6CStats12SetStatValueEtf");
}
// 0.3.7
void CGame::ToggleThePassingOfTime(bool bOnOff)
{
	/*if (bOnOff)
	{
		CHook::WriteMemory(g_libGTASA + 0x3E33C8, (uintptr_t)"\xD0\xB5", 2);
		this->m_bClockEnabled = true;
	}
	else
	{
		CHook::RET(g_libGTASA + 0x3E33C8);
		this->m_bClockEnabled = false;
	}*/
}
// 0.3.7
void CGame::EnableClock(bool bEnable)
{
	/*char byteClockData[] = { '%', '0', '2', 'd', ':', '%', '0', '2', 'd', 0 };
	CHook::UnFuck(g_libGTASA + 0x2BD618);

	if (bEnable)
	{
		ToggleThePassingOfTime(true);
		memcpy((void*)(g_libGTASA + 0x2BD618), byteClockData, 10);
	}
	else
	{
		ToggleThePassingOfTime(false);
		memset((void*)(g_libGTASA + 0x2BD618), 0, 10);
	}*/
}
// 0.3.7
void CGame::EnableZoneNames(bool bEnable)
{
	ScriptCommand(&enable_zone_names, bEnable);
}
// 0.3.7
void CGame::SetWorldTime(int iHour, int iMinute)
{
    *(uint8_t*)(g_libGTASA + 0x9F9A3B) = (uint8_t)iMinute;
    *(uint8_t*)(g_libGTASA + 0x9F9A3A) = (uint8_t)iHour;
    ScriptCommand(&set_current_time, iHour, iMinute);
}
// 0.3.7
void CGame::GetWorldTime(int *iHour, int *iMinute)
{
	*iMinute = *(uint8_t*)(g_libGTASA + 0x9F9A3B);
	*iHour = *(uint8_t*)(g_libGTASA + 0x9F9A3A);
}
// 0.3.7
void CGame::PreloadObjectsAnims()
{
	// keep the throwable weapon models loaded
	if(!IsModelLoaded(WEAPON_MODEL_TEARGAS)) RequestModel(WEAPON_MODEL_TEARGAS);
	if(!IsModelLoaded(WEAPON_MODEL_GRENADE)) RequestModel(WEAPON_MODEL_GRENADE);
	if(!IsModelLoaded(WEAPON_MODEL_MOLOTOV)) RequestModel(WEAPON_MODEL_MOLOTOV);

	// special action object
	if(!IsModelLoaded(331)) RequestModel(331);
	if(!IsModelLoaded(OBJECT_PARACHUTE)) RequestModel(OBJECT_PARACHUTE);
	if(!IsModelLoaded(OBJECT_CJ_CIGGY)) RequestModel(OBJECT_CJ_CIGGY);
	if(!IsModelLoaded(OBJECT_DYN_BEER_1)) RequestModel(OBJECT_DYN_BEER_1);
	if(!IsModelLoaded(OBJECT_CJ_BEER_B_2)) RequestModel(OBJECT_CJ_BEER_B_2);
	if(!IsModelLoaded(OBJECT_CJ_PINT_GLASS)) RequestModel(OBJECT_CJ_PINT_GLASS);
	if(!IsModelLoaded(18631)) RequestModel(18631);

	// special action anim
	if(IsAnimationLoaded("PARACHUTE") == 0) RequestAnimation("PARACHUTE");
	if(IsAnimationLoaded("PAULNMAC") == 0) RequestAnimation("PAULNMAC");
	if(IsAnimationLoaded("BAR") == 0) RequestAnimation("BAR");
	if(IsAnimationLoaded("SMOKING") == 0) RequestAnimation("SMOKING");
	if(IsAnimationLoaded("DANCING") == 0) RequestAnimation("DANCING");
	if(IsAnimationLoaded("GFUNK") == 0) RequestAnimation("GFUNK");
	if(IsAnimationLoaded("RUNNINGMAN") == 0) RequestAnimation("RUNNINGMAN");
	if(IsAnimationLoaded("STRIP") == 0) RequestAnimation("STRIP");
	if(IsAnimationLoaded("WOP") == 0) RequestAnimation("WOP");
}
// 0.3.7
void CGame::SetWorldWeather(int byteWeatherID)
{
    CHook::CallFunction<void>(g_libGTASA + 0x5FC4F8, byteWeatherID);

    if(!m_bClockEnabled)
    {
        *(uint16_t*)(g_libGTASA + 0xCC7452) = byteWeatherID;
        *(uint16_t*)(g_libGTASA + 0xCC7450) = byteWeatherID;
    }
}
// 0.3.7
void CGame::DisplayHUD(bool bDisp)
{
	if (bDisp)
	{
		*(uint8_t*)(g_libGTASA + 0x9F13E8) = 1;
		*(uint8_t*)(g_libGTASA + 0xA65E5C) = 0;
	}
	else
	{
		*(uint8_t*)(g_libGTASA +  0x9F13E8) = 0;
		*(uint8_t*)(g_libGTASA + 0xA65E5C) = 1;
	}
}
// 0.3.7
uint8_t CGame::GetActiveInterior()
{
	return CGame::currArea;
}

const char* CGame::GetDataDirectory()
{
	return ""; // StorageRootBuffer
}
// 0.3.7
void CGame::UpdateCheckpoints()
{
	if (m_bCheckpointsEnabled)
	{
		CPlayerPed* pPlayerPed = this->FindPlayerPed();
		if (pPlayerPed) 
		{
			ScriptCommand(&is_actor_near_point_3d, pPlayerPed->m_dwGTAId,
				m_vecCheckpointPos.x, m_vecCheckpointPos.y, m_vecCheckpointPos.z,
				m_vecCheckpointExtent.x, m_vecCheckpointExtent.y, m_vecCheckpointExtent.z, 1);

			if (!m_dwCheckpointMarker)
			{
				m_dwCheckpointMarker = CreateCheckpointMapBlip(m_vecCheckpointPos.x,
					m_vecCheckpointPos.y, m_vecCheckpointPos.z);
			}
		}
	}
	else
	{
		if (m_dwCheckpointMarker)
		{
			DisableMarker(m_dwCheckpointMarker);
			m_dwCheckpointMarker = 0;
		}
		if (!bNativeCheckpointDeleted)
		{
			// 0x04C5 (delete_checkpoint из базы) — как и 0x04C4, не про чекпоинты.
			// Чекпоинт, созданный 0x06D5, снимается опкодом 0x06D6 по его хэндлу.
			if (m_dwCheckpointHandle)
			{
				ScriptCommand(&destroy_racing_checkpoint, m_dwCheckpointHandle);
				m_dwCheckpointHandle = 0;
			}
			bNativeCheckpointDeleted = true;
		}
	}

	if (m_bRaceCheckpointsEnabled)
	{
		CPlayerPed* pPlayerPed = this->FindPlayerPed();
		if (pPlayerPed)
		{
			if (!m_dwRaceCheckpointMarker)
			{
				m_dwRaceCheckpointMarker = CreateCheckpointMapBlip(m_vecRaceCheckpointPos.x,
					m_vecRaceCheckpointPos.y, m_vecRaceCheckpointPos.z);
			}
		}
	}
	else if (m_dwRaceCheckpointMarker)
	{
		DisableMarker(m_dwRaceCheckpointMarker);
		DisableRaceCheckpoint();
		m_dwRaceCheckpointMarker = 0;
	}
}
// 0.3.7
uint8_t CGame::GetPedSlotsUsed()
{
	uint8_t count = 0;
	for (int i = 2; i < PLAYER_PED_SLOTS; i++)
	{
		if (bUsedPlayerSlots[i])
			count++;
	}

	return count;
}

void CGame::PlayAmbientSound(int iSound)
{
    uintptr_t pMgr = *(uintptr_t*)(g_libGTASA + 0x85AA4C);
    if (pMgr) ((void (*)(uintptr_t, int))(g_libGTASA + 0x377558))(pMgr, iSound);
}

void CGame::StopAmbientSound()
{
    uintptr_t pMgr = *(uintptr_t*)(g_libGTASA + 0x85AA4C);
    if (pMgr) ((void (*)(uintptr_t))(g_libGTASA + 0x377560))(pMgr);
}

void CGame::PlaySound(int iSound, float fX, float fY, float fZ)
{
    if (iSound) {
        if (iSound == 1) {
            m_sound.bDisableInteriorAmbient = true;
        }
        else if (iSound >= 2000) {
            ScriptCommand(&clear_mission_audio, 1);
            ScriptCommand(&load_mission_audio, 1, iSound);
            ScriptCommand(&set_mission_audio_position, 1, fX, fY, fZ);
            ScriptCommand(&play_mission_audio, 1);
            m_sound.bMissionAudioLoaded = true;
        }
        else if (iSound >= 1000) {
            ScriptCommand(&play_sound, fX, fY, fZ, iSound);
        }
        else {
            PlayAmbientSound(iSound);
        }
    }
    else {
        if (m_sound.bMissionAudioLoaded) {
            ScriptCommand(&clear_mission_audio, 1);
            m_sound.bMissionAudioLoaded = false;
        }
        StopAmbientSound();
        m_sound.bDisableInteriorAmbient = false;
    }
}
// 0.3.7
void CGame::RefreshStreamingAt(float x, float y)
{
	ScriptCommand(&refresh_streaming_at, x, y);
}
// 0.3.7
void CGame::DisableTrainTraffic()
{
	ScriptCommand(&enable_train_traffic, 0);
}
// 0.3.7
void CGame::UpdateGlobalTimer(uint32_t dwTimer)
{
	if (!m_bClockEnabled)
	{
		//dangerous 32bit code please convert this later
		//*(uint32_t*)(g_libGTASA + 0x96B4D8) = dwTimer & 0x3FFFFFFF;
	}
}
// 0.3.7
void CGame::SetGravity(float fGravity)
{
#if VER_x32
	//dangerous 32bit code please convert this later
    //CHook::UnFuck(g_libGTASA + (VER_2_1 ? 0x003FE810 : 0x3A0B64));
    //*(float*)(g_libGTASA + (VER_2_1 ? 0x003FE810 : 0x3A0B64)) = fGravity;
#endif
}

bool CGame::IsGamePaused()
{
	return *(uint8_t*)(g_libGTASA + 0xA1A378);
}

bool CGame::IsGameLoaded()
{
	return true;
}

void CGame::DrawGangZone(float fPos[], uint32_t dwColor, uint32_t dwUnk)
{
	// CRadar::DrawAreaOnRadar
    CHook::CallFunction<void>(g_libGTASA + 0x51E49C, fPos, &dwColor, dwUnk);
}
// Пикапы SA-MP рисует моделями из СВОЕГО добавленного диапазона 19000+ — по логу
// 14.09.2026 сервер прислал 19134 («стрелка») и 19523 («оранжевый дом»). В файлах
// GTA этих моделей нет: во всём диапазоне 19000..19999 нет ни одной записи в
// перечислении моделей движка (Enums/eModelID.h), поэтому и
// CModelInfo::ms_modelInfoPtrs[19134] == nullptr. Прежняя подстановка на 18631 не
// спасала: 18631 — тоже модель SA-MP («вопросик»), её в игре тоже нет. Движок
// создаёт пикап БЕЗ объекта: игрок его не видит, но подобрать может (лог PickupNew
// idx=2338 model=19134 + слова игрока «наступил и вызвалась /quest»). Поэтому
// отсутствующие модели подменяем на похожие и СУЩЕСТВУЮЩИЕ в игре иконки.
static int SubstitutePickupModel(int iModel)
{
    if (iModel >= 0 && iModel < CModelInfo::NUM_MODEL_INFOS && CModelInfo::ms_modelInfoPtrs[iModel])
        return iModel;  // модель есть в игре — не трогаем

    int iSubst = 1239;  // MODEL_INFO — значок «i», есть в игре

    switch (iModel)
    {
        case 19134: iSubst = 1318; break;  // SA-MP «стрелка» -> MODEL_ARROW
        case 19523: iSubst = 1272; break;  // SA-MP «дом»     -> MODEL_PROPERTY_LOCKED
    }

    Log("[PICKUP] модели %d в игре нет -> рисуем моделью %d", iModel, iSubst);
    return iSubst;
}

// 0.3.7
uint32_t CGame::CreatePickup(int iModel, int iType, float x, float y, float z, int *pdwIndex)
{
    uintptr hnd;

    iModel = SubstitutePickupModel(iModel);

    // Геометрия модели обязана быть в памяти ДО того, как движок создаст объект пикапа:
    // иначе CObject получается пустым (m_pRwObject == nullptr) — в мире он есть, на него
    // можно наступить, но на экране ничего. Опкод create_pickup модель НЕ запрашивает
    // (проверено по дизасму CPickup::GiveUsAPickUpObject @0x4032ac: там только
    // CObject::Create, ни одного RequestModel). Пикап 19134 у NPC, 14.09.2026.
    if (iModel > 0 && iModel < CModelInfo::NUM_MODEL_INFOS) {
        CBaseModelInfo* pInfo = CModelInfo::ms_modelInfoPtrs[iModel];
        Log("[PICKUP] CreatePickup model=%d type=%d инфо=%d rw=%p ref=%d",
            iModel, iType, pInfo ? 1 : 0, pInfo ? (void*)pInfo->m_pRwObject : nullptr,
            pInfo ? (int)pInfo->m_nRefCount : -1);

        if (!pInfo || !pInfo->m_pRwObject) {
            RequestModel((uint16_t)iModel, 1);
            LoadRequestedModels();

            pInfo = CModelInfo::ms_modelInfoPtrs[iModel];
            Log("[PICKUP] после запроса model=%d rw=%p ref=%d", iModel,
                pInfo ? (void*)pInfo->m_pRwObject : nullptr, pInfo ? (int)pInfo->m_nRefCount : -1);
        }
    }

    // b427: ЗАЩИТА ОТ ПАДЕНИЯ В ДВИЖКОВОЙ КОМАНДЕ ПИКАПА. Если у модели нет
    // коллизионной модели (кастом без SAMPCOL), CPickups::GenerateNewOne →
    // CWorld::Add → CEntity::GetBoundCentre падает (SIGSEGV 0x18). Пикап 19134,
    // 31.10.2026. Такой пикап не создаём — движок всё равно не смог бы его
    // добавить в мир.
    if (iModel > 0 && iModel < CModelInfo::NUM_MODEL_INFOS) {
        CBaseModelInfo* pColInfo = CModelInfo::ms_modelInfoPtrs[iModel];
        if (!pColInfo || !pColInfo->GetColModel()) {
            Log("[PICKUP] model=%d без коллизии — пикап пропущен (движок упал бы)", iModel);
            if (pdwIndex) *pdwIndex = 0xFFFF;
            return 0;
        }
    }

    ScriptCommand(&create_pickup, iModel, iType, x, y, z, &hnd);

    int lol = 32 * (uint16_t)hnd;
    if(lol) lol /= 32;
    if(pdwIndex) *pdwIndex = lol;

    return hnd;
}
// 0.3.7
bool CGame::IsModelLoaded(int iModel)
{
	if (iModel > 20000 || iModel < 0) {
		return true;
	}
	else {
		return ScriptCommand(&is_model_available, iModel);
	}
}
// 0.3.7
void CGame::RequestModel(uint16_t iModelId, uint8_t iLoadingStream) 
{
	// CStreaming::RequestModel
	//(( void (*)(int32_t, int32_t))(g_libGTASA+0x2D292C+1))(iModelId, iLoadingStream);
    //CStreaming::TryLoadModel(iModelId);

    // Модель, которой нет в таблице движка, запрашивать НЕЛЬЗЯ: CStreaming::RequestModel
    // берёт ms_modelInfoPtrs[id] и сразу читает втейбл без проверки на nullptr
    // (дизасм libGame.so 0x3b0f94 ldr x0,[x8,w19,sxtw#3]; 0x3b0f9c ldr x8,[x0]) —
    // отсюда SIGSEGV fault addr 0x0. Так падало 15.09.2026 дважды, сразу после
    // появления в мире: сервер цеплял на чужого игрока объекты 15156 (15:05:56)
    // и 15173 (15:11:57), а в данных клиента их нет.
    if (CModelInfo::IsModelAbsent(iModelId))
    {
        Log("RequestModel %d: модели нет в данных игры, запрос пропущен", (int)iModelId);
        return;
    }

    ScriptCommand(&request_model, iModelId);
}
// 0.3.7
void CGame::LoadRequestedModels()
{
	ScriptCommand(&load_requested_models);
}
// 0.3.7
void CGame::RemoveModel(int iModel, bool bFromStreaming)
{
	if (iModel >= 0 && iModel < 20000)
	{
		if (bFromStreaming)
		{
			if(ScriptCommand(&is_model_available, iModel))
				// CStreaming::RemoveModel x64	0000000000391FF0 x32 002D0128
				((void(*)(int))(g_libGTASA + 0x3AE4EC))(iModel);
		}
		else
		{
			if (ScriptCommand(&is_model_available, iModel))
				ScriptCommand(&release_model, iModel);
		}
	}
}
// 0.3.7 (������������ 2 ��������� ��������� ��������� � 0.3DL)
CObject* CGame::NewObject(int iModel, CVector vecPos, CVector vecRot, float fDrawDistance)
{
	CObject *pObjectNew = new CObject(iModel, vecPos, vecRot, fDrawDistance, 0);
	return pObjectNew;
}
// 0.3.7 (�� ����������� ������ bIsNPC)
CPlayerPed* CGame::NewPlayer(int iSkin, float fX, float fY, float fZ, float fRotation, bool unk, bool bIsNPC)
{
	uint8_t bytePedSlot = FindFirstFreePlayerPedSlot();
	if (!bytePedSlot) return nullptr;
	auto pPed = new CPlayerPed(bytePedSlot, iSkin, fX, fY, fZ, fRotation);
	if (pPed && pPed->m_pPed) {
		bUsedPlayerSlots[bytePedSlot] = true;
	}

    return pPed;
}
// 0.3.7
bool CGame::RemovePlayer(CPlayerPed* pPed)
{
	if (!pPed) return false;

	delete pPed;
	bUsedPlayerSlots[pPed->m_bytePlayerNumber] = false;
	return true;
}

#include "net/textdrawpool.h"

// 0.3.7
void CGame::DisableMarker(uint32_t dwMarker)
{
	ScriptCommand(&disable_marker, dwMarker);
}
// 0.3.7
uint32_t CGame::CreateRadarMarkerIcon(uint8_t byteType, float fPosX, float fPosY, float fPosZ, uint32_t dwColor, uint8_t byteStyle)
{
    uintptr dwMarkerID = 0;

    if(byteStyle == 1)
        ScriptCommand(&create_marker_icon, fPosX, fPosY, fPosZ, byteType, &dwMarkerID);
    else if(byteStyle == 2)
        ScriptCommand(&create_radar_marker_icon, fPosX, fPosY, fPosZ, byteType, &dwMarkerID);
    else if(byteStyle == 3)
        ScriptCommand(&create_icon_marker_sphere, fPosX, fPosY, fPosZ, byteType, &dwMarkerID);
    else
        ScriptCommand(&create_radar_marker_without_sphere, fPosX, fPosY, fPosZ, byteType, &dwMarkerID);

    if(byteType == 0)
    {
        if(dwColor >= 1004)
        {
            ScriptCommand(&set_marker_color, dwMarkerID, dwColor);
            ScriptCommand(&show_on_radar, dwMarkerID, 3);
        }
        else
        {
            ScriptCommand(&set_marker_color, dwMarkerID, dwColor);
            ScriptCommand(&show_on_radar, dwMarkerID, 2);
        }
    }

    return dwMarkerID;
}
// ПРАВКА 14.09.2026 (b194): маркер задания ВИДЕН в мире (цилиндр 0x06D5), но НЕ
// отображался на глобальной карте (меню паузы).
//
// ДИЗАСМ, не догадка. Блип маркера создавался стилем 0 -> опкод 0x04CE
// (create_radar_marker_without_sphere, обработчик @0x426fa0) -> CRadar::SetShortRangeCoordBlip
// (@0x51d028), а он ставит блипу бит 2 слова флагов (trace+41): orr w9,w10,#0x7
// против orr w10,w10,#0x3 у обычного CRadar::SetCoordBlip (@0x51cf88).
// В CRadar::DrawCoordBlip (@0x51a3a8) этот бит — фильтр отрисовки:
//     tbz w9,#2 -> рисовать сразу (обычный блип)
//     иначе: уровень > 79 ? рисовать : CTheZones::GetCurrentZoneLockedOrUnlocked(x,y),
//     и если зона не «открыта» — выход БЕЗ рисования.
// Иконки сервера (/gps, MAPICON_GLOBAL, стиль 1) идут другим опкодом — 0x02A8
// (create_marker_icon, обработчик @0x419938) -> CRadar::SetCoordBlip(type=4, colour=5,
// display=3), бита 2 нет — поэтому их видно и на радаре, и на карте паузы.
// Обе картинки рисует один и тот же CRadar::DrawBlips: радар — вызов из 0x511b9c,
// меню паузы — из 0x71d3a0, а DrawCoordBlip вызывается только оттуда (@0x5191e0/0x519230).
// Значит дело ровно в бите 2, а не в координатах и не в Z.
//
// Поэтому маркер создаём тем же путём, что и видимые иконки, а спрайт даём 41 =
// radar_waypoint (таблица RadarBlipSpriteFilenames @g_libGTASA+0x87DB98, элемент 41) —
// ровно тот красный квадрат, который движок сам ставит тапом по карте:
// CMenuManager::PlaceRedMarker @0x71bbac зовёт SetCoordBlip(..., "CODEWAY") и затем
// SetBlipSprite(blip, 41).
uint32_t CGame::CreateCheckpointMapBlip(float fPosX, float fPosY, float fPosZ)
{
    // byteStyle 1 -> create_marker_icon (0x02A8). У этого опкода 4-й параметр (byteType)
    // обработчик кладёт прямо в CRadar::SetBlipSprite, то есть это НОМЕР СПРАЙТА, а не
    // тип маркера: 41 = radar_waypoint. Цвет (dwColor) обработчик игнорирует — он
    // жёстко ставит colour=5 и display=3.
    uint32_t dwBlip = CreateRadarMarkerIcon(41, fPosX, fPosY, fPosZ, 1005, 1);

    // Однократный лог при создании (не в пути отрисовки): хэндл + слово флагов и спрайт
    // из записи блипа. Формат хэндла снят с CRadar::GetActualBlipArrayIndex (@0x518468):
    // индекс = младшие 16 бит, запись = CRadar::ms_RadarTrace + idx*0x30 (@+0xA66740),
    // флаги — полуслово на +41, спрайт — байт на +40. Бит 2 в флагах = SHORT RANGE.
    if (dwBlip != 0 && dwBlip != 0xFFFFFFFF)
    {
        uintptr_t pTrace = g_libGTASA + 0xA66740 + (dwBlip & 0xFFFF) * 0x30;
        Log("[CP] блип карты: handle=%u флаги=0x%04x спрайт=%d %s",
            dwBlip, *(uint16_t*)(pTrace + 41), (int)*(int8_t*)(pTrace + 40),
            (*(uint16_t*)(pTrace + 41) & 0x4) ? "SHORT RANGE (на карте не виден)" : "обычный");
    }
    else
    {
        Log("[CP] блип карты НЕ СОЗДАН (handle=%u) — массив блипов полон?", dwBlip);
    }

    return dwBlip;
}
// 0.3.7
bool CGame::IsAnimationLoaded(const char* szAnimLib)
{
	return ScriptCommand(&is_animation_loaded, szAnimLib);
}
// 0.3.7
void CGame::RequestAnimation(const char* szAnimLib)
{
	ScriptCommand(&request_animation, szAnimLib);
}
// 0.3.7
float CGame::FindGroundZForCoord(float fX, float fY, float fZ)
{
    // ПРАВКА 14.09.2026: инициализируем результатом на входе. Если движок по каким-то
    // причинам не выполнит 0x02CE (нет коллизии в точке, опкод не реализован), раньше
    // наружу уходил мусор из стека — теперь вернётся исходная Z.
    float fGroundZ = fZ;
    ScriptCommand(&get_ground_z, fX, fY, fZ, &fGroundZ);
    return fGroundZ;
}
// 0.3.7
void CGame::DisableAutoAim()
{
	//dangerous 32bit code
	//CHook::RET(g_libGTASA + 0x4C6CF4); // CPlayerPed::FindWeaponLockOnTarget
	//CHook::RET(g_libGTASA + 0x4C7CDC); // CPlayerPed::FindNextWeaponLockOnTarget


	//CHook::RET(g_libGTASA + 0x4A82D4/*0x438DB4*/);
}

// 0.3.7
void CGame::EnabledAutoAim()
{
	//dangerous 32bit code
	//CHook::RET(g_libGTASA + 0x4C6CF4); // CPlayerPed::FindWeaponLockOnTarget
	//CHook::RET(g_libGTASA + 0x4C7CDC); // CPlayerPed::FindNextWeaponLockOnTarget
}
// 0.3.7
CVehicle* CGame::NewVehicle(int iVehicleType, float fX, float fY, float fZ, float fRotation, bool bAddSiren)
{
	bool bPreloaded = false;
	if (m_bPreloadedVehicleModels[iVehicleType - 400] == true) {
		bPreloaded = true;
	}

	CVehicle* pNewVehicle = new CVehicle(iVehicleType, fX, fY, fZ, fRotation, bPreloaded, bAddSiren);

	return pNewVehicle;
}
// ГЛАВНАЯ ПРИЧИНА, ПО КОТОРОЙ ЧЕКПОИНТА НЕ ВИДНО (дизасм 14.09.2026):
// массив CCheckpoints::m_aCheckPtArray (0xca2fe0, 32 записи по 0x38) в этом
// движке НИКТО не инициализирует. CCheckpoints::Init @0x5ee18c — та самая
// функция, что заполняет все записи type=0x101, RGBA=0xFFFFFFFF и обнуляет
// NumActiveCPts, — не имеет ни одного вызова (проверено сплошным поиском BL по
// .text). В .bss массив нулевой, а PlaceMarker @0x5f2e7c свободный слот ищет
// именно по type == 0x101 (0x5f2fcc..0x5f2fe0); второй цикл-фолбэк отбирает
// запись по расстоянию в +0x30 (в нулевом массиве там 0.0, и он не
// срабатывает), после чего PlaceMarker возвращает NULL (0x5f30b4).
// AddScriptCheckpoint @0x4312d8 этот NULL исправно кладёт в ScriptCheckpointArray
// и всё равно увеличивает NumberOfScriptCheckpoints — то есть чекпоинт «создан»,
// но нарисовать нечего, каким бы опкодом его ни создавали. Поэтому зовём Init
// сами, один раз за процесс.
// Альфа, с которой чекпоинт должен рождаться. Подобрана на телефоне 14.09.2026
// командой /cpcol: при 200 цилиндр плотный и красный, но дом за ним просвечивает
// (классический вид SA-MP). 255 — «стена», 100 — «призрак».
static const uint8_t kCheckpointAlpha = 200;

static void EnsureCheckpointsInited()
{
	static bool bInited = false;
	if (bInited) return;

	uint8_t* pArr = (uint8_t*)(g_libGTASA + 0xCA2FE0);
	Log("[CP] до Init: type[0]=%04X rgba[0]=%02X%02X%02X%02X",
		(int)*(uint16_t*)pArr, pArr[8], pArr[9], pArr[10], pArr[11]);

	((void(*)())(g_libGTASA + 0x5EE18C))();	// CCheckpoints::Init

	Log("[CP] после Init: type[0]=%04X rgba[0]=%02X%02X%02X%02X",
		(int)*(uint16_t*)pArr, pArr[8], pArr[9], pArr[10], pArr[11]);

	// Таблица цветов чекпоинтов (0x9f2878) — две CRGBA: для типов <=2 и >2.
	// Статический инициализатор движка (0x4371b0) ставит там альфу 0x64 = 100/255
	// (39 %), а для типов >2 AddScriptCheckpoint вообще жёстко пишет 0x60. Именно
	// из-за этого чекпоинт выглядел «бесцветным призраком»: ночью красный с 39 %
	// альфы читается как тёмно-бордовый (замер 14.09.2026: средний цвет ядра
	// 122,14,13 при альфе 100 против 196,3,4 при 200). Поднимаем альфу в таблице,
	// чтобы чекпоинт рождался видимым даже без правки записи ниже.
	uint8_t* pCol = (uint8_t*)(g_libGTASA + 0x9F2878);
	pCol[3] = kCheckpointAlpha;	// CRGBA #1 — типы <= 2
	pCol[7] = kCheckpointAlpha;	// CRGBA #2 — типы > 2

	bInited = true;
}

// Движок создаёт запись в CCheckpoints::m_aCheckPtArray с альфой из таблицы
// (см. EnsureCheckpointsInited). Здесь доводим альфу до рабочей уже у конкретной
// записи по её id — тому самому, что вернул опкод 0x06D5 ('v'-параметр).
// Так правка работает и для гоночных чекпоинтов, которым AddScriptCheckpoint
// ставит альфу 0x60 жёстко, минуя таблицу.
static void ApplyCheckpointAlpha(uint32_t dwId, uint8_t byteAlpha)
{
	uint8_t* pArr = (uint8_t*)(g_libGTASA + 0xCA2FE0);
	for (int i = 0; i < 32; i++)
	{
		uint8_t* pE = pArr + i * 0x38;
		if (pE[0x2] != 1) continue;					// запись активна
		if (*(uint32_t*)(pE + 0x4) != dwId) continue;	// тот самый чекпоинт

		Log("[CP] альфа записи[%d] (id=%u): %02X -> %02X", i, dwId, pE[0xB], byteAlpha);
		pE[0xB] = byteAlpha;
		return;
	}

	Log("[CP] ApplyCheckpointAlpha: записи с id=%u не нашлось", dwId);
}

// 0.3.7
void CGame::SetCheckpointInformation(CVector* vecPos, CVector* vecSize)
{
	m_vecCheckpointPos.x = vecPos->x;
	m_vecCheckpointPos.y = vecPos->y;
	m_vecCheckpointPos.z = vecPos->z;

	m_vecCheckpointExtent.x = vecSize->x;
	m_vecCheckpointExtent.y = vecSize->y;
	m_vecCheckpointExtent.z = vecSize->z;
	
	if (m_dwCheckpointMarker)
	{
		DisableMarker(m_dwCheckpointMarker);
		m_dwCheckpointMarker = 0;

		m_dwCheckpointMarker = CreateCheckpointMapBlip(m_vecCheckpointPos.x,
			m_vecCheckpointPos.y,
			m_vecCheckpointPos.z);
	}

	// Нативный чекпоинт движка (красный цилиндр + стрелка-корона над ним).
	// Точка A — ОСНОВАНИЕ цилиндра, её и ставим на землю; точка B в теле цилиндра
	// не участвует (см. правку ниже).
	//
	// ДИЗАСМ 14.09.2026 (ИСПРАВЛЕНИЕ): опкод 0x04C4, который база звала
	// create_checkpoint, в НАШЕМ движке чекпоинт НЕ создаёт — его обработчик в
	// ProcessCommands1200To1299 (@0x4274ac) собирает 4 параметра и достаёт педа
	// из пула (шаг 0x9c8). Единственный опкод, который реально кладёт запись в
	// CCheckpoints::m_aCheckPtArray, — 0x06D5: обработчик @0x435188 зовёт
	// CTheScripts::AddScriptCheckpoint @0x4312d8, а та — CCheckpoints::PlaceMarker
	// @0x5f2e7c; это ЕДИНСТВЕННЫЙ вызывающий PlaceMarker во всём .text (проверено
	// сплошным поиском BL по .text). Порядок параметров 0x06D5 снят с обработчика:
	// int type, x1,y1,z1, x2,y2,z2, float radius, выходная переменная ('v').
	// Тип 0 — обычный чекпоинт (красный цилиндр), 1..8 — гоночные.
	if (m_dwCheckpointHandle)
	{
		ScriptCommand(&destroy_racing_checkpoint, m_dwCheckpointHandle);
		m_dwCheckpointHandle = 0;
	}

	// Массив чекпоинтов движка приводим в рабочее состояние (см. EnsureCheckpointsInited).
	EnsureCheckpointsInited();

	// ВРЕМЕННАЯ ДИАГНОСТИКА: состояние движка ДО создания. Таблица цветов
	// (0x9f2878, её читает AddScriptCheckpoint) в .bss — если она нулевая,
	// чекпоинт создастся прозрачным, и это и есть «его почти не видно».
	uint8_t* pCpColors = (uint8_t*)(g_libGTASA + 0x9F2878);
	Log("[CP] до: scriptCPts=%d activeCPts=%d colors=%02X%02X%02X%02X %02X%02X%02X%02X",
		(int)*(uint16_t*)(g_libGTASA + 0x9F1E80), (int)*(uint32_t*)(g_libGTASA + 0xCA36E0),
		pCpColors[0], pCpColors[1], pCpColors[2], pCpColors[3],
		pCpColors[4], pCpColors[5], pCpColors[6], pCpColors[7]);

	// ПРАВКА 14.09.2026 (игрок: «единственный баг — он не достаёт до земли»).
	// Раньше здесь точка A поднималась на +1.9 («A — верх, корона» из первого
	// разбора), и цилиндр висел в воздухе ровно на эту величину.
	// ДИЗАСМ CCheckpoint::Render @0x5f2854, ветка типа 0 (0x5f2c44): в
	// C3dMarkers::PlaceMarker уходит ТОЛЬКО точка A ([x19+0x10], регистр x20) и
	// размер radius*1.5 ([x19+0x2c]); точка B ([x19+0x1c]) в теле цилиндра не
	// читается вообще — она нужна только стрелке ms_directionArrows (0x5f2ca4
	// читает A.z и кладёт стрелку на A.z + 3.0). Значит высоту цилиндра задаёт
	// модель, а не вторая точка: опустив A, опускаем цилиндр целиком.
	// m_fCylinderZOffset — ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): живой подбор
	// (команда /cpz). Игрок: «он ниже, но до земли не достаёт» — значит низ
	// цилиндра не совпадает с точкой A, а выше неё на величину модели маркера.
	// Как только значение подберём — вписать его константой и убрать /cpz.
	ScriptCommand(&create_racing_checkpoint, 0,
		m_vecCheckpointPos.x, m_vecCheckpointPos.y, m_vecCheckpointPos.z + m_fCylinderZOffset,
		m_vecCheckpointPos.x, m_vecCheckpointPos.y, m_vecCheckpointPos.z + 2.0f,
		m_vecCheckpointExtent.x, &m_dwCheckpointHandle);

	Log("[CP] после: scriptCPts=%d activeCPts=%d handle=%u",
		(int)*(uint16_t*)(g_libGTASA + 0x9F1E80), (int)*(uint32_t*)(g_libGTASA + 0xCA36E0),
		(unsigned int)m_dwCheckpointHandle);

	// Делаем чекпоинт видимым сразу при создании (см. ApplyCheckpointAlpha).
	ApplyCheckpointAlpha((uint32_t)m_dwCheckpointHandle, kCheckpointAlpha);

	// ВРЕМЕННАЯ ДИАГНОСТИКА: что реально легло в массив. Ищем первую активную
	// запись (+0x2 == 1) и печатаем её поля: +0x0 тип, +0x4 id, +0x8..+0xb RGBA,
	// +0x10 позиция, +0x28 радиус.
	{
		uint8_t* pArr = (uint8_t*)(g_libGTASA + 0xCA2FE0);
		for (int i = 0; i < 32; i++)
		{
			uint8_t* pE = pArr + i * 0x38;
			if (pE[0x2] != 1) continue;

			Log("[CP] запись[%d]: type=%d id=%d rgba=%02X%02X%02X%02X radius=%.2f pos=%.2f %.2f %.2f",
				i, (int)*(uint16_t*)(pE + 0x0), (int)*(uint32_t*)(pE + 0x4),
				pE[0x8], pE[0x9], pE[0xA], pE[0xB], *(float*)(pE + 0x28),
				*(float*)(pE + 0x10), *(float*)(pE + 0x14), *(float*)(pE + 0x18));
			break;
		}
	}
	bNativeCheckpointDeleted = false;
}

// ПРАВКА 14.09.2026 («красный пикап» на /gps).
// Цилиндр в мире под серверной иконкой MAPICON_GLOBAL. Замер на samp-rp:
//   [MAPICON] set id=4 pos=1481.23 -1749.49 15.45 type=0 color=FF0000FF style=1
// type=0 — не спрайт, а маркер; style=1 — MAPICON_GLOBAL, который эталонный
// клиент отправляет в create_marker_icon (0x02A8) и рисует В МИРЕ. У нас блип
// на радаре был, а в мире пусто. Создаём тот же цилиндр, что и /cp, — цвета и
// альфу берёт из таблицы, которую готовит EnsureCheckpointsInited.
uintptr CGame::CreateWorldMarkerCylinder(float fX, float fY, float fZ)
{
	EnsureCheckpointsInited();

	// ПРАВКА 14.09.2026 (вторая попытка): землю под иконкой спрашиваем у ДВИЖКА.
	// Серверная Z иконки — это уровень, который он считает нужным отметить, и он не
	// обязан совпадать с поверхностью под точкой: у Мэрии иконка стоит на крыльце, и
	// цилиндр по серверной Z (15.45) висел в воздухе примерно на 1.5 м (замер по
	// скрину игрока: низ цилиндра против лавок/стены на той же глубине).
	//
	// Первая попытка шла через опкод 0x02CE (CGame::FindGroundZForCoord) — в нашей
	// сборке он отдаёт 0.0 даже там, где под точкой заведомо есть коллизия (лог b187:
	// «земля движка 0.00»), поэтому цилиндр и оказался на нуле. Теперь зовём ровно ту
	// функцию, которой движок сам доводит Z маркеров: C3dMarker::UpdateZCoordinate
	// (@0x5f1848) вызывает CWorld::FindGroundZFor3DCoord (@0x4D0510) с z + 1.0 и
	// кладёт ответ в marker+0x38.
	//
	// Отсечка на неправдоподобный ответ: принимаем землю движка, только если поиск
	// её НАШЁЛ и она отличается от серверной Z не больше чем на 20 м. Иначе — как было
	// до правки, по серверной Z. Так маркер не уедет на другой ярус (крыша/мост/вода)
	// и не провалится, если движок ответит нулём или мусором.
	// Спрашивать землю имеет смысл ТОЛЬКО если коллизия под точкой подгружена —
	// это первое, что проверяет сам движок (CColStore::HasCollisionLoaded в
	// C3dMarker::UpdateZCoordinate). Замер 14.09.2026 на живом сервере: иконка
	// на 322 м от игрока — коллизии нет (found=0); под самим игроком — есть
	// (found=1, земля 12.88). То есть «земли нет» и «сектор не подгружен» —
	// разные вещи, и вторая лечится не здесь, а догрузкой при подходе
	// (CNetGame::UpdateMapIconCylinders).
	CVector vecIcon = { fX, fY, fZ };
	const bool bCollLoaded = CColStore::HasCollisionLoaded(vecIcon, 0);

	bool bGroundFound = false;
	CEntityGTA* pGroundEntity = nullptr;
	float fEngineZ = 0.0f;
	if (bCollLoaded)
		fEngineZ = CWorld::FindGroundZFor3DCoord(fX, fY, fZ + 1.0f, &bGroundFound, &pGroundEntity);

	const bool bGroundOk = bGroundFound && fEngineZ > 0.0f && fabsf(fEngineZ - fZ) <= 20.0f;
	float fGroundZ = bGroundOk ? fEngineZ : fZ;

	uintptr dwHandle = 0;
	// Точка A — основание цилиндра, ставим её НА землю (разбор — в
	// SetCheckpointInformation). Раньше тут было fZ + 1.9f, и цилиндр висел в
	// воздухе: игрок 14.09.2026 — «единственный баг что он не достает до земли».
	ScriptCommand(&create_racing_checkpoint, 0,
		fX, fY, fGroundZ + m_fCylinderZOffset,
		fX, fY, fGroundZ + 2.0f,
		2.0f, &dwHandle);

	ApplyCheckpointAlpha((uint32_t)dwHandle, kCheckpointAlpha);

	Log("[CP] маркер иконки %.2f %.2f %.2f (сервер) -> земля движка %.2f (coll=%d, found=%d, delta=%.2f) %s, низ %.2f, handle=%u",
		fX, fY, fZ, fEngineZ, (int)bCollLoaded, (int)bGroundFound, fEngineZ - fZ,
		bGroundOk ? "ПРИНЯТА" : (bCollLoaded ? "ОТКЛОНЕНА (беру серверную Z)" : "НЕ С ЧЕГО БРАТЬ — сектор не подгружен"),
		fGroundZ + m_fCylinderZOffset, (unsigned int)dwHandle);
	return dwHandle;
}

// Догрузка земли под уже стоящим маркером иконки (b193).
// Зачем: землю под иконкой движок может отдать только когда сектор подгружен, а в
// момент создания иконки игрок часто далеко (замер: 322 м → coll=0, земли нет).
// Тогда цилиндр остаётся по серверной Z и может висеть — у Мэрии это ~1.5 м.
// Здесь мы, как только игрок подошёл и коллизия появилась, переносим основание
// цилиндра на настоящую землю. Пишем Z прямо в запись чекпоинта (позиция +0x10,
// её и читает CCheckpoint::Render каждый кадр) — без пересоздания, без мигания.
// Возврат: true, если Z изменилась (для лога вызывающего).
bool CGame::RegroundWorldMarkerCylinder(uintptr dwHandle)
{
	if (!dwHandle) return false;

	uint8_t* pArr = (uint8_t*)(g_libGTASA + 0xCA2FE0);
	for (int i = 0; i < 32; i++)
	{
		uint8_t* pE = pArr + i * 0x38;
		if (pE[0x2] != 1) continue;						// запись активна
		if (*(uint32_t*)(pE + 0x4) != (uint32_t)dwHandle) continue;	// это наш чекпоинт

		const float fX = *(float*)(pE + 0x10);
		const float fY = *(float*)(pE + 0x14);
		const float fZ = *(float*)(pE + 0x18);			// точка A = земля + m_fCylinderZOffset

		CVector vecPos = { fX, fY, fZ };
		if (!CColStore::HasCollisionLoaded(vecPos, 0)) return false;	// ещё нечего спрашивать

		bool bFound = false;
		CEntityGTA* pEntity = nullptr;
		const float fGround = CWorld::FindGroundZFor3DCoord(fX, fY, fZ + 1.0f, &bFound, &pEntity);
		if (!bFound || fGround <= 0.0f) return false;

		const float fNewZ = fGround + m_fCylinderZOffset;
		// Та же отсечка, что и при создании: не уезжаем на другой ярус.
		if (fabsf(fNewZ - fZ) > 20.0f) return false;
		if (fabsf(fNewZ - fZ) < 0.05f) return false;	// уже стоит на земле

		Log("[CP] догрузка земли: маркер %u %.2f %.2f: низ %.2f -> %.2f (земля %.2f)",
			(unsigned int)dwHandle, fX, fY, fZ, fNewZ, fGround);
		*(float*)(pE + 0x18) = fNewZ;
		return true;
	}

	return false;
}

void CGame::DestroyWorldMarkerCylinder(uintptr dwHandle)
{
	if (!dwHandle) return;

	ScriptCommand(&destroy_racing_checkpoint, dwHandle);
	Log("[CP] маркер иконки снят (handle=%u)", (unsigned int)dwHandle);
}

// Живая правка цвета движкового чекпоинта (тест 14.09.2026).
// Ищем первую активную запись в CCheckpoints::m_aCheckPtArray (база 0xCA2FE0,
// шаг 0x38, признак активности — байт +0x2 == 1) и пишем RGBA в +0x8..+0xb.
// CCheckpoint::Render @0x5f2854 читает ровно эти байты (0x5f2a14: ldrb w5,[x19,#0xa],
// 0x5f2af4/0x5f2c7c: цвета уходят в C3dMarkers::PlaceMarker как r,g,b,a), поэтому
// правка видна сразу, без пересоздания чекпоинта.
void CGame::SetCheckpointColor(uint8_t byteR, uint8_t byteG, uint8_t byteB, uint8_t byteA)
{
	uint8_t* pArr = (uint8_t*)(g_libGTASA + 0xCA2FE0);
	for (int i = 0; i < 32; i++)
	{
		uint8_t* pE = pArr + i * 0x38;
		if (pE[0x2] != 1) continue;

		Log("[CP] цвет записи[%d]: было %02X%02X%02X%02X -> ставлю %02X%02X%02X%02X (type=%d)",
			i, pE[0x8], pE[0x9], pE[0xA], pE[0xB], byteR, byteG, byteB, byteA,
			(int)*(uint16_t*)(pE + 0x0));

		pE[0x8] = byteR;
		pE[0x9] = byteG;
		pE[0xA] = byteB;
		pE[0xB] = byteA;
		return;
	}

	Log("[CP] SetCheckpointColor: активных записей в m_aCheckPtArray нет");
}

// 0.3.7
void CGame::SetRaceCheckpointInformation(uint8_t byteType, CVector* vecPos, CVector* vecNextPos, float fRadius)
{
	m_vecRaceCheckpointPos.x = vecPos->x;
	m_vecRaceCheckpointPos.y = vecPos->y;
	m_vecRaceCheckpointPos.z = vecPos->z;

	m_vecRaceCheckpointNextPos.x = vecNextPos->x;
	m_vecRaceCheckpointNextPos.y = vecNextPos->y;
	m_vecRaceCheckpointNextPos.z = vecNextPos->z;

	m_byteRaceType = byteType;
	m_fRaceCheckpointRadius = fRadius;

	if (m_dwRaceCheckpointMarker)
	{
		DisableMarker(m_dwRaceCheckpointMarker);
		
		m_dwRaceCheckpointMarker = CreateCheckpointMapBlip(m_vecRaceCheckpointPos.x,
			m_vecRaceCheckpointPos.y,
			m_vecRaceCheckpointPos.z);
	}

	MakeRaceCheckpoint();
}
// 0.3.7
void CGame::MakeRaceCheckpoint()
{
    if(m_bRaceCheckpointsEnabled)
    {
        DisableRaceCheckpoint();
    }

    // Массив чекпоинтов движка приводим в рабочее состояние (см. EnsureCheckpointsInited).
    EnsureCheckpointsInited();

    ScriptCommand(&create_racing_checkpoint, (int)m_byteRaceType,
                  m_vecRaceCheckpointPos.x, m_vecRaceCheckpointPos.y, m_vecRaceCheckpointPos.z,
                  m_vecRaceCheckpointNextPos.x, m_vecRaceCheckpointNextPos.y, m_vecRaceCheckpointNextPos.z,
                  m_fRaceCheckpointRadius, &m_dwRaceCheckpointHandle);

    // Гоночный чекпоинт тоже рождается «призраком»: AddScriptCheckpoint пишет ему
    // альфу 0x60 жёстко, минуя таблицу цветов (см. ApplyCheckpointAlpha).
    ApplyCheckpointAlpha((uint32_t)m_dwRaceCheckpointHandle, kCheckpointAlpha);

    m_bRaceCheckpointsEnabled = true;
}
// 0.3.7
void CGame::DisableRaceCheckpoint()
{
    Log("DisableRaceCheckpoint");
    if (m_dwRaceCheckpointHandle != NULL)
    {
        ScriptCommand(&destroy_racing_checkpoint, m_dwRaceCheckpointHandle);
        m_dwRaceCheckpointHandle = NULL;
    }
    if(m_dwRaceCheckpointMarker != NULL)
    {
        DisableMarker(m_dwRaceCheckpointMarker);
        m_dwRaceCheckpointMarker = NULL;
    }
    m_bRaceCheckpointsEnabled = false;
}

// ตัวแปรสำหรับเก็บค่าเดิมเพื่อเอาไว้คืนค่า (Restore)
static uint8_t originalWantedCode32[4] = {0};
static uint8_t originalWantedCode64[4] = {0};
static bool bIsFakeWantedActive = false;

void CGame::GetWantedLevel()
{
    if (!bIsFakeWantedActive) return;

    // Address เดิม
    uintptr_t addr = g_libGTASA + 0x3515F4;

    // คืนค่าเดิมกลับไป (Restore Original Instruction)
	CHook::WriteMemory(addr, originalWantedCode64, 4);

    bIsFakeWantedActive = false;
}

void CGame::SetWantedLevel(uint8_t level)
{
    if (level < 0) level = 0;
    if (level > 6) level = 6;

    // Address ของคำสั่ง LDR ที่เราจะแก้ (อ้างอิงจากไฟล์ txt ที่คุณให้มา)
    uintptr_t addr = g_libGTASA + 0x3515F4;

    // 1. ถ้ายังไม่เคยเก็บค่าเดิม ให้เก็บไว้ก่อน (Backup)
    if (!bIsFakeWantedActive)
    {
        CHook::ReadMemory(addr, VER_x32 ? (void*)originalWantedCode32 : (void*)originalWantedCode64, 4);
        bIsFakeWantedActive = true;
    }

	uint32_t movInstruction = 0x52800000 | (22 << 0) | ((uint32_t)level << 5);
	CHook::WriteMemory(addr, &movInstruction, 4);

}

void CGame::EnableStuntBonus(bool bEnable)
{
	//CHook::UnFuck(0x7BE2A8);
	//*(int*)(g_libGTASA+0x7BE2A8) = (int)bEnable;
}
// 0.3.7
void CGame::DisplayGameText(const char* szStr, int iTime, int iSize)
{
    ScriptCommand(&text_clear_all);
    CFont::AsciiToGxtChar(szStr, szGameTextMessage);

    // CMessages::AddBigMesssage
    (( void (*)(uint16_t*, int, int))(g_libGTASA + 0x69E958))(szGameTextMessage, iTime, iSize);
}
// 0.3.7
void CGame::AddToLocalMoney(int iAmmount)
{
	ScriptCommand(&add_to_player_money, 0, iAmmount);
}
// 0.3.7
void CGame::ResetLocalMoney()
{
	int iMoney = GetLocalMoney();
	if (!iMoney) return;

	if (iMoney < 0)
		AddToLocalMoney(abs(iMoney));
	else
		AddToLocalMoney(-(iMoney));
}
// 0.3.7
int CGame::GetLocalMoney()
{
    return *(int*)((uintptr_t)CWorld::Players + 0xF4);
}
// 0.3.7
void CGame::DisableEnterExits()
{
	//dangerous 32bit
	/*
#if VER_x32
    uintptr_t addr = *(uintptr_t*)(g_libGTASA + (VER_2_1 ? 0x007A1E20 : 0x700120));
    int count = *(uint32_t*)(addr+8);

    addr = *(uintptr_t*)addr;

    for(int i=0; i<count; i++)
    {
        *(uint16_t*)(addr+0x30) = 0;
        addr += 0x3C;
    }
#endif
	 */
}

void CGame::ToggleCJWalk(bool bUseCJWalk)
{
    CHook::NOP(g_libGTASA + 0x5B83D8, 2);
}

void CGame::InitialiseOnceBeforeRW() {
    CMemoryMgr::Init();
    CHook::CallFunction<void>("_ZN14MobileSettings10InitializeEv"); // впадлу реверсить т.к. меню надо вообще удалить
    CHook::CallFunction<void>("_ZN13CLocalisation10InitialiseEv");
    CFileMgr::Initialise();
    CdStreamInit(TOTAL_IMG_ARCHIVES); // mb use TOTAL_IMG_ARCHIVES?
    CHook::CallFunction<void>("_ZN4CPad10InitialiseEv");
}

void CameraSize(RwCamera* camera, RwRect* rect, RwReal viewWindow, RwReal aspectRatio) {
    CHook::CallFunction<void>(g_libGTASA + 0x601B3C, camera, rect, viewWindow, aspectRatio);
}

void CameraDestroy(RwCamera* camera) {
    CHook::CallFunction<void>(g_libGTASA + 0x601C88, camera);
}


void LightsCreate(RpWorld* world) {
    CHook::CallFunction<void>(g_libGTASA + 0x55BA3C, world);
}

void InitGui();

bool CGame::InitialiseRenderWare() {
    Log("InitialiseRenderWare ..");
	CScene& Scences = *reinterpret_cast<CScene*>(g_libGTASA + 0xCD0868);

	CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);

    CTxdStore::Initialise();
    CVisibilityPlugins::Initialise();

    TextureDatabaseRuntime::Load("samp", false, TextureDatabaseFormat::DF_Default);
    TextureDatabaseRuntime::Load("mobile", false, TextureDatabaseFormat::DF_Default);
    TextureDatabaseRuntime::Load("txd", false, TextureDatabaseFormat::DF_Default);
    TextureDatabaseRuntime::Load("gta3", false, TextureDatabaseFormat::DF_Default);
    TextureDatabaseRuntime::Load("gta_int", false, TextureDatabaseFormat::DF_Default);
    TextureDatabaseRuntime::Load("player", false, TextureDatabaseFormat::DF_PVR);
    TextureDatabaseRuntime::Load("menu", false, TextureDatabaseFormat::DF_PVR);

    const auto camera = RwCameraCreate();
    if (!camera) {
        CameraDestroy(camera);
        return false;
    }

    const auto frame = RwFrameCreate();
    rwObjectHasFrameSetFrame(&camera->object.object, frame);
    camera->frameBuffer = RwRasterCreate(RsGlobal->maximumWidth, RsGlobal->maximumHeight, 0, rwRASTERTYPECAMERA);
    camera->zBuffer = RwRasterCreate(RsGlobal->maximumWidth, RsGlobal->maximumHeight, 0, rwRASTERTYPEZBUFFER);
    if (!camera->object.object.parent) {
        CameraDestroy(camera);
        return false;
    }
	Scences.m_pRwCamera = camera;
    TheCamera.Init();
    TheCamera.SetRwCamera(Scences.m_pRwCamera);
    RwCameraSetFarClipPlane(Scences.m_pRwCamera, 2000.0f);
    RwCameraSetNearClipPlane(Scences.m_pRwCamera, 0.9f);
    CameraSize(Scences.m_pRwCamera, nullptr, 0.7f, 4.0f / 3.0f);

    RwBBox bb;
    bb.sup = { 10'000.0f,  10'000.0f,  10'000.0f};
    bb.inf = {-10'000.0f, -10'000.0f, -10'000.0f};

    if (Scences.m_pRpWorld = RpWorldCreate(&bb); !Scences.m_pRpWorld) {
        CameraDestroy(Scences.m_pRwCamera);
		Scences.m_pRwCamera = nullptr;

        return false;
    }
    RpWorldAddCamera(Scences.m_pRpWorld, Scences.m_pRwCamera);
    LightsCreate(Scences.m_pRpWorld);
//	CreateDebugFont();
    CFont::Initialise();
    CHook::CallFunction<void>(g_libGTASA + 0x55BE74); // CHud::Initialise();
    CHook::CallFunction<void>(g_libGTASA + 0x5DDDE0); // CPlayerSkin::Initialise();
    CHook::CallFunction<void>(g_libGTASA + 0x5DF67C); // CPostEffects::Initialise();
    CGame::m_pWorkingMatrix1 = RwMatrixCreate();
    CGame::m_pWorkingMatrix2 = RwMatrixCreate();

    InitGui();

    return true;
}

void CGame::PostToMainThread(std::function<void()> task)
{
    std::lock_guard<std::mutex> lock(mtx);
    tasks.push(std::move(task));
}

void CGame::ProcessMainThreadTasks()
{
    if (tasks.empty())
        return;

    std::function<void()> task;
    {
        std::lock_guard<std::mutex> lock(mtx);

        task = std::move(tasks.front());
        tasks.pop();
    }
    task();
}
extern CGame* pGame;
extern CNetGame* pNetGame;
extern UI *pUI;

void CGame::Process() {
    if(bIsGameExiting)return;

    static uint32_t dwLastMemoryClearTick = 0;
    uint32_t dwCurrentTick = GetTickCount();

    if (dwCurrentTick - dwLastMemoryClearTick > 10000)
    {
        dwLastMemoryClearTick = dwCurrentTick;

        if (pGame)
        {
            CPlayerPed* pPlayerPed = pGame->FindPlayerPed();
            if (pPlayerPed && pPlayerPed->m_pPed)
            {
                CVector player_pos;
                pPlayerPed->getPosition(&player_pos);
                pGame->RefreshStreamingAt(player_pos.x, player_pos.y);
                pGame->LoadRequestedModels();
            }
        }
    }


    if (pNetGame)
    {
        if(pGame && pGame->FindPlayerPed() && pUI && pUI->buttonpanel() && pUI->buttonpanel()->m_bH)
        {
            if(pGame->FindPlayerPed()->IsInVehicle())
            {
                pUI->buttonpanel()->m_bH->setCaption("D/B");
            }
            else
                pUI->buttonpanel()->m_bH->setCaption("H");
        }

    }

    ProcessMainThreadTasks();

    uint32_t CurrentTimeInCycles;
    uint32_t v1; // r4
    uint32_t v2; // r5
    uint32_t v3; // r5

    //FIXME
    ((void(*)())(g_libGTASA + 0x49B728))(); // CPad::UpdatePads()
    ((void(*)())(g_libGTASA + 0x500D34))(); // CTouchInterface::Clear()
    ((void(*)())(g_libGTASA + 0x72D330))(); // CHID::Update()

//	CLoadMonitor::BeginFrame(&g_LoadMonitor);
    CurrentTimeInCycles = CTimer::GetCurrentTimeInCycles();
    v1 = CurrentTimeInCycles / CTimer::GetCyclesPerMillisecond();

    CStreaming::Update();

    v2 = CTimer::GetCurrentTimeInCycles();
    v3 = v2 / CTimer::GetCyclesPerMillisecond();

    //	CCutsceneMgr::Update();

    if ( !(CTimer::m_CodePause << 0x18) )
    {
        auto gMobileMenu = (uintptr_t *) (g_libGTASA + 0xD0DB20);
        ((void(*)(uintptr_t*))(g_libGTASA + 0x70D3F4))(gMobileMenu); // MobileMenu::Update
    }

    // CTheZones::Update()

    // CCover::Update()

    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);

//	auto p_tx = (CSimpleTransform *)&TheCamera + 0x14 + 0x30;
//	if ( !TheCamera.m_pMat )
//		p_tx = *TheCamera + 0x4;

    //CAudioZones::Update(0, p_tx->m_translate);

    *(int32_t*)(g_libGTASA + 0xCC7578) = 0; // CWindModifiers::Number

    if ( !CTimer::m_CodePause && !CTimer::m_UserPause )
    {
        // Порядок важен: движковый InitPerFrame пишет в наши статики z=0
        // (его RwIm2DGetNearScreenZ возвращает 0), поэтому SetRecipNearClip
        // зовём ПОСЛЕ него — он ставит z на ближнюю плоскость.
        ((void (*)()) (g_libGTASA + 0x5F6D64))(); // CSprite2d::InitPerFrame();
        CSprite2d::SetRecipNearClip();
        ((void (*)()) (g_libGTASA + 0x5D5A04))(); // CFont::InitPerFrame()
        // CCheat::DoCheats();
        // CClock::Update()

        ((void (*)()) (g_libGTASA + 0x5FAAFC))(); // CWeather::Update()
        ((void(*)())(g_libGTASA + 0x41233C))(); // CTheScripts::Process()
        // CCollision::Update()
        //CCollision::Update();

        // CPathFind::UpdateStreaming

        CHook::CallFunction<void>(g_libGTASA+0x6D4218);// CTrain::UpdateTrains();
        //CHook::CallFunction<void>(g_libGTASA+(VER_x32?0x572EBC+1:0x695608));// CHeli::UpdatHelis
        // CDarkel::Update()
        ((void(*)())(g_libGTASA + 0x5EC704))(); // CSkidmarks::Update();
        ((void(*)())(g_libGTASA + 0x5D8578))(); // CGlass::Update()
        // CWanted::UpdateEachFrame();
        // CCreepingFire::Update();
        // CSetPieces::Update();

        auto gFireManager = (uintptr_t *) (g_libGTASA + 0x9FF0F8);
        ((void (*)(uintptr_t *)) (g_libGTASA + 0x4930A8))(gFireManager); // CFireManager::Update

        // FIXME: add if
        ((void(*)(bool))(g_libGTASA + 0x5BF528))(false); // CPopulation::Update нужно (

        ((void (*)()) (g_libGTASA + 0x6F99C4))(); // CWeapon::UpdateWeapons()
//		if ( !CCutsceneMgr::ms_running )
//			CTheCarGenerators::Process();
//		CCranes::UpdateCranes();
//		CClouds::Update();
        ((void (*)()) (g_libGTASA + 0x5D2BB8))(); // CMovingThings::Update();
        ((void(*)())(g_libGTASA + 0x5FA338))(); // CWaterCannons::Update()
//		CUserDisplay::Process();
        ((void (*)()) (g_libGTASA + 0x4CCB98))(); // CWorld::Process()

//		CLoadMonitor::EndFrame(&g_LoadMonitor);

        if ( !CTimer::bSkipProcessThisFrame )
        {
            CPickups::Update();
//			CCarCtrl::PruneVehiclesOfInterest();
            CHook::CallFunction<void>(g_libGTASA+0x3F231C); //CGarages::Update();
// 			CEntryExitManager::Update();
            CHook::CallFunction<void>(g_libGTASA+0x450418); //	CStuntJumpManager::Update();
            ((void (*)()) (g_libGTASA + 0x5C94AC))(); // CBirds::Update()
            ((void (*)()) (g_libGTASA + 0x5EE9C0))(); // CSpecialFX::Update()
            // CRopes::Update();
        }
        ((void (*)()) (g_libGTASA + 0x5DF680))(); // CPostEffects::Update()
        ((void (*)()) (g_libGTASA + 0x4C2E24))(); // CTimeCycle::Update() crash without
        // CPopCycle::Update()

        // CInterestingEvents::ScanForNearbyEntities

        ((void (*)(CCamera*)) (g_libGTASA + 0x470E98))(&TheCamera); // CCamera::Process()

        // CCullZones::Update() менты не могут найти?
        CHook::CallFunction<void>(g_libGTASA+0x3EB724);// CGameLogic::Update()
        // CGangWars::Update();
        // CConversations::Update()
        // CPedToPlayerConversations::Update()
        // CBridge::Update()

        ((void (*)()) (g_libGTASA + 0x5CF9E8))(); // CCoronas::DoSunAndMoon()
        ((void (*)()) (g_libGTASA + 0x5CDF50))(); // CCoronas::Update()
        ((void (*)()) (g_libGTASA + 0x5EB814))(); // CShadows::UpdatePermanentShadows()

        // CPlantMgr::Update

        ((void (*)()) (g_libGTASA + 0x35DF68))(); // CCustomBuildingRenderer::Update()
//		if ( v6 <= 3 )
//			CCarCtrl::GenerateRandomCars();
//		CRoadBlocks::GenerateRoadBlocks();
//		CCarCtrl::RemoveDistantCars();
//		CCarCtrl::RemoveCarsIfThePoolGetsFull();
        auto temp = TheCamera.m_pRwCamera;

        auto g_fx = *(uintptr_t *) (g_libGTASA + 0xA5BC20);
        ((void (*)(uintptr_t*, RwCamera*, float )) (g_libGTASA + 0x4D5014))(&g_fx, temp, CTimer::ms_fTimeStep / 50.0f); // Fx_c::Update

        auto g_breakMan = (uintptr_t *) (g_libGTASA + 0xBFF218);
        ((void (*)(uintptr_t*, float )) (g_libGTASA + 0x538464))(g_breakMan, CTimer::ms_fTimeStep); // BreakManager_c::Update

        // InteriorManager_c::Update(&g_interiorMan);
        // ProcObjectMan_c::Update

        // WaterCreatureManager_c::Update

        ((void (*)()) (g_libGTASA + 0x6EF688))(); // CWaterLevel::PreRenderWater()
    }

    //CHook::CallFunction<void>(g_libGTASA+(VER_x32?0x572EBC+1:0x695608));
//	CCheat::ProcessAllCheats();
    static bool once = false;
    if (!once)
    {
        //CCrossHair::Init();
        once = true;
        return;
    }
}

void CGame::InjectHooks()
{
    CHook::Redirect("_ZN5CGame22InitialiseOnceBeforeRWEv", &CGame::InitialiseOnceBeforeRW);
    CHook::Redirect("_ZN5CGame7ProcessEv", &CGame::Process);

    CHook::Write(g_libGTASA + 0x8376C0, &CGame::currArea);

    CHook::Write(g_libGTASA + 0x839DC0, &CGame::m_pWorkingMatrix1);
    CHook::Write(g_libGTASA + 0x839DC8, &CGame::m_pWorkingMatrix2);
}

bool CGame::CanSeeOutSideFromCurrArea() {
    return currArea == AREA_CODE_NORMAL_WORLD;
}