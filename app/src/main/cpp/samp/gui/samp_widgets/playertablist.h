#pragma once

#include "dialogs/tablistwidget.h"

class PlayerTabList : public Widget
{
public:
    PlayerTabList();

    void show();
    void hide();
    void refresh();   // b543: пересборка строк по свежим Score/Ping

    void assemble();

    virtual void performLayout() override;
    virtual void draw(ImGuiRenderer* renderer) override;
    virtual void activateEvent(bool active) override;

private:
    TabListWidget* m_tabList;
    Label* m_lServerName;
    Label* m_lTotalPlayers;
    uint32_t m_nScoresVersion;   // b543: какую версию Score/Ping уже показали
};