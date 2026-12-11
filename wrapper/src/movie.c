/* The game's movies (grafica_2d\video\*.avi: OpenMovie, DrawMovie, MoviePlaying, CloseMovie).

   The Blitz3D runtime plays them with DirectShow's multimedia streams:
     CoCreateInstance(CLSID_AMMultiMediaStream, IID_IAMMultiMediaStream); Initialize(STREAMTYPE_READ,
     AMMSF_NOGRAPHTHREAD); AddMediaStream(its IDirectDraw, MSPID_PrimaryVideo, 0); AddMediaStream(NULL,
     MSPID_PrimaryAudio, AMMSF_ADDDEFAULTRENDERER); OpenFile(path) - failing that the game stops with "<file> not
     found!"; GetMediaStream(MSPID_PrimaryVideo) -> IDirectDrawMediaStream; GetFormat (only the width and height are
     read); a canvas of that size of its own (a surface of the port's renderer) and its IDirectDrawSurface;
     CreateSample(that surface, {0, 0, w, h}); SetState(STREAMSTATE_RUN).
   Each frame DrawMovie calls the sample's Update(0): S_OK = the surface holds the picture to show (the runtime then
   blits it, scaled, where the game asks); anything else ends the movie (MoviePlaying 0). CloseMovie: SetState(STOP)
   and the releases.

   The movies are AVI files with Windows Media Video 9 (WMV3) pictures and PCM sound; the installer put a VCM codec
   (wmv9vcm.dll) in System32 and the registry for them. This player reads them with Media Foundation (Windows' own
   AVI source and WMV decoder, nothing installed): the picture at the time elapsed since SetState(RUN) goes into the
   surface at each Update, the sound plays through waveOut from a thread of its own. A <name>.mp4 next to an AVI is
   played instead (a way out for a Windows without the WMV decoder). */
#define COBJMACROS
#include "port.h"
#include "log.h"
#include <ddraw.h>
#include <amstream.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <mmsystem.h>
#include <stdlib.h>

typedef struct Movie {
    IAMMultiMediaStream mm;
    IDirectDrawMediaStream video;
    IDirectDrawStreamSample sample;
    LONG ref;
    WCHAR path[MAX_PATH];
    STREAM_STATE state;
    BOOL want_audio;
    IMFSourceReader *reader;
    LONG width, height, stride;          /* the decoded picture (RGB32); stride < 0: bottom-up rows */
    LONGLONG duration;                   /* 100 ns */
    IDirectDrawSurface *surface;         /* CreateSample's */
    RECT rect;
    LARGE_INTEGER start, freq;
    IMFSample *pending;                  /* the next picture, not due yet */
    LONGLONG pending_time;
    BOOL eos;
    HANDLE audio;                        /* the sound's thread */
    volatile LONG stop;
} Movie;

#define FROM_MM(p) ((Movie *)(p))
#define FROM_VIDEO(p) ((Movie *)((BYTE *)(p) - offsetof(Movie, video)))
#define FROM_SAMPLE(p) ((Movie *)((BYTE *)(p) - offsetof(Movie, sample)))

static BOOL g_mf;   /* Media Foundation started */

static BOOL mf_start(void)
{
    if (g_mf) return TRUE;
    /* Windows N editions have no Media Foundation (until the Media Feature Pack is installed) */
    if (!LoadLibraryA("mfplat.dll") || !LoadLibraryA("mfreadwrite.dll")) {
        log_line("movie: Media Foundation is missing (a Windows N edition without the Media Feature Pack?)");
        return FALSE;
    }
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr)) log_line("movie: MFStartup failed %08lx", hr);
    g_mf = SUCCEEDED(hr);
    return g_mf;
}

static void movie_free(Movie *m);

static ULONG movie_addref(Movie *m) { return InterlockedIncrement(&m->ref); }

static ULONG movie_release(Movie *m)
{
    LONG r = InterlockedDecrement(&m->ref);
    if (!r) movie_free(m);
    return r;
}

static HRESULT movie_qi(Movie *m, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMultiMediaStream) ||
        IsEqualIID(riid, &IID_IAMMultiMediaStream))
        *out = &m->mm;
    else if (IsEqualIID(riid, &IID_IMediaStream) || IsEqualIID(riid, &IID_IDirectDrawMediaStream))
        *out = &m->video;
    else if (IsEqualIID(riid, &IID_IStreamSample) || IsEqualIID(riid, &IID_IDirectDrawStreamSample))
        *out = &m->sample;
    else {
        *out = NULL;
        log_line("movie: QueryInterface %s: not supported", fmt_guid(riid));
        return E_NOINTERFACE;
    }
    movie_addref(m);
    return S_OK;
}

/* ---- the sound ---- */

static DWORD WINAPI audio_thread(void *arg)
{
    Movie *m = arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMFSourceReader *r = NULL;
    IMFMediaType *type = NULL, *got = NULL;
    WAVEFORMATEX *wf = NULL;
    UINT32 wf_size = 0;
    HWAVEOUT wo = NULL;
    HANDLE done = CreateEventA(NULL, FALSE, FALSE, NULL);
    enum { QUEUE = 8 };
    WAVEHDR hdr[QUEUE] = { 0 };
    HRESULT hr = MFCreateSourceReaderFromURL(m->path, NULL, &r);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetStreamSelection(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&type);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, type);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_GetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &got);
    if (SUCCEEDED(hr)) hr = MFCreateWaveFormatExFromMFMediaType(got, &wf, &wf_size, 0);
    if (SUCCEEDED(hr) && waveOutOpen(&wo, WAVE_MAPPER, wf, (DWORD_PTR)done, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        hr = E_FAIL;
        wo = NULL;
    }
    if (FAILED(hr)) log_line("movie: no sound (%08lx)", hr);
    else log_debug("movie: sound %u Hz, %u channels", wf->nSamplesPerSec, wf->nChannels);
    int next = 0;
    while (SUCCEEDED(hr) && !m->stop) {
        WAVEHDR *h = &hdr[next];
        while (h->dwFlags & WHDR_PREPARED && !(h->dwFlags & WHDR_DONE) && !m->stop) WaitForSingleObject(done, 50);
        if (m->stop) break;
        if (h->dwFlags & WHDR_PREPARED) {
            waveOutUnprepareHeader(wo, h, sizeof *h);
            free(h->lpData);
            ZeroMemory(h, sizeof *h);
        }
        DWORD flags = 0;
        IMFSample *s = NULL;
        hr = IMFSourceReader_ReadSample(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &s);
        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
            if (s) IMFSample_Release(s);
            break;
        }
        if (!s) continue;
        IMFMediaBuffer *b = NULL;
        BYTE *p;
        DWORD n;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &n))) {
            h->lpData = malloc(n);
            if (h->lpData) {
                memcpy(h->lpData, p, n);
                h->dwBufferLength = n;
                waveOutPrepareHeader(wo, h, sizeof *h);
                waveOutWrite(wo, h, sizeof *h);
                next = (next + 1) % QUEUE;
            }
            IMFMediaBuffer_Unlock(b);
        }
        if (b) IMFMediaBuffer_Release(b);
        IMFSample_Release(s);
    }
    if (wo) {
        for (int i = 0; i < QUEUE && !m->stop; i++)   /* the end of the sound */
            while (hdr[i].dwFlags & WHDR_PREPARED && !(hdr[i].dwFlags & WHDR_DONE) && !m->stop) WaitForSingleObject(done, 50);
        waveOutReset(wo);
        for (int i = 0; i < QUEUE; i++)
            if (hdr[i].dwFlags & WHDR_PREPARED) {
                waveOutUnprepareHeader(wo, &hdr[i], sizeof hdr[i]);
                free(hdr[i].lpData);
            }
        waveOutClose(wo);
    }
    if (wf) CoTaskMemFree(wf);
    if (got) IMFMediaType_Release(got);
    if (type) IMFMediaType_Release(type);
    if (r) IMFSourceReader_Release(r);
    CloseHandle(done);
    CoUninitialize();
    return 0;
}

static void audio_stop(Movie *m)
{
    if (!m->audio) return;
    m->stop = 1;
    WaitForSingleObject(m->audio, 5000);
    CloseHandle(m->audio);
    m->audio = NULL;
}

/* ---- the picture ---- */

/* Opens path (the .mp4 made from the game's .avi when there is one) for RGB32 pictures. */
static HRESULT open_video(Movie *m, LPCWSTR name)
{
    WCHAR path[MAX_PATH];
    lstrcpynW(path, name, MAX_PATH - 4);
    WCHAR *dot = wcsrchr(path, L'.');
    if (dot && !lstrcmpiW(dot, L".avi")) {
        lstrcpyW(dot, L".mp4");
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) lstrcpynW(path, name, MAX_PATH);
    }
    GetFullPathNameW(path, MAX_PATH, m->path, NULL);
    if (!mf_start()) return E_FAIL;
    IMFAttributes *a = NULL;
    IMFMediaType *type = NULL, *got = NULL;
    HRESULT hr = MFCreateAttributes(&a, 1);
    if (SUCCEEDED(hr)) hr = IMFAttributes_SetUINT32(a, &MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromURL(m->path, a, &m->reader);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetStreamSelection(m->reader, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetStreamSelection(m->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&type);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetGUID(type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = IMFMediaType_SetGUID(type, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_SetCurrentMediaType(m->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, type);
    if (SUCCEEDED(hr)) hr = IMFSourceReader_GetCurrentMediaType(m->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &got);
    UINT64 size = 0;
    if (SUCCEEDED(hr)) hr = IMFMediaType_GetUINT64(got, &MF_MT_FRAME_SIZE, &size);
    if (SUCCEEDED(hr)) {
        m->width = (LONG)(size >> 32);
        m->height = (LONG)(UINT32)size;
        UINT32 stride;
        m->stride = SUCCEEDED(IMFMediaType_GetUINT32(got, &MF_MT_DEFAULT_STRIDE, &stride)) ? (LONG)stride : -m->width * 4;
        PROPVARIANT v;
        PropVariantInit(&v);
        if (SUCCEEDED(IMFSourceReader_GetPresentationAttribute(m->reader, (DWORD)MF_SOURCE_READER_MEDIASOURCE,
                                                               &MF_PD_DURATION, &v)) && v.vt == VT_UI8)
            m->duration = (LONGLONG)v.uhVal.QuadPart;
        PropVariantClear(&v);
        IMFMediaType *audio = NULL;   /* is there any sound */
        if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(m->reader, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &audio))) {
            IMFMediaType_Release(audio);
        } else m->want_audio = FALSE;
    }
    if (got) IMFMediaType_Release(got);
    if (type) IMFMediaType_Release(type);
    if (a) IMFAttributes_Release(a);
    if (SUCCEEDED(hr))
        log_line("movie: %ls, %ldx%ld, %.1f s%s", m->path, m->width, m->height, m->duration / 1e7,
                 m->want_audio ? ", with sound" : "");
    else log_line("movie: %ls cannot be played (%08lx)", m->path, hr);
    return hr;
}

/* The picture into the sample's surface (32 or 16 bits, the renderer's formats). */
static void copy_picture(Movie *m, IMFSample *s)
{
    IMFMediaBuffer *b = NULL;
    IMF2DBuffer *b2 = NULL;
    IDirectDrawSurface7 *dst = NULL;
    BYTE *base = NULL, *scan0;
    LONG pitch;
    DWORD len;
    if (FAILED(IMFSample_ConvertToContiguousBuffer(s, &b))) return;
    if (SUCCEEDED(IMFMediaBuffer_QueryInterface(b, &IID_IMF2DBuffer, (void **)&b2)) &&
        SUCCEEDED(IMF2DBuffer_Lock2D(b2, &scan0, &pitch))) {
    } else if (SUCCEEDED(IMFMediaBuffer_Lock(b, &base, NULL, &len))) {
        pitch = m->stride;
        scan0 = pitch < 0 ? base + (size_t)(m->height - 1) * -pitch : base;
    } else {
        if (b2) IMF2DBuffer_Release(b2);
        IMFMediaBuffer_Release(b);
        return;
    }
    DDSURFACEDESC2 d = { sizeof d };
    if (m->surface && SUCCEEDED(IDirectDrawSurface_QueryInterface(m->surface, &IID_IDirectDrawSurface7, (void **)&dst)) &&
        SUCCEEDED(IDirectDrawSurface7_Lock(dst, NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL))) {
        LONG w = min(m->width, m->rect.right - m->rect.left), h = min(m->height, m->rect.bottom - m->rect.top);
        DWORD bits = d.ddpfPixelFormat.dwRGBBitCount;
        for (LONG y = 0; y < h; y++) {
            const DWORD *in = (const DWORD *)(scan0 + (LONG_PTR)y * pitch);
            BYTE *row = (BYTE *)d.lpSurface + (size_t)(m->rect.top + y) * d.lPitch;
            if (bits == 32) {
                DWORD *out = (DWORD *)row + m->rect.left;
                for (LONG x = 0; x < w; x++) out[x] = in[x] | 0xff000000;
            } else if (bits == 16) {
                WORD *out = (WORD *)row + m->rect.left;
                for (LONG x = 0; x < w; x++)
                    out[x] = (WORD)((in[x] >> 8 & 0xf800) | (in[x] >> 5 & 0x07e0) | (in[x] >> 3 & 0x001f));
            }
        }
        IDirectDrawSurface7_Unlock(dst, NULL);
    }
    if (dst) IDirectDrawSurface7_Release(dst);
    if (b2) {
        IMF2DBuffer_Unlock2D(b2);
        IMF2DBuffer_Release(b2);
    } else IMFMediaBuffer_Unlock(b);
    IMFMediaBuffer_Release(b);
}

static LONGLONG elapsed(Movie *m)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (now.QuadPart - m->start.QuadPart) * 10000000 / m->freq.QuadPart;
}

/* The newest picture due by now into the surface: S_OK, or MS_S_ENDOFSTREAM once the movie is over. */
static HRESULT update(Movie *m)
{
    if (m->state != STREAMSTATE_RUN || !m->reader) return MS_E_NOTRUNNING;
    LONGLONG t = elapsed(m);
    IMFSample *show = NULL;
    while (!m->eos) {
        if (!m->pending) {
            DWORD flags = 0;
            LONGLONG ts = 0;
            IMFSample *s = NULL;
            HRESULT hr = IMFSourceReader_ReadSample(m->reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, NULL,
                                                    &flags, &ts, &s);
            if (FAILED(hr) || (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR))) {
                if (FAILED(hr)) log_line("movie: ReadSample failed %08lx", hr);
                if (s) IMFSample_Release(s);
                m->eos = TRUE;
                break;
            }
            if (!s) continue;
            m->pending = s;
            m->pending_time = ts;
        }
        if (m->pending_time > t) break;
        if (show) IMFSample_Release(show);
        show = m->pending;
        m->pending = NULL;
    }
    if (show) {
        copy_picture(m, show);
        IMFSample_Release(show);
    }
    if (m->eos && t >= m->duration) {
        log_debug("movie: end at %.1f s", t / 1e7);
        return MS_S_ENDOFSTREAM;
    }
    return S_OK;
}

/* ---- IAMMultiMediaStream ---- */

static HRESULT WINAPI mm_QueryInterface(IAMMultiMediaStream *This, REFIID riid, void **out) { return movie_qi(FROM_MM(This), riid, out); }
static ULONG WINAPI mm_AddRef(IAMMultiMediaStream *This) { return movie_addref(FROM_MM(This)); }
static ULONG WINAPI mm_Release(IAMMultiMediaStream *This) { return movie_release(FROM_MM(This)); }

static HRESULT WINAPI mm_GetInformation(IAMMultiMediaStream *This, DWORD *flags, STREAM_TYPE *type)
{
    if (flags) *flags = MMSSF_HASCLOCK | MMSSF_SUPPORTSEEK;
    if (type) *type = STREAMTYPE_READ;
    return S_OK;
}

static HRESULT WINAPI mm_GetMediaStream(IAMMultiMediaStream *This, REFMSPID id, IMediaStream **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualGUID(id, &MSPID_PrimaryVideo)) return MS_E_NOSTREAM;
    *out = (IMediaStream *)&FROM_MM(This)->video;
    movie_addref(FROM_MM(This));
    return S_OK;
}

static HRESULT WINAPI mm_EnumMediaStreams(IAMMultiMediaStream *This, LONG i, IMediaStream **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (i) return S_FALSE;
    return mm_GetMediaStream(This, &MSPID_PrimaryVideo, out);
}

static HRESULT WINAPI mm_GetState(IAMMultiMediaStream *This, STREAM_STATE *state)
{
    *state = FROM_MM(This)->state;
    return S_OK;
}

static HRESULT WINAPI mm_SetState(IAMMultiMediaStream *This, STREAM_STATE state)
{
    Movie *m = FROM_MM(This);
    if (state == m->state) return S_OK;
    m->state = state;
    if (state == STREAMSTATE_RUN) {
        QueryPerformanceFrequency(&m->freq);
        QueryPerformanceCounter(&m->start);
        if (m->want_audio && !m->audio) {
            m->stop = 0;
            m->audio = CreateThread(NULL, 0, audio_thread, m, 0, NULL);
        }
    } else audio_stop(m);
    log_debug("movie: state %d", state);
    return S_OK;
}

static HRESULT WINAPI mm_GetTime(IAMMultiMediaStream *This, STREAM_TIME *t)
{
    Movie *m = FROM_MM(This);
    *t = m->state == STREAMSTATE_RUN ? elapsed(m) : 0;
    return S_OK;
}

static HRESULT WINAPI mm_GetDuration(IAMMultiMediaStream *This, STREAM_TIME *t)
{
    *t = FROM_MM(This)->duration;
    return S_OK;
}

static HRESULT WINAPI mm_Seek(IAMMultiMediaStream *This, STREAM_TIME t) { return E_NOTIMPL; }
static HRESULT WINAPI mm_GetEndOfStreamEventHandle(IAMMultiMediaStream *This, HANDLE *h) { return E_NOTIMPL; }
static HRESULT WINAPI mm_Initialize(IAMMultiMediaStream *This, STREAM_TYPE type, DWORD flags, IGraphBuilder *graph)
{
    return type == STREAMTYPE_READ ? S_OK : E_INVALIDARG;
}
static HRESULT WINAPI mm_GetFilterGraph(IAMMultiMediaStream *This, IGraphBuilder **g) { *g = NULL; return E_NOTIMPL; }
static HRESULT WINAPI mm_GetFilter(IAMMultiMediaStream *This, IMediaStreamFilter **f) { *f = NULL; return E_NOTIMPL; }

static HRESULT WINAPI mm_AddMediaStream(IAMMultiMediaStream *This, IUnknown *obj, const MSPID *id, DWORD flags,
                                        IMediaStream **out)
{
    Movie *m = FROM_MM(This);
    if (out) *out = NULL;
    if (IsEqualGUID(id, &MSPID_PrimaryAudio)) {
        m->want_audio = TRUE;
        return S_OK;
    }
    if (!IsEqualGUID(id, &MSPID_PrimaryVideo)) return MS_E_PURPOSEID;
    if (out) {
        *out = (IMediaStream *)&m->video;
        movie_addref(m);
    }
    return S_OK;
}

static HRESULT WINAPI mm_OpenFile(IAMMultiMediaStream *This, LPCWSTR name, DWORD flags)
{
    if (!name) return E_POINTER;
    return open_video(FROM_MM(This), name);
}

static HRESULT WINAPI mm_OpenMoniker(IAMMultiMediaStream *This, IBindCtx *ctx, IMoniker *mk, DWORD flags) { return E_NOTIMPL; }
static HRESULT WINAPI mm_Render(IAMMultiMediaStream *This, DWORD flags) { return E_NOTIMPL; }

static const IAMMultiMediaStreamVtbl mm_vtbl = {
    .QueryInterface = mm_QueryInterface, .AddRef = mm_AddRef, .Release = mm_Release,
    .GetInformation = mm_GetInformation, .GetMediaStream = mm_GetMediaStream,
    .EnumMediaStreams = mm_EnumMediaStreams, .GetState = mm_GetState, .SetState = mm_SetState,
    .GetTime = mm_GetTime, .GetDuration = mm_GetDuration, .Seek = mm_Seek,
    .GetEndOfStreamEventHandle = mm_GetEndOfStreamEventHandle, .Initialize = mm_Initialize,
    .GetFilterGraph = mm_GetFilterGraph, .GetFilter = mm_GetFilter, .AddMediaStream = mm_AddMediaStream,
    .OpenFile = mm_OpenFile, .OpenMoniker = mm_OpenMoniker, .Render = mm_Render,
};

/* ---- IDirectDrawMediaStream ---- */

static HRESULT WINAPI vs_QueryInterface(IDirectDrawMediaStream *This, REFIID riid, void **out) { return movie_qi(FROM_VIDEO(This), riid, out); }
static ULONG WINAPI vs_AddRef(IDirectDrawMediaStream *This) { return movie_addref(FROM_VIDEO(This)); }
static ULONG WINAPI vs_Release(IDirectDrawMediaStream *This) { return movie_release(FROM_VIDEO(This)); }

static HRESULT WINAPI vs_GetMultiMediaStream(IDirectDrawMediaStream *This, IMultiMediaStream **out)
{
    *out = (IMultiMediaStream *)&FROM_VIDEO(This)->mm;
    movie_addref(FROM_VIDEO(This));
    return S_OK;
}

static HRESULT WINAPI vs_GetInformation(IDirectDrawMediaStream *This, MSPID *id, STREAM_TYPE *type)
{
    if (id) *id = MSPID_PrimaryVideo;
    if (type) *type = STREAMTYPE_READ;
    return S_OK;
}

static HRESULT WINAPI vs_SetSameFormat(IDirectDrawMediaStream *This, IMediaStream *s, DWORD f) { return E_NOTIMPL; }
static HRESULT WINAPI vs_AllocateSample(IDirectDrawMediaStream *This, DWORD f, IStreamSample **s) { return E_NOTIMPL; }
static HRESULT WINAPI vs_CreateSharedSample(IDirectDrawMediaStream *This, IStreamSample *e, DWORD f, IStreamSample **s) { return E_NOTIMPL; }
static HRESULT WINAPI vs_SendEndOfStream(IDirectDrawMediaStream *This, DWORD f) { return E_NOTIMPL; }

static HRESULT WINAPI vs_GetFormat(IDirectDrawMediaStream *This, DDSURFACEDESC *cur, IDirectDrawPalette **pal,
                                   DDSURFACEDESC *desired, DWORD *flags)
{
    Movie *m = FROM_VIDEO(This);
    if (!m->reader) return MS_E_NOSTREAM;
    for (DDSURFACEDESC *d = cur; d; d = d == cur ? desired : NULL) {
        if (!d) continue;
        ZeroMemory(d, sizeof *d);
        d->dwSize = sizeof *d;
        d->dwFlags = DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT | DDSD_CAPS;
        d->dwWidth = m->width;
        d->dwHeight = m->height;
        d->ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
        d->ddpfPixelFormat.dwSize = sizeof d->ddpfPixelFormat;
        d->ddpfPixelFormat.dwFlags = DDPF_RGB;
        d->ddpfPixelFormat.dwRGBBitCount = 32;
        d->ddpfPixelFormat.dwRBitMask = 0xff0000;
        d->ddpfPixelFormat.dwGBitMask = 0xff00;
        d->ddpfPixelFormat.dwBBitMask = 0xff;
    }
    if (pal) *pal = NULL;
    if (flags) *flags = 0;
    return S_OK;
}

static HRESULT WINAPI vs_SetFormat(IDirectDrawMediaStream *This, const DDSURFACEDESC *d, IDirectDrawPalette *p) { return S_OK; }
static HRESULT WINAPI vs_GetDirectDraw(IDirectDrawMediaStream *This, IDirectDraw **dd) { *dd = NULL; return E_NOTIMPL; }
static HRESULT WINAPI vs_SetDirectDraw(IDirectDrawMediaStream *This, IDirectDraw *dd) { return S_OK; }

static HRESULT WINAPI vs_CreateSample(IDirectDrawMediaStream *This, IDirectDrawSurface *surface, const RECT *rect,
                                      DWORD flags, IDirectDrawStreamSample **out)
{
    Movie *m = FROM_VIDEO(This);
    if (!out) return E_POINTER;
    if (!surface || m->surface) return E_INVALIDARG;   /* one sample, on the runtime's surface */
    m->surface = surface;
    IDirectDrawSurface_AddRef(surface);
    if (rect) m->rect = *rect;
    else SetRect(&m->rect, 0, 0, m->width, m->height);
    *out = &m->sample;
    movie_addref(m);
    return S_OK;
}

static HRESULT WINAPI vs_GetTimePerFrame(IDirectDrawMediaStream *This, STREAM_TIME *t) { *t = 400000; return S_OK; }

static const IDirectDrawMediaStreamVtbl vs_vtbl = {
    .QueryInterface = vs_QueryInterface, .AddRef = vs_AddRef, .Release = vs_Release,
    .GetMultiMediaStream = vs_GetMultiMediaStream, .GetInformation = vs_GetInformation,
    .SetSameFormat = vs_SetSameFormat, .AllocateSample = vs_AllocateSample,
    .CreateSharedSample = vs_CreateSharedSample, .SendEndOfStream = vs_SendEndOfStream, .GetFormat = vs_GetFormat,
    .SetFormat = vs_SetFormat, .GetDirectDraw = vs_GetDirectDraw, .SetDirectDraw = vs_SetDirectDraw,
    .CreateSample = vs_CreateSample, .GetTimePerFrame = vs_GetTimePerFrame,
};

/* ---- IDirectDrawStreamSample ---- */

static HRESULT WINAPI ss_QueryInterface(IDirectDrawStreamSample *This, REFIID riid, void **out) { return movie_qi(FROM_SAMPLE(This), riid, out); }
static ULONG WINAPI ss_AddRef(IDirectDrawStreamSample *This) { return movie_addref(FROM_SAMPLE(This)); }
static ULONG WINAPI ss_Release(IDirectDrawStreamSample *This) { return movie_release(FROM_SAMPLE(This)); }

static HRESULT WINAPI ss_GetMediaStream(IDirectDrawStreamSample *This, IMediaStream **out)
{
    *out = (IMediaStream *)&FROM_SAMPLE(This)->video;
    movie_addref(FROM_SAMPLE(This));
    return S_OK;
}

static HRESULT WINAPI ss_GetSampleTimes(IDirectDrawStreamSample *This, STREAM_TIME *s, STREAM_TIME *e, STREAM_TIME *c)
{
    Movie *m = FROM_SAMPLE(This);
    STREAM_TIME now = m->state == STREAMSTATE_RUN ? elapsed(m) : 0;
    if (s) *s = now;
    if (e) *e = now;
    if (c) *c = now;
    return S_OK;
}

static HRESULT WINAPI ss_SetSampleTimes(IDirectDrawStreamSample *This, const STREAM_TIME *s, const STREAM_TIME *e) { return E_NOTIMPL; }

static HRESULT WINAPI ss_Update(IDirectDrawStreamSample *This, DWORD flags, HANDLE event, PAPCFUNC apc, DWORD_PTR data)
{
    HRESULT hr = update(FROM_SAMPLE(This));
    if (event) SetEvent(event);
    return hr;
}

static HRESULT WINAPI ss_CompletionStatus(IDirectDrawStreamSample *This, DWORD flags, DWORD ms) { return S_OK; }

static HRESULT WINAPI ss_GetSurface(IDirectDrawStreamSample *This, IDirectDrawSurface **surface, RECT *rect)
{
    Movie *m = FROM_SAMPLE(This);
    if (surface) {
        *surface = m->surface;
        if (m->surface) IDirectDrawSurface_AddRef(m->surface);
    }
    if (rect) *rect = m->rect;
    return S_OK;
}

static HRESULT WINAPI ss_SetRect(IDirectDrawStreamSample *This, const RECT *rect)
{
    if (rect) FROM_SAMPLE(This)->rect = *rect;
    return S_OK;
}

static const IDirectDrawStreamSampleVtbl ss_vtbl = {
    .QueryInterface = ss_QueryInterface, .AddRef = ss_AddRef, .Release = ss_Release,
    .GetMediaStream = ss_GetMediaStream, .GetSampleTimes = ss_GetSampleTimes, .SetSampleTimes = ss_SetSampleTimes,
    .Update = ss_Update, .CompletionStatus = ss_CompletionStatus, .GetSurface = ss_GetSurface, .SetRect = ss_SetRect,
};

/* ---- the object ---- */

static void movie_free(Movie *m)
{
    audio_stop(m);
    if (m->pending) IMFSample_Release(m->pending);
    if (m->reader) IMFSourceReader_Release(m->reader);
    if (m->surface) IDirectDrawSurface_Release(m->surface);
    log_debug("movie: closed");
    free(m);
}

static HRESULT movie_create(REFIID riid, void **out)
{
    Movie *m = calloc(1, sizeof *m);
    if (!m) return E_OUTOFMEMORY;
    m->mm.lpVtbl = (IAMMultiMediaStreamVtbl *)&mm_vtbl;
    m->video.lpVtbl = (IDirectDrawMediaStreamVtbl *)&vs_vtbl;
    m->sample.lpVtbl = (IDirectDrawStreamSampleVtbl *)&ss_vtbl;
    m->ref = 1;
    m->state = STREAMSTATE_STOP;
    HRESULT hr = movie_qi(m, riid, out);
    movie_release(m);
    return hr;
}

static HRESULT (WINAPI *real_CoCreateInstance)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);

static HRESULT WINAPI my_CoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID riid, LPVOID *out)
{
    if (IsEqualCLSID(clsid, &CLSID_AMMultiMediaStream)) return movie_create(riid, out);
    HRESULT hr = real_CoCreateInstance(clsid, outer, ctx, riid, out);
    log_line("CoCreateInstance %s %s = %08lx", fmt_guid(clsid), fmt_guid(riid), hr);
    return hr;
}

void movie_init(HMODULE exe)
{
    hook_iat(exe, "ole32.dll", "CoCreateInstance", my_CoCreateInstance, (void **)&real_CoCreateInstance);
}
