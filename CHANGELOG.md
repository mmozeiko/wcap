Changelog
=========

##### 2026.12.29
 * in-game timer: Direct3D 10 (tested in Just Cause 2), Vulkan layer for 32 bit games

##### 2026.12.28
 * dark theme of the settings window, Overlay and preset name dialogs (button next to the language flag, saved as `DarkTheme` in ini)
 * settings window layout: columns of equal width, volume moved into the Audio group, shortcuts in two columns across the whole window
 * when the chosen GPU cannot encode the codec, the line about the adapter used instead is also written to the log of the recording

##### 2026.12.27
 * fragmented MP4 now works with H265 (Main and Main10): wcap writes such files itself (`wcap_fmp4.h`), a crash loses only the last second or two
 * fragmented MP4 is no longer marked as H264 only
 * fixed: H265 with fragmented MP4 could play as a green screen in Constant QP and Quality modes (wrong PPS in the file header)
 * fixed: H265 Main10 recordings could be marked as HDR, players showed wrong colors and the screen blinked

##### 2026.12.26
 * the program is now called Wcap Enhanced (file names are unchanged)
 * UIAccess build installed to Program Files (`install_uia.cmd`): border and timer visible in Just Cause 2
 * `1make.cmd` builds, installs and starts it
 * "Video Log Record" checkbox, folder button that opens the folder of the program
 * fixed: in-game timer could stay in the video when the game was closing
 * microphone processing now is volume and soft limiter only: noise gate, filters, noise reduction, equalizer and compressor
   from 2026.10.26 are no longer in the program

##### 2026.12.24
 * shortcuts also work in fullscreen games that block usual hotkeys (Raw Input)
 * in-game timer for programs from an allow list: Direct3D 9, 11, 12, OpenGL and Vulkan, experimental Direct3D 8
 * Vulkan layer follows the same list and switch, and is registered and removed automatically
 * fit to size is no longer a separate rate mode: it turns on when both length and size limits are set
 * default settings are the Medium preset (variable 60 FPS, H264 Main, 16000 kbit/s), prefer integrated GPU
 * all shortcuts are unassigned by default
 * default border width is 2 px
 * fixed: default timer colors and update period were shifted (red background, 25 ms updates)
 * `1make.cmd` builds the recorder, timer DLLs and Vulkan layer, and collects the package in `dist`

##### 2026.10.26
Changes of this fork, on top of upstream 2025.11.23

 * interface language switch, English / Russian (flag button in settings, saved as `Language` in ini), translated hints
 * rate control modes: bitrate, quality, **fit to size** and constant QP (VBR with QP cap when encoder has no constant QP)
 * fit to size: bitrate is corrected every 2 seconds from real file size on disk, encoder may use low quantizers (MinQP 10) to spend leftover on quality
 * size limit stops recording by **predicted final size** (current size + data still being written), 1% reserved, prediction learns from previous recordings, result is written to `wcap.log`
 * size limit and fit to size use real file size on disk (and MF statistics when file is still empty), 4 checks per second
 * recording timer on screen, hidden from capture; optional timer in the video, drawn after resize; paused time is not counted
 * timer shows `time / limit`, and with new "+ Size" checkbox file size, `size / limit` or `size / target` (orange near the limit)
 * "Overlay..." dialog: color, opacity and width of the recording border, colors of timer text, "over" text and background, with preview
 * pause / resume shortcut, paused time is cut out of video and audio stays in sync
 * microphone recording: mixed into video, separate wav file or both; wav keeps sync with video, gaps filled with silence
 * microphone mixer: system audio is the master clock, stalled microphone never blocks recording
 * microphone processing: volume up to 400%, noise gate with calibration, rumble filter, spectral noise reduction with noise test, 5-band equalizer with presets and filter types, compressor, soft limiter
 * automatic microphone tuning from the measured noise ("Fit to noise")
 * microphone test with live level meter and playback
 * run at Windows startup option
 * `wcap.log` next to exe, flushed on every line
 * `1make.cmd` closes running wcap, builds, starts the new build and shows build errors in a window
 * README and CHANGELOG updated for the fork

##### 2025.11.23
 * option to capture secondary windows (popups & dialogs) on Windows 11 24H2 and up

##### 2025.05.25
 * fix screen capture framerate on Windows 11 24H2

##### 2025.02.10
 * fix border still showing when cannot start region capture
 * fix typo when saving config

##### 2024.10.18
 * add native arm64 Windows support
 * add AV1 codec for encoding - 8-bit and 10-bit main profile

##### 2024.09.15
 * record application local audio for window capture (Windows 10 "20H1" and up)
 * allow to disable yellow capture border indicator (Windows 11)
 * allow to disable rounded window corners for window capture (Windows 11)
 * resize performance improvements when limiting max width/height
 * option to do gamma correct resize
 * option to improve RGB to YUV color conversion
 * hardcode keyboard shorcut names, GetKeyNameText does not work for all keys
 * raised default size limit from 8MB to 25MB
 * renamed "capture rectangle" to "capture region" in config UI
 * bunch of code cleanup, now doing single-TU build

##### 2023.09.21
 * predefined region capture sizes

##### 2023.09.16
 * check that WASAPI device timestamps are usable, otherwise fall back to stream position

##### 2022.11.06
 * remove notifications on start & stop of capture
 * remove Windows 10 version check on startup, code always assumes Windows 10
 * support for 10-bit HEVC encoding

##### 2021.12.21
 * allow to choose integrated vs discrete GPU to use for encoding
 * keep proper encoded video stream time when no new frames are captured

##### 2021.12.18
 * fixed wrong audio timestamps when encoding audio
 * fixed wrong d3d11 calls to copy texture when size is odd
 * fixed hanging when encoding audio & video with too many dropped frames

##### 2021.12.08
 * fixed compute shaders to work on older D3D11 hardware

##### 2021.12.05
 * allow to selected limited vs full range for YUV conversion

##### 2021.12.04
 * improved resizing and YUV conversion quality
 * improved performance for drawing background for rectangle selection
 * fix crash when child window is in foreground for window capture

##### 2021.10.17
 * allow to configure keyboad shortcuts

##### 2021.10.04
 * option to encode video with HEVC codec
 * option to encode audio with FLAC codec
 * allow limit file length or size
 * allow to choose output folder location
 * customize audio codec channels & samplerate

##### 2021.09.25
 * allow to capture fixed position rectangle area on screen
 * prevent config dialog to be open multiple times

##### 2021.09.20
 * added WASAPI loopback recording
 * audio is encoded using AAC codec
 * fix crash when capturing toolbar window

##### 2021.09.19
 * initial release
