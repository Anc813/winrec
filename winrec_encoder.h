#pragma once

#include "winrec.h"
#include "winrec_config.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wmcodecdsp.h>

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
}
WrecEncoder;

typedef struct
{
    WAVEFORMATEX* AudioFormats[MAX_STREAMS];
    bool IsLoopback[MAX_STREAMS];
    int StreamCount;
    WrecConfig* Config;
    wchar_t DeviceListText[2048]; // Список устройств для записи в метаданные файла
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
                // Keep the sample resurrected with ref count 1 for reuse
                IMFSample_Release(Sample);
                return S_OK;
            }
        }
    }

    IMFSample_Release(Sample);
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
        for (uint32_t i = 0; i < CountToMix; i++)
        {
            int Sum = 0;
            for (int s = 0; s < Encoder->StreamCount; s++)
            {
                WrecEncoderStream* Stream = &Encoder->Streams[s];
                if (Stream->Active)
                {
                    short val = Stream->MixerBuffer[(Stream->MixerReadPtr + i) % Stream->MixerBufferSize];
                    Sum += val;
                }
            }

            if (Sum > 32767) Sum = 32767;
            if (Sum < -32768) Sum = -32768;
            MixedBuffer[i] = (short)Sum;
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

    IMFSinkWriter_WriteSample(Encoder->Writer, 0, Sample);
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
    Encoder->StartTime = (UINT64)-1;
    Encoder->Stopping = false;

    // 1. Create Sink Writer
    IMFAttributes* Attributes;
    MFCreateAttributes(&Attributes, 4);
    IMFAttributes_SetUINT32(Attributes, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    IMFAttributes_SetUINT32(Attributes, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    if (Config->Config->FragmentedOutput)
    {
        IMFAttributes_SetGUID(Attributes, &MF_TRANSCODE_CONTAINERTYPE, &MFTranscodeContainerType_FMPEG4);
    }

    hr = MFCreateSinkWriterFromURL(FileName, NULL, Attributes, &Writer);
    IMFAttributes_Release(Attributes);

    if (FAILED(hr))
    {
        OutputDebugStringW(L"WREC: Cannot create output file\n");
        return false;
    }
    Encoder->Writer = Writer;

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
        if (FAILED(hr)) goto bail;

        // Set input media type for the mixed stream (always 16-bit PCM, stereo, 48kHz output of resamplers)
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

    // Write device list as MP4 metadata (before BeginWriting so it gets embedded)
    if (Config->DeviceListText[0])
    {
        IMFMetadataProvider* pMetaProvider = NULL;
        // Use vtable directly since COBJMACROS may not cover IMFMetadataProvider
        HRESULT hrMeta = Writer->lpVtbl->GetServiceForStream(Writer,
            MF_SINK_WRITER_MEDIASINK, &GUID_NULL,
            &IID_IMFMetadataProvider, (void**)&pMetaProvider);
        if (SUCCEEDED(hrMeta))
        {
            IMFMetadata* pMetadata = NULL;
            hrMeta = pMetaProvider->lpVtbl->GetMFMetadata(pMetaProvider, NULL, 0, 0, &pMetadata);
            if (SUCCEEDED(hrMeta))
            {
                PROPVARIANT var;
                var.vt = VT_LPWSTR;
                var.pwszVal = (LPWSTR)Config->DeviceListText;
                pMetadata->lpVtbl->SetProperty(pMetadata, L"WM/Comments", &var);
                pMetadata->lpVtbl->Release(pMetadata);
            }
            pMetaProvider->lpVtbl->Release(pMetaProvider);
        }
    }

    hr = IMFSinkWriter_BeginWriting(Writer);
    if (FAILED(hr)) goto bail;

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
                // После Finalize и SetAllocator(NULL) рефкаунт должен быть 1 (наша ссылка)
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

    Assert(Encoder->StartTime != (UINT64)-1);

    uint64_t RelTime = (Time > Encoder->StartTime) ? (Time - Encoder->StartTime) : 0;
    uint64_t Duration = MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Stream->AudioSampleRate, 0);
    Stream->NextSampleTime = RelTime + Duration;

    // If in Mixed Mode, align this stream by inserting silence in case of a gap
    if (Encoder->Config->RecordMode == WREC_MODE_MIXED || Encoder->Config->RecordMode == WREC_MODE_MIXED_SPLIT)
    {
        uint64_t TargetSampleOffset = MFllMulDiv(RelTime, Encoder->Config->AudioSamplerate, MF_UNITS_PER_SECOND, 0) * Encoder->Config->AudioChannels;
        if (TargetSampleOffset > Stream->MixerSamplesWritten)
        {
            uint64_t GapSamples = TargetSampleOffset - Stream->MixerSamplesWritten;
            // Pad silence to align
            WrecEncoder__PushSilenceToMixer(Encoder, StreamIdx, GapSamples);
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
