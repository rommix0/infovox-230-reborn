package io.github.joshknnd1982.tts;

import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.preference.CheckBoxPreference;
import android.preference.EditTextPreference;
import android.preference.ListPreference;
import android.preference.Preference;
import android.preference.PreferenceActivity;
import android.preference.PreferenceCategory;
import android.preference.PreferenceManager;
import android.preference.PreferenceScreen;
import android.speech.tts.TextToSpeech;
import android.text.InputType;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/**
 * The settings of the engine: a plain list that a screen reader reads top to bottom.
 * Numbers are typed, choices are picked from a list. Built from Engine.settings(),
 * so the engines share this screen. The old preference classes of Android are used
 * on purpose: they need no extra library and work from Android 5 on.
 *
 * The settings are kept where the service can read them before the phone's first
 * unlock after a restart (Android 7 and later), and the screen has the debug log:
 * on or off, send it, save it to a file, clear it.
 *
 * The same file is in the Keynote Gold and SBTalker repositories; edit it in
 * infovox-230-reborn.
 */
@SuppressWarnings("deprecation")
public class SettingsActivity extends PreferenceActivity {
	private static final int IMPORT = 1, EXPORT = 2, SAVE_LOG = 3;
	/** What fits in a message to an e-mail or chat app (Android refuses much bigger ones). */
	private static final int SEND_CHARS = 180000;
	private static final String DICTIONARY = "dictionary";

	private Engine engine;
	private TextToSpeech tts;
	private boolean ttsReady;

	@Override
	protected void onCreate(Bundle state) {
		super.onCreate(state);
		TtsService.openLog(this);
		// moves the settings of an older version, then keeps them where the service reads them
		TtsService.storage(this);
		if (Build.VERSION.SDK_INT >= 24)
			getPreferenceManager().setStorageDeviceProtected();
		try {
			engine = TtsService.engine(this);
		} catch (Throwable t) {
			engine = null;
		}
		if (engine == null) {
			setTitle("Speech engine");
			buildBroken();
			return;
		}
		setTitle(engine.name());
		build();
	}

	/** When the engine did not load: say so, and keep the debug log within reach. */
	private void buildBroken() {
		PreferenceScreen screen = getPreferenceManager().createPreferenceScreen(this);
		setPreferenceScreen(screen);
		Preference what = new Preference(this);
		what.setTitle("The engine did not load on this phone");
		what.setSummary("Please send the debug log to the maker, with the phone's name and Android version.");
		what.setSelectable(false);
		screen.addPreference(what);
		addLog(screen);
	}

	@Override
	protected void onDestroy() {
		if (tts != null)
			tts.shutdown();
		super.onDestroy();
	}

	private void say(String message) {
		Toast.makeText(this, message, Toast.LENGTH_LONG).show();
	}

	private SharedPreferences stored() {
		return PreferenceManager.getDefaultSharedPreferences(TtsService.storage(this));
	}

	private void build() {
		PreferenceScreen screen = getPreferenceManager().createPreferenceScreen(this);
		setPreferenceScreen(screen);
		boolean hasDictionary = false;

		PreferenceCategory use = new PreferenceCategory(this);
		use.setTitle("Use");
		screen.addPreference(use);
		use.addPreference(action("Speak a test sentence", "Speaks with this engine and these settings.", new Runnable() {
			@Override
			public void run() {
				test();
			}
		}));
		use.addPreference(action("Android's text-to-speech settings",
			"Opens the place where you make " + engine.name() + " the voice of the phone.", new Runnable() {
				@Override
				public void run() {
					try {
						startActivity(new Intent("com.android.settings.TTS_SETTINGS"));
					} catch (RuntimeException e) {
						say("Open Settings, then Accessibility, then Text-to-speech output.");
					}
				}
			}));

		PreferenceCategory voice = new PreferenceCategory(this);
		voice.setTitle("Voice");
		screen.addPreference(voice);
		for (Engine.Setting s : engine.settings()) {
			if (s.key.equals(DICTIONARY))
				hasDictionary = true;
			voice.addPreference(preference(s));
		}

		PreferenceCategory more = new PreferenceCategory(this);
		more.setTitle("More");
		screen.addPreference(more);
		if (hasDictionary) {
			more.addPreference(action("Import the dictionary from a file", "Replaces the dictionary with the text of a file.", new Runnable() {
				@Override
				public void run() {
					pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("text/*"), IMPORT);
				}
			}));
			more.addPreference(action("Export the dictionary to a file", "Writes the dictionary to a text file.", new Runnable() {
				@Override
				public void run() {
					pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("text/plain")
						.putExtra(Intent.EXTRA_TITLE, "dictionary.txt"), EXPORT);
				}
			}));
		}
		more.addPreference(action("Reset the settings", hasDictionary ? "Everything goes back to its first value. The dictionary is kept."
			: "Everything goes back to its first value.", new Runnable() {
				@Override
				public void run() {
					String dictionary = stored().getString(DICTIONARY, "");
					SharedPreferences.Editor editor = stored().edit().clear();
					if (!dictionary.isEmpty())
						editor.putString(DICTIONARY, dictionary);
					editor.commit();
					build();
					say("The settings are reset.");
				}
			}));
		addLog(screen);
		String version = "";
		try {
			version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
		} catch (Exception e) {
			version = "";
		}
		Preference about = new Preference(this);
		about.setTitle("About " + engine.name());
		about.setSummary("Version " + version + ". " + engine.voices().size() + " voices. Free software; the source is on GitHub, joshknnd1982.");
		about.setSelectable(false);
		more.addPreference(about);
	}

	/** The debug log's own part of the screen. */
	private void addLog(PreferenceScreen screen) {
		PreferenceCategory log = new PreferenceCategory(this);
		log.setTitle("Debug log");
		screen.addPreference(log);
		CheckBoxPreference keep = new CheckBoxPreference(this);
		keep.setKey(TtsService.DEBUG_LOG_KEY);
		keep.setTitle("Keep a debug log");
		keep.setSummary("Writes down what the engine does, without the words it speaks, so that a fault can be found. "
			+ "The log stays on this phone unless you send it.");
		keep.setDefaultValue(Boolean.TRUE);
		keep.setPersistent(true);
		keep.setOnPreferenceChangeListener(new Preference.OnPreferenceChangeListener() {
			@Override
			public boolean onPreferenceChange(Preference preference, Object value) {
				DebugLog.setEnabled(Boolean.TRUE.equals(value));
				return true;
			}
		});
		log.addPreference(keep);
		log.addPreference(action("Send the debug log", "Shares the log, with a report of this phone, to an e-mail or chat app you choose.",
			new Runnable() {
				@Override
				public void run() {
					sendLog();
				}
			}));
		log.addPreference(action("Save the debug log to a file", "Writes the whole log, with a report of this phone, to a text file you choose.",
			new Runnable() {
				@Override
				public void run() {
					pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("text/plain")
						.putExtra(Intent.EXTRA_TITLE, logName() + ".txt"), SAVE_LOG);
				}
			}));
		log.addPreference(action("Clear the debug log", "Deletes what the log holds so far.", new Runnable() {
			@Override
			public void run() {
				DebugLog.clear();
				say("The debug log is cleared.");
			}
		}));
	}

	private String logName() {
		String name = engine == null ? getPackageName() : engine.name().toLowerCase(Locale.US).replace(' ', '-');
		return name + "-debug-log-" + new SimpleDateFormat("yyyy-MM-dd-HHmm", Locale.US).format(new Date());
	}

	/** The report of the phone as it is now, then the log. */
	private String logText(int maxChars) {
		StringBuilder out = new StringBuilder();
		TtsService.Phone phone = TtsService.phone();
		if (phone != null) {
			try {
				out.append(phone.report(this, engine)).append("\n\n");
			} catch (Throwable t) {
				out.append("report failed: ").append(t).append("\n\n");
			}
		}
		if (!DebugLog.trouble().isEmpty())
			out.append("The log could not always be written: ").append(DebugLog.trouble()).append("\n\n");
		out.append(DebugLog.read(maxChars - out.length()));
		return out.toString();
	}

	private void sendLog() {
		DebugLog.log("the user sends the debug log");
		Intent send = new Intent(Intent.ACTION_SEND).setType("text/plain")
			.putExtra(Intent.EXTRA_SUBJECT, (engine == null ? "Speech engine" : engine.name()) + " debug log")
			.putExtra(Intent.EXTRA_TEXT, logText(SEND_CHARS));
		try {
			startActivity(Intent.createChooser(send, "Send the debug log"));
		} catch (RuntimeException e) {
			say("No app on this phone can send it. Save it to a file instead.");
		}
	}

	private Preference action(String title, String summary, final Runnable run) {
		Preference p = new Preference(this);
		p.setTitle(title);
		p.setSummary(summary);
		p.setOnPreferenceClickListener(new Preference.OnPreferenceClickListener() {
			@Override
			public boolean onPreferenceClick(Preference preference) {
				run.run();
				return true;
			}
		});
		return p;
	}

	private void pick(Intent intent, int code) {
		try {
			startActivityForResult(intent, code);
		} catch (RuntimeException e) {
			say("This phone has no file picker.");
		}
	}

	private static String label(Engine.Setting s, String value) {
		for (int i = 0; i < s.values.length; i++)
			if (s.values[i].equals(value))
				return s.labels[i];
		return value;
	}

	private static String summary(Engine.Setting s, String value) {
		switch (s.type) {
		case Engine.Setting.NUMBER:
			return value + ". " + s.help + " From " + s.min + " to " + s.max + ".";
		case Engine.Setting.CHOICE:
			return label(s, value) + ". " + s.help;
		case Engine.Setting.TEXT:
			int lines = value.trim().isEmpty() ? 0 : value.trim().split("\n").length;
			return (lines == 0 ? "Empty. " : lines == 1 ? "1 line. " : lines + " lines. ") + s.help;
		default:
			return s.help;
		}
	}

	private Preference preference(final Engine.Setting s) {
		final Preference p;
		String now;
		if (s.type == Engine.Setting.SWITCH) {
			CheckBoxPreference box = new CheckBoxPreference(this);
			box.setDefaultValue(Boolean.valueOf(s.def));
			p = box;
			now = s.def;
		} else if (s.type == Engine.Setting.CHOICE) {
			ListPreference list = new ListPreference(this);
			list.setEntries(s.labels);
			list.setEntryValues(s.values);
			list.setDefaultValue(s.def);
			list.setDialogTitle(s.title);
			p = list;
			now = stored().getString(s.key, s.def);
		} else {
			EditTextPreference edit = new EditTextPreference(this);
			edit.setDefaultValue(s.def);
			edit.setDialogTitle(s.title);
			if (s.type == Engine.Setting.NUMBER) {
				edit.setDialogMessage(s.help + " Type a number from " + s.min + " to " + s.max + ".");
				edit.getEditText().setInputType(InputType.TYPE_CLASS_NUMBER);
				edit.getEditText().setSelectAllOnFocus(true);
			} else {
				edit.setDialogMessage(s.help);
				edit.getEditText().setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE
					| InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
				edit.getEditText().setMinLines(6);
			}
			p = edit;
			now = stored().getString(s.key, s.def);
		}
		p.setKey(s.key);
		p.setTitle(s.title);
		p.setPersistent(true);
		p.setSummary(summary(s, now));
		p.setOnPreferenceChangeListener(new Preference.OnPreferenceChangeListener() {
			@Override
			public boolean onPreferenceChange(Preference preference, Object value) {
				String text = String.valueOf(value);
				if (s.type == Engine.Setting.NUMBER) {
					int number;
					try {
						number = Integer.parseInt(text.trim());
					} catch (NumberFormatException e) {
						number = s.min - 1;
					}
					if (number < s.min || number > s.max) {
						say(s.title + ": type a number from " + s.min + " to " + s.max + ".");
						return false;
					}
				}
				preference.setSummary(summary(s, text));
				DebugLog.log("setting " + s.key + " = " + (s.type == Engine.Setting.TEXT ? summary(s, text).split("\\.")[0] : text));
				return true;
			}
		});
		return p;
	}

	/** Speak a sentence with this engine, whatever the phone's own voice is. */
	private void test() {
		if (tts != null && ttsReady) {
			speakTest();
			return;
		}
		if (tts != null)
			return; // still starting
		tts = new TextToSpeech(this, new TextToSpeech.OnInitListener() {
			@Override
			public void onInit(int status) {
				if (status != TextToSpeech.SUCCESS) {
					say("The engine did not start.");
					tts = null;
					return;
				}
				ttsReady = true;
				speakTest();
			}
		}, getPackageName());
	}

	private void speakTest() {
		Engine.VoiceInfo v = TtsService.defaultVoice(engine);
		tts.setLanguage(v.locale);
		tts.speak(engine.sampleText(v), TextToSpeech.QUEUE_FLUSH, null, "test");
	}

	@Override
	protected void onActivityResult(int request, int result, Intent data) {
		super.onActivityResult(request, result, data);
		if (result != RESULT_OK || data == null || data.getData() == null)
			return;
		Uri uri = data.getData();
		try {
			if (request == IMPORT) {
				InputStream in = getContentResolver().openInputStream(uri);
				ByteArrayOutputStream out = new ByteArrayOutputStream();
				try {
					byte[] buffer = new byte[16384];
					int n;
					while ((n = in.read(buffer)) > 0 && out.size() < (1 << 20))
						out.write(buffer, 0, n);
				} finally {
					in.close();
				}
				String text = new String(out.toByteArray(), StandardCharsets.UTF_8);
				if (text.startsWith("﻿"))
					text = text.substring(1);
				stored().edit().putString(DICTIONARY, text).commit();
				build();
				say("The dictionary was read from the file.");
			} else if (request == SAVE_LOG) {
				DebugLog.log("the user saves the debug log to a file");
				OutputStream out = getContentResolver().openOutputStream(uri);
				try {
					out.write(logText(4 * DebugLog.MAX_BYTES).getBytes(StandardCharsets.UTF_8));
				} finally {
					out.close();
				}
				say("The debug log was saved.");
			} else if (request == EXPORT) {
				OutputStream out = getContentResolver().openOutputStream(uri);
				try {
					out.write(stored().getString(DICTIONARY, "").getBytes(StandardCharsets.UTF_8));
				} finally {
					out.close();
				}
				say("The dictionary was written to the file.");
			}
		} catch (Exception e) {
			say("That did not work: " + e.getMessage());
		}
	}
}
