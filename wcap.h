#pragma once

#define UNICODE
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_DEPRECATE

#include <initguid.h>
#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <intrin.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <wchar.h>

#define WCAP_TITLE L"Wcap Enhanced"
#define WCAP_URL   L"https://github.com/YarreYT/wcap-enhanced"

#if defined(WCAP_GIT_INFO)
#	define WCAP_CONFIG_TITLE "Wcap Enhanced, " __DATE__ " [" WCAP_GIT_INFO "]"
#else
#	define WCAP_CONFIG_TITLE "Wcap Enhanced, " __DATE__
#endif

#ifdef _DEBUG
#define Assert(Cond) do { if (!(Cond)) __debugbreak(); } while (0)
#else
#define Assert(Cond) (void)(Cond)
#endif
#define HR(hr) do { HRESULT _hr = (hr); Assert(SUCCEEDED(_hr)); } while (0)

// calculates ceil(X * Num / Den)
#define MUL_DIV_ROUND_UP(X, Num, Den) (((X) * (Num) - 1) / (Den) + 1)

// caclulates ceil(X / Y)
#define DIV_ROUND_UP(X, Y) ( ((X) + (Y) - 1) / (Y) )

// UI language, switched with flag button in settings dialog, saved in ini as Language=EN or Language=RU
#define LANG_EN 0
#define LANG_RU 1
static DWORD gLanguage = LANG_EN;

// picks text for current UI language, usable anywhere a LPCWSTR is expected
#define TR(English, Russian) (gLanguage == LANG_RU ? (Russian) : (English))

// MF works with 100nsec units
#define MF_UNITS_PER_SECOND 10000000ULL

#include <stdio.h>
#include <shlobj.h>
#include <knownfolders.h>
#define StrFormat(Buffer, ...) _snwprintf(Buffer, _countof(Buffer), __VA_ARGS__)

// simple append-only log next to exe (wcap.log), flushed on every line so it survives hangs/crashes.
// While a recording runs the lines go to its own file in the video logs folder (Log_SetRecording), wcap.log keeps everything else.
static SRWLOCK gLogLock = SRWLOCK_INIT;
static WCHAR gLogRecordingPath[MAX_PATH];   // empty when no recording is running

// LogFolder / PresentMonLogFolder in ini: where the log of a recording and the PresentMon files go. Empty = Documents\wcap, see below.
// When the folder cannot be used the default one is taken
static WCHAR gLogFolderOverride[MAX_PATH];
static BOOL gVideoLogOff;   // "Video Log Record" is unchecked: the lines of a recording are dropped
static WCHAR gPresentMonLogFolderOverride[MAX_PATH];

// default folders of the logs: Documents\wcap\Video Logs and Documents\wcap\PresentMon Logs, of the user who runs wcap.
// Documents is the system folder, wherever Windows keeps it
static void Wcap_DefaultLogFolder(WCHAR* Out, BOOL PresentMon)
{
	WCHAR Docs[MAX_PATH] = L"";
	PWSTR Known = NULL;
	if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Documents, KF_FLAG_DEFAULT, NULL, &Known)))
	{
		lstrcpynW(Docs, Known, MAX_PATH);
	}
	CoTaskMemFree(Known);

	_snwprintf(Out, MAX_PATH - 1, L"%ls\\wcap\\%ls", Docs, PresentMon ? L"PresentMon Logs" : L"Video Logs");
	Out[MAX_PATH - 1] = 0;
}

// BaseName is the name of the video file without extension. NULL ends the log of the recording, lines go to wcap.log again
static void Log_SetRecording(LPCWSTR BaseName);

static void Log(const WCHAR* Format, ...)
{
	static WCHAR Path[MAX_PATH];
	if (Path[0] == 0)
	{
		GetModuleFileNameW(NULL, Path, MAX_PATH);
		WCHAR* Dot = wcsrchr(Path, L'.');
		if (Dot) *Dot = 0;
		lstrcatW(Path, L".log");
	}

	SYSTEMTIME Time;
	GetLocalTime(&Time);

	WCHAR Text[1024];
	int Len = _snwprintf(Text, _countof(Text) - 3, L"%02u:%02u:%02u.%03u [%lu] ", Time.wHour, Time.wMinute, Time.wSecond, Time.wMilliseconds, GetCurrentThreadId());
	if (Len < 0) Len = 0;

	va_list Args;
	va_start(Args, Format);
	int Len2 = _vsnwprintf(Text + Len, _countof(Text) - 3 - Len, Format, Args);
	va_end(Args);
	if (Len2 < 0) Len2 = (int)_countof(Text) - 3 - Len; // truncated
	Len += Len2;
	Text[Len++] = L'\r';
	Text[Len++] = L'\n';

	char Utf8[3072];
	int Bytes = WideCharToMultiByte(CP_UTF8, 0, Text, Len, Utf8, sizeof(Utf8), NULL, NULL);

	WCHAR Target[MAX_PATH];
	AcquireSRWLockShared(&gLogLock);
	lstrcpynW(Target, gLogRecordingPath[0] ? gLogRecordingPath : Path, MAX_PATH);
	ReleaseSRWLockShared(&gLogLock);

	HANDLE File = CreateFileW(Target, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File != INVALID_HANDLE_VALUE)
	{
		DWORD Written;
		WriteFile(File, Utf8, Bytes, &Written, NULL);
		CloseHandle(File);
	}
}

void Log_SetRecording(LPCWSTR BaseName)
{
	WCHAR Path[MAX_PATH] = L"";
	if (BaseName != NULL && BaseName[0] != 0 && gVideoLogOff)
	{
		lstrcpyW(Path, L"NUL");   // no folder is created when the log is off
	}
	else if (BaseName != NULL && BaseName[0] != 0)
	{
		BOOL Custom = FALSE;
		if (gLogFolderOverride[0])
		{
			lstrcpynW(Path, gLogFolderOverride, MAX_PATH);
			SHCreateDirectoryExW(NULL, Path, NULL);
			DWORD Attr = GetFileAttributesW(Path);
			Custom = Attr != INVALID_FILE_ATTRIBUTES && (Attr & FILE_ATTRIBUTE_DIRECTORY);
		}
		if (!Custom)
		{
			Wcap_DefaultLogFolder(Path, FALSE);
			SHCreateDirectoryExW(NULL, Path, NULL);
		}
		lstrcatW(Path, L"\\");
		lstrcpynW(Path + lstrlenW(Path), BaseName, (int)(MAX_PATH - lstrlenW(Path) - 5));
		lstrcatW(Path, L".log");
	}

	AcquireSRWLockExclusive(&gLogLock);
	lstrcpynW(gLogRecordingPath, Path, MAX_PATH);
	ReleaseSRWLockExclusive(&gLogLock);
}
