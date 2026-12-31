#include "wcap.h"
#include "wcap_config.h"
#include "wcap_audio_capture.h"
#include "wcap_mic_fx.h"
#include "wcap_mic_mixer.h"
#include "wcap_mic_wav.h"
#include "wcap_screen_capture.h"
#include "wcap_presentmon.h"
#include "wcap_encoder.h"
#include "wcap_timer_diag.h"
#include "wcap_gametimer.h"

#include <dxgi1_6.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <tlhelp32.h>

#include "wcap_timer_gpu_device.h"
#include "wcap_timer_dcomp.h"
#include "wcap_mem_diag.h"

static MemDiag gMemDiag;   // memory diagnostics of the recording (EncoderDiag=1)
#include "wcap_timer_monitor_diag.h"

#pragma comment (lib, "ntdll")
#pragma comment (lib, "kernel32")
#pragma comment (lib, "user32")
#pragma comment (lib, "gdi32")
#pragma comment (lib, "msimg32")
#pragma comment (lib, "dxgi")
#pragma comment (lib, "pdh")
#pragma comment (lib, "d3dcompiler")
#pragma comment (lib, "d3d11")
#pragma comment (lib, "dwmapi")
#pragma comment (lib, "shell32")
#pragma comment (lib, "comdlg32")
#pragma comment (lib, "shlwapi")
#pragma comment (lib, "mfplat")
#pragma comment (lib, "mfuuid")
#pragma comment (lib, "mfreadwrite")
#pragma comment (lib, "evr")
#pragma comment (lib, "strmiids")
#pragma comment (lib, "ksuser")
#pragma comment (lib, "mmdevapi")
#pragma comment (lib, "ole32")
#pragma comment (lib, "wmcodecdspuuid")
#pragma comment (lib, "avrt")
#pragma comment (lib, "uxtheme")
#pragma comment (lib, "OneCore")
#pragma comment (lib, "CoreMessaging")

#if defined(_M_AMD64)
// this is needed to be able to use Nvidia Media Foundation encoders on Optimus systems
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
#endif

#define WM_WCAP_ALREADY_RUNNING (WM_USER+1)
#define WM_WCAP_STOP_CAPTURE    (WM_USER+2)
#define WM_WCAP_TRAY_TITLE      (WM_USER+3)
#define WM_WCAP_COMMAND         (WM_USER+4)

#define WCAP_AUDIO_CAPTURE_TIMER    1
#define WCAP_AUDIO_CAPTURE_INTERVAL 100 // msec

#define WCAP_VIDEO_UPDATE_TIMER     2
#define WCAP_VIDEO_UPDATE_INTERVAL  100 // msec

#define WCAP_BORDER_TIMER           3
#define WCAP_BORDER_INTERVAL        50  // msec
#define WCAP_TIMER_TIMER            4
#define WCAP_TIMER_INTERVAL         250  // msec

#define CMD_WCAP     1
#define CMD_QUIT     2
#define CMD_SETTINGS 3
#define CMD_PAUSE    4

#define HOT_RECORD_WINDOW  1
#define HOT_RECORD_MONITOR 2
#define HOT_RECORD_REGION  3
#define HOT_PAUSE          4
#define HOT_RECORD_WINDOW_REGION 5
#define HOT_MIC_MUTE       6

#define WCAP_RESIZE_NONE 0
#define WCAP_RESIZE_TL   1
#define WCAP_RESIZE_T    2
#define WCAP_RESIZE_TR   3
#define WCAP_RESIZE_L    4
#define WCAP_RESIZE_M    5
#define WCAP_RESIZE_R    6
#define WCAP_RESIZE_BL   7
#define WCAP_RESIZE_B    8
#define WCAP_RESIZE_BR   9

#define WCAP_UI_FONT      L"Segoe UI"
#define WCAP_UI_FONT_SIZE 16

#define WCAP_RECT_BORDER 2

// constants
static WCHAR gConfigPath[MAX_PATH];
static LARGE_INTEGER gTickFreq;
static HICON gIcon1;
static HICON gIcon2;
static UINT WM_TASKBARCREATED;
static HCURSOR gCursorArrow;
static HCURSOR gCursorClick;
static HCURSOR gCursorResize[10];
static HFONT gFont;
static HFONT gFontBold;

// recording state
static BOOL gRecordingStarted;
static BOOL gRecording;

// Pause: video frames and audio captured while paused are thrown away, and every timestamp after that is moved back by
// the total paused time. So the file has no gap or frozen picture, and audio stays in sync with video.
// gPaused / gPauseTotal are read by the frame callback, which can run on another thread.
static _Atomic(int) gPaused;
static _Atomic(uint64_t) gPauseStart;   // QPC time when the current pause began
static _Atomic(uint64_t) gPauseTotal;   // QPC ticks spent in earlier pauses
static DWORD gRecordingLimitFramerate;
static DWORD gRecordingDroppedFrames;

// sync diagnostics for log
static uint64_t gDiagAudioEnd;
static uint64_t gDiagMicEnd;
static uint64_t gDiagNextLog;
static uint32_t gDiagWaits;
static uint64_t gAudioNextTime;      // QPC time where next system audio frame must start, 0 = not started
static uint32_t gDiagAudioGaps;
static uint64_t gDiagAudioGapFrames;
static uint32_t gDiagAudioOverlaps;
static uint32_t gDiagFrames;
static UINT64 gRecordingLastFrame;
static PresentMon gPresentMon;
static UINT64 gRecordingNextEncode;
static UINT64 gRecordingNextTooltip;
static EXECUTION_STATE gRecordingState;
static WCHAR gRecordingPath[MAX_PATH];
static UINT64 gFitNextCheck;   // QPC time of next fit-to-size check
static UINT64 gFitDiskSize;    // real size of recording file on disk, 0 if unknown
static UINT64 gFitNextLog;

// size limit prediction: file keeps growing after the stop decision (frames already in the encoder, audio, sink writer buffers),
// so the stop is made when the PROJECTED final size reaches the limit, not the current one
static UINT64 gSizeLevel;      // bytes written so far: max(file on disk, MF sink writer statistics)
static UINT64 gSizeProjected;  // level + data expected to arrive after the stop decision
static UINT64 gSizeBaseTime;   // start of the window for measuring growth rate (QPC)
static UINT64 gSizeBaseLevel;
static double gSizeRate;       // smoothed growth of the file, bytes per second
static double gStopLagSec = 0.6;   // how many seconds of data still arrive after the stop decision, learned from previous recordings (saved in ini as StopLagMs)
static BOOL gStopBySize;       // recording was stopped by size limit, final size is checked after the file is closed
static UINT64 gStopLevel;
static double gStopRate;

// when selecting rectangle to record
static HMONITOR gRectMonitor;
static HDC gRectContext;
static HDC gRectDarkContext;
static HBITMAP gRectBitmap;
static HBITMAP gRectDarkBitmap;
static DWORD gRectWidth;
static DWORD gRectHeight;
static BOOL gRectSelected;
static POINT gRectSelection[2];
static POINT gRectMousePos;
static int gRectResize;
static int gRectSetSize[2];
static BOOL gRectSetSizeClick;

// globals
static HWND gWindow;
static Config gConfig;
static AudioCapture gAudio;
static AudioCapture gMic;      // microphone, used only when mixed into system audio
static MicMixer gMixer;
static BOOL gRecordAudio;      // any audio is recorded in current recording
static BOOL gMicMixing;        // microphone is mixed into system audio
static BOOL gMicActive;        // gMic is capturing (for mixing and/or separate file)
static BOOL gMicFile;          // microphone is saved to separate wav file
static MicWav gMicWav;
static MicFx gMicFx;           // volume for gMic, applied before mixer and wav file get the data
static MicFx gAudioMicFx;      // same for microphone that is the only audio track (gAudio is the microphone then)
static BOOL gAudioIsMic;       // gAudio captures microphone, not system audio
static BOOL gMicMuted;         // microphone is muted by hotkey, its samples are replaced by silence (UI thread only)
static float gGameGain = 1.0f; // volume of system / game sound in the recording, 1.0 = unchanged
static ScreenCapture gCapture;
static Encoder gEncoder;

static void ShowNotification(LPCWSTR Message, LPCWSTR Title, DWORD Flags)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = gWindow,
		.uFlags = NIF_INFO | NIF_TIP,
		.dwInfoFlags = Flags, // NIIF_INFO, NIIF_WARNING, NIIF_ERROR
	};
	StrCpyNW(Data.szTip, WCAP_TITLE, _countof(Data.szTip));
	StrCpyNW(Data.szInfo, Message, _countof(Data.szInfo));
	StrCpyNW(Data.szInfoTitle, Title ? Title : WCAP_TITLE, _countof(Data.szInfoTitle));
	Shell_NotifyIconW(NIM_MODIFY, &Data);
}

static void UpdateTrayTitle(LPCWSTR Title)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = gWindow,
		.uFlags = NIF_TIP,
	};
	StrCpyNW(Data.szTip, Title, _countof(Data.szTip));
	Shell_NotifyIconW(NIM_MODIFY, &Data);
}

static void UpdateTrayIcon(HICON Icon)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = gWindow,
		.uFlags = NIF_ICON,
		.hIcon = Icon,
	};
	Shell_NotifyIconW(NIM_MODIFY, &Data);
}

static void AddTrayIcon(HWND Window)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = Window,
		.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP,
		.uCallbackMessage = WM_WCAP_COMMAND,
		.hIcon = gIcon1,
	};
	StrCpyNW(Data.szTip, WCAP_TITLE, _countof(Data.szTip));
	Shell_NotifyIconW(NIM_ADD, &Data);
}

static void RemoveTrayIcon(HWND Window)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = Window,
	};
	Shell_NotifyIconW(NIM_DELETE, &Data);
}

static void ShowFileInFolder(LPCWSTR Filename)
{
	SFGAOF Flags;
	PIDLIST_ABSOLUTE List;
	if (Filename[0] && SUCCEEDED(SHParseDisplayName(Filename, NULL, &List, 0, &Flags)))
	{
		HR(SHOpenFolderAndSelectItems(List, 0, NULL, 0));
		CoTaskMemFree(List);
	}
}

// microphone watchdog state, see MicWatchdog()
static BOOL   gMicDown;          // capture was stopped by watchdog and still must be started again
static UINT64 gMicNextRestart;   // QPC time, do not try to restart more often than every 2 seconds

// stops separate microphone capture, mixer and wav file
static Config gFitConfig;  // copy of config with automatic values, used for recording in fit mode

static void FinishMic(void)
{
	gMicDown = FALSE;
	if (gMicActive)
	{
		AudioCapture_Stop(&gMic);
		gMicActive = FALSE;
	}
	if (gMicMixing)
	{
		MicMixer_Destroy(&gMixer);
		gMicMixing = FALSE;
	}
	if (gMicFile)
	{
		MicWav_Close(&gMicWav);
		gMicFile = FALSE;
	}
}

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

// our own recording border, windows one is always yellow and cannot be changed
static HWND gBorderWindow;
static HMONITOR gBorderMonitor; // monitor for monitor capture
static int gBorderKind;         // 0 = window, 1 = monitor, 2 = region (region has its own border), 3 = region inside a window
static RECT gBorderLast;

static BOOL BorderGetRect(RECT* Rect)
{
	if (gBorderKind == 0 || gBorderKind == 3)
	{
		HWND Target = gCapture.Window;
		if (Target == NULL || IsIconic(Target) || !IsWindowVisible(Target))
		{
			return FALSE;
		}

		RECT Bounds;
		if (FAILED(DwmGetWindowAttribute(Target, DWMWA_EXTENDED_FRAME_BOUNDS, &Bounds, sizeof(Bounds))))
		{
			return FALSE;
		}

		if (gBorderKind == 3)
		{
			// part of the window, moves together with it and follows its size, same calculation as in capture
			RECT Area = ScreenCapture_WindowRegion(&gCapture, (uint32_t)(Bounds.right - Bounds.left), (uint32_t)(Bounds.bottom - Bounds.top));
			Rect->left = Bounds.left + Area.left;
			Rect->top = Bounds.top + Area.top;
			Rect->right = Bounds.left + Area.right;
			Rect->bottom = Bounds.top + Area.bottom;
		}
		else if (gCapture.OnlyClientArea)
		{
			RECT Client;
			POINT TopLeft = { 0, 0 };
			GetClientRect(Target, &Client);
			ClientToScreen(Target, &TopLeft);
			Rect->left = TopLeft.x;
			Rect->top = TopLeft.y;
			Rect->right = TopLeft.x + Client.right;
			Rect->bottom = TopLeft.y + Client.bottom;
		}
		else
		{
			*Rect = Bounds;
		}
		return TRUE;
	}

	MONITORINFO Info = { .cbSize = sizeof(Info) };
	if (gBorderMonitor == NULL || !GetMonitorInfoW(gBorderMonitor, &Info))
	{
		return FALSE;
	}
	Rect->left = Info.rcMonitor.left + gCapture.Rect.left;
	Rect->top = Info.rcMonitor.top + gCapture.Rect.top;
	Rect->right = Info.rcMonitor.left + gCapture.Rect.right;
	Rect->bottom = Info.rcMonitor.top + gCapture.Rect.bottom;
	return TRUE;
}

// Return TRUE only if a visible, non-cloaked window above us overlaps a frame strip.
// IsWindowVisible alone says nothing about occlusion. Never rebuild the region to fix z-order.
static BOOL BorderIsCovered(const RECT* Rect)
{
	int W = Rect->right - Rect->left;
	int H = Rect->bottom - Rect->top;
	int B = (int)gConfig.Overlay.BorderWidth;
	if (B > W / 2) B = W / 2;
	if (B > H / 2) B = H / 2;
	if (B <= 0) return FALSE;

	RECT Strips[4] =
	{
		{ Rect->left, Rect->top, Rect->right, Rect->top + B },
		{ Rect->left, Rect->bottom - B, Rect->right, Rect->bottom },
		{ Rect->left, Rect->top + B, Rect->left + B, Rect->bottom - B },
		{ Rect->right - B, Rect->top + B, Rect->right, Rect->bottom - B },
	};
	DWORD OurPid = GetCurrentProcessId();
	for (HWND Above = GetWindow(gBorderWindow, GW_HWNDPREV); Above; Above = GetWindow(Above, GW_HWNDPREV))
	{
		if (!IsWindowVisible(Above) || IsIconic(Above)) continue;
		DWORD Pid = 0;
		GetWindowThreadProcessId(Above, &Pid);
		if (Pid == OurPid) continue; // do not fight our own timer / selection windows
		DWORD Cloaked = 0;
		if (SUCCEEDED(DwmGetWindowAttribute(Above, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked))) && Cloaked) continue;

		RECT Bounds, Overlap;
		if (FAILED(DwmGetWindowAttribute(Above, DWMWA_EXTENDED_FRAME_BOUNDS, &Bounds, sizeof(Bounds))) &&
			!GetWindowRect(Above, &Bounds)) continue;
		for (int i = 0; i < 4; i++)
		{
			if (IntersectRect(&Overlap, &Bounds, &Strips[i])) return TRUE;
		}
	}
	return FALSE;
}

static void BorderUpdate(void)
{
	if (gBorderWindow == NULL)
	{
		return;
	}

	RECT Rect;
	if (!BorderGetRect(&Rect) || Rect.right <= Rect.left || Rect.bottom <= Rect.top)
	{
		ShowWindow(gBorderWindow, SW_HIDE);
		ZeroMemory(&gBorderLast, sizeof(gBorderLast));
		return;
	}

	if (EqualRect(&Rect, &gBorderLast) && IsWindowVisible(gBorderWindow))
	{
		// A game can raise its window after loading without changing its rectangle.
		// Check only the frame strips; an overlay inside the hollow centre does not cover us.
		if (BorderIsCovered(&Rect))
		{
			if (SetWindowPos(gBorderWindow, HWND_TOPMOST, 0, 0, 0, 0,
				SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE))
			{
				Log(L"Border: restored z-order after overlap");
			}
		}
		return;
	}
	// diagnostics: the border must change only when the captured window moves or resizes. Every change makes DWM rebuild the window shape,
	// so if this line keeps showing up in wcap.log while the window stands still, the rectangle is jumping by itself
	{
		static UINT32 Count;
		Count++;
		if (Count <= 20 || Count % 100 == 0)
		{
			Log(L"Border #%u: rect (%ld,%ld)-(%ld,%ld) was (%ld,%ld)-(%ld,%ld)", Count, Rect.left, Rect.top, Rect.right, Rect.bottom,
				gBorderLast.left, gBorderLast.top, gBorderLast.right, gBorderLast.bottom);
		}
	}
	gBorderLast = Rect;

	int W = Rect.right - Rect.left;
	int H = Rect.bottom - Rect.top;
	int B = (int)gConfig.Overlay.BorderWidth;
	if (B > W / 2) B = W / 2;
	if (B > H / 2) B = H / 2;

	// window shape is only the frame, inside is not part of the window
	HRGN Outer = CreateRectRgn(0, 0, W, H);
	HRGN Inner = CreateRectRgn(B, B, W - B, H - B);
	CombineRgn(Outer, Outer, Inner, RGN_DIFF);
	DeleteObject(Inner);
	SetWindowRgn(gBorderWindow, Outer, TRUE);

	SetWindowPos(gBorderWindow, HWND_TOPMOST, Rect.left, Rect.top, W, H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// returns TRUE when border is handled by us (or region window), FALSE when system border must be used
static BOOL BorderStart(void)
{
	if (gBorderKind == 2)
	{
		return TRUE;
	}

	static BOOL Registered;
	HINSTANCE Instance = GetModuleHandleW(NULL);
	if (!Registered)
	{
		WNDCLASSEXW Class =
		{
			.cbSize = sizeof(Class),
			.lpfnWndProc = DefWindowProcW,
			.hInstance = Instance,
			.hbrBackground = CreateSolidBrush(gConfig.Overlay.BorderColor),
			.lpszClassName = L"wcap_border_window",
		};
		if (!RegisterClassExW(&Class))
		{
			return FALSE;
		}
		Registered = TRUE;
	}

	HWND Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
		L"wcap_border_window", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, Instance, NULL);
	if (Window == NULL)
	{
		return FALSE;
	}

	// border must not end up in recorded video, for monitor capture this is required
	if (!SetWindowDisplayAffinity(Window, WDA_EXCLUDEFROMCAPTURE) && gBorderKind != 0 && gBorderKind != 3)
	{
		DestroyWindow(Window);
		return FALSE;
	}

	// class brush is made once, color can change in settings between recordings
	{
		static HBRUSH Brush;
		HBRUSH New = CreateSolidBrush(gConfig.Overlay.BorderColor);
		SetClassLongPtrW(Window, GCLP_HBRBACKGROUND, (LONG_PTR)New);
		if (Brush)
		{
			DeleteObject(Brush);
		}
		Brush = New;
	}

	SetLayeredWindowAttributes(Window, 0, (BYTE)(gConfig.Overlay.BorderOpacity * 255 / 100), LWA_ALPHA);
	gBorderWindow = Window;
	ZeroMemory(&gBorderLast, sizeof(gBorderLast));
	BorderUpdate();

	// Follow window movement and detect z-order changes for monitor capture too.
	SetTimer(gWindow, WCAP_BORDER_TIMER, WCAP_BORDER_INTERVAL, NULL);
	return TRUE;
}

static void BorderStop(void)
{
	KillTimer(gWindow, WCAP_BORDER_TIMER);
	if (gBorderWindow)
	{
		DestroyWindow(gBorderWindow);
		gBorderWindow = NULL;
	}
}

// recording timer: two small windows in the corner of recorded area, hidden from capture the same way as border is.
// The left one shows the time (it changes once per second), the right one shows the file size (changes more often, it is updated up to
// 2 times per second). The size window sits right next to the time window, so together they look like one box.
//
// These windows are on top of the game. A timer window that is drawn once and never updated (TimerStatic=1 in ini) gave no delays at all, while
// a layered window repainted 4 times per second gave dxgkrnl.sys DPC spikes of ~100 msec. So the window itself is harmless, every update of it is what costs.
// UpdateLayeredWindow takes a bitmap from system memory every time: DWM copies it to video memory and syncs with the driver.
// So the windows are not layered anymore. Every window has a flip-model swap chain of its own (the way game overlays are made):
// the text is drawn by GDI into our bitmap, copied into the swap chain buffer on the GPU and Present is called, DWM only composes the new buffer.
// The box is opaque (no semi-transparency anymore, per-pixel alpha would need DirectComposition, which has no C header).
// - time and size are one line in one window (one swap chain, one Present), updated only when the text really changed,
//   and not more often than every WCAP_TIMER_PAINT_MS (the check runs every WCAP_TIMER_INTERVAL, so in practice 2 updates per second at most)
// - moving the window does not touch the picture
// - the text is not drawn with GDI while recording: every character is drawn once into a glyph atlas (wcap_timer_atlas.h, shared with the timer
//   in the video), a new text is a few small GPU copies from the atlas into the swap chain buffer. The swap chain has a fixed size (the longest
//   possible line) and is never resized. The window itself only grows (SetWindowPos), the swap chain shows its top left part (DXGI_SCALING_NONE)
// - when the swap chain cannot be made the window is not created, the timer can still be recorded into the video
// - TimerPresentMode in ini (experiment, default 0): how the picture gets to the screen. 0 = flip-model swap chain of the window, Present(0) (as above);
//   1 = the same window with a bitblt swap chain (DXGI_SWAP_EFFECT_DISCARD), so DWM composes the window itself and it cannot get a hardware plane of its own;
//   2 = flip-model swap chain, Present(1): the update waits for the vertical sync;
//   3 = DirectComposition (wcap_timer_dcomp.h): the window has no swap chain of its own, DWM takes the buffer as content of a visual.
//   Modes 1 and 3 and WS_EX_NOREDIRECTIONBITMAP of mode 3 are for finding out why the window costs the game a frame; the mode is written to the log.
// update period is set in Overlay settings (default 500 msec). Paint is allowed after 4/5 of it, the check runs at least every WCAP_TIMER_INTERVAL
#define WCAP_TIMER_PAINT_MS (gConfig.Overlay.UpdateMs * 4 / 5)
#define WCAP_TIMER_ALPHA 215             // opacity of the box, 0..255

typedef struct
{
	HWND Window;
	TimerAtlas Atlas;     // glyphs, made once with the window
	int MaxW, MaxH;       // size of the swap chain, fixed
	TimerAtlas Small;     // font of the clock line, empty when the clock is off
	WCHAR Clock[12];       // clock shown now
	BOOL Stretch;         // swap chain could not be made with DXGI_SCALING_NONE: it is stretched to the window, so the window always has the full size
	int W, H;             // size of the window (and of the part of the swap chain that is shown), only grows
	int X, Y;             // where the window is now
	BOOL Shown;
	WCHAR Text[96];       // what the window shows now, empty when it is hidden
	IDXGISwapChain1* Swap;
	DWORD Mode;           // TimerPresentMode of ini, see above
	TimerDComp DComp;     // mode 3 only: the tree window -> target -> visual -> swap chain
}
TimerWin;

static TimerWin gTimerWin;       // elapsed time, limits and file size in one line
static HFONT gTimerFont;
static HFONT gTimerFontSmall;   // clock line of the timer
static WCHAR gTimerClock[12];    // local time shown under the timer, empty = no clock line
static ULONGLONG gTimerStartTick;
static BOOL gTimerOver;   // planned time is over, text gets another color
static BOOL gTimerRunning; // timer text is being updated: for the window on screen, for the video, or both
static ULONGLONG gTimerPausedMs;   // GetTickCount64 time spent in earlier pauses
static ULONGLONG gTimerPauseTick;  // GetTickCount64 when the current pause began
static ULONGLONG gTimerLastPaintTick;
static WCHAR gTimerDiagLastElapsed[32];
static WCHAR gTimerDiagLastSize[64];

static void TimerFormatTime(WCHAR* Out, size_t Size, ULONGLONG Sec)
{
	if (Sec >= 3600)
	{
		_snwprintf(Out, Size, L"%u:%02u:%02u", (unsigned)(Sec / 3600), (unsigned)(Sec / 60 % 60), (unsigned)(Sec % 60));
	}
	else
	{
		_snwprintf(Out, Size, L"%u:%02u", (unsigned)(Sec / 60), (unsigned)(Sec % 60));
	}
	Out[Size - 1] = 0;
}

// GPU objects of the timer window, created with the window, released with it
static ID3D11Device* gTimerGpuDevice;
static ID3D11DeviceContext* gTimerGpuContext;
static IDXGIFactory2* gTimerGpuFactory;
static int gTimerGpuUsers;
static WCHAR gTimerGpuInfo[256];   // the "TimerDiag GPU" line of the device that exists now, logged again for every recording that uses it

static void TimerGpu_Release(void)
{
	if (--gTimerGpuUsers > 0)
	{
		return;
	}
	gTimerGpuUsers = 0;
	if (gTimerGpuFactory) { IDXGIFactory2_Release(gTimerGpuFactory); gTimerGpuFactory = NULL; }
	if (gTimerGpuContext) { ID3D11DeviceContext_Release(gTimerGpuContext); gTimerGpuContext = NULL; }
	if (gTimerGpuDevice) { ID3D11Device_Release(gTimerGpuDevice); gTimerGpuDevice = NULL; }
}

static BOOL TimerGpu_Acquire(void)
{
	if (gTimerGpuUsers++ > 0)
	{
		// device was made before (in advance, or by another user): the recording log still has to say which GPU the timer is on
		if (gTimerGpuInfo[0])
		{
			Log(L"%ls (device was ready before)", gTimerGpuInfo);
		}
		return TRUE;
	}

	gTimerGpuInfo[0] = 0;
	LARGE_INTEGER CreateBegin;
	QueryPerformanceCounter(&CreateBegin);
	IDXGIDevice* Dxgi = NULL;
	IDXGIAdapter* Adapter = NULL;
	BOOL Ok =
		SUCCEEDED(TimerGpu_CreateDevice(gConfig.Overlay.TimerGpu, gConfig.Overlay.TimerGpuVendor, gConfig.Overlay.TimerGpuDevice, &gTimerGpuDevice, &gTimerGpuContext)) &&
		SUCCEEDED(ID3D11Device_QueryInterface(gTimerGpuDevice, &IID_IDXGIDevice, (void**)&Dxgi)) &&
		SUCCEEDED(IDXGIDevice_GetAdapter(Dxgi, &Adapter)) &&
		SUCCEEDED(IDXGIAdapter_GetParent(Adapter, &IID_IDXGIFactory2, (void**)&gTimerGpuFactory));
	if (Ok)
	{
		DXGI_ADAPTER_DESC Desc;
		HRESULT DescHr = IDXGIAdapter_GetDesc(Adapter, &Desc);
		if (SUCCEEDED(DescHr))
		{
			LARGE_INTEGER CreateEnd;
			QueryPerformanceCounter(&CreateEnd);
			_snwprintf(gTimerGpuInfo, _countof(gTimerGpuInfo), L"TimerDiag GPU: %ls vendor=0x%04X device=0x%04X luid=%08X:%08X TimerGpu=%u (0=auto 1=AMD 2=NVIDIA 3=chosen adapter; screen timer only)",
				Desc.Description, (unsigned)Desc.VendorId, (unsigned)Desc.DeviceId,
				(unsigned)Desc.AdapterLuid.HighPart, (unsigned)Desc.AdapterLuid.LowPart, (unsigned)gConfig.Overlay.TimerGpu);
			gTimerGpuInfo[_countof(gTimerGpuInfo) - 1] = 0;
			Log(L"%ls, device made in %.0f ms", gTimerGpuInfo, (double)(CreateEnd.QuadPart - CreateBegin.QuadPart) * 1000.0 / (double)gTickFreq.QuadPart);
		}
		else Log(L"TimerDiag GPU: GetDesc failed hr=0x%08X", (unsigned)DescHr);
	}
	if (Adapter) IDXGIAdapter_Release(Adapter);
	if (Dxgi) IDXGIDevice_Release(Dxgi);

	if (!Ok)
	{
		Log(L"Timer overlay: cannot create D3D11 device");
		TimerGpu_Release();
		return FALSE;
	}
	return TRUE;
}

// The device of the timer window is made in advance (TimerGpuPrewarm=1 in ini, default), so that a recording does not start with creating it:
// in the test recordings that creation was followed by a stall of the game of about 0.8 s. It stays while wcap is running with the timer on screen
// enabled; it is made again when the GPU of the timer is changed. Note: with the timer on a discrete GPU this keeps that GPU awake.
static BOOL gTimerGpuPrewarmed;
static DWORD gPrewarmGpu, gPrewarmVendor, gPrewarmDevice;

static void TimerGpu_Prewarm(void)
{
	const BOOL Want = gConfig.ShowTimer && gConfig.TimerGpuPrewarm;
	const BOOL Same = gPrewarmGpu == gConfig.Overlay.TimerGpu && gPrewarmVendor == gConfig.Overlay.TimerGpuVendor && gPrewarmDevice == gConfig.Overlay.TimerGpuDevice;

	if (gTimerGpuPrewarmed && (!Want || !Same))
	{
		if (gTimerGpuUsers > 1)
		{
			return;   // a timer window uses it right now (recording), try again when settings change next time
		}
		gTimerGpuPrewarmed = FALSE;
		TimerGpu_Release();
	}
	if (Want && !gTimerGpuPrewarmed && gTimerGpuUsers == 0)
	{
		if (TimerGpu_Acquire())
		{
			gTimerGpuPrewarmed = TRUE;
			gPrewarmGpu = gConfig.Overlay.TimerGpu;
			gPrewarmVendor = gConfig.Overlay.TimerGpuVendor;
			gPrewarmDevice = gConfig.Overlay.TimerGpuDevice;
		}
	}
}

static BOOL TimerWin__SwapChain(TimerWin* T);

static LPCWSTR TimerWin__ModeName(DWORD Mode)
{
	switch (Mode)
	{
	case 1: return L"bitblt swap chain (DXGI_SWAP_EFFECT_DISCARD), Present(0)";
	case 2: return L"flip-model swap chain, Present(1) waits for vertical sync";
	case 3: return L"DirectComposition, swap chain for composition, no swap chain of the window";
	default: return L"flip-model swap chain, Present(0)";
	}
}

// one timer window, fails when Windows cannot hide it from capture (the video can still get the timer)
static BOOL TimerWin_Create(TimerWin* T)
{
	ZeroMemory(T, sizeof(*T));
	T->Mode = gConfig.TimerPresentMode <= 3 ? gConfig.TimerPresentMode : 0; // from ini, for experiments; 0 is the normal one
	Log(L"Timer window: TimerPresentMode=%u, %ls", (unsigned)T->Mode, TimerWin__ModeName(T->Mode));

	// no WS_EX_LAYERED: the picture comes from a swap chain of the window itself (mode 3: DirectComposition draws it, the window has no bitmap of its own)
	HWND Window = CreateWindowExW(WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (T->Mode == 3 ? WS_EX_NOREDIRECTIONBITMAP : 0),
		L"wcap_timer_window", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, GetModuleHandleW(NULL), NULL);
	if (Window == NULL)
	{
		return FALSE;
	}

	// timer must not end up in recorded video: for monitor and region capture there is no way to be sure without this
	// TimerNoHide=1 skips it, to test if this flag is what makes repaints over fullscreen game expensive
	Log(L"Timer window: exclude from capture %ls", gConfig.TimerNoHide ? L"OFF (TimerNoHide=1)" : L"ON");
	if (!gConfig.TimerNoHide && !SetWindowDisplayAffinity(Window, WDA_EXCLUDEFROMCAPTURE) && gBorderKind != 0 && gBorderKind != 3)
	{
		DestroyWindow(Window);
		return FALSE;
	}

	if (!TimerGpu_Acquire())
	{
		DestroyWindow(Window);
		return FALSE;
	}

	// all characters are drawn here, once. While recording nothing is drawn with GDI anymore
	if (!TimerAtlas_Create(&T->Atlas, gTimerGpuDevice, gTimerFont, gConfig.Overlay.TimerText, gConfig.Overlay.TimerOver, gConfig.Overlay.TimerBack))
	{
		Log(L"Timer window: cannot make glyph atlas");
		TimerGpu_Release();
		DestroyWindow(Window);
		ZeroMemory(T, sizeof(*T));
		return FALSE;
	}

	T->Window = Window;
	T->MaxW = T->Atlas.MaxLineW;
	T->MaxH = T->Atlas.CellH;
	if (gConfig.ShowTimerClock && !gConfig.TimerStatic && gTimerFontSmall &&
		TimerAtlas_Create(&T->Small, gTimerGpuDevice, gTimerFontSmall, gConfig.Overlay.TimerText, gConfig.Overlay.TimerOver, gConfig.Overlay.TimerBack))
	{
		T->MaxH = TimerAtlas_ClockHeight(&T->Atlas, &T->Small);
	}

	// swap chain of fixed size, never resized
	if (!TimerWin__SwapChain(T))
	{
		Log(L"Timer window: cannot make swap chain");
		TimerAtlas_Release(&T->Atlas);
		TimerAtlas_Release(&T->Small);
		TimerGpu_Release();
		DestroyWindow(Window);
		ZeroMemory(T, sizeof(*T));
		return FALSE;
	}

	// mode 3: DWM takes the swap chain as content of a visual of this window. No fallback to another mode: the log says what is wrong
	if (T->Mode == 3 && !TimerDComp_Create(&T->DComp, (IUnknown*)gTimerGpuDevice, Window, (IUnknown*)T->Swap))
	{
		Log(L"Timer window: DirectComposition is not available, no automatic fallback; screen timer unavailable");
		IDXGISwapChain1_Release(T->Swap);
		TimerAtlas_Release(&T->Atlas);
		TimerAtlas_Release(&T->Small);
		TimerGpu_Release();
		DestroyWindow(Window);
		ZeroMemory(T, sizeof(*T));
		return FALSE;
	}
	return TRUE;
}

static void TimerWin_Destroy(TimerWin* T)
{
	if (T->Window == NULL)
	{
		return;
	}

	TimerAtlas_Release(&T->Atlas);
	TimerAtlas_Release(&T->Small);
	TimerDComp_Release(&T->DComp);   // before the swap chain it shows
	if (T->Swap) IDXGISwapChain1_Release(T->Swap);
	DestroyWindow(T->Window);
	TimerGpu_Release();
	ZeroMemory(T, sizeof(*T));
}

static void TimerWin_Hide(TimerWin* T)
{
	if (T->Window && T->Shown)
	{
		ShowWindow(T->Window, SW_HIDE);
		T->Shown = FALSE;
	}
	T->Text[0] = 0;   // the picture is drawn again when the window comes back
}

// makes the swap chain of the fixed size T->MaxW x T->MaxH. DXGI_SCALING_NONE: when the window is smaller than the buffers, the top left part is shown,
// so the window can grow and shrink without touching the swap chain. When that is not possible the swap chain is stretched, and then the window always
// has the full size (T->Stretch)
static BOOL TimerWin__SwapChain(TimerWin* T)
{
	DXGI_SWAP_CHAIN_DESC1 Desc =
	{
		.Width = (UINT)T->MaxW,
		.Height = (UINT)T->MaxH,
		.Format = DXGI_FORMAT_B8G8R8A8_UNORM,
		.SampleDesc = { 1, 0 },
		.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
		.BufferCount = 2,
		.Scaling = DXGI_SCALING_NONE,
		.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL,
		.AlphaMode = DXGI_ALPHA_MODE_IGNORE,
	};
	T->Stretch = FALSE;

	if (T->Mode == 3)
	{
		// swap chain for DirectComposition: the visual shows the buffer as it is (1:1), the window only decides how much of it is seen,
		// so the window can grow like in the other modes. Composition swap chains are flip-model and use DXGI_SCALING_STRETCH
		Desc.Scaling = DXGI_SCALING_STRETCH;
		HRESULT Hr = IDXGIFactory2_CreateSwapChainForComposition(gTimerGpuFactory, (IUnknown*)gTimerGpuDevice, &Desc, NULL, &T->Swap);
		if (FAILED(Hr))
		{
			// the box is opaque (alpha is 255 everywhere), so premultiplied gives the same picture
			T->Swap = NULL;
			Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
			Hr = IDXGIFactory2_CreateSwapChainForComposition(gTimerGpuFactory, (IUnknown*)gTimerGpuDevice, &Desc, NULL, &T->Swap);
		}
		if (FAILED(Hr))
		{
			T->Swap = NULL;
			Log(L"Timer window: CreateSwapChainForComposition failed hr=0x%08X", (unsigned)Hr);
			return FALSE;
		}
		return TRUE;
	}
	if (T->Mode == 1)
	{
		// bitblt model: DWM copies the buffer into the surface of the window and composes it, the window cannot be given to the display as a plane
		Desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
		Desc.BufferCount = 1;
	}

	if (FAILED(IDXGIFactory2_CreateSwapChainForHwnd(gTimerGpuFactory, (IUnknown*)gTimerGpuDevice, T->Window, &Desc, NULL, NULL, &T->Swap)))
	{
		T->Swap = NULL;
		Desc.Scaling = DXGI_SCALING_STRETCH;
		if (FAILED(IDXGIFactory2_CreateSwapChainForHwnd(gTimerGpuFactory, (IUnknown*)gTimerGpuDevice, T->Window, &Desc, NULL, NULL, &T->Swap)))
		{
			T->Swap = NULL;
			return FALSE;
		}
		T->Stretch = TRUE;
		Log(L"Timer window: DXGI_SCALING_NONE is not available, the window has the full size");
	}
	// DXGI must not react to Alt+Enter or other window messages of this window
	IDXGIFactory2_MakeWindowAssociation(gTimerGpuFactory, T->Window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
	return TRUE;
}

// draws the text, copies the picture into the swap chain and presents it (X, Y are screen coordinates of the top left corner)
static void TimerWin_SetText(TimerWin* T, LPCWSTR Text, BOOL Over, int X, int Y, UINT ChangeFlags)
{
	const BOOL Diag = gTimerDiagEnabled;
	LARGE_INTEGER Begin = {0}, Placed = {0}, Composed = {0}, Presented = {0};
	if (Diag) QueryPerformanceCounter(&Begin);
	lstrcpynW(T->Text, Text, _countof(T->Text));

	// width of the box: small changes of digits never shrink it, but a removed word (PAUSED, MIC OFF) does. With a stretched swap chain the window always has the full size
	int W = TimerAtlas_ClockWidth(&T->Atlas, &T->Small, T->Text, gTimerClock);
	if (W > T->MaxW) W = T->MaxW;
	if (W < T->W && T->W - W < T->MaxH) W = T->W;
	if (T->Stretch) W = T->MaxW;
	const int H = T->MaxH;
	// for right and bottom corners X / Y come in as the right / bottom edge of the box
	if (gConfig.Overlay.TimerCorner & 1) X -= W;
	if (gConfig.Overlay.TimerCorner & 2) Y -= H;

	const BOOL Resized = W != T->W || H != T->H;
	if (Resized) ChangeFlags |= 16;
	if (X != T->X || Y != T->Y) ChangeFlags |= 32;
	T->W = W;
	T->H = H;

	// window size and position change only when needed; first time the window is shown together with the first picture.
	// The swap chain is never touched here, only the window
	if (Resized || X != T->X || Y != T->Y || !T->Shown)
	{
		SetWindowPos(T->Window, HWND_TOPMOST, X, Y, T->W, T->H, SWP_NOACTIVATE | (T->Shown ? 0 : SWP_SHOWWINDOW));
		T->X = X;
		T->Y = Y;
		T->Shown = TRUE;
	}

	if (Diag) QueryPerformanceCounter(&Placed);
	// the whole box is made again from the atlas on the GPU: no GDI, no upload from system memory, no new resources
	ID3D11Texture2D* Buffer = NULL;
	HRESULT BufferHr = IDXGISwapChain1_GetBuffer(T->Swap, 0, &IID_ID3D11Texture2D, (void**)&Buffer);
	HRESULT PresentHr = E_PENDING; // no Present when GetBuffer failed
	if (SUCCEEDED(BufferHr))
	{
		lstrcpynW(T->Clock, gTimerClock, _countof(T->Clock));
		if (T->Small.Texture)
		{
			TimerAtlas_ComposeClock(&T->Atlas, &T->Small, gTimerGpuContext, Buffer, T->Text, T->Clock, Over, T->W, T->H);
		}
		else
		{
			TimerAtlas_Compose(&T->Atlas, gTimerGpuContext, Buffer, T->Text, Over, T->W, T->H);
		}
		ID3D11Texture2D_Release(Buffer);
		if (Diag) QueryPerformanceCounter(&Composed);
		PresentHr = IDXGISwapChain1_Present(T->Swap, T->Mode == 2 ? 1 : 0, 0);
		if (Diag) QueryPerformanceCounter(&Presented);
	}
	else
	{
		T->Text[0] = 0;   // try again on next update
		if (Diag)
		{
			QueryPerformanceCounter(&Composed);
			Presented = Composed;
		}
	}
	if (Diag)
	{
		TimerDiagEvent Event = {
			.Qpc = Begin.QuadPart,
			.PlaceMs = TimerDiag_Ms(Begin.QuadPart, Placed.QuadPart),
			.ComposeMs = TimerDiag_Ms(Placed.QuadPart, Composed.QuadPart),
			.PresentMs = TimerDiag_Ms(Composed.QuadPart, Presented.QuadPart),
			.TotalMs = TimerDiag_Ms(Begin.QuadPart, Presented.QuadPart),
			.BufferHr = BufferHr, .PresentHr = PresentHr,
			.Flags = ChangeFlags, .DiskBytes = gFitDiskSize,
		};
		lstrcpynW(Event.Text, Text, _countof(Event.Text));
		TimerDiag_Store(&Event);
	}
}

// A game can raise its own window after loading (Garry's Mod does), and the timer is not moved or resized then, so it stays under.
// Only the foreground window is checked: overlays that are above the timer are left alone, to not fight with them
static void TimerWin_KeepAbove(TimerWin* T)
{
	HWND Front = GetForegroundWindow();
	if (T->Window == NULL || !T->Shown || Front == NULL || Front == T->Window) return;

	RECT Own, Other, Part;
	if (!GetWindowRect(T->Window, &Own) || !GetWindowRect(Front, &Other) || !IntersectRect(&Part, &Own, &Other)) return;

	for (HWND W = GetWindow(T->Window, GW_HWNDPREV); W; W = GetWindow(W, GW_HWNDPREV))
	{
		if (W != Front) continue;
		if (SetWindowPos(T->Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE))
		{
			Log(L"Timer window: restored z-order above the foreground window");
		}
		return;
	}
}

// moves the window when its position changed, nothing is drawn
static void TimerWin_Place(TimerWin* T, int X, int Y)
{
	if (gConfig.Overlay.TimerCorner & 1) X -= T->W;
	if (gConfig.Overlay.TimerCorner & 2) Y -= T->H;
	if (T->Window == NULL || !T->Shown || (X == T->X && Y == T->Y))
	{
		return;
	}
	SetWindowPos(T->Window, HWND_TOPMOST, X, Y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
	T->X = X;
	T->Y = Y;
}

static HWND gGameTimerWindow;   // recorded window, NULL for monitor / region of monitor
static HWND gGameTimerGame;     // window of that process
static HMONITOR gGameTimerMonitor; // recorded monitor, used when there is no recorded window
static UINT64 gUnburnFrameTime;  // capture time of the current frame in QPC ticks, pauses not subtracted
static DWORD gGameTimerPid;     // process that draws the timer itself, 0 = the timer window is used

// process of the recorded window (or of the foreground one) when wcap_layer.dll is loaded in it
// Direct3D 11 games have no layers: the timer dll is injected. Guards: accepted terms and the switch in Overlay, the allowed list
// (wcap_dx11_allowed.txt), a full screen window with d3d11.dll in the process
static BOOL GameTimer_HasD3D11(DWORD Pid)
{
	HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, Pid);
	if (Snapshot == INVALID_HANDLE_VALUE) return FALSE;
	MODULEENTRY32W Entry = { .dwSize = sizeof(Entry) };
	BOOL Found = FALSE;
	for (BOOL Ok = Module32FirstW(Snapshot, &Entry); Ok && !Found; Ok = Module32NextW(Snapshot, &Entry))
	{
		Found = lstrcmpiW(Entry.szModule, L"d3d11.dll") == 0 || lstrcmpiW(Entry.szModule, L"d3d12.dll") == 0 || lstrcmpiW(Entry.szModule, L"d3d9.dll") == 0 || lstrcmpiW(Entry.szModule, L"opengl32.dll") == 0 || lstrcmpiW(Entry.szModule, L"d3d8.dll") == 0;
	}
	CloseHandle(Snapshot);
	return Found;
}

static void GameTimer_Inject(DWORD Pid)
{
	static DWORD Done;
	if (Pid == 0 || Pid == Done || Pid == GetCurrentProcessId()) return;

	// only full screen: that is where the timer window gives micro-lags
	RECT Window;
	MONITORINFO Monitor = { .cbSize = sizeof(Monitor) };
	if (!GetWindowRect(gGameTimerGame, &Window) || !GetMonitorInfoW(MonitorFromWindow(gGameTimerGame, MONITOR_DEFAULTTONEAREST), &Monitor) ||
		Window.left > Monitor.rcMonitor.left || Window.top > Monitor.rcMonitor.top || Window.right < Monitor.rcMonitor.right || Window.bottom < Monitor.rcMonitor.bottom)
	{
		return;
	}
	if (!GameTimer_HasD3D11(Pid)) return;
	if (Dx11_State() != 'y') return;
	Done = Pid;

	HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
	if (Process == NULL) return;
	WCHAR Exe[MAX_PATH];
	DWORD Length = _countof(Exe);
	BOOL Wow = FALSE;
	BOOL Ok = QueryFullProcessImageNameW(Process, 0, Exe, &Length) && IsWow64Process(Process, &Wow);
	CloseHandle(Process);
	if (!Ok) return;
	WCHAR* Name = Exe + Length;
	while (Name > Exe && Name[-1] != L'\\') Name--;

	WCHAR Folder[MAX_PATH];
	Dx11_File(L"", Folder, _countof(Folder));
	WCHAR Windows[MAX_PATH];
	UINT WindowsLength = GetWindowsDirectoryW(Windows, _countof(Windows));
	BOOL System = WindowsLength && CompareStringOrdinal(Exe, (int)WindowsLength, Windows, (int)WindowsLength, TRUE) == CSTR_EQUAL;
	if (System)
	{
		Log(L"DX11 timer: not injected into %ls (Windows program)", Name);
		return;
	}

	WCHAR Command[2 * MAX_PATH];
	_snwprintf(Command, _countof(Command), L"\"%lswcap_dx11_inject%d.exe\" %lu", Folder, Wow ? 32 : 64, Pid);
	Command[_countof(Command) - 1] = 0;
	STARTUPINFOW Startup = { .cb = sizeof(Startup) };
	PROCESS_INFORMATION Info;
	if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Info))
	{
		Log(L"DX11 timer: cannot start the injector, error %lu", GetLastError());
		return;
	}
	CloseHandle(Info.hThread);
	CloseHandle(Info.hProcess);
	Log(L"DX11 timer: injecting into %ls (%d-bit)", Name, Wow ? 32 : 64);
}

// whether the program is in wcap_dx11_allowed.txt; read again every 2 seconds, so changes of the list work without restart.
// Every recorded program also goes to the list that the + button of the Overlay window offers.
static BOOL GameTimer_IsAllowed(DWORD Pid)
{
	static DWORD Last;
	static ULONGLONG Checked;
	static BOOL Allowed;
	if (Pid == 0 || Pid == GetCurrentProcessId()) return FALSE;
	if (Pid == Last && GetTickCount64() - Checked < 2000) return Allowed;
	const BOOL New = Pid != Last;
	Last = Pid;
	Checked = GetTickCount64();
	const BOOL Before = Allowed;
	Allowed = FALSE;
	HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
	if (!Process) return FALSE;
	WCHAR Exe[MAX_PATH];
	DWORD Length = _countof(Exe);
	if (QueryFullProcessImageNameW(Process, 0, Exe, &Length))
	{
		const WCHAR* Name = Exe + Length;
		while (Name > Exe && Name[-1] != L'\\') Name--;
		if (New) Dx11_Remember(Name);
		Allowed = Dx11_Allowed(Exe);
		if (New || Allowed != Before) Log(L"GameTimer: %ls %ls wcap_dx11_allowed.txt", Name, Allowed ? L"is in" : L"is not in");
	}
	CloseHandle(Process);
	return Allowed;
}

static DWORD GameTimer_Find(void)
{
	DWORD Pid = 0;
	gGameTimerGame = gGameTimerWindow ? gGameTimerWindow : GetForegroundWindow();
	GetWindowThreadProcessId(gGameTimerGame, &Pid);
	// no timer inside any other program: neither by injection nor by the Vulkan layer
	if (!GameTimer_IsAllowed(Pid) || Dx11_State() == 'n') return 0;
	WCHAR Name[64];
	_snwprintf(Name, _countof(Name), WCAP_GAMELAYER_NAME, Pid);
	Name[_countof(Name) - 1] = 0;
	HANDLE Event = OpenEventW(SYNCHRONIZE, FALSE, Name);
	if (Event == NULL)
	{
		GameTimer_Inject(Pid);
		return 0;
	}
	CloseHandle(Event);
	return Pid;
}

// the in-game timer is not visible any more: the game has exited, or (monitor capture) it is minimized
static BOOL GameTimer_IsGone(void)
{
	if (gGameTimerWindow == NULL && IsIconic(gGameTimerGame)) return TRUE;
	HANDLE Process = OpenProcess(SYNCHRONIZE, FALSE, gGameTimerPid);
	// ERROR_INVALID_PARAMETER is the answer for a process that does not exist; other errors (access denied) say nothing
	if (Process == NULL) return GetLastError() == ERROR_INVALID_PARAMETER;
	BOOL Exited = WaitForSingleObject(Process, 0) == WAIT_OBJECT_0;
	CloseHandle(Process);
	return Exited;
}

// in-game timer: publishes the state of the recording for wcap_layer.dll
static void GameTimer_Publish(BOOL Recording, LPCWSTR Suffix, BOOL Amber)
{
	static WcapGameTimer* Shared;
	if (Shared == NULL)
	{
		HANDLE Map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(WcapGameTimer), WCAP_GAMETIMER_NAME);
		if (Map) Shared = (WcapGameTimer*)MapViewOfFile(Map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(WcapGameTimer));
		if (Shared == NULL) return;
	}
	InterlockedIncrement(&Shared->Seq);
	Shared->Magic = WCAP_GAMETIMER_MAGIC;
	Shared->Recording = Recording;
	Shared->TargetPid = gGameTimerPid;
	Shared->Amber = Amber;
	// everything the layer needs to draw the same box as the timer window does
	HDC Screen = GetDC(NULL);
	Shared->FontPx = (unsigned)MulDiv(12, GetDeviceCaps(Screen, LOGPIXELSY), 72);
	ReleaseDC(NULL, Screen);
	Shared->TextColor = gConfig.Overlay.TimerText;
	Shared->OverColor = gConfig.Overlay.TimerOver;
	Shared->BackColor = gConfig.Overlay.TimerBack;
	Shared->Margin = (unsigned)gConfig.Overlay.BorderWidth + 8;
	Shared->Clean = !gConfig.RecordTimer;
	Shared->Corner = gConfig.Overlay.TimerCorner;
	RECT Client = { 0 };
	Shared->ClientWidth = gGameTimerPid && GetClientRect(gGameTimerGame, &Client) ? (unsigned)Client.right : 0;
	Shared->Paused = atomic_load(&gPaused) ? 1 : 0;
	Shared->StartTick = gTimerStartTick;
	Shared->PausedMs = gTimerPausedMs;
	Shared->PauseTick = gTimerPauseTick;
	Shared->Heartbeat = GetTickCount64();
	lstrcpynW(Shared->Suffix, Suffix, _countof(Shared->Suffix));
	lstrcpynW(Shared->Clock, gTimerClock, _countof(Shared->Clock));
	InterlockedIncrement(&Shared->Seq);
}

static void TimerWindowCreate(void);

static void TimerUpdate(void)
{
	if (!gTimerRunning)
	{
		return;
	}

	const ULONGLONG NowTick = GetTickCount64();
	const BOOL Paused = atomic_load(&gPaused) ? TRUE : FALSE;
	ULONGLONG PausedMs = gTimerPausedMs + (Paused ? NowTick - gTimerPauseTick : 0);
	ULONGLONG Sec = (NowTick - gTimerStartTick) > PausedMs ? (NowTick - gTimerStartTick - PausedMs) / 1000 : 0;

	WCHAR Elapsed[32];
	TimerFormatTime(Elapsed, _countof(Elapsed), Sec);

	gTimerClock[0] = 0;
	if (gConfig.ShowTimerClock && !gConfig.TimerStatic)
	{
		TimerClock_Format(gTimerClock);
	}

	// Text is the whole line as the video shows it: time part, then size part. Main is the time part alone (first MainLen characters), SizeText is the size part alone.
	WCHAR Text[96];
	WCHAR SizeText[64];
	SizeText[0] = 0;
	size_t MainLen;
	BOOL Over = FALSE;
	{
		StrFormat(Text, L"%ls", Elapsed);

		if (gConfig.EnableLimitLength && gConfig.LimitLength != 0)
		{
			WCHAR Limit[32];
			TimerFormatTime(Limit, _countof(Limit), gConfig.LimitLength);
			size_t Len = wcslen(Text);
			_snwprintf(Text + Len, _countof(Text) - Len, L" / %ls", Limit);
		}
		MainLen = wcslen(Text);

		if (gConfig.ShowTimerSize)
		{
			// file size written so far, updated 4 times per second by the frame handler
			if (gConfig.EnableLimitSize && gConfig.LimitSize > 0.0)
			{
				StrFormat(SizeText, L"%.1f / %.1f %ls",
					(double)gFitDiskSize / (1024.0 * 1024.0), gConfig.LimitSize, TR(L"MB", L"МБ"));
				Over = gFitDiskSize >= (UINT64)(gConfig.LimitSize * 1024.0 * 1024.0 * 0.95);
			}
			else
			{
				StrFormat(SizeText, L"%.1f %ls", (double)gFitDiskSize / (1024.0 * 1024.0), TR(L"MB", L"МБ"));
			}
		}
	}
	SizeText[_countof(SizeText) - 1] = 0;
	if (SizeText[0])
	{
		size_t Len = wcslen(Text);
		_snwprintf(Text + Len, _countof(Text) - Len, L"   %ls", SizeText);
	}
	Text[_countof(Text) - 1] = 0;

	// the video shows the same text, but counts the elapsed time itself from the video timeline (no pause text there, frames are not recorded during it)
	if (gConfig.RecordTimer)
	{
		TimerBurn_SetInfo(&gEncoder.Burn, Text + lstrlenW(Elapsed), Over, gConfig.Overlay.TimerText, gConfig.Overlay.TimerOver, gConfig.Overlay.TimerBack);
	}

	WCHAR Main[96];
	lstrcpynW(Main, Text, (int)MainLen + 1);
	if (Paused)
	{
		size_t Len = wcslen(Main);
		_snwprintf(Main + Len, _countof(Main) - Len, L"   %ls", TR(L"PAUSED", L"ПАУЗА"));
		Main[_countof(Main) - 1] = 0;
		Over = TRUE;   // amber text
	}

	if (gMicMuted && (gMicActive || gAudioIsMic))
	{
		size_t Len = wcslen(Main);
		_snwprintf(Main + Len, _countof(Main) - Len, L"   %ls", L"MIC OFF");
		Main[_countof(Main) - 1] = 0;
		Over = TRUE;   // amber text
	}

	// back to the timer window when the game is closed or minimized
	if (gGameTimerPid != 0 && GameTimer_IsGone())
	{
		Log(L"Timer type: switched back to WINDOW, the game is closed or minimized (game pid %lu)", gGameTimerPid);
		gGameTimerPid = 0;
		TimerWindowCreate();
	}

	// recording can start before the game presents its first frame (loading screen): keep looking for the layer
	if (gConfig.ShowTimer && gGameTimerPid == 0 && (gGameTimerPid = GameTimer_Find()) != 0)
	{
		TimerWin_Destroy(&gTimerWin);
		Log(L"Timer type: switched to IN-GAME, the game can draw it now (game pid %lu)", gGameTimerPid);
	}

	// the in-game timer shows the same line as the window: limit, PAUSED, MIC OFF, size (it counts the time itself)
	{
		WCHAR Status[96];
		_snwprintf(Status, _countof(Status), L"%ls%ls%ls", Main + lstrlenW(Elapsed), SizeText[0] ? L"   " : L"", SizeText);
		Status[_countof(Status) - 1] = 0;
		GameTimer_Publish(TRUE, Status, Over);
	}

	if (gConfig.TimerStatic)
	{
		// diagnostics (TimerStatic=1 in ini): the window shows fixed text, it is drawn once and never updated or resized,
		// to see if only the presence of a window over the game causes the delays and not its updates
		lstrcpynW(Main, L"REC", _countof(Main));
		SizeText[0] = 0;
		Over = FALSE;
	}

	if (gTimerWin.Window == NULL)
	{
		// timer is only recorded into the video, no window to update
		return;
	}

	RECT Target;
	if (!BorderGetRect(&Target) || Target.right <= Target.left || Target.bottom <= Target.top)
	{
		TimerWin_Hide(&gTimerWin);
		return;
	}

	TimerWin_KeepAbove(&gTimerWin);

	const BOOL OverChanged = Over != gTimerOver;
	gTimerOver = Over;

	const int Margin = (int)gConfig.Overlay.BorderWidth + 8;
	int X = gConfig.Overlay.TimerCorner & 1 ? Target.right - Margin : Target.left + Margin;
	int Y = gConfig.Overlay.TimerCorner & 2 ? Target.bottom - Margin : Target.top + Margin;

	// one line: time (with limit, PAUSED), then file size
	WCHAR Line[96];
	StrFormat(Line, L"%ls", Main);
	if (SizeText[0])
	{
		size_t Len = wcslen(Line);
		_snwprintf(Line + Len, _countof(Line) - Len, L"   %ls", SizeText);
	}
	Line[_countof(Line) - 1] = 0;

	// the window is updated only when the text changed, and not more often than every WCAP_TIMER_PAINT_MS.
	// Color change (pause, limit almost reached) is shown at once
	if (gTimerWin.Text[0] == 0 || OverChanged ||
		((wcscmp(Line, gTimerWin.Text) != 0 || wcscmp(gTimerClock, gTimerWin.Clock) != 0) && NowTick - gTimerLastPaintTick >= WCAP_TIMER_PAINT_MS))
	{
		UINT ChangeFlags = 0;
		if (gTimerDiagEnabled)
		{
			if (!gTimerWin.Text[0]) ChangeFlags |= 1;
			if (wcscmp(Elapsed, gTimerDiagLastElapsed) != 0) ChangeFlags |= 2;
			if (wcscmp(SizeText, gTimerDiagLastSize) != 0) ChangeFlags |= 4;
			if (OverChanged) ChangeFlags |= 8;
			if (wcscmp(Line, gTimerWin.Text) != 0) ChangeFlags |= 64;
			lstrcpynW(gTimerDiagLastElapsed, Elapsed, _countof(gTimerDiagLastElapsed));
			lstrcpynW(gTimerDiagLastSize, SizeText, _countof(gTimerDiagLastSize));
		}
		TimerWin_SetText(&gTimerWin, Line, Over, X, Y, ChangeFlags);
		gTimerLastPaintTick = NowTick;
	}
	else
	{
		TimerWin_Place(&gTimerWin, X, Y);
	}
}

// creates the timer window on screen, gTimerWin stays empty when Windows cannot hide them from capture (the video can still get the timer)
static void TimerWindowCreate(void)
{
	static BOOL Registered;
	HINSTANCE Instance = GetModuleHandleW(NULL);
	if (!Registered)
	{
		WNDCLASSEXW Class =
		{
			.cbSize = sizeof(Class),
			.lpfnWndProc = DefWindowProcW,
			.hInstance = Instance,
			.lpszClassName = L"wcap_timer_window",
		};
		if (!RegisterClassExW(&Class))
		{
			return;
		}
		Registered = TRUE;
	}

	HDC Screen = GetDC(NULL);
	int Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
	ReleaseDC(NULL, Screen);
	gTimerFont = CreateFontW(-MulDiv(12, Dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
	gTimerFontSmall = CreateFontW(-MulDiv(17, Dpi, 144), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
	if (gTimerFont == NULL)
	{
		return;
	}

	if (!TimerWin_Create(&gTimerWin))
	{
		DeleteObject(gTimerFont);
		if (gTimerFontSmall) { DeleteObject(gTimerFontSmall); gTimerFontSmall = NULL; }
		gTimerFont = NULL;
		return;
	}
}

static void TimerStart(void)
{
	if (!gTimerRunning)
	{
		// gEncoder.StartTime is still 0 here (it is set by the first captured frame), so the origin of the diagnostics is taken now,
		// together with the wall clock time of the same moment: event time = wall clock here + wall_from_recording_ms, and that can be compared
		// with the lines of wcap.log and with PresentMon ("PresentMon: started at ..." has its own wall clock time)
		LARGE_INTEGER DiagOrigin;
		QueryPerformanceCounter(&DiagOrigin);
		SYSTEMTIME DiagWall;
		GetLocalTime(&DiagWall);
		TimerDiag_Reset(gConfig.EncoderDiag, gTickFreq.QuadPart, DiagOrigin.QuadPart);
		gTimerDiagLastElapsed[0] = 0;
		gTimerDiagLastSize[0] = 0;
		if (gConfig.EncoderDiag)
		{
			MemDiag_Start(&gMemDiag);
		}
		if (gTimerDiagEnabled)
		{
			Log(L"TimerDiag enabled: qpc_frequency=%lld recording_origin_qpc=%lld origin_wall_clock=%02u:%02u:%02u.%03u capacity=%u; buffered until encoder stop; flags: first=1 time=2 size=4 color=8 resize=16 move=32 text=64",
				(long long)gTickFreq.QuadPart, (long long)DiagOrigin.QuadPart, DiagWall.wHour, DiagWall.wMinute, DiagWall.wSecond, DiagWall.wMilliseconds, (unsigned)TIMER_DIAG_CAPACITY);
		}
	}
	// timer on screen and timer in the video are two separate settings, either one needs the text to be updated
	// (the in-game timer needs the state even when both are off)
	if (gTimerRunning)
	{
		return;
	}

	gTimerStartTick = GetTickCount64();
	gTimerOver = FALSE;
	gTimerLastPaintTick = 0;

	// "Show Recording Timer": inside the game frame when the layer is there, otherwise the usual window
	gGameTimerPid = gConfig.ShowTimer ? GameTimer_Find() : 0;
	if (gConfig.ShowTimer && gGameTimerPid == 0)
	{
		TimerWindowCreate();
	}
	DWORD GamePid = 0;
	if (gConfig.ShowTimer) GetWindowThreadProcessId(gGameTimerGame, &GamePid);
	Log(L"Timer type: %ls (game pid %lu)", !gConfig.ShowTimer ? L"OFF" : gGameTimerPid ? L"IN-GAME, drawn inside the game" : L"WINDOW over the game, the layer was not found in the game", GamePid);

	gTimerRunning = TRUE;
	SetTimer(gWindow, WCAP_TIMER_TIMER, gConfig.Overlay.UpdateMs < WCAP_TIMER_INTERVAL ? gConfig.Overlay.UpdateMs : WCAP_TIMER_INTERVAL, NULL);
	TimerUpdate();
}

static void TimerStop(void)
{
	if (gTimerRunning) GameTimer_Publish(FALSE, L"", FALSE);
	gTimerRunning = FALSE;
	KillTimer(gWindow, WCAP_TIMER_TIMER);
	TimerWin_Destroy(&gTimerWin);
	if (gTimerFont)
	{
		DeleteObject(gTimerFont);
		if (gTimerFontSmall) { DeleteObject(gTimerFontSmall); gTimerFontSmall = NULL; }
		gTimerFont = NULL;
	}
}

// name of the video file without extension, the log and PresentMon files of the recording have the same name
static void RecordingBaseName(WCHAR* Out)
{
	lstrcpynW(Out, PathFindFileNameW(gRecordingPath), MAX_PATH);
	PathRemoveExtensionW(Out);
}

static void LogAdapterName(ID3D11Device* Device)
{
	IDXGIDevice* Dxgi;
	if (SUCCEEDED(ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void**)&Dxgi)))
	{
		IDXGIAdapter* Adapter;
		if (SUCCEEDED(IDXGIDevice_GetAdapter(Dxgi, &Adapter)))
		{
			DXGI_ADAPTER_DESC Desc;
			if (SUCCEEDED(IDXGIAdapter_GetDesc(Adapter, &Desc)))
			{
				Log(L"GPU adapter of the capture: %ls (vendor 0x%04X)", Desc.Description, (unsigned)Desc.VendorId);
			}
			IDXGIAdapter_Release(Adapter);
		}
		IDXGIDevice_Release(Dxgi);
	}
}

// from here the lines of the recording go to its own file in "Logs" (see Log_SetRecording), wcap.log gets only the two lines about it
#include "wcap_windiag.h" // TEMPORARY

// set by CreateDevice, which runs before the log of the recording is opened
static WCHAR gEncSwapNote[384];

static void StartRecordingLog(ID3D11Device* Device, HWND Window, const SYSTEMTIME* Time)
{
	lstrcpynW(gLogFolderOverride, gConfig.LogFolder, MAX_PATH);
	lstrcpynW(gPresentMonLogFolderOverride, gConfig.PresentMonLogFolder, MAX_PATH);
	WCHAR BaseName[MAX_PATH];
	RecordingBaseName(BaseName);
	gVideoLogOff = !gConfig.VideoLogRecord;
	if (!gVideoLogOff) Log(L"Recording started, its log: %ls.log in the video logs folder", BaseName);
	SetTimer(gWindow, WCAP_WINDIAG_TIMER, 500, &WinDiag_Tick); // TEMPORARY
	Log_SetRecording(BaseName);

	Log(L"Recording started %04u-%02u-%02u %02u:%02u:%02u, video file %ls", Time->wYear, Time->wMonth, Time->wDay, Time->wHour, Time->wMinute, Time->wSecond, gRecordingPath);
	Config_LogSettings(&gConfig);
	LogAdapterName(Device);
	if (gEncSwapNote[0]) Log(L"%ls", gEncSwapNote);
	Log(L"TimerDiag requested: TimerGpu=%u (0=auto 1=AMD 2=NVIDIA 3=chosen adapter %04X:%04X), ShowTimer=%d", (unsigned)gConfig.Overlay.TimerGpu, (unsigned)gConfig.Overlay.TimerGpuVendor, (unsigned)gConfig.Overlay.TimerGpuDevice, (int)gConfig.ShowTimer);
	TimerDiag_LogMonitor(Window ? MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST) : gBorderMonitor);
	if (Window != NULL)
	{
		WCHAR Title[128] = L"";
		GetWindowTextW(Window, Title, _countof(Title));
		DWORD Pid = 0;
		GetWindowThreadProcessId(Window, &Pid);
		Log(L"Capture target: window \"%ls\", pid=%lu", Title, (unsigned long)Pid);
	}
	else
	{
		Log(L"Capture target: monitor");
	}
}

// title of the captured window made usable as the start of a file name, empty if there is nothing usable
static void RecordingWindowName(HWND Window, WCHAR* Out, int Count)
{
	WCHAR Title[256] = L"";
	GetWindowTextW(Window, Title, _countof(Title));
	int Length = 0;
	for (const WCHAR* c = Title; *c && Length < Count - 1; c++)
	{
		// characters Windows does not allow in file names are removed, runs of spaces become one space
		if (*c < 32 || wcschr(L"<>:\"/\\|?*", *c)) continue;
		if (*c == L' ' && (Length == 0 || Out[Length - 1] == L' ')) continue;
		Out[Length++] = *c;
	}
	// a long title was cut: do not leave half of a two-unit character (emoji)
	if (Length && Out[Length - 1] >= 0xD800 && Out[Length - 1] <= 0xDBFF) Length--;
	while (Length && (Out[Length - 1] == L' ' || Out[Length - 1] == L'.')) Length--;
	Out[Length] = 0;
}

static void StartRecording(ID3D11Device* Device, HWND Window)
{
	gGameTimerWindow = Window;
	SYSTEMTIME Time;
	GetLocalTime(&Time);

	int Error = SHCreateDirectoryExW(NULL, gConfig.OutputFolder, NULL);
	if (Error != ERROR_SUCCESS && Error != ERROR_FILE_EXISTS && Error != ERROR_ALREADY_EXISTS)
	{
		ShowNotification(TR(L"Cannot create output folder!", L"Не удалось создать папку для записей!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}

	WCHAR Filename[256];
	// start of the name: "Name" from settings, else the title of the window when a window is captured
	WCHAR WindowName[64] = L"";
	if (gConfig.WindowNameInFile && !gConfig.RecordingName[0] && Window)
	{
		RecordingWindowName(Window, WindowName, _countof(WindowName));
	}
	LPCWSTR Prefix = gConfig.RecordingName[0] ? gConfig.RecordingName : WindowName;
	if (Prefix[0])
	{
		StrFormat(Filename, L"%ls_%04u%02u%02u_%02u%02u%02u.mp4", Prefix, Time.wYear, Time.wMonth, Time.wDay, Time.wHour, Time.wMinute, Time.wSecond);
	}
	else
	{
		StrFormat(Filename, L"%04u%02u%02u_%02u%02u%02u.mp4", Time.wYear, Time.wMonth, Time.wDay, Time.wHour, Time.wMinute, Time.wSecond);
	}

	StrCpyW(gRecordingPath, gConfig.OutputFolder);
	PathAppendW(gRecordingPath, Filename);
	StartRecordingLog(Device, Window, &Time);

	DWM_TIMING_INFO Info = { .cbSize = sizeof(Info) };
	HR(DwmGetCompositionTimingInfo(NULL, &Info));

	DWORD FramerateNum = Info.rateCompose.uiNumerator;
	DWORD FramerateDen = Info.rateCompose.uiDenominator;

	Config* RecConfig = &gConfig;
	if (Config_LimitsFit(&gConfig))
	{
		// pick output size, framerate and audio bitrate that give best quality for requested size
		BOOL HasAudio = gConfig.CaptureAudio || (gConfig.MicEnabled && gConfig.MicMode != CONFIG_MIC_FILE);
		DWORD NativeFps = FramerateDen ? (FramerateNum + FramerateDen / 2) / FramerateDen : 60;

		// both limits are on: bitrate is planned so that Limit Length ends at Limit Size
		gFitConfig = gConfig;
		gFitConfig.VideoRateMode = CONFIG_RATE_FIT;
		gFitConfig.FitSizeMB = gConfig.LimitSize;
		gFitConfig.FitDurationSec = gConfig.LimitLength;

		FitPlan Plan;
		Config_FitPlan(&gFitConfig, HasAudio, gCapture.Rect.right - gCapture.Rect.left, gCapture.Rect.bottom - gCapture.Rect.top, NativeFps, &Plan);

		gFitConfig.VideoMaxWidth = Plan.Width;
		gFitConfig.VideoMaxHeight = Plan.Height;
		gFitConfig.VideoMaxFramerate = Plan.Fps;
		gFitConfig.VideoFpsMode = CONFIG_FPS_CONSTANT;   // planned framerate, constant
		gFitConfig.AudioCodec = CONFIG_AUDIO_AAC;
		if (Plan.AudioKbps)
		{
			gFitConfig.AudioBitrate = Plan.AudioKbps;
		}
		RecConfig = &gFitConfig;
	}

	const DWORD MaxFramerate = Config_MaxFramerate(RecConfig);
	if (MaxFramerate > 0 && MaxFramerate * FramerateDen < FramerateNum)
	{
		// limit rate only if max framerate is specified and it is lower than compositor framerate
		gRecordingLimitFramerate = MaxFramerate;
		FramerateNum = MaxFramerate;
		FramerateDen = 1;
	}
	else
	{
		gRecordingLimitFramerate = 0;
	}

	EncoderConfig EncConfig =
	{
		.Width = gCapture.Rect.right - gCapture.Rect.left,
		.Height = gCapture.Rect.bottom - gCapture.Rect.top,
		.FramerateNum = FramerateNum,
		.FramerateDen = FramerateDen,
		.Config = RecConfig,
	};

	gRecordAudio = FALSE;
	gMicActive = FALSE;
	gMicMixing = FALSE;
	gMicFile = FALSE;
	gAudioIsMic = FALSE;
	gGameGain = (float)min(gConfig.GameVolume, 100u) / 100.0f;

	if (gConfig.CaptureAudio)
	{
		HWND ApplicationWindow = gConfig.ApplicationLocalAudio && AudioCapture_CanCaptureApplicationLocal() ? Window : NULL;
		if (!AudioCapture_Start(&gAudio, ApplicationWindow))
		{
			ShowNotification(TR(L"Cannot capture audio!", L"Не удалось захватить звук!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
			ScreenCapture_Stop(&gCapture);
			ID3D11Device_Release(Device);
			Log_SetRecording(NULL);
			return;
		}
		gRecordAudio = TRUE;
	}

	if (gConfig.MicEnabled)
	{
		BOOL MixMic = gConfig.MicMode != CONFIG_MIC_FILE;
		BOOL SaveMic = gConfig.MicMode != CONFIG_MIC_MIX;

		if (MixMic && !gRecordAudio)
		{
			// no system audio, microphone becomes the only audio track in video
			if (!AudioCapture_StartMicrophone(&gAudio, gConfig.MicDevice))
			{
				ShowNotification(TR(L"Cannot capture microphone!", L"Не удалось захватить микрофон!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
				ScreenCapture_Stop(&gCapture);
				ID3D11Device_Release(Device);
				Log_SetRecording(NULL);
				return;
			}
			gRecordAudio = TRUE;
			gAudioIsMic = TRUE;
			Config_StartMicFx(&gAudioMicFx, gAudio.Format, &gConfig);
			if (!AudioCapture_IsFloat32(gAudio.Format))
			{
				gAudioMicFx.Active = false;
			}
			MixMic = FALSE;
		}

		if (MixMic || SaveMic)
		{
			// separate microphone capture, for mixing into system audio and/or for saving to separate file
			if (AudioCapture_StartMicrophone(&gMic, gConfig.MicDevice))
			{
				gMicActive = TRUE;

				Config_StartMicFx(&gMicFx, gMic.Format, &gConfig);
				if (!AudioCapture_IsFloat32(gMic.Format))
				{
					gMicFx.Active = false;
				}

				if (MixMic)
				{
					if (MicMixer_Create(&gMixer, gAudio.Format, gMic.Format, (uint64_t)gTickFreq.QuadPart))
					{
						gMicMixing = TRUE;
					}
					else
					{
						ShowNotification(TR(L"Unsupported microphone format, cannot mix it into video", L"Неподдерживаемый формат микрофона, его нельзя подмешать в видео"), TR(L"Microphone", L"Микрофон"), NIIF_WARNING);
					}
				}

				if (SaveMic)
				{
					WCHAR MicPath[MAX_PATH];
					lstrcpynW(MicPath, gRecordingPath, MAX_PATH);
					PathRemoveExtensionW(MicPath);
					lstrcatW(MicPath, L"_mic.wav");

					if (MicWav_Open(&gMicWav, MicPath, gMic.Format, (uint64_t)gTickFreq.QuadPart))
					{
						gMicFile = TRUE;
					}
					else
					{
						ShowNotification(TR(L"Cannot create microphone file", L"Не удалось создать файл микрофона"), TR(L"Microphone", L"Микрофон"), NIIF_WARNING);
					}
				}

				if (!gMicMixing && !gMicFile)
				{
					// nothing to do with microphone data
					AudioCapture_Stop(&gMic);
					gMicActive = FALSE;
				}
			}
			else
			{
				ShowNotification(TR(L"Cannot capture microphone, recording without it", L"Не удалось захватить микрофон, запись идёт без него"), TR(L"Microphone", L"Микрофон"), NIIF_WARNING);
			}
		}
	}

	if (gRecordAudio)
	{
		EncConfig.AudioFormat = gAudio.Format;
	}

	if (!Encoder_Start(&gEncoder, Device, gRecordingPath, &EncConfig))
	{
		if (gRecordAudio)
		{
			AudioCapture_Stop(&gAudio);
		}
		FinishMic();
		gRecordAudio = FALSE;
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		Log_SetRecording(NULL);
		return;
	}

	if (gEncoder.RateControlFallback)
	{
		ShowNotification(TR(L"Video encoder does not support selected rate control mode, regular VBR with bitrate is used instead. Try software encoder or Bitrate mode.", L"Видеоэнкодер не поддерживает выбранный режим управления битрейтом, вместо него используется обычный VBR с заданным битрейтом. Попробуйте программный энкодер или режим «Битрейт»."), TR(L"Video Encoder", L"Видеоэнкодер"), NIIF_WARNING);
	}
	else if (Config_LimitsFit(&gConfig))
	{
		// tell what was picked for requested size
		double Fps = (double)gEncoder.FramerateNum / (double)gEncoder.FramerateDen;
		double Bpp = (double)gEncoder.VideoBitrateKbps * 1000.0 / ((double)gEncoder.OutputWidth * (double)gEncoder.OutputHeight * Fps);

		WCHAR Text[512];
		StrFormat(Text, L"%ux%u @ %.0f fps, video %u kbit/s%ls. %ls",
			gEncoder.OutputWidth, gEncoder.OutputHeight, Fps, gEncoder.VideoBitrateKbps,
			gRecordAudio ? L", audio picked automatically" : L"",
			Bpp < 0.02 ? L"Size budget is very small for this video, recording may end early." : L"");
		Log(L"Fit to Size: %ls", Text);
	}

	gMicDown = FALSE;
	gMicNextRestart = 0;
	gDiagAudioEnd = 0;
	gDiagMicEnd = 0;
	gDiagNextLog = 0;
	gFitNextCheck = 0;
	gFitDiskSize = 0;
	gFitNextLog = 0;
	gSizeLevel = 0;
	gSizeProjected = 0;
	gSizeBaseTime = 0;
	gSizeBaseLevel = 0;
	gSizeRate = 0.0;
	gStopBySize = FALSE;
	gDiagWaits = 0;
	gAudioNextTime = 0;
	gDiagAudioGaps = 0;
	gDiagAudioGapFrames = 0;
	gDiagAudioOverlaps = 0;
	gDiagFrames = 0;
	Log(L"StartRecording: ok, file=%ls, audio=%d, mic=%d, micMixing=%d, micFile=%d, encoder=%ux%u", gRecordingPath, (int)gRecordAudio, (int)gMicActive, (int)gMicMixing, (int)gMicFile, gEncoder.OutputWidth, gEncoder.OutputHeight);
	if (gConfig.PresentMonRecord)
	{
		// PresentMon starts after the recording itself, so it never delays the start of the video
		WCHAR BaseName[MAX_PATH];
		lstrcpynW(BaseName, PathFindFileNameW(gRecordingPath), MAX_PATH);
		PathRemoveExtensionW(BaseName);
		if (!PresentMon_FindExe(NULL))
		{
			ShowNotification(TR(L"PresentMon was not found next to Wcap Enhanced. Tick \"PresentMon Record\" in settings to download it.", L"PresentMon не найден рядом с Wcap Enhanced. Отметьте \"Запись PresentMon\" в настройках, чтобы скачать его."), L"PresentMon", NIIF_WARNING);
		}
		else if (!PresentMon_CanTrace())
		{
			ShowNotification(TR(L"PresentMon needs administrator rights: run Wcap Enhanced as administrator.", L"Для PresentMon нужны права администратора: запустите Wcap Enhanced от администратора."), L"PresentMon", NIIF_WARNING);
		}
		else if (!PresentMon_Start(&gPresentMon, BaseName, PresentMon_TargetPid(Window)))
		{
			ShowNotification(TR(L"PresentMon could not be started, see wcap.log.", L"Не удалось запустить PresentMon, подробности в wcap.log."), L"PresentMon", NIIF_WARNING);
		}
	}
	atomic_store(&gPaused, 0);
	atomic_store(&gPauseStart, 0);
	atomic_store(&gPauseTotal, 0);
	gMicMuted = FALSE;   // every recording starts with the microphone on
	gTimerPausedMs = 0;
	gTimerPauseTick = 0;
	gRecordingNextTooltip = 0;
	gRecordingNextEncode = 0;
	gRecordingLastFrame = 0;
	gRecordingDroppedFrames = 0;
	// system border is always yellow, when it can be hidden we draw our own
	BOOL CustomBorder = gConfig.ShowRecordingBorder && ScreenCapture_CanHideRecordingBorder() && BorderStart();
	ScreenCapture_Start(&gCapture, gConfig.MouseCursor, gConfig.ShowRecordingBorder && !CustomBorder, gConfig.IncludeSecondaryWindows, gRecordingLimitFramerate);
	TimerStart();

	if (gRecordAudio || gMicActive)
	{
		SetTimer(gWindow, WCAP_AUDIO_CAPTURE_TIMER, WCAP_AUDIO_CAPTURE_INTERVAL, NULL);
	}
	SetTimer(gWindow, WCAP_VIDEO_UPDATE_TIMER, WCAP_VIDEO_UPDATE_INTERVAL, NULL);

	UpdateTrayIcon(gIcon2);
	gRecordingState = SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
	gRecording = TRUE;

	ID3D11Device_Release(Device);
}

static void LogSyncStats(uint64_t Now)
{
	if (gEncoder.StartTime == 0 || Now < gDiagNextLog)
	{
		return;
	}
	gDiagNextLog = Now + 30 * (uint64_t)gTickFreq.QuadPart;

	const double F = (double)gTickFreq.QuadPart;
	double Elapsed = (double)(int64_t)(Now - gEncoder.StartTime) / F;
	double VideoAgo = (double)(int64_t)(Now - gEncoder.VideoLastTime) * 1000.0 / F;
	double AudioBehind = gDiagAudioEnd ? (double)(int64_t)(Now - gDiagAudioEnd) * 1000.0 / F : -1.0;
	double MicBehind = gDiagMicEnd ? (double)(int64_t)(Now - gDiagMicEnd) * 1000.0 / F : -1.0;

	Log(L"SYNC t=%.0fs video: frames=%u (avg %.1f fps), last frame %.0f ms ago, dropped=%u | sysAudio: encoded up to %.0f ms behind now, devTimestamp=%d, devMinusPos=%.0f ms | mic: read up to %.0f ms behind now, devTimestamp=%d, devMinusPos=%.0f ms, mixFifo=%u frames, gaps=%u, skips=%u, waits=%u | audioFix: gaps=%u (%.0f ms silence), overlaps=%u, ringDrops sys=%u mic=%u, discont sys=%u",
		Elapsed, (unsigned)gDiagFrames, Elapsed > 0 ? (double)gDiagFrames / Elapsed : 0.0, VideoAgo, (unsigned)gRecordingDroppedFrames,
		AudioBehind, gRecordAudio ? (int)gAudio.UseDeviceTimestamp : -1, (double)gAudio.DiagDeviceMinusPos * 1000.0 / F,
		MicBehind, gMicActive ? (int)gMic.UseDeviceTimestamp : -1, (double)gMic.DiagDeviceMinusPos * 1000.0 / F,
		(unsigned)gMixer.Count, (unsigned)gMixer.GapCount, (unsigned)gMixer.SkipCount, (unsigned)gDiagWaits,
		(unsigned)gDiagAudioGaps, gAudio.Format ? (double)gDiagAudioGapFrames * 1000.0 / gAudio.Format->nSamplesPerSec : 0.0, (unsigned)gDiagAudioOverlaps,
		(unsigned)atomic_load(&gAudio.DropPackets), (unsigned)atomic_load(&gMic.DropPackets), (unsigned)atomic_load(&gAudio.DiscontPackets));
}

// applies game volume, mixes microphone into chunk and sends it to encoder
static void EncodeAudioRaw(void* Samples, UINT32 Frames, UINT64 Time)
{
	// game / system sound volume goes first, so only the game gets quieter and microphone is added at full level after it
	if (!gAudioIsMic && gGameGain != 1.0f && AudioCapture_IsFloat32(gAudio.Format))
	{
		float* Data = (float*)Samples;
		const size_t Count = (size_t)Frames * gAudio.Format->nChannels;
		for (size_t i = 0; i < Count; i++)
		{
			Data[i] *= gGameGain;
		}
	}
	if (gMicMixing)
	{
		MicMixer_Mix(&gMixer, (float*)Samples, Frames, Time);
	}
	Encoder_NewSamples(&gEncoder, Samples, Frames, Time, gTickFreq.QuadPart);
	gDiagAudioEnd = Time + Frames * (uint64_t)gTickFreq.QuadPart / gAudio.Format->nSamplesPerSec;
}

// Keeps audio timeline equal to wall-clock timeline (same as video):
// - missing packets (stall, device glitch, dropped data) are replaced with silence
// - overlapping packets get overlapping part skipped
// Without this the encoder counts only samples it receives, so any lost audio shifts everything after it.
static void EncodeAudioChunk(BYTE* Samples, UINT32 Frames, UINT64 Time)
{
	static BYTE Silence[65536];

	const UINT64 F = (UINT64)gTickFreq.QuadPart;
	const UINT32 Rate = gAudio.Format->nSamplesPerSec;
	const UINT32 BytesPerFrame = gAudio.Format->nBlockAlign;
	const UINT64 Tolerance = F * 20 / 1000;

	if (gAudioNextTime == 0)
	{
		gAudioNextTime = gEncoder.StartTime;
	}

	if (Time > gAudioNextTime + Tolerance)
	{
		UINT64 GapFrames = (Time - gAudioNextTime) * Rate / F;
		gDiagAudioGaps++;
		gDiagAudioGapFrames += GapFrames;
		Log(L"Audio gap: %.1f ms missing at t=%.3fs, filling with silence", (double)GapFrames * 1000.0 / Rate, (double)(int64_t)(gAudioNextTime - gEncoder.StartTime) / F);

		const UINT32 MaxChunk = sizeof(Silence) / BytesPerFrame;
		while (GapFrames != 0)
		{
			UINT32 N = GapFrames > MaxChunk ? MaxChunk : (UINT32)GapFrames;
			ZeroMemory(Silence, (size_t)N * BytesPerFrame); // mixer modifies buffer in place
			EncodeAudioRaw(Silence, N, gAudioNextTime);
			gAudioNextTime += (UINT64)N * F / Rate;
			GapFrames -= N;
		}
	}
	else if (Time + Tolerance < gAudioNextTime)
	{
		UINT64 Skip = (gAudioNextTime - Time) * Rate / F;
		gDiagAudioOverlaps++;
		if (Skip >= Frames)
		{
			return;
		}
		Samples += Skip * BytesPerFrame;
		Frames -= (UINT32)Skip;
		Time = gAudioNextTime;
	}

	// device timestamps jitter by a few ms, but audio samples are contiguous: always use continuous timeline here.
	// jittery times make mic mixer drop/skip a few samples on every chunk, which is heard as clicks
	Time = gAudioNextTime;

	EncodeAudioRaw(Samples, Frames, Time);
	gAudioNextTime = Time + (UINT64)Frames * F / Rate;
}

// Microphone watchdog: USB microphones can stop delivering data in the middle of a long recording (device reset,
// driver glitch, port power saving). Capture is restarted, so microphone keeps being recorded for the rest of the recording.
// Gap in microphone data is filled with silence by mixer / wav writer, system audio never waits for it.

#define MIC_WATCHDOG_SILENCE_SEC 2

static void MicWatchdog(UINT64 Now)
{
	const UINT64 F = (UINT64)gTickFreq.QuadPart;

	if (!gMicActive && !gMicDown)
	{
		return;
	}
	if (Now < gMicNextRestart)
	{
		return;
	}

	if (gMicActive)
	{
		UINT64 Last = atomic_load_explicit(&gMic.LastPacketQpc, memory_order_relaxed);
		INT32 Failed = atomic_load_explicit(&gMic.FailedHr, memory_order_relaxed);
		BOOL Silent = Now > Last && Now - Last > MIC_WATCHDOG_SILENCE_SEC * F;
		if (Failed >= 0 && !Silent)
		{
			return;
		}

		Log(L"Microphone: no data for %.1f s (GetBuffer hr=0x%08x), restarting microphone capture", (double)(int64_t)(Now - Last) / (double)F, (unsigned)Failed);
		AudioCapture_Stop(&gMic);
		gMicActive = FALSE;
		gMicDown = TRUE;
	}

	gMicNextRestart = Now + MIC_WATCHDOG_SILENCE_SEC * F;

	const UINT32 OldRate = gMixer.InRate;
	const UINT32 OldChannels = gMixer.InChannels;
	const UINT32 FileRate = gMicWav.Rate;
	const UINT32 FileChannels = gMicWav.Channels;

	if (!AudioCapture_StartMicrophone(&gMic, gConfig.MicDevice))
	{
		Log(L"Microphone: restart failed, will try again");
		return;
	}
	gMicActive = TRUE;
	gMicDown = FALSE;
	Log(L"Microphone: capture restarted (%u Hz, %u ch)", (unsigned)gMic.Format->nSamplesPerSec, (unsigned)gMic.Format->nChannels);

	// volume / gate state depends on rate and channels
	if (gMicFx.Rate != gMic.Format->nSamplesPerSec || gMicFx.Channels != gMic.Format->nChannels)
	{
		Config_StartMicFx(&gMicFx, gMic.Format, &gConfig);
		if (!AudioCapture_IsFloat32(gMic.Format))
		{
			gMicFx.Active = false;
		}
	}

	// device can come back with different format
	if (gMicMixing && (gMic.Format->nSamplesPerSec != OldRate || gMic.Format->nChannels != OldChannels))
	{
		MicMixer_Destroy(&gMixer);
		gMicMixing = MicMixer_Create(&gMixer, gAudio.Format, gMic.Format, (uint64_t)gTickFreq.QuadPart) ? TRUE : FALSE;
		Log(L"Microphone: format changed, mixer %ls", gMicMixing ? L"recreated" : L"disabled");
	}
	if (gMicFile && (gMic.Format->nSamplesPerSec != FileRate || gMic.Format->nChannels != FileChannels))
	{
		// wav header cannot change in the middle of the file, finish it here
		MicWav_Close(&gMicWav);
		gMicFile = FALSE;
		Log(L"Microphone: format changed, separate wav file is finished");
	}
	if (!gMicMixing && !gMicFile)
	{
		AudioCapture_Stop(&gMic);
		gMicActive = FALSE;
	}
}

// throws away everything the audio devices have captured so far (used while paused)
static void DiscardCapturedAudio(void)
{
	AudioCaptureData Data;
	if (gMicActive)
	{
		while (AudioCapture_GetData(&gMic, &Data, gEncoder.StartTime))
		{
			AudioCapture_ReleaseData(&gMic, &Data);
		}
	}
	if (gRecordAudio)
	{
		while (AudioCapture_GetData(&gAudio, &Data, gEncoder.StartTime))
		{
			AudioCapture_ReleaseData(&gAudio, &Data);
		}
	}
}

static void EncodeCapturedAudio(BOOL Final)
{
	if (gEncoder.StartTime == 0)
	{
		// we don't know when first video frame starts yet
		return;
	}

	LARGE_INTEGER NowQpc;
	QueryPerformanceCounter(&NowQpc);
	if (!Final)
	{
		MicWatchdog((UINT64)NowQpc.QuadPart);
	}

	if (atomic_load(&gPaused))
	{
		DiscardCapturedAudio();
		return;
	}
	const uint64_t PauseTotal = atomic_load(&gPauseTotal);

	if (gMicActive)
	{
		AudioCaptureData MicData;
		while (AudioCapture_GetData(&gMic, &MicData, gEncoder.StartTime))
		{
			// timeline without pauses
			MicData.Time = MicData.Time > PauseTotal ? MicData.Time - PauseTotal : 0;

			// volume, filters and noise reduction, in place: mixer and wav file both get the processed samples
			if (gMicFx.Active)
			{
				MicFx_Process(&gMicFx, (float*)MicData.Samples, (uint32_t)MicData.Count);

				// noise reduction delays audio, so processed samples belong to earlier time
				uint64_t Shift = (uint64_t)MicFx_LatencyFrames(&gMicFx) * (uint64_t)gTickFreq.QuadPart / gMic.Format->nSamplesPerSec;
				MicData.Time = MicData.Time > Shift ? MicData.Time - Shift : 0;
			}
			if (gMicMuted)
			{
				// muted: silence goes to the mixer and the wav file, so timeline and sync stay the same
				ZeroMemory(MicData.Samples, (size_t)MicData.Count * gMic.Format->nBlockAlign);
			}
			if (gMicMixing)
			{
				MicMixer_Push(&gMixer, (const float*)MicData.Samples, (uint32_t)MicData.Count, MicData.Time);
			}
			if (gMicFile)
			{
				MicWav_Write(&gMicWav, (const float*)MicData.Samples, (uint32_t)MicData.Count, MicData.Time, gEncoder.StartTime);
			}
			gDiagMicEnd = MicData.Time + MicData.Count * (uint64_t)gTickFreq.QuadPart / gMic.Format->nSamplesPerSec;
			AudioCapture_ReleaseData(&gMic, &MicData);
		}
	}

	if (!gRecordAudio)
	{
		return;
	}

	AudioCaptureData Data;
	while (AudioCapture_GetData(&gAudio, &Data, gEncoder.StartTime))
	{
		Data.Time = Data.Time > PauseTotal ? Data.Time - PauseTotal : 0;

		if (gAudioIsMic && gAudioMicFx.Active)
		{
			// microphone is the only audio track, process it the same way as mixed microphone
			MicFx_Process(&gAudioMicFx, (float*)Data.Samples, (uint32_t)Data.Count);

			// noise reduction delays audio, so processed samples belong to earlier time
			uint64_t Shift = (uint64_t)MicFx_LatencyFrames(&gAudioMicFx) * (uint64_t)gTickFreq.QuadPart / gAudio.Format->nSamplesPerSec;
			Data.Time = Data.Time > Shift ? Data.Time - Shift : 0;
		}

		if (gAudioIsMic && gMicMuted)
		{
			ZeroMemory(Data.Samples, (size_t)Data.Count * gAudio.Format->nBlockAlign);
		}

		if (gMicMixing && !Final && MicMixer_MustWait(&gMixer, Data.Time, (uint32_t)Data.Count, (uint64_t)NowQpc.QuadPart - PauseTotal))
		{
			// microphone data for this chunk has not fully arrived yet, try again on next timer
			gDiagWaits++;
			break;
		}

		UINT32 FramesToEncode = (UINT32)Data.Count;
		if (Data.Time < gEncoder.StartTime)
		{
			const UINT32 SampleRate = gAudio.Format->nSamplesPerSec;
			const UINT32 BytesPerFrame = gAudio.Format->nBlockAlign;

			// figure out how much time (100nsec units) and frame count to skip from current buffer
			UINT64 TimeToSkip = gEncoder.StartTime - Data.Time;
			UINT32 FramesToSkip = (UINT32)((TimeToSkip * SampleRate - 1) / MF_UNITS_PER_SECOND + 1);
			if (FramesToSkip < FramesToEncode)
			{
				// need to skip part of captured data
				Data.Time += FramesToSkip * MF_UNITS_PER_SECOND / SampleRate;
				FramesToEncode -= FramesToSkip;
				if (Data.Samples)
				{
					Data.Samples = (BYTE*)Data.Samples + FramesToSkip * BytesPerFrame;
				}
			}
			else
			{
				// need to skip all of captured data
				FramesToEncode = 0;
			}
		}
		if (FramesToEncode != 0)
		{
			Assert(Data.Time >= gEncoder.StartTime);
			EncodeAudioChunk((BYTE*)Data.Samples, FramesToEncode, Data.Time);
		}
		AudioCapture_ReleaseData(&gAudio, &Data);
	}
}

static void TogglePause(void)
{
	if (!gRecording || gEncoder.StartTime == 0)
	{
		return;
	}

	LARGE_INTEGER Now;
	QueryPerformanceCounter(&Now);

	if (!atomic_load(&gPaused))
	{
		// audio captured until now still belongs to the file
		EncodeCapturedAudio(FALSE);

		atomic_store(&gPauseStart, (uint64_t)Now.QuadPart);
		gTimerPauseTick = GetTickCount64();
		atomic_store(&gPaused, 1);
		UpdateTrayTitle(TR(L"Wcap Enhanced: recording paused", L"Wcap Enhanced: запись на паузе"));
		Log(L"Pause: on at t=%.3fs", (double)(int64_t)(Now.QuadPart - gEncoder.StartTime - atomic_load(&gPauseTotal)) / (double)gTickFreq.QuadPart);
	}
	else
	{
		// audio captured during the pause is not wanted
		DiscardCapturedAudio();

		uint64_t Start = atomic_load(&gPauseStart);
		uint64_t Length = (uint64_t)Now.QuadPart > Start ? (uint64_t)Now.QuadPart - Start : 0;
		atomic_store(&gPauseTotal, atomic_load(&gPauseTotal) + Length);
		gTimerPausedMs += GetTickCount64() - gTimerPauseTick;
		atomic_store(&gPaused, 0);
		gRecordingNextTooltip = 0;
		Log(L"Pause: off, paused for %.1fs, total paused %.1fs", (double)Length / (double)gTickFreq.QuadPart, (double)atomic_load(&gPauseTotal) / (double)gTickFreq.QuadPart);
	}
}

static void StopRecording(void)
{
	Log(L"StopRecording: begin (audio=%d, mic=%d, micMixing=%d, micFile=%d)", (int)gRecordAudio, (int)gMicActive, (int)gMicMixing, (int)gMicFile);
	if (gPresentMon.Process)
	{
		// first of all: the CSV must end when the recording ends
		if (!PresentMon_Stop(&gPresentMon))
		{
			ShowNotification(TR(L"PresentMon ended by itself. Details are in PresentMon\\Logs (the _console.txt file).", L"PresentMon завершился сам. Подробности в PresentMon\\Logs (файл _console.txt)."), L"PresentMon", NIIF_WARNING);
		}
	}
	{
		// summary of timelines: all of these should agree with each other; video file duration should be close to wall time
		LARGE_INTEGER Now;
		QueryPerformanceCounter(&Now);
		const double F = (double)gTickFreq.QuadPart;
		double Wall = gEncoder.StartTime ? (double)(int64_t)(Now.QuadPart - gEncoder.StartTime) / F : 0.0;
		double VideoEnd = gEncoder.StartTime ? (double)(int64_t)(gEncoder.VideoLastTime - gEncoder.StartTime) / F : 0.0;
		double AudioEnd = (gEncoder.StartTime && gDiagAudioEnd) ? (double)(int64_t)(gDiagAudioEnd - gEncoder.StartTime) / F : 0.0;
		Log(L"StopRecording: SUMMARY wall=%.2fs, lastVideoTimestamp=%.2fs, lastAudioTimestamp=%.2fs, frames=%u (avg %.1f fps), dropped=%u",
			Wall, VideoEnd, AudioEnd, (unsigned)gDiagFrames, Wall > 0 ? (double)gDiagFrames / Wall : 0.0, (unsigned)gRecordingDroppedFrames);
	}
	gRecording = FALSE;
	SetThreadExecutionState(gRecordingState);

	// recording is over for the user: hide the red border right away, finishing audio/video below can take a while
	BorderStop();
	TimerStop();

	// from now on encoder must not wait for free audio buffers more than once, otherwise stuck sink writer hangs the app
	gEncoder.Stopping = TRUE;

	if (gRecordAudio || gMicActive)
	{
		KillTimer(gWindow, WCAP_AUDIO_CAPTURE_TIMER);
		if (gRecordAudio)
		{
			AudioCapture_Flush(&gAudio);
		}
		if (gMicActive)
		{
			AudioCapture_Flush(&gMic);
		}
		Log(L"StopRecording: audio clients flushed, encoding remaining audio");
		EncodeCapturedAudio(TRUE);
		Log(L"StopRecording: remaining audio encoded");
		if (gRecordAudio)
		{
			AudioCapture_Stop(&gAudio);
			Log(L"StopRecording: system audio stopped");
		}
		FinishMic();
		Log(L"StopRecording: mic finished");
		gRecordAudio = FALSE;
	}
	KillTimer(gWindow, WCAP_VIDEO_UPDATE_TIMER);
	KillTimer(gWindow, WCAP_WINDIAG_TIMER); // TEMPORARY
	BorderStop();
	TimerStop();

	ScreenCapture_Stop(&gCapture);
	Log(L"StopRecording: screen capture stopped");
	{
		// emit video slots that are still pending, so video length matches audio
		LARGE_INTEGER FlushTime;
		QueryPerformanceCounter(&FlushTime);
		// recording stopped during a pause ends where the pause began
		UINT64 FlushAt = atomic_load(&gPaused) ? atomic_load(&gPauseStart) : (UINT64)FlushTime.QuadPart;
		Encoder_FlushVideo(&gEncoder, FlushAt - atomic_load(&gPauseTotal), gTickFreq.QuadPart);
	}
	Encoder_Stop(&gEncoder);
	MemDiag_Stop(&gMemDiag);
	TimerDiag_Dump();
	Log(L"StopRecording: encoder stopped, file=%ls", gRecordingPath);
	if (gStopBySize)
	{
		gStopBySize = FALSE;
		WIN32_FILE_ATTRIBUTE_DATA Attr;
		if (gStopRate > 1000.0 && GetFileAttributesExW(gRecordingPath, GetFileExInfoStandard, &Attr))
		{
			UINT64 Final = ((UINT64)Attr.nFileSizeHigh << 32) | Attr.nFileSizeLow;
			double LimitMB = gConfig.LimitSize;
			// feedback: final size against what the stop aimed at. Too big -> predict more data after the stop, too small -> less.
			// the error divided by the growth rate is the error of the prediction in seconds
			double Aim = LimitMB * 1024.0 * 1024.0 * 0.997;
			double ErrSec = ((double)Final - Aim) / gStopRate;
			double OldLag = gStopLagSec;
			gStopLagSec += 0.7 * ErrSec;
			if (gStopLagSec < 0.1) gStopLagSec = 0.1;
			if (gStopLagSec > 3.0) gStopLagSec = 3.0;
			WCHAR LagText[16];
			StrFormat(LagText, L"%u", (unsigned)(gStopLagSec * 1000.0 + 0.5));
			WritePrivateProfileStringW(INI_SECTION, L"StopLagMs", LagText, gConfigPath);
			Log(L"StopRecording: size limit result: final=%.2f MB, limit=%.2f MB (%+.2f MB), level at stop=%.2f MB, rate=%.0f KB/s, error=%+.2f s, prediction %.2f s -> %.2f s",
				(double)Final / (1024.0 * 1024.0), LimitMB, ((double)Final / (1024.0 * 1024.0)) - LimitMB,
				(double)gStopLevel / (1024.0 * 1024.0), gStopRate / 1024.0, ErrSec, OldLag, gStopLagSec);
		}
	}
	SetWindowPos(gWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	SetWindowLongW(gWindow, GWL_EXSTYLE, 0);

	atomic_store(&gPaused, 0);
	UpdateTrayIcon(gIcon1);
	UpdateTrayTitle(WCAP_TITLE);
	Log(L"StopRecording: end");

	{
		WCHAR BaseName[MAX_PATH];
		RecordingBaseName(BaseName);
		Log_SetRecording(NULL);
		Log(L"Recording finished, its log: Logs\\%ls.log", BaseName);
	}
}

static ID3D11Device* CreateDevice(void)
{
	gEncSwapNote[0] = 0;
	IDXGIAdapter* Adapter = NULL;

	gConfig.SoftwareFallback = FALSE;   // decided again for every recording

	if (gConfig.HardwareEncoder)
	{
		IDXGIFactory* Factory;
		if (SUCCEEDED(CreateDXGIFactory(&IID_IDXGIFactory, (void**)&Factory)))
		{
			IDXGIFactory6* Factory6;
			if (SUCCEEDED(IDXGIFactory_QueryInterface(Factory, &IID_IDXGIFactory6, (void**)&Factory6)))
			{
				DXGI_GPU_PREFERENCE Preference = gConfig.HardwarePreferIntegrated ? DXGI_GPU_PREFERENCE_MINIMUM_POWER : DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;

				// all hardware adapters, best one for the preference first
				IDXGIAdapter1* List[TIMER_GPU_LIST_MAX];
				DXGI_ADAPTER_DESC1 Descs[TIMER_GPU_LIST_MAX];
				UINT Count = 0;
				for (UINT Index = 0; Count < TIMER_GPU_LIST_MAX; Index++)
				{
					IDXGIAdapter1* Item = NULL;
					if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(Factory6, Index, Preference, &IID_IDXGIAdapter1, (void**)&Item)))
					{
						break;
					}
					DXGI_ADAPTER_DESC1 Desc;
					if (FAILED(IDXGIAdapter1_GetDesc1(Item, &Desc)) || (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
					{
						IDXGIAdapter1_Release(Item);
						continue;
					}
					List[Count] = Item;
					Descs[Count] = Desc;
					Count++;
				}

				// order of tries: the adapter picked by name in settings, then the rest as the preference says
				UINT Order[TIMER_GPU_LIST_MAX];
				UINT OrderCount = 0;
				if (gConfig.HardwareGpuVendor != 0)
				{
					for (UINT i = 0; i < Count; i++)
					{
						if (Descs[i].VendorId == gConfig.HardwareGpuVendor && Descs[i].DeviceId == gConfig.HardwareGpuDevice)
						{
							Order[OrderCount++] = i;
							break;
						}
					}
					if (OrderCount == 0)
					{
						Log(L"Encoder GPU: adapter %04X:%04X from settings is not found in this PC, using the preference instead", (unsigned)gConfig.HardwareGpuVendor, (unsigned)gConfig.HardwareGpuDevice);
					}
				}
				for (UINT i = 0; i < Count; i++)
				{
					if (OrderCount == 0 || Order[0] != i)
					{
						Order[OrderCount++] = i;
					}
				}

				int Chosen = -1;
				for (UINT k = 0; k < OrderCount; k++)
				{
					const DXGI_ADAPTER_DESC1* Desc = &Descs[Order[k]];
					if (Encoder_Available(&Desc->AdapterLuid, &gConfig, true))
					{
						Chosen = (int)Order[k];
						if (k != 0)
						{
							StrFormat(gEncSwapNote, L"Encoder GPU: %ls has no hardware encoder for this codec, took the next adapter: %ls", Descs[Order[0]].Description, Desc->Description);
							Log(L"%ls", gEncSwapNote);
						}
						break;
					}
					Log(L"Encoder GPU: no hardware encoder for this codec on %ls (vendor 0x%04X)", Desc->Description, (unsigned)Desc->VendorId);
				}

				if (Chosen >= 0)
				{
					Adapter = (IDXGIAdapter*)List[Chosen];
					IDXGIAdapter1_AddRef(List[Chosen]);
				}
				else if (Count != 0)
				{
					if (Encoder_Available(NULL, &gConfig, false))
					{
						// no hardware encoder anywhere: the CPU encoder of Windows, if it can do this codec
						gConfig.SoftwareFallback = TRUE;
						StrFormat(gEncSwapNote, L"Encoder GPU: no hardware video encoder on any adapter, using the software (CPU) encoder for this recording");
						Log(L"%ls", gEncSwapNote);
						ShowNotification(TR(L"No hardware video encoder found, recording with the CPU encoder (slower)", L"Аппаратный энкодер не найден, запись идёт на процессоре (медленнее)"),
							TR(L"Encoder", L"Энкодер"), NIIF_WARNING);
					}
					// capture, resize and color conversion still run on the GPU of the preference. If nothing can encode this codec,
					// the usual error message comes from the encoder
					Adapter = (IDXGIAdapter*)List[Order[0]];
					IDXGIAdapter1_AddRef(List[Order[0]]);
				}

				for (UINT i = 0; i < Count; i++)
				{
					IDXGIAdapter1_Release(List[i]);
				}
				IDXGIFactory6_Release(Factory6);
			}
			IDXGIFactory_Release(Factory);
		}
	}

	ID3D11Device* Device;

	UINT flags = 0;
#ifndef NDEBUG
	flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
	// if adapter is selected then driver type must be unknown
	D3D_DRIVER_TYPE Driver = Adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
	if (FAILED(D3D11CreateDevice(Adapter, Driver, NULL, flags, (D3D_FEATURE_LEVEL[]) { D3D_FEATURE_LEVEL_11_0 }, 1, D3D11_SDK_VERSION, &Device, NULL, NULL)))
	{
		ShowNotification(TR(L"Cannot to create D3D11 device!", L"Не удалось создать устройство D3D11!"), TR(L"Error", L"Ошибка"), NIIF_ERROR);
		Device = NULL;
	}
	if (Adapter)
	{
		IDXGIAdapter_Release(Adapter);
	}

	// which GPU the capture, resize and encoding work on (on laptops with two GPUs the game usually runs on the other one)
	if (Device)
	{
		IDXGIDevice* DxgiDevice;
		if (SUCCEEDED(ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void**)&DxgiDevice)))
		{
			IDXGIAdapter* Used;
			if (SUCCEEDED(IDXGIDevice_GetAdapter(DxgiDevice, &Used)))
			{
				DXGI_ADAPTER_DESC Desc;
				if (SUCCEEDED(IDXGIAdapter_GetDesc(Used, &Desc)))
				{
					Log(L"D3D11 device adapter: %ls (vendor 0x%04X), hardware encoder=%d, prefer integrated=%d", Desc.Description, (unsigned)Desc.VendorId, (int)gConfig.HardwareEncoder, (int)gConfig.HardwarePreferIntegrated);
				}
				IDXGIAdapter_Release(Used);
			}
			IDXGIDevice_Release(DxgiDevice);
		}
	}

	if (flags & D3D11_CREATE_DEVICE_DEBUG)
	{
		ID3D11InfoQueue* Info;
		if (SUCCEEDED(ID3D11Device_QueryInterface(Device, &IID_ID3D11InfoQueue, &Info)))
		{
			ID3D11InfoQueue_SetBreakOnSeverity(Info, D3D11_MESSAGE_SEVERITY_CORRUPTION, TRUE);
			ID3D11InfoQueue_SetBreakOnSeverity(Info, D3D11_MESSAGE_SEVERITY_ERROR, TRUE);
			ID3D11InfoQueue_Release(Info);
		}
	}

	return Device;
}

// foreground window that can be recorded; when it cannot, shows why and returns NULL
static HWND GetCaptureWindow(void)
{
	HWND Window = GetForegroundWindow();
	if (Window == NULL)
	{
		ShowNotification(TR(L"No window is selected!", L"Окно не выбрано!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return NULL;
	}

	// figure out who is owner of child window if somehow child window is selected (happens for fancy winamp skins)
	HWND Parent = GetParent(Window);
	while (Parent != NULL)
	{
		Window = Parent;
		Parent = GetParent(Window);
	}

	DWORD Affinity;
	BOOL Success = GetWindowDisplayAffinity(Window, &Affinity);
	Assert(Success);

	if (Affinity != WDA_NONE)
	{
		ShowNotification(TR(L"Window is excluded from capture!", L"Окно исключено из захвата!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return NULL;
	}

	LONG ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);
	if (ExStyle & WS_EX_TOOLWINDOW)
	{
		ShowNotification(TR(L"Cannot capture toolbar window!", L"Невозможно захватить окно панели инструментов!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return NULL;
	}

	return Window;
}

static void CaptureWindow(void)
{
	HWND Window = GetCaptureWindow();
	if (Window == NULL)
	{
		return;
	}

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		return;
	}

	if (!ScreenCapture_CreateForWindow(&gCapture, Device, Window, gConfig.OnlyClientArea, !gConfig.KeepRoundedWindowCorners, NULL))
	{
		ID3D11Device_Release(Device);
		ShowNotification(TR(L"Cannot record selected window!", L"Не удалось записать выбранное окно!"), TR(L"Error", L"Ошибка"), NIIF_WARNING);
		return;
	}

	gBorderKind = 0;
	StartRecording(Device, Window);
}

static void CaptureMonitor(void)
{
	POINT Mouse;
	GetCursorPos(&Mouse);

	HMONITOR Monitor = MonitorFromPoint(Mouse, MONITOR_DEFAULTTONULL);
	if (Monitor == NULL)
	{
		ShowNotification(TR(L"Unknown monitor!", L"Неизвестный монитор!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return;
	}

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		return;
	}

	gGameTimerMonitor = Monitor;
	if (!ScreenCapture_CreateForMonitor(&gCapture, Device, Monitor, NULL))
	{
		ShowNotification(TR(L"Cannot record selected monitor!", L"Не удалось записать выбранный монитор!"), TR(L"Error", L"Ошибка"), NIIF_WARNING);
		return;
	}

	gBorderKind = 1;
	gBorderMonitor = Monitor;
	StartRecording(Device, NULL);
}

// window that the selected area belongs to ("window region" mode), NULL for the normal region of the screen
static HWND gRectWindow;
static RECT gRectWindowBounds;   // frame bounds of that window in screen coordinates, taken when the selection starts (game can minimize when our overlay takes focus)

static BOOL CaptureRegionInitMonitor(HMONITOR Monitor)
{
	MONITORINFOEXW Info = { .cbSize = sizeof(Info) };
	GetMonitorInfoW(Monitor, (LPMONITORINFO)&Info);

	HDC DeviceContext = CreateDCW(L"DISPLAY", Info.szDevice, NULL, NULL);
	if (DeviceContext == NULL)
	{
		ShowNotification(TR(L"Error getting HDC of monitor!", L"Ошибка получения HDC монитора!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return FALSE;
	}

	DWORD Width = Info.rcMonitor.right - Info.rcMonitor.left;
	DWORD Height = Info.rcMonitor.bottom - Info.rcMonitor.top;

	// capture image from desktop

	HDC MemoryContext = CreateCompatibleDC(DeviceContext);
	Assert(MemoryContext);

	HBITMAP MemoryBitmap = CreateCompatibleBitmap(DeviceContext, Width, Height);
	Assert(MemoryBitmap);

	SelectObject(MemoryContext, MemoryBitmap);
	BitBlt(MemoryContext, 0, 0, Width, Height, DeviceContext, 0, 0, SRCCOPY);

	// prepare darkened image by doing alpha blend

	HDC MemoryDarkContext = CreateCompatibleDC(DeviceContext);
	Assert(MemoryDarkContext);

	HBITMAP MemoryDarkBitmap = CreateCompatibleBitmap(DeviceContext, Width, Height);
	Assert(MemoryDarkBitmap);

	BLENDFUNCTION Blend =
	{
		.BlendOp = AC_SRC_OVER,
		.SourceConstantAlpha = 0x40,
	};

	SelectObject(MemoryDarkContext, MemoryDarkBitmap);
	AlphaBlend(MemoryDarkContext, 0, 0, Width, Height, MemoryContext, 0, 0, Width, Height, Blend);

	// done

	DeleteDC(DeviceContext);

	gRectMonitor = Monitor;
	gRectContext = MemoryContext;
	gRectDarkContext = MemoryDarkContext;
	gRectBitmap = MemoryBitmap;
	gRectDarkBitmap = MemoryDarkBitmap;
	gRectWidth = Width;
	gRectHeight = Height;
	gRectSelected = FALSE;
	gRectResize = WCAP_RESIZE_NONE;
	gRectSetSize[0] = gRectSetSize[1] = 0;
	gRectSetSizeClick = FALSE;

	SetCursor(gCursorResize[WCAP_RESIZE_NONE]);
	SetWindowPos(gWindow, HWND_TOPMOST, Info.rcMonitor.left, Info.rcMonitor.top, Width, Height, SWP_SHOWWINDOW);
	SetForegroundWindow(gWindow);
	InvalidateRect(gWindow, NULL, FALSE);
	return TRUE;
}

static void CaptureRegionInit(void)
{
	POINT Mouse;
	GetCursorPos(&Mouse);

	HMONITOR Monitor = MonitorFromPoint(Mouse, MONITOR_DEFAULTTONULL);
	if (Monitor == NULL)
	{
		ShowNotification(TR(L"Unknown monitor!", L"Неизвестный монитор!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return;
	}

	gRectWindow = NULL;
	CaptureRegionInitMonitor(Monitor);
}

// same area selection as for the screen, but the picked area belongs to the foreground window: only this window is recorded
// (windows on top of it, desktop and other programs do not get into the video), and the area follows the window when it moves
static void CaptureWindowRegionInit(void)
{
	HWND Window = GetCaptureWindow();
	if (Window == NULL)
	{
		return;
	}

	RECT Bounds;
	if (IsIconic(Window) ||
		FAILED(DwmGetWindowAttribute(Window, DWMWA_EXTENDED_FRAME_BOUNDS, &Bounds, sizeof(Bounds))) ||
		Bounds.right <= Bounds.left || Bounds.bottom <= Bounds.top)
	{
		ShowNotification(TR(L"Cannot record selected window!", L"Не удалось записать выбранное окно!"), TR(L"Error", L"Ошибка"), NIIF_WARNING);
		return;
	}

	// the monitor where the window is, not where the mouse is
	HMONITOR Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
	gRectWindow = NULL;
	if (CaptureRegionInitMonitor(Monitor))
	{
		gRectWindow = Window;
		gRectWindowBounds = Bounds;
	}
}

static void CaptureRegionRelease(void)
{
	SetWindowPos(gWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	SetWindowLongW(gWindow, GWL_EXSTYLE, 0);

	if (gRectContext)
	{
		DeleteDC(gRectContext);
		gRectContext = NULL;

		DeleteObject(gRectBitmap);
		gRectBitmap = NULL;

		DeleteDC(gRectDarkContext);
		gRectDarkContext = NULL;

		DeleteObject(gRectDarkBitmap);
		gRectDarkBitmap = NULL;
	}
	gRectWindow = NULL;
}

static void CaptureRegionDone(void)
{
	SetCursor(gCursorArrow);
	ReleaseCapture();

	CaptureRegionRelease();
}

static void CaptureWindowRegion(HWND Window, const RECT* Bounds, const RECT* MonitorRect, const RECT* Selection)
{
	if (!IsWindow(Window))
	{
		ShowNotification(TR(L"Window is gone!", L"Окно закрыто!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return;
	}

	// selection is relative to the monitor, the region has to be relative to top left corner of the window
	RECT Region =
	{
		.left   = MonitorRect->left + min(Selection->left, Selection->right)  - Bounds->left,
		.top    = MonitorRect->top  + min(Selection->top,  Selection->bottom) - Bounds->top,
		.right  = MonitorRect->left + max(Selection->left, Selection->right)  - Bounds->left,
		.bottom = MonitorRect->top  + max(Selection->top,  Selection->bottom) - Bounds->top,
	};

	// only the part that is really inside the window
	LONG W = Bounds->right - Bounds->left;
	LONG H = Bounds->bottom - Bounds->top;
	if (Region.left < 0) Region.left = 0;
	if (Region.top < 0) Region.top = 0;
	if (Region.right > W) Region.right = W;
	if (Region.bottom > H) Region.bottom = H;

	// video size must be even
	Region.right -= (Region.right - Region.left) & 1;
	Region.bottom -= (Region.bottom - Region.top) & 1;

	if (Region.right <= Region.left || Region.bottom <= Region.top)
	{
		ShowNotification(TR(L"Selected area is outside of the window!", L"Выбранная область вне окна!"), TR(L"Cannot Start Recording", L"Не удалось начать запись"), NIIF_WARNING);
		return;
	}

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		return;
	}

	if (!ScreenCapture_CreateForWindow(&gCapture, Device, Window, FALSE, !gConfig.KeepRoundedWindowCorners, &Region))
	{
		ID3D11Device_Release(Device);
		ShowNotification(TR(L"Cannot record selected window!", L"Не удалось записать выбранное окно!"), TR(L"Error", L"Ошибка"), NIIF_WARNING);
		return;
	}

	Log(L"CaptureWindowRegion: window area %d,%d %dx%d (window %dx%d)", (int)Region.left, (int)Region.top, (int)(Region.right - Region.left), (int)(Region.bottom - Region.top), (int)W, (int)H);

	gBorderKind = 3;
	StartRecording(Device, Window);
}

static void CaptureRegion(void)
{
	// CaptureRegionDone forgets the window, take it before
	HWND TargetWindow = gRectWindow;
	RECT TargetBounds = gRectWindowBounds;

	CaptureRegionDone();

	MONITORINFO Info = { .cbSize = sizeof(Info) };
	GetMonitorInfoW(gRectMonitor, &Info);

	RECT Rect =
	{
		.left   = gRectSelection[0].x,
		.right  = gRectSelection[1].x,
		.top    = gRectSelection[0].y,
		.bottom = gRectSelection[1].y,
	};

	if (TargetWindow != NULL)
	{
		// selection overlay is already hidden, the window has its own border (BorderStart) and no region window is needed
		CaptureWindowRegion(TargetWindow, &TargetBounds, &Info.rcMonitor, &Rect);
		return;
	}

	LONG ExStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
	SetWindowLongW(gWindow, GWL_EXSTYLE, ExStyle);
	SetLayeredWindowAttributes(gWindow, RGB(255, 0, 255), 0, LWA_COLORKEY);

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		CaptureRegionRelease();
		return;
	}

	gGameTimerMonitor = gRectMonitor;
	if (!ScreenCapture_CreateForMonitor(&gCapture, Device, gRectMonitor, &Rect))
	{
		ShowNotification(TR(L"Cannot record monitor!", L"Не удалось записать монитор!"), TR(L"Error", L"Ошибка"), NIIF_WARNING);
		CaptureRegionRelease();
		return;
	}

	gBorderKind = 2;
	gBorderMonitor = gRectMonitor;
	StartRecording(Device, NULL);

	if (gRecording)
	{
		// region has its own border window, make it semi-transparent too
		SetLayeredWindowAttributes(gWindow, RGB(255, 0, 255), (BYTE)(gConfig.Overlay.BorderOpacity * 255 / 100), LWA_COLORKEY | LWA_ALPHA);

		int X = Info.rcMonitor.left + Rect.left - (WCAP_RECT_BORDER + 1);
		int Y = Info.rcMonitor.top + Rect.top - (WCAP_RECT_BORDER + 1);
		int W = Rect.right - Rect.left + 2 * (WCAP_RECT_BORDER + 1);
		int H = Rect.bottom - Rect.top + 2 * (WCAP_RECT_BORDER + 1);
		SetWindowPos(gWindow, HWND_TOPMOST, X, Y, W, H, SWP_SHOWWINDOW | SWP_NOACTIVATE);
		InvalidateRect(gWindow, NULL, FALSE);
	}
	else
	{
		CaptureRegionRelease();
	}
}

static int GetPointResize(int X, int Y)
{
	int BorderX = GetSystemMetrics(SM_CXSIZEFRAME);
	int BorderY = GetSystemMetrics(SM_CYSIZEFRAME);

	int X0 = min(gRectSelection[0].x, gRectSelection[1].x);
	int Y0 = min(gRectSelection[0].y, gRectSelection[1].y);
	int X1 = max(gRectSelection[0].x, gRectSelection[1].x);
	int Y1 = max(gRectSelection[0].y, gRectSelection[1].y);

	POINT P = { X, Y };

	RECT TL = { X0 - BorderX, Y0 - BorderY, X0 + BorderX, Y0 + BorderY };
	if (PtInRect(&TL, P)) return WCAP_RESIZE_TL;

	RECT TR = { X1 - BorderX, Y0 - BorderY, X1 + BorderX, Y0 + BorderY };
	if (PtInRect(&TR, P)) return WCAP_RESIZE_TR;

	RECT BL = { X0 - BorderX, Y1 - BorderY, X0 + BorderX, Y1 + BorderY };
	if (PtInRect(&BL, P)) return WCAP_RESIZE_BL;

	RECT BR = { X1 - BorderX, Y1 - BorderY, X1 + BorderX, Y1 + BorderY };
	if (PtInRect(&BR, P)) return WCAP_RESIZE_BR;

	RECT T = { X0, Y0 - BorderY, X1, Y0 + BorderY };
	if (PtInRect(&T, P)) return WCAP_RESIZE_T;

	RECT B = { X0, Y1 - BorderY, X1, Y1 + BorderY };
	if (PtInRect(&B, P)) return WCAP_RESIZE_B;

	RECT L = { X0 - BorderX, Y0, X0 + BorderX, Y1 };
	if (PtInRect(&L, P)) return WCAP_RESIZE_L;

	RECT R = { X1 - BorderX, Y0, X1 + BorderX, Y1 };
	if (PtInRect(&R, P)) return WCAP_RESIZE_R;

	RECT M = { X0, Y0, X1, Y1 };
	if (PtInRect(&M, P)) return WCAP_RESIZE_M;

	return WCAP_RESIZE_NONE;
}

// Some fullscreen games (DOOM 3 BFG) turn RegisterHotKey shortcuts off while they have focus. Raw Input in background mode
// still delivers key presses there, so the same shortcuts are matched here too
static void SetRawKeyboard(BOOL Enable)
{
	RAWINPUTDEVICE Device =
	{
		.usUsagePage = 1, // generic desktop
		.usUsage = 6,     // keyboard
		.dwFlags = Enable ? RIDEV_INPUTSINK : RIDEV_REMOVE,
		.hwndTarget = Enable ? gWindow : NULL,
	};
	RegisterRawInputDevices(&Device, 1, sizeof(Device));
}

static void HandleRawKeyboard(HRAWINPUT Handle)
{
	static BYTE Down[256];

	RAWINPUT Input;
	UINT Size = sizeof(Input);
	if (GetRawInputData(Handle, RID_INPUT, &Input, &Size, sizeof(RAWINPUTHEADER)) == (UINT)-1 || Input.header.dwType != RIM_TYPEKEYBOARD)
	{
		return;
	}

	UINT Key = Input.data.keyboard.VKey;
	if (Key >= 255)
	{
		return;
	}

	BOOL Pressed = !(Input.data.keyboard.Flags & RI_KEY_BREAK);
	BOOL Repeat = Pressed && Down[Key];
	Down[Key] = (BYTE)Pressed;
	if (!Pressed || Repeat)
	{
		return;
	}

	UINT Mod = (GetAsyncKeyState(VK_MENU)    < 0 ? MOD_ALT     : 0)
	         | (GetAsyncKeyState(VK_CONTROL) < 0 ? MOD_CONTROL : 0)
	         | (GetAsyncKeyState(VK_SHIFT)   < 0 ? MOD_SHIFT   : 0)
	         | (GetAsyncKeyState(VK_LWIN) < 0 || GetAsyncKeyState(VK_RWIN) < 0 ? MOD_WIN : 0);

	const struct { DWORD Shortcut; int Id; } Shortcuts[] =
	{
		{ gConfig.ShortcutMonitor,      HOT_RECORD_MONITOR       },
		{ gConfig.ShortcutWindow,       HOT_RECORD_WINDOW        },
		{ gConfig.ShortcutRegion,       HOT_RECORD_REGION        },
		{ gConfig.ShortcutWindowRegion, HOT_RECORD_WINDOW_REGION },
		{ gConfig.ShortcutPause,        HOT_PAUSE                },
		{ gConfig.ShortcutMicMute,      HOT_MIC_MUTE             },
	};
	for (size_t i = 0; i < sizeof(Shortcuts) / sizeof(Shortcuts[0]); i++)
	{
		DWORD Shortcut = Shortcuts[i].Shortcut;
		if (Shortcut && HOT_GET_KEY(Shortcut) == Key && HOT_GET_MOD(Shortcut) == Mod)
		{
			PostMessageW(gWindow, WM_HOTKEY, Shortcuts[i].Id, MAKELPARAM(Mod, Key));
			break;
		}
	}
}

void DisableHotKeys(void)
{
	SetRawKeyboard(FALSE);
	UnregisterHotKey(gWindow, HOT_RECORD_MONITOR);
	UnregisterHotKey(gWindow, HOT_RECORD_WINDOW);
	UnregisterHotKey(gWindow, HOT_RECORD_REGION);
	UnregisterHotKey(gWindow, HOT_RECORD_WINDOW_REGION);
	UnregisterHotKey(gWindow, HOT_PAUSE);
	UnregisterHotKey(gWindow, HOT_MIC_MUTE);
}

BOOL EnableHotKeys(void)
{
	SetRawKeyboard(TRUE);

	BOOL Success = TRUE;
	if (gConfig.ShortcutMonitor)
	{
		Success = Success && RegisterHotKey(gWindow, HOT_RECORD_MONITOR, HOT_GET_MOD(gConfig.ShortcutMonitor) | MOD_NOREPEAT, HOT_GET_KEY(gConfig.ShortcutMonitor));
	}
	if (gConfig.ShortcutWindow)
	{
		Success = Success && RegisterHotKey(gWindow, HOT_RECORD_WINDOW, HOT_GET_MOD(gConfig.ShortcutWindow) | MOD_NOREPEAT, HOT_GET_KEY(gConfig.ShortcutWindow));
	}
	if (gConfig.ShortcutRegion)
	{
		Success = Success && RegisterHotKey(gWindow, HOT_RECORD_REGION, HOT_GET_MOD(gConfig.ShortcutRegion) | MOD_NOREPEAT, HOT_GET_KEY(gConfig.ShortcutRegion));
	}
	if (gConfig.ShortcutWindowRegion)
	{
		Success = Success && RegisterHotKey(gWindow, HOT_RECORD_WINDOW_REGION, HOT_GET_MOD(gConfig.ShortcutWindowRegion) | MOD_NOREPEAT, HOT_GET_KEY(gConfig.ShortcutWindowRegion));
	}
	if (gConfig.ShortcutPause)
	{
		Success = Success && RegisterHotKey(gWindow, HOT_PAUSE, HOT_GET_MOD(gConfig.ShortcutPause) | MOD_NOREPEAT, HOT_GET_KEY(gConfig.ShortcutPause));
	}
	if (gConfig.ShortcutMicMute)
	{
		Success = Success && RegisterHotKey(gWindow, HOT_MIC_MUTE, HOT_GET_MOD(gConfig.ShortcutMicMute) | MOD_NOREPEAT, HOT_GET_KEY(gConfig.ShortcutMicMute));
	}
	return Success;
}

static void AdjustRectSizeMultipleOf2(int Adjust, int Ref)
{
	int W = gRectSelection[Ref].x - gRectSelection[Adjust].x;
	W = (W + (W > 0)) & ~1;
	gRectSelection[Adjust].x = gRectSelection[Ref].x - W;

	int H = gRectSelection[Ref].y - gRectSelection[Adjust].y;
	H = (H + (H > 0)) & ~1;
	gRectSelection[Adjust].y = gRectSelection[Ref].y - H;
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_CREATE)
	{
		HR(BufferedPaintInit());
		AddTrayIcon(Window);
		return 0;
	}
	else if (Message == WM_DESTROY)
	{
		if (gRecording)
		{
			StopRecording();
		}
		RemoveTrayIcon(Window);
		PostQuitMessage(0);
		return 0;
	}
	else if (Message == WM_CLOSE)
	{
		if (gRectContext)
		{
			CaptureRegionDone();
		}
		return 0;
	}
	else if (Message == WM_ACTIVATEAPP)
	{
		if (gRectContext)
		{
			if (WParam == FALSE)
			{
				CaptureRegionDone();
				return 0;
			}
		}
	}
	else if (Message == WM_KEYDOWN)
	{
		if (gRectContext)
		{
			if (WParam == VK_ESCAPE)
			{
				CaptureRegionDone();
				return 0;
			}
			else if (WParam == VK_RETURN)
			{
				if (gRectSelected)
				{
					CaptureRegion();
				}
				return 0;
			}
		}
	}
	else if (Message == WM_LBUTTONDOWN)
	{
		if (gRectContext)
		{
			if (gRectSetSize[0])
			{
				gRectSetSizeClick = TRUE;
				gRectSelection[1].x = gRectSelection[0].x + gRectSetSize[0];
				gRectSelection[1].y = gRectSelection[0].y + gRectSetSize[1];
				InvalidateRect(Window, NULL, FALSE);
			}
			else
			{
				int X = GET_X_LPARAM(LParam);
				int Y = GET_Y_LPARAM(LParam);

				int Resize = gRectSelected ? GetPointResize(X, Y) : WCAP_RESIZE_NONE;
				if (Resize == WCAP_RESIZE_NONE)
				{
					// inital rectangle will be empty
					gRectSelection[0].x = gRectSelection[1].x = X;
					gRectSelection[0].y = gRectSelection[1].y = Y;
					gRectSelected = FALSE;

					InvalidateRect(Window, NULL, FALSE);
				}
				else
				{
					// resizing direction
					gRectMousePos = (POINT){ X, Y };
				}

				gRectResize = Resize;
				SetCapture(Window);
			}
			return 0;
		}
	}
	else if (Message == WM_LBUTTONUP)
	{
		if (gRectContext)
		{
			if (gRectSetSizeClick)
			{
				gRectSetSizeClick = FALSE;
			}
			else
			{
				if (gRectSelected)
				{
					// fix the selected rectangle coordinates, so next resizing starts on the correct side
					int X0 = min(gRectSelection[0].x, gRectSelection[1].x);
					int Y0 = min(gRectSelection[0].y, gRectSelection[1].y);
					int X1 = max(gRectSelection[0].x, gRectSelection[1].x);
					int Y1 = max(gRectSelection[0].y, gRectSelection[1].y);
					gRectSelection[0] = (POINT){ X0, Y0 };
					gRectSelection[1] = (POINT){ X1, Y1 };
				}
				ReleaseCapture();
			}
			return 0;
		}
	}
	else if (Message == WM_MOUSEMOVE)
	{
		if (gRectContext)
		{
			int X = GET_X_LPARAM(LParam);
			int Y = GET_Y_LPARAM(LParam);

			if (gRectSetSize[0])
			{
				SetCursor(gCursorClick);
				InvalidateRect(Window, NULL, FALSE);
			}
			else if (gRectSetSizeClick)
			{
				InvalidateRect(Window, NULL, FALSE);
			}
			else if (WParam & MK_LBUTTON)
			{
				BOOL Update = FALSE;

				if (gRectResize == WCAP_RESIZE_TL || gRectResize == WCAP_RESIZE_L || gRectResize == WCAP_RESIZE_BL)
				{
					// left moved
					gRectSelection[0].x = X;
					AdjustRectSizeMultipleOf2(0, 1);
					Update = TRUE;
				}
				else if (gRectResize == WCAP_RESIZE_TR || gRectResize == WCAP_RESIZE_R || gRectResize == WCAP_RESIZE_BR)
				{
					// right moved
					gRectSelection[1].x = X;
					AdjustRectSizeMultipleOf2(1, 0);
					Update = TRUE;
				}

				if (gRectResize == WCAP_RESIZE_TL || gRectResize == WCAP_RESIZE_T || gRectResize == WCAP_RESIZE_TR)
				{
					// top moved
					gRectSelection[0].y = Y;
					AdjustRectSizeMultipleOf2(0, 1);
					Update = TRUE;
				}
				else if (gRectResize == WCAP_RESIZE_BL || gRectResize == WCAP_RESIZE_B || gRectResize == WCAP_RESIZE_BR)
				{
					// bottom moved
					gRectSelection[1].y = Y;
					AdjustRectSizeMultipleOf2(1, 0);
					Update = TRUE;
				}

				if (gRectResize == WCAP_RESIZE_M)
				{
					// if moving whole rectangle update both
					int DX = X - gRectMousePos.x;
					int DY = Y - gRectMousePos.y;
					gRectMousePos = (POINT){ X, Y };

					gRectSelection[0].x += DX;
					gRectSelection[0].y += DY;
					gRectSelection[1].x += DX;
					gRectSelection[1].y += DY;

					Update = TRUE;
				}
				else if (gRectResize == WCAP_RESIZE_NONE)
				{
					// no resize means we're selecting initial rectangle
					gRectSelection[1].x = X;
					gRectSelection[1].y = Y;
					AdjustRectSizeMultipleOf2(1, 0);
					if (gRectSelection[0].x != gRectSelection[1].x && gRectSelection[0].y != gRectSelection[1].y)
					{
						// when we have non-zero size rectangle, we're good with initial stage
						gRectSelected = TRUE;
						Update = TRUE;
					}
				}

				if (Update)
				{
					InvalidateRect(Window, NULL, FALSE);
				}
			}
			else
			{
				int Resize = gRectSelected ? GetPointResize(X, Y) : WCAP_RESIZE_NONE;
				SetCursor(gCursorResize[Resize]);

				if (Resize == WCAP_RESIZE_NONE)
				{
					// in case hovering over resize text
					InvalidateRect(Window, NULL, FALSE);
				}
			}

			return 0;
		}
	}
	else if (Message == WM_TIMER)
	{
		if (gRecording)
		{
			if (WParam == WCAP_AUDIO_CAPTURE_TIMER)
			{
				EncodeCapturedAudio(FALSE);
				return 0;
			}
			else if (WParam == WCAP_VIDEO_UPDATE_TIMER)
			{
				LARGE_INTEGER Time;
				QueryPerformanceCounter(&Time);
				const BOOL Paused = atomic_load(&gPaused) ? TRUE : FALSE;
				if (!Paused)
				{
					UINT64 RecTime = (UINT64)Time.QuadPart - atomic_load(&gPauseTotal);
					Encoder_Update(&gEncoder, RecTime, gTickFreq.QuadPart);
					LogSyncStats(RecTime);
				}

				// watchdog: video encoder (GPU driver / MFT) can hang for good, then sink writer holds all buffers,
				// file stops growing but red border stays. If no video slot was emitted for 10 sec - stop recording safely.
				{
					static ULONGLONG StallSince;
					static UINT64 StallSlot;
					if (gEncoder.VideoBehind && !Paused)
					{
						ULONGLONG Now = GetTickCount64();
						if (StallSince == 0 || gEncoder.VideoNextSlot != StallSlot)
						{
							StallSince = Now;
							StallSlot = gEncoder.VideoNextSlot;
						}
						else if (Now - StallSince > 10000)
						{
							StallSince = 0;
							Log(L"Stop reason: video encoder stalled for 10+ sec (no free video buffers), stopping to keep recorded file");
							StopRecording();
						}
					}
					else
					{
						StallSince = 0;
					}
				}
				return 0;
			}
			else if (WParam == WCAP_BORDER_TIMER)
			{
				BorderUpdate();
				return 0;
			}
			else if (WParam == WCAP_TIMER_TIMER)
			{
				TimerUpdate();
				return 0;
			}
		}
	}
	else if (Message == WM_POWERBROADCAST)
	{
		if (WParam == PBT_APMQUERYSUSPEND)
		{
			if (gRecording)
			{
				if (LParam & 1)
				{
					// reject request to suspend when recording
					return BROADCAST_QUERY_DENY;
				}
				else
				{
					// if cannot prevent suspend, need to stop recording
					StopRecording();
				}
			}
			else
			{
				// allow to suspend when not recording
			}
		}
		return TRUE;
	}
	else if (Message == WM_WCAP_COMMAND)
	{
		if (LOWORD(LParam) == WM_RBUTTONUP)
		{
			HMENU Menu = CreatePopupMenu();
			Assert(Menu);

			AppendMenuW(Menu, MF_STRING, CMD_WCAP, WCAP_TITLE);
			AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
			if (gRecording)
			{
				AppendMenuW(Menu, MF_STRING, CMD_PAUSE, atomic_load(&gPaused) ? TR(L"Resume", L"Продолжить запись") : TR(L"Pause", L"Пауза"));
			}
			AppendMenuW(Menu, MF_STRING | (gRecording ? MF_DISABLED : 0), CMD_SETTINGS, TR(L"Settings", L"Настройки"));
			AppendMenuW(Menu, MF_STRING, CMD_QUIT, TR(L"Exit", L"Выход"));

			POINT Mouse;
			GetCursorPos(&Mouse);

			SetForegroundWindow(Window);
			int Command = TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_NONOTIFY, Mouse.x, Mouse.y, 0, Window, NULL);
			if (Command == CMD_WCAP)
			{
				ShellExecuteW(NULL, L"open", WCAP_URL, NULL, NULL, SW_SHOWNORMAL);
			}
			else if (Command == CMD_PAUSE)
			{
				TogglePause();
			}
			else if (Command == CMD_QUIT)
			{
				DestroyWindow(Window);
			}
			else if (Command == CMD_SETTINGS)
			{
				if (Config_ShowDialog(&gConfig))
				{
					Config_Save(&gConfig, gConfigPath);
					DisableHotKeys();
					EnableHotKeys();
					TimerGpu_Prewarm();
				}
			}

			DestroyMenu(Menu);
		}
		else if (LOWORD(LParam) == WM_LBUTTONDBLCLK)
		{
			if (!gRecording)
			{
				if (Config_ShowDialog(&gConfig))
				{
					Config_Save(&gConfig, gConfigPath);
					DisableHotKeys();
					EnableHotKeys();
					TimerGpu_Prewarm();
				}
			}
		}
		else if (LOWORD(LParam) == NIN_BALLOONUSERCLICK)
		{
			// TODO: no idea how to prevent this happening for right-click on tray icon...
			ShowFileInFolder(gRecordingPath);
		}
		return 0;
	}
	else if (Message == WM_INPUT)
	{
		HandleRawKeyboard((HRAWINPUT)LParam);
		// DefWindowProc must still see WM_INPUT for cleanup
	}
	else if (Message == WM_HOTKEY)
	{
		// one key press can arrive twice: from RegisterHotKey and from Raw Input
		static DWORD LastTime[8];
		DWORD Time = (DWORD)GetMessageTime();
		if (WParam < 8)
		{
			LONG Delta = (LONG)(Time - LastTime[WParam]);
			if (LastTime[WParam] && Delta > -300 && Delta < 300)
			{
				return 0;
			}
			LastTime[WParam] = Time;
		}

		if (LOWORD(LParam) & (MOD_ALT | MOD_WIN))
		{
			// hotkey key press is swallowed by system, so foreground application sees only Alt/Win being pressed and released.
			// that activates its window menu (or Start menu) and games like Minecraft pause. press some unassigned key in
			// between, then it is not a lone Alt/Win tap anymore
			INPUT Inputs[2] = { 0 };
			Inputs[0].type = INPUT_KEYBOARD;
			Inputs[0].ki.wVk = 0xE8;
			Inputs[1].type = INPUT_KEYBOARD;
			Inputs[1].ki.wVk = 0xE8;
			Inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
			SendInput(2, Inputs, sizeof(INPUT));
		}

		if (WParam == HOT_MIC_MUTE)
		{
			// does nothing when nothing is recording or the microphone is not part of the recording
			if (gRecording && (gMicActive || gAudioIsMic))
			{
				gMicMuted = !gMicMuted;
				Log(L"Microphone: %ls by hotkey", gMicMuted ? L"muted" : L"unmuted");
			}
			return 0;
		}

		if (WParam == HOT_PAUSE)
		{
			// pause / resume key does nothing when nothing is recording
			if (gRecording)
			{
				TogglePause();
			}
			return 0;
		}

		if (gRecording)
		{
			Log(L"Stop reason: hotkey");
			StopRecording();
		}
		else if (!gRecordingStarted)
		{
			if (gRectContext == NULL)
			{
				if (WParam == HOT_RECORD_WINDOW)
				{
					gRecordingStarted = TRUE;
					CaptureWindow();
					gRecordingStarted = FALSE;
				}
				else if (WParam == HOT_RECORD_MONITOR)
				{
					gRecordingStarted = TRUE;
					CaptureMonitor();
					gRecordingStarted = FALSE;
				}
				else if (WParam == HOT_RECORD_REGION)
				{
					gRecordingStarted = TRUE;
					CaptureRegionInit();
					gRecordingStarted = FALSE;
				}
				else if (WParam == HOT_RECORD_WINDOW_REGION)
				{
					gRecordingStarted = TRUE;
					CaptureWindowRegionInit();
					gRecordingStarted = FALSE;
				}
			}
		}
		return 0;
	}
	else if (Message == WM_WCAP_TRAY_TITLE)
	{
		if (gRecording)
		{
			UINT64 FileSize;
			DWORD Bitrate, LengthMsec;
			Encoder_GetStats(&gEncoder, &Bitrate, &LengthMsec, &FileSize);

			WCHAR LengthText[128];
			StrFromTimeIntervalW(LengthText, _countof(LengthText), LengthMsec, 6);

			WCHAR SizeText[128];
			StrFormatByteSizeW(FileSize, SizeText, _countof(SizeText));

			WCHAR Text[1024];
			StrFormat(Text, TR(L"Recording: %dx%d @ %.2f\nLength: %ls\nBitrate: %u kbit/s\nSize: %ls\nFramedrop: %u",
				L"Запись: %dx%d @ %.2f\nДлительность: %ls\nБитрейт: %u кбит/с\nРазмер: %ls\nПропущено кадров: %u"),
				gEncoder.OutputWidth, gEncoder.OutputHeight,
				(float)gEncoder.FramerateNum / (float)gEncoder.FramerateDen,
				LengthText,
				Bitrate,
				SizeText,
				gRecordingDroppedFrames);

			UpdateTrayTitle(Text);
		}
		return 0;
	}
	else if (Message == WM_WCAP_STOP_CAPTURE)
	{
		if (gRecording)
		{
			WCHAR Text[512];
			Text[0] = 0;
			if (WParam == 1)
			{
				// stopped because of size limit, tell what happened
				UINT64 FileSize;
				DWORD Bitrate, LengthMsec;
				Encoder_GetStats(&gEncoder, &Bitrate, &LengthMsec, &FileSize);

				WCHAR LengthText[128];
				StrFromTimeIntervalW(LengthText, _countof(LengthText), LengthMsec, 6);
				StrFormat(Text, L"Size limit reached after %ls. Measured bitrate %u kbit/s, planned video bitrate %u kbit/s.", LengthText, Bitrate, gEncoder.VideoBitrateKbps);
			}

			Log(L"Stop reason: WM_WCAP_STOP_CAPTURE (wParam=%u: %ls)", (unsigned)WParam, WParam ? L"size/length limit" : L"captured window closed or limit reached");
			StopRecording();

			if (Text[0])
			{
				Log(L"Recording stopped: %ls", Text);
			}
		}
		return 0;
	}
	else if (Message == WM_WCAP_ALREADY_RUNNING)
	{
		ShowNotification(TR(L"Wcap Enhanced is already running!", L"Wcap Enhanced уже запущен!"), NULL, NIIF_INFO);
		return 0;
	}
	else if (Message == WM_TASKBARCREATED)
	{
		// in case taskbar was re-created (explorer.exe crashed) add our icon back
		AddTrayIcon(Window);
		return 0;
	}
	else if (Message == WM_ERASEBKGND)
	{
		return 1;
	}
	else if (Message == WM_PAINT)
	{
		PAINTSTRUCT Paint;
		HDC PaintContext = BeginPaint(Window, &Paint);

		HDC Context;
		HPAINTBUFFER BufferedPaint = BeginBufferedPaint(PaintContext, &Paint.rcPaint, BPBF_COMPATIBLEBITMAP, NULL, &Context);
		if (BufferedPaint)
		{
			if (gRectContext)
			{
				{
					int X = Paint.rcPaint.left;
					int Y = Paint.rcPaint.top;
					int W = Paint.rcPaint.right - Paint.rcPaint.left;
					int H = Paint.rcPaint.bottom - Paint.rcPaint.top;

					// draw darkened screenshot
					BitBlt(Context, X, Y, W, H, gRectDarkContext, X, Y, SRCCOPY);
				}

				if (gRectSelected)
				{
					// draw selected rectangle
					int X0 = min(gRectSelection[0].x, gRectSelection[1].x);
					int Y0 = min(gRectSelection[0].y, gRectSelection[1].y);
					int X1 = max(gRectSelection[0].x, gRectSelection[1].x);
					int Y1 = max(gRectSelection[0].y, gRectSelection[1].y);
					BitBlt(Context, X0, Y0, X1 - X0, Y1 - Y0, gRectContext, X0, Y0, SRCCOPY);

					RECT Rect = { X0 - 1, Y0 - 1, X1 + 1, Y1 + 1 };
					FrameRect(Context, &Rect, GetStockObject(WHITE_BRUSH));

					WCHAR Text[128];
					int TextLength = StrFormat(Text, L"%d x %d", X1 - X0, Y1 - Y0);

					SelectObject(Context, gFontBold);
					SetTextAlign(Context, TA_TOP | TA_RIGHT);
					SetTextColor(Context, RGB(255, 255, 255));
					SetBkMode(Context, TRANSPARENT);
					ExtTextOutW(Context, X1, Y1, 0, NULL, Text, TextLength, NULL);

					SelectObject(Context, gFontBold);
					SetTextAlign(Context, TA_BOTTOM | TA_LEFT);
					SetTextColor(Context, RGB(255, 255, 255));

					LPCWSTR TextResize = TR(L"Resize:  ", L"Размер:  ");
					const int TextResizeLength = lstrlenW(TextResize);

					SIZE Size;
					GetTextExtentPoint32W(Context, TextResize, TextResizeLength, &Size);
					ExtTextOutW(Context, X0, Y0, 0, NULL, TextResize, TextResizeLength, NULL);

					int X = X0;
					SelectObject(Context, gFont);

					POINT CursorPos;
					GetCursorPos(&CursorPos);
					ScreenToClient(Window, &CursorPos);

					gRectSetSize[0] = gRectSetSize[1] = 0;

					int Sizes[][2] = { { 800, 600 }, { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 } };
					for (int i=0; i<_countof(Sizes); i++)
					{
						X += Size.cx;

						TextLength = StrFormat(Text, L"%dx%d  ", Sizes[i][0], Sizes[i][1]);
						GetTextExtentPoint32W(Context, Text, TextLength, &Size);

						RECT Rect = { X, Y0 - Size.cy, X + Size.cx, Y0 };
						BOOL Hovering = PtInRect(&Rect, CursorPos);
						SetTextColor(Context, Hovering ? RGB(255, 255, 255) : RGB(192, 192, 192));
						ExtTextOutW(Context, X, Y0, 0, NULL, Text, TextLength, NULL);

						if (Hovering)
						{
							gRectSetSize[0] = Sizes[i][0];
							gRectSetSize[1] = Sizes[i][1];
							SetCursor(gCursorClick);
						}
					}
				}
				else
				{
					// draw initial message when no rectangle is selected
					SelectObject(Context, gFont);
					SelectObject(Context, GetStockObject(DC_PEN));
					SelectObject(Context, GetStockObject(DC_BRUSH));

					LPCWSTR Line1 = TR(L"Select region with the mouse and press ENTER to start capture.", L"Выделите область мышью и нажмите ENTER, чтобы начать запись.");
					LPCWSTR Line2 = TR(L"Press ESC to cancel.", L"Нажмите ESC для отмены.");

					const WCHAR* Lines[] = { Line1, Line2 };
					const int LineLengths[] = { lstrlenW(Line1), lstrlenW(Line2) };
					int Widths[_countof(Lines)];
					int Height;

					int TotalWidth = 0;
					int TotalHeight = 0;
					for (int i = 0; i < _countof(Lines); i++)
					{
						SIZE Size;
						GetTextExtentPoint32W(Context, Lines[i], LineLengths[i], &Size);
						Widths[i] = Size.cx;
						Height = Size.cy;
						TotalWidth = max(TotalWidth, Size.cx);
						TotalHeight += Size.cy;
					}
					TotalWidth += 2 * Height;
					TotalHeight += Height;

					int MsgX = (gRectWidth - TotalWidth) / 2;
					int MsgY = (gRectHeight - TotalHeight) / 2;

					SetDCPenColor(Context, RGB(255, 255, 255));
					SetDCBrushColor(Context, RGB(0, 0, 128));
					Rectangle(Context, MsgX, MsgY, MsgX + TotalWidth, MsgY + TotalHeight);

					SetTextAlign(Context, TA_TOP | TA_CENTER);
					SetTextColor(Context, RGB(255, 255, 0));
					SetBkMode(Context, TRANSPARENT);
					int Y = MsgY + Height / 2;
					int X = gRectWidth / 2;
					for (int i = 0; i < _countof(Lines); i++)
					{
						ExtTextOutW(Context, X, Y, 0, NULL, Lines[i], LineLengths[i], NULL);
						Y += Height;
					}
				}
			}
			else
			{
				RECT Rect;
				GetClientRect(Window, &Rect);

				HBRUSH BorderBrush = CreateSolidBrush(gConfig.Overlay.BorderColor);
				Assert(BorderBrush);
				FillRect(Context, &Rect, BorderBrush);
				DeleteObject(BorderBrush);

				Rect.left += WCAP_RECT_BORDER;
				Rect.top += WCAP_RECT_BORDER;
				Rect.right -= WCAP_RECT_BORDER;
				Rect.bottom -= WCAP_RECT_BORDER;

				HBRUSH ColorKeyBrush = CreateSolidBrush(RGB(255, 0, 255));
				Assert(ColorKeyBrush);
				FillRect(Context, &Rect, ColorKeyBrush);
				DeleteObject(ColorKeyBrush);

				FrameRect(Context, &Rect, GetStockObject(BLACK_BRUSH));
			}

			EndBufferedPaint(BufferedPaint, TRUE);
		}

		EndPaint(Window, &Paint);
		return 0;
	}

	return DefWindowProcW(Window, Message, WParam, LParam);
}

// "Record Timer in Video" is off: paste the clean pixels of the game over the timer the layer has drawn into the frame.
// The layer keeps the last frames with their numbers and draws the number into the box. A small compute shader reads the
// number from the captured picture and takes the patch of exactly that frame, all on the GPU, nothing is waited for.
static const char gUnburnShader[] =
	"Texture2D<float4> Src : register(t0);\n"
	"Texture2DArray<float4> Patch : register(t1);\n"
	"RWTexture2D<uint> Out : register(u0);\n"
	"RWBuffer<uint> Stat : register(u1);\n"
	"cbuffer C : register(b0) { uint4 Num[2]; uint2 Mark; uint Fallback; uint UseMark; };\n"
	"float Cell(uint i) { return Src.Load(int3(Mark.x + 2 * i, Mark.y, 0)).g; }\n"
	"uint Bit(uint i) { return abs(Cell(i) - Cell(1)) > abs(Cell(0) - Cell(1)) * 0.5 ? 1 : 0; }\n"
	"[numthreads(8, 8, 1)]\n"
	"void main(uint3 Id : SV_DispatchThreadID)\n"
	"{\n"
	"	uint Value = 0, Parity = 0;\n"
	"	for (uint i = 0; i < 16; i++) { uint b = Bit(i + 2); Value |= b << i; Parity ^= b; }\n"
	"	bool Read = UseMark != 0 && abs(Cell(0) - Cell(1)) > 4.0 / 255.0 && Bit(18) == Parity;\n"
	"	uint Slot = Fallback, Found = 0;\n"
	"	for (uint k = 0; k < 8; k++) if (Read && Num[k / 4][k % 4] == (Value | 0x10000)) { Slot = k; Found = 1; }\n"
	"	float4 c = Patch.Load(int4(Id.xy, Slot, 0));\n"
	"	if (UseMark == 2 && Found == 0) c = Src.Load(int3(Id.xy, 0));\n"
	"	uint4 v = uint4(saturate(c) * 255.0 + 0.5);\n"
	"	Out[Id.xy] = v.b | (v.g << 8) | (v.r << 16) | (v.a << 24);\n"
	"	if (Id.x == 0 && Id.y == 0) InterlockedAdd(Stat[Found ? 0 : Read ? 1 : 2], 1);\n"
	"}\n";

static BOOL gUnburnResetStats;

typedef struct
{
	ID3D11Device* Device;
	ID3D11ComputeShader* Shader;
	ID3D11Buffer* Constants;
	ID3D11Texture2D* Src;
	ID3D11Texture2D* Array;
	ID3D11Texture2D* Out;
	ID3D11ShaderResourceView* SrcView;
	ID3D11ShaderResourceView* ArrayView;
	ID3D11UnorderedAccessView* OutView;
	ID3D11Buffer* Stat;
	ID3D11Buffer* StatRead;
	ID3D11UnorderedAccessView* StatView;
}
UnburnGpu;

static BOOL UnburnGpu_Create(UnburnGpu* G, ID3D11Device* Device)
{
	ID3DBlob* Code = NULL;
	ID3DBlob* Errors = NULL;
	HRESULT hr = D3DCompile(gUnburnShader, sizeof(gUnburnShader) - 1, NULL, NULL, NULL, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &Code, &Errors);
	if (FAILED(hr))
	{
		Log(L"GameTimer: shader compile failed, hr=0x%08x %hs", hr, Errors ? (const char*)ID3D10Blob_GetBufferPointer(Errors) : "");
		if (Errors) ID3D10Blob_Release(Errors);
		return FALSE;
	}
	if (Errors) ID3D10Blob_Release(Errors);
	hr = ID3D11Device_CreateComputeShader(Device, ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), NULL, &G->Shader);
	ID3D10Blob_Release(Code);

	D3D11_BUFFER_DESC Constants = { .ByteWidth = 12 * sizeof(uint32_t), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER };
	D3D11_BUFFER_DESC Stat = { .ByteWidth = 4 * sizeof(uint32_t), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS };
	D3D11_BUFFER_DESC StatRead = { .ByteWidth = 4 * sizeof(uint32_t), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
	D3D11_TEXTURE2D_DESC Texture =
	{
		.Width = WCAP_PATCH_MAX_W,
		.Height = WCAP_PATCH_MAX_H,
		.MipLevels = 1,
		.ArraySize = 1,
		.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS,
		.SampleDesc = { 1, 0 },
		.Usage = D3D11_USAGE_DEFAULT,
		.BindFlags = D3D11_BIND_SHADER_RESOURCE,
	};
	D3D11_SHADER_RESOURCE_VIEW_DESC View = { .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D.MipLevels = 1 };
	D3D11_SHADER_RESOURCE_VIEW_DESC ArrayView = { .Format = DXGI_FORMAT_B8G8R8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY };
	ArrayView.Texture2DArray.MipLevels = 1;
	ArrayView.Texture2DArray.ArraySize = WCAP_PATCH_SLOTS;
	D3D11_UNORDERED_ACCESS_VIEW_DESC OutView = { .Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D };
	D3D11_UNORDERED_ACCESS_VIEW_DESC StatView = { .Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER };
	StatView.Buffer.NumElements = 4;
	const uint32_t Zero[4] = { 0 };
	D3D11_SUBRESOURCE_DATA ZeroData = { .pSysMem = Zero };

	BOOL Ok = SUCCEEDED(hr) &&
		SUCCEEDED(ID3D11Device_CreateBuffer(Device, &Constants, NULL, &G->Constants)) &&
		SUCCEEDED(ID3D11Device_CreateBuffer(Device, &Stat, &ZeroData, &G->Stat)) &&
		SUCCEEDED(ID3D11Device_CreateBuffer(Device, &StatRead, NULL, &G->StatRead)) &&
		SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource*)G->Stat, &StatView, &G->StatView)) &&
		SUCCEEDED(ID3D11Device_CreateTexture2D(Device, &Texture, NULL, &G->Src)) &&
		SUCCEEDED(ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource*)G->Src, &View, &G->SrcView));
	Texture.ArraySize = WCAP_PATCH_SLOTS;
	Ok = Ok &&
		SUCCEEDED(ID3D11Device_CreateTexture2D(Device, &Texture, NULL, &G->Array)) &&
		SUCCEEDED(ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource*)G->Array, &ArrayView, &G->ArrayView));
	Texture.ArraySize = 1;
	Texture.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
	Ok = Ok &&
		SUCCEEDED(ID3D11Device_CreateTexture2D(Device, &Texture, NULL, &G->Out)) &&
		SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource*)G->Out, &OutView, &G->OutView));
	if (!Ok) Log(L"GameTimer: cannot create GPU resources for covering the timer");
	return Ok;
}

static void UnburnGpu_Release(UnburnGpu* G)
{
	IUnknown* Items[] =
	{
		(IUnknown*)G->Shader, (IUnknown*)G->Constants, (IUnknown*)G->SrcView, (IUnknown*)G->ArrayView, (IUnknown*)G->OutView,
		(IUnknown*)G->StatView, (IUnknown*)G->Src, (IUnknown*)G->Array, (IUnknown*)G->Out, (IUnknown*)G->Stat, (IUnknown*)G->StatRead,
	};
	for (int i = 0; i < _countof(Items); i++) if (Items[i]) IUnknown_Release(Items[i]);
	ZeroMemory(G, sizeof(*G));
}

// diagnostics of the timer staying in the video: one line when the reason of not covering changes
static void Unburn_Note(const WCHAR* Reason)
{
	static const WCHAR* Current;
	static unsigned Frames;
	if (Reason != Current)
	{
		Log(L"Unburn: %ls (before it: %ls, %u frames)", Reason, Current ? Current : L"start", Frames);
		Current = Reason;
		Frames = 0;
	}
	Frames++;
}

void GameTimer_Unburn(ID3D11DeviceContext* Context, ID3D11Texture2D* Target, UINT TargetWidth, UINT TargetHeight, RECT Rect)
{
	static const WcapGamePatch* Shared;
	static UnburnGpu Gpu;
	static BOOL GpuOk;
	static unsigned Fresh[WCAP_PATCH_MAX_W * WCAP_PATCH_MAX_H];
	static struct { unsigned long long Qpc, Tick; unsigned Frame, X, Y, Width, Height, ImageWidth, ImageHeight; DWORD Pid; } Held[WCAP_PATCH_SLOTS];

	static BOOL Used;   // the game drew the timer at some point of this process run
	if (gConfig.RecordTimer) return;
	if (gGameTimerPid == 0)
	{
		if (Used) Unburn_Note(L"skip: timer window in use, nothing is covered");
		return;
	}
	Used = TRUE;
	if (Shared == NULL)
	{
		HANDLE Map = OpenFileMappingW(FILE_MAP_READ, FALSE, WCAP_PATCH_NAME);
		if (Map) Shared = (const WcapGamePatch*)MapViewOfFile(Map, FILE_MAP_READ, 0, 0, sizeof(WcapGamePatch));
		if (Shared == NULL) return;
	}

	ID3D11Device* Device = NULL;
	ID3D11DeviceContext_GetDevice(Context, &Device);
	if (Device != Gpu.Device)
	{
		UnburnGpu_Release(&Gpu);
		ZeroMemory(Held, sizeof(Held));
		Gpu.Device = Device;
		gUnburnResetStats = TRUE;
		GpuOk = UnburnGpu_Create(&Gpu, Device);
	}
	ID3D11Device_Release(Device);
	if (!GpuOk) { Unburn_Note(L"skip: no GPU resources"); return; }

	// upload the patches that are new since the last captured frame
	for (int i = 0; i < WCAP_PATCH_SLOTS; i++)
	{
		const WcapPatchSlot* S = &Shared->Slot[i];
		long Seq = S->Seq;
		MemoryBarrier();
		if ((Seq & 1) || S->Qpc == Held[i].Qpc || S->Pid != gGameTimerPid) continue;
		unsigned W = S->Width, H = S->Height;
		if (W == 0 || H == 0 || W > WCAP_PATCH_MAX_W || H > WCAP_PATCH_MAX_H) continue;
		unsigned long long Qpc = S->Qpc, Tick = S->Tick;
		unsigned Frame = S->Frame, X = S->X, Y = S->Y, ImageW = S->ImageWidth, ImageH = S->ImageHeight;
		CopyMemory(Fresh, S->Pixels, (size_t)W * H * 4);
		MemoryBarrier();
		if (S->Seq != Seq) continue;   // the layer is writing it again, keep what is there
		D3D11_BOX Part = { 0, 0, 0, W, H, 1 };
		ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource*)Gpu.Array, (UINT)i, &Part, Fresh, W * 4, 0);
		Held[i].Qpc = Qpc; Held[i].Tick = Tick; Held[i].Frame = Frame; Held[i].X = X; Held[i].Y = Y;
		Held[i].Width = W; Held[i].Height = H; Held[i].ImageWidth = ImageW; Held[i].ImageHeight = ImageH; Held[i].Pid = gGameTimerPid;
	}

	// when the number cannot be read: the newest patch presented before the captured frame was composed, or the oldest one when all are newer
	int Best = -1;
	const ULONGLONG Now = GetTickCount64();
	for (int i = 0; i < WCAP_PATCH_SLOTS; i++)
	{
		const unsigned long long T = Held[i].Qpc;
		if (T == 0 || Held[i].Pid != gGameTimerPid || Now - Held[i].Tick > 1500) continue;
		const BOOL Before = T <= gUnburnFrameTime;
		if (Best < 0 || (Before ? (Held[Best].Qpc > gUnburnFrameTime || T > Held[Best].Qpc) : (Held[Best].Qpc > gUnburnFrameTime && T < Held[Best].Qpc))) Best = i;
	}
	if (Best < 0) { Unburn_Note(L"skip: no patch newer than 1500 ms (game presents no frames)"); return; }
	const unsigned X = Held[Best].X, Y = Held[Best].Y, Width = Held[Best].Width, Height = Held[Best].Height;
	const unsigned ImageWidth = Held[Best].ImageWidth, ImageHeight = Held[Best].ImageHeight;

	// client area of the game inside the captured texture: the texture is either the whole recorded window or the whole recorded monitor
	// a game that is closing or minimizing changes its window before the last frames with the timer are captured:
	// for a second after the last good frame the old place is covered
	static POINT GoodOrigin;
	static ULONGLONG GoodTick;
	static DWORD GoodPid;
	RECT Client;
	POINT Origin = { 0, 0 };
	BOOL Strict = Now - Held[Best].Tick > 500;
	if (gGameTimerGame == NULL || IsIconic(gGameTimerGame) || !GetClientRect(gGameTimerGame, &Client) ||
		Client.right != (LONG)ImageWidth || Client.bottom != (LONG)ImageHeight || !ClientToScreen(gGameTimerGame, &Origin))
	{
		if (GoodPid != gGameTimerPid || Now - GoodTick > 1000)
		{
			Unburn_Note(L"skip: game window size differs from the patch");
			return;
		}
		Origin = GoodOrigin;
		Strict = TRUE;
	}
	else
	{
		if (gGameTimerWindow)
		{
			RECT Frame;
			if (FAILED(DwmGetWindowAttribute(gGameTimerWindow, DWMWA_EXTENDED_FRAME_BOUNDS, &Frame, sizeof(Frame)))) { Unburn_Note(L"skip: no frame of the game window"); return; }
			Origin.x -= Frame.left;
			Origin.y -= Frame.top;
		}
		else
		{
			MONITORINFO Info = { .cbSize = sizeof(Info) };
			if (gGameTimerMonitor == NULL || !GetMonitorInfoW(gGameTimerMonitor, &Info)) { Unburn_Note(L"skip: no monitor"); return; }
			Origin.x -= Info.rcMonitor.left;
			Origin.y -= Info.rcMonitor.top;
		}
		GoodOrigin = Origin;
		GoodTick = Now;
		GoodPid = gGameTimerPid;
	}

	// position of the box in Target (which starts at Rect.left / Rect.top), then only the part that is inside the recorded area
	LONG Left = Origin.x + (LONG)X - Rect.left;
	LONG Top = Origin.y + (LONG)Y - Rect.top;
	LONG AreaW = min((LONG)TargetWidth, Rect.right - Rect.left);
	LONG AreaH = min((LONG)TargetHeight, Rect.bottom - Rect.top);
	LONG SkipX = Left < 0 ? -Left : 0;
	LONG SkipY = Top < 0 ? -Top : 0;
	LONG CopyW = min((LONG)Width, AreaW - Left) - SkipX;
	LONG CopyH = min((LONG)Height, AreaH - Top) - SkipY;
	if (CopyW <= 0 || CopyH <= 0) { Unburn_Note(L"skip: timer is outside the recorded area"); return; }
	Unburn_Note(Strict ? L"covering only frames with a readable number" : L"covering");

	D3D11_BOX Box = { (UINT)(Left + SkipX), (UINT)(Top + SkipY), 0, (UINT)(Left + SkipX + CopyW), (UINT)(Top + SkipY + CopyH), 1 };

	uint32_t Constants[12] = { 0 };
	for (int i = 0; i < WCAP_PATCH_SLOTS; i++)
	{
		if (Held[i].Pid == gGameTimerPid && Held[i].Width == Width && Held[i].Height == Height && Now - Held[i].Tick <= 1500)
		{
			Constants[i] = (Held[i].Frame & 0xFFFF) | 0x10000;
		}
	}
	// left corners: the number is at the left edge of the patch, right corners: at its right edge
	const LONG MarkX = gConfig.Overlay.TimerCorner & 1 ? (LONG)Width - WCAP_MARK_X - 2 * WCAP_MARK_CELLS : WCAP_MARK_X;
	Constants[8] = (uint32_t)MarkX;
	Constants[9] = WCAP_MARK_Y;
	Constants[10] = (uint32_t)Best;
	// the number is only there to read when that part of the box is inside the recorded area
	Constants[11] = SkipY == 0 && SkipX <= MarkX && SkipX + CopyW >= MarkX + 2 * WCAP_MARK_CELLS && CopyH >= WCAP_MARK_Y + 2;
	if (Strict)
	{
		if (!Constants[11]) return;   // the number cannot be read here: leave the frame as it is
		Constants[11] = 2;
	}
	ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource*)Gpu.Constants, 0, NULL, Constants, 0, 0);
	ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Gpu.Src, 0, (UINT)SkipX, (UINT)SkipY, 0, (ID3D11Resource*)Target, 0, &Box);

	ID3D11ShaderResourceView* Views[] = { Gpu.SrcView, Gpu.ArrayView };
	ID3D11UnorderedAccessView* Outputs[] = { Gpu.OutView, Gpu.StatView };
	ID3D11DeviceContext_ClearState(Context);
	ID3D11DeviceContext_CSSetShader(Context, Gpu.Shader, NULL, 0);
	ID3D11DeviceContext_CSSetConstantBuffers(Context, 0, 1, &Gpu.Constants);
	ID3D11DeviceContext_CSSetShaderResources(Context, 0, 2, Views);
	ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 2, Outputs, NULL);
	ID3D11DeviceContext_Dispatch(Context, DIV_ROUND_UP(Width, 8), DIV_ROUND_UP(Height, 8), 1);
	ID3D11DeviceContext_ClearState(Context);

	D3D11_BOX Part = { (UINT)SkipX, (UINT)SkipY, 0, (UINT)(SkipX + CopyW), (UINT)(SkipY + CopyH), 1 };
	ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Target, 0, Box.left, Box.top, 0, (ID3D11Resource*)Gpu.Out, 0, &Part);

	// every 5 seconds: how many frames got their exact patch. The counters are read without waiting, one frame later or more
	static ULONGLONG LoggedTick;
	static BOOL Reading;
	static uint32_t Last[3];
	if (gUnburnResetStats) { gUnburnResetStats = FALSE; Reading = FALSE; Last[0] = Last[1] = Last[2] = 0; }
	if (Reading)
	{
		D3D11_MAPPED_SUBRESOURCE Mapped;
		if (SUCCEEDED(ID3D11DeviceContext_Map(Context, (ID3D11Resource*)Gpu.StatRead, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &Mapped)))
		{
			const uint32_t* V = (const uint32_t*)Mapped.pData;
			Log(L"GameTimer: covering %ldx%ld at %ld,%ld; frames since the last line: exact number %u, number without patch %u, number not read %u",
				CopyW, CopyH, Left + SkipX, Top + SkipY, V[0] - Last[0], V[1] - Last[1], V[2] - Last[2]);
			Last[0] = V[0]; Last[1] = V[1]; Last[2] = V[2];
			ID3D11DeviceContext_Unmap(Context, (ID3D11Resource*)Gpu.StatRead, 0);
			Reading = FALSE;
		}
	}
	else if (Now - LoggedTick > 5000)
	{
		ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource*)Gpu.StatRead, (ID3D11Resource*)Gpu.Stat);
		LoggedTick = Now;
		Reading = TRUE;
	}
}

static bool OnCaptureFrame(ScreenCapture* Capture, ScreenCaptureFrame* Frame)
{
	if (Frame == NULL)
	{
		Log(L"OnCaptureFrame: capture item closed (captured window/monitor went away)");
		PostMessageW(gWindow, WM_WCAP_STOP_CAPTURE, 0, 0);
		return true;
	}

	// paused: frames are thrown away
	if (atomic_load(&gPaused))
	{
		return true;
	}

	gUnburnFrameTime = Frame->Time;

	// work with the timeline without pauses
	ScreenCaptureFrame RecFrame = *Frame;
	{
		uint64_t PauseTotal = atomic_load(&gPauseTotal);
		RecFrame.Time = RecFrame.Time > PauseTotal ? RecFrame.Time - PauseTotal : 0;
	}
	Frame = &RecFrame;

	BOOL DoEncode = TRUE;
	DWORD LimitFramerate = gRecordingLimitFramerate;

	// diagnostics: long pause between captured frames (game freeze) and what we do with timestamps
	if (gRecordingLastFrame != 0 && gEncoder.StartTime != 0)
	{
		double DeltaMs = (double)(int64_t)(Frame->Time - gRecordingLastFrame) * 1000.0 / (double)gTickFreq.QuadPart;
		if (DeltaMs > 250.0)
		{
			Log(L"Video gap: %.0f ms without captured frames, new frame at t=%.3fs", DeltaMs, (double)(int64_t)(Frame->Time - gEncoder.StartTime) / (double)gTickFreq.QuadPart);
		}
	}

	if (LimitFramerate != 0)
	{
		// do not accumulate "debt" after a freeze, otherwise frames burst through limiter until it catches up
		if (gRecordingNextEncode != 0 && gRecordingNextEncode + (UINT64)gTickFreq.QuadPart < Frame->Time * LimitFramerate)
		{
			gRecordingNextEncode = Frame->Time * LimitFramerate;
		}
		if (Frame->Time * LimitFramerate < gRecordingNextEncode)
		{
			DoEncode = FALSE;
		}
		else
		{
			if (gRecordingNextEncode == 0)
			{
				gRecordingNextEncode = Frame->Time * LimitFramerate;
			}
			gRecordingNextEncode += gTickFreq.QuadPart;
		}
	}

	// ignore frames if it comes from the past
	if (Frame->Time <= gRecordingLastFrame)
	{
		DoEncode = FALSE;
	}
	gRecordingLastFrame = Frame->Time;

	if (DoEncode)
	{
		if (Encoder_NewFrame(&gEncoder, Frame->Texture, Frame->Rect, Frame->Time, gTickFreq.QuadPart))
		{
			gDiagFrames++;
		}
		else
		{
			// TODO: maybe highlight tray icon when droppped frames are increasing too much?
			gRecordingDroppedFrames++;
		}
	}

	const BOOL IsFit = Config_LimitsFit(&gConfig);
	const BOOL NeedDiskSize = IsFit || (gConfig.EnableLimitSize && gConfig.LimitSize > 0.0) || gConfig.ShowTimerSize;

	if (NeedDiskSize && Frame->Time >= gFitNextCheck)
	{
		// 4 times per second ask file system for real file size, MF statistics are not guaranteed to match it
		// (used by fit-to-size control, size limit and the timer text)
		// when the timer shows the size, the check follows the Overlay update period (when it is shorter than 250 msec), otherwise the size in the timer
		// could not change faster than 4 times per second whatever the setting is
		ULONGLONG CheckMs = 250;
		if (gConfig.ShowTimerSize && gConfig.Overlay.UpdateMs < CheckMs)
		{
			CheckMs = gConfig.Overlay.UpdateMs;
		}
		gFitNextCheck = Frame->Time + gTickFreq.QuadPart * CheckMs / 1000;

		UINT64 DiskBytes = 0;
		HANDLE File = CreateFileW(gRecordingPath, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
		if (File != INVALID_HANDLE_VALUE)
		{
			LARGE_INTEGER Size;
			if (GetFileSizeEx(File, &Size))
			{
				DiskBytes = (UINT64)Size.QuadPart;
			}
			CloseHandle(File);
		}

		DWORD StatsBitrate, StatsLengthMsec;
		UINT64 StatsSize;
		Encoder_GetStats(&gEncoder, &StatsBitrate, &StatsLengthMsec, &StatsSize);

		// MF stats are shown in the timer while file on disk is still empty (mp4 is finalized at the end)
		gFitDiskSize = DiskBytes;
		UINT64 FileBytes = DiskBytes != 0 ? DiskBytes : StatsSize;

		// growth rate of the file over windows of at least 1 second, smoothed
		UINT64 Level = DiskBytes > StatsSize ? DiskBytes : StatsSize;
		if (gSizeBaseTime == 0 || Level < gSizeBaseLevel)
		{
			gSizeBaseTime = Frame->Time;
			gSizeBaseLevel = Level;
		}
		else if (Frame->Time - gSizeBaseTime >= (UINT64)gTickFreq.QuadPart)
		{
			double Dt = (double)(Frame->Time - gSizeBaseTime) / (double)gTickFreq.QuadPart;
			double Rate = (double)(Level - gSizeBaseLevel) / Dt;
			gSizeRate = gSizeRate == 0.0 ? Rate : 0.5 * gSizeRate + 0.5 * Rate;
			gSizeBaseTime = Frame->Time;
			gSizeBaseLevel = Level;
		}
		gSizeLevel = Level;
		gSizeProjected = Level + (UINT64)(gSizeRate * gStopLagSec) + 64 * 1024;
		gFitDiskSize = FileBytes;

		if (IsFit)
		{
			// budget leaves 1.5% for mp4 finalization
			UINT64 Budget = (UINT64)(gConfig.LimitSize * 1024.0 * 1024.0 * 0.985);
			Encoder_FitUpdate(&gEncoder, FileBytes, Budget, (double)gConfig.LimitLength);

			if (Frame->Time >= gFitNextLog)
			{
				gFitNextLog = Frame->Time + 10 * gTickFreq.QuadPart;
				Log(L"FitControl sizes: disk=%llu KB, MF stats=%llu KB, length=%u ms", (unsigned long long)(gFitDiskSize / 1024), (unsigned long long)(StatsSize / 1024), (unsigned)StatsLengthMsec);
			}
		}
	}

	BOOL LimitLength = gConfig.EnableLimitLength && gConfig.LimitLength != 0;
	double SizeLimitMB = gConfig.EnableLimitSize ? gConfig.LimitSize : 0.0;
	// reserve 0.3% (0.3 MB of 100) for the error of the prediction of data that arrives after the stop, the prediction itself
	// is corrected after every recording so that the final file lands on this value
	UINT64 SizeLimit = (UINT64)(SizeLimitMB * 1024.0 * 1024.0 * 0.997);

	if (LimitLength || SizeLimit)
	{
		BOOL Stop = FALSE;
		BOOL StopBySize = FALSE;

		if (LimitLength)
		{
			if (Frame->Time - gEncoder.StartTime >= (UINT64)(gConfig.LimitLength * gTickFreq.QuadPart))
			{
				Stop = TRUE;
			}
		}
		if (SizeLimit && !Stop)
		{
			UINT64 FileSize;
			DWORD Bitrate, LengthMsec;
			Encoder_GetStats(&gEncoder, &Bitrate, &LengthMsec, &FileSize);
			if (gSizeProjected != 0)
			{
				// size the file will have when it is closed, not the current one
				FileSize = gSizeProjected;
			}

			if (FileSize >= SizeLimit)
			{
				Stop = TRUE;
				StopBySize = TRUE;
				gStopBySize = TRUE;
				gStopLevel = gSizeLevel;
				gStopRate = gSizeRate;
			}
		}

		if (Stop)
		{
			PostMessageW(gWindow, WM_WCAP_STOP_CAPTURE, StopBySize ? 1 : 0, 0);
			return true;
		}
	}

	// update tray title with stats once every second
	if (gRecordingNextTooltip == 0)
	{
		gRecordingNextTooltip = Frame->Time + gTickFreq.QuadPart;
	}
	else if (Frame->Time >= gRecordingNextTooltip)
	{
		gRecordingNextTooltip += gTickFreq.QuadPart;

		// do the update, but not from frame callback to minimize time when texture is used
		PostMessageW(gWindow, WM_WCAP_TRAY_TITLE, 0, 0);
	}

	return true;
}

#ifndef NDEBUG
int WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR cmdline, int cmdshow)
#else
void WinMainCRTStartup()
#endif
{
	WNDCLASSEXW WindowClass =
	{
		.cbSize = sizeof(WindowClass),
		.lpfnWndProc = WindowProc,
		.hInstance = GetModuleHandleW(NULL),
		.lpszClassName = L"wcap_window_class",
	};

	HWND Existing = FindWindowW(WindowClass.lpszClassName, NULL);
	if (Existing)
	{
		PostMessageW(Existing, WM_WCAP_ALREADY_RUNNING, 0, 0);
		ExitProcess(0);
	}

	GetModuleFileNameW(NULL, gConfigPath, _countof(gConfigPath));
	PathRenameExtensionW(gConfigPath, L".ini");

	HR(CoInitializeEx(0, COINIT_APARTMENTTHREADED));

	Config_Defaults(&gConfig);
	Config_Load(&gConfig, gConfigPath);
	Dx11_Layer(); // registry entry of the Vulkan layer follows the switch, the list and the folder
	{
		// learned prediction of data that arrives after the size limit stop, see StopRecording
		UINT Lag = GetPrivateProfileIntW(INI_SECTION, L"StopLagMs", 0, gConfigPath);
		if (Lag >= 100 && Lag <= 3000)
		{
			gStopLagSec = (double)Lag / 1000.0;
		}
	}

	if (!ScreenCapture_IsSupported())
	{
		MessageBoxW(NULL, TR(L"Windows 10 Version 1903, May 2019 Update (19H1) or newer is required!",
			L"Требуется Windows 10 версии 1903 (May 2019 Update, 19H1) или новее!"), WCAP_TITLE, MB_ICONEXCLAMATION);
		ExitProcess(0);
	}

	ScreenCapture_Create(&gCapture, &OnCaptureFrame, false);
	Encoder_Init(&gEncoder);
	Config_Warmup(&gConfig);   // graphics cards and codecs for the settings window, in the background

	QueryPerformanceFrequency(&gTickFreq);
	TimerGpu_Prewarm();   // device of the screen timer, so a recording does not start with creating it

	gCursorArrow = LoadCursor(NULL, IDC_ARROW);
	gCursorClick = LoadCursor(NULL, IDC_HAND);
	gCursorResize[WCAP_RESIZE_NONE] = LoadCursor(NULL, IDC_CROSS);
	gCursorResize[WCAP_RESIZE_M]    = LoadCursor(NULL, IDC_SIZEALL);
	gCursorResize[WCAP_RESIZE_T]    = gCursorResize[WCAP_RESIZE_B]  = LoadCursor(NULL, IDC_SIZENS);
	gCursorResize[WCAP_RESIZE_L]    = gCursorResize[WCAP_RESIZE_R]  = LoadCursor(NULL, IDC_SIZEWE);
	gCursorResize[WCAP_RESIZE_TL]   = gCursorResize[WCAP_RESIZE_BR] = LoadCursor(NULL, IDC_SIZENWSE);
	gCursorResize[WCAP_RESIZE_TR]   = gCursorResize[WCAP_RESIZE_BL] = LoadCursor(NULL, IDC_SIZENESW);

	gFont = CreateFontW(-WCAP_UI_FONT_SIZE, 0, 0, 0, FW_NORMAL,
		FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, WCAP_UI_FONT);
	Assert(gFont);

	gFontBold = CreateFontW(-WCAP_UI_FONT_SIZE, 0, 0, 0, FW_BOLD,
		FALSE, FALSE, FALSE,DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, WCAP_UI_FONT);
	Assert(gFontBold);

	gIcon1 = LoadIconW(WindowClass.hInstance, MAKEINTRESOURCEW(1));
	gIcon2 = LoadIconW(WindowClass.hInstance, MAKEINTRESOURCEW(2));
	Assert(gIcon1 && gIcon2);

	WM_TASKBARCREATED = RegisterWindowMessageW(L"TaskbarCreated");
	Assert(WM_TASKBARCREATED);

	ATOM Atom = RegisterClassExW(&WindowClass);
	Assert(Atom);

	gWindow = CreateWindowExW(
		0, WindowClass.lpszClassName, WCAP_TITLE, WS_POPUP,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
		NULL, NULL, WindowClass.hInstance, NULL);
	if (!gWindow)
	{
		ExitProcess(0);
	}
	if (!EnableHotKeys())
	{
		MessageBoxW(NULL,
			TR(L"Cannot register Wcap Enhanced keyboard shortcuts.\nSome other application might already use shorcuts.\nPlease check & adjust the settings!",
			L"Не удалось зарегистрировать горячие клавиши Wcap Enhanced.\nВозможно, их уже использует другая программа.\nПроверьте и измените настройки!"),
			WCAP_TITLE, MB_ICONEXCLAMATION);
	}

	for (;;)
	{
		MSG Message;
		BOOL Result = GetMessageW(&Message, NULL, 0, 0);
		if (Result == 0)
		{
			ExitProcess(0);
		}
		Assert(Result > 0);

		TranslateMessage(&Message);
		DispatchMessageW(&Message);
	}
}
