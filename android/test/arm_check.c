/*
 * arm_check.c - does the engine compute the same on another kind of processor?
 *
 * Speaks fixed texts with fixed settings through the driver and prints, for each,
 * the number of samples and a checksum of them. Run on a PC and on ARM, the lines
 * must be the same. The same file serves three engines: compile with -DENGINE_IVX,
 * -DENGINE_KG or -DENGINE_SBT. The same file is in all three repositories; edit it
 * in infovox-230-reborn.
 *
 *   arm_check [folder of the v2.2 language files] [folder of the v1.12 files]
 *   (Keynote Gold and SBTalker take no arguments)
 *
 * android/test/arm_check.sh builds it for this computer and, as a static Linux
 * program, for 64-bit and 32-bit ARM, runs the ARM builds in an emulator
 * (android/test/armrun.py) and compares the lines.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(ENGINE_IVX)
#  include "ivxdrv.h"
#elif defined(ENGINE_KG)
#  include "kgdrv.h"
#elif defined(ENGINE_SBT)
#  include "sbtdrv.h"
#else
#  error "define ENGINE_IVX, ENGINE_KG or ENGINE_SBT"
#endif

static unsigned int g_hash;
static long g_count, g_marks;

static int on_audio(void *user, const short *samples, int count, int mark)
{
    int i;

    (void)user;
    if (count == 0) {
        g_marks += mark + 1;
        g_hash = (g_hash ^ (unsigned int)(g_count & 0xff)) * 16777619u;
        return 0;
    }
    for (i = 0; i < count; i++) {
        unsigned int s = (unsigned int)samples[i] & 0xffffu;
        g_hash = (g_hash ^ (s & 0xff)) * 16777619u;
        g_hash = (g_hash ^ (s >> 8)) * 16777619u;
    }
    g_count += count;
    return 0;
}

static void reset(void)
{
    g_hash = 2166136261u;
    g_count = 0;
    g_marks = 0;
}

static const char TEXT[] =
    "Hello world, this is test number 12345. The quick brown fox jumps over the lazy dog! "
    "Is it 1998? Yes: 3.14, 50%, caf\xc3\xa9 and \xc3\xa5\xc3\xa4\xc3\xb6, and so on.";

#if defined(ENGINE_IVX)

static int g_failed;

/* one utterance from a fresh engine (a used one does not repeat itself to the sample) */
static void speak(const char *folder, const char *label, int lang, int speaker, int speed,
                  int pitch, int intonation, int aspiration, int mode, int pause)
{
    char path[512];
    void *h = ivd_open();
    int r;

    sprintf(path, "%s/%s.ivx", folder, ivd_language_file(lang));
    r = h ? ivd_load_file(h, path) : -99;
    if (r != 0) {
        printf("%s %s: cannot load %s (%d)\n", label, ivd_language_code(lang), path, r);
        g_failed = 1;
        if (h) ivd_close(h);
        return;
    }
    ivd_config(h, IVD_CFG_TRIM_START, 1);
    ivd_config(h, IVD_CFG_END_PAUSE_MS, 60);
    ivd_config(h, IVD_CFG_MAX_PAUSE_MS, pause);
    ivd_config(h, IVD_CFG_TEXT_MODE, mode);
    reset();
    r = ivd_begin(h, on_audio, NULL);
    ivd_set(h, IVD_SPEAKER, speaker);
    if (pitch >= 0) ivd_set(h, IVD_PITCH, pitch);
    if (intonation >= 0) ivd_set(h, IVD_INTONATION, intonation);
    if (aspiration >= 0) ivd_set(h, IVD_ASPIRATION, aspiration);
    ivd_set(h, IVD_SPEED, speed);
    if (r == 0) r = ivd_text(h, TEXT, -1);
    if (r == 0) r = ivd_mark(h, 7);
    if (r == 0) r = ivd_text(h, " Good bye.", -1);
    if (r == 0) r = ivd_silence(h, 120);
    if (r == 0) r = ivd_text(h, " The end.", -1);
    if (r == 0) r = ivd_end(h);
    ivd_close(h);
    printf("%s %s speaker %d speed %d pitch %d intonation %d aspiration %d mode %d pause %d: result %d, %ld samples, checksum %08x, marks %ld\n",
           label, ivd_language_code(lang), speaker, speed, pitch, intonation, aspiration, mode, pause,
           r, g_count, g_hash, g_marks);
}

static int run_all(const char *dir22, const char *dir112)
{
    int lang, speaker;

    for (lang = 0; lang < ivd_num_languages(); lang++) {
        for (speaker = 0; speaker < ivd_num_speakers(); speaker++)
            speak(dir22, "2.2", lang, speaker, 100, -1, -1, -1, 8, -1);
        speak(dir22, "2.2", lang, 0, 300, 70, 10, 40, 8, 150);
        speak(dir22, "2.2", lang, 1, 60, 30, 90, 95, 4, -1);
        speak(dir22, "2.2", lang, 3, 1000, 100, 0, 0, 1, -1);
        speak(dir112, "1.12", lang, 0, 100, -1, -1, -1, 8, -1);
        speak(dir112, "1.12", lang, 4, 180, 50, 50, 20, 8, 80);
    }
    return g_failed;
}

#elif defined(ENGINE_SBT)

/* one utterance from a fresh engine: the driver's text, a mark, a silence, a lone letter */
static void speak(int speed, int pitch, int volume, int tone, int tempo, int out_rate, int raw)
{
    void *h = sbtd_open();
    int r;

    sbtd_config(h, SBTD_CFG_TRIM_START, 1);
    sbtd_config(h, SBTD_CFG_END_PAUSE_MS, 60);
    sbtd_config(h, SBTD_CFG_RAW_COMMANDS, raw);
    sbtd_config(h, SBTD_CFG_SAMPLE_RATE, out_rate);
    sbtd_config(h, SBTD_CFG_LETTERS, 1);
    sbtd_set(h, SBTD_SPEED, speed);
    sbtd_set(h, SBTD_PITCH, pitch);
    sbtd_set(h, SBTD_VOLUME, volume);
    sbtd_set(h, SBTD_TONE, tone);
    sbtd_set(h, SBTD_TEMPO, tempo);
    sbtd_set_volume(h, 80);
    reset();
    r = sbtd_begin(h, on_audio, NULL);
    if (r == 0) r = sbtd_text(h, TEXT, -1);
    if (r == 0) r = sbtd_mark(h, 7);
    if (r == 0) r = sbtd_text(h, " Good bye.", -1);
    if (r == 0) r = sbtd_silence(h, 120);
    if (r == 0) r = sbtd_text(h, " <<P9>>The <<~EY>> end.", -1);
    if (r == 0) r = sbtd_end(h);
    if (r == 0) r = sbtd_speak(h, "q", on_audio, NULL);
    if (r == 0) r = sbtd_speak(h, "cap Z", on_audio, NULL);
    sbtd_close(h);
    printf("%s speed %d pitch %d volume %d tone %d tempo %d rate %d raw %d: result %d, %ld samples, checksum %08x, marks %ld\n",
           sbtd_language_code(0), speed, pitch, volume, tone, tempo, out_rate, raw, r, g_count, g_hash, g_marks);
}

static int run_all(const char *unused1, const char *unused2)
{
    int step;

    (void)unused1; (void)unused2;
    speak(5, 5, 5, 0, 100, 0, 0);
    speak(5, 5, 5, 0, 100, 0, 1);
    speak(5, 5, 5, 1, 100, 0, 0);
    for (step = 0; step <= 9; step += 3)
        speak(step, 9 - step, 2 + step / 2, step & 1, 100, 0, 1);
    speak(5, 5, 5, 0, 25, 0, 0);
    speak(5, 5, 5, 0, 60, 0, 0);
    speak(5, 5, 5, 0, 175, 0, 0);
    speak(5, 5, 5, 0, 300, 0, 0);
    speak(9, 2, 5, 0, 600, 0, 0);
    speak(0, 8, 7, 1, 410, 0, 1);
    speak(5, 5, 5, 0, 100, 22050, 0);
    speak(3, 6, 5, 1, 250, 16000, 1);
    speak(7, 4, 5, 0, 80, 44100, 0);
    return 0;
}

#else /* ENGINE_KG */

static void speak(int lang, int speed, int pitch, int inflection, int head, int excitation,
                  int unvoiced, int spell, int flags, int pause)
{
    void *h = kgd_open();
    int r;

    kgd_config(h, KGD_CFG_TRIM_START, 1);
    kgd_config(h, KGD_CFG_END_PAUSE_MS, 60);
    kgd_config(h, KGD_CFG_MAX_PAUSE_MS, pause);
    kgd_config(h, KGD_CFG_GROUP_NUMBERS, flags & 1);
    kgd_config(h, KGD_CFG_RAW_COMMANDS, 0);
    kgd_config(h, KGD_CFG_JOIN, 0);
    kgd_set(h, KGD_LANGUAGE, lang);
    kgd_set(h, KGD_SPEED, speed);
    kgd_set(h, KGD_PITCH, pitch);
    kgd_set(h, KGD_INFLECTION, inflection);
    kgd_set(h, KGD_HEAD, head);
    kgd_set(h, KGD_EXCITATION, excitation);
    kgd_set(h, KGD_UNVOICED, unvoiced);
    kgd_set(h, KGD_SPELL, spell);
    kgd_set(h, KGD_ABBREV, (flags >> 1) & 1);
    kgd_set(h, KGD_PHRASE, (flags >> 2) & 1);
    reset();
    r = kgd_begin(h, on_audio, NULL);
    if (r == 0) r = kgd_text(h, TEXT, -1);
    if (r == 0) r = kgd_mark(h, 7);
    if (r == 0) r = kgd_text(h, " Good bye.", -1);
    if (r == 0) r = kgd_silence(h, 120);
    if (r == 0) r = kgd_text(h, " Dr. Smith lives on Main St. [r200] The end.", -1);
    if (r == 0) r = kgd_end(h);
    kgd_close(h);
    printf("%s speed %d pitch %d inflection %d head %d excitation %d unvoiced %d spell %d flags %d pause %d: result %d, %ld samples, checksum %08x, marks %ld\n",
           kgd_language_code(lang), speed, pitch, inflection, head, excitation, unvoiced, spell, flags, pause,
           r, g_count, g_hash, g_marks);
}

static int run_all(const char *unused1, const char *unused2)
{
    int lang, e;

    (void)unused1; (void)unused2;
    for (lang = 0; lang < kgd_num_languages(); lang++) {
        speak(lang, 100, 80, 0, 1, 3, 0, 0, 6, -1);
        speak(lang, 364, 200, 150, 2, 5, 20, 0, 7, 120);
        speak(lang, 37, 43, -100, 3, 1, -70, 0, 0, -1);
        speak(lang, 150, 600, 60, 1, 7, -20, 1, 6, -1);
        for (e = 1; e <= 7; e++)
            speak(lang, 120, 100, 30, 1 + e % 3, e, 5, 0, 6, 60);
    }
    return 0;
}

#endif

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    return run_all(argc > 1 ? argv[1] : "ivx22", argc > 2 ? argv[2] : "bin");
}
