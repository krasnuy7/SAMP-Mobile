<p align="center">
  <img src="screenshots/main.png" width="300" alt="GTA 2.11 — главный экран">
</p>

<h1 align="center">🎮 GTA 2.11 — SA-MP Mobile — исходный код</h1>

<p align="center">
  <b>Версия клиента: GTA 2.11</b> (versionName <code>2.11</code>, versionCode <code>581</code>, пакет <code>com.gta.game</code>)<br>
  Мобильный клиент San Andreas Multiplayer для Android (ARM64). Лончер и игра — в одном APK.
</p>

<p align="center">
  <a href="https://github.com/krasnuy7/SAMP-Mobile/raw/main/GTA-2.11.apk"><img src="https://img.shields.io/badge/%D0%A1%D0%BA%D0%B0%D1%87%D0%B0%D1%82%D1%8C-APK-5D87FF?style=for-the-badge&logo=android&logoColor=white" alt="Скачать APK"></a>
  <a href="https://t.me/samp_android_app"><img src="https://img.shields.io/badge/Telegram-@samp_android_app-2CA5E0?style=for-the-badge&logo=telegram&logoColor=white" alt="Telegram"></a>
</p>

---

## 🇷🇺 Русский

### О чём эта ветка

Это **ветка `samp-code`** — здесь лежит **только исходный код проекта GTA 2.11**.
В неё **не входят**:

- кеш игры (~1.25 ГБ) — он **раздаётся отдельно**, в репозиторий не заливается;
- внутренняя документация и архивы исходников.

Готовый APK и краткое описание для игроков — в ветке [`main`](https://github.com/krasnuy7/SAMP-Mobile/tree/main).

### 📂 Что в репозитории

| Папка | Что внутри |
|---|---|
| `app/src/main/java/com/gta/launcher/` | лончер: список серверов, загрузка и проверка файлов, настройки |
| `app/src/main/java/com/gta/game/` | игровой UI (чат, инвентарь, TAB-список, загрузочный экран) |
| `app/src/main/cpp/samp/` | C++ клиент: сеть, хуки движка, рендер |
| `app/src/main/cpp/opus/` | Opus (голосовой чат) |
| `app/src/main/jniLibs/arm64-v8a/` | готовые нативные библиотеки, включая `libGame.so` |
| `image_app/` | исходники графики загрузочного экрана и логотипа |

### 📲 Для игрока: установка

1. Скачай [`GTA-2.11.apk`](https://github.com/krasnuy7/SAMP-Mobile/raw/main/GTA-2.11.apk) из ветки `main`.
2. Установи APK (Android **9.0+**, ARM64; разреши установку из неизвестных источников).
3. Открой приложение и выдай **«Доступ ко всем файлам»**.
4. Настройки → **«Проверить файлы»** → **«Скачать и установить»** — приложение само скачает кеш игры (~1.25 ГБ, один раз, лучше по Wi-Fi).
5. Добавь сервер через **+** в разделе «СЕРВЕРЫ» и нажми **«Играть»**.

### 💾 Где взять кеш игры (если не качать через лончер)

Кеш **не хранится в этом репозитории** — он распространяется отдельно:

- автоматически при первом запуске из «Проверить файлы»;
- вручную — ссылку на актуальный `cache.zip` публикуем в Telegram-канале **https://t.me/samp_android_app**.

Ручная установка: скачай `cache.zip` и распакуй его в

```text
/storage/emulated/0/GTA/
```

так, чтобы внутри `GTA/` оказались папки `anim/`, `audio/`, `data/`, `models/`, `SAMP/`, `texdb/`, `text/` и файлы `CINFO.BIN`, `gta_sa.set` и т.д.

### 🛠 Сборка из исходников

Требования:

- **JDK 17+**
- **Android Studio** (AGP 8.13.1) и **Android SDK 36**
- **NDK 26.2.11394342** (путь к SDK/NDK укажи в `local.properties` — в репозитории его нет)
- **CMake 3.22+** (ставится через SDK Manager)
- Gradle **8.13** (обёртка `gradlew` уже в репозитории)

Команды:

```bash
git clone -b samp-code https://github.com/krasnuy7/SAMP-Mobile.git
cd SAMP-Mobile
./gradlew :app:assembleDebug     # debug-сборка
```

- Готовые нативные библиотеки (`jniLibs/arm64-v8a/libGame.so` и др.) уже лежат в репозитории — отдельно собирать их не нужно.
- `google-services.json` (публичная конфигурация Firebase) включён, чтобы проект собирался «из коробки». Если делаешь свой форк — замени его на конфиг своего проекта Firebase.
- Подписи release-ключа в репозитории нет: для `assembleRelease` нужен свой keystore.
- ASan-сборка для отладки: `./gradlew :app:assembleDebug -PsampAsan=1`.

### 📋 Требования к устройству

- Android **9.0** (API 28) или новее, **ARM64**
- ~**1.5 ГБ** свободного места (файлы игры ~1.2 ГБ)
- Интернет для первого запуска

### 💬 Ссылки

- Telegram-канал: **https://t.me/samp_android_app**
- Сайт: **https://samp.mobi**
- Тестовый сервер: `s1.ukraine-mobile.online:7771`

### 🙏 Авторы

Оригинальные авторы клиента: **Egor Kuzn** ([bkuzn2](https://github.com/bkuzn2)) и **Vadim** ([kuzia15](https://github.com/kuzia15)).
Эта версия (GTA 2.11) дорабатывается и поддерживается в репозитории [krasnuy7/SAMP-Mobile](https://github.com/krasnuy7/SAMP-Mobile).

---

## 🇬🇧 English

### About this branch

This is the **`samp-code` branch** — it contains **only the GTA 2.11 project source code**.
It does **not** include:

- the game cache (~1.25 GB) — it is **distributed separately** and is not stored in this repository;
- internal documentation and source archives.

The ready-to-install APK and a short player guide live in the [`main`](https://github.com/krasnuy7/SAMP-Mobile/tree/main) branch.

### 📂 Repository layout

| Path | Contents |
|---|---|
| `app/src/main/java/com/gta/launcher/` | launcher: server list, file download/check, settings |
| `app/src/main/java/com/gta/game/` | in-game UI (chat, inventory, TAB list, loading screen) |
| `app/src/main/cpp/samp/` | C++ client: networking, engine hooks, rendering |
| `app/src/main/cpp/opus/` | Opus (voice chat) |
| `app/src/main/jniLibs/arm64-v8a/` | prebuilt native libraries, including `libGame.so` |
| `image_app/` | source art for the loading screen and logo |

### 📲 For players: installation

1. Download [`GTA-2.11.apk`](https://github.com/krasnuy7/SAMP-Mobile/raw/main/GTA-2.11.apk) from the `main` branch.
2. Install the APK (Android **9.0+**, ARM64; allow installs from unknown sources).
3. Open the app and grant **“All files access”**.
4. Settings → **“Check files”** → **“Download and install”** — the app downloads the game cache itself (~1.25 GB, once, Wi-Fi recommended).
5. Add a server with **+** in the “SERVERS” section and press **“Play”**.

### 💾 Where to get the game cache (if not via the launcher)

The cache is **not stored in this repository** — it is distributed separately:

- automatically on first launch via “Check files”;
- manually — the current `cache.zip` link is posted in the Telegram channel **https://t.me/samp_android_app**.

Manual install: download `cache.zip` and extract it into

```text
/storage/emulated/0/GTA/
```

so that inside `GTA/` you have `anim/`, `audio/`, `data/`, `models/`, `SAMP/`, `texdb/`, `text/` and files like `CINFO.BIN`, `gta_sa.set`.

### 🛠 Building from source

Requirements:

- **JDK 17+**
- **Android Studio** (AGP 8.13.1) and **Android SDK 36**
- **NDK 26.2.11394342** (set the SDK/NDK path in `local.properties` — it is not committed)
- **CMake 3.22+** (install via SDK Manager)
- Gradle **8.13** (the `gradlew` wrapper is included)

Build:

```bash
git clone -b samp-code https://github.com/krasnuy7/SAMP-Mobile.git
cd SAMP-Mobile
./gradlew :app:assembleDebug     # debug build
```

- Prebuilt native libraries (`jniLibs/arm64-v8a/libGame.so` and others) are already in the repo — no separate build needed.
- `google-services.json` (public Firebase config) is included so the project builds out of the box. If you fork it, replace it with your own Firebase project config.
- No release signing key is committed: `assembleRelease` requires your own keystore.
- ASan debug build: `./gradlew :app:assembleDebug -PsampAsan=1`.

### 📋 Device requirements

- Android **9.0** (API 28) or newer, **ARM64**
- ~**1.5 GB** of free space (game files are ~1.2 GB)
- Internet connection for the first launch

### 💬 Links

- Telegram channel: **https://t.me/samp_android_app**
- Website: **https://samp.mobi**
- Test server: `s1.ukraine-mobile.online:7771`

### 🙏 Credits

Original client authors: **Egor Kuzn** ([bkuzn2](https://github.com/bkuzn2)) and **Vadim** ([kuzia15](https://github.com/kuzia15)).
This GTA 2.11 version is maintained in the [krasnuy7/SAMP-Mobile](https://github.com/krasnuy7/SAMP-Mobile) repository.

---

## ⚠️ Дисклеймер / Disclaimer

**RU:** Клиент не связан с Rockstar Games / Take-Two Interactive. Файлы игры не входят в APK и в этот репозиторий — кеш скачивается отдельно и используется только для подключения к серверам SA-MP. Код предоставлен в образовательных целях. Играйте только на серверах, где это разрешено правилами.

**EN:** This client is not affiliated with Rockstar Games / Take-Two Interactive. Game assets are not part of the APK or this repository — the cache is distributed separately and used only to connect to SA-MP servers. The code is provided for educational and research purposes. Play only on servers where it is allowed by their rules.
