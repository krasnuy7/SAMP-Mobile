#!/system/bin/sh
# ASan-wrapper: используется ТОЛЬКО в debuggable-сборке с useLegacyPackaging
# (gradle -PsampAsan=1). Для обычных сборок Android игнорирует wrap.sh.
HERE="$(cd "$(dirname "$0")" && pwd)"
# ВАЖНО: env ASAN_OPTIONS перекрывает __asan_default_options() из main.cpp.
# abort_on_error=1 здесь убивал процесс на первом отчёте и обнулял
# -fsanitize-recover=address: recover не работал.
export ASAN_OPTIONS=abort_on_error=0:halt_on_error=0:detect_leaks=0:allocator_may_return_null=1:handle_segv=1:print_stacktrace=1
export LD_PRELOAD="$HERE/libclang_rt.asan-aarch64-android.so"
exec "$@"
