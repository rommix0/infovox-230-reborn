package io.github.joshknnd1982.tts;

/**
 * Notices an engine that is stuck: one that has been working for a long time without
 * giving any sound. It then calls onStuck once (which stops the engine), so that the
 * screen reader gets an error and can go on, instead of waiting for ever while the
 * phone stays silent. onStuck runs on a short-lived thread of its own.
 *
 * A second stage catches an engine that does not obey that stop, such as native code
 * caught in a loop that never looks at its stop flag. Then the request never comes
 * back, the speaking thread stays blocked, and every later request would wait behind
 * it: the phone would be silent until the app ends. If the engine still has the
 * request graceMs after the stop, onHung is called once (which answers the request
 * and ends the app's process, so that Android starts the service again).
 *
 * Only the time inside the engine counts: while Android is taking a block of sound
 * (it may wait there until the sound before it has played), nothing is counted.
 * A thread of its own watches, and sleeps while nothing is being spoken.
 *
 * No Android classes are used here, so the desktop test runs it too. The same file is
 * in the Keynote Gold and SBTalker repositories; edit it in infovox-230-reborn.
 */
public final class Watchdog {
	private final long limit, grace;
	private final Runnable onStuck, onHung;
	private final Object lock = new Object();
	/** nanoTime when the engine last got the work back; 0 while the sound is with Android */
	private volatile long since;
	/** nanoTime when onStuck was called for this request */
	private long firedAt;
	private boolean active, closed, fired, hung;

	/** A watchdog with only the first stage: onStuck after limitMs without sound. */
	public Watchdog(long limitMs, Runnable onStuck) {
		this(limitMs, onStuck, 0, null);
	}

	/** onStuck after limitMs without sound; onHung when the engine still has the request graceMs after that. */
	public Watchdog(long limitMs, Runnable onStuck, long graceMs, Runnable onHung) {
		this.limit = limitMs * 1000000L;
		this.grace = graceMs * 1000000L;
		this.onStuck = onStuck;
		this.onHung = onHung;
		Thread t = new Thread("speech watchdog") {
			@Override
			public void run() {
				watch();
			}
		};
		t.setDaemon(true);
		t.start();
	}

	/** A request begins: the engine owes sound from now on. */
	public void begin() {
		synchronized (lock) {
			fired = false;
			hung = false;
			since = System.nanoTime();
			active = true;
			lock.notifyAll();
		}
	}

	/** The engine has given a block of sound to Android. Cheap: called for every block. */
	public void out() {
		since = 0;
	}

	/** Android gave the work back to the engine. */
	public void in() {
		since = System.nanoTime();
	}

	/** The request is over. Returns true when the watchdog stopped it. */
	public boolean end() {
		synchronized (lock) {
			active = false;
			since = 0;
			return fired;
		}
	}

	public void close() {
		synchronized (lock) {
			closed = true;
			lock.notifyAll();
		}
	}

	private void watch() {
		long tick = Math.max(50, Math.min(1000, limit / 4000000L));
		if (onHung != null)
			tick = Math.max(50, Math.min(tick, grace / 4000000L));
		while (true) {
			boolean stuck = false, gone = false;
			synchronized (lock) {
				while (!closed && !active) {
					try {
						lock.wait();
					} catch (InterruptedException e) {
						return;
					}
				}
				if (closed)
					return;
				long s = since;
				long now = System.nanoTime();
				if (!fired && s != 0 && now - s > limit) {
					fired = true;
					firedAt = now;
					stuck = true;
				} else if (fired && !hung && onHung != null && s != 0 && now - Math.max(s, firedAt) > grace) {
					hung = true;
					gone = true;
				} else {
					try {
						lock.wait(tick);
					} catch (InterruptedException e) {
						return;
					}
				}
			}
			if (stuck) {
				// on a thread of its own: a stop that waits for a lock the engine holds
				// must not keep the watchdog from its second stage
				Runnable stop = new Runnable() {
					@Override
					public void run() {
						try {
							onStuck.run();
						} catch (Throwable t) {
							DebugLog.error("the watchdog could not stop the engine", t);
						}
					}
				};
				try {
					Thread stopper = new Thread(stop, "speech watchdog stop");
					stopper.setDaemon(true);
					stopper.start();
				} catch (Throwable t) {
					stop.run();
				}
			}
			if (gone) {
				try {
					onHung.run();
				} catch (Throwable t) {
					DebugLog.error("the watchdog could not end the hung engine", t);
				}
			}
		}
	}
}
