// Direct3D 10 (and 10.1). Same scheme as Direct3D 11: the clean pixels are copied to a ring of staging textures
// and published by the worker thread as soon as the GPU is done. The game never waits for the GPU.
static struct
{
	ID3D10Device* Device;
	DXGI_FORMAT Format;
	int Threaded;                   // a worker thread may map the staging textures
	ID3D10Texture2D* Staging[RING];
	struct { uint64_t Stamp, Qpc; uint32_t Width, Height; Swap S; } Slot[RING];
}
R10;

// Call with gLock held; returns 1 while some copies are on the way
static int Publish_Ready10(void)
{
	for (;;)
	{
		int Best = -1;
		for (int i = 0; i < RING; i++)
			if (R10.Slot[i].Stamp > gPublished && (Best < 0 || R10.Slot[i].Stamp < R10.Slot[Best].Stamp)) Best = i;
		if (Best < 0) return 0;
		D3D10_MAPPED_TEXTURE2D M;
		HRESULT hr = ID3D10Texture2D_Map(R10.Staging[Best], 0, D3D10_MAP_READ, D3D10_MAP_FLAG_DO_NOT_WAIT, &M);
		if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return 1;
		gPublished = R10.Slot[Best].Stamp;
		if (FAILED(hr)) continue;
		uint32_t W = R10.Slot[Best].Width, H = R10.Slot[Best].Height;
		for (uint32_t y = 0; y < H; y++) memcpy(gPixels + y * W, (const char*)M.pData + y * M.RowPitch, W * 4);
		ID3D10Texture2D_Unmap(R10.Staging[Best], 0);
		static int Checked;
		if (!Checked++)
		{
			uint32_t Any = 0;
			for (uint32_t i = 0; i < W * H; i++) Any |= gPixels[i];
			Log("Direct3D 10: first copy of the frame is %s", Any ? "not empty" : "EMPTY");
		}
		Publish_Pixels(R10.Slot[Best].S, W, H, R10.Slot[Best].Qpc, (uint32_t)R10.Slot[Best].Stamp);
	}
}

static void Ring_Free10(void)
{
	for (int i = 0; i < RING; i++) if (R10.Staging[i]) ID3D10Texture2D_Release(R10.Staging[i]);
	if (R10.Device) ID3D10Device_Release(R10.Device);
	ZeroMemory(&R10, sizeof(R10));
}

static int Ring_Init10(ID3D10Device* Device, DXGI_FORMAT Format)
{
	Ring_Free10();
	R10.Device = Device; ID3D10Device_AddRef(Device);
	R10.Format = Format;
	D3D10_TEXTURE2D_DESC D = { .Width = WCAP_PATCH_MAX_W, .Height = WCAP_PATCH_MAX_H, .MipLevels = 1, .ArraySize = 1, .Format = Format,
		.SampleDesc = { 1, 0 }, .Usage = D3D10_USAGE_STAGING, .CPUAccessFlags = D3D10_CPU_ACCESS_READ };
	for (int i = 0; i < RING; i++) if (FAILED(ID3D10Device_CreateTexture2D(Device, &D, NULL, &R10.Staging[i]))) { Ring_Free10(); return 0; }
	ID3D10Multithread* Mt = NULL;
	if (!(ID3D10Device_GetCreationFlags(Device) & D3D10_CREATE_DEVICE_SINGLETHREADED) &&
		SUCCEEDED(ID3D10Device_QueryInterface(Device, &IID_ID3D10Multithread, (void**)&Mt)))
	{
		ID3D10Multithread_SetMultithreadProtected(Mt, TRUE);
		ID3D10Multithread_Release(Mt);
		R10.Threaded = 1;
	}
	Log("Direct3D 10: ready, format %d, publisher thread %d", (int)Format, R10.Threaded);
	return 1;
}
