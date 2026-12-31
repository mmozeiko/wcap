// Diagnostics only: who sits at the start of Present. Follows the jumps of hooks to the module they lead to.
static int Diag_Readable(const void* p, size_t n)
{
	MEMORY_BASIC_INFORMATION m;
	return VirtualQuery(p, &m, sizeof(m)) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
		(const char*)p + n <= (const char*)m.BaseAddress + m.RegionSize;
}

static void Diag_Where(const void* p, char* Out, size_t Size)
{
	HMODULE Module = NULL;
	char Path[MAX_PATH] = "";
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &Module) &&
		GetModuleFileNameA(Module, Path, MAX_PATH))
	{
		const char* Name = strrchr(Path, '\\');
		snprintf(Out, Size, "%s+0x%lx", Name ? Name + 1 : Path, (unsigned long)((const char*)p - (const char*)Module));
	}
	else snprintf(Out, Size, "%p (no module)", p);
}

static void Diag_Func(const char* What, const void* Start)
{
	char Line[700], Where[320];
	const unsigned char* p = (const unsigned char*)Start;
	if (!p || !Diag_Readable(p, 16)) return;
	Diag_Where(p, Where, sizeof(Where));
	int n = snprintf(Line, sizeof(Line), "diag %s: %s, bytes", What, Where);
	for (int i = 0; i < 12; i++) n += snprintf(Line + n, sizeof(Line) - n, " %02X", p[i]);
	Log("%s", Line);
	for (int Step = 0; Step < 5; Step++)
	{
		const unsigned char* Next = NULL;
		if (!Diag_Readable(p, 16)) break;
		int32_t Rel;
		if (p[0] == 0xE9) { memcpy(&Rel, p + 1, 4); Next = p + 5 + Rel; }
		else if (p[0] == 0xEB) Next = p + 2 + (signed char)p[1];
		else if (p[0] == 0x8B && p[1] == 0xFF && p[2] == 0x55) break; // untouched 32 bit prologue
		else if (p[0] == 0xFF && p[1] == 0x25)
		{
			memcpy(&Rel, p + 2, 4);
#ifdef _WIN64
			const unsigned char* At = p + 6 + Rel;
#else
			const unsigned char* At = (const unsigned char*)(uintptr_t)(uint32_t)Rel;
#endif
			if (Diag_Readable(At, sizeof(void*))) memcpy(&Next, At, sizeof(void*));
		}
		else if (p[0] == 0x68 && p[5] == 0xC3) { uint32_t A; memcpy(&A, p + 1, 4); Next = (const unsigned char*)(uintptr_t)A; }
#ifdef _WIN64
		else if (p[0] == 0x48 && p[1] == 0xB8 && p[10] == 0xFF && p[11] == 0xE0) memcpy(&Next, p + 2, 8);
#endif
		if (!Next) break;
		p = Next;
		Diag_Where(p, Where, sizeof(Where));
		Log("diag %s:   jumps to %s", What, Where);
	}
}

static void Diag_Overlays(void)
{
	static const char* Names[] = { "RTSSHooks.dll", "RTSSHooks64.dll", "GameOverlayRenderer.dll", "GameOverlayRenderer64.dll", "DiscordHook.dll", "DiscordHook64.dll", "nvspcap.dll", "nvspcap64.dll" };
	for (int i = 0; i < 8; i++) if (GetModuleHandleA(Names[i])) Log("diag loaded: %s", Names[i]);
}

// the first bytes of a system DLL function as they are in the file, without the hooks
static int Diag_Disk(const void* Function, unsigned char Out[16])
{
	HMODULE Module = NULL;
	wchar_t Path[MAX_PATH];
	if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)Function, &Module) ||
		!GetModuleFileNameW(Module, Path, MAX_PATH)) return 0;
	int Ok = 0;
	HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (File == INVALID_HANDLE_VALUE) return 0;
	HANDLE Map = CreateFileMappingW(File, NULL, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, NULL);
	const unsigned char* Image = Map ? MapViewOfFile(Map, FILE_MAP_READ, 0, 0, 0) : NULL;
	if (Image)
	{
		const unsigned char* At = Image + ((const unsigned char*)Function - (const unsigned char*)Module);
		if (Diag_Readable(At, 16)) { memcpy(Out, At, 16); Ok = 1; }
		UnmapViewOfFile(Image);
	}
	if (Map) CloseHandle(Map);
	CloseHandle(File);
	return Ok;
}
