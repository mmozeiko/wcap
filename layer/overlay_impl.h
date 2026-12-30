static int gVisible;
static wchar_t gText[160];              // what has to be on screen now
static wchar_t gClock[12];               // local time under it, empty = no clock
static unsigned gVersion;
static ULONGLONG gPrev;
static LONG gStalls; static ULONGLONG gWorst;
static uint64_t gStamp, gPublished;
static int gAmber, gClean;
static unsigned gFontPx;
static unsigned gColor[3] = { 0xFFFFFF, 0x28AAFF, 0x141414 }; // text, over, back (COLORREF)
static unsigned gMargin = 16, gClientW;
static unsigned gCorner;                // bit 0 = right, bit 1 = bottom
static unsigned gWarmup;                // frames since the recording started

static void Device_Setup(VkInstance Inst_, PFN_vkGetInstanceProcAddr Gipa, PFN_vkGetDeviceProcAddr Gdpa, VkPhysicalDevice Phys, const VkDeviceCreateInfo* Info, VkDevice Device)
{
	PFN_vkSetDeviceLoaderData SetData = NULL;
	for (const VkLayerDeviceCreateInfo* C = Info->pNext; C; C = C->pNext)
		if (C->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && C->function == VK_LOADER_DATA_CALLBACK) SetData = C->u.pfnSetDeviceLoaderData;
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(NULL);
	if (D)
	{
		D->Key = Key(Device); D->Device = Device; D->Gdpa = Gdpa; D->SetData = SetData; D->Phys = Phys;
#define LOAD(n) D->n = (PFN_vk##n)Gdpa(Device, "vk" #n);
		FUNCS(LOAD)
		D->Caps = (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)Gipa(Inst_, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
		((PFN_vkGetPhysicalDeviceMemoryProperties)Gipa(Inst_, "vkGetPhysicalDeviceMemoryProperties"))(Phys, &D->Mem);
		D->FamilyCount = 16;
		((PFN_vkGetPhysicalDeviceQueueFamilyProperties)Gipa(Inst_, "vkGetPhysicalDeviceQueueFamilyProperties"))(Phys, &D->FamilyCount, D->Family);
	}
	ReleaseSRWLockExclusive(&gLock);
}

static void Swap_Free(Dev* D, Swap* S)
{
	if (!S->Handle) return;
	D->DeviceWaitIdle(D->Device);
	for (int i = 0; i < MAX_IMG; i++)
	{
		if (S->Buffer[i]) D->DestroyBuffer(D->Device, S->Buffer[i], NULL);
		if (S->Memory[i]) D->FreeMemory(D->Device, S->Memory[i], NULL);
		if (S->Read[i]) D->DestroyBuffer(D->Device, S->Read[i], NULL);
		if (S->ReadMemory[i]) D->FreeMemory(D->Device, S->ReadMemory[i], NULL);
		if (S->Fence[i]) D->DestroyFence(D->Device, S->Fence[i], NULL);
		if (S->Done[i]) D->DestroySemaphore(D->Device, S->Done[i], NULL);
	}
	if (S->Pool) D->DestroyCommandPool(D->Device, S->Pool, NULL);
	memset(S, 0, sizeof(*S));
}

static VKAPI_ATTR void VKAPI_CALL Layer_DestroyDevice(VkDevice Device, const VkAllocationCallbacks* Alloc)
{
	if (!Device) return;
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(Key(Device));
	PFN_vkDestroyDevice Next = NULL;
	if (D) { for (int i = 0; i < 4; i++) Swap_Free(D, &D->Sc[i]); Next = D->DestroyDevice; memset(D, 0, sizeof(*D)); }
	ReleaseSRWLockExclusive(&gLock);
	if (Next) Next(Device, Alloc);
}

static void Remember(Dev* D, VkQueue Q, uint32_t Family)
{
	for (uint32_t i = 0; i < D->Queues; i++) if (D->Queue[i] == Q) return;
	if (D->Queues < MAX_Q) { D->Queue[D->Queues] = Q; D->QueueFamily[D->Queues++] = Family; }
}

static VKAPI_ATTR void VKAPI_CALL Layer_GetDeviceQueue(VkDevice Device, uint32_t Family, uint32_t Index, VkQueue* Q)
{
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(Key(Device));
	D->GetDeviceQueue(Device, Family, Index, Q);
	Remember(D, *Q, Family);
	ReleaseSRWLockExclusive(&gLock);
}

static VKAPI_ATTR void VKAPI_CALL Layer_GetDeviceQueue2(VkDevice Device, const VkDeviceQueueInfo2* Info, VkQueue* Q)
{
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(Key(Device));
	D->GetDeviceQueue2(Device, Info, Q);
	if (*Q) Remember(D, *Q, Info->queueFamilyIndex);
	ReleaseSRWLockExclusive(&gLock);
}

static int Format_Ok(VkFormat F)
{
	// white / black / gray have the same bytes in all of these (8 bit BGRA, RGBA and 10 bit)
	return (F >= VK_FORMAT_R8G8B8A8_UNORM && F <= VK_FORMAT_B8G8R8A8_SRGB) || (F >= VK_FORMAT_A8B8G8R8_UNORM_PACK32 && F <= VK_FORMAT_A2B10G10R10_UNORM_PACK32);
}

// host visible buffer, "cached" is asked first for the one the CPU reads
static int Buffer_Create(Dev* D, VkDeviceSize Size, VkBufferUsageFlags Usage, VkMemoryPropertyFlags Prefer, VkBuffer* Buffer, VkDeviceMemory* Memory, uint32_t** Map)
{
	VkBufferCreateInfo B = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = Size, .usage = Usage };
	if (D->CreateBuffer(D->Device, &B, NULL, Buffer)) return 0;
	VkMemoryRequirements R; D->GetBufferMemoryRequirements(D->Device, *Buffer, &R);
	const VkMemoryPropertyFlags Base = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
	for (int Try = 0; Try < 2; Try++)
	{
		VkMemoryPropertyFlags Want = Try ? Base : Base | Prefer;
		for (uint32_t t = 0; t < D->Mem.memoryTypeCount; t++)
			if ((R.memoryTypeBits >> t & 1) && (D->Mem.memoryTypes[t].propertyFlags & Want) == Want)
			{
				VkMemoryAllocateInfo A = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = R.size, .memoryTypeIndex = t };
				return !D->AllocateMemory(D->Device, &A, NULL, Memory) && !D->BindBufferMemory(D->Device, *Buffer, *Memory, 0) &&
					!D->MapMemory(D->Device, *Memory, 0, VK_WHOLE_SIZE, 0, (void**)Map);
			}
	}
	return 0;
}

static int Swap_Init(Dev* D, Swap* S)
{
	uint32_t n = 0;
	D->GetSwapchainImagesKHR(D->Device, S->Handle, &n, NULL);
	if (!n || n > MAX_IMG) return 0;
	D->GetSwapchainImagesKHR(D->Device, S->Handle, &n, S->Image);
	S->Scale = 48; // biggest font height the buffers can hold
	S->BoxH = S->Scale * 3 + 8; S->BoxW = S->Scale * 22; if (S->BoxW + 16 > S->W) S->BoxW = S->W - 16;
	if (S->BoxW + 16 > S->W || S->BoxH + 16 > S->H) return 0;
	for (uint32_t i = 0; i < n; i++)
	{
		VkBufferCreateInfo B = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = (VkDeviceSize)S->BoxW * S->BoxH * 4, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT };
		if (D->CreateBuffer(D->Device, &B, NULL, &S->Buffer[i])) return 0;
		VkMemoryRequirements R; D->GetBufferMemoryRequirements(D->Device, S->Buffer[i], &R);
		const VkMemoryPropertyFlags Want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
		uint32_t t = 0;
		while (t < D->Mem.memoryTypeCount && !((R.memoryTypeBits >> t & 1) && (D->Mem.memoryTypes[t].propertyFlags & Want) == Want)) t++;
		if (t == D->Mem.memoryTypeCount) return 0;
		VkMemoryAllocateInfo A = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = R.size, .memoryTypeIndex = t };
		if (D->AllocateMemory(D->Device, &A, NULL, &S->Memory[i]) || D->BindBufferMemory(D->Device, S->Buffer[i], S->Memory[i], 0) ||
			D->MapMemory(D->Device, S->Memory[i], 0, VK_WHOLE_SIZE, 0, (void**)&S->Pixels[i])) return 0;
		VkFenceCreateInfo F = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
		VkSemaphoreCreateInfo Sem = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		if (D->CreateFence(D->Device, &F, NULL, &S->Fence[i]) || D->CreateSemaphore(D->Device, &Sem, NULL, &S->Done[i])) return 0;
		S->Shown[i] = 0;
		if (S->CanRead && !Buffer_Create(D, (VkDeviceSize)S->BoxW * S->BoxH * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, &S->Read[i], &S->ReadMemory[i], &S->ReadPixels[i])) return 0;
	}
	VkCommandPoolCreateInfo P = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = S->Family };
	if (D->CreateCommandPool(D->Device, &P, NULL, &S->Pool)) return 0;
	VkCommandBufferAllocateInfo C = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = S->Pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = n };
	if (D->AllocateCommandBuffers(D->Device, &C, S->Cmd)) return 0;
	for (uint32_t i = 0; i < n; i++) if (D->SetData) D->SetData(D->Device, S->Cmd[i]); else *(void**)S->Cmd[i] = *(void**)D->Device;
	S->Count = n;
	return 1;
}

static VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateSwapchainKHR(VkDevice Device, const VkSwapchainCreateInfoKHR* Info, const VkAllocationCallbacks* Alloc, VkSwapchainKHR* Out)
{
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(Key(Device));
	VkSwapchainCreateInfoKHR C = *Info;
	VkSurfaceCapabilitiesKHR Caps;
	int Usable = D->Caps && Format_Ok(C.imageFormat) && D->Caps(D->Phys, C.surface, &Caps) == VK_SUCCESS && (Caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
	if (Usable) C.imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	// reading the clean pixels: only 8 bit formats can be pasted into the captured picture
	int CanRead = Usable && !(C.imageFormat >= VK_FORMAT_A2R10G10B10_UNORM_PACK32 && C.imageFormat <= VK_FORMAT_A2B10G10R10_UINT_PACK32) && (Caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
	if (CanRead) C.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	// our data is tied to the old swapchain, drop it before it is retired
	for (int i = 0; i < 4; i++) if (Info->oldSwapchain && D->Sc[i].Handle == Info->oldSwapchain) Swap_Free(D, &D->Sc[i]);
	VkResult R = D->CreateSwapchainKHR(Device, &C, Alloc, Out);
	Log("swapchain %ux%u format=%d usable=%d result=%d", C.imageExtent.width, C.imageExtent.height, (int)C.imageFormat, Usable, (int)R);
	if (R == VK_SUCCESS && Usable)
		for (int i = 0; i < 4; i++) if (!D->Sc[i].Handle)
		{
			Swap* S = &D->Sc[i];
			S->CanRead = CanRead; S->Handle = *Out; S->Format = C.imageFormat; S->W = C.imageExtent.width; S->H = C.imageExtent.height;
			break;
		}
	ReleaseSRWLockExclusive(&gLock);
	return R;
}

static VKAPI_ATTR void VKAPI_CALL Layer_DestroySwapchainKHR(VkDevice Device, VkSwapchainKHR Handle, const VkAllocationCallbacks* Alloc)
{
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(Key(Device));
	for (int i = 0; i < 4; i++) if (Handle && D->Sc[i].Handle == Handle) Swap_Free(D, &D->Sc[i]);
	D->DestroySwapchainKHR(Device, Handle, Alloc);
	ReleaseSRWLockExclusive(&gLock);
}

#include "text.h"

// copy of image i is finished: hand it to wcap, newest frame only
static void Publish(Swap* S, uint32_t i)
{
	if (!S->Stamp[i] || S->Stamp[i] <= gPublished) return;
	gPublished = S->Stamp[i];
	S->OutX = S->PosX[i]; S->OutY = S->PosY[i];
	Patch_Write(S, S->ReadPixels[i], S->ReadWidth[i], S->Qpc[i], (uint32_t)S->Stamp[i]);
}

// publishes every copy that the GPU has finished, oldest first; returns 1 while some are still on the way
static int Publish_Ready(Dev* D, Swap* S)
{
	for (;;)
	{
		int Best = -1, Pending = 0;
		for (uint32_t i = 0; i < S->Count; i++)
		{
			if (!S->Stamp[i] || S->Stamp[i] <= gPublished) continue;
			if (D->GetFenceStatus(D->Device, S->Fence[i]) != VK_SUCCESS) { Pending = 1; continue; }
			if (Best < 0 || S->Stamp[i] < S->Stamp[Best]) Best = (int)i;
		}
		if (Best < 0) return Pending;
		Publish(S, (uint32_t)Best);
	}
}

#ifdef _WIN32
// hands the clean pixels to wcap right when the GPU has copied them, without waiting for the next frame of the game
static HANDLE gWork;

static DWORD WINAPI Publisher(void* Unused)
{
	(void)Unused;
	HANDLE Timer = CreateWaitableTimerExW(NULL, NULL, 0x00000002 /* high resolution */, TIMER_ALL_ACCESS);
	for (;;)
	{
		WaitForSingleObject(gWork, INFINITE);
		for (int Try = 0; Try < 100; Try++)
		{
			int Pending = 0;
			AcquireSRWLockExclusive(&gLock);
			for (int d = 0; d < MAX_OBJ; d++)
				for (int i = 0; gDev[d].Key && i < 4; i++)
					if (gDev[d].Sc[i].Handle && gDev[d].Sc[i].CanRead) Pending |= Publish_Ready(&gDev[d], &gDev[d].Sc[i]);
			ReleaseSRWLockExclusive(&gLock);
			if (!Pending) break;
			LARGE_INTEGER Due; Due.QuadPart = -10000; // 1 ms
			if (Timer && SetWaitableTimer(Timer, &Due, 0, NULL, NULL, FALSE)) WaitForSingleObject(Timer, 20);
			else Sleep(1);
		}
	}
}

static void Publisher_Wake(void)
{
	if (!gWork)
	{
		HMODULE Self; // the thread runs for the life of the process, the dll must not be unloaded under it
		GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)(void*)Publisher, &Self);
		gWork = CreateEventW(NULL, FALSE, FALSE, NULL);
		HANDLE Thread = CreateThread(NULL, 0, Publisher, NULL, 0, NULL);
		if (Thread) CloseHandle(Thread);
	}
	SetEvent(gWork);
}
#endif

// returns the semaphore that present has to wait for, or VK_NULL_HANDLE when nothing was drawn
static VkSemaphore Draw(Dev* D, VkQueue Queue, Swap* S, uint32_t Index, uint32_t Waits, const VkSemaphore* Wait)
{
	uint32_t q = 0;
	while (q < D->Queues && D->Queue[q] != Queue) q++;
	if (q == D->Queues) return VK_NULL_HANDLE;
	uint32_t Family = D->QueueFamily[q];
	if (Family >= D->FamilyCount || !(D->Family[Family].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))) return VK_NULL_HANDLE;
	if (!S->Count)
	{
		S->Family = Family;
		if (!Swap_Init(D, S)) { Log("overlay init failed"); Swap_Free(D, S); return VK_NULL_HANDLE; }
		Log("overlay ready, queue family %u, images %u", Family, S->Count);
	}
	if (!gVisible || S->Family != Family || Index >= S->Count || Waits > 16) return VK_NULL_HANDLE;
	if (D->WaitForFences(D->Device, 1, &S->Fence[Index], VK_TRUE, 100000000ull) != VK_SUCCESS) return VK_NULL_HANDLE;
	// same place as the timer window, in image pixels
	if (S->CanRead)
	{
		Publish_Ready(D, S);
	}
	if (S->Shown[Index] != gVersion) { S->Used[Index] = Draw_Text(S, S->Pixels[Index], gText); S->Shown[Index] = gVersion; }
	// saved area only grows and runs ahead of the text, so a slightly older patch still covers a line that became longer
	uint32_t Round = (S->Used[Index] + 95) & ~63u; if (Round > S->BoxW) Round = S->BoxW;
	if (Round > S->High) S->High = Round;
	// on the right the box is pressed to the right edge of the patch, the frame number goes to the right edge of the box
	const uint32_t MarkMin = 2 * WCAP_MARK_X + 2 * WCAP_MARK_CELLS;
	uint32_t BoxUsed = S->Used[Index];
	if ((gCorner & 1) && BoxUsed < MarkMin) BoxUsed = MarkMin;
	if (BoxUsed > S->High) BoxUsed = S->High;
	const uint32_t Shift = gCorner & 1 ? S->High - BoxUsed : 0;
	uint32_t Margin = gClientW ? (uint32_t)(((uint64_t)gMargin * S->W + gClientW / 2) / gClientW) : gMargin;
	if (Margin > S->W - S->High) Margin = S->W - S->High;
	if (Margin > S->H - S->DrawH) Margin = S->H - S->DrawH;
	uint32_t PosX = gCorner & 1 ? S->W - S->High - Margin : Margin;
	uint32_t PosY = gCorner & 2 ? S->H - S->DrawH - Margin : Margin;
	S->PosX[Index] = PosX; S->PosY[Index] = PosY;

	VkCommandBuffer C = S->Cmd[Index];
	VkCommandBufferBeginInfo B = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	if (D->BeginCommandBuffer(C, &B)) return VK_NULL_HANDLE;
	VkImageMemoryBarrier I = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
		.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = S->Image[Index], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
	if (S->CanRead)
	{
		I.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT; I.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		D->CmdPipelineBarrier(C, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &I);
		VkBufferImageCopy Out = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageOffset = { (int32_t)PosX, (int32_t)PosY, 0 }, .imageExtent = { S->High, S->DrawH, 1 } };
		D->CmdCopyImageToBuffer(C, S->Image[Index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S->Read[Index], 1, &Out);
		VkMemoryBarrier Host = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT };
		D->CmdPipelineBarrier(C, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &Host, 0, NULL, 0, NULL);
		I.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; I.srcAccessMask = 0;
		I.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; I.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		S->ReadWidth[Index] = S->High; S->Stamp[Index] = ++gStamp;
		if (gClean) Mark_Write(S->Pixels[Index] + (gCorner & 1 ? BoxUsed - MarkMin : 0), S->BoxW, (uint32_t)S->Stamp[Index]);
	}
	D->CmdPipelineBarrier(C, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &I);
	// the first frames stay without the timer until wcap has clean pixels
	if (!S->CanRead || gWarmup > 10) {
	VkBufferImageCopy R = { .bufferRowLength = S->BoxW, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageOffset = { (int32_t)(PosX + Shift), (int32_t)PosY, 0 }, .imageExtent = { BoxUsed, S->DrawH, 1 } };
	D->CmdCopyBufferToImage(C, S->Buffer[Index], S->Image[Index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &R);
	}
	I.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; I.dstAccessMask = 0;
	I.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; I.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	D->CmdPipelineBarrier(C, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &I);
	if (D->EndCommandBuffer(C)) return VK_NULL_HANDLE;

	VkPipelineStageFlags Stages[16];
	for (uint32_t i = 0; i < Waits; i++) Stages[i] = VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkSubmitInfo Submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = Waits, .pWaitSemaphores = Wait, .pWaitDstStageMask = Stages,
		.commandBufferCount = 1, .pCommandBuffers = &C, .signalSemaphoreCount = 1, .pSignalSemaphores = &S->Done[Index] };
	D->ResetFences(D->Device, 1, &S->Fence[Index]);
	if (D->QueueSubmit(Queue, 1, &Submit, S->Fence[Index])) return VK_NULL_HANDLE;
#ifdef _WIN32
	if (S->CanRead)
	{
		LARGE_INTEGER Time; QueryPerformanceCounter(&Time);
		S->Qpc[Index] = (uint64_t)Time.QuadPart;
		Publisher_Wake();
	}
#endif
	return S->Done[Index];
}

static VKAPI_ATTR VkResult VKAPI_CALL Layer_QueuePresentKHR(VkQueue Queue, const VkPresentInfoKHR* Info)
{
	AcquireSRWLockExclusive(&gLock);
	Dev* D = FindDev(Key(Queue));
	if (!D) { ReleaseSRWLockExclusive(&gLock); return VK_ERROR_DEVICE_LOST; }
	LONG Count = InterlockedIncrement(&gFrames);
	ULONGLONG Now = GetTickCount64();
	Announce();
	Update_State(Now);
	if (!gVisible) { gWarmup = 0; for (int i = 0; i < 4; i++) D->Sc[i].High = 0; } else gWarmup++;
	if (gPrev && Now - gPrev >= 80) { gStalls++; Log("gap %llu ms (timer %s)", (unsigned long long)(Now - gPrev), gVisible ? "on" : "off"); }
	if (gPrev && Now - gPrev > gWorst) gWorst = Now - gPrev;
	gPrev = Now;
	if (Count == 1) { gLast = Now; Log("first vkQueuePresentKHR"); }
	else if (Now - gLast >= 5000) { Log("presents %ld, last 5 s: gaps>=80ms %ld, worst %llu ms, timer %s", Count, gStalls, (unsigned long long)gWorst, gVisible ? "on" : "off"); gLast = Now; gStalls = 0; gWorst = 0; }

	VkPresentInfoKHR P = *Info;
	VkSemaphore Done = VK_NULL_HANDLE;
	if (Info->swapchainCount == 1)
		for (int i = 0; i < 4; i++) if (D->Sc[i].Handle == Info->pSwapchains[0])
			Done = Draw(D, Queue, &D->Sc[i], Info->pImageIndices[0], Info->waitSemaphoreCount, Info->pWaitSemaphores);
	if (Done) { P.waitSemaphoreCount = 1; P.pWaitSemaphores = &Done; }
	PFN_vkQueuePresentKHR Next = D->QueuePresentKHR;
	ReleaseSRWLockExclusive(&gLock);
	return Next(Queue, &P);
}
