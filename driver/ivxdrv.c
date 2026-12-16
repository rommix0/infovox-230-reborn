/* ivxdrv.c: streaming driver over the infovox230 library (see ivxdrv.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "infovox230.h"
#include "ivxdrv.h"

#define SIL_THR        24            /* |sample| at or below this counts as silence */
#define MAX_LEAD_MS    1500          /* never trim more than this before the first sound */
#define MARK_SILENCE   0x40000000u   /* internal mark: emit (id & 0xffff) ms... see mark() */
#define MAXBLOCK       8192

typedef struct {
    int pos;    /* samples of held silence before the mark */
    int id;
} HeldMark;

typedef struct {
    IvxEngine *e;
    IvdCallback cb;
    void *user;
    volatile int stop;
    int pause_kept;             /* engine silence already kept in the pause in progress */
    volatile int volume;
    int cfg[IVD_NCFG];
    int active;                 /* between ivd_begin and ivd_end */
    int started;                /* a sound has gone out in this utterance */
    int lead_skipped;           /* samples trimmed before the first sound */
    unsigned long long pos;     /* samples read from the engine since it was created */
    short *held;                /* silence not yet known to be inside or after the speech */
    int nheld, capheld;
    HeldMark *hm;
    int nhm, caphm;
    short blk[MAXBLOCK];
    short out[MAXBLOCK];
} Ivd;

/* ---- stock voices -------------------------------------------------------- */

typedef struct {
    const char *file, *name, *code;
    int lcid;
} LangDef;

static const LangDef langs[] = {
    {"amrules", "American English",  "en-US", 0x409},
    {"blrules", "British English",   "en-GB", 0x809},
    {"darules", "Danish",            "da-DK", 0x406},
    {"durules", "Dutch",             "nl-NL", 0x413},
    {"firules", "Finnish",           "fi-FI", 0x40b},
    {"frrules", "French",            "fr-FR", 0x40c},
    {"gerules", "German",            "de-DE", 0x407},
    {"icrules", "Icelandic",         "is-IS", 0x40f},
    {"itrules", "Italian",           "it-IT", 0x410},
    {"norules", "Norwegian",         "nb-NO", 0x414},
    {"sprules", "Castilian Spanish", "es-ES", 0x40a},
    {"swrules", "Swedish",           "sv-SE", 0x41d}
};
#define NLANGS ((int)(sizeof langs / sizeof langs[0]))
enum { L_AM, L_BL, L_DA, L_DU, L_FI, L_FR, L_GE, L_IC, L_IT, L_NO, L_SP, L_SW };

/* the speakers of the original voice dialog: Pitch, Dynamic, Aspiration */
static const struct {
    const char *name;
    int pitch, intonation, aspiration;
} speakers[] = {
    {"Male",   50, 32, 0},
    {"Female", 73, 53, 0},
    {"Giant",  50, 25, 0},
    {"Child",  90, 57, 15},
    {"Zombie", 50, 38, 0}
};
#define NSPEAKERS ((int)(sizeof speakers / sizeof speakers[0]))

int ivd_version(void) { return IVD_VERSION; }
int ivd_num_languages(void) { return NLANGS; }
int ivd_num_speakers(void) { return NSPEAKERS; }

const char *ivd_language_file(int l) { return l >= 0 && l < NLANGS ? langs[l].file : ""; }
const char *ivd_language_name(int l) { return l >= 0 && l < NLANGS ? langs[l].name : ""; }
const char *ivd_language_code(int l) { return l >= 0 && l < NLANGS ? langs[l].code : ""; }
int ivd_language_lcid(int l) { return l >= 0 && l < NLANGS ? langs[l].lcid : 0; }
const char *ivd_speaker_name(int s) { return s >= 0 && s < NSPEAKERS ? speakers[s].name : ""; }

/* the per-language values of the original installer where they differ from the speaker's */
int ivd_preset(int l, int s, int param)
{
    if (l < 0 || l >= NLANGS || s < 0 || s >= NSPEAKERS)
        return -1;
    switch (param) {
    case IVD_SPEAKER:
        return s;
    case IVD_PITCH:
        if (s == 1 && (l == L_DU || l == L_FI))
            return 75;
        if (s == 1 && l == L_IC)
            return 68;
        return speakers[s].pitch;
    case IVD_INTONATION:
        if (s == 0 && (l == L_SP || l == L_IT))
            return 30;
        if (s == 0 && (l == L_FI || l == L_GE))
            return 25;
        if (s == 1 && l == L_DA)
            return 51;
        if (s == 1 && l == L_FI)
            return 36;
        if (s == 1 && l == L_SW)
            return 47;
        return speakers[s].intonation;
    case IVD_ASPIRATION:
        return speakers[s].aspiration;
    }
    return -1;
}

/* ---- text: UTF-8 to the engine's cp1252 ---------------------------------- */

/* Unicode code points of cp1252 0x80..0x9f (0 = unassigned) */
static const unsigned short cp1252_hi[32] = {
    0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
    0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017d, 0,
    0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
    0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178};

/* Latin Extended-A, U+0100..U+017F, as the nearest letter the engine can read */
static const char latin_ext_a[] =
    "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIi"   /* 0100-0131 */
    "JjJjKkkLlLlLlLlLlNnNnNnnNnOoOoOo"                     /* 0132-0151 */
    "OoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";      /* 0152-017F */

/* one code point as 0-2 cp1252 bytes; what the engine cannot read becomes a blank */
static int cp_to_1252(unsigned int cp, unsigned char *o)
{
    int k;

    if (cp < 0x80 || (cp >= 0xa0 && cp <= 0xff)) {
        o[0] = (unsigned char)cp;
        return 1;
    }
    for (k = 0; k < 32; k++)
        if (cp1252_hi[k] == cp) {
            o[0] = (unsigned char)(0x80 + k);
            return 1;
        }
    if (cp >= 0x100 && cp <= 0x17f) {
        if (cp == 0x132) { o[0] = 'I'; o[1] = 'J'; return 2; }
        if (cp == 0x133) { o[0] = 'i'; o[1] = 'j'; return 2; }
        o[0] = (unsigned char)latin_ext_a[cp - 0x100];
        return 1;
    }
    switch (cp) {
    case 0x2010: case 0x2011: case 0x2012: case 0x2212: o[0] = '-'; return 1;
    case 0x2015: o[0] = 0x97; return 1;                    /* horizontal bar: em dash */
    case 0x201b: case 0x2032: o[0] = '\''; return 1;
    case 0x201f: case 0x2033: o[0] = '"'; return 1;
    case 0x00ad: case 0x200b: case 0x200c: case 0x200d: case 0xfeff: return 0;
    case 0x2028: case 0x2029: o[0] = '\r'; return 1;
    }
    o[0] = ' ';
    return 1;
}

/* UTF-8 (bad sequences become blanks) to cp1252; out holds at least len + 1 bytes */
static int to_cp1252(const char *s, int len, unsigned char *out)
{
    const unsigned char *p = (const unsigned char *)s, *end = p + len;
    int n = 0;

    while (p < end) {
        unsigned int cp = *p++;
        int need = 0;

        if (cp >= 0xc2 && cp <= 0xdf) { need = 1; cp &= 0x1f; }
        else if (cp >= 0xe0 && cp <= 0xef) { need = 2; cp &= 0x0f; }
        else if (cp >= 0xf0 && cp <= 0xf4) { need = 3; cp &= 0x07; }
        else if (cp >= 0x80) cp = ' ';
        while (need > 0 && p < end && (*p & 0xc0) == 0x80) {
            cp = cp << 6 | (*p++ & 0x3f);
            need--;
        }
        if (need > 0)
            cp = ' ';
        n += cp_to_1252(cp, out + n);
    }
    out[n] = 0;
    return n;
}

/* ---- lifecycle ----------------------------------------------------------- */

void *ivd_open(void)
{
    Ivd *d = calloc(1, sizeof *d);
    int err = 0;

    if (d == NULL)
        return NULL;
    d->e = ivx_create(&err);
    if (d->e == NULL) {
        free(d);
        return NULL;
    }
    ivx_set(d->e, IVX_INPUT_ENCODING, IVX_ENC_CP1252);   /* the driver converts */
    d->volume = 100;
    d->cfg[IVD_CFG_SAMPLE_RATE] = 22050;
    d->cfg[IVD_CFG_TEXT_MODE] = 8;
    d->cfg[IVD_CFG_CHARSET] = 2;
    d->cfg[IVD_CFG_TRIM_START] = 1;
    d->cfg[IVD_CFG_END_PAUSE_MS] = 60;
    d->cfg[IVD_CFG_BLOCK] = 441;
    d->cfg[IVD_CFG_MAX_PAUSE_MS] = -1;
    return d;
}

void ivd_close(void *h)
{
    Ivd *d = h;

    if (d == NULL)
        return;
    ivx_destroy(d->e);
    free(d->held);
    free(d->hm);
    free(d);
}

int ivd_load(void *h, const void *image, int size)
{
    Ivd *d = h;

    if (d == NULL || image == NULL || size <= 0)
        return IVX_E_ARG;
    if (d->active) {
        ivx_cancel(d->e);
        d->active = 0;
    }
    return ivx_load_language_mem(d->e, image, (size_t)size);
}

static int load_stream(Ivd *d, FILE *f)
{
    long n;
    char *b;
    int r;

    if (f == NULL)
        return IVX_E_IO;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || n > 0x4000000 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return IVX_E_IO;
    }
    b = malloc((size_t)n);
    if (b == NULL) {
        fclose(f);
        return IVX_E_NOMEM;
    }
    r = fread(b, 1, (size_t)n, f) == (size_t)n ? ivd_load(d, b, (int)n) : IVX_E_IO;
    fclose(f);
    free(b);
    return r;
}

int ivd_load_file(void *h, const char *path)
{
    if (h == NULL || path == NULL)
        return IVX_E_ARG;
    return load_stream(h, fopen(path, "rb"));
}

#ifdef _WIN32
int ivd_load_file_w(void *h, const unsigned short *path)
{
    if (h == NULL || path == NULL)
        return IVX_E_ARG;
    return load_stream(h, _wfopen((const wchar_t *)path, L"rb"));
}
#endif

int ivd_config(void *h, int key, int value)
{
    Ivd *d = h;
    int r = IVX_OK;

    if (d == NULL)
        return IVX_E_ARG;
    if (key < 0 || key >= IVD_NCFG)
        return IVX_E_RANGE;
    if (d->active)
        return IVX_E_BUSY;
    switch (key) {
    case IVD_CFG_SAMPLE_RATE: r = ivx_set(d->e, IVX_SAMPLE_RATE, value); break;
    case IVD_CFG_TEXT_MODE:   r = ivx_set(d->e, IVX_TEXT_MODE, value); break;
    case IVD_CFG_CHARSET:     r = ivx_set(d->e, IVX_CHARSET, value); break;
    case IVD_CFG_TRIM_START:  value = value != 0; break;
    case IVD_CFG_END_PAUSE_MS:
    case IVD_CFG_MAX_PAUSE_MS:
        if (value < -1 || value > 60000)
            r = IVX_E_RANGE;
        break;
    case IVD_CFG_BLOCK:
        if (value < 64 || value > MAXBLOCK)
            r = IVX_E_RANGE;
        break;
    }
    if (r == IVX_OK)
        d->cfg[key] = value;
    return r;
}

int ivd_get_config(void *h, int key)
{
    Ivd *d = h;

    return d != NULL && key >= 0 && key < IVD_NCFG ? d->cfg[key] : -1;
}

int ivd_sample_rate(void *h)
{
    Ivd *d = h;

    return d != NULL ? d->cfg[IVD_CFG_SAMPLE_RATE] : 0;
}

void ivd_abort(void *h)
{
    Ivd *d = h;

    if (d != NULL)
        d->stop = 1;
}

void ivd_set_volume(void *h, int percent)
{
    Ivd *d = h;

    if (d != NULL)
        d->volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
}

/* ---- output: volume, trimming, marks in order ----------------------------- */

static void emit(Ivd *d, const short *s, int n)
{
    int v = d->volume, max = d->cfg[IVD_CFG_BLOCK], k, i;

    while (n > 0 && !d->stop) {
        k = n > max ? max : n;
        if (v >= 100) {
            if (d->cb(d->user, s, k, -1))
                d->stop = 1;
        } else {
            for (i = 0; i < k; i++)
                d->out[i] = (short)((int)s[i] * v / 100);
            if (d->cb(d->user, d->out, k, -1))
                d->stop = 1;
        }
        s += k;
        n -= k;
    }
}

static void emit_mark(Ivd *d, int id)
{
    if (!d->stop && d->cb(d->user, NULL, 0, id))
        d->stop = 1;
}

static void emit_zeros(Ivd *d, int n)
{
    int max = d->cfg[IVD_CFG_BLOCK];

    memset(d->out, 0, sizeof d->out);
    while (n > 0 && !d->stop) {
        int k = n > max ? max : n;

        if (d->cb(d->user, d->out, k, -1))
            d->stop = 1;
        n -= k;
    }
}

static void hold(Ivd *d, const short *s, int n)
{
    if (d->nheld + n > d->capheld) {
        int cap = (d->nheld + n) * 2 + 4096;
        short *b = realloc(d->held, (size_t)cap * sizeof *b);

        if (b == NULL)
            return;   /* out of memory: this silence is lost */
        d->held = b;
        d->capheld = cap;
    }
    memcpy(d->held + d->nheld, s, (size_t)n * sizeof *s);
    d->nheld += n;
}

static void hold_mark(Ivd *d, int id)
{
    if (d->nhm == d->caphm) {
        int cap = d->caphm * 2 + 16;
        HeldMark *b = realloc(d->hm, (size_t)cap * sizeof *b);

        if (b == NULL) {
            emit_mark(d, id);
            return;
        }
        d->hm = b;
        d->caphm = cap;
    }
    d->hm[d->nhm].pos = d->nheld;
    d->hm[d->nhm].id = id;
    d->nhm++;
}

/* the held silence turned out to be inside the speech (keep = all of it), or after it
 * (keep = what the end pause allows); its marks go out in order either way */
static void flush_held(Ivd *d, int keep)
{
    int p = 0, k;

    if (keep > d->nheld)
        keep = d->nheld;
    for (k = 0; k < d->nhm; k++) {
        int at = d->hm[k].pos < keep ? d->hm[k].pos : keep;

        if (at > p) {
            emit(d, d->held + p, at - p);
            p = at;
        }
        emit_mark(d, d->hm[k].id);
    }
    if (keep > p)
        emit(d, d->held + p, keep - p);
    d->nheld = 0;
    d->nhm = 0;
}

/* how much of the held silence may stay: all of it, or what the pause limit leaves
 * after the engine silence already kept in this pause (before a silence asked for) */
static int pause_room(const Ivd *d)
{
    long long lim;

    if (!d->started || d->cfg[IVD_CFG_MAX_PAUSE_MS] < 0)
        return d->nheld;
    lim = (long long)d->cfg[IVD_CFG_MAX_PAUSE_MS] * d->cfg[IVD_CFG_SAMPLE_RATE] / 1000 - d->pause_kept;
    return lim < 0 ? 0 : lim < d->nheld ? (int)lim : d->nheld;
}

static void audio(Ivd *d, const short *s, int n)
{
    int last;

    if (!d->started && d->cfg[IVD_CFG_TRIM_START]) {
        int maxlead = d->cfg[IVD_CFG_SAMPLE_RATE] / 1000 * MAX_LEAD_MS;

        while (n > 0 && *s >= -SIL_THR && *s <= SIL_THR && d->lead_skipped < maxlead) {
            s++;
            n--;
            d->lead_skipped++;
        }
    }
    if (n <= 0)
        return;
    for (last = n - 1; last >= 0 && s[last] >= -SIL_THR && s[last] <= SIL_THR; last--)
        ;
    if (last < 0) {
        hold(d, s, n);
        return;
    }
    /* the held silence was inside the speech: all of it, or what the pause limit allows */
    flush_held(d, pause_room(d));
    d->pause_kept = 0;
    d->started = 1;
    emit(d, s, last + 1);
    if (last + 1 < n)
        hold(d, s + last + 1, n - last - 1);
}

static void mark(Ivd *d, unsigned int id)
{
    if (id & MARK_SILENCE) {
        /* an explicit silence is part of the utterance. The engine's own silence around
         * it is a pause inside the speech: it stays too, up to the pause limit in all */
        int keep = pause_room(d);

        d->pause_kept += keep;
        flush_held(d, keep);
        emit_zeros(d, (int)((long long)(id & 0xffff) * d->cfg[IVD_CFG_SAMPLE_RATE] / 1000));
    } else if (d->nheld > 0 || d->nhm > 0) {
        hold_mark(d, (int)id);
    } else {
        emit_mark(d, (int)id);
    }
}

static int stopped(Ivd *d)
{
    ivx_cancel(d->e);
    d->nheld = 0;
    d->nhm = 0;
    d->active = 0;
    return 1;
}

/* read what the engine can produce now; marks split the blocks where they fall */
static int pump(Ivd *d)
{
    IvxEvent ev;
    int k, off;
    unsigned long long start;

    for (;;) {
        if (d->stop)
            return stopped(d);
        k = ivx_read(d->e, d->blk, d->cfg[IVD_CFG_BLOCK]);
        if (k < 0)
            return k;
        start = d->pos;
        d->pos += (unsigned long long)k;
        off = 0;
        while (ivx_next_event(d->e, &ev) == 1) {
            if (ev.type == IVX_EV_MARK) {
                int at = ev.sample <= start ? 0 : (int)(ev.sample - start);

                if (at > k)
                    at = k;
                if (at > off) {
                    audio(d, d->blk + off, at - off);
                    off = at;
                }
                mark(d, ev.value);
            }
        }
        if (k > off)
            audio(d, d->blk + off, k - off);
        if (k == 0)
            break;
    }
    return d->stop ? stopped(d) : 0;
}

/* ---- the utterance --------------------------------------------------------- */

int ivd_begin(void *h, IvdCallback cb, void *user)
{
    Ivd *d = h;

    if (d == NULL || cb == NULL)
        return IVX_E_ARG;
    if (d->active)
        ivx_cancel(d->e);
    d->cb = cb;
    d->user = user;
    d->stop = 0;
    d->pause_kept = 0;
    d->active = 1;
    d->started = 0;
    d->lead_skipped = 0;
    d->nheld = 0;
    d->nhm = 0;
    return 0;
}

static int ready(Ivd *d)
{
    if (d == NULL)
        return IVX_E_ARG;
    if (!d->active)
        return d->stop ? 1 : IVX_E_ARG;
    return d->stop ? stopped(d) : 0;
}

int ivd_set(void *h, int param, int value)
{
    static const int map[IVD_NPARAMS] = {IVX_VOICE, IVX_FD, IVX_PITCH, IVX_RATE, IVX_FRAME_RATE};
    Ivd *d = h;
    int r = ready(d);

    if (r != 0)
        return r;
    if (param < 0 || param >= IVD_NPARAMS)
        return IVX_E_RANGE;
    if (param == IVD_SPEAKER && (value < 0 || value >= NSPEAKERS))
        return IVX_E_RANGE;
    return ivx_set(d->e, map[param], value);
}

int ivd_set_preset(void *h, int lang, int speaker)
{
    int r, v;

    if (lang < 0 || lang >= NLANGS || speaker < 0 || speaker >= NSPEAKERS)
        return IVX_E_RANGE;
    if ((r = ivd_set(h, IVD_SPEAKER, speaker)) != 0)
        return r;
    /* as the original engine: a value of 0 leaves the speaker's own setting */
    if ((v = ivd_preset(lang, speaker, IVD_PITCH)) > 0 && (r = ivd_set(h, IVD_PITCH, v)) != 0)
        return r;
    if ((v = ivd_preset(lang, speaker, IVD_INTONATION)) > 0 && (r = ivd_set(h, IVD_INTONATION, v)) != 0)
        return r;
    if ((v = ivd_preset(lang, speaker, IVD_ASPIRATION)) > 0 && (r = ivd_set(h, IVD_ASPIRATION, v)) != 0)
        return r;
    return 0;
}

int ivd_text(void *h, const char *utf8, int len)
{
    Ivd *d = h;
    unsigned char stack[512], *b = stack;
    int r = ready(d), n;

    if (r != 0)
        return r;
    if (utf8 == NULL)
        return IVX_E_ARG;
    if (len < 0)
        len = (int)strlen(utf8);
    if (len == 0)
        return 0;
    if (len + 1 > (int)sizeof stack && (b = malloc((size_t)len + 1)) == NULL)
        return IVX_E_NOMEM;
    n = to_cp1252(utf8, len, b);
    r = ivx_feed(d->e, (const char *)b, (size_t)n);
    if (b != stack)
        free(b);
    return r != 0 ? r : pump(d);
}

int ivd_phonetic(void *h, const char *sym, int len)
{
    Ivd *d = h;
    int r = ready(d);

    if (r != 0)
        return r;
    if (sym == NULL)
        return IVX_E_ARG;
    if (len < 0)
        len = (int)strlen(sym);
    r = ivx_feed_phonetic(d->e, sym, (size_t)len);
    return r != 0 ? r : pump(d);
}

int ivd_mark(void *h, int id)
{
    Ivd *d = h;
    int r = ready(d);

    if (r != 0)
        return r;
    if (id < 0 || ((unsigned int)id & MARK_SILENCE))
        return IVX_E_RANGE;
    return ivx_mark(d->e, (unsigned int)id);
}

int ivd_silence(void *h, int ms)
{
    Ivd *d = h;
    int r = ready(d);

    if (r != 0)
        return r;
    if (ms < 1 || ms > 60000)
        return IVX_E_RANGE;
    return ivx_mark(d->e, MARK_SILENCE | (unsigned int)ms);
}

int ivd_pump(void *h)
{
    Ivd *d = h;
    int r = ready(d);

    return r != 0 ? r : pump(d);
}

int ivd_end(void *h)
{
    Ivd *d = h;
    int r = ready(d), keep;

    if (r != 0)
        return r;
    if ((r = ivx_flush(d->e)) != 0 || (r = pump(d)) != 0) {
        if (r < 0) {
            ivx_cancel(d->e);
            d->active = 0;
        }
        return r;
    }
    /* the silence after the last sound: keep what the end pause allows (none if
     * nothing was heard at all), and deliver the marks that fell into it */
    keep = d->cfg[IVD_CFG_END_PAUSE_MS];
    if (keep < 0)
        keep = d->nheld;
    else
        keep = (int)((long long)keep * d->cfg[IVD_CFG_SAMPLE_RATE] / 1000);
    if (!d->started && d->cfg[IVD_CFG_TRIM_START])
        keep = 0;
    flush_held(d, keep);
    d->active = 0;
    return d->stop ? 1 : 0;
}

int ivd_speak(void *h, const char *utf8, IvdCallback cb, void *user)
{
    int r = ivd_begin(h, cb, user);

    if (r == 0)
        r = ivd_text(h, utf8, -1);
    if (r == 0)
        r = ivd_end(h);
    return r;
}

/* ---- dictionary ------------------------------------------------------------ */

int ivd_dict_add(void *h, const char *word, const char *replacement, int flags)
{
    Ivd *d = h;
    unsigned char w[400], rep[800];
    int wl, rl;

    if (d == NULL || word == NULL || replacement == NULL)
        return IVX_E_ARG;
    wl = (int)strlen(word);
    rl = (int)strlen(replacement);
    if (wl >= (int)sizeof w || rl >= (int)sizeof rep)
        return IVX_E_RANGE;
    to_cp1252(word, wl, w);
    if (flags & IVX_DICT_PHONETIC)
        memcpy(rep, replacement, (size_t)rl + 1);   /* phoneme names: raw bytes */
    else
        to_cp1252(replacement, rl, rep);
    return ivx_dict_add(d->e, (const char *)w, (const char *)rep, flags);
}

void ivd_dict_clear(void *h)
{
    Ivd *d = h;

    if (d != NULL)
        ivx_dict_clear(d->e);
}

/* s..end without blanks at either end, NUL-terminated */
static char *trim(char *s, char *end)
{
    while (s < end && (*s == ' ' || *s == '\t'))
        s++;
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
        end--;
    *end = 0;
    return s;
}

/* the format of ivxsay -d; lines that cannot be used are skipped */
int ivd_dict_load(void *h, const char *text, int size)
{
    char line[1024], *eq, *hash, *key, *rep, *close;
    const char *p = text, *end, *nl;
    int added = 0, flags, n;

    if (h == NULL || text == NULL || size < 0)
        return IVX_E_ARG;
    end = text + size;
    if (size >= 3 && memcmp(p, "\xef\xbb\xbf", 3) == 0)
        p += 3;
    while (p < end) {
        nl = memchr(p, '\n', (size_t)(end - p));
        n = (int)((nl != NULL ? nl : end) - p);
        if (n < (int)sizeof line) {
            memcpy(line, p, (size_t)n);
            line[n] = 0;
            eq = strchr(line, '=');
            hash = strchr(line, '#');
            if (eq != NULL && (hash == NULL || hash > eq)) {
                key = trim(line, eq);
                flags = IVX_DICT_TEXT;
                for (;; key++)
                    if (*key == '!')
                        flags |= IVX_DICT_MATCH_CASE;
                    else if (*key == '?')
                        flags |= IVX_DICT_FALLBACK;
                    else
                        break;
                rep = trim(eq + 1, eq + 1 + strlen(eq + 1));
                if (*rep == '/') {
                    close = strchr(rep + 1, '/');
                    if (close != NULL) {
                        *close = 0;
                        rep++;
                        flags |= IVX_DICT_PHONETIC;
                    } else {
                        rep = NULL;
                    }
                } else if ((hash = strchr(rep, '#')) != NULL) {
                    rep = trim(rep, hash);
                }
                if (rep != NULL && !((flags & IVX_DICT_FALLBACK) && (flags & IVX_DICT_PHONETIC)) &&
                    ivd_dict_add(h, key, rep, flags) == 0)
                    added++;
            }
        }
        if (nl == NULL)
            break;
        p = nl + 1;
    }
    return added;
}
