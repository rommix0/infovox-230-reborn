// voices.cpp: voices and settings in the registry and in files. Shared by the SAPI
// engine and the voice manager; the same file for every engine (see ttscore.h).
#include <windows.h>
#include <wchar.h>
#include <stdlib.h>
#include "ttscore.h"

namespace tts {

const wchar_t kTokensPath[] = L"Software\\Microsoft\\Speech\\Voices\\Tokens";

// ---- memory and strings ----------------------------------------------------------

void *alloc(size_t n) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, n ? n : 1); }
void release(void *p) { if (p) HeapFree(GetProcessHeap(), 0, p); }

void copy(wchar_t *dst, size_t cap, const wchar_t *src)
{
    size_t i = 0;
    if (cap == 0) return;
    for (; src && src[i] && i + 1 < cap; i++) dst[i] = src[i];
    dst[i] = 0;
}

void append(wchar_t *dst, size_t cap, const wchar_t *src)
{
    size_t n = wcslen(dst);
    if (n < cap) copy(dst + n, cap - n, src);
}

void append_int(wchar_t *dst, size_t cap, int value)
{
    wchar_t buf[16];
    _snwprintf(buf, 16, L"%d", value);
    buf[15] = 0;
    append(dst, cap, buf);
}

bool same(const wchar_t *a, const wchar_t *b) { return _wcsicmp(a, b) == 0; }
bool starts_with(const wchar_t *s, const wchar_t *prefix) { return _wcsnicmp(s, prefix, wcslen(prefix)) == 0; }
int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void module_dir(HINSTANCE module, wchar_t *out, size_t cap)
{
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) { copy(out, cap, L"."); return; }
    while (n > 0 && path[n - 1] != L'\\' && path[n - 1] != L'/') n--;
    if (n > 0) n--;
    path[n] = 0;
    copy(out, cap, path);
}

// ---- registry ---------------------------------------------------------------------

bool is_64bit_windows()
{
#ifdef _WIN64
    return true;
#else
    typedef BOOL (WINAPI *Fn)(HANDLE, PBOOL);
    Fn fn = (Fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process");
    BOOL wow = FALSE;
    return fn && fn(GetCurrentProcess(), &wow) && wow;
#endif
}

REGSAM view_flag(int view)
{
    if (!is_64bit_windows()) return 0;
    return view == 32 ? KEY_WOW64_32KEY : view == 64 ? KEY_WOW64_64KEY : 0;
}

static LONG create_key(HKEY root, const wchar_t *path, int view, HKEY *out)
{
    return RegCreateKeyExW(root, path, 0, NULL, 0, KEY_READ | KEY_WRITE | view_flag(view), NULL, out, NULL);
}

static LONG open_key(HKEY root, const wchar_t *path, int view, REGSAM access, HKEY *out)
{
    return RegOpenKeyExW(root, path, 0, access | view_flag(view), out);
}

static LONG set_str(HKEY k, const wchar_t *name, const wchar_t *value)
{
    return RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)value, (DWORD)((wcslen(value) + 1) * sizeof(wchar_t)));
}

static LONG set_int(HKEY k, const wchar_t *name, int value)
{
    DWORD d = (DWORD)value;
    return RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&d, sizeof d);
}

static bool get_str(HKEY k, const wchar_t *name, wchar_t *out, size_t cap)
{
    DWORD type = 0, size = (DWORD)((cap - 1) * sizeof(wchar_t));
    if (RegQueryValueExW(k, name, NULL, &type, (BYTE *)out, &size) != ERROR_SUCCESS || type != REG_SZ) {
        out[0] = 0;
        return false;
    }
    out[size / sizeof(wchar_t)] = 0;
    return true;
}

static bool get_int(HKEY k, const wchar_t *name, int *out)
{
    DWORD type = 0, d = 0, size = sizeof d;
    if (RegQueryValueExW(k, name, NULL, &type, (BYTE *)&d, &size) != ERROR_SUCCESS || type != REG_DWORD)
        return false;
    *out = (int)d;
    return true;
}

// delete a key that has no subkeys, in the view the parent was opened in
static LONG delete_subkey(HKEY parent, const wchar_t *name, int view)
{
    // RegDeleteKeyExW is missing on 32-bit Windows XP, so it is looked up, not imported
    typedef LONG (WINAPI *Fn)(HKEY, LPCWSTR, REGSAM, DWORD);
    Fn fn = (Fn)(void *)GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "RegDeleteKeyExW");
    if (fn && view_flag(view)) return fn(parent, name, view_flag(view), 0);
    return RegDeleteKeyW(parent, name);
}

// ---- voices -------------------------------------------------------------------------

void default_voice(VoiceDef *v)
{
    const ParamDesc *p = eng::params();
    ZeroMemory(v, sizeof *v);
    for (int i = 0; i < eng::param_count(); i++) v->v[i] = p[i].def;
}

void fix_voice(VoiceDef *v)
{
    const ParamDesc *p = eng::params();
    for (int i = 0; i < eng::param_count(); i++) v->v[i] = clamp(v->v[i], p[i].min, p[i].max);
}

static void read_params(HKEY k, VoiceDef *v)
{
    const ParamDesc *p = eng::params();
    for (int i = 0; i < eng::param_count(); i++) {
        int x;
        v->v[i] = get_int(k, p[i].key, &x) ? x : p[i].def;
    }
    fix_voice(v);
}

static LONG write_params(HKEY k, const VoiceDef &v)
{
    const ParamDesc *p = eng::params();
    LONG r = ERROR_SUCCESS;
    for (int i = 0; i < eng::param_count() && r == ERROR_SUCCESS; i++) r = set_int(k, p[i].key, v.v[i]);
    return r;
}

// ---- settings and user voices (HKCU) ---------------------------------------------------

static void user_path(const wchar_t *sub, const wchar_t *leaf, wchar_t *out, size_t cap)
{
    copy(out, cap, eng::kRegKey);
    append(out, cap, L"\\");
    append(out, cap, sub);
    if (leaf) {
        append(out, cap, L"\\");
        append(out, cap, leaf);
    }
}

void load_settings(int *out)
{
    const ParamDesc *p = eng::settings();
    wchar_t path[260];
    HKEY k = NULL;
    user_path(L"Settings", NULL, path, 260);
    if (open_key(HKEY_CURRENT_USER, path, 0, KEY_READ, &k) != ERROR_SUCCESS) k = NULL;
    for (int i = 0; i < eng::setting_count(); i++) {
        int x;
        out[i] = k && get_int(k, p[i].key, &x) ? clamp(x, p[i].min, p[i].max) : p[i].def;
    }
    if (k) RegCloseKey(k);
}

bool save_settings(const int *values)
{
    const ParamDesc *p = eng::settings();
    wchar_t path[260];
    HKEY k;
    bool ok = true;
    user_path(L"Settings", NULL, path, 260);
    if (create_key(HKEY_CURRENT_USER, path, 0, &k) != ERROR_SUCCESS) return false;
    for (int i = 0; i < eng::setting_count(); i++)
        if (set_int(k, p[i].key, values[i]) != ERROR_SUCCESS) ok = false;
    RegCloseKey(k);
    return ok;
}

int user_voice_count()
{
    wchar_t path[260];
    HKEY k;
    DWORD n = 0;
    user_path(L"Voices", NULL, path, 260);
    if (open_key(HKEY_CURRENT_USER, path, 0, KEY_READ, &k) != ERROR_SUCCESS) return 0;
    RegQueryInfoKeyW(k, NULL, NULL, NULL, &n, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    RegCloseKey(k);
    return (int)n;
}

bool user_voice(int index, VoiceDef *out)
{
    wchar_t path[260], name[96];
    HKEY k, vk;
    DWORD cap = 96;
    bool ok = false;
    user_path(L"Voices", NULL, path, 260);
    if (open_key(HKEY_CURRENT_USER, path, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    if (RegEnumKeyExW(k, (DWORD)index, name, &cap, NULL, NULL, NULL, NULL) == ERROR_SUCCESS &&
        open_key(k, name, 0, KEY_READ, &vk) == ERROR_SUCCESS) {
        ZeroMemory(out, sizeof *out);
        copy(out->token, 96, name);
        if (!get_str(vk, L"Name", out->name, 128) || !out->name[0]) copy(out->name, 128, name);
        read_params(vk, out);
        RegCloseKey(vk);
        ok = true;
    }
    RegCloseKey(k);
    return ok;
}

bool save_user_voice(const VoiceDef &v)
{
    wchar_t path[400];
    HKEY k;
    user_path(L"Voices", v.token, path, 400);
    if (create_key(HKEY_CURRENT_USER, path, 0, &k) != ERROR_SUCCESS) return false;
    bool ok = set_str(k, L"Name", v.name) == ERROR_SUCCESS && write_params(k, v) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

bool delete_user_voice(const wchar_t *token)
{
    wchar_t path[260];
    HKEY k;
    user_path(L"Voices", NULL, path, 260);
    if (open_key(HKEY_CURRENT_USER, path, 0, KEY_READ | KEY_WRITE, &k) != ERROR_SUCCESS) return false;
    LONG r = RegDeleteKeyW(k, token);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

static bool user_voice_exists(const wchar_t *token)
{
    wchar_t path[400];
    HKEY k;
    user_path(L"Voices", token, path, 400);
    if (open_key(HKEY_CURRENT_USER, path, 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
    RegCloseKey(k);
    return true;
}

void new_token(const wchar_t *name, wchar_t *out, size_t cap)
{
    wchar_t base[96];
    size_t n;
    copy(base, 96, eng::kTokenPrefix);
    append(base, 96, L"User_");
    n = wcslen(base);
    for (size_t i = 0; name[i] && n < 60; i++) {
        wchar_t c = name[i];
        bool plain = (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
        base[n++] = plain ? c : L'_';
    }
    base[n] = 0;
    copy(out, cap, base);
    for (int k = 2; user_voice_exists(out) || token_exists(out, 32) || token_exists(out, 64); k++) {
        copy(out, cap, base);
        append(out, cap, L"_");
        append_int(out, cap, k);
    }
}

// ---- voices published to SAPI (HKLM) -------------------------------------------------

static void token_path(const wchar_t *token, wchar_t *out, size_t cap)
{
    copy(out, cap, kTokensPath);
    append(out, cap, L"\\");
    append(out, cap, token);
}

bool token_exists(const wchar_t *token, int view)
{
    wchar_t path[400];
    HKEY k;
    token_path(token, path, 400);
    if (open_key(HKEY_LOCAL_MACHINE, path, view, KEY_READ, &k) != ERROR_SUCCESS) return false;
    RegCloseKey(k);
    return true;
}

LONG write_token(const VoiceDef &v, int view)
{
    wchar_t path[400], clsid[64], lang[16];
    HKEY k, sub;
    LONG r;
    token_path(v.token, path, 400);
    r = create_key(HKEY_LOCAL_MACHINE, path, view, &k);
    if (r != ERROR_SUCCESS) return r;
    StringFromGUID2(eng::kClsid, clsid, 64);
    r = set_str(k, NULL, v.name);
    if (r == ERROR_SUCCESS) r = set_str(k, L"CLSID", clsid);
    // SAPI looks a display name up under the language id it wants, then the default value
    if (r == ERROR_SUCCESS) r = set_str(k, L"409", v.name);
    if (r == ERROR_SUCCESS && (r = create_key(k, L"Attributes", view, &sub)) == ERROR_SUCCESS) {
        _snwprintf(lang, 16, L"%X", (unsigned)eng::voice_lcid(v));
        lang[15] = 0;
        set_str(sub, L"Name", v.name);
        set_str(sub, L"Gender", eng::voice_gender(v));
        set_str(sub, L"Age", L"Adult");
        set_str(sub, L"Language", lang);
        r = set_str(sub, L"Vendor", eng::kVendor);
        RegCloseKey(sub);
    }
    if (r == ERROR_SUCCESS && (r = create_key(k, L"Params", view, &sub)) == ERROR_SUCCESS) {
        set_int(sub, L"Stock", v.stock);
        r = write_params(sub, v);
        RegCloseKey(sub);
    }
    RegCloseKey(k);
    return r;
}

LONG remove_token(const wchar_t *token, int view)
{
    wchar_t path[400];
    HKEY k;
    LONG r;
    token_path(token, path, 400);
    r = open_key(HKEY_LOCAL_MACHINE, path, view, KEY_READ | KEY_WRITE, &k);
    if (r == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
    if (r != ERROR_SUCCESS) return r;
    delete_subkey(k, L"Attributes", view);
    delete_subkey(k, L"Params", view);
    RegCloseKey(k);
    r = open_key(HKEY_LOCAL_MACHINE, kTokensPath, view, KEY_READ | KEY_WRITE, &k);
    if (r != ERROR_SUCCESS) return r;
    r = delete_subkey(k, token, view);
    RegCloseKey(k);
    return r;
}

bool read_token(const wchar_t *token, int view, VoiceDef *out)
{
    wchar_t path[400];
    HKEY k, sub;
    int stock = 0;
    token_path(token, path, 400);
    if (open_key(HKEY_LOCAL_MACHINE, path, view, KEY_READ, &k) != ERROR_SUCCESS) return false;
    ZeroMemory(out, sizeof *out);
    copy(out->token, 96, token);
    if (!get_str(k, NULL, out->name, 128)) copy(out->name, 128, token);
    if (open_key(k, L"Params", view, KEY_READ, &sub) == ERROR_SUCCESS) {
        read_params(sub, out);
        if (get_int(sub, L"Stock", &stock)) out->stock = stock != 0;
        RegCloseKey(sub);
    } else {
        default_voice(out);
        copy(out->token, 96, token);
        get_str(k, NULL, out->name, 128);
    }
    RegCloseKey(k);
    return true;
}

static void disabled_path(wchar_t *out, size_t cap)
{
    copy(out, cap, eng::kRegKey);
    append(out, cap, L"\\DisabledVoices");
}

bool stock_disabled(const wchar_t *token, int view)
{
    wchar_t path[260];
    HKEY k;
    int x = 0;
    disabled_path(path, 260);
    if (open_key(HKEY_LOCAL_MACHINE, path, view, KEY_READ, &k) != ERROR_SUCCESS) return false;
    bool off = get_int(k, token, &x) && x != 0;
    RegCloseKey(k);
    return off;
}

LONG set_stock_disabled(const wchar_t *token, int view, bool disabled)
{
    wchar_t path[260];
    HKEY k;
    LONG r;
    disabled_path(path, 260);
    r = create_key(HKEY_LOCAL_MACHINE, path, view, &k);
    if (r != ERROR_SUCCESS) return r;
    if (disabled) r = set_int(k, token, 1);
    else {
        r = RegDeleteValueW(k, token);
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    RegCloseKey(k);
    return r;
}

LONG register_stock_voices(HINSTANCE module)
{
    LONG result = ERROR_SUCCESS;
    for (int i = 0; i < eng::stock_count(); i++) {
        VoiceDef v;
        eng::stock_voice(i, &v);
        if (!eng::voice_available(module, v) || stock_disabled(v.token, 0)) continue;
        LONG r = write_token(v, 0);
        if (r != ERROR_SUCCESS) result = r;
    }
    return result;
}

int list_tokens(int view, wchar_t (*out)[96], int max)
{
    HKEY k;
    wchar_t name[128];
    int n = 0;
    if (open_key(HKEY_LOCAL_MACHINE, kTokensPath, view, KEY_READ, &k) != ERROR_SUCCESS) return 0;
    for (DWORD i = 0; n < max; i++) {
        DWORD cap = 128;
        LONG r = RegEnumKeyExW(k, i, name, &cap, NULL, NULL, NULL, NULL);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r != ERROR_SUCCESS) continue;
        if (starts_with(name, eng::kTokenPrefix) && wcslen(name) < 96) copy(out[n++], 96, name);
    }
    RegCloseKey(k);
    return n;
}

bool valid_token(const wchar_t *token)
{
    size_t n = wcslen(token);
    if (n >= 96 || n <= wcslen(eng::kTokenPrefix) || !starts_with(token, eng::kTokenPrefix)) return false;
    for (size_t i = 0; i < n; i++) {
        wchar_t c = token[i];
        bool ok = (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'_' ||
                  c == L'-';
        if (!ok) return false;
    }
    return true;
}

void unregister_all_voices()
{
    HKEY k;
    wchar_t name[128];
    if (open_key(HKEY_LOCAL_MACHINE, kTokensPath, 0, KEY_READ, &k) != ERROR_SUCCESS) return;
    // collect first: deleting while enumerating skips keys
    for (;;) {
        bool found = false;
        for (DWORD i = 0;; i++) {
            DWORD cap = 128;
            if (RegEnumKeyExW(k, i, name, &cap, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (starts_with(name, eng::kTokenPrefix)) { found = true; break; }
        }
        if (!found || remove_token(name, 0) != ERROR_SUCCESS) break;
    }
    RegCloseKey(k);
}

// ---- voice files -------------------------------------------------------------------------

// The file is UTF-8 text:
//   [Voice]
//   Engine=<product>
//   Name=<name>
//   <parameter key>=<number>     one line for each parameter
// The voice manager also uses such a file to hand a voice to its own copy that runs
// with administrator rights; that file has two more lines, Token= and Stock=.

static bool write_utf8(HANDLE f, const wchar_t *s)
{
    char buf[1024];
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, sizeof buf, NULL, NULL);
    DWORD done = 0;
    if (n <= 0) return false;
    return WriteFile(f, buf, (DWORD)(n - 1), &done, NULL) && done == (DWORD)(n - 1);
}

bool export_voice(const VoiceDef &v, const wchar_t *path, bool with_token)
{
    const ParamDesc *p = eng::params();
    wchar_t line[512];
    DWORD done;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = WriteFile(f, "\xef\xbb\xbf", 3, &done, NULL) != 0;
    copy(line, 512, L"[Voice]\r\nEngine=");
    append(line, 512, eng::kProduct);
    append(line, 512, L"\r\nName=");
    append(line, 512, v.name);
    append(line, 512, L"\r\n");
    if (with_token) {
        append(line, 512, L"Token=");
        append(line, 512, v.token);
        append(line, 512, L"\r\nStock=");
        append_int(line, 512, v.stock);
        append(line, 512, L"\r\n");
    }
    ok = ok && write_utf8(f, line);
    for (int i = 0; i < eng::param_count() && ok; i++) {
        copy(line, 512, p[i].key);
        append(line, 512, L"=");
        append_int(line, 512, v.v[i]);
        append(line, 512, L"\r\n");
        ok = write_utf8(f, line);
    }
    CloseHandle(f);
    return ok;
}

bool import_voice(const wchar_t *path, VoiceDef *out)
{
    const ParamDesc *p = eng::params();
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    char raw[8192];
    wchar_t *text;
    DWORD n = 0;
    bool engine_ok = false, any = false;
    if (f == INVALID_HANDLE_VALUE) return false;
    BOOL read = ReadFile(f, raw, sizeof raw - 1, &n, NULL);
    CloseHandle(f);
    if (!read || n == 0) return false;
    raw[n] = 0;
    text = (wchar_t *)alloc((n + 1) * sizeof(wchar_t));
    if (!text) return false;
    const char *start = n >= 3 && memcmp(raw, "\xef\xbb\xbf", 3) == 0 ? raw + 3 : raw;
    MultiByteToWideChar(CP_UTF8, 0, start, -1, text, (int)n + 1);
    default_voice(out);
    for (wchar_t *line = text; line && *line;) {
        wchar_t *end = wcspbrk(line, L"\r\n");
        wchar_t *next = end;
        if (end) {
            *end = 0;
            next = end + 1;
            while (*next == L'\r' || *next == L'\n') next++;
        }
        wchar_t *eq = wcschr(line, L'=');
        if (eq) {
            *eq = 0;
            const wchar_t *value = eq + 1;
            while (*line == L' ' || *line == L'\t') line++;
            if (same(line, L"Engine")) engine_ok = same(value, eng::kProduct);
            else if (same(line, L"Name")) copy(out->name, 128, value);
            else if (same(line, L"Token")) copy(out->token, 96, value);
            else if (same(line, L"Stock")) out->stock = _wtoi(value) != 0;
            else
                for (int i = 0; i < eng::param_count(); i++)
                    if (same(line, p[i].key)) { out->v[i] = _wtoi(value); any = true; }
        }
        line = next;
    }
    release(text);
    fix_voice(out);
    return engine_ok && any && out->name[0] != 0;
}

}  // namespace tts
