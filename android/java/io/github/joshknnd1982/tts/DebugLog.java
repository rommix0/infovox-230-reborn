package io.github.joshknnd1982.tts;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayDeque;
import java.util.Date;
import java.util.Locale;

/**
 * The debug log: a plain text file in the app's own storage that says what the engine
 * did, so that a fault on someone else's phone can be found from the file.
 *
 * It never holds the words that were spoken (a screen reader speaks messages and
 * passwords), only their number of characters. It is on unless the user turns it off
 * in the settings, it is two files of at most 256 KB each (the older one is dropped),
 * it never leaves the phone by itself, and it never slows speech: the speaking thread
 * only puts a line in a queue, a thread of its own writes the file. When the file
 * cannot be written, the log is quietly lost and speech goes on.
 *
 * No Android classes are used here, so the desktop test runs it too. The same file is
 * in the Keynote Gold and SBTalker repositories; edit it in infovox-230-reborn.
 */
public final class DebugLog {
	/** Where a copy of every line goes as well (Android's own log, logcat), or null. */
	public interface Mirror {
		void line(String text);
	}

	public static final String FILE = "debug-log.txt", OLD_FILE = "debug-log.1.txt";
	public static final int MAX_BYTES = 256 * 1024;
	private static final int MAX_QUEUE = 2000;

	private static final Object lock = new Object();
	private static final ArrayDeque<String> queue = new ArrayDeque<String>();
	private static File folder;
	private static Thread writer;
	private static volatile boolean enabled = true;
	private static volatile Mirror mirror;
	private static int dropped, written;
	private static String trouble = "";
	private static boolean handlerSet;

	private DebugLog() {
	}

	/** Start writing to this folder (made if need be). Later calls with a folder already open do nothing. */
	public static void open(File dir) {
		synchronized (lock) {
			if (folder != null || dir == null)
				return;
			folder = dir;
			writer = new Thread("debug log") {
				@Override
				public void run() {
					write();
				}
			};
			writer.setDaemon(true);
			writer.setPriority(Thread.MIN_PRIORITY);
			writer.start();
		}
		catchCrashes();
	}

	public static boolean isOpen() {
		synchronized (lock) {
			return folder != null;
		}
	}

	public static void setMirror(Mirror m) {
		mirror = m;
	}

	/** On or off, as the user chose in the settings. Off: nothing more is written. */
	public static void setEnabled(boolean on) {
		if (on == enabled)
			return;
		if (!on)
			log("the debug log is turned off in the settings");
		enabled = on;
		if (on)
			log("the debug log is turned on in the settings");
	}

	public static boolean enabled() {
		return enabled;
	}

	private static String stamp(long when) {
		return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US).format(new Date(when));
	}

	/** One line (or several, for a report). Returns at once. */
	public static void log(String text) {
		if (!enabled)
			return;
		String line = stamp(System.currentTimeMillis()) + " " + text;
		Mirror m = mirror;
		if (m != null) {
			try {
				m.line(text);
			} catch (Throwable t) {
				mirror = null;
			}
		}
		synchronized (lock) {
			if (queue.size() >= MAX_QUEUE) {
				dropped++;
				return;
			}
			queue.add(line);
			lock.notifyAll();
		}
	}

	/** A fault, with where it happened in the code. */
	public static void error(String what, Throwable t) {
		log("ERROR " + what + ": " + trace(t));
	}

	public static String trace(Throwable t) {
		if (t == null)
			return "(no details)";
		StringWriter out = new StringWriter();
		t.printStackTrace(new PrintWriter(out));
		String s = out.toString().trim();
		return s.length() > 6000 ? s.substring(0, 6000) + " ..." : s;
	}

	/** A Java crash anywhere in the app is written down before Android ends the app. */
	private static void catchCrashes() {
		synchronized (lock) {
			if (handlerSet)
				return;
			handlerSet = true;
		}
		final Thread.UncaughtExceptionHandler before = Thread.getDefaultUncaughtExceptionHandler();
		Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
			@Override
			public void uncaughtException(Thread thread, Throwable t) {
				try {
					error("the app crashed in thread \"" + thread.getName() + "\"", t);
					flush(1500);
				} catch (Throwable ignored) {
					// the crash itself matters more
				}
				if (before != null)
					before.uncaughtException(thread, t);
			}
		});
	}

	/** Wait until every line so far is in the file, at most this long. */
	public static void flush(long ms) {
		long until = System.currentTimeMillis() + ms;
		synchronized (lock) {
			while (folder != null && (!queue.isEmpty() || writing) && System.currentTimeMillis() < until) {
				try {
					lock.wait(Math.max(1, until - System.currentTimeMillis()));
				} catch (InterruptedException e) {
					return;
				}
			}
		}
	}

	private static boolean writing;

	private static void write() {
		StringBuilder batch = new StringBuilder();
		while (true) {
			File dir;
			synchronized (lock) {
				while (queue.isEmpty()) {
					writing = false;
					lock.notifyAll();
					try {
						lock.wait();
					} catch (InterruptedException e) {
						return;
					}
				}
				writing = true;
				batch.setLength(0);
				if (dropped > 0) {
					batch.append(stamp(System.currentTimeMillis())).append(" (").append(dropped)
						.append(" lines were left out: the log was busier than it can write)\n");
					dropped = 0;
				}
				while (!queue.isEmpty())
					batch.append(queue.poll()).append('\n');
				dir = folder;
			}
			try {
				if (!dir.isDirectory() && !dir.mkdirs())
					throw new IOException("cannot make the folder " + dir);
				File file = new File(dir, FILE);
				if (file.length() > MAX_BYTES) {
					File old = new File(dir, OLD_FILE);
					old.delete();
					if (!file.renameTo(old))
						file.delete();
				}
				OutputStream out = new FileOutputStream(file, true);
				try {
					out.write(batch.toString().getBytes(StandardCharsets.UTF_8));
				} finally {
					out.close();
				}
				written++;
			} catch (IOException e) {
				trouble = String.valueOf(e);
			} catch (RuntimeException e) {
				trouble = String.valueOf(e);
			}
		}
	}

	/** Why the file could not be written the last time, or "". */
	public static String trouble() {
		return trouble;
	}

	/** The log as it is now: the older file, then the newer one; at most the last maxChars characters. */
	public static String read(int maxChars) {
		flush(1000);
		File dir;
		synchronized (lock) {
			dir = folder;
		}
		if (dir == null)
			return "";
		String all = text(new File(dir, OLD_FILE)) + text(new File(dir, FILE));
		if (all.length() > maxChars) {
			int cut = all.indexOf('\n', all.length() - maxChars);
			all = "(the start is left out)\n" + all.substring(cut < 0 ? all.length() - maxChars : cut + 1);
		}
		return all;
	}

	private static String text(File file) {
		if (!file.isFile())
			return "";
		try {
			InputStream in = new FileInputStream(file);
			try {
				byte[] data = new byte[(int) Math.min(file.length(), 4L * MAX_BYTES)];
				int n = 0, r;
				while (n < data.length && (r = in.read(data, n, data.length - n)) > 0)
					n += r;
				return new String(data, 0, n, StandardCharsets.UTF_8);
			} finally {
				in.close();
			}
		} catch (IOException e) {
			return "(" + file.getName() + " could not be read: " + e + ")\n";
		}
	}

	/** Delete both files. */
	public static void clear() {
		flush(1000);
		synchronized (lock) {
			if (folder == null)
				return;
			new File(folder, OLD_FILE).delete();
			new File(folder, FILE).delete();
		}
		log("the debug log was cleared");
	}
}
