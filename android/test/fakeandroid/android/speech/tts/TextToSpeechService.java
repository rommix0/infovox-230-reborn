package android.speech.tts;

import android.app.Service;

import java.util.List;
import java.util.Locale;

/** The methods an engine fills in, as in Android. onCreate loads the default language, as Android's does. */
public abstract class TextToSpeechService extends Service {
	protected abstract int onIsLanguageAvailable(String lang, String country, String variant);

	protected abstract String[] onGetLanguage();

	protected abstract int onLoadLanguage(String lang, String country, String variant);

	protected abstract void onStop();

	protected abstract void onSynthesizeText(SynthesisRequest request, SynthesisCallback callback);

	public abstract List<Voice> onGetVoices();

	public abstract String onGetDefaultVoiceNameFor(String lang, String country, String variant);

	public abstract int onLoadVoice(String voiceName);

	public abstract int onIsValidVoiceName(String voiceName);

	@Override
	public void onCreate() {
		super.onCreate();
		Locale locale = Locale.getDefault();
		onLoadLanguage(locale.getISO3Language(), locale.getISO3Country(), locale.getVariant());
	}
}
