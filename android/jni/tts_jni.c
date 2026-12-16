/*
 * tts_jni.c - the Java side's door to a streaming speech driver.
 *
 * The same file serves three engines: compile with -DENGINE_IVX (driver/ivxdrv.h,
 * Infovox 230 Reborn), -DENGINE_KG (driver/kgdrv.h, Keynote Gold) or -DENGINE_SBT
 * (driver/sbtdrv.h, SBTalker). It implements the native methods of
 * io.github.joshknnd1982.tts.NativeEngine. The same file is in the repositories
 * infovox-230-reborn, keynote-gold-c89 and sbtalker-c89; edit it in
 * infovox-230-reborn.
 *
 * A handle is one engine. Audio and marks reach Java through the Sink object given
 * to the call that makes the engine speak (text, mark, silence, end); they arrive on
 * the calling thread, during that call. abort and setVolume may come from any thread.
 *
 * Plain C89, no Android headers: the same code runs in an Android app and in a
 * desktop Java (which is how it is tested without a phone).
 */
#include <jni.h>
#include <stdlib.h>
#include <string.h>

#if defined(ENGINE_IVX)
#  include "ivxdrv.h"
#  define DRV(name) ivd_##name
#elif defined(ENGINE_KG)
#  include "kgdrv.h"
#  define DRV(name) kgd_##name
#elif defined(ENGINE_SBT)
#  include "sbtdrv.h"
#  define DRV(name) sbtd_##name
#else
#  error "define ENGINE_IVX, ENGINE_KG or ENGINE_SBT"
#endif

#define MAX_BLOCK_BYTES 16384   /* the drivers give at most 8192 samples at a time */

typedef struct {
    void *drv;
    JNIEnv *env;        /* of the call in progress */
    jobject sink;       /* of the call in progress */
    jbyteArray buf;     /* global reference: carries a block of audio to Java */
} Ctx;

static jmethodID g_audio, g_mark;

static int on_audio(void *user, const short *samples, int count, int mark)
{
    Ctx *c = (Ctx *)user;
    JNIEnv *env = c->env;
    jboolean stop;

    if (env == NULL || c->sink == NULL)
        return 1;
    if (count > 0) {
        if (count * 2 > MAX_BLOCK_BYTES)
            count = MAX_BLOCK_BYTES / 2;
        (*env)->SetByteArrayRegion(env, c->buf, 0, count * 2, (const jbyte *)samples);
        stop = (*env)->CallBooleanMethod(env, c->sink, g_audio, c->buf, (jint)(count * 2));
        if ((*env)->ExceptionCheck(env))
            return 1;
        return stop ? 1 : 0;
    }
    (*env)->CallVoidMethod(env, c->sink, g_mark, (jint)mark);
    return (*env)->ExceptionCheck(env) ? 1 : 0;
}

static Ctx *ctx(jlong h) { return (Ctx *)(size_t)h; }

/* the call in progress: where its audio goes */
static void enter(Ctx *c, JNIEnv *env, jobject sink) { c->env = env; c->sink = sink; }
static void leave(Ctx *c) { c->env = NULL; c->sink = NULL; }

static jlong JNICALL n_open(JNIEnv *env, jclass cls)
{
    Ctx *c = (Ctx *)calloc(1, sizeof *c);
    jbyteArray local;

    (void)cls;
    if (c == NULL)
        return 0;
    c->drv = DRV(open)();
    local = c->drv != NULL ? (*env)->NewByteArray(env, MAX_BLOCK_BYTES) : NULL;
    if (local != NULL)
        c->buf = (jbyteArray)(*env)->NewGlobalRef(env, local);
    if (c->buf == NULL) {
        if (c->drv != NULL)
            DRV(close)(c->drv);
        free(c);
        return 0;
    }
    (*env)->DeleteLocalRef(env, local);
    return (jlong)(size_t)c;
}

static void JNICALL n_close(JNIEnv *env, jclass cls, jlong h)
{
    Ctx *c = ctx(h);

    (void)cls;
    if (c == NULL)
        return;
    DRV(close)(c->drv);
    (*env)->DeleteGlobalRef(env, c->buf);
    free(c);
}

static jint JNICALL n_config(JNIEnv *env, jclass cls, jlong h, jint key, jint value)
{
    (void)env; (void)cls;
    return h ? DRV(config)(ctx(h)->drv, key, value) : -1;
}

static jint JNICALL n_begin(JNIEnv *env, jclass cls, jlong h)
{
    (void)env; (void)cls;
    return h ? DRV(begin)(ctx(h)->drv, on_audio, ctx(h)) : -1;
}

static jint JNICALL n_set(JNIEnv *env, jclass cls, jlong h, jint param, jint value)
{
    (void)env; (void)cls;
    return h ? DRV(set)(ctx(h)->drv, param, value) : -1;
}

static jint JNICALL n_text(JNIEnv *env, jclass cls, jlong h, jbyteArray utf8, jobject sink)
{
    Ctx *c = ctx(h);
    jsize len;
    jbyte *p;
    jint r = 0;

    (void)cls;
    if (c == NULL || utf8 == NULL)
        return -1;
    len = (*env)->GetArrayLength(env, utf8);
    if (len == 0)
        return 0;
    p = (*env)->GetByteArrayElements(env, utf8, NULL);
    if (p == NULL)
        return -3;
    enter(c, env, sink);
    r = DRV(text)(c->drv, (const char *)p, (int)len);
    leave(c);
    (*env)->ReleaseByteArrayElements(env, utf8, p, JNI_ABORT);
    return r;
}

static jint JNICALL n_mark(JNIEnv *env, jclass cls, jlong h, jint id, jobject sink)
{
    Ctx *c = ctx(h);
    jint r;

    (void)cls;
    if (c == NULL)
        return -1;
    enter(c, env, sink);
    r = DRV(mark)(c->drv, id);
    leave(c);
    return r;
}

static jint JNICALL n_silence(JNIEnv *env, jclass cls, jlong h, jint ms, jobject sink)
{
    Ctx *c = ctx(h);
    jint r;

    (void)cls;
    if (c == NULL)
        return -1;
    enter(c, env, sink);
    r = DRV(silence)(c->drv, ms);
    leave(c);
    return r;
}

static jint JNICALL n_end(JNIEnv *env, jclass cls, jlong h, jobject sink)
{
    Ctx *c = ctx(h);
    jint r;

    (void)cls;
    if (c == NULL)
        return -1;
    enter(c, env, sink);
    r = DRV(end)(c->drv);
    leave(c);
    return r;
}

static void JNICALL n_abort(JNIEnv *env, jclass cls, jlong h)
{
    (void)env; (void)cls;
    if (h)
        DRV(abort)(ctx(h)->drv);
}

static void JNICALL n_set_volume(JNIEnv *env, jclass cls, jlong h, jint percent)
{
    (void)env; (void)cls;
    if (h)
        DRV(set_volume)(ctx(h)->drv, percent);
}

static jint JNICALL n_sample_rate(JNIEnv *env, jclass cls, jlong h)
{
    (void)env; (void)cls;
#if defined(ENGINE_IVX)
    return h ? ivd_sample_rate(ctx(h)->drv) : 22050;
#elif defined(ENGINE_SBT)
    return sbtd_sample_rate(h ? ctx(h)->drv : NULL);
#else
    (void)h;
    return kgd_sample_rate();
#endif
}

/* ---- only one of the engines has these; the others answer 0 ---- */

/* Infovox: load a language from the bytes of an .ivx file */
static jint JNICALL n_load(JNIEnv *env, jclass cls, jlong h, jbyteArray image)
{
#if defined(ENGINE_IVX)
    Ctx *c = ctx(h);
    jbyte *p;
    jint r;

    (void)cls;
    if (c == NULL || image == NULL)
        return -1;
    p = (*env)->GetByteArrayElements(env, image, NULL);
    if (p == NULL)
        return -3;
    r = ivd_load(c->drv, p, (int)(*env)->GetArrayLength(env, image));
    (*env)->ReleaseByteArrayElements(env, image, p, JNI_ABORT);
    return r;
#else
    (void)env; (void)cls; (void)h; (void)image;
    return 0;
#endif
}

/* Infovox: add the entries of a dictionary text; returns how many were added */
static jint JNICALL n_dict_load(JNIEnv *env, jclass cls, jlong h, jbyteArray text)
{
#if defined(ENGINE_IVX)
    Ctx *c = ctx(h);
    jbyte *p;
    jint r;

    (void)cls;
    if (c == NULL || text == NULL)
        return -1;
    p = (*env)->GetByteArrayElements(env, text, NULL);
    if (p == NULL)
        return -3;
    r = ivd_dict_load(c->drv, (const char *)p, (int)(*env)->GetArrayLength(env, text));
    (*env)->ReleaseByteArrayElements(env, text, p, JNI_ABORT);
    return r;
#else
    (void)env; (void)cls; (void)h; (void)text;
    return 0;
#endif
}

static void JNICALL n_dict_clear(JNIEnv *env, jclass cls, jlong h)
{
    (void)env; (void)cls;
#if defined(ENGINE_IVX)
    if (h)
        ivd_dict_clear(ctx(h)->drv);
#else
    (void)h;
#endif
}

/* Infovox: the stock value of a voice setting for a language and speaker */
static jint JNICALL n_preset(JNIEnv *env, jclass cls, jint lang, jint speaker, jint param)
{
    (void)env; (void)cls;
#if defined(ENGINE_IVX)
    return ivd_preset(lang, speaker, param);
#else
    (void)lang; (void)speaker; (void)param;
    return 0;
#endif
}

static jint JNICALL n_languages(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return DRV(num_languages)();
}

/* which: 0 the code ("en-US"), 1 the name ("American English"),
   2 the language file's name without ".ivx" (Infovox only) */
static jstring JNICALL n_language(JNIEnv *env, jclass cls, jint lang, jint which)
{
    const char *s = "";

    (void)cls;
    if (lang >= 0 && lang < DRV(num_languages)()) {
        if (which == 0)
            s = DRV(language_code)(lang);
        else if (which == 1)
            s = DRV(language_name)(lang);
#if defined(ENGINE_IVX)
        else if (which == 2)
            s = ivd_language_file(lang);
#endif
    }
    return (*env)->NewStringUTF(env, s != NULL ? s : "");
}

/* Keynote: a 0..100 scale to the engine's unit (0 speed, 1 pitch, 2 inflection,
   3 unvoiced level). The others have no such scales: the value comes back as it is. */
static jint JNICALL n_scale(JNIEnv *env, jclass cls, jint which, jint percent)
{
    (void)env; (void)cls;
#if defined(ENGINE_KG)
    switch (which) {
    case 0: return kgd_percent_to_speed(percent);
    case 1: return kgd_percent_to_pitch(percent);
    case 2: return kgd_percent_to_inflection(percent);
    case 3: return kgd_percent_to_unvoiced(percent);
    }
#else
    (void)which;
#endif
    return percent;
}

static JNINativeMethod g_methods[] = {
    {"open", "()J", (void *)n_open},
    {"close", "(J)V", (void *)n_close},
    {"config", "(JII)I", (void *)n_config},
    {"begin", "(J)I", (void *)n_begin},
    {"set", "(JII)I", (void *)n_set},
    {"text", "(J[BLio/github/joshknnd1982/tts/NativeEngine$Sink;)I", (void *)n_text},
    {"mark", "(JILio/github/joshknnd1982/tts/NativeEngine$Sink;)I", (void *)n_mark},
    {"silence", "(JILio/github/joshknnd1982/tts/NativeEngine$Sink;)I", (void *)n_silence},
    {"end", "(JLio/github/joshknnd1982/tts/NativeEngine$Sink;)I", (void *)n_end},
    {"abort", "(J)V", (void *)n_abort},
    {"setVolume", "(JI)V", (void *)n_set_volume},
    {"sampleRate", "(J)I", (void *)n_sample_rate},
    {"load", "(J[B)I", (void *)n_load},
    {"dictLoad", "(J[B)I", (void *)n_dict_load},
    {"dictClear", "(J)V", (void *)n_dict_clear},
    {"preset", "(III)I", (void *)n_preset},
    {"languages", "()I", (void *)n_languages},
    {"language", "(II)Ljava/lang/String;", (void *)n_language},
    {"scale", "(II)I", (void *)n_scale}
};

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    JNIEnv *env = NULL;
    jclass cls, sink;

    (void)reserved;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK)
        return JNI_ERR;
    cls = (*env)->FindClass(env, "io/github/joshknnd1982/tts/NativeEngine");
    sink = (*env)->FindClass(env, "io/github/joshknnd1982/tts/NativeEngine$Sink");
    if (cls == NULL || sink == NULL)
        return JNI_ERR;
    g_audio = (*env)->GetMethodID(env, sink, "audio", "([BI)Z");
    g_mark = (*env)->GetMethodID(env, sink, "mark", "(I)V");
    if (g_audio == NULL || g_mark == NULL)
        return JNI_ERR;
    if ((*env)->RegisterNatives(env, cls, g_methods, (jint)(sizeof g_methods / sizeof g_methods[0])) != 0)
        return JNI_ERR;
    return JNI_VERSION_1_6;
}
