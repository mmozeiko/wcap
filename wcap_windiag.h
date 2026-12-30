#pragma once
// TEMPORARY diagnostics: what window is in front during a recording, and where the timer and the border are.
// Checked twice a second, a line is written to the recording log only when something changed.
#include <dwmapi.h>
#include <shellapi.h>
#pragma comment (lib, "dwmapi")
#pragma comment (lib, "shell32")
#pragma comment (lib, "user32")

#define WCAP_WINDIAG_TIMER 77

#include <psapi.h>
#pragma comment (lib, "advapi32")

// window band (undocumented), client size, DWM frame, capture affinity, transparency
static void WinDiag_Deep(HWND Window, WCHAR* Out, int Count)
{
	typedef BOOL (WINAPI* BandFn)(HWND, DWORD*);
	BandFn GetBand = (BandFn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetWindowBand");
	DWORD Band = 0, Affinity = 0, Flags = 0;
	if (GetBand) GetBand(Window, &Band);
	GetWindowDisplayAffinity(Window, &Affinity);
	COLORREF Key = 0;
	BYTE Alpha = 0;
	int Layered = GetLayeredWindowAttributes(Window, &Key, &Alpha, &Flags) != 0;
	RECT Client = { 0 }, Frame = { 0 };
	GetClientRect(Window, &Client);
	DwmGetWindowAttribute(Window, DWMWA_EXTENDED_FRAME_BOUNDS, &Frame, sizeof(Frame));
	_snwprintf(Out, Count, L"band=%u client=%dx%d frame=(%d,%d)-(%d,%d) affinity=%u layered=%d alpha=%u flags=%u owner=%d",
		(unsigned)Band, (int)Client.right, (int)Client.bottom, (int)Frame.left, (int)Frame.top, (int)Frame.right, (int)Frame.bottom,
		(unsigned)Affinity, Layered, (unsigned)Alpha, (unsigned)Flags, GetWindow(Window, GW_OWNER) != NULL);
	Out[Count - 1] = 0;
}

// graphics and overlay DLLs loaded in the front process, and its Windows compatibility flags
static void WinDiag_Process(HWND Window, WCHAR* Modules, WCHAR* Compat, int Count)
{
	DWORD Pid = 0;
	GetWindowThreadProcessId(Window, &Pid);
	int Length = _snwprintf(Modules, Count, L"modules:");
	_snwprintf(Compat, Count, L"compat: none");
	HANDLE Process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, Pid);
	if (!Process)
	{
		_snwprintf(Modules, Count, L"modules: no access");
		return;
	}
	static const WCHAR* Keys[] = { L"d3d", L"dxgi", L"ddraw", L"opengl", L"vulkan", L"overlay", L"rtss", L"wcap", L"reshade", L"specialk", L"nvspcap", L"discord" };
	HMODULE List[512];
	DWORD Needed = 0;
	if (EnumProcessModulesEx(Process, List, sizeof(List), &Needed, LIST_MODULES_ALL))
	{
		for (DWORD i = 0; i < Needed / sizeof(HMODULE) && i < 512; i++)
		{
			WCHAR Name[64] = L"", Lower[64];
			if (!GetModuleBaseNameW(Process, List[i], Name, 64)) continue;
			wcscpy(Lower, Name);
			CharLowerW(Lower);
			for (int k = 0; k < (int)(sizeof(Keys) / sizeof(Keys[0])); k++)
			{
				if (!wcsstr(Lower, Keys[k])) continue;
				int Add = _snwprintf(Modules + Length, Count - 1 - Length, L" %ls", Name);
				if (Add > 0) Length += Add;
				break;
			}
		}
	}
	WCHAR Path[MAX_PATH] = L"";
	DWORD Size = MAX_PATH;
	if (QueryFullProcessImageNameW(Process, 0, Path, &Size))
	{
		static const HKEY Roots[] = { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE };
		for (int r = 0; r < 2; r++)
		{
			WCHAR Value[200] = L"";
			DWORD Bytes = sizeof(Value);
			if (RegGetValueW(Roots[r], L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers", Path, RRF_RT_REG_SZ, NULL, Value, &Bytes) == ERROR_SUCCESS)
			{
				_snwprintf(Compat, Count, L"compat (%ls): %ls", r ? L"HKLM" : L"HKCU", Value);
			}
		}
	}
	Modules[Count - 1] = 0;
	Compat[Count - 1] = 0;
	CloseHandle(Process);
}

static void WinDiag_Describe(HWND Window, WCHAR* Out, int Count)
{
	WCHAR Class[64] = L"", Path[MAX_PATH] = L"?";
	GetClassNameW(Window, Class, 64);
	DWORD Pid = 0, Size = MAX_PATH;
	GetWindowThreadProcessId(Window, &Pid);
	HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
	if (Process)
	{
		QueryFullProcessImageNameW(Process, 0, Path, &Size);
		CloseHandle(Process);
	}
	const WCHAR* Name = wcsrchr(Path, L'\\');
	RECT R = { 0 };
	GetWindowRect(Window, &R);
	int Cloaked = 0;
	DwmGetWindowAttribute(Window, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked));
	_snwprintf(Out, Count, L"%ls [%ls] (%d,%d)-(%d,%d) style=%08X ex=%08X visible=%d cloaked=%d",
		Name ? Name + 1 : Path, Class, (int)R.left, (int)R.top, (int)R.right, (int)R.bottom,
		(unsigned)GetWindowLongW(Window, GWL_STYLE), (unsigned)GetWindowLongW(Window, GWL_EXSTYLE), IsWindowVisible(Window) != 0, Cloaked);
	Out[Count - 1] = 0;
}

// Is A higher than B in the window order
static int WinDiag_Above(HWND A, HWND B)
{
	for (HWND W = GetWindow(B, GW_HWNDPREV); W; W = GetWindow(W, GW_HWNDPREV)) if (W == A) return 1;
	return 0;
}

static VOID CALLBACK WinDiag_Tick(HWND Unused1, UINT Unused2, UINT_PTR Unused3, DWORD Unused4)
{
	static WCHAR Last[9][600];
	WCHAR Now[9][600] = { 0 }, Text[500];
	HWND Front = GetForegroundWindow();
	if (!Front) return;

	QUERY_USER_NOTIFICATION_STATE State = 0;
	SHQueryUserNotificationState(&State); // 3 = exclusive Direct3D fullscreen, 2 = busy (borderless fullscreen), 5 = normal
	MONITORINFOEXW Info = { .cbSize = sizeof(Info) };
	DEVMODEW Mode = { .dmSize = sizeof(Mode) };
	GetMonitorInfoW(MonitorFromWindow(Front, MONITOR_DEFAULTTONEAREST), (MONITORINFO*)&Info);
	EnumDisplaySettingsW(Info.szDevice, ENUM_CURRENT_SETTINGS, &Mode);
	WinDiag_Describe(Front, Text, 500);
	_snwprintf(Now[0], 599, L"front: %ls | state=%d | %ls %ux%u@%u", Text, (int)State, Info.szDevice,
		(unsigned)Mode.dmPelsWidth, (unsigned)Mode.dmPelsHeight, (unsigned)Mode.dmDisplayFrequency);

	static const WCHAR* Ours[] = { L"wcap_timer_window", L"wcap_border_window" };
	for (int i = 0; i < 2; i++)
	{
		HWND W = FindWindowW(Ours[i], NULL);
		if (!W) { _snwprintf(Now[1 + i], 599, L"%ls: no such window", Ours[i]); continue; }
		WinDiag_Describe(W, Text, 500);
		_snwprintf(Now[1 + i], 599, L"%ls | above the front window=%d", Text, WinDiag_Above(W, Front));
	}

	// visible windows higher than the front one that cover some of it
	RECT FrontRect, Part;
	GetWindowRect(Front, &FrontRect);
	int Length = _snwprintf(Now[3], 599, L"higher than front:"), Found = 0;
	for (HWND W = GetWindow(Front, GW_HWNDPREV); W && Found < 6 && Length > 0 && Length < 500; W = GetWindow(W, GW_HWNDPREV))
	{
		RECT R;
		if (!IsWindowVisible(W) || !GetWindowRect(W, &R) || !IntersectRect(&Part, &R, &FrontRect)) continue;
		WCHAR Class[48] = L"";
		GetClassNameW(W, Class, 48);
		int Add = _snwprintf(Now[3] + Length, 599 - Length, L" [%ls %dx%d]", Class, (int)(R.right - R.left), (int)(R.bottom - R.top));
		if (Add < 0) break;
		Length += Add; Found++;
	}

	WinDiag_Deep(Front, Text, 500);
	_snwprintf(Now[4], 599, L"deep front: %ls", Text);
	for (int i = 0; i < 2; i++)
	{
		HWND W = FindWindowW(Ours[i], NULL);
		if (!W) continue;
		WinDiag_Deep(W, Text, 500);
		_snwprintf(Now[5 + i], 599, L"deep %ls: %ls", Ours[i], Text);
	}
	WinDiag_Process(Front, Now[7], Now[8], 599);

	for (int i = 0; i < 9; i++)
	{
		if (wcscmp(Now[i], Last[i]) == 0) continue;
		wcscpy(Last[i], Now[i]);
		Log(L"WinDiag: %ls", Now[i]);
	}
}
