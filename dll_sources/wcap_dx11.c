// In-game recording timer for Direct3D 10, 11 and 12 games. Injected by wcap (wcap_dx11_inject*.exe) into the games of wcap_dx11.txt only.
// Hooks IDXGISwapChain Present / Present1 through the vtable. State and clean patches: wcap_gametimer.h, same as the Vulkan layer.
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <d3d11.h>
#include <d3d10.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <dxgi1_2.h>
#include <stdint.h>
#include <stdio.h>
#include "wcap_gametimer.h"

#define RING 8

static int gVisible, gAmber, gClean;
static wchar_t gText[160];
static wchar_t gClock[12];
static unsigned gVersion, gFontPx, gMargin = 16, gClientW;
static unsigned gColor[3] = { 0xFFFFFF, 0x28AAFF, 0x141414 };
static unsigned gCorner; // bit 0 = right, bit 1 = bottom

typedef struct { uint32_t W, H, BoxW, BoxH, Scale, DrawH, X, Y; int Rgba, Ten; } Swap;

static void Log(const char* Format, ...)
{
	char Path[MAX_PATH], Exe[MAX_PATH] = "";
	DWORD n = GetTempPathA(MAX_PATH, Path);
	if (!n || n > MAX_PATH - 32) return;
	strcat(Path, "wcap_dx11.log");
	FILE* f = fopen(Path, "a");
	if (!f) return;
	GetModuleFileNameA(NULL, Exe, MAX_PATH);
	SYSTEMTIME t; GetLocalTime(&t);
	fprintf(f, "%02u:%02u:%02u.%03u [%s] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, strrchr(Exe, '\\') ? strrchr(Exe, '\\') + 1 : Exe);
	va_list a; va_start(a, Format); vfprintf(f, Format, a); va_end(a);
	fputc('\n', f);
	fclose(f);
}

#include "text_dx11.h"
#include "diag.h"

// one device at a time: staging textures the clean pixels are copied to before the box is drawn
static struct
{
	ID3D11Device* Device;
	ID3D11DeviceContext* Context;
	DXGI_FORMAT Format;
	int Threaded;                   // a worker thread may map the staging textures
	ID3D11Texture2D* Staging[RING];
	struct { uint64_t Stamp, Qpc; uint32_t Width, Height; Swap S; } Slot[RING];
}
R;
static SRWLOCK gLock = SRWLOCK_INIT;
static HANDLE gWork;
static uint64_t gStamp, gPublished;
static uint32_t gPixels[WCAP_PATCH_MAX_W * WCAP_PATCH_MAX_H];

// wcap takes 8 bit BGRA: 10 bit back buffers are converted here
static void Publish_Pixels(Swap S, uint32_t W, uint32_t H, uint64_t Qpc, uint32_t Frame)
{
	if (S.Ten)
	{
		for (uint32_t i = 0; i < W * H; i++)
		{
			uint32_t v = gPixels[i], r = ((v & 1023) * 255 + 511) / 1023, g = ((v >> 10 & 1023) * 255 + 511) / 1023, b = ((v >> 20 & 1023) * 255 + 511) / 1023;
			gPixels[i] = 0xFF000000u | r << 16 | g << 8 | b;
		}
		S.Rgba = 0;
	}
	S.DrawH = H;
	Patch_Write(&S, gPixels, W, Qpc, Frame);
}

// the mark for a 10 bit box: green shifted by the same amount as 8 levels of 8 bit
static void Mark_Write10(uint32_t* Box, uint32_t Stride, uint32_t Frame)
{
	uint32_t Value = Frame & 0xFFFF, Parity = 0;
	for (uint32_t i = 0; i < 16; i++) Parity ^= Value >> i & 1;
	uint32_t Back = Box[0];
	uint32_t Lit = (Back >> 10 & 1023) <= 991 ? Back + (32u << 10) : Back - (32u << 10);
	for (uint32_t i = 0; i < WCAP_MARK_CELLS; i++)
	{
		int On = i == 0 ? 1 : i == 1 ? 0 : i == 18 ? (int)Parity : (int)(Value >> (i - 2) & 1);
		uint32_t* P = Box + WCAP_MARK_Y * Stride + WCAP_MARK_X + 2 * i;
		P[0] = P[1] = P[Stride] = P[Stride + 1] = On ? Lit : Back;
	}
}

static void Patch_Vtable(void** Entry, void* Hook, void** Original)
{
	DWORD Old;
	if (!VirtualProtect(Entry, sizeof(void*), PAGE_EXECUTE_READWRITE, &Old)) return;
	*Original = *Entry;
	InterlockedExchangePointer(Entry, Hook);
	VirtualProtect(Entry, sizeof(void*), Old, &Old);
}

static void Mark_Write12(uint32_t* Data, const Swap* S, uint32_t Frame);
#include "dx12.h"
static void Mark_Write12(uint32_t* Data, const Swap* S, uint32_t Frame)
{
	if (S->Ten) Mark_Write10(Data, ROW12 / 4, Frame);
	else Mark_Write(Data, ROW12 / 4, Frame);
}

// hands finished copies to wcap, oldest first, never waits for the GPU. Call with gLock held; returns 1 while some are on the way
static int Publish_Ready(void)
{
	for (;;)
	{
		int Best = -1;
		for (int i = 0; i < RING; i++)
			if (R.Slot[i].Stamp > gPublished && (Best < 0 || R.Slot[i].Stamp < R.Slot[Best].Stamp)) Best = i;
		if (Best < 0) return 0;
		D3D11_MAPPED_SUBRESOURCE M;
		HRESULT hr = ID3D11DeviceContext_Map(R.Context, (ID3D11Resource*)R.Staging[Best], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &M);
		if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return 1;
		gPublished = R.Slot[Best].Stamp;
		if (FAILED(hr)) continue;
		uint32_t W = R.Slot[Best].Width, H = R.Slot[Best].Height;
		for (uint32_t y = 0; y < H; y++) memcpy(gPixels + y * W, (const char*)M.pData + y * M.RowPitch, W * 4);
		ID3D11DeviceContext_Unmap(R.Context, (ID3D11Resource*)R.Staging[Best], 0);
		Publish_Pixels(R.Slot[Best].S, W, H, R.Slot[Best].Qpc, (uint32_t)R.Slot[Best].Stamp);
	}
}

#include "dx10.h"

static DWORD WINAPI Publisher(void* Unused)
{
	(void)Unused;
	HANDLE Timer = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* high resolution */, TIMER_ALL_ACCESS);
	for (;;)
	{
		WaitForSingleObject(gWork, INFINITE);
		for (int Try = 0; Try < 100; Try++)
		{
			AcquireSRWLockExclusive(&gLock);
			int Pending = R.Threaded ? Publish_Ready() : 0;
			if (R10.Threaded) Pending |= Publish_Ready10();
			if (Q.Device) Pending |= Publish_Ready12();
			ReleaseSRWLockExclusive(&gLock);
			if (!Pending) break;
			LARGE_INTEGER Due; Due.QuadPart = -10000; // 1 ms
			if (Timer && SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE)) WaitForSingleObject(Timer, 20);
			else Sleep(1);
		}
	}
}

static void Ring_Free(void)
{
	for (int i = 0; i < RING; i++) if (R.Staging[i]) ID3D11Texture2D_Release(R.Staging[i]);
	if (R.Context) ID3D11DeviceContext_Release(R.Context);
	if (R.Device) ID3D11Device_Release(R.Device);
	ZeroMemory(&R, sizeof(R));
}

static int Ring_Init(ID3D11Device* Device, DXGI_FORMAT Format)
{
	Ring_Free();
	R.Device = Device; ID3D11Device_AddRef(Device);
	ID3D11Device_GetImmediateContext(Device, &R.Context);
	R.Format = Format;
	D3D11_TEXTURE2D_DESC D = { .Width = WCAP_PATCH_MAX_W, .Height = WCAP_PATCH_MAX_H, .MipLevels = 1, .ArraySize = 1, .Format = Format,
		.SampleDesc = { 1, 0 }, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
	for (int i = 0; i < RING; i++) if (FAILED(ID3D11Device_CreateTexture2D(Device, &D, NULL, &R.Staging[i]))) { Ring_Free(); return 0; }
	// the worker publishes a copy as soon as the GPU is done; without protection it is published at the next Present
	ID3D10Multithread* Mt = NULL;
	if (!(ID3D11Device_GetCreationFlags(Device) & D3D11_CREATE_DEVICE_SINGLETHREADED) &&
		SUCCEEDED(ID3D11DeviceContext_QueryInterface(R.Context, &IID_ID3D10Multithread, (void**)&Mt)))
	{
		ID3D10Multithread_SetMultithreadProtected(Mt, TRUE);
		ID3D10Multithread_Release(Mt);
		R.Threaded = 1;
	}
	Log("ready, format %d, publisher thread %d", (int)Format, R.Threaded);
	return 1;
}

typedef HRESULT (STDMETHODCALLTYPE* PresentFn)(IDXGISwapChain*, UINT, UINT);
static PresentFn gPresent;
static void Draw(IDXGISwapChain* Chain)
{
	static uint32_t Box[1056 * 152];
	static uint32_t High, Used, DrawH;
	static unsigned Shown;
	static uint32_t ShownW;
	static int Reported;

	DXGI_SWAP_CHAIN_DESC Desc;
	if (FAILED(IDXGISwapChain_GetDesc(Chain, &Desc))) return;
	static int Calls;
	if (Desc.BufferDesc.Width >= 640 && ++Calls == 300) // by then every overlay has hooked
	{
		Diag_Overlays();
		Diag_Func("DXGI Present of the game", (*(void***)Chain)[8]);
		Diag_Func("DXGI Present after our hook", (void*)gPresent);
	}
	uint32_t W = Desc.BufferDesc.Width, H = Desc.BufferDesc.Height;
	if (W < 640 || H < 360) return; // small helper windows

	Swap S = { .W = W, .H = H, .Scale = 48, .BoxH = 152, .BoxW = W - 16 < 1056 ? W - 16 : 1056 };
	DXGI_FORMAT F = Desc.BufferDesc.Format;
	S.Rgba = F == DXGI_FORMAT_R8G8B8A8_UNORM || F == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	S.Ten = F == DXGI_FORMAT_R10G10B10A2_UNORM;
	int Bgra = F == DXGI_FORMAT_B8G8R8A8_UNORM || F == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || F == DXGI_FORMAT_B8G8R8X8_UNORM || F == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;

	ID3D11Device* Device = NULL;
	ID3D10Device* Device10 = NULL;
	ID3D12Device* Device12 = NULL;
	ID3D12CommandQueue* Queue = NULL;
	// Direct3D 10 is asked first: the swapchain of such a game may answer ID3D11Device too, and drawing through it does nothing
	if (FAILED(IDXGISwapChain_GetDevice(Chain, &IID_ID3D10Device, (void**)&Device10)))
	{
		Device10 = NULL;
		if (FAILED(IDXGISwapChain_GetDevice(Chain, &IID_ID3D11Device, (void**)&Device))) Device = NULL;
	}
	if (!Device && !Device10)
	{
		if (FAILED(IDXGISwapChain_GetDevice(Chain, &IID_ID3D12Device, (void**)&Device12)))
		{
			if (!Reported++) Log("this swapchain is not Direct3D 10, 11 or 12");
			return;
		}
		Queue = Device12 && gExecute ? Queue_Find(Chain, Device12) : NULL;
		if (Device12 && !Queue)
		{
			// no Announce: wcap keeps its own timer window
			static int Waited;
			if (Waited++ == 600) Log("Direct3D 12: the queue of the swapchain was not found (queues seen: %ld)", gQueueCount);
			ID3D12Device_Release(Device12);
			return;
		}
	}
	if ((!S.Rgba && !S.Ten && !Bgra) || Desc.SampleDesc.Count != 1)
	{
		// no Announce: wcap keeps its own timer window
		if (!Reported++) Log("unsupported back buffer: format %d, samples %u", (int)F, Desc.SampleDesc.Count);
		if (Device) ID3D11Device_Release(Device);
		if (Device10) ID3D10Device_Release(Device10);
		if (Device12) ID3D12Device_Release(Device12);
		return;
	}
	Announce();
	Update_State(GetTickCount64());

	AcquireSRWLockExclusive(&gLock);
	ID3D11Texture2D* Back = NULL;
	ID3D10Texture2D* Back10 = NULL;
	if (Device && R.Context && R.Device == Device) Publish_Ready();
	if (Device10 && R10.Device == Device10) Publish_Ready10();
	if (Device12 && Q.Device == Device12) Publish_Ready12();
	int Ready = 0;
	if (gVisible && Device12) Ready = Ring_Init12(Device12);
	else if (gVisible && Device10) Ready = ((R10.Device == Device10 && R10.Format == F) || Ring_Init10(Device10, F)) &&
		SUCCEEDED(IDXGISwapChain_GetBuffer(Chain, 0, &IID_ID3D10Texture2D, (void**)&Back10));
	else if (gVisible) Ready = ((R.Device == Device && R.Format == F) || Ring_Init(Device, F)) &&
		SUCCEEDED(IDXGISwapChain_GetBuffer(Chain, 0, &IID_ID3D11Texture2D, (void**)&Back));
	if (Ready)
	{
		if (Shown != gVersion || ShownW != W)
		{
			Used = Draw_Text(&S, Box, gText);
			DrawH = S.DrawH; Shown = gVersion; ShownW = W;
			uint32_t Round = (Used + 63) & ~63u;
			if (Round > High) High = Round;
		}
		if (High > S.BoxW) High = S.BoxW;
		S.DrawH = DrawH;
		// on the right the box is pressed to the right edge of the patch, the frame number goes to the right edge of the box
		const uint32_t MarkMin = 2 * WCAP_MARK_X + 2 * WCAP_MARK_CELLS;
		uint32_t Box_W = Used; // Used stays as the text needs it
		if ((gCorner & 1) && Box_W < MarkMin) Box_W = MarkMin;
		if (Box_W > High) Box_W = High;
		const uint32_t Shift = gCorner & 1 ? High - Box_W : 0;
		const uint32_t MarkAt = gCorner & 1 ? Box_W - MarkMin : 0;
		uint32_t Margin = gClientW ? (uint32_t)(((uint64_t)gMargin * W + gClientW / 2) / gClientW) : gMargin;
		if (Margin > W - High) Margin = W - High;
		if (Margin > H - DrawH) Margin = H - DrawH;
		S.X = gCorner & 1 ? W - High - Margin : Margin;
		S.Y = gCorner & 2 ? H - DrawH - Margin : Margin;

		static int Told;
		if (!Told++)
		{
			BOOL Full = FALSE;
			IDXGISwapChain_GetFullscreenState(Chain, &Full, NULL);
			RECT Client = { 0 };
			GetClientRect(Desc.OutputWindow, &Client);
			Log("diag draw: D3D%d, back buffer %ux%u, buffers %u, effect %d, fullscreen %d, window %ldx%ld visible %d, box %u,%u %ux%u",
				Device10 ? 10 : Device12 ? 12 : 11, W, H, Desc.BufferCount, (int)Desc.SwapEffect, (int)Full,
				Client.right, Client.bottom, IsWindowVisible(Desc.OutputWindow), S.X, S.Y, Box_W, DrawH);
		}

		if (Device12) Draw12(Chain, Queue, F, &S, Box, High, Box_W, Shift, MarkAt);
		else
		{
		uint64_t Stamp = ++gStamp;
		int Slot = (int)(Stamp % RING);
		D3D11_BOX Src = { S.X, S.Y, 0, S.X + High, S.Y + DrawH, 1 };
		ID3D10Predicate* Predicate = NULL; BOOL PredicateValue = FALSE;
		if (Device10)
		{
			ID3D10Device_GetPredication(Device10, &Predicate, &PredicateValue);
			ID3D10Device_SetPredication(Device10, NULL, FALSE);
			D3D10_BOX Src10 = { S.X, S.Y, 0, S.X + High, S.Y + DrawH, 1 };
			ID3D10Device_CopySubresourceRegion(Device10, (ID3D10Resource*)R10.Staging[Slot], 0, 0, 0, 0, (ID3D10Resource*)Back10, 0, &Src10);
			LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
			R10.Slot[Slot].Stamp = Stamp; R10.Slot[Slot].Qpc = (uint64_t)Time.QuadPart;
			R10.Slot[Slot].Width = High; R10.Slot[Slot].Height = DrawH; R10.Slot[Slot].S = S;
		}
		else
		{
			ID3D11DeviceContext_CopySubresourceRegion(R.Context, (ID3D11Resource*)R.Staging[Slot], 0, 0, 0, 0, (ID3D11Resource*)Back, 0, &Src);
			LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
			R.Slot[Slot].Stamp = Stamp; R.Slot[Slot].Qpc = (uint64_t)Time.QuadPart;
			R.Slot[Slot].Width = High; R.Slot[Slot].Height = DrawH; R.Slot[Slot].S = S;
		}

		static uint32_t Out[1056 * 152];
		for (uint32_t y = 0; y < DrawH; y++) memcpy(Out + y * S.BoxW, Box + y * S.BoxW, Box_W * 4);
		if (gClean && S.Ten) Mark_Write10(Out + MarkAt, S.BoxW, (uint32_t)Stamp);
		else if (gClean) Mark_Write(Out + MarkAt, S.BoxW, (uint32_t)Stamp);
		D3D11_BOX Dst = { S.X + Shift, S.Y, 0, S.X + Shift + Box_W, S.Y + DrawH, 1 };
		if (Device10)
		{
			D3D10_BOX Dst10 = { Dst.left, Dst.top, 0, Dst.right, Dst.bottom, 1 };
			ID3D10Device_UpdateSubresource(Device10, (ID3D10Resource*)Back10, 0, &Dst10, Out, S.BoxW * 4, 0);
			ID3D10Texture2D_Release(Back10);
			ID3D10Device_SetPredication(Device10, Predicate, PredicateValue);
			if (Predicate) ID3D10Predicate_Release(Predicate);
		}
		else
		{
			ID3D11DeviceContext_UpdateSubresource(R.Context, (ID3D11Resource*)Back, 0, &Dst, Out, S.BoxW * 4, 0);
			ID3D11Texture2D_Release(Back);
		}
		SetEvent(gWork);
		}
	}
	if (!gVisible) High = 0;
	ReleaseSRWLockExclusive(&gLock);
	if (Device) ID3D11Device_Release(Device);
	if (Device10) ID3D10Device_Release(Device10);
	if (Device12) ID3D12Device_Release(Device12);
}

typedef HRESULT (STDMETHODCALLTYPE* Present1Fn)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
static Present1Fn gPresent1;
static __thread int gInside; // Present may call Present1 inside

#include "minhook/include/MinHook.h"
#include "deep.h"

static HRESULT STDMETHODCALLTYPE Hook_Present(IDXGISwapChain* Chain, UINT Sync, UINT Flags)
{
	const int Mine = !gInside++ && !(Flags & DXGI_PRESENT_TEST);
	if (Mine)
	{
		Deep_Install();
		if (!gDeepSeen) Draw(Chain);
		gWant = Chain;
	}
	HRESULT hr = gPresent(Chain, Sync, Flags);
	if (Mine)
	{
		if (gWant) gDeepSeen = 0; // the deep hook was not reached: draw here again from the next frame
		gWant = NULL;
	}
	gInside--;
	return hr;
}

static HRESULT STDMETHODCALLTYPE Hook_Present1(IDXGISwapChain1* Chain, UINT Sync, UINT Flags, const DXGI_PRESENT_PARAMETERS* Params)
{
	if (!gInside++ && !(Flags & DXGI_PRESENT_TEST)) Draw((IDXGISwapChain*)Chain);
	HRESULT hr = gPresent1(Chain, Sync, Flags, Params);
	gInside--;
	return hr;
}

#include "dx9.h"
#include "gl.h"
#include "dx8.h"

// the vtable is shared by all swapchains of the process: take it from a dummy one
static DWORD WINAPI Setup(void* Unused)
{
	(void)Unused;
	Log("setup started");
	gWork = CreateEventW(NULL, FALSE, FALSE, NULL);
	Setup12();
	Setup9();
	SetupGL();
	Setup8();
	HWND Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 8, 8, NULL, NULL, NULL, NULL);
	DXGI_SWAP_CHAIN_DESC D = { .BufferDesc = { .Width = 8, .Height = 8, .Format = DXGI_FORMAT_R8G8B8A8_UNORM }, .SampleDesc = { 1, 0 },
		.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, .BufferCount = 1, .OutputWindow = Window, .Windowed = TRUE };
	IDXGISwapChain* Chain = NULL; ID3D11Device* Device = NULL;
	HRESULT hr = E_FAIL;
	for (int Try = 0; Try < 2 && FAILED(hr); Try++)
		hr = D3D11CreateDeviceAndSwapChain(NULL, Try ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &D, &Chain, &Device, NULL, NULL);
	if (FAILED(hr)) { Log("setup failed, hr=0x%08lx", (unsigned long)hr); DestroyWindow(Window); return 0; }
	void** Table = *(void***)Chain;
	HANDLE Thread = CreateThread(NULL, 0, Publisher, NULL, 0, NULL);
	if (Thread) CloseHandle(Thread);
	Patch_Vtable(&Table[8], (void*)Hook_Present, (void**)&gPresent);
	IDXGISwapChain1* Chain1 = NULL;
	if (SUCCEEDED(IDXGISwapChain_QueryInterface(Chain, &IID_IDXGISwapChain1, (void**)&Chain1)))
	{
		void** Table1 = *(void***)Chain1;
		Patch_Vtable(&Table1[22], (void*)Hook_Present1, (void**)&gPresent1);
		IDXGISwapChain1_Release(Chain1);
	}
	IDXGISwapChain_Release(Chain);
	ID3D11Device_Release(Device);
	DestroyWindow(Window);
	Log("hooks installed");
	return 0;
}

BOOL WINAPI DllMain(HINSTANCE Dll, DWORD Reason, LPVOID Reserved)
{
	(void)Reserved;
	if (Reason == DLL_PROCESS_ATTACH)
	{
		HMODULE Self; // hooks point here for the life of the process
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)Dll, &Self);
		HANDLE Thread = CreateThread(NULL, 0, Setup, NULL, 0, NULL);
		if (Thread) CloseHandle(Thread);
	}
	return TRUE;
}
