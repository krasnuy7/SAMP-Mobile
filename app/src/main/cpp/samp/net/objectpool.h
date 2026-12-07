#pragma once

#define INVALID_OBJECT_ID	0xFFFF

class CObjectPool
{
public:
    CObjectPool();
    ~CObjectPool();

    bool New(OBJECTID ObjectID, int iModel, CVector vecPos, CVector vecRot, float fDrawDistance);
    bool Delete(OBJECTID ObjectID);

    void Process();

    // 0.3.7
    CObject* GetAt(OBJECTID ObjectID) {
        if (ObjectID < MAX_OBJECTS && m_bObjectSlotState[ObjectID])
            return m_pObjects[ObjectID];

        return nullptr;
    }

    CObject *GetObjectFromGtaPtr(CEntityGTA *pGtaObject)
    {
        uint16_t x=1;

        while(x!=MAX_OBJECTS)
        {
            if(m_pObjects[x])
                if(pGtaObject == m_pObjects[x]->m_pEntity) return m_pObjects[x];

            x++;
        }

        return 0;
    }

    OBJECTID FindIDFromGtaPtr(CPhysical* pGtaObject);

    CObject* FindObjectFromGtaPtr(CPhysical* pGtaObject);

    void ProcessMaterialText();

    // b341: пометить объект как «нужна генерация материал-текста» (зовёт scriptrpc
    // сразу после SetMaterialText). Повторный вызов для того же id безвреден.
    void MarkMaterialTextDirty(OBJECTID ObjectID);

    int GetCount() { return m_iObjectCount; }

private:
    int			m_iObjectCount;
    bool		m_bObjectSlotState[MAX_OBJECTS];
    CObject*	m_pObjects[MAX_OBJECTS];

    // b341: очередь объектов с несгенерированным материал-текстом. Раньше
    // ProcessMaterialText() каждый кадр сканировал ВЕСЬ пул (MAX_OBJECTS слотов ×
    // 16 материалов у каждого). Теперь SetMaterialText кладёт id сюда, а
    // ProcessMaterialText() разбирает только очередь (обычно пустую).
    OBJECTID	m_anMatTextDirty[MAX_OBJECTS];
    int			m_nMatTextDirty;
    bool		m_abMatTextQueued[MAX_OBJECTS];

    // Индекс «указатель движка → ObjectID» (b308). Причина: [PERFR] в мэрии
    // показал 101–113 мс/с на FindObjectFromGtaPtr — линейный перебор 1000 слотов
    // выполняется на КАЖДЫЙ отрисованный объект КАЖДЫЙ кадр (~570 объектов/кадр).
    // Открытая адресация с обратным сдвигом при удалении: без аллокаций, поэтому
    // даже случайная гонка с рендером даёт лишь безвредный промах (Find* сверяет
    // m_pEntity живого объекта).
    enum { OBJ_INDEX_SIZE = 2048 };	// степень двойки, >= 2*MAX_OBJECTS
    struct ObjIndexEntry {
        CPhysical*	m_pKey;		// nullptr = слот пуст
        OBJECTID	m_nID;
    };
    ObjIndexEntry m_objIndex[OBJ_INDEX_SIZE];

    static uint32_t IndexHash(CPhysical* p) {
        return ((uint32_t)((uintptr_t)p >> 4)) * 2654435761u;
    }
    void IndexAdd(CPhysical* pKey, OBJECTID ObjectID);
    void IndexRemove(CPhysical* pKey);
};