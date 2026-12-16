/* ivxdrv: a small streaming driver on top of the infovox230 library.
 *
 * One interface for every front end (SAPI 5, NVDA, Android): text and settings go in
 * piece by piece, audio and marks come back through one callback, in stream order, as
 * soon as the engine has them. On top of the library this adds:
 *   - a stop flag that any thread may set (ivd_abort) and that the callback may raise;
 *   - marks delivered between audio blocks exactly where they fall;
 *   - explicit silences in the stream;
 *   - volume, trimming of the silence the engine puts before an utterance, and a limit
 *     on the silence it leaves after the last word (both for a fast response);
 *   - the voice settings under the names of the original Infovox control panel, the
 *     stock voice table (12 languages x 5 speakers) and a dictionary file loader.
 *
 * All functions use the C calling convention and only int, pointer and char types, so
 * the same Python ctypes or JNI code works with 32-bit and 64-bit builds.
 *
 * Threading: one thread at a time per handle, except ivd_abort and ivd_set_volume,
 * which are safe from any thread. Separate handles are independent.
 */
#ifndef IVXDRV_H
#define IVXDRV_H

#if defined(IVD_STATIC)
#  define IVD_API
#elif defined(_WIN32)
#  ifdef IVD_BUILD
#    define IVD_API __declspec(dllexport)
#  else
#    define IVD_API __declspec(dllimport)
#  endif
#else
#  define IVD_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define IVD_VERSION 0x0100

/* Receives 16-bit signed mono samples (count > 0, mark = -1) or a mark (count = 0,
 * mark = the id given to ivd_mark), in stream order. Return nonzero to stop speaking. */
typedef int (*IvdCallback)(void *user, const short *samples, int count, int mark);

/* voice settings (ivd_set), named as in the original Infovox voice dialog */
enum {
    IVD_SPEAKER,      /* 0..4: Male, Female, Giant, Child, Zombie ("FormantNo"). Setting it
                         loads that speaker's own pitch, intonation and aspiration. */
    IVD_PITCH,        /* 0..100, 50 = the speaker's level ("Pitch") */
    IVD_INTONATION,   /* 0..100: pitch range and liveliness ("Dynamic") */
    IVD_ASPIRATION,   /* 0..100: breathiness, 90 and up is a whisper ("Aspiration") */
    IVD_SPEED,        /* 2..1000 percent of normal speed (100 = 150 words a minute) */
    IVD_NPARAMS
};

/* configuration (ivd_config), only between utterances */
enum {
    IVD_CFG_SAMPLE_RATE,   /* 8000..48000 Hz, default 22050 */
    IVD_CFG_TEXT_MODE,     /* engine text mode flags, default 8 (whole sentences);
                              4 = word by word, 1 = spell every character */
    IVD_CFG_CHARSET,       /* engine charset flags, default 2 */
    IVD_CFG_TRIM_START,    /* 1 (default): drop the silence before the first sound */
    IVD_CFG_END_PAUSE_MS,  /* silence kept after the last sound, default 60; -1 = all */
    IVD_CFG_BLOCK,         /* most samples per audio callback, 64..8192, default 441 */
    IVD_CFG_MAX_PAUSE_MS,  /* longest silence left inside the speech, such as the pause
                              between two sentences (about 900 ms in English); longer
                              ones are cut to this. -1 (default): all are left as they are */
    IVD_NCFG
};

IVD_API int ivd_version(void);

IVD_API void *ivd_open(void);
IVD_API void ivd_close(void *h);

/* load a language: the contents of an .ivx file (copied), or the file itself.
 * Returns 0, or a negative IVX_E_* code of the library. */
IVD_API int ivd_load(void *h, const void *image, int size);
IVD_API int ivd_load_file(void *h, const char *path);
#ifdef _WIN32
IVD_API int ivd_load_file_w(void *h, const unsigned short *path);   /* UTF-16 path */
#endif

IVD_API int ivd_config(void *h, int key, int value);
IVD_API int ivd_get_config(void *h, int key);
IVD_API int ivd_sample_rate(void *h);

/* An utterance: ivd_begin, then settings, text, marks and silences in the order they are
 * to be heard, then ivd_end. ivd_pump synthesizes what has been given so far, except
 * the words of a sentence that has not ended yet; ivd_text calls it when a piece ends a
 * sentence. ivd_end synthesizes the rest. Audio and marks arrive through the callback
 * during ivd_text, ivd_pump and ivd_end. All return 0, 1 when stopped (by ivd_abort or
 * the callback), or a negative error. */
IVD_API int ivd_begin(void *h, IvdCallback cb, void *user);
IVD_API int ivd_set(void *h, int param, int value);
IVD_API int ivd_text(void *h, const char *utf8, int len);          /* len < 0: to the NUL */
IVD_API int ivd_phonetic(void *h, const char *symbols, int len);  /* engine phoneme names */
IVD_API int ivd_mark(void *h, int id);                             /* id 0..0x3fffffff */
IVD_API int ivd_silence(void *h, int ms);                          /* 1..60000 */
IVD_API int ivd_pump(void *h);
IVD_API int ivd_end(void *h);

/* begin, text, end in one call */
IVD_API int ivd_speak(void *h, const char *utf8, IvdCallback cb, void *user);

/* stop the utterance in progress; any thread. The running call returns 1 soon. */
IVD_API void ivd_abort(void *h);
/* 0..100 (default 100); any thread; applies to the samples delivered from now on */
IVD_API void ivd_set_volume(void *h, int percent);

/* Pronunciation dictionary (kept across utterances and language loads).
 * ivd_dict_load reads the text of a dictionary file (UTF-8, one entry per line:
 * "[!?]word = replacement", ! exact case, ? only words the lexicon does not know,
 * /.../ phonetic, # comment), skips lines it cannot use and returns the number of
 * entries added. */
IVD_API int ivd_dict_load(void *h, const char *text, int size);
IVD_API int ivd_dict_add(void *h, const char *word, const char *replacement, int flags);
IVD_API void ivd_dict_clear(void *h);

/* the stock voices of the original product */
IVD_API int ivd_num_languages(void);               /* 12 */
IVD_API const char *ivd_language_file(int lang);   /* "amrules": file name without .ivx */
IVD_API const char *ivd_language_name(int lang);   /* "American English" */
IVD_API const char *ivd_language_code(int lang);   /* "en-US" */
IVD_API int ivd_language_lcid(int lang);           /* 0x409 */
IVD_API int ivd_num_speakers(void);                /* 5 */
IVD_API const char *ivd_speaker_name(int speaker); /* "Male" */
/* the stock value of IVD_PITCH, IVD_INTONATION or IVD_ASPIRATION for a voice */
IVD_API int ivd_preset(int lang, int speaker, int param);
/* set speaker, pitch, intonation and aspiration of a stock voice (in an utterance) */
IVD_API int ivd_set_preset(void *h, int lang, int speaker);

#ifdef __cplusplus
}
#endif
#endif
