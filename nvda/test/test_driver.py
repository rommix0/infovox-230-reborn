"""Tests of the Infovox 230 Reborn driver for NVDA: the real driver code and the real
engine, with stand-ins for NVDA's modules (fakenvda/). Build the add-on first
(nvda/build_addon.sh puts the engine library and the language files in place).

    python nvda/test/test_driver.py
"""
import array
import ctypes
import os
import random
import shutil
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "fakenvda"))
sys.path.insert(0, os.path.join(HERE, "..", "addon", "synthDrivers"))

# the dictionaries of the test, not the user's own
APPDATA = tempfile.mkdtemp(prefix="ivxtest")
os.environ["APPDATA"] = APPDATA

import config  # noqa: E402
import nvwave  # noqa: E402
from logHandler import log  # noqa: E402
from synthDriverHandler import synthIndexReached, synthDoneSpeaking  # noqa: E402
from speech.commands import (  # noqa: E402
	IndexCommand,
	CharacterModeCommand,
	BreakCommand,
	PitchCommand,
	RateCommand,
	VolumeCommand,
	LangChangeCommand,
	BaseProsodyCommand,
)
import infovox230  # noqa: E402

RATE = infovox230.SAMPLE_RATE
CHECKS = [0]
FAILS = []


def check(cond, msg):
	CHECKS[0] += 1
	if not cond:
		FAILS.append(msg)
		print("FAIL:", msg)
	return cond


def ms(nbytes):
	return nbytes * 1000.0 / 2 / RATE


def peak(audio):
	a = array.array("h", audio)
	return max(abs(v) for v in a) if a else 0


# ---- the driver under test ---------------------------------------------------------------------

events = []
synth = None


def onIndex(synth=None, index=None):
	p = synth._player
	events.append(("index", index, p.firing if p.firing is not None else len(p.allFed), time.perf_counter()))


def onDone(synth=None):
	events.append(("done", None, len(synth._player.allFed), time.perf_counter()))


synthIndexReached.register(onIndex)
synthDoneSpeaking.register(onDone)


def newSynth():
	global synth
	synth = infovox230.SynthDriver()
	synth.initSettings()
	BaseProsodyCommand.synth = synth
	return synth


def run(seq, timeout=60):
	"""speak seq and wait for synthDoneSpeaking: (audio, [(kind, index, byte position)])"""
	del events[:]
	p = synth._player
	start = len(p.allFed)
	synth.speak(seq)
	t = time.time()
	while not (events and events[-1][0] == "done"):
		if time.time() - t > timeout:
			check(False, "no synthDoneSpeaking for %r" % (seq[:3],))
			break
		time.sleep(0.001)
	time.sleep(0.005)
	return bytes(p.allFed[start:]), [(e[0], e[1], e[2] - start) for e in events]


def direct(steps, lang=0, speed=100, speaker=0, maxPause=400):
	"""the same utterance straight from the engine library, on a new engine:
	(audio, [(mark, byte position)])"""
	dll = infovox230._loadDll()
	audio = bytearray()
	marks = []

	def cb(user, samples, count, mark):
		if count > 0:
			audio.extend(ctypes.string_at(samples, count * 2))
		else:
			marks.append((mark, len(audio)))
		return 0

	c = infovox230.AUDIO_CALLBACK(cb)
	h = dll.ivd_open()
	path = infovox230._languagePath(dll.ivd_language_file(lang).decode(), "2.2")
	assert dll.ivd_load_file_w(h, path) == 0
	dll.ivd_config(h, infovox230.CFG_SAMPLE_RATE, RATE)
	dll.ivd_config(h, infovox230.CFG_TRIM_START, 1)
	dll.ivd_config(h, infovox230.CFG_END_PAUSE_MS, infovox230.END_PAUSE_MS)
	dll.ivd_config(h, infovox230.CFG_MAX_PAUSE_MS, maxPause)
	dll.ivd_config(h, infovox230.CFG_TEXT_MODE, 8)
	assert dll.ivd_begin(h, c, None) == 0
	dll.ivd_set(h, infovox230.IVD_SPEAKER, speaker)
	for param in (infovox230.IVD_PITCH, infovox230.IVD_INTONATION, infovox230.IVD_ASPIRATION):
		dll.ivd_set(h, param, max(dll.ivd_preset(lang, speaker, param), 0))
	dll.ivd_set(h, infovox230.IVD_SPEED, speed)
	for step in steps:
		if isinstance(step, str):
			data = step.encode("utf-8")
			assert dll.ivd_text(h, data, len(data)) == 0
		else:
			assert dll.ivd_mark(h, step) == 0
	assert dll.ivd_end(h) == 0
	dll.ivd_close(h)
	return bytes(audio), marks


# ---- tests ---------------------------------------------------------------------------------------


def test_load():
	check(infovox230.SynthDriver.check(), "check() says the engine is there")
	newSynth()
	voices = synth.availableVoices
	check(len(voices) == 12, "12 voices, one for each language: %d" % len(voices))
	check(list(voices)[0] == "en-US" and voices["en-US"].language == "en_US", "the first voice is American English")
	check(voices["sv-SE"].displayName == "Swedish", "voice names are the language names")
	check(
		list(synth.availableVariants) == ["male", "female", "giant", "child", "zombie"],
		"5 speakers as variants: %s" % list(synth.availableVariants),
	)
	check(synth.language == "en_US", "language of the voice")
	for setting in synth.supportedSettings:
		check(hasattr(synth, setting.id), "the driver has the setting %s" % setting.id)
	# list settings: NVDA looks their choices up by a name made from the id
	for settingId in ("sentencepause", "textmode", "ruleset"):
		choices = synth.availableChoices(settingId)
		check(getattr(synth, settingId) in choices, "%s: its value is one of its choices" % settingId)
	ids = [s.id for s in synth.supportedSettings]
	check(len(ids) == len(set(ids)), "setting ids are unique")
	keys = [s.displayNameWithAccelerator.split("&")[1][0].lower() for s in synth.supportedSettings]
	check(len(keys) == len(set(keys)), "access keys of the settings are unique: %s" % keys)


def test_exact():
	"""what reaches the player is the engine's audio, whole and in order, with the
	indexes at the engine's mark positions"""
	steps = ["Hello world. ", 0, "This is a test of the index marks. ", 1, "The end.", 2]
	want, marks = direct(steps)
	seq = [IndexCommand(10 + s) if isinstance(s, int) else s for s in steps]
	got, ev = run(seq)
	check(len(got) > RATE, "audio is produced: %.0f ms" % ms(len(got)))
	check(got == want, "the audio equals the engine's own, byte for byte (%d and %d bytes)" % (len(got), len(want)))
	check(
		[(k, i) for k, i, _p in ev] == [("index", 10), ("index", 11), ("index", 12), ("done", None)],
		"indexes and done arrive in order: %s" % [(k, i) for k, i, _p in ev],
	)
	check(
		[p for k, _i, p in ev if k == "index"] == [p for _m, p in marks],
		"each index is reported at the end of the audio before it: %s, engine %s"
		% ([p for k, _i, p in ev if k == "index"], [p for _m, p in marks]),
	)
	check(marks[0][1] > 0 and marks[1][1] > marks[0][1], "the marks are inside the speech")


def test_indexes():
	# an index before any text is reached at once; a sequence with no text still answers
	_audio, ev = run([IndexCommand(1), "One. ", IndexCommand(2)])
	check([(k, i) for k, i, _p in ev] == [("index", 1), ("index", 2), ("done", None)], "index before the text: %s" % ev)
	check(ev[0][2] == 0, "the index before the text is at position 0")
	audio, ev = run([IndexCommand(5), IndexCommand(6)])
	check([(k, i) for k, i, _p in ev] == [("index", 5), ("index", 6), ("done", None)], "indexes without text: %s" % ev)
	check(len(audio) == 0, "no audio without text")
	audio, ev = run([])
	check([e[0] for e in ev] == ["done"], "an empty sequence is done at once")
	audio, ev = run(["   "])
	check([e[0] for e in ev] == ["done"], "blanks only: done")
	# many indexes
	seq = []
	for i in range(40):
		seq += ["word%d " % i, IndexCommand(100 + i)]
	audio, ev = run(seq)
	got = [i for k, i, _p in ev if k == "index"]
	check(got == list(range(100, 140)), "40 indexes in order")
	pos = [p for k, _i, p in ev if k == "index"]
	check(pos == sorted(pos) and pos[-1] <= len(audio), "their positions rise")


def test_queue():
	"""speech queued behind speech is spoken in order"""
	del events[:]
	p = synth._player
	start = len(p.allFed)
	synth.speak(["First sentence. ", IndexCommand(1)])
	synth.speak(["Second sentence. ", IndexCommand(2)])
	synth.speak(["Third. ", IndexCommand(3)])
	t = time.time()
	while len([e for e in events if e[0] == "done"]) < 3 and time.time() - t < 30:
		time.sleep(0.001)
	kinds = [(e[0], e[1]) for e in events]
	check(
		kinds == [("index", 1), ("done", None), ("index", 2), ("done", None), ("index", 3), ("done", None)],
		"three queued utterances: %s" % kinds,
	)
	check(len(p.allFed) - start > RATE, "all three were spoken")


def test_cancel():
	p = synth._player
	text = "This is a long sentence that keeps the engine busy for quite a while. " * 30
	random.seed(1)
	worst = 0.0
	late = 0
	restart = []
	for i in range(80):
		del events[:]
		synth.speak([text, IndexCommand(7), text])
		time.sleep(random.uniform(0, 0.012))
		t = time.perf_counter()
		synth.cancel()
		worst = max(worst, time.perf_counter() - t)
		n = len(p.log)
		nEvents = len(events)
		if i % 2:
			# speak again at once: the new speech must start soon, and alone
			synth.speak(["Next."])
			while not any(e[0] == "feed" and e[1] for e in p.log[n:]):
				if time.perf_counter() - t > 5:
					break
				time.sleep(0.0002)
			restart.append(time.perf_counter() - t)
			tw = time.time()
			while not (events and events[-1][0] == "done") and time.time() - tw < 10:
				time.sleep(0.001)
			check(events and events[-1][0] == "done", "speech after a cancel finishes")
			check(not any(e[0] == "index" for e in events[nEvents:]), "no index of cancelled speech arrives later")
			lastStop = max(j for j, e in enumerate(p.log) if e[0] == "stop")
			fed = b"".join(e[1] for e in p.log[lastStop + 1 :] if e[0] == "feed")
			if not (0 < ms(len(fed)) < 2000):
				late += 1
		else:
			time.sleep(0.01)
			if any(e[0] == "feed" for e in p.log[n:]):
				late += 1
			check(len(events) == nEvents, "no index or done after cancel")
			check(p.waiting() == 0, "nothing waits in the player after cancel")
	check(late == 0, "no audio of cancelled speech reaches the player after cancel (%d times)" % late)
	check(worst < 0.05, "cancel returns fast: worst %.2f ms" % (worst * 1000))
	restart.sort()
	check(restart[-1] < 0.25, "new speech starts soon after a cancel: worst %.1f ms" % (restart[-1] * 1000))
	print(
		"  cancel: worst %.2f ms; first audio of new speech after a cancel: median %.1f ms, worst %.1f ms"
		% (worst * 1000, restart[len(restart) // 2] * 1000, restart[-1] * 1000),
	)
	# cancel with nothing speaking, twice
	synth.cancel()
	synth.cancel()
	audio, ev = run(["Still here."])
	check(len(audio) > 0 and ev[-1][0] == "done", "speech works after cancels with nothing speaking")


def test_latency():
	p = synth._player
	times = []
	for text in ("a", "Hello.", "The quick brown fox jumps over the lazy dog. " * 4):
		for _ in range(5):
			synth.cancel()
			n = len(p.log)
			t = time.perf_counter()
			synth.speak([text])
			while not any(e[0] == "feed" and e[1] for e in p.log[n:]):
				if time.perf_counter() - t > 5:
					break
				time.sleep(0.0001)
			times.append(time.perf_counter() - t)
			tw = time.time()
			while not (events and events[-1][0] == "done") and time.time() - tw < 20:
				time.sleep(0.001)
	times.sort()
	check(times[-1] < 0.1, "first audio soon after speak: worst %.1f ms" % (times[-1] * 1000))
	print("  first audio after speak: median %.1f ms, worst %.1f ms" % (times[len(times) // 2] * 1000, times[-1] * 1000))


def test_prosody():
	text = "The quick brown fox jumps over the lazy dog."
	base, _ = run([text])
	synth.rate = 80
	fast, _ = run([text])
	synth.rate = 20
	slow, _ = run([text])
	synth.rate = 50
	check(len(fast) < len(base) * 0.75 < len(slow) * 0.75, "rate: %.0f, %.0f, %.0f ms" % (ms(len(slow)), ms(len(base)), ms(len(fast))))
	synth.rateBoost = True
	boosted, _ = run([text])
	synth.rateBoost = False
	check(len(boosted) < len(base) * 0.7, "rate boost: %.0f ms instead of %.0f" % (ms(len(boosted)), ms(len(base))))
	check(infovox230.rateToSpeed(50, False) == 100, "rate 50 is the engine's normal speed")
	check(infovox230.rateToSpeed(0, False) == 50 and infovox230.rateToSpeed(100, False) == 400, "rate 0 and 100")
	check(infovox230.rateToSpeed(100, True) == 800, "rate boost doubles the speed")
	# a rate command inside the sequence
	mixed, _ = run([RateCommand(offset=30), text, RateCommand()])
	check(len(mixed) < len(base) * 0.8, "RateCommand: %.0f ms" % ms(len(mixed)))
	# pitch: the audio changes, the length stays about the same
	synth.pitch = 80
	high, _ = run([text])
	synth.pitch = 0
	low, _ = run([text])
	synth.pitch = 50
	check(high != base and low != base and peak(low) > 1000, "pitch changes the voice, and pitch 0 still speaks")
	capital, _ = run([PitchCommand(offset=30), "A", PitchCommand(), " b"])
	check(len(capital) > 2000, "PitchCommand around a capital letter")
	synth.inflection = 0
	flat, _ = run([text])
	synth.inflection = 50
	check(flat != base, "inflection changes the voice")
	synth.aspiration = 90
	whisper, _ = run([text])
	synth.aspiration = 0
	check(whisper != base, "aspiration changes the voice")
	for variant in synth.availableVariants:
		synth.variant = variant
		audio, _ = run(["Hello there."])
		check(peak(audio) > 1000, "speaker %s speaks" % variant)
	synth.variant = "male"
	# volume
	synth.volume = 50
	quiet, _ = run([text])
	synth.volume = 100
	check(0.4 < peak(quiet) / float(peak(base)) < 0.6, "volume 50 halves the level: %d and %d" % (peak(quiet), peak(base)))
	two, ev = run(["One two three four. ", VolumeCommand(multiplier=0.25), IndexCommand(1), "One two three four."])
	cut = [p for k, _i, p in ev if k == "index"][0]
	check(
		peak(two[cut:]) < peak(two[:cut]) * 0.4,
		"VolumeCommand: the level after it is %d, before it %d" % (peak(two[cut:]), peak(two[:cut])),
	)
	after, _ = run(["One two three four."])
	check(peak(after) > peak(two[:cut]) * 0.8, "the next utterance is at full volume again")


def test_commands():
	word, _ = run(["abc"])
	spelled, _ = run([CharacterModeCommand(True), "abc", CharacterModeCommand(False)])
	check(len(spelled) > len(word) * 1.3, "character mode spells: %.0f ms, the word %.0f ms" % (ms(len(spelled)), ms(len(word))))
	mixed, ev = run(["Before. ", CharacterModeCommand(True), "xyz", IndexCommand(3), CharacterModeCommand(False), " After."])
	check([(k, i) for k, i, _p in ev] == [("index", 3), ("done", None)], "character mode in the middle: %s" % ev)
	check(len(mixed) > len(spelled), "text before and after the spelled part is spoken")
	plain, _ = run(["One. ", "Two."])
	withBreak, _ = run(["One. ", BreakCommand(time=700), "Two."])
	extra = ms(len(withBreak)) - ms(len(plain))
	check(600 < extra < 800, "BreakCommand of 700 ms adds %.0f ms" % extra)
	# languages
	check(synth._languageFor("sv_SE", 0) == synth._langIndex["sv-SE"], "sv_SE is Swedish")
	check(synth._languageFor("de", 0) == synth._langIndex["de-DE"], "de is German")
	check(synth._languageFor("no", 0) == synth._langIndex["nb-NO"], "no is Norwegian")
	check(synth._languageFor("en", 0) == 0, "en with an American voice stays American")
	check(synth._languageFor("pt_BR", 0) == 0 and synth._languageFor(None, 0) == 0, "an unknown language keeps the voice")
	synth.voice = "en-GB"
	check(synth._languageFor("en", 1) == synth._langIndex["en-GB"], "en with a British voice stays British")
	check(synth._languageFor("en_US", 1) == 0, "en_US is American")
	synth.voice = "en-US"
	english, _ = run(["Hello. ", "Hello. "])
	both, ev = run(["Hello. ", LangChangeCommand("sv_SE"), "Hej, jag talar svenska. ", IndexCommand(4), LangChangeCommand(None), "Hello."])
	check((synth._langIndex["sv-SE"], "2.2") in synth._engines, "the Swedish rules were loaded for the Swedish text")
	check(len(both) > len(english) and [e[0] for e in ev] == ["index", "done"], "a sequence in two languages is spoken")
	for voice in synth.availableVoices:
		synth.voice = voice
		audio, ev = run(["1 2 3."])
		check(peak(audio) > 1000 and ev[-1][0] == "done", "voice %s speaks" % voice)
	synth.voice = "en-US"
	check(len(synth._engines) == 12, "every language was loaded once: %d engines" % len(synth._engines))


def test_settings():
	text = "First sentence. Second sentence. Third sentence."
	synth.sentencepause = "0"
	own, _ = run([text])
	synth.sentencepause = "80"
	short, _ = run([text])
	synth.sentencepause = "400"
	middle, _ = run([text])
	check(
		len(short) < len(middle) < len(own),
		"longest pause between sentences: %.0f ms (80), %.0f ms (400), %.0f ms (engine)" % (ms(len(short)), ms(len(middle)), ms(len(own))),
	)
	synth.textmode = "spell"
	spelled, _ = run(["abc"])
	synth.textmode = "words"
	words, _ = run([text])
	synth.textmode = "sentences"
	word, _ = run(["abc"])
	check(len(spelled) > len(word) * 1.3 and len(words) > 0, "text modes: spell %.0f ms, word %.0f ms" % (ms(len(spelled)), ms(len(word))))
	synth.ruleset = "1.12"
	old, ev = run(["Hello world."])
	check((0, "1.12") in synth._engines and len(old) > 0, "rules version 1.12 is loaded and speaks")
	synth.ruleset = "2.2"
	synth.sentencepause = "bad"
	synth.textmode = "bad"
	synth.ruleset = "bad"
	synth.variant = "bad"
	synth.voice = "bad"
	check(
		(synth.sentencepause, synth.textmode, synth.ruleset, synth.variant, synth.voice) == ("400", "sentences", "2.2", "male", "en-US"),
		"values that are not choices are refused",
	)
	synth.rate = 500
	synth.pitch = -3
	check(synth.rate == 100 and synth.pitch == 0, "numbers are kept in range")
	synth.rate = 50
	synth.pitch = 50


def test_dictionary():
	folder = os.path.join(APPDATA, infovox230.DICT_FOLDER)
	common = os.path.join(folder, "dictionary.txt")
	own = os.path.join(folder, "dictionary-en-US.txt")
	check(os.path.isfile(common) and os.path.isfile(own), "the dictionary files are made with a help text")
	check(open(common, "rb").read() == infovox230.DICT_HELP, "the help text is in the file")
	short, _ = run(["cat"])
	with open(common, "ab") as f:
		f.write(b"cat = extraordinarily complicated\r\n")
	longer, _ = run(["cat"])
	check(len(longer) > len(short) * 1.8, "an entry in dictionary.txt is used at once: %.0f ms, was %.0f ms" % (ms(len(longer)), ms(len(short))))
	synth.dictionary = False
	off, _ = run(["cat"])
	synth.dictionary = True
	check(len(off) < len(longer) * 0.7, "dictionaries off: %.0f ms" % ms(len(off)))
	with open(own, "ab") as f:
		f.write(b"dog = a very long replacement text indeed\r\n")
	dog, _ = run(["dog"])
	check(len(dog) > len(short) * 1.8, "an entry in the language's own dictionary is used: %.0f ms" % ms(len(dog)))
	with open(common, "wb") as f:
		f.write(infovox230.DICT_HELP)
	again, _ = run(["cat"])
	check(len(again) < len(longer) * 0.7, "a removed entry is gone at once: %.0f ms" % ms(len(again)))


def test_trimming():
	"""with NVDA's own trimming of silence before speech (on by default in NVDA)"""
	global synth
	synth.terminate()
	check(not synth._thread.is_alive() and synth._engines == {}, "terminate ends the thread and frees the engines")
	config.conf["speech"]["trimLeadingSilence"] = True
	newSynth()
	audio, ev = run([IndexCommand(1), "Hello world. ", IndexCommand(2), BreakCommand(time=300), IndexCommand(3), "Bye.", IndexCommand(4)])
	check(
		[(k, i) for k, i, _p in ev] == [("index", 1), ("index", 2), ("index", 3), ("index", 4), ("done", None)],
		"indexes with NVDA's silence trimming: %s" % [(k, i) for k, i, _p in ev],
	)
	check(len(audio) > RATE, "audio with NVDA's silence trimming")
	synth.terminate()
	config.conf["speech"]["trimLeadingSilence"] = False


def main():
	t = time.time()
	for test in (
		test_load,
		test_exact,
		test_indexes,
		test_queue,
		test_latency,
		test_cancel,
		test_prosody,
		test_commands,
		test_settings,
		test_dictionary,
		test_trimming,
	):
		print(test.__name__)
		test()
	check(log.errors == [], "no errors in the log: %s" % log.errors)
	check(log.warnings == [], "no warnings in the log: %s" % log.warnings)
	shutil.rmtree(APPDATA, ignore_errors=True)
	bits = 64 if sys.maxsize > 2**32 else 32
	print(
		"nvda driver test (Python %d.%d, %d-bit): %d checks, %d failures, %.0f s"
		% (sys.version_info[0], sys.version_info[1], bits, CHECKS[0], len(FAILS), time.time() - t),
	)
	return 1 if FAILS else 0


if __name__ == "__main__":
	sys.exit(main())
