#pragma once

#include "wcap.h"
#include <dxgi.h>

//
// DirectComposition for the timer window, only for the experiment TimerPresentMode=3 in ini.
//
// dcomp.h of the Windows SDK has no C interface, so the three interfaces that are needed are declared here by hand. Only the methods that are
// called are named, the slots between them are placeholders that keep the order of the real vtables (checked against dcomp.h of mingw-w64, where
// the methods are declared in the same order as in the SDK; every overloaded method takes two slots):
//
//   IDCompositionDevice : IUnknown   Commit, WaitForCommitCompletion, GetFrameStatistics, CreateTargetForHwnd, CreateVisual, ...
//   IDCompositionTarget : IUnknown   SetRoot
//   IDCompositionVisual : IUnknown   SetOffsetX x2, SetOffsetY x2, SetTransform x2, SetTransformParent, SetEffect, SetBitmapInterpolationMode,
//                                    SetBorderMode, SetClip x2 (12 slots), then SetContent, ...
//
// dcomp.dll is loaded when it is needed (no import library, wcap starts on a computer without it). The window gets the picture from a swap chain made with
// CreateSwapChainForComposition: DWM takes the buffer as content of a visual and composes it itself, the window does not own a flip chain of its own.
//

typedef struct WcapDCompVisual WcapDCompVisual;
typedef struct WcapDCompTarget WcapDCompTarget;
typedef struct WcapDCompDevice WcapDCompDevice;

typedef struct
{
	HRESULT (STDMETHODCALLTYPE* QueryInterface)(WcapDCompTarget* This, REFIID Riid, void** Object);
	ULONG (STDMETHODCALLTYPE* AddRef)(WcapDCompTarget* This);
	ULONG (STDMETHODCALLTYPE* Release)(WcapDCompTarget* This);
	HRESULT (STDMETHODCALLTYPE* SetRoot)(WcapDCompTarget* This, WcapDCompVisual* Visual);
}
WcapDCompTargetVtbl;
struct WcapDCompTarget { const WcapDCompTargetVtbl* lpVtbl; };

typedef struct
{
	HRESULT (STDMETHODCALLTYPE* QueryInterface)(WcapDCompVisual* This, REFIID Riid, void** Object);
	ULONG (STDMETHODCALLTYPE* AddRef)(WcapDCompVisual* This);
	ULONG (STDMETHODCALLTYPE* Release)(WcapDCompVisual* This);
	void* Reserved[12];   // SetOffsetX .. SetClip, not used
	HRESULT (STDMETHODCALLTYPE* SetContent)(WcapDCompVisual* This, IUnknown* Content);
}
WcapDCompVisualVtbl;
struct WcapDCompVisual { const WcapDCompVisualVtbl* lpVtbl; };

typedef struct
{
	HRESULT (STDMETHODCALLTYPE* QueryInterface)(WcapDCompDevice* This, REFIID Riid, void** Object);
	ULONG (STDMETHODCALLTYPE* AddRef)(WcapDCompDevice* This);
	ULONG (STDMETHODCALLTYPE* Release)(WcapDCompDevice* This);
	HRESULT (STDMETHODCALLTYPE* Commit)(WcapDCompDevice* This);
	void* Reserved[2];    // WaitForCommitCompletion, GetFrameStatistics, not used
	HRESULT (STDMETHODCALLTYPE* CreateTargetForHwnd)(WcapDCompDevice* This, HWND Window, BOOL Topmost, WcapDCompTarget** Target);
	HRESULT (STDMETHODCALLTYPE* CreateVisual)(WcapDCompDevice* This, WcapDCompVisual** Visual);
}
WcapDCompDeviceVtbl;
struct WcapDCompDevice { const WcapDCompDeviceVtbl* lpVtbl; };

// the numbers are the slots of the real vtables (IUnknown has 3), a mistake here would call another method
_Static_assert(offsetof(WcapDCompTargetVtbl, SetRoot) == 3 * sizeof(void*), "IDCompositionTarget::SetRoot is slot 3");
_Static_assert(offsetof(WcapDCompVisualVtbl, SetContent) == 15 * sizeof(void*), "IDCompositionVisual::SetContent is slot 15");
_Static_assert(offsetof(WcapDCompDeviceVtbl, Commit) == 3 * sizeof(void*), "IDCompositionDevice::Commit is slot 3");
_Static_assert(offsetof(WcapDCompDeviceVtbl, CreateTargetForHwnd) == 6 * sizeof(void*), "IDCompositionDevice::CreateTargetForHwnd is slot 6");
_Static_assert(offsetof(WcapDCompDeviceVtbl, CreateVisual) == 7 * sizeof(void*), "IDCompositionDevice::CreateVisual is slot 7");

typedef struct
{
	HMODULE Dll;
	WcapDCompDevice* Device;
	WcapDCompTarget* Target;
	WcapDCompVisual* Visual;
}
TimerDComp;

// Makes the tree: window -> target -> visual -> Content (swap chain made with CreateSwapChainForComposition). D3dDevice is the device of the swap chain.
// Returns FALSE and releases everything when something is not available.
static BOOL TimerDComp_Create(TimerDComp* D, IUnknown* D3dDevice, HWND Window, IUnknown* Content);
static void TimerDComp_Release(TimerDComp* D);

//
// implementation
//

typedef HRESULT (WINAPI* TimerDComp__CreateDeviceFn)(IDXGIDevice* DxgiDevice, REFIID Iid, void** Device);

void TimerDComp_Release(TimerDComp* D)
{
	// the visual first, then the target, then the device, then the library
	if (D->Visual) { D->Visual->lpVtbl->Release(D->Visual); D->Visual = NULL; }
	if (D->Target) { D->Target->lpVtbl->Release(D->Target); D->Target = NULL; }
	if (D->Device) { D->Device->lpVtbl->Release(D->Device); D->Device = NULL; }
	if (D->Dll) { FreeLibrary(D->Dll); D->Dll = NULL; }
}

BOOL TimerDComp_Create(TimerDComp* D, IUnknown* D3dDevice, HWND Window, IUnknown* Content)
{
	// IID_IDCompositionDevice, {C37EA93A-E7AA-450D-B16F-9746CB0407F3}
	static const GUID IidDevice = { 0xC37EA93A, 0xE7AA, 0x450D, { 0xB1, 0x6F, 0x97, 0x46, 0xCB, 0x04, 0x07, 0xF3 } };

	ZeroMemory(D, sizeof(*D));

	D->Dll = LoadLibraryW(L"dcomp.dll");
	if (D->Dll == NULL)
	{
		Log(L"TimerDComp: dcomp.dll cannot be loaded (error %lu)", GetLastError());
		return FALSE;
	}
	TimerDComp__CreateDeviceFn CreateDevice = (TimerDComp__CreateDeviceFn)(void*)GetProcAddress(D->Dll, "DCompositionCreateDevice");
	if (CreateDevice == NULL)
	{
		Log(L"TimerDComp: DCompositionCreateDevice is not found in dcomp.dll");
		TimerDComp_Release(D);
		return FALSE;
	}

	// the DXGI device of the timer GPU is optional, but it ties the composition device to the same adapter
	IDXGIDevice* Dxgi = NULL;
	if (FAILED(IUnknown_QueryInterface(D3dDevice, &IID_IDXGIDevice, (void**)&Dxgi)))
	{
		Dxgi = NULL;
	}
	HRESULT Hr = CreateDevice(Dxgi, &IidDevice, (void**)&D->Device);
	if (Dxgi)
	{
		IDXGIDevice_Release(Dxgi);
	}
	if (FAILED(Hr) || D->Device == NULL)
	{
		Log(L"TimerDComp: DCompositionCreateDevice failed hr=0x%08X", (unsigned)Hr);
		D->Device = NULL;
		TimerDComp_Release(D);
		return FALSE;
	}

	Hr = D->Device->lpVtbl->CreateTargetForHwnd(D->Device, Window, TRUE, &D->Target);
	if (FAILED(Hr))
	{
		Log(L"TimerDComp: CreateTargetForHwnd failed hr=0x%08X", (unsigned)Hr);
		D->Target = NULL;
		TimerDComp_Release(D);
		return FALSE;
	}
	Hr = D->Device->lpVtbl->CreateVisual(D->Device, &D->Visual);
	if (FAILED(Hr))
	{
		Log(L"TimerDComp: CreateVisual failed hr=0x%08X", (unsigned)Hr);
		D->Visual = NULL;
		TimerDComp_Release(D);
		return FALSE;
	}
	Hr = D->Visual->lpVtbl->SetContent(D->Visual, Content);
	if (SUCCEEDED(Hr))
	{
		Hr = D->Target->lpVtbl->SetRoot(D->Target, D->Visual);
	}
	if (SUCCEEDED(Hr))
	{
		Hr = D->Device->lpVtbl->Commit(D->Device);
	}
	if (FAILED(Hr))
	{
		Log(L"TimerDComp: SetContent / SetRoot / Commit failed hr=0x%08X", (unsigned)Hr);
		TimerDComp_Release(D);
		return FALSE;
	}
	return TRUE;
}
