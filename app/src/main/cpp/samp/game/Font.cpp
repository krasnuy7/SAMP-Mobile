#include "../main.h"
#include "font.h"
#include "../vendor/armhook/patch.h"

void CFont::Initialise() {
	CHook::CallFunction<void>(g_libGTASA + 0x55BC78);
}

void CFont::AsciiToGxtChar(const char* ascii, uint16_t* gxt)
{
	return ((void(*)(const char*, uint16_t*))(g_libGTASA + 0x5D5254))(ascii, gxt);
}

void CFont::SetScale(float x, float y)
{
	*(float*)(g_libGTASA + 0xC72090 + 0x4) = x;
	*(float*)(g_libGTASA + 0xC72090 + 0x8) = y;
}

void CFont::SetColor(uint32_t* dwColor)
{
	return ((void(*)(uint32_t*))(g_libGTASA + 0x5D7E54))(dwColor);
}

void CFont::SetJustify(uint8_t justify)
{
	return ((void(*)(uint8_t))(g_libGTASA + 0x5D823C))(justify);
}

void CFont::SetOrientation(uint8_t orientation)
{
	return ((void(*)(uint8_t))(g_libGTASA + 0x5D824C))(orientation);
}

void CFont::SetWrapX(float wrapX)
{
	// Адрес сверен с libGame.so (llvm-nm/objdump, 08.09.2026): _ZN5CFont8SetWrapxEf = 0x5D8108.
	// Старый адрес 0x6CF0B0 попадал в середину CPlane::PreRender — вызов SetWrapX
	// залетал в код движка и ронял игру (SIGSEGV в FxSystem_c::AddParticle).
	return ((void(*)(float))(g_libGTASA + 0x5D8108))(wrapX);
}

void CFont::SetCentreSize(float size)
{
	return ((void(*)(float))(g_libGTASA + 0x5D8118))(size);
}
void Font_SetRightJustifyWrap(float wrap)
{
	//?wrong address
	//((int (*)(float))(g_libGTASA + (VER_x32 ? 0x05AB268 + 1 : 0x0053384C)))(wrap);
	//0053384C
}

void CFont::SetBackground(uint8_t bBackground, uint8_t bOnlyText)
{
	return ((void(*)(uint8_t, uint8_t))(g_libGTASA + 0x5D81FC))(bBackground, bOnlyText);
}

void CFont::SetBackgroundColor(uint32_t* dwColor)
{
	return ((void(*)(uint32_t*))(g_libGTASA + 0x5D8210))(dwColor);
}

void CFont::SetProportional(uint8_t prop)
{
	return ((void(*)(uint8_t))(g_libGTASA + 0x5D81EC))(prop);
}

void CFont::SetDropColor(uint32_t* dwColor)
{
	return ((void(*)(uint32_t*))(g_libGTASA + 0x5D8148))(dwColor);
}

void CFont::SetDropShadowPosition(uint8_t pos)
{
	return ((void(*)(uint8_t))(g_libGTASA + 0x5D5A50))(pos);
}

/*
void CFont::PrintString(float fX, float fY, const uint16_t* szText)
{
	return ((void(*)(float, float, const uint16_t*))(g_libGTASA + 0x5353B4 + 1))(fX, fY, szText);
}
*/

void CFont::PrintString(float posX, float posY, const char* string)
{
	// Буфер по фактической длине строки: раньше был фиксированный new uint16_t[0xFF],
	// а серверный textdraw может быть до 800 символов — AsciiToGxtChar писал за
	// границу выделенного блока и портил кучу на каждом кадре.
	size_t len = string ? strlen(string) : 0;
	uint16_t* gxt_string = new uint16_t[len + 1];
	CFont::AsciiToGxtChar(string, gxt_string);
	((void (*)(float, float, uint16_t*))(g_libGTASA + 0x5D6EC4))(posX, posY, gxt_string);
	// Было delete (не delete[]) для new uint16_t[] — несовпадение аллокатора и
	// освободителя на каждом текстовом текстдраве каждый кадр, порча кучи.
	delete[] gxt_string;
	((void (*)())(g_libGTASA + 0x5D6090))();//53411C ; _DWORD CFont::RenderFontBuffer(CFont *__hidden this)
}

void CFont::SetFontStyle(uint8_t style)
{
	return ((void(*)(uint8_t))(g_libGTASA + 0x5D8054))(style);
}

void CFont::SetEdge(uint8_t edge)
{
	return ((void(*)(uint8_t))(g_libGTASA + 0x5D81B4))(edge);
}