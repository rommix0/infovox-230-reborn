// sapiddk_min.h: the part of Microsoft's sapiddk.h a text-to-speech engine needs.
//
// MinGW-w64 ships sapi.h (the application side of SAPI 5) but not sapiddk.h (the
// engine side). These declarations follow the SAPI 5.1 SDK: same names, same
// values, same method order, so the binary interface is the one SAPI calls.
#ifndef SAPIDDK_MIN_H
#define SAPIDDK_MIN_H

#include <windows.h>
#include <sapi.h>

// One piece of the text to speak, with the state the XML tags gave it.
typedef struct SPVTEXTFRAG {
    struct SPVTEXTFRAG *pNext;
    SPVSTATE State;
    LPCWSTR pTextStart;
    ULONG ulTextLen;
    ULONG ulTextSrcOffset;
} SPVTEXTFRAG;

// What ISpTTSEngineSite::GetActions asks the engine to do.
typedef enum SPVESACTIONS {
    SPVES_CONTINUE = 0,
    SPVES_ABORT = 1 << 0,
    SPVES_SKIP = 1 << 1,
    SPVES_RATE = 1 << 2,
    SPVES_VOLUME = 1 << 3
} SPVESACTIONS;

typedef enum SPVSKIPTYPE {
    SPVST_SENTENCE = 1 << 0
} SPVSKIPTYPE;

// {9880499B-CCE9-11D2-B503-00C04F797396}
static const GUID IID_ISpTTSEngineSite_ =
    {0x9880499b, 0xcce9, 0x11d2, {0xb5, 0x03, 0x00, 0xc0, 0x4f, 0x79, 0x73, 0x96}};
// {A74D7C8E-4CC5-4F2F-A6EB-804DEE18500E}
static const GUID IID_ISpTTSEngine_ =
    {0xa74d7c8e, 0x4cc5, 0x4f2f, {0xa6, 0xeb, 0x80, 0x4d, 0xee, 0x18, 0x50, 0x0e}};
// {5B559F40-E952-11D2-BB91-00C04F8EE6C0}
static const GUID IID_ISpObjectWithToken_ =
    {0x5b559f40, 0xe952, 0x11d2, {0xbb, 0x91, 0x00, 0xc0, 0x4f, 0x8e, 0xe6, 0xc0}};
// {C31ADBAE-527F-4FF5-A230-F62BB61FF70C}
static const GUID SPDFID_WaveFormatEx_ =
    {0xc31adbae, 0x527f, 0x4ff5, {0xa2, 0x30, 0xf6, 0x2b, 0xb6, 0x1f, 0xf7, 0x0c}};

struct ISpTTSEngineSite : public ISpEventSink {
    virtual DWORD STDMETHODCALLTYPE GetActions(void) = 0;
    virtual HRESULT STDMETHODCALLTYPE Write(const void *pBuff, ULONG cb, ULONG *pcbWritten) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRate(long *pRateAdjust) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetVolume(USHORT *pusVolume) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSkipInfo(SPVSKIPTYPE *peType, long *plNumItems) = 0;
    virtual HRESULT STDMETHODCALLTYPE CompleteSkip(long ulNumSkipped) = 0;
};

struct ISpTTSEngine : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Speak(DWORD dwSpeakFlags, REFGUID rguidFormatId,
                                            const WAVEFORMATEX *pWaveFormatEx,
                                            const SPVTEXTFRAG *pTextFragList,
                                            ISpTTSEngineSite *pOutputSite) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetOutputFormat(const GUID *pTargetFmtId,
                                                      const WAVEFORMATEX *pTargetWaveFormatEx,
                                                      GUID *pOutputFormatId,
                                                      WAVEFORMATEX **ppCoMemOutputWaveFormatEx) = 0;
};

#endif
