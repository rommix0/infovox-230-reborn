package io.github.joshknnd1982.tts;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;

/** Gives Android's settings a sentence to speak with "Listen to an example". */
public class GetSampleText extends Activity {
	@Override
	protected void onCreate(Bundle state) {
		super.onCreate(state);
		String sample = "This is a test of the speech engine.";
		try {
			Engine engine = TtsService.engine(this);
			Intent asked = getIntent();
			Engine.VoiceInfo v = Engine.find(engine.voices(), asked.getStringExtra("language"), asked.getStringExtra("country"),
				asked.getStringExtra("variant"));
			if (v == null)
				v = TtsService.defaultVoice(engine);
			sample = engine.sampleText(v);
		} catch (Throwable t) {
			// the engine did not load: the plain sentence above
		}
		Intent result = new Intent();
		result.putExtra(TextToSpeech.Engine.EXTRA_SAMPLE_TEXT, sample);
		setResult(TextToSpeech.LANG_AVAILABLE, result);
		finish();
	}
}
