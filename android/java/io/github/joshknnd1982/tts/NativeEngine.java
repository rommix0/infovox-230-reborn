package io.github.joshknnd1982.tts;

/**
 * The speech driver (driver/ivxdrv.h or driver/kgdrv.h) as Java methods; the native
 * side is android/jni/tts_jni.c. A handle is one engine. One thread at a time for
 * each handle, except abort and setVolume, which any thread may call.
 *
 * No Android classes are used here: the same code runs in a desktop Java for tests.
 */
public final class NativeEngine {
	/** Where the audio and the marks of the call in progress go, in stream order. */
	public interface Sink {
		/** 16-bit mono samples, low byte first, in data[0..length). Return true to stop. */
		boolean audio(byte[] data, int length);

		/** The mark given to {@link #mark} has been reached. */
		void mark(int id);
	}

	static {
		System.loadLibrary("ttsengine");
	}

	private NativeEngine() {
	}

	public static native long open();

	public static native void close(long handle);

	public static native int config(long handle, int key, int value);

	public static native int begin(long handle);

	public static native int set(long handle, int param, int value);

	public static native int text(long handle, byte[] utf8, Sink sink);

	public static native int mark(long handle, int id, Sink sink);

	public static native int silence(long handle, int ms, Sink sink);

	public static native int end(long handle, Sink sink);

	public static native void abort(long handle);

	public static native void setVolume(long handle, int percent);

	public static native int sampleRate(long handle);

	/** Infovox: load a language from the bytes of an .ivx file. */
	public static native int load(long handle, byte[] image);

	/** Infovox: add the entries of a dictionary text; returns how many were added. */
	public static native int dictLoad(long handle, byte[] utf8);

	public static native void dictClear(long handle);

	/** Infovox: the stock value of a voice setting for a language and speaker. */
	public static native int preset(int language, int speaker, int param);

	public static native int languages();

	/** which: 0 the code ("en-US"), 1 the name, 2 the language file (Infovox). */
	public static native String language(int language, int which);

	/** Keynote: a 0..100 scale to the engine's unit (0 speed, 1 pitch, 2 inflection, 3 unvoiced). */
	public static native int scale(int which, int percent);
}
