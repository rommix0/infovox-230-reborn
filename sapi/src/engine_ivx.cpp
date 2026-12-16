// engine_ivx.cpp: Infovox 230 Reborn for the SAPI core and the voice manager.
// Everything the core needs to know about this engine (see ttscore.h), on top of the
// streaming driver (driver/ivxdrv.h).
//
// License: GPL-3.0-or-later (see sapi/README.md).
#include <windows.h>
#include <shellapi.h>
#include <wchar.h>
#include <math.h>
#include "ttscore.h"
#include "ivxdrv.h"

namespace eng {

const wchar_t kProduct[] = L"Infovox 230 Reborn";
const wchar_t kVendor[] = L"Infovox 230 Reborn";
const wchar_t kRegKey[] = L"Software\\Infovox230Reborn";
const wchar_t kTokenPrefix[] = L"IvxReborn_";
const wchar_t kAppData[] = L"Infovox 230 Reborn";
// {9E85E51B-9125-4318-8CB2-3D4EA5AF4F6B}
const CLSID kClsid = {0x9e85e51b, 0x9125, 0x4318, {0x8c, 0xb2, 0x3d, 0x4e, 0xa5, 0xaf, 0x4f, 0x6b}};

// ---- tables ----------------------------------------------------------------------------

enum { P_LANGUAGE, P_SPEAKER, P_PITCH, P_INTONATION, P_ASPIRATION, P_SPEED, P_VOLUME, P_VERSION, P_COUNT };
enum { S_ENDPAUSE, S_MAXPAUSE, S_TRIM, S_TEXTMODE, S_DICT, S_COUNT };

struct Lang {
    const wchar_t *file, *name, *code, *sample;
    int lcid;
};

// the order of the driver's language table
const Lang kLangs[12] = {
    {L"amrules", L"American English", L"en-US", L"Hello. This is Infovox 230 Reborn.", 0x409},
    {L"blrules", L"British English", L"en-GB", L"Hello. This is Infovox 230 Reborn.", 0x809},
    {L"darules", L"Danish", L"da-DK", L"Hej. Dette er Infovox 230 Reborn.", 0x406},
    {L"durules", L"Dutch", L"nl-NL", L"Hallo. Dit is Infovox 230 Reborn.", 0x413},
    {L"firules", L"Finnish", L"fi-FI", L"Hei. Tämä on Infovox 230 Reborn.", 0x40b},
    {L"frrules", L"French", L"fr-FR", L"Bonjour. Voici Infovox 230 Reborn.", 0x40c},
    {L"gerules", L"German", L"de-DE", L"Hallo. Das ist Infovox 230 Reborn.", 0x407},
    {L"icrules", L"Icelandic", L"is-IS", L"Halló. Þetta er Infovox 230 Reborn.", 0x40f},
    {L"itrules", L"Italian", L"it-IT", L"Ciao. Questo è Infovox 230 Reborn.", 0x410},
    {L"norules", L"Norwegian", L"nb-NO", L"Hei. Dette er Infovox 230 Reborn.", 0x414},
    {L"sprules", L"Castilian Spanish", L"es-ES", L"Hola. Esto es Infovox 230 Reborn.", 0x40a},
    {L"swrules", L"Swedish", L"sv-SE", L"Hej. Det här är Infovox 230 Reborn.", 0x41d},
};

const wchar_t *const kLangNames[12] = {
    L"American English", L"British English", L"Danish", L"Dutch", L"Finnish", L"French",
    L"German", L"Icelandic", L"Italian", L"Norwegian", L"Castilian Spanish", L"Swedish"};
const wchar_t *const kSpeakers[5] = {L"Male", L"Female", L"Giant", L"Child", L"Zombie"};
const wchar_t *const kVersions[2] = {L"2.2", L"1.12"};
const wchar_t *const kOffOn[2] = {L"Off", L"On"};
const wchar_t *const kModes[3] = {L"Whole sentences", L"Word by word", L"Spell every character"};

const ParamDesc kParams[P_COUNT] = {
    {L"Language", L"&Language:", 0, 11, 0, kLangNames, L"The language the voice speaks."},
    {L"Speaker", L"&Speaker:", 0, 4, 0, kSpeakers, L"The basic voice: Male, Female, Giant, Child or Zombie."},
    {L"Pitch", L"&Pitch (0 to 100):", 0, 100, 50, NULL, L"How high the voice is. 50 is the speaker's own level."},
    {L"Intonation", L"&Intonation (0 to 100):", 0, 100, 32, NULL,
     L"How much the pitch moves while speaking. 0 is flat."},
    {L"Aspiration", L"&Aspiration (0 to 100):", 0, 100, 0, NULL,
     L"How breathy the voice is. 90 and above is a whisper."},
    {L"Speed", L"Sp&eed in percent (20 to 600):", 20, 600, 100, NULL,
     L"The speaking speed. 100 is the normal speed."},
    {L"Volume", L"&Volume (0 to 100):", 0, 100, 100, NULL, L"How loud the voice is."},
    {L"LanguageVersion", L"Language &rules version:", 0, 1, 0, kVersions,
     L"The language rules to use: version 2.2 (the newer ones) or version 1.12."},
};

const ParamDesc kSettings[S_COUNT] = {
    {L"EndPauseMs", L"&Pause after speech in milliseconds (0 to 2000):", 0, 2000, 60, NULL,
     L"The silence kept after the last word. A small value makes a screen reader answer faster."},
    {L"MaxPauseMs", L"&Longest pause inside speech in milliseconds (0 to 5000):", 0, 5000, 400, NULL,
     L"The engine pauses about 900 milliseconds between sentences. Longer pauses than this value are "
     L"cut to it. 0 leaves every pause as the engine makes it."},
    {L"TrimStart", L"&Remove the silence before speech:", 0, 1, 1, kOffOn,
     L"On: the silence the engine puts before the first word is removed, for a faster response."},
    {L"TextMode", L"&Text mode:", 0, 2, 0, kModes,
     L"How the engine reads text: whole sentences, word by word, or spelled out."},
    {L"Dictionary", L"Use the pronunciation &dictionaries:", 0, 1, 1, kOffOn,
     L"On: the words in your dictionary files are spoken the way the files say."},
};

int param_count() { return P_COUNT; }
const ParamDesc *params() { return kParams; }
int setting_count() { return S_COUNT; }
const ParamDesc *settings() { return kSettings; }
const wchar_t *sample_text(const VoiceDef &v) { return kLangs[tts::clamp(v.v[P_LANGUAGE], 0, 11)].sample; }

// ---- stock voices: 12 languages x 5 speakers ------------------------------------------------

int stock_count() { return 60; }

void stock_voice(int index, VoiceDef *out)
{
    int lang = tts::clamp(index, 0, 59) / 5, speaker = tts::clamp(index, 0, 59) % 5;
    tts::default_voice(out);
    out->stock = 1;
    tts::copy(out->token, 96, kTokenPrefix);
    tts::append(out->token, 96, kLangs[lang].code);
    tts::append(out->token, 96, L"_");
    tts::append(out->token, 96, kSpeakers[speaker]);
    tts::copy(out->name, 128, kProduct);
    tts::append(out->name, 128, L" ");
    tts::append(out->name, 128, kLangs[lang].name);
    tts::append(out->name, 128, L" ");
    tts::append(out->name, 128, kSpeakers[speaker]);
    out->v[P_LANGUAGE] = lang;
    out->v[P_SPEAKER] = speaker;
    out->v[P_PITCH] = ivd_preset(lang, speaker, IVD_PITCH);
    out->v[P_INTONATION] = ivd_preset(lang, speaker, IVD_INTONATION);
    out->v[P_ASPIRATION] = ivd_preset(lang, speaker, IVD_ASPIRATION);
}

int voice_lcid(const VoiceDef &v) { return kLangs[tts::clamp(v.v[P_LANGUAGE], 0, 11)].lcid; }
const wchar_t *voice_gender(const VoiceDef &v) { return v.v[P_SPEAKER] == 1 ? L"Female" : L"Male"; }
int voice_sample_rate(const VoiceDef &) { return 22050; }

// ---- files ---------------------------------------------------------------------------------

bool file_exists(const wchar_t *path)
{
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// Where the language file of a voice is. The language folders (ivx22 for version 2.2,
// ivx112 for version 1.12) are next to the module or up to three folders above it:
// the installer puts the modules in <folder>\x86 and <folder>\x64, the build tree
// has them in sapi\build\<arch>.
bool language_path(HINSTANCE module, int lang, int version, wchar_t *out, size_t cap)
{
    static const wchar_t *const up[4] = {L"\\", L"\\..\\", L"\\..\\..\\", L"\\..\\..\\..\\"};
    static const wchar_t *const v22[1] = {L"ivx22"};
    static const wchar_t *const v112[2] = {L"ivx112", L"bin"};
    const wchar_t *const *folders = version ? v112 : v22;
    int nfolders = version ? 2 : 1;
    wchar_t dir[MAX_PATH];
    tts::module_dir(module, dir, MAX_PATH);
    for (int i = 0; i < 4; i++)
        for (int f = 0; f < nfolders; f++) {
            tts::copy(out, cap, dir);
            tts::append(out, cap, up[i]);
            tts::append(out, cap, folders[f]);
            tts::append(out, cap, L"\\");
            tts::append(out, cap, kLangs[lang].file);
            tts::append(out, cap, L".ivx");
            if (file_exists(out)) return true;
        }
    return false;
}

bool voice_available(HINSTANCE module, const VoiceDef &v)
{
    wchar_t path[MAX_PATH * 2];
    return language_path(module, tts::clamp(v.v[P_LANGUAGE], 0, 11), v.v[P_VERSION] != 0, path, MAX_PATH * 2);
}

// The user's dictionary files: <application data>\Infovox 230 Reborn\dictionary.txt for
// every language, dictionary-<language code>.txt for one language.
bool dictionary_path(int lang, wchar_t *out, size_t cap)
{
    wchar_t base[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    tts::copy(out, cap, base);
    tts::append(out, cap, L"\\");
    tts::append(out, cap, kAppData);
    if (lang == -2) return true;        // the folder itself
    tts::append(out, cap, L"\\dictionary");
    if (lang >= 0) {
        tts::append(out, cap, L"-");
        tts::append(out, cap, kLangs[lang].code);
    }
    tts::append(out, cap, L".txt");
    return true;
}

// ---- a speaking engine -------------------------------------------------------------------------

struct Session {
    HINSTANCE module;
    void *h;
    int lang, version;          // the language loaded; -1: none
    ULONGLONG dict_sig;         // what the dictionary in the engine was read from
    TtsCallback cb;
    void *user;
    int base[IVD_NPARAMS];      // the voice's own values
    int cur[IVD_NPARAMS];       // the values the engine has in this utterance
    int mode;                   // text mode of the settings (engine flags)
    bool spell;
    int voice_volume, volume;
};

Session *open(HINSTANCE module)
{
    Session *s = (Session *)tts::alloc(sizeof(Session));
    if (!s) return NULL;
    s->module = module;
    s->h = ivd_open();
    s->lang = -1;
    s->voice_volume = 100;
    s->volume = 100;
    if (!s->h) {
        tts::release(s);
        return NULL;
    }
    return s;
}

void close(Session *s)
{
    if (!s) return;
    ivd_close(s->h);
    tts::release(s);
}

ULONGLONG file_stamp(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &d)) return 0;
    return (((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime) ^
           ((ULONGLONG)d.nFileSizeLow << 40);
}

void read_dictionary(Session *s, const wchar_t *path)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD size = GetFileSize(f, NULL), got = 0;
    if (size > 0 && size < 8u * 1024 * 1024) {
        char *text = (char *)tts::alloc(size + 1);
        if (text && ReadFile(f, text, size, &got, NULL) && got > 0) {
            const char *p = text;
            if (got >= 3 && memcmp(p, "\xef\xbb\xbf", 3) == 0) { p += 3; got -= 3; }
            ivd_dict_load(s->h, p, (int)got);
        }
        tts::release(text);
    }
    CloseHandle(f);
}

// keep the engine's dictionary equal to the user's files; read again only when they change
void sync_dictionary(Session *s, bool on)
{
    wchar_t common[MAX_PATH * 2], own[MAX_PATH * 2];
    ULONGLONG sig = 1;
    bool have = on && dictionary_path(-1, common, MAX_PATH * 2) && dictionary_path(s->lang, own, MAX_PATH * 2);
    if (have) sig = 2 + file_stamp(common) * 31 + file_stamp(own) * 7 + (ULONGLONG)s->lang;
    if (sig == s->dict_sig) return;
    s->dict_sig = sig;
    ivd_dict_clear(s->h);
    if (have) {
        read_dictionary(s, common);
        read_dictionary(s, own);
    }
}

// start an utterance of the engine with the current values
int start(Session *s)
{
    int r = ivd_begin(s->h, (IvdCallback)s->cb, s->user);
    // the speaker first: setting it loads that speaker's own pitch, intonation and aspiration
    for (int p = 0; p < IVD_NPARAMS && r == 0; p++) r = ivd_set(s->h, p, s->cur[p]);
    return r;
}

int begin(Session *s, const VoiceDef &v, const int *st, TtsCallback cb, void *user)
{
    int lang = tts::clamp(v.v[P_LANGUAGE], 0, 11), version = v.v[P_VERSION] != 0;
    if (s->lang != lang || s->version != version) {
        wchar_t path[MAX_PATH * 2];
        s->lang = -1;
        if (!language_path(s->module, lang, version, path, MAX_PATH * 2)) return -2;
        if (ivd_load_file_w(s->h, (const unsigned short *)path) != 0) return -2;
        s->lang = lang;
        s->version = version;
    }
    s->mode = st[S_TEXTMODE] == 1 ? 4 : st[S_TEXTMODE] == 2 ? 1 : 8;
    ivd_config(s->h, IVD_CFG_TRIM_START, st[S_TRIM]);
    ivd_config(s->h, IVD_CFG_END_PAUSE_MS, st[S_ENDPAUSE]);
    ivd_config(s->h, IVD_CFG_MAX_PAUSE_MS, st[S_MAXPAUSE] > 0 ? st[S_MAXPAUSE] : -1);
    ivd_config(s->h, IVD_CFG_TEXT_MODE, s->mode);
    sync_dictionary(s, st[S_DICT] != 0);
    s->cb = cb;
    s->user = user;
    s->spell = false;
    s->base[IVD_SPEAKER] = v.v[P_SPEAKER];
    s->base[IVD_PITCH] = v.v[P_PITCH];
    s->base[IVD_INTONATION] = v.v[P_INTONATION];
    s->base[IVD_ASPIRATION] = v.v[P_ASPIRATION];
    s->base[IVD_SPEED] = v.v[P_SPEED];
    for (int p = 0; p < IVD_NPARAMS; p++) s->cur[p] = s->base[p];
    s->voice_volume = v.v[P_VOLUME];
    ivd_set_volume(s->h, s->volume * s->voice_volume / 100);
    return start(s);
}

int change(Session *s, int param, int value)
{
    if (s->cur[param] == value) return 0;
    s->cur[param] = value;
    return ivd_set(s->h, param, value);
}

// SAPI rate -10..10: three times slower to three times faster than the voice's own speed
int set_rate(Session *s, int rate)
{
    double f = pow(3.0, tts::clamp(rate, -10, 10) / 10.0);
    return change(s, IVD_SPEED, tts::clamp((int)(s->base[IVD_SPEED] * f + 0.5), 2, 1000));
}

// SAPI pitch: 24 steps to the octave. The engine's pitch value is linear in Hz and
// reaches 0 Hz at about 7 (measured: 98 Hz at 40, 156 Hz at 60, 216 Hz at 80).
int set_pitch(Session *s, int pitch)
{
    double f = pow(2.0, tts::clamp(pitch, -24, 24) / 24.0);
    double p = 6.8 + (s->base[IVD_PITCH] - 6.8) * f;
    if (s->base[IVD_PITCH] <= 7) p = s->base[IVD_PITCH];
    return change(s, IVD_PITCH, tts::clamp((int)(p + 0.5), 0, 100));
}

// Spelling is a text mode of the engine, which it reads at the start of an utterance:
// what was given so far is spoken to its end first.
int set_spell(Session *s, bool on)
{
    if (s->spell == on) return 0;
    int r = ivd_end(s->h);
    if (r != 0) return r;
    s->spell = on;
    ivd_config(s->h, IVD_CFG_TEXT_MODE, on ? 1 : s->mode);
    return start(s);
}

int set_language(Session *, int) { return 0; }      // a voice has one language

int text(Session *s, const wchar_t *text, int len)
{
    char stack[1024], *buf = stack;
    if (len <= 0) return 0;
    int cap = len * 3 + 1;
    if (cap > (int)sizeof stack) {
        buf = (char *)tts::alloc((size_t)cap);
        if (!buf) return -3;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, text, len, buf, cap, NULL, NULL);
    int r = n > 0 ? ivd_text(s->h, buf, n) : 0;
    if (buf != stack) tts::release(buf);
    return r;
}

int mark(Session *s, int id) { return ivd_mark(s->h, id); }
int silence(Session *s, int ms) { return ivd_silence(s->h, tts::clamp(ms, 1, 60000)); }

int end(Session *s)
{
    int r = ivd_end(s->h);
    if (s->spell) {
        s->spell = false;
        ivd_config(s->h, IVD_CFG_TEXT_MODE, s->mode);
    }
    return r;
}

void abort(Session *s) { ivd_abort(s->h); }

void set_volume(Session *s, int percent)
{
    s->volume = tts::clamp(percent, 0, 100);
    ivd_set_volume(s->h, s->volume * s->voice_volume / 100);
}

// ---- voice manager extras: the dictionary files -----------------------------------------------------

int extra_count() { return 2; }

const wchar_t *extra_label(int index)
{
    return index == 0 ? L"Dictionary for a&ll languages..." : L"Dictionary for this lan&guage...";
}

const char kDictHelp[] =
    "\xef\xbb\xbf"
    "# Pronunciation dictionary for Infovox 230 Reborn.\r\n"
    "# One entry on each line:  word = replacement\r\n"
    "#   hello = hullo          every form of the word, upper or lower case\r\n"
    "#   !NASA = nassa          only with exactly these capitals\r\n"
    "#   ?gnocchi = nyokkee     only if the engine's own word list lacks the word\r\n"
    "#   word = /.../           between slashes: phoneme names of the language\r\n"
    "# Lines that start with # are notes. Save the file; the voice uses it at once.\r\n";

void extra_run(int index, HWND owner, HINSTANCE, const VoiceDef *selected)
{
    wchar_t dir[MAX_PATH * 2], path[MAX_PATH * 2];
    int lang = index == 0 ? -1 : selected ? tts::clamp(selected->v[P_LANGUAGE], 0, 11) : -1;
    if (index == 1 && !selected) {
        MessageBoxW(owner, L"Select a voice first. Its language decides which dictionary opens.", kProduct,
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!dictionary_path(-2, dir, MAX_PATH * 2) || !dictionary_path(lang, path, MAX_PATH * 2)) return;
    CreateDirectoryW(dir, NULL);
    if (!file_exists(path)) {
        HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            DWORD done;
            WriteFile(f, kDictHelp, sizeof kDictHelp - 1, &done, NULL);
            CloseHandle(f);
        }
    }
    if ((INT_PTR)ShellExecuteW(owner, L"open", L"notepad.exe", path, NULL, SW_SHOWNORMAL) <= 32)
        MessageBoxW(owner, L"Notepad could not be started.", kProduct, MB_OK | MB_ICONERROR);
}

}  // namespace eng
