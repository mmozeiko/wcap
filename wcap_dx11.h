#pragma once
// In-game timer: consent, on/off switch, allowed and recent programs, and their controls in the Overlay window.
// Included by wcap_config.h after Config__OvControl (needs TR, WCAP_TITLE and Config__OvControl)

#define DX11_STATE   L"wcap_dx11_state.txt"    // 'y' = accepted and on, 'n' = accepted and off, no file = not accepted yet
#define DX11_ALLOWED L"wcap_dx11_allowed.txt"  // UTF-8, one "name.exe" or "folder\\name.exe" per line; no other program gets the timer
#define DX11_RECENT  L"wcap_dx11_recent.txt"   // programs that were recorded, newest first
#define DX11_TEXT    16384

#define ID_OV_DX_ENABLE 9120
#define ID_OV_DX_LIST   9121
#define ID_OV_DX_ADD    9122
#define ID_OV_DX_BROWSE 9123
#define ID_OV_DX_REMOVE 9124

static void Dx11_File(LPCWSTR File, WCHAR* Path, DWORD Count)
{
	DWORD n = GetModuleFileNameW(NULL, Path, Count);
	while (n && Path[n - 1] != L'\\') n--;
	_snwprintf(Path + n, Count - n, L"%ls", File);
	Path[Count - 1] = 0;
}

static DWORD Dx11_Read(LPCWSTR Name, char* Text, DWORD Size)
{
	WCHAR Path[MAX_PATH + 64];
	Dx11_File(Name, Path, _countof(Path));
	DWORD Read = 0;
	HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (File != INVALID_HANDLE_VALUE)
	{
		if (!ReadFile(File, Text, Size - 1, &Read, NULL)) Read = 0;
		CloseHandle(File);
	}
	Text[Read] = 0;
	return Read;
}

static void Dx11_Write(LPCWSTR Name, const char* Text, DWORD Size)
{
	WCHAR Path[MAX_PATH + 64];
	Dx11_File(Name, Path, _countof(Path));
	HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (File != INVALID_HANDLE_VALUE)
	{
		DWORD Done;
		WriteFile(File, Text, Size, &Done, NULL);
		CloseHandle(File);
	}
}

static char Dx11_State(void)
{
	char Text[4];
	return Dx11_Read(DX11_STATE, Text, sizeof(Text)) ? Text[0] : 0;
}

// takes the next name of a list file, skips empty lines and comments
static BOOL Dx11_Next(const char** At, WCHAR* Name, int Count)
{
	const char* p = *At;
	if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
	while (*p)
	{
		const char* Start = p;
		while (*p && *p != '\n') p++;
		const char* End = p;
		if (*p) p++;
		while (End > Start && (End[-1] == '\r' || End[-1] == ' ' || End[-1] == '\t')) End--;
		if (End == Start || *Start == '#') continue;
		int n = MultiByteToWideChar(CP_UTF8, 0, Start, (int)(End - Start), Name, Count - 1);
		if (n <= 0) continue;
		Name[n] = 0;
		*At = p;
		return TRUE;
	}
	*At = p;
	return FALSE;
}

static DWORD Dx11_Append(char* Text, DWORD Used, LPCWSTR Name)
{
	int n = WideCharToMultiByte(CP_UTF8, 0, Name, -1, Text + Used, (int)(DX11_TEXT - Used - 2), NULL, NULL);
	if (n <= 1) return Used;
	Used += (DWORD)n - 1;
	Text[Used++] = '\r';
	Text[Used++] = '\n';
	return Used;
}

// only programs of this list get the timer inside the game; a line with a backslash must match the end of the full path
static BOOL Dx11_Allowed(LPCWSTR Exe)
{
	static char Text[DX11_TEXT];
	Dx11_Read(DX11_ALLOWED, Text, sizeof(Text));
	int Length = lstrlenW(Exe);
	const WCHAR* Name = Exe + Length;
	while (Name > Exe && Name[-1] != L'\\') Name--;
	const char* At = Text;
	WCHAR Entry[MAX_PATH];
	while (Dx11_Next(&At, Entry, MAX_PATH))
	{
		int Count = lstrlenW(Entry);
		if (!wcschr(Entry, L'\\'))
		{
			if (lstrcmpiW(Entry, Name) == 0) return TRUE;
		}
		else if (Count < Length && Exe[Length - Count - 1] == L'\\' && lstrcmpiW(Entry, Exe + Length - Count) == 0) return TRUE;
	}
	return FALSE;
}

static void Dx11_Remember(LPCWSTR Name)
{
	static char Old[DX11_TEXT], New[DX11_TEXT];
	Dx11_Read(DX11_RECENT, Old, sizeof(Old));
	DWORD Used = Dx11_Append(New, 0, Name);
	const char* At = Old;
	WCHAR Entry[MAX_PATH];
	for (int Count = 1; Count < 15 && Dx11_Next(&At, Entry, MAX_PATH); )
	{
		if (lstrcmpiW(Entry, Name) != 0) { Used = Dx11_Append(New, Used, Entry); Count++; }
	}
	Dx11_Write(DX11_RECENT, New, Used);
}

// nothing is shown at the start any more: the warning comes with the first + or Browse
static void Dx11_Notice(HWND Window)
{
	(void)Window;
}

#define DX11_WARNED L"wcap_dx11_warned.txt" // the warning was read

static void Dx11_Warn(HWND Window)
{
	char Text[4];
	if (Dx11_Read(DX11_WARNED, Text, sizeof(Text))) return;
	MessageBoxW(Window, TR(
		L"The timer of the new technology is loaded into the game itself (Vulkan games get it through a layer).\n\n"
		L"Single player games: add them freely.\n\n"
		L"Online games such as CS2, Dota 2, Team Fortress 2 or Garry's Mod: if you get micro-stutters there, you can add them too, but AT YOUR OWN RISK. "
		L"An anti-cheat may take the timer for a cheat, and your account can be BANNED. A game can also crash.\n\n"
		L"Games with EasyAntiCheat or BattlEye often do not let the DLL in, and the risk of a ban there is higher.",
		L"Таймер новой технологии внедряется в саму игру (в играх на Vulkan он работает через слой).\n\n"
		L"Одиночные игры добавляйте спокойно.\n\n"
		L"Онлайн-игры, например CS2, Dota 2, Team Fortress 2 или Garry's Mod: если в них появляются микролаги, их тоже можно добавить, но НА СВОЙ СТРАХ И РИСК. "
		L"Античит может принять таймер за чит, и ваш аккаунт могут ЗАБАНИТЬ. Игра также может вылететь.\n\n"
		L"Игры с EasyAntiCheat или BattlEye часто не пускают DLL, и риск бана в них выше."),
		WCAP_TITLE, MB_OK | MB_ICONWARNING);
	Dx11_Write(DX11_WARNED, "y", 1);
	if (Dx11_State() == 0) Dx11_Write(DX11_STATE, "y", 1);
}

static void Dx11_ListAdd(HWND Window, LPCWSTR Name)
{
	if (SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)Name) == LB_ERR)
	{
		SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_ADDSTRING, 0, (LPARAM)Name);
	}
}

// Vulkan games load the timer through a layer named in the registry. wcap keeps that entry right by itself: it points to
// the layer next to this exe (also after the folder was renamed or moved) and exists only while the timer is switched on
// and the list is not empty. Replaces layer\install.cmd / uninstall.cmd. Only values ending in \wcap_layer.json are touched.
#pragma comment(lib, "advapi32")

static void Dx11_Layer(void)
{
	static char Text[DX11_TEXT];
	WCHAR Json[MAX_PATH + 64], Json32[MAX_PATH + 64], Entry[MAX_PATH];
	Dx11_File(L"layer\\wcap_layer.json", Json, _countof(Json));
	// 32 bit games load their own dll; the loader skips the entry of the other bitness
	Dx11_File(L"layer32\\wcap_layer.json", Json32, _countof(Json32));
	BOOL Has32 = GetFileAttributesW(Json32) != INVALID_FILE_ATTRIBUTES;

	Dx11_Read(DX11_ALLOWED, Text, sizeof(Text));
	const char* At = Text;
	BOOL Enabled = Dx11_State() == 'y' && Dx11_Next(&At, Entry, MAX_PATH) && GetFileAttributesW(Json) != INVALID_FILE_ATTRIBUTES;

	HKEY Key;
	const WCHAR* Sub = L"SOFTWARE\\Khronos\\Vulkan\\ImplicitLayers";
	if (Enabled)
	{
		if (RegCreateKeyExW(HKEY_CURRENT_USER, Sub, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &Key, NULL) != ERROR_SUCCESS) return;
	}
	else if (RegOpenKeyExW(HKEY_CURRENT_USER, Sub, 0, KEY_READ | KEY_WRITE, &Key) != ERROR_SUCCESS)
	{
		return;
	}

	static const WCHAR Tail[] = L"\\wcap_layer.json";
	const int TailLength = _countof(Tail) - 1;
	for (DWORD i = 0; ; )
	{
		WCHAR Name[1024];
		DWORD Length = _countof(Name);
		LSTATUS Status = RegEnumValueW(Key, i, Name, &Length, NULL, NULL, NULL, NULL);
		if (Status == ERROR_NO_MORE_ITEMS) break;
		if (Status != ERROR_SUCCESS) { if (Status != ERROR_MORE_DATA) break; i++; continue; }

		BOOL Ours = (int)Length > TailLength && lstrcmpiW(Name + Length - TailLength, Tail) == 0;
		BOOL Mine = lstrcmpiW(Name, Json) == 0 || lstrcmpiW(Name, Json32) == 0;
		// on: only the layer of this folder; off: remove this one and entries whose file is gone
		BOOL Remove = Ours && (Enabled ? !Mine : (Mine || GetFileAttributesW(Name) == INVALID_FILE_ATTRIBUTES));
		if (Remove && RegDeleteValueW(Key, Name) == ERROR_SUCCESS) continue;
		i++;
	}

	if (Enabled)
	{
		DWORD Zero = 0; // 0 = the layer is on
		RegSetValueExW(Key, Json, 0, REG_DWORD, (const BYTE*)&Zero, sizeof(Zero));
		if (Has32) RegSetValueExW(Key, Json32, 0, REG_DWORD, (const BYTE*)&Zero, sizeof(Zero));
	}
	RegCloseKey(Key);
}

static void Dx11_UiCreate(HWND Window)
{
	Config__OvControl(Window, L"BUTTON", TR(L"Games with the timer inside", L"Игры с таймером внутри"), BS_GROUPBOX, 0, -1, 286, 4, 180, 246);
	Config__OvControl(Window, L"BUTTON", TR(L"Timer inside the game", L"Таймер внутри игры"), WS_TABSTOP | BS_AUTOCHECKBOX, 0, ID_OV_DX_ENABLE, 292, 16, 168, 12);
	Config__OvControl(Window, L"STATIC", TR(
		L"Micro-stutters while recording? The timer may be the cause.\n"
		L"You can turn the on-screen timer off, or try the new technology: add the game to the list below.\n"
		L"Without it the old timer (a separate window) is used. It works well in many games.",
		L"Микролаги при записи? Причиной может быть таймер.\n"
		L"Его можно выключить или попробовать новую технологию: добавьте игру в список ниже.\n"
		L"Без этого работает старый таймер (отдельное окно). Во многих играх он идёт отлично."),
		SS_NOPREFIX, 0, -1, 292, 32, 168, 74);
	Config__OvControl(Window, L"STATIC", TR(L"Only in these programs:", L"Только в этих программах:"), SS_NOPREFIX, 0, -1, 292, 110, 168, 10);
	Config__OvControl(Window, L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | WS_BORDER | LBS_SORT | LBS_NOINTEGRALHEIGHT, 0, ID_OV_DX_LIST, 292, 122, 168, 104);
	Config__OvControl(Window, L"BUTTON", L"+", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_OV_DX_ADD, 292, 230, 24, 14);
	Config__OvControl(Window, L"BUTTON", L"\u2212", WS_TABSTOP | BS_PUSHBUTTON, 0, ID_OV_DX_REMOVE, 320, 230, 24, 14);
	Config__OvControl(Window, L"BUTTON", TR(L"Browse...", L"Обзор..."), WS_TABSTOP | BS_PUSHBUTTON, 0, ID_OV_DX_BROWSE, 410, 230, 50, 14);

	// before the terms are accepted the box shows what OK in the notice gives: on
	CheckDlgButton(Window, ID_OV_DX_ENABLE, Dx11_State() == 'n' ? BST_UNCHECKED : BST_CHECKED);
	static char Text[DX11_TEXT];
	Dx11_Read(DX11_ALLOWED, Text, sizeof(Text));
	const char* At = Text;
	WCHAR Name[MAX_PATH];
	while (Dx11_Next(&At, Name, MAX_PATH)) Dx11_ListAdd(Window, Name);
}

static void Dx11_UiSave(HWND Window)
{
	static char Text[DX11_TEXT];
	DWORD Used = 0;
	int Count = (int)SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_GETCOUNT, 0, 0);
	for (int i = 0; i < Count; i++)
	{
		WCHAR Name[MAX_PATH];
		if (SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_GETTEXTLEN, i, 0) >= MAX_PATH) continue;
		SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_GETTEXT, i, (LPARAM)Name);
		Used = Dx11_Append(Text, Used, Name);
	}
	Dx11_Write(DX11_ALLOWED, Text, Used);
	Dx11_Write(DX11_STATE, IsDlgButtonChecked(Window, ID_OV_DX_ENABLE) == BST_CHECKED ? "y" : "n", 1);
	Dx11_Layer();
}

typedef struct { WCHAR Name[80]; ULONGLONG Started; } Dx11Running;
typedef struct { Dx11Running Item[24]; int Count; } Dx11RunningList;

// programs with a visible window, newest first
static BOOL CALLBACK Dx11_EnumProc(HWND Window, LPARAM Param)
{
	Dx11RunningList* List = (Dx11RunningList*)Param;
	DWORD Pid = 0;
	GetWindowThreadProcessId(Window, &Pid);
	if (!IsWindowVisible(Window) || GetWindowTextLengthW(Window) == 0 || Pid == GetCurrentProcessId()) return TRUE;
	HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
	if (!Process) return TRUE;
	WCHAR Exe[MAX_PATH], Windows[MAX_PATH];
	DWORD Length = MAX_PATH;
	FILETIME Created, Exited, Kernel, User;
	BOOL Ok = QueryFullProcessImageNameW(Process, 0, Exe, &Length) && GetProcessTimes(Process, &Created, &Exited, &Kernel, &User);
	CloseHandle(Process);
	UINT n = GetWindowsDirectoryW(Windows, MAX_PATH);
	if (!Ok || (n && CompareStringOrdinal(Exe, (int)n, Windows, (int)n, TRUE) == CSTR_EQUAL)) return TRUE;
	const WCHAR* Name = Exe + Length;
	while (Name > Exe && Name[-1] != L'\\') Name--;
	for (int i = 0; i < List->Count; i++) if (lstrcmpiW(List->Item[i].Name, Name) == 0) return TRUE;
	ULONGLONG Started = ((ULONGLONG)Created.dwHighDateTime << 32) | Created.dwLowDateTime;
	int At = 0;
	while (At < List->Count && List->Item[At].Started >= Started) At++;
	if (At >= _countof(List->Item)) return TRUE;
	if (List->Count < _countof(List->Item)) List->Count++;
	for (int i = List->Count - 1; i > At; i--) List->Item[i] = List->Item[i - 1];
	lstrcpynW(List->Item[At].Name, Name, _countof(List->Item[At].Name));
	List->Item[At].Started = Started;
	return TRUE;
}

static void Dx11_AddMenu(HWND Window)
{
	static Dx11RunningList Running;
	static WCHAR Recent[15][MAX_PATH];
	Running.Count = 0;
	EnumWindows(Dx11_EnumProc, (LPARAM)&Running);

	HMENU Menu = CreatePopupMenu();
	AppendMenuW(Menu, MF_STRING | MF_GRAYED, 0, TR(L"Running now", L"Запущены сейчас"));
	for (int i = 0; i < Running.Count; i++) AppendMenuW(Menu, MF_STRING, 100 + i, Running.Item[i].Name);

	static char Text[DX11_TEXT];
	Dx11_Read(DX11_RECENT, Text, sizeof(Text));
	const char* At = Text;
	int Count = 0;
	while (Count < 15 && Dx11_Next(&At, Recent[Count], MAX_PATH)) Count++;
	if (Count)
	{
		AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
		AppendMenuW(Menu, MF_STRING | MF_GRAYED, 0, TR(L"Recorded recently", L"Записывались недавно"));
		for (int i = 0; i < Count; i++) AppendMenuW(Menu, MF_STRING, 200 + i, Recent[i]);
	}

	RECT Button;
	GetWindowRect(GetDlgItem(Window, ID_OV_DX_ADD), &Button);
	int Pick = (int)TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_NONOTIFY, Button.left, Button.bottom, 0, Window, NULL);
	DestroyMenu(Menu);
	if (Pick >= 200 && Pick < 200 + Count) Dx11_ListAdd(Window, Recent[Pick - 200]);
	else if (Pick >= 100 && Pick < 100 + Running.Count) Dx11_ListAdd(Window, Running.Item[Pick - 100].Name);
}

static BOOL Dx11_UiCommand(HWND Window, int Control, int Code)
{
	if (Code != BN_CLICKED) return FALSE;
	if (Control == ID_OV_DX_ADD)
	{
		Dx11_Warn(Window);
		Dx11_AddMenu(Window);
		return TRUE;
	}
	if (Control == ID_OV_DX_REMOVE)
	{
		LRESULT Sel = SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_GETCURSEL, 0, 0);
		if (Sel != LB_ERR) SendDlgItemMessageW(Window, ID_OV_DX_LIST, LB_DELETESTRING, (WPARAM)Sel, 0);
		return TRUE;
	}
	if (Control == ID_OV_DX_BROWSE)
	{
		Dx11_Warn(Window);
		WCHAR Path[MAX_PATH] = L"";
		OPENFILENAMEW Open =
		{
			.lStructSize = sizeof(Open),
			.hwndOwner = Window,
			.lpstrFilter = L"exe\0*.exe\0",
			.lpstrFile = Path,
			.nMaxFile = MAX_PATH,
			.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY,
		};
		if (GetOpenFileNameW(&Open)) Dx11_ListAdd(Window, Path + Open.nFileOffset);
		return TRUE;
	}
	return FALSE;
}
