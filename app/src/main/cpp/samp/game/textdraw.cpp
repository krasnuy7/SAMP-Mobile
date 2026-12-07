#include "../main.h"
#include "game.h"
#include "util.h"
#include "sprite2d.h"
#include "RW/RenderWare.h"
#include "../gui/gui.h"
#include <map>
#include <string>

extern UI* pUI;
extern CSnapShotHelper* pSnapShotHelper;

extern uintptr_t TextDrawTexture[];
extern bool bTextDrawTextureOwned[];
extern bool bTextDrawTextureSlotState[];

// Множитель размеров textdraw на мобилке (см. DrawDefault/DrawTextured).
// Был 1.7 — текст/боксы в 1.7 раза крупнее PC-пропорций, пользователь
// просил «как у других клиентов = как на PC». Ставим 1.0 (чистый PC-рендер).
// Если текст окажется мелким на телефоне — поднимаем ступенями (1.2-1.4).
static const float kMobileTDScale = 1.0f;

// 0.3.7
CTextDraw::CTextDraw(TEXT_DRAW_TRANSMIT* pTextDrawTransmit, const char* szText)
{
    memset(&m_TextDrawData, 0, sizeof(TEXT_DRAW_DATA));

    m_TextDrawData.fLetterWidth = pTextDrawTransmit->fLetterWidth;
    m_TextDrawData.fLetterHeight = pTextDrawTransmit->fLetterHeight;

    m_TextDrawData.dwLetterColor = pTextDrawTransmit->dwLetterColor;
    m_TextDrawData.byteUnk12 = 0;
    m_TextDrawData.byteCentered = pTextDrawTransmit->byteCenter;
    m_TextDrawData.byteBox = pTextDrawTransmit->byteBox;

    m_TextDrawData.fLineWidth = pTextDrawTransmit->fLineWidth;
    m_TextDrawData.fLineHeight = pTextDrawTransmit->fLineHeight;

    m_TextDrawData.dwBoxColor = pTextDrawTransmit->dwBoxColor;
    m_TextDrawData.byteProportional = pTextDrawTransmit->byteProportional;
    m_TextDrawData.dwBackgroundColor = pTextDrawTransmit->dwBackgroundColor;
    m_TextDrawData.byteShadow = pTextDrawTransmit->byteShadow;
    m_TextDrawData.byteOutline = pTextDrawTransmit->byteOutline;
    m_TextDrawData.byteAlignLeft = pTextDrawTransmit->byteLeft;
    m_TextDrawData.byteAlignRight = pTextDrawTransmit->byteRight;
    m_TextDrawData.dwStyle = pTextDrawTransmit->byteStyle;

    m_TextDrawData.fX = pTextDrawTransmit->fX;
    m_TextDrawData.fY = pTextDrawTransmit->fY;

    m_TextDrawData.dwParam1 = 0xFFFFFFFF;
    m_TextDrawData.dwParam2 = 0xFFFFFFFF;
    m_TextDrawData.byteSelectable = pTextDrawTransmit->byteSelectable;
    m_TextDrawData.wModelID = pTextDrawTransmit->wModelID;
    m_TextDrawData.vecRot.x = pTextDrawTransmit->vecRot.x;
    m_TextDrawData.vecRot.y = pTextDrawTransmit->vecRot.y;
    m_TextDrawData.vecRot.z = pTextDrawTransmit->vecRot.z;
    m_TextDrawData.fZoom = pTextDrawTransmit->fZoom;
    m_TextDrawData.wColor1 = pTextDrawTransmit->wColor1;
    m_TextDrawData.wColor2 = pTextDrawTransmit->wColor2;
    m_TextDrawData.bHasKeyCode = false;
    m_TextDrawData.iTextureSlot = -1;
    SetText(szText);

    if (m_TextDrawData.dwStyle == 4) {
        m_TextDrawData.iTextureSlot = GetFreeTextDrawTextureSlot();
        LoadTexture();
    }

    m_TextDrawData.bHasRectArea = false;
    m_rectArea.left = 0.0f;
    m_rectArea.right = 0.0f;
    m_rectArea.top = 0.0f;
    m_rectArea.bottom = 0.0f;
    m_bHovered = false;
    m_dwHoverColor = 0;

    // b229. Определение от сервера храним как есть — по нему пул понимает, что
    // повторный показ это ТОТ ЖЕ текстдрав, и не пересоздаёт объект со снимком.
    memcpy(&m_Transmit, pTextDrawTransmit, sizeof(TEXT_DRAW_TRANSMIT));

    m_bHiddenByServer = false;
    m_dwHiddenTick = 0;
    m_dwSnapAttempts = 0;
    m_dwLastSnapFrame = 0;
    m_dwLastTexRetry = 0;
    m_dwTexRetryCount = 0;
}
// 0.3.7
CTextDraw::~CTextDraw()
{
    // DestroyTextDrawTexture сам уничтожает текстуру и обнуляет слот — второй
    // RwTextureDestroy здесь был двойным освобождением (порча кучи при
    // пересоздании слотов инвентаря: сервер шлёт TD заново → слоты «плыли»).
    DestroyTextDrawTexture(m_TextDrawData.iTextureSlot);
}

uintptr_t LoadFromTxdSlot(const char* szSlot, const char* szTexture)
{
    RwTexture* tex = 0;
    if (strncmp(szSlot, "none", 5u))
    {
        /*uintptr_t v10 = ((int (*)(const char*))(g_libGTASA + 0x55BB85))(szSlot);
        CallFunction<void>(g_libGTASA + 0x55BD6C + 1);
        CallFunction<void>(g_libGTASA + 0x55BD6C + 1, v10, 0);
        tex = CallFunction<RwTexture*>(g_libGTASA + 0x1B2558 + 1, szTexture, 0);
        CallFunction<void>(g_libGTASA + 0x55BDA8 + 1);*/
    }

    static char *texdb[8] = { "samp", "mobile", "txd", "menu", "gta3", "gta_int", "player", "playerhi" };
    bool FindedLibrary = false;
    for (int i = 0; i < 8; i++)
    {
        if (!strcmp(texdb[i], szSlot))
        {
            FindedLibrary = true;
            break;
        }
    }

    if (FindedLibrary == false)
    {
        if(!tex) tex = (RwTexture*)LoadTexture(szTexture);
    }

    if(!tex) tex = (RwTexture*)LoadTexture(std::string(std::string(szTexture) + "_" + szSlot).c_str());
    if(!tex) tex = (RwTexture*)LoadTexture(std::string(std::string(szSlot) + "_" + szTexture).c_str());
    if(!tex) tex = (RwTexture*)LoadTexture(szTexture);
    if(!tex)
    {
        std::string str = szTexture;
        std::transform(str.begin(), str.end(), str.begin(), ::tolower);
        tex = (RwTexture*)LoadTexture(str.c_str());
    }
    if(!tex)
    {
        std::string str = szTexture;
        std::transform(str.begin(), str.end(), str.begin(), ::toupper);
        tex = (RwTexture*)LoadTexture(std::string(str + "_" + szSlot).c_str());
    }

    if(!tex)
    {
        tex = (RwTexture*)CUtil::LoadTextureFromDB(szSlot, szTexture);
    }

   Log("%s loaded from %s", szTexture, szSlot);
    return (uintptr_t)tex;
}

void CTextDraw::Draw()
{
    if (m_TextDrawData.iTextureSlot != -1) {
        return DrawTextured();
    }

    if (m_TextDrawData.dwStyle == 4) {
        return DrawTextured();
    }

    // Стиль 5 (превью-модель) до готовности снимка не рисует ничего — как в PC
    // 0.3.7, где DrawModel выходит по !m_bHasModel.
    // Стиль же 3 в SA-MP — это ШРИФТ (стили 0..3 = шрифты, 4 = спрайт, 5 =
    // превью-модель), поэтому «моделью» он считается только когда сервер реально
    // прислал модель (wModelID != 0). Раньше стиль 3 глушился целиком — вместе с
    // ним пропадал серверный HUD-текст ('~y~36' — деньги, '100', '_').
    if (m_TextDrawData.dwStyle == 5
        || (m_TextDrawData.dwStyle == 3 && m_TextDrawData.wModelID != 0)) {
        return;
    }

    return DrawDefault();
}

void CTextDraw::DrawDefault()
{
    if (!m_szText || !strlen(m_szText)) return;

    // ФОРС КАПСА для текстовых текстдравов (стили 0..3).
    //
    // Сервер шлёт подписи инвентаря строчными — проверено дампом сырого дро
    // ([TD] text='trade', 'exit', 'inventory', ник 'Denis_Big'). Клиент-эталон
    // на этом же сервере показывает их КАПСОМ, причём капсит и ник, чего сервер
    // не слал, — то есть трансформацию делает клиент, а не сервер. Решение
    // пользователя (12.09.2026): совпасть с эталоном. Это осознанное отступление
    // от правила №1 «рендер строго по серверу» — на сервере, где текст задуман
    // строчным, он тоже станет капсом.
    //
    // m_szText НЕ трогаем намеренно:
    //   - для стиля 4 (спрайт) в нём лежит имя текстуры ('ld_spac:white'),
    //     и капс сломал бы её загрузку (см. LoadFromTxdSlot — там свои tolower/
    //     toupper как раз для перебора вариантов имени);
    //   - в логе [TD] должно остаться видно, что РЕАЛЬНО прислал сервер, иначе
    //     теряется единственный источник правды о данных сервера.
    // Капсим только локальную копию, которую отдаём в отрисовку и в замер ширины.
    //
    // Цветовые коды вида ~y~ внутри текста пропускаем: '~y~' после капса стал бы
    // '~Y~' и цвет сломался бы. Поэтому символы между парными '~' копируем как есть.
    char szUpper[801];
    {
        size_t n = strlen(m_szText);
        if (n > sizeof(szUpper) - 1) n = sizeof(szUpper) - 1;

        bool bInColorCode = false;
        for (size_t i = 0; i < n; ++i) {
            char c = m_szText[i];
            if (c == '~') {
                bInColorCode = !bInColorCode;
                szUpper[i] = c;
            } else {
                szUpper[i] = bInColorCode ? c : (char)::toupper((unsigned char)c);
            }
        }
        szUpper[n] = '\0';
    }

    //CFont::AsciiToGxtChar(m_szText, m_gxtString);
    int iScreenWidth = RsGlobal->maximumWidth;
    int iScreenHeight = RsGlobal->maximumHeight;
    float fHorizHudScale = 1.0f / 640.0f;
    float fVertHudScale = 1.0f / 448.0f;

    float fScaleY = (float)iScreenHeight * fVertHudScale * m_TextDrawData.fLetterHeight * 0.5f;
    float fScaleX = (float)iScreenWidth * fHorizHudScale * m_TextDrawData.fLetterWidth;

    // Мобильный масштаб: сервер рисует под PC-ландшафт (640x448); на портретном
    // телефоне те же юниты в ~2-3 раза мельче, текст нечитаем. Умножаем только
    // РАЗМЕРЫ (шрифт, боксы, зоны кликов) — позиции серверной раскладки не трогаем.
    fScaleX *= kMobileTDScale;
    fScaleY *= kMobileTDScale;

    CFont::SetScale(fScaleX, fScaleY);

    // Движковый CFont::SetColor (0x5D7E54, проверено дизасмом: ldr w10,[x0];
    // str w10,[x8]; ldrb w9,[x0,#3]; strb w9,[x8,#3]) копирует 4 байта цвета
    // КАК ЕСТЬ и берёт альфу по смещению 3, а поля CRGBA в памяти идут r,g,b,a.
    // Серверное значение раскладывается ровно в этом порядке: младший байт = r,
    // затем g, b, старший = a. Поэтому цвет подаётся в движок БЕЗ конвертации.
    // Проверено по эталону screen11.png (лагерь SAMP Unity на этом же сервере):
    // серверный FF52BA00 отрисован как (0,186,82) — то есть r=0x00, g=0xBA, b=0x52.
    uint32_t dwLetterColor = m_TextDrawData.dwLetterColor;
    if (m_bHovered) {
        dwLetterColor = m_dwHoverColor | 0xFF000000; // старший байт = альфа, форсим непрозрачность
    }
    CFont::SetColor(&dwLetterColor);

    CFont::SetJustify(0);

    if (m_TextDrawData.byteAlignRight) CFont::SetOrientation(2);
    else if (m_TextDrawData.byteCentered) CFont::SetOrientation(0);
    else CFont::SetOrientation(1);

    float fLineWidth = iScreenWidth * m_TextDrawData.fLineWidth * fHorizHudScale * kMobileTDScale;
    CFont::SetWrapX(fLineWidth);

    float fLineHeight = iScreenWidth * m_TextDrawData.fLineHeight * fHorizHudScale * kMobileTDScale;
    CFont::SetCentreSize(fLineHeight);

    // PC 0.3.7 R5: Font_UseBox(m_TextDrawData.byteBox, 0) — только серверный
    // byteBox, никакого форса по стилю (проверено по декомпиляции R5).
    CFont::SetBackground(m_TextDrawData.byteBox, 0);
    // Бокс и цвет подложки — тот же порядок байт, что и у текста (r,g,b,a),
    // движок (CFont::SetBackgroundColor 0x5D8210, SetDropColor 0x5D8148) ждёт
    // их как есть. Конвертация не нужна.
    CFont::SetBackgroundColor(&m_TextDrawData.dwBoxColor);
    CFont::SetProportional(m_TextDrawData.byteProportional);
    CFont::SetDropColor(&m_TextDrawData.dwBackgroundColor);

    if (m_TextDrawData.byteOutline) {
        CFont::SetEdge(m_TextDrawData.byteOutline);
    }
    else {
        //CFont::SetEdge(m_TextDrawData.byteShadow);
        CFont::SetDropShadowPosition(m_TextDrawData.byteShadow);
    }

    CFont::SetFontStyle(m_TextDrawData.dwStyle);

    if (m_TextDrawData.bHasKeyCode) {
        //  CMessages_InsertPlayerControlKeysInString(m_szString);
    }

    float fUseY = iScreenHeight - ((448.0 - m_TextDrawData.fY) * (iScreenHeight * fVertHudScale));
    float fUseX = iScreenWidth - ((640.0 - m_TextDrawData.fX) * (iScreenWidth * fHorizHudScale));
    // Печатаем капс-копию (см. блок про форс капса в начале DrawDefault).
    CFont::PrintString(fUseX, fUseY, szUpper);

    CFont::SetEdge(0);

    // Ширина зоны клика = ширине фактически нарисованной строки: движковый
    // GetStringWidth (0x5d788c из dynsym libGame.so) меряет глифы в текущем
    // масштабе шрифта. Серверные стрелки <<< / >>> имеют lineWidth 270/385 при
    // тексте из 3 символов - rect по lineWidth был в 5-10 раз шире видимого
    // текста, его центр уезжал вправо, и клик по стрелке доставался кнопкам
    // trade/exit (их центры ближе). Не меньше высоты кнопки - чтобы зона
    // оставалась посильной для пальца; не больше lineWidth (WrapX переносит
    // длинные строки).
    // Меряем ту же строку, что и печатаем (капс-копию): у пропорционального
    // шрифта строчные и заглавные глифы разной ширины, и зона клика разъехалась
    // бы с нарисованным текстом.
    uint16_t gxtWidth[801];
    CFont::AsciiToGxtChar(szUpper, gxtWidth);
    float fTextWidth = ((float(*)(uint16_t*, uint8_t, uint8_t))(g_libGTASA + 0x5d788c))(gxtWidth, 1, 0);
    if (fTextWidth < 1.0f) fTextWidth = fLineWidth;
    if (fTextWidth > fLineWidth) fTextWidth = fLineWidth;
    if (fTextWidth < fLineHeight) fTextWidth = fLineHeight;

    // Текст рисуется ВВЕРХ от fUseY (на высоту шрифта), поэтому зона клика
    // fUseY..fUseY+fLineHeight была НИЖЕ видимой кнопки - палец попадал в слоты.
    // Расширяем зону и вверх, и вниз от точки привязки.
    if (m_TextDrawData.byteAlignRight)
    {
        m_rectArea.left = fUseX - fTextWidth;
        m_rectArea.right = fUseX;
        m_rectArea.bottom = fUseY - fLineHeight;
        m_rectArea.top = fUseY + fLineHeight;
    }
    else if (m_TextDrawData.byteCentered)
    {
        m_rectArea.left = fUseX - (fTextWidth * 0.5f);
        m_rectArea.right = m_rectArea.left + fTextWidth;
        m_rectArea.bottom = fUseY - fLineHeight;
        m_rectArea.top = fUseY + fLineHeight;
    }
    else
    {
        m_rectArea.left = fUseX;
        m_rectArea.right = fUseX + fTextWidth;
        m_rectArea.bottom = fUseY - fLineHeight;
        m_rectArea.top = fUseY + fLineHeight;
    }
    m_TextDrawData.bHasRectArea = true;
}

// ================= ЗАМЕР b201 — ЧТО ВИДНО НА ЭКРАНЕ =================
// До сих пор ВСЕ приборы мерили КАДР снимка (что снято движком), а не ЭКРАН
// (что реально видит игрок). Отсюда и тупик: числа кадра идеальные, а игрок
// говорит «картинки нет». Здесь запоминаются два прямоугольника стиля 5 —
// с НАШЕЙ текстурой (её строит только пед-путь, MakeIconTextureFromFrame) и с
// движковой (предмет), — а затем читается сам ЭКРАН в этих прямоугольниках.
// Одно чтение даёт ответ, которого не даёт ни один лог: нарисовано ли превью.
static CRect g_probeOurRect;      // стиль 5, модель-пед  → наша текстура
static bool  g_probeOurValid = false;
static CRect g_probeEngRect;      // стиль 5, предмет     → текстура движка
static bool  g_probeEngValid = false;

static void ProbeScreenRect(const char* szTag, const CRect& r, bool bAscii)
{
    if (!g_libGTASA) return;
    const int nScreenH = (int)RsGlobal->maximumHeight;
    const int w = (int)(r.right - r.left);
    const int h = (int)(r.top - r.bottom);
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048)
    {
        Log("[SCREEN] %s: пропуск прямоугольника (w=%d h=%d)", szTag, w, h);
        return;
    }
    // r.bottom — МЕНЬШЕЕ Y, то есть ВЕРХНЯЯ кромка на экране (у SA-MP Y растёт
    // вниз), r.top — нижняя. У GL начало отсчёта снизу, поэтому нижняя кромка
    // переводится как экранная высота минус её Y.
    int yGl = nScreenH - (int)r.top;
    if (yGl < 0) yGl = 0;
    if (yGl + h > nScreenH) yGl = nScreenH - h;

    typedef void (*EmuReadPixels_t)(int, int, int, int, unsigned, unsigned, void*);
    const EmuReadPixels_t emuReadPixels = (EmuReadPixels_t)(g_libGTASA + 0x7337dc);

    unsigned char* px = (unsigned char*)calloc((size_t)w * (size_t)h * 4, 1);
    if (!px) { Log("[SCREEN] %s: нет памяти", szTag); return; }
    emuReadPixels((int)r.left, yGl, w, h, 0x1908 /*GL_RGBA*/, 0x1401 /*GL_UNSIGNED_BYTE*/, px);

    const unsigned char* pC = px;   // угол прочитанного блока
    const unsigned nBgLuma = (unsigned)(pC[0] + pC[1] + pC[2]) / 3u;
    unsigned long long sum = 0;
    unsigned nMax = 0, nBright = 0;
    const size_t nTot = (size_t)w * (size_t)h;
    for (size_t i = 0; i < nTot; i++)
    {
        const unsigned char* p = px + i * 4;
        const unsigned v = (unsigned)(p[0] + p[1] + p[2]) / 3u;
        sum += v;
        if (v > nMax) nMax = v;
        if ((int)v > (int)nBgLuma + 10) nBright++;
    }
    Log("[SCREEN] %s rect %.0f %.0f %.0f %.0f (%dx%d) угол=(%u,%u,%u) средняя=%llu макс=%u ярче_угла_на_10=%u/%u",
        szTag, r.left, r.bottom, r.right, r.top, w, h,
        pC[0], pC[1], pC[2], sum / (unsigned long long)nTot, nMax, nBright, (unsigned)nTot);

    // Карта 32x16: по ней видно, ЧТО на экране — фигура, ровный тёмный
    // прямоугольник или ничего. Строка карты берётся сверху, а в буфере
    // строки идут снизу вверх (GL), поэтому индекс строки переворачиваем.
    if (bAscii)
    {
        const int NC = 32, NR = 16;
        const char* szRamp = " .:-=+*#%@";
        for (int ry = 0; ry < NR; ry++)
        {
            char szLine[NC + 1];
            for (int rx = 0; rx < NC; rx++)
            {
                const int y0 = (NR - 1 - ry) * h / NR, y1 = (NR - ry) * h / NR;
                const int x0 = rx * w / NC, x1 = (rx + 1) * w / NC;
                unsigned long long s = 0; unsigned n = 0;
                for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++)
                {
                    const unsigned char* p = px + ((size_t)y * (size_t)w + (size_t)x) * 4;
                    s += (unsigned)(p[0] + p[1] + p[2]) / 3u;
                    n++;
                }
                const unsigned v = n ? (unsigned)(s / n) : 0u;
                szLine[rx] = szRamp[v * 9u / 255u];
            }
            szLine[NC] = 0;
            Log("[SCREEN] %s y%02d %s", szTag, ry, szLine);
        }
    }

    free(px);
}

// Вызывается из Render2dStuff_hook ПОСЛЕ pTextDrawPool->Draw(): к этому моменту
// кадр собран, и чтение экрана отвечает на вопрос «видно ли».
void ProbeScreenTextDraws()
{
    static int s_nProbes = 0;
    static uint32_t s_nFrame = 0;
    if (s_nProbes >= 3) return;
    if (!g_probeOurValid && !g_probeEngValid) return;
    s_nFrame++;
    if ((s_nFrame % 60) != 0) return;   // не чаще раза в секунду
    s_nProbes++;
    if (g_probeOurValid) ProbeScreenRect("наша(пед)", g_probeOurRect, true);
    if (g_probeEngValid) ProbeScreenRect("движк(предмет)", g_probeEngRect, false);
}

// ЗАМЕР b205 — РИСУЕТСЯ ЛИ 3D-СЦЕНА НА ЭКРАНЕ ВЫБОРА ПЕРСОНАЖА.
// До сих пор «что видно на экране» решалось только словами игрока, а слова
// допускают два противоположных прочтения: «персонажа не видать, потому что
// его нет» и «не видать, потому что чёрный экран». Прибор отвечает числом:
// тем же emuReadPixels, что и [SCREEN] в b201, читаются ЛЕВАЯ и ПРАВАЯ половины
// кадра и печатается их ASCII-карта 32x16 — по ней видно, есть ли за интерфейсом
// мир (шум, дома, небо) или ровная чернота. Половинами, а не кадром целиком:
// у чтения отсечка 2048 по стороне, а экран тут 2306x1080.
// Зовётся из Render2dStuff_hook сразу после ProbeScreenTextDraws().
void ProbeClassSelectionScreen(bool bLocalActive)
{
    static int s_nProbes = 0;
    static uint32_t s_dwLast = 0;
    // Пока игрок заспавнен и играет — не тратим заход: экран выбора бывает
    // только ДО спавна, а именно на него бюджет и рассчитан. Без этой отсечки
    // счётчик сгорал на загрузочных экранах (прогон 17:04 — кадр 1 в 17:04:22,
    // потолок выбило бы в 17:06:22, ровно перед экраном выбора).
    if (bLocalActive) return;
    if (s_nProbes >= 400) return;                       // ~13 минут «до спавна»
    const uint32_t dwNow = GetTickCount();
    if (s_dwLast != 0 && (dwNow - s_dwLast) < 2000) return;
    s_dwLast = dwNow;
    s_nProbes++;

    const int nW = (int)RsGlobal->maximumWidth;
    const int nH = (int)RsGlobal->maximumHeight;
    if (nW <= 0 || nH <= 0) return;
    // Карту печатаем не каждый раз: первые пять кадров и дальше каждый пятнадцатый —
    // этого хватает, чтобы поймать экран выбора, и не залить лог тысячами строк.
    const bool bAscii = (s_nProbes <= 5) || ((s_nProbes % 15) == 0);

    Log("[CLASSSHOT] кадр %d экран %dx%d active=%d", s_nProbes, nW, nH, (int)bLocalActive);
    const CRect rectLeft(0.0f, 0.0f, nW / 2.0f, (float)nH);
    const CRect rectRight(nW / 2.0f, 0.0f, (float)nW, (float)nH);
    ProbeScreenRect("лев.половина", rectLeft, bAscii);
    ProbeScreenRect("прав.половина", rectRight, bAscii);

    // ПРАВКА b207: центр кадра отдельным замером. Пед теперь ставится в точку,
    // куда смотрит серверная камера, — значит он обязан оказаться РОВНО в центре.
    // Квадрат 300x300 вокруг центра отвечает числом на вопрос «видно ли персонажа»:
    // до правки центр был пустым фоном (в b206 средняя 29 при фоне 29).
    const CRect rectCenter((float)nW * 0.5f - 150.0f, (float)nH * 0.5f - 150.0f,
        (float)nW * 0.5f + 150.0f, (float)nH * 0.5f + 150.0f);
    ProbeScreenRect("центр(пед)", rectCenter, bAscii);
}

void CTextDraw::DrawTextured()
{
    // b509 (07.11.2026): ЛЕЧЕНИЕ «ЗАЛИВКИ ПАНЕЛИ СТАЛИ ПРОЗРАЧНЫМИ».
    // Сервер каждые несколько секунд пересоздаёт часть текстдравов панели.
    // Если в этот момент запись texdb была выгружена стримингом движка,
    // LoadTexture отдавал текстуру с пустым растром (или 0), и текстдрав
    // оставался БЕЗ КАРТИНКИ НАВСЕГДА: повторный показ «то же самое» (b229)
    // переиспользует объект вместе с его мёртвой текстурой. На экране это
    // ровно жалоба игрока: заливки панели/полос исчезли, а тексты и
    // chit-стрелки живут (у них другие текстуры).
    // Здесь: у стиля 4 с пустой/битой текстурой перечитываем её не чаще
    // раза в 500 мс. [TDRETRY] покажет, была ли текстура нулевой или растр
    // пустым, и восстановилась ли она.
    // b524 (09.11.2026): слот мог быть освобождён уборщиком снимков, пока панель
    // была скрыта сервером. Для style 4 возвращаем слот и перечитываем общую
    // текстуру — иначе ячейка не рисуется и сквозь неё виден мир (белые полосы).
    if (m_TextDrawData.dwStyle == 4 && m_TextDrawData.iTextureSlot == -1)
    {
        m_TextDrawData.iTextureSlot = GetFreeTextDrawTextureSlot();
        if (m_TextDrawData.iTextureSlot != -1)
        {
            m_dwTexRetryCount = 0;
            m_dwLastTexRetry = 0;
            LoadTexture();
        }
    }

    if (m_TextDrawData.dwStyle == 4 && m_TextDrawData.iTextureSlot != -1)
    {
        RwTexture* pT = reinterpret_cast<RwTexture*>(TextDrawTexture[m_TextDrawData.iTextureSlot]);
        RwRaster* pR = pT ? RwTextureGetRaster(pT) : nullptr;
        int nW = pR ? (int)RwRasterGetWidth(pR) : 0;
        int nH = pR ? (int)RwRasterGetHeight(pR) : 0;
        if (pT == nullptr || nW <= 0 || nH <= 0)
        {
            // b510 (08.11.2026): у retry появился предел и фильтр имён.
            //  * Имя, которое LoadTexture не разберёт никогда (нет ':' или есть
            //    '\'/ '/', либо длина >= 64 — см. 639-642), не повторяем: иначе
            //    таймер крутится вхолостую вечно.
            //  * Не больше 10 попыток (5 с при шаге 500 мс): разовая выгрузка
            //    записи стримингом успевает восстановиться, а мёртвая текстура
            //    больше не зовёт LoadFullTexture 2 раза в секунду — это ровно
            //    механизм порчи кучи, которым закрывали b482 (CUtil.cpp:48-53).
            const bool bCanReload = strchr(m_szText, ':') != nullptr
                && strlen(m_szText) < 64
                && strchr(m_szText, '\\') == nullptr
                && strchr(m_szText, '/') == nullptr;

            if (bCanReload && m_dwTexRetryCount < 10)
            {
                uint32_t dwNow = GetTickCount();
                if (m_dwLastTexRetry == 0 || (dwNow - m_dwLastTexRetry) >= 500)
                {
                    m_dwLastTexRetry = dwNow;
                    m_dwTexRetryCount++;
                    LoadTexture();

                    static int s_nTdRetryLog = 0;
                    if (s_nTdRetryLog < 30)
                    {
                        s_nTdRetryLog++;
                        RwTexture* pNew = reinterpret_cast<RwTexture*>(TextDrawTexture[m_TextDrawData.iTextureSlot]);
                        RwRaster* pNewR = pNew ? RwTextureGetRaster(pNew) : nullptr;
                        Log("[TDRETRY] '%s' slot %d: tex %p растр %dx%d -> tex %p растр %dx%d (попытка %u)",
                            m_szText, m_TextDrawData.iTextureSlot,
                            (void*)pT, nW, nH,
                            (void*)pNew,
                            pNewR ? (int)RwRasterGetWidth(pNewR) : 0,
                            pNewR ? (int)RwRasterGetHeight(pNewR) : 0,
                            (unsigned)m_dwTexRetryCount);
                    }
                }
            }
            else
            {
                static int s_nTdGiveUpLog = 0;
                if (s_nTdGiveUpLog < 20)
                {
                    s_nTdGiveUpLog++;
                    Log("[TDRETRY] '%s' slot %d: ретрай выключен (%s)",
                        m_szText, m_TextDrawData.iTextureSlot,
                        bCanReload ? "10 попыток исчерпано" : "имя не разобрать");
                }
            }
        }
        else
        {
            m_dwTexRetryCount = 0;  // текстура жива — счётчик сбрасываем
        }
    }

    float scaleX = (float)(RsGlobal->maximumWidth) * (1.0f / 640.0f);
    float scaleY = (float)(RsGlobal->maximumHeight) * (1.0f / 448.0f);

    // Раньше слот-спрайты раздувались ×1.7 и наезжали на кнопки (trade/exit/стрелки)
    // и друг на друга: палец по кнопке попадал в слот. Оставляем PC-геометрию зоны
    // (выбор кнопки по близости к центру делает зону достаточной для пальца).
    m_rectArea.left = m_TextDrawData.fX * scaleX;
    m_rectArea.bottom = m_TextDrawData.fY * scaleY;
    m_rectArea.right = (m_TextDrawData.fX + m_TextDrawData.fLineWidth) * scaleX;
    m_rectArea.top = (m_TextDrawData.fY + m_TextDrawData.fLineHeight) * scaleY;
    m_TextDrawData.bHasRectArea = true;

    // ЗАМЕР b201: если у стиля-5 рисовать НЕЧЕГО, это надо видеть в логе. Две
    // причины различимы: снимка не было вовсе (слот -1) или слот есть, а
    // текстурой его не заполнили/уничтожили. Без этой строки «пустая ниша»
    // выглядит одинаково в обоих случаях.
    if (m_TextDrawData.dwStyle == 5
        && (m_TextDrawData.iTextureSlot == -1
            || TextDrawTexture[m_TextDrawData.iTextureSlot] == 0))
    {
        static int s_nEmptyLogged = 0;
        if (s_nEmptyLogged < 5)
        {
            s_nEmptyLogged++;
            Log("[TDEMPTY] модель %d стиль 5: %s (слот %d)",
                m_TextDrawData.wModelID,
                m_TextDrawData.iTextureSlot == -1 ? "снимка не было" : "слот без текстуры",
                m_TextDrawData.iTextureSlot);
        }
    }

    // ЗАМЕР b201: запоминаем прямоугольник ПЕРВОГО стиля-5 с текстурой — отдельно
    // для педа (наша текстура) и для предмета (движковая). Прямоугольник не
    // меняется, пока текстдрав жив, поэтому запоминаем один раз.
    if (m_TextDrawData.dwStyle == 5 && m_TextDrawData.iTextureSlot != -1
        && TextDrawTexture[m_TextDrawData.iTextureSlot] != 0)
    {
        if (IsValidPedModel(m_TextDrawData.wModelID))
        {
            if (!g_probeOurValid) { g_probeOurRect = m_rectArea; g_probeOurValid = true; }
        }
        else
        {
            if (!g_probeEngValid) { g_probeEngRect = m_rectArea; g_probeEngValid = true; }
        }
    }

    static float uv_reflected[8] = {
            0.0f, 1.0f,
            1.0f, 1.0f,
            0.0f, 0.0f,
            1.0f, 0.0f };

    static float uv_normal[8] = {
            0.0f, 0.0f,
            1.0f, 0.0f,
            0.0f, 1.0f,
            1.0f, 1.0f };

    // b510 (08.11.2026): слот -1 — ШТАТНОЕ состояние (GetFreeTextDrawTextureSlot
    // отдаёт -1, когда заняты все 200). Прежний код индексировал
    // TextDrawTexture[-1] и отдавал мусорный указатель движковому CSprite2d::Draw.
    // Граница — как у самих массивов в game/util.cpp (200), не MAX_TEXT_DRAWS.
    const int iTexSlot = m_TextDrawData.iTextureSlot;
    const uintptr_t tex = (iTexSlot >= 0 && iTexSlot < 200) ? TextDrawTexture[iTexSlot] : 0;

    if (m_bHovered) {
        if (tex != 0) DrawTextureUV(tex, &m_rectArea, m_dwHoverColor,
                                    m_TextDrawData.dwStyle == 5 ? uv_reflected : uv_normal);
    }
    else {
        if (tex != 0) DrawTextureUV(tex, &m_rectArea, m_TextDrawData.dwLetterColor,
                                    m_TextDrawData.dwStyle == 5 ? uv_reflected : uv_normal);
    }
}

void CTextDraw::SetText(const char* szText)
{
    memset(m_szText, 0, 800);
    strncpy(m_szText, szText, 800);
    m_szText[800] = 0;

    if (m_TextDrawData.dwStyle == 4 && m_TextDrawData.iTextureSlot != -1)
    {
        DestroyTextDrawTexture(m_TextDrawData.iTextureSlot);
        // b510: у нового текста новый шанс — счётчик ретраев b509 сбрасываем.
        m_dwTexRetryCount = 0;
        m_dwLastTexRetry = 0;
        LoadTexture();
    }
}

// b229. Сервер прислал ровно то же определение? Сравниваем побайтно структуру
// (она упакована в один байт, см. textdraw.h) и текст — это ровно те данные, из
// которых построен объект. Цвета, модель, поворот, зум, бокс — всё внутри
// структуры, поэтому «то же самое» здесь значит «на экране будет то же самое».
bool CTextDraw::SameDefinition(const TEXT_DRAW_TRANSMIT* pTextDrawTransmit, const char* szText) const
{
    if (memcmp(&m_Transmit, pTextDrawTransmit, sizeof(TEXT_DRAW_TRANSMIT)) != 0) return false;
    return strcmp(m_szText, szText) == 0;
}

void CTextDraw::HideByServer()
{
    m_bHiddenByServer = true;
    m_dwHiddenTick = GetTickCount();
}

void CTextDraw::FreeSnapshot()
{
    if (m_TextDrawData.iTextureSlot == -1) return;

    DestroyTextDrawTexture(m_TextDrawData.iTextureSlot);
    m_TextDrawData.iTextureSlot = -1;
}

void CTextDraw::LoadTexture()
{
    char txdname[64 + 1];
    memset(txdname, 0, sizeof(txdname));
    char texturename[64 + 1];
    memset(texturename, 0, sizeof(texturename));

    char* szTexture = strchr(m_szText, ':');
    if (szTexture == nullptr) return;

    if (strlen(m_szText) < 64 && strchr(m_szText, '\\') == nullptr && strchr(m_szText, '/') == nullptr)
    {
        strncpy(txdname, m_szText, (size_t)(szTexture - m_szText));
        strcpy(texturename, ++szTexture);

        if (m_TextDrawData.iTextureSlot != -1) {
            TextDrawTexture[m_TextDrawData.iTextureSlot] = ::LoadFromTxdSlot(txdname, texturename);
            // Текстура из игровой базы — общая для всех TD с этим именем,
            // уничтожать её нельзя (см. bTextDrawTextureOwned в util.cpp).
            bTextDrawTextureOwned[m_TextDrawData.iTextureSlot] = false;
            // SetText освобождает слот перед перезагрузкой — возвращаем признак
            // занятости, иначе слот отдадут под чужой снимок.
            bTextDrawTextureSlotState[m_TextDrawData.iTextureSlot] = true;
        }
    }
}

#include "Models/ModelInfo.h"
void CTextDraw::SnapshotProcess()
{
    extern CSnapShotHelper* pSnapShotHelper;

    if (!pSnapShotHelper) return;
    // Превью-модель — это стиль 5. Стиль 3 в SA-MP шрифтовый; моделью он бывает
    // только если сервер реально прислал wModelID (тогда он шлёт так фон/иконку).
    const bool bModelStyle = (m_TextDrawData.dwStyle == 5)
        || (m_TextDrawData.dwStyle == 3 && m_TextDrawData.wModelID != 0);
    if (!bModelStyle || m_TextDrawData.iTextureSlot != -1) return;

    // Validate model ID before processing
    if (m_TextDrawData.wModelID == 0 || m_TextDrawData.wModelID > 20000)
    {
        Log("Invalid model ID %d for snapshot", m_TextDrawData.wModelID);
        return;
    }

    // Не долбим снапшот каждый кадр: при неудаче ретрай раз в ~1 сек, максимум 5.
    // Раньше бесконечный ретрай каждый кадр молотил TryLoadModel/RemoveModelIfNoRefs
    // и приводил к крашу (SIGILL) на кастомных моделях.
    // b229: счётчики — ПОЛЯ объекта, а не статические map по указателю. Пул
    // теперь пересоздаёт текстдравы редко (SameDefinition), но если пересоздал,
    // новый объект по старому адресу больше не наследует чужой счётчик попыток и
    // чужую метку кадра: из-за унаследованной метки снимок молча откладывался на
    // секунду — это и было видно как «прогрузка» иконки при открытии панели.
    static uint32_t s_frameCounter = 0;
    s_frameCounter++;
    uint32_t attempts = m_dwSnapAttempts;
    if (attempts >= 5) return;
    if (attempts > 0 && (s_frameCounter % 60) != 0) return;

    // Сервер перепоказывает TD (стиль 5) — не чаще раза в секунду на TD,
    // иначе каждый кадр создаются новые растр+текстура (утечка, спам в логе).
    if (m_dwLastSnapFrame != 0 && s_frameCounter - m_dwLastSnapFrame < 60) return;
    m_dwLastSnapFrame = s_frameCounter;

    uintptr_t snapshot = 0;

    if (IsValidPedModel(m_TextDrawData.wModelID))
    {
        // РАЗМЕР РАСТРА СНИМКА — ОТ БОКСА ЭТОГО ТЕКСТДРАВА (b228).
        //
        // Раньше растр был жёстко 256 на все текстдравы. Для ниши инвентаря это
        // оказалось вдвое мало: её бокс на телефоне 468x501 точек (замер b227,
        // [SCREEN] наша(пед) в логе), а растр 256 в него РАСТЯГИВАЕТСЯ — отсюда
        // «острые углы» на иконке (разбор — у RwRasterCreate в snapshothelper.cpp).
        //
        // Формула бокса — ровно та же, что в DrawTextured ниже: растр обязан
        // совпадать с тем прямоугольником, в который его потом положат, иначе
        // размер разъедется с показом. Берём БОЛЬШУЮ сторону: снимок квадратный
        // (камера снимка одна на все текстдравы), и растяжение задаёт именно она.
        // Округляем ВВЕРХ до степени двойки — растр снимка уходит в камеру как
        // рендер-таргет, и нестепенные размеры там ни к чему.
        const float fScaleX = (float)RsGlobal->maximumWidth * (1.0f / 640.0f);
        const float fScaleY = (float)RsGlobal->maximumHeight * (1.0f / 448.0f);
        const float fBoxW = m_TextDrawData.fLineWidth * fScaleX;
        const float fBoxH = m_TextDrawData.fLineHeight * fScaleY;
        const float fBoxMax = (fBoxH > fBoxW) ? fBoxH : fBoxW;
        // Ниже 256 не опускаемся: иконка ячейки (бокс 126x77, замер b228) была
        // 256 ещё с b218 и игрока устраивала — уменьшать её до 1:1 нельзя, это
        // ровно то «сглаживание за счёт запаса», которое он и одобрил. Поднимаем
        // только там, где бокс больше растра (большое превью 468x501 -> 512).
        int iRaster = 256;
        while (iRaster < (int)fBoxMax && iRaster < 1024) iRaster <<= 1;  // выше 1024 тоже

        Log("[PEDSNAP] модель %d: бокс %.0fx%.0f -> растр %d",
            m_TextDrawData.wModelID, fBoxW, fBoxH, iRaster);

        snapshot = (uintptr_t)pSnapShotHelper->CreatePedSnapShot(
                m_TextDrawData.wModelID,
                m_TextDrawData.dwBackgroundColor,
                &m_TextDrawData.vecRot,
                m_TextDrawData.fZoom,
                iRaster);
    }
    else if (m_TextDrawData.wModelID >= 400 && m_TextDrawData.wModelID <= 611)
    {
        snapshot = (uintptr_t)pSnapShotHelper->CreateVehicleSnapShot(
                m_TextDrawData.wModelID,
                m_TextDrawData.dwBackgroundColor,
                &m_TextDrawData.vecRot,
                m_TextDrawData.fZoom,
                m_TextDrawData.wColor1,
                m_TextDrawData.wColor2);
    }
    else
    {
        if (!CModelInfo::GetModelInfo(m_TextDrawData.wModelID)) {
            Log("Invalid model ID %d for snapshot", m_TextDrawData.wModelID);
            return;
        }
        snapshot = (uintptr_t)pSnapShotHelper->CreateObjectSnapShot(
                m_TextDrawData.wModelID,
                m_TextDrawData.dwBackgroundColor,
                &m_TextDrawData.vecRot,
                m_TextDrawData.fZoom);
    }

    // b268. ЯЧЕЙКА ЦЕЛИКОМ — ОДНА СТРОКА НА СНИМОК.
    //
    // Зачем. Игрок: «один из 3 предметов справа стал полностью чёрным». Замер
    // b267 закрыл две линии ЧИСЛОМ: свет у предмета уже максимальный (ambient
    // 1.500 как у мира, грязно=0), а материал даёт итог ≈0.97 — то есть предмет
    // НЕ может быть чёрным от освещения. И все иконки инвентаря приходят ОДНОЙ
    // моделью (331), значит дело не в модели и не в текстуре.
    //
    // Остаётся ровно то, что видно только ЗДЕСЬ, на уровне ячейки:
    //   * что сервер дал в цвете очистки (dwBackgroundColor) — если там 0, кадр
    //     залит чёрным и модель тонет в нём;
    //   * бокс и зум этой ячейки — если камера смотрит мимо, кадр остаётся
    //     залитым, то есть чёрным прямоугольником;
    //   * построился ли снимок вообще и дали ли слот (ниже).
    // Строка печатается ДО раскладки по слотам: тут уже известен указатель.
    Log("[SNAPCELL] модель=%d стиль=%d цвет=0x%08X (r=%u g=%u b=%u a=%u) бокс=%.0fx%.0f зум=%.3f попыток=%u -> снимок=%p",
        m_TextDrawData.wModelID, m_TextDrawData.dwStyle,
        (unsigned)m_TextDrawData.dwBackgroundColor,
        (unsigned)(m_TextDrawData.dwBackgroundColor & 0xFF),
        (unsigned)((m_TextDrawData.dwBackgroundColor >> 8) & 0xFF),
        (unsigned)((m_TextDrawData.dwBackgroundColor >> 16) & 0xFF),
        (unsigned)((m_TextDrawData.dwBackgroundColor >> 24) & 0xFF),
        m_TextDrawData.fLineWidth, m_TextDrawData.fLineHeight,
        m_TextDrawData.fZoom, attempts, (void*)snapshot);

    if (snapshot && snapshot != 0xFFFFFFFF && snapshot != 0) {
        m_TextDrawData.iTextureSlot = GetFreeTextDrawTextureSlot();
        if (m_TextDrawData.iTextureSlot != -1) {
            TextDrawTexture[m_TextDrawData.iTextureSlot] = snapshot;
            // Снимок создан нами (растр+текстура) — его и уничтожаем при удалении TD.
            bTextDrawTextureOwned[m_TextDrawData.iTextureSlot] = true;
        } else {
            // Свободных слотов нет: не течём текстурой и не долбим каждый кадр
            // b268: и это отдельная причина «чёрной ячейки» — снимок построен, а
            // показать его негде. Печатаем, чтобы не гадать.
            Log("[SNAPCELL] слот не дали — снимок %p уничтожен, ячейка модель=%d осталась пустой",
                (void*)snapshot, m_TextDrawData.wModelID);
            RwTextureDestroy((RwTexture*)snapshot);
            m_dwSnapAttempts = 5;
            return;
        }
        m_dwSnapAttempts = 0;
    } else {
        m_dwSnapAttempts = attempts + 1;
    }
}