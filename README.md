# Particles

Редактор систем частиц: движок на C++20, UI на Qt 6, рендер — WebGL 2.0 в вебе и DirectX 12 на десктопе.

## Текущее состояние

- движок `particles_engine`: `Engine` (`Init` / `Tick` / `Shutdown`), сцена, RHI, рендерер и CPU-симуляция частиц;
- сцена из объектов с компонентами; система частиц — компонент `ParticleSystemComponent`;
- модель эмиттера из модулей по стадиям Spawn / Initialize / Update, данные частиц в SoA, детерминированный RNG;
- RHI с бэкендом **WebGL2**: буферы, шейдеры, пайплайны (PSO), render pass, command list, хэндлы;
- демо: фонтан искр (additive) и периодические вспышки над ним (alpha blend) — две системы, отрисовка инстансингом;
- редактор `particles_editor` на Qt Widgets, собирается через Qt for WebAssembly и показывает статус движка;
- бэкенд **DX12** пока не реализован: CMake явно сообщает об этом при конфигурации под Windows.

## Архитектура

```
editor/  (Qt)                engine/  (без Qt, статическая библиотека)
┌───────────────────┐        ┌────────────────────────────────────────────────┐
│ main.cpp          │        │ core/Engine        Init / Tick / Shutdown      │
│ DemoScene ────────┼───────►│   ├─ scene/Scene                               │
│ EngineHost ───────┼───────►│   │    └─ SceneObject (transform, иерархия)    │
│  rAF / QTimer     │        │   │         └─ ParticleSystemComponent         │
│ MainWindow (UI)   │        │   │              └─ simulation/ (CPU)          │
└───────────────────┘        │   └─ render/Renderer   проходы кадра           │
                             │        └─ render/ParticleRenderer              │
                             │ rhi/  IDevice, ICommandList, хэндлы            │
                             │   ├─ rhi/webgl  WebGLDevice    ← сейчас        │
                             │   └─ rhi/dx12   DX12Device     ← далее         │
                             └────────────────────────────────────────────────┘
```

Слои: **Engine → Scene / Renderer → RHI → бэкенд**. Выше RHI код не знает, какой графический API под ним.

### Сцена (`engine/include/particles/scene`)

- **`Scene`** владеет объектами и обновляет их каждый тик.
- **`SceneObject`** — имя, локальный `Transform` (позиция, кватернион, равномерный масштаб), родитель и дети, набор компонентов.
- **`Component`** — поведение, прикреплённое к объекту. Система частиц — это компонент `ParticleSystemComponent`, а не наследник `SceneObject`: так к одному объекту можно добавить и частицы, и что-то ещё.

### Симуляция частиц (`engine/include/particles/simulation`)

- **Asset и instance разделены.** `ParticleSystemAsset` / `EmitterAsset` — описание (то, что редактирует редактор и что будет сохраняться в файл). `ParticleSystemInstance` / `EmitterInstance` — живое состояние: частицы, время, RNG. Один asset может проигрываться многими инстансами.
- **Эмиттер — это набор модулей по стадиям:**

  | Стадия | Что делает | Модули |
  |---|---|---|
  | Spawn | сколько частиц родить за кадр | `SpawnRate`, `SpawnBurst` |
  | Initialize | стартовые значения новых частиц | `ConeShape`, `SphereShape`, `InitLifetime`, `InitSize`, `InitColor` |
  | Update | изменение живых частиц | `Gravity`, `Drag`, `SizeOverLife`, `ColorOverLife` |
  | Render | как рисовать | `SpriteRendererDesc` (режим смешивания) |

- **Модули без состояния:** только параметры, обрабатывают сразу диапазон частиц. Интегрирование `position += velocity * dt` делает эмиттер после всех Update-модулей.
- **Данные частиц в SoA** (`ParticleData`): отдельный массив на каждый атрибут — удобно для SIMD и для будущего переноса на GPU.
- **Параметры:** `FloatRange` (случайное значение между min и max), `FloatCurve` и `ColorGradient` (кусочно-линейные кривые по времени жизни).
- **Детерминизм:** свой PCG32 (`Random`), сид задаётся на инстанс, у каждого эмиттера свой поток. Одинаковый сид — одинаковый результат на всех платформах.
- **Пространство симуляции:** `World` — частицы остаются в мире, когда объект двигается; `Local` — двигаются вместе с объектом.
- **Рендер:** `ParticleRenderer` собирает частицы всех эмиттеров в один инстанс-буфер и рисует их пачками по режиму смешивания.

### RHI (`engine/include/particles/rhi`)

- **`IDevice`** создаёт ресурсы, отдаёт возможности (`DeviceCaps`) и swapchain, начинает и заканчивает кадр.
- **`ICommandList`** записывает работу кадра: render pass, пайплайн, буферы, viewport/scissor, `Draw`/`DrawIndexed` с инстансингом.
- **Ресурсы адресуются хэндлами** (`BufferHandle`, `ShaderHandle`, `PipelineHandle`) с поколением: обращение к удалённому ресурсу обнаруживается.
- **Буферы:** vertex / index / uniform, `Static` (данные при создании) или `Dynamic` (обновляются каждый кадр).
- **Пайплайн (PSO)** неизменяемый: шейдеры, раскладка вершин (на вершину или на инстанс), топология, rasterizer, depth-stencil, blend (пресеты: alpha, premultiplied, additive, multiply), форматы целей.
- **Alpha test** — не состояние пайплайна, а `discard` в шейдере.
- **Ограничения WebGL2 заложены в API:** нет compute, нет `baseVertex`/`firstInstance`, uniform-блоки связываются по имени (`UniformBufferBinding`).

### Прочее

- **Движок не зависит от Qt.** Редактор передаёт ему `SurfaceDesc` — куда рисовать: CSS-селектор `<canvas>` в вебе, `HWND` на Windows.
- **Бэкенд выбирается при сборке** (`PARTICLES_RENDER_BACKEND`: `WebGL2` | `DX12`), устройство создаёт `rhi::CreateDevice()`.
- **В вебе** Qt UI и рендер движка живут в разных элементах страницы (`#qt-ui` и `#viewport`, см. [editor/web/index.html](editor/web/index.html)), поэтому их WebGL-состояния не пересекаются.
- **Шейдеры** пока на GLSL ES 3.00 прямо в коде; с появлением DX12 перейдут на HLSL с кросс-компиляцией.

```
CMakeLists.txt             корневой проект
CMakePresets.json          пресеты web-debug / web-release
cmake/                     выбор платформы и бэкенда, общие флаги
engine/include/particles   публичный API: core/, rhi/, scene/, simulation/
engine/src/rhi             реализации RHI (webgl/)
engine/src/render          рендерер поверх RHI
engine/src/scene           сцена, объекты, компонент системы частиц
engine/src/simulation      данные частиц, модули, инстансы систем
editor/src                 Qt-приложение и демо-сцена
editor/web/index.html      страница веб-сборки
tools/                     bootstrap, сборка, локальный сервер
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
