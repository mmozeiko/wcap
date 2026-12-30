#pragma once

#include "wcap.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>

//
// "PresentMon Record": runs the PresentMon console application together with the recording and writes its CSV (frame times of the game) next to wcap.
//
// - PresentMon.exe is looked for in the "PresentMon" folder next to wcap.exe (any PresentMon*.exe), then next to wcap.exe itself
// - logs go to "Documents\wcap\PresentMon Logs" (see Wcap_DefaultLogFolder): <video name>.csv is the CSV, <video name>_console.txt is what PresentMon itself printed (errors)
// - PresentMon is started after the recording started and stopped (Ctrl+C, so the CSV is finished correctly) before the recording is closed.
//   Time in the CSV is counted from the start of PresentMon, the line "PresentMon: started" in wcap.log has the wall clock time of that moment
// - the process of the recorded window is measured; for monitor / region capture it is the process of the foreground window at the start,
//   when there is none (desktop) all processes are written to one CSV
// - PresentMon needs administrator rights or membership in the "Performance Log Users" group (ETW trace), PresentMon_CanTrace checks that
// - when PresentMon.exe is missing PresentMon_Offer asks: download it (latest release from GitHub, in a background thread), open the download page, or cancel
//

#define PRESENTMON_RELEASES_URL L"https://github.com/GameTechDev/PresentMon/releases"
#define PRESENTMON_API_URL      L"https://api.github.com/repos/GameTechDev/PresentMon/releases/latest"

typedef struct
{
	HANDLE Process;       // NULL when not running
	DWORD Pid;            // process id of PresentMon itself
	WCHAR Csv[MAX_PATH];
	WCHAR Console[MAX_PATH];
}
PresentMon;

// folder "PresentMon" next to wcap.exe
static void PresentMon_Folder(WCHAR* Out);
static BOOL PresentMon_FindExe(WCHAR* Path);
static BOOL PresentMon_CanTrace(void);
static DWORD PresentMon_TargetPid(HWND Window);

// BaseName is the name of the video file without extension, TargetPid 0 means all processes
static BOOL PresentMon_Start(PresentMon* Pm, LPCWSTR BaseName, DWORD TargetPid);

// FALSE when PresentMon had already ended by itself before the stop (see the console txt file)
static BOOL PresentMon_Stop(PresentMon* Pm);

// PresentMon.exe was not found: asks what to do (download, open the page, nothing); returns FALSE when the person cancelled. The caller leaves the option off in every case
static BOOL PresentMon_Offer(HWND Owner);

//
// implementation
//

void PresentMon_Folder(WCHAR* Out)
{
	GetModuleFileNameW(NULL, Out, MAX_PATH);
	PathRemoveFileSpecW(Out);
	PathAppendW(Out, L"PresentMon");
}

static BOOL PresentMon__Exists(LPCWSTR Path)
{
	DWORD Attr = GetFileAttributesW(Path);
	return Attr != INVALID_FILE_ATTRIBUTES && !(Attr & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL PresentMon__FindIn(LPCWSTR Folder, WCHAR* Path)
{
	WCHAR Exact[MAX_PATH];
	lstrcpynW(Exact, Folder, MAX_PATH);
	PathAppendW(Exact, L"PresentMon.exe");
	if (PresentMon__Exists(Exact))
	{
		lstrcpynW(Path, Exact, MAX_PATH);
		return TRUE;
	}

	WCHAR Pattern[MAX_PATH];
	lstrcpynW(Pattern, Folder, MAX_PATH);
	PathAppendW(Pattern, L"PresentMon*.exe");
	WIN32_FIND_DATAW Find;
	HANDLE Handle = FindFirstFileW(Pattern, &Find);
	if (Handle == INVALID_HANDLE_VALUE)
	{
		return FALSE;
	}
	BOOL Found = FALSE;
	do
	{
		if (!(Find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
		{
			lstrcpynW(Path, Folder, MAX_PATH);
			PathAppendW(Path, Find.cFileName);
			Found = TRUE;
			break;
		}
	}
	while (FindNextFileW(Handle, &Find));
	FindClose(Handle);
	return Found;
}

BOOL PresentMon_FindExe(WCHAR* Path)
{
	WCHAR Dummy[MAX_PATH];
	if (Path == NULL) Path = Dummy;

	WCHAR Folder[MAX_PATH];
	PresentMon_Folder(Folder);
	if (PresentMon__FindIn(Folder, Path))
	{
		return TRUE;
	}
	GetModuleFileNameW(NULL, Folder, MAX_PATH);
	PathRemoveFileSpecW(Folder);
	return PresentMon__FindIn(Folder, Path);
}

BOOL PresentMon_CanTrace(void)
{
	HANDLE Token;
	if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
	{
		TOKEN_ELEVATION Elevation;
		DWORD Size;
		BOOL Elevated = GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size) && Elevation.TokenIsElevated;
		CloseHandle(Token);
		if (Elevated)
		{
			return TRUE;
		}
	}

	BYTE Sid[SECURITY_MAX_SID_SIZE];
	DWORD SidSize = sizeof(Sid);
	BOOL Member = FALSE;
	if (CreateWellKnownSid(WinBuiltinPerfLoggingUsersSid, NULL, Sid, &SidSize) && CheckTokenMembership(NULL, Sid, &Member) && Member)
	{
		return TRUE;
	}
	return FALSE;
}

DWORD PresentMon_TargetPid(HWND Window)
{
	HWND W = Window ? Window : GetForegroundWindow();
	if (W == NULL)
	{
		return 0;
	}
	WCHAR Class[64] = L"";
	GetClassNameW(W, Class, _countof(Class));
	if (wcscmp(Class, L"Progman") == 0 || wcscmp(Class, L"WorkerW") == 0 || wcscmp(Class, L"Shell_TrayWnd") == 0)
	{
		return 0;
	}
	DWORD Pid = 0;
	GetWindowThreadProcessId(W, &Pid);
	return Pid == GetCurrentProcessId() ? 0 : Pid;
}

BOOL PresentMon_Start(PresentMon* Pm, LPCWSTR BaseName, DWORD TargetPid)
{
	Pm->Process = NULL;
	Pm->Pid = 0;

	WCHAR Exe[MAX_PATH];
	if (!PresentMon_FindExe(Exe))
	{
		Log(L"PresentMon: PresentMon.exe not found");
		return FALSE;
	}

	WCHAR Logs[MAX_PATH];
	if (gPresentMonLogFolderOverride[0])
	{
		lstrcpynW(Logs, gPresentMonLogFolderOverride, MAX_PATH);
	}
	else
	{
		Wcap_DefaultLogFolder(Logs, TRUE);
	}
	int Error = SHCreateDirectoryExW(NULL, Logs, NULL);
	if (Error != ERROR_SUCCESS && Error != ERROR_FILE_EXISTS && Error != ERROR_ALREADY_EXISTS)
	{
		Log(L"PresentMon: cannot create folder %ls (error %d)", Logs, Error);
		return FALSE;
	}

	StrFormat(Pm->Csv, L"%ls\\%ls.csv", Logs, BaseName);
	StrFormat(Pm->Console, L"%ls\\%ls_console.txt", Logs, BaseName);

	WCHAR Command[2048];
	if (TargetPid != 0)
	{
		StrFormat(Command, L"\"%ls\" --process_id %lu --output_file \"%ls\" --no_console_stats --terminate_on_proc_exit --stop_existing_session --session_name wcap_presentmon", Exe, (unsigned long)TargetPid, Pm->Csv);
	}
	else
	{
		StrFormat(Command, L"\"%ls\" --output_file \"%ls\" --no_console_stats --stop_existing_session --session_name wcap_presentmon", Exe, Pm->Csv);
	}
	Command[_countof(Command) - 1] = 0;

	// what PresentMon prints goes to a file, so a failure (no rights, unknown option) can be read afterwards
	SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
	HANDLE Out = CreateFileW(Pm->Console, GENERIC_WRITE, FILE_SHARE_READ, &Security, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

	// hidden console: Ctrl+C can be sent to it later, which is how PresentMon is asked to finish the CSV
	STARTUPINFOW Startup = { .cb = sizeof(Startup) };
	Startup.dwFlags = STARTF_USESHOWWINDOW;
	Startup.wShowWindow = SW_HIDE;
	if (Out != INVALID_HANDLE_VALUE)
	{
		Startup.dwFlags |= STARTF_USESTDHANDLES;
		Startup.hStdOutput = Out;
		Startup.hStdError = Out;
		Startup.hStdInput = NULL;
	}

	WCHAR Directory[MAX_PATH];
	lstrcpynW(Directory, Exe, MAX_PATH);
	PathRemoveFileSpecW(Directory);

	PROCESS_INFORMATION Info;
	BOOL Ok = CreateProcessW(Exe, Command, NULL, NULL, Out != INVALID_HANDLE_VALUE, CREATE_NEW_CONSOLE, NULL, Directory, &Startup, &Info);
	DWORD LastError = GetLastError();
	if (Out != INVALID_HANDLE_VALUE)
	{
		CloseHandle(Out);
	}
	if (!Ok)
	{
		Log(L"PresentMon: cannot start %ls (error %lu)", Exe, (unsigned long)LastError);
		return FALSE;
	}
	CloseHandle(Info.hThread);

	Pm->Process = Info.hProcess;
	Pm->Pid = Info.dwProcessId;

	SYSTEMTIME Time;
	GetLocalTime(&Time);
	Log(L"PresentMon: started at %02u:%02u:%02u.%03u, pid=%lu, target pid=%lu, csv=%ls", Time.wHour, Time.wMinute, Time.wSecond, Time.wMilliseconds,
		(unsigned long)Pm->Pid, (unsigned long)TargetPid, Pm->Csv);
	return TRUE;
}

BOOL PresentMon_Stop(PresentMon* Pm)
{
	if (Pm->Process == NULL)
	{
		return TRUE;
	}

	BOOL Normal = TRUE;
	DWORD Code = STILL_ACTIVE;
	GetExitCodeProcess(Pm->Process, &Code);
	if (Code != STILL_ACTIVE)
	{
		// it ended by itself: no rights, wrong option, or the recorded program was closed (that one is fine and has exit code 0)
		Log(L"PresentMon: already ended before stop, exit code %lu, see %ls", (unsigned long)Code, Pm->Console);
		Normal = Code == 0;
	}
	else
	{
		// ask for a normal finish with Ctrl+C on its hidden console
		FreeConsole();
		if (AttachConsole(Pm->Pid))
		{
			SetConsoleCtrlHandler(NULL, TRUE);   // this process ignores the event, only PresentMon reacts
			GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
			WaitForSingleObject(Pm->Process, 4000);
			FreeConsole();
			SetConsoleCtrlHandler(NULL, FALSE);
		}
		if (WaitForSingleObject(Pm->Process, 0) == WAIT_TIMEOUT)
		{
			Log(L"PresentMon: did not stop on Ctrl+C, terminating it (the CSV may be cut)");
			TerminateProcess(Pm->Process, 1);
			WaitForSingleObject(Pm->Process, 2000);
		}
		GetExitCodeProcess(Pm->Process, &Code);
		Log(L"PresentMon: stopped, exit code %lu, csv=%ls", (unsigned long)Code, Pm->Csv);
	}
	CloseHandle(Pm->Process);
	Pm->Process = NULL;
	return Normal;
}

// ---- download ----

static BOOL PresentMon__ContainsI(const char* Text, const char* Part)
{
	const size_t Len = strlen(Part);
	for (; *Text; Text++)
	{
		if (_strnicmp(Text, Part, Len) == 0)
		{
			return TRUE;
		}
	}
	return FALSE;
}

// takes the console application (PresentMon-x.y.z-x64.exe) from the release json, not the installer (.msi)
static BOOL PresentMon__PickAsset(const char* Json, char* Url, size_t Size)
{
	const char* Key = "\"browser_download_url\"";
	for (const char* p = strstr(Json, Key); p; p = strstr(p + 1, Key))
	{
		const char* Start = strchr(p + strlen(Key), '"');
		if (Start == NULL) break;
		Start++;
		const char* End = strchr(Start, '"');
		if (End == NULL) break;

		size_t Len = (size_t)(End - Start);
		if (Len == 0 || Len >= Size) continue;
		memcpy(Url, Start, Len);
		Url[Len] = 0;

		const char* Name = strrchr(Url, '/');
		Name = Name ? Name + 1 : Url;
		if (_strnicmp(Name, "PresentMon", 10) == 0 && PresentMon__ContainsI(Name, "x64") && Len > 4 && _stricmp(Url + Len - 4, ".exe") == 0 &&
			!PresentMon__ContainsI(Name, "setup") && !PresentMon__ContainsI(Name, "install") && !PresentMon__ContainsI(Name, "service"))
		{
			return TRUE;
		}
	}
	return FALSE;
}

static char* PresentMon__ReadFile(LPCWSTR Path)
{
	HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE) return NULL;
	LARGE_INTEGER Size;
	char* Data = NULL;
	if (GetFileSizeEx(File, &Size) && Size.QuadPart > 0 && Size.QuadPart < 4 * 1024 * 1024)
	{
		Data = (char*)HeapAlloc(GetProcessHeap(), 0, (size_t)Size.QuadPart + 1);
		DWORD Read = 0;
		if (Data && (!ReadFile(File, Data, (DWORD)Size.QuadPart, &Read, NULL) || Read != (DWORD)Size.QuadPart))
		{
			HeapFree(GetProcessHeap(), 0, Data);
			Data = NULL;
		}
		else if (Data)
		{
			Data[Size.QuadPart] = 0;
		}
	}
	CloseHandle(File);
	return Data;
}

// urlmon is loaded at the time of the download: no extra header or library for the build, and wcap starts as before when it is missing
typedef HRESULT (WINAPI *PresentMon__UrlDownloadFn)(void* Caller, LPCWSTR Url, LPCWSTR File, DWORD Reserved, void* Callback);

static BOOL PresentMon__Download(LPCWSTR Url, LPCWSTR File)
{
	HMODULE Module = LoadLibraryW(L"urlmon.dll");
	if (Module == NULL)
	{
		return FALSE;
	}
	PresentMon__UrlDownloadFn Download = (PresentMon__UrlDownloadFn)(void*)GetProcAddress(Module, "URLDownloadToFileW");
	BOOL Ok = Download != NULL && SUCCEEDED(Download(NULL, Url, File, 0, NULL));
	FreeLibrary(Module);
	return Ok;
}

static volatile LONG gPresentMonDownloading;

static void PresentMon__Failed(LPCWSTR Reason)
{
	WCHAR Text[512];
	StrFormat(Text, TR(L"PresentMon could not be downloaded automatically (%ls).\n\nOpen the download page in the browser? Put PresentMon-x.y.z-x64.exe into the \"PresentMon\" folder next to wcap.exe.",
		L"Не удалось скачать PresentMon автоматически (%ls).\n\nОткрыть страницу загрузки в браузере? Положите PresentMon-x.y.z-x64.exe в папку \"PresentMon\" рядом с wcap.exe."), Reason);
	Text[_countof(Text) - 1] = 0;
	if (MessageBoxW(NULL, Text, L"wcap", MB_YESNO | MB_ICONWARNING | MB_TOPMOST) == IDYES)
	{
		ShellExecuteW(NULL, L"open", PRESENTMON_RELEASES_URL, NULL, NULL, SW_SHOWNORMAL);
	}
}

static DWORD WINAPI PresentMon__DownloadThread(LPVOID Param)
{
	(void)Param;

	WCHAR Folder[MAX_PATH];
	PresentMon_Folder(Folder);
	SHCreateDirectoryExW(NULL, Folder, NULL);

	WCHAR Json[MAX_PATH], Part[MAX_PATH], Target[MAX_PATH];
	StrFormat(Json, L"%ls\\latest.json.tmp", Folder);
	StrFormat(Part, L"%ls\\PresentMon.exe.part", Folder);
	StrFormat(Target, L"%ls\\PresentMon.exe", Folder);
	DeleteFileW(Json);
	DeleteFileW(Part);

	// the query only makes the address unique, so an old answer from the cache is not used
	WCHAR Api[256];
	StrFormat(Api, L"%ls?wcap=%llu", PRESENTMON_API_URL, (unsigned long long)GetTickCount64());
	Api[_countof(Api) - 1] = 0;

	char Url[1024];
	BOOL Ok = FALSE;
	if (!PresentMon__Download(Api, Json))
	{
		PresentMon__Failed(TR(L"GitHub is not reachable", L"GitHub недоступен"));
	}
	else
	{
		char* Text = PresentMon__ReadFile(Json);
		BOOL Picked = Text && PresentMon__PickAsset(Text, Url, sizeof(Url));
		if (Text) HeapFree(GetProcessHeap(), 0, Text);
		if (!Picked)
		{
			PresentMon__Failed(TR(L"console application not found in the latest release", L"в последнем релизе нет консольной версии"));
		}
		else
		{
			WCHAR UrlW[1024];
			MultiByteToWideChar(CP_UTF8, 0, Url, -1, UrlW, _countof(UrlW));
			Log(L"PresentMon: downloading %ls", UrlW);
			if (!PresentMon__Download(UrlW, Part))
			{
				PresentMon__Failed(TR(L"download failed", L"ошибка загрузки"));
			}
			else
			{
				// a real exe: "MZ" at the start and not tiny
				BYTE Head[2] = { 0, 0 };
				DWORD Read = 0;
				LARGE_INTEGER Size = { 0 };
				HANDLE File = CreateFileW(Part, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
				if (File != INVALID_HANDLE_VALUE)
				{
					ReadFile(File, Head, 2, &Read, NULL);
					GetFileSizeEx(File, &Size);
					CloseHandle(File);
				}
				if (Read == 2 && Head[0] == 'M' && Head[1] == 'Z' && Size.QuadPart > 100 * 1024 && MoveFileExW(Part, Target, MOVEFILE_REPLACE_EXISTING))
				{
					Ok = TRUE;
					Log(L"PresentMon: downloaded to %ls (%lld bytes)", Target, (long long)Size.QuadPart);
					MessageBoxW(NULL, TR(L"PresentMon downloaded. Tick \"PresentMon Record\" in settings again, then it will start together with every recording.\n\nIt needs wcap run as administrator (or your user in the \"Performance Log Users\" group).",
						L"PresentMon скачан. Отметьте \"Запись PresentMon\" в настройках ещё раз, и он будет запускаться вместе с каждой записью.\n\nНужен запуск wcap от администратора (или пользователь в группе \"Пользователи журнала производительности\")."),
						L"wcap", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
				}
				else
				{
					PresentMon__Failed(TR(L"the downloaded file is not a valid program", L"скачанный файл не является программой"));
				}
			}
		}
	}
	(void)Ok;
	DeleteFileW(Json);
	DeleteFileW(Part);
	InterlockedExchange(&gPresentMonDownloading, 0);
	return 0;
}

// FALSE for the installed version: Program Files is read-only for wcap, a download there would fail
static BOOL PresentMon__CanWrite(void)
{
	WCHAR Path[MAX_PATH];
	GetModuleFileNameW(NULL, Path, MAX_PATH);
	PathRemoveFileSpecW(Path);
	PathAppendW(Path, L"write_test.tmp");
	HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if (File == INVALID_HANDLE_VALUE) return FALSE;
	CloseHandle(File);
	return TRUE;
}

// installed version: the download runs in an elevated PowerShell, which writes straight into Program Files,
// so the exe never lies in a folder that ordinary programs can change
static DWORD WINAPI PresentMon__ElevatedThread(LPVOID Param)
{
	(void)Param;
	HRESULT Com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

	WCHAR Folder[MAX_PATH], Exe[MAX_PATH], Shell[MAX_PATH];
	PresentMon_Folder(Folder);
	GetSystemDirectoryW(Shell, MAX_PATH);
	PathAppendW(Shell, L"WindowsPowerShell\\v1.0\\powershell.exe");

	WCHAR Args[2048];
	StrFormat(Args, L"-NoProfile -Command \"$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; "
		L"[Net.ServicePointManager]::SecurityProtocol='Tls12'; "
		L"$a=(Invoke-RestMethod -UseBasicParsing '%ls').assets | Where-Object { $_.name -match '^PresentMon-[0-9.]+-x64[.]exe$' } | Select-Object -First 1; "
		L"if (-not $a) { exit 2 }; $d='%ls'; New-Item -ItemType Directory -Force $d | Out-Null; "
		L"Invoke-WebRequest -UseBasicParsing $a.browser_download_url -OutFile ($d+'\\PresentMon.part'); "
		L"Move-Item -Force ($d+'\\PresentMon.part') ($d+'\\PresentMon.exe')\"", PRESENTMON_API_URL, Folder);
	Args[_countof(Args) - 1] = 0;

	SHELLEXECUTEINFOW Info = { .cbSize = sizeof(Info) };
	Info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
	Info.lpVerb = L"runas";
	Info.lpFile = Shell;
	Info.lpParameters = Args;
	Info.nShow = SW_HIDE;

	// no message when the person answered "No" to the administrator prompt
	BOOL Started = ShellExecuteExW(&Info) && Info.hProcess;
	if (Started)
	{
		DWORD Code = 1;
		WaitForSingleObject(Info.hProcess, INFINITE);
		GetExitCodeProcess(Info.hProcess, &Code);
		CloseHandle(Info.hProcess);
		Log(L"PresentMon: elevated download ended, exit code %lu", (unsigned long)Code);
		if (Code == 0 && PresentMon_FindExe(Exe))
		{
			MessageBoxW(NULL, TR(L"PresentMon is installed. Tick \"PresentMon Record\" in settings again.", L"PresentMon установлен. Отметьте \"Запись PresentMon\" в настройках ещё раз."),
				L"wcap", MB_OK | MB_ICONINFORMATION | MB_TOPMOST);
		}
		else
		{
			PresentMon__Failed(TR(L"download failed", L"ошибка загрузки"));
		}
	}

	if (SUCCEEDED(Com)) CoUninitialize();
	InterlockedExchange(&gPresentMonDownloading, 0);
	return 0;
}

BOOL PresentMon_Offer(HWND Owner)
{
	if (gPresentMonDownloading)
	{
		MessageBoxW(Owner, TR(L"PresentMon is being downloaded, wait for the message.", L"PresentMon скачивается, дождитесь сообщения."), L"wcap", MB_OK | MB_ICONINFORMATION);
		return TRUE;
	}

	if (!PresentMon__CanWrite())
	{
		int Install = MessageBoxW(Owner,
			TR(L"PresentMon is not installed. It is optional.\n\nDownload and install it now from GitHub (github.com/GameTechDev/PresentMon)? Windows will ask for administrator rights.",
				L"PresentMon не установлен. Он нужен не всем.\n\nСкачать и установить его сейчас с GitHub (github.com/GameTechDev/PresentMon)? Windows запросит права администратора."),
			L"wcap - PresentMon", MB_YESNO | MB_ICONQUESTION);
		if (Install != IDYES) return FALSE;
		if (InterlockedCompareExchange(&gPresentMonDownloading, 1, 0) == 0)
		{
			HANDLE Thread = CreateThread(NULL, 0, PresentMon__ElevatedThread, NULL, 0, NULL);
			if (Thread) CloseHandle(Thread);
			else InterlockedExchange(&gPresentMonDownloading, 0);
		}
		return TRUE;
	}

	int Answer = MessageBoxW(Owner,
		TR(L"PresentMon.exe was not found in the \"PresentMon\" folder next to wcap.\n\n"
			L"Yes: download the latest release from GitHub (github.com/GameTechDev/PresentMon) automatically\n"
			L"No: open the download page in the browser\n"
			L"Cancel: do nothing",
			L"PresentMon.exe не найден в папке \"PresentMon\" рядом с wcap.\n\n"
			L"Да: скачать последний релиз с GitHub (github.com/GameTechDev/PresentMon) автоматически\n"
			L"Нет: открыть страницу загрузки в браузере\n"
			L"Отмена: ничего не делать"),
		L"wcap - PresentMon", MB_YESNOCANCEL | MB_ICONQUESTION);

	if (Answer == IDYES)
	{
		if (InterlockedCompareExchange(&gPresentMonDownloading, 1, 0) == 0)
		{
			HANDLE Thread = CreateThread(NULL, 0, PresentMon__DownloadThread, NULL, 0, NULL);
			if (Thread)
			{
				CloseHandle(Thread);
			}
			else
			{
				InterlockedExchange(&gPresentMonDownloading, 0);
				PresentMon__Failed(L"thread");
			}
		}
		return TRUE;
	}
	if (Answer == IDNO)
	{
		ShellExecuteW(NULL, L"open", PRESENTMON_RELEASES_URL, NULL, NULL, SW_SHOWNORMAL);
		return TRUE;
	}
	return FALSE;
}
