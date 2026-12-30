#pragma once

#include "wcap.h"
#include <dxgi.h>
#include <d3d12.h>

//
// List of the graphics adapters of this computer for the Overlay window ("Timer GPU").
// Only hardware adapters: the software renderer of Windows (Microsoft Basic Render Driver) is not shown.
// The choice is stored as vendor id + device id, which do not change after reboot (LUID and adapter order can change).
//

#define TIMER_GPU_LIST_MAX 8

typedef struct
{
	WCHAR Name[128];
	UINT Vendor;
	UINT Device;
	LUID Luid;
	const WCHAR* Kind;          // "iGPU, ", "dGPU, " or "" when unknown
	UINT64 DedicatedMemory;   // bytes of own video memory, small for integrated graphics
}
TimerGpuInfo;

// removes words that only make the names long
static void NameList_Shorten(WCHAR* Name)
{
	static const WCHAR* const Words[] = { L"(TM)", L"(R)", L" with Radeon Graphics", L" Laptop GPU" };
	for (int i = 0; i < 4; i++)
	{
		WCHAR* At;
		while ((At = wcsstr(Name, Words[i])) != NULL)
		{
			const WCHAR* Rest = At + lstrlenW(Words[i]);
			MoveMemory(At, Rest, (lstrlenW(Rest) + 1) * sizeof(WCHAR));
		}
	}
}

// "AMD Ryzen 5 ... (CPU)", or just "CPU" when Windows does not tell the name
static void CpuList_Name(WCHAR* Text, DWORD Count)
{
	WCHAR Name[128] = L"";
	DWORD Bytes = sizeof(Name);
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
		RRF_RT_REG_SZ, NULL, Name, &Bytes) != ERROR_SUCCESS || Name[0] == 0)
	{
		lstrcpynW(Text, L"CPU", (int)Count);
		return;
	}
	// some names are padded with spaces at the end
	for (int i = lstrlenW(Name) - 1; i >= 0 && Name[i] == L' '; i--) Name[i] = 0;
	NameList_Shorten(Name);
	lstrcpynW(Text, Name, (int)Count - 6);
	lstrcatW(Text, L" (CPU)");
}

// integrated graphics shares memory with the processor (UMA), DirectX 12 tells that. d3d12.dll is loaded only here
static const WCHAR* TimerGpuList_Kind(IDXGIAdapter1* Adapter)
{
	static const GUID DeviceIid = { 0x189819f1, 0x1db6, 0x4b57, { 0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7 } };   // ID3D12Device
	const WCHAR* Kind = L"";
	HMODULE Library = LoadLibraryW(L"d3d12.dll");
	if (!Library) return Kind;
	PFN_D3D12_CREATE_DEVICE Create = (PFN_D3D12_CREATE_DEVICE)(void*)GetProcAddress(Library, "D3D12CreateDevice");
	ID3D12Device* Device = NULL;
	if (Create && SUCCEEDED(Create((IUnknown*)Adapter, D3D_FEATURE_LEVEL_11_0, &DeviceIid, (void**)&Device)))
	{
		D3D12_FEATURE_DATA_ARCHITECTURE Arch = { 0 };
		if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(Device, D3D12_FEATURE_ARCHITECTURE, &Arch, sizeof(Arch))))
		{
			Kind = Arch.UMA ? L"iGPU, " : L"dGPU, ";
		}
		ID3D12Device_Release(Device);
	}
	FreeLibrary(Library);
	return Kind;
}

// asking DirectX 12 creates a device and can wake a sleeping card, so every card is asked only once per run
static const WCHAR* TimerGpuList_KindCached(IDXGIAdapter1* Adapter, LUID Luid)
{
	static LUID Luids[TIMER_GPU_LIST_MAX];
	static const WCHAR* Kinds[TIMER_GPU_LIST_MAX];
	static UINT Known;
	static SRWLOCK Lock = SRWLOCK_INIT;   // also filled by the warm-up thread
	AcquireSRWLockExclusive(&Lock);
	for (UINT i = 0; i < Known; i++)
	{
		if (Luids[i].LowPart == Luid.LowPart && Luids[i].HighPart == Luid.HighPart)
		{
			const WCHAR* Found = Kinds[i];
			ReleaseSRWLockExclusive(&Lock);
			return Found;
		}
	}
	const WCHAR* Kind = TimerGpuList_Kind(Adapter);
	if (Known < TIMER_GPU_LIST_MAX)
	{
		Luids[Known] = Luid;
		Kinds[Known++] = Kind;
	}
	ReleaseSRWLockExclusive(&Lock);
	return Kind;
}

static UINT TimerGpuList_Enumerate(TimerGpuInfo* List, UINT Max)
{
	UINT Count = 0;
	IDXGIFactory1* Factory = NULL;
	if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&Factory)))
	{
		return 0;
	}
	for (UINT Index = 0; Count < Max; ++Index)
	{
		IDXGIAdapter1* Adapter = NULL;
		if (FAILED(IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter)))
		{
			break;
		}
		DXGI_ADAPTER_DESC1 Desc;
		if (SUCCEEDED(IDXGIAdapter1_GetDesc1(Adapter, &Desc)) && !(Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
		{
			lstrcpynW(List[Count].Name, Desc.Description, _countof(List[Count].Name));
			NameList_Shorten(List[Count].Name);
			List[Count].Vendor = Desc.VendorId;
			List[Count].Device = Desc.DeviceId;
			List[Count].Luid = Desc.AdapterLuid;
			List[Count].Kind = TimerGpuList_KindCached(Adapter, Desc.AdapterLuid);
			List[Count].DedicatedMemory = (UINT64)Desc.DedicatedVideoMemory;
			Count++;
		}
		IDXGIAdapter1_Release(Adapter);
	}
	IDXGIFactory1_Release(Factory);
	return Count;
}
