// Direct3D 9. A device may have its own copy of the vtable, so the functions themselves are hooked (MinHook).
// The clean pixels are read back right before Present (the game waits for the GPU for this small copy),
// so wcap gets them before the frame can be captured. Everything runs on the thread of the game.
#include <d3d9.h>
#include "minhook/include/MinHook.h"

typedef HRESULT (STDMETHODCALLTYPE* Present9Fn)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT (STDMETHODCALLTYPE* PresentEx9Fn)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
typedef HRESULT (STDMETHODCALLTYPE* SwapPresent9Fn)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
typedef HRESULT (STDMETHODCALLTYPE* Reset9Fn)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
typedef HRESULT (STDMETHODCALLTYPE* ResetEx9Fn)(IDirect3DDevice9Ex*, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*);
typedef ULONG (STDMETHODCALLTYPE* Release9Fn)(IDirect3DDevice9*);
static Present9Fn gPresent9;
static PresentEx9Fn gPresentEx9;
static SwapPresent9Fn gSwapPresent9;
static Reset9Fn gReset9;
static ResetEx9Fn gResetEx9;
static Release9Fn gRelease9;

static struct
{
	IDirect3DDevice9* Device;
	uint32_t Width, Height;
	D3DFORMAT Format;
	IDirect3DSurface9* Copy;    // video memory: the clean pixels of the back buffer
	IDirect3DSurface9* Read;    // system memory: the same for the processor
	IDirect3DSurface9* Draw;    // system memory: the box
	IDirect3DSurface9* Upload;  // video memory: the box
	ULONG Refs;                 // references our surfaces hold on the device
}
R9;
static __thread int gBusy9;     // our own AddRef / Release calls

static void Free9(void)
{
	gBusy9++;
	IDirect3DSurface9* List[4] = { R9.Copy, R9.Read, R9.Draw, R9.Upload };
	ZeroMemory(&R9, sizeof(R9));
	for (int i = 0; i < 4; i++) if (List[i]) IDirect3DSurface9_Release(List[i]);
	gBusy9--;
}

static ULONG Count9(IDirect3DDevice9* Device)
{
	IDirect3DDevice9_AddRef(Device);
	return IDirect3DDevice9_Release(Device);
}

static int Init9(IDirect3DDevice9* Device, uint32_t W, uint32_t H, D3DFORMAT F)
{
	if (R9.Device == Device && R9.Width == W && R9.Height == H && R9.Format == F) return 1;
	Free9();
	gBusy9++;
	ULONG Before = Count9(Device);
	HRESULT hr = IDirect3DDevice9_CreateRenderTarget(Device, W, H, F, D3DMULTISAMPLE_NONE, 0, FALSE, &R9.Copy, NULL);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, W, H, F, D3DPOOL_SYSTEMMEM, &R9.Read, NULL);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, W, H, F, D3DPOOL_SYSTEMMEM, &R9.Draw, NULL);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, W, H, F, D3DPOOL_DEFAULT, &R9.Upload, NULL);
	ULONG After = Count9(Device);
	gBusy9--;
	if (FAILED(hr))
	{
		static int Reported;
		if (!Reported++) Log("Direct3D 9: cannot create surfaces, hr=0x%08lx", (unsigned long)hr);
		Free9();
		return 0;
	}
	R9.Device = Device; R9.Width = W; R9.Height = H; R9.Format = F;
	R9.Refs = After - Before;
	return 1;
}

// size of the window in real pixels, also when the game is not aware of the display scaling
static int Client9(HWND Window, uint32_t* W, uint32_t* H)
{
	typedef HANDLE (WINAPI* SetFn)(HANDLE);
	static SetFn Set;
	if (!Set) Set = (SetFn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext");
	HANDLE Old = Set ? Set((HANDLE)-4) : NULL; // per monitor aware v2
	RECT Rect;
	int Ok = GetClientRect(Window, &Rect);
	if (Old) Set(Old);
	if (!Ok) return 0;
	*W = (uint32_t)Rect.right; *H = (uint32_t)Rect.bottom;
	return 1;
}

static void Draw9(IDirect3DDevice9* Device, IDirect3DSwapChain9* Chain, HWND Override)
{
	static uint32_t Box[1056 * 152];
	static uint32_t High, Used, DrawH;
	static unsigned Shown;
	static uint32_t ShownW;

	static int Calls;
	if (++Calls == 300) // by then every overlay has hooked
	{
		Diag_Overlays();
		Diag_Func("D3D9 device Present of the game", (*(void***)Device)[17]);
		Diag_Func("D3D9 device Present byte 5", (const unsigned char*)(*(void***)Device)[17] + 5);
		unsigned char Disk[16];
		if (Diag_Disk((*(void***)Device)[17], Disk))
			Log("diag D3D9 device Present on disk: %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
				Disk[0], Disk[1], Disk[2], Disk[3], Disk[4], Disk[5], Disk[6], Disk[7], Disk[8], Disk[9], Disk[10], Disk[11], Disk[12], Disk[13], Disk[14], Disk[15]);
		Diag_Func("D3D9 device Present after our hook", (void*)gPresent9);
		Diag_Func("D3D9 swapchain Present of the game", (*(void***)Chain)[3]);
		Diag_Func("D3D9 swapchain Present after our hook", (void*)gSwapPresent9);
	}

	if (IDirect3DDevice9_TestCooperativeLevel(Device) != D3D_OK) { Free9(); return; }
	D3DPRESENT_PARAMETERS P;
	if (FAILED(IDirect3DSwapChain9_GetPresentParameters(Chain, &P))) return;
	IDirect3DSurface9* Back = NULL;
	if (FAILED(IDirect3DSwapChain9_GetBackBuffer(Chain, 0, D3DBACKBUFFER_TYPE_MONO, &Back))) return;
	D3DSURFACE_DESC Desc;
	uint32_t W = 0, H = 0;
	D3DFORMAT F = D3DFMT_UNKNOWN;
	if (SUCCEEDED(IDirect3DSurface9_GetDesc(Back, &Desc))) { W = Desc.Width; H = Desc.Height; F = Desc.Format; }
	if (W < 640 || H < 360) goto Done; // small helper windows

	// no Announce in the cases below: wcap keeps its own timer window
	if (F != D3DFMT_X8R8G8B8 && F != D3DFMT_A8R8G8B8)
	{
		static int Reported;
		if (!Reported++) Log("Direct3D 9: unsupported back buffer format %d", (int)F);
		goto Done;
	}
	uint32_t ClientW = 0, ClientH = 0;
	if (!Client9(Override ? Override : P.hDeviceWindow ? P.hDeviceWindow : GetForegroundWindow(), &ClientW, &ClientH)) goto Done;
	{
		static uint32_t Last[4];
		if (Last[0] != W || Last[1] != H || Last[2] != ClientW || Last[3] != ClientH)
		{
			Last[0] = W; Last[1] = H; Last[2] = ClientW; Last[3] = ClientH;
			Log("Direct3D 9: back buffer %ux%u format %d samples %d, window %ux%u%s", W, H, (int)F, (int)Desc.MultiSampleType, ClientW, ClientH,
				W != ClientW || H != ClientH ? ", the picture is stretched: not drawing, wcap could not remove the timer from the video" : "");
		}
	}
	if (W != ClientW || H != ClientH) goto Done;

	Swap S = { .W = W, .H = H, .Scale = 48, .BoxH = 152, .BoxW = W - 16 < 1056 ? W - 16 : 1056 };
	Announce();
	Update_State(GetTickCount64());
	if (!gVisible) { High = 0; Free9(); goto Done; }

	if (Shown != gVersion || ShownW != W)
	{
		Used = Draw_Text(&S, Box, gText);
		DrawH = S.DrawH; Shown = gVersion; ShownW = W;
	}
	uint32_t Round = (Used + 63) & ~63u;
	if (Round > High) High = Round;
	if (High > S.BoxW) High = S.BoxW;
	S.DrawH = DrawH;
	if (!Init9(Device, High, DrawH, F)) goto Done;

	const uint32_t MarkMin = 2 * WCAP_MARK_X + 2 * WCAP_MARK_CELLS;
	uint32_t BoxW = Used;
	if ((gCorner & 1) && BoxW < MarkMin) BoxW = MarkMin;
	if (BoxW > High) BoxW = High;
	const uint32_t Shift = gCorner & 1 ? High - BoxW : 0;
	const uint32_t MarkAt = gCorner & 1 ? BoxW - MarkMin : 0;
	uint32_t Margin = gClientW ? (uint32_t)(((uint64_t)gMargin * W + gClientW / 2) / gClientW) : gMargin;
	if (Margin > W - High) Margin = W - High;
	if (Margin > H - DrawH) Margin = H - DrawH;
	S.X = gCorner & 1 ? W - High - Margin : Margin;
	S.Y = gCorner & 2 ? H - DrawH - Margin : Margin;

	// clean pixels first; without them nothing is drawn
	const uint64_t Stamp = gStamp + 1;
	RECT Area = { (LONG)S.X, (LONG)S.Y, (LONG)(S.X + High), (LONG)(S.Y + DrawH) };
	D3DLOCKED_RECT L;
	HRESULT hr = IDirect3DDevice9_StretchRect(Device, Back, &Area, R9.Copy, NULL, D3DTEXF_NONE);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice9_GetRenderTargetData(Device, R9.Copy, R9.Read);
	if (SUCCEEDED(hr)) hr = IDirect3DSurface9_LockRect(R9.Read, &L, NULL, D3DLOCK_READONLY);
	if (SUCCEEDED(hr))
	{
		for (uint32_t y = 0; y < DrawH; y++)
		{
			const uint32_t* From = (const uint32_t*)((const char*)L.pBits + y * L.Pitch);
			for (uint32_t x = 0; x < High; x++) gPixels[y * High + x] = From[x] | 0xFF000000u;
		}
		IDirect3DSurface9_UnlockRect(R9.Read);
		LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
		gStamp = Stamp;
		Publish_Pixels(S, High, DrawH, (uint64_t)Time.QuadPart, (uint32_t)Stamp);
		hr = IDirect3DSurface9_LockRect(R9.Draw, &L, NULL, 0);
	}
	if (SUCCEEDED(hr))
	{
		for (uint32_t y = 0; y < DrawH; y++) memcpy((char*)L.pBits + y * L.Pitch, Box + y * S.BoxW, BoxW * 4);
		if (gClean) Mark_Write((uint32_t*)L.pBits + MarkAt, (uint32_t)L.Pitch / 4, (uint32_t)Stamp);
		IDirect3DSurface9_UnlockRect(R9.Draw);
		RECT Part = { 0, 0, (LONG)BoxW, (LONG)DrawH };
		RECT Dest = { (LONG)(S.X + Shift), (LONG)S.Y, (LONG)(S.X + Shift + BoxW), (LONG)(S.Y + DrawH) };
		POINT At = { 0, 0 };
		hr = IDirect3DDevice9_UpdateSurface(Device, R9.Draw, &Part, R9.Upload, &At);
		if (SUCCEEDED(hr)) hr = IDirect3DDevice9_StretchRect(Device, R9.Upload, &Part, Back, &Dest, D3DTEXF_NONE);
	}
	if (FAILED(hr))
	{
		static int Reported;
		if (!Reported++) Log("Direct3D 9: drawing failed, hr=0x%08lx", (unsigned long)hr);
	}
Done:
	IDirect3DSurface9_Release(Back);
}

static void Draw9Device(IDirect3DDevice9* Device, HWND Override)
{
	IDirect3DSwapChain9* Chain = NULL;
	if (FAILED(IDirect3DDevice9_GetSwapChain(Device, 0, &Chain))) return;
	Draw9(Device, Chain, Override);
	IDirect3DSwapChain9_Release(Chain);
}

// Second hook of the device Present, below the overlays (32 bit only). RTSS sees our jump at byte 0 and hooks byte 5;
// the code from byte 10 on stays untouched, so a hook there runs after it and the timer is drawn over the overlay.
// Bytes 10-15 are push esi / mov esi,[ebp+8] / mov ecx,esi: position independent, MinHook moves them to its trampoline.
static void* gTarget9;                   // the Present function that has our outer hook
static __thread IDirect3DDevice9* gWant9; // device of the Present the game called, until the deep hook sees it
static __thread int gDeepSeen9;           // the deep hook is reached: the outer one stops drawing
#ifndef _WIN64
static void* gDeepNext9;                  // MinHook trampoline: the moved instructions, then the rest of Present

__attribute__((force_align_arg_pointer)) static void __stdcall Deep_Present9(IDirect3DDevice9* Device, HWND Window)
{
	if (gWant9 != Device) return;
	gWant9 = NULL;
	if (gDeepSeen9) Draw9Device(Device, Window);
	else
	{
		gDeepSeen9 = 1; // already drawn by the outer hook this time
		static int Reported;
		if (!Reported++) Log("deep hook reached: Direct3D 9 draws after the overlays");
	}
}

static void Deep_Install9(void)
{
	static int Done, Calls;
	if (Done || ++Calls % 10) return; // short period: until then the overlays cover the timer
	unsigned char* Start = (unsigned char*)gTarget9;
	unsigned char Disk[16];
	static const unsigned char Code[6] = { 0x56, 0x8B, 0x75, 0x08, 0x8B, 0xCE };
	if (!Start || !Diag_Readable(Start, 16) || Start[5] != 0xE9) return; // no overlay below us (yet)
	Done = 1; // one decision per process
	if (!Diag_Disk(Start, Disk) || memcmp(Disk + 10, Code, 6) || memcmp(Start + 10, Code, 6))
	{
		Log("deep hook not installed: unexpected code at byte 10 of Direct3D 9 Present: %02X %02X %02X %02X %02X %02X",
			Start[10], Start[11], Start[12], Start[13], Start[14], Start[15]);
		return;
	}
	unsigned char* Stub = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (!Stub) { Log("deep hook not installed: no memory"); return; }
	// pushfd, pushad, push [ebp+14h] (window), push [ebp+8] (device), mov eax, function, call eax, popad, popfd, jmp [gDeepNext9]
	static const unsigned char Asm[] = { 0x9C, 0x60, 0xFF, 0x75, 0x14, 0xFF, 0x75, 0x08, 0xB8, 0, 0, 0, 0, 0xFF, 0xD0, 0x61, 0x9D, 0xFF, 0x25, 0, 0, 0, 0 };
	memcpy(Stub, Asm, sizeof(Asm));
	void* Function = (void*)Deep_Present9;
	void* Next = &gDeepNext9;
	memcpy(Stub + 9, &Function, 4);
	memcpy(Stub + 19, &Next, 4);
	FlushInstructionCache(GetCurrentProcess(), Stub, 32);
	if (MH_CreateHook(Start + 10, Stub, &gDeepNext9) == MH_OK && MH_EnableHook(Start + 10) == MH_OK) Log("deep hook installed (Direct3D 9, byte 10)");
	else Log("deep hook not installed: MinHook failed");
}
#endif

static HRESULT STDMETHODCALLTYPE Hook_Present9(IDirect3DDevice9* Device, const RECT* Src, const RECT* Dst, HWND Window, const RGNDATA* Dirty)
{
	if (!gInside++)
	{
#ifndef _WIN64
		Deep_Install9();
		if (!gDeepSeen9) Draw9Device(Device, Window);
		gWant9 = Device;
#else
		Draw9Device(Device, Window);
#endif
	}
	HRESULT hr = gPresent9(Device, Src, Dst, Window, Dirty);
	if (!--gInside)
	{
		if (gWant9) gDeepSeen9 = 0; // the deep hook was not reached: draw here again from the next frame
		gWant9 = NULL;
	}
	return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_PresentEx9(IDirect3DDevice9Ex* Device, const RECT* Src, const RECT* Dst, HWND Window, const RGNDATA* Dirty, DWORD Flags)
{
	if (!gInside++) Draw9Device((IDirect3DDevice9*)Device, Window);
	HRESULT hr = gPresentEx9(Device, Src, Dst, Window, Dirty, Flags);
	gInside--;
	return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_SwapPresent9(IDirect3DSwapChain9* Chain, const RECT* Src, const RECT* Dst, HWND Window, const RGNDATA* Dirty, DWORD Flags)
{
	IDirect3DDevice9* Device = NULL;
	if (!gInside++ && SUCCEEDED(IDirect3DSwapChain9_GetDevice(Chain, &Device)))
	{
		Draw9(Device, Chain, Window);
		IDirect3DDevice9_Release(Device);
	}
	HRESULT hr = gSwapPresent9(Chain, Src, Dst, Window, Dirty, Flags);
	gInside--;
	return hr;
}

// Reset fails while surfaces of the default pool exist
static HRESULT STDMETHODCALLTYPE Hook_Reset9(IDirect3DDevice9* Device, D3DPRESENT_PARAMETERS* P)
{
	if (R9.Device == Device) Free9();
	return gReset9(Device, P);
}

static HRESULT STDMETHODCALLTYPE Hook_ResetEx9(IDirect3DDevice9Ex* Device, D3DPRESENT_PARAMETERS* P, D3DDISPLAYMODEEX* Mode)
{
	if (R9.Device == (IDirect3DDevice9*)Device) Free9();
	return gResetEx9(Device, P, Mode);
}

// when only our surfaces keep the device alive, free them: the game is destroying it
static ULONG STDMETHODCALLTYPE Hook_Release9(IDirect3DDevice9* Device)
{
	ULONG Left = gRelease9(Device);
	if (!gBusy9 && Device == R9.Device && R9.Refs && Left == R9.Refs)
	{
		Free9();
		return 0;
	}
	return Left;
}

static int Hook9(void* Target, void* Hook, void** Original)
{
	MH_STATUS s = MH_CreateHook(Target, Hook, Original);
	if (s == MH_ERROR_ALREADY_CREATED) return 1;
	return s == MH_OK && MH_EnableHook(Target) == MH_OK;
}

// function addresses are taken from dummy devices
static void Setup9(void)
{
	HMODULE Dll = GetModuleHandleW(L"d3d9.dll");
	if (!Dll) return;
	typedef IDirect3D9* (WINAPI* CreateFn)(UINT);
	typedef HRESULT (WINAPI* CreateExFn)(UINT, IDirect3D9Ex**);
	CreateFn Create = (CreateFn)(void*)GetProcAddress(Dll, "Direct3DCreate9");
	CreateExFn CreateEx = (CreateExFn)(void*)GetProcAddress(Dll, "Direct3DCreate9Ex");
	HWND Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 8, 8, NULL, NULL, NULL, NULL);
	IDirect3D9* D3D = Create ? Create(D3D_SDK_VERSION) : NULL;
	IDirect3DDevice9* Device = NULL;
	D3DPRESENT_PARAMETERS P = { .BackBufferWidth = 8, .BackBufferHeight = 8, .SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = Window, .Windowed = TRUE };
	const DWORD Flags = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE;
	HRESULT hr = E_FAIL;
	if (D3D)
	{
		hr = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, Flags, &P, &Device);
		if (FAILED(hr)) hr = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_NULLREF, Window, Flags, &P, &Device);
	}
	if (SUCCEEDED(hr) && MH_Initialize() == MH_OK)
	{
		void** Table = *(void***)Device;
		Diag_Overlays();
		Diag_Func("D3D9 device Present before our hook", Table[17]);
		IDirect3DSwapChain9* Chain = NULL;
		// Reset and Release first: without them Present must not be hooked
		if (Hook9(Table[16], (void*)Hook_Reset9, (void**)&gReset9) && Hook9(Table[2], (void*)Hook_Release9, (void**)&gRelease9))
		{
			IDirect3D9Ex* D3DEx = NULL;
			IDirect3DDevice9Ex* DeviceEx = NULL;
			int ExOk = 1;
			if (CreateEx && SUCCEEDED(CreateEx(D3D_SDK_VERSION, &D3DEx)) &&
				SUCCEEDED(IDirect3D9Ex_CreateDeviceEx(D3DEx, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, Flags, &P, NULL, &DeviceEx)))
			{
				void** TableEx = *(void***)DeviceEx;
				ExOk = Hook9(TableEx[132], (void*)Hook_ResetEx9, (void**)&gResetEx9);
				if (ExOk) Hook9(TableEx[121], (void*)Hook_PresentEx9, (void**)&gPresentEx9);
				IDirect3DDevice9Ex_Release(DeviceEx);
			}
			if (D3DEx) IDirect3D9Ex_Release(D3DEx);
			if (ExOk && Hook9(Table[17], (void*)Hook_Present9, (void**)&gPresent9))
			{
				if (SUCCEEDED(IDirect3DDevice9_GetSwapChain(Device, 0, &Chain)))
				{
					Hook9((*(void***)Chain)[3], (void*)Hook_SwapPresent9, (void**)&gSwapPresent9);
					IDirect3DSwapChain9_Release(Chain);
				}
				gTarget9 = Table[17];
				Log("Direct3D 9 hooks installed");
			}
		}
	}
	else Log("Direct3D 9 setup failed, hr=0x%08lx", (unsigned long)hr);
	if (Device) IDirect3DDevice9_Release(Device);
	if (D3D) IDirect3D9_Release(D3D);
	DestroyWindow(Window);
}
