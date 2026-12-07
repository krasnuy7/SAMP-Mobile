#include "../main.h"
#include "../game/game.h"
#include "netgame.h"
#include "textdrawpool.h"

extern CGame* pGame;
extern CNetGame* pNetGame;

// Таблица текстур текстдравов (объявлена в game/textdraw.cpp) — нужна замеру
// [TDDRAW], чтобы отличить «нарисовано текстурой» от «нарисовано пустым слотом».
extern uintptr_t TextDrawTexture[];
extern bool bTextDrawTextureOwned[];

// 0.3.7
CTextDrawPool::CTextDrawPool()
{
    for (int i = 0; i < MAX_TEXT_DRAWS; i++) {
        m_pTextDraw[i] = nullptr;
        m_bSlotState[i] = false;
    }

    ResetTextDrawTextures();

    // ====
    m_bSelectState = false;
    m_dwHoverColor = 0;
    m_wClickedTextDrawID = 0xFFFF;
}
// 0.3.7
CTextDrawPool::~CTextDrawPool()
{
    for (int i = 0; i < MAX_TEXT_DRAWS; i++) {
        Delete(i);
    }
}
// b229. ВСПЛЕСК ПЕРЕСЫЛКИ ПАНЕЛИ — замер того, что видит игрок словами
// «моргает, как будто несколько раз открывается».
//
// Замер 19.09.2026 по логу телефона (инвентарь): сервер шлёт RPC 135 на все 45
// текстдравов панели и сразу за ним RPC 134 на те же 45 с тем же определением —
// один такой цикл примерно раз в 5 секунд, а в момент открытия несколько подряд
// (112 скрытий и 112 показов в окне ~15 секунд). Считаем всплеск и печатаем
// ОДНУ строку, когда он кончился (пауза > 400 мс): сколько раз сервер прислал,
// сколько раз мы это пропустили как «то же самое» (s_nSame) и сколько объектов
// реально пересоздали (s_nNew). Если s_nSame близко к s_nSent — пересоздания и
// снимков больше нет, морганию взяться неоткуда.
static uint32_t s_dwBurstTick = 0;
static int s_nSent = 0, s_nSame = 0, s_nNew = 0, s_nHide = 0;

static void LogTdSendBurst(bool bForce = false)
{
    if (s_nSent == 0 && s_nHide == 0) return;

    const uint32_t dwNow = GetTickCount();
    if (!bForce && s_dwBurstTick != 0 && (dwNow - s_dwBurstTick) < 400) {
        s_dwBurstTick = dwNow;
        return;
    }
    s_dwBurstTick = dwNow;

    Log("[TDSEND] всплеск: показов %d (пропущено как «то же самое» %d, пересоздано %d), скрытий %d",
        s_nSent, s_nSame, s_nNew, s_nHide);

    s_nSent = s_nSame = s_nNew = s_nHide = 0;
}

// 0.3.7
void CTextDrawPool::New(uint16_t wTextDrawID, TEXT_DRAW_TRANSMIT* pTextDrawTransmit, const char* szText)
{
    if (wTextDrawID >= MAX_TEXT_DRAWS) return;

    LogTdSendBurst();
    s_nSent++;

    // b229. Сервер прислал ТО ЖЕ определение — объект не трогаем.
    //
    // До этого здесь было безусловное Delete + new: каждый повторный показ
    // панели уничтожал текстуру-снимок (её освобождает ~CTextDraw) и создавал
    // новый объект, то есть 40 иконок заново грузили модели и рендерились в
    // растр. На экране это ровно то, что описал игрок: моргание и «прогрузка».
    // Ничего не дорисовываем: результат на экране тот же самый, просто без
    // выброшенной работы — так же ведёт себя и клиент, у которого снимок уже
    // готов (alyn: SnapshotProcess выходит, если слот занят).
    if (m_pTextDraw[wTextDrawID] && m_pTextDraw[wTextDrawID]->SameDefinition(pTextDrawTransmit, szText)) {
        // Текстдрав мог быть скрыт предыдущим RPC 135 — возвращаем его на экран
        // вместе с уже готовым снимком, без единой новой отрисовки.
        m_bSlotState[wTextDrawID] = true;
        m_pTextDraw[wTextDrawID]->ShowAgainByServer();
        s_nSame++;
        return;
    }

    if (m_pTextDraw[wTextDrawID]) {
        Delete(wTextDrawID);
    }

    CTextDraw* pTextDraw = new CTextDraw(pTextDrawTransmit, szText);
    if (pTextDraw == nullptr) return;

    m_pTextDraw[wTextDrawID] = pTextDraw;
    m_bSlotState[wTextDrawID] = true;
    s_nNew++;
}
// 0.3.7
void CTextDrawPool::Delete(uint16_t wTextDrawID)
{
    if (wTextDrawID >= MAX_TEXT_DRAWS) return;

    if (m_pTextDraw[wTextDrawID]) {
        delete m_pTextDraw[wTextDrawID];
        m_pTextDraw[wTextDrawID] = nullptr;
        m_bSlotState[wTextDrawID] = false;
    }
}
// b229
void CTextDrawPool::Hide(uint16_t wTextDrawID)
{
    if (wTextDrawID >= MAX_TEXT_DRAWS) return;
    if (m_pTextDraw[wTextDrawID] == nullptr) return;

    LogTdSendBurst();
    s_nHide++;

    // Показ гаснет, объект и снимок живут — см. CTextDraw::HideByServer.
    // Отрисовка (Draw) и клики (onTouchEvent) идут по m_bSlotState, поэтому на
    // экране и на ощупь скрытый текстдрав неотличим от удалённого.
    m_bSlotState[wTextDrawID] = false;
    m_pTextDraw[wTextDrawID]->HideByServer();
}
// 0.3.7
// b200. ЗАМЕР ОТРИСОВКИ ТЕКСТДРАВА (пассивный — ничего не меняет и не лечит).
//
// Вопрос, на который он отвечает: экран выбора персонажа (игроковые текстдравы
// 2051..2058: стрелки <<< / >>> и кнопка SELECT) в логе создания есть, а на
// экране его нет. При этом клик по нему считается и уходит на сервер — значит
// m_rectArea посчитан, а считает его только сам Draw: и DrawTextured в начале,
// и DrawDefault в конце. То есть текстдрав РИСУЕТСЯ, но игрок его не видит.
// Данные сервера этого не объясняют, поэтому меряем на месте: одна строка на id
// при ПЕРВОЙ отрисовке (что нарисовано, где, каким цветом, есть ли текстура,
// попал ли в экран) плюс счётчик раз в ~5 секунд — рисуется ли дальше или
// отрисовался один раз и пропал.
static void LogTextDrawDraw(int i, CTextDraw* pTD, bool bImagePass)
{
    const int iSlot = pTD->m_TextDrawData.iTextureSlot;
    void* pTex = (iSlot >= 0 && iSlot < MAX_TEXT_DRAWS) ? (void*)TextDrawTexture[iSlot] : nullptr;

    Log("[TDDRAW] id %d pass %s style %d slot %d tex %p lc %08X box %08X rect %.1f %.1f %.1f %.1f screen %dx%d text '%s'",
        i, bImagePass ? "image" : "text",
        (int)pTD->m_TextDrawData.dwStyle, iSlot, pTex,
        (unsigned)pTD->m_TextDrawData.dwLetterColor,
        (unsigned)pTD->m_TextDrawData.dwBoxColor,
        pTD->m_rectArea.left, pTD->m_rectArea.bottom,
        pTD->m_rectArea.right, pTD->m_rectArea.top,
        (int)RsGlobal->maximumWidth, (int)RsGlobal->maximumHeight,
        pTD->GetText());
}

void CTextDrawPool::Draw()
{
    // Два прохода, как в клиенте 0.3.7 (оригинальный CTextDrawPool::DrawImage +
    // Draw): сначала ВСЕ изображения — спрайты стиля 4 и превью-модели стиля 5,
    // затем ВЕСЬ текст (стили 0..3). Внутри прохода порядок — по id, то есть по
    // порядку создания у сервера. В один проход по id подписи кнопок
    // ('trade' id 2093, 'exit' id 2094) уходили ПОД их же непрозрачную подложку
    // (ld_spac:white, id 2099, alpha 0xFF) и пропадали с экрана.
    static bool s_bDrawLogged[MAX_TEXT_DRAWS] = { false };
    static int  s_nLogged = 0;
    static int  s_nDrawn = 0;
    static int  s_nFrames = 0;

    for (int i = 0; i < MAX_TEXT_DRAWS; i++)
    {
        if (m_bSlotState[i] && m_pTextDraw[i] && m_pTextDraw[i]->IsImage()) {
            m_pTextDraw[i]->Draw();
            s_nDrawn++;
            if (!s_bDrawLogged[i]) {
                s_bDrawLogged[i] = true;
                s_nLogged++;
                LogTextDrawDraw(i, m_pTextDraw[i], true);
            }
        }
    }
    for (int i = 0; i < MAX_TEXT_DRAWS; i++)
    {
        if (m_bSlotState[i] && m_pTextDraw[i] && !m_pTextDraw[i]->IsImage()) {
            m_pTextDraw[i]->Draw();
            s_nDrawn++;
            if (!s_bDrawLogged[i]) {
                s_bDrawLogged[i] = true;
                s_nLogged++;
                LogTextDrawDraw(i, m_pTextDraw[i], false);
            }
        }
    }

    // ~5 секунд при 60 кадрах: рисуются ли текстдравы дальше или первый замер
    // поймал единственный кадр, после которого отрисовка прекратилась.
    if (++s_nFrames >= 300) {
        s_nFrames = 0;
        Log("[TDDRAW] за 300 кадров нарисовано %d, id замерено всего %d", s_nDrawn, s_nLogged);
        s_nDrawn = 0;
    }
}

void CTextDrawPool::DrawImage()
{
    /*for (int i = 0; i < MAX_TEXT_DRAWS; i++)
    {
        if (m_bSlotState[i]) {
            m_pTextDraw[i]->DrawImage();
        }
    }*/
}

// ========

void CTextDrawPool::SetSelectState(bool bState, uint32_t dwColor)
{
    if (bState) {
        m_bSelectState = true;
        // Цвет приходит от сервера как SA-MP 0xRRGGBBAA и хранится КАК ЕСТЬ:
        // байт-своп делается в момент подачи в движок (DrawDefault — CFont,
        // DrawTextureUV — квад), т.к. движок ждёт r,g,b,a в памяти, а у SA-MP
        // альфа лежит в младшем байте. Здесь раньше была «перестановка половин»
        // — она давала неверный цвет ещё до свопа.
        m_dwHoverColor = dwColor;
        m_wClickedTextDrawID = 0xFFFF;
        // HUD (радар, деньги) НЕ скрываем: на PC и в клиенте, с которого
        // переносим вид, HUD остаётся видимым поверх инвентаря.
        // pGame->DisplayHUD(false);  <- было, убираем
        pGame->FindPlayerPed()->TogglePlayerControllable(false);
    }
    else {
        // PC 0.3.7 R5 Disable(): selectedId=0xFFFF; SendClick(); — клиент
        // сообщает серверу об окончании селекта кликом по INVALID_TEXT_DRAW.
        // Это протокольное поведение, НЕ баг (проверено по декомпиляции R5).
        m_bSelectState = false;
        m_dwHoverColor = 0;
        m_wClickedTextDrawID = 0xFFFF;
        pGame->DisplayHUD(true);
        pGame->FindPlayerPed()->TogglePlayerControllable(true);

        SendClick();

        for (int i = 0; i < MAX_TEXT_DRAWS; i++)
        {
            if (m_bSlotState[i] && m_pTextDraw[i]) {
                CTextDraw* pTextDraw = m_pTextDraw[i];
                pTextDraw->m_bHovered = false;
                pTextDraw->m_dwHoverColor = 0;
            }
        }
    }
}

void CTextDrawPool::SendClick()
{
    RakNet::BitStream bsClick;
    bsClick.Write(m_wClickedTextDrawID);
    pNetGame->GetRakClient()->RPC(&RPC_ClickTextDraw, &bsClick, HIGH_PRIORITY, RELIABLE_ORDERED, 0, false, UNASSIGNED_NETWORK_ID, nullptr);
}

bool CTextDrawPool::onTouchEvent(int type, bool multi, int x, int y)
{
    if (m_bSelectState == false) return true;

    m_wClickedTextDrawID = 0xFFFF;
    m_fClickedDist = 1e30f;


    for (int i = 0; i < MAX_TEXT_DRAWS; i++)
    {
        if (m_bSlotState[i] && m_pTextDraw[i])
        {
            CTextDraw* pTextDraw = m_pTextDraw[i];
            pTextDraw->m_bHovered = false;
            pTextDraw->m_dwHoverColor = 0;

            if (pTextDraw->m_TextDrawData.byteSelectable)
            {
                switch (type)
                {
                    case 2:
                        if (IsPointInRect(x, y, &(pTextDraw->m_rectArea)))
                        {
                            return false;
                        }
                        break;
                    case 3:
                        /*m_wClickedTextDrawID = 0xFFFF;
                        pTextDraw->m_bHovered = true;
                        pTextDraw->m_dwHoverColor = m_dwHoverColor;
                        Log("x: %f, y:%f, %d",IsPointInRect(x, y, &pTextDraw->m_rectArea));*/
                        break;

                    case 1:
                        if (IsPointInRect(x, y, &pTextDraw->m_rectArea)) {
                            // Мобильный масштаб ×1.7 раздувает rect'ы соседних кнопок, и они
                            // перекрываются (exit лежит целиком внутри rect'а trade, слоты
                            // наезжают на стрелки и кнопку trade). Площадь тут не работает:
                            // exit всегда проигрывал trade. Выбираем кнопку, к ЦЕНТРУ которой
                            // палец ближе всего (в долях размера кнопки) — клик по видимой
                            // кнопке достаётся ей, а не перекрывающему соседу.
                            float w = pTextDraw->m_rectArea.right - pTextDraw->m_rectArea.left;
                            float h = pTextDraw->m_rectArea.top - pTextDraw->m_rectArea.bottom;
                            if (w < 1.0f) w = 1.0f;
                            if (h < 1.0f) h = 1.0f;
                            float cx = (pTextDraw->m_rectArea.left + pTextDraw->m_rectArea.right) * 0.5f;
                            float cy = (pTextDraw->m_rectArea.bottom + pTextDraw->m_rectArea.top) * 0.5f;
                            float dx = fabsf(x - cx) / (w * 0.5f);
                            float dy = fabsf(y - cy) / (h * 0.5f);
                            float fDist = (dx > dy) ? dx : dy;
                            if (m_wClickedTextDrawID == 0xFFFF || fDist < m_fClickedDist) {
                                m_fClickedDist = fDist;
                                m_wClickedTextDrawID = i;
                            }
                        }
                        break;
                }
            }
        }
    }

    if (m_wClickedTextDrawID != 0xFFFF)
    {
        Log("click sent to id %d", m_wClickedTextDrawID);
        SendClick();
        return false;
    }

    return true;
}

void CTextDrawPool::SnapshotProcess()
{
    if (!pNetGame || !pGame) return;
    if (pGame->IsGamePaused()) return;

    // ЗАМЕР b228 — СКОЛЬКО СТОИТ ПАЧКА СНИМКОВ.
    //
    // В логе открытия инвентаря (b227, прогон 00:12) видно 41 снимок в одну
    // секунду — 38 иконок предметов, два педа (большое превью и иконка ячейки) и
    // машина. Каждый снимок — это загрузка модели с её TXD, отдельный проход
    // камеры в свой растр и создание текстуры, и всё это падает на ОДИН кадр:
    // цикл ниже обходит все текстдравы подряд. Игрок описывает открытие
    // инвентаря словами «пару раз моргает, как будто несколько раз открывается».
    // Числа нужны, чтобы развести две версии: «кадр подвис на пачке» и «кадр
    // нормальный, а моргает что-то другое». Печатаем только те кадры, где работа
    // заметна (>= 20 мс) — иначе лог утонет в строках обычных кадров.
    const uint32_t dwT0 = GetTickCount();
    int nTaken = 0;
    for (int i = 0; i < MAX_TEXT_DRAWS; i++)
    {
        if (m_bSlotState[i] && m_pTextDraw[i]) {
            m_pTextDraw[i]->SnapshotProcess();
            nTaken++;
        }
    }
    const uint32_t dwDt = GetTickCount() - dwT0;
    if (dwDt >= 20) Log("[SNAPBATCH] текстдравов %d за %u мс", nTaken, dwDt);

    // ==== b229. УБОРКА СНИМКОВ У СКРЫТЫХ ТЕКСТДРАВОВ ====
    //
    // Скрытие (RPC 135) теперь не удаляет объект — иначе повторный показ панели
    // стоил бы новой отрисовки 40 иконок. Плата за это — живая текстура-снимок у
    // каждого скрытого текстдрава (растр до 512x512x4 = 1 МБ; панель инвентаря
    // это ~45 МБ). Пока игрок в меню, панель висит скрытой, поэтому снимки
    // освобождаем: сначала те, что скрыты дольше 30 секунд, затем — если скрытых
    // снимков всё ещё больше 96 — самые старые. Сам объект остаётся: если сервер
    // покажет его снова, снимок просто нарисуется заново (как было до b229).
    static int s_nSweepFrames = 0;
    if (++s_nSweepFrames < 60) return;
    s_nSweepFrames = 0;

    const uint32_t dwNow = GetTickCount();
    int nHiddenWithSnapshot = 0;

    for (int i = 0; i < MAX_TEXT_DRAWS; i++) {
        CTextDraw* pTextDraw = m_pTextDraw[i];
        if (!pTextDraw || !pTextDraw->IsHiddenByServer()) continue;
        if (m_bSlotState[i]) continue;   // показан — снимок трогать нельзя
        if (pTextDraw->m_TextDrawData.iTextureSlot == -1) continue;
        // b524: убираем ТОЛЬКО свои снимки (owned=true). Слот style 4 держит
        // ОБЩУЮ текстуру texdb (owned=false) — её освобождение оставляло ячейки
        // панели без заливки, и сквозь них был виден мир (белые полосы/решётки).
        if (!bTextDrawTextureOwned[pTextDraw->m_TextDrawData.iTextureSlot]) continue;

        if (dwNow - pTextDraw->GetHiddenTick() > 30000) {
            pTextDraw->FreeSnapshot();
            continue;
        }
        nHiddenWithSnapshot++;
    }

    while (nHiddenWithSnapshot > 96) {
        int iOldest = -1;
        uint32_t dwOldest = 0xFFFFFFFF;
        for (int i = 0; i < MAX_TEXT_DRAWS; i++) {
            CTextDraw* pTextDraw = m_pTextDraw[i];
            if (!pTextDraw || !pTextDraw->IsHiddenByServer()) continue;
            if (m_bSlotState[i]) continue;   // показан — снимок трогать нельзя
            if (pTextDraw->m_TextDrawData.iTextureSlot == -1) continue;
            if (!bTextDrawTextureOwned[pTextDraw->m_TextDrawData.iTextureSlot]) continue; // b524: только снимки
            if (pTextDraw->GetHiddenTick() < dwOldest) {
                dwOldest = pTextDraw->GetHiddenTick();
                iOldest = i;
            }
        }
        if (iOldest == -1) break;

        m_pTextDraw[iOldest]->FreeSnapshot();
        nHiddenWithSnapshot--;
    }
}