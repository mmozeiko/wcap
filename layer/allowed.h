#pragma once
// The Vulkan layer obeys the same files as the DX timer: wcap_dx11_state.txt ('y' = on) and wcap_dx11_allowed.txt.
// Both are next to wcap.exe, one folder above this DLL. Any error means "not allowed".

static DWORD Allow_Read(const WCHAR* Folder, const WCHAR* File, char* Text, DWORD Size)
{
	WCHAR Path[MAX_PATH + 64];
	_snwprintf(Path, MAX_PATH + 63, L"%ls\\%ls", Folder, File);
	Path[MAX_PATH + 63] = 0;
	DWORD Read = 0;
	HANDLE H = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (H != INVALID_HANDLE_VALUE)
	{
		if (!ReadFile(H, Text, Size - 1, &Read, NULL)) Read = 0;
		CloseHandle(H);
	}
	Text[Read] = 0;
	return Read;
}

// cuts the last "\name" of a path, FALSE when there is none
static BOOL Allow_Up(WCHAR* Path)
{
	WCHAR* p = Path + lstrlenW(Path);
	while (p > Path && *p != L'\\') p--;
	if (p == Path) return FALSE;
	*p = 0;
	return TRUE;
}

// same rules as Dx11_Allowed of wcap: "name.exe", or "folder\name.exe" that matches the end of the full path
static BOOL Allow_Check(void)
{
	static char Text[16384];
	WCHAR Folder[MAX_PATH], Exe[MAX_PATH];
	HMODULE Self;
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&Allow_Check, &Self)) return FALSE;
	DWORD n = GetModuleFileNameW(Self, Folder, MAX_PATH);
	DWORD Length = GetModuleFileNameW(NULL, Exe, MAX_PATH);
	if (!n || n >= MAX_PATH || !Length || Length >= MAX_PATH) return FALSE;
	if (!Allow_Up(Folder) || !Allow_Up(Folder)) return FALSE; // wcap_layer.dll, then "layer"

	if (!Allow_Read(Folder, L"wcap_dx11_state.txt", Text, sizeof(Text)) || Text[0] != 'y') return FALSE;
	Allow_Read(Folder, L"wcap_dx11_allowed.txt", Text, sizeof(Text));

	const WCHAR* Name = Exe + Length;
	while (Name > Exe && Name[-1] != L'\\') Name--;

	const char* p = Text;
	if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
	while (*p)
	{
		const char* Start = p;
		while (*p && *p != '\n') p++;
		const char* End = p;
		if (*p) p++;
		while (End > Start && (End[-1] == '\r' || End[-1] == ' ' || End[-1] == '\t')) End--;
		if (End == Start || *Start == '#') continue;

		WCHAR Entry[MAX_PATH];
		int Count = MultiByteToWideChar(CP_UTF8, 0, Start, (int)(End - Start), Entry, MAX_PATH - 1);
		if (Count <= 0) continue;
		Entry[Count] = 0;

		BOOL HasFolder = FALSE;
		for (int i = 0; i < Count; i++) if (Entry[i] == L'\\') HasFolder = TRUE;
		if (!HasFolder)
		{
			if (lstrcmpiW(Entry, Name) == 0) return TRUE;
		}
		else if ((DWORD)Count < Length && Exe[Length - Count - 1] == L'\\' && lstrcmpiW(Entry, Exe + Length - Count) == 0) return TRUE;
	}
	return FALSE;
}
