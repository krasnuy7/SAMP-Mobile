#include "../main.h"
#include "../game/game.h"
#include "../net/netgame.h"
#include "gui.h"
#include "../playertags.h"
#include "../net/playerbubblepool.h"
#include "../net/textlabelpool.h"
#include "../CDebugInfo.h"
// voice
#include "../voice/Plugin.h"
#include "../voice/MicroIcon.h"
#include "../voice/SpeakerList.h"
#include "../voice/Network.h"

#include "../gui/samp_widgets/voicebutton.h"
#include "game/Textures/TextureDatabaseRuntime.h"
#include "game/Streaming.h"
#include "game/Pools.h"
#include "../java/jniutil.h"
#include "obfuscate/str_obfuscator.hpp"
#include "game/sprite2d.h"   // b367: g_flkWhich — номер вызова renderDrawData за кадр

extern CNetGame* pNetGame;
extern CPlayerTags* pPlayerTags;
extern UI* pUI;
extern CJavaWrapper* pJavaWrapper;

UI::UI(const ImVec2& display_size, const std::string& font_path)
        : Widget(), ImGuiWrapper(display_size, font_path)
{
    UISettings::Initialize(display_size);
    this->setFixedSize(display_size);
}

bool UI::initialize()
{
    if (!ImGuiWrapper::initialize()) return false;

    m_splashScreen = new SplashScreen();
    this->addChild(m_splashScreen);
    m_splashScreen->setFixedSize(size());
    m_splashScreen->setPosition(ImVec2(0.0f, 0.0f));
    m_splashScreen->setVisible(true);

    m_chat = new Chat();
    this->addChild(m_chat);
    m_chat->setFixedSize(UISettings::chatSize());
    m_chat->setPosition(UISettings::chatPos());
    m_chat->setItemSize(UISettings::chatItemSize());
    m_chat->setVisible(false);

    m_buttonPanel = new ButtonPanel();
    this->addChild(m_buttonPanel);
    m_buttonPanel->setFixedSize(UISettings::buttonPanelSize());
    m_buttonPanel->setPosition(UISettings::buttonPanelPos());
    m_buttonPanel->setVisible(false);

    m_voiceButton = new VoiceButton();
    this->addChild(m_voiceButton);
    m_voiceButton->setFixedSize(UISettings::buttonVoiceSize());
    m_voiceButton->setPosition(UISettings::buttonVoicePos());
    m_voiceButton->setVisible(false);

    m_spawn = new Spawn();
    this->addChild(m_spawn);
    m_spawn->setFixedSize(UISettings::spawnSize());
    m_spawn->setPosition(UISettings::spawnPos());
    m_spawn->setVisible(false);

    m_dialog = new Dialog();
    this->addChild(m_dialog);
    m_dialog->setVisible(false);
    m_dialog->setMinSize(UISettings::dialogMinSize());
    m_dialog->setMaxSize(UISettings::dialogMaxSize());

    m_keyboard = new Keyboard();
    this->addChild(m_keyboard);
    m_keyboard->setFixedSize(UISettings::keyboardSize());
    m_keyboard->setPosition(UISettings::keyboardPos());
    m_keyboard->setVisible(false);

    m_playerTabList = new PlayerTabList();
    this->addChild(m_playerTabList);
    m_playerTabList->setMinSize(UISettings::dialogMinSize());
    m_playerTabList->setMaxSize(UISettings::dialogMaxSize());
    m_playerTabList->setVisible(false);

    label = new Label(" ", ImColor(1.0f, 1.0f, 1.0f), true, UISettings::fontSize() / 2);
    pUI->addChild(label);

    label2 = new Label(" ", ImColor(1.0f, 1.0f, 1.0f), true, UISettings::fontSize() / 2);
    pUI->addChild(label2);

    label3 = new Label(" ", ImColor(1.0f, 1.0f, 1.0f), true, UISettings::fontSize() / 2);
    pUI->addChild(label3);

    label4 = new Label(" ", ImColor(1.0f, 1.0f, 1.0f), true, UISettings::fontSize() / 2);
    pUI->addChild(label4);

    Label* d_label1;

    d_label1 = new Label(cryptor::create("SA:MP 2.11 (arm64-v8a)").decrypt(), ImColor(1.0f, 1.0f, 1.0f), true, UISettings::fontSize() / 3);
    this->addChild(d_label1);
    d_label1->setPosition(ImVec2(3.0, 3.0));

    m_debugInfo = new CDebugInfo();

    return true;
}

void UI::render()
{
    g_flkWhich = 2;   // b367: это ГЛАВНЫЙ слой (позже в кадре) — метка другого цвета
    ImGuiWrapper::render();

    // b368: ДИАГНОСТИКА МЕРЦАНИЯ (fx.ini flkdup=1, переключается на ходу).
    // Отдаём ТОТ ЖЕ кадр ImGui в очередь ВТОРОЙ раз. Если мерцание пропадёт —
    // теряется ОТДЕЛЬНАЯ команда нашего слоя в кольце очереди (две копии гибнут
    // независимо, и вторая остаётся на экране); если останется — теряется кадр
    // целиком (шов GT↔RQ или показ), и копать надо там.
    // Цена: ~210 КБ лишних команд на кадр (~12 МБ/с при 60 к/с) — терпимо.
    if (g_flkDup && ImGui::GetDrawData())
        renderDrawData(ImGui::GetDrawData());

    // ПРИБОР (b309): «сел пассажиром — весь наш слой пропал» (чат, кнопки,
    // клавиатура разом) при живом движковом HUD. Раз в секунду и немедленно
    // при любом изменении пишем, сколько вершин ушло в кадр ImGui и флаги
    // видимости виджетов. Вершин 0 при root=1 = кадр пуст НЕ из-за видимости
    // (дело в ImGui/RW-отрисовке); root=0 = корень кто-то скрыл.
    {
        extern CGame* pGame;

        static int s_nLastVtx = -1;
        static int s_nLastFlags = -1;
        static uint32_t s_dwLastPrint = 0;

        ImDrawData* pDrawData = ImGui::GetDrawData();
        int nVtx = pDrawData ? pDrawData->TotalVtxCount : -1;

        int nFlags = (visible() ? 1 : 0)
            | (m_chat->visible() ? 2 : 0)
            | (m_buttonPanel->visible() ? 4 : 0)
            | (m_keyboard->visible() ? 8 : 0)
            | (m_dialog->visible() ? 16 : 0)
            | (m_playerTabList->visible() ? 32 : 0);

        uint32_t dwNow = GetTickCount();
        bool bChange = (nFlags != s_nLastFlags
            || (nVtx == 0 && s_nLastVtx > 0)
            || (nVtx > 0 && s_nLastVtx == 0));

        if (bChange || dwNow - s_dwLastPrint >= 1000)
        {
            s_dwLastPrint = dwNow;
            Log("[UIDRAW] вершин %d; root=%d чат=%d кнопки=%d клава=%d диалог=%d таб=%d; пауза=%d%s",
                nVtx,
                (nFlags & 1) ? 1 : 0, (nFlags & 2) ? 1 : 0, (nFlags & 4) ? 1 : 0,
                (nFlags & 8) ? 1 : 0, (nFlags & 16) ? 1 : 0, (nFlags & 32) ? 1 : 0,
                (pGame && pGame->IsGamePaused()) ? 1 : 0,
                bChange ? " (смена)" : "");
        }

        s_nLastVtx = nVtx;
        s_nLastFlags = nFlags;
    }

    renderDebug();

    ProcessPushedTextdraws();

    if (m_bNeedClearMousePos) {
        ImGuiIO& io = ImGui::GetIO();
        io.MousePos = ImVec2(-1, -1);
        m_bNeedClearMousePos = false;
    }
}

void UI::shutdown()
{
    if (m_debugInfo)
    {
        m_debugInfo->Shutdown(this);
        delete m_debugInfo;
        m_debugInfo = nullptr;
    }

    ImGuiWrapper::shutdown();
}

// Мировой слой — ники игроков и 3D-надписи — рисуется ОТДЕЛЬНЫМ кадром ImGui
// ДО текстдравов (вызов из Render2dStuff_hook, game/hooks.cpp).
//
// Почему так. Эти надписи привязаны к мировым координатам, то есть по природе
// своей относятся к 3D-проходу. В PC-клиенте 0.3.7 CPlayerTags::Render и пул
// 3D-меток отрабатывают РАНЬШЕ текстдравов, поэтому открытая панель инвентаря
// их перекрывает. У нас же весь слой ImGui флашился одним куском в самом конце
// кадра — после CTextDrawPool::Draw(), — и ники висели ПОВЕРХ инвентаря.
// (В форке Black Russia ровно тот же дефект: их pGUI->Render() вызывается из
//  Render2dStuffAfterFade, то есть тоже после текстдравов. Ориентируемся на
//  поведение PC-клиента, а не форка.)
//
// Сдвинуть сюда ВЕСЬ слой ImGui нельзя: мобильные кнопки и чат обязаны
// оставаться поверх инвентаря (это уже проверялось, см. Render2dStuff_hook),
// поэтому мировой слой выделен в отдельный кадр ImGui и флашится отдельно.
void UI::renderWorldLayer()
{
    if (!visible()) return;

    ImGui::NewFrame();

    if (pPlayerTags) pPlayerTags->Render(renderer());

    // 3D-надписи сервера (Create3DTextLabel)
    if (pNetGame && pNetGame->GetTextLabelPool())
        pNetGame->GetTextLabelPool()->Render(renderer());

    // b498: say-текст над головой (чат). Рисуем в МИРОВОМ слое — до текстдравов,
    // иначе баблы висели бы поверх инвентаря (§13.6).
    if (pNetGame && pNetGame->GetPlayerBubblePool())
        pNetGame->GetPlayerBubblePool()->Render(renderer());

    ImGui::EndFrame();
    ImGui::Render();
    g_flkWhich = 1;   // b367: это МИРОВОЙ слой — метка прибора будет другого цвета
    renderDrawData(ImGui::GetDrawData());
}

void UI::drawList()
{
    if (!visible()) return;

    draw(renderer());
}

void UI::touchEvent(const ImVec2& pos, TouchType type)
{
    if (m_keyboard->visible() && m_keyboard->contains(pos))
    {
        m_keyboard->touchEvent(pos, type);
        return;
    }

    if (m_dialog->visible() && m_dialog->contains(pos))
    {
        m_dialog->touchEvent(pos, type);
        return;
    }

    Widget::touchEvent(pos, type);
}

enum eTouchType
{
    TOUCH_POP = 1,
    TOUCH_PUSH = 2,
    TOUCH_MOVE = 3
};

bool UI::OnTouchEvent(int type, bool multi, int x, int y)
{
    ImGuiIO& io = ImGui::GetIO();

    VoiceButton* vbutton = pUI->voicebutton();
    switch (type)
    {
        case TOUCH_PUSH:
            io.MousePos = ImVec2(x, y);
            io.MouseDown[0] = true;
            break;

        case TOUCH_POP:
            io.MouseDown[0] = false;
            m_bNeedClearMousePos = true;
            break;

        case TOUCH_MOVE:
            io.MousePos = ImVec2(x, y);
            break;
    }

    return true;
}

#include "../settings.h"
extern CGame *pGame;
extern CSettings* pSettings;

void UI::renderDebug()
{
    if (m_debugInfo)
    {
        m_debugInfo->Render(this);
    }
}

void UI::PushToBufferedQueueTextDrawPressed(uint16_t textdrawId)
{
    BUFFERED_COMMAND_TEXTDRAW* pCmd = m_BufferedCommandTextdraws.WriteLock();

    pCmd->textdrawId = textdrawId;

    m_BufferedCommandTextdraws.WriteUnlock();
}

void UI::ProcessPushedTextdraws()
{
    BUFFERED_COMMAND_TEXTDRAW* pCmd = nullptr;
    while (pCmd = m_BufferedCommandTextdraws.ReadLock())
    {
        RakNet::BitStream bs;
        bs.Write(pCmd->textdrawId);
        pNetGame->GetRakClient()->RPC(&RPC_ClickTextDraw, &bs, HIGH_PRIORITY, RELIABLE_SEQUENCED, 0, false, UNASSIGNED_NETWORK_ID, 0);
        m_BufferedCommandTextdraws.ReadUnlock();
    }
}