import android.content.res.AssetManager;
import android.os.Build;
import android.preference.PreferenceManager;
import android.speech.tts.SynthesisCallback;
import android.speech.tts.SynthesisRequest;
import android.speech.tts.TextToSpeech;
import android.speech.tts.Voice;

import io.github.joshknnd1982.tts.DebugLog;
import io.github.joshknnd1982.tts.Engine;
import io.github.joshknnd1982.tts.TtsService;
import io.github.joshknnd1982.tts.Watchdog;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * Tests of the Android code without a phone: the app's real Java classes, the real
 * native layer and the real engine, in a desktop Java, with stand-ins for Android's
 * own classes (fakeandroid/). Run it with android/test/run_desktop.sh.
 *
 * The same file serves both engines; edit it in infovox-230-reborn.
 */
public class DesktopTest {
	static int checks, failures;
	static Engine engine;
	static boolean ivx;
	static int rate;
	static final Map<String, Object> stored = PreferenceManager.stored;
	static Service app;
	static final String LONG = "This is a long sentence that keeps the engine busy for quite a while. ";

	static void check(boolean ok, String what) {
		checks++;
		if (!ok) {
			failures++;
			System.out.println("FAIL: " + what);
		}
	}

	static int peak(byte[] audio) {
		int most = 0;
		for (int i = 0; i + 1 < audio.length; i += 2)
			most = Math.max(most, Math.abs((short) ((audio[i] & 0xff) | (audio[i + 1] << 8))));
		return most;
	}

	static String repeat(String s, int times) {
		StringBuilder out = new StringBuilder();
		for (int i = 0; i < times; i++)
			out.append(s);
		return out.toString();
	}

	static boolean near(int a, int b) {
		return Math.abs(a - b) <= Math.max(a, b) / 20;
	}

	/** What one call of Engine.speak gave. */
	static class Heard implements Engine.Output {
		final ByteArrayOutputStream audio = new ByteArrayOutputStream();
		final List<int[]> ranges = new ArrayList<int[]>(); // start, end, bytes of audio before it
		final long begun = System.nanoTime();
		long first;
		int stopAt = -1, result;

		@Override
		public boolean audio(byte[] data, int length) {
			if (first == 0)
				first = System.nanoTime();
			audio.write(data, 0, length);
			return stopAt >= 0 && audio.size() >= stopAt;
		}

		@Override
		public void range(int start, int end) {
			ranges.add(new int[] {start, end, audio.size()});
		}

		byte[] bytes() {
			return audio.toByteArray();
		}

		int size() {
			return audio.size();
		}

		long ms() {
			return size() * 500L / rate;
		}
	}

	static Engine.VoiceInfo voice(String name) {
		Engine.VoiceInfo v = Engine.byName(engine.voices(), name);
		if (v == null)
			throw new IllegalStateException("no voice " + name);
		return v;
	}

	static Heard speak(String text, String voiceName, int androidRate, int androidPitch, boolean ranges) {
		Heard h = new Heard();
		h.result = engine.speak(text, voice(voiceName), androidRate, androidPitch, ranges, TtsService.prefs(app), h);
		return h;
	}

	static Heard speak(String text) {
		return speak(text, "en-US", 100, 100, false);
	}

	/** Speak text with one setting changed, then put the setting back. */
	static Heard with(String key, Object value, String text) {
		stored.put(key, value);
		Heard h = speak(text);
		stored.remove(key);
		return h;
	}

	// ---- the engine through Engine and EngineImpl ---------------------------------------------

	static void testVoices() {
		List<Engine.VoiceInfo> voices = engine.voices();
		check(voices.size() == (ivx ? 72 : 6), "number of voices: " + voices.size());
		Set<String> names = new HashSet<String>();
		for (Engine.VoiceInfo v : voices) {
			names.add(v.name);
			check(v.iso3Language.length() == 3 && v.iso3Country.length() == 3, v.name + ": three-letter codes " + v.iso3Language + " " + v.iso3Country);
			check(!v.label.isEmpty() && v.locale != null, v.name + " has a label and a locale");
		}
		check(names.size() == voices.size(), "voice names are unique");
		check("en-US".equals(Engine.find(voices, "eng", "USA", "").name), "eng-USA is the voice en-US");
		check("en-US".equals(Engine.find(voices, "en", "US", null).name), "two-letter codes work too");
		check(Engine.find(voices, "deu", "", "").tag.equals("de-DE"), "deu without a country is German");
		check(Engine.find(voices, "zzz", "", "") == null && Engine.find(voices, "", "", "") == null && Engine.find(voices, null, null, null) == null,
			"an unknown language has no voice");
		check(Engine.available(voices, "eng", "USA", "") == 1 && Engine.available(voices, "eng", "", "") == 0
			&& Engine.available(voices, "eng", "FRA", "") == 0 && Engine.available(voices, "zzz", "", "") == -2
			&& Engine.available(voices, null, null, null) == -2, "how well a locale is covered");
		check(Engine.find(voices, "eng", "FRA", "").tag.equals("en-US"), "English of a country the engine lacks is the first English");
		if (ivx) {
			check("en-GB-female".equals(Engine.find(voices, "eng", "GBR", "female").name), "eng-GBR-female is the voice en-GB-female");
			check("en-GB".equals(Engine.find(voices, "eng", "GBR", "").name), "eng-GBR is British English");
			check("sv-SE".equals(Engine.find(voices, "swe", "SWE", "nobody").name), "an unknown variant gives the language's own voice");
			check(Engine.available(voices, "eng", "GBR", "Female") == 2 && Engine.available(voices, "eng", "GBR", "nobody") == 1, "variants are speakers");
		}
		Set<String> keys = new HashSet<String>();
		for (Engine.Setting s : engine.settings()) {
			keys.add(s.key);
			check(!s.title.isEmpty() && !s.help.isEmpty() && s.def != null, "setting " + s.key + " has a title, a help text and a first value");
			if (s.type == Engine.Setting.CHOICE)
				check(s.values.length == s.labels.length && Arrays.asList(s.values).contains(s.def), "setting " + s.key + ": its first value is one of its choices");
			if (s.type == Engine.Setting.NUMBER)
				check(Integer.parseInt(s.def) >= s.min && Integer.parseInt(s.def) <= s.max, "setting " + s.key + ": its first value is in range");
		}
		check(keys.size() == engine.settings().size(), "setting keys are unique");
	}

	static void testLanguages() {
		String seen = "";
		for (Engine.VoiceInfo v : engine.voices()) {
			if (seen.equals(v.tag))
				continue;
			seen = v.tag;
			Heard h = speak(engine.sampleText(v), v.name, 100, 100, true);
			check(h.result == 0 && h.ms() > 500 && peak(h.bytes()) > 1000,
				v.tag + ": the sample sentence is spoken (" + h.ms() + " ms, result " + h.result + ")");
			check(h.ranges.size() >= 3, v.tag + ": its words are reported (" + h.ranges.size() + ")");
		}
		// back to the first language: an engine that was put away is loaded again
		Heard h = speak("Hello again.");
		check(h.result == 0 && h.ms() > 300, "the first language again");
	}

	static void testRanges() {
		String text = "The quick brown fox, they say, jumps over the lazy dog. It works!  Yes.";
		String[] words = {"The", "quick", "brown", "fox", "they", "say", "jumps", "over", "the", "lazy", "dog", "It", "works", "Yes"};
		Heard h = speak(text, "en-US", 100, 100, true);
		List<String> got = new ArrayList<String>();
		boolean rising = true;
		int last = -1;
		for (int[] r : h.ranges) {
			got.add(text.substring(r[0], r[1]));
			rising &= r[2] >= last;
			last = r[2];
		}
		check(got.equals(Arrays.asList(words)), "each word is reported once, in order: " + got);
		check(rising && h.ranges.get(0)[2] == 0 && last < h.size(), "at rising places in the audio, the first at the start, the last before the end");
		check(h.ranges.get(4)[2] > h.ranges.get(1)[2], "words in the middle are reported in the middle");
		Heard plain = speak(text);
		check(plain.ranges.isEmpty(), "no words are reported when none are wanted");
		check(near(plain.size(), h.size()), "reporting words does not change the speech: " + h.ms() + " ms with, " + plain.ms() + " ms without");
		Heard empty = speak("", "en-US", 100, 100, true);
		check(empty.result == 0 && empty.size() == 0, "no text: no audio, no error");
		Heard blank = speak("  \n ", "en-US", 100, 100, true);
		check(blank.result == 0 && blank.ranges.isEmpty(), "blanks only: no words");
		Heard signs = speak("... !!! --- 42 ...", "en-US", 100, 100, true);
		check(signs.result == 0 && signs.ranges.size() == 1 && signs.ranges.get(0)[0] == 12, "signs are not words, a number is");
	}

	static void testStop() throws Exception {
		final String text = repeat(LONG, 40);
		Heard whole = speak(repeat(LONG, 2));
		long worst = 0;
		int hits = 0;
		for (int i = 0; i < 20; i++) {
			final long[] stopped = {0};
			final int wait = 3 + i * 4;
			Thread stopper = new Thread() {
				@Override
				public void run() {
					try {
						Thread.sleep(wait);
					} catch (InterruptedException e) {
						return;
					}
					stopped[0] = System.nanoTime();
					engine.stop();
				}
			};
			stopper.start();
			Heard h = speak(text, "en-US", 100, 100, i % 2 == 0);
			long returned = System.nanoTime();
			stopper.join();
			// the engine is fast: a text it finished before the stop came is not stopped
			check(h.result == 1 || (h.result == 0 && stopped[0] > returned), "a stop from another thread ends the speech: result " + h.result);
			if (h.result == 1) {
				hits++;
				worst = Math.max(worst, returned - stopped[0]);
			}
			Heard after = speak(repeat(LONG, 2));
			check(after.result == 0 && near(after.size(), whole.size()), "speech after a stop is whole");
		}
		check(hits >= 5 && worst < 100000000L, "speak returns soon after stop: worst " + worst / 1000000.0 + " ms, " + hits + " of 20 stopped");
		System.out.println("  speak returns after stop: worst " + Math.round(worst / 10000.0) / 100.0 + " ms (" + hits + " of 20 stopped while speaking)");
		Heard h = new Heard();
		h.stopAt = 4000;
		h.result = engine.speak(text, voice("en-US"), 100, 100, true, TtsService.prefs(app), h);
		check(h.result == 1 && h.size() >= 4000 && h.size() < 4000 + 16384, "the output can stop the speech: result " + h.result + ", " + h.size() + " bytes");
		engine.stop();
		engine.stop();
		Heard after = speak(repeat(LONG, 2));
		check(after.result == 0 && near(after.size(), whole.size()), "a stop with nothing speaking does not harm the next speech");
	}

	static void testLatency() {
		List<Long> times = new ArrayList<Long>();
		for (String text : new String[] {"a", "Hello.", repeat("The quick brown fox jumps over the lazy dog. ", 6)})
			for (int i = 0; i < 7; i++) {
				Heard h = new Heard();
				h.stopAt = 1;
				h.result = engine.speak(text, voice("en-US"), 100, 100, true, TtsService.prefs(app), h);
				times.add(h.first - h.begun);
			}
		java.util.Collections.sort(times);
		long worst = times.get(times.size() - 1);
		check(worst < 100000000L, "first audio soon after speak: worst " + worst / 1000000.0 + " ms");
		System.out.println("  first audio after speak: median " + Math.round(times.get(times.size() / 2) / 10000.0) / 100.0 + " ms, worst "
			+ Math.round(worst / 10000.0) / 100.0 + " ms (this computer; a phone is slower)");
	}

	static void testSettings() {
		String text = "The quick brown fox jumps over the lazy dog.";
		Heard base = speak(text);
		check(base.result == 0 && base.ms() > 1000, "plain speech: " + base.ms() + " ms");
		Heard fast = with("rate", "80", text), slow = with("rate", "20", text);
		check(fast.size() < base.size() * 0.8 && slow.size() > base.size() * 1.2, "the rate setting: " + slow.ms() + ", " + base.ms() + ", " + fast.ms() + " ms");
		Heard twice = speak(text, "en-US", 200, 100, false), half = speak(text, "en-US", 50, 100, false);
		check(twice.size() < base.size() * 0.7 && half.size() > base.size() * 1.4, "Android's speech rate: " + half.ms() + ", " + base.ms() + ", " + twice.ms() + " ms");
		Heard top = speak(text, "en-US", 100000, 100, false), bottom = speak("Hi.", "en-US", 1, 100, false);
		check(top.result == 0 && top.size() > 0 && bottom.result == 0 && bottom.size() > 0, "rates far out of range are held to the engine's limits");
		check(!Arrays.equals(with("pitch", "80", text).bytes(), base.bytes()), "the pitch setting changes the voice");
		check(!Arrays.equals(speak(text, "en-US", 100, 160, false).bytes(), base.bytes()), "Android's pitch changes the voice");
		check(speak(text, "en-US", 100, 1, false).result == 0 && speak(text, "en-US", 100, 5000, false).result == 0, "pitches far out of range are held to the engine's limits");
		check(!Arrays.equals(with("inflection", "0", text).bytes(), base.bytes()), "the inflection setting changes the voice");
		Heard quiet = with("volume", "50", text);
		double ratio = peak(quiet.bytes()) / (double) peak(base.bytes());
		check(ratio > 0.4 && ratio < 0.6, "volume 50 halves the level: " + peak(quiet.bytes()) + " and " + peak(base.bytes()));
		String two = "First sentence. Second sentence. Third sentence.";
		Heard own = with("sentencepause", "0", two), cut = with("sentencepause", ivx ? "80" : "60", two);
		check(cut.size() < own.size() && cut.result == 0, "longest pause between sentences: " + cut.ms() + " ms, the engine's own " + own.ms() + " ms");
		// values that cannot be: the first value is used, or the nearest allowed
		Heard bad = with("rate", "fast", text), high = with("rate", "900", text);
		check(near(bad.size(), base.size()), "a rate that is no number counts as the first value");
		check(near(high.size(), with("rate", "100", text).size()), "a rate above the range counts as the highest");
		check(with("sentencepause", "17", text).result == 0, "a choice that does not exist counts as the first value");
		if (ivx)
			testInfovox(text, base);
		else
			testKeynote(text, base);
		Heard odd = speak("Café naïve “quoted” — dash … 日本語 \u0000\u0007 €5 😀", "en-US", 100, 100, true);
		check(odd.result == 0 && peak(odd.bytes()) > 1000, "accents, typographic signs and characters the engine lacks do not stop it");
	}

	static void testInfovox(String text, Heard base) {
		Heard male = speak(text, "en-US-male", 100, 100, false), female = speak(text, "en-US-female", 100, 100, false);
		check(!Arrays.equals(male.bytes(), female.bytes()) && female.result == 0, "speakers differ");
		for (String speaker : new String[] {"giant", "child", "zombie"})
			check(speak(text, "en-GB-" + speaker, 100, 100, false).ms() > 1000, "speaker " + speaker + " speaks");
		check(with("speaker", "child", text).ms() > 1000, "the speaker setting is used for the voice without a speaker's name");
		check(!Arrays.equals(with("aspiration", "95", text).bytes(), base.bytes()), "the aspiration setting changes the voice");
		Heard spelled = with("textmode", "spell", "strength");
		Heard word = speak("strength");
		check(spelled.size() > word.size() * 1.3, "spelling: " + spelled.ms() + " ms, the word " + word.ms() + " ms");
		check(with("textmode", "words", text).result == 0, "word by word reading speaks");
		Heard old = with("ruleset", "1.12", text);
		check(old.result == 0 && old.ms() > 1000, "the rules of version 1.12 speak: " + old.ms() + " ms");
		check(speak(text).result == 0, "and the rules of version 2.2 again");
		// the dictionary
		String dictionary = "# a note\nxyzzy = one two three four five six seven\n[sv-SE]\nplugh = ett ett ett ett ett ett ett\n[all]\n!Qwert = hello hello hello hello\n";
		String english = Engine.dictionaryFor(dictionary, "en-US");
		check(english.contains("xyzzy") && english.contains("Qwert") && !english.contains("plugh") && !english.contains("["),
			"the dictionary for English leaves out the Swedish part");
		check(Engine.dictionaryFor(dictionary, "sv-SE").contains("plugh"), "the dictionary for Swedish has the Swedish part");
		Heard without = speak("xyzzy");
		stored.put("dictionary", dictionary);
		Heard withIt = speak("xyzzy");
		check(withIt.size() > without.size() * 1.5, "a dictionary entry is used: " + withIt.ms() + " ms, without it " + without.ms() + " ms");
		Heard inEnglish = speak("plugh"), inSwedish = speak("plugh", "sv-SE", 100, 100, false);
		check(inSwedish.size() > inEnglish.size() * 1.5, "an entry for Swedish is used in Swedish only: " + inSwedish.ms() + " ms, in English " + inEnglish.ms() + " ms");
		stored.put("dictionary_on", Boolean.FALSE);
		Heard off = speak("xyzzy");
		check(off.size() < withIt.size() * 0.7, "with the dictionary switched off the entry is not used");
		stored.remove("dictionary_on");
		stored.remove("dictionary");
		Heard gone = speak("xyzzy");
		check(gone.size() < withIt.size() * 0.7, "with the dictionary emptied the entry is gone");
	}

	static void testKeynote(String text, Heard base) {
		for (String[] change : new String[][] {{"headsize", "3"}, {"excitation", "6"}, {"unvoiced", "90"}})
			check(!Arrays.equals(with(change[0], change[1], text).bytes(), base.bytes()), "the setting " + change[0] + " changes the voice");
		String abbreviations = "Dr. Smith lives on Main St. in the U.S.A.";
		check(!Arrays.equals(with("abbreviations", Boolean.FALSE, abbreviations).bytes(), speak(abbreviations).bytes()), "expand abbreviations changes the speech");
		String phrase = "When the sun rises over the mountains the birds begin to sing and the people of the village wake up and go to work in the fields";
		check(!Arrays.equals(with("phrases", Boolean.FALSE, phrase).bytes(), speak(phrase).bytes()), "phrase prediction changes the speech");
		check(!Arrays.equals(with("numbers", Boolean.TRUE, "1234567").bytes(), speak("1234567").bytes()), "group long numbers changes the speech");
		Heard asText = speak("[r200] slow"), obeyed = with("commands", Boolean.TRUE, "[r200] slow");
		check(!Arrays.equals(asText.bytes(), obeyed.bytes()) && Arrays.equals(speak("[r200] slow").bytes(), asText.bytes()),
			"engine commands in the text are obeyed only when allowed, and do not stay on");
		for (Engine.VoiceInfo v : engine.voices())
			check(speak("1 2 3.", v.name, 100, 100, false).result == 0, v.name + " speaks");
		check(Arrays.equals(speak(text).bytes(), base.bytes()), "after all of that, plain speech is the same as before, to the sample");
	}

	// ---- the service, as Android calls it --------------------------------------------------------

	/** TtsService with its protected methods opened for the test. */
	static class Service extends TtsService {
		int available(String l, String c, String v) {
			return onIsLanguageAvailable(l, c, v);
		}

		String[] language() {
			return onGetLanguage();
		}

		int load(String l, String c, String v) {
			return onLoadLanguage(l, c, v);
		}

		void stop() {
			onStop();
		}

		void synthesize(SynthesisRequest request, SynthesisCallback callback) {
			onSynthesizeText(request, callback);
		}
	}

	/** Follows the rules of Android's own callback (PlaybackSynthesisCallback). */
	static class Callback implements SynthesisCallback {
		int max = 8192, sampleRate, format, channels, errorCode, biggest, callsAfterStop;
		boolean started, finished, failed;
		volatile boolean stopped;
		final ByteArrayOutputStream audio = new ByteArrayOutputStream();
		final List<int[]> ranges = new ArrayList<int[]>(); // frames given, start, end, frames delivered then
		final List<String> faults = new ArrayList<String>();
		final long begun = System.nanoTime();
		volatile long first;

		@Override
		public int getMaxBufferSize() {
			return max;
		}

		@Override
		public int start(int sampleRateInHz, int audioFormat, int channelCount) {
			if (stopped)
				return TextToSpeech.ERROR;
			if (started)
				faults.add("start twice");
			started = true;
			sampleRate = sampleRateInHz;
			format = audioFormat;
			channels = channelCount;
			return TextToSpeech.SUCCESS;
		}

		@Override
		public int audioAvailable(byte[] buffer, int offset, int length) {
			if (stopped) {
				callsAfterStop++;
				return TextToSpeech.ERROR;
			}
			if (!started || finished)
				faults.add("audio before start or after done");
			if (length <= 0 || length > max || (length & 1) != 0 || offset < 0 || offset + length > buffer.length)
				faults.add("bad block: offset " + offset + ", length " + length);
			if (first == 0)
				first = System.nanoTime();
			biggest = Math.max(biggest, length);
			audio.write(buffer, offset, length);
			return TextToSpeech.SUCCESS;
		}

		@Override
		public int done() {
			if (stopped)
				return TextToSpeech.ERROR;
			// done() after error() is allowed: Android's own thread calls it once
			// onSynthesizeText returns (TextToSpeechService.SynthesisSpeechItem.playImpl)
			if (!started || finished)
				faults.add("done before start or twice");
			finished = true;
			return TextToSpeech.SUCCESS;
		}

		@Override
		public void error() {
			error(TextToSpeech.ERROR_SYNTHESIS);
		}

		@Override
		public void error(int code) {
			if (finished)
				faults.add("error after done");
			failed = true;
			errorCode = code;
		}

		@Override
		public boolean hasStarted() {
			return started;
		}

		@Override
		public boolean hasFinished() {
			return finished;
		}

		@Override
		public void rangeStart(int markerInFrames, int start, int end) {
			if (!started || finished)
				faults.add("range before start or after done");
			ranges.add(new int[] {markerInFrames, start, end, audio.size() / 2});
		}
	}

	static SynthesisRequest request(String text, String voiceName, String language, String country, String variant) {
		SynthesisRequest r = new SynthesisRequest();
		r.text = text;
		r.voiceName = voiceName;
		r.language = language;
		r.country = country;
		r.variant = variant;
		return r;
	}

	static Callback run(Service service, SynthesisRequest request, int max) {
		Callback c = new Callback();
		c.max = max;
		service.synthesize(request, c);
		return c;
	}

	static void testService() throws Exception {
		Locale.setDefault(new Locale("de", "DE"));
		final Service service = new Service();
		service.onCreate();
		check(Arrays.equals(service.language(), new String[] {"deu", "DEU", ""}), "the service starts with the phone's language: " + Arrays.toString(service.language()));
		check(service.available("eng", "USA", "") == TextToSpeech.LANG_COUNTRY_AVAILABLE && service.available("eng", "", "") == TextToSpeech.LANG_AVAILABLE
			&& service.available("jpn", "JPN", "") == TextToSpeech.LANG_NOT_SUPPORTED, "onIsLanguageAvailable");
		check(service.load("fra", "FRA", "") == TextToSpeech.LANG_COUNTRY_AVAILABLE && service.language()[0].equals("fra"), "onLoadLanguage changes the language");
		check(service.load("jpn", "JPN", "") == TextToSpeech.LANG_NOT_SUPPORTED && service.language()[0].equals("fra"), "a language the engine lacks changes nothing");
		List<Voice> voices = service.onGetVoices();
		check(voices.size() == engine.voices().size() && voices.get(0).getName().equals("en-US") && voices.get(0).getLocale().equals(Locale.US),
			"onGetVoices: " + voices.size() + " voices");
		check(service.onIsValidVoiceName("en-US") == TextToSpeech.SUCCESS && service.onIsValidVoiceName("nobody") == TextToSpeech.ERROR
			&& service.onIsValidVoiceName(null) == TextToSpeech.ERROR, "onIsValidVoiceName");
		check(service.onLoadVoice("it-IT") == TextToSpeech.SUCCESS && service.language()[0].equals("ita") && service.onLoadVoice("nobody") == TextToSpeech.ERROR, "onLoadVoice");
		check("nl-NL".equals(service.onGetDefaultVoiceNameFor("nld", "NLD", "")) && service.onGetDefaultVoiceNameFor("jpn", "", "") == null, "onGetDefaultVoiceNameFor");

		String text = "The quick brown fox jumps over the lazy dog. It works.";
		Callback c = run(service, request(text, "", "eng", "USA", ""), 8192);
		check(c.faults.isEmpty(), "the callback is used by its rules: " + c.faults);
		check(c.started && c.finished && !c.failed, "start, audio, done");
		check(c.sampleRate == rate && c.format == 2 && c.channels == 1, "audio format: " + c.sampleRate + " Hz, 16 bit, mono");
		check(c.audio.size() > rate && peak(c.audio.toByteArray()) > 1000, "audio arrives: " + c.audio.size() * 500L / rate + " ms");
		check(c.ranges.size() == 11, "each word is reported to Android: " + c.ranges.size());
		boolean exact = true;
		for (int[] r : c.ranges)
			exact &= r[0] == r[3];
		check(exact && c.ranges.size() > 10 && text.substring(c.ranges.get(1)[1], c.ranges.get(1)[2]).equals("quick") && c.ranges.get(0)[0] == 0
			&& c.ranges.get(10)[0] > c.ranges.get(5)[0], "each with the place in the audio where it starts");
		Heard direct = speak(text, "en-US", 100, 100, true);
		check(near(direct.size(), c.audio.size()), "the service gives the engine's audio: " + c.audio.size() + " and " + direct.size() + " bytes");
		if (!ivx)
			check(Arrays.equals(direct.bytes(), c.audio.toByteArray()), "the same to the sample");

		Callback small = run(service, request(text, "", "eng", "USA", ""), 300);
		check(small.faults.isEmpty() && small.biggest <= 300 && small.finished, "no block is larger than Android allows: largest " + small.biggest + " of 300");
		check(near(small.audio.size(), c.audio.size()), "and nothing is lost by cutting blocks");
		if (!ivx)
			check(Arrays.equals(small.audio.toByteArray(), c.audio.toByteArray()), "the same to the sample");

		Build.VERSION.SDK_INT = 25;
		Callback old = run(service, request(text, "", "eng", "USA", ""), 8192);
		Build.VERSION.SDK_INT = 35;
		check(old.finished && old.ranges.isEmpty() && old.audio.size() > rate, "before Android 8 no words are reported, and it speaks");

		SynthesisRequest quick = request(text, "", "eng", "USA", "");
		quick.speechRate = 300;
		Callback q = run(service, quick, 8192);
		check(q.finished && q.audio.size() < c.audio.size() * 0.6, "the request's speech rate is used: " + q.audio.size() + " and " + c.audio.size() + " bytes");
		SynthesisRequest highPitch = request(text, "", "eng", "USA", "");
		highPitch.pitch = 180;
		check(!Arrays.equals(run(service, highPitch, 8192).audio.toByteArray(), c.audio.toByteArray()), "the request's pitch is used");

		Callback german = run(service, request("Eins zwei drei.", "de-DE", "eng", "USA", ""), 8192);
		Heard germanDirect = speak("Eins zwei drei.", "de-DE", 100, 100, true);
		check(german.finished && near(german.audio.size(), germanDirect.size()), "a voice name in the request wins over its language");
		Callback unknown = run(service, request("Hello.", "nobody", "jpn", "JPN", ""), 8192);
		check(unknown.finished && !unknown.failed && unknown.faults.isEmpty() && peak(unknown.audio.toByteArray()) > 1000,
			"a language the engine lacks is spoken with the voice in use, not refused");
		Callback byLanguage = run(service, request("Hello.", "nobody", "eng", "GBR", ""), 8192);
		check(byLanguage.finished && byLanguage.audio.size() > 0, "an unknown voice name falls back to the request's language");
		Callback nothing = run(service, request("", "", "eng", "USA", ""), 8192);
		check(nothing.finished && nothing.faults.isEmpty() && nothing.audio.size() == 0, "an empty request is done at once");
		check(run(service, request(null, "", "eng", "USA", ""), 8192).finished, "a request without text is done at once");

		// stop, as Android does it: its callback refuses all that follows, then onStop
		long worst = 0, worstFirst = 0;
		for (int i = 0; i < 20; i++) {
			final Callback stopping = new Callback();
			final long[] at = {0};
			final int wait = 2 + i * 3;
			Thread android = new Thread() {
				@Override
				public void run() {
					try {
						Thread.sleep(wait);
					} catch (InterruptedException e) {
						return;
					}
					at[0] = System.nanoTime();
					stopping.stopped = true;
					service.stop();
				}
			};
			android.start();
			service.synthesize(request(repeat(LONG, 40), "", "eng", "USA", ""), stopping);
			long returned = System.nanoTime();
			android.join();
			worst = Math.max(worst, returned - at[0]);
			check(stopping.faults.isEmpty() && !stopping.finished && !stopping.failed && stopping.callsAfterStop <= 1,
				"stopped speech: no fault, no done, no error, at most one block offered after the stop (" + stopping.callsAfterStop + ") " + stopping.faults);
			Callback next = run(service, request(text, "", "eng", "USA", ""), 8192);
			worstFirst = Math.max(worstFirst, next.first - next.begun);
			check(next.finished && near(next.audio.size(), c.audio.size()), "the next request is spoken whole");
		}
		check(worst < 100000000L && worstFirst < 100000000L, "stop and restart are fast");
		System.out.println("  service: returns after stop in at most " + Math.round(worst / 10000.0) / 100.0 + " ms; first audio of the next request after at most "
			+ Math.round(worstFirst / 10000.0) / 100.0 + " ms");
		Callback refused = new Callback();
		refused.stopped = true;
		service.synthesize(request(text, "", "eng", "USA", ""), refused);
		check(refused.audio.size() == 0 && refused.callsAfterStop == 0, "a request stopped before it began makes no audio");
		service.onDestroy();
	}

	// ---- never silent: volume, watchdog, debug log ----------------------------------------------

	static void testLoudness() {
		String text = "The quick brown fox jumps over the lazy dog.";
		int full = peak(speak(text).bytes());
		check(full >= 16384, "full volume by default: peak " + full + " of 32767");
		Engine.Setting volume = null;
		for (Engine.Setting s : engine.settings())
			if (s.key.equals("volume"))
				volume = s;
		check(volume != null && volume.min >= 50 && "100".equals(volume.def), "the volume setting is 100 by default and cannot go below 50");
		int zero = peak(with("volume", "0", text).bytes()), low = peak(with("volume", "1", text).bytes());
		check(zero >= full * 4 / 10 && low >= full * 4 / 10, "a stored volume of 0 or 1 is spoken at 50: peaks " + zero + " and " + low + " of " + full);
		String report = TtsService.selfTest(engine, engine.voices().get(0), TtsService.prefs(app));
		check(report.contains("result 0") && !report.contains("SILENT") && report.contains("peak"), "the self-test speaks and measures: " + report);
		System.out.println("  " + report);
	}

	static void testWatchdog() throws Exception {
		final java.util.concurrent.atomic.AtomicInteger fired = new java.util.concurrent.atomic.AtomicInteger();
		Watchdog w = new Watchdog(100, new Runnable() {
			@Override
			public void run() {
				fired.incrementAndGet();
			}
		});
		w.begin();
		Thread.sleep(400);
		check(w.end() && fired.get() == 1, "an engine stuck without sound is stopped once: " + fired.get());
		w.begin();
		for (int i = 0; i < 8; i++) {
			Thread.sleep(40);
			w.out();
			w.in();
		}
		check(!w.end() && fired.get() == 1, "an engine that keeps giving sound is left alone");
		w.begin();
		w.out(); // Android holds the sound, as when it waits for the sound before to play
		Thread.sleep(400);
		check(!w.end() && fired.get() == 1, "time while Android holds the sound does not count");
		w.close();

		// the second stage: an engine that does not obey the stop
		final java.util.concurrent.atomic.AtomicInteger stuck = new java.util.concurrent.atomic.AtomicInteger(),
			gone = new java.util.concurrent.atomic.AtomicInteger();
		Watchdog w2 = new Watchdog(100, new Runnable() {
			@Override
			public void run() {
				stuck.incrementAndGet();
			}
		}, 150, new Runnable() {
			@Override
			public void run() {
				gone.incrementAndGet();
			}
		});
		long t0 = System.nanoTime();
		w2.begin();
		waitFor(gone, 1, 3000);
		long ms = (System.nanoTime() - t0) / 1000000;
		Thread.sleep(300);
		check(stuck.get() == 1 && gone.get() == 1 && ms >= 250, "an engine that does not obey the stop is ended once, after the stop and the grace time: "
			+ stuck.get() + " stops, " + gone.get() + " ends, after " + ms + " ms");
		w2.end();
		w2.begin();
		waitFor(stuck, 2, 3000);
		boolean obeyed = w2.end(); // the engine gave the request back soon after the stop
		Thread.sleep(400);
		check(obeyed && stuck.get() == 2 && gone.get() == 1, "an engine that obeys the stop is not ended");
		w2.begin();
		waitFor(stuck, 3, 3000);
		w2.out(); // after the stop the engine's sound is with Android, which holds it
		Thread.sleep(400);
		check(w2.end() && stuck.get() == 3 && gone.get() == 1, "time while Android holds the sound after the stop does not count");
		w2.close();

		// a stop that waits for ever (for a lock the hung engine holds) does not keep the second stage from coming
		final java.util.concurrent.CountDownLatch never = new java.util.concurrent.CountDownLatch(1);
		final java.util.concurrent.atomic.AtomicInteger ended = new java.util.concurrent.atomic.AtomicInteger();
		Watchdog w3 = new Watchdog(100, new Runnable() {
			@Override
			public void run() {
				try {
					never.await(10, java.util.concurrent.TimeUnit.SECONDS);
				} catch (InterruptedException e) {
					Thread.currentThread().interrupt();
				}
			}
		}, 150, new Runnable() {
			@Override
			public void run() {
				ended.incrementAndGet();
			}
		});
		w3.begin();
		waitFor(ended, 1, 3000);
		check(ended.get() == 1, "a stop that blocks does not keep the watchdog from ending a hung engine");
		never.countDown();
		w3.end();
		w3.close();
	}

	/** Wait until counter reaches value, at most ms milliseconds. */
	static void waitFor(java.util.concurrent.atomic.AtomicInteger counter, int value, long ms) throws InterruptedException {
		long end = System.currentTimeMillis() + ms;
		while (counter.get() < value && System.currentTimeMillis() < end)
			Thread.sleep(10);
	}

	/** A service whose watchdog is quick, and which only counts the ends of its process. */
	static class QuickService extends Service {
		final java.util.concurrent.CountDownLatch ended = new java.util.concurrent.CountDownLatch(1);
		volatile int ends;

		@Override
		protected long stuckMs() {
			return 300;
		}

		@Override
		protected long hungMs() {
			return 300;
		}

		@Override
		protected void endProcess() {
			ends++;
			ended.countDown();
		}
	}

	/** An engine that does not obey the watchdog's stop: the request is answered and the app ends. */
	static void testHung(File logs) throws Exception {
		int sdk = Build.VERSION.SDK_INT;
		Build.VERSION.SDK_INT = 35; // word places are reported, so the request can be held inside the engine
		final QuickService service = new QuickService();
		service.onCreate();
		// The request is held inside the engine's report of a word: time inside the engine,
		// as in native code caught in a loop that never looks at its stop flag.
		final java.util.concurrent.CountDownLatch release = service.ended;
		Callback held = new Callback() {
			boolean once;

			@Override
			public void rangeStart(int markerInFrames, int start, int end) {
				if (once)
					return;
				once = true;
				try {
					release.await(5, java.util.concurrent.TimeUnit.SECONDS);
				} catch (InterruptedException e) {
					Thread.currentThread().interrupt();
				}
			}
		};
		long t0 = System.nanoTime();
		service.synthesize(request(LONG + LONG, "", "eng", "USA", ""), held);
		long ms = (System.nanoTime() - t0) / 1000000;
		check(service.ends == 1, "an engine that does not obey the watchdog's stop ends the app once: " + service.ends);
		check(held.started && held.failed && held.finished && held.errorCode == TextToSpeech.ERROR_SYNTHESIS && held.faults.isEmpty(),
			"the hung request is answered with an error, then done: " + held.faults);
		check(ms >= 600 && ms < 5000, "the hung request is answered after the stop and the grace time: " + ms + " ms");
		Callback next = run(service, request("Hello.", "", "eng", "USA", ""), 8192);
		check(next.finished && !next.failed && next.audio.size() > 0 && next.faults.isEmpty() && service.ends == 1,
			"a request after it is spoken as usual (on a phone, by the new process)");
		DebugLog.flush(3000);
		String log = readFile(new File(logs, DebugLog.FILE));
		check(log.contains("WATCHDOG: the engine still has the request") && log.contains("ERROR: hung, answered by the watchdog"),
			"the log says that the engine hung and the app ended");
		service.onDestroy();
		Build.VERSION.SDK_INT = sdk;
	}

	/**
	 * Infovox: the log says which language file was loaded, and a language file that
	 * cannot be read gives an error (so a screen reader can change to another engine)
	 * and a log line that says why. Infovox 1.0.0 to 1.0.2 could not read their language
	 * files on a phone (their names in the APK were wrong) and the log did not say so.
	 */
	static void testLanguageFiles(File logs) throws Exception {
		if (!ivx)
			return;
		DebugLog.flush(3000);
		String log = readFile(new File(logs, DebugLog.FILE));
		check(log.contains("language ivx22/amrules.ivx loaded"), "the log says which language file was loaded");
		Engine broken = new io.github.joshknnd1982.tts.EngineImpl(new Engine.Files() {
			@Override
			public byte[] read(String name) throws java.io.IOException {
				throw new java.io.IOException("no asset " + name);
			}
		});
		final int[] samples = {0};
		int r = broken.speak("Hello.", Engine.byName(broken.voices(), "en-US"), 100, 100, false, new Engine.Prefs() {
			@Override
			public String get(String key, String def) {
				return def;
			}
		}, new Engine.Output() {
			@Override
			public boolean audio(byte[] data, int length) {
				samples[0] += length / 2;
				return false;
			}

			@Override
			public void range(int start, int end) {
			}
		});
		broken.close();
		check(r < 0 && samples[0] == 0, "a language file that cannot be read gives an error, not silence: result " + r);
		DebugLog.flush(3000);
		log = readFile(new File(logs, DebugLog.FILE));
		check(log.contains("ERROR: the language file ivx22/amrules.ivx cannot be read"), "the log says which language file could not be read");
	}

	static String readFile(File f) throws Exception {
		return f.isFile() ? new String(java.nio.file.Files.readAllBytes(f.toPath()), "UTF-8") : "";
	}

	static void testDebugLog(File dir) throws Exception {
		DebugLog.flush(3000);
		String log = readFile(new File(dir, DebugLog.FILE));
		check(log.contains("service starts") && log.contains("service ends"), "the log says when the service starts and ends");
		check(log.contains("self-test with") && !log.contains("SILENT"), "the log has the self-test at the start, with sound");
		check(log.contains("speak #") && log.contains("characters") && log.contains("first sound after") && log.contains(": done"),
			"the log has a line for each request");
		check(!log.contains("quick brown") && !log.contains("Eins zwei") && !log.contains("Hello"), "the log never holds the words that were spoken");
		check(log.contains("load language fra-FRA-:"), "the log has the languages Android asked for");
		stored.put(TtsService.DEBUG_LOG_KEY, Boolean.FALSE);
		Service quiet = new Service();
		quiet.onCreate();
		run(quiet, request("Hello.", "", "eng", "USA", ""), 8192);
		quiet.onDestroy();
		stored.remove(TtsService.DEBUG_LOG_KEY);
		DebugLog.setEnabled(true);
		DebugLog.flush(3000);
		String after = readFile(new File(dir, DebugLog.FILE));
		check(after.contains("turned off") && after.indexOf("speak #", after.indexOf("turned off")) < 0, "turned off in the settings, it writes nothing more");
		StringBuilder big = new StringBuilder();
		for (int i = 0; i < 190; i++)
			big.append('x');
		for (int i = 0; i < 3000; i++) {
			DebugLog.log(i + " " + big);
			if (i % 500 == 0)
				DebugLog.flush(3000);
		}
		DebugLog.flush(3000);
		File now = new File(dir, DebugLog.FILE), old = new File(dir, DebugLog.OLD_FILE);
		check(old.isFile() && now.length() <= DebugLog.MAX_BYTES + 120000 && old.length() <= DebugLog.MAX_BYTES + 120000,
			"the log is two files of about 256 KB at most: " + now.length() + " and " + old.length() + " bytes");
		String read = DebugLog.read(10000);
		check(read.length() <= 10100 && read.contains("2999 x"), "reading the log gives its newest part");
		DebugLog.clear();
		DebugLog.flush(3000);
		check(!old.isFile() && readFile(now).contains("cleared") && readFile(now).length() < 200, "clear deletes it");
	}

	public static void main(String[] args) throws Exception {
		long begun = System.currentTimeMillis();
		File logs = new File(System.getProperty("java.io.tmpdir"), "tts-desktop-test-log-" + System.nanoTime());
		DebugLog.open(logs);
		// name=folder: an asset folder from disk; apk=file: every asset from that APK, by
		// its exact name, as a phone reads it (run_desktop.sh with APK set)
		for (String arg : args) {
			String[] pair = arg.split("=", 2);
			if (pair[0].equals("apk"))
				AssetManager.useApk(new File(pair[1]));
			else
				AssetManager.folders.put(pair[0], new File(pair[1]));
		}
		System.out.println(AssetManager.fromApk() ? "the app's files: from the APK, by the names a phone uses" : "the app's files: from folders");
		app = new Service();
		engine = TtsService.engine(app);
		ivx = engine.name().startsWith("Infovox");
		rate = engine.sampleRate();
		System.out.println("testVoices");
		testVoices();
		System.out.println("testLanguages");
		testLanguages();
		System.out.println("testLanguageFiles");
		testLanguageFiles(logs);
		System.out.println("testRanges");
		testRanges();
		System.out.println("testStop");
		testStop();
		System.out.println("testLatency");
		testLatency();
		System.out.println("testSettings");
		testSettings();
		System.out.println("testLoudness");
		testLoudness();
		System.out.println("testWatchdog");
		testWatchdog();
		System.out.println("testHung");
		testHung(logs);
		System.out.println("testService");
		testService();
		System.out.println("testDebugLog");
		testDebugLog(logs);
		engine.close();
		System.out.println("android desktop test (" + engine.name() + ", Java " + System.getProperty("java.version") + "): " + checks + " checks, "
			+ failures + " failures, " + (System.currentTimeMillis() - begun) / 1000 + " s");
		System.exit(failures == 0 ? 0 : 1);
	}
}
