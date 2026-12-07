#pragma once

#include "RW/RenderWare.h"
#include "Core/Vector.h"
#include "Core/Rect.h"

#define MAX_TEXT_DRAW_LINE 800
#pragma pack(push, 1)
typedef struct _TEXT_DRAW_DATA
{
    float fLetterWidth;
    float fLetterHeight;
    uint32_t dwLetterColor;
    uint8_t byteUnk12;
    uint8_t	byteCentered;
    uint8_t byteBox;
    float fLineWidth;
    float fLineHeight;
    uint32_t dwBoxColor;
    uint8_t byteProportional;
    uint32_t dwBackgroundColor;
    uint8_t byteShadow;
    uint8_t byteOutline;
    uint8_t byteAlignLeft;
    uint8_t byteAlignRight;
    uint32_t dwStyle;
    float fX;
    float fY;
    char cGXT[8];
    uint32_t dwParam1;
    uint32_t dwParam2;
    int iTextureSlot;
    uint8_t byteSelectable;
    uint16_t wModelID;
    CVector vecRot;
    float fZoom;
    uint16_t wColor1;
    uint16_t wColor2;
    bool bHasRectArea;
    bool bHasKeyCode;
} TEXT_DRAW_DATA;
#pragma pack(pop)
#pragma pack(push, 1)
typedef struct _TEXT_DRAW_TRANSMIT
{
    union
    {
        uint8_t byteFlags;
        struct {
            uint8_t byteBox : 1;
            uint8_t byteLeft : 1;
            uint8_t byteRight : 1;
            uint8_t byteCenter : 1;
            uint8_t byteProportional : 1;
            uint8_t bytePadding : 3;
        };
    };
    float fLetterWidth;
    float fLetterHeight;
    uint32_t dwLetterColor;
    float fLineWidth;
    float fLineHeight;
    uint32_t dwBoxColor;
    uint8_t byteShadow;
    uint8_t byteOutline;
    uint32_t dwBackgroundColor;
    uint8_t byteStyle;
    uint8_t byteSelectable;
    float fX;
    float fY;
    uint16_t wModelID;
    CVector vecRot;
    float fZoom;
    uint16_t wColor1;
    uint16_t wColor2;
} TEXT_DRAW_TRANSMIT;
#pragma pack(pop)
#pragma pack(push, 1)
class CTextDraw
{
public:
    CTextDraw(TEXT_DRAW_TRANSMIT* pTextDrawTransmit, const char* szText);
    ~CTextDraw();

    void Draw();
    void DrawDefault();
    void DrawTextured();

    // Изображение (спрайт стиля 4 или превью-модель стиля 5 / «модельный» стиль 3)
    // либо текст (стили 0..3). Клиент 0.3.7 рисует текстдравы двумя проходами:
    // сначала ВСЕ изображения (оригинальный CTextDrawPool::DrawImage), затем ВЕСЬ
    // текст. В один проход по id подпись кнопки уходила под её же непрозрачную
    // подложку, если сервер создал подложку позже подписи.
    bool IsImage() const
    {
        return m_TextDrawData.dwStyle == 4
            || m_TextDrawData.dwStyle == 5
            || (m_TextDrawData.dwStyle == 3 && m_TextDrawData.wModelID != 0);
    }


    void SetText(const char* szText);

    // Строка в том виде, в каком её видит отрисовка. Нужна замеру [TDDRAW] в
    // textdrawpool.cpp: по id и стилю не отличить кнопку SELECT от подписи
    // инвентаря, а по тексту — сразу видно.
    const char* GetText() const { return m_szText; }

    // ==== b229: сервер пересылает панель — не пересоздавать её заново ====
    //
    // Замер 19.09.2026 (инвентарь, 45 текстдравов): сервер раз в ~5 секунд шлёт
    // RPC 135 (скрыть) на все текстдравы панели и сразу за ним RPC 134 (показать)
    // с ТЕМ ЖЕ определением — 3 полных цикла за 15 секунд, 112 скрытий и 112
    // показов в одном окне лога. Пул на каждый такой показ удалял объект
    // (~CTextDraw уничтожал текстуру-снимок) и создавал новый: 40 иконок заново
    // грузили модели и рендерились в растр, а снимок вдобавок попадал под
    // секундный throttle — игрок видит это как «моргает и идёт прогрузка».
    // Сравнение определения отсекает работу целиком: если сервер прислал ровно
    // то же самое, объект, его снимок и место в панели остаются на месте.
    bool SameDefinition(const TEXT_DRAW_TRANSMIT* pTextDrawTransmit, const char* szText) const;

    // Скрыть по RPC 135: объект и снимок ЖИВУТ, гаснет только показ
    // (m_bSlotState в пуле). Отрисовка и клики скрытый текстдрав не задевают —
    // на экране он ведёт себя ровно как удалённый.
    void HideByServer();
    // Сервер показал его снова (RPC 134 с тем же определением) — метка скрытия
    // снимается, иначе уборка снимков сочла бы показанный текстдрав скрытым и
    // через 30 секунд освободила бы снимок прямо на экране.
    void ShowAgainByServer() { m_bHiddenByServer = false; }
    bool IsHiddenByServer() const { return m_bHiddenByServer; }
    uint32_t GetHiddenTick() const { return m_dwHiddenTick; }

    // Освободить только текстуру-снимок, объект оставить. Снимок держит растр
    // до 512x512x4 = 1 МБ, а скрытая панель может висеть долго — пул снимает
    // снимки со старых скрытых текстдравов в SnapshotProcess.
    void FreeSnapshot();

    void LoadTexture();

    void SnapshotProcess();



private:
    char m_szText[801];
    uint16_t m_gxtString[801];

    RwTexture* m_police;
    RwTexture* m_taxi;
    RwTexture* m_doctor;
    RwTexture* m_human;
    RwTexture* m_food;
    RwTexture* m_water;

public:
    TEXT_DRAW_DATA m_TextDrawData;
    CRect m_rectArea;
    bool m_bHovered;
    uint32_t m_dwHoverColor;

    // b229. Определение ровно в том виде, в каком его прислал сервер.
    // TEXT_DRAW_TRANSMIT упакован (#pragma pack(1)) — сравнивать можно побайтно,
    // ничего не выдумывая про поля. Заполняется целиком из пакета
    // (scriptrpc.cpp, ScrShowTextDraw), поэтому мусорных байт в нём нет.
    TEXT_DRAW_TRANSMIT m_Transmit;

    // b229. Скрыт сервером (RPC 135) и когда именно — по этой метке пул решает,
    // какой снимок уже можно освободить.
    bool m_bHiddenByServer;
    uint32_t m_dwHiddenTick;

    // b229. Состояние снимка переехало сюда из статических map по указателю
    // (было в CTextDraw::SnapshotProcess): пересозданный по тому же адресу
    // текстдрав наследовал чужой счётчик попыток и чужую метку кадра, из-за чего
    // его снимок молча откладывался на секунду.
    uint32_t m_dwSnapAttempts;
    uint32_t m_dwLastSnapFrame;

    // b509: последняя попытка перечитать текстуру стиля 4, если её растр
    // оказался пуст/уничтожен (движок выгружает записи texdb при стриминге).
    uint32_t m_dwLastTexRetry;
    // b510: сколько раз уже пробовали перечитать. Предел 10 (5 с при шаге
    // 500 мс): разовая выгрузка стримингом успевает восстановиться, а мёртвая
    // текстура больше не дёргает LoadFullTexture вечно (механизм порчи кучи b482).
    uint32_t m_dwTexRetryCount;
};
#pragma pack(pop)