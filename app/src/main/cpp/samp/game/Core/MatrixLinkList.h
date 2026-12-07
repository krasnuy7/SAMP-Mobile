#pragma once

#include "MatrixLink.h"
#include "../common.h"

class CMatrixLinkList {
public:
    CMatrixLinkList();

public:
    CMatrixLink  m_head;
    CMatrixLink  m_tail;
    CMatrixLink  m_allocatedListHead;
    CMatrixLink  m_allocatedListTail;
    CMatrixLink  m_freeListHead;
    CMatrixLink  m_freeListTail;
    CMatrixLink* m_pObjects;

public:
    static void InjectHooks();

public:
    void            Init(int32 count);
    void            Shutdown();
    CMatrixLink*    AddToList1();
    CMatrixLink*    AddToList2();
    void            MoveToList1(CMatrixLink* mat);
    void            MoveToList2(CMatrixLink* mat);
    void            MoveToFreeList(CMatrixLink* mat);
    int32           GetNumFree();
    int32           GetNumUsed1();
    int32           GetNumUsed2();

public:
    inline bool IsFull() { return m_freeListHead.m_pNext == &m_freeListTail; }
    inline CMatrixLink* GetOldestLink() { return m_tail.m_pPrev; }
};

VALIDATE_SIZE(CMatrixLinkList, (VER_x32 ? 0x1FC : 0x278));

extern uintptr_t g_libGTASA;

// b298 (05.10.2026, восстановлено): список матриц ОДИН — движковый. Он лежит
// ИНЛАЙНОМ в libGame.so по g_libGTASA + 0xA01668 (CMatrixLinkList::Init @0x4AC048
// зовётся нашим хуком CPlaceable_InitMatrixArray_hook, hooks.cpp:2804, 10000 звеньев).
// Свой объект в BSS никто не инициализировал (CPlaceable::InitMatrixArray мёртв) —
// движок наполнял свой список, а наш C++ читал нулевой и падал [0+0x58] при стрельбе
// (bullet lag-comp → CPlaceable::GetMatrix → AllocateMatrix → MoveToList1(nullptr)).
// НЕ заводить свой пул снова — только через этот макрос.
#define gMatrixList (*(CMatrixLinkList*)(g_libGTASA + 0xA01668))
