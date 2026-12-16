// voice_manager.cpp: the voice manager of a SAPI 5 engine. The same file for every
// engine; the engine is described by namespace eng (see src/ttscore.h).
//
// What it does:
//   - lists the voices: the stock voices of the engine, the user's own voices, and
//     voices in the system's voice list that another user put there;
//   - makes, changes, deletes, exports and imports the user's own voices;
//   - adds voices to the system's voice list (the SAPI voice tokens) and removes them;
//   - speaks a test text with a voice, straight through the engine;
//   - edits the engine's settings and runs the engine's own extra commands.
//
// The user's own voices and the settings are kept for each user (HKEY_CURRENT_USER).
// The system's voice list is for all users (HKEY_LOCAL_MACHINE) and needs administrator
// rights: for that the program starts a second copy of itself with those rights
// ("/publish <file>" or "/unpublish <token>"), which Windows asks the user to allow.
// The program itself runs without them, so that "the user" is the person at the
// keyboard and not the administrator who typed a password.
//
// Every control is a standard Windows control with a label and an access key.
//
// License: GPL-3.0-or-later.
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <wchar.h>
#include <stdlib.h>
#include "ttscore.h"
#include "resource.h"

extern "C" void __cxa_pure_virtual(void) { ExitProcess(3); }

namespace {

enum { ID_NAME = 3000, ID_TESTBTN = 3001, ID_HELPBTN = 3002, ID_VALUE = 3100, ID_LABEL = 3300 };
enum { MAXTOKENS = 512 };

struct Item {
    VoiceDef v;
    bool user;          // one of this user's own voices
    bool foreign;       // in the voice list, but neither stock nor this user's
    bool in32, in64;    // in the voice list of 32-bit / 64-bit programs
};

HINSTANCE g_inst;
Item *g_items;
int g_count;
eng::Session *g_session;
BYTE *g_wav;                    // the test sound being played
short *g_pcm;
int g_npcm, g_cappcm;
wchar_t g_auto_text[256];       // the sample text the program put into the text box

int box(HWND owner, const wchar_t *text, UINT flags) { return MessageBoxW(owner, text, eng::kProduct, flags); }
void status(HWND dlg, const wchar_t *text) { SetDlgItemTextW(dlg, IDC_STATUS, text); }

// "&Pitch (0 to 100):" -> "Pitch (0 to 100)"
void plain_label(const wchar_t *label, wchar_t *out, size_t cap)
{
    size_t n = 0;
    for (; *label && n + 1 < cap; label++)
        if (*label != L'&') out[n++] = *label;
    if (n > 0 && out[n - 1] == L':') n--;
    out[n] = 0;
}

void win_error(DWORD code, wchar_t *out, size_t cap)
{
    out[0] = 0;
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, out, (DWORD)cap, NULL);
    size_t n = wcslen(out);
    while (n > 0 && (out[n - 1] == L'\r' || out[n - 1] == L'\n' || out[n - 1] == L' ')) out[--n] = 0;
    if (n == 0) {
        tts::copy(out, cap, L"Windows error ");
        tts::append_int(out, cap, (int)code);
    }
}

// ---- the system's voice list ------------------------------------------------------------

// with the rights this program has; ERROR_ACCESS_DENIED when they are not enough
DWORD do_publish(const VoiceDef &v)
{
    static const int both[2] = {64, 32}, one[1] = {0};
    const int *views = tts::is_64bit_windows() ? both : one;
    int n = tts::is_64bit_windows() ? 2 : 1;
    DWORD result = ERROR_SUCCESS;
    for (int i = 0; i < n; i++) {
        LONG r = v.stock ? tts::set_stock_disabled(v.token, views[i], false) : ERROR_SUCCESS;
        if (r == ERROR_SUCCESS) r = tts::write_token(v, views[i]);
        if (r != ERROR_SUCCESS && result == ERROR_SUCCESS) result = (DWORD)r;
    }
    return result;
}

DWORD do_unpublish(const wchar_t *token, bool stock)
{
    static const int both[2] = {64, 32}, one[1] = {0};
    const int *views = tts::is_64bit_windows() ? both : one;
    int n = tts::is_64bit_windows() ? 2 : 1;
    DWORD result = ERROR_SUCCESS;
    for (int i = 0; i < n; i++) {
        LONG r = tts::remove_token(token, views[i]);
        // a stock voice stays out when the engine is installed or repaired again
        if (r == ERROR_SUCCESS && stock) r = tts::set_stock_disabled(token, views[i], true);
        if (r != ERROR_SUCCESS && result == ERROR_SUCCESS) result = (DWORD)r;
    }
    return result;
}

// run this program again with administrator rights and wait for it; its exit code
DWORD run_elevated(HWND owner, const wchar_t *args)
{
    wchar_t exe[MAX_PATH];
    SHELLEXECUTEINFOW info;
    DWORD code = ERROR_GEN_FAILURE;
    if (!GetModuleFileNameW(NULL, exe, MAX_PATH)) return GetLastError();
    ZeroMemory(&info, sizeof info);
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.hwnd = owner;
    info.lpVerb = L"runas";
    info.lpFile = exe;
    info.lpParameters = args;
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) return GetLastError();     // ERROR_CANCELLED: the user said no
    if (!info.hProcess) return ERROR_GEN_FAILURE;
    WaitForSingleObject(info.hProcess, INFINITE);
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return code;
}

DWORD publish(HWND owner, const VoiceDef &v)
{
    DWORD r = do_publish(v);
    if (r != ERROR_ACCESS_DENIED) return r;
    wchar_t dir[MAX_PATH], file[MAX_PATH], args[MAX_PATH + 32];
    if (!GetTempPathW(MAX_PATH, dir)) return GetLastError();
    tts::copy(file, MAX_PATH, dir);
    tts::append(file, MAX_PATH, L"voice-");
    tts::append_int(file, MAX_PATH, (int)GetCurrentProcessId());
    tts::append(file, MAX_PATH, L".tmp");
    if (!tts::export_voice(v, file, true)) return ERROR_WRITE_FAULT;
    tts::copy(args, MAX_PATH + 32, L"/publish \"");
    tts::append(args, MAX_PATH + 32, file);
    tts::append(args, MAX_PATH + 32, L"\"");
    r = run_elevated(owner, args);
    DeleteFileW(file);
    return r;
}

DWORD unpublish(HWND owner, const wchar_t *token, bool stock)
{
    DWORD r = do_unpublish(token, stock);
    if (r != ERROR_ACCESS_DENIED) return r;
    wchar_t args[200];
    tts::copy(args, 200, L"/unpublish ");
    tts::append(args, 200, token);
    tts::append(args, 200, stock ? L" 1" : L" 0");
    return run_elevated(owner, args);
}

// tell the user how a change to the voice list went; true if it worked
bool report(HWND owner, DWORD r, const wchar_t *done)
{
    wchar_t text[600], err[300];
    if (r == ERROR_SUCCESS) {
        box(owner, done, MB_OK | MB_ICONINFORMATION);
        return true;
    }
    if (r == ERROR_CANCELLED) {
        box(owner, L"Nothing was changed: Windows did not get the permission of an administrator.",
            MB_OK | MB_ICONWARNING);
        return false;
    }
    win_error(r, err, 300);
    tts::copy(text, 600, L"The voice list could not be changed. ");
    tts::append(text, 600, err);
    box(owner, text, MB_OK | MB_ICONERROR);
    return false;
}

// ---- the list ------------------------------------------------------------------------------

int find_item(const wchar_t *token)
{
    for (int i = 0; i < g_count; i++)
        if (tts::same(g_items[i].v.token, token)) return i;
    return -1;
}

bool name_taken(const wchar_t *name, const wchar_t *except_token)
{
    for (int i = 0; i < g_count; i++)
        if (tts::same(g_items[i].v.name, name) && !(except_token && tts::same(g_items[i].v.token, except_token)))
            return true;
    return false;
}

void describe(const Item &it, wchar_t *out, size_t cap)
{
    tts::copy(out, cap, it.v.name);
    tts::append(out, cap, it.user ? L", your voice" : it.foreign ? L", voice of another user" : L", stock voice");
    if (!tts::is_64bit_windows()) tts::append(out, cap, it.in32 ? L", in the voice list" : L", not in the voice list");
    else if (it.in32 && it.in64) tts::append(out, cap, L", in the voice list");
    else if (it.in64) tts::append(out, cap, L", in the voice list of 64-bit programs only");
    else if (it.in32) tts::append(out, cap, L", in the voice list of 32-bit programs only");
    else tts::append(out, cap, L", not in the voice list");
}

void mark_listed(Item *it)
{
    if (tts::is_64bit_windows()) {
        it->in64 = tts::token_exists(it->v.token, 64);
        it->in32 = tts::token_exists(it->v.token, 32);
    } else {
        it->in32 = tts::token_exists(it->v.token, 0);
        it->in64 = false;
    }
}

Item *selected(HWND dlg)
{
    LRESULT sel = SendDlgItemMessageW(dlg, IDC_LIST, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) return NULL;
    LRESULT index = SendDlgItemMessageW(dlg, IDC_LIST, LB_GETITEMDATA, (WPARAM)sel, 0);
    return index >= 0 && index < g_count ? &g_items[index] : NULL;
}

// put the sample text of the selected voice into the text box, unless the user typed their own
void sample_text(HWND dlg)
{
    wchar_t now[256];
    Item *it = selected(dlg);
    GetDlgItemTextW(dlg, IDC_TEXT, now, 256);
    if (!it || (now[0] && wcscmp(now, g_auto_text) != 0)) return;
    tts::copy(g_auto_text, 256, eng::sample_text(it->v));
    SetDlgItemTextW(dlg, IDC_TEXT, g_auto_text);
}

void refresh(HWND dlg, const wchar_t *select_token)
{
    static wchar_t tokens[MAXTOKENS][96];
    int users = tts::user_voice_count();
    int cap = eng::stock_count() + users + 2 * MAXTOKENS;
    wchar_t keep[96] = L"", line[400];
    Item *old = selected(dlg);
    if (select_token) tts::copy(keep, 96, select_token);
    else if (old) tts::copy(keep, 96, old->v.token);

    tts::release(g_items);
    g_count = 0;
    g_items = (Item *)tts::alloc((size_t)cap * sizeof(Item));
    if (!g_items) return;
    for (int i = 0; i < eng::stock_count(); i++) {
        Item *it = &g_items[g_count];
        eng::stock_voice(i, &it->v);
        if (!eng::voice_available(g_inst, it->v)) continue;
        mark_listed(it);
        g_count++;
    }
    for (int i = 0; i < users; i++) {
        Item *it = &g_items[g_count];
        if (!tts::user_voice(i, &it->v) || find_item(it->v.token) >= 0) continue;
        it->user = true;
        mark_listed(it);
        g_count++;
    }
    for (int pass = 0; pass < (tts::is_64bit_windows() ? 2 : 1); pass++) {
        int view = tts::is_64bit_windows() ? (pass ? 32 : 64) : 0;
        int n = tts::list_tokens(view, tokens, MAXTOKENS);
        for (int i = 0; i < n && g_count < cap; i++) {
            if (find_item(tokens[i]) >= 0) continue;
            Item *it = &g_items[g_count];
            if (!tts::read_token(tokens[i], view, &it->v)) continue;
            it->v.stock = 0;
            it->foreign = true;
            mark_listed(it);
            g_count++;
        }
    }

    SendDlgItemMessageW(dlg, IDC_LIST, WM_SETREDRAW, FALSE, 0);
    SendDlgItemMessageW(dlg, IDC_LIST, LB_RESETCONTENT, 0, 0);
    int select = 0;
    for (int i = 0; i < g_count; i++) {
        describe(g_items[i], line, 400);
        LRESULT at = SendDlgItemMessageW(dlg, IDC_LIST, LB_ADDSTRING, 0, (LPARAM)line);
        SendDlgItemMessageW(dlg, IDC_LIST, LB_SETITEMDATA, (WPARAM)at, (LPARAM)i);
        if (keep[0] && tts::same(g_items[i].v.token, keep)) select = (int)at;
    }
    SendDlgItemMessageW(dlg, IDC_LIST, WM_SETREDRAW, TRUE, 0);
    if (g_count > 0) SendDlgItemMessageW(dlg, IDC_LIST, LB_SETCURSEL, (WPARAM)select, 0);
    InvalidateRect(GetDlgItem(dlg, IDC_LIST), NULL, TRUE);
    sample_text(dlg);
}

// ---- test speech ---------------------------------------------------------------------------------

int collect(void *, const short *samples, int count, int)
{
    if (count <= 0) return 0;
    if (g_npcm + count > g_cappcm) {
        int cap = (g_npcm + count) * 2 + 65536;
        short *p = (short *)tts::alloc((size_t)cap * sizeof(short));
        if (!p) return 1;
        if (g_npcm) memcpy(p, g_pcm, (size_t)g_npcm * sizeof(short));
        tts::release(g_pcm);
        g_pcm = p;
        g_cappcm = cap;
    }
    memcpy(g_pcm + g_npcm, samples, (size_t)count * sizeof(short));
    g_npcm += count;
    return 0;
}

void stop_test()
{
    PlaySoundW(NULL, NULL, 0);
    tts::release(g_wav);
    g_wav = NULL;
}

// speak the text with the voice: the whole of it is made first (a few milliseconds),
// then Windows plays it while the program goes on
bool test_voice(HWND owner, const VoiceDef &v, const wchar_t *text)
{
    int settings[TTS_MAXPARAMS];
    stop_test();
    if (!text || !text[0]) text = eng::sample_text(v);
    if (!g_session) g_session = eng::open(g_inst);
    if (!g_session) return false;
    tts::load_settings(settings);
    g_npcm = 0;
    eng::set_volume(g_session, 100);
    int r = eng::begin(g_session, v, settings, collect, NULL);
    if (r == 0) r = eng::text(g_session, text, (int)wcslen(text));
    if (r == 0) r = eng::end(g_session);
    if (r != 0 || g_npcm == 0) {
        if (r != 0) eng::abort(g_session);
        box(owner, r != 0 ? L"The voice could not speak. A file of the engine may be missing; installing again repairs it."
                          : L"There is nothing to hear: the text has no words the voice can say.",
            MB_OK | MB_ICONWARNING);
        return false;
    }
    DWORD bytes = (DWORD)g_npcm * 2, hz = (DWORD)eng::voice_sample_rate(v);
    g_wav = (BYTE *)tts::alloc(44 + bytes);
    if (!g_wav) return false;
    BYTE *p = g_wav;
    DWORD d;
    WORD w;
    memcpy(p, "RIFF", 4); d = 36 + bytes; memcpy(p + 4, &d, 4);
    memcpy(p + 8, "WAVEfmt ", 8); d = 16; memcpy(p + 16, &d, 4);
    w = 1; memcpy(p + 20, &w, 2); memcpy(p + 22, &w, 2);
    memcpy(p + 24, &hz, 4); d = hz * 2; memcpy(p + 28, &d, 4);
    w = 2; memcpy(p + 32, &w, 2); w = 16; memcpy(p + 34, &w, 2);
    memcpy(p + 36, "data", 4); memcpy(p + 40, &bytes, 4);
    memcpy(p + 44, g_pcm, bytes);
    return PlaySoundW((LPCWSTR)g_wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT) != 0;
}

// ---- a dialog made from a table of values --------------------------------------------------------------

struct EditCtx {
    const wchar_t *title;
    const ParamDesc *desc;
    int count;
    int *values;
    VoiceDef *voice;        // a voice is edited (name field, Test button), or NULL: settings
    HWND main;
};

struct Tmpl {
    BYTE buf[16384];
    size_t n;
    void w16(WORD v) { if (n + 2 <= sizeof buf) { memcpy(buf + n, &v, 2); n += 2; } }
    void w32(DWORD v) { if (n + 4 <= sizeof buf) { memcpy(buf + n, &v, 4); n += 4; } }
    void str(const wchar_t *s) { do w16((WORD)*s); while (*s++); }
    void align() { while (n & 3) buf[n++] = 0; }
    // atom: 0x80 button, 0x81 edit, 0x82 static, 0x85 combo box
    void item(WORD atom, DWORD style, int x, int y, int cx, int cy, int id, const wchar_t *text)
    {
        align();
        w32(style | WS_CHILD | WS_VISIBLE);
        w32(0);
        w16((WORD)x); w16((WORD)y); w16((WORD)cx); w16((WORD)cy);
        w16((WORD)id);
        w16(0xffff); w16(atom);
        str(text);
        w16(0);
        WORD count;
        memcpy(&count, buf + 8, 2);
        count++;
        memcpy(buf + 8, &count, 2);
    }
};

// read the fields; with complain, a wrong value is reported and gets the focus
bool read_fields(HWND dlg, EditCtx *c, int *out, wchar_t *name, bool complain)
{
    wchar_t label[160], text[400];
    if (c->voice) {
        wchar_t raw[128];
        GetDlgItemTextW(dlg, ID_NAME, raw, 128);
        const wchar_t *p = raw;
        while (*p == L' ') p++;
        tts::copy(name, 128, p);
        size_t n = wcslen(name);
        while (n > 0 && name[n - 1] == L' ') name[--n] = 0;
        if (n == 0 && complain) {
            box(dlg, L"The voice needs a name.", MB_OK | MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, ID_NAME));
            return false;
        }
    }
    for (int i = 0; i < c->count; i++) {
        const ParamDesc &d = c->desc[i];
        if (d.choices) {
            LRESULT sel = SendDlgItemMessageW(dlg, ID_VALUE + i, CB_GETCURSEL, 0, 0);
            out[i] = sel == CB_ERR ? d.def : d.min + (int)sel;
            continue;
        }
        BOOL ok = FALSE;
        int v = (int)GetDlgItemInt(dlg, ID_VALUE + i, &ok, TRUE);
        if (ok && v >= d.min && v <= d.max) {
            out[i] = v;
            continue;
        }
        if (!complain) {
            out[i] = ok ? tts::clamp(v, d.min, d.max) : d.def;
            continue;
        }
        plain_label(d.label, label, 160);
        tts::copy(text, 400, label);
        tts::append(text, 400, L": type a whole number from ");
        tts::append_int(text, 400, d.min);
        tts::append(text, 400, L" to ");
        tts::append_int(text, 400, d.max);
        tts::append(text, 400, L".");
        box(dlg, text, MB_OK | MB_ICONWARNING);
        SetFocus(GetDlgItem(dlg, ID_VALUE + i));
        SendDlgItemMessageW(dlg, ID_VALUE + i, EM_SETSEL, 0, -1);
        return false;
    }
    return true;
}

void show_help(HWND dlg, EditCtx *c)
{
    wchar_t *text = (wchar_t *)tts::alloc(8192 * sizeof(wchar_t)), label[160];
    if (!text) return;
    for (int i = 0; i < c->count; i++) {
        plain_label(c->desc[i].label, label, 160);
        tts::append(text, 8192, label);
        tts::append(text, 8192, L": ");
        tts::append(text, 8192, c->desc[i].help);
        tts::append(text, 8192, L"\r\n\r\n");
    }
    tts::append(text, 8192, c->voice ? L"Test speaks with the values as they are now. OK keeps them, Cancel drops them."
                                     : L"The settings are for your user account and work at once, also in programs "
                                       L"that are speaking already. OK keeps them, Cancel drops them.");
    box(dlg, text, MB_OK | MB_ICONINFORMATION);
    tts::release(text);
}

INT_PTR CALLBACK edit_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    EditCtx *c = (EditCtx *)GetWindowLongPtrW(dlg, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        c = (EditCtx *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)c);
        if (c->voice) {
            SendDlgItemMessageW(dlg, ID_NAME, EM_LIMITTEXT, 100, 0);
            SetDlgItemTextW(dlg, ID_NAME, c->voice->name);
        }
        for (int i = 0; i < c->count; i++) {
            const ParamDesc &d = c->desc[i];
            if (d.choices) {
                for (int v = d.min; v <= d.max; v++)
                    SendDlgItemMessageW(dlg, ID_VALUE + i, CB_ADDSTRING, 0, (LPARAM)d.choices[v - d.min]);
                SendDlgItemMessageW(dlg, ID_VALUE + i, CB_SETCURSEL, (WPARAM)(tts::clamp(c->values[i], d.min, d.max) - d.min), 0);
            } else {
                SendDlgItemMessageW(dlg, ID_VALUE + i, EM_LIMITTEXT, 8, 0);
                SetDlgItemInt(dlg, ID_VALUE + i, (UINT)c->values[i], TRUE);
            }
        }
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {
            int values[TTS_MAXPARAMS];
            wchar_t name[128];
            if (!read_fields(dlg, c, values, name, true)) return TRUE;
            if (c->voice) {
                if (name_taken(name, c->voice->token)) {
                    box(dlg, L"Another voice has this name already. Give the voice a name of its own.",
                        MB_OK | MB_ICONWARNING);
                    SetFocus(GetDlgItem(dlg, ID_NAME));
                    return TRUE;
                }
                tts::copy(c->voice->name, 128, name);
            }
            for (int i = 0; i < c->count; i++) c->values[i] = values[i];
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        case ID_TESTBTN:
            if (c->voice) {
                VoiceDef v = *c->voice;
                wchar_t name[128], text[2048];
                read_fields(dlg, c, v.v, name, false);
                tts::fix_voice(&v);
                GetDlgItemTextW(c->main, IDC_TEXT, text, 2048);
                test_voice(dlg, v, wcscmp(text, g_auto_text) == 0 ? L"" : text);
            }
            return TRUE;
        case ID_HELPBTN:
            show_help(dlg, c);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

// show the dialog; true if the user chose OK (the values, and the voice's name, are then changed)
bool edit_values(HWND owner, EditCtx *c)
{
    Tmpl *t = (Tmpl *)tts::alloc(sizeof(Tmpl));
    if (!t) return false;
    const int label_w = 232, value_x = 245, value_w = 120, width = 372, row = 16;
    int rows = c->count + (c->voice ? 1 : 0);
    int y = 7, by = 7 + rows * row + 6;

    t->w32(DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU);
    t->w32(0);
    t->w16(0);                                  // number of controls, counted by item()
    t->w16(0); t->w16(0); t->w16((WORD)width); t->w16((WORD)(by + 14 + 7));
    t->w16(0); t->w16(0);                       // no menu, the standard dialog class
    t->str(c->title);
    t->w16(8);
    t->str(L"MS Shell Dlg");

    if (c->voice) {
        t->item(0x82, SS_LEFT, 7, y + 2, label_w, 9, ID_LABEL - 1, L"&Name:");
        t->item(0x81, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, value_x, y, value_w, 13, ID_NAME, L"");
        y += row;
    }
    for (int i = 0; i < c->count; i++) {
        t->item(0x82, SS_LEFT, 7, y + 2, label_w, 9, ID_LABEL + i, c->desc[i].label);
        if (c->desc[i].choices)
            t->item(0x85, CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, value_x, y, value_w, 140, ID_VALUE + i, L"");
        else
            t->item(0x81, ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, value_x, y, value_w, 13, ID_VALUE + i, L"");
        y += row;
    }
    if (c->voice) t->item(0x80, BS_PUSHBUTTON | WS_TABSTOP, 7, by, 56, 14, ID_TESTBTN, L"&Test");
    t->item(0x80, BS_PUSHBUTTON | WS_TABSTOP, c->voice ? 67 : 7, by, 56, 14, ID_HELPBTN, L"&Help");
    t->item(0x80, BS_DEFPUSHBUTTON | WS_TABSTOP, width - 7 - 56 - 4 - 56, by, 56, 14, IDOK, L"OK");
    t->item(0x80, BS_PUSHBUTTON | WS_TABSTOP, width - 7 - 56, by, 56, 14, IDCANCEL, L"Cancel");

    INT_PTR r = DialogBoxIndirectParamW(g_inst, (LPCDLGTEMPLATEW)t->buf, owner, edit_proc, (LPARAM)c);
    tts::release(t);
    stop_test();
    return r == IDOK;
}

bool edit_voice(HWND owner, const wchar_t *title, VoiceDef *v)
{
    EditCtx c = {title, eng::params(), eng::param_count(), v->v, v, owner};
    return edit_values(owner, &c);
}

// ---- commands of the main window ----------------------------------------------------------------------------

Item *need_selection(HWND dlg)
{
    Item *it = selected(dlg);
    if (!it) box(dlg, L"Select a voice in the list first.", MB_OK | MB_ICONINFORMATION);
    return it;
}

void on_test(HWND dlg)
{
    wchar_t text[2048];
    Item *it = need_selection(dlg);
    if (!it) return;
    GetDlgItemTextW(dlg, IDC_TEXT, text, 2048);
    if (test_voice(dlg, it->v, text)) status(dlg, L"Speaking the test text.");
}

void on_new(HWND dlg)
{
    VoiceDef v;
    Item *it = selected(dlg);
    if (it) v = it->v;
    else tts::default_voice(&v);
    v.stock = 0;
    v.token[0] = 0;
    tts::copy(v.name, 128, L"My voice");
    for (int k = 2; name_taken(v.name, NULL); k++) {
        tts::copy(v.name, 128, L"My voice ");
        tts::append_int(v.name, 128, k);
    }
    if (!edit_voice(dlg, L"New voice", &v)) return;
    tts::new_token(v.name, v.token, 96);
    if (!tts::save_user_voice(v)) {
        box(dlg, L"The voice could not be saved.", MB_OK | MB_ICONERROR);
        return;
    }
    refresh(dlg, v.token);
    if (box(dlg, L"The voice was saved. Add it to the voice list now, so that screen readers and other programs "
                 L"can use it? This needs the permission of an administrator.",
            MB_YESNO | MB_ICONQUESTION) == IDYES) {
        report(dlg, publish(dlg, v), L"The voice is in the voice list now. A program that is running may have to be "
                                     L"started again before it shows the voice.");
        refresh(dlg, v.token);
    }
}

void on_edit(HWND dlg)
{
    Item *it = need_selection(dlg);
    if (!it) return;
    if (!it->user) {
        box(dlg, L"Only your own voices can be changed. Choose New voice to make your own copy of this voice.",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
    VoiceDef v = it->v;
    bool listed = it->in32 || it->in64;
    if (!edit_voice(dlg, L"Edit voice", &v)) return;
    if (!tts::save_user_voice(v)) {
        box(dlg, L"The voice could not be saved.", MB_OK | MB_ICONERROR);
        return;
    }
    if (listed)
        report(dlg, publish(dlg, v), L"The voice was saved and the voice list was updated. Programs use the new "
                                     L"values the next time they speak.");
    refresh(dlg, v.token);
}

void on_delete(HWND dlg)
{
    wchar_t text[400];
    Item *it = need_selection(dlg);
    if (!it) return;
    if (!it->user) {
        box(dlg, L"Only your own voices can be deleted. To take this voice out of the voice list, choose "
                 L"Remove from voice list.",
            MB_OK | MB_ICONINFORMATION);
        return;
    }
    tts::copy(text, 400, L"Delete the voice ");
    tts::append(text, 400, it->v.name);
    tts::append(text, 400, L"? This cannot be undone.");
    if (box(dlg, text, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    if (it->in32 || it->in64) {
        DWORD r = unpublish(dlg, it->v.token, false);
        if (r != ERROR_SUCCESS) {
            report(dlg, r, L"");
            return;
        }
    }
    tts::delete_user_voice(it->v.token);
    refresh(dlg, NULL);
    status(dlg, L"The voice was deleted.");
}

void on_publish(HWND dlg)
{
    Item *it = need_selection(dlg);
    if (!it) return;
    VoiceDef v = it->v;
    report(dlg, publish(dlg, v), L"The voice is in the voice list now. A program that is running may have to be "
                                 L"started again before it shows the voice.");
    refresh(dlg, v.token);
}

void on_unpublish(HWND dlg)
{
    Item *it = need_selection(dlg);
    if (!it) return;
    if (!it->in32 && !it->in64) {
        box(dlg, L"This voice is not in the voice list.", MB_OK | MB_ICONINFORMATION);
        return;
    }
    wchar_t token[96];
    tts::copy(token, 96, it->v.token);
    report(dlg, unpublish(dlg, token, it->v.stock != 0),
           it->user ? L"The voice is out of the voice list. It is still one of your voices here."
                    : L"The voice is out of the voice list. Add to voice list brings it back.");
    refresh(dlg, token);
}

bool ask_file(HWND dlg, bool save, const wchar_t *suggest, wchar_t *path)
{
    OPENFILENAMEW ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = dlg;
    ofn.lpstrFilter = L"Voice files (*.voice)\0*.voice\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"voice";
    tts::copy(path, MAX_PATH, suggest);
    if (save) {
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        return GetSaveFileNameW(&ofn) != 0;
    }
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) != 0;
}

void on_export(HWND dlg)
{
    wchar_t path[MAX_PATH], suggest[MAX_PATH];
    Item *it = need_selection(dlg);
    if (!it) return;
    size_t n = 0;
    for (const wchar_t *p = it->v.name; *p && n < 100; p++)
        suggest[n++] = wcschr(L"\\/:*?\"<>|", *p) ? L'_' : *p;
    suggest[n] = 0;
    if (!ask_file(dlg, true, suggest, path)) return;
    if (tts::export_voice(it->v, path, false)) box(dlg, L"The voice was written to the file.", MB_OK | MB_ICONINFORMATION);
    else box(dlg, L"The file could not be written.", MB_OK | MB_ICONERROR);
}

void on_import(HWND dlg)
{
    wchar_t path[MAX_PATH], text[300];
    VoiceDef v;
    if (!ask_file(dlg, false, L"", path)) return;
    if (!tts::import_voice(path, &v)) {
        tts::copy(text, 300, L"This is not a voice file of ");
        tts::append(text, 300, eng::kProduct);
        tts::append(text, 300, L".");
        box(dlg, text, MB_OK | MB_ICONWARNING);
        return;
    }
    v.stock = 0;
    wchar_t base[128];
    tts::copy(base, 110, v.name);
    for (int k = 2; name_taken(v.name, NULL); k++) {
        tts::copy(v.name, 128, base);
        tts::append(v.name, 128, L" ");
        tts::append_int(v.name, 128, k);
    }
    tts::new_token(v.name, v.token, 96);
    if (!tts::save_user_voice(v)) {
        box(dlg, L"The voice could not be saved.", MB_OK | MB_ICONERROR);
        return;
    }
    refresh(dlg, v.token);
    tts::copy(text, 300, L"The voice was imported as ");
    tts::append(text, 300, v.name);
    tts::append(text, 300, L". Choose Add to voice list to let other programs use it.");
    box(dlg, text, MB_OK | MB_ICONINFORMATION);
}

void on_settings(HWND dlg)
{
    int values[TTS_MAXPARAMS];
    tts::load_settings(values);
    EditCtx c = {L"Settings", eng::settings(), eng::setting_count(), values, NULL, dlg};
    if (!edit_values(dlg, &c)) return;
    if (tts::save_settings(values)) status(dlg, L"The settings were saved.");
    else box(dlg, L"The settings could not be saved.", MB_OK | MB_ICONERROR);
}

void on_help(HWND dlg)
{
    box(dlg,
        L"The list shows every voice of this engine: the stock voices, your own voices, and voices that another "
        L"user put into the voice list. Each line says whether the voice is in the voice list of Windows, where "
        L"screen readers and other programs find it.\r\n\r\n"
        L"Test speaks the text in the box below the list with the selected voice. Stop ends it.\r\n\r\n"
        L"New voice makes your own voice, starting from the selected one. Edit changes one of your voices. "
        L"Delete removes one of your voices.\r\n\r\n"
        L"Add to voice list and Remove from voice list change what other programs see. Windows asks for the "
        L"permission of an administrator for that.\r\n\r\n"
        L"Export writes a voice to a file, Import reads such a file as a new voice of yours.\r\n\r\n"
        L"Settings holds what is the same for every voice, such as the pause after speech.",
        MB_OK | MB_ICONINFORMATION);
}

INT_PTR CALLBACK main_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM)
{
    switch (msg) {
    case WM_INITDIALOG: {
        wchar_t title[200];
        tts::copy(title, 200, eng::kProduct);
        tts::append(title, 200, L" Voice Manager");
        SetWindowTextW(dlg, title);
        SendDlgItemMessageW(dlg, IDC_TEXT, EM_LIMITTEXT, 2000, 0);
        for (int i = 0; i < 2; i++) {
            HWND b = GetDlgItem(dlg, IDC_EXTRA1 + i);
            if (i < eng::extra_count()) SetWindowTextW(b, eng::extra_label(i));
            else {
                ShowWindow(b, SW_HIDE);
                EnableWindow(b, FALSE);
            }
        }
        refresh(dlg, NULL);
        status(dlg, L"Select a voice, then choose what to do with it. Help explains the buttons.");
        SetFocus(GetDlgItem(dlg, IDC_LIST));
        return FALSE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE) sample_text(dlg);
            else if (HIWORD(wp) == LBN_DBLCLK) on_edit(dlg);
            return TRUE;
        case IDC_TEST: on_test(dlg); return TRUE;
        case IDC_STOP: stop_test(); status(dlg, L"Stopped."); return TRUE;
        case IDC_NEW: on_new(dlg); return TRUE;
        case IDC_EDIT: on_edit(dlg); return TRUE;
        case IDC_DELETE: on_delete(dlg); return TRUE;
        case IDC_PUBLISH: on_publish(dlg); return TRUE;
        case IDC_UNPUBLISH: on_unpublish(dlg); return TRUE;
        case IDC_EXPORT: on_export(dlg); return TRUE;
        case IDC_IMPORT: on_import(dlg); return TRUE;
        case IDC_SETTINGS: on_settings(dlg); return TRUE;
        case IDC_EXTRA1:
        case IDC_EXTRA2: {
            Item *it = selected(dlg);
            eng::extra_run(LOWORD(wp) - IDC_EXTRA1, dlg, g_inst, it ? &it->v : NULL);
            return TRUE;
        }
        case IDC_HELPBTN: on_help(dlg); return TRUE;
        case IDCANCEL:
            stop_test();
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int)
{
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    g_inst = inst;
    // the copy with administrator rights: one change to the voice list, no window
    if (argv && argc >= 3 && tts::same(argv[1], L"/publish")) {
        VoiceDef v;
        if (!tts::import_voice(argv[2], &v) || !tts::valid_token(v.token)) return ERROR_INVALID_DATA;
        return (int)do_publish(v);
    }
    if (argv && argc >= 3 && tts::same(argv[1], L"/unpublish")) {
        if (!tts::valid_token(argv[2])) return ERROR_INVALID_DATA;
        return (int)do_unpublish(argv[2], argc >= 4 && argv[3][0] == L'1');
    }
    DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_MAIN), NULL, main_proc, 0);
    if (g_session) eng::close(g_session);
    return 0;
}
