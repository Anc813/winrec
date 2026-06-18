#pragma once

#include "winrec.h"
#include "winrec_config.h"
#include "winrecs_tex_resize.h"
#include "winrecs_yuv_convert.h"
#include <mfapi.h>
#include <mfidl.h>

extern void WriteLog(LPCWSTR fmt, ...);
#include <mfreadwrite.h>
#include <wmcodecdsp.h>
#include <codecapi.h>
#include <d3d11_4.h>
#include <evr.h>

#define ENCODER_VIDEO_BUFFER_COUNT 8
#define ENCODER_AUDIO_BUFFER_COUNT 16
#define MAX_STREAMS 16

#ifndef Assert
#define Assert(x) do { if (!(x)) { OutputDebugStringW(L"WREC ASSERT: " WREC__FILE__ WREC__LINE__ #x "\n"); __debugbreak(); } } while(0)
#endif

// Custom IMFMediaBuffer implementation to wrap raw memory buffers without copying
typedef struct
{
    IMFMediaBuffer Buffer;
    uint8_t* SampleData;
    uint32_t SampleByteCount;
    uint32_t References;
}
EncoderAudioBuffer;

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__QueryInterface(IMFMediaBuffer* this, REFIID Riid, void** Object)
{
    if (Object == NULL) return E_POINTER;
    if (IsEqualGUID(Riid, &IID_IMFMediaBuffer) || IsEqualGUID(Riid, &IID_IUnknown))
    {
        *Object = this;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE EncoderAudioBuffer__AddRef(IMFMediaBuffer* this)
{
    EncoderAudioBuffer* Buffer = CONTAINING_RECORD(this, EncoderAudioBuffer, Buffer);
    return Buffer->References += 1;
}

static ULONG STDMETHODCALLTYPE EncoderAudioBuffer__Release(IMFMediaBuffer* this)
{
    EncoderAudioBuffer* Buffer = CONTAINING_RECORD(this, EncoderAudioBuffer, Buffer);
    return Buffer->References -= 1;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__Lock(IMFMediaBuffer* this, BYTE** OutBuffer, DWORD* OutMaxLength, DWORD* OutCurrentLength)
{
    EncoderAudioBuffer* Buffer = CONTAINING_RECORD(this, EncoderAudioBuffer, Buffer);
    *OutBuffer = Buffer->SampleData;
    if (OutMaxLength) *OutMaxLength = Buffer->SampleByteCount;
    if (OutCurrentLength) *OutCurrentLength = Buffer->SampleByteCount;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__Unlock(IMFMediaBuffer* this) { return S_OK; }

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__GetCurrentLength(IMFMediaBuffer* this, DWORD* OutCurrentLength)
{
    EncoderAudioBuffer* Buffer = CONTAINING_RECORD(this, EncoderAudioBuffer, Buffer);
    *OutCurrentLength = Buffer->SampleByteCount;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__SetCurrentLength(IMFMediaBuffer* this, DWORD InCurrentLength) { return E_NOTIMPL; }

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__GetMaxLength(IMFMediaBuffer* this, DWORD* OutMaxLength)
{
    EncoderAudioBuffer* Buffer = CONTAINING_RECORD(this, EncoderAudioBuffer, Buffer);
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

typedef struct
{
    IMFTransform* Resampler;
    IMFSample* AudioSample[ENCODER_AUDIO_BUFFER_COUNT];
    _Atomic(uint64_t) AudioSampleAvailable;

    IMFSample* AudioInputSample;
    DWORD AudioFrameSize;
    DWORD AudioSampleRate;
    int StreamIndex; // Stream index in Sink Writer (-1 if Mixed Mode)
    uint64_t NextSampleTime; // Expected relative timestamp of next sample in 100-ns units

    // Mixer Queue (only used in Mixed Mode)
    short* MixerBuffer;
    uint32_t MixerBufferSize;      // In short samples
    uint64_t MixerWritePtr;         // In short samples
    uint64_t MixerReadPtr;          // In short samples
    uint64_t MixerSamplesWritten;   // Total short samples written to this queue
    bool Active;
    bool IsLoopback;
}
WrecEncoderStream;

typedef struct
{
    IMFAsyncCallback AudioSampleCallback;
    IMFSinkWriter* Writer;
    WrecEncoderStream Streams[MAX_STREAMS];
    int StreamCount;
    UINT64 StartTime;
    bool Stopping;

    // Mixing state
    uint64_t MixerMixedSamples;     // Total short samples mixed and written so far
    WrecConfig* Config;
    short* MixerScratchBuffer;
    uint32_t MixerScratchBufferSize; // In short samples

    // Video state
    int VideoStreamIndex;
    int MixedStreamIndex;
    IMFAsyncCallback VideoSampleCallback;

    ID3D11DeviceContext* Context;
    ID3D11Multithread* Multithread;
    ID3D11RenderTargetView* InputView;
    TexResize Resize;
    YuvConvert Convert;
    YuvConvertOutput ConvertOutput[ENCODER_VIDEO_BUFFER_COUNT];
    IMFSample* VideoSample[ENCODER_VIDEO_BUFFER_COUNT];
    _Atomic(uint64_t) VideoSampleAvailable;
    
    DWORD InputWidth;
    DWORD InputHeight;
    DWORD OutputWidth;
    DWORD OutputHeight;
    DWORD FramerateNum;
    DWORD FramerateDen;
    bool VideoDiscontinuity;
    UINT64 VideoLastTime;
    UINT64 VideoTotalFrames;
}
WrecEncoder;

typedef struct
{
    WAVEFORMATEX* AudioFormats[MAX_STREAMS];
    bool IsLoopback[MAX_STREAMS];
    int StreamCount;
    WrecConfig* Config;

    // Video config
    bool HasVideo;
    DWORD VideoInputWidth;   // Native capture size (for TexResize input texture)
    DWORD VideoInputHeight;
    DWORD VideoWidth;        // Encoded output size
    DWORD VideoHeight;
    DWORD VideoFps;
    DWORD VideoQuality; // 0 to 100
    
    // D3D11 Device for video processing
    ID3D11Device* D3D11Device;
}
WrecEncoderConfig;

static void WrecEncoder_Init(WrecEncoder* Encoder);
static bool WrecEncoder_Start(WrecEncoder* Encoder, LPWSTR FileName, const WrecEncoderConfig* Config);
static void WrecEncoder_Stop(WrecEncoder* Encoder);
static void WrecEncoder_NewSamples(WrecEncoder* Encoder, int StreamIdx, LPCVOID Samples, DWORD FrameCount, uint64_t Time);
static bool WrecEncoder_AddInputStream(WrecEncoder* Encoder, int StreamIdx, WAVEFORMATEX* Format, bool IsLoopback);

#include <mferror.h>

#define MFT64(high, low) (((UINT64)high << 32) | (low))

static HRESULT STDMETHODCALLTYPE WrecEncoder__QueryInterface(IMFAsyncCallback* this, REFIID riid, void** Object)
{
    if (Object == NULL) return E_POINTER;
    if (IsEqualGUID(&IID_IUnknown, riid) || IsEqualGUID(&IID_IMFAsyncCallback, riid))
    {
        *Object = this;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE WrecEncoder__AddRef(IMFAsyncCallback* this) { return 1; }
static ULONG STDMETHODCALLTYPE WrecEncoder__Release(IMFAsyncCallback* this) { return 1; }

static HRESULT STDMETHODCALLTYPE WrecEncoder__GetParameters(IMFAsyncCallback* this, DWORD* Flags, DWORD* Queue)
{
    *Flags = 0;
    *Queue = MFASYNC_CALLBACK_QUEUE_MULTITHREADED;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE WrecEncoder__AudioInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
    WrecEncoder* Enc = CONTAINING_RECORD(this, WrecEncoder, AudioSampleCallback);

    IUnknown* Object;
    IMFSample* Sample;

    IMFAsyncResult_GetObject(Result, &Object);
    IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample);
    IUnknown_Release(Object);

    for (int s = 0; s < Enc->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Enc->Streams[s];
        for (size_t Index = 0; Index < ARRAYSIZE(Stream->AudioSample); Index++)
        {
            if (Sample == Stream->AudioSample[Index])
            {
                atomic_fetch_or(&Stream->AudioSampleAvailable, 1ULL << Index);
                WakeByAddressSingle((PVOID)&Stream->AudioSampleAvailable);
                // Keep the sample resurrected with ref count 1 for reuse by NOT releasing it here.
                return S_OK;
            }
        }
    }

    IMFSample_Release(Sample);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE WrecEncoder__VideoInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
    WrecEncoder* Enc = CONTAINING_RECORD(this, WrecEncoder, VideoSampleCallback);

    IUnknown* Object;
    IMFSample* Sample;

    IMFAsyncResult_GetObject(Result, &Object);
    IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample);
    IUnknown_Release(Object);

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

static IMFAsyncCallbackVtbl WrecEncoder__AudioSampleCallbackVtbl =
{
    .QueryInterface = &WrecEncoder__QueryInterface,
    .AddRef         = &WrecEncoder__AddRef,
    .Release        = &WrecEncoder__Release,
    .GetParameters  = &WrecEncoder__GetParameters,
    .Invoke         = &WrecEncoder__AudioInvoke,
};

static IMFAsyncCallbackVtbl WrecEncoder__VideoSampleCallbackVtbl =
{
    .QueryInterface = &WrecEncoder__QueryInterface,
    .AddRef         = &WrecEncoder__AddRef,
    .Release        = &WrecEncoder__Release,
    .GetParameters  = &WrecEncoder__GetParameters,
    .Invoke         = &WrecEncoder__VideoInvoke,
};

static void WrecEncoder__MixAndWrite(WrecEncoder* Encoder);
static void WrecEncoder__PushSilenceToMixer(WrecEncoder* Encoder, int StreamIdx, uint64_t Count);
static void WrecEncoder__PushToMixer(WrecEncoder* Encoder, int StreamIdx, const short* Samples, uint32_t SampleCount);

static void WrecEncoder__OutputAudioSamples(WrecEncoder* Encoder, int StreamIdx)
{
    WrecEncoderStream* Stream = &Encoder->Streams[StreamIdx];
    for (;;)
    {
        uint64_t Available = atomic_load(&Stream->AudioSampleAvailable);
        while (Available == 0)
        {
            if (Encoder->Stopping)
            {
                break;
            }
            uint64_t Zero = 0;
            WaitOnAddress((PVOID)&Stream->AudioSampleAvailable, &Zero, sizeof(Zero), INFINITE);
            Available = atomic_load(&Stream->AudioSampleAvailable);
        }

        if (Available == 0)
        {
            break;
        }

        DWORD Index;
        _BitScanForward64(&Index, Available);

        IMFSample* Sample = Stream->AudioSample[Index];

        DWORD Status;
        MFT_OUTPUT_DATA_BUFFER Output = { .dwStreamID = 0, .pSample = Sample };
        HRESULT hr = IMFTransform_ProcessOutput(Stream->Resampler, 0, 1, &Output, &Status);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
        {
            break;
        }

        atomic_fetch_and(&Stream->AudioSampleAvailable, ~(1ULL << Index));

        IMFTrackedSample* Tracked;
        IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked);
        IMFTrackedSample_SetAllocator(Tracked, &Encoder->AudioSampleCallback, (IUnknown*)Tracked);

        if (Stream->StreamIndex == -1)
        {
            // Mixed Mode: push resampled PCM to the mixer queue
            IMFMediaBuffer* MediaBuffer;
            IMFSample_GetBufferByIndex(Sample, 0, &MediaBuffer);
            BYTE* Data;
            DWORD Length;
            IMFMediaBuffer_Lock(MediaBuffer, &Data, NULL, &Length);

            WrecEncoder__PushToMixer(Encoder, StreamIdx, (const short*)Data, Length / sizeof(short));

            IMFMediaBuffer_Unlock(MediaBuffer);
            IMFMediaBuffer_Release(MediaBuffer);

            // Detach allocator callback before releasing Tracked to prevent callback triggering
            IMFTrackedSample_SetAllocator(Tracked, NULL, NULL);

            // Return buffer back to available list immediately since we copied it
            atomic_fetch_or(&Stream->AudioSampleAvailable, 1ULL << Index);
            WakeByAddressSingle((PVOID)&Stream->AudioSampleAvailable);

            // Release the local tracked pointer; sample's ref count remains 1
            IMFTrackedSample_Release(Tracked);
        }
        else
        {
            // Multitrack Mode: write directly to specific stream index
            IMFSinkWriter_WriteSample(Encoder->Writer, Stream->StreamIndex, Sample);

            // Release local references. Writing will decrement asynchronously and trigger callback.
            IMFTrackedSample_Release(Tracked);
            IMFSample_Release(Sample);
        }
    }
}

static void WrecEncoder__PushToMixer(WrecEncoder* Encoder, int StreamIdx, const short* Samples, uint32_t SampleCount)
{
    WrecEncoderStream* Stream = &Encoder->Streams[StreamIdx];
    uint32_t Available = Stream->MixerBufferSize - (uint32_t)(Stream->MixerWritePtr - Stream->MixerReadPtr);
    if (SampleCount > Available)
    {
        OutputDebugStringW(L"WREC MIXER: Buffer overflow! Dropping samples.\n");
        return;
    }

    for (uint32_t i = 0; i < SampleCount; i++)
    {
        Stream->MixerBuffer[(Stream->MixerWritePtr + i) % Stream->MixerBufferSize] = Samples[i];
    }
    Stream->MixerWritePtr += SampleCount;
    Stream->MixerSamplesWritten += SampleCount;

    WrecEncoder__MixAndWrite(Encoder);
}

static void WrecEncoder__PushSilenceToMixer(WrecEncoder* Encoder, int StreamIdx, uint64_t Count)
{
    WrecEncoderStream* Stream = &Encoder->Streams[StreamIdx];
    uint32_t Available = Stream->MixerBufferSize - (uint32_t)(Stream->MixerWritePtr - Stream->MixerReadPtr);
    if (Count > Available)
    {
        Count = Available;
    }

    uint32_t CountToPush = (uint32_t)Count;
    for (uint32_t i = 0; i < CountToPush; i++)
    {
        Stream->MixerBuffer[(Stream->MixerWritePtr + i) % Stream->MixerBufferSize] = 0;
    }
    Stream->MixerWritePtr += CountToPush;
    Stream->MixerSamplesWritten += CountToPush;
}

static void WrecEncoder__MixAndWrite(WrecEncoder* Encoder)
{
    uint64_t MinSamplesWritten = 0xFFFFFFFFFFFFFFFFULL;
    bool HasActiveStreams = false;

    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];
        if (Stream->Active)
        {
            HasActiveStreams = true;
            if (Stream->MixerSamplesWritten < MinSamplesWritten)
            {
                MinSamplesWritten = Stream->MixerSamplesWritten;
            }
        }
    }

    if (!HasActiveStreams) return;
    if (MinSamplesWritten <= Encoder->MixerMixedSamples) return;

    uint32_t CountToMix = (uint32_t)(MinSamplesWritten - Encoder->MixerMixedSamples);

    if (CountToMix > Encoder->MixerScratchBufferSize)
    {
        uint32_t NewSize = CountToMix;
        short* NewBuffer = NULL;
        if (Encoder->MixerScratchBuffer)
        {
            NewBuffer = (short*)HeapReAlloc(GetProcessHeap(), 0, Encoder->MixerScratchBuffer, NewSize * sizeof(short));
        }
        else
        {
            NewBuffer = (short*)HeapAlloc(GetProcessHeap(), 0, NewSize * sizeof(short));
        }
        if (!NewBuffer) return;
        Encoder->MixerScratchBuffer = NewBuffer;
        Encoder->MixerScratchBufferSize = NewSize;
    }
    short* MixedBuffer = Encoder->MixerScratchBuffer;

    if (Encoder->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
    {
        uint32_t FrameCount = CountToMix / 2;
        for (uint32_t f = 0; f < FrameCount; f++)
        {
            uint32_t i_left = 2 * f;
            uint32_t i_right = 2 * f + 1;

            int SumLeft = 0;
            int SumRight = 0;

            for (int s = 0; s < Encoder->StreamCount; s++)
            {
                WrecEncoderStream* Stream = &Encoder->Streams[s];
                if (Stream->Active)
                {
                    short valL = Stream->MixerBuffer[(Stream->MixerReadPtr + i_left) % Stream->MixerBufferSize];
                    short valR = Stream->MixerBuffer[(Stream->MixerReadPtr + i_right) % Stream->MixerBufferSize];
                    int valMono = (valL + valR) / 2;

                    if (Stream->IsLoopback)
                    {
                        SumRight += valMono;
                    }
                    else
                    {
                        SumLeft += valMono;
                    }
                }
            }

            if (SumLeft > 32767) SumLeft = 32767;
            if (SumLeft < -32768) SumLeft = -32768;
            MixedBuffer[i_left] = (short)SumLeft;

            if (SumRight > 32767) SumRight = 32767;
            if (SumRight < -32768) SumRight = -32768;
            MixedBuffer[i_right] = (short)SumRight;
        }
    }
    else
    {
        uint32_t FrameCount = CountToMix / 2;
        for (uint32_t f = 0; f < FrameCount; f++)
        {
            uint32_t i_left = 2 * f;
            uint32_t i_right = 2 * f + 1;

            int SumLeft = 0;
            int SumRight = 0;

            for (int s = 0; s < Encoder->StreamCount; s++)
            {
                WrecEncoderStream* Stream = &Encoder->Streams[s];
                if (Stream->Active)
                {
                    short valL = Stream->MixerBuffer[(Stream->MixerReadPtr + i_left) % Stream->MixerBufferSize];
                    short valR = Stream->MixerBuffer[(Stream->MixerReadPtr + i_right) % Stream->MixerBufferSize];

                    if (Stream->IsLoopback)
                    {
                        SumLeft += valL;
                        SumRight += valR;
                    }
                    else
                    {
                        // Microphones are often mono but captured as stereo with the right channel silent.
                        // Downmixing to mono (valL + valR) ensures the mic is audible in both ears
                        // without halving the volume for typical Left-only interfaces.
                        int valMono = valL + valR;
                        SumLeft += valMono;
                        SumRight += valMono;
                    }
                }
            }

            if (SumLeft > 32767) SumLeft = 32767;
            if (SumLeft < -32768) SumLeft = -32768;
            MixedBuffer[i_left] = (short)SumLeft;

            if (SumRight > 32767) SumRight = 32767;
            if (SumRight < -32768) SumRight = -32768;
            MixedBuffer[i_right] = (short)SumRight;
        }
    }

    IMFMediaBuffer* MediaBuffer;
    MFCreateMemoryBuffer(CountToMix * sizeof(short), &MediaBuffer);

    BYTE* DestData;
    IMFMediaBuffer_Lock(MediaBuffer, &DestData, NULL, NULL);
    CopyMemory(DestData, MixedBuffer, CountToMix * sizeof(short));
    IMFMediaBuffer_SetCurrentLength(MediaBuffer, CountToMix * sizeof(short));
    IMFMediaBuffer_Unlock(MediaBuffer);

    IMFSample* Sample;
    MFCreateSample(&Sample);
    IMFSample_AddBuffer(Sample, MediaBuffer);
    IMFMediaBuffer_Release(MediaBuffer);

    uint64_t Duration = MFllMulDiv(CountToMix / 2, MF_UNITS_PER_SECOND, Encoder->Config->AudioSamplerate, 0);
    uint64_t Time = MFllMulDiv(Encoder->MixerMixedSamples / 2, MF_UNITS_PER_SECOND, Encoder->Config->AudioSamplerate, 0);

    IMFSample_SetSampleDuration(Sample, Duration);
    IMFSample_SetSampleTime(Sample, Time);

    IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->MixedStreamIndex, Sample);
    IMFSample_Release(Sample);

    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];
        if (Stream->Active)
        {
            Stream->MixerReadPtr += CountToMix;
        }
    }
    Encoder->MixerMixedSamples += CountToMix;
}

static void WrecEncoder__FlushMixer(WrecEncoder* Encoder)
{
    uint64_t MaxSamplesWritten = 0;
    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];
        if (Stream->Active && Stream->MixerSamplesWritten > MaxSamplesWritten)
        {
            MaxSamplesWritten = Stream->MixerSamplesWritten;
        }
    }

    if (MaxSamplesWritten == 0) return;

    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];
        if (Stream->Active && Stream->MixerSamplesWritten < MaxSamplesWritten)
        {
            uint64_t Gap = MaxSamplesWritten - Stream->MixerSamplesWritten;
            WrecEncoder__PushSilenceToMixer(Encoder, s, Gap);
        }
    }

    WrecEncoder__MixAndWrite(Encoder);
}

void WrecEncoder_Init(WrecEncoder* Encoder)
{
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    Encoder->AudioSampleCallback.lpVtbl = &WrecEncoder__AudioSampleCallbackVtbl;
    Encoder->VideoSampleCallback.lpVtbl = &WrecEncoder__VideoSampleCallbackVtbl;
    Encoder->StreamCount = 0;
    Encoder->MixerMixedSamples = 0;
    Encoder->Stopping = false;
    Encoder->MixerScratchBuffer = NULL;
    Encoder->MixerScratchBufferSize = 0;
}

bool WrecEncoder_Start(WrecEncoder* Encoder, LPWSTR FileName, const WrecEncoderConfig* Config)
{
    IMFSinkWriter* Writer = NULL;
    HRESULT hr;

    Encoder->StreamCount = Config->StreamCount;
    Encoder->Config = Config->Config;
    Encoder->MixerMixedSamples = 0;
    
    LARGE_INTEGER Qpc, Freq;
    QueryPerformanceCounter(&Qpc);
    QueryPerformanceFrequency(&Freq);
    Encoder->StartTime = MFllMulDiv(Qpc.QuadPart, MF_UNITS_PER_SECOND, Freq.QuadPart, 0);

    Encoder->Stopping = false;

    // 1. Create Sink Writer
    IMFAttributes* Attributes;
    MFCreateAttributes(&Attributes, 5);
    IMFAttributes_SetUINT32(Attributes, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    IMFAttributes_SetUINT32(Attributes, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    
    if (Config->D3D11Device)
    {
        UINT Token;
        IMFDXGIDeviceManager* Manager;
        if (SUCCEEDED(MFCreateDXGIDeviceManager(&Token, &Manager)))
        {
            IMFDXGIDeviceManager_ResetDevice(Manager, (IUnknown*)Config->D3D11Device, Token);
            IMFAttributes_SetUnknown(Attributes, &MF_SINK_WRITER_D3D_MANAGER, (IUnknown*)Manager);
            IMFDXGIDeviceManager_Release(Manager);
        }
    }

    if (Config->Config->FragmentedOutput)
    {
        IMFAttributes_SetGUID(Attributes, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_FMPEG4);
    }
    else
    {
        IMFAttributes_SetGUID(Attributes, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_MPEG4);
    }

    hr = MFCreateSinkWriterFromURL(FileName, NULL, Attributes, &Writer);
    IMFAttributes_Release(Attributes);

    if (FAILED(hr))
    {
        OutputDebugStringW(L"WREC: Cannot create output file\n");
        return false;
    }
    Encoder->Writer = Writer;

    Encoder->VideoStreamIndex = -1;
    if (Config->HasVideo && Config->VideoWidth > 0 && Config->VideoHeight > 0)
    {
        IMFMediaType* Type;
        MFCreateMediaType(&Type);
        IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFVideoFormat_H264);
        IMFMediaType_SetUINT32(Type, &MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);

        // Select the minimum H.264 level that supports the chosen resolution+FPS.
        // Without this, the Windows MFT silently clamps 1080p to 30 FPS (Level 4.0 limit).
        // Level 4.2 supports up to 1080p@60; Level 5.1 supports up to 4K@30; Level 5.2 for 4K@60.
        UINT32 H264Level;
        DWORD W = Config->VideoWidth, H = Config->VideoHeight, Fps = Config->VideoFps;
        if (W >= 3840 || H >= 2160)
            H264Level = (Fps > 30) ? eAVEncH264VLevel5_2 : eAVEncH264VLevel5_1;
        else if (W >= 2560 || H >= 1440)
            H264Level = (Fps > 30) ? eAVEncH264VLevel5_1 : eAVEncH264VLevel4_2;
        else
            H264Level = (Fps > 30) ? eAVEncH264VLevel4_2 : eAVEncH264VLevel4;
        IMFMediaType_SetUINT32(Type, &MF_MT_MPEG2_LEVEL, H264Level);

        IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_CHROMA_SITING, MFVideoChromaSubsampling_MPEG2);
        IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Wide);
        IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
        IMFMediaType_SetUINT32(Type, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        IMFMediaType_SetUINT32(Type, &MF_MT_TRANSFER_FUNCTION, MFVideoPrimaries_BT709);
        IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, MFT64(Config->VideoFps, 1));
        IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, MFT64(Config->VideoWidth, Config->VideoHeight));
        IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, 8000000); // Nominal bitrate to satisfy validation

        hr = IMFSinkWriter_AddStream(Writer, Type, &Encoder->VideoStreamIndex);
        IMFMediaType_Release(Type);
        if (FAILED(hr)) goto bail;

        MFCreateMediaType(&Type);
        IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFVideoFormat_NV12);
        IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, MFT64(Config->VideoFps, 1));
        IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, MFT64(Config->VideoWidth, Config->VideoHeight));

        hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->VideoStreamIndex, Type, NULL);
        IMFMediaType_Release(Type);
        if (FAILED(hr)) { WriteLog(L"WREC: Video SetInputMediaType failed: 0x%X\n", hr); goto bail; }

        ICodecAPI* CodecAPI;
        if (SUCCEEDED(IMFSinkWriter_GetServiceForStream(Writer, Encoder->VideoStreamIndex, &GUID_NULL, &IID_ICodecAPI, (LPVOID*)&CodecAPI)))
        {
            VARIANT RateControl = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_Quality };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVEncCommonRateControlMode, &RateControl);

            VARIANT Quality = { .vt = VT_UI4, .ulVal = Config->VideoQuality };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVEncCommonQuality, &Quality);

            VARIANT GopSize = { .vt = VT_UI4, .ulVal = Config->VideoFps * 4 };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVEncMPVGOPSize, &GopSize);

            VARIANT LowLatency = { .vt = VT_BOOL, .boolVal = VARIANT_FALSE };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVLowLatencyMode, &LowLatency);

            VARIANT Bframes = { .vt = VT_UI4, .ulVal = 2 };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVEncMPVDefaultBPictureCount, &Bframes);

            // Fix: Windows H.264 MFT writes time_scale=FPS in SPS instead of FPS*2,
            // causing players to report half the FPS as "Original frame rate".
            // Setting the frame rate explicitly via CodecAPI forces the correct SPS timing_info.
            VARIANT FrameRate = { .vt = VT_UI4, .ulVal = Config->VideoFps };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVEncVideoOutputFrameRate, &FrameRate);
            VARIANT FrameRateDen = { .vt = VT_UI4, .ulVal = 1 };
            ICodecAPI_SetValue(CodecAPI, &CODECAPI_AVEncVideoOutputFrameRateDenominator, &FrameRateDen);

            ICodecAPI_Release(CodecAPI);
        }
    }

    const GUID* Codec = (Config->Config->AudioCodec == WREC_AUDIO_AAC) ? &MFAudioFormat_AAC : &MFAudioFormat_FLAC;

    // 2. Configure Streams
    if (Config->Config->RecordMode == WREC_MODE_MIXED || Config->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
    {
        // Mixed Mode: Add exactly one mixed stream to the Sink Writer
        int OutStreamIdx = -1;
        IMFMediaType* Type;
        MFCreateMediaType(&Type);
        IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Codec);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels);
        if (Config->Config->AudioCodec == WREC_AUDIO_AAC)
        {
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Config->Config->AudioBitrate * 1000 / 8);
        }

        hr = IMFSinkWriter_AddStream(Writer, Type, &OutStreamIdx);
        IMFMediaType_Release(Type);
        if (FAILED(hr)) { WriteLog(L"WREC: Audio AddStream failed: 0x%X\n", hr); goto bail; }
        
        Encoder->MixedStreamIndex = OutStreamIdx;

        // Set input media type for the mixed stream (always 16-bit PCM, stereo, 48kHz output of resamplers)
        MFCreateMediaType(&Type);
        IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels);

        hr = IMFSinkWriter_SetInputMediaType(Writer, OutStreamIdx, Type, NULL);
        IMFMediaType_Release(Type);
        if (FAILED(hr)) { WriteLog(L"WREC: Audio SetInputMediaType failed: 0x%X\n", hr); goto bail; }
    }
    else
    {
        // Multitrack Mode or Separate Mode: Add one stream per device to the Sink Writer
        for (int i = 0; i < Config->StreamCount; i++)
        {
            int OutStreamIdx = -1;
            IMFMediaType* Type;
            MFCreateMediaType(&Type);
            IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
            IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Codec);
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate);
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels);
            if (Config->Config->AudioCodec == WREC_AUDIO_AAC)
            {
                IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Config->Config->AudioBitrate * 1000 / 8);
            }

            hr = IMFSinkWriter_AddStream(Writer, Type, &OutStreamIdx);
            IMFMediaType_Release(Type);
            if (FAILED(hr)) goto bail;

            Encoder->Streams[i].StreamIndex = OutStreamIdx;

            // Set input media type for this stream (resampler outputs 16-bit PCM, stereo, 48kHz)
            MFCreateMediaType(&Type);
            IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
            IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate);
            IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels);

            hr = IMFSinkWriter_SetInputMediaType(Writer, OutStreamIdx, Type, NULL);
            IMFMediaType_Release(Type);
            if (FAILED(hr)) goto bail;
        }
    }

    hr = IMFSinkWriter_BeginWriting(Writer);
    if (FAILED(hr)) { WriteLog(L"WREC: BeginWriting failed: 0x%X\n", hr); goto bail; }

    if (Config->HasVideo && Config->D3D11Device && Encoder->VideoStreamIndex >= 0)
    {
        ID3D11DeviceContext* Context;
        ID3D11Device_GetImmediateContext(Config->D3D11Device, &Context);

        ID3D11Multithread* Multithread;
        ID3D11DeviceContext_QueryInterface(Context, &IID_ID3D11Multithread, (void**)&Multithread);
        ID3D11Multithread_SetMultithreadProtected(Multithread, TRUE);

        DWORD InW = Config->VideoInputWidth  > 0 ? Config->VideoInputWidth  : Config->VideoWidth;
        DWORD InH = Config->VideoInputHeight > 0 ? Config->VideoInputHeight : Config->VideoHeight;

        TexResize_Create(&Encoder->Resize, Config->D3D11Device, InW, InH, Config->VideoWidth, Config->VideoHeight, true, D3D11_BIND_RENDER_TARGET);

        D3D11_RENDER_TARGET_VIEW_DESC InputViewDesc =
        {
            .Format = DXGI_FORMAT_B8G8R8A8_UNORM,
            .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
        ID3D11Device_CreateRenderTargetView(Config->D3D11Device, (ID3D11Resource*)Encoder->Resize.InputTexture, &InputViewDesc, &Encoder->InputView);

        FLOAT Black[] = { 0, 0, 0, 0 };
        ID3D11DeviceContext_ClearRenderTargetView(Context, Encoder->InputView, Black);

        YuvConvert_Create(&Encoder->Convert, Config->D3D11Device, Encoder->Resize.OutputTexture, Config->VideoWidth, Config->VideoHeight, YuvColorSpace_BT709, true);

        for (size_t OutputIndex = 0; OutputIndex < ENCODER_VIDEO_BUFFER_COUNT; OutputIndex++)
        {
            YuvConvertOutput_Create(&Encoder->ConvertOutput[OutputIndex], Config->D3D11Device, Config->VideoWidth, Config->VideoHeight, DXGI_FORMAT_NV12);
            ID3D11Texture2D* ConvertOutputTexture = Encoder->ConvertOutput[OutputIndex].Texture;

            IMFSample* VideoSample;
            hr = MFCreateVideoSampleFromSurface(NULL, &VideoSample);
            if (FAILED(hr)) { WriteLog(L"WREC: MFCreateVideoSampleFromSurface failed: 0x%X\n", hr); return false; }

            IMFMediaBuffer* Buffer;
            hr = MFCreateDXGISurfaceBuffer(&IID_ID3D11Texture2D, (IUnknown*)ConvertOutputTexture, 0, FALSE, &Buffer);
            if (FAILED(hr)) { WriteLog(L"WREC: MFCreateDXGISurfaceBuffer failed: 0x%X\n", hr); return false; }

            UINT32 MaxLength = 0;
            IMFMediaBuffer_GetMaxLength(Buffer, &MaxLength);
            IMFMediaBuffer_SetCurrentLength(Buffer, MaxLength);
            WriteLog(L"WREC: Video Buffer %d: MaxLength=%u\n", (int)OutputIndex, MaxLength);

            IMFSample_AddBuffer(VideoSample, Buffer);
            IMFMediaBuffer_Release(Buffer);

            Encoder->VideoSample[OutputIndex] = VideoSample;
        }

        Encoder->InputWidth  = InW;
        Encoder->InputHeight = InH;
        Encoder->OutputWidth  = Config->VideoWidth;
        Encoder->OutputHeight = Config->VideoHeight;
        Encoder->FramerateNum = Config->VideoFps;
        Encoder->FramerateDen = 1;

        WriteLog(L"WREC: Starting encoder for file %ls\n", FileName);
        WriteLog(L"WREC: Video size: %dx%d, Framerate: %d/%d\n", Config->VideoWidth, Config->VideoHeight, Encoder->FramerateNum, Encoder->FramerateDen);

        Encoder->VideoDiscontinuity = FALSE;
        Encoder->VideoLastTime = 0x8000000000000000ULL;
        Encoder->VideoTotalFrames = 0;

        atomic_init(&Encoder->VideoSampleAvailable, (1ULL << ENCODER_VIDEO_BUFFER_COUNT) - 1);

        ID3D11DeviceContext_AddRef(Context);
        ID3D11Multithread_AddRef(Multithread);
        Encoder->Context = Context;
        Encoder->Multithread = Multithread;
    }

    // 3. Configure Resamplers and buffers for each stream
    for (int s = 0; s < Config->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];
        WAVEFORMATEX* InputFormat = Config->AudioFormats[s];
        Stream->IsLoopback = Config->IsLoopback[s];

        if (Config->Config->RecordMode == WREC_MODE_MIXED || Config->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
        {
            Stream->StreamIndex = -1; // Flag for mixing
        }

        // Create Resampler
        CoCreateInstance(&CLSID_CResamplerMediaObject, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (LPVOID*)&Stream->Resampler);

        // Input type
        IMFMediaType* InType;
        MFCreateMediaType(&InType);
        MFInitMediaTypeFromWaveFormatEx(InType, InputFormat, sizeof(*InputFormat) + InputFormat->cbSize);
        IMFTransform_SetInputType(Stream->Resampler, 0, InType, 0);
        IMFMediaType_Release(InType);

        // Output type (always 16-bit PCM, stereo, 48kHz)
        WAVEFORMATEX OutFormat =
        {
            .wFormatTag = WAVE_FORMAT_PCM,
            .nChannels = (WORD)Config->Config->AudioChannels,
            .nSamplesPerSec = Config->Config->AudioSamplerate,
            .wBitsPerSample = 16,
        };
        OutFormat.nBlockAlign = OutFormat.nChannels * OutFormat.wBitsPerSample / 8;
        OutFormat.nAvgBytesPerSec = OutFormat.nSamplesPerSec * OutFormat.nBlockAlign;

        IMFMediaType* OutType;
        MFCreateMediaType(&OutType);
        MFInitMediaTypeFromWaveFormatEx(OutType, &OutFormat, sizeof(OutFormat));
        IMFTransform_SetOutputType(Stream->Resampler, 0, OutType, 0);
        IMFMediaType_Release(OutType);

        IMFTransform_ProcessMessage(Stream->Resampler, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);

        // Preallocate Output buffers
        for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
        {
            IMFSample* Sample;
            IMFMediaBuffer* Buffer;
            IMFTrackedSample* Tracked;

            MFCreateTrackedSample(&Tracked);
            IMFTrackedSample_QueryInterface(Tracked, &IID_IMFSample, (LPVOID*)&Sample);
            MFCreateMemoryBuffer(Config->Config->AudioSamplerate * Config->Config->AudioChannels * sizeof(short), &Buffer);
            IMFSample_AddBuffer(Sample, Buffer);
            IMFMediaBuffer_Release(Buffer);
            IMFTrackedSample_Release(Tracked);

            Stream->AudioSample[i] = Sample;
        }

        MFCreateSample(&Stream->AudioInputSample);
        Stream->AudioFrameSize = InputFormat->nBlockAlign;
        Stream->AudioSampleRate = InputFormat->nSamplesPerSec;
        Stream->NextSampleTime = 0;

        Assert(ENCODER_AUDIO_BUFFER_COUNT <= 64);
        atomic_init(&Stream->AudioSampleAvailable, (1ULL << ENCODER_AUDIO_BUFFER_COUNT) - 1);

        // Initialize Mixer Queue
        if (Config->Config->RecordMode == WREC_MODE_MIXED || Config->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
        {
            // 5 seconds of stereo samples at configured sample rate to absorb jitter and stop/drain delays
            Stream->MixerBufferSize = 5 * Config->Config->AudioSamplerate * Config->Config->AudioChannels;
            Stream->MixerBuffer = (short*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Stream->MixerBufferSize * sizeof(short));
            Stream->MixerWritePtr = 0;
            Stream->MixerReadPtr = 0;
            Stream->MixerSamplesWritten = 0;
        }
        else
        {
            Stream->MixerBuffer = NULL;
            Stream->MixerBufferSize = 0;
        }
        Stream->Active = true;
    }

    return true;

bail:
    WriteLog(L"WREC: WrecEncoder_Start failed during initialization!\n");
    for (int s = 0; s < Config->StreamCount; s++)
    {
        if (Encoder->Streams[s].Resampler) IMFTransform_Release(Encoder->Streams[s].Resampler);
    }
    if (Writer)
    {
        IMFSinkWriter_Release(Writer);
        DeleteFileW(FileName);
    }
    return false;
}

void WrecEncoder_Stop(WrecEncoder* Encoder)
{
    Encoder->Stopping = true;

    // Fill gaps with silence to keep all streams synchronized in length
    uint64_t MaxDuration = 0;
    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        if (Encoder->Streams[s].NextSampleTime > MaxDuration)
        {
            MaxDuration = Encoder->Streams[s].NextSampleTime;
        }
    }

    if (MaxDuration > 0)
    {
        for (int s = 0; s < Encoder->StreamCount; s++)
        {
            WrecEncoderStream* Stream = &Encoder->Streams[s];
            if (Stream->NextSampleTime < MaxDuration)
            {
                uint64_t GapTicks = MaxDuration - Stream->NextSampleTime;
                uint32_t SampleRate = Stream->AudioSampleRate;
                uint32_t FrameSize = Stream->AudioFrameSize;

                uint32_t ChunkFrames = SampleRate / 10; // 100ms chunk
                uint32_t ChunkBytes = ChunkFrames * FrameSize;
                BYTE* Silence = (BYTE*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, ChunkBytes);
                if (Silence)
                {
                    while (Stream->NextSampleTime < MaxDuration)
                    {
                        uint64_t RemainingTicks = MaxDuration - Stream->NextSampleTime;
                        uint32_t FramesToWrite = ChunkFrames;
                        uint64_t TicksToWrite = MFllMulDiv(FramesToWrite, MF_UNITS_PER_SECOND, SampleRate, 0);
                        if (TicksToWrite > RemainingTicks)
                        {
                            TicksToWrite = RemainingTicks;
                            FramesToWrite = (uint32_t)MFllMulDiv(TicksToWrite, SampleRate, MF_UNITS_PER_SECOND, 0);
                        }

                        if (FramesToWrite == 0)
                        {
                            break;
                        }

                        uint64_t AbsoluteTime = Encoder->StartTime + Stream->NextSampleTime;
                        WrecEncoder_NewSamples(Encoder, s, Silence, FramesToWrite, AbsoluteTime);
                    }
                    HeapFree(GetProcessHeap(), 0, Silence);
                }
            }
        }
    }

    // 1. Drain resamplers
    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];
        if (Stream->Resampler)
        {
            IMFTransform_ProcessMessage(Stream->Resampler, MFT_MESSAGE_COMMAND_DRAIN, 0);
            WrecEncoder__OutputAudioSamples(Encoder, s);
            IMFTransform_Release(Stream->Resampler);
            Stream->Resampler = NULL;
        }
    }

    // 2. In Mixed Mode, flush the mixer queues
    if (Encoder->Config->RecordMode == WREC_MODE_MIXED || Encoder->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
    {
        WrecEncoder__FlushMixer(Encoder);
    }

    // 3. Finalize file writing
    IMFSinkWriter_Finalize(Encoder->Writer);
    IMFSinkWriter_Release(Encoder->Writer);

    // 4. Release all preallocated samples and buffers
    for (int s = 0; s < Encoder->StreamCount; s++)
    {
        WrecEncoderStream* Stream = &Encoder->Streams[s];

        // 4a. Detach allocator callbacks from tracked samples to break MF circular refs
        for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
        {
            if (Stream->AudioSample[i])
            {
                IMFTrackedSample* Tracked = NULL;
                if (SUCCEEDED(IMFSample_QueryInterface(Stream->AudioSample[i], &IID_IMFTrackedSample, (LPVOID*)&Tracked)))
                {
                    IMFTrackedSample_SetAllocator(Tracked, NULL, NULL);
                    IMFTrackedSample_Release(Tracked);
                }
                IMFSample_Release(Stream->AudioSample[i]);
                Stream->AudioSample[i] = NULL;
            }
        }

        // 4b. Release input sample
        if (Stream->AudioInputSample)
        {
            IMFSample_Release(Stream->AudioInputSample);
            Stream->AudioInputSample = NULL;
        }

        if (Stream->MixerBuffer)
        {
            HeapFree(GetProcessHeap(), 0, Stream->MixerBuffer);
            Stream->MixerBuffer = NULL;
        }
    }

    if (Encoder->VideoStreamIndex >= 0)
    {
        for (size_t OutputIndex = 0; OutputIndex < ENCODER_VIDEO_BUFFER_COUNT; OutputIndex++)
        {
            if (Encoder->VideoSample[OutputIndex])
            {
                IMFTrackedSample* Tracked = NULL;
                if (SUCCEEDED(IMFSample_QueryInterface(Encoder->VideoSample[OutputIndex], &IID_IMFTrackedSample, (LPVOID*)&Tracked)))
                {
                    IMFTrackedSample_SetAllocator(Tracked, NULL, NULL);
                    IMFTrackedSample_Release(Tracked);
                }
                IMFSample_Release(Encoder->VideoSample[OutputIndex]);
                Encoder->VideoSample[OutputIndex] = NULL;
            }
            YuvConvertOutput_Release(&Encoder->ConvertOutput[OutputIndex]);
        }
        if (Encoder->Context)
        {
            YuvConvert_Release(&Encoder->Convert);
            TexResize_Release(&Encoder->Resize);
            ID3D11RenderTargetView_Release(Encoder->InputView);
            ID3D11Multithread_Release(Encoder->Multithread);
            ID3D11DeviceContext_Release(Encoder->Context);
            Encoder->Context = NULL;
        }
    }

    if (Encoder->MixerScratchBuffer)
    {
        HeapFree(GetProcessHeap(), 0, Encoder->MixerScratchBuffer);
        Encoder->MixerScratchBuffer = NULL;
        Encoder->MixerScratchBufferSize = 0;
    }
}

void WrecEncoder_NewSamples(WrecEncoder* Encoder, int StreamIdx, LPCVOID Samples, DWORD FrameCount, uint64_t Time)
{
    WrecEncoderStream* Stream = &Encoder->Streams[StreamIdx];
    if (!Stream->Active && !Encoder->Stopping) return;

    // Если пакет аудио пришел ДО начала записи (из старого буфера WASAPI), пропускаем его
    uint64_t Duration = MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Stream->AudioSampleRate, 0);
    if (Time + Duration <= Encoder->StartTime) return; 

    uint64_t RelTime = (Time > Encoder->StartTime) ? (Time - Encoder->StartTime) : 0;
    Stream->NextSampleTime = RelTime + Duration;

    // If in Mixed Mode, align this stream by inserting silence in case of a gap
    if (Encoder->Config->RecordMode == WREC_MODE_MIXED || Encoder->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
    {
        uint64_t TargetSampleOffset = MFllMulDiv(RelTime, Encoder->Config->AudioSamplerate, MF_UNITS_PER_SECOND, 0) * Encoder->Config->AudioChannels;
        uint64_t MaxJitterSamples = (Encoder->Config->AudioSamplerate * Encoder->Config->AudioChannels) / 10; // 100ms

        if (TargetSampleOffset > Stream->MixerSamplesWritten + MaxJitterSamples)
        {
            uint64_t GapSamples = TargetSampleOffset - Stream->MixerSamplesWritten;
            WriteLog(L"WREC: Audio Stream %d drifted behind by %u samples. Padding silence.\n", StreamIdx, (DWORD)GapSamples);
            // Pad silence to align
            WrecEncoder__PushSilenceToMixer(Encoder, StreamIdx, GapSamples);
        }
        else if (Stream->MixerSamplesWritten > TargetSampleOffset + MaxJitterSamples)
        {
            uint64_t ExcessSamples = Stream->MixerSamplesWritten - TargetSampleOffset;
            uint64_t ExcessFrames = ExcessSamples / Encoder->Config->AudioChannels;

            if (ExcessFrames >= FrameCount)
            {
                WriteLog(L"WREC: Audio Stream %d drifted ahead by %u samples. Dropping entire packet (%u frames).\n", StreamIdx, (DWORD)ExcessSamples, (DWORD)FrameCount);
                return;
            }
            else if (ExcessFrames > 0)
            {
                WriteLog(L"WREC: Audio Stream %d drifted ahead by %u samples. Dropping %u frames.\n", StreamIdx, (DWORD)ExcessSamples, (DWORD)ExcessFrames);
                FrameCount -= (DWORD)ExcessFrames;
                Samples = (const BYTE*)Samples + ExcessFrames * Stream->AudioFrameSize;
                
                Duration = MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Stream->AudioSampleRate, 0);
                Stream->NextSampleTime = RelTime + Duration;
            }
        }
    }

    EncoderAudioBuffer Input =
    {
        .Buffer.lpVtbl = &EncoderAudioBufferVtbl,
        .SampleData = (BYTE*)Samples,
        .SampleByteCount = FrameCount * Stream->AudioFrameSize,
    };

    IMFSample* AudioSample = Stream->AudioInputSample;
    IMFSample_AddBuffer(AudioSample, &Input.Buffer);

    IMFSample_SetSampleDuration(AudioSample, Duration);
    IMFSample_SetSampleTime(AudioSample, RelTime);

    IMFTransform_ProcessInput(Stream->Resampler, 0, AudioSample, 0);
    WrecEncoder__OutputAudioSamples(Encoder, StreamIdx);

    IMFSample_RemoveAllBuffers(AudioSample);
}

void WrecEncoder_NewVideoFrame(WrecEncoder* Encoder, ID3D11Texture2D* Texture, RECT Rect, UINT64 Time, UINT64 TimePeriod)
{
    if (Encoder->Stopping || Encoder->VideoStreamIndex < 0) return;

    uint64_t Available = atomic_load(&Encoder->VideoSampleAvailable);
    if (Available == 0)
    {
        OutputDebugStringW(L"WREC: Video encoder dropping frame, no samples available\n");
        return;
    }

    DWORD OutputIndex;
    _BitScanForward64(&OutputIndex, Available);

    ID3D11Multithread_Enter(Encoder->Multithread);

    if (Texture != NULL)
    {
        D3D11_BOX Box = {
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
            ID3D11DeviceContext_ClearRenderTargetView(Encoder->Context, Encoder->InputView, Black);

            Box.right = Box.left + min(Encoder->InputWidth, Box.right);
            Box.bottom = Box.top + min(Encoder->InputHeight, Box.bottom);
        }
        ID3D11DeviceContext_CopySubresourceRegion(Encoder->Context, (ID3D11Resource*)Encoder->Resize.InputTexture, 0, 0, 0, 0, (ID3D11Resource*)Texture, 0, &Box);
    }

    TexResize_Dispatch(&Encoder->Resize, Encoder->Context);
    YuvConvert_Dispatch(&Encoder->Convert, Encoder->Context, &Encoder->ConvertOutput[OutputIndex]);

    ID3D11DeviceContext_Flush(Encoder->Context);

    ID3D11Multithread_Leave(Encoder->Multithread);

    atomic_fetch_and(&Encoder->VideoSampleAvailable, ~(1ULL << OutputIndex));

    IMFSample* Sample = Encoder->VideoSample[OutputIndex];

    UINT64 RelTime = (Time > Encoder->StartTime) ? (Time - Encoder->StartTime) : 0;
    UINT64 ExpectedFrameIndex = RelTime / TimePeriod;

    // Если кадр пришел слишком рано (мы уже записали кадр для этого слота времени)
    if (ExpectedFrameIndex < Encoder->VideoTotalFrames)
    {
        atomic_fetch_or(&Encoder->VideoSampleAvailable, 1ULL << OutputIndex);
        WakeByAddressSingle((PVOID)&Encoder->VideoSampleAvailable);
        return;
    }

    // Жестко привязываем время кадра к его порядковому номеру (CFR - Constant Frame Rate)
    // Это гарантирует, что длина видео дорожки будет 1-в-1 совпадать с аудио
    UINT64 PresentationTime = Encoder->VideoTotalFrames * TimePeriod;

    IMFSample_SetSampleTime(Sample, PresentationTime);
    IMFSample_SetSampleDuration(Sample, TimePeriod);

    // Увеличиваем счетчик кадров
    Encoder->VideoTotalFrames++;
    Encoder->VideoLastTime = Time; // Оставляем для winrecs.c, чтобы он понимал, когда кадров нет

    IMFTrackedSample* Tracked;
    if (SUCCEEDED(IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked)))
    {
        IMFTrackedSample_SetAllocator(Tracked, &Encoder->VideoSampleCallback, (IUnknown*)Tracked);
        IMFTrackedSample_Release(Tracked);
    }

    HRESULT hr = IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->VideoStreamIndex, Sample);
    
    IMFSample_Release(Sample);
    
    if (FAILED(hr))
    {
        WriteLog(L"WREC: IMFSinkWriter_WriteSample failed: 0x%X (Time=%u, RelTime=%u, StreamIdx=%d)\n", hr, (DWORD)Time, (DWORD)RelTime, Encoder->VideoStreamIndex);
    }
    else
    {
        // WriteLog(L"WREC: IMFSinkWriter_WriteSample success: RelTime=%I64u\n", RelTime);
    }
}

static bool WrecEncoder_AddInputStream(WrecEncoder* Encoder, int StreamIdx, WAVEFORMATEX* Format, bool IsLoopback)
{
    if (StreamIdx >= MAX_STREAMS) return false;
    WrecEncoderStream* Stream = &Encoder->Streams[StreamIdx];
    ZeroMemory(Stream, sizeof(*Stream));
    Stream->StreamIndex = -1; // Mixing

    // Create Resampler
    CoCreateInstance(&CLSID_CResamplerMediaObject, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (LPVOID*)&Stream->Resampler);

    // Input type
    IMFMediaType* InType;
    MFCreateMediaType(&InType);
    MFInitMediaTypeFromWaveFormatEx(InType, Format, sizeof(*Format) + Format->cbSize);
    IMFTransform_SetInputType(Stream->Resampler, 0, InType, 0);
    IMFMediaType_Release(InType);

    // Output type
    WAVEFORMATEX OutFormat =
    {
        .wFormatTag = WAVE_FORMAT_PCM,
        .nChannels = (WORD)Encoder->Config->AudioChannels,
        .nSamplesPerSec = Encoder->Config->AudioSamplerate,
        .wBitsPerSample = 16,
    };
    OutFormat.nBlockAlign = OutFormat.nChannels * OutFormat.wBitsPerSample / 8;
    OutFormat.nAvgBytesPerSec = OutFormat.nSamplesPerSec * OutFormat.nBlockAlign;

    IMFMediaType* OutType;
    MFCreateMediaType(&OutType);
    MFInitMediaTypeFromWaveFormatEx(OutType, &OutFormat, sizeof(OutFormat));
    IMFTransform_SetOutputType(Stream->Resampler, 0, OutType, 0);
    IMFMediaType_Release(OutType);

    IMFTransform_ProcessMessage(Stream->Resampler, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);

    // Preallocate Output buffers
    for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
    {
        IMFSample* Sample;
        IMFMediaBuffer* Buffer;
        IMFTrackedSample* Tracked;

        MFCreateTrackedSample(&Tracked);
        IMFTrackedSample_QueryInterface(Tracked, &IID_IMFSample, (LPVOID*)&Sample);
        MFCreateMemoryBuffer(Encoder->Config->AudioSamplerate * Encoder->Config->AudioChannels * sizeof(short), &Buffer);
        IMFSample_AddBuffer(Sample, Buffer);
        IMFMediaBuffer_Release(Buffer);
        IMFTrackedSample_Release(Tracked);

        Stream->AudioSample[i] = Sample;
    }

    MFCreateSample(&Stream->AudioInputSample);
    Stream->AudioFrameSize = Format->nBlockAlign;
    Stream->AudioSampleRate = Format->nSamplesPerSec;
    Stream->NextSampleTime = 0;

    atomic_init(&Stream->AudioSampleAvailable, (1ULL << ENCODER_AUDIO_BUFFER_COUNT) - 1);

    // Initialize Mixer Queue (5 seconds buffer)
    Stream->MixerBufferSize = 5 * Encoder->Config->AudioSamplerate * Encoder->Config->AudioChannels;
    Stream->MixerBuffer = (short*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Stream->MixerBufferSize * sizeof(short));
    Stream->MixerWritePtr = 0;
    Stream->MixerReadPtr = 0;
    Stream->MixerSamplesWritten = Encoder->MixerMixedSamples; // Sync with current timeline!
    Stream->Active = true;
    Stream->IsLoopback = IsLoopback;

    if (StreamIdx >= Encoder->StreamCount)
    {
        Encoder->StreamCount = StreamIdx + 1;
    }

    return true;
}
