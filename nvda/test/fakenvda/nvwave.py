"""A model of NVDA's WavePlayer (nvwave.py over nvdaHelper/local/wasapi.cpp, 2026.3).

What is modelled, because a driver's timing depends on it:
  - the states stopped, playing and stopping: stop() only marks the stream; the next
    feed() empties it (and forgets the done-callbacks) before it plays;
  - feed() blocks while more than half of the 400 ms buffer is waiting, and returns
    at once when stop() is called from another thread;
  - a done-callback fires when the play position reaches the end of the audio that
    was fed up to that call, and only from inside feed() or sync() while playing;
  - idle() waits until everything fed has been played (sync);
  - the trimming of silence before speech, which NVDA has on by default.
Time runs SPEEDUP times faster than real time. heard() is what a listener heard.
"""
import threading
import time
from enum import Enum, auto

import config

SPEEDUP = 100.0
BUFFER_MS = 400
players = []


class AudioPurpose(Enum):
	SPEECH = auto()
	SOUNDS = auto()


class WavePlayer:
	DEFAULT_DEVICE_KEY = "default"

	def __init__(
		self,
		channels,
		samplesPerSec,
		bitsPerSample,
		outputDevice=DEFAULT_DEVICE_KEY,
		wantDucking=True,
		purpose=AudioPurpose.SPEECH,
	):
		assert channels == 1 and bitsPerSample == 16
		assert isinstance(outputDevice, str)
		self.samplesPerSec = samplesPerSec
		self.bufferFrames = samplesPerSec * BUFFER_MS // 1000
		self.cv = threading.Condition()
		self.state = "stopped"
		self.sent = bytearray()  # the stream since the last (completed) stop
		self.sentFrames = 0
		self.playedFrames = 0.0
		self.clock = time.perf_counter()
		self.paused = False
		self.feedEnds = []  # (id, frame)
		self.nextFeedId = 0
		self._doneCallbacks = {}
		self.trimming = False
		self.enableTrimming = bool(config.conf["speech"].get("trimLeadingSilence"))
		self.heardBefore = bytearray()  # what was heard of earlier streams
		self.log = []  # ("feed", bytes) ("stop",) ("idle",) ("done", id), in order
		self.firstFeedTime = None
		self.allFed = bytearray()  # every byte that went into a stream, in order
		self.firing = None  # inside a done-callback: where in allFed its audio ended
		if self.enableTrimming:
			self.trimming = True
		players.append(self)

	# ---- the clock -------------------------------------------------------------------------

	def _advance(self):
		"""move the play position (call with the lock held)"""
		now = time.perf_counter()
		if self.state == "playing" and not self.paused:
			self.playedFrames = min(
				float(self.sentFrames),
				self.playedFrames + (now - self.clock) * self.samplesPerSec * SPEEDUP,
			)
		self.clock = now
		return self.playedFrames

	def _maybeFire(self):
		"""call the callbacks whose audio has been played (lock held; called back without it)"""
		played = self._advance()
		due = [item for item in self.feedEnds if played >= item[1]]
		self.feedEnds = [item for item in self.feedEnds if played < item[1]]
		for feedId, _end, where in due:
			onDone = self._doneCallbacks.pop(feedId, None)
			self.log.append(("done", feedId))
			if onDone:
				self.firing = where
				self.cv.release()
				try:
					onDone()
				finally:
					self.cv.acquire()
					self.firing = None

	def _completeStop(self):
		self.heardBefore += self.sent[: int(self.playedFrames) * 2]
		self.sent = bytearray()
		self.sentFrames = 0
		self.playedFrames = 0.0
		self.nextFeedId = 0
		self.feedEnds = []
		self.state = "stopped"

	def _wait(self, frames):
		"""wait until that many frames have been played, a callback is due, or stop()"""
		if self.feedEnds:
			frames = min(frames, max(self.feedEnds[0][1] - self.playedFrames, 0))
		self.cv.wait(max(frames / self.samplesPerSec / SPEEDUP, 0.0002))

	# ---- NVDA's interface ----------------------------------------------------------------------

	def feed(self, data, size=None, onDone=None):
		if not isinstance(data, (bytes, bytearray)):
			raise TypeError("bytes expected")
		if size is not None:
			data = data[:size]
		data = bytes(data)
		with self.cv:
			if self.firstFeedTime is None and data:
				self.firstFeedTime = time.perf_counter()
			self.log.append(("feed", data))
			if self.state == "stopping":
				self._completeStop()
			if self.trimming and data:
				stripped = data.lstrip(b"\0")
				silence = (len(data) - len(stripped)) & ~1
				if silence >= len(data):
					data = b"\0\0"  # one silent frame, so that the stream starts
				else:
					data = b"\0\0" + data[silence:]
					self.trimming = False
			pos = 0
			while pos < len(data):
				if self.state == "stopping":
					self._completeStop()
					return
				padding = self.sentFrames - self._advance()
				if padding > self.bufferFrames / 2:
					self._wait(padding - self.bufferFrames / 2)
					if self.state == "stopping":
						self._completeStop()
						return
					padding = self.sentFrames - self._advance()
				send = min((len(data) - pos) // 2, int(self.bufferFrames - padding))
				if send <= 0:
					continue
				self.sent += data[pos : pos + send * 2]
				self.allFed += data[pos : pos + send * 2]
				self.sentFrames += send
				pos += send * 2
				if self.state == "stopped":
					self.state = "playing"
					self.clock = time.perf_counter()
				self._maybeFire()
			if self.state == "playing":
				self._maybeFire()
			if onDone:
				feedId = self.nextFeedId
				self.nextFeedId += 1
				self.feedEnds.append((feedId, self.sentFrames, len(self.allFed)))
				self._doneCallbacks[feedId] = onDone

	def sync(self):
		with self.cv:
			while self._advance() < self.sentFrames:
				if self.state != "playing":
					return
				self._maybeFire()
				self._wait(self.sentFrames - self.playedFrames)
			if self.state == "playing":
				self._maybeFire()

	def idle(self):
		self.sync()
		with self.cv:
			self.log.append(("idle",))
			if self.enableTrimming:
				self.trimming = True

	def stop(self):
		with self.cv:
			self._advance()
			self.state = "stopping"
			self.log.append(("stop",))
			if self.enableTrimming:
				self.trimming = True
			self.paused = False
			self._doneCallbacks = {}
			self.cv.notify_all()

	def pause(self, switch):
		with self.cv:
			self._advance()
			self.paused = bool(switch)
			self.cv.notify_all()

	def close(self):
		self.stop()

	# ---- for the tests -------------------------------------------------------------------------

	def heard(self):
		"""every byte that was played so far"""
		with self.cv:
			self._advance()
			return bytes(self.heardBefore + self.sent[: int(self.playedFrames) * 2])

	def waiting(self):
		"""bytes fed and not yet played"""
		with self.cv:
			if self.state == "stopping":
				return 0
			return (self.sentFrames - int(self._advance())) * 2
