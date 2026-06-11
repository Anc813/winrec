#pragma once

#include "winrec.h"
#include "winrec_config.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wmcodecdsp.h>

#define ENCODER_AUDIO_BUFFER_COUNT 16

#ifndef Assert
#define Assert(x) do { if (!(x)) { OutputDebugStringW(L"WREC ASSERT: " WREC__FILE__ WREC__LINE__ #x "\n"); __debugbreak(); } } while(0)
#endif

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
    IMFAsyncCallback AudioSampleCallback;
    IMFSinkWriter* Writer;
    int AudioStreamIndex;

    IMFTransform* Resampler;
    IMFSample* AudioSample[ENCODER_AUDIO_BUFFER_COUNT];
    _Atomic(uint64_t) AudioSampleAvailable;

    IMFSample* AudioInputSample;
    DWORD AudioFrameSize;
    DWORD AudioSampleRate;

    UINT64 StartTime;
}
WrecEncoder;

typedef struct
{
    WAVEFORMATEX* AudioFormat;
    WrecConfig* Config;
}
WrecEncoderConfig;

static void WrecEncoder_Init(WrecEncoder* Encoder);
static bool WrecEncoder_Start(WrecEncoder* Encoder, LPWSTR FileName, const WrecEncoderConfig* Config);
static void WrecEncoder_Stop(WrecEncoder* Encoder);
static void WrecEncoder_NewSamples(WrecEncoder* Encoder, LPCVOID Samples, DWORD FrameCount, uint64_t Time);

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

static IMFAsyncCallbackVtbl WrecEncoder__AudioSampleCallbackVtbl =
{
    .QueryInterface = &WrecEncoder__QueryInterface,
    .AddRef         = &WrecEncoder__AddRef,
    .Release        = &WrecEncoder__Release,
    .GetParameters  = &WrecEncoder__GetParameters,
    .Invoke         = &WrecEncoder__AudioInvoke,
};

static void WrecEncoder__OutputAudioSamples(WrecEncoder* Encoder)
{
    for (;;)
    {
        uint64_t Available = atomic_load(&Encoder->AudioSampleAvailable);
        while (Available == 0)
        {
            uint64_t Zero = 0;
            WaitOnAddress((PVOID)&Encoder->AudioSampleAvailable, &Zero, sizeof(Zero), INFINITE);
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
            break;
        }

        atomic_fetch_and(&Encoder->AudioSampleAvailable, ~(1ULL << Index));

        IMFTrackedSample* Tracked;
        IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked);
        IMFTrackedSample_SetAllocator(Tracked, &Encoder->AudioSampleCallback, (IUnknown*)Tracked);

        IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->AudioStreamIndex, Sample);

        IMFSample_Release(Sample);
        IMFTrackedSample_Release(Tracked);
    }
}

void WrecEncoder_Init(WrecEncoder* Encoder)
{
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    Encoder->AudioSampleCallback.lpVtbl = &WrecEncoder__AudioSampleCallbackVtbl;
}

bool WrecEncoder_Start(WrecEncoder* Encoder, LPWSTR FileName, const WrecEncoderConfig* Config)
{
    IMFSinkWriter* Writer = NULL;
    IMFTransform* Resampler = NULL;
    HRESULT hr;

    Encoder->AudioStreamIndex = -1;

    const GUID* Codec;
    if (Config->Config->AudioCodec == WREC_AUDIO_AAC)
    {
        Codec = &MFAudioFormat_AAC;
    }
    else
    {
        Codec = &MFAudioFormat_FLAC;
    }

    {
        IMFAttributes* Attributes;
        MFCreateAttributes(&Attributes, 2);
        IMFAttributes_SetUINT32(Attributes, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
        IMFAttributes_SetUINT32(Attributes, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);

        hr = MFCreateSinkWriterFromURL(FileName, NULL, Attributes, &Writer);
        IMFAttributes_Release(Attributes);

        if (FAILED(hr))
        {
            OutputDebugStringW(L"WREC: Cannot create output file\n");
            return false;
        }
    }

    {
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

        hr = IMFSinkWriter_AddStream(Writer, Type, &Encoder->AudioStreamIndex);
        IMFMediaType_Release(Type);

        if (FAILED(hr))
        {
            OutputDebugStringW(L"WREC: Cannot configure audio encoder output\n");
            goto bail;
        }
    }

    {
        IMFMediaType* Type;
        MFCreateMediaType(&Type);

        IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->AudioFormat->nSamplesPerSec);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->AudioFormat->nChannels);

        hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->AudioStreamIndex, Type, NULL);
        IMFMediaType_Release(Type);

        if (FAILED(hr))
        {
            OutputDebugStringW(L"WREC: Cannot configure audio encoder input\n");
            goto bail;
        }
    }

    hr = IMFSinkWriter_BeginWriting(Writer);
    if (FAILED(hr))
    {
        OutputDebugStringW(L"WREC: Cannot start writing to file\n");
        goto bail;
    }

    {
        CoCreateInstance(&CLSID_CResamplerMediaObject, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (LPVOID*)&Resampler);

        {
            IMFMediaType* Type;
            MFCreateMediaType(&Type);
            MFInitMediaTypeFromWaveFormatEx(Type, Config->AudioFormat, sizeof(*Config->AudioFormat) + Config->AudioFormat->cbSize);
            IMFTransform_SetInputType(Resampler, 0, Type, 0);
            IMFMediaType_Release(Type);
        }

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
            MFCreateMediaType(&Type);
            MFInitMediaTypeFromWaveFormatEx(Type, &Format, sizeof(Format));
            IMFTransform_SetOutputType(Resampler, 0, Type, 0);
            IMFMediaType_Release(Type);
        }

        IMFTransform_ProcessMessage(Resampler, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    }

    {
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

            Encoder->AudioSample[i] = Sample;
        }

        MFCreateSample(&Encoder->AudioInputSample);

        Encoder->AudioFrameSize = Config->AudioFormat->nBlockAlign;
        Encoder->AudioSampleRate = Config->AudioFormat->nSamplesPerSec;
        Encoder->Resampler = Resampler;
        Encoder->Writer = Writer;
        Encoder->StartTime = 0;

        Assert(ENCODER_AUDIO_BUFFER_COUNT <= 64);
        atomic_init(&Encoder->AudioSampleAvailable, (1ULL << ENCODER_AUDIO_BUFFER_COUNT) - 1);
    }

    return true;

bail:
    if (Resampler) IMFTransform_Release(Resampler);
    if (Writer)
    {
        IMFSinkWriter_Release(Writer);
        DeleteFileW(FileName);
    }
    return false;
}

void WrecEncoder_Stop(WrecEncoder* Encoder)
{
    if (Encoder->AudioStreamIndex >= 0)
    {
        IMFTransform_ProcessMessage(Encoder->Resampler, MFT_MESSAGE_COMMAND_DRAIN, 0);
        WrecEncoder__OutputAudioSamples(Encoder);
        IMFTransform_Release(Encoder->Resampler);
    }

    IMFSinkWriter_Finalize(Encoder->Writer);
    IMFSinkWriter_Release(Encoder->Writer);

    for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
    {
        IMFSample_Release(Encoder->AudioSample[i]);
    }
    IMFSample_Release(Encoder->AudioInputSample);
}

void WrecEncoder_NewSamples(WrecEncoder* Encoder, LPCVOID Samples, DWORD FrameCount, uint64_t Time)
{
    EncoderAudioBuffer Input =
    {
        .Buffer.lpVtbl = &EncoderAudioBufferVtbl,
        .SampleData = (BYTE*)Samples,
        .SampleByteCount = FrameCount * Encoder->AudioFrameSize,
    };

    IMFSample* AudioSample = Encoder->AudioInputSample;
    IMFSample_AddBuffer(AudioSample, &Input.Buffer);

    Assert(Encoder->StartTime != 0);
    IMFSample_SetSampleDuration(AudioSample, MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Encoder->AudioSampleRate, 0));
    IMFSample_SetSampleTime(AudioSample, Time - Encoder->StartTime);

    IMFTransform_ProcessInput(Encoder->Resampler, 0, AudioSample, 0);
    WrecEncoder__OutputAudioSamples(Encoder);

    IMFSample_RemoveAllBuffers(AudioSample);
}
