/* drv_test: checks of the streaming driver (driver/ivxdrv.h) against the library it
 * drives. usage: drv_test LANGDIR [LANGDIR...]   (folders holding the .ivx files) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "infovox230.h"
#include "ivxdrv.h"

static long checks, failures;

#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct {
    short *s;
    int n, cap;
    int mark[256], markat[256], nmarks;
    int stop_after;        /* stop once this many samples have arrived (0 = never) */
    int calls, maxblock;
    clock_t first;         /* clock() at the first audio */
} Cap;

static void cap_reset(Cap *c)
{
    c->n = 0;
    c->nmarks = 0;
    c->stop_after = 0;
    c->calls = 0;
    c->maxblock = 0;
    c->first = 0;
}

static int on_audio(void *user, const short *s, int count, int mark)
{
    Cap *c = user;

    c->calls++;
    if (count == 0) {
        if (c->nmarks < 256) {
            c->mark[c->nmarks] = mark;
            c->markat[c->nmarks] = c->n;
            c->nmarks++;
        }
        return 0;
    }
    if (c->n == 0)
        c->first = clock();
    if (count > c->maxblock)
        c->maxblock = count;
    if (c->n + count > c->cap) {
        c->cap = (c->n + count) * 2;
        c->s = realloc(c->s, (size_t)c->cap * sizeof(short));
        if (c->s == NULL)
            exit(2);
    }
    memcpy(c->s + c->n, s, (size_t)count * sizeof(short));
    c->n += count;
    return c->stop_after > 0 && c->n >= c->stop_after;
}

static void path_of(char *buf, size_t n, const char *dir, const char *file)
{
    snprintf(buf, n, "%s/%s.ivx", dir, file);
}

/* the library alone: text pieces with a mark before each piece after the first */
static void direct(const char *path, const char **piece, int npieces, int marks, Cap *c)
{
    int err = 0, k, n;
    short blk[441];
    IvxEvent ev;
    IvxEngine *e = ivx_create(&err);

    cap_reset(c);
    if (e == NULL || ivx_load_language(e, path) != 0) {
        CHECK(0, "cannot load %s", path);
        ivx_destroy(e);
        return;
    }
    for (k = 0; k < npieces; k++) {
        if (marks && k > 0)
            ivx_mark(e, (uint32_t)k);
        ivx_feed(e, piece[k], strlen(piece[k]));
    }
    ivx_flush(e);
    while ((n = ivx_read(e, blk, 441)) > 0) {
        on_audio(c, blk, n, -1);
        while (ivx_next_event(e, &ev) == 1)
            if (ev.type == IVX_EV_MARK && c->nmarks < 256) {
                c->mark[c->nmarks] = (int)ev.value;
                c->markat[c->nmarks++] = (int)ev.sample;
            }
    }
    while (ivx_next_event(e, &ev) == 1)
        if (ev.type == IVX_EV_MARK && c->nmarks < 256) {
            c->mark[c->nmarks] = (int)ev.value;
            c->markat[c->nmarks++] = (int)ev.sample;
        }
    ivx_destroy(e);
}

static void *open_raw(const char *path)
{
    void *h = ivd_open();

    CHECK(h != NULL, "ivd_open");
    CHECK(ivd_load_file(h, path) == 0, "ivd_load_file %s", path);
    CHECK(ivd_config(h, IVD_CFG_TRIM_START, 0) == 0, "config trim");
    CHECK(ivd_config(h, IVD_CFG_END_PAUSE_MS, -1) == 0, "config end pause");
    return h;
}

static int same(const Cap *a, const Cap *b)
{
    return a->n == b->n && (a->n == 0 || memcmp(a->s, b->s, (size_t)a->n * sizeof(short)) == 0);
}

static int quiet(short v) { return v >= -24 && v <= 24; }

static const char *const sample_text[12] = {
    "The quick brown fox jumps over the lazy dog. Is it 5 o'clock yet?",
    "The quick brown fox jumps over the lazy dog. Is it 5 o'clock yet?",
    "Den hurtige brune raev hopper over den dovne hund. Er klokken 5?",
    "De snelle bruine vos springt over de luie hond. Is het 5 uur?",
    "Nopea ruskea kettu hyppii laiskan koiran yli. Onko kello 5?",
    "Le renard brun rapide saute par-dessus le chien paresseux. Est-il 5 heures?",
    "Der schnelle braune Fuchs springt ueber den faulen Hund. Ist es 5 Uhr?",
    "Hinn fljoti brunn refur stekkur yfir lata hundinn. Er klukkan 5?",
    "La rapida volpe marrone salta sopra il cane pigro. Sono le 5?",
    "Den raske brune reven hopper over den late hunden. Er klokken 5?",
    "El rapido zorro marron salta sobre el perro perezoso. Son las 5?",
    "Den snabba bruna raven hoppar over den lata hunden. Ar klockan 5?"
};

static void test_dir(const char *dir)
{
    char path[1024];
    Cap a = {0}, b = {0};
    int l, k, r, lead, last, trail, keep;
    void *h;

    printf("language folder %s\n", dir);

    /* 1. every language: the driver with trimming off is the library, sample for sample;
     *    with the default trimming it is the same audio without the silent ends */
    for (l = 0; l < ivd_num_languages(); l++) {
        const char *one[1];

        one[0] = sample_text[l];
        path_of(path, sizeof path, dir, ivd_language_file(l));
        direct(path, one, 1, 0, &a);
        CHECK(a.n > 20000, "%s: direct output %d samples", ivd_language_file(l), a.n);

        h = open_raw(path);
        cap_reset(&b);
        r = ivd_speak(h, sample_text[l], on_audio, &b);
        CHECK(r == 0, "%s: ivd_speak %d", ivd_language_file(l), r);
        CHECK(same(&a, &b), "%s: raw driver output differs (%d vs %d samples)",
              ivd_language_file(l), a.n, b.n);
        CHECK(b.maxblock <= 441, "block size %d", b.maxblock);
        ivd_close(h);

        h = ivd_open();
        CHECK(ivd_load_file(h, path) == 0, "load");
        cap_reset(&b);
        r = ivd_speak(h, sample_text[l], on_audio, &b);
        CHECK(r == 0, "%s: ivd_speak (trimmed) %d", ivd_language_file(l), r);
        for (lead = 0; lead < a.n && quiet(a.s[lead]); lead++)
            ;
        for (last = a.n - 1; last >= 0 && quiet(a.s[last]); last--)
            ;
        trail = a.n - 1 - last;
        keep = trail < 22050 * 60 / 1000 ? trail : 22050 * 60 / 1000;
        CHECK(b.n == last + 1 - lead + keep, "%s: trimmed length %d, expected %d (lead %d, trail %d)",
              ivd_language_file(l), b.n, last + 1 - lead + keep, lead, trail);
        CHECK(b.n <= a.n && b.n > 0 && memcmp(b.s, a.s + lead, (size_t)b.n * sizeof(short)) == 0,
              "%s: trimmed audio is not the middle of the raw audio", ivd_language_file(l));
        CHECK(b.n > 0 && !quiet(b.s[0]), "%s: first sample is silent", ivd_language_file(l));
        if (l == 0)
            printf("  %s: %d samples raw, %d ms trimmed at the start, %d ms at the end\n",
                   ivd_language_file(l), a.n, lead * 1000 / 22050, (trail - keep) * 1000 / 22050);

        /* every stock voice of this language speaks */
        for (k = 0; k < ivd_num_speakers(); k++) {
            cap_reset(&b);
            CHECK(ivd_begin(h, on_audio, &b) == 0, "begin");
            CHECK(ivd_set_preset(h, l, k) == 0, "preset %d %d", l, k);
            CHECK(ivd_text(h, "Hello 1 2 3.", -1) == 0, "text");
            CHECK(ivd_end(h) == 0, "end");
            CHECK(b.n > 4000, "%s %s: %d samples", ivd_language_file(l), ivd_speaker_name(k), b.n);
        }
        ivd_close(h);
    }
}

static void test_features(const char *dir)
{
    static const char *words[] = {"One potato, ", "two potatoes, ", "three potatoes, ", "four. ", "And that is all."};
    static const char *two[] = {"Hello there. ", "How are you today?"};
    char path[1024], joined[512];
    Cap a = {0}, b = {0}, c = {0};
    int k, r, n100;
    void *h;
    clock_t t0;

    path_of(path, sizeof path, dir, "amrules");

    /* marks: same audio, same order, same positions as the library reports */
    direct(path, words, 5, 1, &a);
    h = open_raw(path);
    cap_reset(&b);
    CHECK(ivd_begin(h, on_audio, &b) == 0, "begin");
    for (k = 0; k < 5; k++) {
        if (k > 0)
            CHECK(ivd_mark(h, k) == 0, "mark");
        CHECK(ivd_text(h, words[k], -1) == 0, "text");
    }
    CHECK(ivd_end(h) == 0, "end");
    CHECK(same(&a, &b), "marks: audio differs (%d vs %d)", a.n, b.n);
    CHECK(a.nmarks == 4 && b.nmarks == 4, "marks: %d and %d of 4", a.nmarks, b.nmarks);
    for (k = 0; k < 4 && k < a.nmarks && k < b.nmarks; k++)
        CHECK(a.mark[k] == b.mark[k] && a.markat[k] == b.markat[k] && b.mark[k] == k + 1,
              "mark %d: id %d at %d, library id %d at %d", k, b.mark[k], b.markat[k], a.mark[k], a.markat[k]);
    for (k = 1; k < b.nmarks; k++)
        CHECK(b.markat[k] > b.markat[k - 1], "mark %d is not after mark %d", k, k - 1);
    ivd_close(h);

    /* marks with trimming on: still all there, in order, inside the audio */
    h = ivd_open();
    ivd_load_file(h, path);
    cap_reset(&c);
    ivd_begin(h, on_audio, &c);
    ivd_mark(h, 100);
    for (k = 0; k < 5; k++) {
        ivd_text(h, words[k], -1);
        ivd_mark(h, 101 + k);
    }
    CHECK(ivd_end(h) == 0, "end");
    CHECK(c.nmarks == 6, "trimmed marks: %d of 6", c.nmarks);
    for (k = 0; k < c.nmarks; k++)
        CHECK(c.mark[k] == 100 + k && c.markat[k] <= c.n && (k == 0 || c.markat[k] >= c.markat[k - 1]),
              "trimmed mark %d: id %d at %d of %d", k, c.mark[k], c.markat[k], c.n);
    CHECK(c.nmarks > 0 && c.markat[0] == 0, "the first mark comes before any audio");
    ivd_close(h);

    /* text in pieces is the same as text in one piece */
    snprintf(joined, sizeof joined, "%s%s", two[0], two[1]);
    {
        const char *one[1];

        one[0] = joined;
        direct(path, one, 1, 0, &a);
    }
    h = open_raw(path);
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    CHECK(ivd_text(h, two[0], -1) == 0, "piece 1");
    k = b.n;
    CHECK(k > 0, "the first sentence is spoken before the second arrives");
    CHECK(ivd_text(h, two[1], -1) == 0, "piece 2");
    CHECK(ivd_end(h) == 0, "end");
    CHECK(same(&a, &b), "pieces: audio differs (%d vs %d)", a.n, b.n);

    /* a larger block size gives the same audio */
    cap_reset(&c);
    CHECK(ivd_config(h, IVD_CFG_BLOCK, 4096) == 0, "block config");
    ivd_close(h);
    h = open_raw(path);
    CHECK(ivd_config(h, IVD_CFG_BLOCK, 4096) == 0, "block config");
    CHECK(ivd_speak(h, joined, on_audio, &c) == 0, "speak");
    CHECK(same(&a, &c), "block 4096: audio differs (%d vs %d)", a.n, c.n);
    CHECK(c.maxblock > 441 && c.maxblock <= 4096, "block 4096: largest block %d", c.maxblock);
    ivd_close(h);

    /* an explicit silence: exactly that many zero samples at the mark's place */
    direct(path, two, 2, 1, &a);
    h = open_raw(path);
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    ivd_text(h, two[0], -1);
    CHECK(ivd_silence(h, 200) == 0, "silence");
    ivd_text(h, two[1], -1);
    CHECK(ivd_end(h) == 0, "end");
    CHECK(a.nmarks == 1, "library mark");
    CHECK(b.n == a.n + 4410, "silence: %d samples, expected %d", b.n, a.n + 4410);
    if (b.n == a.n + 4410 && a.nmarks == 1) {
        int at = a.markat[0], zeros = 1;

        for (k = 0; k < 4410; k++)
            if (b.s[at + k] != 0)
                zeros = 0;
        CHECK(zeros, "silence: not zeros");
        CHECK(memcmp(a.s, b.s, (size_t)at * 2) == 0 &&
              memcmp(a.s + at, b.s + at + 4410, (size_t)(a.n - at) * 2) == 0, "silence: audio around it differs");
    }
    CHECK(b.nmarks == 0, "the silence is not reported as a mark");
    ivd_close(h);

    /* volume */
    {
        const char *one[1];

        one[0] = joined;
        direct(path, one, 1, 0, &a);
    }
    h = open_raw(path);
    ivd_set_volume(h, 50);
    cap_reset(&b);
    CHECK(ivd_speak(h, joined, on_audio, &b) == 0, "speak");
    CHECK(a.n == b.n, "volume: length");
    for (k = 0, r = 1; k < a.n && k < b.n; k++)
        if (b.s[k] != (short)(a.s[k] * 50 / 100))
            r = 0;
    CHECK(r, "volume 50: samples are not halved");
    ivd_set_volume(h, 100);
    ivd_close(h);

    /* stop from the callback, then speak again */
    h = ivd_open();
    ivd_load_file(h, path);
    cap_reset(&b);
    b.stop_after = 3000;
    ivd_begin(h, on_audio, &b);
    r = ivd_text(h, "This sentence is cut short. And this one is never heard at all.", -1);
    CHECK(r == 1, "stop: ivd_text returned %d", r);
    CHECK(b.n >= 3000 && b.n < 3000 + 441, "stop: %d samples arrived", b.n);
    k = b.n;
    CHECK(ivd_text(h, "More.", -1) == 1, "stopped: text");
    CHECK(ivd_mark(h, 5) == 1, "stopped: mark");
    CHECK(ivd_end(h) == 1, "stopped: end");
    CHECK(b.n == k, "nothing arrives after the stop");
    cap_reset(&b);
    CHECK(ivd_speak(h, "Back again.", on_audio, &b) == 0, "speak after stop");
    CHECK(b.n > 8000, "speak after stop: %d samples", b.n);
    /* ivd_abort before the utterance ends */
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    ivd_abort(h);
    CHECK(ivd_text(h, "Never heard.", -1) == 1, "abort: text");
    CHECK(ivd_end(h) == 1, "abort: end");
    CHECK(b.n == 0, "abort: %d samples", b.n);
    cap_reset(&b);
    CHECK(ivd_speak(h, "Back again.", on_audio, &b) == 0 && b.n > 8000, "speak after abort");

    /* settings */
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    CHECK(ivd_set(h, IVD_SPEED, 100) == 0, "speed 100");
    ivd_text(h, "The quick brown fox jumps over the lazy dog.", -1);
    ivd_end(h);
    n100 = b.n;
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    CHECK(ivd_set(h, IVD_SPEED, 200) == 0, "speed 200");
    ivd_text(h, "The quick brown fox jumps over the lazy dog.", -1);
    ivd_end(h);
    CHECK(b.n * 100 > n100 * 40 && b.n * 100 < n100 * 60, "speed 200: %d samples against %d", b.n, n100);
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    CHECK(ivd_set(h, IVD_SPEED, 50) == 0, "speed 50");
    ivd_text(h, "The quick brown fox jumps over the lazy dog.", -1);
    ivd_end(h);
    CHECK(b.n * 100 > n100 * 180 && b.n * 100 < n100 * 220, "speed 50: %d samples against %d", b.n, n100);
    ivd_begin(h, on_audio, &b);
    CHECK(ivd_set(h, IVD_SPEED, 1) == IVX_E_RANGE, "speed range");
    CHECK(ivd_set(h, IVD_SPEAKER, 5) == IVX_E_RANGE, "speaker range");
    CHECK(ivd_set(h, IVD_PITCH, 101) == IVX_E_RANGE, "pitch range");
    CHECK(ivd_set(h, 99, 1) == IVX_E_RANGE, "param range");
    CHECK(ivd_config(h, IVD_CFG_BLOCK, 441) == IVX_E_BUSY, "config while speaking");
    CHECK(ivd_set(h, IVD_SPEED, 100) == 0, "speed back");
    ivd_end(h);

    /* an empty utterance, and one with only blanks */
    cap_reset(&b);
    CHECK(ivd_begin(h, on_audio, &b) == 0 && ivd_end(h) == 0 && b.n == 0, "empty utterance");
    cap_reset(&b);
    CHECK(ivd_speak(h, "   ", on_audio, &b) == 0, "blank utterance");
    CHECK(b.n == 0, "blank utterance: %d samples", b.n);

    /* text outside ASCII, and bytes that are not UTF-8 */
    cap_reset(&b);
    CHECK(ivd_speak(h, "Caf\xc3\xa9 na\xc3\xafve \xe2\x80\x9cquoted\xe2\x80\x9d \xe2\x80\x93 \xe2\x80\xa6 "
                       "\xc5\x9d \xe6\x97\xa5\xe6\x9c\xac \xf0\x9f\x98\x80 \xff\xfe \xc3 end.", on_audio, &b) == 0,
          "speak UTF-8");
    CHECK(b.n > 8000, "UTF-8 text: %d samples", b.n);

    /* sample rate */
    CHECK(ivd_config(h, IVD_CFG_SAMPLE_RATE, 11025) == 0 && ivd_sample_rate(h) == 11025, "11025 Hz");
    cap_reset(&b);
    ivd_speak(h, "The quick brown fox jumps over the lazy dog.", on_audio, &b);
    CHECK(b.n * 100 > n100 * 40 && b.n * 100 < n100 * 60, "11025 Hz: %d samples against %d", b.n, n100);
    CHECK(ivd_config(h, IVD_CFG_SAMPLE_RATE, 22050) == 0, "22050 Hz");

    /* spell mode: every character by name, so much longer */
    CHECK(ivd_config(h, IVD_CFG_TEXT_MODE, 1) == 0, "spell mode");
    cap_reset(&b);
    ivd_speak(h, "fox", on_audio, &b);
    k = b.n;
    CHECK(ivd_config(h, IVD_CFG_TEXT_MODE, 8) == 0, "sentence mode");
    cap_reset(&b);
    ivd_speak(h, "fox", on_audio, &b);
    CHECK(k > b.n * 3 / 2, "spell mode: %d samples, a word %d", k, b.n);

    /* dictionary */
    {
        static const char dict[] =
            "\xef\xbb\xbf# test dictionary\r\n"
            "zqx = banana\r\n"
            "!Abc = alphabet   # exact case\r\n"
            "broken line\r\n"
            "?xyzzy = magic\r\n"
            "bad = /unterminated\r\n";
        int n1, n2;

        cap_reset(&b);
        ivd_speak(h, "zqx", on_audio, &b);
        n1 = b.n;
        CHECK(ivd_dict_load(h, dict, (int)sizeof dict - 1) == 3, "dictionary entries");
        cap_reset(&b);
        ivd_speak(h, "zqx", on_audio, &b);
        n2 = b.n;
        cap_reset(&c);
        ivd_speak(h, "banana", on_audio, &c);
        /* (a reused engine does not repeat itself to the sample, so lengths are compared
         * with a margin) */
        CHECK(abs(n2 - n1) > 1000, "dictionary: no effect (%d and %d samples)", n1, n2);
        CHECK(abs(n2 - c.n) < 300, "dictionary: %d samples, the replacement alone %d", n2, c.n);
        ivd_dict_clear(h);
        cap_reset(&b);
        ivd_speak(h, "zqx", on_audio, &b);
        CHECK(abs(b.n - n1) < 300, "dictionary cleared: %d samples, before %d", b.n, n1);
    }

    /* phonetic input does not fail */
    cap_reset(&b);
    ivd_begin(h, on_audio, &b);
    r = ivd_phonetic(h, "h@l'o:", -1);
    CHECK(r == 0, "phonetic %d", r);
    CHECK(ivd_end(h) == 0, "end");

    /* response time: a long text, time until the first audio arrives */
    {
        static char big[20000];
        int len = 0;

        while (len < 18000)
            len += snprintf(big + len, sizeof big - (size_t)len, "This is sentence number %d of a long text. ", len);
        cap_reset(&b);
        b.stop_after = 22050;
        t0 = clock();
        ivd_begin(h, on_audio, &b);
        r = ivd_text(h, big, -1);
        CHECK(r == 1, "long text stopped: %d", r);
        printf("  long text (%d characters): first audio after %.2f ms\n", len,
               (double)(b.first - t0) * 1000.0 / CLOCKS_PER_SEC);
        CHECK((double)(b.first - t0) / CLOCKS_PER_SEC < 0.2, "first audio is slow");
    }
    ivd_close(h);

    CHECK(ivd_version() == IVD_VERSION, "version");
    CHECK(ivd_num_languages() == 12 && ivd_num_speakers() == 5, "counts");
    CHECK(ivd_preset(0, 1, IVD_PITCH) == 73 && ivd_preset(3, 1, IVD_PITCH) == 75 &&
          ivd_preset(4, 0, IVD_INTONATION) == 25 && ivd_preset(0, 3, IVD_ASPIRATION) == 15, "presets");
    CHECK(ivd_language_lcid(11) == 0x41d && strcmp(ivd_language_code(1), "en-GB") == 0, "language table");
    free(a.s);
    free(b.s);
    free(c.s);
}

/* the longest run of silent samples between the first and the last sound, and the
 * number of samples that are not silent */
static void pauses(const Cap *c, int *longest, int *loud)
{
    int i, run = 0, seen = 0;

    *longest = 0;
    *loud = 0;
    for (i = 0; i < c->n; i++) {
        if (quiet(c->s[i])) {
            run++;
        } else {
            if (seen && run > *longest)
                *longest = run;
            run = 0;
            seen = 1;
            (*loud)++;
        }
    }
}

/* three sentences with a mark before each, on a fresh engine (a used engine does not
 * repeat itself to the sample), with the given pause limit */
static int say3(const char *path, int limit, Cap *c)
{
    void *h = open_raw(path);
    int ok;

    cap_reset(c);
    ok = ivd_config(h, IVD_CFG_MAX_PAUSE_MS, limit) == 0 && ivd_begin(h, on_audio, c) == 0 &&
         ivd_mark(h, 1) == 0 && ivd_text(h, "Hello there. ", -1) == 0 &&
         ivd_mark(h, 2) == 0 && ivd_text(h, "How are you today? ", -1) == 0 &&
         ivd_mark(h, 3) == 0 && ivd_text(h, "I am fine.", -1) == 0 && ivd_end(h) == 0;
    ivd_close(h);
    return ok;
}

/* two sentences with a silence of 500 ms asked for between them, on a fresh engine */
static int say_gap(const char *path, int limit, Cap *c)
{
    void *h = open_raw(path);
    int ok;

    cap_reset(c);
    ok = ivd_config(h, IVD_CFG_MAX_PAUSE_MS, limit) == 0 && ivd_begin(h, on_audio, c) == 0 &&
         ivd_text(h, "Hello there. ", -1) == 0 && ivd_mark(h, 1) == 0 && ivd_silence(h, 500) == 0 &&
         ivd_mark(h, 2) == 0 && ivd_text(h, "I am fine.", -1) == 0 && ivd_end(h) == 0;
    ivd_close(h);
    return ok;
}

/* the limit on the pauses inside the speech */
static void test_pause_limit(const char *dir)
{
    char path[600];
    Cap a = {0}, b = {0}, c = {0};
    int la, lb, na, nb, limit = 200 * 22050 / 1000, k;
    void *h;

    path_of(path, sizeof path, dir, "amrules");
    CHECK(say3(path, -1, &a), "pause limit: reference");
    pauses(&a, &la, &na);
    CHECK(la > 2 * limit, "pause limit: the engine's own sentence pause is %d samples", la);

    CHECK(say3(path, 200, &b), "pause limit: limited");
    pauses(&b, &lb, &nb);
    CHECK(lb <= limit + 441 && lb >= limit, "pause limit: longest pause %d samples, limit %d", lb, limit);
    CHECK(nb == na, "pause limit: sound was lost (%d of %d samples)", nb, na);
    CHECK(b.n < a.n, "pause limit: nothing was cut (%d, %d)", b.n, a.n);
    CHECK(b.nmarks == 3 && a.nmarks == 3, "pause limit: marks %d and %d of 3", b.nmarks, a.nmarks);
    for (k = 0; k < 3 && k < b.nmarks; k++)
        CHECK(b.mark[k] == k + 1 && b.markat[k] <= a.markat[k] && (k == 0 || b.markat[k] > b.markat[k - 1]),
              "pause limit: mark %d at %d (was at %d)", k + 1, b.markat[k], a.markat[k]);
    printf("  pause limit 200 ms: sentence pause %d ms cut to %d ms, %d ms of audio instead of %d ms\n",
           la * 1000 / 22050, lb * 1000 / 22050, (int)((long long)b.n * 1000 / 22050),
           (int)((long long)a.n * 1000 / 22050));

    /* a limit above every pause changes nothing */
    CHECK(say3(path, 60000, &c), "pause limit: high limit");
    CHECK(same(&a, &c), "pause limit: a high limit changed the audio (%d, %d)", c.n, a.n);
    h = open_raw(path);
    CHECK(ivd_config(h, IVD_CFG_MAX_PAUSE_MS, -2) != 0, "pause limit: -2 accepted");
    ivd_close(h);

    /* a silence that was asked for comes on top of the engine's own pause, and the limit
     * holds for the engine's part: 200 ms + 500 ms instead of about 900 ms + 500 ms */
    CHECK(say_gap(path, -1, &a), "pause limit: silence, reference");
    pauses(&a, &la, &na);
    CHECK(say_gap(path, 200, &b), "pause limit: silence, limited");
    pauses(&b, &lb, &nb);
    k = 700 * 22050 / 1000;
    CHECK(la > k + limit, "pause limit: own pause and silence are %d samples", la);
    CHECK(lb >= k && lb <= k + 441, "pause limit: pause with a silence of 500 ms is %d samples, wanted %d", lb, k);
    CHECK(nb == na, "pause limit: sound was lost around a silence (%d of %d samples)", nb, na);
    CHECK(a.nmarks == 2 && b.nmarks == 2 && b.mark[0] == 1 && b.mark[1] == 2 && b.markat[1] - b.markat[0] >= 500 * 22050 / 1000,
          "pause limit: marks around a silence (%d marks)", b.nmarks);
    printf("  pause limit 200 ms with a silence of 500 ms: %d ms instead of %d ms\n", lb * 1000 / 22050, la * 1000 / 22050);
    free(a.s);
    free(b.s);
    free(c.s);
}

int main(int argc, char **argv)
{
    int k;

    if (argc < 2) {
        fprintf(stderr, "usage: drv_test LANGDIR [LANGDIR...]\n");
        return 2;
    }
    for (k = 1; k < argc; k++)
        test_dir(argv[k]);
    test_features(argv[1]);
    test_pause_limit(argv[1]);
    printf("drv_test: %ld checks, %ld failures\n", checks, failures);
    return failures != 0;
}
