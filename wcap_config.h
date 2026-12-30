#pragma once

#include "wcap.h"
#include "wcap_timer_gpu_choice.h"
#include "wcap_timer_gpu_list.h"

//
// interface
//

#define CONFIG_VIDEO_H264 0
#define CONFIG_VIDEO_H265 1
#define CONFIG_VIDEO_AV1  2

#define CONFIG_VIDEO_BASE    0
#define CONFIG_VIDEO_MAIN    1
#define CONFIG_VIDEO_HIGH    2
#define CONFIG_VIDEO_MAIN_10 3

#define CONFIG_FPS_CONSTANT 0
#define CONFIG_FPS_VARIABLE 1

#define CONFIG_RATE_BITRATE 0
#define CONFIG_RATE_QUALITY 1
#define CONFIG_RATE_FIT     2
#define CONFIG_RATE_QP      3  // constant QP, same quantizer for every frame

#define CONFIG_MIC_MIX   0  // mix microphone into video audio
#define CONFIG_MIC_FILE  1  // save microphone to separate wav file
#define CONFIG_MIC_BOTH  2  // both

#define CONFIG_AUDIO_AAC  0
#define CONFIG_AUDIO_FLAC 1

// look of the recording border and of the timer (settings window "Overlay...")
typedef struct
{
	COLORREF BorderColor;
	DWORD BorderOpacity;    // percent, 10..100
	DWORD BorderWidth;      // pixels, 1..20
	DWORD TimerCorner;      // bit 0 = right, bit 1 = bottom
	COLORREF TimerText;
	COLORREF TimerOver;     // size is close to the limit or recording is paused
	COLORREF TimerBack;
	DWORD UpdateMs;         // how often the timer window may be redrawn, msec, 25..2000
	DWORD TimerGpu;         // GPU of the screen timer window (not of capture or encoder): 0=automatic, 1=AMD, 2=NVIDIA, 3=adapter below
	DWORD TimerGpuVendor;   // adapter picked in the Overlay window, used when TimerGpu is 3
	DWORD TimerGpuDevice;
}
ConfigOverlay;

#define OVERLAY_OPACITY_MIN 10
#define OVERLAY_OPACITY_MAX 100
#define OVERLAY_WIDTH_MIN   1
#define OVERLAY_WIDTH_MAX   20
#define OVERLAY_UPDATE_MIN  25
#define OVERLAY_UPDATE_MAX  2000
#define OVERLAY_UPDATE_DEFAULT 500

static void ConfigOverlay_Defaults(ConfigOverlay* O)
{
	O->BorderColor = RGB(200, 30, 30);
	O->BorderOpacity = 59;   // about 150 of 255
	O->BorderWidth = 2;
	O->TimerCorner = 0;
	O->TimerText = RGB(255, 255, 255);
	O->TimerOver = RGB(255, 170, 40);
	O->TimerBack = RGB(20, 20, 20);
	O->UpdateMs = OVERLAY_UPDATE_DEFAULT;
	O->TimerGpu = TIMER_GPU_AUTO;
	O->TimerGpuVendor = 0;
	O->TimerGpuDevice = 0;
}

static void ConfigOverlay_Sanitize(ConfigOverlay* O)
{
	if (O->BorderOpacity < OVERLAY_OPACITY_MIN) O->BorderOpacity = OVERLAY_OPACITY_MIN;
	if (O->BorderOpacity > OVERLAY_OPACITY_MAX) O->BorderOpacity = OVERLAY_OPACITY_MAX;
	if (O->TimerCorner > 3) O->TimerCorner = 0;
	if (O->BorderWidth < OVERLAY_WIDTH_MIN) O->BorderWidth = OVERLAY_WIDTH_MIN;
	if (O->BorderWidth > OVERLAY_WIDTH_MAX) O->BorderWidth = OVERLAY_WIDTH_MAX;
	if (O->UpdateMs < OVERLAY_UPDATE_MIN) O->UpdateMs = OVERLAY_UPDATE_MIN;
	if (O->UpdateMs > OVERLAY_UPDATE_MAX) O->UpdateMs = OVERLAY_UPDATE_MAX;
	O->BorderColor &= 0xFFFFFF;
	O->TimerText &= 0xFFFFFF;
	O->TimerOver &= 0xFFFFFF;
	O->TimerBack &= 0xFFFFFF;
}

// hardware encoder is really used: asked for, and not replaced by the CPU encoder for this recording
#define Config_UseHardwareEncoder(C) ((C)->HardwareEncoder && !(C)->SoftwareFallback)

typedef struct
{
	// capture
	BOOL MouseCursor;
	BOOL OnlyClientArea;
	BOOL ShowRecordingBorder;
	BOOL ShowTimer;
	BOOL RecordTimer;       // timer is drawn into the video
	BOOL VideoLogRecord;    // write the log file of every recording
	BOOL PresentMonRecord;  // run PresentMon together with the recording, its CSV goes to PresentMon\Logs next to wcap.exe
	BOOL ShowTimerSize;     // timer also shows how much file size is recorded so far
	BOOL ShowTimerClock;    // second small line of the timer: local time
	BOOL TimerStatic;       // diagnostics, only in ini (TimerStatic=1): timer window shows "REC", it is drawn once and never repainted
	BOOL TimerNoHide;       // diagnostics, only in ini (TimerNoHide=1): timer windows are not excluded from capture
	DWORD TimerPresentMode; // experiment, only in ini: 0 = flip swap chain + Present(0) (default), 1 = bitblt swap chain, 2 = flip + Present(1) (vsync), 3 = DirectComposition
	BOOL TimerGpuPrewarm;   // only in ini, default 1: the graphics device of the timer window is made when wcap starts (or when settings change), not at the start of a recording
	BOOL FlushEachSlot;     // only in ini (FlushEachSlot=0 to experiment): ID3D11DeviceContext_Flush after every video slot, default on
	BOOL EncoderDiag;       // diagnostics, only in ini (EncoderDiag=1): timings of the video path and GPU latency are written to wcap.log every 10 seconds
	ConfigOverlay Overlay;  // colors, opacity and width of border and timer
	BOOL KeepRoundedWindowCorners;
	BOOL IncludeSecondaryWindows;
	BOOL HardwareEncoder;
	BOOL HardwarePreferIntegrated;
	DWORD HardwareGpuVendor;   // encoder on this exact adapter (picked by name in the list), 0 = none picked, the preference above decides
	DWORD HardwareGpuDevice;
	BOOL SoftwareFallback;     // not saved: set for one recording when no hardware encoder was found and the CPU encoder is used instead
	// output
	WCHAR OutputFolder[MAX_PATH];
	WCHAR RecordingName[48];       // start of the file name of every recording (video, log, PresentMon csv): <name>_<date time>. Empty = only date and time
	WCHAR LogFolder[MAX_PATH];     // ini only: folder of the log of a recording. Empty = Documents\\wcap\\Video Logs
	WCHAR PresentMonLogFolder[MAX_PATH]; // ini only: folder of PresentMon files. Empty = Documents\wcap\PresentMon Logs
	BOOL WindowNameInFile;  // without "Name" the file name starts with the title of the recorded window
	BOOL RunAtStartup;
	BOOL FragmentedOutput;
	BOOL EnableLimitLength;
	BOOL EnableLimitSize;
	DWORD LimitLength;
	double LimitSize;      // in MB
	// video
	BOOL GammaCorrectResize;
	BOOL ImprovedColorConversion;
	DWORD VideoCodec;
	DWORD VideoProfile;
	DWORD VideoMaxWidth;
	DWORD VideoMaxHeight;
	DWORD VideoMaxFramerate;
	DWORD VideoFpsMode;           // CONFIG_FPS_*
	DWORD VideoMaxFramerateVfr;   // max framerate for variable mode, VideoMaxFramerate is the one for constant mode
	DWORD VideoBitrate;
	DWORD VideoRateMode;   // CONFIG_RATE_*
	DWORD VideoQuality;    // 0..100, used in quality mode
	DWORD VideoQp;         // 0..51, used in constant QP mode, lower is better
	BOOL FitPreferSmooth;  // fit mode: lower the resolution before going below 60 fps
	double FitSizeMB;      // target file size in MB, used in fit mode
	DWORD FitDurationSec;  // planned duration in seconds, used in fit mode
	// audio
	BOOL CaptureAudio;
	BOOL ApplicationLocalAudio;
	BOOL MicEnabled;
	WCHAR MicDevice[128];  // endpoint id, empty means default capture device
	DWORD MicMode;         // CONFIG_MIC_*
	DWORD MicVolume;       // percent, 100 = unchanged, 0..400
	DWORD GameVolume;      // volume of the recorded system / game sound, percent, 100 = unchanged, 0..100
	DWORD AudioCodec;
	DWORD AudioChannels;
	DWORD AudioSamplerate;
	DWORD AudioBitrate;
	// shortcuts
	DWORD ShortcutMonitor;
	DWORD ShortcutWindow;
	DWORD ShortcutRegion;
	DWORD ShortcutWindowRegion;   // area inside the foreground window
	DWORD ShortcutPause;   // pause / resume of a running recording
	DWORD ShortcutMicMute; // mute / unmute microphone in a running recording, none by default
	// interface
	DWORD Language;        // LANG_EN or LANG_RU
	BOOL DarkTheme;        // of the settings window
}
Config;

// framerate limit that is in use: every framerate mode keeps its own value
static DWORD Config_MaxFramerate(const Config* C)
{
	return C->VideoFpsMode == CONFIG_FPS_VARIABLE ? C->VideoMaxFramerateVfr : C->VideoMaxFramerate;
}

#define HOT_KEY(Key, Mod) ((Key) | ((Mod) << 24))
#define HOT_GET_KEY(KeyMod) ((KeyMod) & 0xffffff)
#define HOT_GET_MOD(KeyMod) (((KeyMod) >> 24) & 0xff)

static void Config_Defaults(Config* C);
static void Config_Load(Config* C, LPCWSTR FileName);
static void Config_Save(Config* C, LPCWSTR FileName);

// "fit to size" mode picks output size, framerate and audio bitrate automatically, to get the best quality for size budget
typedef struct
{
	DWORD Width;      // output video size
	DWORD Height;
	DWORD Fps;
	DWORD VideoKbps;  // video bitrate
	DWORD AudioKbps;  // audio bitrate, 0 when there is no audio
	DWORD TotalKbps;  // whole budget
	float Bpp;        // planned video bits per pixel
	float MinBpp;     // bits per pixel that are enough for selected codec and profile
}
FitPlan;

// "fit to size" is not a rate control mode anymore: it is on when both limits are enabled and have values.
// Then the bitrate, size, framerate and audio are planned so that a recording of Limit Length ends at Limit Size
static BOOL Config_LimitsFit(const Config* C)
{
	return C->EnableLimitLength && C->LimitLength > 0 && C->EnableLimitSize && C->LimitSize > 0.0;
}

static void Config_FitPlan(const Config* C, BOOL HasAudio, DWORD InputWidth, DWORD InputHeight, DWORD NativeFps, FitPlan* Plan);
static BOOL Config_ShowDialog(Config* C);

//
// implementation
//

#include "wcap_screen_capture.h"
#include "wcap_presentmon.h"
#include "wcap_audio_capture.h"
#include "wcap_mic_fx.h"
#include "wcap_mic_test.h"

// microphone volume of saved config
static void Config_GetMicFxParams(const Config* C, MicFxParams* P)
{
	ZeroMemory(P, sizeof(*P));
	P->Volume = C->MicVolume;
}

// starts microphone processing for recording and writes used settings to log
static void Config_StartMicFx(MicFx* Fx, const WAVEFORMATEX* Format, const Config* C)
{
	MicFxParams Params;
	Config_GetMicFxParams(C, &Params);
	MicFx_Init(Fx, Format->nSamplesPerSec, Format->nChannels, &Params);

	Log(L"Microphone volume %lu%%, game / system sound volume %lu%%", (unsigned long)C->MicVolume, (unsigned long)C->GameVolume);
}

#include <shlobj.h>
#include <shlwapi.h>
#include <knownfolders.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>

#pragma comment(lib, "comctl32.lib")

#include "wcap_dark.h"

#define INI_SECTION L"wcap"

// control id's
#define ID_OK                      IDOK     // 1
#define ID_CANCEL                  IDCANCEL // 2
#define ID_DEFAULTS                3
#define ID_LANGUAGE                5     // flag button, its label has id + 1000
#define ID_THEME                   6     // button next to the flag
#define ID_GROUP_BASE              900   // group boxes: 900, 901, ...

#define ID_MOUSE_CURSOR              20
#define ID_ONLY_CLIENT_AREA          30
#define ID_SHOW_RECORDING_BORDER     40
#define ID_SHOW_TIMER                45
#define ID_SHOW_TIMER_SIZE           46   // second checkbox in the row of ID_SHOW_TIMER
#define ID_RECORD_TIMER              47
#define ID_OVERLAY                   48   // button, id + 1 is taken by its placeholder
#define ID_ROUNDED_CORNERS           50
#define ID_SHOW_TIMER_CLOCK          56   // third checkbox in the row of ID_SHOW_TIMER
#define ID_INCLUDE_SECONDARY_WINDOWS 55
#define ID_VIDEO_LOG_RECORD          57   // id + 1 is the second checkbox of its row
#define ID_PRESENTMON_RECORD         58
#define ID_SOURCE_FOLDER            109   // small folder button in the Capture group
#define ID_GPU_ENCODER               60

#define ID_OUTPUT_FOLDER           100
#define ID_LOG_FOLDER              102   // edit + browse button (id + 1), label has id + 1000: folder of the log of a recording
#define ID_PM_LOG_FOLDER           104   // edit + browse button (id + 1), label has id + 1000: folder of PresentMon files
#define ID_RECORDING_NAME          125   // edit, label has id + 1000: name of the files of a recording
#define ID_WINDOW_NAME             110
// button that opens the folder of an ITEM_FOLDER row in Explorer: 106 for Video, 107 for Logs, 108 for P-Mon (edit ids 100, 102, 104)
#define CONFIG_FOLDER_OPEN_ID(EditId) (106 + ((EditId) - ID_OUTPUT_FOLDER) / 2)
#define ID_RUN_AT_STARTUP          115
#define ID_FRAGMENTED_MP4          120
#define ID_LIMIT_LENGTH            130
#define ID_LIMIT_SIZE              140

#define ID_VIDEO_GAMMA_RESIZE      200
#define ID_VIDEO_IMPROVED_CONVERT  210
#define ID_VIDEO_CODEC             220
#define ID_VIDEO_PROFILE           230
#define ID_VIDEO_MAX_WIDTH         240
#define ID_VIDEO_MAX_HEIGHT        250
#define ID_VIDEO_MAX_FRAMERATE     260
#define ID_VIDEO_FPS_MODE          262
#define ID_VIDEO_PRESET            264
#define ID_LOAD_INI                268   // small button in the label column of Preset: load all settings from an .ini file
#define ID_VIDEO_BITRATE           270
#define ID_VIDEO_RATE_MODE         272
#define ID_VIDEO_QUALITY           274
#define ID_VIDEO_FIT_SIZE          276
#define ID_VIDEO_FIT_TIME          278
#define ID_VIDEO_FIT_HINT          280   // button, id + 1 is taken by its placeholder

#define ID_AUDIO_CAPTURE           300
#define ID_AUDIO_APPLICATION_LOCAL 310
#define ID_AUDIO_CODEC             320
#define ID_AUDIO_CHANNELS          330
#define ID_AUDIO_SAMPLERATE        340
#define ID_AUDIO_BITRATE           350
#define ID_AUDIO_MIC               360
#define ID_AUDIO_MIC_MODE          362

#define ID_MIC_VOLUME              440   // edit, label has id + 1000
#define ID_GAME_VOLUME             445   // edit, label has id + 1000: volume of the recorded game / system sound
#define ID_MIC_TEST                460   // button, the level meter is id + 1
#define ID_MIC_METER               461
#define ID_MIC_TIMER               7000  // dialog timer id while microphone test runs

#define GAME_VOLUME_MAX            100
#define GAME_VOLUME_DEFAULT        100

#define ID_SHORTCUT_MONITOR        400
#define ID_SHORTCUT_WINDOW         410
#define ID_SHORTCUT_REGION         420
#define ID_SHORTCUT_PAUSE          430
#define ID_SHORTCUT_MIC_MUTE       431
#define ID_SHORTCUT_WINDOW_REGION  435

// control types
#define ITEM_CHECKBOX (1<<0)
#define ITEM_NEWCOLUMN (1<<15) // this item starts a second column of a wide group box
#define ITEM_NUMBER   (1<<1)
#define ITEM_COMBOBOX (1<<2)
#define ITEM_FOLDER   (1<<3)
#define ITEM_BUTTON   (1<<4) // push button, followed by a placeholder (id + 1) that is replaced with a level meter
#define ITEM_HOTKEY   (1<<5)
#define ITEM_DECIMAL  (1<<6) // together with ITEM_NUMBER, allows fractional values
#define ITEM_CHECKBOX2 (1<<7) // second checkbox on the right of the first one (Text2, id + 1), Width is width of the first checkbox
#define ITEM_CHECKBOX3 (1<<11) // third checkbox after ITEM_CHECKBOX2 (Text3, Id3), Width2 is width of the second one
#define ITEM_TEXT     (1<<9) // label and a plain text edit
#define ITEM_LOADINI  (1<<10) // together with ITEM_PRESET: one more small button ".ini" (ID_LOAD_INI) in the label column
#define ITEM_PRESET   (1<<8) // combobox followed by two small buttons: add (id + 1) and delete (id + 2)

// win32 control styles
#define CONTROL_BUTTON    0x0080
#define CONTROL_EDIT      0x0081
#define CONTROL_STATIC    0x0082
#define CONTROL_LISTBOX   0x0083
#define CONTROL_SCROLLBAR 0x0084
#define CONTROL_COMBOBOX  0x0085

// group box width/height
// both rows use the same split so the gap between columns is one straight line
#define COL00W 152
#define COL01W 152
#define COL10W 152
#define COL11W 152
#define ROW0H 142
#define ROW1H 212
#define ROW2H 58

#define PADDING 4             // padding for dialog and group boxes
#define BUTTON_WIDTH 50       // normal button width
#define BUTTON_SMALL_WIDTH 14 // small button width
#define BUTTON_INI_WIDTH 18   // ".ini" button next to the preset buttons
#define FLAG_WIDTH 15         // language flag button size, 3:2 like the flag itself
#define FLAG_HEIGHT 10
#define ITEM_HEIGHT 14        // control item height

// MFT encoder supported AAC bitrates & samplerates
static const DWORD gAudioBitrates[] = { 96, 128, 160, 192, 0 };
static const DWORD gAudioSamplerates[] = { 44100, 48000, 0 };

static const LPCWSTR gVideoCodecs[] = { L"H264", L"H265", L"AV1", NULL};
static const LPCWSTR gVideoProfiles[] = { L"Base", L"Main", L"High", L"Main10", NULL };
static const LPCWSTR gAudioCodecs[] = { L"AAC", L"FLAC", NULL };

static const int gValidVideoProfiles[][4] =
{
	{ CONFIG_VIDEO_BASE, CONFIG_VIDEO_MAIN, CONFIG_VIDEO_HIGH, -1 },
	{ CONFIG_VIDEO_MAIN, CONFIG_VIDEO_MAIN_10, -1 },
	{ CONFIG_VIDEO_MAIN, CONFIG_VIDEO_MAIN_10, -1 },
};

// currently open dialog window
static HWND gDialogWindow;

// microphone test running in settings dialog
static MicTest gMicTest;

static ConfigOverlay gDlgOverlay;   // border and timer look, edited in the Overlay window

// current control to set shortcut
struct
{
	WNDPROC WindowProc;
	Config* Config;
	int Control;
}
static gConfigShortcut;

// While a shortcut is being recorded, Alt + letter must not reach the dialog as a mnemonic ("Only &Client Area" and others):
// the dialog loop would move focus to that control, and the key release would go there instead of the shortcut button.
// Right Alt (AltGr) works only because Windows adds Ctrl to it and mnemonics need Alt alone.
// The hook sees the message before IsDialogMessage and turns the Alt + letter character message into WM_NULL.
static HHOOK gConfigShortcutHook;

static LRESULT CALLBACK Config__ShortcutHookProc(int Code, WPARAM WParam, LPARAM LParam)
{
	if (Code >= 0 && gConfigShortcut.Control != 0)
	{
		MSG* Msg = (MSG*)LParam;
		if (Msg->message == WM_SYSCHAR || Msg->message == WM_SYSDEADCHAR)
		{
			Msg->message = WM_NULL;
		}
	}
	return CallNextHookEx(NULL, Code, WParam, LParam);
}

static void Config__ShortcutHookOn(void)
{
	if (gConfigShortcutHook == NULL)
	{
		gConfigShortcutHook = SetWindowsHookExW(WH_GETMESSAGE, Config__ShortcutHookProc, NULL, GetCurrentThreadId());
	}
}

static void Config__ShortcutHookOff(void)
{
	if (gConfigShortcutHook != NULL)
	{
		UnhookWindowsHookEx(gConfigShortcutHook);
		gConfigShortcutHook = NULL;
	}
}

static void Config__UpdateVideoProfiles(HWND Window, DWORD Codec)
{
	HWND Control = GetDlgItem(Window, ID_VIDEO_PROFILE);
	ComboBox_ResetContent(Control);

	if (Codec == CONFIG_VIDEO_H264)
	{
		ComboBox_AddString(Control, L"Base");
		ComboBox_AddString(Control, L"Main");
		ComboBox_AddString(Control, L"High");

		ComboBox_SetItemData(Control, 0, CONFIG_VIDEO_BASE);
		ComboBox_SetItemData(Control, 1, CONFIG_VIDEO_MAIN);
		ComboBox_SetItemData(Control, 2, CONFIG_VIDEO_HIGH);
		ComboBox_SetCurSel(Control, 2);
	}
	else if (Codec == CONFIG_VIDEO_H265)
	{
		ComboBox_AddString(Control, TR(L"Main (8-bit)", L"Main (8 бит)"));
		ComboBox_AddString(Control, TR(L"Main10 (10-bit)", L"Main10 (10 бит)"));

		ComboBox_SetItemData(Control, 0, CONFIG_VIDEO_MAIN);
		ComboBox_SetItemData(Control, 1, CONFIG_VIDEO_MAIN_10);
		ComboBox_SetCurSel(Control, 1);
	}
	else if (Codec == CONFIG_VIDEO_AV1)
	{
		ComboBox_AddString(Control, TR(L"Main (8-bit)", L"Main (8 бит)"));
		ComboBox_AddString(Control, TR(L"Main (10-bit)", L"Main (10 бит)"));

		ComboBox_SetItemData(Control, 0, CONFIG_VIDEO_MAIN);
		ComboBox_SetItemData(Control, 1, CONFIG_VIDEO_MAIN_10);
		ComboBox_SetCurSel(Control, 1);
	}
}

// FIT_PLAN_BEGIN
// minimum bits per pixel of one frame that we consider acceptable quality for game footage
// reads decimal number from edit control, accepts both dot and comma as separator
static double Config__GetDlgDouble(HWND Window, int Id, double Min)
{
	WCHAR Text[64];
	GetDlgItemTextW(Window, Id, Text, _countof(Text));
	for (WCHAR* Ch = Text; *Ch; Ch++)
	{
		if (*Ch == L',') *Ch = L'.';
	}

	WCHAR* End;
	double Value = wcstod(Text, &End);
	if (End == Text || !(Value >= Min))
	{
		Value = Min;
	}
	if (Value > 1000000.0)
	{
		Value = 1000000.0;
	}
	return Value;
}

static void Config__SetDlgDouble(HWND Window, int Id, double Value)
{
	WCHAR Text[64];
	StrFormat(Text, L"%g", Value);
	SetDlgItemTextW(Window, Id, Text);
}

#define FIT_MIN_VIDEO_KBPS 100

// bits per pixel needed for acceptable game footage. Rough estimates: newer codecs need less for the same picture
static double Config__FitMinBpp(DWORD Codec, DWORD Profile)
{
	if (Codec == CONFIG_VIDEO_H265) return 0.035;
	if (Codec == CONFIG_VIDEO_AV1)  return 0.032;

	// H264
	return Profile == CONFIG_VIDEO_BASE ? 0.060 : Profile == CONFIG_VIDEO_MAIN ? 0.052 : 0.050;
}

void Config_FitPlan(const Config* C, BOOL HasAudio, DWORD InputWidth, DWORD InputHeight, DWORD NativeFps, FitPlan* Plan)
{
	// from best to worst, first one that fits the budget wins
	static const struct { DWORD Height; DWORD Fps; } Rungs[] =
	{
		{ 2160, 60 }, { 2160, 30 },
		{ 1440, 60 }, { 1440, 30 },
		{ 1080, 60 }, { 1080, 30 },
		{  720, 60 }, {  720, 30 },
		{  540, 30 },
		{  480, 30 },
		{  360, 30 }, {  360, 24 }, { 360, 15 },
		{  240, 15 },
		{  180, 15 },
		{  144, 10 },
	};

	UINT64 Seconds = C->FitDurationSec ? C->FitDurationSec : 1;

	// 3% is reserved for mp4 container overhead
	UINT64 Total = (UINT64)(C->FitSizeMB * 8.0 * 1024.0 * 0.97 / (double)Seconds);

	// audio gets at most ~15% of the budget, but never less than the lowest AAC bitrate
	DWORD Audio = gAudioBitrates[0];
	for (const DWORD* Bitrate = gAudioBitrates; *Bitrate; Bitrate++)
	{
		if ((UINT64)*Bitrate * 100 <= Total * 15)
		{
			Audio = *Bitrate;
		}
	}
	DWORD AudioKbps = HasAudio ? Audio : 0;

	// same formula is used by encoder
	UINT64 Video = Total > (UINT64)AudioKbps + FIT_MIN_VIDEO_KBPS ? Total - AudioKbps : FIT_MIN_VIDEO_KBPS;

	if (InputWidth == 0 || InputHeight == 0)
	{
		InputWidth = 1920;
		InputHeight = 1080;
	}
	if (NativeFps == 0)
	{
		NativeFps = 60;
	}

	DWORD Width = InputWidth;
	DWORD Height = InputHeight;
	DWORD Fps = NativeFps;

	const double MinBpp = Config__FitMinBpp(C->VideoCodec, C->VideoProfile);
	double PlanBpp = 0.0;

	for (size_t i = 0; i < _countof(Rungs); i++)
	{
		// smoothness first: above 720p skip 30 fps steps, 60 fps at lower resolution is preferred
		if (C->FitPreferSmooth && Rungs[i].Fps == 30 && Rungs[i].Height > 720)
		{
			continue;
		}

		DWORD RungHeight = Rungs[i].Height < InputHeight ? Rungs[i].Height : InputHeight;
		DWORD RungWidth = (DWORD)((UINT64)InputWidth * RungHeight / InputHeight);
		RungWidth &= ~1u;
		RungHeight &= ~1u;
		if (RungWidth < 2) RungWidth = 2;
		if (RungHeight < 2) RungHeight = 2;
		DWORD RungFps = Rungs[i].Fps < NativeFps ? Rungs[i].Fps : NativeFps;

		Width = RungWidth;
		Height = RungHeight;
		Fps = RungFps;

		double Bpp = (double)Video * 1000.0 / ((double)RungWidth * (double)RungHeight * (double)RungFps);
		PlanBpp = Bpp;
		if (Bpp >= MinBpp)
		{
			break;
		}
	}

	Plan->Width = Width;
	Plan->Height = Height;
	Plan->Fps = Fps;
	Plan->VideoKbps = (DWORD)Video;
	Plan->AudioKbps = AudioKbps;
	Plan->TotalKbps = (DWORD)Total;
	Plan->Bpp = (float)PlanBpp;
	Plan->MinBpp = (float)MinBpp;
}
// FIT_PLAN_END

static void Config__SelectVideoProfile(HWND Window, DWORD Codec, DWORD Profile)
{
	HWND Control = GetDlgItem(Window, ID_VIDEO_PROFILE);
	DWORD Count = (DWORD)ComboBox_GetCount(Control);
	for (DWORD i=0; i<Count; i++)
	{
		DWORD Item = (DWORD)ComboBox_GetItemData(Control, i);
		if (Item == Profile)
		{
			ComboBox_SetCurSel(Control, i);
			return;
		}
	}
	ComboBox_SetCurSel(Control, Count - 1);
}

static DWORD Config__GetSelectedVideoProfile(HWND Window)
{
	HWND Control = GetDlgItem(Window, ID_VIDEO_PROFILE);
	return (DWORD)ComboBox_GetItemData(Control, ComboBox_GetCurSel(Control));
}

static void Config__UpdateAudioBitrate(HWND Window, DWORD Codec, DWORD AudioBitrate)
{
	HWND Control = GetDlgItem(Window, ID_AUDIO_BITRATE);
	ComboBox_ResetContent(Control);

	if (Codec == CONFIG_AUDIO_AAC)
	{
		for (const DWORD* Bitrate = gAudioBitrates; *Bitrate; Bitrate++)
		{
			WCHAR Text[64];
			StrFormat(Text, L"%u", *Bitrate);
			ComboBox_AddString(Control, Text);
		}

		WCHAR Text[64];
		StrFormat(Text, L"%u", AudioBitrate);
		ComboBox_SelectString(Control, -1, Text);

	}
	else if (Codec == CONFIG_AUDIO_FLAC)
	{
		ComboBox_AddString(Control, TR(L"auto", L"авто"));
		ComboBox_SetCurSel(Control, 0);
	}
}

#define CONFIG_MAX_MICS 32
static AudioMicDevice gMicDevices[CONFIG_MAX_MICS];
static UINT gMicDeviceCount;

// combobox items: 0 = off, 1 = default device, 2+ = specific devices
static void Config__FillMicCombo(HWND Window)
{
	gMicDeviceCount = AudioCapture_ListMicrophones(gMicDevices, CONFIG_MAX_MICS);

	SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_ADDSTRING, 0, (LPARAM)TR(L"Off", L"Выкл"));
	SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_ADDSTRING, 0, (LPARAM)TR(L"Default device", L"По умолчанию"));
	for (UINT i = 0; i < gMicDeviceCount; i++)
	{
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_ADDSTRING, 0, (LPARAM)gMicDevices[i].Name);
	}

	// make dropdown list wide enough for long device names
	SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_SETDROPPEDWIDTH, 320, 0);
}

// values that user typed in fields which are replaced by automatic values in fit mode
typedef struct
{
	DWORD MaxWidth;
	DWORD MaxHeight;
	DWORD MaxFramerate;
	DWORD Bitrate;
	DWORD AudioCodec;
	DWORD AudioBitrate;
}
ConfigManual;

static ConfigManual gDlgManual;
static BOOL gDlgFitActive;
static BOOL gDlgLoading;          // dialog values are being filled, change notifications are ignored
static DWORD gDlgSavedRateMode;   // rate mode chosen by user, while both limits are on and the list shows Bitrate
static BOOL gDlgFitSmooth;         // "smoothness over sharpness", chosen in the hint menu

// the list has Bitrate, Quality, Constant QP (Fit to size is not in the list), ini stores CONFIG_RATE_* numbers
static DWORD Config__RateIndexToMode(LRESULT Index)
{
	return Index == 1 ? CONFIG_RATE_QUALITY : Index == 2 ? CONFIG_RATE_QP : CONFIG_RATE_BITRATE;
}

static int Config__RateModeToIndex(DWORD Mode)
{
	return Mode == CONFIG_RATE_QUALITY ? 1 : Mode == CONFIG_RATE_QP ? 2 : 0;
}

static void Config__UpdateRateModeControls(HWND Window, DWORD Mode);
static void Config__UpdatePresetButtons(HWND Window);

// both limits are checked and have values: video is planned to fit them
static BOOL Config__DlgLimitsFit(HWND Window)
{
	if (SendDlgItemMessageW(Window, ID_LIMIT_LENGTH, BM_GETCHECK, 0, 0) != BST_CHECKED ||
		SendDlgItemMessageW(Window, ID_LIMIT_SIZE, BM_GETCHECK, 0, 0) != BST_CHECKED)
	{
		return FALSE;
	}
	return GetDlgItemInt(Window, ID_LIMIT_LENGTH + 1, NULL, FALSE) > 0 && Config__GetDlgDouble(Window, ID_LIMIT_SIZE + 1, 0.0) > 0.0;
}

// config as the planner will see it with the current state of the dialog
static void Config__DlgFitInput(HWND Window, const Config* C, Config* Out, BOOL* HasAudio)
{
	*Out = *C;
	Out->FitSizeMB = Config__GetDlgDouble(Window, ID_LIMIT_SIZE + 1, 1.0);
	Out->FitDurationSec = max(GetDlgItemInt(Window, ID_LIMIT_LENGTH + 1, NULL, FALSE), 1);
	Out->VideoCodec = (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_GETCURSEL, 0, 0);
	Out->VideoProfile = Config__GetSelectedVideoProfile(Window);
	Out->FitPreferSmooth = gDlgFitSmooth;

	// video gets audio only when system audio or microphone mixed into video is used
	LRESULT MicIndex = SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_GETCURSEL, 0, 0);
	LRESULT MicMode = SendDlgItemMessageW(Window, ID_AUDIO_MIC_MODE, CB_GETCURSEL, 0, 0);
	*HasAudio = IsDlgButtonChecked(Window, ID_AUDIO_CAPTURE) || (MicIndex > 0 && MicMode != CONFIG_MIC_FILE);
}

// in fit mode fields that program picks automatically show picked values and cannot be edited
static void Config__RefreshFit(HWND Window, const Config* C)
{
	if (gDlgLoading || SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_GETCURSEL, 0, 0) < 0)
	{
		return;
	}
	BOOL Fit = Config__DlgLimitsFit(Window);

	if (Fit && !gDlgFitActive)
	{
		// remember what user has set, to bring it back when leaving fit mode
		gDlgSavedRateMode = Config__RateIndexToMode(SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_GETCURSEL, 0, 0));
		gDlgManual.MaxWidth     = GetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH,     NULL, FALSE);
		gDlgManual.MaxHeight    = GetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT,    NULL, FALSE);
		gDlgManual.MaxFramerate = GetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, NULL, FALSE);
		gDlgManual.Bitrate      = GetDlgItemInt(Window, ID_VIDEO_BITRATE,       NULL, FALSE);
		gDlgManual.AudioCodec   = (DWORD)SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_GETCURSEL, 0, 0);
		gDlgManual.AudioBitrate = C->AudioBitrate;
		if (gDlgManual.AudioCodec == CONFIG_AUDIO_AAC)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_GETCURSEL, 0, 0);
			if (Index >= 0)
			{
				gDlgManual.AudioBitrate = gAudioBitrates[Index];
			}
		}
	}
	else if (!Fit && gDlgFitActive)
	{
		SetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH,     gDlgManual.MaxWidth,     FALSE);
		SetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT,    gDlgManual.MaxHeight,    FALSE);
		SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, gDlgManual.MaxFramerate, FALSE);
		SetDlgItemInt(Window, ID_VIDEO_BITRATE,       gDlgManual.Bitrate,      FALSE);
		SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_SETCURSEL, gDlgManual.AudioCodec, 0);
		Config__UpdateAudioBitrate(Window, gDlgManual.AudioCodec, gDlgManual.AudioBitrate);
	}
	if (Fit != gDlgFitActive)
	{
		// both limits on: the list shows Bitrate and is locked, the values below are the ones the video will get
		SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_SETCURSEL, Fit ? 0 : Config__RateModeToIndex(gDlgSavedRateMode), 0);
		EnableWindow(GetDlgItem(Window, ID_VIDEO_RATE_MODE), !Fit);
		Config__UpdateRateModeControls(Window, Fit ? CONFIG_RATE_FIT : gDlgSavedRateMode);
	}
	gDlgFitActive = Fit;

	ShowWindow(GetDlgItem(Window, ID_VIDEO_FIT_HINT), Fit ? SW_SHOW : SW_HIDE);

	EnableWindow(GetDlgItem(Window, ID_VIDEO_MAX_WIDTH),     !Fit);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_MAX_HEIGHT),    !Fit);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_MAX_FRAMERATE), !Fit);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_FPS_MODE),      !Fit);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_PRESET),        !Fit);
	Config__UpdatePresetButtons(Window);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_BITRATE),       !Fit);
	EnableWindow(GetDlgItem(Window, ID_AUDIO_CODEC),         !Fit);
	EnableWindow(GetDlgItem(Window, ID_AUDIO_BITRATE),       !Fit);

	if (Fit)
	{
		Config Fake;
		BOOL HasAudio;
		Config__DlgFitInput(Window, C, &Fake, &HasAudio);

		// real size depends on what is recorded, here assume whole screen
		const DWORD ScreenW = (DWORD)GetSystemMetrics(SM_CXSCREEN);
		const DWORD ScreenH = (DWORD)GetSystemMetrics(SM_CYSCREEN);
		FitPlan Plan;
		Config_FitPlan(&Fake, HasAudio, ScreenW, ScreenH, 60, &Plan);

		WCHAR Hint[128];
		if (Plan.Bpp < Plan.MinBpp)
		{
			StrFormat(Hint, TR(L"Too few bits: %.3f of %.3f - options...", L"Мало бит/пикс: %.3f из %.3f — варианты..."), Plan.Bpp, Plan.MinBpp);
		}
		else if (Plan.Height < (ScreenH & ~1u) || Plan.Fps < 60)
		{
			StrFormat(Hint, TR(L"Lowered to %up%u - options...", L"Снижено до %up%u — варианты..."), Plan.Height, Plan.Fps);
		}
		else
		{
			StrFormat(Hint, TR(L"Full quality, %.3f bit/pixel", L"Полное качество, %.3f бит/пикс"), Plan.Bpp);
		}
		SetDlgItemTextW(Window, ID_VIDEO_FIT_HINT, Hint);

		SetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH,     Plan.Width,     FALSE);
		SetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT,    Plan.Height,    FALSE);
		SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, Plan.Fps,       FALSE);
		SetDlgItemInt(Window, ID_VIDEO_BITRATE,       Plan.VideoKbps, FALSE);
		SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_SETCURSEL, CONFIG_AUDIO_AAC, 0);
		Config__UpdateAudioBitrate(Window, CONFIG_AUDIO_AAC, Plan.AudioKbps ? Plan.AudioKbps : gAudioBitrates[0]);
	}
}

// menu of the hint button: only changes that really improve the plan are offered, nothing is applied without a click
static void Config__ShowFitOptions(HWND Window, const Config* C)
{
	enum { OptionHevc = 1, OptionAv1, OptionSmooth, OptionSize };

	Config Now;
	BOOL HasAudio;
	Config__DlgFitInput(Window, C, &Now, &HasAudio);

	const DWORD ScreenW = (DWORD)GetSystemMetrics(SM_CXSCREEN);
	const DWORD ScreenH = (DWORD)GetSystemMetrics(SM_CYSCREEN);
	FitPlan Base;
	Config_FitPlan(&Now, HasAudio, ScreenW, ScreenH, 60, &Base);

	HMENU Menu = CreatePopupMenu();
	if (Menu == NULL)
	{
		return;
	}

	WCHAR Text[256];
	for (int Option = OptionHevc; Option <= OptionAv1; Option++)
	{
		DWORD Codec = Option == OptionHevc ? CONFIG_VIDEO_H265 : CONFIG_VIDEO_AV1;
		// AV1 is not replaced with HEVC, it needs about the same or less bits
		if (Now.VideoCodec == Codec || (Option == OptionHevc && Now.VideoCodec == CONFIG_VIDEO_AV1))
		{
			continue;
		}
		Config Try = Now;
		Try.VideoCodec = Codec;
		Try.VideoProfile = CONFIG_VIDEO_MAIN;
		FitPlan Plan;
		Config_FitPlan(&Try, HasAudio, ScreenW, ScreenH, 60, &Plan);
		if (Plan.Height > Base.Height || (Plan.Height == Base.Height && Plan.Fps > Base.Fps))
		{
			StrFormat(Text, TR(L"Codec %ls: %up%u (GPU must support it)", L"Кодек %ls: %up%u (нужна поддержка видеокарты)"),
				Option == OptionHevc ? L"H265" : L"AV1", Plan.Height, Plan.Fps);
			AppendMenuW(Menu, MF_STRING, Option, Text);
		}
	}

	{
		Config Try = Now;
		Try.FitPreferSmooth = !Now.FitPreferSmooth;
		FitPlan Plan;
		Config_FitPlan(&Try, HasAudio, ScreenW, ScreenH, 60, &Plan);
		if (Now.FitPreferSmooth)
		{
			StrFormat(Text, TR(L"Smoothness over sharpness (now %up%u, off: %up%u)", L"Плавность важнее чёткости (сейчас %up%u, без неё %up%u)"),
				Base.Height, Base.Fps, Plan.Height, Plan.Fps);
			AppendMenuW(Menu, MF_STRING | MF_CHECKED, OptionSmooth, Text);
		}
		else if (Plan.Fps > Base.Fps)
		{
			StrFormat(Text, TR(L"Smoothness over sharpness: %up%u", L"Плавность важнее чёткости: %up%u"), Plan.Height, Plan.Fps);
			AppendMenuW(Menu, MF_STRING, OptionSmooth, Text);
		}
	}

	// file size that is enough for the whole screen with current choices
	double NeededMB = 0.0;
	if (Base.Height < (ScreenH & ~1u) || Base.Fps < 60 || Base.Bpp < Base.MinBpp)
	{
		const DWORD Fps = 60;
		double VideoKbps = (double)Base.MinBpp * ScreenW * ScreenH * Fps / 1000.0;
		double AudioKbps = HasAudio ? 192.0 : 0.0;
		NeededMB = ceil((VideoKbps + AudioKbps) * Now.FitDurationSec / (8.0 * 1024.0 * 0.97)) + 1.0;
		StrFormat(Text, TR(L"Set size to %.0f MB: %up%u", L"Поставить размер %.0f МБ: %up%u"), NeededMB, ScreenH, Fps);
		AppendMenuW(Menu, MF_STRING, OptionSize, Text);
	}

	if (GetMenuItemCount(Menu) == 0)
	{
		AppendMenuW(Menu, MF_STRING | MF_GRAYED, 0, TR(L"Nothing to improve here", L"Здесь улучшать нечего"));
	}

	RECT Rect;
	GetWindowRect(GetDlgItem(Window, ID_VIDEO_FIT_HINT), &Rect);
	int Option = (int)TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN, Rect.left, Rect.bottom, 0, Window, NULL);
	DestroyMenu(Menu);

	if (Option == OptionHevc || Option == OptionAv1)
	{
		DWORD Codec = Option == OptionHevc ? CONFIG_VIDEO_H265 : CONFIG_VIDEO_AV1;
		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_SETCURSEL, Codec, 0);
		Config__UpdateVideoProfiles(Window, Codec);
		Config__SelectVideoProfile(Window, Codec, CONFIG_VIDEO_MAIN);
	}
	else if (Option == OptionSmooth)
	{
		gDlgFitSmooth = !gDlgFitSmooth;
	}
	else if (Option == OptionSize)
	{
		Config__SetDlgDouble(Window, ID_LIMIT_SIZE + 1, NeededMB); // EN_CHANGE recalculates
	}
	else
	{
		return;
	}
	Config__RefreshFit(Window, C);
}

static void Config__MoveControlY(HWND Window, HWND Control, int Delta)
{
	RECT R;
	GetWindowRect(Control, &R);
	MapWindowPoints(NULL, Window, (POINT*)&R, 2);
	SetWindowPos(Control, NULL, R.left, R.top + Delta, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// value fields of the limits are enabled by their checkboxes
static void Config__UpdateLimitControls(HWND Window)
{
	BOOL Length = SendDlgItemMessageW(Window, ID_LIMIT_LENGTH, BM_GETCHECK, 0, 0) == BST_CHECKED;
	BOOL Size = SendDlgItemMessageW(Window, ID_LIMIT_SIZE, BM_GETCHECK, 0, 0) == BST_CHECKED;

	EnableWindow(GetDlgItem(Window, ID_LIMIT_LENGTH + 1), Length);
	EnableWindow(GetDlgItem(Window, ID_LIMIT_SIZE + 1),   Size);
}

// quality and constant QP modes share one edit control, each mode keeps its own value
static DWORD gDlgQualityValue;
static DWORD gDlgQpValue;
static DWORD gDlgQualitySlot; // CONFIG_RATE_QUALITY or CONFIG_RATE_QP - which value is currently shown in the edit control

// moves value from edit control to its storage
static void Config__StashQualityEdit(HWND Window)
{
	DWORD Value = GetDlgItemInt(Window, ID_VIDEO_QUALITY, NULL, FALSE);
	if (gDlgQualitySlot == CONFIG_RATE_QP)
	{
		gDlgQpValue = min(Value, 51);
	}
	else
	{
		gDlgQualityValue = min(Value, 100);
	}
}

// shows only the rows that matter for selected rate control mode and packs them right under the mode combobox
static void Config__UpdateRateModeControls(HWND Window, DWORD Mode)
{
	static const WORD RowIds[2] = { ID_VIDEO_QUALITY, ID_VIDEO_BITRATE };
	static const BYTE RowShown[4][2] =
	{
		{ 0, 1 }, // bitrate
		{ 1, 0 }, // quality
		{ 0, 1 }, // both limits on (CONFIG_RATE_FIT): computed bitrate
		{ 1, 0 }, // constant QP
	};

	if (Mode > CONFIG_RATE_QP)
	{
		Mode = CONFIG_RATE_BITRATE;
	}

	if (Mode == CONFIG_RATE_QUALITY || Mode == CONFIG_RATE_QP)
	{
		if (gDlgQualitySlot != Mode)
		{
			Config__StashQualityEdit(Window);
			gDlgQualitySlot = Mode;
			SetDlgItemInt(Window, ID_VIDEO_QUALITY, Mode == CONFIG_RATE_QP ? gDlgQpValue : gDlgQualityValue, FALSE);
		}
		SetDlgItemTextW(Window, ID_VIDEO_QUALITY + 1000, Mode == CONFIG_RATE_QP ? L"QP (0-51)" : TR(L"Quality (0-100)", L"Качество (0-100)"));
	}

	RECT Step = { 0, 0, 0, ITEM_HEIGHT };
	MapDialogRect(Window, &Step);

	RECT ComboRect;
	GetWindowRect(GetDlgItem(Window, ID_VIDEO_RATE_MODE), &ComboRect);
	MapWindowPoints(NULL, Window, (POINT*)&ComboRect, 2);

	int Slot = 0;
	for (int i = 0; i < 2; i++)
	{
		HWND Edit = GetDlgItem(Window, RowIds[i]);
		HWND Label = GetDlgItem(Window, RowIds[i] + 1000);
		int Show = RowShown[Mode][i];

		ShowWindow(Edit, Show ? SW_SHOW : SW_HIDE);
		ShowWindow(Label, Show ? SW_SHOW : SW_HIDE);

		if (Show)
		{
			RECT R;
			GetWindowRect(Edit, &R);
			MapWindowPoints(NULL, Window, (POINT*)&R, 2);

			int Target = ComboRect.top + (Slot + 1) * Step.bottom;
			int Delta = Target - R.top;
			if (Delta != 0)
			{
				Config__MoveControlY(Window, Edit, Delta);
				Config__MoveControlY(Window, Label, Delta);
			}
			Slot++;
		}
	}

	InvalidateRect(Window, NULL, TRUE);
}

static void Config__FormatKey(DWORD KeyMod, WCHAR* Text)
{
	if (KeyMod == 0)
	{
		StrCpyW(Text, TR(L"[none]", L"[нет]"));
		return;
	}

	DWORD Mod = HOT_GET_MOD(KeyMod);

	Text[0] = 0;
	if (Mod & MOD_CONTROL) StrCatW(Text, L"Ctrl + ");
	if (Mod & MOD_WIN)     StrCatW(Text, L"Win + ");
	if (Mod & MOD_ALT)     StrCatW(Text, L"Alt + ");
	if (Mod & MOD_SHIFT)   StrCatW(Text, L"Shift + ");

	struct
	{
		DWORD Key;
		LPWSTR Text;
	}
	static const Overrides[] =
	{
		{ VK_PAUSE,    L"Pause"    },
		{ VK_SNAPSHOT, L"PrtScr"   },
		{ VK_PRIOR,    L"PageUp"   },
		{ VK_NEXT,     L"PageDown" },
		{ VK_END,      L"End"      },
		{ VK_HOME,     L"Home"     },
		{ VK_LEFT,     L"Left"     },
		{ VK_UP,       L"Up"       },
		{ VK_RIGHT,    L"Right"    },
		{ VK_DOWN,     L"Down"     },
		{ VK_INSERT,   L"Insert"   },
		{ VK_DELETE,   L"Delete"   },
	};

	for (size_t i = 0; i < ARRAYSIZE(Overrides); i++)
	{
		if (Overrides[i].Key == HOT_GET_KEY(KeyMod))
		{
			StrCatW(Text, Overrides[i].Text);
			return;
		}
	}

	WCHAR KeyText[32];
	UINT ScanCode = MapVirtualKeyW(HOT_GET_KEY(KeyMod), MAPVK_VK_TO_VSC);
	if (GetKeyNameTextW(ScanCode << 16, KeyText, _countof(KeyText)) == 0)
	{
		StrFormat(KeyText, L"[0x%02x]", HOT_GET_KEY(KeyMod));
	}

	StrCatW(Text, KeyText);
}

// framerate modes share one edit control, each mode keeps its own value
static DWORD gDlgFpsConst;
static DWORD gDlgFpsVfr;
static DWORD gDlgFpsSlot;   // CONFIG_FPS_* - which value is currently shown in the edit control

// moves value from edit control to its storage, not in fit mode (there the field shows the automatic value)
static void Config__StashFpsEdit(HWND Window)
{
	if (gDlgFitActive)
	{
		return;
	}
	DWORD Value = GetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, NULL, FALSE);
	if (gDlgFpsSlot == CONFIG_FPS_VARIABLE)
	{
		gDlgFpsVfr = Value;
	}
	else
	{
		gDlgFpsConst = Value;
	}
}

static void Config__SwitchFpsMode(HWND Window, DWORD Mode)
{
	if (Mode != CONFIG_FPS_VARIABLE)
	{
		Mode = CONFIG_FPS_CONSTANT;
	}
	if (Mode == gDlgFpsSlot)
	{
		return;
	}
	Config__StashFpsEdit(Window);
	gDlgFpsSlot = Mode;
	SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, Mode == CONFIG_FPS_VARIABLE ? gDlgFpsVfr : gDlgFpsConst, FALSE);
}

// presets: everything that decides quality and load of the video, picked for 1080p games on a PC with a hardware encoder.
// A preset gives a value for every rate control mode (bitrate, quality, QP) and leaves the chosen mode as it is, so the
// mode can be switched afterwards and still get a value that fits the level. Encoding goes to the integrated GPU when
// there is one (keeps the game's GPU free). Audio bitrate follows the level (AAC only).
typedef struct
{
	DWORD Width;
	DWORD Height;
	DWORD FpsMode;
	DWORD Fps;
	DWORD Profile;
	DWORD Bitrate;       // kbit/s, Bitrate mode
	DWORD Quality;       // 0-100, Quality mode
	DWORD Qp;            // 0-51, Constant QP mode, lower is better
	BOOL Gamma;
	BOOL Improved;
	DWORD AudioKbps;
}
ConfigPreset;

#define CONFIG_PRESETS 4

static const ConfigPreset gPresets[CONFIG_PRESETS] =
{
	// low: weak PC or small files. 720p with a generous bitrate for it (0.22 bit/pixel) looks clean, variable framerate saves work on static scenes
	{ 1280,  720, CONFIG_FPS_VARIABLE, 30, CONFIG_VIDEO_MAIN,  6000, 50, 26, FALSE, FALSE, 128 },
	// medium: 1080p, 60 FPS where the picture changes, still moderate files
	{ 1920, 1080, CONFIG_FPS_VARIABLE, 60, CONFIG_VIDEO_MAIN, 16000, 65, 23, FALSE, FALSE, 160 },
	// high: bitrate of Xbox Game Bar at high quality, constant framerate for editors
	{ 1920, 1080, CONFIG_FPS_CONSTANT, 60, CONFIG_VIDEO_MAIN, 36000, 75, 20, FALSE, TRUE,  192 },
	// very high: up to 4K, High profile, everything on. Max Width and Height only limit, a smaller screen is not scaled up
	{ 3840, 2160, CONFIG_FPS_CONSTANT, 60, CONFIG_VIDEO_HIGH, 60000, 85, 18, TRUE,  TRUE,  192 },
};

// presets made by the user: same values as the built-in ones plus codec, encoder choice and rate control mode, stored in ini
#define CONFIG_USER_PRESETS_MAX 16
#define CONFIG_USER_PRESET_NAME 32
#define CONFIG_USER_PRESET_FIELDS 15

typedef struct
{
	WCHAR Name[CONFIG_USER_PRESET_NAME];
	ConfigPreset P;
	DWORD Codec;
	BOOL Hardware;
	BOOL Integrated;
	DWORD RateMode;
}
ConfigUserPreset;

static ConfigUserPreset gUserPresets[CONFIG_USER_PRESETS_MAX];
static DWORD gUserPresetCount;
// settings that exist only in the ini (no control in the window): a loaded .ini brings them here, they go to the real config on OK and are dropped on Cancel
static struct
{
	BOOL Valid;
	BOOL TimerStatic, TimerNoHide, TimerGpuPrewarm, FlushEachSlot, EncoderDiag;
	DWORD TimerPresentMode;
}
gDlgExtra;
static BOOL gConfigImporting;   // Config_Load is reading a file only to fill the dialog: no presets, no autostart registry change
static WCHAR gUserPresetFile[MAX_PATH];   // ini that is used for saving, set when config is loaded
static WCHAR gLastPreset[CONFIG_USER_PRESET_NAME + 4];   // preset shown in the list when the settings match no preset: "B:<index>" built-in, "U:<name>" of the user, saved in ini as LastPreset

// list positions: 0..CONFIG_PRESETS-1 = built-in, after them presets of the user. Nothing is selected when settings match none of them
#define CONFIG_PRESET_FIRST_USER (CONFIG_PRESETS)

static void Config__LoadUserPresets(LPCWSTR FileName)
{
	lstrcpynW(gUserPresetFile, FileName, MAX_PATH);
	GetPrivateProfileStringW(INI_SECTION, L"LastPreset", L"", gLastPreset, _countof(gLastPreset), FileName);
	gUserPresetCount = 0;

	UINT Count = GetPrivateProfileIntW(INI_SECTION, L"UserPresets", 0, FileName);
	for (UINT i = 1; i <= Count && gUserPresetCount < CONFIG_USER_PRESETS_MAX; i++)
	{
		WCHAR Key[32], Name[CONFIG_USER_PRESET_NAME], Line[256];
		StrFormat(Key, L"UserPreset%uName", i);
		GetPrivateProfileStringW(INI_SECTION, Key, L"", Name, _countof(Name), FileName);
		StrFormat(Key, L"UserPreset%u", i);
		GetPrivateProfileStringW(INI_SECTION, Key, L"", Line, _countof(Line), FileName);
		if (Name[0] == 0 || Line[0] == 0)
		{
			continue;
		}

		DWORD V[CONFIG_USER_PRESET_FIELDS];
		const WCHAR* Text = Line;
		BOOL Ok = TRUE;
		for (int f = 0; f < CONFIG_USER_PRESET_FIELDS && Ok; f++)
		{
			WCHAR* End;
			V[f] = (DWORD)wcstoul(Text, &End, 10);
			Ok = End != Text;
			Text = End;
		}
		if (!Ok)
		{
			continue;
		}

		ConfigUserPreset* U = &gUserPresets[gUserPresetCount++];
		lstrcpynW(U->Name, Name, _countof(U->Name));
		U->P.Width = V[0]; U->P.Height = V[1]; U->P.FpsMode = V[2] ? CONFIG_FPS_VARIABLE : CONFIG_FPS_CONSTANT; U->P.Fps = V[3];
		U->P.Profile = V[4]; U->P.Bitrate = V[5]; U->P.Quality = min(V[6], 100); U->P.Qp = min(V[7], 51);
		U->P.Gamma = V[8] ? TRUE : FALSE; U->P.Improved = V[9] ? TRUE : FALSE; U->P.AudioKbps = V[10];
		U->Codec = V[11]; U->Hardware = V[12] ? TRUE : FALSE; U->Integrated = V[13] ? TRUE : FALSE;
		U->RateMode = (V[14] == CONFIG_RATE_QUALITY || V[14] == CONFIG_RATE_QP) ? V[14] : CONFIG_RATE_BITRATE;
	}
}

static void Config__SaveUserPresets(void)
{
	if (gUserPresetFile[0] == 0)
	{
		return;
	}
	WCHAR Key[32], Line[256], Count[16];
	for (UINT i = 1; i <= CONFIG_USER_PRESETS_MAX; i++)
	{
		StrFormat(Key, L"UserPreset%uName", i);
		if (i <= gUserPresetCount)
		{
			WritePrivateProfileStringW(INI_SECTION, Key, gUserPresets[i - 1].Name, gUserPresetFile);
			const ConfigUserPreset* U = &gUserPresets[i - 1];
			StrFormat(Line, L"%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u",
				U->P.Width, U->P.Height, U->P.FpsMode, U->P.Fps, U->P.Profile, U->P.Bitrate, U->P.Quality, U->P.Qp,
				U->P.Gamma ? 1u : 0u, U->P.Improved ? 1u : 0u, U->P.AudioKbps, U->Codec, U->Hardware ? 1u : 0u, U->Integrated ? 1u : 0u, U->RateMode);
			StrFormat(Key, L"UserPreset%u", i);
			WritePrivateProfileStringW(INI_SECTION, Key, Line, gUserPresetFile);
		}
		else
		{
			// remove what is left from deleted presets
			WritePrivateProfileStringW(INI_SECTION, Key, NULL, gUserPresetFile);
			StrFormat(Key, L"UserPreset%u", i);
			WritePrivateProfileStringW(INI_SECTION, Key, NULL, gUserPresetFile);
		}
	}
	StrFormat(Count, L"%u", gUserPresetCount);
	WritePrivateProfileStringW(INI_SECTION, L"UserPresets", Count, gUserPresetFile);
}

// settings equal to a preset show that preset in the list, anything else gives -1 (nothing selected).
// built-in presets do not care about rate control mode, presets of the user include it
static int Config__DetectPreset(const Config* C)
{
	for (DWORD i = 0; i < gUserPresetCount; i++)
	{
		const ConfigUserPreset* U = &gUserPresets[i];
		const ConfigPreset* P = &U->P;
		if ((C->HardwareEncoder ? TRUE : FALSE) == U->Hardware && (C->HardwarePreferIntegrated ? TRUE : FALSE) == U->Integrated && C->HardwareGpuVendor == 0 &&
			C->VideoCodec == U->Codec && C->VideoProfile == P->Profile &&
			C->VideoMaxWidth == P->Width && C->VideoMaxHeight == P->Height &&
			C->VideoFpsMode == P->FpsMode && Config_MaxFramerate(C) == P->Fps &&
			C->VideoRateMode == U->RateMode && C->VideoBitrate == P->Bitrate && C->VideoQuality == P->Quality && C->VideoQp == P->Qp &&
			(C->GammaCorrectResize ? TRUE : FALSE) == P->Gamma && (C->ImprovedColorConversion ? TRUE : FALSE) == P->Improved &&
			(P->AudioKbps == 0 || C->AudioBitrate == P->AudioKbps))
		{
			return (int)(CONFIG_PRESET_FIRST_USER + i);
		}
	}
	for (DWORD i = 0; i < CONFIG_PRESETS; i++)
	{
		const ConfigPreset* P = &gPresets[i];
		if (C->HardwareEncoder && C->HardwarePreferIntegrated && C->HardwareGpuVendor == 0 &&
			C->VideoCodec == CONFIG_VIDEO_H264 && C->VideoProfile == P->Profile &&
			C->VideoMaxWidth == P->Width && C->VideoMaxHeight == P->Height &&
			C->VideoFpsMode == P->FpsMode && Config_MaxFramerate(C) == P->Fps &&
			C->VideoBitrate == P->Bitrate && C->VideoQuality == P->Quality && C->VideoQp == P->Qp &&
			(C->GammaCorrectResize ? TRUE : FALSE) == P->Gamma && (C->ImprovedColorConversion ? TRUE : FALSE) == P->Improved &&
			C->AudioBitrate == P->AudioKbps)
		{
			return (int)i;
		}
	}
	return -1;
}

// the settings often match no preset exactly (a value was changed after choosing it), then the list shows the preset that was chosen last
// instead of an empty field. Returns the position in the list or -1
static int Config__RememberedPreset(void)
{
	if (gLastPreset[0] == L'B' && gLastPreset[1] == L':')
	{
		int Index = _wtoi(gLastPreset + 2);
		return Index >= 0 && Index < CONFIG_PRESETS ? Index : -1;
	}
	if (gLastPreset[0] == L'U' && gLastPreset[1] == L':')
	{
		for (DWORD i = 0; i < gUserPresetCount; i++)
		{
			if (lstrcmpiW(gUserPresets[i].Name, gLastPreset + 2) == 0)
			{
				return (int)(CONFIG_PRESET_FIRST_USER + i);
			}
		}
	}
	return -1;
}

// OK in the dialog: remembers what the list shows now (nothing is changed when it is empty)
static void Config__RememberPreset(HWND Window)
{
	LRESULT Selected = SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_GETCURSEL, 0, 0);
	if (Selected < 0)
	{
		return;
	}
	if (Selected < CONFIG_PRESET_FIRST_USER)
	{
		StrFormat(gLastPreset, L"B:%d", (int)Selected);
	}
	else if ((DWORD)(Selected - CONFIG_PRESET_FIRST_USER) < gUserPresetCount)
	{
		StrFormat(gLastPreset, L"U:%ls", gUserPresets[Selected - CONFIG_PRESET_FIRST_USER].Name);
	}
	else
	{
		return;
	}
	gLastPreset[_countof(gLastPreset) - 1] = 0;
	if (gUserPresetFile[0] != 0)
	{
		WritePrivateProfileStringW(INI_SECTION, L"LastPreset", gLastPreset, gUserPresetFile);
	}
}

// first lines of the log of every recording: what the recording was started with (English only, it is a log)
static void Config_LogSettings(const Config* C)
{
	static const LPCWSTR BuiltIn[CONFIG_PRESETS] = { L"Low", L"Medium", L"High", L"Very High" };
	static const LPCWSTR MicModes[] = { L"mixed into video", L"separate wav file", L"both" };

	WCHAR Preset[128];
	int Found = Config__DetectPreset(C);
	if (Found >= 0)
	{
		StrFormat(Preset, L"%ls (all values match)", Found < CONFIG_PRESETS ? BuiltIn[Found] : gUserPresets[Found - CONFIG_PRESET_FIRST_USER].Name);
	}
	else
	{
		int Last = Config__RememberedPreset();
		if (Last >= 0)
		{
			StrFormat(Preset, L"custom values (last chosen preset: %ls)", Last < CONFIG_PRESETS ? BuiltIn[Last] : gUserPresets[Last - CONFIG_PRESET_FIRST_USER].Name);
		}
		else
		{
			lstrcpynW(Preset, L"custom values", _countof(Preset));
		}
	}
	Preset[_countof(Preset) - 1] = 0;

	WCHAR Rate[96];
	if (C->VideoRateMode == CONFIG_RATE_QUALITY) StrFormat(Rate, L"quality %u", (unsigned)C->VideoQuality);
	else if (C->VideoRateMode == CONFIG_RATE_QP) StrFormat(Rate, L"constant QP %u", (unsigned)C->VideoQp);
	else if (C->VideoRateMode == CONFIG_RATE_FIT) StrFormat(Rate, L"fit to size %.0f MB / %u s", C->FitSizeMB, (unsigned)C->FitDurationSec);
	else StrFormat(Rate, L"bitrate %u kbit/s", (unsigned)C->VideoBitrate);
	Rate[_countof(Rate) - 1] = 0;

	Log(L"==== Recording settings ====");
	Log(L"Wcap Enhanced: %hs, settings file: %ls", WCAP_CONFIG_TITLE, gUserPresetFile);
	Log(L"Preset: %ls", Preset);
	if (C->HardwareEncoder && C->HardwareGpuVendor != 0)
	{
		// card picked by name: the preference below is not used, so show the card itself
		WCHAR Name[128] = L"not found in this PC";
		TimerGpuInfo List[TIMER_GPU_LIST_MAX];
		UINT Count = TimerGpuList_Enumerate(List, TIMER_GPU_LIST_MAX);
		for (UINT i = 0; i < Count; i++)
		{
			if (List[i].Vendor == C->HardwareGpuVendor && List[i].Device == C->HardwareGpuDevice)
			{
				lstrcpynW(Name, List[i].Name, _countof(Name));
				break;
			}
		}
		Log(L"Encoder: hardware, GPU picked in the list: %ls (vendor 0x%04X device 0x%04X)", Name, (unsigned)C->HardwareGpuVendor, (unsigned)C->HardwareGpuDevice);
	}
	else
	{
		Log(L"Encoder: %ls, GPU preference: %ls", C->HardwareEncoder ? L"hardware" : L"software (CPU)", C->HardwarePreferIntegrated ? L"prefer iGPU" : L"prefer dGPU");
	}
	Log(L"Video: %ls %ls, max %ux%u, %ls max %u fps, %ls",
		C->VideoCodec == CONFIG_VIDEO_H265 ? L"H265" : (C->VideoCodec == CONFIG_VIDEO_AV1 ? L"AV1" : L"H264"),
		C->VideoProfile < 4 ? gVideoProfiles[C->VideoProfile] : L"?",
		(unsigned)C->VideoMaxWidth, (unsigned)C->VideoMaxHeight,
		C->VideoFpsMode == CONFIG_FPS_VARIABLE ? L"variable framerate," : L"constant framerate,", (unsigned)Config_MaxFramerate(C), Rate);
	Log(L"Color: gamma correct resize %ls, improved color conversion %ls", C->GammaCorrectResize ? L"on" : L"off", C->ImprovedColorConversion ? L"on" : L"off");
	Log(L"Capture: mouse cursor %ls, only client area %ls, recording border %ls, rounded corners kept %ls, secondary windows %ls",
		C->MouseCursor ? L"on" : L"off", C->OnlyClientArea ? L"on" : L"off", C->ShowRecordingBorder ? L"on" : L"off",
		C->KeepRoundedWindowCorners ? L"on" : L"off", C->IncludeSecondaryWindows ? L"on" : L"off");
	Log(L"Timers: on screen %ls (+size %ls), in video %ls, TimerNoHide=%d, TimerStatic=%d, TimerPresentMode=%u, update %u ms",
		C->ShowTimer ? L"on" : L"off", C->ShowTimerSize ? L"on" : L"off", C->RecordTimer ? L"on" : L"off",
		(int)C->TimerNoHide, (int)C->TimerStatic, (unsigned)C->TimerPresentMode, (unsigned)C->Overlay.UpdateMs);
	Log(L"Diagnostics: FlushEachSlot=%d, EncoderDiag=%d, PresentMon Record %ls", (int)C->FlushEachSlot, (int)C->EncoderDiag, C->PresentMonRecord ? L"on" : L"off");
	Log(L"Audio: capture %ls, application local %ls, %ls %u ch %u Hz %u kbit/s, game volume %u%%",
		C->CaptureAudio ? L"on" : L"off", C->ApplicationLocalAudio ? L"on" : L"off",
		C->AudioCodec == 0 ? L"AAC" : L"FLAC", (unsigned)C->AudioChannels, (unsigned)C->AudioSamplerate, (unsigned)C->AudioBitrate, (unsigned)C->GameVolume);
	Log(L"Microphone: %ls, mode %ls, volume %u%%, device %ls",
		C->MicEnabled ? L"on" : L"off", C->MicMode < 3 ? MicModes[C->MicMode] : L"?", (unsigned)C->MicVolume, C->MicDevice[0] ? C->MicDevice : L"default");
	Log(L"Output: %ls, fragmented MP4 %ls, limit length %ls (%u s), limit size %ls (%.0f MB)",
		C->OutputFolder, C->FragmentedOutput ? L"on" : L"off", C->EnableLimitLength ? L"on" : L"off", (unsigned)C->LimitLength,
		C->EnableLimitSize ? L"on" : L"off", C->LimitSize);
	Log(L"============================");
}

// fills the list: built-in presets, then presets of the user. Keeps the selection by position
static void Config__FillPresetCombo(HWND Window)
{
	const LPCWSTR Names[CONFIG_PRESETS] = { TR(L"Low", L"Низкий"), TR(L"Medium", L"Средний"), TR(L"High", L"Высокий"), TR(L"Very High", L"Очень высокий") };
	LRESULT Selected = SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_GETCURSEL, 0, 0);
	SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_RESETCONTENT, 0, 0);
	for (int i = 0; i < CONFIG_PRESETS; i++)
	{
		SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_ADDSTRING, 0, (LPARAM)Names[i]);
	}
	for (DWORD i = 0; i < gUserPresetCount; i++)
	{
		SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_ADDSTRING, 0, (LPARAM)gUserPresets[i].Name);
	}
	SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_SETCURSEL, Selected, 0);
}

// delete button works only for presets of the user
static void Config__UpdatePresetButtons(HWND Window)
{
	LRESULT Selected = SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_GETCURSEL, 0, 0);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_PRESET + 2), !gDlgFitActive && Selected >= CONFIG_PRESET_FIRST_USER);
	EnableWindow(GetDlgItem(Window, ID_VIDEO_PRESET + 1), !gDlgFitActive);
}

// folders of the logs when ini does not say otherwise
static void Config__DefaultLogFolder(WCHAR* Out, BOOL PresentMon)
{
	Wcap_DefaultLogFolder(Out, PresentMon);
}

// the edit shows the real path also for the default; when it is still the default (or empty) the ini keeps an empty value, so the folder follows the exe
static void Config__ReadLogFolder(HWND Window, int Id, BOOL PresentMon, WCHAR* Out, int Size)
{
	WCHAR Text[MAX_PATH], Default[MAX_PATH];
	GetDlgItemTextW(Window, Id, Text, _countof(Text));
	Config__DefaultLogFolder(Default, PresentMon);
	while (Text[0] && Text[lstrlenW(Text) - 1] == L'\\') Text[lstrlenW(Text) - 1] = 0;
	lstrcpynW(Out, lstrcmpiW(Text, Default) == 0 ? L"" : Text, Size);
}

static void Config__ShowLogFolder(HWND Window, int Id, BOOL PresentMon, const WCHAR* Value)
{
	WCHAR Default[MAX_PATH];
	Config__DefaultLogFolder(Default, PresentMon);
	SetDlgItemTextW(Window, Id, Value[0] ? Value : Default);
}

// file name part: no characters that Windows does not allow, no spaces or dots at the ends
static void Config__SanitizeRecordingName(WCHAR* Name)
{
	WCHAR* Out = Name;
	for (const WCHAR* In = Name; *In; In++)
	{
		if (*In < 32 || wcschr(L"\\/:*?\"<>|", *In))
		{
			continue;
		}
		*Out++ = *In;
	}
	*Out = 0;
	while (Out > Name && (Out[-1] == L' ' || Out[-1] == L'.'))
	{
		*--Out = 0;
	}
	WCHAR* Start = Name;
	while (*Start == L' ')
	{
		Start++;
	}
	if (Start != Name)
	{
		MoveMemory(Name, Start, (lstrlenW(Start) + 1) * sizeof(WCHAR));
	}
}

// GPU list of the encoder: 0 = "Auto" (integrated GPU preferred), then every hardware adapter by name, then (only when settings point to an adapter
// that this PC does not have) one more item that shows it, so it is clear what the setting says
static TimerGpuInfo gEncGpu[TIMER_GPU_LIST_MAX];
static UINT gEncGpuCount;
static DWORD gEncMissVendor, gEncMissDevice;

static void Config__EncGpuSet(HWND Window, BOOL Hardware, BOOL Integrated, DWORD Vendor, DWORD Device)
{
	HWND Combo = GetDlgItem(Window, ID_GPU_ENCODER);
	SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
	SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)TR(L"Auto", L"Авто"));

	gEncGpuCount = TimerGpuList_Enumerate(gEncGpu, TIMER_GPU_LIST_MAX);
	int Found = -1;
	for (UINT i = 0; i < gEncGpuCount; i++)
	{
		WCHAR Text[160];
		UINT64 Mb = gEncGpu[i].DedicatedMemory / (1024 * 1024);
		if (Mb >= 1024) StrFormat(Text, L"%ls (%ls%u.%u GB)", gEncGpu[i].Name, gEncGpu[i].Kind, (unsigned)(Mb / 1024), (unsigned)(Mb % 1024 * 10 / 1024));
		else StrFormat(Text, L"%ls (%ls%u MB)", gEncGpu[i].Name, gEncGpu[i].Kind, (unsigned)Mb);
		SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Text);
		if (Vendor != 0 && gEncGpu[i].Vendor == Vendor && gEncGpu[i].Device == Device)
		{
			Found = (int)i;
		}
	}

	int Sel = 0;
	// old settings or a preset with "prefer discrete": show the card with the most video memory
	if (Vendor == 0 && !Integrated && gEncGpuCount > 1)
	{
		UINT Best = 0;
		for (UINT i = 1; i < gEncGpuCount; i++)
		{
			if (gEncGpu[i].DedicatedMemory > gEncGpu[Best].DedicatedMemory) Best = i;
		}
		Sel = 1 + (int)Best;
	}
	gEncMissVendor = 0;
	gEncMissDevice = 0;
	if (Found >= 0)
	{
		Sel = 1 + Found;
	}
	else if (Vendor != 0)
	{
		WCHAR Text[64];
		StrFormat(Text, L"%04X:%04X - %ls", (unsigned)Vendor, (unsigned)Device, TR(L"not found", L"не найдена"));
		SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Text);
		gEncMissVendor = Vendor;
		gEncMissDevice = Device;
		Sel = 1 + (int)gEncGpuCount;
	}
	WCHAR CpuName[160];
	CpuList_Name(CpuName, _countof(CpuName));
	int Cpu = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)CpuName);
	if (!Hardware) Sel = Cpu;
	SendMessageW(Combo, CB_SETCURSEL, (WPARAM)Sel, 0);
}

// the dropped list is as wide as its longest line, never narrower than the box
static void Config__ComboFit(HWND Combo)
{
	HDC Dc = GetDC(Combo);
	HGDIOBJ Old = SelectObject(Dc, (HGDIOBJ)SendMessageW(Combo, WM_GETFONT, 0, 0));
	int Width = 0;
	int Count = (int)SendMessageW(Combo, CB_GETCOUNT, 0, 0);
	for (int i = 0; i < Count; i++)
	{
		WCHAR Text[256];
		SIZE Size;
		if (SendMessageW(Combo, CB_GETLBTEXTLEN, i, 0) >= _countof(Text)) continue;
		int Length = (int)SendMessageW(Combo, CB_GETLBTEXT, i, (LPARAM)Text);
		if (GetTextExtentPoint32W(Dc, Text, Length, &Size) && Size.cx > Width) Width = Size.cx;
	}
	SelectObject(Dc, Old);
	ReleaseDC(Combo, Dc);
	SendMessageW(Combo, CB_SETDROPPEDWIDTH, (WPARAM)(Width + 12), 0);
}

// TRUE when the list is not on "CPU", which is always the last item
static BOOL Config__EncHardware(HWND Window)
{
	return SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_GETCURSEL, 0, 0) != SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_GETCOUNT, 0, 0) - 1;
}

static void Config__EncGpuGet(HWND Window, BOOL* Integrated, DWORD* Vendor, DWORD* Device)
{
	LRESULT Sel = SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_GETCURSEL, 0, 0);
	*Integrated = Sel == 0;
	*Vendor = 0;
	*Device = 0;
	if (Sel >= 1 && Config__EncHardware(Window))
	{
		if ((UINT)(Sel - 1) < gEncGpuCount)
		{
			*Vendor = gEncGpu[Sel - 1].Vendor;
			*Device = gEncGpu[Sel - 1].Device;
		}
		else
		{
			*Vendor = gEncMissVendor;
			*Device = gEncMissDevice;
		}
	}
}

static bool Encoder_Available(const LUID* Luid, const Config* C, bool Hardware);   // wcap_encoder.h

static BOOL Config__EncCached(const Config* Try, LUID Luid, BOOL Cpu)
{
	// the question to Windows is slow, answers are remembered while wcap runs
	static struct { LUID Luid; DWORD Codec, Profile; BOOL Cpu, Can; } Cache[64];
	static int Cached;
	static SRWLOCK Lock = SRWLOCK_INIT;
	AcquireSRWLockExclusive(&Lock);
	for (int i = 0; i < Cached; i++)
	{
		if (Cache[i].Cpu == Cpu && Cache[i].Luid.LowPart == Luid.LowPart && Cache[i].Luid.HighPart == Luid.HighPart &&
			Cache[i].Codec == Try->VideoCodec && Cache[i].Profile == Try->VideoProfile)
		{
			BOOL Found = Cache[i].Can;
			ReleaseSRWLockExclusive(&Lock);
			return Found;
		}
	}
	BOOL Can = Cpu ? Encoder_Available(NULL, Try, false) : Encoder_Available(&Luid, Try, true);
	if (Cached < 64)
	{
		Cache[Cached].Luid = Luid;
		Cache[Cached].Codec = Try->VideoCodec;
		Cache[Cached].Profile = Try->VideoProfile;
		Cache[Cached].Cpu = Cpu;
		Cache[Cached++].Can = Can;
	}
	ReleaseSRWLockExclusive(&Lock);
	return Can;
}

// asks everything the settings window needs in the background, so its lists open without a delay
static DWORD WINAPI Config__WarmupThread(LPVOID Param)
{
	Config* Try = (Config*)Param;
	if (SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED)))
	{
		TimerGpuInfo List[TIMER_GPU_LIST_MAX];
		UINT Count = TimerGpuList_Enumerate(List, TIMER_GPU_LIST_MAX);
		for (UINT i = 0; i < Count; i++) Config__EncCached(Try, List[i].Luid, FALSE);
		LUID None = { 0 };
		Config__EncCached(Try, None, TRUE);
		CoUninitialize();
	}
	HeapFree(GetProcessHeap(), 0, Try);
	return 0;
}

static void Config_Warmup(const Config* C)
{
	Config* Copy = (Config*)HeapAlloc(GetProcessHeap(), 0, sizeof(*Copy));
	if (!Copy) return;
	*Copy = *C;
	HANDLE Thread = CreateThread(NULL, 0, Config__WarmupThread, Copy, 0, NULL);
	if (Thread) CloseHandle(Thread);
	else HeapFree(GetProcessHeap(), 0, Copy);
}

// can this item of the encoder list do the codec chosen in the dialog? "Auto" and "not found" are never blocked
static BOOL Config__EncCan(HWND Window, int Item)
{
	int Cpu = (int)SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_GETCOUNT, 0, 0) - 1;
	if (Item != Cpu && (Item < 1 || (UINT)Item > gEncGpuCount))
	{
		return TRUE;
	}
	static Config Try;   // big struct, only codec and profile are read
	Try.VideoCodec = (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_GETCURSEL, 0, 0);
	Try.VideoProfile = Config__GetSelectedVideoProfile(Window);
	LUID Luid = { 0 };
	if (Item != Cpu) Luid = gEncGpu[Item - 1].Luid;
	return Config__EncCached(&Try, Luid, Item == Cpu);
}

// marks the items that cannot do the codec, called every time the list is opened
static void Config__EncMark(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_GPU_ENCODER);
	int Count = (int)SendMessageW(Combo, CB_GETCOUNT, 0, 0);
	int Sel = (int)SendMessageW(Combo, CB_GETCURSEL, 0, 0);
	for (int i = 1; i < Count; i++)
	{
		WCHAR Text[256];
		if (SendMessageW(Combo, CB_GETLBTEXTLEN, i, 0) >= 200) continue;
		SendMessageW(Combo, CB_GETLBTEXT, i, (LPARAM)Text);
		WCHAR* Mark = wcsstr(Text, L" — ");
		if (Mark) *Mark = 0;
		if (!Config__EncCan(Window, i))
		{
			lstrcatW(Text, TR(L" — no codec support", L" — нет этого кодека"));
		}
		SendMessageW(Combo, CB_DELETESTRING, i, 0);
		SendMessageW(Combo, CB_INSERTSTRING, i, (LPARAM)Text);
	}
	SendMessageW(Combo, CB_SETCURSEL, (WPARAM)Sel, 0);
	Config__ComboFit(Combo);
}

// the chosen item cannot do the codec: back to "Auto" and say why
static void Config__EncCheck(HWND Window)
{
	if (!Config__EncCan(Window, (int)SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_GETCURSEL, 0, 0)))
	{
		SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_SETCURSEL, 0, 0);
		MessageBoxW(Window, TR(L"This device cannot encode the chosen codec, \"Auto\" is selected.",
			L"Это устройство не может кодировать выбранным кодеком, выбрано «Авто»."), WCAP_TITLE, MB_ICONINFORMATION);
	}
}

// puts values of a preset into the dialog. RateMode, Codec: values of the user's preset, built-in ones pass -1 for RateMode and keep H264
static void Config__ApplyPresetData(HWND Window, const ConfigPreset* P, DWORD Codec, BOOL Hardware, BOOL Integrated, int RateMode)
{
	gDlgLoading = TRUE;

	Config__EncGpuSet(Window, Hardware, Integrated, 0, 0);   // presets do not pick an adapter by name

	CheckDlgButton(Window, ID_VIDEO_GAMMA_RESIZE, P->Gamma);
	CheckDlgButton(Window, ID_VIDEO_IMPROVED_CONVERT, P->Improved);

	SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_SETCURSEL, Codec, 0);
	Config__UpdateVideoProfiles(Window, Codec);
	Config__SelectVideoProfile(Window, Codec, P->Profile);

	SetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH,  P->Width,  FALSE);
	SetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT, P->Height, FALSE);

	// the other framerate mode keeps its own value
	gDlgFpsSlot = P->FpsMode;
	if (P->FpsMode == CONFIG_FPS_VARIABLE) gDlgFpsVfr = P->Fps; else gDlgFpsConst = P->Fps;
	SendDlgItemMessageW(Window, ID_VIDEO_FPS_MODE, CB_SETCURSEL, P->FpsMode, 0);
	SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, P->Fps, FALSE);

	// values of all rate control modes; the edit shows the one of the current mode, so the switch below does not overwrite them
	SetDlgItemInt(Window, ID_VIDEO_BITRATE, P->Bitrate, FALSE);
	gDlgQualityValue = P->Quality;
	gDlgQpValue = P->Qp;
	SetDlgItemInt(Window, ID_VIDEO_QUALITY, gDlgQualitySlot == CONFIG_RATE_QP ? P->Qp : P->Quality, FALSE);
	if (RateMode >= 0)
	{
		SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_SETCURSEL, Config__RateModeToIndex((DWORD)RateMode), 0);
		Config__UpdateRateModeControls(Window, (DWORD)RateMode);
	}

	if (P->AudioKbps != 0 && SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_GETCURSEL, 0, 0) == CONFIG_AUDIO_AAC)
	{
		Config__UpdateAudioBitrate(Window, CONFIG_AUDIO_AAC, P->AudioKbps);
	}

	gDlgLoading = FALSE;
}

// Index is the position in the list
static void Config__ApplyPreset(HWND Window, DWORD Index)
{
	if (gDlgFitActive)
	{
		return;
	}
	if (Index < CONFIG_PRESETS)
	{
		Config__ApplyPresetData(Window, &gPresets[Index], CONFIG_VIDEO_H264, TRUE, TRUE, -1);
	}
	else if (Index >= CONFIG_PRESET_FIRST_USER && Index - CONFIG_PRESET_FIRST_USER < gUserPresetCount)
	{
		const ConfigUserPreset* U = &gUserPresets[Index - CONFIG_PRESET_FIRST_USER];
		Config__ApplyPresetData(Window, &U->P, U->Codec, U->Hardware, U->Integrated, (int)U->RateMode);
	}
}

// takes what is in the dialog now
static void Config__CaptureUserPreset(HWND Window, ConfigUserPreset* U)
{
	Config__StashQualityEdit(Window);
	Config__StashFpsEdit(Window);

	U->Hardware = Config__EncHardware(Window);
	U->Integrated = SendDlgItemMessageW(Window, ID_GPU_ENCODER, CB_GETCURSEL, 0, 0) == 0;
	U->Codec = (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_GETCURSEL, 0, 0);
	U->RateMode = Config__RateIndexToMode(SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_GETCURSEL, 0, 0));

	ConfigPreset* P = &U->P;
	P->Profile = Config__GetSelectedVideoProfile(Window);
	P->Width = GetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH, NULL, FALSE);
	P->Height = GetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT, NULL, FALSE);
	P->FpsMode = gDlgFpsSlot == CONFIG_FPS_VARIABLE ? CONFIG_FPS_VARIABLE : CONFIG_FPS_CONSTANT;
	P->Fps = P->FpsMode == CONFIG_FPS_VARIABLE ? gDlgFpsVfr : gDlgFpsConst;
	P->Bitrate = GetDlgItemInt(Window, ID_VIDEO_BITRATE, NULL, FALSE);
	P->Quality = gDlgQualityValue;
	P->Qp = gDlgQpValue;
	P->Gamma = IsDlgButtonChecked(Window, ID_VIDEO_GAMMA_RESIZE) ? TRUE : FALSE;
	P->Improved = IsDlgButtonChecked(Window, ID_VIDEO_IMPROVED_CONVERT) ? TRUE : FALSE;

	P->AudioKbps = 0;
	if (SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_GETCURSEL, 0, 0) == CONFIG_AUDIO_AAC)
	{
		LRESULT Index = SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_GETCURSEL, 0, 0);
		if (Index >= 0)
		{
			P->AudioKbps = gAudioBitrates[Index];
		}
	}
}

// adds or replaces (same name) a preset, returns its position in the list or -1 when the list is full
static int Config__StoreUserPreset(const ConfigUserPreset* U)
{
	for (DWORD i = 0; i < gUserPresetCount; i++)
	{
		if (lstrcmpiW(gUserPresets[i].Name, U->Name) == 0)
		{
			gUserPresets[i] = *U;
			return (int)(CONFIG_PRESET_FIRST_USER + i);
		}
	}
	if (gUserPresetCount >= CONFIG_USER_PRESETS_MAX)
	{
		return -1;
	}
	gUserPresets[gUserPresetCount] = *U;
	return (int)(CONFIG_PRESET_FIRST_USER + gUserPresetCount++);
}

static void Config__DeleteUserPreset(DWORD Index)
{
	if (Index < gUserPresetCount)
	{
		for (DWORD i = Index; i + 1 < gUserPresetCount; i++)
		{
			gUserPresets[i] = gUserPresets[i + 1];
		}
		gUserPresetCount--;
	}
}

static void Config__UpdateMicFxControls(HWND Window);

static void Config__SetDialogValues(HWND Window, Config* C)
{
	// fields are going to be replaced, so do not react to their change notifications until refresh below
	gDlgFitActive = FALSE;
	gDlgLoading = TRUE;
	EnableWindow(GetDlgItem(Window, ID_VIDEO_RATE_MODE), TRUE);

	Config__UpdateVideoProfiles(Window, C->VideoCodec);
	Config__UpdateAudioBitrate(Window, C->AudioCodec, C->AudioBitrate);

	// capture
	CheckDlgButton(Window, ID_MOUSE_CURSOR,              C->MouseCursor);
	CheckDlgButton(Window, ID_ONLY_CLIENT_AREA,          C->OnlyClientArea);
	CheckDlgButton(Window, ID_SHOW_RECORDING_BORDER,     C->ShowRecordingBorder);
	CheckDlgButton(Window, ID_SHOW_TIMER,                C->ShowTimer);
	CheckDlgButton(Window, ID_RECORD_TIMER,              C->RecordTimer);
	CheckDlgButton(Window, ID_VIDEO_LOG_RECORD,          C->VideoLogRecord);
	CheckDlgButton(Window, ID_PRESENTMON_RECORD,         C->PresentMonRecord);
	CheckDlgButton(Window, ID_SHOW_TIMER_SIZE,           C->ShowTimerSize);
	CheckDlgButton(Window, ID_SHOW_TIMER_CLOCK,          C->ShowTimerClock);
	gDlgOverlay = C->Overlay;
	CheckDlgButton(Window, ID_ROUNDED_CORNERS,           C->KeepRoundedWindowCorners);
	CheckDlgButton(Window, ID_INCLUDE_SECONDARY_WINDOWS, C->IncludeSecondaryWindows);
	Config__EncGpuSet(Window, C->HardwareEncoder, C->HardwarePreferIntegrated, C->HardwareGpuVendor, C->HardwareGpuDevice);

	// output
	SetDlgItemTextW(Window, ID_OUTPUT_FOLDER,  C->OutputFolder);
	Config__ShowLogFolder(Window, ID_LOG_FOLDER, FALSE, C->LogFolder);
	Config__ShowLogFolder(Window, ID_PM_LOG_FOLDER, TRUE, C->PresentMonLogFolder);
	SendDlgItemMessageW(Window, ID_RECORDING_NAME, EM_LIMITTEXT, _countof(C->RecordingName) - 1, 0);
	SetDlgItemTextW(Window, ID_RECORDING_NAME, C->RecordingName);
	CheckDlgButton(Window, ID_WINDOW_NAME,     C->WindowNameInFile);
	CheckDlgButton(Window, ID_RUN_AT_STARTUP,  C->RunAtStartup);
	CheckDlgButton(Window, ID_FRAGMENTED_MP4,  C->FragmentedOutput);
	CheckDlgButton(Window, ID_LIMIT_LENGTH,    C->EnableLimitLength);
	CheckDlgButton(Window, ID_LIMIT_SIZE,      C->EnableLimitSize);
	SetDlgItemInt(Window, ID_LIMIT_LENGTH + 1, C->LimitLength, FALSE);
	Config__SetDlgDouble(Window, ID_LIMIT_SIZE + 1, C->LimitSize);

	// video
	CheckDlgButton(Window, ID_VIDEO_GAMMA_RESIZE,     C->GammaCorrectResize);
	CheckDlgButton(Window, ID_VIDEO_IMPROVED_CONVERT, C->ImprovedColorConversion);
	gDlgFitSmooth = C->FitPreferSmooth;
	SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_SETCURSEL, C->VideoCodec, 0);
	Config__SelectVideoProfile(Window, C->VideoCodec, C->VideoProfile);
	SetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH,     C->VideoMaxWidth,     FALSE);
	SetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT,    C->VideoMaxHeight,    FALSE);
	gDlgFpsConst = C->VideoMaxFramerate;
	gDlgFpsVfr = C->VideoMaxFramerateVfr;
	gDlgFpsSlot = C->VideoFpsMode == CONFIG_FPS_VARIABLE ? CONFIG_FPS_VARIABLE : CONFIG_FPS_CONSTANT;
	SendDlgItemMessageW(Window, ID_VIDEO_FPS_MODE, CB_SETCURSEL, gDlgFpsSlot, 0);
	SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, gDlgFpsSlot == CONFIG_FPS_VARIABLE ? gDlgFpsVfr : gDlgFpsConst, FALSE);
	{
		int Detected = Config__DetectPreset(C);
		SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_SETCURSEL, Detected >= 0 ? Detected : Config__RememberedPreset(), 0);
	}
	Config__UpdatePresetButtons(Window);
	SetDlgItemInt(Window, ID_VIDEO_BITRATE,       C->VideoBitrate,      FALSE);
	SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_SETCURSEL, Config__RateModeToIndex(C->VideoRateMode), 0);
	gDlgQualityValue = C->VideoQuality;
	gDlgQpValue = C->VideoQp;
	gDlgQualitySlot = C->VideoRateMode == CONFIG_RATE_QP ? CONFIG_RATE_QP : CONFIG_RATE_QUALITY;
	SetDlgItemInt(Window, ID_VIDEO_QUALITY,       gDlgQualitySlot == CONFIG_RATE_QP ? C->VideoQp : C->VideoQuality, FALSE);
	Config__UpdateRateModeControls(Window, C->VideoRateMode);

	// audio
	CheckDlgButton(Window, ID_AUDIO_CAPTURE, C->CaptureAudio);
	CheckDlgButton(Window, ID_AUDIO_APPLICATION_LOCAL, C->ApplicationLocalAudio);
	{
		int MicIndex = 0;
		if (C->MicEnabled)
		{
			MicIndex = 1;
			for (UINT i = 0; i < gMicDeviceCount; i++)
			{
				if (StrCmpW(gMicDevices[i].Id, C->MicDevice) == 0)
				{
					MicIndex = (int)i + 2;
					break;
				}
			}
		}
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_SETCURSEL, MicIndex, 0);
		SendDlgItemMessageW(Window, ID_AUDIO_MIC_MODE, CB_SETCURSEL, C->MicMode <= CONFIG_MIC_BOTH ? C->MicMode : CONFIG_MIC_MIX, 0);
		EnableWindow(GetDlgItem(Window, ID_AUDIO_MIC_MODE), MicIndex > 0);
	}
	SetDlgItemInt(Window, ID_MIC_VOLUME, C->MicVolume, FALSE);
	SetDlgItemInt(Window, ID_GAME_VOLUME, C->GameVolume, FALSE);
	Config__UpdateMicFxControls(Window);
	SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_SETCURSEL, C->AudioCodec, 0);
	SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_SETCURSEL, C->AudioChannels - 1, 0);
	WCHAR Text[64];
	StrFormat(Text, L"%u", C->AudioSamplerate);
	SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_SELECTSTRING, -1, (LPARAM)Text);

	if (C->AudioCodec == CONFIG_AUDIO_AAC)
	{
		StrFormat(Text, L"%u", C->AudioBitrate);
		SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_SELECTSTRING, -1, (LPARAM)Text);
	}
	else if (C->AudioCodec == CONFIG_AUDIO_FLAC)
	{
		SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_SETCURSEL, 0, 0);
	}

	// shortcuts
	Config__FormatKey(C->ShortcutMonitor, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_MONITOR, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_MONITOR), GWLP_USERDATA, C->ShortcutMonitor);
	Config__FormatKey(C->ShortcutWindow, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_WINDOW, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_WINDOW), GWLP_USERDATA, C->ShortcutWindow);
	Config__FormatKey(C->ShortcutRegion, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_REGION, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_REGION), GWLP_USERDATA, C->ShortcutRegion);
	Config__FormatKey(C->ShortcutWindowRegion, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_WINDOW_REGION, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_WINDOW_REGION), GWLP_USERDATA, C->ShortcutWindowRegion);
	Config__FormatKey(C->ShortcutPause, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_PAUSE, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_PAUSE), GWLP_USERDATA, C->ShortcutPause);
	Config__FormatKey(C->ShortcutMicMute, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_MIC_MUTE, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_MIC_MUTE), GWLP_USERDATA, C->ShortcutMicMute);

	Config__UpdateLimitControls(Window);
	gDlgLoading = FALSE;

	EnableWindow(GetDlgItem(Window, ID_MOUSE_CURSOR),              ScreenCapture_CanHideMouseCursor());
	EnableWindow(GetDlgItem(Window, ID_SHOW_RECORDING_BORDER),     ScreenCapture_CanHideRecordingBorder());
	EnableWindow(GetDlgItem(Window, ID_ROUNDED_CORNERS),           ScreenCapture_CanDisableRoundedCorners());
	EnableWindow(GetDlgItem(Window, ID_INCLUDE_SECONDARY_WINDOWS), ScreenCapture_CanIncludeSecondaryWindows());
	EnableWindow(GetDlgItem(Window, ID_AUDIO_APPLICATION_LOCAL),   AudioCapture_CanCaptureApplicationLocal());
}

void DisableHotKeys(void);
BOOL EnableHotKeys(void);

static LRESULT CALLBACK Config__ShortcutProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_GETDLGCODE)
	{
		return DLGC_WANTALLKEYS;
	}

	if (Message == WM_KEYDOWN || Message == WM_SYSKEYDOWN)
	{
		return TRUE;
	}

	if (Message == WM_KEYUP || Message == WM_SYSKEYUP)
	{
		if (WParam != VK_LCONTROL &&  WParam != VK_RCONTROL && WParam != VK_CONTROL &&
			WParam != VK_LSHIFT && WParam != VK_RSHIFT && WParam != VK_SHIFT &&
			WParam != VK_LMENU && WParam != VK_RMENU && WParam != VK_MENU &&
			WParam != VK_LWIN && WParam != VK_RWIN)
		{
			DWORD Shortcut;
			if (WParam == VK_ESCAPE)
			{
				Shortcut = GetWindowLongW(Window, GWLP_USERDATA);
			}
			else if (WParam == VK_BACK)
			{
				Shortcut = 0;
			}
			else
			{
				DWORD VirtualKey = (DWORD)WParam;
				DWORD Mods = 0
					| ((GetKeyState(VK_CONTROL) >> 15) ? MOD_CONTROL : 0)
					| ((GetKeyState(VK_LWIN) >> 15)    ? MOD_WIN     : 0)
					| ((GetKeyState(VK_RWIN) >> 15)    ? MOD_WIN     : 0)
					| ((GetKeyState(VK_MENU) >> 15)    ? MOD_ALT     : 0)
					| ((GetKeyState(VK_SHIFT) >> 15)   ? MOD_SHIFT   : 0);

				Shortcut = HOT_KEY(VirtualKey, Mods);
			}

			WCHAR Text[64];
			Config__FormatKey(Shortcut, Text);
			SetDlgItemTextW(gDialogWindow, gConfigShortcut.Control, Text);
			SetWindowLongW(Window, GWLP_USERDATA, Shortcut);

			SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)gConfigShortcut.WindowProc);
			gConfigShortcut.Control = 0;
			Config__ShortcutHookOff();
			EnableHotKeys();
			return FALSE;
		}
	}

	return gConfigShortcut.WindowProc(Window, Message, WParam, LParam);
}

//
// interface language: flag button and switching of all dialog texts
//

static void Config__FillRect(HDC Dc, int Left, int Top, int Right, int Bottom, COLORREF Color)
{
	RECT Rect = { Left, Top, Right, Bottom };
	SetDCBrushColor(Dc, Color);
	FillRect(Dc, &Rect, (HBRUSH)GetStockObject(DC_BRUSH));
}

// flag of current language, drawn with GDI so it does not depend on fonts (Windows has no flag emoji)
static void Config__DrawFlag(HDC Dc, const RECT* Item, DWORD Language)
{
	FillRect(Dc, Item, GetSysColorBrush(COLOR_BTNFACE));

	RECT Flag = *Item;
	SetDCBrushColor(Dc, RGB(80, 80, 80));
	FrameRect(Dc, &Flag, (HBRUSH)GetStockObject(DC_BRUSH));
	InflateRect(&Flag, -1, -1);

	int SavedDc = SaveDC(Dc);
	IntersectClipRect(Dc, Flag.left, Flag.top, Flag.right, Flag.bottom);

	int W = Flag.right - Flag.left;
	int H = Flag.bottom - Flag.top;

	if (Language == LANG_RU)
	{
		// white, blue, red
		Config__FillRect(Dc, Flag.left, Flag.top,             Flag.right, Flag.top + H / 3,     RGB(255, 255, 255));
		Config__FillRect(Dc, Flag.left, Flag.top + H / 3,     Flag.right, Flag.top + 2 * H / 3, RGB(0, 57, 166));
		Config__FillRect(Dc, Flag.left, Flag.top + 2 * H / 3, Flag.right, Flag.bottom,          RGB(213, 43, 30));
	}
	else
	{
		// union jack
		const COLORREF Blue  = RGB(1, 33, 105);
		const COLORREF White = RGB(255, 255, 255);
		const COLORREF Red   = RGB(200, 16, 46);

		Config__FillRect(Dc, Flag.left, Flag.top, Flag.right, Flag.bottom, Blue);

		// diagonals, ends go outside of flag and get clipped
		HPEN PenWhite = CreatePen(PS_SOLID, max(2, H / 5), White);
		HPEN PenRed   = CreatePen(PS_SOLID, max(1, H / 10), Red);
		HGDIOBJ OldPen = SelectObject(Dc, PenWhite);
		for (int i = 0; i < 2; i++)
		{
			if (i == 1)
			{
				SelectObject(Dc, PenRed);
			}
			MoveToEx(Dc, Flag.left - 2, Flag.top - 2, NULL);
			LineTo(Dc, Flag.right + 2, Flag.bottom + 2);
			MoveToEx(Dc, Flag.right + 2, Flag.top - 2, NULL);
			LineTo(Dc, Flag.left - 2, Flag.bottom + 2);
		}
		SelectObject(Dc, OldPen);
		DeleteObject(PenWhite);
		DeleteObject(PenRed);

		// crosses
		int Cx = Flag.left + W / 2;
		int Cy = Flag.top + H / 2;
		int WhiteHalf = max(2, H / 6);
		int RedHalf   = max(1, H / 10);
		Config__FillRect(Dc, Cx - WhiteHalf, Flag.top, Cx + WhiteHalf, Flag.bottom, White);
		Config__FillRect(Dc, Flag.left, Cy - WhiteHalf, Flag.right, Cy + WhiteHalf, White);
		Config__FillRect(Dc, Cx - RedHalf, Flag.top, Cx + RedHalf, Flag.bottom, Red);
		Config__FillRect(Dc, Flag.left, Cy - RedHalf, Flag.right, Cy + RedHalf, Red);
	}

	RestoreDC(Dc, SavedDc);

}

typedef struct
{
	WORD Id;
	LPCWSTR En;
	LPCWSTR Ru;
}
Config__Text;

// all static texts of dialog, labels have id of their control + 1000, group boxes have ID_GROUP_BASE + index
static const Config__Text gTexts[] =
{
	{ ID_OK,                       L"OK",                          L"OK" },
	{ ID_CANCEL,                   L"Cancel",                      L"Отмена" },
	{ ID_DEFAULTS,                 L"Defaults",                    L"Сброс" },

	{ ID_GROUP_BASE + 0,           L"Capture",                     L"Захват" },
	{ ID_GROUP_BASE + 1,           L"&Output",                     L"&Вывод" },
	{ ID_GROUP_BASE + 2,           L"&Video",                      L"В&идео" },
	{ ID_GROUP_BASE + 3,           L"&Audio",                      L"&Аудио" },
	{ ID_GROUP_BASE + 4,           L"Shor&tcuts",                  L"&Горячие клавиши" },

	// capture
	{ ID_MOUSE_CURSOR,              L"&Mouse Cursor",                L"Курсор &мыши" },
	{ ID_ONLY_CLIENT_AREA,          L"Only &Client Area",            L"Только &содержимое окна" },
	{ ID_SHOW_RECORDING_BORDER,     L"Recording &Border",            L"&Рамка записи" },
	{ ID_SHOW_TIMER,                L"Recording Timer",              L"Таймер записи" },
	{ ID_SHOW_TIMER_CLOCK,          L"+ Clock",                      L"+ Часы" },
	{ ID_SHOW_TIMER_SIZE,           L"+ Size",                       L"+ Размер" },
	{ ID_RECORD_TIMER,              L"Record Timer in Video",        L"Таймер в видео" },
	{ ID_VIDEO_LOG_RECORD,          L"Video Log Record",             L"Лог видео" },
	{ ID_PRESENTMON_RECORD,         L"PresentMon Record",            L"Запись PresentMon" },
	{ ID_OVERLAY,                   L"Overlay...",                   L"Оформление..." },
	{ ID_ROUNDED_CORNERS,           L"Keep &Rounded Window Corners", L"Скруглённые &углы окна" },
	{ ID_INCLUDE_SECONDARY_WINDOWS, L"Include Secondar&y Windows",   L"Всплывающие &окна" },
	{ ID_GPU_ENCODER + 1000,        L"&Encoder",                     L"&Энкодер" },

	// output
	{ ID_OUTPUT_FOLDER + 1000,     L"Video",                       L"Видео" },
	{ ID_LOG_FOLDER + 1000,        L"Logs",                        L"Логи" },
	{ ID_PM_LOG_FOLDER + 1000,     L"P-Mon",                       L"P-Mon" },
	{ ID_RECORDING_NAME + 1000,    L"Name",                        L"Имя" },
	{ ID_WINDOW_NAME,              L"&Window Name in File",         L"&Имя окна в файле" },
	{ ID_RUN_AT_STARTUP,           L"Run at Windows Start&up",     L"&Автозапуск с Windows" },
	{ ID_FRAGMENTED_MP4,           L"Fragmented MP&4 (crash safe)", L"Фрагментир. MP&4 (от сбоев)" },
	{ ID_LIMIT_LENGTH,             L"Limit &Length (seconds)",     L"Лимит &длины (сек)" },
	{ ID_LIMIT_SIZE,               L"Limit &Size (MB)",            L"Лимит ра&змера (МБ)" },

	// video
	{ ID_VIDEO_GAMMA_RESIZE,       L"&Gamma Correct Resize",       L"&Гамма-коррекция масштаба" },
	{ ID_VIDEO_IMPROVED_CONVERT,   L"&Improved Color Conversion",  L"Улучшенная ко&нверсия цвета" },
	{ ID_VIDEO_CODEC + 1000,       L"Codec",                       L"Кодек" },
	{ ID_VIDEO_PROFILE + 1000,     L"Profile",                     L"Профиль" },
	{ ID_VIDEO_MAX_WIDTH + 1000,   L"Max &Width",                  L"Макс. &ширина" },
	{ ID_VIDEO_MAX_HEIGHT + 1000,  L"Max &Height",                 L"Макс. &высота" },
	{ ID_VIDEO_PRESET + 1000,      L"Preset",                      L"Пресет" },
	{ ID_VIDEO_FPS_MODE + 1000,    L"Framerate",                   L"Частота кадров" },
	{ ID_VIDEO_MAX_FRAMERATE + 1000, L"Max &Framerate",            L"Макс. &кадров/с" },
	{ ID_VIDEO_RATE_MODE + 1000,   L"Rate Control",                L"Контроль битрейта" },
	{ ID_VIDEO_BITRATE + 1000,     L"Bitrate (kbit/s)",            L"Битрейт (кбит/с)" },
	{ ID_VIDEO_QUALITY + 1000,     L"Quality (0-100)",             L"Качество (0-100)" }, // QP mode is handled separately

	// audio
	{ ID_AUDIO_CAPTURE,            L"Capture Au&dio",              L"&Запись звука" },
	{ ID_AUDIO_APPLICATION_LOCAL,  L"Applicatio&n Local Audio",    L"Звук только &приложения" },
	{ ID_AUDIO_MIC + 1000,         L"Mic",                         L"Микр." },
	{ ID_AUDIO_MIC_MODE + 1000,    L"Mode",                        L"Режим" },
	{ ID_AUDIO_CODEC + 1000,       L"Codec",                       L"Кодек" },
	{ ID_AUDIO_CHANNELS + 1000,    L"Channels",                    L"Каналы" },
	{ ID_AUDIO_SAMPLERATE + 1000,  L"Samplerate",                  L"Частота" },
	{ ID_AUDIO_BITRATE + 1000,     L"Bitrate (kbit/s)",            L"Битрейт (кбит/с)" },

	// volume
	{ ID_MIC_VOLUME + 1000,         L"Mic (0-400%)",                L"Микрофон (0-400%)" },
	{ ID_GAME_VOLUME + 1000,        L"Game (0-100%)",               L"Игра (0-100%)" },

	// shortcuts
	{ ID_SHORTCUT_MONITOR + 1000,  L"Capture Monitor",             L"Запись экрана" },
	{ ID_SHORTCUT_WINDOW + 1000,   L"Capture Window",              L"Запись окна" },
	{ ID_SHORTCUT_REGION + 1000,   L"Capture Region",              L"Запись области" },
	{ ID_SHORTCUT_WINDOW_REGION + 1000, L"Window Region",           L"Область окна" },
	{ ID_SHORTCUT_PAUSE + 1000,    L"Pause / Resume",               L"Пауза / далее" },
	{ ID_SHORTCUT_MIC_MUTE + 1000, L"Mute Microphone",              L"Мут микрофона" },
};

// static texts, used when dialog is created and when language changes
static void Config__ApplyTexts(HWND Window)
{
	for (size_t i = 0; i < _countof(gTexts); i++)
	{
		SetDlgItemTextW(Window, gTexts[i].Id, TR(gTexts[i].En, gTexts[i].Ru));
	}

	// test button changes caption while the test is running
	SetDlgItemTextW(Window, ID_MIC_TEST, gMicTest.Active ? TR(L"Stop", L"Стоп") : TR(L"Test", L"Тест"));

	// this label is shared by Quality and constant QP modes
	if (gDlgQualitySlot == CONFIG_RATE_QP)
	{
		SetDlgItemTextW(Window, ID_VIDEO_QUALITY + 1000, L"QP (0-51)");
	}
}

// replaces all items of combobox, keeps selection
static void Config__RefillCombo(HWND Window, int Id, const LPCWSTR* Items)
{
	LRESULT Selected = SendDlgItemMessageW(Window, Id, CB_GETCURSEL, 0, 0);
	SendDlgItemMessageW(Window, Id, CB_RESETCONTENT, 0, 0);
	for (; *Items; Items++)
	{
		SendDlgItemMessageW(Window, Id, CB_ADDSTRING, 0, (LPARAM)*Items);
	}
	SendDlgItemMessageW(Window, Id, CB_SETCURSEL, Selected, 0);
}

// comboboxes with fixed list of translated items
static void Config__RefillSimpleCombos(HWND Window)
{
	const LPCWSTR RateModes[] =
	{
		TR(L"Bitrate", L"Битрейт"), TR(L"Quality", L"Качество"), TR(L"Constant QP", L"Постоянный QP"), NULL
	};
	const LPCWSTR MicModes[] = { TR(L"Mix into video", L"Микшировать в видео"), TR(L"Separate file", L"Отдельный файл"), TR(L"Both", L"Оба"), NULL };

	const LPCWSTR FpsModes[] = { TR(L"Constant", L"Постоянная"), TR(L"Variable", L"Переменная"), NULL };

	Config__RefillCombo(Window, ID_VIDEO_RATE_MODE, RateModes);
	Config__RefillCombo(Window, ID_VIDEO_FPS_MODE, FpsModes);
	Config__FillPresetCombo(Window);
	{
		BOOL Integrated;
		DWORD Vendor, Device;
		BOOL Hardware = Config__EncHardware(Window);
		Config__EncGpuGet(Window, &Integrated, &Vendor, &Device);
		Config__EncGpuSet(Window, Hardware, Integrated, Vendor, Device);   // names of the first two items depend on the language
	}
	Config__RefillCombo(Window, ID_AUDIO_MIC_MODE, MicModes);
}

static void Config__CancelShortcutCapture(HWND Window)
{
	if (gConfigShortcut.Control)
	{
		SetWindowLongPtrW(GetDlgItem(Window, gConfigShortcut.Control), GWLP_WNDPROC, (LONG_PTR)gConfigShortcut.WindowProc);
		gConfigShortcut.Control = 0;
		Config__ShortcutHookOff();
		EnableHotKeys();
	}
}

// called after gLanguage is changed while dialog is open
static void Config__ApplyLanguage(HWND Window)
{
	Config__CancelShortcutCapture(Window);
	Config__ApplyTexts(Window);
	Config__RefillSimpleCombos(Window);

	// microphone list: first two items are translated, the rest are device names
	{
		LRESULT Selected = SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_GETCURSEL, 0, 0);
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_DELETESTRING, 0, 0);
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_INSERTSTRING, 0, (LPARAM)TR(L"Off", L"Выкл"));
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_DELETESTRING, 1, 0);
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_INSERTSTRING, 1, (LPARAM)TR(L"Default device", L"По умолчанию"));
		SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_SETCURSEL, Selected, 0);
	}

	// profiles have "8-bit" / "10-bit" in names
	{
		DWORD Codec = (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_GETCURSEL, 0, 0);
		DWORD Profile = Config__GetSelectedVideoProfile(Window);
		Config__UpdateVideoProfiles(Window, Codec);
		Config__SelectVideoProfile(Window, Codec, Profile);
	}

	// FLAC has only "auto" in bitrate list
	if (SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_GETCURSEL, 0, 0) == CONFIG_AUDIO_FLAC)
	{
		Config__UpdateAudioBitrate(Window, CONFIG_AUDIO_FLAC, 0);
	}

	// "[none]" in shortcuts
	static const WORD ShortcutIds[] = { ID_SHORTCUT_MONITOR, ID_SHORTCUT_WINDOW, ID_SHORTCUT_REGION, ID_SHORTCUT_WINDOW_REGION, ID_SHORTCUT_PAUSE, ID_SHORTCUT_MIC_MUTE };
	for (size_t i = 0; i < _countof(ShortcutIds); i++)
	{
		WCHAR Text[64];
		Config__FormatKey(GetWindowLongW(GetDlgItem(Window, ShortcutIds[i]), GWLP_USERDATA), Text);
		SetDlgItemTextW(Window, ShortcutIds[i], Text);
	}

	InvalidateRect(GetDlgItem(Window, ID_LANGUAGE), NULL, TRUE);
}

//
// hover hints for settings dialog
//

typedef struct
{
	WORD Id;        // control id, hint is shown for the control and for its label (Id + 1000)
	LPCWSTR En;
	LPCWSTR Ru;
}
Config__Hint;

// shown instead of the Quality hint when Rate Control is "Constant QP", both use the same edit control
static const WCHAR gHintQpEn[] =
	L"Quantization parameter, 0-51. LOWER = better quality and bigger file.\n"
	L"Every frame gets the same quantizer, so quality is constant and the bitrate follows scene complexity: "
	L"fast camera movement and detailed textures cost many more bits than a still picture.\n"
	L"Example (one Intel iGPU, 1080p60, fast camera movement in Minecraft):\n"
	L"QP 16 = ~46 Mbit/s, 20 = ~26, 26 = ~14, 30 = ~11, 34 = ~6.5.\n"
	L"Your GPU and scene will differ. Ignored by the software encoder.";

static const WCHAR gHintQpRu[] =
	L"Параметр квантования, 0-51. ЧЕМ МЕНЬШЕ = тем лучше качество и больше файл.\n"
	L"Каждый кадр получает один и тот же квантизатор, поэтому качество постоянно, а битрейт следует за сложностью сцены: "
	L"быстрое движение камеры и детальные текстуры стоят намного больше бит, чем статичная картинка.\n"
	L"Пример (одна встроенная графика Intel, 1080p60, быстрое движение камеры в Minecraft):\n"
	L"QP 16 = ~46 Мбит/с, 20 = ~26, 26 = ~14, 30 = ~11, 34 = ~6.5.\n"
	L"У вашей видеокарты и сцены будет иначе. Программным энкодером игнорируется.";

static const Config__Hint gHints[] =
{
	{ ID_LOAD_INI,
		L"Load all settings from an .ini file (for example a copy of wcap-x64.ini) into this window. Nothing is saved until you press OK; Cancel throws the loaded values away. "
		L"Settings without a control here (TimerPresentMode, TimerNoHide, ...) are loaded too and applied with OK. "
		L"Your own presets, the interface language and the autostart entry are not taken from the file.",
		L"Загрузить в это окно все настройки из .ini-файла (например, копии wcap-x64.ini). Ничего не сохраняется, пока вы не нажмёте OK; Отмена отбрасывает загруженное. "
		L"Настройки без элемента в этом окне (TimerPresentMode, TimerNoHide, ...) тоже загружаются и применяются по OK. "
		L"Свои пресеты, язык интерфейса и автозапуск из файла не берутся." },

	{ ID_VIDEO_LOG_RECORD,
		L"Write a log file for every recording into the video logs folder (Documents\\wcap\\Video Logs by default).",
		L"Писать лог-файл каждой записи в папку логов." },

	{ ID_SOURCE_FOLDER,
		L"Open the folder of the running program.",
		L"Открыть папку запущенной программы." },

	{ CONFIG_FOLDER_OPEN_ID(ID_OUTPUT_FOLDER),
		L"Open the video folder in Explorer. A missing folder is created first.",
		L"Открыть папку видео в проводнике. Если папки нет, она будет создана." },

	{ CONFIG_FOLDER_OPEN_ID(ID_LOG_FOLDER),
		L"Open the folder of the logs in Explorer. The default folder (\"Logs\" next to wcap.exe) is created if missing.",
		L"Открыть папку логов в проводнике. Папка по умолчанию (\"Logs\" рядом с wcap.exe) создаётся, если её нет." },

	{ CONFIG_FOLDER_OPEN_ID(ID_PM_LOG_FOLDER),
		L"Open the folder of the PresentMon files in Explorer. The default folder (\"PresentMon\\Logs\" next to wcap.exe) is created if missing.",
		L"Открыть папку файлов PresentMon в проводнике. Папка по умолчанию (\"PresentMon\\Logs\" рядом с wcap.exe) создаётся, если её нет." },

	// Volume
	{ ID_MIC_VOLUME,
		L"Microphone volume. ALLOWED RANGE: 0-400%. 400% is the hard maximum, not an example: a bigger number is changed to 400 automatically. Default 100%.\n"
		L"100% = unchanged. 200% = twice as loud (+6 dB), 400% = four times (+12 dB).\n"
		L"Applies to the microphone in the video and in the separate wav file, so both sound the same. "
		L"Peaks are rounded off softly, so a high value does not cause harsh clipping. "
		L"Use Test to hear it and watch the level: speech should reach about two thirds of the meter.",
		L"Громкость микрофона. ДОПУСТИМЫЙ ДИАПАЗОН: 0-400%. 400% - жёсткий максимум, а не пример: большее число автоматически заменяется на 400. По умолчанию 100%.\n"
		L"100% = без изменений. 200% = вдвое громче (+6 дБ), 400% = вчетверо (+12 дБ).\n"
		L"Действует и на микрофон в видео, и на отдельный wav-файл, поэтому звучат они одинаково. "
		L"Пики мягко скругляются, поэтому большое значение не даёт резкого клиппинга. "
		L"Кнопкой Тест можно услышать результат и увидеть уровень: речь должна доходить примерно до двух третей шкалы." },
	{ ID_GAME_VOLUME,
		L"Game volume: how loud the recorded system / game sound is in the video. ALLOWED RANGE: 0-100% (hard limits, a bigger number is changed to 100). Default 100% = unchanged.\n"
		L"Lower it when the game is much louder than your voice (action games: shots, explosions, music): "
		L"for example 40% makes the game sound 8 dB quieter, 25% about 12 dB, 0% = no game sound at all.\n"
		L"It changes only the recording, the sound you hear while playing stays as it is. The microphone is not affected, "
		L"use the microphone volume for it. Has no effect when only the microphone is recorded.",
		L"Громкость игры: насколько громким будет записанный системный звук / звук игры в видео. ДОПУСТИМЫЙ ДИАПАЗОН: 0-100% (жёсткие границы, большее число заменяется на 100). По умолчанию 100% = без изменений.\n"
		L"Уменьшайте, когда игра намного громче голоса (экшен: выстрелы, взрывы, музыка): "
		L"например, 40% делает игру тише на 8 дБ, 25% - примерно на 12 дБ, 0% - звука игры в записи совсем нет.\n"
		L"Меняется только запись, звук, который вы слышите во время игры, остаётся прежним. Микрофон не затрагивается, "
		L"для него есть громкость микрофона. Не действует, если пишется только микрофон." },
	{ ID_MIC_TEST,
		L"Test: plays your microphone to the default output device with the current volume, "
		L"and the bar shows the level. Press again to stop.\n"
		L"Use HEADPHONES, otherwise speakers feed back into the microphone and squeal. "
		L"There is a short delay in what you hear, this is normal and does not affect recordings.",
		L"Тест: воспроизводит ваш микрофон на устройство вывода по умолчанию с текущей громкостью, "
		L"а полоска показывает уровень. Нажмите ещё раз, чтобы остановить.\n"
		L"Используйте НАУШНИКИ, иначе колонки попадут в микрофон и будут свистеть. "
		L"Звук слышен с небольшой задержкой, это нормально и на записи не влияет." },
	{ ID_MIC_METER,
		L"Microphone level after volume, from -60 dB (left) to 0 dB (right). Active only during the test.",
		L"Уровень микрофона после громкости, от -60 дБ (слева) до 0 дБ (справа). Работает только во время теста." },

	// Shortcuts
	{ ID_SHORTCUT_MONITOR,
		L"Click, then press the new key combination. [Esc] cancels, [Backspace] disables the shortcut.",
		L"Нажмите, затем введите новое сочетание клавиш. [Esc] - отмена, [Backspace] - отключить сочетание." },
	{ ID_SHORTCUT_WINDOW,
		L"Click, then press the new key combination. [Esc] cancels, [Backspace] disables the shortcut.",
		L"Нажмите, затем введите новое сочетание клавиш. [Esc] - отмена, [Backspace] - отключить сочетание." },
	{ ID_SHORTCUT_REGION,
		L"Click, then press the new key combination. [Esc] cancels, [Backspace] disables the shortcut.",
		L"Нажмите, затем введите новое сочетание клавиш. [Esc] - отмена, [Backspace] - отключить сочетание." },
	{ ID_SHORTCUT_WINDOW_REGION,
		L"Record only a selected area of the foreground window (for example the game picture without the rest of the screen). Select the area like for Capture Region; only this window is recorded, other windows on top of it do not get into the video, and the area follows the window when it moves. Click, then press the new key combination. [Esc] cancels, [Backspace] disables the shortcut.",
		L"Запись только выбранной области активного окна (например, картинка игры без остального экрана). Область выбирается как для записи области; пишется только это окно, другие окна поверх него не попадут в видео, а область следует за окном при перемещении. Нажмите, затем введите новое сочетание клавиш. [Esc] - отмена, [Backspace] - отключить сочетание." },
	{ ID_SHORTCUT_PAUSE,
		L"Pause / resume of a running recording. Works only while recording (the other shortcuts stop it). Everything that happens during the pause is cut out: the video continues right after the last frame before the pause, and the sound stays in sync. The timer shows PAUSED and does not count the pause. Click, then press the new key combination. [Esc] cancels, [Backspace] disables the shortcut.",
		L"Пауза / продолжение идущей записи. Работает только во время записи (остальные сочетания её останавливают). Всё, что происходит во время паузы, вырезается: видео продолжается сразу после последнего кадра до паузы, звук остаётся синхронным. Таймер показывает ПАУЗА и не считает время паузы. Нажмите, затем введите новое сочетание клавиш. [Esc] - отмена, [Backspace] - отключить сочетание." },

	{ ID_SHORTCUT_MIC_MUTE,
		L"Mute / unmute the microphone in a running recording. Works only while recording, and only when the microphone is recorded (mixed into the video or saved to a separate file). While muted the microphone track is silent, the timer shows MIC OFF; a new recording always starts with the microphone on. Click, then press the new key combination. [Esc] cancels, [Backspace] disables the shortcut (it is disabled by default).",
		L"Выключить / включить микрофон во время записи. Работает только во время записи и только если микрофон записывается (вмешан в видео или пишется в отдельный файл). Пока микрофон выключен, его дорожка тихая, таймер показывает MIC OFF; новая запись всегда начинается с включённым микрофоном. Нажмите, затем введите новое сочетание клавиш. [Esc] - отмена, [Backspace] - отключить сочетание (по умолчанию отключено)." },

	// Interface
	{ ID_THEME,
		L"Light / dark theme of this window. Saved with OK.",
		L"Светлая / тёмная тема этого окна. Сохраняется кнопкой OK." },
	{ ID_LANGUAGE,
		L"Language / Язык\n"
		L"Click the flag to switch the whole program between English and Russian: "
		L"settings, tray menu, notifications and hints. Saved with OK.",
		L"Language / Язык\n"
		L"Нажмите на флаг, чтобы переключить всю программу между английским и русским: "
		L"настройки, меню в трее, уведомления и подсказки. Сохраняется кнопкой OK." },

	// Capture
	{ ID_MOUSE_CURSOR,
		L"Show the mouse cursor in the recording.\n"
		L"Hiding the cursor needs Windows 10 version 2004 (20H1) or newer.",
		L"Показывать курсор мыши в записи.\n"
		L"Чтобы скрыть курсор, нужна Windows 10 версии 2004 (20H1) или новее." },

	{ ID_ONLY_CLIENT_AREA,
		L"Window capture only.\n"
		L"On: record just the window content, without title bar and borders.\n"
		L"Off: record the whole window including its frame.\n"
		L"Video size is fixed by the window size at the moment recording starts.",
		L"Только для записи окна.\n"
		L"Вкл: записывается только содержимое окна, без заголовка и рамок.\n"
		L"Выкл: записывается всё окно целиком, вместе с рамкой.\n"
		L"Размер видео фиксируется по размеру окна в момент начала записи." },

	{ ID_SHOW_TIMER,
		L"Show a small timer in the top left corner of the recorded area while recording. This timer on the screen is never part of the video "
		L"(it is hidden from capture like the border; if Windows cannot hide it for monitor or region capture, the timer is not shown). "
		L"To put the timer into the video, use \"Record Timer in Video\".\n"
		L"With a length limit: time passed / limit. Otherwise: time passed.\n"
		L"The timer is a separate window over the game. Alone (the text changes once per second) it had almost no effect on FPS in tests, "
		L"but in fullscreen games any extra window can cause rare micro-stutters. If you notice them, turn the timer off or make updates rarer in Overlay....",
		L"Показывать маленький таймер в левом верхнем углу записываемой области во время записи. Этот таймер на экране никогда не попадает "
		L"в видео (скрыт от захвата так же, как рамка; если Windows не может его скрыть при записи монитора или области, таймер не показывается). "
		L"Чтобы таймер был в самом видео, включи \"Таймер в видео\".\n"
		L"При лимите длины: прошедшее время / лимит. Иначе: прошедшее время.\n"
		L"Таймер это отдельное окно поверх игры. Сам по себе (текст меняется раз в секунду) он почти не влиял на FPS в тестах, "
		L"но в полноэкранных играх любое лишнее окно может изредка давать микролаги. Если заметишь их, выключи таймер или сделай обновление реже в окне Оформление...." },

	{ ID_SHOW_TIMER_SIZE,
		L"Show how much of the file is already recorded, in MB, in the timer (on the screen and in the video).\n"
		L"With a size limit: file size / limit. Otherwise just the current file size.\n"
		L"The size is the file written so far, at the end the file may get slightly larger because of data that is still being written.\n"
		L"The size grows all the time, so the timer window is redrawn as often as set in Overlay.... That is the most expensive part of the timer: "
		L"in tests FPS dips and micro-stutters in fullscreen games came from it, and they were noticeably rarer when the video is encoded by the integrated GPU "
		L"(see Encoder) than by the discrete one. If you see dips, set the update period in Overlay... to 1000 ms.",
		L"Показывать в таймере, сколько файла уже записано, в МБ (на экране и в видео).\n"
		L"При лимите размера: размер файла / лимит. Иначе просто текущий размер файла.\n"
		L"Это размер уже записанной части, в конце файл может стать чуть больше из-за данных, которые ещё дописываются.\n"
		L"Размер растёт постоянно, поэтому окно таймера перерисовывается так часто, как задано в окне Оформление.... Это самая затратная часть таймера: "
		L"просадки FPS и микролаги в полноэкранных играх в тестах были именно от неё, причём при кодировании встроенной видеокартой "
		L"(см. Энкодер) заметно реже, чем дискретной. Если видишь просадки, поставь период обновления в Оформлении... 1000 мс.",
	},

	{ ID_OVERLAY,
		L"Opens the look of the recording border and of the timer: color and opacity (transparency) of the border, its width, "
		L"and the colors of the timer text, of the text when time is over or recording is paused, and of the timer background. "
		L"The timer colors are used both on the screen and in the video. The preview shows the result.\n"
		L"Also sets how often the timer window is redrawn, 25-2000 ms (default 500). Less often = less load on the game. "
		L"500-1000 ms is safe; with + Size in fullscreen games 1000 ms is the safest. Very short periods are for tests: they can cause micro-stutters.\n"
		L"Timer GPU: the graphics card that draws the timer window on screen. It is separate from the GPU of the encoder. "
		L"If the game runs on the same card as the timer, micro-stutters are the most likely, so pick the other card (usually the integrated one).",
		L"Открывает оформление рамки записи и таймера: цвет и непрозрачность (прозрачность) рамки, её толщину, "
		L"а также цвета текста таймера, текста когда время вышло или идёт пауза, и фона таймера. "
		L"Цвета таймера действуют и на экране, и в видео. В окне есть предпросмотр.\n"
		L"Также задаёт, как часто перерисовывается окно таймера, 25-2000 мс (по умолчанию 500). Реже = меньше нагрузка на игру. "
		L"500-1000 мс безопасно; с «+ Размер» в полноэкранных играх надёжнее всего 1000 мс. Очень короткие периоды нужны для проверок: они могут давать микролаги.\n"
		L"GPU таймера: видеокарта, которая рисует окно таймера на экране. Она не связана с видеокартой энкодера. "
		L"Если игра работает на той же карте, что и таймер, микрофризы наиболее вероятны, поэтому выберите другую карту (обычно встроенную)." },

	{ ID_SHOW_TIMER_CLOCK,
		L"Show the current time of your computer (your time zone) in small text above the timer, on the screen and in the video.",
		L"Показывать над таймером мелким шрифтом текущее время компьютера (ваш часовой пояс), на экране и в видео." },
	{ ID_RECORD_TIMER,
		L"Draw the recording timer into the video itself, in the top left corner. Works for window, monitor and region capture, "
		L"and does not depend on \"Recording Timer\": you can show the timer on the screen, record it, both, or neither.\n"
		L"The text is the same as on the screen (time passed; with limits also the limit and file size), "
		L"but the time is taken from the video itself, so it always matches the video. Paused time is not counted.\n"
		L"The timer is drawn on a dark box after the video is resized, so its size follows the video resolution. "
		L"It covers a small part of the picture and cannot be removed from the file afterwards.",
		L"Рисовать таймер записи прямо в видео, в левом верхнем углу. Работает для записи окна, монитора и области "
		L"и не зависит от \"Таймер записи\": можно показывать таймер на экране, записывать его в видео, и то и другое, или ничего.\n"
		L"Текст тот же, что на экране (прошедшее время; при лимите длины или режиме Под размер ещё лимит, плановое время и размер файла), "
		L"но время берётся из самого видео, поэтому всегда совпадает с ним. Время паузы не считается.\n"
		L"Таймер рисуется на тёмной плашке после изменения размера видео, поэтому его размер зависит от разрешения видео. "
		L"Он закрывает небольшую часть картинки, и убрать его из готового файла уже нельзя." },

	{ ID_SHOW_RECORDING_BORDER,
		L"Draw a red semi-transparent border around the recorded window or region while recording, "
		L"so you can see that recording is active. The border is not part of the video.\n"
		L"Off: no border.\n"
		L"If Windows cannot hide its own yellow recording border (needs Windows 11), that one is shown instead.",
		L"Рисовать красную полупрозрачную рамку вокруг записываемого окна или области, пока идёт запись, "
		L"чтобы было видно, что запись активна. Рамка не попадает в видео.\n"
		L"Выкл: без рамки.\n"
		L"Если Windows не может скрыть собственную жёлтую рамку записи (это возможно только в Windows 11), будет показана она." },

	{ ID_ROUNDED_CORNERS,
		L"Windows 11, window capture only.\n"
		L"Off: window corners are made square while recording (restored afterwards), "
		L"so the video has no transparent or black corners.\n"
		L"On: keep the original rounded corners.",
		L"Windows 11, только запись окна.\n"
		L"Выкл: на время записи углы окна становятся прямыми (потом возвращаются), "
		L"чтобы в видео не было прозрачных или чёрных уголков.\n"
		L"Вкл: оставить исходные скруглённые углы." },

	{ ID_LOG_FOLDER,
		L"Folder of the log of every recording (what Wcap Enhanced did, encoder and timer diagnostics). Default: \"Logs\" next to wcap.exe. "
		L"Only the last folder of the path is created, the folder above it must exist; if the folder cannot be used, the default one is taken.",
		L"Папка лога каждой записи (что делал Wcap Enhanced, диагностика энкодера и таймера). По умолчанию: \"Logs\" рядом с wcap.exe. "
		L"Создаётся только последняя папка пути, вышестоящая должна существовать; если папка недоступна, берётся папка по умолчанию." },

	{ ID_PM_LOG_FOLDER,
		L"Folder of the PresentMon files (CSV and console text) of every recording. Default: \"PresentMon\\Logs\" next to wcap.exe. "
		L"If the folder cannot be created, PresentMon does not start for that recording (the reason is in the log).\n"
		L"Locked while PresentMon is not installed next to Wcap Enhanced: tick \"PresentMon Record\" to download it.",
		L"Папка файлов PresentMon (CSV и консольный текст) каждой записи. По умолчанию: \"PresentMon\\Logs\" рядом с wcap.exe. "
		L"Если папку создать нельзя, PresentMon для этой записи не запускается (причина записана в лог).\n"
		L"Заблокировано, пока PresentMon не установлен рядом с Wcap Enhanced: отметьте \"Запись PresentMon\", чтобы скачать его." },

	{ ID_WINDOW_NAME,
		L"When \"Name\" is empty, the file name starts with the title of the recorded window: <window>_<date time>.\n"
		L"Works when recording a window and an area of a window. Recording a monitor or an area of the screen gives only date and time.",
		L"Если поле «Имя» пустое, имя файла начинается с названия записываемого окна: <окно>_<дата время>.\n"
		L"Работает при записи окна и области окна. При записи монитора или области экрана в имени только дата и время." },
	{ ID_RECORDING_NAME,
		L"Start of the file name of every recording: <name>_<date time>, for example \"no_timer_20261219_041100\". Leave empty to use the title of the recorded window (date and time only when recording a monitor).\n"
		L"The video, the log (folder \"Logs\") and the PresentMon CSV all get the same name, so the files of one test are easy to find. "
		L"Characters that Windows does not allow in file names are removed.\n"
		L"The folders of the log and of the PresentMon files are the rows above (\"Logs\", \"P-Mon\").",
		L"Начало имени файлов каждой записи: <имя>_<дата время>, например \"без_таймера_20261219_041100\". Пусто: название записываемого окна (при записи монитора только дата и время).\n"
		L"Видео, лог (папка \"Logs\") и CSV PresentMon получают одно и то же имя, так что файлы одного теста легко найти. "
		L"Символы, которые Windows не разрешает в именах файлов, удаляются.\n"
		L"Папки лога и файлов PresentMon - в строках выше (\"Логи\", \"P-Mon\")." },

	{ ID_PRESENTMON_RECORD,
		L"Run PresentMon together with the recording and save its CSV (frame time of the game: when every frame was presented) in the folder \"PresentMon\\Logs\" next to wcap.exe, "
		L"with the same name as the video. It starts after the recording starts and stops when it stops.\n"
		L"The game window is measured for window capture; for monitor and region capture it is the program that was in the foreground at the start.\n"
		L"If PresentMon is not found next to Wcap Enhanced, Wcap Enhanced offers to download it from GitHub.\n"
		L"PresentMon needs Wcap Enhanced run as administrator (or your user in the \"Performance Log Users\" group).",
		L"Запускать PresentMon вместе с записью и сохранять его CSV (frametime игры: когда был показан каждый кадр) в папку \"PresentMon\\Logs\" рядом с wcap.exe "
		L"с тем же именем, что у видео. Запускается после начала записи и останавливается вместе с ней.\n"
		L"При записи окна измеряется это окно; при записи монитора и области - программа, которая была на переднем плане в момент старта.\n"
		L"Если PresentMon не найден рядом с Wcap Enhanced, Wcap Enhanced предложит скачать его с GitHub.\n"
		L"Для PresentMon нужен запуск Wcap Enhanced от администратора (или пользователь в группе \"Пользователи журнала производительности\")." },

	{ ID_INCLUDE_SECONDARY_WINDOWS,
		L"Windows 11 24H2 or newer, window capture only.\n"
		L"Also record popups and tool windows that overlap the main window, such as \"Open File\" dialogs.",
		L"Windows 11 24H2 или новее, только запись окна.\n"
		L"Также записывать всплывающие и служебные окна, которые перекрывают главное окно, например диалоги «Открыть файл»." },

	{ ID_GPU_ENCODER,
		L"What encodes the video. FPS figures are from tests on one laptop (NVIDIA + AMD), yours may differ.\n\n"
		L"Integrated graphics (iGPU), built into the processor: best choice for games. FPS loss close to zero, the game's card stays free. Quality depends on the maker.\n"
		L"Discrete card (dGPU), a separate graphics card: about 5% FPS on a game pause, 10-15 FPS in busy scenes. Newer cards often give a better picture.\n"
		L"CPU: works without GPU drivers, but took 30-40 FPS. H264 only, no Constant QP.\n\n"
		L"Auto: integrated first, then discrete, then CPU.",
		L"Чем кодировать видео. Цифры FPS из тестов на одном ноутбуке (NVIDIA + AMD), у вас они могут отличаться.\n\n"
		L"Встроенная графика (iGPU), та, что в процессоре: лучший выбор для игр. Потери FPS около нуля, видеокарта игры свободна. Качество зависит от производителя.\n"
		L"Дискретная видеокарта (dGPU), отдельная: около 5% FPS на паузе игры и 10-15 FPS в нагруженных сценах. Новые карты часто дают картинку лучше.\n"
		L"Процессор: не зависит от драйверов видеокарты, но отнимал 30-40 FPS. Только H264, без «Постоянного QP».\n\n"
		L"Авто: сначала встроенная, потом дискретная, потом процессор." },
	{ ID_FRAGMENTED_MP4,
		L"H264, H265 and AV1.\n"
		L"The file is written in small independent fragments, so if the app, the GPU driver or the PC crashes "
		L"(or the disk gets full) the partial recording still plays and does not need repairing.\n"
		L"Downside: the file is a bit larger and seeking is slower in some players.",
		L"H264, H265 и AV1.\n"
		L"Файл пишется небольшими независимыми фрагментами, поэтому если программа, драйвер видеокарты или ПК упадёт "
		L"(или закончится место на диске), недописанная запись всё равно воспроизведётся и её не придётся чинить.\n"
		L"Минус: файл немного больше, а перемотка в некоторых плеерах медленнее." },

	// Video
	{ ID_VIDEO_GAMMA_RESIZE,
		L"Only matters when the video is scaled down (Max Width / Max Height are smaller than the captured size). "
		L"Scaling is done in linear light instead of on raw sRGB values, which keeps small bright details "
		L"(text, highlights) from getting darker.\n"
		L"Costs a little more GPU time (not measurable on FPS in tests). No effect when no scaling happens.",
		L"Важно только когда видео уменьшается (Макс. ширина / Макс. высота меньше размера захвата). "
		L"Масштабирование выполняется в линейном свете, а не по «сырым» значениям sRGB, "
		L"из-за чего мелкие яркие детали (текст, блики) не темнеют.\n"
		L"Немного больше нагрузка на GPU (на FPS в тестах не заметна). Если масштабирования нет, ни на что не влияет." },

	{ ID_VIDEO_IMPROVED_CONVERT,
		L"Video stores color at quarter resolution (4:2:0), which can shift brightness on colored edges.\n"
		L"This option adjusts brightness so that, after the player restores the color, the result matches the "
		L"original picture more closely. Most visible on saturated colors and text; on gray textures the difference is small.\n"
		L"Costs one extra GPU pass (not measurable on FPS in tests).",
		L"Видео хранит цвет в четверти разрешения (4:2:0), из-за чего на цветных краях может сдвигаться яркость.\n"
		L"Эта опция подбирает яркость так, чтобы после восстановления цвета плеером результат был ближе "
		L"к исходной картинке. Заметнее всего на насыщенных цветах и тексте; на серых текстурах разница мала.\n"
		L"Требует один дополнительный проход на GPU (на FPS в тестах не заметно)." },

	{ ID_VIDEO_FPS_MODE,
		L"Constant: the video always has the same number of frames per second. When the screen does not change, the last frame is repeated "
		L"and encoded again every time. Works everywhere, best for editing.\n"
		L"Variable: frames are written only when the picture changes, up to the limit below. A really static screen costs almost nothing, "
		L"like in Xbox Game Bar. The length of the video does not change, sound stays in sync. "
		L"It does nothing while the game keeps drawing (gameplay, pause menus with animation), and some editors and old players handle it worse. "
		L"Not used when Record Timer in Video is on.\n"
		L"Every mode keeps its own limit value.",
		L"Постоянная: в видео всегда одинаковое число кадров в секунду. Если экран не меняется, последний кадр повторяется "
		L"и кодируется снова и снова. Работает везде, лучше всего для монтажа.\n"
		L"Переменная: кадры пишутся только когда картинка меняется, не чаще предела ниже. Действительно неподвижный экран почти ничего не стоит, "
		L"как в Xbox Game Bar. Длина видео не меняется, звук остаётся синхронным. "
		L"Ничего не меняет, пока игра продолжает рисовать (геймплей, меню паузы с анимацией), а некоторые редакторы и старые плееры работают с ней хуже. "
		L"Не используется при включённом «Таймер в видео».\n"
		L"У каждого режима своё значение предела." },

	{ ID_VIDEO_PRESET,
		L"Picks all video settings for a level in one click: GPU encoder (integrated GPU preferred), codec H264, profile, size, framerate mode and limit, "
		L"color options and audio bitrate. A preset gives values for all three rate control modes (bitrate, quality, QP) and keeps the mode you have chosen.\n"
		L"Low: 1280x720, 30 FPS variable, 6000 kbit/s (QP 26). Weak PC or small files, still clean picture.\n"
		L"Medium: 1920x1080, 60 FPS variable, 16000 kbit/s (QP 23).\n"
		L"High: 1920x1080, 60 FPS constant, 36000 kbit/s (QP 20), like Xbox Game Bar at high quality.\n"
		L"Very High: up to 3840x2160, 60 FPS constant, 60000 kbit/s (QP 18), High profile, all color options on.\n"
		L"Settings that match a preset show its name, otherwise the list stays empty. After choosing a preset any field can still be changed. "
		L"Buttons + and - on the left save your own preset and delete the selected one.",
		L"Выбирает все настройки видео для нужного уровня одним кликом: GPU-энкодер (предпочтительно встроенная видеокарта), кодек H264, профиль, размер, режим и предел частоты кадров, "
		L"параметры цвета и битрейт звука. Пресет задаёт значения для всех трёх режимов контроля битрейта (битрейт, качество, QP) и оставляет выбранный вами режим.\n"
		L"Низкий: 1280x720, 30 кадров/с переменная, 6000 кбит/с (QP 26). Слабый ПК или маленькие файлы, картинка всё равно чистая.\n"
		L"Средний: 1920x1080, 60 кадров/с переменная, 16000 кбит/с (QP 23).\n"
		L"Высокий: 1920x1080, 60 кадров/с постоянная, 36000 кбит/с (QP 20), как Xbox Game Bar при высоком качестве.\n"
		L"Очень высокий: до 3840x2160, 60 кадров/с постоянная, 60000 кбит/с (QP 18), профиль High, все параметры цвета включены.\n"
		L"Настройки, совпадающие с пресетом, показывают его название, иначе список пустой. После выбора пресета любое поле можно изменить. "
		L"Кнопки + и - слева сохраняют свой пресет и удаляют выбранный." },

	{ ID_VIDEO_PRESET + 1,
		L"Save the current video settings as your own preset. Asks for a name; the same name replaces the old preset. "
		L"Your preset remembers everything the built-in ones set, and also codec, GPU choice and rate control mode, so it restores exactly what you saved. "
		L"Presets are kept in the ini file (up to 16).",
		L"Сохранить текущие настройки видео как свой пресет. Спросит название; то же название заменит старый пресет. "
		L"Свой пресет запоминает всё, что задают встроенные, а ещё кодек, выбор видеокарты и режим контроля битрейта, поэтому восстанавливает ровно то, что вы сохранили. "
		L"Пресеты хранятся в ini-файле (до 16)." },

	{ ID_VIDEO_PRESET + 2,
		L"Delete the selected preset of your own. Built-in presets cannot be deleted.",
		L"Удалить выбранный свой пресет. Встроенные пресеты удалить нельзя." },

	{ ID_VIDEO_MAX_FRAMERATE,
		L"Upper limit of the video framerate. Constant and Variable framerate keep separate values (for example 60 constant and 50 variable). "
		L"Also tells Windows not to deliver more frames than needed, so when the game runs faster than the video (for example 144 FPS game and 60 FPS video) "
		L"the extra frames are not copied at all, which lowers the load on the game's GPU.",
		L"Верхний предел частоты кадров видео. У постоянной и переменной частоты свои значения (например 60 постоянная и 50 переменная). "
		L"Также говорит Windows не отдавать больше кадров, чем нужно, поэтому когда игра работает быстрее видео (например игра 144 FPS, видео 60 FPS), "
		L"лишние кадры вообще не копируются, и нагрузка на видеокарту игры ниже." },

	{ ID_VIDEO_CODEC,
		L"Video compression format: how the picture is packed into the file. "
		L"The difference is file size at the same quality, and what can play it.\n\n"
		L"H264 / AVC: the safe default. Plays everywhere (any PC, phone, browser, Discord, YouTube, video editors) "
		L"and every GPU can encode it. Biggest file of the three at the same quality. "
		L"The only one that supports Fragmented MP4.\n\n"
		L"H265 / HEVC: roughly 30-50% smaller file at the same quality (or better quality at the same size). "
		L"Supports 10-bit. Needs a GPU with an HEVC encoder; some players, browsers and editors cannot open it "
		L"without extra codecs.\n\n"
		L"AV1: the newest and most efficient, similar to or better than HEVC, royalty free. "
		L"Needs a recent GPU with an AV1 encoder (for example NVIDIA RTX 40+, AMD RX 7000+, Intel Arc) "
		L"and a modern player. Supports 10-bit.\n\n"
		L"Not sure? Leave H264.",
		L"Формат сжатия видео: как картинка упаковывается в файл. "
		L"Разница в размере файла при одинаковом качестве и в том, что сможет его воспроизвести.\n\n"
		L"H264 / AVC: безопасный вариант по умолчанию. Играет везде (любой ПК, телефон, браузер, Discord, YouTube, видеоредакторы), "
		L"кодировать умеет любая видеокарта. При том же качестве файл самый большой из трёх. "
		L"Только он поддерживает «Фрагментированный MP4».\n\n"
		L"H265 / HEVC: файл примерно на 30-50% меньше при том же качестве (или лучше качество при том же размере). "
		L"Поддерживает 10 бит. Нужна видеокарта с HEVC-энкодером; часть плееров, браузеров и редакторов "
		L"не откроет его без дополнительных кодеков.\n\n"
		L"AV1: самый новый и эффективный, не хуже HEVC, без лицензионных отчислений. "
		L"Нужна современная видеокарта с AV1-энкодером (например, NVIDIA RTX 40+, AMD RX 7000+, Intel Arc) "
		L"и современный плеер. Поддерживает 10 бит.\n\n"
		L"Не уверены? Оставьте H264." },

	{ ID_VIDEO_PROFILE,
		L"Profile is the set of codec features the encoder is allowed to use. "
		L"It mostly decides compatibility, not quality. The list depends on the selected Codec.\n\n"
		L"H264:\n"
		L"Base (Baseline): the simplest set, for very old or weak devices. Worst compression: bigger file for the same quality.\n"
		L"Main: middle ground, for older players and TVs.\n"
		L"High: best compression, supported by practically everything made in the last ~15 years. "
		L"Pick this unless you have a reason not to.\n\n"
		L"H265 and AV1:\n"
		L"Main (8-bit): standard 256 shades per color channel. Plays everywhere the codec itself is supported.\n"
		L"Main10 / Main (10-bit): 1024 shades per channel, less banding in smooth gradients (sky, fog, dark scenes), "
		L"often compresses a bit better. Needs a GPU and a player with 10-bit support; "
		L"if the video does not play or the colors look wrong, switch to 8-bit.",
		L"Профиль - это набор возможностей кодека, которые энкодеру разрешено использовать. "
		L"В основном он определяет совместимость, а не качество. Список зависит от выбранного кодека.\n\n"
		L"H264:\n"
		L"Base (Baseline): самый простой набор, для очень старых или слабых устройств. Худшее сжатие: файл больше при том же качестве.\n"
		L"Main: золотая середина, для старых плееров и телевизоров.\n"
		L"High: лучшее сжатие, поддерживается практически всем, что выпущено за последние ~15 лет. "
		L"Выбирайте его, если нет причин поступить иначе.\n\n"
		L"H265 и AV1:\n"
		L"Main (8 бит): стандартные 256 оттенков на цветовой канал. Работает везде, где работает сам кодек.\n"
		L"Main10 / Main (10 бит): 1024 оттенка на канал, меньше полос на плавных градиентах (небо, туман, тёмные сцены), "
		L"сжатие часто немного лучше. Нужна видеокарта и плеер с поддержкой 10 бит; "
		L"если видео не воспроизводится или цвета неправильные, переключитесь на 8 бит." },

	{ ID_VIDEO_RATE_MODE,
		L"How the encoder spends bits.\n"
		L"Bitrate: fixed target in kbit/s. Predictable file size, quality varies with the scene.\n"
		L"Quality: quality level 0-100 chosen by the GPU driver. Higher = better and bigger. "
		L"The same number gives different results on different GPUs.\n"
		L"Constant QP: the same quantizer for every frame (0-51, lower = better and bigger). "
		L"Exact, but file size depends on the scene and in busy scenes can be several times bigger than in Bitrate mode, "
		L"so the encoder works harder. Not supported by the software encoder.\n"
		L"When both \"Limit Length\" and \"Limit Size\" are checked, this list is locked on Bitrate: the program plans the resolution, framerate, "
		L"bitrate and audio so that a recording of that length ends at that file size, and the fields below show the values that will be used. "
		L"Your own choice comes back when a limit is switched off.",
		L"Как энкодер расходует биты.\n"
		L"Битрейт: фиксированная цель в кбит/с. Размер файла предсказуем, качество зависит от сцены.\n"
		L"Качество: уровень качества 0-100, который выбирает драйвер видеокарты. Выше = лучше и больше. "
		L"Одно и то же число на разных видеокартах даёт разный результат.\n"
		L"Постоянный QP: одинаковый квантизатор для каждого кадра (0-51, меньше = лучше и больше). "
		L"Точный, но размер файла зависит от сцены и в нагруженных сценах может быть в несколько раз больше, чем в режиме «Битрейт», "
		L"поэтому энкодер работает усиленнее. Программный энкодер его не поддерживает.\n"
		L"Когда включены и «Лимит длины», и «Лимит размера», список заблокирован на «Битрейт»: программа сама подбирает разрешение, частоту кадров, "
		L"битрейт и звук так, чтобы запись такой длины закончилась на таком размере файла, а поля ниже показывают значения, которые будут использованы. "
		L"Ваш выбор вернётся, когда один из лимитов выключен." },

	{ ID_VIDEO_BITRATE,
		L"Target video bitrate in kbit/s, used in Bitrate mode. 15000 = 15 Mbit/s. Audio is added on top.\n"
		L"For comparison: Xbox Game Bar at high quality records 1080p60 at about 36000.",
		L"Целевой битрейт видео в кбит/с, используется в режиме «Битрейт». 15000 = 15 Мбит/с. Звук добавляется сверху.\n"
		L"Для сравнения: Xbox Game Bar при высоком качестве пишет 1080p60 примерно на 36000." },

	{ ID_VIDEO_QUALITY,
		L"Quality level, 0-100. HIGHER = better quality and bigger file.\n"
		L"The number is interpreted by the GPU driver, so it is not comparable between different GPUs.\n"
		L"Example (one Intel iGPU, 1080p60, fast camera movement in Minecraft):\n"
		L"25 = ~4 Mbit/s, 40 = ~6, 55 = ~9, 85 = ~25, 100 = ~44.\n"
		L"Your GPU and scene will differ.",
		L"Уровень качества, 0-100. ЧЕМ ВЫШЕ = тем лучше качество и больше файл.\n"
		L"Число интерпретирует драйвер видеокарты, поэтому на разных видеокартах оно несопоставимо.\n"
		L"Пример (одна встроенная графика Intel, 1080p60, быстрое движение камеры в Minecraft):\n"
		L"25 = ~4 Мбит/с, 40 = ~6, 55 = ~9, 85 = ~25, 100 = ~44.\n"
		L"У вашей видеокарты и сцены будет иначе." },

	// Audio
	{ ID_AUDIO_CODEC,
		L"How the audio is compressed.\n"
		L"AAC: small files, good quality, plays everywhere. You choose the bitrate (higher = better and bigger). Recommended.\n"
		L"FLAC: lossless, no quality loss at all, but audio takes several times more space. "
		L"Bitrate is chosen automatically. Not every player and video editor accepts FLAC inside MP4.",
		L"Как сжимается звук.\n"
		L"AAC: небольшие файлы, хорошее качество, играет везде. Битрейт выбираете вы (выше = лучше и больше). Рекомендуется.\n"
		L"FLAC: без потерь, качество не страдает совсем, но звук занимает в несколько раз больше места. "
		L"Битрейт выбирается автоматически. Не каждый плеер и видеоредактор принимает FLAC внутри MP4." },
};

static void Config__AddHint(HWND Tooltip, HWND Dialog, int ControlId, size_t Index)
{
	HWND Control = GetDlgItem(Dialog, ControlId);
	if (Control == NULL)
	{
		return;
	}

	TOOLINFOW Info =
	{
		.cbSize = sizeof(Info),
		.uFlags = TTF_IDISHWND | TTF_SUBCLASS,
		.hwnd = Dialog,
		.uId = (UINT_PTR)Control,
		.lpszText = LPSTR_TEXTCALLBACKW,
		.lParam = (LPARAM)Index,
	};
	SendMessageW(Tooltip, TTM_ADDTOOLW, 0, (LPARAM)&Info);
}

static void Config__CreateHints(HWND Dialog)
{
	INITCOMMONCONTROLSEX Init = { .dwSize = sizeof(Init), .dwICC = ICC_WIN95_CLASSES };
	InitCommonControlsEx(&Init);

	// tooltip is owned by dialog, so it is destroyed together with it
	HWND Tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, Dialog, NULL, GetModuleHandleW(NULL), NULL);
	if (Tooltip == NULL)
	{
		return;
	}

	SendMessageW(Tooltip, TTM_SETMAXTIPWIDTH, 0, 400);
	SendMessageW(Tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 400);
	SendMessageW(Tooltip, TTM_SETDELAYTIME, TTDT_RESHOW, 100);
	SendMessageW(Tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 30000);

	for (size_t i = 0; i < _countof(gHints); i++)
	{
		Config__AddHint(Tooltip, Dialog, gHints[i].Id, i);
		Config__AddHint(Tooltip, Dialog, gHints[i].Id + 1000, i); // label, if control has one
	}
}

// volume values as they are in the dialog right now, clamped to valid range
static DWORD Config__GetVolumeValue(HWND Window, int Id, DWORD Max, DWORD Default)
{
	BOOL Ok;
	DWORD V = GetDlgItemInt(Window, Id, &Ok, FALSE);
	return Ok ? min(V, Max) : Default;
}

// microphone settings as they stand in dialog
static void Config__GetMicParams(HWND Window, MicFxParams* P)
{
	ZeroMemory(P, sizeof(*P));
	P->Volume = Config__GetVolumeValue(Window, ID_MIC_VOLUME, MIC_FX_VOLUME_MAX, MIC_FX_VOLUME_DEFAULT);
}

// microphone selected in combobox: NULL when off, empty string for default device
static LPCWSTR Config__SelectedMicDevice(HWND Window)
{
	LRESULT Index = SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_GETCURSEL, 0, 0);
	if (Index == 1)
	{
		return L"";
	}
	if (Index >= 2 && (UINT)(Index - 2) < gMicDeviceCount)
	{
		return gMicDevices[Index - 2].Id;
	}
	return NULL;
}

static void Config__UpdateMicFxControls(HWND Window)
{
	BOOL MicOn = SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_GETCURSEL, 0, 0) > 0;

	EnableWindow(GetDlgItem(Window, ID_MIC_VOLUME), MicOn);
	EnableWindow(GetDlgItem(Window, ID_MIC_VOLUME + 1000), MicOn);
	EnableWindow(GetDlgItem(Window, ID_MIC_TEST), MicOn);
}

static void Config__StopMicTest(HWND Window)
{
	KillTimer(Window, ID_MIC_TIMER);
	MicTest_Stop(&gMicTest);
	SendDlgItemMessageW(Window, ID_MIC_METER, PBM_SETPOS, 0, 0);
	SetDlgItemTextW(Window, ID_MIC_TEST, TR(L"Test", L"Тест"));
}

static void Config__StartMicTest(HWND Window)
{
	LPCWSTR Device = Config__SelectedMicDevice(Window);
	if (Device == NULL)
	{
		MessageBeep(MB_ICONWARNING);
		return;
	}

	MicFxParams Params;
	Config__GetMicParams(Window, &Params);

	if (!MicTest_Start(&gMicTest, Device, &Params))
	{
		MessageBoxW(Window,
			TR(L"Cannot start microphone test: microphone or output device is not available.",
			   L"Не удалось запустить тест: микрофон или устройство вывода недоступны."),
			WCAP_TITLE, MB_ICONWARNING);
		return;
	}

	SetDlgItemTextW(Window, ID_MIC_TEST, TR(L"Stop", L"Стоп"));
	SetTimer(Window, ID_MIC_TIMER, 20, NULL);
}

// live: what you hear in the test follows the volume field
static void Config__ApplyMicTestParams(HWND Window)
{
	if (gMicTest.Active)
	{
		MicFxParams Params;
		Config__GetMicParams(Window, &Params);
		MicTest_SetParams(&gMicTest, &Params);
	}
}

// level meter replaces the placeholder from dialog layout, there is no progress bar in dialog templates built by hand
static void Config__CreateMicMeter(HWND Window)
{
	INITCOMMONCONTROLSEX Init = { .dwSize = sizeof(Init), .dwICC = ICC_PROGRESS_CLASS };
	InitCommonControlsEx(&Init);

	HWND Place = GetDlgItem(Window, ID_MIC_METER);
	if (Place == NULL)
	{
		return;
	}

	RECT Rect;
	GetWindowRect(Place, &Rect);
	MapWindowPoints(NULL, Window, (POINT*)&Rect, 2);
	DestroyWindow(Place);

	HWND Bar = CreateWindowExW(0, PROGRESS_CLASSW, NULL, WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
		Rect.left, Rect.top + 2, Rect.right - Rect.left, Rect.bottom - Rect.top - 4, Window, (HMENU)(UINT_PTR)ID_MIC_METER, GetModuleHandleW(NULL), NULL);
	if (Bar)
	{
		SendMessageW(Bar, PBM_SETRANGE32, 0, 100);
		SendMessageW(Bar, PBM_SETPOS, 0, 0);
	}
}

//
// Overlay window: look of the recording border and of the timer. Edits a copy, caller keeps it only when OK was pressed.
//

#define ID_OV_BORDER_COLOR   9101
#define ID_OV_BORDER_OPACITY 9102
#define ID_OV_BORDER_WIDTH   9103
#define ID_OV_TIMER_TEXT     9104
#define ID_OV_TIMER_OVER     9105
#define ID_OV_TIMER_BACK     9106
#define ID_OV_UPDATE         9108
#define ID_OV_DEFAULTS       9107
#define ID_OV_PREVIEW        9110
#define ID_OV_TIMER_GPU      9111
#define ID_OV_TIMER_CORNER   9112

static ConfigOverlay gOvEdit;
static COLORREF gOvCustom[16];
static BOOL gOvLoading;

static HWND Config__OvControl(HWND Window, LPCWSTR Class, LPCWSTR Text, DWORD Style, DWORD ExStyle, int Id, int X, int Y, int W, int H)
{
	RECT R = { X, Y, X + W, Y + H };
	MapDialogRect(Window, &R);
	HWND Control = CreateWindowExW(ExStyle, Class, Text, WS_CHILD | WS_VISIBLE | Style, R.left, R.top, R.right - R.left, R.bottom - R.top,
		Window, (HMENU)(UINT_PTR)Id, GetModuleHandleW(NULL), NULL);
	SendMessageW(Control, WM_SETFONT, (WPARAM)SendMessageW(Window, WM_GETFONT, 0, 0), TRUE);
	return Control;
}

static COLORREF* Config__OvColorOf(int Id)
{
	switch (Id)
	{
	case ID_OV_BORDER_COLOR: return &gOvEdit.BorderColor;
	case ID_OV_TIMER_TEXT:   return &gOvEdit.TimerText;
	case ID_OV_TIMER_OVER:   return &gOvEdit.TimerOver;
	case ID_OV_TIMER_BACK:   return &gOvEdit.TimerBack;
	}
	return NULL;
}

static COLORREF Config__OvBlend(COLORREF Back, COLORREF Front, DWORD Percent)
{
	return RGB(
		(GetRValue(Back) * (100 - Percent) + GetRValue(Front) * Percent) / 100,
		(GetGValue(Back) * (100 - Percent) + GetGValue(Front) * Percent) / 100,
		(GetBValue(Back) * (100 - Percent) + GetBValue(Front) * Percent) / 100);
}

static void Config__OvDrawTimer(HDC Dc, int X, int Y, LPCWSTR Text, COLORREF TextColor, COLORREF BackColor, HFONT SmallFont, LPCWSTR Clock)
{
	RECT Size = { 0, 0, 0, 0 };
	DrawTextW(Dc, Text, -1, &Size, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
	int PadX = Size.bottom / 2;
	int PadY = Size.bottom / 4;
	const int LineH = Size.bottom + 2 * PadY;
	int MainTop = 0;
	RECT Small = { 0, 0, 0, 0 };
	if (SmallFont)
	{
		HFONT Old = (HFONT)SelectObject(Dc, SmallFont);
		DrawTextW(Dc, Clock, -1, &Small, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
		TEXTMETRICW Main, Sub;
		SelectObject(Dc, Old);
		GetTextMetricsW(Dc, &Main);
		SelectObject(Dc, SmallFont);
		GetTextMetricsW(Dc, &Sub);
		SelectObject(Dc, Old);
		// the same layout as the real timer: small gap between the digits of the two lines
		const int Em = (int)(Main.tmHeight - Main.tmInternalLeading);
		MainTop = Small.bottom / 4 + (int)Sub.tmAscent + Em * 9 / 20 - (PadY + (int)Main.tmAscent - Em * 7 / 10);
		if (MainTop < 0) MainTop = 0;
	}
	const int BoxH = MainTop + LineH;
	if (gOvEdit.TimerCorner & 1) X -= (Small.right > Size.right ? Small.right : Size.right) + 2 * PadX;   // X is then the right edge of the box
	if (gOvEdit.TimerCorner & 2) Y -= BoxH;                    // Y is then the bottom edge
	RECT Box = { X, Y, X + (Small.right > Size.right ? Small.right : Size.right) + 2 * PadX, Y + BoxH };

	HBRUSH Brush = CreateSolidBrush(BackColor);
	FillRect(Dc, &Box, Brush);
	DeleteObject(Brush);

	SetBkMode(Dc, TRANSPARENT);
	SetTextColor(Dc, TextColor);
	RECT Line = { Box.left, Box.bottom - LineH, Box.right, Box.bottom };
	DrawTextW(Dc, Text, -1, &Line, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	if (SmallFont)
	{
		HFONT Old = (HFONT)SelectObject(Dc, SmallFont);
		RECT Above = { Box.left, Box.top + Small.bottom / 4, Box.right, Box.bottom };
		DrawTextW(Dc, Clock, -1, &Above, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
		SelectObject(Dc, Old);
	}
}

static void Config__OvDrawPreview(const DRAWITEMSTRUCT* Draw)
{
	HDC Dc = Draw->hDC;
	RECT R = Draw->rcItem;

	// the screen behind the border, the border is semi-transparent over it
	const COLORREF Screen = RGB(70, 80, 95);
	HBRUSH Back = CreateSolidBrush(Screen);
	FillRect(Dc, &R, Back);
	DeleteObject(Back);

	int B = (int)gOvEdit.BorderWidth;
	if (B > 10) B = 10;
	HBRUSH Frame = CreateSolidBrush(Config__OvBlend(Screen, gOvEdit.BorderColor, gOvEdit.BorderOpacity));
	RECT Sides[4] =
	{
		{ R.left, R.top, R.right, R.top + B },
		{ R.left, R.bottom - B, R.right, R.bottom },
		{ R.left, R.top + B, R.left + B, R.bottom - B },
		{ R.right - B, R.top + B, R.right, R.bottom - B },
	};
	for (int i = 0; i < 4; i++)
	{
		FillRect(Dc, &Sides[i], Frame);
	}
	DeleteObject(Frame);

	HFONT OldFont = (HFONT)SelectObject(Dc, (HFONT)SendMessageW(GetParent(Draw->hwndItem), WM_GETFONT, 0, 0));
	const int X = gOvEdit.TimerCorner & 1 ? R.right - B - 6 : R.left + B + 6;
	const int Y = gOvEdit.TimerCorner & 2 ? R.bottom - B - 6 : R.top + B + 6;
	// clock line is shown when "+ Clock" is checked in the settings window (the owner of this one)
	HFONT SmallFont = NULL;
	WCHAR Clock[12] = L"";
	if (IsDlgButtonChecked(GetWindow(GetParent(Draw->hwndItem), GW_OWNER), ID_SHOW_TIMER_CLOCK))
	{
		LOGFONTW Info;
		if (GetObjectW(GetCurrentObject(Dc, OBJ_FONT), sizeof(Info), &Info))
		{
			Info.lfHeight = Info.lfHeight * 7 / 10;
			SmallFont = CreateFontIndirectW(&Info);
		}
		SYSTEMTIME Time;
		GetLocalTime(&Time);
		StrFormat(Clock, L"%02u:%02u:%02u", (unsigned)Time.wHour, (unsigned)Time.wMinute, (unsigned)Time.wSecond);
	}
	const int Step = SmallFont ? 36 : 28;
	const int Next = gOvEdit.TimerCorner & 2 ? -Step : Step;   // the second sample goes towards the middle
	Config__OvDrawTimer(Dc, X, Y, L"1:23 / 5:00", gOvEdit.TimerText, gOvEdit.TimerBack, SmallFont, Clock);
	Config__OvDrawTimer(Dc, X, Y + Next, L"5:07 / 5:00", gOvEdit.TimerOver, gOvEdit.TimerBack, SmallFont, Clock);
	if (SmallFont) DeleteObject(SmallFont);
	SelectObject(Dc, OldFont);
}

#include "wcap_dx11.h"

static TimerGpuInfo gOvGpu[TIMER_GPU_LIST_MAX];
static UINT gOvGpuCount;

// item of the Timer GPU list that matches the edited value: 0 = Auto, 1.. = adapters, then CPU, -1 = not in the list (adapter is gone, or the value is wrong)
static int Config__OvGpuIndex(void)
{
	if (gOvEdit.TimerGpu == TIMER_GPU_AUTO)
	{
		return 0;
	}
	if (gOvEdit.TimerGpu == TIMER_GPU_CPU)
	{
		return (int)gOvGpuCount + 1;
	}
	for (UINT i = 0; i < gOvGpuCount; i++)
	{
		if (TimerGpuChoice_Matches(gOvEdit.TimerGpu, gOvEdit.TimerGpuVendor, gOvEdit.TimerGpuDevice, gOvGpu[i].Vendor, gOvGpu[i].Device, 0))
		{
			return (int)i + 1;
		}
	}
	return -1;
}

static void Config__OvGpuFromItem(HWND Window)
{
	LRESULT Sel = SendDlgItemMessageW(Window, ID_OV_TIMER_GPU, CB_GETCURSEL, 0, 0);
	if (Sel == CB_ERR)
	{
		return;
	}
	if (Sel == 0)
	{
		gOvEdit.TimerGpu = TIMER_GPU_AUTO;
		gOvEdit.TimerGpuVendor = 0;
		gOvEdit.TimerGpuDevice = 0;
	}
	else if ((UINT)Sel <= gOvGpuCount)
	{
		gOvEdit.TimerGpu = TIMER_GPU_ADAPTER;
		gOvEdit.TimerGpuVendor = gOvGpu[Sel - 1].Vendor;
		gOvEdit.TimerGpuDevice = gOvGpu[Sel - 1].Device;
	}
	else if ((UINT)Sel == gOvGpuCount + 1)
	{
		gOvEdit.TimerGpu = TIMER_GPU_CPU;
		gOvEdit.TimerGpuVendor = 0;
		gOvEdit.TimerGpuDevice = 0;
	}
	// the last item ("not found") keeps the old value
}

static void Config__OvGpuFill(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_OV_TIMER_GPU);
	SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
	SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)TR(L"Auto (Windows decides)", L"Авто (решает Windows)"));

	gOvGpuCount = TimerGpuList_Enumerate(gOvGpu, TIMER_GPU_LIST_MAX);
	for (UINT i = 0; i < gOvGpuCount; i++)
	{
		WCHAR Text[160];
		UINT64 Mb = gOvGpu[i].DedicatedMemory / (1024 * 1024);
		if (Mb >= 1024) StrFormat(Text, L"%ls (%ls%u.%u GB)", gOvGpu[i].Name, gOvGpu[i].Kind, (unsigned)(Mb / 1024), (unsigned)(Mb % 1024 * 10 / 1024));
		else StrFormat(Text, L"%ls (%ls%u MB)", gOvGpu[i].Name, gOvGpu[i].Kind, (unsigned)Mb);
		SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Text);
	}

	WCHAR CpuName[160];
	CpuList_Name(CpuName, _countof(CpuName));
	SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)CpuName);

	int Index = Config__OvGpuIndex();
	if (Index < 0)
	{
		// the chosen adapter is not in this computer (or ini has a wrong number): show it, so it is clear why the timer does not appear
		WCHAR Text[96];
		if (gOvEdit.TimerGpu == TIMER_GPU_AMD) StrFormat(Text, L"AMD - %ls", TR(L"not found", L"не найдена"));
		else if (gOvEdit.TimerGpu == TIMER_GPU_NVIDIA) StrFormat(Text, L"NVIDIA - %ls", TR(L"not found", L"не найдена"));
		else if (gOvEdit.TimerGpu == TIMER_GPU_ADAPTER) StrFormat(Text, L"%04X:%04X - %ls", (unsigned)gOvEdit.TimerGpuVendor, (unsigned)gOvEdit.TimerGpuDevice, TR(L"not found", L"не найдена"));
		else StrFormat(Text, L"TimerGpu=%u - %ls", (unsigned)gOvEdit.TimerGpu, TR(L"wrong value", L"неверное значение"));
		SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Text);
		Index = (int)gOvGpuCount + 2;
	}
	SendMessageW(Combo, CB_SETCURSEL, (WPARAM)Index, 0);
}

static void Config__OvFill(HWND Window)
{
	gOvLoading = TRUE;
	SetDlgItemInt(Window, ID_OV_BORDER_OPACITY, gOvEdit.BorderOpacity, FALSE);
	SetDlgItemInt(Window, ID_OV_BORDER_WIDTH, gOvEdit.BorderWidth, FALSE);
	SetDlgItemInt(Window, ID_OV_UPDATE, gOvEdit.UpdateMs, FALSE);
	Config__OvGpuFill(Window);
	SendDlgItemMessageW(Window, ID_OV_TIMER_CORNER, CB_SETCURSEL, gOvEdit.TimerCorner, 0);
	gOvLoading = FALSE;
	InvalidateRect(Window, NULL, FALSE);
}

static INT_PTR CALLBACK Config__OverlayProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_INITDIALOG)
	{
		gOvEdit = *(const ConfigOverlay*)LParam;

		struct { int Id; LPCWSTR En; LPCWSTR Ru; int Y; } Rows[] =
		{
			{ ID_OV_BORDER_COLOR,   L"Color",                       L"Цвет",                      16 },
			{ ID_OV_BORDER_OPACITY, L"Opacity (10-100 %)",          L"Непрозрачность (10-100 %)", 32 },
			{ ID_OV_BORDER_WIDTH,   L"Width (1-20 px)",             L"Толщина (1-20 пикс.)",      48 },
			{ ID_OV_TIMER_TEXT,     L"Text color",                  L"Цвет текста",               90 },
			{ ID_OV_TIMER_OVER,     L"Time over / paused",          L"Время вышло / пауза",       106 },
			{ ID_OV_TIMER_BACK,     L"Background",                  L"Фон",                       122 },
			{ ID_OV_UPDATE,         L"Update every (25-2000 ms)",  L"Обновление (25-2000 мс)",  138 },
		};

		Config__OvControl(Window, L"BUTTON", TR(L"Recording border", L"Рамка записи"), BS_GROUPBOX, 0, -1, 4, 4, 172, 66);
		Config__OvControl(Window, L"BUTTON", TR(L"Timer", L"Таймер"), BS_GROUPBOX, 0, -1, 4, 78, 172, 112);
		Config__OvControl(Window, L"BUTTON", TR(L"Preview", L"Предпросмотр"), BS_GROUPBOX, 0, -1, 180, 4, 100, 186);

		for (int i = 0; i < _countof(Rows); i++)
		{
			Config__OvControl(Window, L"STATIC", TR(Rows[i].En, Rows[i].Ru), SS_NOPREFIX, 0, -1, 10, Rows[i].Y + 2, 96, 12);
			if (Rows[i].Id == ID_OV_BORDER_OPACITY || Rows[i].Id == ID_OV_BORDER_WIDTH || Rows[i].Id == ID_OV_UPDATE)
			{
				Config__OvControl(Window, L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_RIGHT | ES_NUMBER | ES_AUTOHSCROLL, 0, Rows[i].Id, 110, Rows[i].Y, 60, 13);
			}
			else
			{
				Config__OvControl(Window, L"BUTTON", L"", WS_TABSTOP | BS_OWNERDRAW, 0, Rows[i].Id, 110, Rows[i].Y, 60, 13);
			}
		}

		Config__OvControl(Window, L"STATIC", TR(L"Timer GPU", L"GPU таймера"), SS_NOPREFIX, 0, -1, 10, 156, 96, 12);
		Config__OvControl(Window, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, 0, ID_OV_TIMER_GPU, 10, 168, 160, 80);
		Config__OvControl(Window, L"STATIC", L"", SS_OWNERDRAW, 0, ID_OV_PREVIEW, 186, 16, 88, 150);
		HWND Corner = Config__OvControl(Window, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 0, ID_OV_TIMER_CORNER, 186, 171, 88, 80);
		SendMessageW(Corner, CB_ADDSTRING, 0, (LPARAM)TR(L"Top left", L"Сверху слева"));
		SendMessageW(Corner, CB_ADDSTRING, 0, (LPARAM)TR(L"Top right", L"Сверху справа"));
		SendMessageW(Corner, CB_ADDSTRING, 0, (LPARAM)TR(L"Bottom left", L"Снизу слева"));
		SendMessageW(Corner, CB_ADDSTRING, 0, (LPARAM)TR(L"Bottom right", L"Снизу справа"));
		Config__OvControl(Window, L"STATIC",
			TR(L"Warning: the more often the timer is redrawn, the more load on the GPU. In fullscreen games frequent updates can cause micro-stutters. "
			   L"500 ms or more is safest.\n"
			   L"Timer GPU is only for the timer window on screen. If the game runs on the same GPU as the timer, micro-stutters are the most likely: pick the other one. "
			   L"When recording with the timer, also check the GPU of the encoder in the main window.",
			   L"Внимание: чем чаще перерисовывается таймер, тем больше нагрузка на GPU. В полноэкранных играх частые обновления могут вызывать микролаги. "
			   L"Безопаснее всего 500 мс и больше.\n"
			   L"GPU таймера относится только к окну таймера на экране. Если игра работает на той же видеокарте, что и таймер, микрофризы наиболее вероятны: выберите другую. "
			   L"При записи с таймером проверьте также видеокарту энкодера в главном окне."),
			SS_NOPREFIX, 0, -1, 4, 194, 276, 56);
		Config__OvControl(Window, L"BUTTON", TR(L"Defaults", L"Сброс"), WS_TABSTOP | BS_PUSHBUTTON, 0, ID_OV_DEFAULTS, 4, 254, 50, 14);
		Config__OvControl(Window, L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK, 360, 254, 50, 14);
		Config__OvControl(Window, L"BUTTON", TR(L"Cancel", L"Отмена"), WS_TABSTOP | BS_PUSHBUTTON, 0, IDCANCEL, 416, 254, 50, 14);

		Dx11_UiCreate(Window);
		Config__OvFill(Window);
		Dark_Apply(Window);
		return TRUE;
	}
	else if (Message == WM_DRAWITEM)
	{
		const DRAWITEMSTRUCT* Draw = (const DRAWITEMSTRUCT*)LParam;
		if (Draw->CtlID == ID_OV_PREVIEW)
		{
			Config__OvDrawPreview(Draw);
			return TRUE;
		}
		COLORREF* Color = Config__OvColorOf((int)Draw->CtlID);
		if (Color)
		{
			HBRUSH Brush = CreateSolidBrush(*Color);
			FillRect(Draw->hDC, &Draw->rcItem, Brush);
			DeleteObject(Brush);
			FrameRect(Draw->hDC, &Draw->rcItem, (HBRUSH)GetStockObject(BLACK_BRUSH));
			if (Draw->itemState & ODS_FOCUS)
			{
				RECT Focus = Draw->rcItem;
				InflateRect(&Focus, -2, -2);
				DrawFocusRect(Draw->hDC, &Focus);
			}
			return TRUE;
		}
	}
	else if (Message == WM_COMMAND)
	{
		int Control = LOWORD(WParam);
		int Code = HIWORD(WParam);

		if (Dx11_UiCommand(Window, Control, Code)) return TRUE;

		COLORREF* Color = Config__OvColorOf(Control);
		if (Color && Code == BN_CLICKED)
		{
			CHOOSECOLORW Choose =
			{
				.lStructSize = sizeof(Choose),
				.hwndOwner = Window,
				.rgbResult = *Color,
				.lpCustColors = gOvCustom,
				.Flags = CC_RGBINIT | CC_FULLOPEN,
			};
			if (ChooseColorW(&Choose))
			{
				*Color = Choose.rgbResult;
				InvalidateRect(Window, NULL, FALSE);
			}
			return TRUE;
		}
		else if ((Control == ID_OV_BORDER_OPACITY || Control == ID_OV_BORDER_WIDTH) && Code == EN_CHANGE && !gOvLoading)
		{
			DWORD V = GetDlgItemInt(Window, Control, NULL, FALSE);
			if (Control == ID_OV_BORDER_OPACITY) gOvEdit.BorderOpacity = V;
			else gOvEdit.BorderWidth = V;
			ConfigOverlay_Sanitize(&gOvEdit);   // the preview shows the allowed value, the text is left as typed
			InvalidateRect(GetDlgItem(Window, ID_OV_PREVIEW), NULL, FALSE);
			return TRUE;
		}
		else if (Control == ID_OV_TIMER_GPU && Code == CBN_SELCHANGE && !gOvLoading)
		{
			Config__OvGpuFromItem(Window);
			return TRUE;
		}
		else if (Control == ID_OV_TIMER_CORNER && Code == CBN_SELCHANGE && !gOvLoading)
		{
			LRESULT Sel = SendDlgItemMessageW(Window, ID_OV_TIMER_CORNER, CB_GETCURSEL, 0, 0);
			if (Sel != CB_ERR) gOvEdit.TimerCorner = (DWORD)Sel;
			InvalidateRect(GetDlgItem(Window, ID_OV_PREVIEW), NULL, FALSE);
			return TRUE;
		}
		else if (Control == ID_OV_DEFAULTS && Code == BN_CLICKED)
		{
			ConfigOverlay_Defaults(&gOvEdit);
			Config__OvFill(Window);
			return TRUE;
		}
		else if (Control == IDOK)
		{
			gOvEdit.BorderOpacity = GetDlgItemInt(Window, ID_OV_BORDER_OPACITY, NULL, FALSE);
			gOvEdit.BorderWidth = GetDlgItemInt(Window, ID_OV_BORDER_WIDTH, NULL, FALSE);
			gOvEdit.UpdateMs = GetDlgItemInt(Window, ID_OV_UPDATE, NULL, FALSE);
			Config__OvGpuFromItem(Window);
			ConfigOverlay_Sanitize(&gOvEdit);
			Dx11_UiSave(Window);
			EndDialog(Window, 1);
			return TRUE;
		}
		else if (Control == IDCANCEL)
		{
			EndDialog(Window, 0);
			return TRUE;
		}
	}
	return FALSE;
}

static bool Config__ShowOverlayDialog(HWND Parent, ConfigOverlay* Value)
{
	BYTE __declspec(align(4)) Data[512] = { 0 };
	DLGTEMPLATE* Template = (DLGTEMPLATE*)Data;
	*Template = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
		.cdit = 0,
		.cx = 470,
		.cy = 274,
	};

	WORD* Out = (WORD*)(Template + 1);
	*Out++ = 0;  // no menu
	*Out++ = 0;  // default dialog class

	LPCWSTR Title = TR(L"Overlay: border and timer", L"Оформление: рамка и таймер");
	size_t Len = wcslen(Title) + 1;
	CopyMemory(Out, Title, Len * sizeof(WCHAR));
	Out += Len;

	*Out++ = 9;  // font size
	LPCWSTR Font = L"Segoe UI";
	Len = wcslen(Font) + 1;
	CopyMemory(Out, Font, Len * sizeof(WCHAR));

	ConfigOverlay Edit = *Value;
	INT_PTR Result = DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, Parent, Config__OverlayProc, (LPARAM)&Edit);
	if (Result == 1)
	{
		*Value = gOvEdit;
		return true;
	}
	return false;
}

#define ID_PRESET_NAME_EDIT 9201
static WCHAR gPresetName[CONFIG_USER_PRESET_NAME];

static INT_PTR CALLBACK Config__PresetNameProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_INITDIALOG)
	{
		SetWindowTextW(Window, TR(L"Save preset", L"Сохранить пресет"));
		Config__OvControl(Window, L"STATIC", TR(L"Preset name:", L"Название пресета:"), SS_NOPREFIX, 0, -1, 6, 6, 188, 10);
		HWND Edit = Config__OvControl(Window, L"EDIT", gPresetName, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 0, ID_PRESET_NAME_EDIT, 6, 18, 188, 13);
		SendMessageW(Edit, EM_LIMITTEXT, CONFIG_USER_PRESET_NAME - 1, 0);
		Config__OvControl(Window, L"BUTTON", L"OK", WS_TABSTOP | BS_DEFPUSHBUTTON, 0, IDOK, 86, 38, 50, 14);
		Config__OvControl(Window, L"BUTTON", TR(L"Cancel", L"Отмена"), WS_TABSTOP | BS_PUSHBUTTON, 0, IDCANCEL, 144, 38, 50, 14);
		SendMessageW(Edit, EM_SETSEL, 0, -1);
		SetFocus(Edit);
		return FALSE;
	}
	if (Message == WM_COMMAND)
	{
		if (LOWORD(WParam) == IDOK)
		{
			WCHAR Text[CONFIG_USER_PRESET_NAME];
			GetDlgItemTextW(Window, ID_PRESET_NAME_EDIT, Text, _countof(Text));

			// no spaces around the name
			WCHAR* Start = Text;
			while (*Start == L' ') Start++;
			size_t Len = wcslen(Start);
			while (Len != 0 && Start[Len - 1] == L' ') Start[--Len] = 0;
			if (Len == 0)
			{
				MessageBeep(MB_ICONWARNING);
				Dark_Apply(Window);
		return TRUE;
			}
			lstrcpynW(gPresetName, Start, _countof(gPresetName));
			EndDialog(Window, 1);
			return TRUE;
		}
		if (LOWORD(WParam) == IDCANCEL)
		{
			EndDialog(Window, 0);
			return TRUE;
		}
	}
	return FALSE;
}

// asks for the name of a new preset, false when cancelled
static bool Config__AskPresetName(HWND Parent)
{
	BYTE __declspec(align(4)) Data[512] = { 0 };
	DLGTEMPLATE* Template = (DLGTEMPLATE*)Data;
	*Template = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
		.cdit = 0,
		.cx = 200,
		.cy = 58,
	};

	WORD* Out = (WORD*)(Template + 1);
	*Out++ = 0;  // no menu
	*Out++ = 0;  // default dialog class
	*Out++ = 0;  // title is set when the dialog opens

	*Out++ = 9;  // font size
	LPCWSTR Font = L"Segoe UI";
	size_t Len = wcslen(Font) + 1;
	CopyMemory(Out, Font, Len * sizeof(WCHAR));

	gPresetName[0] = 0;
	return DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, Parent, Config__PresetNameProc, 0) == 1;
}

// the folder of the PresentMon files can be changed only when PresentMon is installed next to wcap (found by PresentMon_FindExe)
static void Config__UpdatePresentMonFolderLock(HWND Window)
{
	BOOL Installed = PresentMon_FindExe(NULL) ? TRUE : FALSE;
	EnableWindow(GetDlgItem(Window, ID_PM_LOG_FOLDER), Installed);
	EnableWindow(GetDlgItem(Window, ID_PM_LOG_FOLDER + 1), Installed);
}

// icon "open folder" for the small buttons next to the folder edits, loaded once
static HICON Config__OpenFolderIcon(void)
{
	static HICON Icon;
	if (Icon == NULL)
	{
		SHSTOCKICONINFO Info = { .cbSize = sizeof(Info) };
		if (SUCCEEDED(SHGetStockIconInfo(SIID_FOLDEROPEN, SHGSI_ICON | SHGSI_SMALLICON, &Info)))
		{
			Icon = Info.hIcon;
		}
	}
	return Icon;
}

static void Config__SetOpenFolderIcons(HWND Window)
{
	HICON Icon = Config__OpenFolderIcon();
	const int Edits[] = { ID_OUTPUT_FOLDER, ID_LOG_FOLDER, ID_PM_LOG_FOLDER };
	const int Buttons[] = { CONFIG_FOLDER_OPEN_ID(Edits[0]), CONFIG_FOLDER_OPEN_ID(Edits[1]), CONFIG_FOLDER_OPEN_ID(Edits[2]), ID_SOURCE_FOLDER };
	for (int i = 0; i < _countof(Buttons); i++)
	{
		HWND Button = GetDlgItem(Window, Buttons[i]);
		if (Button)
		{
			if (Icon)
			{
				SendMessageW(Button, BM_SETIMAGE, IMAGE_ICON, (LPARAM)Icon);
			}
			else
			{
				SetWindowTextW(Button, L">");   // no stock icon: still usable
			}
		}
	}
}

// opens the folder of the running exe
static void Config__OpenAppFolder(HWND Window)
{
	WCHAR Path[MAX_PATH];
	GetModuleFileNameW(NULL, Path, _countof(Path));
	WCHAR* Slash = wcsrchr(Path, L'\\');
	if (Slash) *Slash = 0;
	ShellExecuteW(Window, L"open", Path, NULL, NULL, SW_SHOWNORMAL);
}

// opens the folder from the edit in Explorer; a missing folder is created only when it is the one wcap uses by default
static void Config__OpenFolder(HWND Window, int EditId)
{
	WCHAR Path[MAX_PATH];
	GetDlgItemTextW(Window, EditId, Path, _countof(Path));
	while (Path[0] && Path[lstrlenW(Path) - 1] == L'\\') Path[lstrlenW(Path) - 1] = 0;
	if (Path[0] == 0)
	{
		return;
	}

	if (!PathIsDirectoryW(Path))
	{
		BOOL Create = FALSE;
		if (EditId == ID_OUTPUT_FOLDER)
		{
			Create = TRUE;   // wcap creates the video folder itself when recording starts
		}
		else
		{
			WCHAR Default[MAX_PATH];
			Config__DefaultLogFolder(Default, EditId == ID_PM_LOG_FOLDER);
			Create = lstrcmpiW(Path, Default) == 0;
		}

		if (!Create)
		{
			MessageBoxW(Window, TR(L"This folder does not exist.", L"Такой папки нет."), TR(L"Folder", L"Папка"), MB_OK | MB_ICONINFORMATION);
			return;
		}

		int Error = SHCreateDirectoryExW(NULL, Path, NULL);
		if (Error != ERROR_SUCCESS && Error != ERROR_ALREADY_EXISTS && Error != ERROR_FILE_EXISTS)
		{
			MessageBoxW(Window, TR(L"Cannot create this folder.", L"Не удалось создать папку."), TR(L"Folder", L"Папка"), MB_OK | MB_ICONWARNING);
			return;
		}
	}

	ShellExecuteW(Window, L"open", Path, NULL, NULL, SW_SHOWNORMAL);
}

// asks for an .ini and fills the dialog with it, like "Defaults" does with the default values; nothing is saved until OK
// Windows profile functions read only ANSI and UTF-16 (with BOM) files, a UTF-8 file would show up as garbage (Cyrillic folder names, for example).
// So a file chosen by the user is checked first: UTF-16 and ANSI are read as they are, UTF-8 (with or without BOM) is converted to a temporary UTF-16 file.
// Returns TRUE when Out is that temporary file, the caller deletes it after reading.
static BOOL Config__PrepareIni(LPCWSTR File, WCHAR* Out)
{
	lstrcpynW(Out, File, MAX_PATH);

	HANDLE Input = CreateFileW(File, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (Input == INVALID_HANDLE_VALUE)
	{
		return FALSE;
	}
	LARGE_INTEGER Size;
	if (!GetFileSizeEx(Input, &Size) || Size.QuadPart < 3 || Size.QuadPart > 4 * 1024 * 1024)
	{
		CloseHandle(Input);
		return FALSE;
	}

	const DWORD Bytes = (DWORD)Size.QuadPart;
	BYTE* Data = HeapAlloc(GetProcessHeap(), 0, Bytes);
	DWORD Read = 0;
	BOOL Ok = Data && ReadFile(Input, Data, Bytes, &Read, NULL) && Read == Bytes;
	CloseHandle(Input);

	BOOL Temporary = FALSE;
	if (Ok && !(Data[0] == 0xFF && Data[1] == 0xFE))   // FF FE = UTF-16 with BOM, Windows reads it as it is
	{
		const BYTE* Text = Data;
		DWORD Length = Bytes;
		const BOOL Bom = Length >= 3 && Data[0] == 0xEF && Data[1] == 0xBB && Data[2] == 0xBF;
		if (Bom)
		{
			Text += 3;
			Length -= 3;
		}
		BOOL NonAscii = Bom;
		for (DWORD i = 0; i < Length && !NonAscii; i++)
		{
			NonAscii = Text[i] >= 0x80;
		}

		// only ASCII text is the same in every encoding; otherwise it must be valid UTF-8 (a cp1251 text with Cyrillic is not)
		int Chars = NonAscii ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCSTR)Text, (int)Length, NULL, 0) : 0;
		if (Chars > 0)
		{
			WCHAR* Wide = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Chars * sizeof(WCHAR));
			if (Wide && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCSTR)Text, (int)Length, Wide, Chars) == Chars)
			{
				WCHAR TempFolder[MAX_PATH];
				WCHAR TempFile[MAX_PATH];
				if (GetTempPathW(_countof(TempFolder), TempFolder) && GetTempFileNameW(TempFolder, L"wci", 0, TempFile))
				{
					HANDLE Output = CreateFileW(TempFile, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
					if (Output != INVALID_HANDLE_VALUE)
					{
						const WORD Mark = 0xFEFF;
						DWORD Written;
						BOOL Done = WriteFile(Output, &Mark, sizeof(Mark), &Written, NULL) && WriteFile(Output, Wide, (DWORD)(Chars * sizeof(WCHAR)), &Written, NULL);
						CloseHandle(Output);
						if (Done)
						{
							lstrcpynW(Out, TempFile, MAX_PATH);
							Temporary = TRUE;
						}
						else
						{
							DeleteFileW(TempFile);
						}
					}
				}
			}
			if (Wide)
			{
				HeapFree(GetProcessHeap(), 0, Wide);
			}
		}
	}
	if (Data)
	{
		HeapFree(GetProcessHeap(), 0, Data);
	}
	return Temporary;
}

static void Config__LoadIniIntoDialog(HWND Window)
{
	IFileDialog* Dialog;
	if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC, &IID_IFileDialog, &Dialog)))
	{
		return;
	}

	const COMDLG_FILTERSPEC Types[] =
	{
		{ L"Settings (*.ini)", L"*.ini" },
		{ L"All files (*.*)",  L"*.*" },
	};
	IFileDialog_SetFileTypes(Dialog, _countof(Types), Types);
	IFileDialog_SetFileTypeIndex(Dialog, 1);
	IFileDialog_SetDefaultExtension(Dialog, L"ini");
	IFileDialog_SetOptions(Dialog, FOS_NOCHANGEDIR | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);

	WCHAR Folder[MAX_PATH];
	lstrcpynW(Folder, gUserPresetFile, _countof(Folder));
	if (PathRemoveFileSpecW(Folder) && Folder[0])
	{
		IShellItem* Item;
		if (SUCCEEDED(SHCreateItemFromParsingName(Folder, NULL, &IID_IShellItem, &Item)))
		{
			IFileDialog_SetFolder(Dialog, Item);
			IShellItem_Release(Item);
		}
	}

	WCHAR File[MAX_PATH] = L"";
	if (SUCCEEDED(IFileDialog_Show(Dialog, Window)))
	{
		IShellItem* Result;
		if (SUCCEEDED(IFileDialog_GetResult(Dialog, &Result)))
		{
			LPWSTR Path;
			if (SUCCEEDED(IShellItem_GetDisplayName(Result, SIGDN_FILESYSPATH, &Path)))
			{
				lstrcpynW(File, Path, _countof(File));
				CoTaskMemFree(Path);
			}
			IShellItem_Release(Result);
		}
	}
	IFileDialog_Release(Dialog);

	if (File[0] == 0)
	{
		return;
	}

	WCHAR IniPath[MAX_PATH];
	const BOOL IniTemporary = Config__PrepareIni(File, IniPath);   // UTF-8 files are read from a temporary UTF-16 copy

	// a file without the wcap section is not a settings file
	WCHAR Keys[64];
	if (GetPrivateProfileStringW(INI_SECTION, NULL, L"", Keys, _countof(Keys), IniPath) == 0)
	{
		if (IniTemporary)
		{
			DeleteFileW(IniPath);
		}
		MessageBoxW(Window, TR(L"This file has no Wcap Enhanced settings.", L"В этом файле нет настроек Wcap Enhanced."), TR(L"Load .ini", L"Загрузка .ini"), MB_OK | MB_ICONWARNING);
		return;
	}

	Config Loaded;
	Config_Defaults(&Loaded);
	const DWORD Language = gLanguage;   // Config_Load switches the interface language to the one of the file, keep the current one
	gConfigImporting = TRUE;
	Config_Load(&Loaded, IniPath);
	gConfigImporting = FALSE;
	if (IniTemporary)
	{
		DeleteFileW(IniPath);
	}
	gLanguage = Language;
	Loaded.Language = Language;

	gDlgExtra.Valid             = TRUE;
	gDlgExtra.TimerStatic       = Loaded.TimerStatic;
	gDlgExtra.TimerNoHide       = Loaded.TimerNoHide;
	gDlgExtra.TimerGpuPrewarm   = Loaded.TimerGpuPrewarm;
	gDlgExtra.FlushEachSlot     = Loaded.FlushEachSlot;
	gDlgExtra.EncoderDiag       = Loaded.EncoderDiag;
	gDlgExtra.TimerPresentMode  = Loaded.TimerPresentMode;

	Config__SetDialogValues(Window, &Loaded);
	Config__UpdatePresentMonFolderLock(Window);
	Config__RefreshFit(Window, &Loaded);
	Config__CancelShortcutCapture(Window);

	// these have no controls, so say what came with the file
	WCHAR Text[256];
	StrFormat(Text, TR(L"Loaded. Applied with OK:\nTimerPresentMode=%u, TimerNoHide=%d, TimerStatic=%d, TimerGpuPrewarm=%d, FlushEachSlot=%d, EncoderDiag=%d",
		L"Загружено. Применится по OK:\nTimerPresentMode=%u, TimerNoHide=%d, TimerStatic=%d, TimerGpuPrewarm=%d, FlushEachSlot=%d, EncoderDiag=%d"),
		(unsigned)Loaded.TimerPresentMode, (int)Loaded.TimerNoHide, (int)Loaded.TimerStatic, (int)Loaded.TimerGpuPrewarm, (int)Loaded.FlushEachSlot, (int)Loaded.EncoderDiag);
	MessageBoxW(Window, Text, TR(L"Load .ini", L"Загрузка .ini"), MB_OK | MB_ICONINFORMATION);
}

static LRESULT CALLBACK Config__DialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_APP + 231)
	{
		Dx11_Notice(Window);
		return TRUE;
	}
	if (Message == WM_INITDIALOG)
	{
		Config* C = (Config*)LParam;
		SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)C);
		gDlgExtra.Valid = FALSE;

		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"H264 / AVC");
		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"H265 / HEVC");
		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"AV1");

		Config__FillMicCombo(Window);

		SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"AAC");
		SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"FLAC");

		SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_ADDSTRING, 0, (LPARAM)L"1");
		SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_ADDSTRING, 0, (LPARAM)L"2");

		SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_ADDSTRING, 0, (LPARAM)L"44100");
		SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_ADDSTRING, 0, (LPARAM)L"48000");

		Config__RefillSimpleCombos(Window);
		Config__ApplyTexts(Window);

		Config__SetDialogValues(Window, C);
		Config__SetOpenFolderIcons(Window);
		Config__UpdatePresentMonFolderLock(Window);
		Config__RefreshFit(Window, C);
		Config__CreateMicMeter(Window);
		Config__CreateHints(Window);
		gDark = C->DarkTheme;
		Dark_Apply(Window);

		SetForegroundWindow(Window);
		PostMessageW(Window, WM_APP + 231, 0, 0); // after the window is on screen
		gDialogWindow = Window;
		gConfigShortcut.Control = 0;
		Config__ShortcutHookOff();
		return TRUE;
	}
	else if (Message == WM_DESTROY)
	{
		gDialogWindow = NULL;
		Config__StopMicTest(Window);

		// language is kept only when dialog was accepted, OK copies it to config
		Config* C = (Config*)GetWindowLongPtrW(Window, GWLP_USERDATA);
		if (C)
		{
			gLanguage = C->Language;
			gDark = C->DarkTheme;
		}
	}
	else if (Message == WM_TIMER && WParam == ID_MIC_TIMER)
	{
		if (gMicTest.Active)
		{
			MicTest_Update(&gMicTest);

			// meter shows -60..0 dB
			int Pos = (int)((gMicTest.LevelDb + 60.0f) * (100.0f / 60.0f));
			SendDlgItemMessageW(Window, ID_MIC_METER, PBM_SETPOS, (WPARAM)(Pos < 0 ? 0 : Pos > 100 ? 100 : Pos), 0);

			if (atomic_load(&gMicTest.Capture.FailedHr) != 0)
			{
				// microphone was unplugged or reset
				Config__StopMicTest(Window);
			}
		}
		return TRUE;
	}
	else if (Message == WM_DRAWITEM)
	{
		DRAWITEMSTRUCT* Draw = (DRAWITEMSTRUCT*)LParam;
		if (Draw->CtlID == ID_THEME)
		{
			Dark_DrawButton(Draw->hDC, &Draw->rcItem);
			return TRUE;
		}
		if (Draw->CtlID == ID_LANGUAGE)
		{
			Config__DrawFlag(Draw->hDC, &Draw->rcItem, gLanguage);
			return TRUE;
		}
	}
	else if (Message == WM_NOTIFY)
	{
		NMHDR* Header = (NMHDR*)LParam;
		if (Header->code == TTN_GETDISPINFOW)
		{
			NMTTDISPINFOW* Info = (NMTTDISPINFOW*)LParam;
			size_t Index = (size_t)Info->lParam;
			if (Index < _countof(gHints))
			{
				LPCWSTR Text = TR(gHints[Index].En, gHints[Index].Ru);
				if (gHints[Index].Id == ID_VIDEO_QUALITY && gDlgQualitySlot == CONFIG_RATE_QP)
				{
					Text = TR(gHintQpEn, gHintQpRu);
				}
				Info->lpszText = (LPWSTR)Text;
			}
			return TRUE;
		}
	}
	else if (Message == WM_COMMAND)
	{
		Config* C = (Config*)GetWindowLongPtrW(Window, GWLP_USERDATA);
		int Control = LOWORD(WParam);
		if (!gDlgLoading)
		{
			// limits switch the automatic mode on and off; anything that changes the budget or presence of audio recalculates automatic values
			WORD Code = HIWORD(WParam);
			if (((Control == ID_LIMIT_LENGTH + 1 || Control == ID_LIMIT_SIZE + 1) && Code == EN_CHANGE) ||
				((Control == ID_LIMIT_LENGTH || Control == ID_LIMIT_SIZE) && Code == BN_CLICKED) ||
				(gDlgFitActive && Control == ID_AUDIO_CAPTURE && Code == BN_CLICKED) ||
				(gDlgFitActive && (Control == ID_AUDIO_MIC || Control == ID_AUDIO_MIC_MODE) && Code == CBN_SELCHANGE))
			{
				if (Control == ID_LIMIT_LENGTH || Control == ID_LIMIT_SIZE)
				{
					// value field must be enabled before the check below
					Config__UpdateLimitControls(Window);
				}
				Config__RefreshFit(Window, C);
			}
		}
		if (Control == ID_OK)
		{
			Config__RememberPreset(Window);

			// capture
			C->MouseCursor              = IsDlgButtonChecked(Window, ID_MOUSE_CURSOR);
			C->OnlyClientArea           = IsDlgButtonChecked(Window, ID_ONLY_CLIENT_AREA);
			C->ShowRecordingBorder      = IsDlgButtonChecked(Window, ID_SHOW_RECORDING_BORDER);
			C->ShowTimer                = IsDlgButtonChecked(Window, ID_SHOW_TIMER);
			C->RecordTimer              = IsDlgButtonChecked(Window, ID_RECORD_TIMER);
			C->VideoLogRecord           = IsDlgButtonChecked(Window, ID_VIDEO_LOG_RECORD);
			C->PresentMonRecord         = IsDlgButtonChecked(Window, ID_PRESENTMON_RECORD);
			C->ShowTimerSize            = IsDlgButtonChecked(Window, ID_SHOW_TIMER_SIZE);
			C->ShowTimerClock           = IsDlgButtonChecked(Window, ID_SHOW_TIMER_CLOCK);
			C->Overlay                  = gDlgOverlay;
			ConfigOverlay_Sanitize(&C->Overlay);
			C->KeepRoundedWindowCorners = IsDlgButtonChecked(Window, ID_ROUNDED_CORNERS);
			C->IncludeSecondaryWindows  = IsDlgButtonChecked(Window, ID_INCLUDE_SECONDARY_WINDOWS);
			C->HardwareEncoder          = Config__EncHardware(Window);
			{
				BOOL Integrated;
				Config__EncGpuGet(Window, &Integrated, &C->HardwareGpuVendor, &C->HardwareGpuDevice);
				C->HardwarePreferIntegrated = Integrated;
			}

			// output
			GetDlgItemTextW(Window, ID_OUTPUT_FOLDER, C->OutputFolder, _countof(C->OutputFolder));
			Config__ReadLogFolder(Window, ID_LOG_FOLDER, FALSE, C->LogFolder, _countof(C->LogFolder));
			Config__ReadLogFolder(Window, ID_PM_LOG_FOLDER, TRUE, C->PresentMonLogFolder, _countof(C->PresentMonLogFolder));
			GetDlgItemTextW(Window, ID_RECORDING_NAME, C->RecordingName, _countof(C->RecordingName));
			Config__SanitizeRecordingName(C->RecordingName);
			C->WindowNameInFile  = IsDlgButtonChecked(Window, ID_WINDOW_NAME);
			C->RunAtStartup      = IsDlgButtonChecked(Window, ID_RUN_AT_STARTUP);
			C->FragmentedOutput  = IsDlgButtonChecked(Window, ID_FRAGMENTED_MP4);
			C->EnableLimitLength = IsDlgButtonChecked(Window, ID_LIMIT_LENGTH);
			C->EnableLimitSize   = IsDlgButtonChecked(Window, ID_LIMIT_SIZE);
			C->LimitLength       = GetDlgItemInt(Window,      ID_LIMIT_LENGTH + 1, NULL, FALSE);
			C->LimitSize         = Config__GetDlgDouble(Window, ID_LIMIT_SIZE + 1, 0.0);
			// video
			C->GammaCorrectResize      = IsDlgButtonChecked(Window, ID_VIDEO_GAMMA_RESIZE);
			C->ImprovedColorConversion = IsDlgButtonChecked(Window, ID_VIDEO_IMPROVED_CONVERT);
			C->VideoFpsMode            = (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_FPS_MODE, CB_GETCURSEL, 0, 0) == CONFIG_FPS_VARIABLE ? CONFIG_FPS_VARIABLE : CONFIG_FPS_CONSTANT;
			C->FitPreferSmooth          = gDlgFitSmooth;
			C->VideoCodec              = (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_CODEC,   CB_GETCURSEL, 0, 0);
			C->VideoProfile            = Config__GetSelectedVideoProfile(Window);
			C->VideoMaxWidth           = GetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH,     NULL, FALSE);
			C->VideoMaxHeight          = GetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT,    NULL, FALSE);
			Config__StashFpsEdit(Window);
			C->VideoMaxFramerate       = gDlgFpsConst;
			C->VideoMaxFramerateVfr    = gDlgFpsVfr;
			C->VideoBitrate            = GetDlgItemInt(Window, ID_VIDEO_BITRATE,       NULL, FALSE);
			C->VideoRateMode           = gDlgFitActive ? gDlgSavedRateMode : Config__RateIndexToMode(SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_GETCURSEL, 0, 0));
			Config__StashQualityEdit(Window);
			C->VideoQuality            = gDlgQualityValue;
			C->VideoQp                 = gDlgQpValue;
			// audio
			C->CaptureAudio          = IsDlgButtonChecked(Window, ID_AUDIO_CAPTURE);
			C->ApplicationLocalAudio = IsDlgButtonChecked(Window, ID_AUDIO_APPLICATION_LOCAL);
			{
				LRESULT MicIndex = SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_GETCURSEL, 0, 0);
				C->MicEnabled = MicIndex > 0;
				LRESULT MicModeIndex = SendDlgItemMessageW(Window, ID_AUDIO_MIC_MODE, CB_GETCURSEL, 0, 0);
				C->MicMode = (MicModeIndex >= CONFIG_MIC_MIX && MicModeIndex <= CONFIG_MIC_BOTH) ? (DWORD)MicModeIndex : CONFIG_MIC_MIX;
				if (MicIndex == 1)
				{
					C->MicDevice[0] = 0;
				}
				else if (MicIndex >= 2 && (UINT)(MicIndex - 2) < gMicDeviceCount)
				{
					StrCpyNW(C->MicDevice, gMicDevices[MicIndex - 2].Id, _countof(C->MicDevice));
				}
			}
			C->MicVolume  = Config__GetVolumeValue(Window, ID_MIC_VOLUME, MIC_FX_VOLUME_MAX, MIC_FX_VOLUME_DEFAULT);
			C->GameVolume = Config__GetVolumeValue(Window, ID_GAME_VOLUME, GAME_VOLUME_MAX, GAME_VOLUME_DEFAULT);
			C->AudioCodec            = (DWORD)SendDlgItemMessageW(Window, ID_AUDIO_CODEC,    CB_GETCURSEL, 0, 0);
			C->AudioChannels         = (DWORD)SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_GETCURSEL, 0, 0) + 1;
			C->AudioSamplerate       = gAudioSamplerates[SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_GETCURSEL, 0, 0)];
			if (C->AudioCodec == CONFIG_AUDIO_AAC)
			{
				C->AudioBitrate = gAudioBitrates[SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_GETCURSEL, 0, 0)];
			}
			if (gDlgFitActive)
			{
				// fields show automatic values in fit mode, keep what user had set
				C->VideoMaxWidth     = gDlgManual.MaxWidth;
				C->VideoMaxHeight    = gDlgManual.MaxHeight;
				if (gDlgFpsSlot == CONFIG_FPS_VARIABLE) C->VideoMaxFramerateVfr = gDlgManual.MaxFramerate; else C->VideoMaxFramerate = gDlgManual.MaxFramerate;
				C->VideoBitrate      = gDlgManual.Bitrate;
				C->AudioCodec        = gDlgManual.AudioCodec;
				C->AudioBitrate      = gDlgManual.AudioBitrate;
			}
			// shortcuts
			C->ShortcutMonitor = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_MONITOR), GWLP_USERDATA);
			C->ShortcutWindow  = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_WINDOW),  GWLP_USERDATA);
			C->ShortcutRegion  = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_REGION),  GWLP_USERDATA);
			C->ShortcutWindowRegion = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_WINDOW_REGION), GWLP_USERDATA);
			C->ShortcutPause   = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_PAUSE),   GWLP_USERDATA);
			C->ShortcutMicMute = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_MIC_MUTE), GWLP_USERDATA);
			// interface
			C->Language = gLanguage;
			C->DarkTheme = gDark;

			if (gDlgExtra.Valid)
			{
				C->TimerStatic      = gDlgExtra.TimerStatic;
				C->TimerNoHide      = gDlgExtra.TimerNoHide;
				C->TimerGpuPrewarm  = gDlgExtra.TimerGpuPrewarm;
				C->FlushEachSlot    = gDlgExtra.FlushEachSlot;
				C->EncoderDiag      = gDlgExtra.EncoderDiag;
				C->TimerPresentMode = gDlgExtra.TimerPresentMode;
				gDlgExtra.Valid = FALSE;
			}

			Config__StopMicTest(Window);
			EndDialog(Window, TRUE);
			return TRUE;
		}
		else if (Control == ID_CANCEL)
		{
			Config__StopMicTest(Window);
			EndDialog(Window, FALSE);
			return TRUE;
		}
		else if (Control == ID_DEFAULTS)
		{
			Config DefaultConfig;
			Config_Defaults(&DefaultConfig);
			Config__SetDialogValues(Window, &DefaultConfig);
			Config__UpdatePresentMonFolderLock(Window);
			Config__RefreshFit(Window, &DefaultConfig);
			Config__CancelShortcutCapture(Window);
			return TRUE;
		}
		else if (Control == ID_LOAD_INI && HIWORD(WParam) == BN_CLICKED)
		{
			Config__LoadIniIntoDialog(Window);
			return TRUE;
		}
		else if ((Control == CONFIG_FOLDER_OPEN_ID(ID_OUTPUT_FOLDER) || Control == CONFIG_FOLDER_OPEN_ID(ID_LOG_FOLDER) || Control == CONFIG_FOLDER_OPEN_ID(ID_PM_LOG_FOLDER)) && HIWORD(WParam) == BN_CLICKED)
		{
			Config__OpenFolder(Window, ID_OUTPUT_FOLDER + (Control - CONFIG_FOLDER_OPEN_ID(ID_OUTPUT_FOLDER)) * 2);
			return TRUE;
		}
		else if (Control == ID_THEME && HIWORD(WParam) == BN_CLICKED)
		{
			gDark = !gDark;
			Dark_Apply(Window);
			return TRUE;
		}
		else if (Control == ID_LANGUAGE && HIWORD(WParam) == BN_CLICKED)
		{
			gLanguage = gLanguage == LANG_RU ? LANG_EN : LANG_RU;
			Config__ApplyLanguage(Window);
			Config__RefreshFit(Window, C);
			return TRUE;
		}
		else if (Control == ID_VIDEO_CODEC && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_GETCURSEL, 0, 0);
			Config__UpdateVideoProfiles(Window, (DWORD)Index);
			Config__EncCheck(Window);
			Config__RefreshFit(Window, C);
			return TRUE;
		}
		else if (Control == ID_GPU_ENCODER && HIWORD(WParam) == CBN_DROPDOWN)
		{
			Config__EncMark(Window);
			return TRUE;
		}
		else if (Control == ID_GPU_ENCODER && HIWORD(WParam) == CBN_SELCHANGE)
		{
			Config__EncCheck(Window);
			return TRUE;
		}
		else if (Control == ID_VIDEO_PROFILE && HIWORD(WParam) == CBN_SELCHANGE)
		{
			Config__RefreshFit(Window, C);
			return TRUE;
		}
		else if (Control == ID_VIDEO_FIT_HINT && HIWORD(WParam) == BN_CLICKED)
		{
			Config__ShowFitOptions(Window, C);
			return TRUE;
		}
		else if (Control == ID_AUDIO_MIC && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_AUDIO_MIC, CB_GETCURSEL, 0, 0);
			EnableWindow(GetDlgItem(Window, ID_AUDIO_MIC_MODE), Index > 0);
			Config__StopMicTest(Window);
			Config__UpdateMicFxControls(Window);
			return TRUE;
		}
		else if (Control == ID_MIC_TEST && HIWORD(WParam) == BN_CLICKED)
		{
			if (gMicTest.Active)
			{
				Config__StopMicTest(Window);
			}
			else
			{
				Config__StartMicTest(Window);
			}
			return TRUE;
		}
		else if ((Control == ID_MIC_VOLUME || Control == ID_GAME_VOLUME) && HIWORD(WParam) == EN_KILLFOCUS)
		{
			// show the value that is really used, so typing 999 visibly becomes the largest allowed value
			DWORD V = Control == ID_MIC_VOLUME ?
				Config__GetVolumeValue(Window, ID_MIC_VOLUME, MIC_FX_VOLUME_MAX, MIC_FX_VOLUME_DEFAULT) :
				Config__GetVolumeValue(Window, ID_GAME_VOLUME, GAME_VOLUME_MAX, GAME_VOLUME_DEFAULT);
			SetDlgItemInt(Window, Control, V, FALSE);
			return TRUE;
		}
		else if (Control == ID_MIC_VOLUME && HIWORD(WParam) == EN_CHANGE)
		{
			// live: what you hear in the test follows the field
			Config__ApplyMicTestParams(Window);
			return TRUE;
		}
		else if (Control == ID_SOURCE_FOLDER && HIWORD(WParam) == BN_CLICKED)
		{
			Config__OpenAppFolder(Window);
		}
		else if (Control == ID_PRESENTMON_RECORD && HIWORD(WParam) == BN_CLICKED)
		{
			if (IsDlgButtonChecked(Window, ID_PRESENTMON_RECORD))
			{
				if (!PresentMon_FindExe(NULL))
				{
					// not installed: the box stays off, tick it again when PresentMon is in place
					CheckDlgButton(Window, ID_PRESENTMON_RECORD, BST_UNCHECKED);
					PresentMon_Offer(Window);
				}
				else if (!PresentMon_CanTrace())
				{
					MessageBoxW(Window, TR(L"PresentMon needs administrator rights: run Wcap Enhanced as administrator, or add your user to the \"Performance Log Users\" group.",
						L"Для PresentMon нужны права администратора: запустите Wcap Enhanced от администратора или добавьте пользователя в группу \"Пользователи журнала производительности\"."),
						L"Wcap Enhanced - PresentMon", MB_OK | MB_ICONWARNING);
				}
			}
			Config__UpdatePresentMonFolderLock(Window);   // PresentMon may have been downloaded just now
			return TRUE;
		}
		else if (Control == ID_OVERLAY && HIWORD(WParam) == BN_CLICKED)
		{
			Config__ShowOverlayDialog(Window, &gDlgOverlay);
			return TRUE;
		}
		else if (Control == ID_VIDEO_FPS_MODE && HIWORD(WParam) == CBN_SELCHANGE)
		{
			Config__SwitchFpsMode(Window, (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_FPS_MODE, CB_GETCURSEL, 0, 0));
			return TRUE;
		}
		else if (Control == ID_VIDEO_PRESET && HIWORD(WParam) == CBN_SELCHANGE)
		{
			Config__ApplyPreset(Window, (DWORD)SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_GETCURSEL, 0, 0));
			Config__RefreshFit(Window, C);
			Config__UpdatePresetButtons(Window);
			return TRUE;
		}
		else if (Control == ID_VIDEO_PRESET + 1 && HIWORD(WParam) == BN_CLICKED)
		{
			// save what is in the dialog now as a preset of the user (the name that already exists is replaced)
			if (!gDlgFitActive && Config__AskPresetName(Window))
			{
				ConfigUserPreset Preset = { 0 };
				lstrcpynW(Preset.Name, gPresetName, _countof(Preset.Name));
				Config__CaptureUserPreset(Window, &Preset);

				int Position = Config__StoreUserPreset(&Preset);
				if (Position < 0)
				{
					MessageBoxW(Window, TR(L"Too many presets, delete one first.", L"Слишком много пресетов, сначала удалите один."), TR(L"Preset", L"Пресет"), MB_OK | MB_ICONWARNING);
				}
				else
				{
					Config__SaveUserPresets();
					Config__FillPresetCombo(Window);
					SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_SETCURSEL, Position, 0);
					Config__UpdatePresetButtons(Window);
				}
			}
			return TRUE;
		}
		else if (Control == ID_VIDEO_PRESET + 2 && HIWORD(WParam) == BN_CLICKED)
		{
			LRESULT Selected = SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_GETCURSEL, 0, 0);
			if (Selected >= CONFIG_PRESET_FIRST_USER && (DWORD)(Selected - CONFIG_PRESET_FIRST_USER) < gUserPresetCount)
			{
				WCHAR Text[128];
				StrFormat(Text, TR(L"Delete preset \"%ls\"?", L"Удалить пресет «%ls»?"), gUserPresets[Selected - CONFIG_PRESET_FIRST_USER].Name);
				if (MessageBoxW(Window, Text, TR(L"Preset", L"Пресет"), MB_YESNO | MB_ICONQUESTION) == IDYES)
				{
					Config__DeleteUserPreset((DWORD)(Selected - CONFIG_PRESET_FIRST_USER));
					Config__SaveUserPresets();
					SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_SETCURSEL, (WPARAM)-1, 0);
					Config__FillPresetCombo(Window);
					Config__UpdatePresetButtons(Window);
				}
			}
			return TRUE;
		}
		else if (Control == ID_VIDEO_RATE_MODE && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_VIDEO_RATE_MODE, CB_GETCURSEL, 0, 0);
			Config__UpdateRateModeControls(Window, Config__RateIndexToMode(Index));
			Config__RefreshFit(Window, C);
			return TRUE;
		}
		else if (Control == ID_AUDIO_CODEC && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_GETCURSEL, 0, 0);
			Config__UpdateAudioBitrate(Window, (DWORD)Index, C->AudioBitrate);
			return TRUE;
		}
		else if ((Control == ID_LIMIT_LENGTH || Control == ID_LIMIT_SIZE) && HIWORD(WParam) == BN_CLICKED)
		{
			Config__UpdateLimitControls(Window);
			return TRUE;
		}
		else if (Control == ID_OUTPUT_FOLDER + 1 || Control == ID_LOG_FOLDER + 1 || Control == ID_PM_LOG_FOLDER + 1)
		{
			const int EditId = Control - 1;   // the edit with the path is just before its button
			// this expects caller has called CoInitializeEx with single or apartment-threaded model
			IFileDialog* Dialog;
			HR(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC, &IID_IFileDialog, &Dialog));

			WCHAR Text[MAX_PATH];
			GetDlgItemTextW(Window, EditId, Text, _countof(Text));

			IShellItem* Folder;
			if (SUCCEEDED(SHCreateItemFromParsingName(Text, NULL, &IID_IShellItem, &Folder)))
			{
				HR(IFileDialog_SetFolder(Dialog, Folder));
				IShellItem_Release(Folder);
			}

			HR(IFileDialog_SetOptions(Dialog, FOS_NOCHANGEDIR | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST));
			if (SUCCEEDED(IFileDialog_Show(Dialog, Window)) && SUCCEEDED(IFileDialog_GetResult(Dialog, &Folder)))
			{
				LPWSTR Path;
				if (SUCCEEDED(IShellItem_GetDisplayName(Folder, SIGDN_FILESYSPATH, &Path)))
				{
					SetDlgItemTextW(Window, EditId, Path);
					CoTaskMemFree(Path);
				}
				IShellItem_Release(Folder);
			}
			IFileDialog_Release(Dialog);

			return TRUE;
		}
		else if ((Control == ID_SHORTCUT_MONITOR ||
		          Control == ID_SHORTCUT_WINDOW ||
		          Control == ID_SHORTCUT_REGION ||
		          Control == ID_SHORTCUT_WINDOW_REGION ||
		          Control == ID_SHORTCUT_PAUSE ||
		          Control == ID_SHORTCUT_MIC_MUTE) && HIWORD(WParam) == BN_CLICKED)
		{
			if (gConfigShortcut.Control == 0)
			{
				SetDlgItemTextW(Window, Control, TR(L"Press keys...", L"Нажмите клавиши..."));

				gConfigShortcut.Control = Control;
				gConfigShortcut.Config = C;

				HWND ControlWindow = GetDlgItem(Window, Control);
				gConfigShortcut.WindowProc = (WNDPROC)GetWindowLongPtrW(ControlWindow, GWLP_WNDPROC);
				SetWindowLongPtrW(ControlWindow, GWLP_WNDPROC, (LONG_PTR)&Config__ShortcutProc);
				Config__ShortcutHookOn();
				DisableHotKeys();
			}
		}
	}
	return FALSE;
}

typedef struct {
	int Left;
	int Top;
	int Width;
	int Height;
} Config__DialogRect;

typedef struct {
	const char* Text;
	const WORD Id;
	const WORD Item;
	const DWORD Width;
	const char* Text2;   // text of second checkbox (ITEM_CHECKBOX2)
	const char* Text3;   // ITEM_CHECKBOX3
	const WORD Id3;
	const DWORD Width2;
} Config__DialogItem;

typedef struct {
	const char* Caption;
	const Config__DialogRect Rect;
	const Config__DialogItem* Items;
} Config__DialogGroup;

typedef struct {
	const char* Title;
	const char* Font;
	const WORD FontSize;
	const Config__DialogGroup* Groups;
} Config__DialogLayout;

static void* Config__Align(BYTE* Data, SIZE_T Size)
{
	SIZE_T Pointer = (SIZE_T)Data;
	return Data + ((Pointer + Size - 1) & ~(Size - 1)) - Pointer;
}

static BYTE* Config__DoDialogItem(BYTE* Data, LPCSTR Text, WORD Id, WORD Control, DWORD Style, int x, int y, int w, int h)
{
	Data = Config__Align(Data, sizeof(DWORD));

	*(DLGITEMTEMPLATE*)Data = (DLGITEMTEMPLATE)
	{
		.style = Style | WS_CHILD | WS_VISIBLE,
		.x = x,
		.y = y + (Control == CONTROL_STATIC ? 2 : 0),
		.cx = w,
		.cy = h - (Control == CONTROL_EDIT ? 2 : 0) - (Control == CONTROL_STATIC ? 2 : 0),
		.id = Id,
	};
	Data += sizeof(DLGITEMTEMPLATE);

	// window class
	Data = Config__Align(Data, sizeof(WORD));
	*(WORD*)Data = 0xffff;
	Data += sizeof(WORD);
	*(WORD*)Data = Control;
	Data += sizeof(WORD);

	// item text
	Data = Config__Align(Data, sizeof(WCHAR));
	DWORD ItemChars = MultiByteToWideChar(CP_UTF8, 0, Text, -1, (WCHAR*)Data, 128);
	Data += ItemChars * sizeof(WCHAR);

	// create extras
	Data = Config__Align(Data, sizeof(WORD));
	*(WORD*)Data = 0;
	Data += sizeof(WORD);

	return Data;
}

static void Config__DoDialogLayout(const Config__DialogLayout* Layout, BYTE* Data, SIZE_T DataSize)
{
	BYTE* End = Data + DataSize;

	// header
	DLGTEMPLATE* Dialog = (void*)Data;
	Data += sizeof(DLGTEMPLATE);

	// menu
	Data = Config__Align(Data, sizeof(WCHAR));
	*(WCHAR*)Data = 0;
	Data += sizeof(WCHAR);

	// window class
	Data = Config__Align(Data, sizeof(WCHAR));
	*(WCHAR*)Data = 0;
	Data += sizeof(WCHAR);

	// title
	Data = Config__Align(Data, sizeof(WCHAR));
	DWORD TitleChars = MultiByteToWideChar(CP_UTF8, 0, Layout->Title, -1, (WCHAR*)Data, 128);
	Data += TitleChars * sizeof(WCHAR);

	// font size
	Data = Config__Align(Data, sizeof(WORD));
	*(WORD*)Data = Layout->FontSize;
	Data += sizeof(WORD);

	// font name
	Data = Config__Align(Data, sizeof(WCHAR));
	DWORD FontChars = MultiByteToWideChar(CP_UTF8, 0, Layout->Font, -1, (WCHAR*)Data, 128);
	Data += FontChars * sizeof(WCHAR);

	int ItemCount = 5; // OK, Cancel, Defaults, flag, theme

	int ButtonX = PADDING + COL10W + COL11W + PADDING - 3 * (PADDING + BUTTON_WIDTH);
	int ButtonY = PADDING + ROW0H + ROW1H + ROW2H + PADDING;

	DLGITEMTEMPLATE* OkData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "OK", ID_OK, CONTROL_BUTTON, WS_TABSTOP | BS_DEFPUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	DLGITEMTEMPLATE* CancelData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "Cancel", ID_CANCEL, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	DLGITEMTEMPLATE* DefaultsData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "Defaults", ID_DEFAULTS, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	// language: small owner-drawn flag button in bottom left corner, only the flag itself switches the language
	Data = Config__DoDialogItem(Data, "", ID_LANGUAGE, CONTROL_BUTTON, BS_OWNERDRAW, PADDING, ButtonY + (ITEM_HEIGHT - FLAG_HEIGHT) / 2, FLAG_WIDTH, FLAG_HEIGHT);
	Data = Config__DoDialogItem(Data, "", ID_THEME, CONTROL_BUTTON, BS_OWNERDRAW, PADDING * 2 + FLAG_WIDTH, ButtonY + (ITEM_HEIGHT - FLAG_HEIGHT) / 2, FLAG_HEIGHT, FLAG_HEIGHT);

	for (const Config__DialogGroup* Group = Layout->Groups; Group->Caption; Group++)
	{
		int X = Group->Rect.Left + PADDING;
		int Y = Group->Rect.Top + PADDING;
		int W = Group->Rect.Width;
		int H = Group->Rect.Height;

		Data = Config__DoDialogItem(Data, Group->Caption, (WORD)(ID_GROUP_BASE + (int)(Group - Layout->Groups)), CONTROL_BUTTON, BS_GROUPBOX, X, Y, W, H);
		ItemCount++;

		X += PADDING;
		Y += ITEM_HEIGHT - PADDING;
		W -= 2 * PADDING;

		// a group with ITEM_NEWCOLUMN item is split into two equal columns
		const int FirstY = Y;
		for (const Config__DialogItem* Item = Group->Items; Item->Text; Item++)
		{
			if (Item->Item & ITEM_NEWCOLUMN)
			{
				W = (W - 3 * PADDING) / 2;
				break;
			}
		}

		for (const Config__DialogItem* Item = Group->Items; Item->Text; Item++)
		{
			if (Item->Item & ITEM_NEWCOLUMN)
			{
				X += W + 3 * PADDING;
				Y = FirstY;
			}

			int HasCheckbox  = !!(Item->Item & ITEM_CHECKBOX);
			int HasNumber    = !!(Item->Item & ITEM_NUMBER);
			int HasCombobox  = !!(Item->Item & ITEM_COMBOBOX);
			int OnlyCheckbox = !(Item->Item & ~(ITEM_CHECKBOX | ITEM_NEWCOLUMN));
			int HasHotKey    = !!(Item->Item & ITEM_HOTKEY);
			int HasText      = !!(Item->Item & ITEM_TEXT);

			int ItemX = X;
			int ItemW = W;
			int ItemId = Item->Id;

			if (HasCheckbox)
			{
				if (!OnlyCheckbox)
				{
					// reduce width so checbox can fit other control on the right
					ItemW = Item->Width;
				}
				if (ItemId == ID_MOUSE_CURSOR)
				{
					ItemW -= BUTTON_SMALL_WIDTH;
					Data = Config__DoDialogItem(Data, "...", ID_SOURCE_FOLDER, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ItemX + ItemW + 2, Y + 1, BUTTON_SMALL_WIDTH - 4, ITEM_HEIGHT - 3);
					ItemCount++;
				}
				Data = Config__DoDialogItem(Data, Item->Text, ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_AUTOCHECKBOX, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
				ItemId++;
				if (!OnlyCheckbox)
				{
					ItemX += Item->Width + PADDING;
					ItemW = W - (Item->Width + PADDING);
				}
			}

			if (Item->Item & ITEM_CHECKBOX2)
			{
				const int Third = Item->Item & ITEM_CHECKBOX3;
				Data = Config__DoDialogItem(Data, Item->Text2, ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_AUTOCHECKBOX, ItemX, Y, Third ? (int)Item->Width2 : ItemW, ITEM_HEIGHT);
				ItemCount++;
				if (Third)
				{
					Data = Config__DoDialogItem(Data, Item->Text3, Item->Id3, CONTROL_BUTTON, WS_TABSTOP | BS_AUTOCHECKBOX, ItemX + Item->Width2 + PADDING, Y, ItemW - Item->Width2 - PADDING, ITEM_HEIGHT);
					ItemCount++;
				}
			}

			if ((HasCombobox && !HasCheckbox) || (HasNumber || HasHotKey || HasText) && !HasCheckbox)
			{
				// label, only for controls without checkbox, or combobox
				int LabelW = (Item->Item & ITEM_PRESET) ? (int)Item->Width - 2 * (BUTTON_SMALL_WIDTH - 4) - 4 - ((Item->Item & ITEM_LOADINI) ? BUTTON_INI_WIDTH + 2 : 0) : (int)Item->Width;   // preset buttons sit at the end of the label column
				Data = Config__DoDialogItem(Data, Item->Text, (WORD)(Item->Id + 1000), CONTROL_STATIC, SS_NOTIFY, ItemX, Y, LabelW, ITEM_HEIGHT);
				ItemCount++;
				ItemX += Item->Width + PADDING;
				ItemW -= Item->Width + PADDING;
			}

			if (HasNumber)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_RIGHT | ES_AUTOHSCROLL | ((Item->Item & ITEM_DECIMAL) ? 0 : ES_NUMBER), ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (HasText)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (HasHotKey)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_BUTTON, WS_TABSTOP, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (HasCombobox)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_COMBOBOX, WS_TABSTOP | CBS_DROPDOWNLIST | CBS_HASSTRINGS, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;

				if (Item->Item & ITEM_PRESET)
				{
					// two small buttons at the end of the label column, so the list keeps the full width
					const int ButtonW = BUTTON_SMALL_WIDTH - 4;
					const int LabelEnd = ItemX - PADDING;
					Data = Config__DoDialogItem(Data, "+", ItemId + 1, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, LabelEnd - 2 * ButtonW - 2, Y + 1, ButtonW, ITEM_HEIGHT - 3);
					ItemCount++;
					Data = Config__DoDialogItem(Data, "-", ItemId + 2, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, LabelEnd - ButtonW, Y + 1, ButtonW, ITEM_HEIGHT - 3);
					ItemCount++;
					if (Item->Item & ITEM_LOADINI)
					{
						Data = Config__DoDialogItem(Data, ".ini", ID_LOAD_INI, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, LabelEnd - 2 * ButtonW - 2 - 2 - BUTTON_INI_WIDTH, Y + 1, BUTTON_INI_WIDTH, ITEM_HEIGHT - 3);
						ItemCount++;
					}
				}
			}

			if (Item->Item & ITEM_BUTTON)
			{
				Data = Config__DoDialogItem(Data, Item->Text, ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ItemX, Y, Item->Width, ITEM_HEIGHT);
				ItemCount++;

				// placeholder for the level meter, it is replaced with a progress bar when dialog opens
				Data = Config__DoDialogItem(Data, "", (WORD)(ItemId + 1), CONTROL_STATIC, SS_NOTIFY, ItemX + (int)Item->Width + PADDING, Y, ItemW - (int)Item->Width - PADDING, ITEM_HEIGHT);
				ItemCount++;
			}

			if (Item->Item & ITEM_FOLDER)
			{
				// label on the left (Width), then the edit with the path and the "..." button at the end
				int FolderX = X;
				int FolderW = W;
				if (Item->Text[0] && Item->Width)
				{
					Data = Config__DoDialogItem(Data, Item->Text, (WORD)(Item->Id + 1000), CONTROL_STATIC, SS_NOTIFY, X, Y, (int)Item->Width, ITEM_HEIGHT);
					ItemCount++;
					FolderX += (int)Item->Width + PADDING;
					FolderW -= (int)Item->Width + PADDING;
				}
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, FolderX, Y, FolderW - 2 * BUTTON_SMALL_WIDTH, ITEM_HEIGHT);
				ItemCount++;
				ItemId++;

				Data = Config__DoDialogItem(Data, "...", ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, FolderX + FolderW - BUTTON_SMALL_WIDTH + 2, Y + 1, BUTTON_SMALL_WIDTH - 4, ITEM_HEIGHT - 3);
				ItemCount++;

				// "open folder" button with a folder icon (set when the dialog opens), left of "..."
				Data = Config__DoDialogItem(Data, "", (WORD)CONFIG_FOLDER_OPEN_ID(Item->Id), CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON | BS_ICON, FolderX + FolderW - 2 * BUTTON_SMALL_WIDTH + 2 - 2 + 4, Y + 1, BUTTON_SMALL_WIDTH - 4, ITEM_HEIGHT - 3);
				ItemCount++;
			}

			Y += ITEM_HEIGHT;
		}
	}

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.cdit = ItemCount,
		.cx = PADDING + COL10W + PADDING + COL11W + PADDING,
		.cy = PADDING + ROW0H + PADDING + ROW1H + PADDING + ROW2H + ITEM_HEIGHT,
	};

	Assert(Data <= End);
}

void Config_Defaults(Config* C)
{
	*C = (Config)
	{
		// capture
		.MouseCursor = TRUE,
		.OnlyClientArea = TRUE,
		.ShowRecordingBorder = TRUE,
		.ShowTimer = TRUE,
		.RecordTimer = FALSE,
		.VideoLogRecord = FALSE,
		.PresentMonRecord = FALSE,
		.ShowTimerSize = TRUE,
		.TimerStatic = FALSE,
		.TimerNoHide = FALSE,
		.TimerPresentMode = 0,
		.TimerGpuPrewarm = TRUE,
		.FlushEachSlot = TRUE,
		.EncoderDiag = FALSE,
		.KeepRoundedWindowCorners = FALSE,
		.IncludeSecondaryWindows = FALSE,
		.HardwareEncoder = TRUE,
		.HardwarePreferIntegrated = TRUE,
		// output
		.WindowNameInFile = TRUE,
		.RunAtStartup = FALSE,
		.FragmentedOutput = FALSE,
		.EnableLimitLength = FALSE,
		.EnableLimitSize = FALSE,
		.LimitLength = 60,
		.LimitSize = 25,
		// video
		.GammaCorrectResize = FALSE,
		.ImprovedColorConversion = FALSE,
		.VideoFpsMode = CONFIG_FPS_VARIABLE,
		.VideoMaxFramerateVfr = 60,
		.VideoCodec = CONFIG_VIDEO_H264,
		.VideoProfile = CONFIG_VIDEO_MAIN,
		.VideoMaxWidth = 1920,
		.VideoMaxHeight = 1080,
		.VideoMaxFramerate = 60,
		.VideoBitrate = 16000,
		.VideoRateMode = CONFIG_RATE_BITRATE,
		.VideoQuality = 65,
		.VideoQp = 23,
		.FitSizeMB = 100,
		.FitDurationSec = 900,
		// audio
		.CaptureAudio = TRUE,
		.ApplicationLocalAudio = FALSE,
		.MicVolume = MIC_FX_VOLUME_DEFAULT,
		.GameVolume = GAME_VOLUME_DEFAULT,
		.AudioCodec = CONFIG_AUDIO_AAC,
		.AudioChannels = 2,
		.AudioSamplerate = 48000,
		.AudioBitrate = 160,
		// shortcuts
		.ShortcutMonitor = 0,
		.ShortcutWindow = 0,
		.ShortcutRegion = 0,
		.ShortcutWindowRegion = 0,
		.ShortcutPause = 0,
		// interface
		.Language = LANG_EN,
		.DarkTheme = FALSE,
	};
	// same look as "Reset" in the Overlay window; never list these values by position
	ConfigOverlay_Defaults(&C->Overlay);

	LPWSTR VideoFolder;
	HR(SHGetKnownFolderPath(&FOLDERID_Videos, KF_FLAG_DEFAULT, NULL, &VideoFolder));
	StrCpyNW(C->OutputFolder, VideoFolder, _countof(C->OutputFolder));
	CoTaskMemFree(VideoFolder);
}

static void Config__GetBool(LPCWSTR FileName, LPCWSTR Key, BOOL* Value)
{
	int Data = GetPrivateProfileIntW(INI_SECTION, Key, -1, FileName);
	if (Data >= 0)
	{
		*Value = Data != 0;
	}
}

static void Config__GetInt(LPCWSTR FileName, LPCWSTR Key, DWORD* Value, const DWORD* AllowedList)
{
	int Data = GetPrivateProfileIntW(INI_SECTION, Key, -1, FileName);
	if (Data >= 0)
	{
		if (AllowedList)
		{
			for (const DWORD* Allowed = AllowedList; *Allowed; ++Allowed)
			{
				if (*Allowed == Data)
				{
					*Value = Data;
					break;
				}
			}
		}
		else
		{
			*Value = Data;
		}
	}
}
static void Config__WriteInt(LPCWSTR FileName, LPCWSTR Key, DWORD Value);

// color is stored as RRGGBB in hex, like in html
static void Config__GetColor(LPCWSTR FileName, LPCWSTR Key, COLORREF* Value)
{
	WCHAR Text[32];
	GetPrivateProfileStringW(INI_SECTION, Key, L"", Text, _countof(Text), FileName);
	const WCHAR* Pos = Text;
	while (*Pos == L' ' || *Pos == L'#') Pos++;
	WCHAR* End;
	unsigned long V = wcstoul(Pos, &End, 16);
	if (End != Pos && V <= 0xFFFFFF)
	{
		*Value = RGB((V >> 16) & 0xFF, (V >> 8) & 0xFF, V & 0xFF);
	}
}

static void Config__WriteColor(LPCWSTR FileName, LPCWSTR Key, COLORREF Value)
{
	WCHAR Text[16];
	StrFormat(Text, L"%02X%02X%02X", GetRValue(Value), GetGValue(Value), GetBValue(Value));
	WritePrivateProfileStringW(INI_SECTION, Key, Text, FileName);
}

static void Config__GetDouble(LPCWSTR FileName, LPCWSTR Key, double* Value)
{
	WCHAR Text[64];
	GetPrivateProfileStringW(INI_SECTION, Key, L"", Text, _countof(Text), FileName);
	for (WCHAR* Ch = Text; *Ch; Ch++)
	{
		if (*Ch == L',') *Ch = L'.';
	}
	if (Text[0])
	{
		WCHAR* End;
		double Data = wcstod(Text, &End);
		if (End != Text && Data >= 0.0)
		{
			*Value = Data;
		}
	}
}
static void Config__GetStr(LPCWSTR FileName, LPCWSTR Key, DWORD* Value, const LPCWSTR* AllowedList)
{
	WCHAR Text[64];
	GetPrivateProfileStringW(INI_SECTION, Key, L"", Text, _countof(Text), FileName);
	if (Text[0])
	{
		for (const LPCWSTR* Allowed = AllowedList; *Allowed; ++Allowed)
		{
			if (StrCmpW(Text, *Allowed) == 0)
			{
				*Value = (DWORD)(Allowed - AllowedList);
				return;
			}
		}
	}
}

static void Config__ValidateVideoProfile(Config* C)
{
	const int* Profiles = gValidVideoProfiles[C->VideoCodec];
	DWORD LastProfile;
	for (int i=0; Profiles[i] != -1; i++)
	{
		LastProfile = Profiles[i];
		if (C->VideoProfile == LastProfile)
		{
			return;
		}
	}
	C->VideoProfile = LastProfile;
}

// autostart: value in HKCU Run key that points to this exe, no admin rights needed
#define CONFIG_STARTUP_KEY   L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define CONFIG_STARTUP_VALUE L"wcap"

static void Config__ApplyRunAtStartup(BOOL Enable)
{
	if (Enable)
	{
		// quoted full path of current exe, also refreshes entry when exe was moved
		WCHAR Path[MAX_PATH + 2];
		DWORD Length = GetModuleFileNameW(NULL, Path + 1, MAX_PATH);
		if (Length == 0 || Length >= MAX_PATH)
		{
			return;
		}
		Path[0] = L'"';
		Path[Length + 1] = L'"';
		Path[Length + 2] = 0;
		RegSetKeyValueW(HKEY_CURRENT_USER, CONFIG_STARTUP_KEY, CONFIG_STARTUP_VALUE, REG_SZ, Path, (DWORD)((Length + 3) * sizeof(WCHAR)));
	}
	else
	{
		RegDeleteKeyValueW(HKEY_CURRENT_USER, CONFIG_STARTUP_KEY, CONFIG_STARTUP_VALUE);
	}
}

void Config_Load(Config* C, LPCWSTR FileName)
{
	if (!gConfigImporting)
	{
		Config__LoadUserPresets(FileName);
	}

	// capture
	Config__GetBool(FileName, L"MouseCursor",              &C->MouseCursor);
	Config__GetBool(FileName, L"OnlyClientArea",           &C->OnlyClientArea);
	Config__GetBool(FileName, L"ShowRecordingBorder",      &C->ShowRecordingBorder);
	Config__GetBool(FileName, L"ShowTimer",                &C->ShowTimer);
	Config__GetBool(FileName, L"RecordTimer",              &C->RecordTimer);
	Config__GetBool(FileName, L"VideoLogRecord",           &C->VideoLogRecord);
	Config__GetBool(FileName, L"PresentMonRecord",         &C->PresentMonRecord);
	Config__GetBool(FileName, L"ShowTimerSize",            &C->ShowTimerSize);
	Config__GetBool(FileName, L"ShowTimerClock",           &C->ShowTimerClock);
	Config__GetBool(FileName, L"TimerStatic",              &C->TimerStatic);
	// invalid values are kept as they are: device creation reports them in the log instead of silently using auto
	C->Overlay.TimerGpu = GetPrivateProfileIntW(INI_SECTION, L"TimerGpu", TIMER_GPU_AUTO, FileName);
	C->Overlay.TimerGpuVendor = GetPrivateProfileIntW(INI_SECTION, L"TimerGpuVendor", 0, FileName);
	C->Overlay.TimerGpuDevice = GetPrivateProfileIntW(INI_SECTION, L"TimerGpuDevice", 0, FileName);
	Config__GetBool(FileName, L"TimerNoHide",              &C->TimerNoHide);
	{
		// 0..3, anything else is ignored and the default stays
		int Mode = GetPrivateProfileIntW(INI_SECTION, L"TimerPresentMode", -1, FileName);
		if (Mode >= 0 && Mode <= 3)
		{
			C->TimerPresentMode = (DWORD)Mode;
		}
	}
	Config__GetBool(FileName, L"TimerGpuPrewarm",          &C->TimerGpuPrewarm);
	Config__GetBool(FileName, L"FlushEachSlot",            &C->FlushEachSlot);
	Config__GetBool(FileName, L"EncoderDiag",              &C->EncoderDiag);
	Config__GetColor(FileName, L"BorderColor",             &C->Overlay.BorderColor);
	Config__GetInt(FileName, L"BorderOpacity",             &C->Overlay.BorderOpacity, NULL);
	Config__GetInt(FileName, L"BorderWidth",               &C->Overlay.BorderWidth, NULL);
	Config__GetInt(FileName, L"TimerCorner",               &C->Overlay.TimerCorner, NULL);
	Config__GetColor(FileName, L"TimerTextColor",          &C->Overlay.TimerText);
	Config__GetColor(FileName, L"TimerOverColor",          &C->Overlay.TimerOver);
	Config__GetColor(FileName, L"TimerBackColor",          &C->Overlay.TimerBack);
	Config__GetInt(FileName, L"OverlayUpdateMs",           &C->Overlay.UpdateMs, NULL);
	ConfigOverlay_Sanitize(&C->Overlay);
	Config__GetBool(FileName, L"KeepRoundedWindowCorners", &C->KeepRoundedWindowCorners);
	Config__GetBool(FileName, L"IncludeSecondaryWindows",  &C->IncludeSecondaryWindows);
	Config__GetBool(FileName, L"HardwareEncoder",          &C->HardwareEncoder);
	Config__GetBool(FileName, L"HardwarePreferIntegrated", &C->HardwarePreferIntegrated);
	C->HardwareGpuVendor = GetPrivateProfileIntW(INI_SECTION, L"HardwareGpuVendor", 0, FileName);
	C->HardwareGpuDevice = GetPrivateProfileIntW(INI_SECTION, L"HardwareGpuDevice", 0, FileName);
	// output
	WCHAR OutputFolder[MAX_PATH];
	GetPrivateProfileStringW(INI_SECTION, L"OutputFolder", L"", OutputFolder, _countof(OutputFolder), FileName);
	if (OutputFolder[0]) StrCpyW(C->OutputFolder, OutputFolder);
	GetPrivateProfileStringW(INI_SECTION, L"RecordingName", L"", C->RecordingName, _countof(C->RecordingName), FileName);
	Config__SanitizeRecordingName(C->RecordingName);
	GetPrivateProfileStringW(INI_SECTION, L"LogFolder", L"", C->LogFolder, _countof(C->LogFolder), FileName);
	GetPrivateProfileStringW(INI_SECTION, L"PresentMonLogFolder", L"", C->PresentMonLogFolder, _countof(C->PresentMonLogFolder), FileName);
	Config__GetBool(FileName, L"WindowNameInFile",  &C->WindowNameInFile);
	Config__GetBool(FileName, L"RunAtStartup",      &C->RunAtStartup);
	if (C->RunAtStartup && !gConfigImporting)
	{
		Config__ApplyRunAtStartup(TRUE);
	}
	Config__GetBool(FileName, L"FragmentedOutput",  &C->FragmentedOutput);
	Config__GetBool(FileName, L"EnableLimitLength", &C->EnableLimitLength);
	Config__GetBool(FileName, L"EnableLimitSize",   &C->EnableLimitSize);
	Config__GetInt(FileName,  L"LimitLength",       &C->LimitLength, NULL);
	Config__GetDouble(FileName, L"LimitSize",       &C->LimitSize);
	// video
	Config__GetBool(FileName, L"GammaCorrectResize",      &C->GammaCorrectResize);
	Config__GetBool(FileName, L"ImprovedColorConversion", &C->ImprovedColorConversion);
	Config__GetBool(FileName, L"FitPreferSmooth",          &C->FitPreferSmooth);
	Config__GetStr(FileName, L"VideoCodec",               &C->VideoCodec,        gVideoCodecs);
	Config__GetStr(FileName, L"VideoProfile",             &C->VideoProfile,      gVideoProfiles);
	Config__GetInt(FileName, L"VideoMaxWidth",            &C->VideoMaxWidth,     NULL);
	Config__GetInt(FileName, L"VideoMaxHeight",           &C->VideoMaxHeight,    NULL);
	Config__GetInt(FileName, L"VideoMaxFramerate",        &C->VideoMaxFramerate, NULL);
	Config__GetInt(FileName, L"VideoMaxFramerateVfr",     &C->VideoMaxFramerateVfr, NULL);
	Config__GetInt(FileName, L"VideoFramerateMode",        &C->VideoFpsMode, NULL);
	Config__GetInt(FileName, L"VideoBitrate",             &C->VideoBitrate,      NULL);
	Config__GetInt(FileName, L"VideoRateMode",            &C->VideoRateMode,     (DWORD[]) { 1, 2, 3, 0 });
	Config__GetInt(FileName, L"VideoQuality",             &C->VideoQuality,      NULL);
	Config__GetInt(FileName, L"VideoQp",                  &C->VideoQp,           NULL);
	Config__GetDouble(FileName, L"FitSizeMB",              &C->FitSizeMB);
	{
		// old config stored duration in minutes
		int OldMinutes = GetPrivateProfileIntW(INI_SECTION, L"FitDurationMin", -1, FileName);
		if (OldMinutes > 0)
		{
			C->FitDurationSec = (DWORD)OldMinutes * 60;
		}
	}
	Config__GetInt(FileName, L"FitDurationSec",           &C->FitDurationSec,    NULL);
	// audio
	Config__GetBool(FileName, L"CaptureAudio",          &C->CaptureAudio);
	Config__GetBool(FileName, L"ApplicationLocalAudio", &C->ApplicationLocalAudio);
	Config__GetBool(FileName, L"MicEnabled",            &C->MicEnabled);
	GetPrivateProfileStringW(INI_SECTION, L"MicDevice", L"", C->MicDevice, _countof(C->MicDevice), FileName);
	Config__GetInt(FileName, L"MicMode",               &C->MicMode,           (DWORD[]) { 1, 2, 0 });
	Config__GetInt(FileName, L"MicVolume",             &C->MicVolume,         NULL);
	Config__GetInt(FileName, L"GameVolume",            &C->GameVolume,        NULL);
	Config__GetStr(FileName, L"AudioCodec",             &C->AudioCodec,      gAudioCodecs);
	Config__GetInt(FileName, L"AudioChannels",          &C->AudioChannels,   (DWORD[]) { 1, 2, 0 });
	Config__GetInt(FileName, L"AudioSamplerate",        &C->AudioSamplerate, gAudioSamplerates);
	Config__GetInt(FileName, L"AudioBitrate",           &C->AudioBitrate,    gAudioBitrates);
	// shortcuts
	Config__GetInt(FileName, L"ShortcutMonitor", &C->ShortcutMonitor, NULL);
	Config__GetInt(FileName, L"ShortcutWindow",  &C->ShortcutWindow,  NULL);
	Config__GetInt(FileName, L"ShortcutRect",    &C->ShortcutRegion,  NULL);
	Config__GetInt(FileName, L"ShortcutWindowRect", &C->ShortcutWindowRegion, NULL);
	Config__GetInt(FileName, L"ShortcutPause",   &C->ShortcutPause,   NULL);
	Config__GetInt(FileName, L"ShortcutMicMute", &C->ShortcutMicMute, NULL);
	// interface
	{
		Config__GetBool(FileName, L"DarkTheme", &C->DarkTheme);
	WCHAR Language[16];
		GetPrivateProfileStringW(INI_SECTION, L"Language", L"", Language, _countof(Language), FileName);
		if (StrCmpIW(Language, L"RU") == 0) C->Language = LANG_RU;
		else if (StrCmpIW(Language, L"EN") == 0) C->Language = LANG_EN;
	}

	if (C->VideoRateMode == CONFIG_RATE_FIT)
	{
		// old "Fit to size" mode became the two limits: turn them on with the old values
		C->VideoRateMode = CONFIG_RATE_BITRATE;
		C->EnableLimitLength = TRUE;
		C->LimitLength = C->FitDurationSec ? C->FitDurationSec : 1;
		C->EnableLimitSize = TRUE;
		C->LimitSize = C->FitSizeMB >= 1.0 ? C->FitSizeMB : 1.0;
	}

	Config__ValidateVideoProfile(C);
	if (C->VideoQuality > 100) C->VideoQuality = 100;
	if (C->VideoQp > 51) C->VideoQp = 51;
	if (!(C->FitSizeMB >= 1.0)) C->FitSizeMB = 1.0;
	if (C->FitSizeMB > 1000000.0) C->FitSizeMB = 1000000.0;
	if (!(C->LimitSize >= 0.0)) C->LimitSize = 0.0;
	if (C->LimitSize > 1000000.0) C->LimitSize = 1000000.0;
	if (C->FitDurationSec == 0) C->FitDurationSec = 1;
	if (C->MicVolume > MIC_FX_VOLUME_MAX) C->MicVolume = MIC_FX_VOLUME_MAX;
	if (C->GameVolume > GAME_VOLUME_MAX) C->GameVolume = GAME_VOLUME_MAX;

	gLanguage = C->Language;
}

static void Config__WriteDouble(LPCWSTR FileName, LPCWSTR Key, double Value)
{
	WCHAR Text[64];
	StrFormat(Text, L"%g", Value);
	WritePrivateProfileStringW(INI_SECTION, Key, Text, FileName);
}
static void Config__WriteInt(LPCWSTR FileName, LPCWSTR Key, DWORD Value)
{
	WCHAR Text[64];
	StrFormat(Text, L"%u", Value);
	WritePrivateProfileStringW(INI_SECTION, Key, Text, FileName);
}

void Config_Save(Config* C, LPCWSTR FileName)
{
	// capture
	WritePrivateProfileStringW(INI_SECTION, L"MouseCursor",              C->MouseCursor              ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"OnlyClientArea",           C->OnlyClientArea           ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowRecordingBorder",      C->ShowRecordingBorder      ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowTimer",                C->ShowTimer                ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"RecordTimer",              C->RecordTimer              ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"VideoLogRecord",           C->VideoLogRecord           ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"PresentMonRecord",         C->PresentMonRecord         ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowTimerSize",            C->ShowTimerSize            ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowTimerClock",           C->ShowTimerClock           ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"TimerStatic",              C->TimerStatic              ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"TimerGpu", C->Overlay.TimerGpu);
	Config__WriteInt(FileName, L"TimerGpuVendor", C->Overlay.TimerGpuVendor);
	Config__WriteInt(FileName, L"TimerGpuDevice", C->Overlay.TimerGpuDevice);
	WritePrivateProfileStringW(INI_SECTION, L"TimerNoHide",              C->TimerNoHide              ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"TimerPresentMode", C->TimerPresentMode);
	WritePrivateProfileStringW(INI_SECTION, L"TimerGpuPrewarm",          C->TimerGpuPrewarm          ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"FlushEachSlot",            C->FlushEachSlot            ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"EncoderDiag",              C->EncoderDiag              ? L"1" : L"0", FileName);
	Config__WriteColor(FileName, L"BorderColor",      C->Overlay.BorderColor);
	Config__WriteInt(FileName, L"BorderOpacity",      C->Overlay.BorderOpacity);
	Config__WriteInt(FileName, L"BorderWidth",        C->Overlay.BorderWidth);
	Config__WriteInt(FileName, L"TimerCorner",        C->Overlay.TimerCorner);
	Config__WriteColor(FileName, L"TimerTextColor",   C->Overlay.TimerText);
	Config__WriteColor(FileName, L"TimerOverColor",   C->Overlay.TimerOver);
	Config__WriteColor(FileName, L"TimerBackColor",   C->Overlay.TimerBack);
	Config__WriteInt(FileName, L"OverlayUpdateMs",    C->Overlay.UpdateMs);
	WritePrivateProfileStringW(INI_SECTION, L"KeepRoundedWindowCorners", C->KeepRoundedWindowCorners ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"IncludeSecondaryWindows",  C->IncludeSecondaryWindows  ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"HardwareEncoder",          C->HardwareEncoder          ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"HardwarePreferIntegrated", C->HardwarePreferIntegrated ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"HardwareGpuVendor", C->HardwareGpuVendor);
	Config__WriteInt(FileName, L"HardwareGpuDevice", C->HardwareGpuDevice);
	// output
	WritePrivateProfileStringW(INI_SECTION, L"OutputFolder",      C->OutputFolder, FileName);
	WritePrivateProfileStringW(INI_SECTION, L"RecordingName",     C->RecordingName, FileName);
	WritePrivateProfileStringW(INI_SECTION, L"LogFolder",          C->LogFolder, FileName);
	WritePrivateProfileStringW(INI_SECTION, L"PresentMonLogFolder", C->PresentMonLogFolder, FileName);
	WritePrivateProfileStringW(INI_SECTION, L"WindowNameInFile",  C->WindowNameInFile  ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"RunAtStartup",      C->RunAtStartup      ? L"1" : L"0", FileName);
	Config__ApplyRunAtStartup(C->RunAtStartup);
	WritePrivateProfileStringW(INI_SECTION, L"FragmentedOutput",  C->FragmentedOutput  ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"EnableLimitLength", C->EnableLimitLength ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"EnableLimitSize",   C->EnableLimitSize   ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"LimitLength", C->LimitLength);
	Config__WriteDouble(FileName, L"LimitSize", C->LimitSize);
	// video
	WritePrivateProfileStringW(INI_SECTION, L"GammaCorrectResize",      C->GammaCorrectResize      ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ImprovedColorConversion", C->ImprovedColorConversion ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"FitPreferSmooth",          C->FitPreferSmooth ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"VideoCodec",   gVideoCodecs[C->VideoCodec],     FileName);
	WritePrivateProfileStringW(INI_SECTION, L"VideoProfile", gVideoProfiles[C->VideoProfile], FileName);
	Config__WriteInt(FileName, L"VideoMaxWidth",     C->VideoMaxWidth);
	Config__WriteInt(FileName, L"VideoMaxHeight",    C->VideoMaxHeight);
	Config__WriteInt(FileName, L"VideoMaxFramerate", C->VideoMaxFramerate);
	Config__WriteInt(FileName, L"VideoMaxFramerateVfr", C->VideoMaxFramerateVfr);
	Config__WriteInt(FileName, L"VideoFramerateMode", C->VideoFpsMode);
	Config__WriteInt(FileName, L"VideoBitrate",      C->VideoBitrate);
	Config__WriteInt(FileName, L"VideoRateMode",     C->VideoRateMode);
	Config__WriteInt(FileName, L"VideoQuality",      C->VideoQuality);
	Config__WriteInt(FileName, L"VideoQp",           C->VideoQp);
	// audio
	WritePrivateProfileStringW(INI_SECTION, L"CaptureAudio",          C->CaptureAudio          ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ApplicationLocalAudio", C->ApplicationLocalAudio ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"MicEnabled",            C->MicEnabled            ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"MicDevice",             C->MicDevice, FileName);
	Config__WriteInt(FileName, L"MicMode",            C->MicMode);
	Config__WriteInt(FileName, L"MicVolume",          C->MicVolume);
	Config__WriteInt(FileName, L"GameVolume",         C->GameVolume);
	WritePrivateProfileStringW(INI_SECTION, L"AudioCodec", gAudioCodecs[C->AudioCodec], FileName);
	Config__WriteInt(FileName, L"AudioChannels",   C->AudioChannels);
	Config__WriteInt(FileName, L"AudioSamplerate", C->AudioSamplerate);
	Config__WriteInt(FileName, L"AudioBitrate",    C->AudioBitrate);
	// shortcuts
	Config__WriteInt(FileName, L"ShortcutMonitor", C->ShortcutMonitor);
	Config__WriteInt(FileName, L"ShortcutWindow",  C->ShortcutWindow);
	Config__WriteInt(FileName, L"ShortcutRect",    C->ShortcutRegion);
	Config__WriteInt(FileName, L"ShortcutWindowRect", C->ShortcutWindowRegion);
	Config__WriteInt(FileName, L"ShortcutPause",   C->ShortcutPause);
	Config__WriteInt(FileName, L"ShortcutMicMute", C->ShortcutMicMute);
	// interface
	WritePrivateProfileStringW(INI_SECTION, L"DarkTheme", C->DarkTheme ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"Language", C->Language == LANG_RU ? L"RU" : L"EN", FileName);
}

BOOL Config_ShowDialog(Config* C)
{
	if (gDialogWindow)
	{
		SetForegroundWindow(gDialogWindow);
		return FALSE;
	}

	Config__DialogLayout Dialog = (Config__DialogLayout)
	{
		.Title = WCAP_CONFIG_TITLE,
		.Font = "Segoe UI",
		.FontSize = 9,
		.Groups = (Config__DialogGroup[])
		{
			{
				.Caption = "Capture",
				.Rect = { 0, 0, COL00W, ROW0H },
				.Items = (Config__DialogItem[])
				{
					{ "&Mouse Cursor",                ID_MOUSE_CURSOR,              ITEM_CHECKBOX                     },
					{ "Only &Client Area",            ID_ONLY_CLIENT_AREA,          ITEM_CHECKBOX                     },
					{ "Recording &Border",            ID_SHOW_RECORDING_BORDER,     ITEM_CHECKBOX                     },
					{ "Recording Timer",              ID_SHOW_TIMER,                ITEM_CHECKBOX | ITEM_CHECKBOX2 | ITEM_CHECKBOX3, 62, "+ Size", "+ Clock", ID_SHOW_TIMER_CLOCK, 40 },
					{ "Record Timer in Video",        ID_RECORD_TIMER,              ITEM_CHECKBOX                     },
					{ "Keep &Rounded Window Corners", ID_ROUNDED_CORNERS,           ITEM_CHECKBOX                     },
					{ "Include Secondar&y Windows",   ID_INCLUDE_SECONDARY_WINDOWS, ITEM_CHECKBOX                     },
					{ "Video Log Record",             ID_VIDEO_LOG_RECORD,          ITEM_CHECKBOX | ITEM_CHECKBOX2, 68, "PresentMon Record" },
					{ "Overlay...",                   ID_OVERLAY,                   ITEM_BUTTON,                  62 },
					{ NULL },
				},
			},
			{
				.Caption = "&Output",
				.Rect = { COL00W + PADDING, 0, COL01W, ROW0H },
				.Items = (Config__DialogItem[])
				{
					{ "Video",                       ID_OUTPUT_FOLDER,  ITEM_FOLDER, 26                 },
					{ "Logs",                        ID_LOG_FOLDER,     ITEM_FOLDER, 26                 },
					{ "P-Mon",                       ID_PM_LOG_FOLDER,  ITEM_FOLDER, 26                 },
					{ "Name",                        ID_RECORDING_NAME, ITEM_TEXT, 26                   },
					{ "&Window Name in File",         ID_WINDOW_NAME,    ITEM_CHECKBOX                   },
					{ "Run at Windows Start&up",     ID_RUN_AT_STARTUP, ITEM_CHECKBOX                   },
					{ "Fragmented MP&4 (crash safe)", ID_FRAGMENTED_MP4, ITEM_CHECKBOX                   },
					{ "Limit &Length (seconds)",     ID_LIMIT_LENGTH,   ITEM_CHECKBOX | ITEM_NUMBER, 96 },
					{ "Limit &Size (MB)",            ID_LIMIT_SIZE,     ITEM_CHECKBOX | ITEM_NUMBER | ITEM_DECIMAL, 96 },
					{ NULL },
				},
			},
			{
				.Caption = "&Video",
				.Rect = { 0, ROW0H, COL10W, ROW1H },
				.Items = (Config__DialogItem[])
				{
					{ "Preset",                    ID_VIDEO_PRESET,           ITEM_COMBOBOX | ITEM_PRESET | ITEM_LOADINI, 84 },
					{ "&Encoder",                    ID_GPU_ENCODER,            ITEM_COMBOBOX, 32 },
					{ "&Gamma Correct Resize",      ID_VIDEO_GAMMA_RESIZE ,    ITEM_CHECKBOX     },
					{ "&Improved Color Conversion", ID_VIDEO_IMPROVED_CONVERT, ITEM_CHECKBOX     },
					{ "Codec",                      ID_VIDEO_CODEC,            ITEM_COMBOBOX, 84 },
					{ "Profile",                    ID_VIDEO_PROFILE,          ITEM_COMBOBOX, 84 },
					{ "Max &Width",                 ID_VIDEO_MAX_WIDTH,        ITEM_NUMBER,  84 },
					{ "Max &Height",                ID_VIDEO_MAX_HEIGHT,       ITEM_NUMBER,  84 },
					{ "Framerate",                 ID_VIDEO_FPS_MODE,         ITEM_COMBOBOX, 84 },
					{ "Max &Framerate",             ID_VIDEO_MAX_FRAMERATE,    ITEM_NUMBER,  84 },
					{ "Rate Control",               ID_VIDEO_RATE_MODE,        ITEM_COMBOBOX, 84 },
					{ "Bitrate (kbit/s)",           ID_VIDEO_BITRATE,          ITEM_NUMBER,  84 },
					{ "Quality (0-100)",            ID_VIDEO_QUALITY,          ITEM_NUMBER,  84 },
					{ "",                           ID_VIDEO_FIT_HINT,         ITEM_BUTTON,  COL10W - 3 * PADDING },
					{ NULL },
				},
			},
			{
				.Caption = "&Audio",
				.Rect = { COL10W + PADDING, ROW0H, COL11W, ROW1H },
				.Items = (Config__DialogItem[])
				{
					{ "Capture Au&dio",           ID_AUDIO_CAPTURE,           ITEM_CHECKBOX     },
					{ "Applicatio&n Local Audio", ID_AUDIO_APPLICATION_LOCAL, ITEM_CHECKBOX     },
					{ "Mic",                      ID_AUDIO_MIC,               ITEM_COMBOBOX, 28 },
					{ "Mode",                     ID_AUDIO_MIC_MODE,          ITEM_COMBOBOX, 28 },
					{ "Codec",                    ID_AUDIO_CODEC,             ITEM_COMBOBOX, 84 },
					{ "Channels",                 ID_AUDIO_CHANNELS,          ITEM_COMBOBOX, 84 },
					{ "Samplerate",               ID_AUDIO_SAMPLERATE,        ITEM_COMBOBOX, 84 },
					{ "Bitrate (kbit/s)",         ID_AUDIO_BITRATE,           ITEM_COMBOBOX, 84 },
					{ "",                         0,                          0                 }, // spacer
					{ "Mic (0-400%)",             ID_MIC_VOLUME,              ITEM_NUMBER, 84   },
					{ "Game (0-100%)",            ID_GAME_VOLUME,             ITEM_NUMBER, 84   },
					{ "Test",                     ID_MIC_TEST,                ITEM_BUTTON, 44   },
					{ NULL },
				},
			},
			{
				.Caption = "Shor&tcuts",
				.Rect = { 0, ROW0H + ROW1H, COL10W + PADDING + COL11W, ROW2H },
				.Items = (Config__DialogItem[])
				{
					{ "Capture Monitor", ID_SHORTCUT_MONITOR, ITEM_HOTKEY, 64 },
					{ "Pause / Resume", ID_SHORTCUT_PAUSE, ITEM_HOTKEY, 64 },
					{ "Capture Region", ID_SHORTCUT_REGION, ITEM_HOTKEY, 64 },
					{ "Capture Window", ID_SHORTCUT_WINDOW, ITEM_HOTKEY | ITEM_NEWCOLUMN, 64 },
					{ "Mute Microphone", ID_SHORTCUT_MIC_MUTE, ITEM_HOTKEY, 64 },
					{ "Window Region", ID_SHORTCUT_WINDOW_REGION, ITEM_HOTKEY, 64 },
					{ NULL },
				},
			},
			{ NULL },
		},
	};

	BYTE __declspec(align(4)) Data[16384];
	Config__DoDialogLayout(&Dialog, Data, sizeof(Data));

	return (BOOL)DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, NULL, Config__DialogProc, (LPARAM)C);
}
