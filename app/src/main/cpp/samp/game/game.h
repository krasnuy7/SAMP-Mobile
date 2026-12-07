#pragma once

#include "common.h"
#include "RW/RenderWare.h"
#include "aimstuff.h"
#include "Camera.h"
#include "playerped.h"
#include "actor.h"
#include "vehicle.h"
#include "object.h"
#include "font.h"
#include "textdraw.h"
#include "scripting.h"
#include "util.h"
#include "radarcolors.h"
#include "pad.h"
#include "snapshothelper.h"
#include "materialtextgenerator.h"
#include <queue>
#include <mutex>
#include "../game/Core/Quaternion.h"

class CGame
{
public:
	CGame();
	~CGame();

	void Initialize();
	void StartGame();

	void SetMaxStats();
	void ToggleThePassingOfTime(bool bOnOff);
	void EnableClock(bool bEnable);
	void EnableZoneNames(bool bEnable);
	void SetWorldTime(int iHour, int iMinute);
	void GetWorldTime(int *iHour, int *iMinute);
	void PreloadObjectsAnims();
	void SetWorldWeather(int iWeatherID);
	void DisplayHUD(bool bDisp);
	void UpdateCheckpoints();
	uint8_t GetActiveInterior();
	uint8_t GetPedSlotsUsed();
	void RefreshStreamingAt(float x, float y);
	void DisableTrainTraffic();
	void UpdateGlobalTimer(uint32_t dwTime);
	void SetGravity(float fGravity);
	float FindGroundZForCoord(float fX, float fY, float fZ);

    void PlayAmbientSound(int iSound);
    void StopAmbientSound();
    void PlaySound(int iSound, float fX, float fY, float fZ);

	void DrawGangZone(float fPos[], uint32_t dwColor, uint32_t dwUnk);
	
	uint32_t CreatePickup(int iModel, int iType, float fX, float fY, float fZ, int* pdwindex);
	CObject* NewObject(int iModel, CVector vecPos, CVector vecRot, float fDrawDistance);
	CPlayerPed* NewPlayer(int iSkin, float fX, float fY, float fZ, float fRotation, bool unk, bool bIsNPC);
	bool RemovePlayer(CPlayerPed* pPlayer);

	CVehicle* NewVehicle(int iVehicleType, float fX, float fY, float fZ, float fRotation, bool bAddSiren);

	void DisableMarker(uint32_t dwMarker);

	uint32_t CreateRadarMarkerIcon(uint8_t byteType, float fPosX, float fPosY, float fPosZ, uint32_t dwColor, uint8_t byteStyle);

	// ПРАВКА 14.09.2026 (b194): блип маркера (чекпоинт задания / гоночный) для
	// ГЛОБАЛЬНОЙ карты. Внутри — CreateRadarMarkerIcon стилем 1 (глобальный блип,
	// CRadar::SetCoordBlip) со спрайтом 41 = radar_waypoint (красный квадрат).
	// Раньше маркер создавался стилем 0 («short range» блип) и на карте не рисовался.
	uint32_t CreateCheckpointMapBlip(float fPosX, float fPosY, float fPosZ);

	bool IsModelLoaded(int iModel);
	void RequestModel(uint16_t iModelID, uint8_t iLoadingStream = 0x2);
	void LoadRequestedModels();
	void RemoveModel(int iModel, bool bFromStreaming);

	bool IsAnimationLoaded(const char* szAnimLib);
	void RequestAnimation(const char* szAnimLib);


	static const char* GetDataDirectory();

	// 0.3.7
	CPlayerPed* FindPlayerPed() {
		if (m_pGamePlayer == nullptr) {
			m_pGamePlayer = new CPlayerPed();
		}
		return m_pGamePlayer;
	}

	bool IsGamePaused();
	bool IsGameLoaded();
	void DisableAutoAim();
	void EnabledAutoAim();
    void SetWantedLevel(uint8_t level);
    void GetWantedLevel();
	void EnableStuntBonus(bool bEnable);
	void DisplayGameText(const char* szStr, int iTime, int iSize);
	void AddToLocalMoney(int iAmmount);
	void ResetLocalMoney();
	int GetLocalMoney();
	void DisableEnterExits();

	void SetCheckpointInformation(CVector* vecPos, CVector* vecSize);

	// ПРАВКА 14.09.2026 («красный пикап» на /gps).
	// Сервер ставит иконку MAPICON_GLOBAL (style=1) с типом 0 — это МАРКЕР, и в
	// эталонном клиенте он рисуется в мире (create_marker_icon, 0x02A8). У нас
	// блип на радаре появлялся, а объекта в мире не было. Рисуем его нашим
	// проверенным путём — тем же цилиндром 0x06D5, что и /cp.
	uintptr CreateWorldMarkerCylinder(float fX, float fY, float fZ);
	void DestroyWorldMarkerCylinder(uintptr dwHandle);
	// b193: перенести основание уже стоящего маркера на настоящую землю
	// (когда игрок подошёл и коллизия подгрузилась). См. game.cpp.
	bool RegroundWorldMarkerCylinder(uintptr dwHandle);

	// ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): живой подбор высоты цилиндра (команда
	// /cpz). Игрок: «он ниже, но до земли не достаёт» — низ цилиндра не совпадает
	// с точкой A. Применяется и к /cp, и к маркеру иконки /gps. Убрать вместе с /cpz,
	// когда значение подберём и впишем константой.
	float m_fCylinderZOffset;

	// Живая правка цвета/прозрачности движкового чекпоинта (тест 14.09.2026).
	// Пишет RGBA прямо в активную запись CCheckpoints::m_aCheckPtArray (+0x8..+0xb):
	// именно эти четыре байта CCheckpoint::Render @0x5f2854 отдаёт в
	// C3dMarkers::PlaceMarker как r,g,b,a. Нужно потому, что цвет берётся из
	// таблицы 0x9f2878 (alpha 0x64 = 100/255), и на мобильном рендере чекпоинт
	// выглядит бесцветным: видно только верхнюю полоску и нижнее кольцо.
	void SetCheckpointColor(uint8_t byteR, uint8_t byteG, uint8_t byteB, uint8_t byteA);
	void SetRaceCheckpointInformation(uint8_t byteType, CVector *vecPos, CVector* vecNextPos, float fRadius);
	void MakeRaceCheckpoint();
	void DisableRaceCheckpoint();

	void EnableGameInput(bool enable) { m_bInputEnable = enable; };
	bool IsGameInputEnabled() const { return m_bInputEnable; }

	void ToggleCJWalk(bool bUseCJWalk);

	static bool bIsGameExiting;

    static void InjectHooks();

    inline static int32 currArea;
    inline static RwMatrix* m_pWorkingMatrix1;
    inline static RwMatrix* m_pWorkingMatrix2;

    static bool CanSeeOutSideFromCurrArea();

    static void InitialiseOnceBeforeRW();

    static bool InitialiseRenderWare();

    static void PostToMainThread(std::function<void()> task);
    static void ProcessMainThreadTasks();
    static inline std::queue<std::function<void()>> tasks;
    static inline std::mutex mtx;
    static void Process();

    CVector m_vecRaceCheckpointPos;
public:
	bool m_bCheckpointsEnabled;
	bool m_bRaceCheckpointsEnabled;

    struct {
        bool 					bDisableInteriorAmbient;
        bool 					bMissionAudioLoaded;
    } m_sound;

private:
	CPlayerPed* m_pGamePlayer;

	bool m_bClockEnabled;
	bool m_bPreloadedVehicleModels[212];

	CVector m_vecCheckpointPos;
	CVector m_vecCheckpointExtent;
	uint32_t m_dwCheckpointMarker;
	// ВАЖНО: тип именно uintptr (64 бита, как dwMarkerID в CreateRadarMarkerIcon).
	// ScriptCommand/CRunningScript::RetrieveRefs пишет результат через
	// *(uintptr*)Refs[i] = m_Refs[i], то есть ВОСЕМЬ байт — на uint32_t это
	// затирало бы следующие 4 байта структуры (m_vecRaceCheckpointNextPos.x).
	// Само значение — id чекпоинта из GetNewUniqueScriptThingIndex (небольшое
	// число), его же принимает destroy_racing_checkpoint (0x06D6).
	uintptr m_dwCheckpointHandle;	// хэндл чекпоинта от create_racing_checkpoint (0x06D5)

	CVector m_vecRaceCheckpointNextPos;
	uint8_t m_byteRaceType;
	float m_fRaceCheckpointRadius;
	uint32_t m_dwRaceCheckpointMarker;
	uintptr m_dwRaceCheckpointHandle;	// та же причина, что и у m_dwCheckpointHandle

	bool m_bInputEnable;
};