#pragma once

#include "common.h"
#include "rgba.h"
#include "Core/Rect.h"

class CSprite2d
{
public:
	RwTexture* m_pTexture;

//	static inline int32 nextBufferIndex = *(int32*)0xC80458;
//	static inline int32 nextBufferVertex = *(int32*)0xC8045C;
	static inline float NearScreenZ;
	static inline float RecipNearClip;
	//static inline RwIm2DVertex (&maVertices)[8]
	static inline RwIm2DVertex maVertices[8];

public:
	static void InjectHooks();

	~CSprite2d();

	void Draw(float x, float y, float width, float height, CRGBA* color);
	void Draw(const CRect& posn, const CRGBA& color);

	static void SetRecipNearClip();
	static void InitPerFrame();
	static bool IsVertexBufferEmpty();
	static bool IsVertexBufferFull();
	static void RenderVertexBuffer();

	void SetTexture(const char *name);

	static RwTexture *LoadPngTex();

	static RwTexture *LoadPngTex(const char *name);

    void SetRenderState();

	void Draw(const CRect &posn, const CRGBA &color1, const CRGBA &color2, const CRGBA &color3, const CRGBA &color4);

    void SetVertices(const CRect &posn, const CRGBA &color1, const CRGBA &color2, const CRGBA &color3, const CRGBA &color4, float u1, float v1, float u2, float v2, float u3, float v3, float u4, float v4);

	void SetVertices(int32 numVerts, const CVector2D *posn, const CVector2D *texCoors, const CRGBA &color);

	void SetVertices(int32 numVerts, const CVector2D *posn, const CRGBA &color);

	void SetVertices(RwIm2DVertex *vertices, const CRect &posn, const CRGBA &color1, const CRGBA &color2, const CRGBA &color3, const CRGBA &color4, float u1, float v1, float u2, float v2, float u3, float v3, float u4, float v4);

	void SetVertices(const CRect &posn, const CRGBA &color1, const CRGBA &color2, const CRGBA &color3, const CRGBA &color4);
};

/* ============================================================================
   b365: ПРИБОР «мерцание нашего 2D-слоя» (на 1 кадр пропадают чат, кнопки,
   счётчик FPS и оранжевая книжка; движковый HUD — радар, деньги — остаётся).

   Живёт в этом заголовке, потому что нужен СРАЗУ двум файлам и должен быть
   ОДНОЙ переменной на всю программу, а не копией в каждом .cpp:
     - game/hooks.cpp      — читает слоты движка, считает биты, рисует плашку,
                             пишет строку [FLK] в лог;
     - gui/imguiwrapper.cpp — рисует «канареек» и красную плашку.
   inline (C++17) даёт ровно один экземпляр на всю программу — как extern,
   но без отдельного .cpp с определениями.
   ============================================================================ */
inline float g_flkRawZ = 0.0f;      // сырое значение слота 0x8375B0 (z движка)
inline float g_flkRawR = 0.0f;      // сырое значение слота 0x8375B8 (1/near clip)
inline float g_flkUseZ = 0.0f;      // что реально уходит в вершины нашего слоя
inline float g_flkUseR = 1.0f;
inline int   g_flkDbgOn = 1;        // fx.ini flkdbg: канарейки + плашка + [FLK]
inline int   g_flkFixMode = 0;      // fx.ini flkfix: 0=как было, 1=зажим, 2=константы
inline unsigned g_flkBits = 0;      // биты причин ЭТОГО кадра (см. hooks.cpp)
inline unsigned g_flkLastBits = 0;  // биты последнего «плохого» кадра (для плашки)
inline int   g_flkHold = 0;         // сколько ещё кадров держать красную плашку
inline int   g_flkDispW = 0;        // размер кадра глазами ImGui
inline int   g_flkDispH = 0;
inline int   g_flkVtx = 0;          // TotalVtxCount и число команд нашего кадра
inline int   g_flkCmds = 0;
inline unsigned long long g_flkP = 0, g_flkW = 0, g_flkEnd = 0;   // указатели очереди
// b366: сверка «сколько байт команд дописал игровой поток» против «сколько
// переиграл поток RenderQueue». Если GT систематически больше RQ — команды
// теряются в кольце очереди (а не «показываются на кадр позже»).
inline unsigned long long g_gtAppBytes = 0;
inline unsigned long long g_rqAppBytes = 0;
// b367: проверки «доходит ли наш ОТДЕЛЬНЫЙ вызов рисования до экрана».
//   g_flkWhich  — какой это вызов renderDrawData за кадр: 1 = мировой слой
//                 (UI::renderWorldLayer, раньше в кадре), 2 = главный слой
//                 (UI::render). Метки разных цветов и мест — по номеру видно,
//                 какие вызовы доходят до экрана, а какие пропадают;
//   g_flkClip   — последняя РАБОЧАЯ область отсечения главного цикла: ею же
//                 рисуем метки (проверка «виновата ли наша область отсечения»);
//   g_flkDraw*  — код возврата и размеры последнего вызова рисования меток.
inline int   g_flkWhich = 0;
inline float g_flkClip[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
inline int   g_flkDrawOk = -1;
inline int   g_flkDrawVtx = 0;
inline int   g_flkDrawIdx = 0;
// b368: ДИАГНОСТИКА мерцания — рисовать наш слой ДВА раза за кадр (fx.ini
// flkdup=1). Если мерцание пропадёт — теряется ОТДЕЛЬНАЯ команда слоя в
// очереди (значит копать в кольце); если останется — теряется кадр целиком
// (шов GT↔RQ либо показ). Переключается на ходу.
inline int   g_flkDup = 0;
// b368: синяя заливка нашего слоя (та же проверка b367, но ПО УМОЛЧАНИЮ ВЫКЛ:
// она доказала «видимый слой рисует главный цикл» и больше не нужна, а с ней
// не разглядеть ни меток прибора, ни картинки).
inline int   g_flkBlue = 0;
// b369: КУСКАМИ (fx.ini flkchunk, 0 = выключено = как было). Наш главный слой
// уходит в кольцо очереди ОДНОЙ командой: прибор b368 показал vtx≈8100 при
// cmds=1, то есть одна команда тащит копию всех вершин (~230 КБ). Кольцо 1 МБ
// игровой поток обходит ~30 раз в секунду (см. g_gtAppBytes) — то есть примерно
// раз в кадр. Если обход попадает ВНУТРЬ такой команды (или внутрь её копии в
// кольце), теряется ВЕСЬ слой ровно на один кадр — то, что видит игрок. Куски
// по N вершин дают маленькие команды: обход между ними безвреден, а теряется в
// худшем случае часть слоя, а не он весь.
inline int   g_flkChunk = 0;
// b369: что делало КОЛЬЦО за время нашего слоя (раз в секунду → лог [FLKW]).
//   обход   — W ушёл назад (поток отрисовки переставил кольцо на начало);
//   P!=W    — после нашего слоя команды остались неопубликованными;
//   байт    — сколько байт команд дописал наш слой (цена слоя для кольца).
inline unsigned g_flkWrapInLayer = 0;
inline unsigned g_flkNoPublish = 0;
inline unsigned g_flkLayerBytes = 0;
// b370: СБРОС КОЛЬЦА, КОТОРЫЙ ЗАТЁР НЕПРОЧИТАННОЕ. Игровой поток обходит кольцо
// сам (пишет W в начало), когда наш слой не влезает в остаток. Если в этот момент
// читатель (R) ещё не дочитал то, что лежало в начале кольца, — мы затираем его
// команды своими, и поток отрисовки читает мусор. Это и есть подозреваемый корень
// мерцания: бит 0x800 и квадрат №11 на приборе.
inline unsigned g_flkRewindLost = 0;