//
// Created by x1y2z on 20.04.2023.
//

#include "RenderWare.h"
#include "../vendor/armhook/patch.h"

RpSkin* RpSkinGeometryGetSkin(RpGeometry* geometry) {
    // Адрес был 0x25DEA0 — это СЕРЕДИНА .rodata (секция 0x23D450..0x2755B4,
    // символа по этому адресу нет). Первый LOAD-сегмент libGame.so помечен
    // R+E, поэтому прыжок туда не падал на доступе, а давал SIGILL
    // (ILL_ILLOPC) — «выполнение данных». 11.09.2026, 17:49:08 и 17:49:58,
    // стек: CreatePedSnapShot <- CTextDraw::SnapshotProcess.
    // Обёртка просто ни разу не вызывалась, пока в неё не упёрся новый guard
    // «клэмп скин-атомиков?» перед раздачей иерархии.
    // Настоящий адрес — по таблице символов libGame.so:
    //   0x784D00  RpSkinGeometryGetSkin
    //   дизасм: adrp/ldr [0x83e7c8] -> ldrsw offset -> ldr x0,[x0,x8]
    //   (читает поле скин-плагина из ГЕОМЕТРИИ, x0 = geometry)
    // Ровно эту функцию движок зовёт в CClumpModelInfo::CreateInstance
    // (0x530C28: ldr x0,[atomic,#0x30] -> bl RpSkinGeometryGetSkin).
    return CHook::CallFunction<RpSkin*>(g_libGTASA + 0x784D00, geometry);
}

RpHAnimHierarchy* RpSkinAtomicGetHAnimHierarchy(const RpAtomic* atomic) {
    return CHook::CallFunction<RpHAnimHierarchy*>(g_libGTASA + 0x784CEC, atomic);
}
