Wcap Enhanced
=============

Simple and efficient screen recording utility for Windows.

**Author of Wcap Enhanced: YarreYT (H2O)**

**[Download / Скачать](https://github.com/YarreYT/wcap-enhanced/releases/latest)**

<p align="center">
  <img src="screenshots/dark.png" width="45%" alt="Wcap Enhanced, dark theme">
  <img src="screenshots/light.png" width="45%" alt="Wcap Enhanced, light theme">
</p>

**Best on Windows 11** (24H2 for all capture options). Limitations on older systems:

 * Windows 11 before 24H2: no capture of secondary windows (popups, dialogs) in window mode
 * Windows 10: also the yellow system recording border and rounded window corners cannot be turned off
 * Windows 10 before version 2004: also the mouse cursor cannot be hidden from the recording
 * older than Windows 10 version 1903: not supported

Wcap Enhanced is a fork of [mmozeiko/wcap][upstream] with a bilingual (English / Russian) interface, a recording timer,
pause, size-aware rate control and microphone recording. See [CHANGELOG.md](CHANGELOG.md) for the list of changes.

**WARNING**: Windows Defender or other AV software might report false positive detection, especially because of the
in-game timer, which loads a DLL into games.

Quick start
===========

Run `WcapEnhanced-Setup.exe`, then start **Wcap Enhanced** (from the last page of the setup or the Start menu). Nothing
else is needed: **no Visual Studio, no Vulkan SDK** (they are needed only to build from source). Windows Defender or other
antivirus software may report a false positive.

1. Right or double-click the tray icon to open settings.
2. **Assign shortcuts.** They are all `[none]` by default, so recording cannot be started from the keyboard until you do.
3. Press your shortcut to start recording, press it again to stop.

Default settings are the **Medium** preset: 1920x1080, up to 60 FPS (variable), H264 Main, 16000 kbit/s, AAC 160 kbit/s.

Before deleting or uninstalling wcap, switch **Timer inside the game** off and press OK, and turn **Run at Windows Startup** off.

Features
========

 * start and stop with your own shortcuts: current monitor (where the mouse cursor is), active window, fixed region of a
   monitor, or a region inside a window
 * right or double-click on tray icon to change settings
 * video encoded using [H264/AVC][], [H265/HEVC][] or [AV1][], with 10-bit support for HEVC and AV1
 * audio encoded using [AAC][] or [FLAC][]
 * for window capture record full window area (including title bar/borders) or just the client area
 * window capture can record **application local audio**, no other system/process audio included
 * options to exclude mouse cursor from capture, disable recording indication borders, or rounded window corners
 * can limit recording length in seconds or file size in MB's (1 MB = 1024 * 1024 bytes, same as Explorer shows)
 * can limit max width, height or framerate - captured frames will be automatically downscaled
 * when limiting max width/height - can perform **gamma correct resize**
 * optional **improved color conversion** - adjust output YUV values to better match brightness to original RGB input

Added in this fork
------------------

 * interface language switch (English / Russian) with the flag button in settings, all texts and hints are translated
 * dark theme of the settings window, button next to the flag
 * rate control modes **Bitrate**, **Quality** and **Constant QP**, plus automatic **fit to size**
 * video presets (Low, Medium, High, Very High and your own)
 * **in-game timer** for fullscreen games, only in programs you choose
 * capture of a region inside a window, separate volume for game sound, mute microphone shortcut
 * **recording timer** on screen (hidden from capture) and optionally burned into the video, with file size ("+ Size"), colors in the Overlay dialog
 * **pause / resume** shortcut: paused time is cut out of the video, audio stays in sync
 * **microphone** recording: mixed into the video, saved as a separate wav file, or both, with volume (up to 400%), soft limiter
   and a live test with level meter
 * size limit that stops recording **before** the file gets over the limit (predicts data that is still being written)
 * run at Windows startup, `wcap.log` next to the exe for diagnostics

Compared with the original
==========================

Compared with the upstream `wcap-x64.exe` of Nov 27 2025 (commit `aa25ccb`, 66 KB):

| | Original wcap | Wcap Enhanced |
|---|---|---|
| Interface | English | English and Russian |
| Capture | monitor, window, region | also a region inside a window |
| Pause | no | yes, paused time is cut out |
| Rate control | bitrate | bitrate, quality, constant QP, fit to size, presets |
| Frame rate | maximum limit | also a choice of constant or variable |
| Fragmented MP4 | H264 only | H264, H265 and AV1 |
| Recording timer | no | on screen and optionally in the video |
| Fullscreen games | no timer | UIAccess window, or a timer drawn inside the game |
| Audio | system or application sound | also microphone with volume control, separate wav |
| Diagnostics | no | log of every recording, PresentMon CSV |
| Start with Windows | no | optional |
| Settings hints | no | tooltips |

Authors of the original project
-------------------------------

wcap is created by [mmozeiko](https://github.com/mmozeiko). Authors of the main project: **mmozeiko**, **brightgao1**,
**pmttavara**, **purple-blog**. This fork is built on their work: [mmozeiko/wcap][upstream].

Installed (UIAccess) version
============================

**For users:** run `WcapEnhanced-Setup.exe`. It installs to `C:\Program Files\wcap`, creates a certificate on your PC,
adds it to the trusted root certificates, signs the program with it and deletes the private key. Uninstalling removes
the program and the certificate, settings and logs stay. `1make.cmd` builds the setup if Inno Setup 6 is installed.

Some fullscreen games (Just Cause 2) hide ordinary topmost windows, so the recording border and timer are not visible.
`1make.cmd` builds the sources and installs a UIAccess build into `C:\Program Files\wcap` (asks for administrator rights):

 * `install_uia.cmd` signs the exe with a local certificate (valid 10 years, renewed by every install) and trusts it on
   this PC only. On another PC this needs its own install or a real code signing certificate
 * logs go to `Documents\wcap\Video Logs` and `PresentMon Logs`
 * the installed version has its own settings; `uninstall_uia.cmd` removes the program and the certificate
 * a game that takes the whole screen (Garry's Mod with fullscreen optimizations disabled) still hides the window:
   use the in-game timer

Details
=======

wcap uses [Windows.Graphics.Capture][wgc] API available since **Windows 10 version 1903, May 2019 Update (19H1)** to capture
contents of window or whole monitor. Captured texture is submitted to Media Foundation to encode video to mp4 file with
hardware accelerated codec. Using capture from compositor and hardware accelerated encoder allows it to consume very
little CPU and memory.

You can choose in settings to capture only client area or full size of window - client area will not include title bar and
borders for standard windows style. Recorded video size is determined by initial window size.

By default hardware encoder is enabled, you can disable it in settings Make sure your GPU drivers are updated if something is
not working with hardware video encoding. Then video will be encoded using [Microsoft Media Foundation H264][MSMFH264]
software encoder. You might want to explicitly use software encoder on older GPU's as their hardware encoder quality is not great.

Audio is captured using [WASAPI loopback recording][] and encoded using [Microsoft Media Foundation AAC][MSMFAAC] encoder, or
undocumented Media Foundation FLAC encoder (it seems it always is present in Windows 10 and 11).

Recorded mp4 file can be set to use fragmented mp4 format in settings (H264, H265 and AV1; for H265 wcap writes the file itself,
because the Windows fragmented mp4 writer refuses HEVC). Fragmented mp4 file does not
require "finalizing" it. Which means that in case application or GPU driver crashes or if you run out of disk space then
the partial mp4 file will be valid for playback. The disadvantage of fragmented mp4 file is that it is a bit larger than
normal mp4 format, and seeking is slower.

You can use settings dialog to restrict max resolution of video - captured image will be scaled down to keep aspect ratio
if you set any of max width/height settings to non-zero value. Similarly framerate of capture can be reduced to limit
maximum amount of frames per second. Setting it to zero will use compositor framerate which is typically monitor refresh
rate. Lower video framerate will give higher quality video for same bitrate and reduced GPU usage. If you notice too many
dropped frames during recording, try reducing video resolution and framerate.

Capture of mouse cursor can be disabled only when using Windows 10 version 2004, May 2020 Update (20H1) or newer.

On Windows 11 you can disable yellow recording borders, or rounded window corners. On Windows 11 24H2 version can enable secondary
window capture, when they intersect main window in window-only capture mode - for popups & tool windows like "Open File" dialog.

Rate control
============

Settings -> Video -> Rate Control:

 * **Bitrate** - fixed average bitrate, file size depends on length
 * **Quality** - encoder quality 0..100, bitrate depends on the picture
 * **Constant QP** - same quantizer (0..51, lower is better and bigger) for every frame. If the encoder has no constant QP,
   VBR with a QP cap is used instead

**Fit to size** turns on by itself when both **Limit Length** and **Limit Size** are checked and have values. The bitrate is
then calculated for them (the rate list shows Bitrate, locked) and corrected every 2 seconds from the real file size.
Your own mode returns when one of the limits is off.

It cannot know in advance how complex the picture will become. It works in one pass, so what is already recorded is never
re-encoded. If a recording ends much earlier than planned, or the picture is static, part of the target size stays unused.

Size limit
==========

Recorded file keeps growing for a moment after recording is told to stop (frames in the encoder queue, audio, buffers of the
writer). So the limit is checked against a **predicted final size**: current size plus the data expected to arrive after the stop
decision, with 1% reserved for the container. The prediction learns from previous recordings of the same session, `wcap.log`
has a line "size limit result" with final size and difference to the limit after each recording stopped by size.

Timer
=====

"Recording Timer" shows a small timer in a corner of the recorded area (chosen in **Overlay...**). It is hidden from capture, so it never gets
into the video by itself. "Record Timer in Video" draws the same text into the video (after resize, size follows video resolution).
The text depends on settings:

 * time passed, with length limit also `/ limit`
 * Fit to size: `time / planned time`, and with "+ Size" `size / target size`
 * with size limit and "+ Size": `size / limit`, without limits just the current file size
 * orange text when time is over plan, size is close to the limit (95%), or recording is paused

Colors of text, "over" text and background, and the recording border (color, opacity, width) are set in the **Overlay...** dialog.

In-game timer
-------------

In some fullscreen games the timer window causes micro-stutters. For them the timer can be drawn inside the game:
**Overlay... -> Games with the timer inside**, add the game with **+** (running or recently recorded programs) or
**Browse...**, keep **Timer inside the game** checked and press OK. Then **restart the game**.

 * only programs from the list get it, all others keep the usual timer window
 * works with Direct3D 8, 9, 10, 11, 12, OpenGL and Vulkan (32 and 64 bit)
 * it is not part of the video unless **Record Timer in Video** is on
 * for Vulkan games wcap registers a layer in `HKCU\SOFTWARE\Khronos\Vulkan\ImplicitLayers` by itself and removes it when
   the timer is switched off or the list is empty. After moving the wcap folder, start wcap once before the game.
   `layer\uninstall.cmd` removes the entry by hand

Tested in games:

| API | Game |
|---|---|
| Direct3D 8.1 | Max Payne 2 |
| Direct3D 9 | Mirror's Edge |
| Direct3D 10 | Just Cause 2 |
| Direct3D 11 | Baldi's Basics Remastered |
| Direct3D 12 | Metal Gear Solid Delta |
| OpenGL | DOOM 3: BFG Edition |
| Vulkan | MediEvil |

And among the micro-stutter culprits was, attention please, the seemingly harmless Baldi's Basics. Such a light and simple
game somehow managed to stutter on Direct3D 11, so the in-game timer helps even there, funny as it sounds.

**Anti-cheat warning:** the timer loads a DLL into the game. In online games an anti-cheat may take it for a cheat and
your account can be **banned**, and a game can crash. Add online games only at your own risk.

Microphone
==========

Microphone is selected in Audio settings, mode is one of:

 * **Mix into video** - microphone is added to the audio track of the video, system audio is the master clock
 * **Separate file** - 16-bit wav file next to the video, synchronized to the start of video (late start and gaps are filled with silence)
 * **Both**

Processing: volume (0..400%), then a soft limiter that rounds off peaks, so a high volume never makes hard digital clicks.
At 100% the sound is not changed.

 * **test** plays the processed microphone to the default output with a level meter (use headphones)
 * microphone that stops delivering data (USB hiccup, driver stall) never blocks system audio: recording continues without it

HEVC Software Encoding
======================

HEVC encoding in software (on CPU) will require installing HEVC Video Extensions from Windows Store. It will support only
8-bit encoding. You can get direct download to installer package without using Windows Store application with following steps:

1) open https://store.rg-adguard.net/
2) search `https://www.microsoft.com/store/productId/9n4wgh0z6vhq` for `Retail` channel
3) download & run .appxbundle package it gives you

Creating gif from mp4
=====================

If you want to create gif file out of recorded mp4 file, you can use following .bat file:

    ffmpeg.exe -hide_banner -nostdin -loglevel fatal -stats -y -i %1 -filter_complex "[0]fps=15,split[v0][v1];[v0]palettegen=stats_mode=full[p];[v1][p]paletteuse" %~n1.gif

Or to create new palette every frame for more colors, but larger file size:

    ffmpeg.exe -hide_banner -nostdin -loglevel fatal -stats -y -i %1 -filter_complex "[0]fps=15,split[v0][v1];[v0]palettegen=stats_mode=single[p];[v1][p]paletteuse=new=1" %~n1.gif

Put this line in `make_gif.bat` file, place [ffmpeg][] executable next to it and then simply drag & drop .mp4 file on top of it.
Change `fps=15` to desired gif fps (or remove to use original video fps). Check the [paletteuse][] filter arguments for
different dither methods.

Building
========

This is only for building from source. Needed:

 * [Visual Studio][VS] with C++ desktop development tools
 * [Vulkan SDK](https://vulkan.lunarg.com/) - headers for the Vulkan timer layer

Double-click `1make.cmd`: it builds everything (`build.cmd` for `wcap-x64.exe` and `wcap-x64-uia.exe`, then
`build_timer.cmd` for the timer DLLs and the Vulkan layer), then installs and starts the UIAccess version with
`install_uia.cmd`. If the build fails it shows the end of the compiler output (full log is in `build.log`). Everything the build
makes is in the `build` folder, `WcapEnhanced-Setup.exe` is next to the sources.

`build.cmd` alone builds only the recorder, without the in-game timer, and needs no Vulkan SDK.

По-русски
=========

Форк [wcap][upstream] с интерфейсом на русском и английском (переключатель-флаг в настройках).

Лучше всего программа работает на **Windows 11** (все возможности захвата доступны с 24H2). Ограничения на других системах:

 * Windows 11 до 24H2: нет захвата дополнительных окон (всплывающих, диалогов) при записи окна
 * Windows 10: ещё нельзя отключить жёлтую системную рамку записи и скруглённые углы окон
 * Windows 10 до версии 2004: ещё нельзя убрать курсор мыши из записи
 * версии старше Windows 10 1903: не поддерживаются

Что добавлено по сравнению с оригиналом
---------------------------------------

Сравнение с оригинальным `wcap-x64.exe` от 27 ноября 2025 (`aa25ccb`, 66 КБ):

| | Оригинал | Wcap Enhanced |
|---|---|---|
| Язык | английский | английский и русский |
| Захват | монитор, окно, область | ещё область внутри окна |
| Пауза | нет | есть, пауза вырезается |
| Кодирование | битрейт | битрейт, качество, постоянный QP, под размер, пресеты |
| Частота кадров | ограничение максимума | ещё выбор постоянной или переменной |
| Фрагментированный MP4 | только H264 | H264, H265 и AV1 |
| Таймер записи | нет | на экране и по желанию в видео |
| Полноэкранные игры | без таймера | окно с UIAccess или таймер внутри игры |
| Звук | система или приложение | ещё микрофон с регулировкой громкости и отдельный wav |
| Диагностика | нет | лог каждой записи, CSV PresentMon |
| Запуск вместе с Windows | нет | по желанию |
| Подсказки в настройках | нет | всплывающие |

Автор Wcap Enhanced: **YarreYT (H2O)**.

Авторы основного проекта: **mmozeiko** (создатель wcap), **brightgao1**, **pmttavara**, **purple-blog**.

Установленная версия (UIAccess): `1make.cmd` собирает и ставит программу в `C:\Program Files\wcap`, чтобы рамка и таймер
были видны в играх вроде Just Cause 2. Логи пишутся в `Документы\wcap` (на диске D, если он есть). Подпись локальная:
работает только на компьютере, где прошла установка.

Как начать
----------

Запустите `WcapEnhanced-Setup.exe`, затем откройте **Wcap Enhanced** (с последней страницы установщика или из меню «Пуск»).
Больше ничего не нужно: **ни Visual Studio, ни Vulkan SDK** (они нужны только для сборки из исходников). Антивирус может
ошибочно ругаться на программу.

1. Настройки открываются правым или двойным кликом по значку в трее.
2. **Назначьте горячие клавиши.** По умолчанию все `[none]`, без них запись с клавиатуры не запустить.
3. Нажмите свою клавишу для начала записи и ещё раз для остановки.

По умолчанию выбран пресет **Medium**: 1920x1080, до 60 FPS (переменные), H264 Main, 16000 кбит/с, AAC 160 кбит/с.

Возможности
-----------

 * запись монитора, окна, области монитора или области внутри окна; пауза
 * режимы кодирования: битрейт, качество, постоянный QP; **под размер** включается сам, когда заданы оба лимита
 * пресеты видео, в том числе свои
 * таймер на экране (не попадает в видео) и в видео, цвета, угол и рамка в "Оформление..."
 * микрофон: в видео, отдельным wav-файлом или и так и так, с громкостью до 400% и проверкой; отдельная громкость игры; мут по клавише
 * лимит размера файла останавливает запись заранее, с учётом данных, которые ещё дописываются
 * автозапуск с Windows и журнал `wcap.log` рядом с exe
 * тёмная тема окна настроек, кнопка рядом с флагом

Таймер внутри игры
------------------

Нужен, если в полноэкранной игре обычное окно таймера вызывает микролаги. **Оформление... -> Игры с таймером внутри**: добавьте
игру кнопкой **+** или **Обзор...**, оставьте галочку **Таймер внутри игры**, нажмите OK и **перезапустите игру**.

 * таймер получают только программы из списка
 * поддерживаются Direct3D 8, 9, 10, 11, 12, OpenGL и Vulkan (32 и 64 бита)
 * слой для Vulkan wcap прописывает в реестре и убирает сам; после переноса папки запустите wcap до запуска игры

Проверено в играх:

| API | Игра |
|---|---|
| Direct3D 8.1 | Max Payne 2 |
| Direct3D 9 | Mirror's Edge |
| Direct3D 10 | Just Cause 2 |
| Direct3D 11 | Baldi's Basics Remastered |
| Direct3D 12 | Metal Gear Solid Delta |
| OpenGL | DOOM 3: BFG Edition |
| Vulkan | MediEvil |

На тесте микролагов ещё и оказался, внимание, всеми считавшийся безобидным Baldi's Basics. Столь лёгкая и незамысловатая
игра на Direct3D 11 каким-то образом умудрилась выдавать микролаги, так что внутриигровой таймер пригодится и ей, как бы
забавно это ни звучало.

**Осторожно с античитом:** таймер загружает DLL в игру. В онлайн-играх его могут принять за чит и **забанить аккаунт**, игра
может вылететь. Онлайн-игры добавляйте только на свой страх и риск.

Перед удалением программы выключите **Таймер внутри игры** (и нажмите OK) и **Автозапуск с Windows**.

License
=======

This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or distribute this software, either in source code form or as
a compiled binary, for any purpose, commercial or non-commercial, and by any means.

Changes of this fork are released under the same terms, see [LICENSE.txt](LICENSE.txt).

[upstream]: https://github.com/mmozeiko/wcap
[wgc]: https://blogs.windows.com/windowsdeveloper/2019/09/16/new-ways-to-do-screen-capture/
[MSMFH264]: https://docs.microsoft.com/en-us/windows/win32/medfound/h-264-video-encoder
[VS]: https://visualstudio.microsoft.com/vs/
[WASAPI loopback recording]: https://docs.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording
[MSMFAAC]: https://docs.microsoft.com/en-us/windows/win32/medfound/aac-encoder
[ffmpeg]: https://ffmpeg.org/
[paletteuse]: https://ffmpeg.org/ffmpeg-filters.html#paletteuse
[H264/AVC]: https://en.wikipedia.org/wiki/Advanced_Video_Coding
[H265/HEVC]: https://en.wikipedia.org/wiki/High_Efficiency_Video_Coding
[AV1]: https://en.wikipedia.org/wiki/AV1
[AAC]: https://en.wikipedia.org/wiki/Advanced_Audio_Coding
[FLAC]: https://en.wikipedia.org/wiki/FLAC
