package io.github.joshknnd1982.tts;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.UserManager;
import android.provider.Settings;
import android.speech.tts.SynthesisRequest;
import android.util.Log;

import java.io.File;
import java.io.InputStream;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * The parts of the service that need Android's own classes: where the files are kept,
 * and what the debug log says about the phone (Android version, sound volumes, the
 * phone's speech settings, why the app ended the last times). The service finds this
 * class by its name, so the desktop test, which has no Android, runs without it.
 *
 * Nothing private is read: no account, no contact, no text, no location.
 *
 * The same file is in the Keynote Gold and SBTalker repositories; edit it in
 * infovox-230-reborn.
 */
public final class PhoneInfo implements TtsService.Phone {
	private static final String TAG = "SpeechEngine";
	private static final int[] STREAMS = {10, 3, 2, 5, 1, 4, 0};
	private static final String[] STREAM_NAMES = {"accessibility", "media", "ring", "notification", "system", "alarm", "call"};

	private final Map<Integer, String> callers = new HashMap<Integer, String>();
	private String lastVolumes = "";
	private long lastVolumeCheck;
	private boolean moved;

	public PhoneInfo() {
		DebugLog.setMirror(new DebugLog.Mirror() {
			@Override
			public void line(String text) {
				Log.i(TAG, text.length() > 3500 ? text.substring(0, 3500) : text);
			}
		});
	}

	/**
	 * The storage that can be read before the phone is unlocked for the first time
	 * after a restart (Android 7 and later), so that the voice can speak on the lock
	 * screen with the user's own settings. Settings that an older version of the app
	 * kept in the other storage are moved here once, when the phone is unlocked.
	 */
	@Override
	public Context storage(Context context) {
		if (Build.VERSION.SDK_INT < 24)
			return context;
		try {
			Context device = context.createDeviceProtectedStorageContext();
			moveOnce(context, device);
			return device;
		} catch (RuntimeException e) {
			return context;
		}
	}

	private synchronized void moveOnce(Context context, Context device) {
		if (moved)
			return;
		UserManager users = (UserManager) context.getSystemService(Context.USER_SERVICE);
		if (users != null && !users.isUserUnlocked())
			return; // the old storage cannot be read yet: try again later
		moved = true;
		String name = context.getPackageName() + "_preferences";
		if (!device.moveSharedPreferencesFrom(context, name))
			DebugLog.log("the settings could not be moved to the storage that works before the first unlock");
	}

	@Override
	public File logFolder(Context context) {
		return new File(storage(context).getFilesDir(), "debug");
	}

	private static String secure(Context context, String key) {
		try {
			String v = Settings.Secure.getString(context.getContentResolver(), key);
			return v == null ? "(not set)" : v;
		} catch (RuntimeException e) {
			return "(cannot read: " + e.getClass().getSimpleName() + ")";
		}
	}

	@SuppressWarnings("deprecation")
	@Override
	public String report(Context context, Engine engine) {
		StringBuilder out = new StringBuilder("report of the phone and the app\n");
		try {
			PackageManager pm = context.getPackageManager();
			PackageInfo info = pm.getPackageInfo(context.getPackageName(), 0);
			out.append("  app: ").append(context.getApplicationInfo().loadLabel(pm)).append(' ').append(info.versionName)
				.append(" (build ").append(info.versionCode).append("), ").append(context.getPackageName()).append('\n');
		} catch (Exception e) {
			out.append("  app: ").append(context.getPackageName()).append('\n');
		}
		StringBuilder abis = new StringBuilder();
		for (String abi : Build.SUPPORTED_ABIS)
			abis.append(abis.length() == 0 ? "" : " ").append(abi);
		out.append("  android: ").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT).append("), ")
			.append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(", processors ").append(abis)
			.append(", this app runs as ").append(System.getProperty("os.arch")).append('\n');
		out.append("  phone language: ").append(Locale.getDefault()).append('\n');
		if (Build.VERSION.SDK_INT >= 24) {
			UserManager users = (UserManager) context.getSystemService(Context.USER_SERVICE);
			out.append("  unlocked since the last restart: ").append(users == null ? "unknown" : users.isUserUnlocked() ? "yes" : "no").append('\n');
		}
		out.append("  speech settings: preferred engine ").append(secure(context, "tts_default_synth")).append(", speech rate ")
			.append(secure(context, "tts_default_rate")).append(", pitch ").append(secure(context, "tts_default_pitch")).append(", language ")
			.append(secure(context, "tts_default_locale")).append('\n');
		out.append("  accessibility: ").append("1".equals(secure(context, "accessibility_enabled")) ? "on" : "off")
			.append(", services ").append(secure(context, "enabled_accessibility_services")).append('\n');
		out.append("  ").append(volumes(context)).append('\n');
		if (engine != null) {
			out.append("  engine: ").append(engine.name()).append(", ").append(engine.voices().size()).append(" voices, ")
				.append(engine.sampleRate()).append(" Hz\n");
			out.append("  settings:");
			Engine.Prefs prefs = TtsService.prefs(context);
			for (Engine.Setting s : engine.settings()) {
				String v = prefs.get(s.key, s.def);
				if (s.type == Engine.Setting.TEXT)
					v = (v.trim().isEmpty() ? 0 : v.trim().split("\n").length) + " lines";
				out.append(' ').append(s.key).append('=').append(v);
			}
			out.append(" debuglog=").append(prefs.get(TtsService.DEBUG_LOG_KEY, "true")).append('\n');
		} else {
			out.append("  engine: did not load\n");
		}
		exits(context, out);
		return out.toString().trim();
	}

	/** Why the app ended the last few times (Android 11 and later keep this). */
	private static void exits(Context context, StringBuilder out) {
		if (Build.VERSION.SDK_INT < 30)
			return;
		try {
			ActivityManager am = (ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
			List<ApplicationExitInfo> list = am.getHistoricalProcessExitReasons(null, 0, 5);
			out.append("  how the app ended the last ").append(list.size()).append(" times:\n");
			for (ApplicationExitInfo e : list) {
				out.append("    ").append(new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(new java.util.Date(e.getTimestamp())))
					.append(' ').append(reason(e.getReason())).append(", status ").append(e.getStatus()).append(", importance ")
					.append(e.getImportance());
				if (e.getDescription() != null)
					out.append(", ").append(e.getDescription());
				out.append('\n');
				int r = e.getReason();
				if (r == ApplicationExitInfo.REASON_CRASH_NATIVE || r == ApplicationExitInfo.REASON_ANR)
					out.append("      ").append(traceText(e, r == ApplicationExitInfo.REASON_ANR)).append('\n');
			}
		} catch (Throwable t) {
			out.append("  how the app ended: cannot read (").append(t).append(")\n");
		}
	}

	private static String reason(int r) {
		switch (r) {
		case 1: return "the app ended itself";
		case 2: return "ended by a signal";
		case 3: return "ended by Android for lack of memory";
		case 4: return "CRASH in Java";
		case 5: return "CRASH in the engine's native code";
		case 6: return "NOT RESPONDING (ANR)";
		case 7: return "failed to start";
		case 8: return "a permission changed";
		case 9: return "used too much";
		case 10: return "stopped by the user";
		case 11: return "stopped by the user (force stop)";
		case 12: return "a process it needs died";
		case 13: return "other";
		case 14: return "frozen";
		case 15: return "the app was turned off or on";
		case 16: return "the app was updated";
		default: return "unknown reason " + r;
		}
	}

	/** The readable part of a crash or ANR record: for a native crash, the names and places in its trace. */
	private static String traceText(ApplicationExitInfo e, boolean text) {
		try {
			InputStream in = e.getTraceInputStream();
			if (in == null)
				return "(no trace)";
			byte[] data = new byte[65536];
			int n = 0, r;
			try {
				while (n < data.length && (r = in.read(data, n, data.length - n)) > 0)
					n += r;
			} finally {
				in.close();
			}
			StringBuilder out = new StringBuilder();
			if (text) {
				out.append(new String(data, 0, Math.min(n, 3000), "UTF-8").replace("\n", "\n      "));
			} else {
				int start = -1;
				for (int i = 0; i <= n && out.length() < 3000; i++) {
					boolean printable = i < n && data[i] >= 0x20 && data[i] < 0x7f;
					if (printable && start < 0)
						start = i;
					if (!printable && start >= 0) {
						if (i - start >= 5)
							out.append(new String(data, start, i - start, "US-ASCII")).append(" | ");
						start = -1;
					}
				}
			}
			return out.toString();
		} catch (Throwable t) {
			return "(trace cannot be read: " + t + ")";
		}
	}

	private static String volumes(Context context) {
		AudioManager audio = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
		if (audio == null)
			return "sound: unknown";
		StringBuilder out = new StringBuilder("sound volumes:");
		for (int i = 0; i < STREAMS.length; i++) {
			int stream = STREAMS[i];
			if (stream == 10 && Build.VERSION.SDK_INT < 26)
				continue;
			try {
				out.append(' ').append(STREAM_NAMES[i]).append(' ').append(audio.getStreamVolume(stream)).append('/')
					.append(audio.getStreamMaxVolume(stream));
				if (Build.VERSION.SDK_INT >= 23 && audio.isStreamMute(stream))
					out.append(" muted");
				out.append(',');
			} catch (RuntimeException e) {
				out.append(' ').append(STREAM_NAMES[i]).append(" ?,");
			}
		}
		int mode = audio.getRingerMode();
		out.append(" ringer ").append(mode == AudioManager.RINGER_MODE_SILENT ? "silent" : mode == AudioManager.RINGER_MODE_VIBRATE ? "vibrate" : "normal");
		return out.toString();
	}

	@Override
	public String volumesIfChanged(Context context) {
		long now = System.currentTimeMillis();
		synchronized (this) {
			if (now - lastVolumeCheck < 2000)
				return null;
			lastVolumeCheck = now;
		}
		String v = volumes(context);
		synchronized (this) {
			if (v.equals(lastVolumes))
				return null;
			lastVolumes = v;
		}
		return v;
	}

	private static String streamName(int stream) {
		for (int i = 0; i < STREAMS.length; i++)
			if (STREAMS[i] == stream)
				return STREAM_NAMES[i];
		return String.valueOf(stream);
	}

	@SuppressWarnings("deprecation")
	@Override
	public String caller(Context context, SynthesisRequest request) {
		StringBuilder out = new StringBuilder();
		if (Build.VERSION.SDK_INT >= 23) {
			int uid = request.getCallerUid();
			String name;
			synchronized (callers) {
				name = callers.get(uid);
			}
			if (name == null) {
				try {
					name = context.getPackageManager().getNameForUid(uid);
				} catch (RuntimeException e) {
					name = null;
				}
				if (name == null)
					name = "app " + uid;
				synchronized (callers) {
					callers.put(uid, name);
				}
			}
			out.append("from ").append(name);
		}
		Bundle params = request.getParams();
		if (params != null) {
			if (params.containsKey("volume"))
				out.append(out.length() == 0 ? "" : ", ").append("volume ").append(params.getFloat("volume", 1f));
			if (params.containsKey("streamType"))
				out.append(out.length() == 0 ? "" : ", ").append("stream ").append(streamName(params.getInt("streamType", 3)));
			if (params.containsKey("pan"))
				out.append(", pan ").append(params.getFloat("pan", 0f));
			Object attributes = params.get("audioAttributes");
			if (attributes != null)
				out.append(", ").append(attributes);
		}
		return out.toString();
	}
}
