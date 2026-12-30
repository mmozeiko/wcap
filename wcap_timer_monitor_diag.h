#pragma once

// Snapshot at recording start. Output ownership is NOT the game's rendering GPU.
static void TimerDiag_LogMonitor(HMONITOR Monitor)
{
	if (!Monitor)
	{
		Log(L"TimerDiag monitor: unknown; game_render_gpu=unknown");
		return;
	}
	IDXGIFactory1* Factory = NULL;
	HRESULT Hr = CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&Factory);
	if (FAILED(Hr))
	{
		Log(L"TimerDiag monitor: factory failed hr=0x%08X; game_render_gpu=unknown", (unsigned)Hr);
		return;
	}
	BOOL Found = FALSE;
	HRESULT LastError = S_OK;
	for (UINT A = 0;; ++A)
	{
		IDXGIAdapter1* Adapter = NULL;
		Hr = IDXGIFactory1_EnumAdapters1(Factory, A, &Adapter);
		if (Hr == DXGI_ERROR_NOT_FOUND) break;
		if (FAILED(Hr)) { LastError = Hr; break; }
		for (UINT O = 0;; ++O)
		{
			IDXGIOutput* Output = NULL;
			Hr = IDXGIAdapter1_EnumOutputs(Adapter, O, &Output);
			if (Hr == DXGI_ERROR_NOT_FOUND) break;
			if (FAILED(Hr)) { LastError = Hr; break; }
			DXGI_OUTPUT_DESC Out;
			Hr = IDXGIOutput_GetDesc(Output, &Out);
			if (FAILED(Hr)) LastError = Hr;
			if (SUCCEEDED(Hr) && Out.AttachedToDesktop && Out.Monitor == Monitor)
			{
				DXGI_ADAPTER_DESC1 Desc;
				Hr = IDXGIAdapter1_GetDesc1(Adapter, &Desc);
				if (SUCCEEDED(Hr))
				{
					Log(L"TimerDiag monitor: %ls owner=%ls vendor=0x%04X device=0x%04X luid=%08X:%08X; snapshot at start; game_render_gpu=unknown (output owner is not render GPU)",
						Out.DeviceName, Desc.Description, (unsigned)Desc.VendorId, (unsigned)Desc.DeviceId,
						(unsigned)Desc.AdapterLuid.HighPart, (unsigned)Desc.AdapterLuid.LowPart);
					Found = TRUE;
				}
				else LastError = Hr;
			}
			IDXGIOutput_Release(Output);
			if (Found) break;
		}
		IDXGIAdapter1_Release(Adapter);
		if (Found) break;
	}
	IDXGIFactory1_Release(Factory);
	if (!Found) Log(L"TimerDiag monitor: no matching DXGI output, last_hr=0x%08X; game_render_gpu=unknown", (unsigned)LastError);
}
