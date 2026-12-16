package android.preference;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.HashMap;
import java.util.Map;

public class PreferenceManager {
	/** What is stored; EditTextPreference and ListPreference store text, CheckBoxPreference a Boolean. */
	public static final Map<String, Object> stored = new HashMap<String, Object>();

	public static SharedPreferences getDefaultSharedPreferences(Context context) {
		return new SharedPreferences() {
			@Override
			public Map<String, ?> getAll() {
				synchronized (stored) {
					return new HashMap<String, Object>(stored);
				}
			}
		};
	}
}
