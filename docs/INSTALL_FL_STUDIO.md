# Установка в FL Studio

## Windows

1. Скопируйте папку **`Uhudshaizer Pro.vst3`** целиком в
   `C:\Program Files\Common Files\VST3\`
2. Откройте FL Studio → **Options → Manage plugins**.
3. Нажмите **Find installed plugins** (или *Find more plugins*). В списке появится
   **Uhudshaizer Pro** (производитель *Uhudshaizer Audio*, категория *Effect / EQ*). Отметьте звёздочкой, чтобы он попал в избранное.
4. В Mixer выберите дорожку → пустой слот эффекта → **Uhudshaizer Pro**.

## macOS

1. VST3: `Uhudshaizer Pro.vst3` → `~/Library/Audio/Plug-Ins/VST3/`
   AU: `Uhudshaizer Pro.component` → `~/Library/Audio/Plug-Ins/Components/`
2. Если сборка не нотарифицирована, один раз снимите карантин:
   `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"Uhudshaizer Pro.vst3"`
3. FL Studio → Manage plugins → Find installed plugins.

## Полезно знать в FL Studio

- **Автоматизация:** любую ручку → правый клик → *Create automation clip*, или
  *Tools → Last tweaked → Create automation clip*. Все параметры (24 полосы, Rage Mode, уровень Rage и т. д.)
  видны хосту.
- **Сохранение:** все настройки, MIDI-привязки, слот A/B, настройки анализатора и размер окна сохраняются в проекте `.flp`.
- **Задержка (Linear Phase / Spectral / Oversampling):** плагин сообщает задержку хосту, FL Studio компенсирует её автоматически
  (PDC). Текущее значение показано внизу окна: *Latency: N smp*.
- **Sidechain-анализатор:** в Mixer направьте другую дорожку на эту как *Sidechain to this track*, затем в окне обёртки
  плагина (шестерёнка → *Processing*) назначьте вход 2 на sidechain. В Uhudshaizer включите *Analyzer → External sidechain*.
- **MIDI Learn:** чтобы плагин получал CC, в обёртке плагина (*Processing / MIDI*) задайте *Input port* и выставьте такой же порт у
  MIDI-контроллера (*Options → MIDI settings*).
- **Instance List** видит другие экземпляры, только если они работают в одном процессе. Не включайте *Make bridged* /
  *Use fixed size buffers* в отдельном процессе для этих дорожек.
