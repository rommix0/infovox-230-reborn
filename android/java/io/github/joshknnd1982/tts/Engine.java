package io.github.joshknnd1982.tts;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * What the Android side needs from a speech engine: its voices, its settings and a
 * call that speaks. EngineImpl (one per engine, in this folder) fills it in.
 *
 * No Android classes are used here or in EngineImpl, so both run in a desktop Java
 * with the real engine (android/test).
 */
public abstract class Engine {
	/** A voice as Android sees it. */
	public static final class VoiceInfo {
		/** Stable name, such as "en-US-male". */
		public String name;
		/** Shown to people, such as "American English, Male". */
		public String label;
		/** "en-US" */
		public String tag;
		public Locale locale;
		/** Three-letter codes, as the Android speech service uses them. */
		public String iso3Language, iso3Country;
		/** Lower case, "" when the engine has one voice for each language. */
		public String variant;
		/** The engine's language number, and its speaker number (0 if none). */
		public int language, speaker;
	}

	/** One setting of the engine, enough to build a settings screen from. */
	public static final class Setting {
		public static final int NUMBER = 0, CHOICE = 1, SWITCH = 2, TEXT = 3;
		public int type;
		public String key, title, help, def;
		/** NUMBER: the lowest and highest value. */
		public int min, max;
		/** CHOICE: the stored values and what is shown for them. */
		public String[] values, labels;

		public static Setting number(String key, String title, int def, int min, int max, String help) {
			Setting s = new Setting();
			s.type = NUMBER;
			s.key = key;
			s.title = title;
			s.def = String.valueOf(def);
			s.min = min;
			s.max = max;
			s.help = help;
			return s;
		}

		public static Setting choice(String key, String title, String def, String[] values, String[] labels, String help) {
			Setting s = new Setting();
			s.type = CHOICE;
			s.key = key;
			s.title = title;
			s.def = def;
			s.values = values;
			s.labels = labels;
			s.help = help;
			return s;
		}

		public static Setting toggle(String key, String title, boolean def, String help) {
			Setting s = new Setting();
			s.type = SWITCH;
			s.key = key;
			s.title = title;
			s.def = String.valueOf(def);
			s.help = help;
			return s;
		}

		public static Setting text(String key, String title, String help) {
			Setting s = new Setting();
			s.type = TEXT;
			s.key = key;
			s.title = title;
			s.def = "";
			s.help = help;
			return s;
		}
	}

	/** The stored settings: every value as text, or def when it was never set. */
	public interface Prefs {
		String get(String key, String def);
	}

	/** The files packed with the app (language files). */
	public interface Files {
		byte[] read(String name) throws IOException;
	}

	/** Where speech goes. Both are called on the speaking thread, in stream order. */
	public interface Output {
		/** 16-bit mono samples, low byte first, in data[0..length). Return true to stop. */
		boolean audio(byte[] data, int length);

		/** The word at text[start..end) is spoken next. */
		void range(int start, int end);
	}

	public abstract String name();

	public abstract int sampleRate();

	public abstract List<VoiceInfo> voices();

	public abstract List<Setting> settings();

	/** A sentence in the language of the voice, for the test button of Android's settings. */
	public abstract String sampleText(VoiceInfo voice);

	/** Get the voice ready ahead of the first speech (may take a moment; any thread). */
	public abstract void prepare(VoiceInfo voice, Prefs prefs);

	/**
	 * Speak text. rate and pitch are Android's: percent, 100 is the user's normal.
	 * Returns 0 when all was spoken, 1 when stopped, a negative number on an error.
	 */
	public abstract int speak(CharSequence text, VoiceInfo voice, int rate, int pitch, boolean ranges, Prefs prefs, Output out);

	/** Stop the speech in progress. Any thread; returns at once. */
	public abstract void stop();

	public abstract void close();

	// ---- helpers for the engines ----------------------------------------------------------

	public static int clamp(int value, int low, int high) {
		return value < low ? low : value > high ? high : value;
	}

	public static int number(Prefs prefs, Setting s) {
		try {
			return clamp(Integer.parseInt(prefs.get(s.key, s.def).trim()), s.min, s.max);
		} catch (NumberFormatException e) {
			return Integer.parseInt(s.def);
		}
	}

	public static boolean isOn(Prefs prefs, Setting s) {
		return "true".equals(prefs.get(s.key, s.def));
	}

	public static String choice(Prefs prefs, Setting s) {
		String v = prefs.get(s.key, s.def);
		for (String known : s.values)
			if (known.equals(v))
				return v;
		return s.def;
	}

	/** 0..100 to low..high, with 50 at middle. */
	public static int scale(int value, int low, int middle, int high) {
		value = clamp(value, 0, 100);
		if (value <= 50)
			return (int) Math.round(low + (middle - low) * value / 50.0);
		return (int) Math.round(middle + (high - middle) * (value - 50) / 50.0);
	}

	public static byte[] utf8(CharSequence text, int start, int end) {
		return text.subSequence(start, end).toString().getBytes(StandardCharsets.UTF_8);
	}

	public static VoiceInfo voice(String tag, String languageName, String variant, String variantName, int language, int speaker) {
		VoiceInfo v = new VoiceInfo();
		v.tag = tag;
		v.locale = Locale.forLanguageTag(tag);
		v.iso3Language = v.locale.getISO3Language();
		v.iso3Country = v.locale.getISO3Country();
		v.variant = variant;
		v.name = variant.isEmpty() ? tag : tag + "-" + variant;
		v.label = variant.isEmpty() ? languageName : languageName + ", " + variantName;
		v.language = language;
		v.speaker = speaker;
		return v;
	}

	/**
	 * Give text to the engine. With ranges, a mark goes before every word, and the
	 * word's place in the text is kept in words (two numbers for each mark: start, end),
	 * so that the sink can report it when the mark comes back. The text reaches the
	 * engine in the same pieces either way: one for each word with the blanks after it.
	 */
	public static int feed(long handle, CharSequence text, boolean ranges, List<int[]> words, NativeEngine.Sink sink) {
		int n = text.length(), i = 0, piece = 0, r = 0;
		if (!ranges)
			return n == 0 ? 0 : NativeEngine.text(handle, utf8(text, 0, n), sink);
		while (i < n && r == 0) {
			while (i < n && Character.isWhitespace(text.charAt(i)))
				i++;
			int token = i;
			while (i < n && !Character.isWhitespace(text.charAt(i)))
				i++;
			if (token == i)
				break;
			int a = token, b = i;
			while (a < i && !Character.isLetterOrDigit(text.charAt(a)))
				a++;
			while (b > a && !Character.isLetterOrDigit(text.charAt(b - 1)))
				b--;
			if (a < b) {
				words.add(new int[] {a, b});
				r = NativeEngine.mark(handle, words.size() - 1, sink);
			}
			while (i < n && Character.isWhitespace(text.charAt(i)))
				i++;
			if (r == 0)
				r = NativeEngine.text(handle, utf8(text, piece, i), sink);
			piece = i;
		}
		if (r == 0 && piece < n)
			r = NativeEngine.text(handle, utf8(text, piece, n), sink);
		return r;
	}

	/** The sink for one utterance: audio to the output, marks as word ranges. */
	public static NativeEngine.Sink sink(final Output out, final List<int[]> words) {
		return new NativeEngine.Sink() {
			@Override
			public boolean audio(byte[] data, int length) {
				return out.audio(data, length);
			}

			@Override
			public void mark(int id) {
				if (id >= 0 && id < words.size())
					out.range(words.get(id)[0], words.get(id)[1]);
			}
		};
	}

	private static boolean sameLanguage(VoiceInfo v, String language) {
		return language.equalsIgnoreCase(v.iso3Language) || language.equalsIgnoreCase(v.locale.getLanguage());
	}

	private static boolean sameCountry(VoiceInfo v, String country) {
		return country != null && !country.isEmpty()
			&& (country.equalsIgnoreCase(v.iso3Country) || country.equalsIgnoreCase(v.locale.getCountry()));
	}

	/**
	 * The voice for what Android asks for, or null. Codes are three letters, or two.
	 * The language decides; the country chooses between two kinds of one language
	 * (without one, the first kind is taken); then the variant asked for, else the
	 * first voice of the language.
	 */
	public static VoiceInfo find(List<VoiceInfo> voices, String language, String country, String variant) {
		int lang = -1;
		if (language == null || language.isEmpty())
			return null;
		for (VoiceInfo v : voices) {
			if (!sameLanguage(v, language))
				continue;
			if (lang < 0)
				lang = v.language;
			if (sameCountry(v, country)) {
				lang = v.language;
				break;
			}
		}
		if (lang < 0)
			return null;
		VoiceInfo first = null;
		for (VoiceInfo v : voices) {
			if (v.language != lang)
				continue;
			if (first == null)
				first = v;
			if (variant != null && !variant.isEmpty() && variant.equalsIgnoreCase(v.variant))
				return v;
		}
		return first;
	}

	/** How well the engine covers a locale: 0 language, 1 and country, 2 and variant, -2 none (Android's numbers). */
	public static int available(List<VoiceInfo> voices, String language, String country, String variant) {
		int best = -2;
		if (language == null || language.isEmpty())
			return best;
		for (VoiceInfo v : voices) {
			if (!sameLanguage(v, language))
				continue;
			best = Math.max(best, 0);
			if (!sameCountry(v, country))
				continue;
			best = Math.max(best, 1);
			if (variant != null && !variant.isEmpty() && variant.equalsIgnoreCase(v.variant))
				return 2;
		}
		return best;
	}

	public static VoiceInfo byName(List<VoiceInfo> voices, String name) {
		if (name != null)
			for (VoiceInfo v : voices)
				if (v.name.equalsIgnoreCase(name))
					return v;
		return null;
	}

	/**
	 * The entries of a dictionary text that hold for a language. A line such as
	 * [en-US] or [en] starts entries for that language only; a line [all] ends them.
	 */
	public static String dictionaryFor(String text, String tag) {
		StringBuilder out = new StringBuilder();
		boolean use = true;
		String primary = tag.split("-")[0];
		for (String line : lines(text)) {
			String s = line.trim();
			if (s.length() > 2 && s.charAt(0) == '[' && s.charAt(s.length() - 1) == ']' && s.indexOf('=') < 0) {
				String section = s.substring(1, s.length() - 1).trim();
				use = section.equalsIgnoreCase("all") || section.equalsIgnoreCase(tag) || section.equalsIgnoreCase(primary);
				continue;
			}
			if (use)
				out.append(line).append('\n');
		}
		return out.toString();
	}

	public static List<String> lines(String text) {
		List<String> out = new ArrayList<String>();
		for (String line : text.split("\r\n|\r|\n", -1))
			out.add(line);
		return out;
	}
}
