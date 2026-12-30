// Vulkan layer that draws the wcap recording timer into the game frame, state comes from wcap (wcap_gametimer.h)
#ifdef _WIN32
#include <windows.h>
#define EXPORT // exported by the linker: vk_layer.h already declares the function without dllexport
#else
#include "shim.h"
#define EXPORT __attribute__((visibility("default")))
#endif
#include <stdio.h>
#include <string.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>

#define MAX_OBJ 16
typedef struct { void* Key; PFN_vkGetInstanceProcAddr Gipa; VkInstance Instance; } Inst;
#include "overlay.h"
static Inst gInst[MAX_OBJ];
static Dev gDev[MAX_OBJ];
static SRWLOCK gLock = SRWLOCK_INIT;
static volatile LONG gFrames;
static ULONGLONG gLast;

static void Log(const char* Format, ...)
{
	char Path[MAX_PATH], Exe[MAX_PATH] = "";
	DWORD n = GetTempPathA(MAX_PATH, Path);
	if (!n || n > MAX_PATH - 32) return;
	strcat(Path, "wcap_layer.log");
	FILE* f = fopen(Path, "a");
	if (f) fseek(f, 0, SEEK_END);
	if (f && ftell(f) > 1000000) { fclose(f); f = fopen(Path, "w"); }
	if (!f) return;
	GetModuleFileNameA(NULL, Exe, MAX_PATH);
	SYSTEMTIME t; GetLocalTime(&t);
	fprintf(f, "%02u:%02u:%02u.%03u [%s] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, strrchr(Exe, '\\') ? strrchr(Exe, '\\') + 1 : Exe);
	va_list a; va_start(a, Format); vfprintf(f, Format, a); va_end(a);
	fputc('\n', f);
	fclose(f);
}

// dispatchable handles of one instance / device share the first pointer
static void* Key(const void* Handle) { return *(void* const*)Handle; }
static Inst* FindInst(void* K) { for (int i = 0; i < MAX_OBJ; i++) if (gInst[i].Key == K) return &gInst[i]; return NULL; }
static Dev* FindDev(void* K) { for (int i = 0; i < MAX_OBJ; i++) if (gDev[i].Key == K) return &gDev[i]; return NULL; }

#include "overlay_impl.h"
#include "allowed.h"

static BOOL gOn; // the program is allowed to get the timer; decided when the game creates its Vulkan instance

static VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateInstance(const VkInstanceCreateInfo* Info, const VkAllocationCallbacks* Alloc, VkInstance* Out)
{
	VkLayerInstanceCreateInfo* C = (VkLayerInstanceCreateInfo*)Info->pNext;
	while (C && !(C->sType == VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO && C->function == VK_LAYER_LINK_INFO))
		C = (VkLayerInstanceCreateInfo*)C->pNext;
	if (!C) return VK_ERROR_INITIALIZATION_FAILED;
	PFN_vkGetInstanceProcAddr Gipa = C->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	C->u.pLayerInfo = C->u.pLayerInfo->pNext;
	PFN_vkCreateInstance Create = (PFN_vkCreateInstance)Gipa(VK_NULL_HANDLE, "vkCreateInstance");
	VkResult R = Create(Info, Alloc, Out);
	if (R != VK_SUCCESS) return R;
	AcquireSRWLockExclusive(&gLock);
	Inst* I = FindInst(NULL);
	if (I) { I->Key = Key(*Out); I->Gipa = Gipa; I->Instance = *Out; }
	ReleaseSRWLockExclusive(&gLock);
	gOn = Allow_Check();
	Log(gOn ? "instance created, timer allowed" : "instance created, not allowed: nothing is hooked");
	return R;
}

static VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateDevice(VkPhysicalDevice Phys, const VkDeviceCreateInfo* Info, const VkAllocationCallbacks* Alloc, VkDevice* Out)
{
	VkLayerDeviceCreateInfo* C = (VkLayerDeviceCreateInfo*)Info->pNext;
	while (C && !(C->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO && C->function == VK_LAYER_LINK_INFO))
		C = (VkLayerDeviceCreateInfo*)C->pNext;
	if (!C) return VK_ERROR_INITIALIZATION_FAILED;
	PFN_vkGetInstanceProcAddr Gipa = C->u.pLayerInfo->pfnNextGetInstanceProcAddr;
	PFN_vkGetDeviceProcAddr Gdpa = C->u.pLayerInfo->pfnNextGetDeviceProcAddr;
	C->u.pLayerInfo = C->u.pLayerInfo->pNext;

	AcquireSRWLockShared(&gLock);
	Inst* I = FindInst(Key(Phys));
	VkInstance Instance = I ? I->Instance : VK_NULL_HANDLE;
	ReleaseSRWLockShared(&gLock);
	PFN_vkCreateDevice Create = (PFN_vkCreateDevice)Gipa(Instance, "vkCreateDevice");
	VkResult R = Create(Phys, Info, Alloc, Out);
	if (R != VK_SUCCESS) return R;

	Device_Setup(Instance, Gipa, Gdpa, Phys, Info, *Out);
	Log("device created");
	return R;
}

#define HOOK(n) if (!strcmp(Name, "vk" #n)) return (PFN_vkVoidFunction)Layer_##n

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL Layer_GetDeviceProcAddr(VkDevice Device, const char* Name)
{
	AcquireSRWLockShared(&gLock);
	Dev* D = FindDev(Key(Device));
	ReleaseSRWLockShared(&gLock);
	if (!strcmp(Name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)Layer_GetDeviceProcAddr;
	if (!D) return NULL;
	PFN_vkVoidFunction Next = D->Gdpa(Device, Name);
	HOOK(DestroyDevice);
	if (!Next) return NULL; // never expose functions that the game did not enable
	if (!gOn) return Next;  // only pass through
	HOOK(GetDeviceQueue);
	HOOK(GetDeviceQueue2);
	HOOK(CreateSwapchainKHR);
	HOOK(DestroySwapchainKHR);
	HOOK(QueuePresentKHR);
	return Next;
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL Layer_GetInstanceProcAddr(VkInstance Instance, const char* Name)
{
	if (!strcmp(Name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)Layer_GetInstanceProcAddr;
	if (!strcmp(Name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)Layer_GetDeviceProcAddr;
	HOOK(CreateInstance);
	HOOK(CreateDevice);
	if (!Instance) return NULL;
	AcquireSRWLockShared(&gLock);
	Inst* I = FindInst(Key(Instance));
	PFN_vkGetInstanceProcAddr Next = I ? I->Gipa : NULL;
	ReleaseSRWLockShared(&gLock);
	return Next ? Next(Instance, Name) : NULL;
}

#if defined(_MSC_VER) && defined(_M_IX86)
// x86: the function is __stdcall, export it under the plain name the loader asks for
#pragma comment(linker, "/EXPORT:vkNegotiateLoaderLayerInterfaceVersion=_vkNegotiateLoaderLayerInterfaceVersion@4")
#endif
EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* V)
{
	if (V->loaderLayerInterfaceVersion < 2) return VK_ERROR_INITIALIZATION_FAILED;
	V->loaderLayerInterfaceVersion = 2;
	V->pfnGetInstanceProcAddr = Layer_GetInstanceProcAddr;
	V->pfnGetDeviceProcAddr = Layer_GetDeviceProcAddr;
	V->pfnGetPhysicalDeviceProcAddr = NULL;
	return VK_SUCCESS;
}
