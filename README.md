# Particles

Редактор систем частиц: движок на C++20, UI на Qt 6, рендер — WebGL 2.0 в вебе и DirectX 12 на десктопе.

## Текущее состояние

- движок `particles_engine`: `Engine` (`Init` / `Tick` / `Shutdown`), сцена, RHI, рендерер и CPU-симуляция частиц;
- сцена из объектов с компонентами; система частиц — компонент `ParticleSystemComponent`, камера — `CameraComponent`;
- 3D-вид: перспективная камера, частицы-billboard'ы, опорная сетка на плоскости XZ;
- навигация во viewport мышью: правая кнопка — вращение вокруг точки, левая — сдвиг вдоль осей камеры, колесо — приближение;
- модель эмиттера из модулей по стадиям Spawn / Initialize / Update, данные частиц в SoA, детерминированный RNG;
- RHI с бэкендом **WebGL2**: буферы, текстуры, шейдеры, пайплайны (PSO), render pass, command list, хэндлы;
- спрайты с текстурой и покадровой анимацией (flipbook): размер кадра в пикселях, скорость в кадрах в секунду или «за время жизни»;
- демо: фонтан (круглые искры и вытянутые по скорости штрихи, additive), периодические вспышки над ним (alpha blend) и бирюзовые взрывы из flipbook-текстуры 8×8 — три системы, отрисовка инстансингом;
- редактор `particles_editor` на Qt Widgets, собирается через Qt for WebAssembly и показывает статус движка;
- бэкенд **DX12** пока не реализован: CMake явно сообщает об этом при конфигурации под Windows.

## Архитектура

```
editor/  (Qt)                engine/  (без Qt, статическая библиотека)
┌───────────────────┐        ┌────────────────────────────────────────────────┐
│ main.cpp          │        │ core/Engine        Init / Tick / Shutdown      │
│ DemoScene ────────┼───────►│   ├─ scene/Scene                               │
│ ViewportInput     │        │   │    └─ SceneObject (transform, иерархия)    │
│  └─ ViewportCamera│        │   │         ├─ ParticleSystemComponent         │
│     Controller ───┼───────►│   │         │    └─ simulation/ (CPU)          │
│ EngineHost ───────┼───────►│   │         └─ CameraComponent                 │
│  rAF / QTimer     │        │   └─ render/Renderer   проходы кадра           │
│ MainWindow (UI)   │        │        ├─ render/GridRenderer                  │
└───────────────────┘        │        └─ render/ParticleRenderer              │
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
- **Место в сцене как матрица:** `Transform::ToMatrix()`, `SceneObject::GetLocalMatrix()` / `GetWorldMatrix()` (`Matrix4x4` в `core/Matrix.h`).
- **`CameraComponent`** — камера в позиции и с поворотом своего объекта. Настройки проекции (`CameraProjection`): вертикальный FOV 60°, near 0.05, far 500; соотношение сторон берётся из viewport. `GetViewMatrix()` — обратная мировая матрица объекта, `GetProjectionMatrix()` — перспектива. Сцена рисуется из первой камеры (`Scene::FindCamera()`).

### Соглашения о координатах

- Мир правосторонний, **+Y вверх**; камера смотрит вдоль своей локальной **−Z**.
- `Matrix4x4` — для векторов-столбцов (`v' = M * v`, `A * B` применяет сначала `B`), хранится по столбцам: так же, как `mat4` в GLSL и `float4x4` в HLSL по умолчанию, поэтому копируется в константы без транспонирования.
- Диапазон глубины в clip space зависит от API: `[-1, 1]` в WebGL, `[0, 1]` в D3D12. Рендерер берёт его из `DeviceCaps::clipSpaceDepthZeroToOne` и строит проекцию под устройство.

### Камера в редакторе

`ViewportCameraController` (`editor/src`) двигает объект "Editor Camera" по орбите вокруг точки фокуса (pivot):

| Ввод | Действие |
|---|---|
| правая кнопка + движение | вращение вокруг pivot: yaw вокруг мировой оси Y, pitch вокруг оси X камеры (ограничен ±89°) |
| левая кнопка + движение | сдвиг камеры и pivot вдоль осей X и Y камеры: точка на глубине pivot идёт за курсором |
| колесо | приближение / удаление от pivot |

Стартовый вид и чувствительность — в `ViewportCameraController::View` и `Settings`. Мышь приходит из `ViewportInput`: в вебе это DOM-события `<canvas id="viewport">`. Drag начинается во viewport и продолжается по всей странице, пока кнопка не отпущена; контекстное меню над viewport отключено.

### Симуляция частиц (`engine/include/particles/simulation`)

- **Asset и instance разделены.** `ParticleSystemAsset` / `EmitterAsset` — описание (то, что редактирует редактор и что будет сохраняться в файл). `ParticleSystemInstance` / `EmitterInstance` — живое состояние: частицы, время, RNG. Один asset может проигрываться многими инстансами.
- **Эмиттер — это набор модулей по стадиям:**

  | Стадия | Что делает | Модули |
  |---|---|---|
  | Spawn | сколько частиц родить за кадр | `SpawnRate`, `SpawnBurst` |
  | Initialize | стартовые значения новых частиц | `ConeShape`, `SphereShape`, `InitLifetime`, `InitSize`, `InitColor` |
  | Update | изменение живых частиц | `Gravity`, `Drag`, `SizeOverLife`, `ColorOverLife`, `SizeOverVelocity` |
  | Render | как рисовать | `SpriteRendererDesc`: режим смешивания, выравнивание (к камере / по скорости), текстура и её анимация |

- **Модули без состояния:** только параметры, обрабатывают сразу диапазон частиц. Интегрирование `position += velocity * dt` делает эмиттер после всех Update-модулей.
- **Данные частиц в SoA** (`ParticleData`): отдельный массив на каждый атрибут — удобно для SIMD и для будущего переноса на GPU.
- **Спрайт и flipbook** (`SpriteRendererDesc`): `texture` — `Image` (RGBA8 в памяти, без текстуры рисуется мягкая круглая точка), умножается на цвет частицы. `animation` (`SpriteAnimation`) делит текстуру на сетку кадров `frameWidth × frameHeight` пикселей (слева направо, сверху вниз; `frameCount` ограничивает число кадров) и проигрывает их по возрасту частицы:
  - `FramesPerSecond` — `framesPerSecond` кадров в секунду, `loop` зацикливает или останавливает на последнем кадре;
  - `OverLifetime` — вся последовательность `cycles` раз за время жизни частицы.

  Кадр считается на CPU и уходит в шейдер как UV-прямоугольник на частицу. Частицы одного режима смешивания и одной текстуры рисуются одним draw call.
- **Выравнивание** (`SpriteAlignment`): `Camera` — спрайт стоит ровно на экране; `Velocity` — ось X спрайта идёт по скорости, это нужно для `SizeOverVelocity`.
- **`SizeOverVelocity`** вытягивает частицу вдоль направления полёта (искры, дождь): ширина остаётся `size`, длина `size + speed * lengthPerSpeed`, но не больше `size * maxStretch`. Результат хранится в атрибуте `stretch` (длина / ширина) и действует при выравнивании `Velocity`. Модуль читает текущие размер и скорость, поэтому ставится после `SizeOverLife`, `Gravity` и `Drag`.
- **Параметры:** `FloatRange` (случайное значение между min и max), `FloatCurve` и `ColorGradient` (кусочно-линейные кривые по времени жизни).
- **Детерминизм:** свой PCG32 (`Random`), сид задаётся на инстанс, у каждого эмиттера свой поток. Одинаковый сид — одинаковый результат на всех платформах.
- **Пространство симуляции:** `World` — частицы остаются в мире, когда объект двигается; `Local` — двигаются вместе с объектом.
- **Рендер:** `ParticleRenderer` собирает частицы всех эмиттеров в один инстанс-буфер и рисует их пачками по режиму смешивания. Квады разворачиваются к камере в вершинном шейдере (в view space), их ось X направлена вдоль проекции скорости на плоскость экрана и растянута на `stretch`; при полёте на камеру или от неё штрих укорачивается.
- **Кадр:** `Renderer` один раз за кадр пишет `FrameConstants` (view и projection) в uniform-буфер; его используют и сетка (`GridRenderer`), и частицы.

### RHI (`engine/include/particles/rhi`)

- **`IDevice`** создаёт ресурсы, отдаёт возможности (`DeviceCaps`) и swapchain, начинает и заканчивает кадр.
- **`ICommandList`** записывает работу кадра: render pass, пайплайн, буферы, текстуры, viewport/scissor, `Draw`/`DrawIndexed` с инстансингом.
- **Ресурсы адресуются хэндлами** (`BufferHandle`, `TextureHandle`, `ShaderHandle`, `PipelineHandle`) с поколением: обращение к удалённому ресурсу обнаруживается.
- **Буферы:** vertex / index / uniform, `Static` (данные при создании) или `Dynamic` (обновляются каждый кадр).
- **Текстуры:** 2D RGBA8 с неизменяемым содержимым, по желанию с mip-цепочкой. Сэмплер (фильтрация, адресация) задаётся в пайплайне для каждого слота текстуры (`TextureBinding`), как static sampler в D3D12.
- **Пайплайн (PSO)** неизменяемый: шейдеры, раскладка вершин (на вершину или на инстанс), топология, rasterizer, depth-stencil, blend (пресеты: alpha, premultiplied, additive, multiply), форматы целей.
- **Alpha test** — не состояние пайплайна, а `discard` в шейдере.
- **Ограничения WebGL2 заложены в API:** нет compute, нет `baseVertex`/`firstInstance`, uniform-блоки и сэмплеры связываются по имени (`UniformBufferBinding`, `TextureBinding`).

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
engine/src/render          рендерер поверх RHI: константы кадра, сетка, частицы
engine/src/scene           сцена, объекты, компоненты системы частиц и камеры
engine/src/simulation      данные частиц, модули, инстансы систем
editor/src                 Qt-приложение, демо-сцена, камера редактора, ввод мыши, загрузка картинок
editor/assets              ресурсы демо (текстуры), вшиваются в приложение как Qt resources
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
