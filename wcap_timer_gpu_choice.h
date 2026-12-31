#pragma once

#define TIMER_GPU_AUTO    0   // default adapter chosen by Windows
#define TIMER_GPU_AMD     1   // first hardware AMD adapter (older ini files)
#define TIMER_GPU_NVIDIA  2   // first hardware NVIDIA adapter (older ini files)
#define TIMER_GPU_ADAPTER 3   // the adapter picked in the Overlay window, found by vendor id and device id

#define TIMER_GPU_CPU     4   // software renderer of Windows (WARP)

static int TimerGpuChoice_Valid(unsigned Choice)
{
	return Choice <= TIMER_GPU_CPU;
}

// SelVendor / SelDevice are used only for TIMER_GPU_ADAPTER
static int TimerGpuChoice_Matches(unsigned Choice, unsigned SelVendor, unsigned SelDevice, unsigned Vendor, unsigned Device, int Software)
{
	if (Software) return 0;
	return (Choice == TIMER_GPU_AMD && Vendor == 0x1002) ||
		(Choice == TIMER_GPU_NVIDIA && Vendor == 0x10DE) ||
		(Choice == TIMER_GPU_ADAPTER && Vendor == SelVendor && Device == SelDevice);
}
