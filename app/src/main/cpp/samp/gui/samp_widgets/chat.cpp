#include "../gui.h"
#include "../../main.h"
#include "../../game/game.h"
#include "../../net/netgame.h"
#include <algorithm>
#include <cstdio>
#include "../settings.h"
#include "java/jniutil.h"

extern UI* pUI;
extern CGame* pGame;
extern CNetGame* pNetGame;
extern CSettings* pSettings;
extern CJavaWrapper *pJavaWrapper;

Chat::Chat()
        : ListBox()
{
    // b546 (18.11.2026): строки чата переносятся по словам — высота у каждой своя.
    this->setVariableItemHeight(true);
}

// b546 (18.11.2026): ПЕРЕНОС ДЛИННЫХ СТРОК ЧАТА. Раньше строка обрезалась
// клипом на краю чата (до правки — рисовалась поверх денег/здоровья). Теперь
// слова переносятся на следующую строку по ширине чата; теги {RRGGBB} не рвём
// (они без пробелов и нулевой ширины — calculateTextSize их пропускает).
std::string Chat::wrapText(const std::string& text, float maxWidth) const
{
    if (!pUI || !pUI->renderer() || maxWidth <= 1.0f) return text;

    ImGuiRenderer* r = pUI->renderer();
    const float fs = UISettings::fontSize() / 2.0f;

    std::string out;
    std::string line;
    size_t i = 0;
    const size_t n = text.size();

    while (i < n)
    {
        const size_t sp = text.find(' ', i);
        const size_t end = (sp == std::string::npos) ? n : sp;
        const std::string word = text.substr(i, end - i);

        if (!word.empty())
        {
            const std::string cand = line.empty() ? word : (line + " " + word);
            const float w = r->calculateTextSize(cand, fs).x;
            if (!line.empty() && w > maxWidth)
            {
                out += line;
                out += '\n';
                line = word;
            }
            else line = cand;
        }

        if (sp == std::string::npos) break;
        i = sp + 1;
    }

    out += line;
    return out;
}

void Chat::addChatMessage(const std::string& message, const std::string& nick, const ImColor& nick_color)
{
    addPlayerMessage(message, nick, nick_color);
}

void Chat::addInfoMessage(const std::string& format, ...)
{
    char tmp_buf[512];

    va_list args;
    va_start(args, format);
    vsprintf(tmp_buf, format.c_str(), args);
    va_end(args);

    addMessage(std::string(tmp_buf), ImColor(0x00, 0xc8, 0xc8));
}

void Chat::addDebugMessage(const std::string& format, ...)
{
    char tmp_buf[512];

    va_list args;
    va_start(args, format);
    vsprintf(tmp_buf, format.c_str(), args);
    va_end(args);

    addMessage(std::string(tmp_buf), ImColor(0xbe, 0xbe, 0xbe));
}

void Chat::addClientMessage(const std::string& message, const ImColor& color)
{
    addMessage(message, color);
}

void Chat::addMessage(const std::string& message, const ImColor& color)
{
    if (this->itemsCount() > UISettings::chatMaxMessages())
    {
        this->removeItem(0);
    }

    // b546: перенос по ширине чата (клип остаётся страховкой).
    const std::string wrapped = wrapText(message, UISettings::chatSize().x - 8.0f);
    MessageItem* item = new MessageItem(wrapped, color);
    this->addItem(item);
    /*if(!active())*/ this->setScrollY(1.0f);
}

void Chat::addPlayerMessage(const std::string& message, const std::string& nick, const ImColor& nick_color)
{
    if (this->itemsCount() > UISettings::chatMaxMessages())
    {
        this->removeItem(0);
    }

    // b546: ник и текст — ОДНА строка с цветовыми тегами, чтобы перенос работал
    // по всей строке (раньше это были два отдельных Label).
    char szTag[16];
    snprintf(szTag, sizeof(szTag), "{%02X%02X%02X}",
             (unsigned)(nick_color.Value.x * 255.0f),
             (unsigned)(nick_color.Value.y * 255.0f),
             (unsigned)(nick_color.Value.z * 255.0f));
    const std::string combined = std::string(szTag) + nick + "{FFFFFF}: " + message;
    const std::string wrapped = wrapText(combined, UISettings::chatSize().x - 8.0f);

    MessageItem* item = new MessageItem(wrapped, ImColor(1.0f, 1.0f, 1.0f));
    this->addItem(item);
    /*if(!active())*/ this->setScrollY(1.0f);
}

void Chat::draw(ImGuiRenderer* renderer)
{
    // b545 (18.11.2026): клип по рамке чата. Раньше длинные строки сервера
    // рисовались ЗА пределы чата — поверх денег и полосы здоровья. Теперь
    // строка обрывается на правом краю чата.
    renderer->pushClipRect(absolutePosition(), absolutePosition() + size(), true);
    ListBox::draw(renderer);
    renderer->popClipRect();
}

void Chat::activateEvent(bool active)
{
    // b545: прокрутка чата включена ВСЕГДА. Раньше её включал только pop внутри
    // чата (activate), поэтому первый свайп по неактивному чату не листал.
    this->setScrollable(true);
}

void Chat::touchMoveEvent(const ImVec2& delta)
{
    // b545: отличаем свайп от тапа — после свайпа не открываем клавиатуру.
    if (delta.y != 0.0f) m_bScrolled = true;
    ListBox::touchMoveEvent(delta);
}

void Chat::touchPopEvent()
{
    // ПРИБОР (b306): тап дошёл до чата? Если в логе тапов нет — событие
    // не доезжает до виджета (вопрос к пайплайну тача), если есть, а
    // клавиатуры нет — вопрос к показу.
    Log("[CHAT] тап по чату (tablist %d)", (int)pUI->playertablist()->visible());
    if (pUI->playertablist()->visible()) { m_bScrolled = false; return; }

    // b545: свайп = прокрутка истории, клавиатуру не открываем.
    if (m_bScrolled)
    {
        m_bScrolled = false;
        return;
    }

    pUI->keyboard()->show(this);
}

void Chat::keyboardEvent(const std::string& input)
{
    // ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): проверка чекпоинта БЕЗ сервера.
    // За две сессии (b168 и b169) сервер не прислал ни одного RPC 107/38 (Set/
    // SetRaceCheckpoint) — проверено логом [RPC-IN], который стоит в
    // RakPeer::HandleRPCPacket ВЫШЕ разбора id. Значит исправленный опкод 0x06D5
    // (см. CGame::SetCheckpointInformation) не на чем было проверить. Эти две
    // команды перехватываются локально и НЕ уходят на сервер:
    //   /cp    — поставить чекпоинт в 15 м перед игроком (тип 0, красный цилиндр)
    //   /cpoff — снять его
    // ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): подбор цвета/прозрачности чекпоинта
    // на живую, без пересборки. Движок берёт цвет из таблицы 0x9f2878, где
    // альфа = 0x64 (100/255 = 39 %), и на мобильном рендере цилиндр выходит
    // почти бесцветным — видно только верхнюю полоску и нижнее кольцо.
    //   /cpcol 255 0 0 255   — плотный красный
    //   /cpcol 255 0 0 160   — полупрозрачный красный
    //   /cpcol 255 255 255 255 — белый (проверка, что цвет вообще применяется)
    if (input.rfind("/cpcol", 0) == 0)
    {
        int r = -1, g = -1, b = -1, a = -1;

        if (sscanf(input.c_str(), "/cpcol %d %d %d %d", &r, &g, &b, &a) == 4 && pGame)
        {
            r = std::min(255, std::max(0, r));
            g = std::min(255, std::max(0, g));
            b = std::min(255, std::max(0, b));
            a = std::min(255, std::max(0, a));

            Log("[CP] /cpcol %d %d %d %d", r, g, b, a);
            pGame->SetCheckpointColor((uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a);
        }
        else
        {
            Log("[CP] формат: /cpcol R G B A (0..255), напр. /cpcol 255 0 0 255");
        }
        return;
    }

    // ВРЕМЕННАЯ ДИАГНОСТИКА (14.09.2026): живой подбор высоты цилиндра.
    // Игрок по маркеру /gps: «он ниже, но до земли не достаёт» — низ цилиндра не
    // совпадает с точкой A, которую мы передаём. Двигаем основание и сразу
    // пересоздаём чекпоинт, без пересборки:
    //   /cpz 0     — как сейчас      /cpz -0.4 — опустить на 40 см
    //   /cpz 0.4   — поднять на 40 см
    bool bPlaceCp = (input == "/cp");
    if (input.rfind("/cpz", 0) == 0)
    {
        float fDz = 0.0f;
        if (pGame && sscanf(input.c_str(), "/cpz %f", &fDz) == 1)
        {
            pGame->m_fCylinderZOffset = fDz;
            Log("[CP] /cpz: основание цилиндра сдвинуто по Z на %.2f", fDz);
            bPlaceCp = true;
        }
        else
        {
            Log("[CP] формат: /cpz <метры>, напр. /cpz -0.4");
        }
    }

    if (bPlaceCp || input == "/cpoff")
    {
        if (pGame)
        {
            if (input == "/cpoff")
            {
                Log("[CP] /cpoff: снимаю чекпоинт");
                pGame->m_bCheckpointsEnabled = false;
            }
            else
            {
                CPlayerPed* pPlayerPed = pGame->FindPlayerPed();
                if (pPlayerPed && pPlayerPed->m_pPed)
                {
                    CVector vecPos = pPlayerPed->m_pPed->GetPosition();
                    CVector vecFwd = pPlayerPed->m_pPed->GetForward();

                    // Направление берём только по земле, высоту оставляем как у игрока.
                    vecFwd.z = 0.0f;
                    if (vecFwd.Magnitude2D() < 0.01f) vecFwd = CVector(1.0f, 0.0f, 0.0f);
                    vecFwd.Normalise();

                    CVector vecCp;
                    vecCp.x = vecPos.x + vecFwd.x * 15.0f;
                    vecCp.y = vecPos.y + vecFwd.y * 15.0f;
                    vecCp.z = vecPos.z;

                    CVector vecSize(2.0f, 2.0f, 2.0f);

                    Log("[CP] /cp: игрок %.2f %.2f %.2f -> чекпоинт %.2f %.2f %.2f (низ цилиндра %.2f, смещение %.2f)",
                        vecPos.x, vecPos.y, vecPos.z, vecCp.x, vecCp.y, vecCp.z,
                        vecCp.z + pGame->m_fCylinderZOffset, pGame->m_fCylinderZOffset);

                    pGame->SetCheckpointInformation(&vecCp, &vecSize);
                    pGame->m_bCheckpointsEnabled = true;
                }
                else
                {
                    Log("[CP] /cp: пед игрока ещё не создан");
                }
            }
        }
        return;
    }

    if (input.length() > 0 && pNetGame)
    {
        if (input[0] == '/') pNetGame->SendChatCommand(input.c_str());
        else pNetGame->SendChatMessage(input.c_str());
    }
}