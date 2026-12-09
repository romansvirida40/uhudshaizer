# Сборка Uhudshaizer Pro

Нужно: **CMake ≥ 3.22**, компилятор C++17, интернет при первой конфигурации (JUCE 8.0.4 скачивается автоматически).
Если JUCE уже есть локально: `-DJUCE_DIR=C:/path/to/JUCE`.

## Windows (VST3 для FL Studio)

Установите **Visual Studio 2022** (workload «Desktop development with C++») и CMake.

```bat
cd Uhudshaizer
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target Uhudshaizer_VST3
```

Результат: `build\Uhudshaizer_artefacts\Release\VST3\Uhudshaizer Pro.vst3`

Чтобы плагин сам копировался в `C:\Program Files\Common Files\VST3` после сборки, добавьте
`-DUHUD_COPY_AFTER_BUILD=ON` (консоль нужно запустить от администратора).

## macOS (VST3 + AU)

Нужен Xcode (или Command Line Tools).

```bash
cd Uhudshaizer
cmake -B build -G Xcode -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"
cmake --build build --config Release --target Uhudshaizer_VST3 Uhudshaizer_AU
```

Результат:
- `build/Uhudshaizer_artefacts/Release/VST3/Uhudshaizer Pro.vst3`
- `build/Uhudshaizer_artefacts/Release/AU/Uhudshaizer Pro.component`

Для локального использования достаточно ad-hoc подписи:
`codesign --force --deep -s - "Uhudshaizer Pro.component"`.
Для распространения нужна подпись Developer ID и нотарификация Apple.

## Без компилятора: GitHub Actions

1. Создайте репозиторий на GitHub и загрузите туда папку проекта.
2. Workflow `.github/workflows/build.yml` запустится сам (или вручную: Actions → *Build Uhudshaizer Pro* → *Run workflow*).
3. На странице запуска появятся артефакты:
   - `Uhudshaizer-Pro-Windows-VST3`
   - `Uhudshaizer-Pro-macOS-VST3-AU` (universal: Apple Silicon + Intel)
   - `ui-screenshots`: скриншоты интерфейса из автотестов

## Тесты (Linux / macOS)

```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DUHUD_BUILD_TESTS=ON
cmake --build build --target UhudshaizerTests
xvfb-run -a build/UhudshaizerTests_artefacts/Release/UhudshaizerTests shots   # на Linux без экрана
```

Тест-хост проверяет DSP внутри процесса, затем загружает **собранный VST3-бинарник** через VST3-хост JUCE
и повторяет проверки на нём, после чего рендерит интерфейс в PNG.
