#include "../gui.h"
#include "../../game/game.h"
#include "../../net/netgame.h"
#include "../../main.h"


#include <iomanip>

extern UI* pUI;
extern CGame* pGame;
extern CNetGame* pNetGame;

PlayerTabList::PlayerTabList()
{
    m_tabList = nullptr;
    m_lServerName = nullptr;
    m_lTotalPlayers = nullptr;
    m_nScoresVersion = 0;
}

void PlayerTabList::show()
{
    if (visible()) return;
    if (!pNetGame) return;

    pNetGame->UpdatePlayerScoresAndPings();

    m_lServerName = new Label("", ImColor(1.0f, 1.0f, 1.0f), false, UISettings::fontSize() / 2);
    this->addChild(m_lServerName);

    m_lTotalPlayers = new Label("", ImColor(1.0f, 1.0f, 1.0f), false, UISettings::fontSize() / 2);
    this->addChild(m_lTotalPlayers);

    m_tabList = new TabListWidget();
    this->addChild(m_tabList);

    this->assemble();
    this->performLayout();

    // b543: запомнили, какую версию Score/Ping показали сейчас; ответ сервера
    // (RPC 155) придёт позже и поднимет версию — draw() пересоберёт строки.
    m_nScoresVersion = pNetGame->GetPlayerPool()->GetScoresVersion();

    pGame->EnableGameInput(false);
    pUI->keyboard()->setVisible(false);


    setVisible(true);
}

void PlayerTabList::hide()
{

    if (m_tabList != nullptr) {
        this->removeChild(m_tabList);
        m_tabList = nullptr;
    }

    if (m_lServerName != nullptr) {
        this->removeChild(m_lServerName);
        m_lServerName = nullptr;
    }

    if (m_lTotalPlayers != nullptr) {
        this->removeChild(m_lTotalPlayers);
        m_lTotalPlayers = nullptr;
    }

    pGame->EnableGameInput(true);
    setVisible(false);
}

// b543 (18.11.2026): Score/Ping в списке не обновлялись после ответа сервера.
// show() шлёт запрос RPC 155 и СРАЗУ собирает строки из кэша — на первом
// открытии кэш пуст, значения появлялись только при повторном открытии.
// Теперь, как только RPC обновил данные (версия в пуле выросла), строки
// пересобираются на месте, с сохранением прокрутки.
void PlayerTabList::refresh()
{
    if (!visible() || !m_tabList || !pNetGame) return;

    ImVec2 vecScroll(0.0f, 0.0f);
    if (!m_tabList->children().empty())
        vecScroll = m_tabList->children()[0]->position();

    m_tabList->clear();
    this->assemble();
    this->performLayout();

    /* вернуть прокрутку: performLayout ставит панель в 0 */
    if (!m_tabList->children().empty())
    {
        Widget* pPanel = m_tabList->children()[0];
        ImVec2 pos = pPanel->position();
        pos.y = vecScroll.y;

        const float fMinY = m_tabList->height() - pPanel->height();
        if (pos.y < fMinY) pos.y = fMinY;
        if (pos.y > 0.0f) pos.y = 0.0f;

        pPanel->setPosition(pos);
    }
}

std::string int_to_hex(int val)
{
    char hex[20];
    sprintf(hex, "%02X", val);
    return std::string(hex);
}

void PlayerTabList::assemble()
{
    CPlayerPool* pPlayerPool = pNetGame->GetPlayerPool();
    CLocalPlayer* pLocalPlayer = pPlayerPool->GetLocalPlayer();

    std::stringstream ss;
    ss << "Players: " << pPlayerPool->GetTotalPlayers();

    /*  */
    m_lServerName->setText(Encoding::cp2utf(pNetGame->m_szHostName));
    m_lTotalPlayers->setText(ss.str());

    std::stringstream data;
    /* head */
    data << "ID\tNickname\tScore\tPing\n";

    /* local player */
    ImColor lc = UI::fixcolor(pLocalPlayer->GetPlayerColorAsRGBA());
    std::string localColorTag = "{" +
                                int_to_hex((int)(lc.Value.x * 255.0f)) +
                                int_to_hex((int)(lc.Value.y * 255.0f)) +
                                int_to_hex((int)(lc.Value.z * 255.0f)) + "}";

    data <<
         /* playerid */
         localColorTag << pPlayerPool->GetLocalPlayerID() << "\t" <<
         /* name */
         localColorTag << pPlayerPool->GetLocalPlayerName() << "\t" <<
         /* score */
         localColorTag << pPlayerPool->GetLocalPlayerScore() << "\t" <<
         /* ping */
         localColorTag << pPlayerPool->GetLocalPlayerPing() << "\n";

    std::string remoteColorTag;

    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        // remote player активен
        if (pPlayerPool->GetAt(i) && !pPlayerPool->IsPlayerNPC(i))
        {
            ImColor rc = UI::fixcolor(pPlayerPool->GetAt(i)->GetPlayerColor());
            remoteColorTag = "{" +
                             int_to_hex((int)(rc.Value.x * 255.0f)) +
                             int_to_hex((int)(rc.Value.y * 255.0f)) +
                             int_to_hex((int)(rc.Value.z * 255.0f)) + "}";

            data <<
                 /* playerid */
                 remoteColorTag << i << "\t" <<
                 /* name */
                 remoteColorTag << pPlayerPool->GetPlayerName(i) << "\t" <<
                 /* score */
                 remoteColorTag << pPlayerPool->GetPlayerScore(i) << "\t" <<
                 /* ping */
                 remoteColorTag << pPlayerPool->GetPlayerPing(i) << "\n";
        }
    }

    m_tabList->assemble(data.str());
}

void PlayerTabList::performLayout()
{
    if (m_tabList == nullptr) return;

    float header_height = UISettings::padding() + UISettings::fontSize() + UISettings::padding();

    m_tabList->setMinSize(this->minSize() - ImVec2(0.0f, header_height));
    m_tabList->setMaxSize(this->maxSize() - ImVec2(0.0f, header_height));
    m_tabList->performLayout();

    m_lServerName->performLayout();
    m_lServerName->setPosition(ImVec2(UISettings::padding(), UISettings::padding()));

    m_lTotalPlayers->performLayout();
    m_lTotalPlayers->setPosition(ImVec2(m_tabList->width() - (m_lTotalPlayers->width() + UISettings::padding()), UISettings::padding()));

    m_tabList->setPosition(ImVec2(0.0f, header_height));

    Log("m_tabList size: %d, %d", m_tabList->size().x, m_tabList->size().y);

    this->setSize(m_tabList->size() + ImVec2(0.0f, header_height));

    this->setPosition(ImVec2(
            (parent()->width() - width()) / 2,
            (parent()->height() - height()) / 2));
}

void PlayerTabList::draw(ImGuiRenderer* renderer)
{
    // b543 (18.11.2026): живое обновление Score/Ping. Пока список открыт,
    // проверяем версию данных в пуле; выросла — пересобираем строки.
    if (visible() && m_tabList && pNetGame && pNetGame->GetPlayerPool())
    {
        const uint32_t dwVer = pNetGame->GetPlayerPool()->GetScoresVersion();
        if (dwVer != m_nScoresVersion)
        {
            m_nScoresVersion = dwVer;
            this->refresh();
        }
    }

    renderer->pushClipRect(absolutePosition(), absolutePosition() + size(), true);
    renderer->drawRect(absolutePosition(), absolutePosition() + size(), UISettings::dialogBackgroundColor(), true);
    Widget::draw(renderer);
    renderer->popClipRect();
}

void PlayerTabList::activateEvent(bool active)
{
    if (active == false) {
        this->hide();
    }
}