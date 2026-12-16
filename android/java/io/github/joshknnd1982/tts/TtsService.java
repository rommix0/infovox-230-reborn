package io.github.joshknnd1982.tts;

import android.content.Context;
import android.media.AudioFormat;
import android.os.Build;
import android.os.Process;
import android.preference.PreferenceManager;
import android.speech.tts.SynthesisCallback;
import android.speech.tts.SynthesisRequest;
import android.speech.tts.TextToSpeech;
import android.speech.tts.TextToSpeechService;
import android.speech.tts.Voice;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * The engine as an Android text-to-speech service: Android can use it as the system
 * voice, and any app can speak with it.
 *
 * Android calls onSynthesizeText on one thread of its own, one request at a time.
 * The audio goes to Android block by block as the engine makes it, so speech starts
 * after the first 20 to 50 milliseconds of sound are ready. onStop comes from
 * another thread and only raises the engine's stop flag.
 *
 * A screen reader must never be left silent by this service: every request ends with
 * sound or with an error the asking app is told about (so that a screen reader can
 * change to another engine), a request in a language the engine lacks is spoken with
 * its nearest voice, an engine stuck for 10 seconds without sound is stopped, an
 * engine that still does not give the request back 5 seconds later ends the app (so
 * that Android starts it again), and a fault is written to the debug log instead of
 * ending the app.
 *
 * The same file is in the Keynote Gold and SBTalker repositories; edit it in
 * infovox-230-reborn.
 */
public class TtsService extends TextToSpeechService {
	/** The setting that turns the debug log on or off (SettingsActivity). */
	public static final String DEBUG_LOG_KEY = "debuglog";
	/** A request that has worked this long without giving any sound is stopped. */
	static final long STUCK_MS = 10000;
	/** An engine that still has the request this long after that stop is hung: the app ends. */
	static final long HUNG_MS = 5000;

	/**
	 * The parts that need Android's own classes (PhoneInfo.java). The desktop test has
	 * no Android, so it runs without them.
	 */
	public interface Phone {
		Context storage(Context context);

		File logFolder(Context context);

		String report(Context context, Engine engine);

		/** The sound volumes, when they changed since the last call; else null. */
		String volumesIfChanged(Context context);

		/** Which app asked, and the volume and sound stream it asked for. */
		String caller(Context context, SynthesisRequest request);
	}

	private static Engine shared;
	private static Throwable sharedFault;
	private static Phone phone;
	private static boolean phoneLooked;

	private Engine engine;
	private volatile Engine.VoiceInfo current;
	private ExecutorService loader;
	private Watchdog watchdog;
	private int requests;
	private final Object speakingLock = new Object();
	/** The callback of the request the engine has, until it is answered; engineHung takes it. */
	private volatile SynthesisCallback speaking;
	/** The callback engineHung answered: nothing more may be sent to it. */
	private volatile SynthesisCallback answered;

	/** The Android part (PhoneInfo), or null in the desktop test. */
	public static synchronized Phone phone() {
		if (!phoneLooked) {
			phoneLooked = true;
			try {
				phone = (Phone) Class.forName("io.github.joshknnd1982.tts.PhoneInfo").newInstance();
			} catch (Throwable t) {
				phone = null;
			}
		}
		return phone;
	}

	/** Open the debug log, if it is not open yet. Any part of the app may call this first. */
	public static void openLog(Context context) {
		if (DebugLog.isOpen())
			return;
		Phone p = phone();
		if (p == null)
			return;
		try {
			DebugLog.setEnabled(!"false".equals(prefs(context).get(DEBUG_LOG_KEY, "true")));
			DebugLog.open(p.logFolder(context.getApplicationContext()));
		} catch (Throwable t) {
			// no log: speech goes on
		}
	}

	/** The one engine of this app's process; the settings screen uses it too. */
	public static synchronized Engine engine(Context context) {
		if (shared == null) {
			final Context app = context.getApplicationContext();
			try {
				shared = new EngineImpl(new Engine.Files() {
					@Override
					public byte[] read(String name) throws IOException {
						InputStream in = app.getAssets().open(name);
						try {
							ByteArrayOutputStream out = new ByteArrayOutputStream(1 << 20);
							byte[] buffer = new byte[65536];
							int n;
							while ((n = in.read(buffer)) > 0)
								out.write(buffer, 0, n);
							return out.toByteArray();
						} finally {
							in.close();
						}
					}
				});
			} catch (Throwable t) {
				if (sharedFault == null)
					DebugLog.error("the engine did not load", t);
				sharedFault = t;
				if (t instanceof RuntimeException)
					throw (RuntimeException) t;
				if (t instanceof Error)
					throw (Error) t;
				throw new RuntimeException(t);
			}
		}
		return shared;
	}

	/**
	 * Where the settings are kept: from Android 7 on in the storage that can be read
	 * before the phone is unlocked for the first time after a restart, so that the
	 * engine can speak on the lock screen with the user's own settings.
	 */
	public static Context storage(Context context) {
		Phone p = phone();
		if (p == null)
			return context;
		try {
			return p.storage(context);
		} catch (Throwable t) {
			return context;
		}
	}

	/** The stored settings as they are now. If they cannot be read, every setting has its first value. */
	@SuppressWarnings("deprecation")
	public static Engine.Prefs prefs(Context context) {
		Map<String, ?> stored;
		try {
			stored = PreferenceManager.getDefaultSharedPreferences(storage(context)).getAll();
		} catch (RuntimeException e) {
			stored = null;
		}
		final Map<String, ?> all = stored;
		return new Engine.Prefs() {
			@Override
			public String get(String key, String def) {
				Object value = all == null ? null : all.get(key);
				return value == null ? def : String.valueOf(value);
			}
		};
	}

	/** The voice for the phone's own language, or the engine's first voice. */
	public static Engine.VoiceInfo defaultVoice(Engine engine) {
		Engine.VoiceInfo v = null;
		try {
			Locale locale = Locale.getDefault();
			v = Engine.find(engine.voices(), locale.getLanguage(), locale.getCountry(), "");
		} catch (RuntimeException e) {
			v = null;
		}
		return v != null ? v : engine.voices().get(0);
	}

	@Override
	public void onCreate() {
		openLog(this);
		DebugLog.log("service starts");
		// before super.onCreate, which already asks for the default language
		try {
			engine = engine(this);
			current = defaultVoice(engine);
		} catch (Throwable t) {
			engine = null;
			current = null;
		}
		loader = Executors.newSingleThreadExecutor();
		watchdog = new Watchdog(stuckMs(), new Runnable() {
			@Override
			public void run() {
				DebugLog.log("WATCHDOG: the engine worked " + stuckMs() / 1000 + " seconds without giving sound; it is stopped");
				Engine e = engine;
				if (e != null)
					e.stop();
			}
		}, hungMs(), new Runnable() {
			@Override
			public void run() {
				engineHung();
			}
		});
		super.onCreate();
		if (engine != null)
			prepare(current, true);
		final Context context = this;
		later(new Runnable() {
			@Override
			public void run() {
				Phone p = phone();
				if (p != null)
					DebugLog.log(p.report(context, engine));
			}
		});
	}

	@Override
	public void onDestroy() {
		DebugLog.log("service ends");
		if (engine != null)
			engine.stop();
		watchdog.close();
		loader.shutdown();
		super.onDestroy();
	}

	/** Run on the loader thread, never on the speaking thread. */
	private void later(Runnable r) {
		try {
			loader.execute(r);
		} catch (RuntimeException e) {
			// shutting down
		}
	}

	/**
	 * Load the voice's language on another thread, so that the first speech need not
	 * wait for it. The engine gets its volume (full, unless the user chose less) before
	 * the first sound. The first time, a word is spoken into nothing, which shows in the
	 * debug log that the engine makes sound and how loud it is.
	 */
	private void prepare(final Engine.VoiceInfo voice, final boolean check) {
		final Engine.Prefs prefs = prefs(this);
		later(new Runnable() {
			@Override
			public void run() {
				try {
					long begun = System.nanoTime();
					engine.prepare(voice, prefs);
					if (check)
						DebugLog.log("ready in " + (System.nanoTime() - begun) / 1000000 + " ms; " + selfTest(engine, voice, prefs));
				} catch (Throwable t) {
					DebugLog.error("the voice " + voice.name + " did not load", t);
				}
			}
		});
	}

	/** Speak one word into nothing and say how much sound came, and how loud. */
	public static String selfTest(Engine engine, Engine.VoiceInfo voice, Engine.Prefs prefs) {
		final int[] seen = {0, 0}; // samples, peak
		long begun = System.nanoTime();
		int r = engine.speak("Ready.", voice, 100, 100, false, prefs, new Engine.Output() {
			@Override
			public boolean audio(byte[] data, int length) {
				for (int i = 0; i + 1 < length; i += 2)
					seen[1] = Math.max(seen[1], Math.abs((short) ((data[i] & 0xff) | (data[i + 1] << 8))));
				seen[0] += length / 2;
				return false;
			}

			@Override
			public void range(int start, int end) {
			}
		});
		long ms = (System.nanoTime() - begun) / 1000000;
		String level = seen[1] == 0 ? "SILENT" : String.format(Locale.US, "peak %.1f dB below full scale", -20 * Math.log10(seen[1] / 32767.0));
		return "self-test with " + voice.name + ": result " + r + ", " + seen[0] * 1000L / Math.max(engine.sampleRate(), 1) + " ms of sound, "
			+ level + ", made in " + ms + " ms";
	}

	@Override
	protected int onIsLanguageAvailable(String lang, String country, String variant) {
		if (engine == null)
			return TextToSpeech.LANG_NOT_SUPPORTED;
		// the same numbers as TextToSpeech.LANG_AVAILABLE and its kin
		return Engine.available(engine.voices(), lang, country, variant);
	}

	@Override
	protected String[] onGetLanguage() {
		Engine.VoiceInfo v = current;
		if (v == null)
			return new String[] {"", "", ""};
		return new String[] {v.iso3Language, v.iso3Country, v.variant};
	}

	@Override
	protected int onLoadLanguage(String lang, String country, String variant) {
		if (engine == null)
			return TextToSpeech.LANG_NOT_SUPPORTED;
		int result = Engine.available(engine.voices(), lang, country, variant);
		Engine.VoiceInfo v = null;
		if (result >= 0) {
			v = Engine.find(engine.voices(), lang, country, variant);
			if (v != null && v != current) {
				current = v;
				prepare(v, false);
			}
		}
		DebugLog.log("load language " + lang + "-" + country + "-" + variant + ": " + result + (v == null ? "" : ", voice " + v.name));
		return result;
	}

	@Override
	public List<Voice> onGetVoices() {
		List<Voice> out = new ArrayList<Voice>();
		if (engine != null)
			for (Engine.VoiceInfo v : engine.voices())
				out.add(new Voice(v.name, v.locale, Voice.QUALITY_NORMAL, Voice.LATENCY_VERY_LOW, false, new HashSet<String>()));
		return out;
	}

	@Override
	public int onIsValidVoiceName(String name) {
		return engine != null && Engine.byName(engine.voices(), name) != null ? TextToSpeech.SUCCESS : TextToSpeech.ERROR;
	}

	@Override
	public int onLoadVoice(String name) {
		Engine.VoiceInfo v = engine == null ? null : Engine.byName(engine.voices(), name);
		DebugLog.log("load voice " + name + ": " + (v == null ? "not found" : "found"));
		if (v == null)
			return TextToSpeech.ERROR;
		if (v != current) {
			current = v;
			prepare(v, false);
		}
		return TextToSpeech.SUCCESS;
	}

	@Override
	public String onGetDefaultVoiceNameFor(String lang, String country, String variant) {
		Engine.VoiceInfo v = engine == null ? null : Engine.find(engine.voices(), lang, country, variant);
		return v == null ? null : v.name;
	}

	@Override
	protected void onStop() {
		if (engine != null)
			engine.stop();
	}

	/** The voice for a request: the one it names, else the one for its language, else the voice in use. */
	private Engine.VoiceInfo voiceFor(SynthesisRequest request) {
		Engine.VoiceInfo voice = Engine.byName(engine.voices(), request.getVoiceName());
		if (voice == null)
			voice = Engine.find(engine.voices(), request.getLanguage(), request.getCountry(), request.getVariant());
		// A request for a language the engine does not have is still spoken: a voice
		// that reads another language badly helps more than a phone that is silent.
		if (voice == null)
			voice = current;
		if (voice == null)
			voice = defaultVoice(engine);
		return voice;
	}

	@Override
	protected void onSynthesizeText(SynthesisRequest request, final SynthesisCallback callback) {
		final long begun = System.nanoTime();
		final int number = ++requests;
		final long[] first = {0};
		final int[] frames = {0};
		String voiceName = "";
		String outcome;
		int result = -1;
		CharSequence text = request.getCharSequenceText();
		if (text == null)
			text = "";
		try {
			Engine.Prefs prefs = prefs(this);
			DebugLog.setEnabled(!"false".equals(prefs.get(DEBUG_LOG_KEY, "true")));
			if (engine == null) {
				// tell the asking app, so that a screen reader can change to another engine
				if (callback.start(22050, AudioFormat.ENCODING_PCM_16BIT, 1) == TextToSpeech.SUCCESS)
					callback.error(TextToSpeech.ERROR_SYNTHESIS);
				outcome = "ERROR: the engine did not load";
			} else {
				Engine.VoiceInfo voice = voiceFor(request);
				voiceName = voice.name;
				if (callback.start(engine.sampleRate(), AudioFormat.ENCODING_PCM_16BIT, 1) != TextToSpeech.SUCCESS) {
					outcome = "stopped before it began";
				} else {
					final int most = Math.max(callback.getMaxBufferSize(), 2) & ~1;
					final boolean ranges = Build.VERSION.SDK_INT >= 26;
					synchronized (speakingLock) {
						speaking = callback;
					}
					watchdog.begin();
					try {
						result = engine.speak(text, voice, request.getSpeechRate(), request.getPitch(), ranges, prefs, new Engine.Output() {
							@Override
							public boolean audio(byte[] data, int length) {
								if (speaking != callback)
									return true; // answered by engineHung
								watchdog.out();
								try {
									if (first[0] == 0)
										first[0] = System.nanoTime();
									for (int at = 0; at < length;) {
										int n = Math.min(most, length - at);
										if (callback.audioAvailable(data, at, n) != TextToSpeech.SUCCESS)
											return true; // stopped
										at += n;
									}
									frames[0] += length / 2;
									return false;
								} finally {
									watchdog.in();
								}
							}

							@Override
							public void range(int start, int end) {
								if (ranges && speaking == callback)
									callback.rangeStart(frames[0], start, end);
							}
						});
					} finally {
						if (watchdog.end())
							result = -9;
					}
					boolean mine;
					synchronized (speakingLock) {
						mine = speaking == callback;
						speaking = null;
					}
					if (!mine) {
						outcome = "ERROR: hung, answered by the watchdog";
					} else if (result < 0) {
						callback.error(TextToSpeech.ERROR_SYNTHESIS);
						outcome = result == -9 ? "ERROR: stuck, stopped by the watchdog" : "ERROR " + result + " from the engine";
					} else {
						callback.done();
						outcome = result == 1 ? "stopped" : "done";
					}
				}
			}
		} catch (Throwable t) {
			DebugLog.error("request " + number + " failed", t);
			outcome = "ERROR: " + t;
			synchronized (speakingLock) {
				if (speaking == callback)
					speaking = null;
			}
			if (answered != callback) {
				try {
					if (!callback.hasStarted())
						callback.start(22050, AudioFormat.ENCODING_PCM_16BIT, 1);
					callback.error(TextToSpeech.ERROR_SYNTHESIS);
				} catch (Throwable ignored) {
					// Android ends the request itself
				}
			}
		}
		if (DebugLog.enabled())
			logRequest(request, number, text.length(), voiceName, begun, first[0], frames[0], outcome);
	}

	/** How long a request may work without giving sound before the watchdog stops it. The desktop test shortens it. */
	protected long stuckMs() {
		return STUCK_MS;
	}

	/** How long an engine may keep a request after the watchdog stopped it. The desktop test shortens it. */
	protected long hungMs() {
		return HUNG_MS;
	}

	/**
	 * The watchdog stopped the engine, and the engine still has not given the request
	 * back: it is caught in a loop that does not look at its stop flag. Android's
	 * speaking thread stays blocked, and every later request would wait behind it, so
	 * the phone would stay silent until the app ends. So the request is answered with
	 * an error now (a screen reader then knows), the log is written, and the app's
	 * process ends. Android starts the service again for the next request.
	 */
	private void engineHung() {
		DebugLog.log("WATCHDOG: the engine still has the request " + hungMs() / 1000
			+ " seconds after it was stopped; the request ends with an error, and the app ends so that Android starts it again");
		SynthesisCallback c;
		synchronized (speakingLock) {
			c = speaking;
			speaking = null;
			answered = c;
		}
		if (c != null) {
			// Android's own thread would call done() after an error once onSynthesizeText
			// returns; that thread is blocked, so done() is called here.
			try {
				c.error(TextToSpeech.ERROR_SYNTHESIS);
				c.done();
			} catch (Throwable t) {
				DebugLog.error("the hung request could not be answered", t);
			}
		}
		DebugLog.flush(1000);
		endProcess();
	}

	/** Ends the app's process (time for the answer to reach the asking app first). The desktop test replaces it. */
	protected void endProcess() {
		try {
			Thread.sleep(300);
		} catch (InterruptedException e) {
			Thread.currentThread().interrupt();
		}
		Process.killProcess(Process.myPid());
	}

	/** One line for a request: never its words, only how many characters it had. */
	private void logRequest(SynthesisRequest request, int number, int chars, String voiceName, long begun, long first, int frames, String outcome) {
		StringBuilder line = new StringBuilder("speak #").append(number).append(": ").append(chars).append(" characters, language ")
			.append(request.getLanguage()).append('-').append(request.getCountry()).append(", voice asked ").append(request.getVoiceName())
			.append(", used ").append(voiceName).append(", rate ").append(request.getSpeechRate()).append(", pitch ").append(request.getPitch());
		final Phone p = phone();
		if (p != null) {
			try {
				String who = p.caller(this, request);
				if (!who.isEmpty())
					line.append(", ").append(who);
			} catch (Throwable t) {
				// not important enough to lose the line for
			}
		}
		long now = System.nanoTime();
		line.append("; ");
		if (first != 0)
			line.append("first sound after ").append((first - begun) / 1000000).append(" ms, ");
		int rate = engine == null ? 22050 : Math.max(engine.sampleRate(), 1);
		line.append(frames * 1000L / rate).append(" ms of sound, ").append((now - begun) / 1000000).append(" ms in all: ").append(outcome);
		DebugLog.log(line.toString());
		if (p != null) {
			final Context context = this;
			later(new Runnable() {
				@Override
				public void run() {
					String v = p.volumesIfChanged(context);
					if (v != null)
						DebugLog.log(v);
				}
			});
		}
	}
}
