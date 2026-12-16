// ttscore.cpp: the SAPI 5 text-to-speech engine object, its class factory and the DLL
// entry points. The same file for every engine; the engine itself is reached through
// namespace eng (see ttscore.h).
//
// How an utterance is spoken:
//   1. SAPI hands Speak a list of text fragments, each with the state its XML tags
//      gave it. The list is cut into units: a sentence of text, a silence, a bookmark.
//   2. The units go to the engine in order. Before each word the engine is given a
//      mark; when the audio reaches the mark, SAPI gets the word, sentence or bookmark
//      event at the exact place in the audio.
//   3. The engine hands audio back while it is fed. Each block goes to SAPI at once.
//      Before each block SAPI is asked what the user wants: stop (the engine is
//      stopped within one block), skip sentences, or a new rate or volume.
//
// Derived from the structure of BstSpeech-sapi (GPL-3.0). License: GPL-3.0-or-later.
#include <windows.h>
#include <wchar.h>
#include <wctype.h>
#include <stdlib.h>
#include "sapiddk_min.h"
#include "ttscore.h"

// C++ without its runtime library: what the compiler may still ask for
extern "C" void __cxa_pure_virtual(void) { ExitProcess(3); }

namespace {

HINSTANCE g_module;
volatile LONG g_objects;        // engine objects alive, plus LockServer counts

// ---- a growing array ----------------------------------------------------------------

template <class T> struct Vec {
    T *p;
    int n, cap;
    void init() { p = NULL; n = 0; cap = 0; }
    void free() { tts::release(p); init(); }
    // room for one more item; NULL if out of memory
    T *add()
    {
        if (n == cap) {
            int c = cap ? cap * 2 : 32;
            T *q = (T *)tts::alloc((size_t)c * sizeof(T));
            if (!q) return NULL;
            if (n) memcpy(q, p, (size_t)n * sizeof(T));
            tts::release(p);
            p = q;
            cap = c;
        }
        return &p[n++];
    }
};

// ---- the utterance, cut into units ----------------------------------------------------

enum { U_TEXT, U_SILENCE, U_BOOKMARK };

struct Unit {
    int kind;
    const wchar_t *text;    // U_TEXT: the text; U_BOOKMARK: its name (not ended by a NUL)
    int len;
    ULONG src;              // where the text is in the caller's text
    int rate, pitch;        // the fragment's adjustments
    int volume;             // the fragment's volume, 0..100
    int lang;               // the fragment's language id, 0 = the voice's
    bool spell;
    int ms;                 // U_SILENCE
    int sentence;           // U_TEXT: number of its sentence
    bool starts;            // U_TEXT: the first unit of its sentence
};

enum { E_WORD, E_SENTENCE, E_BOOKMARK, E_VOLUME };

struct Event {
    int type;
    ULONG a, b;             // word, sentence: length and place in the caller's text
    wchar_t *name;          // bookmark: its name, ended by a NUL (owned)
    int value;              // sentence: its number; volume: the fragment volume
};

bool is_space(wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0xa0 || c == 0x3000; }
bool is_end_mark(wchar_t c) { return c == L'.' || c == L'!' || c == L'?' || c == 0x2026 || c == 0x3002; }
bool is_closer(wchar_t c) { return c == L'"' || c == L'\'' || c == L')' || c == L']' || c == 0x201d || c == 0x2019 || c == 0xbb; }

// Where the first sentence of t[0..n) ends (the index after its closing blanks), or n.
int sentence_end(const wchar_t *t, int n)
{
    for (int i = 0; i < n; i++) {
        if (t[i] == L'\n' || t[i] == L'\r') {
            while (i < n && is_space(t[i])) i++;
            return i;
        }
        if (!is_end_mark(t[i])) continue;
        int j = i + 1;
        while (j < n && (is_end_mark(t[j]) || is_closer(t[j]))) j++;
        if (j == n) return n;
        if (!is_space(t[j])) continue;          // 3.14, example.com
        while (j < n && is_space(t[j])) j++;
        if (j == n) return n;
        if (iswlower(t[j])) { i = j - 1; continue; }   // "approx. ten": not an end
        return j;
    }
    return n;
}

// ---- what Speak keeps while it runs -----------------------------------------------------

struct Ctx {
    ISpTTSEngineSite *site;
    eng::Session *session;
    Vec<Event> events;
    ULONGLONG bytes;            // audio handed to SAPI so far
    ULONGLONG interest;
    bool abort;                 // SAPI said stop
    bool skip;                  // SAPI asked to skip sentences
    bool failed;                // SAPI refused audio
    bool rate_changed;          // the user changed the rate while speaking
    long site_rate;
    USHORT site_volume;
    int frag_volume;            // volume of the fragment being heard
    int sentence;               // sentence being heard, -1 before the first
};

void apply_volume(Ctx *c)
{
    eng::set_volume(c->session, tts::clamp((int)c->site_volume * c->frag_volume / 100, 0, 100));
}

void send_event(Ctx *c, WORD id, WORD ltype, WPARAM w, LPARAM l)
{
    SPEVENT ev;
    ZeroMemory(&ev, sizeof ev);
    ev.eEventId = (SPEVENTENUM)id;
    ev.elParamType = (SPEVENTLPARAMTYPE)ltype;
    ev.ullAudioStreamOffset = c->bytes;
    ev.wParam = w;
    ev.lParam = l;
    c->site->AddEvents(&ev, 1);
}

void reached(Ctx *c, int id)
{
    if (id < 0 || id >= c->events.n) return;
    Event &e = c->events.p[id];
    switch (e.type) {
    case E_WORD:
        send_event(c, SPEI_WORD_BOUNDARY, SPET_LPARAM_IS_UNDEFINED, e.a, (LPARAM)e.b);
        break;
    case E_SENTENCE:
        c->sentence = e.value;
        if (c->interest & (1ULL << SPEI_SENTENCE_BOUNDARY))
            send_event(c, SPEI_SENTENCE_BOUNDARY, SPET_LPARAM_IS_UNDEFINED, e.a, (LPARAM)e.b);
        break;
    case E_BOOKMARK:
        send_event(c, SPEI_TTS_BOOKMARK, SPET_LPARAM_IS_STRING, (WPARAM)_wtol(e.name), (LPARAM)e.name);
        break;
    case E_VOLUME:
        c->frag_volume = e.value;
        apply_volume(c);
        break;
    }
}

// The engine's audio and marks. Nonzero stops the engine.
int on_audio(void *user, const short *samples, int count, int mark)
{
    Ctx *c = (Ctx *)user;
    if (count == 0) {
        reached(c, mark);
        return c->abort || c->skip || c->failed;
    }
    const BYTE *p = (const BYTE *)samples;
    ULONG left = (ULONG)count * 2;
    while (left > 0) {
        DWORD actions = c->site->GetActions();
        if (actions & SPVES_ABORT) { c->abort = true; return 1; }
        if (actions & SPVES_SKIP) { c->skip = true; return 1; }
        if (actions & SPVES_VOLUME) {
            c->site->GetVolume(&c->site_volume);
            apply_volume(c);                 // heard from the next block on
        }
        if (actions & SPVES_RATE) {
            c->site->GetRate(&c->site_rate);
            c->rate_changed = true;          // used for the text not yet given to the engine
        }
        ULONG written = 0;
        HRESULT hr = c->site->Write(p, left, &written);
        if (FAILED(hr) || written == 0 || written > left) { c->failed = true; return 1; }
        c->bytes += written;
        p += written;
        left -= written;
    }
    return 0;
}

int add_event(Ctx *c, int type, ULONG a, ULONG b, int value)
{
    Event *e = c->events.add();
    if (!e) return -1;
    e->type = type;
    e->a = a;
    e->b = b;
    e->name = NULL;
    e->value = value;
    return c->events.n - 1;
}

// One unit of text to the engine, with a mark before each word when SAPI wants words.
int feed_text(Ctx *c, const Unit &u)
{
    const wchar_t *t = u.text;
    int n = u.len;
    if (u.spell || !(c->interest & (1ULL << SPEI_WORD_BOUNDARY)))
        return eng::text(c->session, t, n);
    int i = 0, piece = 0, r = 0;
    while (i < n && r == 0) {
        while (i < n && is_space(t[i])) i++;
        int tok = i;
        while (i < n && !is_space(t[i])) i++;
        if (tok == i) break;
        int a = tok, b = i;
        while (a < i && !iswalnum(t[a])) a++;
        while (b > a && !iswalnum(t[b - 1])) b--;
        if (a < b) {
            int id = add_event(c, E_WORD, (ULONG)(b - a), u.src + (ULONG)a, 0);
            if (id < 0) return -3;
            r = eng::mark(c->session, id);
        }
        while (i < n && is_space(t[i])) i++;
        if (r == 0) r = eng::text(c->session, t + piece, i - piece);
        piece = i;
    }
    if (r == 0 && piece < n) r = eng::text(c->session, t + piece, n - piece);
    return r;
}

// ---- the engine object ---------------------------------------------------------------------

class Engine final : public ISpTTSEngine, public ISpObjectWithToken {
public:
    static void *operator new(size_t n) { return tts::alloc(n); }
    static void operator delete(void *p) { tts::release(p); }

    Engine() : refs_(1), token_(NULL), session_(NULL)
    {
        tts::default_voice(&voice_);
        InterlockedIncrement((LONG *)&g_objects);
    }
    ~Engine()
    {
        if (session_) eng::close(session_);
        if (token_) token_->Release();
        InterlockedDecrement((LONG *)&g_objects);
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_ISpTTSEngine_))
            *ppv = static_cast<ISpTTSEngine *>(this);
        else if (IsEqualGUID(riid, IID_ISpObjectWithToken_))
            *ppv = static_cast<ISpObjectWithToken *>(this);
        else {
            *ppv = NULL;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() { return (ULONG)InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release()
    {
        LONG n = InterlockedDecrement(&refs_);
        if (n == 0) delete this;
        return (ULONG)n;
    }

    // ISpObjectWithToken: SAPI tells the engine which voice it is
    STDMETHODIMP SetObjectToken(ISpObjectToken *token)
    {
        if (!token) return E_INVALIDARG;
        token->AddRef();
        if (token_) token_->Release();
        token_ = token;
        read_voice();
        return S_OK;
    }
    STDMETHODIMP GetObjectToken(ISpObjectToken **out)
    {
        if (!out) return E_POINTER;
        *out = token_;
        if (token_) token_->AddRef();
        return token_ ? S_OK : S_FALSE;
    }

    // ISpTTSEngine
    STDMETHODIMP GetOutputFormat(const GUID *, const WAVEFORMATEX *, GUID *format_id, WAVEFORMATEX **out)
    {
        if (!format_id || !out) return E_POINTER;
        WAVEFORMATEX *wf = (WAVEFORMATEX *)CoTaskMemAlloc(sizeof(WAVEFORMATEX));
        *out = NULL;
        if (!wf) return E_OUTOFMEMORY;
        read_voice();       // the voice manager may have changed the voice since
        wf->wFormatTag = WAVE_FORMAT_PCM;
        wf->nChannels = 1;
        wf->nSamplesPerSec = (DWORD)eng::voice_sample_rate(voice_);
        wf->wBitsPerSample = 16;
        wf->nBlockAlign = 2;
        wf->nAvgBytesPerSec = wf->nSamplesPerSec * 2;
        wf->cbSize = 0;
        *format_id = SPDFID_WaveFormatEx_;
        *out = wf;
        return S_OK;
    }

    STDMETHODIMP Speak(DWORD, REFGUID, const WAVEFORMATEX *, const SPVTEXTFRAG *frags, ISpTTSEngineSite *site)
    {
        if (!frags || !site) return E_INVALIDARG;
        if (!session_) session_ = eng::open(g_module);
        if (!session_) return E_OUTOFMEMORY;

        Vec<Unit> units;
        Vec<int> first;             // first unit of each sentence
        Ctx c;
        units.init();
        first.init();
        ZeroMemory(&c, sizeof c);
        c.events.init();
        c.site = site;
        c.session = session_;
        c.sentence = -1;
        c.frag_volume = 100;
        c.site_volume = 100;
        site->GetRate(&c.site_rate);
        site->GetVolume(&c.site_volume);
        site->GetEventInterest(&c.interest);

        HRESULT hr = cut(frags, &units, &first) ? S_OK : E_OUTOFMEMORY;
        if (SUCCEEDED(hr) && units.n > 0) hr = run(&c, units, first);

        for (int i = 0; i < c.events.n; i++) tts::release(c.events.p[i].name);
        c.events.free();
        units.free();
        first.free();
        return hr;
    }

private:
    // the voice's parameters, as stored in its token (missing ones: the defaults)
    void read_voice()
    {
        const ParamDesc *p = eng::params();
        ISpDataKey *key = NULL;
        tts::default_voice(&voice_);
        if (!token_) return;
        if (SUCCEEDED(token_->OpenKey(L"Params", &key)) && key) {
            for (int i = 0; i < eng::param_count(); i++) {
                DWORD d = 0;
                if (SUCCEEDED(key->GetDWORD(p[i].key, &d))) voice_.v[i] = (int)d;
            }
            key->Release();
        }
        tts::fix_voice(&voice_);
    }

    // cut the fragments into units; false if out of memory
    static bool cut(const SPVTEXTFRAG *frags, Vec<Unit> *units, Vec<int> *first)
    {
        bool at_start = true;       // the next text starts a sentence
        int sentence = -1;
        for (const SPVTEXTFRAG *f = frags; f; f = f->pNext) {
            Unit base;
            ZeroMemory(&base, sizeof base);
            base.rate = (int)f->State.RateAdj;
            base.pitch = (int)f->State.PitchAdj.MiddleAdj;
            base.volume = tts::clamp((int)f->State.Volume, 0, 100);
            base.lang = f->State.LangID;
            base.sentence = -1;
            switch (f->State.eAction) {
            case SPVA_Bookmark: {
                Unit *u = units->add();
                if (!u) return false;
                *u = base;
                u->kind = U_BOOKMARK;
                u->text = f->pTextStart;
                u->len = f->pTextStart ? (int)f->ulTextLen : 0;
                break;
            }
            case SPVA_Silence: {
                Unit *u = units->add();
                if (!u) return false;
                *u = base;
                u->kind = U_SILENCE;
                u->ms = (int)f->State.SilenceMSecs;
                at_start = true;
                break;
            }
            case SPVA_Speak:
            case SPVA_SpellOut:
            case SPVA_Pronounce: {      // no phoneme input from SAPI: the text is spoken
                const wchar_t *t = f->pTextStart;
                int n = t ? (int)f->ulTextLen : 0, pos = 0;
                while (pos < n) {
                    int end = pos + sentence_end(t + pos, n - pos);
                    bool blank = true;
                    for (int i = pos; i < end && blank; i++) blank = is_space(t[i]);
                    Unit *u = units->add();
                    if (!u) return false;
                    *u = base;
                    u->kind = U_TEXT;
                    u->text = t + pos;
                    u->len = end - pos;
                    u->src = f->ulTextSrcOffset + (ULONG)pos;
                    u->spell = f->State.eAction == SPVA_SpellOut;
                    if (at_start && !blank) {
                        int *slot = first->add();
                        if (!slot) return false;
                        *slot = units->n - 1;
                        sentence++;
                        u->starts = true;
                        at_start = false;
                    }
                    u->sentence = sentence < 0 ? 0 : sentence;
                    // the sentence is over if the unit was cut at a sentence end
                    if (end < n || (end > pos && (is_end_mark(t[end - 1]) || is_closer(t[end - 1]) || is_space(t[end - 1]))))
                        at_start = at_start || ends_sentence(t + pos, end - pos);
                    pos = end;
                }
                break;
            }
            default:
                break;                  // SPVA_Section, SPVA_ParseUnknownTag: nothing to say
            }
        }
        return true;
    }

    // does this text end with a sentence end (then blanks or closing marks)?
    static bool ends_sentence(const wchar_t *t, int n)
    {
        while (n > 0 && (is_space(t[n - 1]) || is_closer(t[n - 1]))) {
            if (t[n - 1] == L'\n' || t[n - 1] == L'\r') return true;
            n--;
        }
        return n > 0 && is_end_mark(t[n - 1]);
    }

    // length of sentence k in the caller's text
    static ULONG sentence_length(const Vec<Unit> &units, const Vec<int> &first, int k)
    {
        int i = first.p[k];
        ULONG start = units.p[i].src, end = start;
        for (; i < units.n; i++) {
            const Unit &u = units.p[i];
            if (u.kind != U_TEXT) continue;
            if (u.sentence != k) break;
            int len = u.len;
            while (len > 0 && is_space(u.text[len - 1])) len--;
            if (u.src + (ULONG)len > end) end = u.src + (ULONG)len;
        }
        return end - start;
    }

    HRESULT run(Ctx *c, const Vec<Unit> &units, const Vec<int> &first)
    {
        int settings[TTS_MAXPARAMS];
        int at = 0;                 // next unit to give to the engine
        tts::load_settings(settings);   // read for every utterance: changes apply at once
        for (;;) {
            int r = eng::begin(c->session, voice_, settings, on_audio, c);
            int volume = -1;        // fragment volume last given to the engine
            c->rate_changed = false;
            c->skip = false;
            while (r == 0 && at < units.n) {
                const Unit &u = units.p[at++];
                if (u.kind == U_BOOKMARK) {
                    int id = add_event(c, E_BOOKMARK, 0, 0, 0);
                    wchar_t *name = (wchar_t *)tts::alloc(((size_t)u.len + 1) * sizeof(wchar_t));
                    if (id < 0 || !name) { tts::release(name); r = -3; break; }
                    memcpy(name, u.text, (size_t)u.len * sizeof(wchar_t));
                    c->events.p[id].name = name;
                    r = eng::mark(c->session, id);
                    continue;
                }
                if (u.kind == U_SILENCE) {
                    if (u.ms > 0) r = eng::silence(c->session, u.ms > 60000 ? 60000 : u.ms);
                    continue;
                }
                // text: the fragment's state first, in the order it is to be heard
                if (volume < 0) {
                    c->frag_volume = u.volume;
                    apply_volume(c);
                } else if (u.volume != volume) {
                    int id = add_event(c, E_VOLUME, 0, 0, u.volume);
                    if (id < 0) { r = -3; break; }
                    r = eng::mark(c->session, id);
                }
                volume = u.volume;
                c->rate_changed = false;
                if (r == 0) r = eng::set_rate(c->session, tts::clamp((int)c->site_rate + u.rate, -10, 10));
                if (r == 0) r = eng::set_pitch(c->session, tts::clamp(u.pitch, -24, 24));
                if (r == 0) r = eng::set_language(c->session, u.lang);
                if (r == 0) r = eng::set_spell(c->session, u.spell);
                if (r == 0 && u.starts) {
                    int id = add_event(c, E_SENTENCE, sentence_length(units, first, u.sentence), u.src, u.sentence);
                    if (id < 0) { r = -3; break; }
                    r = eng::mark(c->session, id);
                }
                if (r == 0) r = feed_text(c, u);
            }
            if (r == 0) r = eng::end(c->session);
            if (r < 0) {
                eng::abort(c->session);
                return r == -3 ? E_OUTOFMEMORY : E_FAIL;
            }
            if (c->abort || c->failed || !c->skip) return S_OK;

            // Skip: SAPI wants to go a number of sentences forward or back from the one
            // being heard. The engine was stopped; speaking starts again at that sentence.
            SPVSKIPTYPE type = SPVST_SENTENCE;
            long count = 0;
            if (FAILED(c->site->GetSkipInfo(&type, &count)) || type != SPVST_SENTENCE || first.n == 0) {
                c->site->CompleteSkip(0);
                return S_OK;
            }
            int from = c->sentence < 0 ? 0 : c->sentence;
            long want = (long)from + count;
            int to = want < 0 ? 0 : want > first.n ? first.n : (int)want;
            c->site->CompleteSkip((long)(to - from));
            if (to >= first.n) return S_OK;     // skipped past the end: nothing left to say
            at = first.p[to];
            c->sentence = to - 1;
        }
    }

    LONG refs_;
    ISpObjectToken *token_;
    eng::Session *session_;
    VoiceDef voice_;
};

// ---- class factory ---------------------------------------------------------------------------

class Factory final : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv)
    {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
            *ppv = static_cast<IClassFactory *>(this);
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() { return 2; }     // lives as long as the DLL
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID riid, void **ppv)
    {
        if (!ppv) return E_POINTER;
        *ppv = NULL;
        if (outer) return CLASS_E_NOAGGREGATION;
        Engine *e = new Engine();
        if (!e) return E_OUTOFMEMORY;
        HRESULT hr = e->QueryInterface(riid, ppv);
        e->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock)
    {
        if (lock) InterlockedIncrement((LONG *)&g_objects);
        else InterlockedDecrement((LONG *)&g_objects);
        return S_OK;
    }
};

Factory g_factory;

// ---- registration -------------------------------------------------------------------------------

LONG set_default(HKEY k, const wchar_t *name, const wchar_t *value)
{
    return RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)value, (DWORD)((wcslen(value) + 1) * sizeof(wchar_t)));
}

void class_path(wchar_t *out, size_t cap)
{
    wchar_t clsid[64];
    StringFromGUID2(eng::kClsid, clsid, 64);
    tts::copy(out, cap, L"Software\\Classes\\CLSID\\");
    tts::append(out, cap, clsid);
}

LONG register_class()
{
    wchar_t path[200], file[MAX_PATH];
    HKEY k, sub;
    LONG r;
    DWORD n = GetModuleFileNameW(g_module, file, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return ERROR_BAD_PATHNAME;
    class_path(path, 200);
    r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL);
    if (r != ERROR_SUCCESS) return r;
    r = set_default(k, NULL, eng::kProduct);
    if (r == ERROR_SUCCESS &&
        (r = RegCreateKeyExW(k, L"InprocServer32", 0, NULL, 0, KEY_WRITE, NULL, &sub, NULL)) == ERROR_SUCCESS) {
        r = set_default(sub, NULL, file);
        if (r == ERROR_SUCCESS) r = set_default(sub, L"ThreadingModel", L"Both");
        RegCloseKey(sub);
    }
    RegCloseKey(k);
    return r;
}

void unregister_class()
{
    wchar_t path[200];
    HKEY k;
    class_path(path, 200);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | KEY_WRITE, &k) == ERROR_SUCCESS) {
        RegDeleteKeyW(k, L"InprocServer32");
        RegCloseKey(k);
    }
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, path);
}

}  // namespace

// ---- DLL entry points -----------------------------------------------------------------------------

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (!IsEqualGUID(rclsid, eng::kClsid)) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow(void)
{
    return g_objects == 0 ? S_OK : S_FALSE;
}

// Which registry view this lands in follows the DLL: the 32-bit DLL writes where 32-bit
// programs look, the 64-bit DLL where 64-bit programs look. Both are registered.
STDAPI DllRegisterServer(void)
{
    LONG r = register_class();
    if (r == ERROR_SUCCESS) r = tts::register_stock_voices(g_module);
    return r == ERROR_SUCCESS ? S_OK : HRESULT_FROM_WIN32(r);
}

STDAPI DllUnregisterServer(void)
{
    tts::unregister_all_voices();
    unregister_class();
    return S_OK;
}
