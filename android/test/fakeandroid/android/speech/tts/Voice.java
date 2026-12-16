package android.speech.tts;

import java.util.Locale;
import java.util.Set;

public class Voice {
	public static final int QUALITY_NORMAL = 300, LATENCY_VERY_LOW = 100;
	private final String name;
	private final Locale locale;

	public Voice(String name, Locale locale, int quality, int latency, boolean requiresNetworkConnection, Set<String> features) {
		this.name = name;
		this.locale = locale;
	}

	public String getName() {
		return name;
	}

	public Locale getLocale() {
		return locale;
	}
}
