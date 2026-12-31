// Direct3D 8 part of the in-game timer. Included by wcap_dx11.c after gl.h.
// The two small surfaces are in system memory and released in the same frame: nothing of ours stays on the device,
// so Reset and Release of the game need no hooks. CopyRects moves the pixels from and to the back buffer.
// d3d8.h cannot be included together with d3d9.h (the same names twice): the few methods used here are called by their
// vtable numbers (checked against d3d8.h). Formats, pool and device states have the same values as in Direct3D 9.
typedef struct IUnknown IDirect3D8, IDirect3DDevice8, IDirect3DSurface8;
typedef struct { D3DFORMAT Format; D3DRESOURCETYPE Type; DWORD Usage; D3DPOOL Pool; UINT Size; D3DMULTISAMPLE_TYPE MultiSampleType; UINT Width, Height; } Desc8;
typedef struct { UINT BackBufferWidth, BackBufferHeight; D3DFORMAT BackBufferFormat; UINT BackBufferCount; DWORD MultiSampleType; DWORD SwapEffect; HWND hDeviceWindow;
	BOOL Windowed; BOOL EnableAutoDepthStencil; D3DFORMAT AutoDepthStencilFormat; DWORD Flags; UINT RefreshRate, Interval; } Params8;
#define CALL8(Object, Index, Args, ...) (((HRESULT (STDMETHODCALLTYPE*) Args)(*(void***)(Object))[Index])(__VA_ARGS__))
#define IDirect3D8_GetAdapterDisplayMode(o, a, m) CALL8(o, 8, (void*, UINT, D3DDISPLAYMODE*), o, a, m)
#define IDirect3D8_CreateDevice(o, a, t, w, f, p, d) CALL8(o, 15, (void*, UINT, D3DDEVTYPE, HWND, DWORD, Params8*, IDirect3DDevice8**), o, a, t, w, f, p, d)
#define IDirect3D8_Release(o) IUnknown_Release(o)
#define IDirect3DDevice8_Release(o) IUnknown_Release(o)
#define IDirect3DSurface8_Release(o) IUnknown_Release(o)
#define IDirect3DDevice8_TestCooperativeLevel(o) CALL8(o, 3, (void*), o)
#define IDirect3DDevice8_GetCreationParameters(o, p) CALL8(o, 9, (void*, D3DDEVICE_CREATION_PARAMETERS*), o, p)
#define IDirect3DDevice8_GetBackBuffer(o, i, t, s) CALL8(o, 16, (void*, UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface8**), o, i, t, s)
#define IDirect3DDevice8_CreateImageSurface(o, w, h, f, s) CALL8(o, 27, (void*, UINT, UINT, D3DFORMAT, IDirect3DSurface8**), o, w, h, f, s)
#define IDirect3DDevice8_CopyRects(o, src, r, n, dst, p) CALL8(o, 28, (void*, IDirect3DSurface8*, const RECT*, UINT, IDirect3DSurface8*, const POINT*), o, src, r, n, dst, p)
#define IDirect3DSurface8_GetDesc(o, d) CALL8(o, 8, (void*, Desc8*), o, d)
#define IDirect3DSurface8_LockRect(o, l, r, f) CALL8(o, 9, (void*, D3DLOCKED_RECT*, const RECT*, DWORD), o, l, r, f)
#define IDirect3DSurface8_UnlockRect(o) CALL8(o, 10, (void*), o)

typedef HRESULT (STDMETHODCALLTYPE* Present8Fn)(IDirect3DDevice8*, const RECT*, const RECT*, HWND, const RGNDATA*);
static Present8Fn gPresent8;

static void Draw8(IDirect3DDevice8* Device, HWND Override)
{
	static uint32_t Box[1056 * 152];
	static uint32_t High, Used, DrawH;
	static unsigned Shown;
	static uint32_t ShownW;

	if (IDirect3DDevice8_TestCooperativeLevel(Device) != D3D_OK) return;
	IDirect3DSurface8* Back = NULL;
	IDirect3DSurface8* Read = NULL;
	IDirect3DSurface8* Out = NULL;
	if (FAILED(IDirect3DDevice8_GetBackBuffer(Device, 0, D3DBACKBUFFER_TYPE_MONO, &Back))) return;
	Desc8 Desc;
	D3DDEVICE_CREATION_PARAMETERS Creation;
	uint32_t W = 0, H = 0, ClientW = 0, ClientH = 0;
	if (FAILED(IDirect3DSurface8_GetDesc(Back, &Desc)) || FAILED(IDirect3DDevice8_GetCreationParameters(Device, &Creation))) goto Done;
	W = Desc.Width; H = Desc.Height;
	if (W < 640 || H < 360) goto Done;
	if (!Client9(Override ? Override : Creation.hFocusWindow ? Creation.hFocusWindow : GetForegroundWindow(), &ClientW, &ClientH)) goto Done;
	{
		static uint32_t Last[4];
		if (Last[0] != W || Last[1] != H || Last[2] != ClientW || Last[3] != (uint32_t)Desc.Format)
		{
			Last[0] = W; Last[1] = H; Last[2] = ClientW; Last[3] = (uint32_t)Desc.Format;
			Log("Direct3D 8: back buffer %ux%u format %d samples %d, window %ux%u", W, H, (int)Desc.Format, (int)Desc.MultiSampleType, ClientW, ClientH);
		}
	}
	// no Announce in these cases: wcap keeps its own timer window (16 bit color, anti-aliasing, stretched picture)
	if ((Desc.Format != D3DFMT_X8R8G8B8 && Desc.Format != D3DFMT_A8R8G8B8) || Desc.MultiSampleType != D3DMULTISAMPLE_NONE ||
		W != ClientW || H != ClientH) goto Done;

	Swap S = { .W = W, .H = H, .Scale = 48, .BoxH = 152, .BoxW = W - 16 < 1056 ? W - 16 : 1056 };
	Announce();
	Update_State(GetTickCount64());
	if (!gVisible) { High = 0; goto Done; }
	if (Shown != gVersion || ShownW != W)
	{
		Used = Draw_Text(&S, Box, gText);
		DrawH = S.DrawH; Shown = gVersion; ShownW = W;
	}
	uint32_t Round = (Used + 63) & ~63u;
	if (Round > High) High = Round;
	if (High > S.BoxW) High = S.BoxW;
	S.DrawH = DrawH;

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
	RECT Area = { (LONG)S.X, (LONG)S.Y, (LONG)(S.X + High), (LONG)(S.Y + DrawH) };
	POINT Zero = { 0, 0 };
	D3DLOCKED_RECT L;
	HRESULT hr = IDirect3DDevice8_CreateImageSurface(Device, High, DrawH, Desc.Format, &Read);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice8_CreateImageSurface(Device, High, DrawH, Desc.Format, &Out);
	if (SUCCEEDED(hr)) hr = IDirect3DDevice8_CopyRects(Device, Back, &Area, 1, Read, &Zero);
	if (SUCCEEDED(hr)) hr = IDirect3DSurface8_LockRect(Read, &L, NULL, D3DLOCK_READONLY);
	if (SUCCEEDED(hr))
	{
		for (uint32_t y = 0; y < DrawH; y++)
		{
			const uint32_t* From = (const uint32_t*)((const char*)L.pBits + y * L.Pitch);
			for (uint32_t x = 0; x < High; x++) gPixels[y * High + x] = From[x] | 0xFF000000u;
		}
		IDirect3DSurface8_UnlockRect(Read);
		LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
		const uint64_t Stamp = ++gStamp;
		Publish_Pixels(S, High, DrawH, (uint64_t)Time.QuadPart, (uint32_t)Stamp);
		hr = IDirect3DSurface8_LockRect(Out, &L, NULL, 0);
		if (SUCCEEDED(hr))
		{
			for (uint32_t y = 0; y < DrawH; y++) memcpy((char*)L.pBits + y * L.Pitch, Box + y * S.BoxW, BoxW * 4);
			if (gClean) Mark_Write((uint32_t*)L.pBits + MarkAt, (uint32_t)L.Pitch / 4, (uint32_t)Stamp);
			IDirect3DSurface8_UnlockRect(Out);
			RECT Part = { 0, 0, (LONG)BoxW, (LONG)DrawH };
			POINT At = { (LONG)(S.X + Shift), (LONG)S.Y };
			hr = IDirect3DDevice8_CopyRects(Device, Out, &Part, 1, Back, &At);
		}
	}
	if (FAILED(hr))
	{
		static int Reported;
		if (!Reported++) Log("Direct3D 8: drawing failed, hr=0x%08lx", (unsigned long)hr);
	}
Done:
	if (Read) IDirect3DSurface8_Release(Read);
	if (Out) IDirect3DSurface8_Release(Out);
	IDirect3DSurface8_Release(Back);
}

static HRESULT STDMETHODCALLTYPE Hook_Present8(IDirect3DDevice8* Device, const RECT* Src, const RECT* Dst, HWND Window, const RGNDATA* Dirty)
{
	if (!gInside++) Draw8(Device, Window);
	HRESULT hr = gPresent8(Device, Src, Dst, Window, Dirty);
	gInside--;
	return hr;
}

// the address of Present is taken from a dummy device
static void Setup8(void)
{
	HMODULE Dll = GetModuleHandleW(L"d3d8.dll");
	if (!Dll) return;
	typedef IDirect3D8* (WINAPI* CreateFn)(UINT);
	CreateFn Create = (CreateFn)(void*)GetProcAddress(Dll, "Direct3DCreate8");
	if (!Create) return;
	HWND Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 8, 8, NULL, NULL, NULL, NULL);
	IDirect3D8* D3D = Create(220);
	IDirect3DDevice8* Device = NULL;
	D3DDISPLAYMODE Mode;
	HRESULT hr = E_FAIL;
	if (D3D && SUCCEEDED(IDirect3D8_GetAdapterDisplayMode(D3D, D3DADAPTER_DEFAULT, &Mode)))
	{
		Params8 P = { .BackBufferWidth = 8, .BackBufferHeight = 8, .BackBufferFormat = Mode.Format,
			.SwapEffect = D3DSWAPEFFECT_DISCARD, .hDeviceWindow = Window, .Windowed = TRUE };
		hr = IDirect3D8_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &P, &Device);
	}
	MH_STATUS s = MH_Initialize();
	if (SUCCEEDED(hr) && (s == MH_OK || s == MH_ERROR_ALREADY_INITIALIZED) &&
		Hook9((*(void***)Device)[15], (void*)Hook_Present8, (void**)&gPresent8)) Log("Direct3D 8 hooks installed");
	else Log("Direct3D 8 setup failed, hr=0x%08lx", (unsigned long)hr);
	if (Device) IDirect3DDevice8_Release(Device);
	if (D3D) IDirect3D8_Release(D3D);
	DestroyWindow(Window);
}
