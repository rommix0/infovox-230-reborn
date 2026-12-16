package android.content.res;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Assets come from folders on disk (asset folder name to real folder), or, like on a
 * phone, from a built APK. In an APK a file is found only by its exact name: "assets/",
 * then the name with "/" between folders, in the case written. That is how Android's
 * own AssetManager finds it, so a wrong name in the APK fails here too. Folders on
 * Windows cannot show such a fault: Windows takes "\" for "/" and ignores the case.
 */
public class AssetManager {
	public static final Map<String, File> folders = new HashMap<String, File>();
	private static ZipFile apk;

	/** Read every asset from this APK from now on, as a phone does. */
	public static void useApk(File file) throws IOException {
		apk = new ZipFile(file);
	}

	public static boolean fromApk() {
		return apk != null;
	}

	public InputStream open(String name) throws IOException {
		if (apk != null) {
			ZipEntry entry = apk.getEntry("assets/" + name);
			if (entry == null || entry.isDirectory())
				throw new IOException("no asset " + name + " in " + apk.getName());
			return apk.getInputStream(entry);
		}
		int slash = name.indexOf('/');
		File folder = slash < 0 ? null : folders.get(name.substring(0, slash));
		if (folder == null)
			throw new IOException("no asset " + name);
		return new FileInputStream(new File(folder, name.substring(slash + 1)));
	}
}
