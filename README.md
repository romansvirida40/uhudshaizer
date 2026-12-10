# UHUDSHAIZER PRO

Параметрический / динамический эквалайзер (VST3 / AU, JUCE, C++17) с режимом **Rage Mode** —
кнопка **«МОРГНУТЬ СО ВСЕЙ СИЛЫ»**.

Есть кнопка **Detect**: плагин сам слушает звук, находит лишнее (муть, резкость, гул) и недостающее (бас, воздух) и предлагает полосы.

Цепочка обработки: **INPUT → UHUDSHAIZER EQ → (Spectral Dynamics) → Character → RAGE DISTORTION → Width → Mix / Delta → Gain / Pan / Phase → OUTPUT**

![UI](docs/screenshots/ui_normal.png)

## Документация

| Файл | Что внутри |
|---|---|
| [docs/BUILD.md](docs/BUILD.md) | Сборка под Windows и macOS (VST3, AU), автоматическая сборка через GitHub Actions |
| [docs/INSTALL_FL_STUDIO.md](docs/INSTALL_FL_STUDIO.md) | Установка и подключение в FL Studio |
| [docs/USAGE.md](docs/USAGE.md) | Инструкция по использованию: мышь, клавиши, все режимы |
| [docs/REPORT.md](docs/REPORT.md) | Отчёт: что реализовано, как проверено и что ещё не сделано |

## Структура проекта

```
Uhudshaizer/
├── CMakeLists.txt              сборка (JUCE подтягивается автоматически)
├── Resources/                  3 фотографии Rage Mode (встраиваются в бинарник)
├── Source/
│   ├── Parameters.*            все 450 параметров (24 полосы × 18 + 13 глобальных + 5 Rage)
│   ├── PluginProcessor.*       аудиопоток, переключение режимов без щелчков, состояние, A/B
│   ├── PluginEditor.*          окно, масштабирование, fullscreen, меню пресетов/настроек
│   ├── dsp/
│   │   ├── FilterMath.*        расчёт фильтров (TPT SVF) + точная АЧХ для графика
│   │   ├── EQEngine.*          IIR-движок: 24 полосы, L/R/M/S, dynamic EQ, solo
│   │   ├── LinearPhaseEQ.*     FIR 2×2 матрица (L/R/M/S), FFT-свёртка, фоновый расчёт
│   │   ├── SpectralDynamics.*  STFT-динамика по отдельным частотам внутри полосы
│   │   ├── RageEngine.*        character + 3 уровня дисторшена, oversampling 1–8x
│   │   └── Analyzer.*          lock-free FIFO, FFT-анализатор Pre/Post/Sidechain
│   ├── core/                   пресеты, MIDI Learn, EQ Match, подгонка кривой, список экземпляров
│   └── gui/                    LookAndFeel, верхняя панель, график, панель полосы, Rage-визуал
├── installer/Uhudshaizer.iss  установщик Windows (Inno Setup)
├── Tests/PluginTests.cpp       тест-хост: DSP, состояние, загрузка реального VST3, скриншоты
├── docs/                       инструкции, отчёт, скриншоты
└── .github/workflows/build.yml сборка Windows VST3 + macOS VST3/AU + прогон тестов
```
