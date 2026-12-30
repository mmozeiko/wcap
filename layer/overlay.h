#define MAX_IMG 8
#define MAX_Q 32
typedef struct {
	VkSwapchainKHR Handle; VkFormat Format; uint32_t W, H, Count, BoxW, BoxH, Scale;
	VkImage Image[MAX_IMG];
	VkBuffer Buffer[MAX_IMG]; VkDeviceMemory Memory[MAX_IMG]; uint32_t* Pixels[MAX_IMG]; unsigned Shown[MAX_IMG]; uint32_t Used[MAX_IMG]; uint32_t High, DrawH; int CanRead; VkBuffer Read[MAX_IMG]; VkDeviceMemory ReadMemory[MAX_IMG]; uint32_t* ReadPixels[MAX_IMG]; uint32_t ReadWidth[MAX_IMG]; uint64_t Stamp[MAX_IMG]; uint64_t Qpc[MAX_IMG]; uint32_t PosX[MAX_IMG], PosY[MAX_IMG], OutX, OutY;
	VkCommandBuffer Cmd[MAX_IMG]; VkFence Fence[MAX_IMG]; VkSemaphore Done[MAX_IMG];
	VkCommandPool Pool; uint32_t Family;
} Swap;
#define FUNCS(X) X(DestroyDevice) X(GetDeviceQueue) X(GetDeviceQueue2) X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(QueuePresentKHR) \
	X(GetSwapchainImagesKHR) X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(AllocateMemory) X(FreeMemory) X(BindBufferMemory) X(MapMemory) \
	X(CreateCommandPool) X(DestroyCommandPool) X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(CmdPipelineBarrier) X(CmdCopyBufferToImage) \
	X(CreateFence) X(DestroyFence) X(WaitForFences) X(ResetFences) X(CreateSemaphore) X(DestroySemaphore) X(QueueSubmit) X(DeviceWaitIdle) X(GetFenceStatus) X(CmdCopyImageToBuffer)
typedef struct {
	void* Key; VkDevice Device; PFN_vkGetDeviceProcAddr Gdpa; PFN_vkSetDeviceLoaderData SetData;
#define DECL(n) PFN_vk##n n;
	FUNCS(DECL)
	VkPhysicalDevice Phys; PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR Caps;
	VkPhysicalDeviceMemoryProperties Mem;
	VkQueueFamilyProperties Family[16]; uint32_t FamilyCount;
	VkQueue Queue[MAX_Q]; uint32_t QueueFamily[MAX_Q]; uint32_t Queues;
	Swap Sc[4];
} Dev;
