package io.github.joshknnd1982.tts;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Infovox 230 Reborn for Android: 12 languages, 5 speakers each, on driver/ivxdrv.
 * The settings and their scales are those of the NVDA add-on.
 */
public final class EngineImpl extends Engine {
	// driver/ivxdrv.h
	private static final int SPEAKER = 0, PITCH = 1, INTONATION = 2, ASPIRATION = 3, SPEED = 4;
	private static final int CFG_TEXT_MODE = 1, CFG_TRIM_START = 3, CFG_END_PAUSE_MS = 4, CFG_MAX_PAUSE_MS = 6;
	private static final int END_PAUSE_MS = 60;
	/** Engines kept loaded: one for each language and rules version in use. */
	private static final int MAX_LOADED = 3;

	private static final String[] SPEAKER_IDS = {"male", "female", "giant", "child", "zombie"};
	private static final String[] SPEAKER_NAMES = {"Male", "Female", "Giant", "Child", "Zombie"};

	public static final Setting DEFAULT_SPEAKER = Setting.choice("speaker", "Speaker", "male", SPEAKER_IDS, SPEAKER_NAMES,
		"The speaker of each language. Apps can also ask for one speaker by the voice's name, such as en-US-female.");
	public static final Setting RATE = Setting.number("rate", "Rate", 50, 0, 100,
		"50 is the engine's normal speed, 150 words a minute. 0 is half of it, 100 is four times. Android's own speech rate is multiplied with it.");
	public static final Setting PITCH_SETTING = Setting.number("pitch", "Pitch", 50, 0, 100,
		"50 is the speaker's own pitch. Android's own pitch setting is multiplied with it.");
	public static final Setting INFLECTION = Setting.number("inflection", "Inflection", 50, 0, 100,
		"How much the pitch moves while speaking. 50 is the speaker's own, 0 is flat.");
	public static final Setting ASPIRATION_SETTING = Setting.number("aspiration", "Aspiration", 0, 0, 100,
		"Breath in the voice. 0 is the speaker's own. Near 100 is a whisper.");
	public static final Setting VOLUME = Setting.number("volume", "Volume", 100, 50, 100,
		"Loudness of the engine. 100 is full. It cannot be set below 50, so that a screen reader is never left silent; "
			+ "make speech quieter with the phone's own volume keys.");
	public static final Setting PAUSE = Setting.choice("sentencepause", "Longest pause between sentences", "400",
		new String[] {"0", "600", "400", "250", "150", "80"},
		new String[] {"As the engine makes them, about 900 milliseconds", "600 milliseconds", "400 milliseconds",
			"250 milliseconds", "150 milliseconds", "80 milliseconds"},
		"Longer pauses are cut to this. No sound is lost.");
	public static final Setting TEXT_MODE = Setting.choice("textmode", "Reading", "sentences",
		new String[] {"sentences", "words", "spell"},
		new String[] {"Whole sentences", "Word by word", "Spell every character"},
		"Word by word reads each word on its own, without sentence melody.");
	public static final Setting RULESET = Setting.choice("ruleset", "Language rules", "2.2",
		new String[] {"2.2", "1.12"},
		new String[] {"Version 2.2, the newer rules", "Version 1.12, the first rules"},
		"The two versions pronounce some words differently.");
	public static final Setting DICTIONARY_ON = Setting.toggle("dictionary_on", "Use the pronunciation dictionary", true,
		"Words in the dictionary are spoken as written there.");
	public static final Setting DICTIONARY = Setting.text("dictionary", "Pronunciation dictionary",
		"One entry on each line: word = replacement. Put an exclamation mark before the word to match capitals exactly. "
			+ "A line such as [en-US] starts entries for that language only; a line [all] ends them. Lines that start with # are notes.");

	private static final String[] SAMPLES = {
		"This is a test of the Infovox 230 voice.", "This is a test of the Infovox 230 voice.",
		"Dette er en prøve på stemmen.", "Dit is een test van de stem.", "Tämä on äänen koe.",
		"Ceci est un essai de la voix.", "Dies ist ein Test der Stimme.", "Þetta er prófun á röddinni.",
		"Questa è una prova della voce.", "Dette er en prøve på stemmen.", "Esta es una prueba de la voz.",
		"Detta är ett prov på rösten.",
	};

	private final Files files;
	private final List<VoiceInfo> voices = new ArrayList<VoiceInfo>();
	private final List<Setting> settings = new ArrayList<Setting>();
	private final Object lock = new Object(), stopLock = new Object();
	/** language * 2 + rules version, to the engine; the one used last is last */
	private final LinkedHashMap<Integer, Long> loaded = new LinkedHashMap<Integer, Long>(8, 0.75f, true);
	/** the dictionary text each engine has now */
	private final Map<Long, String> dictionaryOf = new HashMap<Long, String>();
	private long speaking;

	public EngineImpl(Files files) {
		this.files = files;
		int n = NativeEngine.languages();
		for (int lang = 0; lang < n; lang++) {
			String tag = NativeEngine.language(lang, 0), name = NativeEngine.language(lang, 1);
			// the voice of a language without a speaker's name speaks with the speaker
			// chosen in the settings, also when that choice changes later
			voices.add(voice(tag, name, "", "", lang, -1));
			for (int s = 0; s < SPEAKER_IDS.length; s++)
				voices.add(voice(tag, name, SPEAKER_IDS[s], SPEAKER_NAMES[s], lang, s));
		}
		Collections.addAll(settings, DEFAULT_SPEAKER, RATE, PITCH_SETTING, INFLECTION, ASPIRATION_SETTING, VOLUME, PAUSE,
			TEXT_MODE, RULESET, DICTIONARY_ON, DICTIONARY);
	}

	@Override
	public String name() {
		return "Infovox 230 Reborn";
	}

	@Override
	public int sampleRate() {
		return 22050;
	}

	@Override
	public List<VoiceInfo> voices() {
		return voices;
	}

	@Override
	public List<Setting> settings() {
		return settings;
	}

	@Override
	public String sampleText(VoiceInfo voice) {
		return SAMPLES[clamp(voice.language, 0, SAMPLES.length - 1)];
	}

	private static int version(Prefs prefs) {
		return "1.12".equals(choice(prefs, RULESET)) ? 1 : 0;
	}

	/** The engine for a language, loaded if need be. Call with lock held. 0: not there. */
	private long handle(int language, int version) {
		Integer key = language * 2 + version;
		Long have = loaded.get(key);
		if (have != null)
			return have;
		byte[] image = null;
		String file = NativeEngine.language(language, 2) + ".ivx", read = null;
		// rules 1.12 if asked for and there, else rules 2.2
		for (String folder : version == 1 ? new String[] {"ivx112/", "ivx22/"} : new String[] {"ivx22/"}) {
			try {
				image = files.read(folder + file);
				read = folder + file;
				break;
			} catch (IOException e) {
				// the line that would have shown why 1.0.0 to 1.0.2 were silent on phones
				DebugLog.log("ERROR: the language file " + folder + file + " cannot be read: " + e);
				image = null;
			}
		}
		if (image == null)
			return 0;
		if (loaded.size() >= MAX_LOADED) {
			Iterator<Map.Entry<Integer, Long>> oldest = loaded.entrySet().iterator();
			long old = oldest.next().getValue();
			oldest.remove();
			dictionaryOf.remove(old);
			synchronized (stopLock) {
				if (speaking == old)
					speaking = 0;
			}
			NativeEngine.close(old);
		}
		long h = NativeEngine.open();
		if (h == 0) {
			DebugLog.log("ERROR: no memory for an engine for " + read);
			return 0;
		}
		int r = NativeEngine.load(h, image);
		if (r != 0) {
			DebugLog.log("ERROR: the engine refused the language file " + read + " (" + image.length + " bytes): " + r);
			NativeEngine.close(h);
			return 0;
		}
		DebugLog.log("language " + read + " loaded, " + image.length + " bytes");
		loaded.put(key, h);
		return h;
	}

	private void dictionary(long h, VoiceInfo voice, Prefs prefs) {
		String want = isOn(prefs, DICTIONARY_ON) ? dictionaryFor(prefs.get(DICTIONARY.key, ""), voice.tag) : "";
		String have = dictionaryOf.get(h);
		if (want.equals(have == null ? "" : have))
			return;
		NativeEngine.dictClear(h);
		if (!want.isEmpty())
			NativeEngine.dictLoad(h, want.getBytes(StandardCharsets.UTF_8));
		dictionaryOf.put(h, want);
	}

	/** Rate setting 0..100 and Android's rate to percent of the engine's normal speed. */
	public static int speed(int setting, int androidRate) {
		setting = clamp(setting, 0, 100);
		double own = 100.0 * Math.pow(setting <= 50 ? 2 : 4, (setting - 50) / 50.0);
		return clamp((int) Math.round(own * Math.max(androidRate, 1) / 100.0), 2, 1000);
	}

	/**
	 * Pitch setting 0..100 (50 is the speaker's own) and Android's pitch to the engine's
	 * value. That value is linear in hertz and reaches 0 hertz at about 7.
	 */
	public static int pitch(int setting, int preset, int androidPitch) {
		int own = scale(setting, 20, preset, 100);
		double p = 6.8 + (own - 6.8) * Math.max(androidPitch, 1) / 100.0;
		return clamp((int) Math.round(p), 0, 100);
	}

	@Override
	public void prepare(VoiceInfo voice, Prefs prefs) {
		synchronized (lock) {
			long h = handle(voice.language, version(prefs));
			// the volume is the user's (full by default) from the moment the voice is loaded
			if (h != 0)
				NativeEngine.setVolume(h, number(prefs, VOLUME));
		}
	}

	@Override
	public int speak(CharSequence text, VoiceInfo voice, int rate, int pitch, boolean ranges, Prefs prefs, Output out) {
		synchronized (lock) {
			long h = handle(voice.language, version(prefs));
			if (h == 0)
				return -2;
			synchronized (stopLock) {
				speaking = h;
			}
			String mode = choice(prefs, TEXT_MODE);
			int pause = Integer.parseInt(choice(prefs, PAUSE));
			NativeEngine.config(h, CFG_TRIM_START, 1);
			NativeEngine.config(h, CFG_END_PAUSE_MS, END_PAUSE_MS);
			NativeEngine.config(h, CFG_MAX_PAUSE_MS, pause > 0 ? pause : -1);
			NativeEngine.config(h, CFG_TEXT_MODE, mode.equals("spell") ? 1 : mode.equals("words") ? 4 : 8);
			dictionary(h, voice, prefs);
			NativeEngine.setVolume(h, number(prefs, VOLUME));
			int r = NativeEngine.begin(h);
			if (r < 0)
				return r;
			int lang = voice.language, speaker = voice.speaker;
			if (speaker < 0)
				speaker = Math.max(java.util.Arrays.asList(SPEAKER_IDS).indexOf(choice(prefs, DEFAULT_SPEAKER)), 0);
			// the speaker first: setting it loads that speaker's own pitch, intonation and aspiration
			NativeEngine.set(h, SPEAKER, speaker);
			NativeEngine.set(h, PITCH, pitch(number(prefs, PITCH_SETTING), NativeEngine.preset(lang, speaker, PITCH), pitch));
			NativeEngine.set(h, INTONATION, scale(number(prefs, INFLECTION), 0, NativeEngine.preset(lang, speaker, INTONATION), 100));
			int breath = Math.max(NativeEngine.preset(lang, speaker, ASPIRATION), 0);
			NativeEngine.set(h, ASPIRATION, (int) Math.round(breath + (100 - breath) * number(prefs, ASPIRATION_SETTING) / 100.0));
			NativeEngine.set(h, SPEED, speed(number(prefs, RATE), rate));
			List<int[]> words = new ArrayList<int[]>();
			NativeEngine.Sink sink = sink(out, words);
			if (r == 0)
				r = feed(h, text, ranges && mode.equals("sentences"), words, sink);
			int ended = NativeEngine.end(h, sink);
			return r != 0 ? r : ended;
		}
	}

	@Override
	public void stop() {
		synchronized (stopLock) {
			if (speaking != 0)
				NativeEngine.abort(speaking);
		}
	}

	@Override
	public void close() {
		synchronized (lock) {
			synchronized (stopLock) {
				speaking = 0;
			}
			for (long h : loaded.values())
				NativeEngine.close(h);
			loaded.clear();
			dictionaryOf.clear();
		}
	}
}
