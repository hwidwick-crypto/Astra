# Astra-Main

Модуль, который лоудер Astra инжектит в `GTA5.exe`: оверлей Dear ImGui поверх
DirectX 11. Собирается в `Astra-Main.dll` и не запускается самостоятельно —
его маппит лоудер через kernel-драйвер.

## Что внутри

- `src/dllmain.cpp` — `DllMain`: журнал и запуск оверлея **на перехваченном
  потоке игры**. Свой поток не создаётся: образ замаплен вручную и не
  зарегистрирован в загрузчике, поэтому новый поток не получил бы TLS нашего
  статического CRT и умер бы до первой строки.
- `src/overlay.cpp` — хук `IDXGISwapChain::Present` во всех vtable
  `SwapChain`..`SwapChain3` (слот 8), инициализация ImGui на устройстве игры,
  подмена `WndProc` окна игры и отрисовка.
- `src/log.cpp` — журнал `%LOCALAPPDATA%\RageLoader\logs\astra-main.log`.
- `vendor/imgui` — Dear ImGui 1.93.1 (ядро + бэкенды Win32/DX11).

Меню открывается и закрывается клавишей **Insert**. По умолчанию открыто.
Внутри — тестовые элементы, чтобы было видно, что модуль живой и кадры идут.

## Сборка

```powershell
cd C:\Users\Windows\Desktop\Astra\Astra-Main
.\build.ps1                 # Release
.\build.ps1 -Configuration Debug
```

Результат: `bin\Release\Astra-Main.dll`. Скрипт сборки дополнительно копирует
свежий модуль рядом с лоудером: `..\Astra-loader\bin\Release\Astra-Main.dll`.

Нужны Visual Studio с компонентом «Desktop development with C++» и CMake.
ImGui уже включён в `vendor/imgui`, скачивать ничего не нужно.

## Как это попадает в игру

Лоудер (`Astra-loader`):

1. маппит kernel-драйвер из expand-ragemp-v2 через kdmapper;
2. ждёт `GTA5.exe`;
3. через comm-канал драйвера расширяет VAD модуля в игре и записывает туда
   образ `Astra-Main.dll`;
4. запускает точку входа через хот-экспорт `user32` (своего потока в игре
   не создаётся, `DllMain` идёт как `_DllMainCRTStartup(hinst, 1, 0)`).

Поэтому модуль собран со статическим CRT (`/MT`): ему нельзя зависеть от
`vcruntime140.dll` в чужом процессе.

## Отладка

- `%LOCALAPPDATA%\RageLoader\logs\astra-main.log` — `DLL_PROCESS_ATTACH`,
  установка хука, размер swapchain, ошибки.
- Журнал лоудера — шаги `[inject]`: расширение VAD, запись секций, импорты,
  запуск точки входа.
- Если меню не появляется, а в журнале есть `Present hooked`, значит хук встал,
  но игра не отдаёт кадры (например, свёрнута).

## Ограничения

- Это каркас модуля: фич, SDK игры и обхода античитов здесь нет.
- Модуль не выгружается: живёт до закрытия игры.
- `Stop()` пока ничего не делает — снятие хука не реализовано.