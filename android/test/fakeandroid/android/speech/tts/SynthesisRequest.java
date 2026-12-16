package android.speech.tts;

public final class SynthesisRequest {
	public CharSequence text = "";
	public String voiceName = "", language = "", country = "", variant = "";
	public int speechRate = 100, pitch = 100;

	public CharSequence getCharSequenceText() {
		return text;
	}

	public String getVoiceName() {
		return voiceName;
	}

	public String getLanguage() {
		return language;
	}

	public String getCountry() {
		return country;
	}

	public String getVariant() {
		return variant;
	}

	public int getSpeechRate() {
		return speechRate;
	}

	public int getPitch() {
		return pitch;
	}
}
