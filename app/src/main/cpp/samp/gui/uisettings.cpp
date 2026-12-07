#define IMGUI_DEFINE_MATH_OPERATORS
#include "vendor/imgui/imgui.h"
#include "vendor/imgui/imgui_internal.h"

#include <string>
#include "uisettings.h"
#include "main.h"
#include "settings.h"

extern CSettings* pSettings;

/* scaling */
ImVec2 UISettings::m_baseSize = ImVec2(640.0f, 480.0f);
ImVec2 UISettings::m_scaleFactor = ImVec2(1.0f, 1.0f);

/* font */
float UISettings::m_fontSize = 30.0f;//26.0f;//24.0f;
float UISettings::m_outlineSize = 2.0f;

/* ////////////////// pos & size ////////////////// */

/* widgets */
float UISettings::m_padding = 15.0f;

/* keyboard */
ImVec2 UISettings::m_keyboardPos = ImVec2(0.0f, 220.0f/*180.0f*/);
ImVec2 UISettings::m_keyboardSize = ImVec2(640.0f, 300.0f);//ImVec2(640.0f, 300.0f);
float UISettings::m_keyboardRowHeight = 52.0f;//52.0f;

/* splashscreen */
ImVec2 UISettings::m_splashscreenLogoPos;
ImVec2 UISettings::m_splashscreenLogoSize = ImVec2(640.0f, 480.0f);
ImVec2 UISettings::m_splashScreenPBarPos = ImVec2(100.0f, 460.0f);//ImVec2(100.0f, 380.0f);
ImVec2 UISettings::m_splashScreenPBarSize = ImVec2(440.0f, 10.0f);

/* chat */
int UISettings::m_chatDispMesssages = 9;
int UISettings::m_chatMaxMessages = 30;
ImVec2 UISettings::m_chatPos = ImVec2(98.0f, 45.0f);
ImVec2 UISettings::m_chatSize = ImVec2(299.0f, 0.0f);
ImVec2 UISettings::m_chatItemSize = ImVec2(400.0f, 13.0f);

/* spawn */
ImVec2 UISettings::m_spawnPos = ImVec2(200.0f, 420.0f);
ImVec2 UISettings::m_spawnSize = ImVec2(240.0f, 50.0f);

/* nametag */
ImVec2 UISettings::m_nametagBarSize = ImVec2(25.0f, 6.0f);

/* dialog */
ImVec2 UISettings::m_dialogButtonPanelSize = ImVec2(150.0f, 45.0f);
ImVec2 UISettings::m_dialogMinSize = ImVec2(150.0f, 120.0f);
ImVec2 UISettings::m_dialogMaxSize = ImVec2(620.0f, 400.0f);
float UISettings::m_dialogTitleHeight = 20.0f;
float UISettings::m_dialogListItemHeight = 30.0f;

/* buttonpanel */
ImVec2 UISettings::m_buttonPanelPos = ImVec2(5.0f, 150.0f/*150.0f*/);
ImVec2 UISettings::m_buttonPanelSize = ImVec2(380.0f/*250.0f*//*180.0f*//*250.0f*/, 50.0f); //ImVec2(120.0f, 45.0f);

/* voice button */
ImVec2 UISettings::m_buttonVoicePos = ImVec2(500.0f, 180.0f/*170.0f*/);
ImVec2 UISettings::m_buttonVoiceSize = ImVec2(55.0f, 80.0f);

/* ////////////////// colors ////////////////// */

/* button — стиль эталона (SAMP Unity): тёмная заливка, светлая рамка,
   акцентная вкладка. b533 (16.11.2026).
   18.11.2026: акцент сменён с оранжевого #F59132 на #5D87FF (игрок). */
ImColor UISettings::m_buttonColor = ImColor(0.04f, 0.05f, 0.06f, 0.55f);
ImColor UISettings::m_buttonFocusedColor = ImColor(0.365f, 0.529f, 1.0f, 0.70f);
ImColor UISettings::m_buttonBorderColor = ImColor(0.90f, 0.90f, 0.90f, 0.55f);
ImColor UISettings::m_buttonTabColor = ImColor(0.365f, 0.529f, 1.0f, 0.95f);

/* keyboard */
ImColor UISettings::m_keyboardBackgroundColor = ImColor(0, 0, 0, 150);

/* dialog */
ImColor UISettings::m_dialogBackgroundColor = ImColor(0, 0, 0, 200);
ImColor UISettings::m_dialogTitleBackgroundColor = ImColor(0, 0, 0, 200);/*ImColor(0xF5, 0x91, 0x32);*/// ImColor(50, 50, 50, 255);

void UISettings::Initialize(const ImVec2& display_size)
{
	if(!pSettings) return;
	
	m_scaleFactor = display_size / m_baseSize;

	/* chat line count */
	m_chatDispMesssages = pSettings->Get().iChatMaxMessages;

	/* font */
	m_fontSize *= m_scaleFactor.y;

	/* keyboard */
	m_keyboardSize = m_keyboardSize * m_scaleFactor;
	m_keyboardPos = m_keyboardPos * m_scaleFactor;
	m_keyboardRowHeight *= m_scaleFactor.y;

	/* splashscreen */
	m_splashscreenLogoSize = m_splashscreenLogoSize * m_scaleFactor;
	m_splashscreenLogoPos = ImVec2(0.0f, 0.0f);
	m_splashScreenPBarPos = m_splashScreenPBarPos * m_scaleFactor;
	m_splashScreenPBarSize = m_splashScreenPBarSize * m_scaleFactor;

	/* chat */
	m_chatPos = m_chatPos * m_scaleFactor;
	m_chatSize.y = m_chatItemSize.y * m_chatDispMesssages;
	m_chatSize = m_chatSize * m_scaleFactor;
	// b545 (18.11.2026): правый край чата — ДО блока денег/жизней/иконок.
	// Раньше ширина бралась из base 299 и была случайной относительно экрана:
	// на 2400 px чат либо не дотягивал, либо (при длинных строках) рисовался
	// поверх денег и здоровья. Теперь правый край = 78% ширины экрана.
	if (display_size.x > m_chatPos.x + 100.0f)
	{
		const float fRight = display_size.x * 0.78f;
		if (fRight > m_chatPos.x + 100.0f)
			m_chatSize.x = fRight - m_chatPos.x;
	}
	// b546: высота чата = ровно N строк ШРИФТА ЧАТА. Старая мерка (13 px на
	// строку) меньше реальной высоты строки (fontSize/2) — последняя строка
	// подрезалась по нижней кромке после переноса по словам.
	// b548 (18.11.2026): по просьбе игрока — чат выше (8 строк) и отступ от
	// верхней кромки экрана ровно 5 px.
	m_chatPos.y = 5.0f;
	m_chatSize.y = (m_fontSize / 2.0f) * 8.0f;
	m_chatItemSize = m_chatItemSize * m_scaleFactor;

	/* spawn */
	m_spawnPos = m_spawnPos * m_scaleFactor;
	m_spawnSize = m_spawnSize * m_scaleFactor;

	/* nametag */
	m_nametagBarSize = m_nametagBarSize * m_scaleFactor;

	/* dialog */
	m_dialogButtonPanelSize = m_dialogButtonPanelSize * m_scaleFactor;
	m_dialogMinSize = m_dialogMinSize * m_scaleFactor;
	m_dialogMaxSize = m_dialogMaxSize * m_scaleFactor;
	m_dialogTitleHeight *= m_scaleFactor.y;
	m_dialogListItemHeight *= m_scaleFactor.y;

	/* buttonpanel */
	m_buttonPanelPos = m_buttonPanelPos * m_scaleFactor;
	m_buttonPanelSize = m_buttonPanelSize * m_scaleFactor;

	/* button voice */
	m_buttonVoicePos = m_buttonVoicePos * m_scaleFactor;
	m_buttonVoiceSize = m_buttonVoiceSize * m_scaleFactor;
}