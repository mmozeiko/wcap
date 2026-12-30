#pragma once
#include "wcap_timer_gpu_choice.h"

// Include after wcap.h, DXGI and D3D11 headers. Only the screen timer calls this.
// An explicit selection never falls back to the default adapter.
static HRESULT TimerGpu_CreateDevice(UINT Choice, UINT SelVendor, UINT SelDevice, ID3D11Device** Device, ID3D11DeviceContext** Context)
{
	*Device = NULL;
	*Context = NULL;
	if (!TimerGpuChoice_Valid(Choice))
	{
		Log(L"TimerDiag GPU selection: invalid TimerGpu=%u; timer device not created", Choice);
		return E_INVALIDARG;
	}
	if (Choice == TIMER_GPU_AUTO)
	{
		return D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
			D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, Device, NULL, Context);
	}

	if (Choice == TIMER_GPU_CPU)
	{
		return D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL,
			D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, Device, NULL, Context);
	}

	IDXGIFactory1* Factory = NULL;
	HRESULT Hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&Factory);
	if (FAILED(Hr))
	{
		Log(L"TimerDiag GPU selection: factory failed hr=0x%08X; no automatic fallback", (unsigned)Hr);
		return Hr;
	}
	HRESULT Result = DXGI_ERROR_NOT_FOUND;
	UINT Matches = 0;
	for (UINT Index = 0;; ++Index)
	{
		IDXGIAdapter1* Adapter = NULL;
		Hr = IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter);
		if (Hr == DXGI_ERROR_NOT_FOUND) break;
		if (FAILED(Hr)) { Result = Hr; break; }
		DXGI_ADAPTER_DESC1 Desc;
		Hr = IDXGIAdapter1_GetDesc1(Adapter, &Desc);
		if (SUCCEEDED(Hr) && TimerGpuChoice_Matches(Choice, SelVendor, SelDevice, Desc.VendorId, Desc.DeviceId, Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
		{
			++Matches;
			Hr = D3D11CreateDevice((IDXGIAdapter*)Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL,
				D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, Device, NULL, Context);
			Result = Hr;
			if (SUCCEEDED(Hr))
			{
				IDXGIAdapter1_Release(Adapter);
				break;
			}
			// Defensive cleanup before trying another hardware adapter of the same vendor.
			if (*Context) { ID3D11DeviceContext_Release(*Context); *Context = NULL; }
			if (*Device) { ID3D11Device_Release(*Device); *Device = NULL; }
			Log(L"TimerDiag GPU selection: candidate %ls failed hr=0x%08X", Desc.Description, (unsigned)Hr);
		}
		else if (FAILED(Hr)) Result = Hr;
		IDXGIAdapter1_Release(Adapter);
	}
	IDXGIFactory1_Release(Factory);
	if (FAILED(Result))
	{
		Log(L"TimerDiag GPU selection: TimerGpu=%u (vendor 0x%04X device 0x%04X) matches=%u failed hr=0x%08X; no automatic fallback; screen timer unavailable",
			Choice, SelVendor, SelDevice, Matches, (unsigned)Result);
	}
	return Result;
}
