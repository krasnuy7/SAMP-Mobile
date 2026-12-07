cmake_minimum_required(VERSION 3.12)
project(samp)

set(CMAKE_CXX_STANDARD 20)

# Mobile fix (kuzia): RakPeer::Startup spawns UpdateNetworkLoop (pthread_create),
# so the network thread and the game thread (Receive/Send) always run on the same
# RakPeer instance. Without _RAKNET_THREADSAFE every rakPeerMutexes Lock/Unlock is
# a no-op -> Send()/packet structures race with RunUpdateCycle -> corrupted packets,
# crash in ReceiveIgnoreRPC / DeallocatePacket (delete packet->data).
add_definitions(-D_RAKNET_THREADSAFE)

if(${ANDROID_ABI} STREQUAL "armeabi-v7a")
    add_definitions(-DVER_x32=true)
    set(GLOSSHOOK_ABI "ARM")
elseif(${ANDROID_ABI} STREQUAL "arm64-v8a")
    add_definitions(-DVER_x32=false)
    set(GLOSSHOOK_ABI "ARM64")
endif()

file(GLOB_RECURSE SOURCES
        ${CMAKE_CURRENT_LIST_DIR}/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/**/**/*.c*
        ${CMAKE_CURRENT_LIST_DIR}/**/**/**/**/**/**/**/**/**/*.c*
)

include_directories(
        ${CMAKE_CURRENT_LIST_DIR}
        ${CMAKE_CURRENT_LIST_DIR}/util/
        ${CMAKE_CURRENT_LIST_DIR}/vendor/armhook
        ${CMAKE_CURRENT_LIST_DIR}/vendor/imgui
        ${CMAKE_CURRENT_LIST_DIR}/vendor/
        ${CMAKE_CURRENT_LIST_DIR}/game/RW/
        ${CMAKE_CURRENT_LIST_DIR}/game/Core/
)

add_library(samp SHARED ${SOURCES})

# b581: шейпер арабского/персидского текста. Добавлен явно: GLOB_RECURSE не
# подхватывает новые файлы, пока CMake не переконфигурируется (иначе линковка
# падает на undefined ArabicText::Shape).
target_sources(samp PRIVATE ${CMAKE_CURRENT_LIST_DIR}/gui/arabic_text.cpp)

target_link_libraries(samp
        log
        android
        EGL
        GLESv3
        opus
        shadowhook::shadowhook
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/bass/libs/${ANDROID_ABI}/libbass.so
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/bass/libs/${ANDROID_ABI}/libbass_ssl.so
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/GlossHook/libs/${GLOSSHOOK_ABI}/libGlossHook.a
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/GlossHook/libs/${GLOSSHOOK_ABI}/libGlossHook.so
)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -w -g -fvisibility=hidden -pthread -Wall -O3 -fexceptions -fstack-protector-strong")
target_compile_options(samp PRIVATE
        $<$<CONFIG:Debug>:-fvisibility=default>
        $<$<CONFIG:Release>:-fvisibility=hidden>
)
target_link_options(samp PRIVATE "-Wl,-z,max-page-size=16384")

# ASan-вариант (диагностика порчи кучи): cmake -DSAMP_ASAN=ON (gradle -PsampAsan=1)
if (SAMP_ASAN)
    message(STATUS "SAMP_ASAN=ON — libsamp с AddressSanitizer (recover: не падать)")
    # -fsanitize-recover=address обязателен вместе с halt_on_error=0 в
    # __asan_default_options: без него ASan всегда завершает процесс после
    # первого отчёта, и собрать все нарушения за один заход нельзя.
    target_compile_options(samp PRIVATE -fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer)
    target_link_options(samp PRIVATE -fsanitize=address -fsanitize-recover=address)
endif()

