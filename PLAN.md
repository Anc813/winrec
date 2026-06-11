# winrec — Текущее состояние и план

## Текущее состояние

Проект в стадии **Этап 1** — базовый захват одного устройства → MP4.

### Созданные файлы

| Файл | Описание | Статус |
|------|----------|--------|
| `winrec.h` | Общие типы, макросы, `AudioData` | Готово |
| `winrec_config.h` | Конфигурация (AAC, 48kHz, stereo) | Готово |
| `winrec_audio_capture.h` | WASAPI захват (loopback + mic), lock-free ring buffer | Готово |
| `winrec_encoder.h` | MF AAC кодирование → MP4, resampler | Готово |
| `winrec_device_enum.h` | Перечисление устройств, пиковые уровни | Готово |
| `winrec_tray.h` | Tray UI (заглушка) | Заглушка |
| `winrec.c` | Точка входа, main loop | Готово |
| `build.cmd` | Скрипт сборки (MSVC) | Готово |

### Что реализовано

- WASAPI loopback capture (системный звук)
- WASAPI microphone capture
- Lock-free ring buffer для передачи данных между потоками
- Media Foundation AAC кодирование
- Автоматическое перечисление всех аудиоустройств
- Запись со всех активных устройств в отдельные файлы

### Что НЕ реализовано

- Tray UI (только заглушка)
- Мультиплексирование в один MP4
- Авто-определение активных устройств (динамический запуск/остановка)
- Конфигурация (битрейт, формат, папка вывода)
- Fragmented MP4 (crash-safety)
- Горячие клавиши

---

## Установка Visual Studio

### Что нужно установить

1. **Visual Studio 2022** (Community免费)
   - Скачать: https://visualstudio.microsoft.com/downloads/

2. **При установке выбрать рабочий нагрузку:**
   - **"Разработка классических приложений для Windows"** (Desktop development with C++)
     - Это включает:
       - Компилятор MSVC (cl.exe)
       - Windows SDK
       - CMake tools
       - Отладчик

3. **Дополнительные компоненты (проверить в "Individual Components"):**
   - MSVC v143 - VS 2022 C++ x64/x86 build tools
   - Windows 10/11 SDK (последняя версия)
   - C++ ATL для latest build tools

### После установки

1. Открыть **"Developer Command Prompt for VS 2022"**
   - Найти через поиск Windows: "Developer Command Prompt"
   - Или: `C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat`

2. Перейти в папку проекта:
   ```
   cd C:\path\to\winrec
   ```

3. Запустить сборку:
   ```
   build.cmd
   ```

### Проверка установки

В Developer Command Prompt выполнить:
```
cl
```
Должно вывести информацию о компиляторе MSVC.

---

## План (Этапы)

### Этап 1: Базовый захват одного устройства ✅ (код готов)
- [x] WASAPI loopback capture (system audio)
- [x] Lock-free ring buffer (из wcap)
- [x] Media Foundation encoder (AAC → MP4)
- [ ] **Сборка и тестирование на Windows**

### Этап 2: Микрофоны
- [ ] WASAPI capture (microphone input)
- [ ] Enumerator для поиска всех входных устройств
- [ ] Параллельная запись loopback + mic

### Этап 3: Tray UI
- [ ] Иконка в трее
- [ ] Контекстное меню
- [ ] Start/Stop запись
- [ ] Выбор устройств

### Этап 4: Авто-определение
- [ ] Мониторинг пиковых уровней
- [ ] Динамический запуск/остановка захвата
- [ ] Callback на изменение устройств

### Этап 5: Дополнительно
- [ ] Конфигурация (битрейт, формат, папка вывода)
- [ ] Fragmented MP4 (crash-safety)
- [ ] Горячие клавиши
- [ ] Автозапуск

---

## Архитектура

```
winrec.exe
├── DeviceEnumerator (IMMDeviceEnumerator)
│   ├── EnumerateAudioEndpoints(eRender)
│   ├── EnumerateAudioEndpoints(eCapture)
│   └── Отслеживание изменений
├── AudioCapture [N потоков]
│   ├── LoopbackCapture (system audio)
│   ├── MicrophoneCapture (входы)
│   ├── Lock-free ring buffer
│   └── Event-driven
├── Encoder [N потоков]
│   ├── MF Resampler (CResamplerMediaObject)
│   ├── MF AAC Encoder
│   └── IMFSinkWriter → MP4 файл
└── TrayIcon (TODO)
```

---

## Технологии

| Компонент | API | Заметки |
|-----------|-----|---------|
| Язык | C | Ориентир wcap, нет зависимостей |
| Аудио API | WASAPI | Loopback + capture |
| Кодирование | Media Foundation | AAC — системный кодек |
| Контейнер | MP4 | MFCreateSinkWriterFromURL |
| UI | Tray-иконка | Shell_NotifyIcon |
| Сборка | MSVC | Visual Studio |

---

## Ориентир

Проект основан на [mmozeiko/wcap](https://github.com/mmozeiko/wcap) — C-утилита для записи экрана с аудио.
