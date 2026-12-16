package android.os;

/** Stand-in for Android's Process. The desktop test never ends its own process: it counts the calls. */
public class Process {
	public static final int THREAD_PRIORITY_AUDIO = -16;
	public static int priority, kills;

	public static void setThreadPriority(int priority) {
		Process.priority = priority;
	}

	public static int myPid() {
		return 4242;
	}

	public static void killProcess(int pid) {
		kills++;
	}
}
