// ttscore.h: what the SAPI 5 engine, the voice manager and the tools share.
//
// The code is split in two. The core (ttscore.cpp, voices.cpp, voice_manager.cpp) knows
// SAPI, the registry and the user interface, and nothing about a speech engine. The
// adapter (engine_*.cpp) knows one engine, and describes it to the core through the
// tables and functions of namespace eng below. The core files are the same for every
// engine; only the adapter differs.
//
// Everything here builds with MinGW-w64 as C++ without the C++ runtime library (no
// exceptions, no RTTI, no standard library), so that the binaries need nothing but
// the DLLs every Windows since XP has.
//
// Derived from the structure of BstSpeech-sapi (GPL-3.0). License: GPL-3.0-or-later.
#ifndef TTSCORE_H
#define TTSCORE_H

#include <windows.h>

#define TTS_MAXPARAMS 16

// A voice parameter or a setting: a named whole number.
struct ParamDesc {
    const wchar_t *key;              // registry value name, also the name in exported files
    const wchar_t *label;            // label in dialogs, with an access key (&)
    int min, max, def;
    const wchar_t *const *choices;   // names of the values min..max, or NULL for a number
    const wchar_t *help;             // one sentence for the user
};

// A voice: a name and a value for each voice parameter of the engine.
struct VoiceDef {
    wchar_t token[96];               // registry key name; unique
    wchar_t name[128];               // name shown to the user
    int stock;                       // 1: comes with the engine; 0: made by the user
    int v[TTS_MAXPARAMS];            // by index into eng::params()
};

// Audio and marks from the engine, in stream order: samples (count > 0, mark = -1)
// or a mark (count = 0). Return nonzero to stop speaking.
typedef int (*TtsCallback)(void *user, const short *samples, int count, int mark);

namespace eng {

extern const wchar_t kProduct[];      // "Infovox 230 Reborn"
extern const wchar_t kVendor[];       // Vendor attribute of the voices
extern const wchar_t kRegKey[];       // "Software\\..." (settings and user voices)
extern const wchar_t kTokenPrefix[];  // start of every voice token name of this engine
extern const wchar_t kAppData[];      // folder name under the user's application data
extern const CLSID kClsid;            // the SAPI engine class
const wchar_t *sample_text(const VoiceDef &v);  // for the voice manager's Test button

// voice parameters (stored in each voice) and settings (one set for each user)
int param_count();
const ParamDesc *params();
int setting_count();
const ParamDesc *settings();

// the voices that come with the engine
int stock_count();
void stock_voice(int index, VoiceDef *out);
// can this voice speak with the files installed next to the module?
bool voice_available(HINSTANCE module, const VoiceDef &v);

int voice_lcid(const VoiceDef &v);              // Windows language id
const wchar_t *voice_gender(const VoiceDef &v); // "Male" or "Female"
int voice_sample_rate(const VoiceDef &v);       // Hz, 16-bit mono

// One speaking engine. Not shared between threads, except abort and volume.
struct Session;
Session *open(HINSTANCE module);
void close(Session *s);

// An utterance: begin, then in the order to be heard: rate, pitch, spell, language,
// text, marks, silences; then end. All return 0, 1 when stopped, negative on error.
int begin(Session *s, const VoiceDef &v, const int *settings, TtsCallback cb, void *user);
int set_rate(Session *s, int sapi_rate);        // -10..10, 0 = the voice's own speed
int set_pitch(Session *s, int sapi_pitch);      // -24..24, 24 steps to the octave
int set_spell(Session *s, bool on);             // spell out character by character
int set_language(Session *s, int lcid);         // if the engine has that language
int text(Session *s, const wchar_t *text, int len);
int mark(Session *s, int id);
int silence(Session *s, int ms);
int end(Session *s);
void abort(Session *s);                         // any thread
void set_volume(Session *s, int percent);       // 0..100, any thread, at once

// extra commands of the voice manager (an engine may have none)
int extra_count();
const wchar_t *extra_label(int index);          // button text with an access key
void extra_run(int index, HWND owner, HINSTANCE module, const VoiceDef *selected);

}  // namespace eng

// ---- core helpers (voices.cpp) --------------------------------------------------

namespace tts {

extern const wchar_t kTokensPath[];   // Software\Microsoft\Speech\Voices\Tokens

// memory and strings without the C++ library
void *alloc(size_t n);                // zeroed; NULL if out of memory
void release(void *p);
void copy(wchar_t *dst, size_t cap, const wchar_t *src);
void append(wchar_t *dst, size_t cap, const wchar_t *src);
void append_int(wchar_t *dst, size_t cap, int value);
bool same(const wchar_t *a, const wchar_t *b);              // without regard to case
bool starts_with(const wchar_t *s, const wchar_t *prefix);  // without regard to case
int clamp(int v, int lo, int hi);

// folder of a module, without the final backslash
void module_dir(HINSTANCE module, wchar_t *out, size_t cap);

// Registry views: a 64-bit Windows keeps separate voice lists for 32-bit and 64-bit
// programs. view: 0 = the view of this program, 32, 64.
bool is_64bit_windows();
REGSAM view_flag(int view);

void default_voice(VoiceDef *v);                             // every parameter at its default
void fix_voice(VoiceDef *v);                                 // values into their ranges
void load_settings(int *out);                                // HKCU, defaults if missing
bool save_settings(const int *values);

// user voices, kept for each user under HKCU\<kRegKey>\Voices
int user_voice_count();
bool user_voice(int index, VoiceDef *out);
bool save_user_voice(const VoiceDef &v);
bool delete_user_voice(const wchar_t *token);
// a token name for a new user voice called name, not used yet
void new_token(const wchar_t *name, wchar_t *out, size_t cap);

// voices published to SAPI (HKLM, the given view)
bool token_exists(const wchar_t *token, int view);
LONG write_token(const VoiceDef &v, int view);               // ERROR_SUCCESS or the error
LONG remove_token(const wchar_t *token, int view);
bool read_token(const wchar_t *token, int view, VoiceDef *out);
// stock voices the user took out of the list stay out when the engine is registered again
bool stock_disabled(const wchar_t *token, int view);
LONG set_stock_disabled(const wchar_t *token, int view, bool disabled);

// the token names of this engine's voices in a view; returns how many
int list_tokens(int view, wchar_t (*out)[96], int max);
// is this a token name of this engine, made of letters, digits, - and _ only?
bool valid_token(const wchar_t *token);

// write every available, not disabled stock voice of this view; remove all of this engine
LONG register_stock_voices(HINSTANCE module);
void unregister_all_voices();

// voice files: text, [Voice] with Name= and one line for each parameter
// with_token: also the token name and the stock flag (see voices.cpp)
bool export_voice(const VoiceDef &v, const wchar_t *path, bool with_token);
bool import_voice(const wchar_t *path, VoiceDef *out);

}  // namespace tts

#endif
