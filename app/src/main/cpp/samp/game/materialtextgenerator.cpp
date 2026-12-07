#include "../main.h"
#include "game.h"
#include "../gui/gui.h"
#include "RW/RenderWare.h"
#include "Scene.h"
#include "VisibilityPlugins.h"

extern UI* pUI;

MaterialTextGenerator::MaterialTextGenerator()
{
	m_camera = 0;
	m_frame = 0;

	SetUpScene();
}

void MaterialTextGenerator::SetUpScene()
{
	m_camera = RwCameraCreate();
	m_frame = RwFrameCreate();

	if (!m_camera) return;
	if (!m_frame) return;

    _rwObjectHasFrameSetFrame(m_camera, m_frame);
    RwCameraSetFarClipPlane(m_camera, 300.0f);
    RwCameraSetNearClipPlane(m_camera, 0.01f);
    RwV2d view = { 0.5f, 0.5f };
    RwCameraSetViewWindow(m_camera, &view);
    RwCameraSetProjection(m_camera, rwPERSPECTIVE);
    // JP-движок: Scene.m_pRpWorld не инициализирован — берём сцену движка
    if (RpWorld* pWorld = *reinterpret_cast<RpWorld**>(g_libGTASA + 0xCD0868))
        RpWorldAddCamera(pWorld, m_camera);
}

void MaterialTextGenerator::Render(const char* text, const ImVec2& size, int font_size, bool bold,
								   const ImColor& font_color, const ImColor& background_color, int text_align)
{
	if (pUI) {
		ImGui::NewFrame();

		// ВАЖНО: cp2utf возвращает временную строку; .c_str() от неё — висячий
		// указатель (ASan: stack-use-after-scope). Держим строку живой.
		auto info_str = Encoding::cp2utf(text);
		const char* info = info_str.c_str();

		pUI->renderer()->drawRect(ImVec2(0.0f, 0.0f), size, background_color, true);
		ImVec2 text_size = pUI->renderer()->calculateTextSize(info, font_size);

		ImVec2 text_pos;
		switch (text_align)
		{
			case 0: // LEFT
				text_pos = ImVec2(0.0f, 0.0f);
				break;
			case 1: // CENTER
				text_pos = ImVec2((size.x - text_size.x) / 2, (size.y - text_size.y) / 2);
				break;
			case 2: // RIGHT
				text_pos = ImVec2(size.x - text_size.x, 0.0f);
				break;
		}

		pUI->renderer()->drawText(text_pos, font_color, info, false, font_size);

        ImGui::EndFrame();
		ImGui::Render();
		pUI->renderDrawData(ImGui::GetDrawData());
	}
}

const ImColor fix_color(uint32_t color)
{
	unsigned char a = (int)((color & 0xFF000000) >> 24);
	unsigned char r = (int)((color & 0x00FF0000) >> 16);
	unsigned char g = (int)((color & 0x0000FF00) >> 8);
	unsigned char b = (int)((color & 0x000000FF));

	//Log("RGBA: 0x%X, 0x%X, 0x%X, 0x%X", r, g, b, a);
	ImColor col = ImColor(r, g, b, a);
	//Log("color: %f, %f, %f, %f", col.Value.x, col.Value.y, col.Value.z, col.Value.w);
	return col;
}

RwTexture* MaterialTextGenerator::Generate(const char* text, int size, int font_size, bool bold, uint32_t font_color, uint32_t background_color, int alignment)
{
	int width, height;
	GetMaterialSize(size, &width, &height);

	// b324: чистка старого кода — убраны отладочные Log'и (Generate1..8), добавлен
	// гард на провал RwRasterCreate/RwTextureCreate (раньше nullptr уезжал дальше)
	// и проверка RwCameraBeginUpdate — как в рабочем пути снимков snapshothelper.cpp.
	RwRaster* raster = RwRasterCreate(width, height, 32, rwRASTERFORMAT8888 | rwRASTERTYPECAMERATEXTURE);
	if (!raster) return nullptr;

	RwTexture* bufferTexture = RwTextureCreate(raster);
	if (!bufferTexture)
	{
		RwRasterDestroy(raster);
		return nullptr;
	}

	// Цвет сервера — 0xAARRGGBB (та же раскладка, что разбирает fix_color), а
	// RwRGBA — это байты R,G,B,A. Отдавать значение в clear как есть нельзя:
	// каналы путаются. Перекладка — как в эталоне (aLyn MaterialTextGenerator).
	RwRGBA clearColor;
	clearColor.red   = (uint8_t)((background_color >> 16) & 0xFF);
	clearColor.green = (uint8_t)((background_color >> 8) & 0xFF);
	clearColor.blue  = (uint8_t)(background_color & 0xFF);
	clearColor.alpha = (uint8_t)((background_color >> 24) & 0xFF);

	// zBuffer камере НЕ нужен: _rwOpenGLCameraClear (IDA 0x774a1c) вообще не
	// читает camera->zBuffer — Z чистится в GL-буфере привязанного RQRenderTarget
	// (он создан вместе с растром как CAMERATEXTURE). Поэтому и эталон aLyn
	// обходится без zBuffer.
	m_camera->frameBuffer = raster;
	CVisibilityPlugins::SetRenderWareCamera(m_camera);
	RwCameraClear(m_camera, &clearColor, rwCAMERACLEARIMAGE | rwCAMERACLEARZ);

	if (!RwCameraBeginUpdate((RwCamera*)m_camera))
	{
		Log("MaterialTextGenerator: BeginUpdate failed (%dx%d)", width, height);
		RwTextureDestroy(bufferTexture);
		return nullptr;
	}

	// Состояния — как в эталоне (aLyn MaterialTextGenerator::Create) и в путях
	// снимков: чистый 2D-проход по свежему растру.
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)true);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)true);
	RwRenderStateSet(rwRENDERSTATESHADEMODE, (void*)rwSHADEMODENASHADEMODE);
	RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, (void*)0);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODENACULLMODE);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)false);
	DefinedState();

	Render(text, ImVec2((float)width, (float)height), font_size, bold, fix_color(font_color), fix_color(background_color), alignment);

	RwCameraEndUpdate((RwCamera*)m_camera);

	return bufferTexture;
}

void MaterialTextGenerator::GetMaterialSize(int size, int* x, int* y)
{
	static const int sizes[14][2] = {
			{ 32, 32 } , { 64, 32 }, { 64, 64 }, { 128, 32 }, { 128, 64 }, { 128,128 }, { 256, 32 },
			{ 256, 64 } , { 256, 128 } , { 256, 256 } , { 512, 64 } , { 512,128 } , { 512,256 } , { 512,512 }
	};

	// b324: кодировка размеров. SA-MP-сервер шлёт 0..13 (прямой индекс таблицы),
	// но в базе этот код делил на 10 (будто приходит 10..140). Старый вариант с
	// size=0 уходил в sizes[-1] — чтение мусора со стека. Поддерживаем оба
	// формата и жёстко зажимаем: что реально шлёт наш сервер, покажет [OBJTEX].
	int del;
	if (size >= 0 && size <= 13) del = size;
	else del = (size / 10) - 1;
	if (del < 0) del = 0;
	if (del > 13) del = 13;

	*x = sizes[del][0];
	*y = sizes[del][1];
}