//
// Created by roman on 11/19/2024.
//

#include <dlfcn.h>
#include "CUtil.h"
#include "game/Textures/TextureDatabaseRuntime.h"


uintptr_t CUtil::FindLib(const char* libname)
{
    void* handle = dlopen(libname, RTLD_LAZY);
    if (handle) {
        void* symbol = dlsym(handle, "JNI_OnLoad");
        if (symbol) {
            Dl_info info;
            if (dladdr(symbol, &info) != 0) {
                return reinterpret_cast<uintptr_t>(info.dli_fbase);
            }
        }
        dlclose(handle);
    }

    return 0;
}

RwTexture* CUtil::LoadTextureFromDB(const char* dbname, const char* texture)
{
    TextureDatabaseRuntime* db_handle = TextureDatabaseRuntime::GetDatabase(dbname);
    if(!db_handle)
    {
        Log("Error: Database not found! (%s)", dbname);
        return nullptr;
    }

    TextureDatabaseRuntime::Register(db_handle);

    // b418 (28.10.2026): ПРИНУДИТЕЛЬНАЯ ДОГРУЗКА ЗАПИСИ — приём sampunity.
    // В их libsamp резолвятся ровно две функции движка:
    //   _ZN22TextureDatabaseRuntime8GetEntryEPKcRb   (имя -> номер записи)
    //   _ZN22TextureDatabaseRuntime15LoadFullTextureEj (декодировать запись)
    // Наш прежний путь (GetTexture -> GetRWTexture) грузит по ФЛАГАМ записи:
    // LoadFullTexture зовётся только для класса (flags & 0xF00) == 0x100, иначе
    // LoadInstance + StreamFullTexture. Живой случай 28.10: серверный материал
    // флага (starspangban1_256 из cunte_gas01) давал текстуру с ПУСТЫМ растром —
    // объект рисовался чёрным (а с чужим texdb-кэшем — розовым). Теперь запись
    // декодируется заранее, и GetTexture возвращает уже полную текстуру.
    extern bool g_tdbForceLoad;   // b481: ключ fx.ini tdbforce (по умолчанию 1)
    // b482: догружаем принудительно ТОЛЬКО если готовой текстуры ещё нет
    // (пустой/отсутствующий растр). Раньше LoadFullTexture звалась на КАЖДУЮ
    // установку материала, в том числе для уже загруженных записей — именно это
    // давало порчу заголовка кучи и CHECK в asan_allocator при RPC 84.
    // A/B 31.10: tdbforce=0 — вылетов нет; tdbforce=1 — CHECK.
    bool bNeedForce = true;
    if (g_tdbForceLoad)
    {
        if (RwTexture* t0 = CUtil::GetTexture(texture))
        {
            RwRaster* r0 = RwTextureGetRaster(t0);
            if (r0 && RwRasterGetWidth(r0) > 0 && RwRasterGetHeight(r0) > 0)
                bNeedForce = false;
        }
    }
    if (g_tdbForceLoad && bNeedForce)
    {
        bool bLinked = false;
        unsigned int nEntry = db_handle->GetEntry(texture, bLinked);
        if (nEntry != 0xFFFFFFFFu)
        {
            db_handle->LoadFullTexture(nEntry);   // результат — размер, не нужен
            static int s_nTdbLoadLog = 0;
            if (s_nTdbLoadLog < 60)
            {
                s_nTdbLoadLog++;
                Log("[TDBLOAD] b418: %s/%s entry=%u linked=%d", dbname, texture, nEntry, (int)bLinked);
            }
        }
    }

    auto tex = CUtil::GetTexture(texture);
    if(!tex)
    {
        return nullptr;
    }

    TextureDatabaseRuntime::Unregister(db_handle);

    // ПРИБОР (b302/b304): фильтр админских текстур. На коврах мэрии вдали «гребёнка»
    // и рябь. b304: печатаем каждую текстуру один раз (по растру — у одной текстуры
    // он один и тот же), до 300 штук. filterAddressing по 0x60: младший байт — режим
    // (2 = LINEAR без мипов, 4/6 = с мипами). mips = RwRasterGetNumLevels (1 = мипов
    // нет), fmt — формат растра (0x8000 MIPMAP / 0x1000 AUTOMIPMAP).
    {
        static const void* s_seenRasters[300] = {};
        static int s_nSeen = 0;
        RwRaster* pTexRaster = RwTextureGetRaster(tex);
        if (pTexRaster && s_nSeen < 300) {
            bool bKnown = false;
            for (int i = 0; i < s_nSeen; i++)
                if (s_seenRasters[i] == (const void*)pTexRaster) { bKnown = true; break; }
            if (!bKnown) {
                s_seenRasters[s_nSeen++] = (const void*)pTexRaster;
                const unsigned uFilterAddr = *(const unsigned*)((const char*)tex + 0x60);
                const unsigned uFmt = (unsigned)RwRasterGetFormat(pTexRaster);
                const int nLevels = RwRasterGetNumLevels ? (int)RwRasterGetNumLevels(pTexRaster) : -1;
                Log("[MATTEX] %s/%s mode=%u addr=%u/%u %dx%d bpp=%d mips=%d fmt=%04X%s%s",
                    dbname, texture, uFilterAddr & 0xFFu,
                    (uFilterAddr >> 8) & 0xFu, (uFilterAddr >> 12) & 0xFu,
                    (int)RwRasterGetWidth(pTexRaster), (int)RwRasterGetHeight(pTexRaster),
                    (int)RwRasterGetDepth(pTexRaster), nLevels, uFmt,
                    (uFmt & rwRASTERFORMATMIPMAP) ? " MIP" : "",
                    (uFmt & rwRASTERFORMATAUTOMIPMAP) ? " AUTO" : "");
            }
        }
    }

    // ФИКС b305 «гребёнка» на коврах мэрии: у всех админских текстур ЕСТЬ
    // полная мип-цепочка (прибор b304: p_floor4 64x64 mips=7, mp_furn_floor
    // 256x256 mips=9, у всех fmt ...MIP), но фильтр стоит 2 (LINEAR — без
    // мипов), и на дальнем полу GPU берёт полный размер → рябь и «гребёнка».
    // Ставим 6 (rwFILTERLINEARMIPLINEAR, трилинейный) — движок начнёт брать
    // уменьшенные копии. Трогаем ТОЛЬКО текстуры с мипами.
    if (tex)
    {
        RwRaster* pMipRaster = RwTextureGetRaster(tex);
        const int nMipLevels = (RwRasterGetNumLevels && pMipRaster)
            ? (int)RwRasterGetNumLevels(pMipRaster) : 1;
        if (pMipRaster && nMipLevels > 1)
        {
            unsigned* pFilterAddr = (unsigned*)((char*)tex + 0x60);
            if ((*pFilterAddr & 0xFFu) == 2u)
            {
                *pFilterAddr = (*pFilterAddr & ~0xFFu) | 6u;
                static int s_nMipFixLogged = 0;
                if (s_nMipFixLogged < 5) {
                    s_nMipFixLogged++;
                    Log("[MIPFIX] %s/%s мипов %d, фильтр 2 -> 6", dbname, texture, nMipLevels);
                }
            }
        }
    }

    return tex;
}

RwTexture* CUtil::GetTexture(const char* name)
{
    auto tex = TextureDatabaseRuntime::GetTexture(name);
    if (!tex)
    {
        //tex = CUtil::LoadTextureFromDB("gta3", "ahoodfence2");
        return nullptr;
    }
    ++tex->refCount;

    return tex;
}

void __fastcall CUtil::TransformPoint(RwV3d &result, const CSimpleTransform &t, const RwV3d &v)
{
    float cos_heading = cosf(t.m_fHeading);
    float sin_heading = sinf(t.m_fHeading);

    result = {
            t.m_vPosn.x + cos_heading * v.x - sin_heading * v.y,
            t.m_vPosn.y + sin_heading * v.x + cos_heading * v.y,
            v.z + t.m_vPosn.z
    };
}

float CUtil::GetDistanceBetween3DPoints(const RwV3d f, const RwV3d s)
{
    return sqrt(pow(s.x - f.x, 2) + pow(s.y - f.y, 2) + pow(s.z - f.z, 2));
}