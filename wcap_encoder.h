#pragma once

#include "wcap.h"
#include "wcap_config.h"
#include "wcap_tex_resize.h"
#include "wcap_yuv_convert.h"
#include "wcap_timer_burn.h"
#include "wcap_encoder_diag.h"

#include <d3d11_4.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <strmif.h>

//
// interface
//

#define ENCODER_VIDEO_BUFFER_COUNT 16
#define ENCODER_AUDIO_BUFFER_COUNT 16

typedef struct
{
	DWORD InputWidth;   // width to what input will be cropped
	DWORD InputHeight;  // height to what input will be cropped
	DWORD OutputWidth;  // width of video output
	DWORD OutputHeight; // height of video output
	DWORD FramerateNum; // video output framerate numerator
	DWORD FramerateDen; // video output framerate denumerator
	UINT64 StartTime;   // time in QPC ticks since first call of NewFrame
	DWORD VideoBitrateKbps;      // video bitrate used for encoder, in kbit/s
	BOOL RateControlFallback;    // encoder refused selected rate control mode, plain VBR is used

	// fit to size closed-loop control, hardware encoders often do not hit requested bitrate
	ICodecAPI* RateCodec;        // only set in fit mode
	DWORD FitAudioKbps;
	DWORD FitCurrentKbps;        // bitrate encoder is currently asked for
	DWORD FitSteps;
	double FitGain;              // measured output bitrate / requested bitrate
	UINT64 FitPrevTs;
	UINT64 FitPrevBytes;

	IMFAsyncCallback VideoSampleCallback;
	IMFAsyncCallback AudioSampleCallback;
	ID3D11DeviceContext* Context;
	ID3D11Multithread* Multithread;
	IMFSinkWriter* Writer;
	IMFMediaSink* FragmentedSink;  // own sink for H265 fragmented mp4, NULL when Windows writes the file
	int VideoStreamIndex;
	int AudioStreamIndex;

	ID3D11RenderTargetView* InputView;

	TexResize Resize;
	YuvConvert Convert;
	TimerBurn Burn;             // recording timer drawn over the video, only when "Record Timer in Video" is on
	EncoderDiag Diag;           // EncoderDiag=1 in ini: timings in wcap.log
	BOOL FlushEachSlot;         // FlushEachSlot=0 in ini skips ID3D11DeviceContext_Flush after every slot (experiment)

	YuvConvertOutput  CleanOutput;     // converted frame without the timer, only with the timer in the video: repeated frames start from it
	BOOL              CleanReady;
	YuvConvertOutput  ConvertOutput[ENCODER_VIDEO_BUFFER_COUNT];
	IMFSample*        VideoSample[ENCODER_VIDEO_BUFFER_COUNT];
	_Atomic(uint64_t) VideoSampleAvailable;

	BOOL   VideoDiscontinuity;
	BOOL   VideoHasFrame;       // InputTexture holds a valid frame
	UINT64 VideoNextSlot;       // constant-framerate output: index of next frame slot to emit
	BOOL   VideoRepeating;      // currently repeating last frame because capture delivers nothing
	BOOL   VideoVfr;            // variable framerate: slots without new frames are written as one long sample instead of many repeated ones
	BOOL   VideoPending;        // VFR: the picture in the input texture was not emitted yet, it waits for the next frame (or Encoder_Update) to know how long it lasts
	BOOL   VideoOutputCurrent;  // ConvertOutput[VideoLastIndex] (CleanOutput when the timer is overlaid on YUV) holds the converted version of the current input texture
	DWORD  VideoLastIndex;
	BOOL   VideoBehind;         // encoder is busy, some slots are still waiting for free buffer
	BOOL   Stopping;            // recording is being stopped, waiting for audio buffers must not block for long
	BOOL   AudioAbandoned;      // while stopping sink writer did not release audio buffers in time, remaining audio is dropped
	UINT32 VideoRepeatCount;
	UINT64 VideoLastTime;

	IMFTransform*     Resampler;
	IMFSample*        AudioSample[ENCODER_AUDIO_BUFFER_COUNT];
	_Atomic(uint64_t) AudioSampleAvailable;

	IMFSample*      AudioInputSample;
	DWORD           AudioFrameSize;
	DWORD           AudioSampleRate;
}
Encoder;

typedef struct
{
	DWORD Width;
	DWORD Height;
	DWORD FramerateNum;
	DWORD FramerateDen;
	WAVEFORMATEX* AudioFormat;
	Config* Config;
}
EncoderConfig;

static void Encoder_Init(Encoder* Encoder);
static BOOL Encoder_Start(Encoder* Encoder, ID3D11Device* Device, LPWSTR FileName, const EncoderConfig* Config);

// quiet check without messages: is there a video encoder for the codec of the settings. Hardware: on the adapter with this LUID (NULL = any),
// otherwise the software (CPU) one. When it cannot be checked, true is returned
static bool Encoder_Available(const LUID* Luid, const Config* C, bool Hardware);
static void Encoder_Stop(Encoder* Encoder);

static BOOL Encoder_NewFrame(Encoder* Encoder, ID3D11Texture2D* Texture, RECT Rect, UINT64 Time, UINT64 TimePeriod);
static void Encoder_NewSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod);
static void Encoder_Update(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod);

// emits all remaining video slots up to given time, call before Encoder_Stop so video is as long as audio
static void Encoder_FlushVideo(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod);
static void Encoder_GetStats(Encoder* Encoder, DWORD* Bitrate, DWORD* LengthMsec, UINT64* FileSize);

// fit mode only: corrects bitrate requested from encoder so that remaining budget lasts until planned end, call often, it limits itself
static void Encoder_FitUpdate(Encoder* Encoder, UINT64 FileBytes, UINT64 BudgetBytes, double PlannedSec);

//
// implementation
//

#include <evr.h>
#include <cguid.h>
#include <mfapi.h>
#include <mferror.h>
#include <codecapi.h>
#include <wmcodecdsp.h>

#include "wcap_fmp4_sink.h"

// lowest quantizer encoder may use in Fit to Size mode (lower = better quality and more bits, 0..51)
#define FIT_MIN_QP 10

#define MFT64(high, low) (((UINT64)high << 32) | (low))

static HRESULT STDMETHODCALLTYPE Encoder__QueryInterface(IMFAsyncCallback* this, REFIID riid, void** Object)
{
	if (Object == NULL)
	{
		return E_POINTER;
	}
	if (IsEqualGUID(&IID_IUnknown, riid) || IsEqualGUID(&IID_IMFAsyncCallback, riid))
	{
		*Object = this;
		return S_OK;
	}
	return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Encoder__AddRef(IMFAsyncCallback* this)
{
	return 1;
}

static ULONG STDMETHODCALLTYPE Encoder__Release(IMFAsyncCallback* this)
{
	return 1;
}

static HRESULT STDMETHODCALLTYPE Encoder__GetParameters(IMFAsyncCallback* this, DWORD* Flags, DWORD* Queue)
{
	*Flags = 0;
	*Queue = MFASYNC_CALLBACK_QUEUE_MULTITHREADED;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Encoder__VideoInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
	Encoder* Enc = CONTAINING_RECORD(this, Encoder, VideoSampleCallback);

	IUnknown* Object;
	IMFSample* Sample;

	HR(IMFAsyncResult_GetObject(Result, &Object));
	HR(IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample));
	IUnknown_Release(Object);
	// keep Sample object reference count incremented to reuse for new frame submission

	for (size_t Index = 0; Index < ARRAYSIZE(Enc->VideoSample); Index++)
	{
		if (Sample == Enc->VideoSample[Index])
		{
			atomic_fetch_or(&Enc->VideoSampleAvailable, 1ULL << Index);
			WakeByAddressSingle((PVOID)&Enc->VideoSampleAvailable);
			break;
		}
	}

	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Encoder__AudioInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
	Encoder* Enc = CONTAINING_RECORD(this, Encoder, AudioSampleCallback);

	IUnknown* Object;
	IMFSample* Sample;

	HR(IMFAsyncResult_GetObject(Result, &Object));
	HR(IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample));
	IUnknown_Release(Object);
	// keep Sample object reference count incremented to reuse for new sample submission

	for (size_t Index = 0; Index < ARRAYSIZE(Enc->AudioSample); Index++)
	{
		if (Sample == Enc->AudioSample[Index])
		{
			atomic_fetch_or(&Enc->AudioSampleAvailable, 1ULL << Index);
			WakeByAddressSingle((PVOID)&Enc->AudioSampleAvailable);
			break;
		}
	}

	return S_OK;
}

static IMFAsyncCallbackVtbl Encoder__VideoSampleCallbackVtbl =
{
	.QueryInterface = &Encoder__QueryInterface,
	.AddRef         = &Encoder__AddRef,
	.Release        = &Encoder__Release,
	.GetParameters  = &Encoder__GetParameters,
	.Invoke         = &Encoder__VideoInvoke,
};

static IMFAsyncCallbackVtbl Encoder__AudioSampleCallbackVtbl =
{
	.QueryInterface = &Encoder__QueryInterface,
	.AddRef         = &Encoder__AddRef,
	.Release        = &Encoder__Release,
	.GetParameters  = &Encoder__GetParameters,
	.Invoke         = &Encoder__AudioInvoke,
};

static void Encoder__OutputAudioSamples(Encoder* Encoder)
{
	for (;;)
	{
		// we don't want to drop any audio frames, so wait for available sample/buffer
		uint64_t Available = atomic_load(&Encoder->AudioSampleAvailable);
		while (Available == 0)
		{
			uint64_t Zero = 0;
			// bounded wait: sink writer can hold audio buffers until video catches up (or until Finalize),
			// infinite wait here freezes the UI thread forever, so give up and drop the remaining audio instead
			if (!WaitOnAddress((PVOID)&Encoder->AudioSampleAvailable, &Zero, sizeof(Zero), 2000) && GetLastError() == ERROR_TIMEOUT)
			{
				Log(L"Encoder: TIMEOUT waiting for free audio buffer (sink writer holds all %d), dropping audio", ENCODER_AUDIO_BUFFER_COUNT);
				if (Encoder->Stopping)
				{
					// one timeout while stopping is enough, do not wait again for every remaining chunk
					Encoder->AudioAbandoned = TRUE;
				}
				return;
			}
			Available = atomic_load(&Encoder->AudioSampleAvailable);
		}

		DWORD Index;
		_BitScanForward64(&Index, Available);

		IMFSample* Sample = Encoder->AudioSample[Index];

		DWORD Status;
		MFT_OUTPUT_DATA_BUFFER Output = { .dwStreamID = 0, .pSample = Sample };
		HRESULT hr = IMFTransform_ProcessOutput(Encoder->Resampler, 0, 1, &Output, &Status);
		if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
		{
			// no output is available
			break;
		}
		Assert(SUCCEEDED(hr));

		atomic_fetch_and(&Encoder->AudioSampleAvailable, ~(1ULL << Index));

		IMFTrackedSample* Tracked;
		HR(IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked));
		HR(IMFTrackedSample_SetAllocator(Tracked, &Encoder->AudioSampleCallback, (IUnknown*)Tracked));

		HR(IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->AudioStreamIndex, Sample));

		IMFSample_Release(Sample);
		IMFTrackedSample_Release(Tracked);
	}
}

void Encoder_Init(Encoder* Encoder)
{
	HR(MFStartup(MF_VERSION, MFSTARTUP_LITE));
	Encoder->VideoSampleCallback.lpVtbl = &Encoder__VideoSampleCallbackVtbl;
	Encoder->AudioSampleCallback.lpVtbl = &Encoder__AudioSampleCallbackVtbl;
}

bool Encoder_Available(const LUID* Luid, const Config* C, bool Hardware)
{
	const GUID* Input = &MFVideoFormat_NV12;
	const GUID* Codec;
	if (C->VideoCodec == CONFIG_VIDEO_H264)
	{
		Codec = &MFVideoFormat_H264;
	}
	else if (C->VideoCodec == CONFIG_VIDEO_H265)
	{
		Codec = &MFVideoFormat_HEVC;
		if (C->VideoProfile == CONFIG_VIDEO_MAIN_10) Input = &MFVideoFormat_P010;
	}
	else if (C->VideoCodec == CONFIG_VIDEO_AV1)
	{
		Codec = &MFVideoFormat_AV1;
		if (C->VideoProfile == CONFIG_VIDEO_MAIN_10) Input = &MFVideoFormat_P010;
	}
	else
	{
		return true;
	}

	MFT_REGISTER_TYPE_INFO InputType = { MFMediaType_Video, *Input };
	MFT_REGISTER_TYPE_INFO OutputType = { MFMediaType_Video, *Codec };

	IMFAttributes* Attributes = NULL;
	if (FAILED(MFCreateAttributes(&Attributes, 1)))
	{
		return true;
	}

	UINT32 Flags = MFT_ENUM_FLAG_SORTANDFILTER;
	if (Hardware)
	{
		if (Luid)
		{
			IMFAttributes_SetBlob(Attributes, &MFT_ENUM_ADAPTER_LUID, (UINT8*)Luid, sizeof(*Luid));
		}
		Flags |= MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE;
	}
	else
	{
		Flags |= MFT_ENUM_FLAG_SYNCMFT;
	}

	UINT32 Count = 0;
	IMFActivate** Activate = NULL;
	bool Ok = SUCCEEDED(MFTEnum2(MFT_CATEGORY_VIDEO_ENCODER, Flags, &InputType, &OutputType, Attributes, &Activate, &Count)) && Count != 0;
	if (Activate)
	{
		for (UINT32 i = 0; i != Count; i++)
		{
			IMFActivate_Release(Activate[i]);
		}
		CoTaskMemFree(Activate);
	}
	IMFAttributes_Release(Attributes);
	return Ok;
}

BOOL Encoder_Start(Encoder* Encoder, ID3D11Device* Device, LPWSTR FileName, const EncoderConfig* Config)
{
	ID3D11DeviceContext* Context;
	ID3D11Device_GetImmediateContext(Device, &Context);

	ID3D11Multithread* Multithread;

	// it is very unclear if this is needed or not, it used to be that D3D11 debug runtime
	// was complaining if this is not done, but nowadays it doesn't complain anymore? very confusing
	HR(ID3D11DeviceContext_QueryInterface(Context, &IID_ID3D11Multithread, &Multithread));
	ID3D11Multithread_SetMultithreadProtected(Multithread, TRUE);

	DWORD InputWidth = Config->Width;
	DWORD InputHeight = Config->Height;
	DWORD OutputWidth = Config->Config->VideoMaxWidth;
	DWORD OutputHeight = Config->Config->VideoMaxHeight;

	if (OutputWidth != 0 && OutputHeight == 0)
	{
		// limit max width
		if (OutputWidth < InputWidth)
		{
			OutputHeight = InputHeight * OutputWidth / InputWidth;
		}
		else
		{
			OutputWidth = InputWidth;
			OutputHeight = InputHeight;
		}
	}
	else if (OutputWidth == 0 && OutputHeight != 0)
	{
		// limit max height
		if (OutputHeight < InputHeight)
		{
			OutputWidth = InputWidth * OutputHeight / InputHeight;
		}
		else
		{
			OutputWidth = InputWidth;
			OutputHeight = InputHeight;
		}
	}
	else if (OutputWidth != 0 && OutputHeight != 0)
	{
		// limit max width and max height
		if (OutputWidth * InputHeight < OutputHeight * InputWidth)
		{
			if (OutputWidth < InputWidth)
			{
				OutputHeight = InputHeight * OutputWidth / InputWidth;
			}
			else
			{
				OutputWidth = InputWidth;
				OutputHeight = InputHeight;
			}
		}
		else
		{
			if (OutputHeight < InputHeight)
			{
				OutputWidth = InputWidth * OutputHeight / InputHeight;
			}
			else
			{
				OutputWidth = InputWidth;
				OutputHeight = InputHeight;
			}
		}
	}
	else
	{
		// use original size
		OutputWidth = InputWidth;
		OutputHeight = InputHeight;
	}

	// must be multiple of 2, round upwards
	InputWidth = (InputWidth + 1) & ~1;
	InputHeight = (InputHeight + 1) & ~1;
	OutputWidth = (OutputWidth + 1) & ~1;
	OutputHeight = (OutputHeight + 1) & ~1;

	BOOL Result = FALSE;
	IMFSinkWriter* Writer = NULL;
	IMFTransform* Resampler = NULL;
	IMFAttributes* WriterAttributes = NULL;
	IMFMediaType* AudioType = NULL;
	HRESULT hr;

	Encoder->FragmentedSink = NULL;

	Encoder->VideoStreamIndex = -1;
	Encoder->AudioStreamIndex = -1;

	const GUID* Container;
	const GUID* Codec;
	UINT32 Profile;
	const GUID* VideoInputFormat;
	if (Config->Config->VideoCodec == CONFIG_VIDEO_H264)
	{
		VideoInputFormat = &MFVideoFormat_NV12;
		Container = Config->Config->FragmentedOutput ? &MFTranscodeContainerType_FMPEG4 : &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_H264;
		Profile = ((UINT32[]) { eAVEncH264VProfile_Base, eAVEncH264VProfile_Main, eAVEncH264VProfile_High })[Config->Config->VideoProfile];
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_H265 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN)
	{
		VideoInputFormat = &MFVideoFormat_NV12;
		Container = Config->Config->FragmentedOutput ? &MFTranscodeContainerType_FMPEG4 : &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_HEVC;
		Profile = eAVEncH265VProfile_Main_420_8;
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_H265 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN_10)
	{
		VideoInputFormat = &MFVideoFormat_P010;
		Container = Config->Config->FragmentedOutput ? &MFTranscodeContainerType_FMPEG4 : &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_HEVC;
		Profile = eAVEncH265VProfile_Main_420_10;
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_AV1 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN)
	{
		VideoInputFormat = &MFVideoFormat_NV12;
		Container = Config->Config->FragmentedOutput ? &MFTranscodeContainerType_FMPEG4 : &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_AV1;
		Profile = eAVEncAV1VProfile_Main_420_8;
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_AV1 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN_10)
	{
		VideoInputFormat = &MFVideoFormat_P010;
		Container = Config->Config->FragmentedOutput ? &MFTranscodeContainerType_FMPEG4 : &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_AV1;
		Profile = eAVEncAV1VProfile_Main_420_10;
	}
	else
	{
		Assert(0);
	}

	// effective video bitrate in kbit/s
	DWORD VideoBitrateKbps = Config->Config->VideoBitrate;
	Encoder->FitAudioKbps = 0;
	if (Config->Config->VideoRateMode == CONFIG_RATE_FIT)
	{
		// budget = size minus 3% container overhead, spread over planned duration, minus audio
		UINT64 TotalKbps = (UINT64)(Config->Config->FitSizeMB * 8.0 * 1024.0 * 0.97 / (double)Config->Config->FitDurationSec);
		UINT64 AudioKbps = 0;
		if (Config->AudioFormat)
		{
			AudioKbps = Config->Config->AudioCodec == CONFIG_AUDIO_AAC ? Config->Config->AudioBitrate : 600;
		}
		VideoBitrateKbps = (DWORD)(TotalKbps > AudioKbps + 100 ? TotalKbps - AudioKbps : 100);
		Encoder->FitAudioKbps = (DWORD)AudioKbps;
	}

	Encoder->VideoBitrateKbps = VideoBitrateKbps;
#define QP_MODE_CEILING_KBPS 100000
	Encoder->RateControlFallback = FALSE;
	Encoder->RateCodec = NULL;
	Encoder->FitCurrentKbps = VideoBitrateKbps;
	Encoder->FitSteps = 0;
	Encoder->FitGain = 0.0;
	Encoder->FitPrevTs = 0;
	Encoder->FitPrevBytes = 0;

	// make sure MFT video encoder exists, some vendors wrongly allow SinkWriter to be created for invalid configuration
	{
		bool Ok = false;

		MFT_REGISTER_TYPE_INFO InputType = { MFMediaType_Video, *VideoInputFormat };
		MFT_REGISTER_TYPE_INFO OutputType = { MFMediaType_Video, *Codec };

		IMFAttributes* EnumAttributes;
		HR(MFCreateAttributes(&EnumAttributes, 1));

		UINT32 Flags = MFT_ENUM_FLAG_SORTANDFILTER;

		if (Config_UseHardwareEncoder(Config->Config))
		{
			IDXGIDevice* DxgiDevice;
			HR(ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void**)&DxgiDevice));

			IDXGIAdapter* DxgiAdapter;
			HR(IDXGIDevice_GetAdapter(DxgiDevice, &DxgiAdapter));
			IDXGIDevice_Release(DxgiDevice);

			DXGI_ADAPTER_DESC AdapterDesc;
			IDXGIAdapter_GetDesc(DxgiAdapter, &AdapterDesc);
			IDXGIAdapter_Release(DxgiAdapter);

			HR(IMFAttributes_SetBlob(EnumAttributes, &MFT_ENUM_ADAPTER_LUID, (UINT8*)&AdapterDesc.AdapterLuid, sizeof(AdapterDesc.AdapterLuid)));

			Flags |= MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE;
		}
		else
		{
			Flags |= MFT_ENUM_FLAG_SYNCMFT;
		}

		UINT32 ActivateCount = 0;
		IMFActivate** Activate = NULL;
		if (SUCCEEDED(MFTEnum2(MFT_CATEGORY_VIDEO_ENCODER, Flags, &InputType, &OutputType, EnumAttributes, &Activate, &ActivateCount)) && ActivateCount != 0)
		{
			Ok = true;
		}

		if (Activate)
		{
			for (size_t ActivateIndex = 0; ActivateIndex != ActivateCount; ActivateIndex++)
			{
				IMFActivate_Release(Activate[ActivateIndex]);
			}
			CoTaskMemFree(Activate);
		}
		IMFAttributes_Release(EnumAttributes);

		if (!Ok)
		{
			MessageBoxW(NULL, TR(L"Cannot find video encoder!", L"Не удалось найти видеоэнкодер!"), WCAP_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// https://github.com/mpv-player/mpv/blob/release/0.38/video/csputils.c#L150-L153
	bool IsHD = (OutputWidth >= 1280) || (OutputHeight > 576)
		|| Config->Config->VideoCodec == CONFIG_VIDEO_H265
		|| Config->Config->VideoCodec == CONFIG_VIDEO_AV1;

	// Windows fragmented mp4 writer refuses HEVC, our own sink is used for it
	BOOL OwnSink = Config->Config->FragmentedOutput && Config->Config->VideoCodec == CONFIG_VIDEO_H265;

	if (Config->AudioFormat)
	{
		HR(MFCreateMediaType(&AudioType));
		HR(IMFMediaType_SetGUID(AudioType, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio));
		HR(IMFMediaType_SetGUID(AudioType, &MF_MT_SUBTYPE, &((GUID[]){ MFAudioFormat_AAC, MFAudioFormat_FLAC })[Config->Config->AudioCodec]));
		HR(IMFMediaType_SetUINT32(AudioType, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
		HR(IMFMediaType_SetUINT32(AudioType, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate));
		HR(IMFMediaType_SetUINT32(AudioType, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels));
		if (Config->Config->AudioCodec == CONFIG_AUDIO_AAC)
		{
			HR(IMFMediaType_SetUINT32(AudioType, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Config->Config->AudioBitrate * 1000 / 8));
		}
	}

	// output file
	{
		IMFAttributes* Attributes;
		HR(MFCreateAttributes(&Attributes, 4));
		if (Config_UseHardwareEncoder(Config->Config))
		{
			HR(IMFAttributes_SetUINT32(Attributes, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));

			UINT Token;
			IMFDXGIDeviceManager* Manager;
			HR(MFCreateDXGIDeviceManager(&Token, &Manager));
			HR(IMFDXGIDeviceManager_ResetDevice(Manager, (IUnknown*)Device, Token));
			HR(IMFAttributes_SetUnknown(Attributes, &MF_SINK_WRITER_D3D_MANAGER, (IUnknown*)Manager));

			IMFDXGIDeviceManager_Release(Manager);
		}
		HR(IMFAttributes_SetUINT32(Attributes, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE));
		HR(IMFAttributes_SetGUID(Attributes, &MF_TRANSCODE_CONTAINERTYPE, Container));

		WriterAttributes = Attributes;

		// with our own sink the writer is created below, when the video type is known
		if (!OwnSink)
		{
			hr = MFCreateSinkWriterFromURL(FileName, NULL, Attributes, &Writer);
			if (FAILED(hr))
			{
				Log(L"Encoder_Start: MFCreateSinkWriterFromURL hr=0x%08X", (unsigned)hr);
				MessageBoxW(NULL, TR(L"Cannot create output mp4 file!", L"Не удалось создать выходной mp4-файл!"), WCAP_TITLE, MB_ICONERROR);
				goto bail;
			}
		}
	}

	// video output type
	{
		IMFMediaType* Type;
		HR(MFCreateMediaType(&Type));

		HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video));
		HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Codec));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_MPEG2_PROFILE, Profile));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_CHROMA_SITING, MFVideoChromaSubsampling_MPEG2));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Wide));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_PRIMARIES, IsHD ? MFVideoPrimaries_BT709 : MFVideoPrimaries_SMPTE170M));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_YUV_MATRIX, IsHD ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_TRANSFER_FUNCTION, Config->Config->VideoCodec == CONFIG_VIDEO_H265 ? MFVideoTransFunc_709 : MFVideoPrimaries_BT709));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, MFT64(Config->FramerateNum, Config->FramerateDen)));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, MFT64(OutputWidth, OutputHeight)));
		// constant QP must not be limited by the bitrate field: NVIDIA encoder keeps the average near it even when QP is accepted
		// (recording sat flat at 8.0 Mbit/s). The field only needs to be a high ceiling then
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, (Config->Config->VideoRateMode == CONFIG_RATE_QP ? QP_MODE_CEILING_KBPS : VideoBitrateKbps) * 1000));

		if (OwnSink)
		{
			hr = Fmp4Sink_Create(FileName, Type, AudioType, &Encoder->FragmentedSink);
			if (SUCCEEDED(hr))
			{
				hr = MFCreateSinkWriterFromMediaSink(Encoder->FragmentedSink, WriterAttributes, &Writer);
			}
			Encoder->VideoStreamIndex = 0;
			Encoder->AudioStreamIndex = AudioType ? 1 : -1;
			Log(L"Encoder_Start: own fragmented mp4 writer for H265, hr=0x%08X", (unsigned)hr);
		}
		else
		{
			hr = IMFSinkWriter_AddStream(Writer, Type, &Encoder->VideoStreamIndex);
		}
		IMFMediaType_Release(Type);

		if (FAILED(hr))
		{
			Log(L"Encoder_Start: cannot add video stream, hr=0x%08X", (unsigned)hr);
			MessageBoxW(NULL, TR(L"Cannot configure video encoder!", L"Не удалось настроить видеоэнкодер!"), WCAP_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// video input type, NV12 or P010 format
	{
		IMFMediaType* Type;
		HR(MFCreateMediaType(&Type));
		HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video));
		HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, VideoInputFormat));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, MFT64(Config->FramerateNum, Config->FramerateDen)));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, MFT64(OutputWidth, OutputHeight)));

		// without color info on the input the HEVC encoder can mark 10-bit SDR video as HDR (BT2020 + PQ)
		if (Config->Config->VideoCodec == CONFIG_VIDEO_H265)
		{
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Wide));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709));
		}

		// our own fmp4 sink takes VPS/SPS/PPS from the output type, so the encoder has to know the
		// rate control mode before it builds them, otherwise PPS does not match the frames
		IMFAttributes* Params = NULL;
		if (OwnSink && (Config->Config->VideoRateMode == CONFIG_RATE_QP || Config->Config->VideoRateMode == CONFIG_RATE_QUALITY))
		{
			HR(MFCreateAttributes(&Params, 4));
			HR(IMFAttributes_SetUINT32(Params, &CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_Quality));
			if (Config->Config->VideoRateMode == CONFIG_RATE_QP)
			{
				HR(IMFAttributes_SetUINT64(Params, &CODECAPI_AVEncVideoEncodeQP, Config->Config->VideoQp));
				HR(IMFAttributes_SetUINT32(Params, &CODECAPI_AVEncCommonMaxBitRate, QP_MODE_CEILING_KBPS * 1000));
				HR(IMFAttributes_SetUINT32(Params, &CODECAPI_AVEncCommonMeanBitRate, QP_MODE_CEILING_KBPS * 1000));
			}
			else
			{
				HR(IMFAttributes_SetUINT32(Params, &CODECAPI_AVEncCommonQuality, Config->Config->VideoQuality));
			}
		}

		hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->VideoStreamIndex, Type, Params);
		if (Params)
		{
			Log(L"Encoder_Start: rate control passed with the input type, hr=0x%08X", (unsigned)hr);
			IMFAttributes_Release(Params);
		}
		IMFMediaType_Release(Type);

		if (FAILED(hr))
		{
			MessageBoxW(NULL, TR(L"Cannot configure video encoder input!", L"Не удалось настроить вход видеоэнкодера!"), WCAP_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// video encoder parameters
	{
		ICodecAPI* Codec;
		HR(IMFSinkWriter_GetServiceForStream(Writer, 0, &GUID_NULL, &IID_ICodecAPI, (LPVOID*)&Codec));

		BOOL ModeSet = FALSE;
		BOOL QpCapOnly = FALSE;
		VARIANT Bitrate = { .vt = VT_UI4, .ulVal = VideoBitrateKbps * 1000 };

		if (Config->Config->VideoRateMode == CONFIG_RATE_QUALITY)
		{
			// constant quality, not every (especially hardware) encoder supports it
			VARIANT RateControl = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_Quality };
			HRESULT hrMode = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &RateControl);
			Log(L"Rate control Quality: set mode hr=0x%08X", (unsigned)hrMode);
			if (SUCCEEDED(hrMode))
			{
				VARIANT Quality = { .vt = VT_UI4, .ulVal = Config->Config->VideoQuality };
				HRESULT hrQuality = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonQuality, &Quality);
				Log(L"Rate control Quality: set quality=%u hr=0x%08X", (unsigned)Quality.ulVal, (unsigned)hrQuality);
				ModeSet = SUCCEEDED(hrQuality);

				VARIANT Got = { 0 };
				if (SUCCEEDED(ICodecAPI_GetValue(Codec, &CODECAPI_AVEncCommonQuality, &Got)))
				{
					Log(L"Rate control Quality: encoder reports quality=%u", (unsigned)Got.ulVal);
				}
			}
		}
		else if (Config->Config->VideoRateMode == CONFIG_RATE_QP)
		{
			UINT64 Qp = Config->Config->VideoQp;

			VARIANT RateControl = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_Quality };
			HRESULT hrMode = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &RateControl);

			// AVEncVideoEncodeQP is one value for all frame types. NVIDIA encoder answers E_INVALIDARG when I, P and B values are packed into it
			// (that is the format of AVEncVideoEncodeFrameTypeQP), so the plain value goes first, packed one is tried as the next variant
			VARIANT EncodeQp = { .vt = VT_UI8, .ullVal = Qp };
			HRESULT hrQp = SUCCEEDED(hrMode) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncVideoEncodeQP, &EncodeQp) : hrMode;
			Log(L"Rate control Constant QP=%u: mode hr=0x%08X, EncodeQP hr=0x%08X", (unsigned)Qp, (unsigned)hrMode, (unsigned)hrQp);

			if (FAILED(hrQp) && SUCCEEDED(hrMode))
			{
				VARIANT FrameQp = { .vt = VT_UI8, .ullVal = Qp | (Qp << 16) | (Qp << 32) };
				hrQp = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncVideoEncodeFrameTypeQP, &FrameQp);
				Log(L"Rate control Constant QP=%u: FrameTypeQP hr=0x%08X", (unsigned)Qp, (unsigned)hrQp);
			}
			ModeSet = SUCCEEDED(hrQp);

			if (ModeSet)
			{
				// no bitrate ceiling below the quality asked for; not every encoder takes it, then nothing changes
				VARIANT Ceiling = { .vt = VT_UI4, .ulVal = QP_MODE_CEILING_KBPS * 1000 };
				HRESULT hrMax = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMaxBitRate, &Ceiling);
				HRESULT hrMean = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMeanBitRate, &Ceiling);
				Log(L"Rate control Constant QP: bitrate ceiling %u kbit/s, max hr=0x%08X, mean hr=0x%08X", (unsigned)QP_MODE_CEILING_KBPS, (unsigned)hrMax, (unsigned)hrMean);
			}

			if (!ModeSet)
			{
				// encoder has no constant QP: peak constrained VBR with high bitrate ceiling and QP cap,
				// encoder cannot compress harder than given QP until bitrate ceiling is reached
				VARIANT CapMode = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_PeakConstrainedVBR };
				VARIANT MaxBitrate = { .vt = VT_UI4, .ulVal = VideoBitrateKbps * 1000 * 2 };
				VARIANT MaxQp = { .vt = VT_UI4, .ulVal = (UINT32)Qp };
				HRESULT hrCap = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &CapMode);
				HRESULT hrMean = SUCCEEDED(hrCap) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMeanBitRate, &Bitrate) : hrCap;
				HRESULT hrPeak = SUCCEEDED(hrMean) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMaxBitRate, &MaxBitrate) : hrMean;
				HRESULT hrMaxQp = SUCCEEDED(hrPeak) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncVideoMaxQP, &MaxQp) : hrPeak;
				Log(L"Constant QP is not supported, trying VBR with QP cap: mode=0x%08X mean=0x%08X peak=0x%08X maxqp=0x%08X",
					(unsigned)hrCap, (unsigned)hrMean, (unsigned)hrPeak, (unsigned)hrMaxQp);
				ModeSet = SUCCEEDED(hrMaxQp);
				QpCapOnly = ModeSet;   // this is VBR around the bitrate, not constant QP: user is told
			}
		}
		else if (Config->Config->VideoRateMode == CONFIG_RATE_FIT)
		{
			// mean bitrate from size budget, peak limited so bursts cannot eat the whole budget
			VARIANT RateControl = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_PeakConstrainedVBR };
			VARIANT MaxBitrate = { .vt = VT_UI4, .ulVal = VideoBitrateKbps * 1000 / 2 * 3 };
			HRESULT hrMode = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &RateControl);
			HRESULT hrMean = SUCCEEDED(hrMode) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMeanBitRate, &Bitrate) : hrMode;
			HRESULT hrMax = SUCCEEDED(hrMean) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMaxBitRate, &MaxBitrate) : hrMean;
			Log(L"Rate control Fit (PeakConstrainedVBR) %u kbit/s: mode hr=0x%08X, mean hr=0x%08X, max hr=0x%08X",
				(unsigned)VideoBitrateKbps, (unsigned)hrMode, (unsigned)hrMean, (unsigned)hrMax);
			ModeSet = SUCCEEDED(hrMax);

			if (ModeSet)
			{
				// static picture: encoder stops spending bits at its own quality ceiling and the budget stays unused.
				// lower minimum quantizer lets it spend the leftover on quality, mean bitrate is still kept by FitUpdate.
				// not every encoder accepts it, then nothing changes
				VARIANT MinQp = { .vt = VT_UI4, .ulVal = FIT_MIN_QP };
				HRESULT hrMinQp = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncVideoMinQP, &MinQp);
				Log(L"Rate control Fit: MinQP=%u hr=0x%08X", (unsigned)FIT_MIN_QP, (unsigned)hrMinQp);
			}

			if (!ModeSet)
			{
				// encoder has no peak constrained VBR, CBR follows requested bitrate more closely on most hardware encoders
				VARIANT Cbr = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_CBR };
				HRESULT hrCbr = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &Cbr);
				HRESULT hrCbrMean = SUCCEEDED(hrCbr) ? ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMeanBitRate, &Bitrate) : hrCbr;
				Log(L"Rate control Fit (CBR) %u kbit/s: mode hr=0x%08X, mean hr=0x%08X", (unsigned)VideoBitrateKbps, (unsigned)hrCbr, (unsigned)hrCbrMean);
				ModeSet = SUCCEEDED(hrCbrMean);
			}
		}

		Encoder->RateControlFallback = QpCapOnly || (!ModeSet && Config->Config->VideoRateMode != CONFIG_RATE_BITRATE);

		if (!ModeSet)
		{
			// plain VBR, also used as fallback when encoder rejected the modes above
			VARIANT RateControl = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_UnconstrainedVBR };
			ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &RateControl);
			// some MFT encoders override MF_MT_AVG_BITRATE setting with this one
			ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMeanBitRate, &Bitrate);
		}

		// set GOP size to 4 seconds; own fragmented writer cuts at key frames, so 2 seconds there to lose less in a crash
		VARIANT GopSize = { .vt = VT_UI4, .ulVal = MUL_DIV_ROUND_UP(OwnSink ? 2 : 4, Config->FramerateNum, Config->FramerateDen) };
		HRESULT hrGop = ICodecAPI_SetValue(Codec, &CODECAPI_AVEncMPVGOPSize, &GopSize);
		Log(L"Encoder_Start: GOP %u frames, hr=0x%08X", (unsigned)GopSize.ulVal, (unsigned)hrGop);

		// disable low latency, for higher quality & better performance
		VARIANT LowLatency = { .vt = VT_BOOL, .boolVal = VARIANT_FALSE };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVLowLatencyMode, &LowLatency);

		// enable 2 B-frames, for better compression
		VARIANT Bframes = { .vt = VT_UI4, .ulVal = 2 };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVEncMPVDefaultBPictureCount, &Bframes);

		if (Config->Config->VideoRateMode == CONFIG_RATE_FIT)
		{
			// keep it to adjust bitrate while recording
			Encoder->RateCodec = Codec;
		}
		else
		{
			ICodecAPI_Release(Codec);
		}
	}

	if (Config->AudioFormat)
	{
		HR(CoCreateInstance(&CLSID_CResamplerMediaObject, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (LPVOID*)&Resampler));

		// audio resampler input
		{
			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(MFInitMediaTypeFromWaveFormatEx(Type, Config->AudioFormat, sizeof(*Config->AudioFormat) + Config->AudioFormat->cbSize));
			HR(IMFTransform_SetInputType(Resampler, 0, Type, 0));
			IMFMediaType_Release(Type);
		}

		// audio resampler output
		{
			WAVEFORMATEX Format =
			{
				.wFormatTag = WAVE_FORMAT_PCM,
				.nChannels = (WORD)Config->Config->AudioChannels,
				.nSamplesPerSec = Config->Config->AudioSamplerate,
				.wBitsPerSample = sizeof(short) * 8,
			};
			Format.nBlockAlign = Format.nChannels * Format.wBitsPerSample / 8;
			Format.nAvgBytesPerSec = Format.nSamplesPerSec * Format.nBlockAlign;

			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(MFInitMediaTypeFromWaveFormatEx(Type, &Format, sizeof(Format)));
			HR(IMFTransform_SetOutputType(Resampler, 0, Type, 0));
			IMFMediaType_Release(Type);
		}

		HR(IMFTransform_ProcessMessage(Resampler, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));

		// audio output type
		if (!OwnSink)
		{
			hr = IMFSinkWriter_AddStream(Writer, AudioType, &Encoder->AudioStreamIndex);
			if (FAILED(hr))
			{
				MessageBoxW(NULL, TR(L"Cannot configure audio encoder output!", L"Не удалось настроить выход аудиоэнкодера!"), WCAP_TITLE, MB_ICONERROR);
				goto bail;
			}
		}

		// audio input type
		{
			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels));

			hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->AudioStreamIndex, Type, NULL);
			IMFMediaType_Release(Type);

			if (FAILED(hr))
			{
				MessageBoxW(NULL, TR(L"Cannot configure audio encoder input!", L"Не удалось настроить вход аудиоэнкодера!"), WCAP_TITLE, MB_ICONERROR);
				goto bail;
			}
		}
	}

	hr = IMFSinkWriter_BeginWriting(Writer);
	Log(L"Encoder_Start: BeginWriting hr=0x%08X", (unsigned)hr);
	if (FAILED(hr))
	{
		MessageBoxW(NULL, TR(L"Cannot start writing to mp4 file!", L"Не удалось начать запись в mp4-файл!"), WCAP_TITLE, MB_ICONERROR);
		goto bail;
	}

	// input texture
	{
		TexResize_Create(&Encoder->Resize, Device, InputWidth, InputHeight, OutputWidth, OutputHeight, Config->Config->GammaCorrectResize, D3D11_BIND_RENDER_TARGET);

		D3D11_RENDER_TARGET_VIEW_DESC InputViewDesc =
		{
			.Format = DXGI_FORMAT_B8G8R8A8_UNORM,
			.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
		};
		ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource*)Encoder->Resize.InputTexture, &InputViewDesc, &Encoder->InputView);

		FLOAT Black[] = { 0, 0, 0, 0 };
		ID3D11DeviceContext_ClearRenderTargetView(Context, Encoder->InputView, Black);
	}

	// yuv converter
	{
		YuvColorSpace ColorSpace = IsHD ? YuvColorSpace_BT709 : YuvColorSpace_BT601;
		YuvConvert_Create(&Encoder->Convert, Device, Encoder->Resize.OutputTexture, OutputWidth, OutputHeight, ColorSpace, Config->Config->ImprovedColorConversion);

		DXGI_FORMAT ConvertFormat = IsEqualGUID(VideoInputFormat, &MFVideoFormat_NV12) ? DXGI_FORMAT_NV12 : DXGI_FORMAT_P010;

		for (size_t OutputIndex = 0; OutputIndex < ENCODER_VIDEO_BUFFER_COUNT; OutputIndex++)
		{
			YuvConvertOutput_Create(&Encoder->ConvertOutput[OutputIndex], Device, OutputWidth, OutputHeight, ConvertFormat);
			ID3D11Texture2D* ConvertOutputTexture = Encoder->ConvertOutput[OutputIndex].Texture;

			IMFSample* VideoSample;
			HR(MFCreateVideoSampleFromSurface(NULL, &VideoSample));

			IMFMediaBuffer* Buffer;
			HR(MFCreateDXGISurfaceBuffer(&IID_ID3D11Texture2D, (IUnknown*)ConvertOutputTexture, 0, FALSE, &Buffer));

			UINT32 MaxLength;
			HR(IMFMediaBuffer_GetMaxLength(Buffer, &MaxLength));
			HR(IMFMediaBuffer_SetCurrentLength(Buffer, MaxLength));

			HR(IMFSample_AddBuffer(VideoSample, Buffer));
			IMFMediaBuffer_Release(Buffer);

			Encoder->VideoSample[OutputIndex] = VideoSample;
		}

		Encoder->CleanReady = FALSE;
		if (Config->Config->RecordTimer)
		{
			const ConfigOverlay* O = &Config->Config->Overlay;
			Encoder->Burn.Corner = O->TimerCorner;
			Encoder->Burn.ShowClock = Config->Config->ShowTimerClock;
			if (!TimerBurn_Create(&Encoder->Burn, Device, OutputWidth, OutputHeight, O->TimerText, O->TimerOver, O->TimerBack, ColorSpace, Config->Config->ImprovedColorConversion, ConvertFormat))
			{
				Log(L"Encoder_Start: cannot create timer overlay, timer will not be in the video");
			}
			else if (Encoder->Burn.YuvOverlay)
			{
				YuvConvertOutput_Create(&Encoder->CleanOutput, Device, OutputWidth, OutputHeight, ConvertFormat);
				Encoder->CleanReady = TRUE;
			}
		}
	}

	Encoder->InputWidth = Config->Width;
	Encoder->InputHeight = Config->Height;
	Encoder->OutputWidth = OutputWidth;
	Encoder->OutputHeight = OutputHeight;
	Encoder->FramerateNum = Config->FramerateNum;
	Encoder->FramerateDen = Config->FramerateDen;
	Encoder->VideoDiscontinuity = FALSE;
	Encoder->VideoHasFrame = FALSE;
	Encoder->VideoNextSlot = 0;
	Encoder->FlushEachSlot = Config->Config->FlushEachSlot;
	if (Config->Config->EncoderDiag)
	{
		EncoderDiag_Create(&Encoder->Diag, Device);
	}
	Log(L"Encoder_Start: video %ux%u -> %ux%u, flush after every slot: %ls, diagnostics: %ls", (unsigned)Encoder->InputWidth, (unsigned)Encoder->InputHeight, (unsigned)Encoder->OutputWidth, (unsigned)Encoder->OutputHeight,
		Encoder->FlushEachSlot ? L"yes" : L"no", Config->Config->EncoderDiag ? L"on" : L"off");
	Encoder->VideoOutputCurrent = FALSE;
	Encoder->VideoLastIndex = 0;
	Encoder->VideoVfr = Config->Config->VideoFpsMode == CONFIG_FPS_VARIABLE && Config->Config->VideoRateMode != CONFIG_RATE_FIT;
	Encoder->VideoRepeating = FALSE;
	Encoder->VideoPending = FALSE;
	Encoder->VideoBehind = FALSE;
	Encoder->Stopping = FALSE;
	Encoder->AudioAbandoned = FALSE;
	Encoder->VideoRepeatCount = 0;
	Encoder->VideoLastTime = 0x8000000000000000ULL; // some large time in future

	Assert(ENCODER_VIDEO_BUFFER_COUNT <= 64);
	atomic_init(&Encoder->VideoSampleAvailable, (1ULL << ENCODER_VIDEO_BUFFER_COUNT) - 1);

	if (Encoder->AudioStreamIndex >= 0)
	{
		// resampler input sample
		HR(MFCreateSample(&Encoder->AudioInputSample));

		// resampler output & audio encoding input buffer/samples
		for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
		{
			IMFSample* Sample;
			IMFMediaBuffer* Buffer;
			IMFTrackedSample* Tracked;

			HR(MFCreateTrackedSample(&Tracked));
			HR(IMFTrackedSample_QueryInterface(Tracked, &IID_IMFSample, (LPVOID*)&Sample));
			HR(MFCreateMemoryBuffer(Config->Config->AudioSamplerate * Config->Config->AudioChannels * sizeof(short), &Buffer));
			HR(IMFSample_AddBuffer(Sample, Buffer));
			IMFMediaBuffer_Release(Buffer);
			IMFTrackedSample_Release(Tracked);

			Encoder->AudioSample[i] = Sample;
		}

		Encoder->AudioFrameSize = Config->AudioFormat->nBlockAlign;
		Encoder->AudioSampleRate = Config->AudioFormat->nSamplesPerSec;
		Encoder->Resampler = Resampler;

		Assert(ENCODER_AUDIO_BUFFER_COUNT <= 64);
		atomic_init(&Encoder->AudioSampleAvailable, (1ULL << ENCODER_AUDIO_BUFFER_COUNT) - 1);
	}

	ID3D11DeviceContext_AddRef(Context);
	ID3D11Multithread_AddRef(Multithread);
	Encoder->Context = Context;
	Encoder->Multithread = Multithread;

	Encoder->StartTime = 0;
	Encoder->Writer = Writer;
	Writer = NULL;
	Resampler = NULL;
	Result = TRUE;

bail:
	// bail label is also reached on success, codec must stay alive then
	if (!Result && Encoder->RateCodec)
	{
		ICodecAPI_Release(Encoder->RateCodec);
		Encoder->RateCodec = NULL;
	}
	if (Resampler)
	{
		IMFTransform_Release(Resampler);
	}
	if (AudioType)
	{
		IMFMediaType_Release(AudioType);
	}
	if (WriterAttributes)
	{
		IMFAttributes_Release(WriterAttributes);
	}
	if (Writer)
	{
		IMFSinkWriter_Release(Writer);
	}
	if (!Result)
	{
		BOOL Created = Writer != NULL;
		if (Encoder->FragmentedSink)
		{
			// closes the file, so it can be deleted
			IMFMediaSink_Shutdown(Encoder->FragmentedSink);
			IMFMediaSink_Release(Encoder->FragmentedSink);
			Encoder->FragmentedSink = NULL;
			Created = TRUE;
		}
		if (Created)
		{
			DeleteFileW(FileName);
		}
	}

	ID3D11Multithread_Release(Multithread);
	ID3D11DeviceContext_Release(Context);

	return Result;
}

// finalizing long recordings can legitimately take over a minute (seen 80 sec for 1 hour video)
#define ENCODER_FINALIZE_TIMEOUT_MSEC 600000

typedef struct
{
	IMFSinkWriter* Writer;
	HRESULT Result;
}
EncoderFinalizeJob;

static DWORD WINAPI Encoder__FinalizeThread(LPVOID Param)
{
	EncoderFinalizeJob* Job = (EncoderFinalizeJob*)Param;
	HRESULT Init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	Job->Result = IMFSinkWriter_Finalize(Job->Writer);
	if (SUCCEEDED(Init))
	{
		CoUninitialize();
	}
	Log(L"Encoder: Finalize returned, hr=0x%08x", (unsigned)Job->Result);
	return 0;
}

// returns FALSE on timeout; job is heap allocated and intentionally leaked then, because thread may still use it
static BOOL Encoder__FinalizeWithTimeout(IMFSinkWriter* Writer, DWORD TimeoutMsec)
{
	EncoderFinalizeJob* Job = (EncoderFinalizeJob*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Job));
	if (Job == NULL)
	{
		HRESULT Hr = IMFSinkWriter_Finalize(Writer);
		Log(L"Encoder: Finalize (no worker) hr=0x%08x", (unsigned)Hr);
		return TRUE;
	}
	Job->Writer = Writer;

	HANDLE Thread = CreateThread(NULL, 0, Encoder__FinalizeThread, Job, 0, NULL);
	if (Thread == NULL)
	{
		HRESULT Hr = IMFSinkWriter_Finalize(Writer);
		Log(L"Encoder: Finalize (no worker) hr=0x%08x", (unsigned)Hr);
		HeapFree(GetProcessHeap(), 0, Job);
		return TRUE;
	}

	BOOL Done = FALSE;
	DWORD Waited = 0;
	while (Waited < TimeoutMsec)
	{
		DWORD Step = TimeoutMsec - Waited < 10000 ? TimeoutMsec - Waited : 10000;
		if (WaitForSingleObject(Thread, Step) == WAIT_OBJECT_0)
		{
			Done = TRUE;
			break;
		}
		Waited += Step;
		Log(L"Encoder_Stop: still finalizing, waited %lu sec", (unsigned long)(Waited / 1000));
	}
	CloseHandle(Thread);
	if (Done)
	{
		HeapFree(GetProcessHeap(), 0, Job);
	}
	return Done;
}

void Encoder_Stop(Encoder* Encoder)
{
	if (Encoder->AudioStreamIndex >= 0)
	{
		Log(L"Encoder_Stop: audio drain begin, free audio buffers mask=0x%llx", (unsigned long long)atomic_load(&Encoder->AudioSampleAvailable));
		HR(IMFTransform_ProcessMessage(Encoder->Resampler, MFT_MESSAGE_COMMAND_DRAIN, 0));
		Encoder__OutputAudioSamples(Encoder);
		IMFTransform_Release(Encoder->Resampler);
		Log(L"Encoder_Stop: audio drain done");
	}

	Log(L"Encoder_Stop: Finalize begin (video buffers free mask=0x%llx)", (unsigned long long)atomic_load(&Encoder->VideoSampleAvailable));
	if (!Encoder__FinalizeWithTimeout(Encoder->Writer, ENCODER_FINALIZE_TIMEOUT_MSEC))
	{
		// Finalize is stuck inside Media Foundation / GPU driver. Cannot safely free anything the encoder might still touch,
		// so leak it all and return - the app stays alive and a new recording can be started.
		// Output is fragmented mp4 so data written until now should be playable.
		Log(L"Encoder_Stop: Finalize TIMEOUT after %d ms, abandoning encoder (resources leaked)", ENCODER_FINALIZE_TIMEOUT_MSEC);
		return;
	}
	if (Encoder->RateCodec)
	{
		ICodecAPI_Release(Encoder->RateCodec);
		Encoder->RateCodec = NULL;
	}
	IMFSinkWriter_Release(Encoder->Writer);

	if (Encoder->FragmentedSink)
	{
		BOOL Failed = ((Fmp4Sink*)Encoder->FragmentedSink)->Failed;
		IMFMediaSink_Shutdown(Encoder->FragmentedSink);
		IMFMediaSink_Release(Encoder->FragmentedSink);
		Encoder->FragmentedSink = NULL;
		if (Failed)
		{
			MessageBoxW(NULL, TR(L"Writing the video file failed (is the disk full?). It plays up to the moment of the error.",
				L"Ошибка записи видеофайла (кончилось место на диске?). Он воспроизводится до момента ошибки."), WCAP_TITLE, MB_ICONERROR);
		}
	}

	if (Encoder->AudioStreamIndex >= 0)
	{
		for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
		{
			IMFSample_Release(Encoder->AudioSample[i]);
		}
		IMFSample_Release(Encoder->AudioInputSample);
	}

	for (size_t OutputIndex = 0; OutputIndex < ENCODER_VIDEO_BUFFER_COUNT; OutputIndex++)
	{
		YuvConvertOutput_Release(&Encoder->ConvertOutput[OutputIndex]);
		IMFSample_Release(Encoder->VideoSample[OutputIndex]);
	}
	YuvConvert_Release(&Encoder->Convert);
	TimerBurn_Destroy(&Encoder->Burn);
	EncoderDiag_Destroy(&Encoder->Diag);
	if (Encoder->CleanReady)
	{
		YuvConvertOutput_Release(&Encoder->CleanOutput);
		Encoder->CleanReady = FALSE;
	}
	TexResize_Release(&Encoder->Resize);
	ID3D11RenderTargetView_Release(Encoder->InputView);

	ID3D11Multithread_Release(Encoder->Multithread);
	ID3D11DeviceContext_Release(Encoder->Context);
	Log(L"Encoder_Stop: done");
}

// Output timeline is a grid of slots: frame in slot N has time N / fps. Constant framerate: every sample lasts one slot.
// Variable framerate (VideoVfr): a sample lasts until the next real frame, so there are as many samples as real frames (and never more than slots).
// Encoder/muxer cannot be trusted with gaps in variable-framerate timestamps (it collapses them and video gets shorter than audio),
// so when capture delivers no frames (static screen, game freeze) last frame is repeated to fill every slot.

static UINT64 Encoder__SlotFromTime(const Encoder* Encoder, UINT64 Time, UINT64 TimePeriod)
{
	if (Time <= Encoder->StartTime)
	{
		return 0;
	}
	// round to nearest slot
	return ((Time - Encoder->StartTime) * Encoder->FramerateNum * 2 + TimePeriod * Encoder->FramerateDen) / (2 * TimePeriod * Encoder->FramerateDen);
}

// submits current content of input texture as frame for given slot, returns FALSE when there is no free buffer
// how many slots one sample covers when everything up to Slot has to be filled. Variable framerate: all of them in one sample, the timeline stays
// continuous (muxer does not collapse gaps), but a static screen costs a few samples per second instead of 60. The timer in the video needs
// its own text, but the text is the same for all slots of one video second, so with it one sample covers slots only up to the end of the current second
static UINT64 Encoder__SlotsToCover(const Encoder* Encoder, UINT64 Slot)
{
	if (Encoder->VideoVfr && Slot > Encoder->VideoNextSlot)
	{
		UINT64 Count = Slot - Encoder->VideoNextSlot;
		if (Encoder->Burn.Enabled)
		{
			// first slot of the next video second: ceil((Sec + 1) * Num / Den)
			UINT64 Sec = Encoder->VideoNextSlot * Encoder->FramerateDen / Encoder->FramerateNum;
			UINT64 Boundary = MUL_DIV_ROUND_UP(Sec + 1, (UINT64)Encoder->FramerateNum, (UINT64)Encoder->FramerateDen);
			if (Boundary > Encoder->VideoNextSlot && Boundary - Encoder->VideoNextSlot < Count)
			{
				Count = Boundary - Encoder->VideoNextSlot;
			}
		}
		return Count;
	}
	return 1;
}

static BOOL Encoder__EmitSlot(Encoder* Encoder, UINT64 Slot, UINT64 Count)
{
	uint64_t Available = atomic_load(&Encoder->VideoSampleAvailable);
	if (Available == 0)
	{
		return FALSE;
	}

	DWORD Index;
	_BitScanForward64(&Index, Available);
	atomic_fetch_and(&Encoder->VideoSampleAvailable, ~(1ULL << Index));

	ID3D11DeviceContext* Context = Encoder->Context;
	const BOOL Diag = Encoder->Diag.Enabled;
	LONGLONG TimeStart = Diag ? EncoderDiag_Now() : 0;
	LONGLONG BurnTicks = 0;

	ID3D11Multithread_Enter(Encoder->Multithread);

	LONGLONG TimeLocked = Diag ? EncoderDiag_Now() : 0;
	if (Diag)
	{
		EncoderDiag_Poll(&Encoder->Diag, Context);
		EncoderDiag_GpuBegin(&Encoder->Diag, Context);
	}

	const BOOL Burn = Encoder->Burn.Enabled;

	if (Burn && Encoder->CleanReady)
	{
		// timer goes over the converted frame. The picture is resized and converted only when it is new, it is kept in CleanOutput without the timer.
		// A repeated frame (static screen, pause) costs one copy of the frame and one small copy of the timer
		if (!Encoder->VideoOutputCurrent)
		{
			TexResize_Dispatch(&Encoder->Resize, Context);
			YuvConvert_Dispatch(&Encoder->Convert, Context, &Encoder->CleanOutput);
		}
		LONGLONG BurnStart = Diag ? EncoderDiag_Now() : 0;
		TimerBurn_Update(&Encoder->Burn, Context, Slot, Encoder->FramerateNum, Encoder->FramerateDen);
		if (Diag) BurnTicks = EncoderDiag_Now() - BurnStart;
		ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource*)Encoder->ConvertOutput[Index].Texture, (ID3D11Resource*)Encoder->CleanOutput.Texture);
		TimerBurn_DrawYuv(&Encoder->Burn, Context, Encoder->ConvertOutput[Index].Texture);
	}
	else if (Encoder->VideoOutputCurrent && !Burn)
	{
		// same picture as the previous slot (static screen, game paused): resize and conversion would give the same result,
		// so copy the finished frame instead. Costs a fraction of two compute passes, 60 times a second the game feels the difference.
		// with the recording timer in the video this is the branch above
		if (Index != Encoder->VideoLastIndex)
		{
			ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource*)Encoder->ConvertOutput[Index].Texture, (ID3D11Resource*)Encoder->ConvertOutput[Encoder->VideoLastIndex].Texture);
		}
	}
	else
	{
		// resize if needed
		TexResize_Dispatch(&Encoder->Resize, Context);

		// WCAP_TIMER_YUV_OVERLAY = 0: recording timer goes over the resized frame, so it keeps its size relative to the video
		if (Burn)
		{
			LONGLONG BurnStart = Diag ? EncoderDiag_Now() : 0;
			TimerBurn_Update(&Encoder->Burn, Context, Slot, Encoder->FramerateNum, Encoder->FramerateDen);
			if (Diag) BurnTicks = EncoderDiag_Now() - BurnStart;
			TimerBurn_DrawBgra(&Encoder->Burn, Context, Encoder->Resize.OutputTexture);
		}

		// convert to YUV
		YuvConvert_Dispatch(&Encoder->Convert, Context, &Encoder->ConvertOutput[Index]);
	}
	Encoder->VideoLastIndex = Index;
	Encoder->VideoOutputCurrent = TRUE;

	LONGLONG TimePrepared = Diag ? EncoderDiag_Now() : 0;
	if (Diag)
	{
		EncoderDiag_GpuEnd(&Encoder->Diag, Context);
	}

	// FlushEachSlot=0 in ini: experiment without the flush, commands are sent to the GPU by the driver when it decides (and by the encoder when it takes the frame)
	if (Encoder->FlushEachSlot)
	{
		ID3D11DeviceContext_Flush(Context);
	}
	LONGLONG TimeFlushed = Diag ? EncoderDiag_Now() : 0;
	ID3D11Multithread_Leave(Encoder->Multithread);

	IMFSample* Sample = Encoder->VideoSample[Index];
	HR(IMFSample_SetSampleDuration(Sample, MFllMulDiv(Count * Encoder->FramerateDen, MF_UNITS_PER_SECOND, Encoder->FramerateNum, 0)));
	HR(IMFSample_SetSampleTime(Sample, MFllMulDiv(Slot * Encoder->FramerateDen, MF_UNITS_PER_SECOND, Encoder->FramerateNum, 0)));

	// timeline is continuous, never mark discontinuity
	IMFSample_DeleteItem(Sample, &MFSampleExtension_Discontinuity);

	IMFTrackedSample* Tracked;
	HR(IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked));
	IMFTrackedSample_SetAllocator(Tracked, &Encoder->VideoSampleCallback, NULL);
	IMFTrackedSample_Release(Tracked);

	// submit to encoder which will happen in background
	HR(IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->VideoStreamIndex, Sample));

	IMFSample_Release(Sample);

	if (Diag)
	{
		LONGLONG TimeEnd = EncoderDiag_Now();
		EncoderDiag_Slot(&Encoder->Diag, TimeLocked - TimeStart, TimePrepared - TimeLocked, TimeFlushed - TimePrepared, TimeEnd - TimeFlushed, TimeEnd - TimeStart, BurnTicks, Count);
	}

	Encoder->VideoNextSlot = Slot + Count;
	Encoder->VideoPending = FALSE;
	return TRUE;
}

// in wcap.c: covers the in-game timer in Target (own texture of the encoder, holds Rect of the captured frame). Called with the context locked
static void GameTimer_Unburn(ID3D11DeviceContext* Context, ID3D11Texture2D* Target, UINT TargetWidth, UINT TargetHeight, RECT Rect);

BOOL Encoder_NewFrame(Encoder* Encoder, ID3D11Texture2D* Texture, RECT Rect, UINT64 Time, UINT64 TimePeriod)
{
	Encoder->VideoLastTime = Time;

	if (Encoder->StartTime == 0)
	{
		Encoder->StartTime = Time;
	}

	if (Encoder->VideoRepeating)
	{
		Log(L"Video: capture resumed at t=%.3fs, repeated last frame %u times during pause", (double)(int64_t)(Time - Encoder->StartTime) / (double)TimePeriod, (unsigned)Encoder->VideoRepeatCount);
		Encoder->VideoRepeating = FALSE;
		Encoder->VideoRepeatCount = 0;
	}

	UINT64 Slot = Encoder__SlotFromTime(Encoder, Time, TimePeriod);

	// fill skipped slots with previous frame (input texture still holds it)
	if (Encoder->VideoHasFrame)
	{
		while (Encoder->VideoNextSlot < Slot && Encoder__EmitSlot(Encoder, Encoder->VideoNextSlot, Encoder__SlotsToCover(Encoder, Slot)))
		{
		}
	}

	ID3D11DeviceContext* Context = Encoder->Context;
	ID3D11Multithread_Enter(Encoder->Multithread);

	// copy to input texture
	{
		D3D11_BOX Box =
		{
			.left = Rect.left,
			.top = Rect.top,
			.right = Rect.right,
			.bottom = Rect.bottom,
			.front = 0,
			.back = 1,
		};

		DWORD Width = Box.right - Box.left;
		DWORD Height = Box.bottom - Box.top;
		if (Width < Encoder->InputWidth || Height < Encoder->InputHeight)
		{
			FLOAT Black[] = { 0, 0, 0, 0 };
			ID3D11DeviceContext_ClearRenderTargetView(Context, Encoder->InputView, Black);
		}

		// never copy more than the input texture holds. size is what matters here, not the right/bottom coordinate:
		// when Box.left or Box.top is not zero (client area, part of a window) the coordinate is bigger than the size
		if (Width > Encoder->InputWidth)
		{
			Box.right = Box.left + Encoder->InputWidth;
		}
		if (Height > Encoder->InputHeight)
		{
			Box.bottom = Box.top + Encoder->InputHeight;
		}
		ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Encoder->Resize.InputTexture, 0, 0, 0, 0, (ID3D11Resource*)Texture, 0, &Box);
		GameTimer_Unburn(Context, Encoder->Resize.InputTexture, Encoder->InputWidth, Encoder->InputHeight, Rect);
	}

	ID3D11Multithread_Leave(Encoder->Multithread);
	Encoder->VideoHasFrame = TRUE;
	Encoder->VideoOutputCurrent = FALSE;   // input texture has a new picture, next slot must be converted

	if (Slot < Encoder->VideoNextSlot)
	{
		// slot is already emitted, this frame only updates content that next slot will show
		return TRUE;
	}

	if (Encoder->VideoNextSlot < Slot)
	{
		// encoder is busy and has no free buffers for older slots. never skip slots: muxer collapses gaps in timestamps,
		// video gets shorter and everything after the freeze plays too early compared to audio. slots stay pending,
		// they are emitted as soon as buffers are free (Encoder_Update or next frame)
		if (!Encoder->VideoBehind)
		{
			Encoder->VideoBehind = TRUE;
			Log(L"Video: encoder busy, %llu slots pending at t=%.3fs (no free buffers), will catch up", (unsigned long long)(Slot - Encoder->VideoNextSlot), (double)(int64_t)(Time - Encoder->StartTime) / (double)TimePeriod);
		}
		return TRUE;
	}

	if (Encoder->VideoVfr)
	{
		// real variable framerate: the frame is not sent now, its duration is not known yet. It is sent as one sample that lasts until the next
		// frame (loop above, the input texture still holds this picture then) or until Encoder_Update sees that capture is quiet.
		// Game at 41 fps on 60 Hz slots: one sample per real frame (1 or 2 slots long) instead of one per slot.
		// Several frames in the same slot: the last one wins, it replaces the picture in the input texture
		Encoder->VideoPending = TRUE;
		return TRUE;
	}

	return Encoder__EmitSlot(Encoder, Slot, 1);
}

typedef struct
{
	IMFMediaBuffer Buffer;
	uint8_t* SampleData;
	uint32_t SampleByteCount;
	uint32_t References;
}
EncoderAudioBuffer;

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__QueryInterface(IMFMediaBuffer* This, REFIID Riid, void** Object)
{
	if (Object == NULL)
	{
		return E_POINTER;
	}
	if (IsEqualGUID(Riid, &IID_IMFMediaBuffer) || IsEqualGUID(Riid, &IID_IUnknown))
	{
		*Object = This;
		return S_OK;
	}
	return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE EncoderAudioBuffer__AddRef(IMFMediaBuffer* This)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	return Buffer->References += 1;
}

static ULONG STDMETHODCALLTYPE EncoderAudioBuffer__Release(IMFMediaBuffer* This)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	return Buffer->References -= 1;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__Lock(IMFMediaBuffer* This, BYTE** OutBuffer, DWORD* OutMaxLength, DWORD* OutCurrentLength)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	*OutBuffer = Buffer->SampleData;
	if (OutMaxLength)
	{
		*OutMaxLength = Buffer->SampleByteCount;
	}
	if (OutCurrentLength)
	{
		*OutCurrentLength = Buffer->SampleByteCount;
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__Unlock(IMFMediaBuffer* This)
{
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__GetCurrentLength(IMFMediaBuffer* This, DWORD* OutCurrentLength)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	*OutCurrentLength = Buffer->SampleByteCount;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__SetCurrentLength(IMFMediaBuffer* This, DWORD InCurrentLength)
{
	return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__GetMaxLength(IMFMediaBuffer* This, DWORD* OutMaxLength)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	*OutMaxLength = Buffer->SampleByteCount;
	return S_OK;
}

static IMFMediaBufferVtbl EncoderAudioBufferVtbl =
{
	.QueryInterface   = &EncoderAudioBuffer__QueryInterface,
	.AddRef           = &EncoderAudioBuffer__AddRef,
	.Release          = &EncoderAudioBuffer__Release,
	.Lock             = &EncoderAudioBuffer__Lock,
	.Unlock           = &EncoderAudioBuffer__Unlock,
	.GetCurrentLength = &EncoderAudioBuffer__GetCurrentLength,
	.SetCurrentLength = &EncoderAudioBuffer__SetCurrentLength,
	.GetMaxLength     = &EncoderAudioBuffer__GetMaxLength,
};

void Encoder_NewSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod)
{
	if (Encoder->AudioAbandoned)
	{
		return;
	}

	EncoderAudioBuffer Input =
	{
		.Buffer.lpVtbl = &EncoderAudioBufferVtbl,
		.SampleData = (BYTE*)Samples,
		.SampleByteCount = FrameCount * Encoder->AudioFrameSize,
	};

	IMFSample* AudioSample = Encoder->AudioInputSample;
	HR(IMFSample_AddBuffer(AudioSample, &Input.Buffer));

	// setup input time & duration
	Assert(Encoder->StartTime != 0);
	HR(IMFSample_SetSampleDuration(AudioSample, MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Encoder->AudioSampleRate, 0)));
	HR(IMFSample_SetSampleTime(AudioSample, MFllMulDiv(Time - Encoder->StartTime, MF_UNITS_PER_SECOND, TimePeriod, 0)));

	HR(IMFTransform_ProcessInput(Encoder->Resampler, 0, AudioSample, 0));
	Encoder__OutputAudioSamples(Encoder);

	HR(IMFSample_RemoveAllBuffers(AudioSample));
	Assert(Input.References == 0);
}

void Encoder_Update(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod)
{
	if (!Encoder->VideoHasFrame)
	{
		return;
	}

	// capture delivers frames only when screen changes, keep emitting last frame for slots that are clearly in the past
	// (100 msec lag so frames that are still on the way are not missed)
	UINT64 Lag = TimePeriod / 10;
	if (Time <= Lag)
	{
		return;
	}

	UINT64 Slot = Encoder__SlotFromTime(Encoder, Time - Lag, TimePeriod);
	while (Encoder->VideoNextSlot < Slot)
	{
		if (!Encoder->VideoRepeating)
		{
			Log(L"Video: capture pause at t=%.3fs, repeating last frame (constant framerate output)", (double)(int64_t)(Time - Encoder->StartTime) / (double)TimePeriod);
			Encoder->VideoRepeating = TRUE;
			Encoder->VideoRepeatCount = 0;
		}
		UINT64 Count = Encoder__SlotsToCover(Encoder, Slot);
		if (!Encoder__EmitSlot(Encoder, Encoder->VideoNextSlot, Count))
		{
			if (!Encoder->VideoBehind)
			{
				Encoder->VideoBehind = TRUE;
				Log(L"Video: encoder busy, %llu slots pending at t=%.3fs (no free buffers), will catch up", (unsigned long long)(Slot - Encoder->VideoNextSlot), (double)(int64_t)(Time - Encoder->StartTime) / (double)TimePeriod);
			}
			break;
		}
		Encoder->VideoRepeatCount += (UINT32)Count;
	}

	if (Encoder->VideoBehind && Encoder->VideoNextSlot >= Slot)
	{
		Encoder->VideoBehind = FALSE;
		Log(L"Video: encoder caught up at t=%.3fs", (double)(int64_t)(Time - Encoder->StartTime) / (double)TimePeriod);
	}
}

void Encoder_FlushVideo(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod)
{
	if (!Encoder->VideoHasFrame)
	{
		return;
	}

	UINT64 Slot = Encoder__SlotFromTime(Encoder, Time, TimePeriod);
	if (Encoder->VideoPending && Slot <= Encoder->VideoNextSlot)
	{
		// the last frame is still waiting and the end time rounds to its slot: send it, otherwise it is lost
		Slot = Encoder->VideoNextSlot + 1;
	}
	UINT64 First = Encoder->VideoNextSlot;
	ULONGLONG Deadline = GetTickCount64() + 1000;

	while (Encoder->VideoNextSlot < Slot)
	{
		if (!Encoder__EmitSlot(Encoder, Encoder->VideoNextSlot, Encoder__SlotsToCover(Encoder, Slot)))
		{
			if (GetTickCount64() >= Deadline)
			{
				break;
			}
			// wait for encoder to release a buffer
			uint64_t Zero = 0;
			WaitOnAddress((PVOID)&Encoder->VideoSampleAvailable, &Zero, sizeof(Zero), 50);
		}
	}
	Log(L"Encoder_FlushVideo: emitted %llu tail slots, %llu slots left unemitted", (unsigned long long)(Encoder->VideoNextSlot - First), (unsigned long long)(Slot > Encoder->VideoNextSlot ? Slot - Encoder->VideoNextSlot : 0));
}

void Encoder_FitUpdate(Encoder* Encoder, UINT64 FileBytes, UINT64 BudgetBytes, double PlannedSec)
{
	if (Encoder->RateCodec == NULL)
	{
		return;
	}

	MF_SINK_WRITER_STATISTICS Stats = { .cb = sizeof(Stats) };
	if (FAILED(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->VideoStreamIndex, &Stats)))
	{
		return;
	}

	// one correction step per 2 seconds of recorded video
	UINT64 Ts = (UINT64)Stats.llLastTimestampProcessed;
	if (Ts < Encoder->FitPrevTs + 2 * MF_UNITS_PER_SECOND)
	{
		return;
	}

	double Window = (double)(Ts - Encoder->FitPrevTs) / (double)MF_UNITS_PER_SECOND;
	double Actual = (double)(Stats.qwByteCountProcessed - Encoder->FitPrevBytes) * 8.0 / 1000.0 / Window; // kbit/s
	double Elapsed = (double)Ts / (double)MF_UNITS_PER_SECOND;
	Encoder->FitPrevTs = Ts;
	Encoder->FitPrevBytes = Stats.qwByteCountProcessed;

	// how many times encoder overshoots (or undershoots) what it was asked for
	double Gain = Actual / (double)Encoder->FitCurrentKbps;
	if (Gain < 0.25) Gain = 0.25;
	if (Gain > 4.0) Gain = 4.0;
	Encoder->FitGain = Encoder->FitGain == 0.0 ? Gain : 0.5 * Encoder->FitGain + 0.5 * Gain;

	// what is needed to spend remaining budget exactly at planned end
	double Left = PlannedSec - Elapsed;
	if (Left < 10.0) Left = 10.0;
	double Remaining = (double)BudgetBytes - (double)FileBytes;
	double Wanted = Remaining > 0.0 ? Remaining * 8.0 / 1000.0 / Left - (double)Encoder->FitAudioKbps : 0.0;

	double Plan = (double)Encoder->VideoBitrateKbps;
	double Request = Wanted / Encoder->FitGain;
	double Min = Plan / 4.0 > 50.0 ? Plan / 4.0 : 50.0;
	double Max = Plan * 3.0;
	double Cur = (double)Encoder->FitCurrentKbps;
	if (Request > Cur * 1.25) Request = Cur * 1.25;
	if (Request < Cur * 0.75) Request = Cur * 0.75;
	if (Request < Min) Request = Min;
	if (Request > Max) Request = Max;

	bool Changed = Request > Cur * 1.04 || Request < Cur * 0.96;
	HRESULT hrMean = S_OK, hrMax = S_OK;
	if (Changed)
	{
		DWORD NewKbps = (DWORD)Request;
		VARIANT Mean = { .vt = VT_UI4, .ulVal = NewKbps * 1000 };
		VARIANT Peak = { .vt = VT_UI4, .ulVal = NewKbps * 1000 / 2 * 3 };
		if (NewKbps > Encoder->FitCurrentKbps)
		{
			hrMax = ICodecAPI_SetValue(Encoder->RateCodec, &CODECAPI_AVEncCommonMaxBitRate, &Peak);
			hrMean = ICodecAPI_SetValue(Encoder->RateCodec, &CODECAPI_AVEncCommonMeanBitRate, &Mean);
		}
		else
		{
			hrMean = ICodecAPI_SetValue(Encoder->RateCodec, &CODECAPI_AVEncCommonMeanBitRate, &Mean);
			hrMax = ICodecAPI_SetValue(Encoder->RateCodec, &CODECAPI_AVEncCommonMaxBitRate, &Peak);
		}
		if (SUCCEEDED(hrMean))
		{
			Encoder->FitCurrentKbps = NewKbps;
		}
	}

	if (Encoder->FitSteps < 10 || Encoder->FitSteps % 10 == 0 || FAILED(hrMean))
	{
		Log(L"FitControl t=%.0fs: file=%llu KB budget=%llu KB, last window %.0f kbit/s, encoder gain %.2f, wanted %.0f, requested now %u kbit/s (set hr=0x%08X/0x%08X)",
			Elapsed, (unsigned long long)(FileBytes / 1024), (unsigned long long)(BudgetBytes / 1024), Actual, Encoder->FitGain, Wanted,
			(unsigned)Encoder->FitCurrentKbps, (unsigned)hrMean, (unsigned)hrMax);
	}
	Encoder->FitSteps++;
}

void Encoder_GetStats(Encoder* Encoder, DWORD* Bitrate, DWORD* LengthMsec, UINT64* FileSize)
{
	MF_SINK_WRITER_STATISTICS Stats = { .cb = sizeof(Stats) };
	HR(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->VideoStreamIndex, &Stats));

	*Bitrate = (DWORD)MFllMulDiv(8 * Stats.qwByteCountProcessed, MF_UNITS_PER_SECOND, 1000 * Stats.llLastTimestampProcessed, 0);
	*LengthMsec = (DWORD)(Stats.llLastTimestampProcessed / 10000);
	*FileSize = Stats.qwByteCountProcessed;

	if (Encoder->AudioStreamIndex >= 0)
	{
		HR(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->AudioStreamIndex, &Stats));
		*Bitrate += (DWORD)MFllMulDiv(8 * Stats.qwByteCountProcessed, MF_UNITS_PER_SECOND, 1000 * Stats.llLastTimestampProcessed, 0);
		*FileSize += Stats.qwByteCountProcessed;
	}
}
