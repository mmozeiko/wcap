// Second hook of DXGI Present, below the overlays (64 bit; the 32 bit one is further down). Overlays take the first 5 bytes of the function and their
// trampolines continue at byte 5: a hook there runs after all of them, so the timer is drawn over them.
// Only when the file on disk shows the usual start and the code from byte 5 on is untouched; otherwise nothing changes.
static __thread IDXGISwapChain* gWant; // the chain of the Present the game called, until the deep hook sees it
static __thread int gDeepSeen;         // the deep hook is reached: the outer one stops drawing
#ifdef _WIN64
static PresentFn gDeepNext;            // runs the 5 original bytes, then the rest of Present

static HRESULT STDMETHODCALLTYPE Hook_Deep(IDXGISwapChain* Chain, UINT Sync, UINT Flags)
{
	if (gWant == Chain && !(Flags & DXGI_PRESENT_TEST))
	{
		gWant = NULL;
		if (gDeepSeen) Draw(Chain);
		else
		{
			gDeepSeen = 1; // already drawn by the outer hook this time
			static int Reported;
			if (!Reported++) Log("deep hook reached: drawing after the overlays");
		}
	}
	return gDeepNext(Chain, Sync, Flags);
}

static int Deep_Install(void)
{
	static int Done, Calls;
	if (Done || ++Calls % 120) return Done;
	unsigned char* Start = (unsigned char*)(void*)gPresent;
	unsigned char Disk[16];
	if (!Diag_Readable(Start, 16) || Start[0] != 0xE9) return 0; // nothing has hooked it
	if (!Diag_Disk(Start, Disk)) return 0;
	Done = 1; // one decision per process
	if (Disk[0] != 0x48 || Disk[1] != 0x89 || Disk[2] != 0x5C || Disk[3] != 0x24 || memcmp(Start + 5, Disk + 5, 11))
	{
		Log("deep hook not installed: unexpected code, disk %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X, live from byte 5 %02X %02X %02X %02X %02X",
			Disk[0], Disk[1], Disk[2], Disk[3], Disk[4], Disk[5], Disk[6], Disk[7], Disk[8], Disk[9], Start[5], Start[6], Start[7], Start[8], Start[9]);
		return 1;
	}
	unsigned char* Stub = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	void* Trampoline = NULL;
	MH_STATUS s = MH_Initialize();
	if (!Stub || (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) || MH_CreateHook(Start + 5, (void*)Hook_Deep, &Trampoline) != MH_OK)
	{
		Log("deep hook not installed");
		return 1;
	}
	static const unsigned char Jump[6] = { 0xFF, 0x25, 0, 0, 0, 0 };
	memcpy(Stub, Disk, 5);
	memcpy(Stub + 5, Jump, 6);
	memcpy(Stub + 11, &Trampoline, 8);
	FlushInstructionCache(GetCurrentProcess(), Stub, 32);
	gDeepNext = (PresentFn)(void*)Stub;
	if (MH_EnableHook(Start + 5) == MH_OK) Log("deep hook installed");
	else Log("deep hook not installed: enable failed");
	return 1;
}
#endif

#ifndef _WIN64
// 32 bit: Steam takes byte 0 of Present (our vtable hook is above it), RTSS takes byte 5. The hook goes to byte 11, the first
// instruction after those (mov eax, [cookie]), so it runs after both. The stack frame is already set up there: [ebp+8] is the chain.
static void* gDeepNext32; // MinHook trampoline: the moved instruction, then the rest of Present

#ifdef __GNUC__
__attribute__((force_align_arg_pointer))
#endif
static void __cdecl Deep_Call(IDXGISwapChain* Chain)
{
	if (gWant != Chain) return; // our own calls and DXGI_PRESENT_TEST leave gWant empty
	gWant = NULL;
	if (gDeepSeen) Draw(Chain);
	else
	{
		gDeepSeen = 1; // already drawn by the outer hook this time
		static int Reported;
		if (!Reported++) Log("deep hook reached: drawing after the overlays");
	}
}

static int Deep_Install(void)
{
	static int Done, Calls;
	if (Done || ++Calls % 120) return Done;
	unsigned char* Start = (unsigned char*)(void*)gPresent;
	unsigned char Disk[16];
	if (!Diag_Readable(Start, 16) || Start[0] != 0xE9) return 0; // nothing has hooked it
	if (!Diag_Disk(Start, Disk)) return 0;
	Done = 1; // one decision per process
	static const unsigned char Head[10] = { 0x8B, 0xFF, 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC };
	if (memcmp(Disk, Head, 10) || Disk[11] != 0xA1 || memcmp(Start + 10, Disk + 10, 6))
	{
		Log("deep hook not installed: unexpected code, disk %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X, live from byte 10 %02X %02X %02X %02X %02X %02X",
			Disk[0], Disk[1], Disk[2], Disk[3], Disk[4], Disk[5], Disk[6], Disk[7], Disk[8], Disk[9], Disk[10], Disk[11], Disk[12], Disk[13], Disk[14], Disk[15],
			Start[10], Start[11], Start[12], Start[13], Start[14], Start[15]);
		return 1;
	}
	// keeps all registers and flags: pushad, pushfd, push [ebp+8], call Deep_Call, add esp 4, popfd, popad, jmp [gDeepNext32]
	static unsigned char Code[] = { 0x60, 0x9C, 0xFF, 0x75, 0x08, 0xB8, 0, 0, 0, 0, 0xFF, 0xD0, 0x83, 0xC4, 0x04, 0x9D, 0x61, 0xFF, 0x25, 0, 0, 0, 0 };
	unsigned char* Stub = VirtualAlloc(NULL, sizeof(Code), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	MH_STATUS s = MH_Initialize();
	if (!Stub || (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) || MH_CreateHook(Start + 11, Stub, &gDeepNext32) != MH_OK)
	{
		Log("deep hook not installed");
		return 1;
	}
	uint32_t Call = (uint32_t)(uintptr_t)Deep_Call, Next = (uint32_t)(uintptr_t)&gDeepNext32;
	memcpy(Code + 6, &Call, 4);
	memcpy(Code + 19, &Next, 4);
	memcpy(Stub, Code, sizeof(Code));
	FlushInstructionCache(GetCurrentProcess(), Stub, sizeof(Code));
	if (MH_EnableHook(Start + 11) == MH_OK) Log("deep hook installed");
	else Log("deep hook not installed: enable failed");
	return 1;
}
#endif
