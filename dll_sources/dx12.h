// Direct3D 12 part of the in-game timer: same box, mark and clean patch as Direct3D 11, drawn with texture copies only.
// Included by wcap_dx11.c

#define ROW12 4352                      // 1056 * 4 rounded up to D3D12_TEXTURE_DATA_PITCH_ALIGNMENT
#define QUEUES 16

typedef void (STDMETHODCALLTYPE* ExecuteFn)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
static ExecuteFn gExecute;
static ID3D12CommandQueue* gQueues[QUEUES]; // direct queues seen submitting work
static volatile long gQueueCount;

static struct
{
	ID3D12Device* Device;
	ID3D12Fence* Fence;
	ID3D12GraphicsCommandList* List;
	struct
	{
		ID3D12CommandAllocator* Alloc;
		ID3D12Resource* Upload, *Readback;
		uint64_t Value, Qpc; uint32_t Width, Height; Swap S;
	} Slot[RING];
}
Q;

static void STDMETHODCALLTYPE Hook_Execute(ID3D12CommandQueue* Queue, UINT Count, ID3D12CommandList* const* Lists)
{
	static SRWLOCK Lock = SRWLOCK_INIT;
	long n = gQueueCount, i = 0;
	while (i < n && gQueues[i] != Queue) i++;
	if (i == n)
	{
		D3D12_COMMAND_QUEUE_DESC D;
		Queue->lpVtbl->GetDesc(Queue, &D);
		if (D.Type == D3D12_COMMAND_LIST_TYPE_DIRECT)
		{
			AcquireSRWLockExclusive(&Lock);
			for (i = 0; i < gQueueCount && gQueues[i] != Queue; i++);
			if (i == gQueueCount && i < QUEUES)
			{
				ID3D12CommandQueue_AddRef(Queue);
				gQueues[i] = Queue;
				InterlockedIncrement(&gQueueCount);
			}
			ReleaseSRWLockExclusive(&Lock);
		}
	}
	gExecute(Queue, Count, Lists);
}

// the queue the swapchain presents on: its pointer is kept inside the swapchain object
static ID3D12CommandQueue* Queue_Find(IDXGISwapChain* Chain, ID3D12Device* Device)
{
	ID3D12CommandQueue* Match[QUEUES];
	long n = gQueueCount, Count = 0;
	for (long i = 0; i < n; i++)
	{
		ID3D12Device* Own = NULL;
		if (SUCCEEDED(ID3D12CommandQueue_GetDevice(gQueues[i], &IID_ID3D12Device, (void**)&Own)))
		{
			if (Own == Device) Match[Count++] = gQueues[i];
			ID3D12Device_Release(Own);
		}
	}
	for (size_t At = 0; At < 0x800; At += sizeof(void*))
	{
		void* Value;
		SIZE_T Done;
		if (!ReadProcessMemory(GetCurrentProcess(), (const char*)Chain + At, &Value, sizeof(Value), &Done)) break;
		for (long i = 0; i < Count; i++) if (Value == (void*)Match[i]) return Match[i];
	}
	return Count == 1 ? Match[0] : NULL; // a guess between several queues could crash the game
}

static int Publish_Ready12(void)
{
	for (;;)
	{
		int Best = -1;
		for (int i = 0; i < RING; i++)
			if (Q.Slot[i].Value > gPublished && (Best < 0 || Q.Slot[i].Value < Q.Slot[Best].Value)) Best = i;
		if (Best < 0) return 0;
		if (ID3D12Fence_GetCompletedValue(Q.Fence) < Q.Slot[Best].Value) return 1;
		gPublished = Q.Slot[Best].Value;
		uint32_t W = Q.Slot[Best].Width, H = Q.Slot[Best].Height;
		void* Data = NULL;
		D3D12_RANGE Read = { 0, (SIZE_T)ROW12 * H }, None = { 0, 0 };
		if (FAILED(ID3D12Resource_Map(Q.Slot[Best].Readback, 0, &Read, &Data))) continue;
		for (uint32_t y = 0; y < H; y++) memcpy(gPixels + y * W, (const char*)Data + y * ROW12, W * 4);
		ID3D12Resource_Unmap(Q.Slot[Best].Readback, 0, &None);
		Publish_Pixels(Q.Slot[Best].S, W, H, Q.Slot[Best].Qpc, (uint32_t)Q.Slot[Best].Value);
	}
}

static ID3D12Resource* Buffer12(ID3D12Device* Device, D3D12_HEAP_TYPE Type, D3D12_RESOURCE_STATES State)
{
	D3D12_HEAP_PROPERTIES Heap = { .Type = Type };
	D3D12_RESOURCE_DESC D = { .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = ROW12 * 152, .Height = 1, .DepthOrArraySize = 1,
		.MipLevels = 1, .SampleDesc = { 1, 0 }, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR };
	ID3D12Resource* R12 = NULL;
	ID3D12Device_CreateCommittedResource(Device, &Heap, D3D12_HEAP_FLAG_NONE, &D, State, NULL, &IID_ID3D12Resource, (void**)&R12);
	return R12;
}

// made once per device; a failed or removed device is not retried every frame
static int Ring_Init12(ID3D12Device* Device)
{
	static ID3D12Device* Tried;
	if (Q.Device == Device) return 1;
	if (Tried == Device) return 0;
	Tried = Device;
	ZeroMemory(&Q, sizeof(Q)); // objects of an old device are left alone, its GPU work may still use them
	if (FAILED(ID3D12Device_CreateFence(Device, 0, D3D12_FENCE_FLAG_NONE, &IID_ID3D12Fence, (void**)&Q.Fence))) return 0;
	for (int i = 0; i < RING; i++)
	{
		if (FAILED(ID3D12Device_CreateCommandAllocator(Device, D3D12_COMMAND_LIST_TYPE_DIRECT, &IID_ID3D12CommandAllocator, (void**)&Q.Slot[i].Alloc))) return 0;
		Q.Slot[i].Upload = Buffer12(Device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
		Q.Slot[i].Readback = Buffer12(Device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
		if (!Q.Slot[i].Upload || !Q.Slot[i].Readback) return 0;
	}
	if (FAILED(ID3D12Device_CreateCommandList(Device, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, Q.Slot[0].Alloc, NULL, &IID_ID3D12GraphicsCommandList, (void**)&Q.List))) return 0;
	ID3D12GraphicsCommandList_Close(Q.List);
	Q.Device = Device; ID3D12Device_AddRef(Device);
	gPublished = gStamp; // the new fence starts from zero, stamps keep growing
	Log("ready (Direct3D 12)");
	return 1;
}

static void Barrier12(ID3D12Resource* Back, D3D12_RESOURCE_STATES From, D3D12_RESOURCE_STATES To)
{
	D3D12_RESOURCE_BARRIER B = { .Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
		.Transition = { Back, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, From, To } };
	ID3D12GraphicsCommandList_ResourceBarrier(Q.List, 1, &B);
}

// copies the clean pixels away and puts the box into the back buffer, on the game's own queue before Present
static void Draw12(IDXGISwapChain* Chain, ID3D12CommandQueue* Queue, DXGI_FORMAT F, const Swap* S, const uint32_t* Box, uint32_t High, uint32_t Used, uint32_t Shift, uint32_t MarkAt)
{
	IDXGISwapChain3* Chain3 = NULL;
	if (FAILED(IDXGISwapChain_QueryInterface(Chain, &IID_IDXGISwapChain3, (void**)&Chain3))) return;
	UINT Index = IDXGISwapChain3_GetCurrentBackBufferIndex(Chain3);
	IDXGISwapChain3_Release(Chain3);

	static DXGI_FORMAT Logged;
	static int LoggedClean = -1;
	if (F != Logged || gClean != LoggedClean)
	{
		Logged = F; LoggedClean = gClean;
		DXGI_OUTPUT_DESC1 O = { 0 };
		IDXGIOutput* Output = NULL; IDXGIOutput6* Output6 = NULL;
		if (SUCCEEDED(IDXGISwapChain_GetContainingOutput(Chain, &Output)))
		{
			if (SUCCEEDED(IDXGIOutput_QueryInterface(Output, &IID_IDXGIOutput6, (void**)&Output6)))
			{
				IDXGIOutput6_GetDesc1(Output6, &O);
				IDXGIOutput6_Release(Output6);
			}
			IDXGIOutput_Release(Output);
		}
		// color space 12 = the screen is in HDR mode
		Log("frame: format %d, %ux%u, mark %d, box %ux%u, screen color space %d", (int)F, S->W, S->H, gClean, Used, S->DrawH, (int)O.ColorSpace);
	}
	uint64_t Stamp = gStamp + 1;
	int i = (int)(Stamp % RING);
	if (ID3D12Fence_GetCompletedValue(Q.Fence) < Q.Slot[i].Value) return; // the GPU is RING frames behind
	ID3D12Resource* Back = NULL;
	if (FAILED(IDXGISwapChain_GetBuffer(Chain, Index, &IID_ID3D12Resource, (void**)&Back))) return;

	void* Data = NULL;
	D3D12_RANGE None = { 0, 0 };
	if (SUCCEEDED(ID3D12Resource_Map(Q.Slot[i].Upload, 0, &None, &Data)))
	{
		for (uint32_t y = 0; y < S->DrawH; y++) memcpy((char*)Data + y * ROW12, Box + y * S->BoxW, Used * 4);
		if (gClean) Mark_Write12((uint32_t*)Data + MarkAt, S, (uint32_t)Stamp);
		ID3D12Resource_Unmap(Q.Slot[i].Upload, 0, NULL);

		ID3D12CommandAllocator_Reset(Q.Slot[i].Alloc);
		ID3D12GraphicsCommandList_Reset(Q.List, Q.Slot[i].Alloc, NULL);
		D3D12_TEXTURE_COPY_LOCATION Image = { .pResource = Back, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
		D3D12_TEXTURE_COPY_LOCATION Out = { .pResource = Q.Slot[i].Readback, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
			.PlacedFootprint = { 0, { F, High, S->DrawH, 1, ROW12 } } };
		D3D12_TEXTURE_COPY_LOCATION In = Out;
		In.pResource = Q.Slot[i].Upload;
		In.PlacedFootprint.Footprint.Width = Used;
		D3D12_BOX Src = { S->X, S->Y, 0, S->X + High, S->Y + S->DrawH, 1 };
		Barrier12(Back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
		ID3D12GraphicsCommandList_CopyTextureRegion(Q.List, &Out, 0, 0, 0, &Image, &Src);
		Barrier12(Back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
		ID3D12GraphicsCommandList_CopyTextureRegion(Q.List, &Image, S->X + Shift, S->Y, 0, &In, NULL);
		Barrier12(Back, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
		if (SUCCEEDED(ID3D12GraphicsCommandList_Close(Q.List)))
		{
			ID3D12CommandList* Lists[1] = { (ID3D12CommandList*)Q.List };
			gExecute(Queue, 1, Lists);
			LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
			gStamp = Stamp;
			ID3D12CommandQueue_Signal(Queue, Q.Fence, Stamp);
			Q.Slot[i].Value = Stamp; Q.Slot[i].Qpc = (uint64_t)Time.QuadPart;
			Q.Slot[i].Width = High; Q.Slot[i].Height = S->DrawH; Q.Slot[i].S = *S;
			SetEvent(gWork);
		}
	}
	ID3D12Resource_Release(Back);
}

// d3d12.dll is used only when the game has loaded it itself
static void Setup12(void)
{
	HMODULE Dll = GetModuleHandleW(L"d3d12.dll");
	PFN_D3D12_CREATE_DEVICE Create = Dll ? (PFN_D3D12_CREATE_DEVICE)(void*)GetProcAddress(Dll, "D3D12CreateDevice") : NULL;
	if (!Create) return;
	ID3D12Device* Device = NULL;
	ID3D12CommandQueue* Queue = NULL;
	D3D12_COMMAND_QUEUE_DESC D = { .Type = D3D12_COMMAND_LIST_TYPE_DIRECT };
	if (SUCCEEDED(Create(NULL, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void**)&Device)) &&
		SUCCEEDED(ID3D12Device_CreateCommandQueue(Device, &D, &IID_ID3D12CommandQueue, (void**)&Queue)))
	{
		void** Table = *(void***)Queue;
		gExecute = (ExecuteFn)Table[10];
		Patch_Vtable(&Table[10], (void*)Hook_Execute, (void**)&gExecute);
		ID3D12CommandQueue_Release(Queue);
		Log("Direct3D 12 queue hook installed");
	}
	if (Device) ID3D12Device_Release(Device);
}
