# Infovox 230 Reborn: synthesizer driver for NVDA.
# The engine is the C port of the Infovox 230 synthesizer, reached through its
# streaming driver (driver/ivxdrv.h), loaded from lib/x64/ivxdrv.dll (64-bit NVDA) or
# lib/x86/ivxdrv.dll (32-bit NVDA). The language files are in ivx22 (rules version 2.2)
# and ivx112 (version 1.12).
# Written for NVDA 2025.1 (Python 3.11, 32-bit) to 2026.3 (Python 3.13, 64-bit).

import ctypes
import os
from collections import OrderedDict

import globalVars
from logHandler import log
from synthDriverHandler import VoiceInfo
from autoSettingsUtils.driverSetting import DriverSetting, NumericDriverSetting, BooleanDriverSetting
from autoSettingsUtils.utils import StringParameterInfo

from ._stream import StreamSynthDriver, AUDIO_CALLBACK, clamp, libraryFolder

try:
	import addonHandler

	addonHandler.initTranslation()
except Exception:
	pass
try:
	_
except NameError:

	def _(s):
		return s


HERE = os.path.dirname(os.path.abspath(__file__))

# ivd_set
IVD_SPEAKER, IVD_PITCH, IVD_INTONATION, IVD_ASPIRATION, IVD_SPEED = range(5)
# ivd_config
(
	CFG_SAMPLE_RATE,
	CFG_TEXT_MODE,
	CFG_CHARSET,
	CFG_TRIM_START,
	CFG_END_PAUSE_MS,
	CFG_BLOCK,
	CFG_MAX_PAUSE_MS,
) = range(7)

SAMPLE_RATE = 22050
#: silence kept after the last word; the engine's own is about a second
END_PAUSE_MS = 60
#: NVDA's pitch 0 is this engine pitch; below it speech is too low to follow
PITCH_FLOOR = 20

#: language rules: id -> (shown name, folder)
RULESETS = OrderedDict(
	(
		("2.2", (_("2.2 (newer)"), "ivx22")),
		("1.12", (_("1.12 (older)"), "ivx112")),
	),
)
#: text mode: id -> (shown name, engine flags)
TEXT_MODES = OrderedDict(
	(
		("sentences", (_("Whole sentences"), 8)),
		("words", (_("Word by word"), 4)),
		("spell", (_("Spell every character"), 1)),
	),
)
#: longest pause between sentences: id -> shown name; the id is in milliseconds
SENTENCE_PAUSES = OrderedDict(
	(
		("0", _("As the engine makes them (about 900 ms)")),
		("600", _("600 ms")),
		("400", _("400 ms")),
		("250", _("250 ms")),
		("150", _("150 ms")),
		("80", _("80 ms")),
	),
)

DICT_FOLDER = "Infovox 230 Reborn"
DICT_HELP = (
	b"\xef\xbb\xbf"
	b"# Pronunciation dictionary for Infovox 230 Reborn.\r\n"
	b"# One entry on each line:  word = replacement\r\n"
	b"#   hello = hullo          every form of the word, upper or lower case\r\n"
	b"#   !NASA = nassa          only with exactly these capitals\r\n"
	b"#   ?gnocchi = nyokkee     only if the engine's own word list lacks the word\r\n"
	b"#   word = /.../           between slashes: phoneme names of the language\r\n"
	b"# Lines that start with # are notes. Save the file; the voice uses it at once.\r\n"
)

_dll = None


def _loadDll():
	global _dll
	if _dll is not None:
		return _dll
	dll = ctypes.CDLL(os.path.join(HERE, "lib", libraryFolder(), "ivxdrv.dll"))
	c_int, c_void_p, c_char_p = ctypes.c_int, ctypes.c_void_p, ctypes.c_char_p
	for name, restype, argtypes in (
		("ivd_version", c_int, []),
		("ivd_open", c_void_p, []),
		("ivd_close", None, [c_void_p]),
		("ivd_load_file_w", c_int, [c_void_p, ctypes.c_wchar_p]),
		("ivd_config", c_int, [c_void_p, c_int, c_int]),
		("ivd_begin", c_int, [c_void_p, AUDIO_CALLBACK, c_void_p]),
		("ivd_set", c_int, [c_void_p, c_int, c_int]),
		("ivd_text", c_int, [c_void_p, c_char_p, c_int]),
		("ivd_mark", c_int, [c_void_p, c_int]),
		("ivd_silence", c_int, [c_void_p, c_int]),
		("ivd_end", c_int, [c_void_p]),
		("ivd_abort", None, [c_void_p]),
		("ivd_set_volume", None, [c_void_p, c_int]),
		("ivd_dict_load", c_int, [c_void_p, c_char_p, c_int]),
		("ivd_dict_clear", None, [c_void_p]),
		("ivd_num_languages", c_int, []),
		("ivd_language_file", c_char_p, [c_int]),
		("ivd_language_name", c_char_p, [c_int]),
		("ivd_language_code", c_char_p, [c_int]),
		("ivd_num_speakers", c_int, []),
		("ivd_speaker_name", c_char_p, [c_int]),
		("ivd_preset", c_int, [c_int, c_int, c_int]),
	):
		function = getattr(dll, name)
		function.restype = restype
		function.argtypes = argtypes
	if dll.ivd_version() < 0x0100:
		raise RuntimeError("ivxdrv.dll is too old")
	_dll = dll
	return dll


def _languagePath(fileName, ruleset):
	"""path of a language file; the newer rules stand in for a missing older file"""
	for folder in (RULESETS[ruleset][1], RULESETS["2.2"][1]):
		path = os.path.join(HERE, folder, fileName + ".ivx")
		if os.path.isfile(path):
			return path
	return None


def _scale(value, low, middle, high):
	"""0..100 to low..high, with 50 at middle"""
	value = clamp(value, 0, 100)
	if value <= 50:
		return int(round(low + (middle - low) * value / 50.0))
	return int(round(middle + (high - middle) * (value - 50) / 50.0))


def rateToSpeed(rate, boost):
	"""NVDA rate 0..100 to percent of the engine's normal speed (150 words a minute):
	0 is half, 50 is normal, 100 is four times; rate boost doubles it."""
	rate = clamp(rate, 0, 100)
	if rate <= 50:
		speed = 100.0 * 2 ** ((rate - 50) / 50.0)
	else:
		speed = 100.0 * 4 ** ((rate - 50) / 50.0)
	if boost:
		speed *= 2
	return int(clamp(round(speed), 2, 1000))


def _stamp(path):
	try:
		st = os.stat(path)
		return (st.st_mtime_ns, st.st_size)
	except OSError:
		return None


class SynthDriver(StreamSynthDriver):
	name = "infovox230"
	# Translators: name of the synthesizer in the synthesizer selection dialog
	description = _("Infovox 230 Reborn")
	sampleRate = SAMPLE_RATE
	logName = "Infovox 230 Reborn"

	supportedSettings = (
		StreamSynthDriver.VoiceSetting(),
		StreamSynthDriver.VariantSetting(),
		StreamSynthDriver.RateSetting(),
		StreamSynthDriver.RateBoostSetting(),
		StreamSynthDriver.PitchSetting(),
		StreamSynthDriver.InflectionSetting(),
		StreamSynthDriver.VolumeSetting(),
		NumericDriverSetting(
			"aspiration",
			# Translators: a slider in the voice settings: how breathy the voice is
			_("A&spiration"),
			availableInSettingsRing=True,
			defaultVal=0,
		),
		DriverSetting(
			"sentencepause",
			# Translators: a list in the voice settings
			_("&Longest pause between sentences"),
			availableInSettingsRing=True,
			defaultVal="400",
		),
		DriverSetting(
			"textmode",
			# Translators: a list in the voice settings
			_("Te&xt mode"),
			availableInSettingsRing=False,
			defaultVal="sentences",
		),
		DriverSetting(
			"ruleset",
			# Translators: a list in the voice settings
			_("Language rules versio&n"),
			availableInSettingsRing=False,
			defaultVal="2.2",
		),
		BooleanDriverSetting(
			"dictionary",
			# Translators: a check box in the voice settings
			_("Use the pronunciation &dictionaries"),
			availableInSettingsRing=False,
			defaultVal=True,
		),
	)

	@classmethod
	def check(cls):
		try:
			dll = _loadDll()
			return _languagePath(dll.ivd_language_file(0).decode("ascii"), "2.2") is not None
		except Exception:
			log.debugWarning("Infovox 230 Reborn: the engine could not be loaded", exc_info=True)
			return False

	def __init__(self):
		super().__init__()
		dll = self._dll = _loadDll()
		# the languages: (voice id, shown name, NVDA language code, file name)
		self._langs = []
		for i in range(dll.ivd_num_languages()):
			code = dll.ivd_language_code(i).decode("ascii")
			self._langs.append(
				(
					code,
					dll.ivd_language_name(i).decode("ascii"),
					code.replace("-", "_"),
					dll.ivd_language_file(i).decode("ascii"),
				),
			)
		self._langIndex = dict((entry[0], i) for i, entry in enumerate(self._langs))
		self._speakers = [dll.ivd_speaker_name(i).decode("ascii") for i in range(dll.ivd_num_speakers())]
		self._voice = self._langs[0][0]
		self._variant = self._speakers[0].lower()
		self._rate = 50
		self._rateBoost = False
		self._pitch = 50
		self._inflection = 50
		self._volume = 100
		self._aspiration = 0
		self._sentencepause = "400"
		self._textmode = "sentences"
		self._ruleset = "2.2"
		self._dictionary = True
		# only the speaking thread touches the engines
		self._engines = {}  # (language, rules id) -> engine handle
		self._dictSig = {}  # engine handle -> what its dictionary was read from
		self._current = None  # the engine that is speaking
		self._startStreaming()

	# ---- engines ---------------------------------------------------------------------------

	def _engine(self, lang, ruleset):
		"""the engine for a language, loaded when it is first needed"""
		key = (lang, ruleset)
		handle = self._engines.get(key)
		if handle:
			return handle
		dll = self._dll
		path = _languagePath(self._langs[lang][3], ruleset)
		if path is None:
			raise RuntimeError("no language file for %s" % self._langs[lang][0])
		handle = dll.ivd_open()
		if not handle:
			raise MemoryError("ivd_open")
		result = dll.ivd_load_file_w(handle, path)
		if result != 0:
			dll.ivd_close(handle)
			raise RuntimeError("ivd_load_file_w(%s) returned %d" % (path, result))
		dll.ivd_config(handle, CFG_SAMPLE_RATE, SAMPLE_RATE)
		self._engines[key] = handle
		self._makeDictionaryFiles(lang)
		return handle

	def _prepare(self):
		"""load the selected voice's language ahead of the first speech"""
		lang, ruleset = self._langIndex[self._voice], self._ruleset

		def load():
			self._engine(lang, ruleset)

		self._onThread(load)

	def _engineClose(self):
		for handle in self._engines.values():
			self._dll.ivd_close(handle)
		self._engines = {}
		self._current = None

	# ---- the user's dictionaries: the same files as the SAPI 5 voices use ------------------------

	def _dictionaryPaths(self, lang):
		base = os.environ.get("APPDATA")
		if not base:
			return None
		folder = os.path.join(base, DICT_FOLDER)
		return (
			os.path.join(folder, "dictionary.txt"),
			os.path.join(folder, "dictionary-%s.txt" % self._langs[lang][0]),
		)

	def _makeDictionaryFiles(self, lang):
		"""put empty dictionary files with a few lines of help where the user finds them"""
		if getattr(globalVars.appArgs, "secure", False):
			return
		paths = self._dictionaryPaths(lang)
		if not paths:
			return
		try:
			os.makedirs(os.path.dirname(paths[0]), exist_ok=True)
			for path in paths:
				if not os.path.exists(path):
					with open(path, "wb") as f:
						f.write(DICT_HELP)
		except OSError:
			log.debugWarning("Infovox 230 Reborn: could not write the dictionary files", exc_info=True)

	def _syncDictionary(self, handle, lang, on):
		"""keep the engine's dictionary equal to the files; read them only when they change"""
		paths = self._dictionaryPaths(lang) if on else None
		sig = tuple(_stamp(path) for path in paths) if paths else None
		if self._dictSig.get(handle) == sig:
			return
		self._dictSig[handle] = sig
		dll = self._dll
		dll.ivd_dict_clear(handle)
		for path in paths or ():
			try:
				with open(path, "rb") as f:
					data = f.read(8 * 1024 * 1024)
			except OSError:
				continue
			if data:
				dll.ivd_dict_load(handle, data, len(data))

	# ---- the engine side of StreamSynthDriver ---------------------------------------------------

	def _settingsSnapshot(self):
		return {
			"lang": self._langIndex[self._voice],
			"speaker": self._speakerIndex(),
			"rate": self._rate,
			"boost": self._rateBoost,
			"pitch": self._pitch,
			"inflection": self._inflection,
			"aspiration": self._aspiration,
			"volume": self._volume,
			"maxPause": int(self._sentencepause),
			"mode": TEXT_MODES[self._textmode][1],
			"ruleset": self._ruleset,
			"dictionary": self._dictionary,
		}

	def _speakerIndex(self):
		for i, speaker in enumerate(self._speakers):
			if speaker.lower() == self._variant:
				return i
		return 0

	def _languageFor(self, code, default):
		"""NVDA language code (en, en_GB, sv-SE) to a language of the engine"""
		own = self._langIndex[self._voice]
		if not code:
			return own
		code = code.replace("-", "_").lower()
		for i, entry in enumerate(self._langs):
			if entry[2].lower() == code:
				return i
		primary = code.split("_")[0]
		if primary in ("no", "nn"):
			primary = "nb"
		# the selected voice first: for "en" with a British voice, stay British
		for i in [own] + list(range(len(self._langs))):
			if self._langs[i][2].lower().split("_")[0] == primary:
				return i
		return own

	def _enginePitchValue(self, settings, state):
		preset = self._dll.ivd_preset(state.lang, settings["speaker"], IVD_PITCH)
		return _scale(state.pitch, min(PITCH_FLOOR, preset), preset, 100)

	def _engineBegin(self, settings, state):
		dll = self._dll
		lang, speaker = state.lang, settings["speaker"]
		handle = self._engine(lang, settings["ruleset"])
		dll.ivd_config(handle, CFG_TRIM_START, 1)
		dll.ivd_config(handle, CFG_END_PAUSE_MS, END_PAUSE_MS)
		dll.ivd_config(handle, CFG_MAX_PAUSE_MS, settings["maxPause"] if settings["maxPause"] > 0 else -1)
		dll.ivd_config(handle, CFG_TEXT_MODE, 1 if state.spell else settings["mode"])
		self._syncDictionary(handle, lang, settings["dictionary"])
		dll.ivd_set_volume(handle, settings["volume"])
		self._current = handle
		result = dll.ivd_begin(handle, self._callback, None)
		if result < 0:
			self._current = None
			raise RuntimeError("ivd_begin returned %d" % result)
		# the speaker first: setting it loads that speaker's own pitch, intonation and aspiration
		dll.ivd_set(handle, IVD_SPEAKER, speaker)
		dll.ivd_set(handle, IVD_PITCH, self._enginePitchValue(settings, state))
		preset = dll.ivd_preset(lang, speaker, IVD_INTONATION)
		dll.ivd_set(handle, IVD_INTONATION, _scale(settings["inflection"], 0, preset, 100))
		preset = max(dll.ivd_preset(lang, speaker, IVD_ASPIRATION), 0)
		aspiration = preset + (100 - preset) * clamp(settings["aspiration"], 0, 100) / 100.0
		dll.ivd_set(handle, IVD_ASPIRATION, int(round(aspiration)))
		dll.ivd_set(handle, IVD_SPEED, rateToSpeed(state.rate, settings["boost"]))

	def _engineText(self, text):
		data = text.encode("utf-8", "replace")
		return self._dll.ivd_text(self._current, data, len(data))

	def _engineMark(self, markId):
		return self._dll.ivd_mark(self._current, markId)

	def _engineSilence(self, ms):
		return self._dll.ivd_silence(self._current, ms)

	def _enginePitch(self, settings, state):
		self._dll.ivd_set(self._current, IVD_PITCH, self._enginePitchValue(settings, state))

	def _engineRate(self, settings, state):
		self._dll.ivd_set(self._current, IVD_SPEED, rateToSpeed(state.rate, settings["boost"]))

	# Spelling is a text mode, and a language is a file: the engine takes both only at
	# the start of an utterance. _engineSpell and _engineLanguage of the base class say so.

	def _engineEnd(self):
		handle = self._current
		if not handle:
			return 0
		return self._dll.ivd_end(handle)

	def _engineAbort(self):
		handle = self._current
		if handle:
			self._dll.ivd_abort(handle)

	def _engineVolume(self, percent):
		handle = self._current
		if handle:
			self._dll.ivd_set_volume(handle, percent)

	# ---- settings ------------------------------------------------------------------------------

	def _getAvailableVoices(self):
		return OrderedDict((entry[0], VoiceInfo(entry[0], entry[1], entry[2])) for entry in self._langs)

	def _get_voice(self):
		return self._voice

	def _set_voice(self, value):
		if value in self._langIndex:
			self._voice = value
			# NVDA sets the voice when the synthesizer starts: load its language now
			self._prepare()

	def _getAvailableVariants(self):
		return OrderedDict((name.lower(), VoiceInfo(name.lower(), name)) for name in self._speakers)

	def _get_variant(self):
		return self._variant

	def _set_variant(self, value):
		if value in self.availableVariants:
			self._variant = value

	def _get_rate(self):
		return self._rate

	def _set_rate(self, value):
		self._rate = clamp(int(value), 0, 100)

	def _get_rateBoost(self):
		return self._rateBoost

	def _set_rateBoost(self, value):
		self._rateBoost = bool(value)

	def _get_pitch(self):
		return self._pitch

	def _set_pitch(self, value):
		self._pitch = clamp(int(value), 0, 100)

	def _get_inflection(self):
		return self._inflection

	def _set_inflection(self, value):
		self._inflection = clamp(int(value), 0, 100)

	def _get_volume(self):
		return self._volume

	def _set_volume(self, value):
		self._volume = clamp(int(value), 0, 100)
		# also for the speech that is being spoken
		self._engineVolume(self._volume)

	def _get_aspiration(self):
		return self._aspiration

	def _set_aspiration(self, value):
		self._aspiration = clamp(int(value), 0, 100)

	def _get_availableSentencepauses(self):
		return OrderedDict((key, StringParameterInfo(key, name)) for key, name in SENTENCE_PAUSES.items())

	def _get_sentencepause(self):
		return self._sentencepause

	def _set_sentencepause(self, value):
		if value in SENTENCE_PAUSES:
			self._sentencepause = value

	def _get_availableTextmodes(self):
		return OrderedDict((key, StringParameterInfo(key, entry[0])) for key, entry in TEXT_MODES.items())

	def _get_textmode(self):
		return self._textmode

	def _set_textmode(self, value):
		if value in TEXT_MODES:
			self._textmode = value

	def _get_availableRulesets(self):
		return OrderedDict((key, StringParameterInfo(key, entry[0])) for key, entry in RULESETS.items())

	def _get_ruleset(self):
		return self._ruleset

	def _set_ruleset(self, value):
		if value in RULESETS and value != self._ruleset:
			self._ruleset = value
			self._prepare()

	def _get_dictionary(self):
		return self._dictionary

	def _set_dictionary(self, value):
		self._dictionary = bool(value)
