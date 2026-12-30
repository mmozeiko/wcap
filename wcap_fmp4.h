#pragma once

// Fragmented MP4 writer: one HEVC video track (Annex B input) and optionally one AAC or FLAC audio track.
// Plain C, no Windows headers: output goes through a callback, so it can be tested anywhere.
//
// File layout: ftyp, moov, (moof + mdat)*, mfra. Header is written together with the first fragment, every fragment holds
// about one second and is complete on its own, so a file cut at any point plays up to the last whole fragment.

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define FMP4_VIDEO_TIMESCALE 10000000u   // input times are in 100 nsec units, stored as they are
#define FMP4_REORDER_FRAMES  8           // frames that must follow a cut, more than any encoder reorders
#define FMP4_PARAM_MAX       512
#define FMP4_MAX_SECONDS     6           // a fragment is cut without a key frame only after this long

#define FMP4_AUDIO_NONE 0
#define FMP4_AUDIO_AAC  1
#define FMP4_AUDIO_FLAC 2

// writes Size bytes at absolute file position, returns false on error
typedef bool Fmp4_WriteProc(void* Context, uint64_t Offset, const void* Data, size_t Size);

typedef struct
{
	uint32_t Width;
	uint32_t Height;
	uint16_t Primaries, Transfer, Matrix;  // ISO 23001-8 values, 1 = BT709
	bool     FullRange;
	int      Audio;                        // FMP4_AUDIO_xxx
	uint32_t SampleRate;
	uint32_t Channels;
}
Fmp4Config;

typedef struct
{
	uint8_t* Data;
	size_t   Size;
	size_t   Capacity;
}
Fmp4Buffer;

typedef struct
{
	size_t   Offset;    // into track data
	uint32_t Size;
	int64_t  Time;      // presentation time, track timescale
	int64_t  Duration;
	bool     Key;
}
Fmp4Sample;

typedef struct
{
	Fmp4Sample* Items;
	size_t      Count;
	size_t      Capacity;
	Fmp4Buffer  Data;
}
Fmp4Track;

typedef struct
{
	uint64_t Time;
	uint64_t MoofOffset;
	uint32_t SampleNumber;
}
Fmp4Index;

typedef struct
{
	Fmp4Config     Config;
	Fmp4_WriteProc* Write;
	void*          Context;
	uint64_t       Position;
	bool           Failed;
	bool           HeaderWritten;
	uint32_t       Sequence;
	uint32_t       FrameCount;
	uint32_t       KeyCount;

	Fmp4Track  Video;
	Fmp4Track  Audio;
	int64_t    AudioNext;        // time expected for the next audio frame
	bool       AudioStarted;

	uint8_t    Params[3][FMP4_PARAM_MAX];   // VPS, SPS, PPS
	size_t     ParamSize[3];
	uint8_t    AudioPrivate[64];            // AAC: AudioSpecificConfig, FLAC: STREAMINFO
	size_t     AudioPrivateSize;

	int64_t    Delay;            // how far decode times run ahead because of B-frames, taken from the first fragment
	int64_t    VideoEnd;         // end of written video, FMP4_VIDEO_TIMESCALE
	int64_t    AudioEnd;         // end of written audio, sample rate units
	uint64_t   MvhdDurationPos;  // patched when the file is finished
	uint64_t   MehdDurationPos;

	Fmp4Index* Index;
	size_t     IndexCount;
	size_t     IndexCapacity;
}
Fmp4;

//
// byte buffer
//

static void Fmp4__Put(Fmp4* M, Fmp4Buffer* B, const void* Data, size_t Size)
{
	if (M->Failed || Size == 0)
	{
		return;
	}
	if (B->Size + Size > B->Capacity)
	{
		size_t Capacity = B->Capacity ? B->Capacity : 4096;
		while (Capacity < B->Size + Size)
		{
			Capacity *= 2;
		}
		uint8_t* NewData = (uint8_t*)realloc(B->Data, Capacity);
		if (NewData == NULL)
		{
			M->Failed = true;
			return;
		}
		B->Data = NewData;
		B->Capacity = Capacity;
	}
	memcpy(B->Data + B->Size, Data, Size);
	B->Size += Size;
}

static void Fmp4__U8(Fmp4* M, Fmp4Buffer* B, uint32_t V)
{
	uint8_t X = (uint8_t)V;
	Fmp4__Put(M, B, &X, 1);
}

static void Fmp4__U16(Fmp4* M, Fmp4Buffer* B, uint32_t V)
{
	uint8_t X[] = { (uint8_t)(V >> 8), (uint8_t)V };
	Fmp4__Put(M, B, X, sizeof(X));
}

static void Fmp4__U32(Fmp4* M, Fmp4Buffer* B, uint32_t V)
{
	uint8_t X[] = { (uint8_t)(V >> 24), (uint8_t)(V >> 16), (uint8_t)(V >> 8), (uint8_t)V };
	Fmp4__Put(M, B, X, sizeof(X));
}

static void Fmp4__U64(Fmp4* M, Fmp4Buffer* B, uint64_t V)
{
	Fmp4__U32(M, B, (uint32_t)(V >> 32));
	Fmp4__U32(M, B, (uint32_t)V);
}

static void Fmp4__Zero(Fmp4* M, Fmp4Buffer* B, size_t Count)
{
	while (Count--)
	{
		Fmp4__U8(M, B, 0);
	}
}

static void Fmp4__Patch32(Fmp4* M, Fmp4Buffer* B, size_t At, uint32_t V)
{
	if (!M->Failed)
	{
		B->Data[At + 0] = (uint8_t)(V >> 24);
		B->Data[At + 1] = (uint8_t)(V >> 16);
		B->Data[At + 2] = (uint8_t)(V >> 8);
		B->Data[At + 3] = (uint8_t)V;
	}
}

static size_t Fmp4__Begin(Fmp4* M, Fmp4Buffer* B, const char* Type)
{
	size_t At = B->Size;
	Fmp4__U32(M, B, 0);
	Fmp4__Put(M, B, Type, 4);
	return At;
}

static size_t Fmp4__BeginFull(Fmp4* M, Fmp4Buffer* B, const char* Type, uint32_t Version, uint32_t Flags)
{
	size_t At = Fmp4__Begin(M, B, Type);
	Fmp4__U32(M, B, (Version << 24) | Flags);
	return At;
}

static void Fmp4__End(Fmp4* M, Fmp4Buffer* B, size_t At)
{
	Fmp4__Patch32(M, B, At, (uint32_t)(B->Size - At));
}

static void Fmp4__Output(Fmp4* M, const void* Data, size_t Size)
{
	if (!M->Failed && Size != 0)
	{
		if (M->Write(M->Context, M->Position, Data, Size))
		{
			M->Position += Size;
		}
		else
		{
			M->Failed = true;
		}
	}
}

//
// HEVC bitstream
//

// finds next NAL unit of an Annex B stream, returns false at the end
static bool Fmp4__NextNal(const uint8_t* Data, size_t Size, size_t* Position, const uint8_t** Nal, size_t* NalSize)
{
	size_t P = *Position;
	while (P + 3 <= Size && !(Data[P] == 0 && Data[P + 1] == 0 && Data[P + 2] == 1))
	{
		P++;
	}
	if (P + 3 > Size)
	{
		return false;
	}
	P += 3;
	size_t E = P;
	while (E + 3 <= Size && !(Data[E] == 0 && Data[E + 1] == 0 && (Data[E + 2] == 1 || Data[E + 2] == 0)))
	{
		E++;
	}
	if (E + 3 > Size)
	{
		E = Size;
	}
	*Position = E;
	while (E > P && Data[E - 1] == 0)
	{
		E--;
	}
	*Nal = Data + P;
	*NalSize = E - P;
	return true;
}

// remembers VPS, SPS and PPS that appear in an Annex B buffer before the header is written
static void Fmp4_SetVideoHeader(Fmp4* M, const uint8_t* Data, size_t Size)
{
	size_t Position = 0;
	const uint8_t* Nal;
	size_t NalSize;
	while (!M->HeaderWritten && Fmp4__NextNal(Data, Size, &Position, &Nal, &NalSize))
	{
		uint32_t Type = NalSize >= 2 ? (Nal[0] >> 1) & 63 : 0;
		if (Type >= 32 && Type <= 34 && NalSize <= FMP4_PARAM_MAX)
		{
			memcpy(M->Params[Type - 32], Nal, NalSize);
			M->ParamSize[Type - 32] = NalSize;
		}
	}
}

typedef struct
{
	const uint8_t* Data;
	size_t Size;
	size_t Bit;
}
Fmp4Bits;

static uint32_t Fmp4__Bits(Fmp4Bits* R, uint32_t Count)
{
	uint32_t V = 0;
	while (Count--)
	{
		uint32_t Bit = R->Bit / 8 < R->Size ? (R->Data[R->Bit / 8] >> (7 - R->Bit % 8)) & 1 : 0;
		V = (V << 1) | Bit;
		R->Bit++;
	}
	return V;
}

static uint32_t Fmp4__Golomb(Fmp4Bits* R)
{
	uint32_t Zeros = 0;
	while (Zeros < 31 && Fmp4__Bits(R, 1) == 0)
	{
		Zeros++;
	}
	return (1u << Zeros) - 1 + Fmp4__Bits(R, Zeros);
}

// HEVCDecoderConfigurationRecord, profile and format fields come from the SPS
static void Fmp4__WriteHvcC(Fmp4* M, Fmp4Buffer* B)
{
	uint8_t Rbsp[FMP4_PARAM_MAX];
	size_t Length = 0;
	uint32_t Zeros = 0;
	for (size_t i = 2; i < M->ParamSize[1]; i++)  // skip NAL header, remove emulation prevention bytes
	{
		uint8_t C = M->Params[1][i];
		if (Zeros >= 2 && C == 3)
		{
			Zeros = 0;
			continue;
		}
		Zeros = C == 0 ? Zeros + 1 : 0;
		Rbsp[Length++] = C;
	}

	Fmp4Bits R = { Rbsp, Length, 0 };
	Fmp4__Bits(&R, 4);                              // sps_video_parameter_set_id
	uint32_t SubLayers = Fmp4__Bits(&R, 3);         // sps_max_sub_layers_minus1
	uint32_t Nested = Fmp4__Bits(&R, 1);

	uint8_t Ptl[12];                                // general profile, compatibility, constraints, level
	for (int i = 0; i < 12; i++)
	{
		Ptl[i] = (uint8_t)Fmp4__Bits(&R, 8);
	}
	uint32_t Present[8] = { 0 };
	for (uint32_t i = 0; i < SubLayers; i++)
	{
		Present[i] = Fmp4__Bits(&R, 2);
	}
	if (SubLayers != 0)
	{
		Fmp4__Bits(&R, 2 * (8 - SubLayers));
	}
	for (uint32_t i = 0; i < SubLayers; i++)
	{
		if (Present[i] & 2)
		{
			Fmp4__Bits(&R, 24);
			Fmp4__Bits(&R, 32);
			Fmp4__Bits(&R, 32);
		}
		if (Present[i] & 1)
		{
			Fmp4__Bits(&R, 8);
		}
	}
	Fmp4__Golomb(&R);                               // sps_seq_parameter_set_id
	uint32_t Chroma = Fmp4__Golomb(&R);
	if (Chroma == 3)
	{
		Fmp4__Bits(&R, 1);
	}
	Fmp4__Golomb(&R);                               // width
	Fmp4__Golomb(&R);                               // height
	if (Fmp4__Bits(&R, 1))                          // conformance window
	{
		for (int i = 0; i < 4; i++)
		{
			Fmp4__Golomb(&R);
		}
	}
	uint32_t LumaDepth = Fmp4__Golomb(&R);
	uint32_t ChromaDepth = Fmp4__Golomb(&R);

	size_t Box = Fmp4__Begin(M, B, "hvcC");
	Fmp4__U8(M, B, 1);
	Fmp4__Put(M, B, Ptl, sizeof(Ptl));
	Fmp4__U16(M, B, 0xf000);                        // min spatial segmentation unknown
	Fmp4__U8(M, B, 0xfc);                           // parallelism unknown
	Fmp4__U8(M, B, 0xfc | (Chroma & 3));
	Fmp4__U8(M, B, 0xf8 | (LumaDepth & 7));
	Fmp4__U8(M, B, 0xf8 | (ChromaDepth & 7));
	Fmp4__U16(M, B, 0);                             // average frame rate unknown
	Fmp4__U8(M, B, ((SubLayers + 1) << 3) | (Nested << 2) | 3);  // 4 byte NAL lengths
	Fmp4__U8(M, B, 3);
	for (int i = 0; i < 3; i++)
	{
		Fmp4__U8(M, B, 0x80 | (32 + i));
		Fmp4__U16(M, B, 1);
		Fmp4__U16(M, B, (uint32_t)M->ParamSize[i]);
		Fmp4__Put(M, B, M->Params[i], M->ParamSize[i]);
	}
	Fmp4__End(M, B, Box);
}

//
// header
//

static void Fmp4__Matrix(Fmp4* M, Fmp4Buffer* B)
{
	const uint32_t Matrix[] = { 0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000 };
	for (int i = 0; i < 9; i++)
	{
		Fmp4__U32(M, B, Matrix[i]);
	}
}

static void Fmp4__Descriptor(Fmp4* M, Fmp4Buffer* B, uint32_t Tag, size_t Size)
{
	Fmp4__U8(M, B, Tag);
	Fmp4__U8(M, B, (uint32_t)Size);  // all our descriptors are shorter than 128 bytes
}

static void Fmp4__WriteAudioEntry(Fmp4* M, Fmp4Buffer* B)
{
	const Fmp4Config* C = &M->Config;
	bool Aac = C->Audio == FMP4_AUDIO_AAC;

	size_t Entry = Fmp4__Begin(M, B, Aac ? "mp4a" : "fLaC");
	Fmp4__Zero(M, B, 6);
	Fmp4__U16(M, B, 1);
	Fmp4__Zero(M, B, 8);
	Fmp4__U16(M, B, C->Channels);
	Fmp4__U16(M, B, 16);
	Fmp4__U32(M, B, 0);
	Fmp4__U32(M, B, C->SampleRate < 65536 ? C->SampleRate << 16 : 0);

	if (Aac)
	{
		size_t Asc = M->AudioPrivateSize;
		size_t Box = Fmp4__BeginFull(M, B, "esds", 0, 0);
		Fmp4__Descriptor(M, B, 3, 3 + 2 + 13 + 2 + Asc + 3);
		Fmp4__U16(M, B, 0);
		Fmp4__U8(M, B, 0);
		Fmp4__Descriptor(M, B, 4, 13 + 2 + Asc);
		Fmp4__U8(M, B, 0x40);          // AAC
		Fmp4__U8(M, B, 0x15);          // audio stream
		Fmp4__Zero(M, B, 3 + 4 + 4);   // buffer size, max and average bitrate
		Fmp4__Descriptor(M, B, 5, Asc);
		Fmp4__Put(M, B, M->AudioPrivate, Asc);
		Fmp4__Descriptor(M, B, 6, 1);
		Fmp4__U8(M, B, 2);
		Fmp4__End(M, B, Box);
	}
	else
	{
		size_t Box = Fmp4__BeginFull(M, B, "dfLa", 0, 0);
		Fmp4__U32(M, B, 0x80000000u | (uint32_t)M->AudioPrivateSize);  // last metadata block, STREAMINFO
		Fmp4__Put(M, B, M->AudioPrivate, M->AudioPrivateSize);
		Fmp4__End(M, B, Box);
	}
	Fmp4__End(M, B, Entry);
}

static void Fmp4__WriteTrak(Fmp4* M, Fmp4Buffer* B, uint32_t Id)
{
	const Fmp4Config* C = &M->Config;
	bool Video = Id == 1;

	size_t Trak = Fmp4__Begin(M, B, "trak");

	size_t Box = Fmp4__BeginFull(M, B, "tkhd", 0, 3);
	Fmp4__U32(M, B, 0);
	Fmp4__U32(M, B, 0);
	Fmp4__U32(M, B, Id);
	Fmp4__Zero(M, B, 4 + 4 + 8 + 2 + 2);
	Fmp4__U16(M, B, Video ? 0 : 0x100);
	Fmp4__U16(M, B, 0);
	Fmp4__Matrix(M, B);
	Fmp4__U32(M, B, Video ? C->Width << 16 : 0);
	Fmp4__U32(M, B, Video ? C->Height << 16 : 0);
	Fmp4__End(M, B, Box);

	// takes the B-frame delay out of the timeline again, so video stays in sync with audio
	if (Video && M->Delay > 0)
	{
		size_t Edts = Fmp4__Begin(M, B, "edts");
		Box = Fmp4__BeginFull(M, B, "elst", 1, 0);
		Fmp4__U32(M, B, 1);
		Fmp4__U64(M, B, 0);                  // whole track, its length is not known yet
		Fmp4__U64(M, B, (uint64_t)M->Delay);
		Fmp4__U32(M, B, 0x10000);
		Fmp4__End(M, B, Box);
		Fmp4__End(M, B, Edts);
	}

	size_t Mdia = Fmp4__Begin(M, B, "mdia");

	Box = Fmp4__BeginFull(M, B, "mdhd", 0, 0);
	Fmp4__U32(M, B, 0);
	Fmp4__U32(M, B, 0);
	Fmp4__U32(M, B, Video ? FMP4_VIDEO_TIMESCALE : C->SampleRate);
	Fmp4__U32(M, B, 0);
	Fmp4__U16(M, B, 0x55c4);  // "und"
	Fmp4__U16(M, B, 0);
	Fmp4__End(M, B, Box);

	Box = Fmp4__BeginFull(M, B, "hdlr", 0, 0);
	Fmp4__U32(M, B, 0);
	Fmp4__Put(M, B, Video ? "vide" : "soun", 4);
	Fmp4__Zero(M, B, 12);
	Fmp4__Put(M, B, Video ? "Video" : "Audio", 6);
	Fmp4__End(M, B, Box);

	size_t Minf = Fmp4__Begin(M, B, "minf");
	if (Video)
	{
		Box = Fmp4__BeginFull(M, B, "vmhd", 0, 1);
		Fmp4__Zero(M, B, 8);
	}
	else
	{
		Box = Fmp4__BeginFull(M, B, "smhd", 0, 0);
		Fmp4__Zero(M, B, 4);
	}
	Fmp4__End(M, B, Box);

	size_t Dinf = Fmp4__Begin(M, B, "dinf");
	Box = Fmp4__BeginFull(M, B, "dref", 0, 0);
	Fmp4__U32(M, B, 1);
	size_t Url = Fmp4__BeginFull(M, B, "url ", 0, 1);
	Fmp4__End(M, B, Url);
	Fmp4__End(M, B, Box);
	Fmp4__End(M, B, Dinf);

	size_t Stbl = Fmp4__Begin(M, B, "stbl");
	Box = Fmp4__BeginFull(M, B, "stsd", 0, 0);
	Fmp4__U32(M, B, 1);
	if (Video)
	{
		size_t Entry = Fmp4__Begin(M, B, "hvc1");
		Fmp4__Zero(M, B, 6);
		Fmp4__U16(M, B, 1);
		Fmp4__Zero(M, B, 16);
		Fmp4__U16(M, B, C->Width);
		Fmp4__U16(M, B, C->Height);
		Fmp4__U32(M, B, 0x480000);
		Fmp4__U32(M, B, 0x480000);
		Fmp4__U32(M, B, 0);
		Fmp4__U16(M, B, 1);
		Fmp4__Zero(M, B, 32);
		Fmp4__U16(M, B, 24);
		Fmp4__U16(M, B, 0xffff);
		Fmp4__WriteHvcC(M, B);
		size_t Colr = Fmp4__Begin(M, B, "colr");
		Fmp4__Put(M, B, "nclx", 4);
		Fmp4__U16(M, B, C->Primaries);
		Fmp4__U16(M, B, C->Transfer);
		Fmp4__U16(M, B, C->Matrix);
		Fmp4__U8(M, B, C->FullRange ? 0x80 : 0);
		Fmp4__End(M, B, Colr);
		Fmp4__End(M, B, Entry);
	}
	else
	{
		Fmp4__WriteAudioEntry(M, B);
	}
	Fmp4__End(M, B, Box);

	// sample tables are empty, samples are described by fragments
	const char* Empty[] = { "stts", "stsc", "stco" };
	for (int i = 0; i < 3; i++)
	{
		Box = Fmp4__BeginFull(M, B, Empty[i], 0, 0);
		Fmp4__U32(M, B, 0);
		Fmp4__End(M, B, Box);
	}
	Box = Fmp4__BeginFull(M, B, "stsz", 0, 0);
	Fmp4__U32(M, B, 0);
	Fmp4__U32(M, B, 0);
	Fmp4__End(M, B, Box);

	Fmp4__End(M, B, Stbl);
	Fmp4__End(M, B, Minf);
	Fmp4__End(M, B, Mdia);
	Fmp4__End(M, B, Trak);
}

static void Fmp4__WriteHeader(Fmp4* M)
{
	Fmp4Buffer B = { 0 };
	uint32_t Tracks = M->Config.Audio != FMP4_AUDIO_NONE ? 2 : 1;

	size_t Box = Fmp4__Begin(M, &B, "ftyp");
	Fmp4__Put(M, &B, "isom", 4);
	Fmp4__U32(M, &B, 0x200);
	Fmp4__Put(M, &B, "isomiso6mp41", 12);
	Fmp4__End(M, &B, Box);

	size_t Moov = Fmp4__Begin(M, &B, "moov");

	Box = Fmp4__BeginFull(M, &B, "mvhd", 0, 0);
	Fmp4__U32(M, &B, 0);
	Fmp4__U32(M, &B, 0);
	Fmp4__U32(M, &B, 1000);
	M->MvhdDurationPos = M->Position + B.Size;
	Fmp4__U32(M, &B, 0);
	Fmp4__U32(M, &B, 0x10000);
	Fmp4__U16(M, &B, 0x100);
	Fmp4__Zero(M, &B, 10);
	Fmp4__Matrix(M, &B);
	Fmp4__Zero(M, &B, 24);
	Fmp4__U32(M, &B, Tracks + 1);
	Fmp4__End(M, &B, Box);

	for (uint32_t Id = 1; Id <= Tracks; Id++)
	{
		Fmp4__WriteTrak(M, &B, Id);
	}

	size_t Mvex = Fmp4__Begin(M, &B, "mvex");
	Box = Fmp4__BeginFull(M, &B, "mehd", 0, 0);
	M->MehdDurationPos = M->Position + B.Size;
	Fmp4__U32(M, &B, 0);
	Fmp4__End(M, &B, Box);
	for (uint32_t Id = 1; Id <= Tracks; Id++)
	{
		Box = Fmp4__BeginFull(M, &B, "trex", 0, 0);
		Fmp4__U32(M, &B, Id);
		Fmp4__U32(M, &B, 1);
		Fmp4__Zero(M, &B, 12);
		Fmp4__End(M, &B, Box);
	}
	// without the mehd duration (unfinished file) players count the length from fragments
	Fmp4__End(M, &B, Mvex);
	Fmp4__End(M, &B, Moov);

	Fmp4__Output(M, B.Data, B.Size);
	free(B.Data);
	M->HeaderWritten = true;
}

//
// fragments
//

static int Fmp4__CompareTime(const void* A, const void* B)
{
	int64_t X = *(const int64_t*)A;
	int64_t Y = *(const int64_t*)B;
	return X < Y ? -1 : X > Y ? 1 : 0;
}

// removes first Count samples together with their data
static void Fmp4__Drop(Fmp4Track* T, size_t Count)
{
	if (Count == 0)
	{
		return;
	}
	size_t Bytes = Count < T->Count ? T->Items[Count].Offset : T->Data.Size;
	memmove(T->Data.Data, T->Data.Data + Bytes, T->Data.Size - Bytes);
	T->Data.Size -= Bytes;
	memmove(T->Items, T->Items + Count, (T->Count - Count) * sizeof(*T->Items));
	T->Count -= Count;
	for (size_t i = 0; i < T->Count; i++)
	{
		T->Items[i].Offset -= Bytes;
	}
}

// writes one moof + mdat with first VideoCount video and AudioCount audio samples.
// VideoLimit is the presentation time of the first video sample that stays, or INT64_MAX when none does
static void Fmp4__Fragment(Fmp4* M, size_t VideoCount, size_t AudioCount, int64_t VideoLimit)
{
	if (M->Failed || (VideoCount == 0 && AudioCount == 0))
	{
		return;
	}
	// decode times are the presentation times in increasing order, so no encoder specific timestamps are needed
	int64_t* Decode = NULL;
	if (VideoCount != 0)
	{
		Decode = (int64_t*)malloc(VideoCount * sizeof(*Decode));
		if (Decode == NULL)
		{
			M->Failed = true;
			return;
		}
		for (size_t i = 0; i < VideoCount; i++)
		{
			Decode[i] = M->Video.Items[i].Time;
		}
		qsort(Decode, VideoCount, sizeof(*Decode), &Fmp4__CompareTime);
	}
	if (!M->HeaderWritten)
	{
		for (size_t i = 0; i < VideoCount; i++)
		{
			int64_t Delay = Decode[i] - M->Video.Items[i].Time;
			M->Delay = Delay > M->Delay ? Delay : M->Delay;
		}
		Fmp4__WriteHeader(M);
	}

	Fmp4Buffer B = { 0 };
	uint64_t MoofOffset = M->Position;
	size_t VideoOffsetAt = 0;
	size_t AudioOffsetAt = 0;
	size_t VideoBytes = VideoCount == 0 ? 0 : VideoCount < M->Video.Count ? M->Video.Items[VideoCount].Offset : M->Video.Data.Size;
	size_t AudioBytes = AudioCount == 0 ? 0 : AudioCount < M->Audio.Count ? M->Audio.Items[AudioCount].Offset : M->Audio.Data.Size;
	uint32_t KeySample = 0;
	int64_t KeyTime = 0;

	size_t Moof = Fmp4__Begin(M, &B, "moof");
	size_t Box = Fmp4__BeginFull(M, &B, "mfhd", 0, 0);
	Fmp4__U32(M, &B, ++M->Sequence);
	Fmp4__End(M, &B, Box);

	if (VideoCount != 0)
	{
		size_t Traf = Fmp4__Begin(M, &B, "traf");
		Box = Fmp4__BeginFull(M, &B, "tfhd", 0, 0x020000);  // offsets count from moof
		Fmp4__U32(M, &B, 1);
		Fmp4__End(M, &B, Box);
		Box = Fmp4__BeginFull(M, &B, "tfdt", 1, 0);
		Fmp4__U64(M, &B, (uint64_t)Decode[0]);
		Fmp4__End(M, &B, Box);
		// data offset, duration, size, flags, signed composition offset
		Box = Fmp4__BeginFull(M, &B, "trun", 1, 0x000f01);
		Fmp4__U32(M, &B, (uint32_t)VideoCount);
		VideoOffsetAt = B.Size;
		Fmp4__U32(M, &B, 0);
		for (size_t i = 0; i < VideoCount; i++)
		{
			const Fmp4Sample* S = &M->Video.Items[i];
			int64_t Duration;
			if (i + 1 < VideoCount)
			{
				Duration = Decode[i + 1] - Decode[i];
			}
			else if (VideoLimit != INT64_MAX)
			{
				Duration = VideoLimit - Decode[i];
			}
			else
			{
				Duration = M->Video.Items[i].Duration;
			}
			if (Duration < 0)
			{
				Duration = 0;
			}
			Fmp4__U32(M, &B, (uint32_t)Duration);
			Fmp4__U32(M, &B, S->Size);
			Fmp4__U32(M, &B, S->Key ? 0x02000000 : 0x01010000);
			Fmp4__U32(M, &B, (uint32_t)(int32_t)(S->Time - Decode[i] + M->Delay));
			if (S->Key && KeySample == 0)
			{
				KeySample = (uint32_t)i + 1;
				KeyTime = S->Time;
			}
			if (i + 1 == VideoCount)
			{
				M->VideoEnd = Decode[i] + Duration;
			}
		}
		Fmp4__End(M, &B, Box);
		Fmp4__End(M, &B, Traf);
	}

	if (AudioCount != 0)
	{
		size_t Traf = Fmp4__Begin(M, &B, "traf");
		Box = Fmp4__BeginFull(M, &B, "tfhd", 0, 0x020000);
		Fmp4__U32(M, &B, 2);
		Fmp4__End(M, &B, Box);
		Box = Fmp4__BeginFull(M, &B, "tfdt", 1, 0);
		Fmp4__U64(M, &B, (uint64_t)M->Audio.Items[0].Time);
		Fmp4__End(M, &B, Box);
		Box = Fmp4__BeginFull(M, &B, "trun", 0, 0x000301);
		Fmp4__U32(M, &B, (uint32_t)AudioCount);
		AudioOffsetAt = B.Size;
		Fmp4__U32(M, &B, 0);
		for (size_t i = 0; i < AudioCount; i++)
		{
			const Fmp4Sample* S = &M->Audio.Items[i];
			int64_t Duration = i + 1 < M->Audio.Count ? M->Audio.Items[i + 1].Time - S->Time : S->Duration;
			Fmp4__U32(M, &B, (uint32_t)Duration);
			Fmp4__U32(M, &B, S->Size);
			M->AudioEnd = S->Time + Duration;
		}
		Fmp4__End(M, &B, Box);
		Fmp4__End(M, &B, Traf);
	}
	Fmp4__End(M, &B, Moof);

	size_t MoofSize = B.Size;
	if (VideoCount != 0)
	{
		Fmp4__Patch32(M, &B, VideoOffsetAt, (uint32_t)(MoofSize + 8));
	}
	if (AudioCount != 0)
	{
		Fmp4__Patch32(M, &B, AudioOffsetAt, (uint32_t)(MoofSize + 8 + VideoBytes));
	}
	Fmp4__U32(M, &B, (uint32_t)(8 + VideoBytes + AudioBytes));
	Fmp4__Put(M, &B, "mdat", 4);
	Fmp4__Put(M, &B, M->Video.Data.Data, VideoBytes);
	Fmp4__Put(M, &B, M->Audio.Data.Data, AudioBytes);

	// one write call per fragment
	Fmp4__Output(M, B.Data, B.Size);

	if (KeySample != 0 && !M->Failed)
	{
		if (M->IndexCount == M->IndexCapacity)
		{
			size_t Capacity = M->IndexCapacity ? M->IndexCapacity * 2 : 256;
			Fmp4Index* Index = (Fmp4Index*)realloc(M->Index, Capacity * sizeof(*Index));
			if (Index != NULL)
			{
				M->Index = Index;
				M->IndexCapacity = Capacity;
			}
		}
		if (M->IndexCount < M->IndexCapacity)  // without memory only seeking gets slower
		{
			Fmp4Index* I = &M->Index[M->IndexCount++];
			I->Time = (uint64_t)KeyTime;
			I->MoofOffset = MoofOffset;
			I->SampleNumber = KeySample;
		}
	}

	free(B.Data);
	free(Decode);
	Fmp4__Drop(&M->Video, VideoCount);
	Fmp4__Drop(&M->Audio, AudioCount);
}

// number of audio samples that start before the given video time
static size_t Fmp4__AudioBefore(const Fmp4* M, int64_t VideoTime)
{
	int64_t Limit = VideoTime / FMP4_VIDEO_TIMESCALE * M->Config.SampleRate
		+ VideoTime % FMP4_VIDEO_TIMESCALE * M->Config.SampleRate / FMP4_VIDEO_TIMESCALE;
	size_t Count = 0;
	while (Count < M->Audio.Count && M->Audio.Items[Count].Time < Limit)
	{
		Count++;
	}
	return Count;
}

static void Fmp4__TryFlush(Fmp4* M)
{
	const Fmp4Sample* V = M->Video.Items;
	size_t Count = M->Video.Count;
	if (Count < 3 || V[Count - 1].Time - V[0].Time < FMP4_VIDEO_TIMESCALE)
	{
		return;
	}

	int64_t Newest = V[0].Time;
	for (size_t i = 1; i < Count; i++)
	{
		Newest = V[i].Time > Newest ? V[i].Time : Newest;
	}

	// players expect a fragment to start with a key frame after a seek, so cuts are made there
	bool Forced = V[Count - 1].Time - V[0].Time >= FMP4_MAX_SECONDS * (int64_t)FMP4_VIDEO_TIMESCALE;

	// cut where every frame before is shown earlier than every frame after, and enough follows to be sure of that
	int64_t Earliest = V[Count - 1].Time;
	for (size_t Cut = Count - 1; Cut > 0; Cut--)
	{
		Earliest = V[Cut].Time < Earliest ? V[Cut].Time : Earliest;
		size_t After = Count - Cut;
		bool Safe = After >= FMP4_REORDER_FRAMES || (After >= 3 && Newest - Earliest >= FMP4_VIDEO_TIMESCALE);
		if (!Safe || !(V[Cut].Key || Forced))
		{
			continue;
		}
		bool Closed = true;
		for (size_t i = 0; i < Cut && Closed; i++)
		{
			Closed = V[i].Time < Earliest;
		}
		if (Closed)
		{
			Fmp4__Fragment(M, Cut, M->Config.Audio != FMP4_AUDIO_NONE ? Fmp4__AudioBefore(M, Earliest) : 0, Earliest);
			return;
		}
	}
}

static bool Fmp4__Add(Fmp4* M, Fmp4Track* T, const Fmp4Sample* Sample)
{
	if (T->Count == T->Capacity)
	{
		size_t Capacity = T->Capacity ? T->Capacity * 2 : 256;
		Fmp4Sample* Items = (Fmp4Sample*)realloc(T->Items, Capacity * sizeof(*Items));
		if (Items == NULL)
		{
			M->Failed = true;
			return false;
		}
		T->Items = Items;
		T->Capacity = Capacity;
	}
	T->Items[T->Count++] = *Sample;
	return true;
}

//
// interface
//

static void Fmp4_Init(Fmp4* M, const Fmp4Config* Config, Fmp4_WriteProc* Write, void* Context)
{
	memset(M, 0, sizeof(*M));
	M->Config = *Config;
	M->Write = Write;
	M->Context = Context;

	if (Config->Audio == FMP4_AUDIO_AAC)
	{
		// AAC LC AudioSpecificConfig, replaced by the one of the encoder when it gives it
		const uint32_t Rates[] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000 };
		uint32_t Rate = 3;
		for (uint32_t i = 0; i < 12; i++)
		{
			Rate = Rates[i] == Config->SampleRate ? i : Rate;
		}
		uint32_t Asc = (2 << 11) | (Rate << 7) | (Config->Channels << 3);
		M->AudioPrivate[0] = (uint8_t)(Asc >> 8);
		M->AudioPrivate[1] = (uint8_t)Asc;
		M->AudioPrivateSize = 2;
	}
	else if (Config->Audio == FMP4_AUDIO_FLAC)
	{
		// STREAMINFO of 16 bit FLAC with unknown frame sizes and length
		uint8_t* S = M->AudioPrivate;
		S[1] = 16;
		S[2] = 0xff;
		S[3] = 0xff;
		uint64_t Bits = ((uint64_t)Config->SampleRate << 44) | ((uint64_t)(Config->Channels - 1) << 41) | (15ull << 36);
		for (int i = 0; i < 8; i++)
		{
			S[10 + i] = (uint8_t)(Bits >> (56 - 8 * i));
		}
		M->AudioPrivateSize = 34;
	}
}

static void Fmp4_SetAudioPrivate(Fmp4* M, const uint8_t* Data, size_t Size)
{
	if (!M->HeaderWritten && Size >= 2 && Size <= sizeof(M->AudioPrivate))
	{
		memcpy(M->AudioPrivate, Data, Size);
		M->AudioPrivateSize = Size;
	}
}

// one encoded frame in decode order, Annex B. Time and Duration in 100 nsec units
static bool Fmp4_Video(Fmp4* M, const uint8_t* Data, size_t Size, int64_t Time, int64_t Duration)
{
	if (M->Failed)
	{
		return false;
	}
	Fmp4_SetVideoHeader(M, Data, Size);

	Fmp4Sample S = { 0 };
	S.Offset = M->Video.Data.Size;
	S.Time = Time < 0 ? 0 : Time;
	S.Duration = Duration;

	size_t Position = 0;
	const uint8_t* Nal;
	size_t NalSize;
	while (Fmp4__NextNal(Data, Size, &Position, &Nal, &NalSize))
	{
		if (NalSize < 2)
		{
			continue;
		}
		uint32_t Type = (Nal[0] >> 1) & 63;
		if (Type == 35)  // access unit delimiter
		{
			continue;
		}
		// parameter sets equal to the ones in the header are not repeated, changed ones stay in the stream
		if (Type >= 32 && Type <= 34 && M->ParamSize[Type - 32] == NalSize && memcmp(M->Params[Type - 32], Nal, NalSize) == 0)
		{
			continue;
		}
		S.Key = S.Key || (Type >= 16 && Type <= 21);
		Fmp4__U32(M, &M->Video.Data, (uint32_t)NalSize);
		Fmp4__Put(M, &M->Video.Data, Nal, NalSize);
	}
	S.Size = (uint32_t)(M->Video.Data.Size - S.Offset);

	bool Ready = M->ParamSize[0] && M->ParamSize[1] && M->ParamSize[2];
	bool First = M->Video.Count == 0 && !M->HeaderWritten;
	if (S.Size == 0 || (First && !(Ready && S.Key)))
	{
		M->Video.Data.Size = S.Offset;  // nothing can be decoded before the first key frame
		return !M->Failed;
	}
	if (Fmp4__Add(M, &M->Video, &S))
	{
		M->FrameCount++;
		M->KeyCount += S.Key;
		Fmp4__TryFlush(M);
	}
	return !M->Failed;
}

// one AAC or FLAC frame. Time and Duration in 100 nsec units
static bool Fmp4_Audio(Fmp4* M, const uint8_t* Data, size_t Size, int64_t Time, int64_t Duration)
{
	if (M->Failed || M->Config.Audio == FMP4_AUDIO_NONE || Size == 0)
	{
		return !M->Failed;
	}
	if (M->Config.Audio == FMP4_AUDIO_FLAC && Size >= 4 && memcmp(Data, "fLaC", 4) == 0)
	{
		if (Size >= 42)
		{
			Fmp4_SetAudioPrivate(M, Data + 8, 34);  // STREAMINFO of the stream header
		}
		return true;
	}

	int64_t Rate = M->Config.SampleRate;
	int64_t At = (Time < 0 ? 0 : Time) * Rate / FMP4_VIDEO_TIMESCALE;
	int64_t Length = M->Config.Audio == FMP4_AUDIO_AAC ? 1024 : (Duration * Rate + FMP4_VIDEO_TIMESCALE / 2) / FMP4_VIDEO_TIMESCALE;
	// frames follow each other exactly, rounding of the timestamps is ignored and only real gaps are kept
	if (M->AudioStarted && (At < M->AudioNext + Rate / 50))
	{
		At = M->AudioNext;
	}
	M->AudioStarted = true;
	M->AudioNext = At + Length;

	Fmp4Sample S = { 0 };
	S.Offset = M->Audio.Data.Size;
	S.Size = (uint32_t)Size;
	S.Time = At;
	S.Duration = Length;
	S.Key = true;
	Fmp4__Put(M, &M->Audio.Data, Data, Size);
	if (!Fmp4__Add(M, &M->Audio, &S))
	{
		return false;
	}
	// video stopped coming: audio must not pile up in memory
	if (M->HeaderWritten && At - M->Audio.Items[0].Time > 3 * Rate)
	{
		Fmp4__Fragment(M, 0, M->Audio.Count, INT64_MAX);
	}
	return !M->Failed;
}

// writes what is left, the seek index and the duration
static bool Fmp4_Finish(Fmp4* M)
{
	if (M->Video.Count != 0 || M->HeaderWritten)
	{
		Fmp4__Fragment(M, M->Video.Count, M->Audio.Count, INT64_MAX);
	}
	if (M->HeaderWritten && !M->Failed)
	{
		Fmp4Buffer B = { 0 };
		size_t Mfra = Fmp4__Begin(M, &B, "mfra");
		size_t Box = Fmp4__BeginFull(M, &B, "tfra", 1, 0);
		Fmp4__U32(M, &B, 1);
		Fmp4__U32(M, &B, 0x3f);  // 4 byte traf, trun and sample numbers
		Fmp4__U32(M, &B, (uint32_t)M->IndexCount);
		for (size_t i = 0; i < M->IndexCount; i++)
		{
			Fmp4__U64(M, &B, M->Index[i].Time);
			Fmp4__U64(M, &B, M->Index[i].MoofOffset);
			Fmp4__U32(M, &B, 1);
			Fmp4__U32(M, &B, 1);
			Fmp4__U32(M, &B, M->Index[i].SampleNumber);
		}
		Fmp4__End(M, &B, Box);
		Box = Fmp4__BeginFull(M, &B, "mfro", 0, 0);
		Fmp4__U32(M, &B, (uint32_t)(B.Size + 4 - Mfra));
		Fmp4__End(M, &B, Box);
		Fmp4__End(M, &B, Mfra);
		Fmp4__Output(M, B.Data, B.Size);

		uint64_t Video = (uint64_t)M->VideoEnd / (FMP4_VIDEO_TIMESCALE / 1000);
		uint64_t Audio = M->Config.Audio != FMP4_AUDIO_NONE ? (uint64_t)M->AudioEnd * 1000 / M->Config.SampleRate : 0;
		uint64_t Duration = Video > Audio ? Video : Audio;
		B.Size = 0;
		Fmp4__U32(M, &B, (uint32_t)Duration);
		if (!M->Failed)
		{
			M->Failed = !M->Write(M->Context, M->MvhdDurationPos, B.Data, B.Size)
			         || !M->Write(M->Context, M->MehdDurationPos, B.Data, B.Size);
		}
		free(B.Data);
	}
	return !M->Failed;
}

static void Fmp4_Free(Fmp4* M)
{
	free(M->Video.Items);
	free(M->Video.Data.Data);
	free(M->Audio.Items);
	free(M->Audio.Data.Data);
	free(M->Index);
	memset(M, 0, sizeof(*M));
}
