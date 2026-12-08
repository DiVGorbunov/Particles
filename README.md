# Particles

Редактор систем частиц: движок на C++20, UI на Qt 6, рендер — WebGL 2.0 в вебе и DirectX 12 на десктопе.

## Текущее состояние (0.1.0)

Каркас проекта:

- движок `particles_engine` с абстракцией рендера (`Engine::Init` / `Tick` / `Shutdown`, интерфейс `IRenderer`);
- бэкенд **WebGL2**: свой WebGL-контекст на `<canvas>`, очистка кадра одним цветом;
- редактор `particles_editor` на Qt Widgets, собирается через Qt for WebAssembly и показывает строку и статус движка;
- бэкенд **DX12** пока не реализован: CMake явно сообщает об этом при конфигурации под Windows.

## Архитектура

```
editor/  (Qt, приложение)                 engine/  (без Qt, статическая библиотека)
┌──────────────────────────┐              ┌─────────────────────────────────────┐
│ main.cpp                 │              │ core/Engine     Init/Tick/Shutdown  │
│ EngineHost ── владеет ───┼─────────────►│ core/Log                            │
│   цикл кадров:           │              │ render/IRenderer   (интерфейс)      │
│   rAF (web) / QTimer     │              │ render/RendererFactory              │
│ MainWindow  (Qt UI)      │              │   ├─ webgl/WebGLRenderer  ← сейчас  │
└──────────────────────────┘              │   └─ dx12/DX12Renderer   ← далее    │
                                          └─────────────────────────────────────┘
```

- **Движок не зависит от Qt.** Редактор передаёт ему `SurfaceDesc` — куда рисовать: CSS-селектор `<canvas>` в вебе, `HWND` на Windows.
- **Бэкенд выбирается при сборке** (`PARTICLES_RENDER_BACKEND`: `WebGL2` | `DX12`); в коде движка доступен через `RenderBackend` и `CreateRenderer()`.
- **В вебе** Qt UI и рендер движка живут в разных элементах страницы (`#qt-ui` и `#viewport`, см. [editor/web/index.html](editor/web/index.html)), поэтому их WebGL-состояния не пересекаются.

```
CMakeLists.txt           корневой проект
CMakePresets.json        пресеты web-debug / web-release
cmake/                   выбор платформы и бэкенда, общие флаги
engine/include/particles публичный API движка
engine/src               реализация, render/webgl — WebGL2-бэкенд
editor/src               Qt-приложение
editor/web/index.html    страница веб-сборки
tools/                   bootstrap, сборка, локальный сервер
```

## Зависимости

Всё ставится локально в `.deps/` (в git не попадает, админ-права не нужны):

| Компонент | Версия | Зачем |
|---|---|---|
| CMake, Ninja | 3.31.6, 1.11.1 | сборка (из pip, в `.deps/venv`) |
| Qt for WebAssembly | 6.10.3 `wasm_singlethread` | UI в вебе |
| Qt desktop | 6.10.3 `msvc2022_64` | host-инструменты Qt (moc, rcc), позже — десктоп-редактор |
| Emscripten | 4.0.7 | компилятор под WebAssembly (версия, с которой собран Qt 6.10) |

Нужны заранее: Windows, Python 3.9+, git. Для будущей DX12-сборки — Visual Studio 2022 и Windows SDK.

## Сборка и запуск (веб)

```powershell
powershell -ExecutionPolicy Bypass -File tools/bootstrap.ps1   # один раз, ~2.5 ГБ
powershell -ExecutionPolicy Bypass -File tools/build-web.ps1   # -Preset web-debug для отладки
python tools/serve.py                                          # затем открыть http://127.0.0.1:8080/
```

Результат сборки — `build/web-release/bin/`. Слева на странице Qt UI, справа viewport движка.

Из IDE можно использовать `CMakePresets.json` напрямую: пресеты указывают на тулчейн в `.deps`. Чтобы собирать из своего терминала, подключите окружение: `. tools/env.ps1`.

При обновлении Qt или Emscripten поменяйте версии в `tools/bootstrap.ps1` и пути в `CMakePresets.json`.
