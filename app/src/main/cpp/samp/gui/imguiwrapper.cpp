#include "main.h"
#include "imguiwrapper.h"
#include "uisettings.h"

#include "game/game.h"
#include "net/netgame.h"
#include "game/sprite2d.h"   // b368: прибор мерцания (g_flkDbgOn/g_flkLastBits/...)

// voice
#include "voice/MicroIcon.h"
#include "voice/SpeakerList.h"
#include "voice/include/util/Render.h"


extern UI* pUI;
extern CNetGame* pNetGame;


ImGuiWrapper::ImGuiWrapper(const ImVec2& display_size, const std::string& font_path)
{
	m_displaySize = display_size;
	m_renderer = 0;
	m_fontRaster = nullptr;
	m_fontPath = font_path;

	m_vertexBuffer = nullptr;
	m_vertexBufferSize = 10000;
}

ImGuiWrapper::~ImGuiWrapper()
{
	shutdown();
}

bool ImGuiWrapper::initialize()
{
    Log::traceLastFunc("ImGuiWrapper::initialize");

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = m_displaySize;
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

    Log::addParameter("Loading font: %s", m_fontPath.c_str());
    ImFontConfig fontCfg;
    fontCfg.GlyphExtraSpacing.x = UISettings::outlineSize();

    static const ImWchar ranges[] =
            {
                    0x0020, 0x00FF, // Basic Latin + Latin Supplement
                    0x0400, 0x04FF, // Cyrillic + Cyrillic Supplement
                    0x0E00, 0x0E7F, // Thai
                    0x2DE0, 0x2DFF, // Cyrillic Extended-A
                    0xA640, 0xA69F, // Cyrillic Extended-B
                    0xF020, 0xF0FF,
                    0
            };

    ImFont* font = io.Fonts->AddFontFromFileTTF(m_fontPath.c_str(),
                                                UISettings::fontSize(), &fontCfg, ranges);

    if (font == nullptr)
    {
        Log::addParameter("font", font);
        return false;
    }

    // b581: арабский/персидский. Montserrat арабских глифов не содержит, поэтому
    // подмешиваем системный Noto (в AOSP есть с Android 5). Если ни одного файла
    // нет — арабский текст просто не отрисуется, остальное работает как раньше.
    static const ImWchar arabicRanges[] =
            {
                    0x0600, 0x06FF, // Arabic (в т.ч. персидские پ چ ژ ک گ ی)
                    0xFB50, 0xFDFF, // Arabic Presentation Forms-A
                    0xFE70, 0xFEFF, // Arabic Presentation Forms-B
                    0
            };
    static const char* arabicFontCandidates[] =
            {
                    "/system/fonts/NotoNaskhArabic-Regular.ttf",
                    "/system/fonts/NotoSansArabic-Regular.ttf",
                    "/system/fonts/NotoNaskhArabic-VF.ttf",
                    "/system/fonts/NotoSansArabic-VF.ttf",
                    "/system/fonts/NotoNaskhArabic.ttf",
                    "/system/fonts/NotoSansArabic.ttf",
                    "/system/fonts/DroidSansArabic.ttf",
            };
    for (const char* path : arabicFontCandidates)
    {
        FILE* probe = fopen(path, "rb");
        if (probe == nullptr) continue;
        fclose(probe);

        ImFontConfig mergeCfg;
        mergeCfg.MergeMode = true;
        mergeCfg.PixelSnapH = true;
        ImFont* arabic = io.Fonts->AddFontFromFileTTF(path, UISettings::fontSize(), &mergeCfg, arabicRanges);
        if (arabic != nullptr)
        {
            Log::addParameter("Arabic font merged: %s", path);
            break;
        }
    }

    createFontTexture();

    m_renderer = new ImGuiRenderer(ImGui::GetBackgroundDrawList(), font);

    // voice
    /*for (const auto& deviceInitCallback : Render::deviceInitCallbacks) {
        if (deviceInitCallback != nullptr) {
            deviceInitCallback();
        }
    }*/

    return true;
}


void ImGuiWrapper::render()
{
	ImGui::NewFrame();


	// voice
	/*if (pNetGame) {

		if (pUI->dialog()->visible() || pUI->playertablist()->visible() || pNetGame->GetTextDrawPool()->GetState()) {
			SpeakerList::Hide();
			MicroIcon::Hide();
		}
		else if (MicroIcon::hasShowed) {
			SpeakerList::Show();
			MicroIcon::Show();
		}

		for (const auto& renderCallback : Render::renderCallbacks) {
			if (renderCallback != nullptr) {
				renderCallback();
			}
		}
	}*/

	drawList();

	// b368: ПРИБОР ЧЕРЕЗ ТОТ ЖЕ ПУТЬ, ЧТО И ВИДИМЫЙ СЛОЙ. b366/b367 показали:
	// ОТДЕЛЬНЫЙ вызов im2d (RwIm2DRenderIndexedPrimitive) в конце renderDrawData
	// до экрана НЕ доходит — метки не появлялись, хотя вызов возвращал успех
	// (ok=1, 12 вершин). А этот список отрисовки доходит всегда (чат и кнопки
	// видны). Значит прибор надо рисовать ЗДЕСЬ:
	//   красный квадрат 260x260 слева внизу — «наш слой на экране»;
	//   зелёная полоска рядом                    — «прибор жив» (отличать от
	//                                              случая «слой есть, прибора нет»);
	//   8 квадратов ниже — биты причин последнего плохого кадра (жёлтый = бит).
	// Так метка исчезнет РОВНО вместе со слоем (они в одной команде) — и по
	// видео сразу видно, теряется ли наша команда ЦЕЛИКОМ.
	if (g_flkDbgOn)
	{
		ImDrawList* fg = ImGui::GetForegroundDrawList();
		const float H = ImGui::GetIO().DisplaySize.y;
		fg->AddRectFilled(ImVec2(150.0f, H - 430.0f), ImVec2(410.0f, H - 170.0f), IM_COL32(255, 0, 0, 255));
		fg->AddRectFilled(ImVec2(430.0f, H - 430.0f), ImVec2(470.0f, H - 170.0f), IM_COL32(0, 255, 0, 255));
		// b370: квадратов стало 11 — добавлен 11-й (0x800 «обход кольца затёр
		// непрочитанное» — подозреваемый корень мерцания).
		for (int i = 0; i < 11; i++)
		{
			const bool bOn = ((g_flkLastBits >> i) & 1u) != 0;
			const float x0 = 150.0f + (float)i * 40.0f;
			fg->AddRectFilled(ImVec2(x0, H - 150.0f), ImVec2(x0 + 30.0f, H - 110.0f),
			                  bOn ? IM_COL32(255, 255, 0, 255) : IM_COL32(60, 60, 60, 255));
		}
	}

	ImGui::EndFrame();
	ImGui::Render();
	renderDrawData(ImGui::GetDrawData());
}

void ImGuiWrapper::shutdown()
{
	Log::traceLastFunc("ImGuiWrapper::shutdown");

	// voice
	/*for (const auto& deviceFreeCallback : Render::deviceFreeCallbacks) {
		if (deviceFreeCallback != nullptr) {
			deviceFreeCallback();
		}
	}*/

	destroyFontTexture();
}

void ImGuiWrapper::setupRenderState(ImDrawData* draw_data)
{
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)0);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)0);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)1);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)0);
	RwRenderStateSet(rwRENDERSTATECULLMODE, (void*)rwCULLMODECULLNONE);
	RwRenderStateSet(rwRENDERSTATEBORDERCOLOR, (void*)0);
	RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTION, (void*)rwALPHATESTFUNCTIONGREATER);
	RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, (void*)2);
	RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, (void*)rwFILTERLINEAR);
	RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, (void*)rwTEXTUREADDRESSCLAMP);

	// b310: полный паритет с движковым 2D-состоянием — DefinedState2d()
	// (game/util.cpp:3002). Ровно этих двух строк тут не хватало, а движок
	// ставит их ПЕРЕД любой своей 2D-отрисовкой.
	// Прибор b311 (заход 15:34) показал: на этом эмуляционном слое запись
	// персп НЕ применяется (чтение сразу после сета отдаёт 1) — строки
	// оставлены как паритет, но баг решал не персп, а z вне [0..1]:
	// фикс b312 в sprite2d.cpp SetRecipNearClip().
	RwRenderStateSet(rwRENDERSTATETEXTUREPERSPECTIVE, (void*)0);
	RwRenderStateSet(rwRENDERSTATESHADEMODE, (void*)rwSHADEMODEGOURAUD);
}

void ImGuiWrapper::checkVertexBuffer(ImDrawData* draw_data)
{
	if (m_vertexBuffer == nullptr || m_vertexBufferSize < draw_data->TotalVtxCount)
	{
		Log::traceLastFunc("ImGuiWrapper::checkVertexBuffer");

		if (m_vertexBuffer)
		{
			delete m_vertexBuffer;
			m_vertexBuffer = nullptr;
		}

		m_vertexBufferSize = draw_data->TotalVtxCount + 10000;
		m_vertexBuffer = new RwIm2DVertex[m_vertexBufferSize];
		if (!m_vertexBuffer)
		{
			Log::addParameter("Buffer allocation error. Size", m_vertexBufferSize);
			return;
		}

		Log::addParameter("Vertex buffer reallocated. Size", m_vertexBufferSize);
	}

}

void ImGuiWrapper::renderDrawData(ImDrawData* draw_data)
{
	const RwReal nearScreenZ = CSprite2d::NearScreenZ;
	const RwReal recipNearClip = CSprite2d::RecipNearClip;

	// b365: ПРИБОР. Биты причин ЭТОГО кадра. Копим в flkBits и отдаём наружу
	// через g_flkBits (hooks.cpp после pUI->render() прочитает, залогирует
	// строкой [FLK] и зажжёт красную плашку). g_flkBits НЕ затираем: бит 0x10
	// («движок не взял команды», по указателю очереди) ставит hooks.cpp.
	unsigned flkBits = 0;
	if (m_vertexBuffer == nullptr) flkBits |= 0x80;      // буфера ещё не было (аллокация упала?)

	RwIm2DVertex* const bufBefore = m_vertexBuffer;      // b365: ловим реаллок буфера
	checkVertexBuffer(draw_data);
	if (m_vertexBuffer == nullptr) flkBits |= 0x80;      // аллокация не удалась — рисовать нечем
	if (m_vertexBuffer != bufBefore) flkBits |= 0x20;    // буфер перевыделен в этом кадре

	if (!(nearScreenZ >= 0.0f && nearScreenZ <= 1.0f)) flkBits |= 0x01;   // z вне [0..1] — GPU срежет всё (см. b312)
	if (!(recipNearClip >= 0.05f && recipNearClip <= 50.0f)) flkBits |= 0x02; // rhw не похож на правду (0/минус/NaN)
	if (draw_data->DisplaySize.x <= 1.0f || draw_data->DisplaySize.y <= 1.0f) flkBits |= 0x04;
	if (draw_data->CmdListsCount <= 0 || draw_data->TotalVtxCount <= 0) flkBits |= 0x08;
	{
		int nCmds = 0, nEmptyClip = 0;
		for (int n = 0; n < draw_data->CmdListsCount; n++)
		{
			const ImDrawList* cl = draw_data->CmdLists[n];
			for (int i = 0; i < cl->CmdBuffer.Size; i++)
			{
				const ImDrawCmd* c = &cl->CmdBuffer[i];
				nCmds++;
				if (c->ClipRect.z - c->ClipRect.x < 1.0f || c->ClipRect.w - c->ClipRect.y < 1.0f)
					nEmptyClip++;   // пустая область отсечения — команда нарисует ноль пикселей
			}
		}
		if (nCmds > 0 && nEmptyClip == nCmds) flkBits |= 0x40;
		g_flkVtx = draw_data->TotalVtxCount;
		g_flkCmds = nCmds;
	}
	g_flkDispW = (int)draw_data->DisplaySize.x;
	g_flkDispH = (int)draw_data->DisplaySize.y;
	g_flkBits |= flkBits;

	setupRenderState(draw_data);

	RwIm2DVertex* vtx_dst = m_vertexBuffer;
	int vtx_offset = 0;
	// b369/b370: пересчитанные индексы кусков (см. flkchunk ниже). Статический,
	// чтобы не аллоцировать каждый кадр; поток один (весь 2D-слой идёт с игрового).
	// ВАЖНО (b370): движок ДЕРЖИТ УКАЗАТЕЛЬ на массив индексов до сброса очереди
	// рендера — поэтому каждому куску нужна СВОЯ область в этом буфере, а не одна
	// общая (b369 клал все куски в начало буфера, из-за чего все куски, кроме
	// последнего, рисовались чужими индексами — на видео это разрушенная картинка).
	static RwImVertexIndex s_chunkIdx[32768];

	for (int n = 0; n < draw_data->CmdListsCount; n++)
	{
		const ImDrawList* cmd_list = draw_data->CmdLists[n];
		const ImDrawVert* vtx_src = cmd_list->VtxBuffer.Data;
		const ImDrawIdx* idx_src = cmd_list->IdxBuffer.Data;

		for (int i = 0; i < cmd_list->VtxBuffer.Size; i++)
		{
			RwIm2DVertexSetScreenX(vtx_dst, vtx_src->pos.x);
			RwIm2DVertexSetScreenY(vtx_dst, vtx_src->pos.y);
			RwIm2DVertexSetScreenZ(vtx_dst, nearScreenZ);
			RwIm2DVertexSetRecipCameraZ(vtx_dst, recipNearClip);
			// b367: ПРОВЕРКА «кто рисует видимый слой». Красим ВСЕ вершины главного
			// цикла в синий. ПРОВЕРКА ПРОЙДЕНА (15.10, скриншот): посинели чат,
			// кнопки, счётчик FPS, серверные текстдравы и деньги ⇒ видимый слой
			// рисует ИМЕННО этот цикл. Поэтому теперь ключ отдельный (b368,
			// fx.ini flkblue, по умолчанию 0) — иначе не разглядеть метки прибора.
			vtx_dst->emissiveColor = (g_flkDbgOn && g_flkBlue) ? (unsigned)IM_COL32(0, 0, 255, 255) : vtx_src->col;
			RwIm2DVertexSetU(vtx_dst, vtx_src->uv.x, recipCameraZ);
			RwIm2DVertexSetV(vtx_dst, vtx_src->uv.y, recipCameraZ);

			vtx_dst++;
			vtx_src++;
		}

		const ImDrawIdx* idx_buffer = cmd_list->IdxBuffer.Data;
		for (int cmd_i = 0; cmd_i < cmd_list->CmdBuffer.Size; cmd_i++)
		{
			const ImDrawCmd* pcmd = &cmd_list->CmdBuffer[cmd_i];
			if (pcmd->UserCallback)
			{
				pcmd->UserCallback(cmd_list, pcmd);
			}
			else
			{
				ImVec4 clip_rect;
				clip_rect.x = pcmd->ClipRect.x;
				clip_rect.y = pcmd->ClipRect.w;
				clip_rect.z = pcmd->ClipRect.z;
				clip_rect.w = pcmd->ClipRect.y;
				SetScissorRect((void*)&clip_rect);
				// b367: запоминаем последнюю РАБОЧУЮ область отсечения — ею потом
				// рисуем метки прибора (проверка «виновата ли наша область»).
				g_flkClip[0] = clip_rect.x; g_flkClip[1] = clip_rect.y;
				g_flkClip[2] = clip_rect.z; g_flkClip[3] = clip_rect.w;

				RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void*)pcmd->TextureId);
				// b369: КУСКАМИ (fx.ini flkchunk, 0 = выключено = как было).
				// КАК БЫЛО: одна команда im2d тащит в кольцо очереди копию ВСЕГО
				// списка вершин — прибор b368 показал vtx≈8100 при cmds=1, то есть
				// ~230 КБ на команду, а весь наш слой — вообще ОДНА такая команда.
				// Кольцо 1 МБ игровой поток обходит ~30 раз в секунду (см. [FLKW]),
				// и обход ВНУТРИ этой команды = минус весь слой ровно на кадр —
				// то самое мерцание. Куски по g_flkChunk вершин дают маленькие
				// команды: вершины кладём только те, что нужны куску (индексы
				// пересчитываем на его начало), обход между кусками безвреден.
				if (g_flkChunk > 0 && (int)pcmd->ElemCount <= (int)(sizeof(s_chunkIdx) / sizeof(s_chunkIdx[0])))
				{
					const int nCap = (int)(sizeof(s_chunkIdx) / sizeof(s_chunkIdx[0]));
					int nPer = g_flkChunk * 3;   // в списке треугольников индексов втрое больше вершин
					if (nPer > nCap) nPer = nCap;
					const int nIdx = (int)pcmd->ElemCount;
					// b370: dst — СВОЯ область на каждый кусок. Общую нельзя: движок
					// держит указатель на индексы до сброса очереди, и тогда все куски,
					// кроме последнего, рисуются индексами последнего (проверено на
					// заезде ride5: сегменты с кусками — сплошная каша на экране).
					int dst = 0;
					for (int off = 0; off < nIdx; off += nPer)
					{
						int n = nIdx - off;
						if (n > nPer) n = nPer;
						ImDrawIdx vmin = idx_buffer[off], vmax = idx_buffer[off];
						for (int k = 1; k < n; k++)
						{
							const ImDrawIdx v = idx_buffer[off + k];
							if (v < vmin) vmin = v;
							else if (v > vmax) vmax = v;
						}
						RwImVertexIndex* chunk = s_chunkIdx + dst;
						for (int k = 0; k < n; k++)
							chunk[k] = (RwImVertexIndex)(idx_buffer[off + k] - vmin);
						RwIm2DRenderIndexedPrimitive(rwPRIMTYPETRILIST,
							&m_vertexBuffer[vtx_offset + vmin], (RwInt32)(vmax - vmin + 1),
							chunk, (RwInt32)n);
						dst += n;
					}
				}
				else
				{
					RwIm2DRenderIndexedPrimitive(rwPRIMTYPETRILIST,
						&m_vertexBuffer[vtx_offset], (RwInt32)cmd_list->VtxBuffer.Size,
						(RwImVertexIndex*)idx_buffer, pcmd->ElemCount);
				}
				RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void*)0);

				clip_rect = { 0.0f, 0.0f, 0.0f, 0.0f };
				SetScissorRect((void*)&clip_rect);
			}

			idx_buffer += pcmd->ElemCount;
		}
		vtx_offset += cmd_list->VtxBuffer.Size;
	}

	/* =====================================================================
	   b365: ПРИБОР «мерцание нашего слоя» (на 1 кадр пропадают чат, кнопки,
	   счётчик FPS, оранжевая книжка; движковый HUD — радар, деньги — цел).

	   КАНАРЕЙКА-М (пурпурная, правый низ): z=0 и rhw=1 — КОНСТАНТЫ, движковых
	   слотов не касаются вообще. КАНАРЕЙКА-Ц (голубая, рядом): ровно те же
	   значения, что у всего слоя (z/rhw из слотов движка). Читаем видео так:
	     слой пропал, обе канарейки живы → дело НЕ в вершинах (очередь/состояние);
	     М жива, Ц пропала             → виноваты значения из слотов (z/rhw);
	     пропали обе                   → команды вообще не дошли до GPU.
	   ПЛАШКА (красная полоса + 8 квадратов-битов) держится 120 кадров после
	   плохого кадра — иначе пропажу ОДНОГО кадра на видео не разглядеть.
	   Всё нарисовано внизу: зоны детектора (счётчик FPS, кнопки, чат) не тронуты,
	   поэтому прежние измерения по видео остаются сравнимыми.
	   ===================================================================== */
	if (g_flkDbgOn)
	{
		static RwIm2DVertex s_flkVtx[64];
		static RwImVertexIndex s_flkIdx[96];
		const ImVec2 uvWhite = ImGui::GetIO().Fonts->TexUvWhitePixel;

		int vtx_n = 0, idx_n = 0;
		// четырёхугольник (l,t)-(r,b) в буфер прибора; z и rhw задаются ЯВНО
		auto flkQuad = [&](float l, float t, float r, float b, unsigned col, float z, float rhw)
		{
			const float xs[4] = { l, r, r, l };
			const float ys[4] = { t, t, b, b };
			const int base = vtx_n;
			for (int k = 0; k < 4; k++)
			{
				RwIm2DVertex* v = &s_flkVtx[vtx_n++];
				RwIm2DVertexSetScreenX(v, xs[k]);
				RwIm2DVertexSetScreenY(v, ys[k]);
				RwIm2DVertexSetScreenZ(v, z);
				RwIm2DVertexSetRecipCameraZ(v, rhw);
				v->emissiveColor = col;
				RwIm2DVertexSetU(v, uvWhite.x, 1.0f);
				RwIm2DVertexSetV(v, uvWhite.y, 1.0f);
			}
			s_flkIdx[idx_n++] = (RwImVertexIndex)(base + 0);
			s_flkIdx[idx_n++] = (RwImVertexIndex)(base + 1);
			s_flkIdx[idx_n++] = (RwImVertexIndex)(base + 2);
			s_flkIdx[idx_n++] = (RwImVertexIndex)(base + 0);
			s_flkIdx[idx_n++] = (RwImVertexIndex)(base + 2);
			s_flkIdx[idx_n++] = (RwImVertexIndex)(base + 3);
		};

		const float W = draw_data->DisplaySize.x;
		const float H = draw_data->DisplaySize.y;

		// b367: лог прибора перенесён в КОНЕЦ блока (после отрисовки меток) —
		// теперь он печатает и код возврата вызова рисования, и область отсечения.

		if (g_flkHold > 0)   // «недавно был плохой кадр» — полоса + биты причин
		{
			flkQuad(0.0f, H - 8.0f, W, H - 2.0f, IM_COL32(255, 0, 0, 255), 0.0f, 1.0f);
			for (int i = 0; i < 11; i++)   // b370: 11 бит (см. квадраты в UI::render)
			{
				const bool bOn = ((g_flkLastBits >> i) & 1u) != 0;
				const float x0 = 4.0f + (float)i * 20.0f;
				flkQuad(x0, H - 30.0f, x0 + 16.0f, H - 14.0f,
				        bOn ? IM_COL32(255, 0, 0, 255) : IM_COL32(40, 40, 40, 255), 0.0f, 1.0f);
			}
		}

		// канарейки b365: М — константы (20x20), Ц — значения этого кадра (20x20)
		flkQuad(W - 24.0f, H - 24.0f, W - 4.0f, H - 4.0f, IM_COL32(255, 0, 255, 255), 0.0f, 1.0f);
		flkQuad(W - 48.0f, H - 24.0f, W - 28.0f, H - 4.0f, IM_COL32(0, 255, 255, 255), nearScreenZ, recipNearClip);
		// b367: метки разных цветов и мест по НОМЕРУ вызова за кадр (g_flkWhich):
		//   1 = мировой слой (раньше в кадре) — жёлто-зелёная 140x140 справа сверху;
		//   2 = главный слой (наш чат/кнопки) — пурпурная 200x200 по центру.
		// Видна только ранняя → команды в КОНЦЕ кадра не доезжают до показа;
		// не видно ни одной → отдельный вызов рисования не доходит до экрана вовсе.
		if (g_flkWhich == 1)
			flkQuad(1300.0f, 150.0f, 1440.0f, 290.0f, IM_COL32(180, 255, 0, 255), 0.0f, 1.0f);
		else
			flkQuad(900.0f, 400.0f, 1100.0f, 600.0f, IM_COL32(255, 0, 255, 255), 0.0f, 1.0f);

		if (idx_n > 0)
		{
			// b367: пробуем ту же область отсечения, что у РАБОЧИХ команд главного
			// цикла (g_flkClip — последняя из них). Пустая/битая — как было.
			ImVec4 flkScissor;
			if (g_flkClip[2] - g_flkClip[0] > 1.0f && g_flkClip[3] - g_flkClip[1] > 1.0f)
				flkScissor = ImVec4(g_flkClip[0], g_flkClip[1], g_flkClip[2], g_flkClip[3]);
			else
				flkScissor = ImVec4(0.0f, H, W, 0.0f);   // порядок полей как в цикле выше: x, низ, право, верх
			SetScissorRect((void*)&flkScissor);
			RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void*)m_fontRaster);
			g_flkDrawOk  = (int)RwIm2DRenderIndexedPrimitive(rwPRIMTYPETRILIST, s_flkVtx, vtx_n, s_flkIdx, idx_n);
			g_flkDrawVtx = vtx_n;
			g_flkDrawIdx = idx_n;
			RwRenderStateSet(rwRENDERSTATETEXTURERASTER, (void*)0);
			flkScissor = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
			SetScissorRect((void*)&flkScissor);
		}

		// b367: лог прибора — ПОСЛЕ отрисовки, раз в секунду: номер вызова, размеры
		// кадра, код возврата вызова меток и область отсечения, которой рисовали.
		{
			static uint64_t s_nDbgMs = 0;
			timespec tsd;
			clock_gettime(CLOCK_MONOTONIC, &tsd);
			uint64_t nMs = (uint64_t)tsd.tv_sec * 1000ull + (uint64_t)tsd.tv_nsec / 1000000ull;
			if (nMs - s_nDbgMs > 1000)
			{
				s_nDbgMs = nMs;
				Log("[FLKD] вызов %d: W=%.0f H=%.0f uv=(%.3f %.3f) raster=%p texId=%p vtx=%d cmds=%d hold=%d; метки ok=%d v%d i%d ск=%.0f/%.0f/%.0f/%.0f",
					g_flkWhich, W, H, uvWhite.x, uvWhite.y, (void*)m_fontRaster,
					(void*)ImGui::GetIO().Fonts->TexID, g_flkVtx, g_flkCmds, g_flkHold,
					g_flkDrawOk, g_flkDrawVtx, g_flkDrawIdx,
					g_flkClip[0], g_flkClip[1], g_flkClip[2], g_flkClip[3]);
			}
		}
	}
}

bool ImGuiWrapper::createFontTexture()
{
	Log::traceLastFunc("ImGuiWrapper::createFontTexture");

	ImGuiIO& io = ImGui::GetIO();
	unsigned char* pxs;
	int width, height, bytes_per_pixel;
	io.Fonts->GetTexDataAsRGBA32(&pxs, &width, &height, &bytes_per_pixel);

	RwImage* font_img = RwImageCreate(width, height, bytes_per_pixel * 8);
	RwImageAllocatePixels(font_img);

	if (font_img == nullptr)
	{
		Log::addParameter("Font image pointer", font_img);
		return false;
	}

	RwUInt8* pixels = font_img->cpPixels;
	for (int y = 0; y < font_img->height; y++)
	{
		memcpy((void*)pixels, pxs + font_img->stride * y, font_img->stride);
		pixels += font_img->stride;
	}

	RwInt32 w, h, d, flags;
	RwImageFindRasterFormat(font_img, rwRASTERTYPETEXTURE, &w, &h, &d, &flags);
	m_fontRaster = RwRasterCreate(w, h, d, flags);
	if (m_fontRaster == nullptr)
	{
		Log::addParameter("font raster pointer", m_fontRaster);
		return false;
	}

	m_fontRaster = RwRasterSetFromImage(m_fontRaster, font_img);
	io.Fonts->TexID = (ImTextureID*)m_fontRaster;

	RwImageDestroy(font_img);

	Log::addParameter("Atlas width", width);
	Log::addParameter("Atlas height", height);
	return true;

}

void ImGuiWrapper::destroyFontTexture()
{
	if (m_fontRaster)
	{
		ImGuiIO& io = ImGui::GetIO();
		RwRasterDestroy(m_fontRaster);
		m_fontRaster = nullptr;
		io.Fonts->TexID = (ImTextureID)0;
	}

}