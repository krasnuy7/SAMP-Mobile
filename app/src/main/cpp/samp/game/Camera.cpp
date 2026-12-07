//
// Created by x1y2z on 26.07.2023.
//

#include "Camera.h"
#include "../vendor/armhook/patch.h"
#include "scripting.h"
#include "main.h"

void CCamera::InjectHooks() {

}

CCam& CCamera::GetActiveCamera() {
    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);

    return TheCamera.m_aCams[TheCamera.m_nActiveCam];
}

void CCamera::Init() {
    CHook::CallFunction<void>(g_libGTASA + 0x55B6D0, this);
}

void CCamera::SetRwCamera(RwCamera *pCamera) {
    CHook::CallFunction<void>(g_libGTASA + 0x47567C, this, pCamera);
}

void CCamera::TakeControl(CEntityGTA *target, eCamMode modeToGoTo, eSwitchType switchType, int32 whoIsInControlOfTheCamera) {
    CHook::CallFunction<void>(g_libGTASA + 0x4757D4, this, target, modeToGoTo, switchType, whoIsInControlOfTheCamera);
}

float CCamera::CalculateGroundHeight(eGroundHeightType type) {
    return CHook::CallFunction<float>(g_libGTASA + 0x470C64, this, type);
}

void CCamera::RestoreWithJumpCut() {
    CHook::CallFunction<void>(g_libGTASA + 0x46F750, this);
}

void CCamera::SetBehindPlayer()
{
    ScriptCommand(&lock_camera_position, 0);
    ScriptCommand(&restore_camera_to_user);
    ScriptCommand(&set_camera_behind_player);
    ScriptCommand(&restore_camera_jumpcut);
}


void CCamera::SetPosition(float fX, float fY, float fZ, float fRotationX, float fRotationY, float fRotationZ)
{
    // ПРАВКА b209: запоминаем последнюю ВЕЛЕННУЮ позицию камеры (её задаёт либо сервер
    // через RPC 157, либо наш загрузочный экран) — именно её и держим на экране выбора.
    ms_vecServerCamPos = CVector(fX, fY, fZ);
    ms_bServerCamPosValid = true;
    ScriptCommand(&restore_camera_to_user);
    ScriptCommand(&set_camera_position, fX, fY, fZ, fRotationX, fRotationY, fRotationZ);
}



CVector CCamera::ms_vecServerLookAt{};
bool    CCamera::ms_bServerLookAtValid = false;
CVector CCamera::ms_vecServerCamPos{};
bool    CCamera::ms_bServerCamPosValid = false;
// b210: взведена ли придержка серверной камеры (см. ArmServerCamera/ClearServerCamera).
bool    CCamera::ms_bServerCamHeld = false;
// b211: до этого тика камеру не трогаем — сервер досматривает свой перелёт (RPC 82, iTime мс).
uint32_t CCamera::ms_dwServerCamAfter = 0;
// b211: пед заморожен сервером (экран выбора). Только тогда придержка и работает.
bool    CCamera::ms_bPlayerFrozen = false;

// b211: про «взведена, но пед под игроком» пишем один раз на взведение (см. HoldServerCamera).
static bool s_bHoldUnfrozenLogged = false;

void CCamera::ArmServerCamera()
{
    ms_bServerCamHeld = true;
    ms_dwServerCamAfter = 0;
    s_bHoldUnfrozenLogged = false;
}

void CCamera::ArmServerCameraDelayed(uint32_t dwDelayMs)
{
    ms_bServerCamHeld = true;
    ms_dwServerCamAfter = GetTickCount() + dwDelayMs;
    s_bHoldUnfrozenLogged = false;
}

void CCamera::LookAtPoint(float fX, float fY, float fZ, int iType)
{
    // ПРАВКА b207: запоминаем точку, куда сервер велел смотреть. Это единственная
    // координата «цели» на экране выбора персонажа — педа ставим именно сюда.
    ms_vecServerLookAt = CVector(fX, fY, fZ);
    ms_bServerLookAtValid = true;
    ScriptCommand(&restore_camera_to_user);
    ScriptCommand(&point_camera, fX, fY, fZ, iType);
}


void CCamera::InterpolateCameraPos(CVector *posFrom, CVector *posTo, int time, uint8_t mode)
{
    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);

    // ПРАВКА b211: КОНЕЦ перелёта — это и есть камера, которую сервер хочет показать, и
    // именно её мы держим после перелёта. Замер b210: второй экран выбора пришёл ровно
    // так — RPC 82 (позиция) + RPC 82 (цель), после чего камера осталась висеть
    // повёрнутой на 90° от педа, потому что держать её было некому.
    if (posTo) { ms_vecServerCamPos = *posTo; ms_bServerCamPosValid = true; }

    ScriptCommand(&restore_camera_to_user);
    ScriptCommand(&lock_camera_position1, 1);
    ScriptCommand(&set_camera_pos_time_smooth, posFrom->x, posFrom->y, posFrom->z, posTo->x, posTo->y, posTo->z, time, mode);
}


void CCamera::InterpolateCameraLookAt(CVector *posFrom, CVector *posTo, int time, uint8_t mode)
{
    // ПРАВКА b207: конец интерполяции — тоже «цель камеры». Нужно на случай, если
    // сервер ведёт камеру выбора персонажа не RPC 158, а RPC 82 (InterpolateCamera).
    if (posTo) { ms_vecServerLookAt = *posTo; ms_bServerLookAtValid = true; }
    ScriptCommand(&lock_camera_position, 1);
    ScriptCommand(&point_camera_transverse, posFrom->x, posFrom->y, posFrom->z, posTo->x, posTo->y, posTo->z, time, mode);
}

// ПРАВКА b210 (15.09.2026). Придержка серверной камеры вынесена из экрана выбора сюда
// и зовётся КАЖДЫЙ КАДР из CWorld::ProcessPedsAfterPreRender (game/World.cpp).
//
// Почему не оставили как в b209. В b209 придержка жила внутри ProcessClassSelection(), а
// тот зовётся только пока !m_bIsActive. Замер b209 это и показал: камера стояла на скине
// 55 с (26 одинаковых проб [CLASSPED3] с 17:35:59.839 по 17:36:51.046), а в 17:36:51.528
// пришёл ответ сервера на RequestSpawn -> CLocalPlayer::Spawn() -> m_bIsActive = true ->
// экран выбора (а с ним и придержка) выключился, пед уехал на 1575.41 -1241.40 278.38,
// и камера ушла за ним. Игрок описывает это ровно так: «камера дошла до скина, а потом
// резко ушла — уходит, когда закончила свою работу».
//
// Теперь придержка не привязана к экрану: её взводит сам сервер своей командой камеры
// (RPC 157 ScrSetCameraPos / 158 ScrSetCameraLookAt -> ArmServerCamera), а снимает
// CLocalPlayer::Spawn() -> ClearServerCamera. Пока взведена — камера стоит там, куда её
// поставил сервер, и никуда не поворачивается; после спавна отпускаем, чтобы игрок мог
// играть обычной камерой за спиной.
//
// Сверяем ДВА независимых признака ухода: смещение позиции (m_mCameraMatrix.pos против
// серверной точки) и поворот (активная камера Front против направления «камера -> цель»).
// Поворот считаем отдельно, потому что камера может стоять на месте, а уезжать видом —
// снаружи это одно и то же («камера уходит влево»). Направление взгляда берём у активной
// камеры: в b207 проверено, что camFr == (lookAt - pos)/|...| совпадает до второго знака.
//
// Возвращаем камеру НЕ ЧАЩЕ 2 раз в секунду (в b209 за 55 с сработало ровно один раз —
// на прилёте камеры из загрузочного экрана), иначе на каждом кадре она бы дёргалась.
// b212: отпускаем и когда игрок появился в мире (Spawn), и когда сервер САМ вернул
// управление (RPC 15 -> CPlayerPed::TogglePlayerControllable(true)). Второй случай в
// b211 пропускали, и придержка оставалась взведённой на старую точку: пока пед под
// игроком, она не применяется, но стоит серверу заморозить игрока в игре без команды
// камеры (анимация, наручники, /freeze) — камера прыгнула бы в старую точку. Замер
// b211: 18:04:06.979 RPC 15 разморозил педа, а held так и остался 1.
void CCamera::ClearServerCamera()
{
    if (ms_bServerCamHeld)
    {
        Log("[CAMHOLD] серверную камеру отпустил (управление вернулось игроку)");
    }
    ms_bServerCamHeld = false;
}

void CCamera::HoldServerCamera()
{
    if (!ms_bServerCamHeld || !ms_bServerCamPosValid)
        return;

    // b211: пока сервер ведёт камеру сам (перелёт RPC 82 длиной iTime мс) — не мешаем.
    if ((int32_t)(GetTickCount() - ms_dwServerCamAfter) < 0)
        return;

    // b211: придержка живёт только на замороженном педе (экран выбора). Если сервер вернул
    // игроку управление, камеру отпускаем сами — иначе приклеили бы её посреди игры.
    // Пишем про это ОДИН раз на каждое взведение: строка нужна, только чтобы отличить
    // «придержка не сработала» от «придержка не применялась».
    if (!ms_bPlayerFrozen)
    {
        if (!s_bHoldUnfrozenLogged)
        {
            s_bHoldUnfrozenLogged = true;
            Log("[CAMHOLD] придержка взведена, но пед под управлением игрока — не применяю");
        }
        return;
    }

    CCamera& TheCamera = *reinterpret_cast<CCamera*>(g_libGTASA + 0x9F86F8);
    RwMatrix matCam = TheCamera.m_mCameraMatrix.ToRwMatrix();
    const CVector vecWant = ms_vecServerCamPos;
    const float fDrift = fabsf(matCam.pos.x - vecWant.x)
        + fabsf(matCam.pos.y - vecWant.y) + fabsf(matCam.pos.z - vecWant.z);

    float fDot = 1.0f;
    if (ms_bServerLookAtValid)
    {
        const CVector vecLookWant = ms_vecServerLookAt;
        const float dwx = vecLookWant.x - vecWant.x;
        const float dwy = vecLookWant.y - vecWant.y;
        const float dwz = vecLookWant.z - vecWant.z;
        const float fLen = sqrtf(dwx * dwx + dwy * dwy + dwz * dwz);
        if (fLen > 0.01f)
        {
            CCam& activeCam = GetActiveCamera();
            fDot = (dwx * activeCam.Front.x + dwy * activeCam.Front.y
                + dwz * activeCam.Front.z) / fLen;
        }
    }

    if (fDrift <= 0.05f && fDot >= 0.9995f)
        return;

    static uint32_t s_dwLastHold = 0;
    static int s_nHoldLog = 0;
    const uint32_t dwNow = GetTickCount();
    if ((dwNow - s_dwLastHold) < 500)
        return;
    s_dwLastHold = dwNow;

    if (s_nHoldLog < 200)
    {
        s_nHoldLog++;
        Log("[CAMHOLD] сервер велел %.2f %.2f %.2f, а камера %.2f %.2f %.2f (сдвиг %.2f м, совпадение вида %.4f) — возвращаю",
            vecWant.x, vecWant.y, vecWant.z,
            matCam.pos.x, matCam.pos.y, matCam.pos.z, fDrift, fDot);
    }

    SetPosition(vecWant.x, vecWant.y, vecWant.z, 0.0f, 0.0f, 0.0f);
    if (ms_bServerLookAtValid)
    {
        LookAtPoint(ms_vecServerLookAt.x, ms_vecServerLookAt.y, ms_vecServerLookAt.z, 2);
    }
}