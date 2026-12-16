# _stream.py: the part of an NVDA synthesizer driver that is the same for every engine
# with a streaming C driver (ivxdrv of Infovox 230 Reborn, kgdrv of Keynote Gold).
# The same file is in both add-ons; edit it in the infovox-230-reborn repository.
#
# What it does:
#   - one thread speaks; NVDA's thread only queues work and never waits for the engine;
#   - audio goes to NVDA's player the moment the engine has it (no block is held back);
#   - an index is reported when the audio before it has been played;
#   - cancel stops the engine in the middle of its work and empties the player, and
#     makes sure that no block of the old speech reaches the player afterwards.
#
# A driver subclasses StreamSynthDriver, sets sampleRate and logName, and fills in the
# _engine... methods. All of them but _engineAbort and _engineVolume run on the
# speaking thread.
#
# Written for NVDA 2025.1 (Python 3.11, 32-bit) to 2026.3 (Python 3.13, 64-bit).

import ctypes
import queue
import threading

import config
import nvwave
from logHandler import log
from synthDriverHandler import SynthDriver, synthIndexReached, synthDoneSpeaking
from speech.commands import (
	IndexCommand,
	CharacterModeCommand,
	BreakCommand,
	PitchCommand,
	RateCommand,
	VolumeCommand,
	LangChangeCommand,
)

#: int callback(void *user, const short *samples, int count, int mark)
AUDIO_CALLBACK = ctypes.CFUNCTYPE(
	ctypes.c_int,
	ctypes.c_void_p,
	ctypes.POINTER(ctypes.c_short),
	ctypes.c_int,
	ctypes.c_int,
)


def clamp(value, low, high):
	return low if value < low else high if value > high else value


def libraryFolder():
	"""name of the folder with the engine library for this NVDA: 64-bit or 32-bit"""
	return "x64" if ctypes.sizeof(ctypes.c_void_p) == 8 else "x86"


class Job(object):
	"""One call of speak: what to do, in order, and the settings at that moment."""

	__slots__ = ("generation", "ops", "marks", "settings", "fed")

	def __init__(self, generation, settings):
		self.generation = generation
		self.ops = []  # (kind, value): text, mark, silence, pitch, rate, spell, lang
		self.marks = []  # mark id -> ("index", NVDA index) or ("volume", percent)
		self.settings = settings
		self.fed = False  # audio of this job has gone to the player

	def addMark(self, kind, value):
		self.marks.append((kind, value))
		self.ops.append(("mark", len(self.marks) - 1))


class State(object):
	"""What changes inside one job."""

	__slots__ = ("lang", "spell", "pitch", "rate")


class StreamSynthDriver(SynthDriver):
	supportedCommands = {
		IndexCommand,
		CharacterModeCommand,
		BreakCommand,
		PitchCommand,
		RateCommand,
		VolumeCommand,
		LangChangeCommand,
	}
	supportedNotifications = {synthIndexReached, synthDoneSpeaking}

	#: samples per second of the engine's audio
	sampleRate = 22050
	#: name used in NVDA's log
	logName = "synthesizer"

	# ---- for the engine driver to fill in ----------------------------------------------------

	def _settingsSnapshot(self):
		"""The settings a job needs, as a dict with at least lang, pitch and rate.
		Runs on NVDA's thread."""
		raise NotImplementedError

	def _languageFor(self, code, default):
		"""The engine's language for an NVDA language code such as en_GB, or default."""
		return default

	def _engineBegin(self, settings, state):
		"""Start an utterance with these settings. Raise when that is not possible."""
		raise NotImplementedError

	def _engineText(self, text):
		raise NotImplementedError

	def _engineMark(self, markId):
		raise NotImplementedError

	def _engineSilence(self, ms):
		raise NotImplementedError

	def _enginePitch(self, settings, state):
		"""state.pitch changed inside an utterance"""

	def _engineRate(self, settings, state):
		"""state.rate changed inside an utterance"""

	def _engineSpell(self, settings, state):
		"""state.spell changed inside an utterance. Return False if the engine can only
		do that between utterances: the utterance is then ended and a new one begun."""
		return False

	def _engineLanguage(self, settings, state):
		"""state.lang changed inside an utterance; as _engineSpell"""
		return False

	def _engineEnd(self):
		"""Speak what is left of the utterance. Returns what the engine returned."""
		raise NotImplementedError

	def _engineAbort(self):
		"""Stop the utterance in progress. Any thread."""

	def _engineVolume(self, percent):
		"""Volume of the audio that follows. Any thread."""

	def _engineClose(self):
		"""Free the engine. Runs after the speaking thread has ended."""

	# ---- start and end -------------------------------------------------------------------------

	def _startStreaming(self):
		"""Call at the end of __init__, when the engine is ready."""
		self._generation = 0  # raised by cancel: older jobs are dead
		self._job = None  # the job being spoken
		self._feedLock = threading.Lock()
		self._feedSeq = 0  # counts blocks fed to the player
		self._player = nvwave.WavePlayer(
			channels=1,
			samplesPerSec=self.sampleRate,
			bitsPerSample=16,
			outputDevice=config.conf["audio"]["outputDevice"],
		)
		self._queue = queue.Queue()
		self._callback = AUDIO_CALLBACK(self._onAudio)  # the engine keeps only the address
		self._thread = threading.Thread(target=self._worker, name=self.logName + " speech")
		self._thread.daemon = True
		self._thread.start()

	def terminate(self):
		self.cancel()
		self._queue.put(None)
		self._thread.join(5)
		if not self._thread.is_alive():
			self._engineClose()
		try:
			self._player.close()
		except Exception:
			log.debugWarning(self.logName + ": closing the player", exc_info=True)
		super().terminate()

	def _onThread(self, function):
		"""Run function() on the speaking thread, between jobs; cancel does not drop it."""
		self._queue.put(function)

	# ---- NVDA's side ---------------------------------------------------------------------------

	def speak(self, speechSequence):
		settings = self._settingsSnapshot()
		job = Job(self._generation, settings)
		ops = job.ops
		lang = settings["lang"]
		for item in speechSequence:
			if isinstance(item, str):
				if item:
					ops.append(("text", item))
			elif isinstance(item, IndexCommand):
				job.addMark("index", item.index)
			elif isinstance(item, CharacterModeCommand):
				ops.append(("spell", bool(item.state)))
			elif isinstance(item, BreakCommand):
				ms = int(item.time)
				if ms > 0:
					ops.append(("silence", min(ms, 60000)))
			elif isinstance(item, PitchCommand):
				ops.append(("pitch", clamp(int(round(item.newValue)), 0, 100)))
			elif isinstance(item, RateCommand):
				ops.append(("rate", clamp(int(round(item.newValue)), 0, 100)))
			elif isinstance(item, VolumeCommand):
				job.addMark("volume", clamp(int(round(item.newValue)), 0, 100))
			elif isinstance(item, LangChangeCommand):
				ops.append(("lang", self._languageFor(item.lang, lang)))
		self._queue.put(job)

	def cancel(self):
		self._generation += 1
		# drop the speech that has not started; keep the other work
		kept = []
		try:
			while True:
				item = self._queue.get_nowait()
				if not isinstance(item, Job):
					kept.append(item)
		except queue.Empty:
			pass
		for item in kept:
			self._queue.put(item)
		self._engineAbort()
		seq = self._feedSeq
		# this also wakes the speaking thread if it waits in the player
		self._player.stop()
		with self._feedLock:
			# a block that was on its way while the player stopped would be played
			# when the next speech starts: empty the player once more
			if self._feedSeq != seq:
				self._player.stop()

	def pause(self, switch):
		self._player.pause(switch)

	# ---- the speaking thread -------------------------------------------------------------------

	def _cancelled(self, job):
		return job.generation != self._generation

	def _worker(self):
		while True:
			item = self._queue.get()
			if item is None:
				break
			try:
				if isinstance(item, Job):
					self._speakJob(item)
				else:
					item()
			except Exception:
				log.error(self.logName + ": speech thread", exc_info=True)

	def _speakJob(self, job):
		if self._cancelled(job):
			return
		self._job = job
		try:
			self._runOps(job)
		except Exception:
			log.error(self.logName + ": could not speak", exc_info=True)
		if self._cancelled(job):
			return
		try:
			# waits until everything has been played, and reports the last indexes
			self._player.idle()
		except Exception:
			log.debugWarning(self.logName + ": player.idle", exc_info=True)
		if not self._cancelled(job):
			synthDoneSpeaking.notify(synth=self)

	def _runOps(self, job):
		settings = job.settings
		state = State()
		state.lang = settings["lang"]
		state.spell = False
		state.pitch = settings["pitch"]
		state.rate = settings["rate"]
		isOpen = False
		try:
			for kind, value in job.ops:
				if self._cancelled(job):
					break
				result = 0
				if kind in ("text", "mark", "silence"):
					if not isOpen:
						self._engineBegin(settings, state)
						isOpen = True
					if kind == "text":
						result = self._engineText(value)
					elif kind == "mark":
						result = self._engineMark(value)
					else:
						result = self._engineSilence(value)
				elif kind == "pitch":
					if state.pitch != value:
						state.pitch = value
						if isOpen:
							self._enginePitch(settings, state)
				elif kind == "rate":
					if state.rate != value:
						state.rate = value
						if isOpen:
							self._engineRate(settings, state)
				elif kind == "spell":
					if state.spell != value:
						state.spell = value
						if isOpen and not self._engineSpell(settings, state):
							isOpen = False
							result = self._engineEnd()
				elif kind == "lang":
					if state.lang != value:
						state.lang = value
						if isOpen and not self._engineLanguage(settings, state):
							isOpen = False
							result = self._engineEnd()
				if result:
					if result < 0:
						log.debugWarning("%s: the engine returned %d for %s" % (self.logName, result, kind))
					break  # 1: stopped
		finally:
			if isOpen:
				self._engineEnd()

	# ---- from the engine, on the speaking thread -----------------------------------------------

	def _onAudio(self, user, samples, count, mark):
		"""Audio (count > 0) or a mark (count == 0). Nonzero stops the engine."""
		job = self._job
		try:
			if job is None or self._cancelled(job):
				return 1
			if count > 0:
				data = ctypes.string_at(samples, count * 2)
				with self._feedLock:
					if self._cancelled(job):
						return 1
					self._feedSeq += 1
					self._player.feed(data)
				job.fed = True
			elif 0 <= mark < len(job.marks):
				kind, value = job.marks[mark]
				if kind == "index":
					self._reportIndex(job, value)
				else:
					# also for what this job still begins
					job.settings["volume"] = value
					self._engineVolume(value)
		except Exception:
			log.error(self.logName + ": audio callback", exc_info=True)
			return 1
		return 0

	def _reportIndex(self, job, index):
		def notify():
			synthIndexReached.notify(synth=self, index=index)

		if not job.fed:
			# nothing of this job is in the player: the index is reached now
			notify()
			return
		with self._feedLock:
			if self._cancelled(job):
				return
			# an empty block: the player calls back when all audio before it was played
			self._player.feed(b"", onDone=notify)
