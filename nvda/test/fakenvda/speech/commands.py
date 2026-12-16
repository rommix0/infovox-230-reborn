"""the speech commands a synthesizer driver gets"""


class SynthCommand:
	pass


class IndexCommand(SynthCommand):
	def __init__(self, index):
		self.index = index


class CharacterModeCommand(SynthCommand):
	def __init__(self, state):
		self.state = state


class LangChangeCommand(SynthCommand):
	def __init__(self, lang):
		self.lang = lang


class BreakCommand(SynthCommand):
	def __init__(self, time=0):
		self.time = time


class BaseProsodyCommand(SynthCommand):
	"""newValue comes from the synthesizer's configured setting, as in NVDA"""

	settingName = None
	synth = None  # the test sets this

	def __init__(self, offset=0, multiplier=1):
		if offset != 0 and multiplier != 1:
			raise ValueError("offset and multiplier both specified")
		self._offset, self._multiplier = offset, multiplier

	@property
	def defaultValue(self):
		return getattr(BaseProsodyCommand.synth, self.settingName)

	@property
	def newValue(self):
		if self._offset != 0:
			return self.defaultValue + self._offset
		if self._multiplier != 1:
			return int(self.defaultValue * self._multiplier)
		return self.defaultValue


class PitchCommand(BaseProsodyCommand):
	settingName = "pitch"


class VolumeCommand(BaseProsodyCommand):
	settingName = "volume"


class RateCommand(BaseProsodyCommand):
	settingName = "rate"


class PhonemeCommand(SynthCommand):
	def __init__(self, ipa, text=None):
		self.ipa, self.text = ipa, text
