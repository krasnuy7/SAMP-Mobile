#include "../main.h"
#include "../game/game.h"
#include "netgame.h"
#include "../audiostream.h"
#include "game/BuildingRemoval.h"
#include "textdrawpool.h"

extern CGame *pGame;
extern CNetGame *pNetGame;
extern CAudioStream* pAudioStream;

// 0.3.7
void ScrSetGravity(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float fGravity;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(fGravity);
	
	pGame->SetGravity(fGravity);

	return;
}
// 0.3.7
void ScrSetCameraPos(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float fX, fY, fZ;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);

    // ДИАГНОСТИКА (временно, снять перед релизом): без этих цифр нельзя понять,
    // куда сервер ставит камеру на экране выбора персонажа — а именно этим
    // объясняется «персонажа не видно» (камера от подключения не переставлялась).
    Log("[CAM] SetCameraPos %.2f %.2f %.2f", fX, fY, fZ);

    CCamera::SetPosition(fX, fY, fZ, 0.0f, 0.0f, 0.0f);
    // ПРАВКА b210: сервер назвал камеру — значит её и держим (каждый кадр, см.
    // CCamera::HoldServerCamera из CWorld::ProcessPedsAfterPreRender). Взводим ТОЛЬКО
    // здесь: придержка обязана начинаться там, где сервер сам поставил камеру.
    CCamera::ArmServerCamera();

	return;
}
// 0.3.7
void ScrSetCameraLookAt(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float fX, fY, fZ;
	uint8_t byteType;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);
	bsData.Read(byteType);
	if (byteType < 1 || byteType > 2) {
		byteType = 2;
	}

	// ДИАГНОСТИКА (временно, снять перед релизом): пара «точка взгляда камеры»
	// к «[CAM] SetCameraPos» — вместе дают реальную наводку камеры на экране выбора.
	Log("[CAM] SetCameraLookAt %.2f %.2f %.2f type %d", fX, fY, fZ, (int)byteType);

	CCamera::LookAtPoint(fX, fY, fZ, byteType);
	// ПРАВКА b210: пара «позиция + цель» — это и есть наводка камеры выбора персонажа.
	// Цель сервер присылает после позиции (в логе так и есть), поэтому взводим и здесь:
	// придержка должна знать ОБЕ точки, иначе первый же кадр свернёт камеру не туда.
	CCamera::ArmServerCamera();

	return;
}
// 0.3.7
void ScrInterpolateCamera(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	bool mode;
	CVector vecFrom;
	CVector vecTo;
	int iTime;
	uint8_t byteMode;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(mode);
	bsData.Read(vecFrom.x);
	bsData.Read(vecFrom.y);
	bsData.Read(vecFrom.z);
	bsData.Read(vecTo.x);
	bsData.Read(vecTo.y);
	bsData.Read(vecTo.z);
	bsData.Read(iTime);
	bsData.Read(byteMode);

	if (byteMode < 1 || byteMode > 2) {
		byteMode = 2;
	}

	if (iTime > 0) {
		pNetGame->GetPlayerPool()->GetLocalPlayer()->m_bSpectateProcessed = true;
		// ПРАВКА b210/b211. Здесь камеру ведёт САМ сервер (перелёт длиной iTime мс), и
		// придержка обязана молчать, пока он не досмотрит: иначе плавный перелёт станет
		// рывком. Но и бросать камеру после перелёта нельзя — замер b210: второй экран
		// выбора пришёл ровно парой RPC 82, и камера, досмотрев, осталась ПОВЁРНУТОЙ НА
		// 90° ОТ ПЕДА (игрок: «сервер её ведёт правильно, а в конце как будто смотрит в
		// другой угол»). Поэтому теперь не снимаем придержку, а взводим её с задержкой на
		// время перелёта: конец перелёта (posTo) уже записан в InterpolateCamera*.
		// Слежение — исключение: там камеру ведёт игрок, придержка бы её приклеила.
		if (pNetGame->GetPlayerPool()->GetLocalPlayer()->IsSpectating())
			CCamera::ClearServerCamera();
		else
			CCamera::ArmServerCameraDelayed((uint32_t)iTime);
		if (mode) {
            CCamera::InterpolateCameraPos(&vecFrom, &vecTo, iTime, byteMode);
		}
		else {
            CCamera::InterpolateCameraLookAt(&vecFrom, &vecTo, iTime, byteMode);
		}
	}

	return;
}
// 0.3.7
void ScrTogglePlayerSpectating(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint32_t dwToggle; 
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(dwToggle);

	Log("TogglePlayerSpectating: %d", dwToggle);

	pNetGame->GetPlayerPool()->GetLocalPlayer()->ToggleSpectating(dwToggle);

	return;
}
// 0.3.7
void ScrSetSpawnInfo(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYER_SPAWN_INFO spawnInfo;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read((char*)&spawnInfo, sizeof(PLAYER_SPAWN_INFO));

	pNetGame->GetPlayerPool()->GetLocalPlayer()->SetSpawnInfo(&spawnInfo);

	return;
}
// 0.3.7
void ScrAddGangZone(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint16_t wZoneID;
	float minX, minY, maxX, maxY;
	uint32_t dwColor;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);

	CGangZonePool *pGangZonePool = pNetGame->GetGangZonePool();
	if (pGangZonePool)
	{
		bsData.Read(wZoneID);
		bsData.Read(minX);
		bsData.Read(minY);
		bsData.Read(maxX);
		bsData.Read(maxY);
		bsData.Read(dwColor);
		pGangZonePool->New(wZoneID, minX, minY, maxX, maxY, dwColor);
	}
}
// 0.3.7
void ScrGangZoneDestroy(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	CGangZonePool *pGangZonePool = pNetGame->GetGangZonePool();
	if (pGangZonePool)
	{
		uint16_t wZoneID;
		bsData.Read(wZoneID);
		pGangZonePool->Delete(wZoneID);
	}
}
// 0.3.7
void ScrGangZoneFlash(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	CGangZonePool *pGangZonePool = pNetGame->GetGangZonePool();
	if (pGangZonePool)
	{
		uint16_t wZoneID;
		uint32_t dwColor;
		bsData.Read(wZoneID);
		bsData.Read(dwColor);
		pGangZonePool->Flash(wZoneID, dwColor);
	}
}
// 0.3.7
void ScrGangZoneStopFlash(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	CGangZonePool *pGangZonePool = pNetGame->GetGangZonePool();
	if (pGangZonePool)
	{
		uint16_t wZoneID;
		bsData.Read(wZoneID);
		pGangZonePool->StopFlash(wZoneID);
	}
}

int iTotalObjects = 0;

// ПРИБОР (b302): считаем, пересылает ли сервер CreateObject для уже созданных
// объектов (стример может слать их повторно). С b301 повторный CreateObject =
// удалить и создать заново: если пересылок много, в мэрии будут мигания и
// «постоянная подгрузка текстур». Печать — в CObjectPool::Process (раз в 5 с).
uint32_t g_nObjCreateRpc = 0;
uint32_t g_nObjCreateRepeat = 0;
uint32_t g_nObjDestroyRpc = 0;
uint32_t g_nObjDedupSkip = 0;	// b329: копий-дублей НЕ создано (дедуп, порог 0.3 м)

void ScrCreateObject(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	OBJECTID ObjectID;
	int iModel;
	CVector vecPos;
	CVector vecRot;
	float fDrawDistance;
	uint8_t byteNoCameraCol;
	OBJECTID AttachedObjectID;
	VEHICLEID AttachedVehicleID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(ObjectID);
	bsData.Read(iModel);
	bsData.Read(vecPos.x);
	bsData.Read(vecPos.y);
	bsData.Read(vecPos.z);
	bsData.Read(vecRot.x);
	bsData.Read(vecRot.y);
	bsData.Read(vecRot.z);
	bsData.Read(fDrawDistance);
	bsData.Read(byteNoCameraCol);
	bsData.Read(AttachedVehicleID);
	bsData.Read(AttachedObjectID);

	CVector vecAttachOffset;
	CVector vecAttachRot;
	uint8_t bSyncRotation;

	if (AttachedObjectID != INVALID_OBJECT_ID || AttachedVehicleID != INVALID_VEHICLE_ID)
	{
		bsData.Read(vecAttachOffset.x);
		bsData.Read(vecAttachOffset.y);
		bsData.Read(vecAttachOffset.z);
		bsData.Read(vecAttachRot.x);
		bsData.Read(vecAttachRot.y);
		bsData.Read(vecAttachRot.z);
		bsData.Read(bSyncRotation);
	}

	CObjectPool* pObjectPool = pNetGame->GetObjectPool();
	// ПРИБОР (b302): частота повторных CreateObject по уже живым объектам.
	g_nObjCreateRpc++;
	if (pObjectPool->GetAt(ObjectID)) g_nObjCreateRepeat++;

	// ── b329: ДЕДУП СЕРВЕРНЫХ ДУБЛЕЙ (слово игрока 08.10) ────────────────────
	// Сервер кладёт ОДНУ модель по 2–4 раза в одну точку (расхождение 1–14 см,
	// приборы [DUPGRP]). Копии дерутся за буфер глубины: на повороте камеры
	// победитель меняется — игрок видит «чёрные тени» и смену окраса стены.
	// Лечение: рисуем ОДНУ копию (первую), остальные НЕ создаём вовсе — для
	// скриптов это как несуществующий id (все обработчики уже проверяют
	// GetAt() на nullptr). Привязанные объекты не дедупим (их позиция — база
	// крепления), повторный CreateObject (b301: delete+recreate) не трогаем.
	// b340: ВТОРОЙ слой b330 (РАЗНЫЕ модели ближе 0.25 м в зоне z 1400–1700)
	// ВКЛЮЧЁН БЫЛ зря и ВЫКЛЮЧЕН 09.10: он съедал части серверных композиций —
	// в банке (x≈265.6, y≈13.7, z≈1501.7) рядом с буквами m=2662 пропали панель
	// m=19128 (d=0.24), стекло m=921, рама m=18066, фон m=2258 ([DEDUPX] id=299
	// m=11710 d=0.08) → у вывески чёрные дыры. Корень «чёрных теней» оказался
	// свет (b337–b339), борьба за глубину ни при чём. Остаётся только b329
	// (одна и та же модель в 0.3 м).
	if (AttachedObjectID == INVALID_OBJECT_ID && AttachedVehicleID == INVALID_VEHICLE_ID
		&& !pObjectPool->GetAt(ObjectID))
	{
		for (OBJECTID i = 0; i < MAX_OBJECTS; i++)
		{
			CObject* pKeep = pObjectPool->GetAt(i);
			if (!pKeep) continue;
			const float dx = pKeep->m_vecPos.x - vecPos.x;
			const float dy = pKeep->m_vecPos.y - vecPos.y;
			const float dz = pKeep->m_vecPos.z - vecPos.z;
			const float d2 = dx * dx + dy * dy + dz * dz;

			if (pKeep->GetModel() == iModel)
			{
				if (d2 > 0.09f) continue;	// порог 0.3 м — как у [DUPGRP]

				g_nObjDedupSkip++;
				static int s_nDedupLog = 0;
				if (s_nDedupLog < 300)
				{
					s_nDedupLog++;
					Log("[DEDUP] id=%d m=%d pos=%.2f %.2f %.2f — копия id=%d (не создаю)",
						(int)ObjectID, iModel, vecPos.x, vecPos.y, vecPos.z, (int)i);
				}
				return;	// объекта нет; материалы и аттачи этого RPC — no-op по гвардам
			}
		}
	}

	pObjectPool->New(ObjectID, iModel, vecPos, vecRot, fDrawDistance);

	CObject* pObject = pObjectPool->GetAt(ObjectID);
	if (AttachedObjectID != INVALID_OBJECT_ID)
	{
		if (pObject) {
			pObject->SetAttachedObject(AttachedObjectID, &vecAttachOffset, &vecAttachRot, bSyncRotation);
		}
	}
	else if (AttachedVehicleID != INVALID_VEHICLE_ID)
	{
		if (pObject) {
			pObject->SetAttachedVehicle(AttachedVehicleID, &vecAttachOffset, &vecAttachRot);
		}
	}

	uint8_t byteMaterialsCount;
	bsData.Read(byteMaterialsCount);

	// ПРИБОР (b302): список объектов мэрии (z≈1501) — id/модель/материалы,
	// один раз на объект за запуск. Нужен, чтобы опознать ковры и их текстуры.
	if (vecPos.z > 1400.0f && vecPos.z < 1600.0f)
	{
		static bool s_bMayLogged[MAX_OBJECTS];
		if (ObjectID < MAX_OBJECTS && !s_bMayLogged[ObjectID])
		{
			s_bMayLogged[ObjectID] = true;
			// b327: + серверный ПОВОРОТ. Разгадка «стена меняет текстуру»:
			// если сервер кладёт в одну точку несколько копий одной модели
			// (7606 @ 259.8 8.4 1505.5), то это либо колонна повёрнутых копий
			// (норма), либо копии ДРУГ В ДРУГЕ — тогда они дерутся за глубину,
			// и на плохом угле победитель меняется. По rot это видно сразу.
			Log("[MAYOBJ] id=%d model=%d mat=%d pos=%.1f %.1f %.1f rot=%.1f %.1f %.1f",
				(int)ObjectID, iModel, (int)byteMaterialsCount,
				vecPos.x, vecPos.y, vecPos.z,
				vecRot.x, vecRot.y, vecRot.z);
		}
	}

	if (byteMaterialsCount > 0)
	{
		char txdname[256];
		char texturename[256];
		uint8_t byteType;
		uint8_t byteMaterialIndex;
		uint16_t MaterialModel;
		uint8_t byteLength;
		uint32_t dwColor;

		// Material Text
		uint8_t byteMaterialSize;
		uint8_t byteFontNameLength;
		// b512 (08.11.2026, H2): длина имени шрифта — uint8 (0..255), а буфер был
		// 32 байта: управляемое сервером переполнение стека в RPC 44. Размер —
		// как у соседних txdname/texturename[256] и fontname[256] в RPC 84 (:493).
		char szFontName[256];
		uint8_t byteFontSize;
		uint8_t byteFontBold;
		uint32_t dwFontColor;
		uint32_t dwBackgroundColor;
		uint8_t byteAlign;
		char szText[2048];

		// В SA-MP материалов может быть НЕСКОЛЬКО — читаем все (раньше читался только
		// первый, и при count>1 разбор разъезжался). После этого блока из потока уже
		// ничего не читается, поэтому даже ошибка разбора ничего не ломает.
		for (int mi = 0; mi < (int)byteMaterialsCount; mi++)
		{
			bsData.Read(byteType);

			if (byteType == 1) // material
			{
				bsData.Read(byteMaterialIndex);
				bsData.Read(MaterialModel);
				bsData.Read(byteLength);
				bsData.Read(txdname, byteLength);
				txdname[byteLength] = '\0';
				bsData.Read(byteLength);
				bsData.Read(texturename, byteLength);
				texturename[byteLength] = '\0';
				bsData.Read(dwColor);

				// ПРИМЕНЯЕМ материал. Раньше он тут выбрасывался, и вся покраска
				// сервера (маркеры matcolours/white, вывески, стекло) терялась.
				// Падение, из-за которого это вырезали, было в ObjectMaterialCallBack:
				// он писал в matList.materials у NATIVE-геометрии, где массив == nullptr.
				// Теперь там стоят проверки (util.cpp), поэтому применяем.
				if (pObject)
					pObject->SetMaterial((int)MaterialModel, (int)byteMaterialIndex, txdname, texturename, dwColor);

				// ПРИБОР (b322): истинные значения материалов сервера (см. R-ветку).
				// b323: общий лимит 400 строк съедался ДО мэрии и её материалы в лог
				// не попадали. Объекты мэрии (z 1400..1600) теперь логируются своим
				// лимитом 1500 — данные мэрии не теряются.
				{
					static int s_nObjMatLogC = 0;
					static int s_nObjMatLogMayorC = 0;
					const bool bMayorZone = (vecPos.z > 1400.0f && vecPos.z < 1600.0f);
					if (bMayorZone ? (s_nObjMatLogMayorC < 1500) : (s_nObjMatLogC < 400))
					{
						if (bMayorZone) s_nObjMatLogMayorC++; else s_nObjMatLogC++;
						Log("[OBJMAT] C id=%d idx=%d model=%d txd='%s' tex='%s' col=%08X raw(r=%d g=%d b=%d a=%d) tex=%p",
							(int)ObjectID, (int)byteMaterialIndex, (int)MaterialModel, txdname, texturename,
							dwColor, (int)(dwColor & 0xFF), (int)((dwColor >> 8) & 0xFF), (int)((dwColor >> 16) & 0xFF), (int)(dwColor >> 24),
							(pObject && byteMaterialIndex < 16) ? (void*)pObject->m_MaterialTexture[byteMaterialIndex] : (void*)0);
					}
				}
			}
			else if (byteType == 2) // material text
			{
				bsData.Read(byteMaterialIndex);
				bsData.Read(byteMaterialSize);
				bsData.Read(byteFontNameLength);
				bsData.Read(szFontName, byteFontNameLength);
				szFontName[byteFontNameLength] = '\0';
				bsData.Read(byteFontSize);
				bsData.Read(byteFontBold);
				bsData.Read(dwFontColor);
				bsData.Read(dwBackgroundColor);
				bsData.Read(byteAlign);
				stringCompressor->DecodeString(szText, 2048, &bsData);

			}
		}
	}


	iTotalObjects++;
	//LOGI("CreateObject: model %d; Total objects: %d", iModel, iTotalObjects);
	//MyLog2("CreateObject: model %d; Total objects: %d", iModel, iTotalObjects);
	//MyLog2("CreateObject: id: %d model: %d x: %f y: %f z: %f", iTotalObjects, iModel, vecPos.x, vecPos.y, vecPos.z);
}

void ScrDestroyObject(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	OBJECTID ObjectID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(ObjectID);

	iTotalObjects--;
	//LOGI("DestroyObject; Total objects: %d", iTotalObjects);

	// ПРИБОР (b302): считаем DestroyObject — в паре с create даёт «пересоздания».
	g_nObjDestroyRpc++;

	CObjectPool *pObjectPool = pNetGame->GetObjectPool();
	pObjectPool->Delete(ObjectID);
}

void ScrSetObjectMaterial(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CObjectPool* pObjectPool = pNetGame->GetObjectPool();
	OBJECTID ObjectID;
	uint8_t byteMaterialType;
	uint8_t byteMaterialIndex;
	uint16_t wModelID;
	uint8_t byteLength;
	char txdname[256], texname[256], fontname[256];
	uint32_t dwColor;
	uint8_t byteMaterialSize;
	uint8_t byteFontSize;
	uint8_t byteBold;
	uint32_t dwFontColor;
	uint32_t dwBackColor;
	uint8_t byteTextAlignment;
	char text[2048];

	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(ObjectID);

	CObject* pObject = pObjectPool->GetAt(ObjectID);

	bsData.Read(byteMaterialType);
	if (byteMaterialType == 1)
	{
		bsData.Read(byteMaterialIndex);
		bsData.Read(wModelID);
		bsData.Read(byteLength);
		bsData.Read(txdname, byteLength);
		txdname[byteLength] = '\0';
		bsData.Read(byteLength);
		bsData.Read(texname, byteLength);
		texname[byteLength] = '\0';
		bsData.Read(dwColor);

		// ПРИМЕНЯЕМ (см. пояснение в ScrCreateObject выше).
		if (pObject)
			pObject->SetMaterial((int)wModelID, (int)byteMaterialIndex, txdname, texname, dwColor);

		// ПРИБОР (b322): истинные значения материалов сервера. 0 = «не красить»,
		// 0xFFFFFFFF = белый, raw(r,g,b,a) — раскладка, которой красит PC-клиент
		// (красный = МЛАДШИЙ байт значения). tex = что вернул LoadTexture.
		// b323: общий лимит 400 строк исчерпывался ДО мэрии (11:02:10, а мэрия
		// строится в 11:03:05) и её материалы в лог не попадали вообще. Объекты
		// мэрии (z 1400..1600) логируются отдельным лимитом 1500.
		{
			static int s_nObjMatLog = 0;
			static int s_nObjMatLogMayor = 0;
			const bool bMayorZone = pObject && (pObject->m_vecPos.z > 1400.0f && pObject->m_vecPos.z < 1600.0f);
			if (bMayorZone ? (s_nObjMatLogMayor < 1500) : (s_nObjMatLog < 400))
			{
				if (bMayorZone) s_nObjMatLogMayor++; else s_nObjMatLog++;
				Log("[OBJMAT] R id=%d idx=%d model=%d txd='%s' tex='%s' col=%08X raw(r=%d g=%d b=%d a=%d) tex=%p",
					(int)ObjectID, (int)byteMaterialIndex, (int)wModelID, txdname, texname,
					dwColor, (int)(dwColor & 0xFF), (int)((dwColor >> 8) & 0xFF), (int)((dwColor >> 16) & 0xFF), (int)(dwColor >> 24),
					(pObject && byteMaterialIndex < 16) ? (void*)pObject->m_MaterialTexture[byteMaterialIndex] : (void*)0);
			}
		}
	}
	else if (byteMaterialType == 2)
	{
		bsData.Read(byteMaterialIndex);
		bsData.Read(byteMaterialSize);
		bsData.Read(byteLength);
		bsData.Read(fontname, byteLength);
		bsData.Read(byteFontSize);
		bsData.Read(byteBold);
		bsData.Read(dwFontColor);
		bsData.Read(dwBackColor);
		bsData.Read(byteTextAlignment);

		fontname[byteLength] = '\0';

		stringCompressor->DecodeString(text, 2048, &bsData);

		// b324: МАТЕРИАЛ-ТЕКСТ ВКЛЮЧЁН. Сервер присылает текст и параметры шрифта,
		// текстуру клиент рисует сам (render-to-texture, MaterialTextGenerator) и
		// вешает на материал — CObject::ProcessMaterialText.
		// Прежний пропуск («JP-движок падает») — перестраховка: падал SetMaterial
		// из-за matList.materials == nullptr (закрыто в b322), а у колбэка текста
		// была та же дыра — теперь он с гардами, как R-путь (util.cpp).
		if (pObject)
			pObject->SetMaterialText((int)byteMaterialIndex, text, (int)byteMaterialSize, fontname,
				(int)byteFontSize, byteBold != 0, dwFontColor, dwBackColor, (int)byteTextAlignment);

		// b341: генерацию текстуры (дорогой render-to-texture) заказываем через
		// очередь пула — вместо скана всего пула каждый кадр (objectpool.cpp).
		if (pObject && pObjectPool)
			pObjectPool->MarkMaterialTextDirty(ObjectID);

		// ПРИБОР (b324): что сервер реально шлёт в материал-тексте. Главные
		// вопросы — кодировка size (SA-MP: 0..13; база делила на 10) и цвета.
		{
			static int s_nObjTexLog = 0;
			if (s_nObjTexLog < 300)
			{
				s_nObjTexLog++;
				Log("[OBJTEX] R id=%d idx=%d size=%d font='%s' fsize=%d bold=%d fcol=%08X bcol=%08X align=%d text='%s'",
					(int)ObjectID, (int)byteMaterialIndex, (int)byteMaterialSize, fontname,
					(int)byteFontSize, (int)byteBold, dwFontColor, dwBackColor, (int)byteTextAlignment, text);
			}
		}
	}
}


// 0.3.7
void ScrRemoveBuilding(RPCParameters *rpcParams)
{
	unsigned char * Data = reinterpret_cast<unsigned char *>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	int iModel;
	float fX, fY, fZ;
	float fRadius;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(iModel);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);
	bsData.Read(fRadius);

	// Раньше здесь стоял RemoveBuilding(), а он в базе — ПУСТАЯ ЗАГЛУШКА
	// (game/util.cpp: всё тело закомментировано), поэтому серверный снос
	// стандартных зданий не работал вообще: на месте снесённого оставалось
	// штатное здание, а серверные объекты торчали из его текстур. Теперь
	// задействованы оба пути, и оба нужны — см. шапку game/BuildingRemoval.cpp.
	const CVector vecPos(fX, fY, fZ);

	// 1) запомнить снос: то, что подгрузится ПОЗЖЕ (стриминг), поймает хук
	//    CFileLoader::LoadObjectInstance в game/hooks.cpp;
	CBuildingRemoval::AddRemoval((uint32_t)iModel, vecPos, fRadius);

	// 2) снести то, что УЖЕ стоит в мире.
	CBuildingRemoval::ProcessRemoveBuilding((uint32_t)iModel, vecPos, fRadius);
}
// 0.3.7
void ScrSetPlayerSkin(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	int iPlayerID;
	int iModel;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(iPlayerID);
	bsData.Read(iModel);

	if (IsValidPedModel(iModel))
	{
		if (pPlayerPool->GetLocalPlayerID() == iPlayerID)
		{
			pPlayerPool->GetLocalPlayer()->GetPlayerPed()->SetModelIndex(iModel);
		}
		else
		{
			if (pPlayerPool->GetSlotState(iPlayerID) == true)
			{
				CRemotePlayer* pPlayer = pPlayerPool->GetAt(iPlayerID);
				if (!pPlayer || pPlayer->GetState() == PLAYER_STATE_NONE) return;
				CPlayerPed* pPlayerPed = pPlayer->GetPlayerPed();
				if (!pPlayerPed) return;
				pPlayerPed->SetModelIndex(iModel);
			}
		}
	}
	else
	{
		//if (gui) gui->chat()->addDebugMessage("Warning: SetPlayerSkin %d isn't a valid ped model.", iModel);
	}
}
// 0.3.7
void ScrSetPlayerMapIcon(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteIconID;
	CVector vecPos;
	uint8_t byteType;
	uint32_t dwColor;
	uint8_t byteStyle;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteIconID);
	bsData.Read(vecPos.x);
	bsData.Read(vecPos.y);
	bsData.Read(vecPos.z);
	bsData.Read(byteType);
	bsData.Read(dwColor);
	bsData.Read(byteStyle);

	// ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): разбор «красного пикапа» на /gps.
	// Замер: сервер НЕ шлёт чекпоинт — RPC 107/37/38/39 за весь сеанс
	// 03:59:37–04:06:35 ноль попаданий, а [CP] ни разу не сработал. Вместо
	// цилиндра он ставит иконку на радар (RPC 56 = RPC_ScrSetMapIcon) и снимает её
	// (RPC 144), когда игрок дошёл: 04:04:49.147 set → 04:04:52.469 remove.
	// Печатаем ВСЁ содержимое иконки: если у иконки маршрута свой type/color/style,
	// её можно отличить от иконок магазинов и нарисовать по ней цилиндр в мире.
	Log("[MAPICON] set id=%d pos=%.2f %.2f %.2f type=%d color=%08X style=%d",
		(int)byteIconID, vecPos.x, vecPos.y, vecPos.z,
		(int)byteType, (unsigned int)dwColor, (int)byteStyle);

	// ПРАВКА 14.09.2026 (b192): УБРАН пересчёт id.
	// Было (и в set, и в remove): id 1, 2, 4 и 56 все подменялись на 52 — так писал
	// базовый клиент («fix crash (invalid GTASA map icons)»). Из-за этого четыре
	// РАЗНЫЕ иконки сервера жили в ОДНОМ слоте 52 и постоянно выбивали друг друга.
	// Лог с живого сервера (09:03:48–09:03:49):
	//     set id=2 pos=1481.23 -1749.49 15.45 type=0 style=1   ← иконка /gps (Мэрия)
	//     remove id=1                                          ← снятие ЧУЖОЙ иконки
	//     [CP] маркер иконки снят (handle=131072)              ← умерла иконка id=2
	// Игрок: «он появляется на карте и потом пропадает через пару секунд».
	// Пересчёт при этом ничего не защищал: движок byteIconID вообще не видит — в
	// SetMapIcon он служит только индексом НАШЕГО массива, а в CGame::CreateRadarMarkerIcon
	// уходит только тип (спрайт) и style. Настоящая защита от мусорного id — проверка
	// диапазона перед записью в массив (она в CNetGame::SetMapIcon/DisableMapIcon).
	// Теперь каждая иконка сервера владеет своим слотом, и remove снимает ровно её.

	pNetGame->SetMapIcon(byteIconID, vecPos.x, vecPos.y, vecPos.z, byteType, dwColor, byteStyle);
}
// 0.3.7
void ScrRemovePlayerMapIcon(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteIconID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteIconID);

	Log("[MAPICON] remove id=%d", (int)byteIconID);	// ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026)

	// ПРАВКА 14.09.2026 (b192): пересчёт id убран и здесь — см. разбор в
	// ScrSetPlayerMapIcon выше. Снимаем ровно тот слот, который заняла эта иконка;
	// заодно с блипом снимается и цилиндр маркера (CNetGame::DisableMapIcon).
	pNetGame->DisableMapIcon(byteIconID);
}
// 0.3.7
void ScrShowNameTag(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYERID PlayerID;
	uint8_t byteShowNameTag;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	bsData.Read(byteShowNameTag);

	// b539 (18.11.2026): ВРЕМЕННО — серверный ShowNameTag. В [TAG] такие пропажи
	// не видны (проверка стоит выше лога), в [TAGX] будет видно "tagoff", а здесь —
	// какой именно id сервер гасит.
	Log("[NAMETAG-RPC] id=%d show=%d", (int)PlayerID, (int)byteShowNameTag);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (pPlayerPool->GetSlotState(PlayerID))
	{
		CRemotePlayer* pPlayer = pPlayerPool->GetAt(PlayerID);
		if (pPlayer) {
			pPlayer->m_bShowNameTag = byteShowNameTag;
		}
	}
}
// 0.3.7
void ScrApplyPlayerAnimation(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	char szAnimLib[256];
	char szAnimName[256];
	memset(szAnimLib, 0, sizeof(szAnimLib));
	memset(szAnimName, 0, sizeof(szAnimName));

	PLAYERID PlayerID;
	uint8_t byteLength;
	float fDelta;
	bool bLoop, bLockX, bLockY, bFreeze;
	uint32_t dwTime;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	
	bsData.Read(byteLength);
	bsData.Read(szAnimLib, byteLength);
	szAnimLib[byteLength] = '\0';

	bsData.Read(byteLength);
	bsData.Read(szAnimName, byteLength);
	szAnimName[byteLength] = '\0';

	bsData.Read(fDelta);
	bsData.Read(bLoop);
	bsData.Read(bLockX);
	bsData.Read(bLockY);
	bsData.Read(bFreeze);
	bsData.Read(dwTime);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	CPlayerPed* pPlayerPed = nullptr;

	if (pPlayerPool)
	{
		if (PlayerID == pPlayerPool->GetLocalPlayerID()) {
			pPlayerPed = pPlayerPool->GetLocalPlayer()->GetPlayerPed();
		}
		else {
			if (pPlayerPool->GetSlotState(PlayerID)) {
				pPlayerPed = pPlayerPool->GetAt(PlayerID)->GetPlayerPed();
				pPlayerPool->GetAt(PlayerID)->m_bAppliedAnimation = true;
			}
		}

		if (pPlayerPed) {
			Log("ApplyAnimation: %s:%s", szAnimLib, szAnimName);
			pPlayerPed->ApplyAnimation(szAnimName, szAnimLib, fDelta, bLoop, bLockX, bLockY, bFreeze, dwTime);
		}
	}
}
// 0.3.7
void ScrClearPlayerAnimations(RPCParameters* rpcParams)
{
	return;

	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;
	RakNet::BitStream bsData((unsigned char*)Data, (iBitLength / 8) + 1, false);

	Log("ClearAnimation");

	PLAYERID playerId;
	bsData.Read(playerId);
	RwMatrix mat;

	CPlayerPool * pPlayerPool = NULL;
	CPlayerPed * pPlayerPed = NULL;

	pPlayerPool = pNetGame->GetPlayerPool();

	if (pPlayerPool)
	{
		if (playerId == pPlayerPool->GetLocalPlayerID()) {
			pPlayerPed = pPlayerPool->GetLocalPlayer()->GetPlayerPed();
		}
		else {
			if (pPlayerPool->GetSlotState(playerId)) {
				pPlayerPed = pPlayerPool->GetAt(playerId)->GetPlayerPed();
				pPlayerPool->GetAt(playerId)->m_bAppliedAnimation = false;
			}
		}
		if (pPlayerPed) {
			mat = pPlayerPed->m_pPed->GetMatrix().ToRwMatrix();
			pPlayerPed->m_pPed->SetPosn(mat.pos.x, mat.pos.y, mat.pos.z);
		}
	}
}
// 0.3.7
void ScrSetPlayerHealth(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float fHealth;
	RakNet::BitStream bsData((unsigned char*)Data, (iBitLength / 8) + 1, false);
	bsData.Read(fHealth);

	pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed()->SetHealth(fHealth);
}
// 0.3.7
void ScrGivePlayerWeapon(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	int iWeapon;
	int iAmmo;
	RakNet::BitStream bsData((unsigned char*)Data, (iBitLength / 8) + 1, false);
	bsData.Read(iWeapon);
	bsData.Read(iAmmo);
	pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed()->GiveWeapon(iWeapon, iAmmo);
}
// 0.3.7
void ScrSetPlayerInterior(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteInteriorId;
	RakNet::BitStream bsData((unsigned char*)Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteInteriorId);

	pGame->FindPlayerPed()->m_pPed->SetInterior(byteInteriorId, true);
}
// 0.3.7
extern UI *pUI;
void ScrShowTextDraw(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	Log("ScrShowTextDraw");

	CTextDrawPool* pTextDrawPool = pNetGame->GetTextDrawPool();
	if (pTextDrawPool == nullptr) {
		Log("no textdraw pool");
		return;
	}

	uint16_t wTextDrawID;
	TEXT_DRAW_TRANSMIT textDrawTransmit;
	uint16_t wTextLength;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(wTextDrawID);
	bsData.Read((char*)& textDrawTransmit, sizeof(TEXT_DRAW_TRANSMIT));
	bsData.Read(wTextLength);

	char szText[1024 + 1];

	// b512 (08.11.2026, H1): длина приходит из сети (uint16, до 65535), а буфер
	// 1025 байт. Раньше сюда писали до 64 КБ и ставили терминатор по индексу
	// wTextLength — управляемое сервером переполнение стека. Граница — как у
	// соседнего ScrTextDrawSetString (:956): >= sizeof(szText) — текст отвергаем.
	if (wTextLength < sizeof(szText))
	{
		bsData.Read(szText, wTextLength);
		szText[wTextLength] = 0;
	}
	else
	{
		static int s_nBadTextLen = 0;
		if (s_nBadTextLen < 5)
		{
			s_nBadTextLen++;
			Log("[RPC134] wTextLength %u >= %u — текст отвергнут",
				(unsigned)wTextLength, (unsigned)sizeof(szText));
		}
		szText[0] = 0;
	}

	// rot — вектор поворота модели для стиля 5, он уходит прямо в
	// RwMatrixRotate клона, поэтому обязан быть в логе: без него нечем
	// объяснить ориентацию модели в иконке. c1/c2 — цвета машины.
	Log("TD create id %d: x %.1f y %.1f w %.1f h %.1f style %d sel %d text '%.40s' box %d centered %d left %d right %d lw %.2f lh %.2f lc %08X bc %08X model %d zoom %.2f rot (%.2f,%.2f,%.2f) c1 %d c2 %d",
		wTextDrawID, textDrawTransmit.fX, textDrawTransmit.fY,
		textDrawTransmit.fLineWidth, textDrawTransmit.fLineHeight,
		(int)textDrawTransmit.byteStyle, (int)textDrawTransmit.byteSelectable, szText,
		(int)textDrawTransmit.byteBox, (int)textDrawTransmit.byteCenter,
		(int)textDrawTransmit.byteLeft, (int)textDrawTransmit.byteRight,
		textDrawTransmit.fLetterWidth, textDrawTransmit.fLetterHeight,
		textDrawTransmit.dwLetterColor, textDrawTransmit.dwBoxColor,
		(int)textDrawTransmit.wModelID, textDrawTransmit.fZoom,
		textDrawTransmit.vecRot.x, textDrawTransmit.vecRot.y, textDrawTransmit.vecRot.z,
		(int)textDrawTransmit.wColor1, (int)textDrawTransmit.wColor2);

	pTextDrawPool->New(wTextDrawID, &textDrawTransmit, szText);
}
// 0.3.7
void ScrHideTextDraw(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CTextDrawPool* pTextDrawPool = pNetGame->GetTextDrawPool();
	if (pTextDrawPool == nullptr) return;

	uint16_t wTextDrawID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(wTextDrawID);

	// b229. Здесь было Delete: объект уничтожался вместе с текстурой-снимком, и
	// следующий же RPC 134 (сервер шлёт его тем же залпом, с тем же определением)
	// создавал текстдрав заново — панель инвентаря (45 текстдравов, 40 снимков)
	// перерисовывалась целиком. Игрок описывал это как «моргает, как будто
	// несколько раз открывается, и идёт прогрузка». Теперь скрытие оставляет
	// объект и снимок живыми (CTextDraw::HideByServer).
	pTextDrawPool->Hide(wTextDrawID);
}
// 0.3.7
void ScrTextDrawSetString(RPCParameters * rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CTextDrawPool* pTextDrawPool = pNetGame->GetTextDrawPool();
	if (pTextDrawPool == nullptr) return;

	uint16_t wTextDrawID;
	uint16_t wTextLength;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(wTextDrawID);
	bsData.Read(wTextLength);

	if (wTextLength < 1024)
	{
		char szText[1024 + 1];
		bsData.Read(szText, wTextLength);
		szText[wTextLength] = '\0';

		CTextDraw* pTextDraw = pTextDrawPool->GetAt(wTextDrawID);
		if (pTextDraw) pTextDraw->SetText(szText);
	}

}

void ScrSelectTextDraw(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	bool bEnable = false;
	uint32_t dwColor = 0;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(bEnable);
	bsData.Read(dwColor);

	Log("[SEL] select state from server: enable %d color %08X", (int)bEnable, dwColor);
	pNetGame->GetTextDrawPool()->SetSelectState(bEnable ? true : false, dwColor);
}

// 0.3.7
void ScrSetPlayerAmmo(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;
	
	CLocalPlayer* pLocalPlayer = pNetGame->GetPlayerPool()->GetLocalPlayer();

	uint8_t byteWeapon;
	uint16_t wAmmo;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteWeapon);
	bsData.Read(wAmmo);

	pLocalPlayer->GetPlayerPed()->SetAmmo(byteWeapon, wAmmo);
}
// 0.3.7
void ScrSetVehicleHealth(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	float fHealth;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(fHealth);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (pVehiclePool)
	{
		CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
		if (pVehicle) {
			pVehicle->SetHealth(fHealth);
		}
	}
}
// 0.3.7
void ScrAttachTrailerToVehicle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID TrailerID;
	VEHICLEID VehicleID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(TrailerID);
	bsData.Read(VehicleID);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	CVehicle* pTrailer = pVehiclePool->GetAt(TrailerID);
	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);

	if (pTrailer && pVehicle)
	{
		pVehicle->SetTrailer(pTrailer);
		pVehicle->AttachTrailer();
	}
}
// 0.3.7
void ScrDetachTrailerFromVehicle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	VEHICLEID VehicleID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);

	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (pVehicle)
	{
		pVehicle->DetachTrailer();
		pVehicle->SetTrailer(nullptr);
	}
}
// 0.3.7
void ScrSetObjectPos(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrSetObjectRotation(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrCreateExplosion(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float fX, fY, fZ;
	uint32_t dwType;
	float fRadius;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);
	bsData.Read(dwType);
	bsData.Read(fRadius);

	ScriptCommand(&create_explosion_with_radius, fX, fY, fZ, dwType, fRadius);
}
// 0.3.7
void ScrSetVehicleNumberPlate(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	uint8_t byteLength;
	char szPlateName[32+1];
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(byteLength);
	if (byteLength > 32) return;

	bsData.Read(szPlateName, byteLength);
	szPlateName[byteLength] = '\0';

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (!pVehicle) return;

	pVehicle->SetPlateText(szPlateName);
}

#define SPECTATE_TYPE_NORMAL	1
#define SPECTATE_TYPE_FIXED		2
#define SPECTATE_TYPE_SIDE		3

// 0.3.7
void ScrSpectatePlayer(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYERID PlayerID;
	uint8_t byteMode;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	bsData.Read(byteMode);

	switch (byteMode) 
	{
	case SPECTATE_TYPE_FIXED:
		byteMode = 15;
		break;
	case SPECTATE_TYPE_SIDE:
		byteMode = 14;
		break;
	default:
		byteMode = 4;
	}

	CLocalPlayer* pLocalPlayer = pNetGame->GetPlayerPool()->GetLocalPlayer();
	pLocalPlayer->m_byteSpectateMode = byteMode;
	pLocalPlayer->SpectatePlayer(PlayerID);
}
// 0.3.7
void ScrSpectateVehicle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	uint8_t byteMode;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(byteMode);

	switch (byteMode)
	{
	case SPECTATE_TYPE_FIXED:
		byteMode = 15;
		break;
	case SPECTATE_TYPE_SIDE:
		byteMode = 14;
		break;
	default:
		byteMode = 3;
	}

	CLocalPlayer* pLocalPlayer = pNetGame->GetPlayerPool()->GetLocalPlayer();
	pLocalPlayer->m_byteSpectateMode = byteMode;
	pLocalPlayer->SpectateVehicle(VehicleID);
}
// 0.3.7
void ScrRemoveVehicleComponent(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	VEHICLEID VehicleID;
	uint16_t wComponent;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(wComponent);

	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (!pVehicle) return;

	pVehicle->RemoveComponent(wComponent);
}
// 0.3.7
void ScrAttachObjectToPlayer(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);

	OBJECTID ObjectID;
	PLAYERID PlayerID;
	CVector vecOffset, vecRotation;

	bsData.Read(ObjectID);
	bsData.Read(PlayerID);
	bsData.Read(vecOffset.x);
	bsData.Read(vecOffset.y);
	bsData.Read(vecOffset.z);
	bsData.Read(vecRotation.x);
	bsData.Read(vecRotation.y);
	bsData.Read(vecRotation.z);

	CObjectPool* pObjectPool = pNetGame->GetObjectPool();
	if (!pObjectPool) return;

	CObject* pObject = pObjectPool->GetAt(ObjectID);
	if (!pObject) return;

	pObject->AttachToPlayer(PlayerID, &vecOffset, &vecRotation);
}
// 0.3.7
void ScrSetPlayerWantedLevel(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteWantedLevel;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteWantedLevel);

	if (pGame) pGame->SetWantedLevel(byteWantedLevel);
}
// 0.3.7
void ScrSetPlayerSpecialAction(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteSpecialAction;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteSpecialAction);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	pPlayerPool->GetLocalPlayer()->ApplySpecialAction(byteSpecialAction);
}
// 0.3.7
void ScrEnableStuntBonus(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	bool bEnable;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(bEnable);

	pGame->EnableStuntBonus(bEnable);
}
// 0.3.7
void ScrSetPlayerFightingStyle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYERID PlayerID;
	uint8_t byteStyle;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	bsData.Read(byteStyle);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	CPlayerPed* pPlayerPed = nullptr;

	if (PlayerID == pPlayerPool->GetLocalPlayerID()) {
		pPlayerPed = pPlayerPool->GetLocalPlayer()->GetPlayerPed();
	}
	else {
		CRemotePlayer *pRemotePlayer = pPlayerPool->GetAt(PlayerID);
		if (pRemotePlayer) {
			pPlayerPed = pRemotePlayer->GetPlayerPed();
		}
	}

	if (pPlayerPed) {
		pPlayerPed->SetFightingStyle(byteStyle);
	}
}

void ScrSetPlayerVelocity(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CVector vecVelocity;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(vecVelocity.x);
	bsData.Read(vecVelocity.y);
	bsData.Read(vecVelocity.z);

	CPlayerPed* pPlayerPed = pGame->FindPlayerPed();
	if (!pPlayerPed) return;

	if (pPlayerPed->IsOnGround()) {
		//uint32_t dwState = pPlayerPed->GetStateFlags();
		//pPlayerPed->SetStateFlags(dwState ^ 3);
	}

	pPlayerPed->m_pPed->SetVelocity(vecVelocity);
}
// 0.3.7
void ScrSetVehicleVelocity(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteType;
	CVector vecVelocity;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteType);
	bsData.Read(vecVelocity.x);
	bsData.Read(vecVelocity.y);
	bsData.Read(vecVelocity.z);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	CPlayerPed* pPlayerPed = pGame->FindPlayerPed();
	if (!pPlayerPed) return;

	if (pPlayerPed->IsInVehicle())
	{
        CVehicleGTA* pGtaVehicle = pPlayerPed->GetGtaVehicle();
		VEHICLEID VehicleID = pVehiclePool->FindIDFromGtaPtr(pGtaVehicle);
		CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
		if (!pVehicle) return;

		if (byteType)
		{
			if (byteType == 1)
			{
				pVehicle->m_pVehicle->SetTurnSpeed(vecVelocity);
			}
		}
		else
		{
			pVehicle->m_pVehicle->SetVelocity(vecVelocity);
		}
	}

}
// 0.3.7
void ScrToggleWidescreen(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteToggle;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteToggle);
	//if (gui) gui->chat()->addDebugMessage("Widescreen = %d", byteToggle);
	ScriptCommand(&toggle_widescreen, byteToggle);
}
// 0.3.7
void ScrSetVehicleTireDamageStatus(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	uint8_t byteTireDamageStatus;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(byteTireDamageStatus);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (!pVehicle) return;

	pVehicle->SetTireDamageStatus(byteTireDamageStatus);
}
// 0.3.7
void ScrSetPlayerTeam(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYERID PlayerID;
	uint8_t byteTeam;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	bsData.Read(byteTeam);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
	if (!pLocalPlayer) return;

	if (PlayerID == pPlayerPool->GetLocalPlayerID())
	{
		pLocalPlayer->SetTeam(byteTeam);
	}
	else
	{
		CRemotePlayer* pRemotePlayer = pPlayerPool->GetAt(PlayerID);
		if (pRemotePlayer) {
			pRemotePlayer->SetTeam(byteTeam);
		}
	}
}
// 0.3.7
void ScrSetPlayerName(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYERID PlayerID;
	uint8_t byteLen;
	char szName[28];
	uint8_t byteSuccess;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	bsData.Read(byteLen);
	if (byteLen > MAX_PLAYER_NAME) return;

	bsData.Read(szName, byteLen);
	szName[byteLen] = '\0';
	bsData.Read(byteSuccess);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	if (byteSuccess == 1) {
		pPlayerPool->SetPlayerName(PlayerID, szName);
	}

	if (pPlayerPool->GetLocalPlayerID() == PlayerID) {
		pPlayerPool->SetLocalPlayerName(szName);
	}
}
// 0.3.7
void ScrSetPlayerPos(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CVector vecPos;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(vecPos.x);
	bsData.Read(vecPos.y);
	bsData.Read(vecPos.z);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;
	CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
	if (!pLocalPlayer) return;

    pLocalPlayer->DisableSurf();

    if(pLocalPlayer->GetPlayerPed()->m_pPed->IsInVehicle())
        pLocalPlayer->GetPlayerPed()->RemoveFromVehicleAndPutAt(vecPos.x, vecPos.y, vecPos.z);
    else
        pLocalPlayer->GetPlayerPed()->m_pPed->SetPosn(vecPos.x, vecPos.y, vecPos.z);
}
// 0.3.7
void ScrSetPlayerPosFindZ(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CVector vecPos;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(vecPos.x);
	bsData.Read(vecPos.y);
	bsData.Read(vecPos.z);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
	if (!pLocalPlayer) return;

	vecPos.z = pGame->FindGroundZForCoord(vecPos.x, vecPos.y, vecPos.z) + 1.5f;
    pLocalPlayer->DisableSurf();
	pLocalPlayer->GetPlayerPed()->m_pPed->SetPosn(vecPos.x, vecPos.y, vecPos.z);
}
// 0.3.7
void ScrPutPlayerInVehicle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	uint8_t byteSeatID;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(byteSeatID);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

    CPlayerPed *pPed = pGame->FindPlayerPed();
    if(!pPed)return;

    //if(vehicleid == pPed->GetCurrentSampVehicleID()) return;

    if(pPed->m_pPed->IsInVehicle()) {
        pPed->m_pPed->RemoveFromVehicle();
    }
    CVehicle *pVehicle = pVehiclePool->GetAt(VehicleID);
    if(!pVehicle)return;
    //   DLOG("seatid = %d", vehicleid);
    if(byteSeatID == 0) {
        ScriptCommand(&put_actor_in_car, pPed->m_dwGTAId, pVehicle->m_dwGTAId);
        //	CCarEnterExit::SetPedInCarDirect(pPed->m_pPed, pVehicle->m_pVehicle, 0, true);
    } else {
        byteSeatID --;
        ScriptCommand(&put_actor_in_car2, pPed->m_dwGTAId, pVehicle->m_dwGTAId, byteSeatID);
//		seatid = CCarEnterExit::ComputeTargetDoorToEnterAsPassenger(pVehicle->m_pVehicle, seatid);
//		CCarEnterExit::SetPedInCarDirect(pPed->m_pPed, pVehicle->m_pVehicle, seatid);
    }
}
// 0.3.7
void ScrRemovePlayerFromVehicle(RPCParameters* rpcParams)
{
	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
	if (!pLocalPlayer) return;

	pLocalPlayer->GetPlayerPed()->ExitCurrentVehicle();
}
// 0.3.7
void ScrSetPlayerColor(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	PLAYERID PlayerID;
	uint32_t dwColor;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(PlayerID);
	bsData.Read(dwColor);

	CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
	if (!pPlayerPool) return;

	if (pPlayerPool->GetLocalPlayerID() == PlayerID)
	{
		CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
		if (pLocalPlayer) {
			pLocalPlayer->SetPlayerColor(dwColor);
		}
	}
	else
	{
		CRemotePlayer* pRemotePlayer = pPlayerPool->GetAt(PlayerID);
		if (pRemotePlayer) {
			pRemotePlayer->SetPlayerColor(dwColor);
		}
	}
}
// 0.3.7
void ScrShowGameText(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	char szMsg[256];
	memset(szMsg, 0, sizeof(szMsg));

	int iSize;
	int iTime;
	int iLen;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(iSize);
	bsData.Read(iTime);
	bsData.Read(iLen);

	if (iLen < 0 || iLen > 200) return;

	bsData.Read(szMsg, iLen);
	szMsg[iLen] = '\0';
	pGame->DisplayGameText(szMsg, iTime, iSize);
}
// 0.3.7
void ScrSetVehiclePos(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	float fX;
	float fY;
	float fZ;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (!pVehicle) return;

	pVehicle->m_pVehicle->SetPosn(fX, fY, fZ);
}
// 0.3.7
void ScrSetVehicleZAngle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	float fAngle;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(fAngle);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	CVehicle* pVehicle = pVehiclePool->GetAt(VehicleID);
	if (!pVehicle) return;

	pVehicle->SetZAngle(fAngle);
}
// 0.3.7
void ScrSetVehicleParams(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	uint8_t byteObjective;
	uint8_t byteDoorsLocked;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(byteObjective);
	bsData.Read(byteDoorsLocked);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	pVehiclePool->AssignSpecialParamsToVehicle(VehicleID, byteObjective, byteDoorsLocked);
}
// 0.3.7
void ScrSetPlayerCameraBehindPlayer(RPCParameters* rpcParams)
{
    CCamera::SetBehindPlayer();
}
// 0.3.7
void ScrTogglePlayerControllable(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteControllable;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(byteControllable);

	pGame->FindPlayerPed()->TogglePlayerControllable(byteControllable);
}

void ScrPlayerPlaySound(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	int iSound;
	float fX, fY, fZ;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(iSound);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);

	// sub_100A1B90(pGame->field_0, a2, a3, a4, a5);
}
// 0.3.7
void ScrSetWorldBounds(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float bounds[4];
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(bounds[0]);
	bsData.Read(bounds[1]);
	bsData.Read(bounds[2]);
	bsData.Read(bounds[3]);

	pNetGame->m_pNetSet->fWorldBounds[0] = bounds[0];
	pNetGame->m_pNetSet->fWorldBounds[1] = bounds[1];
	pNetGame->m_pNetSet->fWorldBounds[2] = bounds[2];
	pNetGame->m_pNetSet->fWorldBounds[3] = bounds[3];
}
// 0.3.7
void ScrGivePlayerMoney(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	int iMoney;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(iMoney);

	pGame->AddToLocalMoney(iMoney);
}
// 0.3.7
void ScrSetPlayerFacingAngle(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	float fRotation;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(fRotation);

	pGame->FindPlayerPed()->SetTargetRotation(fRotation);
}
// 0.3.7
void ScrResetPlayerMoney(RPCParameters* rpcParams)
{
	pGame->ResetLocalMoney();
}
// 0.3.7
void ScrResetPlayerWeapons(RPCParameters* rpcParams)
{
	pNetGame->GetPlayerPool()->GetLocalPlayer()->GetPlayerPed()->ClearWeapons();
}
// 0.3.7
void ScrLinkVehicleToInterior(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	VEHICLEID VehicleID;
	uint8_t byteInterior;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(VehicleID);
	bsData.Read(byteInterior);

	CVehiclePool* pVehiclePool = pNetGame->GetVehiclePool();
	if (!pVehiclePool) return;

	pVehiclePool->LinkToInterior(VehicleID, byteInterior);
}
// 0.3.7
void ScrSetPlayerArmour(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	CLocalPlayer* pLocalPlayer = pNetGame->GetPlayerPool()->GetLocalPlayer();

	float fArmour;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(fArmour);
	pLocalPlayer->GetPlayerPed()->SetArmour(fArmour);
}
// 0.3.7
void ScrSetArmedWeapon(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint32_t dwWeapon;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	bsData.Read(dwWeapon);
	if (dwWeapon >= 0 && dwWeapon <= 46) {
		CPlayerPed* pPlayerPed = pGame->FindPlayerPed();
		if (pPlayerPed) {
			pPlayerPed->SetArmedWeapon(dwWeapon, false);
		}
	}
}

#define ATTACH_BONE_SPINE	1
#define ATTACH_BONE_HEAD	2
#define ATTACH_BONE_LUPPER	3
#define ATTACH_BONE_RUPPER	4
#define ATTACH_BONE_LHAND	5
#define ATTACH_BONE_RHAND	6
#define ATTACH_BONE_LTHIGH	7
#define ATTACH_BONE_RTHIGH	8
#define ATTACH_BONE_LFOOT	9
#define ATTACH_BONE_RFOOT	10
#define ATTACH_BONE_RCALF	11
#define ATTACH_BONE_LCALF	12
#define ATTACH_BONE_LFARM	13
#define ATTACH_BONE_RFARM	14
#define ATTACH_BONE_LSHOULDER	15
#define ATTACH_BONE_RSHOULDER	16
#define ATTACH_BONE_NECK	17
#define ATTACH_BONE_JAW		18

int GetInternalBoneIDFromSampID(int sampid)
{
    switch (sampid)
    {
        case ATTACH_BONE_SPINE: // 3 or 2
            return 3;
        case ATTACH_BONE_HEAD: // ?
            return 5;
        case ATTACH_BONE_LUPPER: // left upper arm
            return 22;
        case ATTACH_BONE_RUPPER: // right upper arm
            return 32;
        case ATTACH_BONE_LHAND: // left hand
            return 34;
        case ATTACH_BONE_RHAND: // right hand
            return 24;
        case ATTACH_BONE_LTHIGH: // left thigh
            return 41;
        case ATTACH_BONE_RTHIGH: // right thigh
            return 51;
        case ATTACH_BONE_LFOOT: // left foot
            return 43;
        case ATTACH_BONE_RFOOT: // right foot
            return 53;
        case ATTACH_BONE_RCALF: // right calf
            return 52;
        case ATTACH_BONE_LCALF: // left calf
            return 42;
        case ATTACH_BONE_LFARM: // left forearm
            return 33;
        case ATTACH_BONE_RFARM: // right forearm
            return 23;
        case ATTACH_BONE_LSHOULDER: // left shoulder (claviacle)
            return 31;
        case ATTACH_BONE_RSHOULDER: // right shoulder (claviacle)
            return 21;
        case ATTACH_BONE_NECK: // neck
            return 4;
        case ATTACH_BONE_JAW: // jaw ???
            return 8; // i dont know
    }
    return 0;
}

void ScrSetPlayerAttachedObject(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);

	// ДИАГНОСТИКА (временно, до закрытия предметов на костях): сырые байты пакета.
	// Нужна, чтобы снять раскладку RPC 113 с живого сервера и сверить её с исходником
	// open.mp (Shared/NetCode/object.hpp) — гадать по раскодированным числам нельзя.
	{
		int iBytes = (iBitLength / 8) + 1;
		if (iBytes > 32) iBytes = 32;
		if (iBytes < 0) iBytes = 0;

		char szHex[3 * 32 + 1];
		for (int i = 0; i < iBytes; i++)
		{
			const char* szDigits = "0123456789ABCDEF";
			szHex[i * 3 + 0] = szDigits[(Data[i] >> 4) & 0x0F];
			szHex[i * 3 + 1] = szDigits[Data[i] & 0x0F];
			szHex[i * 3 + 2] = ' ';
		}
		szHex[iBytes * 3] = 0;

		Log("[ATTACH] raw bits=%d: %s", iBitLength, szHex);
	}

	// РАСКЛАДКА RPC 113 — сверена с исходником сервера open.mp
	// (Shared/NetCode/object.hpp, struct SetPlayerAttachedObject :
	//  NetworkPacketBase<113, NetworkPacketType::RPC, OrderingChannel_SyncRPC>):
	//   writeUINT16(PlayerID); writeUINT32(Index); writeBIT(Create);
	//   если Create: 52 байта — model u32, bone u32, offset VEC3, rotation VEC3,
	//                scale VEC3, colour1 u32, colour2 u32
	// Флаг Create — ОДИН БИТ, а не байт. Читая его как uint8_t, мы съедали лишние 7 бит,
	// и весь остаток пакета уезжал: модель, кость, смещение и масштаб приходили мусором,
	// объект не создавался — мешок в руках оставался невидимым.
	PLAYERID PlayerID;
	int iIndex;
	bool bCreate = false;

	bsData.Read(PlayerID);
	bsData.Read(iIndex);
	bsData.Read(bCreate);

	CPlayerPool* pPlayerPool = pNetGame ? pNetGame->GetPlayerPool() : nullptr;
	if (!pPlayerPool) return;

	if (iIndex < 0 || iIndex > 9) return;

	ATTACHED_OBJECT_INFO info;
	memset(&info, 0, sizeof(info));

	if (bCreate)
	{
		int iModelID;
		int iBoneID;
		CVector vecOffset, vecRot, vecScale;
		uint32_t dwColor1, dwColor2;

		bsData.Read(iModelID);
		bsData.Read(iBoneID);
		bsData.Read(vecOffset.x);
		bsData.Read(vecOffset.y);
		bsData.Read(vecOffset.z);
		bsData.Read(vecRot.x);
		bsData.Read(vecRot.y);
		bsData.Read(vecRot.z);
		bsData.Read(vecScale.x);
		bsData.Read(vecScale.y);
		bsData.Read(vecScale.z);
		bsData.Read(dwColor1);
		bsData.Read(dwColor2);

		info.dwModelId	 = (uint32_t)iModelID;
		info.dwBoneId_MP = (uint32_t)iBoneID;
		info.vecOffset	 = vecOffset;
		info.vecRotation = vecRot;
		info.vecScale	 = vecScale;
		info.dwColor[0]	 = dwColor1;
		info.dwColor[1]	 = dwColor2;

		Log("[ATTACH] rpc set player %d (%s) slot %d model %d bone %d -> %d off %.3f %.3f %.3f rot %.2f %.2f %.2f scale %.3f %.3f %.3f col %08X %08X",
			(int)PlayerID, (pPlayerPool->GetLocalPlayerID() == PlayerID) ? "LOCAL" : "remote",
			iIndex, iModelID, iBoneID, GetInternalBoneIDFromSampID(iBoneID),
			vecOffset.x, vecOffset.y, vecOffset.z, vecRot.x, vecRot.y, vecRot.z,
			vecScale.x, vecScale.y, vecScale.z, dwColor1, dwColor2);
	}
	else
	{
		Log("[ATTACH] rpc remove player %d slot %d", (int)PlayerID, iIndex);
	}

	// Предмет вешается на КОСТЬ педа, поэтому нужен сам пед: локальный игрок
	// в m_pPlayers[] не лежит (он в m_pLocalPlayer) — путь через GetAt() для него
	// возвращает nullptr, а вместе с ним молча терялся и предмет.
	CPlayerPed* pPlayerPed = nullptr;
	if (pPlayerPool->GetLocalPlayerID() == PlayerID)
	{
		CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();
		if (pLocalPlayer) pPlayerPed = pLocalPlayer->GetPlayerPed();
	}
	else
	{
		CRemotePlayer* pPlayer = pPlayerPool->GetAt(PlayerID);
		if (pPlayer) pPlayerPed = pPlayer->GetPlayerPed();
	}

	if (!pPlayerPed || !pPlayerPed->m_pPed)
	{
		Log("[ATTACH] player %d slot %d: педа ещё нет, пропуск", (int)PlayerID, iIndex);
		return;
	}

	if (bCreate)
	{
		pPlayerPed->AttachObject(&info, iIndex);
	}
	else
	{
		pPlayerPed->DeattachObject(iIndex);
	}
}
// 0.3.7
void ScrApplyActorAnimation(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrClearActorAnimation(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrSetActorFacingAngle(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrSetActorPos(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrSetActorHealth(RPCParameters* rpcParams)
{

}

void ScrPlayAudioStream(RPCParameters* rpcParams)
{
	unsigned char* Data = reinterpret_cast<unsigned char*>(rpcParams->input);
	int iBitLength = rpcParams->numberOfBitsOfData;

	uint8_t byteUrlLen;
	char szUrl[256];
	float fX, fY, fZ;
	float fRadius;
	uint8_t byteUsePos;
	RakNet::BitStream bsData(Data, (iBitLength / 8) + 1, false);
	memset(szUrl, 0, sizeof(szUrl));

	bsData.Read(byteUrlLen);
	bsData.Read(szUrl, byteUrlLen);
	bsData.Read(fX);
	bsData.Read(fY);
	bsData.Read(fZ);
	bsData.Read(fRadius);
	bsData.Read(byteUsePos);

	if (pAudioStream)
		pAudioStream->Play(szUrl, fX, fY, fZ, fRadius, byteUsePos);
}

void ScrStopAudioStream(RPCParameters* rpcParams)
{
	if (pAudioStream)
		pAudioStream->Stop(false);
		//pAudioStream->Stop(true);
}

void ScrMoveObject(RPCParameters* rpcParams)
{

}
// 0.3.7
void ScrStopObject(RPCParameters* rpcParams)
{

}

void AttachCameraToObject(RPCParameters *rpcParams)
{

}

void RegisterScriptRPCs(RakClientInterface *pRakClient)
{
	Log("Registering script RPC's..");

	// RPC_ScrDisableVehicleCollision
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetMapIcon, ScrSetPlayerMapIcon);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrDisableMapIcon, ScrRemovePlayerMapIcon);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetWeaponAmmo, ScrSetPlayerAmmo);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetGravity, ScrSetGravity);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetVehicleHealth, ScrSetVehicleHealth);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrAttachTrailerToVehicle, ScrAttachTrailerToVehicle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrDetachTrailerFromVehicle, ScrDetachTrailerFromVehicle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrCreateObject, ScrCreateObject);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetObjectPos, ScrSetObjectPos);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetObjectRotation, ScrSetObjectRotation);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrDestroyObject, ScrDestroyObject);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrCreateExplosion, ScrCreateExplosion);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrShowNameTag, ScrShowNameTag);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrMoveObject, ScrMoveObject);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrStopObject, ScrStopObject);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrNumberPlate, ScrSetVehicleNumberPlate);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrTogglePlayerSpectating, ScrTogglePlayerSpectating);
	// RPC_null - unused
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrPlayerSpectatePlayer, ScrSpectatePlayer);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrPlayerSpectateVehicle, ScrSpectateVehicle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrRemoveComponent, ScrRemoveVehicleComponent);
	// RPC_ScrForceClassSelection - useless
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrAttachObjectToPlayer, ScrAttachObjectToPlayer);
	// RPC_ScrInitMenu
	// RPC_ScrShowMenu
	// RPC_ScrHideMenu
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerWantedLevel, ScrSetPlayerWantedLevel);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrShowTextDraw, ScrShowTextDraw);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrHideTextDraw, ScrHideTextDraw);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrTextDrawSetString, ScrTextDrawSetString);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrAddGangZone, ScrAddGangZone);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrRemoveGangZone, ScrGangZoneDestroy);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrFlashGangZone, ScrGangZoneFlash);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrStopFlashGangZone, ScrGangZoneStopFlash);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrApplyPlayerAnimation, ScrApplyPlayerAnimation);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrClearPlayerAnimations, ScrClearPlayerAnimations);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetSpecialAction, ScrSetPlayerSpecialAction);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrEnableStuntBonus, ScrEnableStuntBonus);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetFightingStyle, ScrSetPlayerFightingStyle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerVelocity, ScrSetPlayerVelocity);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetVehicleVelocity, ScrSetVehicleVelocity);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrToggleWidescreen, ScrToggleWidescreen);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetVehicleTireStatus, ScrSetVehicleTireDamageStatus);
	// RPC_150 ???
	// RPC_92 ???
	// RPC_ScrPlayCrimeReport
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetSpawnInfo, ScrSetSpawnInfo);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerTeam, ScrSetPlayerTeam);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerSkin, ScrSetPlayerSkin);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerName, ScrSetPlayerName);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerPos, ScrSetPlayerPos);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerPosFindZ, ScrSetPlayerPosFindZ);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerHealth, ScrSetPlayerHealth);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrPutPlayerInVehicle, ScrPutPlayerInVehicle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrRemovePlayerFromVehicle, ScrRemovePlayerFromVehicle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerColor, ScrSetPlayerColor);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrDisplayGameText, ScrShowGameText);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetInterior, ScrSetPlayerInterior);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetCameraPos, ScrSetCameraPos);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetCameraLookAt, ScrSetCameraLookAt);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetVehiclePos, ScrSetVehiclePos);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetVehicleZAngle, ScrSetVehicleZAngle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrVehicleParams, ScrSetVehicleParams);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetCameraBehindPlayer, ScrSetPlayerCameraBehindPlayer);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrTogglePlayerControllable, ScrTogglePlayerControllable);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrPlaySound, ScrPlayerPlaySound);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetWorldBounds, ScrSetWorldBounds);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrHaveSomeMoney, ScrGivePlayerMoney);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerFacingAngle, ScrSetPlayerFacingAngle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrResetMoney, ScrResetPlayerMoney);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrResetPlayerWeapons, ScrResetPlayerWeapons);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrGivePlayerWeapon, ScrGivePlayerWeapon);
	// RPC_64 - unused
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrLinkVehicle, ScrLinkVehicleToInterior);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerArmour, ScrSetPlayerArmour);
	// RPC_ScrSendDeathMessage
	// RPC_ScrSetShopName
	// RPC_ScrSetPlayerDrunkLevel
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetArmedWeapon, ScrSetArmedWeapon);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetPlayerAttachedObject, ScrSetPlayerAttachedObject);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrPlayAudioStream, ScrPlayAudioStream);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrStopAudioStream, ScrStopAudioStream);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrRemoveBuilding, ScrRemoveBuilding);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrAttachCameraToObject, AttachCameraToObject);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrInterpolateCamera, ScrInterpolateCamera);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ClickTextDraw, ScrSelectTextDraw);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetObjectMaterial, ScrSetObjectMaterial);
	// RPC_ScrObjectNoCameraCol
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrApplyActorAnimation, ScrApplyActorAnimation);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrClearActorAnimations, ScrClearActorAnimation);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetActorFacingAngle, ScrSetActorFacingAngle);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetActorPos, ScrSetActorPos);
	pRakClient->RegisterAsRemoteProcedureCall(&RPC_ScrSetActorHealth, ScrSetActorHealth);
	// RPC_SetPlayerVirtualWorld - 03DL only
}

void UnregisterScriptRPCs(RakClientInterface *pRakClient)
{
	LOGI("Unregistering script RPC's..");

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrSetMapIcon);
	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrDisableMapIcon);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrSetGravity);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrCreateObject);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrTogglePlayerSpectating);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrAddGangZone);
	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrRemoveGangZone);
	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrFlashGangZone);
	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrStopFlashGangZone);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrSetSpawnInfo);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrSetPlayerPos);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrSetCameraPos);
	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrSetCameraLookAt);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrRemoveBuilding);

	pRakClient->UnregisterAsRemoteProcedureCall(&RPC_ScrInterpolateCamera);
}