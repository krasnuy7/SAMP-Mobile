#pragma once

#include "../game/Core/Quaternion.h"
#include "game/Entity/CPhysical.h"

#define MATERIAL_TYPE_MATERIAL	1
#define MATERIAL_TYPE_TEXT		2

class CObject
{
public:
	CObject(int iModel, CVector vecPos, CVector vecRot, float fDrawDistance, uint8_t unk);
	virtual ~CObject();

	void Process(float fElapsedTime);

	void SetRotation(CVector *vecRotation);
	void GetRotation(float* pfX, float* pfY, float* pfZ);
	void RotateMatrix(CVector vecRot);
	void ApplyMoveSpeed();
	float DistanceRemaining(RwMatrix* matPos);

	int GetModel() { return m_iModel; }

	void SetMaterial(int iModel, int iIndex, char* txdname, char* texturename, uint32_t dwColor);
	void SetMaterialText(int iIndex, char* text, int materialSize, char* fontname, int fontSize, bool bold,
		uint32_t dwFontColor, uint32_t dwBackColor, int textAlignment);

	void MoveTo(float fX, float fY, float fZ, float fSpeed, float fRotX, float fRotY, float fRotZ);
	void StopMoving();

	void SetAttachedObject(uint16_t ObjectID, CVector* vecPos, CVector* vecRot, bool bSyncRotation);
	void SetAttachedVehicle(uint16_t VehicleID, CVector* vecPos, CVector* vecRot);

	void AttachToPlayer(uint16_t playerId, CVector* vecOffset, CVector* vecRotation, int iIndex = -1);

	void AttachToVehicle(CVehicle* pVehicle);
	void AttachToObject(CObject* pObject);

	void ProcessMaterialText();
	// b341: есть ли слот, которому ещё нужна генерация (текст задан, текстуры
	// нет). По нему очередь пула решает, держать ли объект на следующий кадр.
	bool NeedsMaterialText();

	bool AttachedToMovingEntity();

    void SetPos(float x, float y, float z);

	// Отложенное создание (b300): конструктор не грузит модель в игровом кадре.
	// Достройка — FinishCreateIfReady() из CObjectPool::Process (≤8 объектов/кадр).
	bool IsPendingCreate() { return m_bPendingCreate; }
	bool FinishCreateIfReady();
	// b484: почему объект всё ещё ждёт (для прибора [OBJWAIT]).
	// 0 — не ждёт; 1 — модель вне диапазона; 2 — модель не загружена;
	// 3 — model-info/rwObject нет; 4 — нет коллизии; 9 — прочее.
	int  GetPendingReason();

	// b421: «жив ли объект». В пуле уже дважды видели битый указатель (битый
	// vptr при delete и мусорный m_iModel в Process) — оба раза вылет GameThread.
	// Проверка: адрес из кучи, vptr из libsamp/libGame, магия цела, модель в
	// диапазоне. Не прошло — слот бросаем с логом [OBJBAD], а не падаем.
	bool LooksValid() const;
	// b425: восстановление затёртого vptr (магия и модель целы — объект наш).
	bool RepairVptr();
	int  GetObjectID() const { return m_nObjectID; }
	void SetObjectID(int id) { m_nObjectID = id; }
	uint32_t GetMagic() const { return m_dwMagic; }

	/* attach */
	uint16_t	m_AttachedVehicleID;
	uint16_t	m_AttachedObjectID;
	uint16_t	m_AttachedPlayerID;
	int			m_iAttachedIndex;
	CVector		m_vecAttachedPos;
	CVector		m_vecAttachedRot;
	bool		m_bSyncRotation;

	int	m_MaterialTextIndex;
	uintptr_t	m_MaterialTexture[16];
	uint32_t	m_dwMaterialColor[16];
	uintptr_t	m_MaterialTextTexture[16];
	int			m_iMaterialType[16];
	// b324: попытки генерации текстуры материал-текста. Генерация = рендер в
	// текстуру; при неудаче нельзя повторять её каждый кадр бесконечно.
	int			m_iMaterialTextAttempts[16];
	bool		m_bHasMaterial;
	bool		m_bHasMaterialText;
	/* materialText */
	char* m_szMaterialText[16];
	int			m_iMaterialSize[16];
	int			m_iMaterialFontSize[16];
	uint32_t	m_dwMaterialFontColor[16];
	uint32_t	m_dwMaterialBackColor[16];
	int			m_iMaterialTextAlign[16];
	// b483: имя текстуры материала, которую НЕ удалось загрузить в момент
	// SetMaterial (texdb/модель ещё стримятся). Повторяем раз в ~1 с в Process;
	// иначе слот остаётся пустым навсегда — «синие»/недорисованные объекты
	// в первой сцене после входа.
	char*		m_szPendingTex[16];
	int			m_nPendingTexFrame;

	bool		m_bAttachedToPed;
	bool		m_bForceRender;

    CPhysical		*m_pEntity;
    uint8_t		m_byteMoving;
    uint32_t		m_dwGTAId;

	// отложенное создание (b300)
	bool		m_bPendingCreate;
	int			m_nPendingStartFrame;
	uint32_t	m_nLastRequestFrame;
	CVector		m_vecPos;

	// b315: серверная дистанция отрисовки ЭТОГО объекта (RPC 44), 0 = не задана.
	// Применяется пер-объектно хуком SetupMapEntityVisibility (hooks.cpp):
	// дистанция у модели ОБЩАЯ, а нужно каждому объекту свою.
	float		m_fObjectDD;

	void InstantRotate(float x, float y, float z);

private:
	RwMatrix	m_Matrix;
	CVector		m_vecRotation;
	int			m_iModel;
	uint32_t	m_dwMagic;      // b421: 0x0B420B42 у живого объекта
	int32_t		m_nObjectID;    // b421: id в пуле (для логов)

    float		m_fMoveSpeed;
	bool		m_bNeedRotate;
	RwMatrix	m_matTarget;
	CQuaternion m_quatStart;
	CQuaternion m_quatTarget;
	CVector		m_vecRotationTarget;
	CVector		m_vecSubRotationTarget;
	float		m_fDistanceToTargetPoint;
	uint32_t	m_dwMoveTick;

	void		FinishCreate();

};