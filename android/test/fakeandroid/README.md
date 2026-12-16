# Stand-ins for Android

Just enough of Android's classes to run `TtsService` in a desktop Java, with the real
engine behind it. Only what the service uses is here. The real signatures are checked
another way: the whole app is compiled against the Android framework by
`android/test/run_desktop.sh` when that jar is there.

`SynthesisCallback` is an interface in Android too; the test supplies one that follows
the rules of Android's own (`PlaybackSynthesisCallback`): `start` once, blocks no
larger than `getMaxBufferSize`, an error from every call after a stop.

The same files are in both engines' repositories; edit them in `infovox-230-reborn`.
