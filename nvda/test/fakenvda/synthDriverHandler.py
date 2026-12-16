"""SynthDriver base class: the parts of NVDA's that a driver builds on"""
from collections import OrderedDict

from extensionPoints import Action
from autoSettingsUtils.driverSetting import DriverSetting, NumericDriverSetting, BooleanDriverSetting
from autoSettingsUtils.utils import StringParameterInfo

synthIndexReached = Action()
synthDoneSpeaking = Action()
pre_synthSpeak = Action()


class VoiceInfo(StringParameterInfo):
	def __init__(self, id, displayName, language=None):
		super().__init__(id, displayName)
		self.language = language


class _AutoProperties(type):
	"""like NVDA's AutoPropertyObject: _get_x and _set_x become the property x"""

	def __init__(cls, name, bases, namespace):
		super().__init__(name, bases, namespace)
		for key in dir(cls):
			if key.startswith("_get_"):
				prop = key[5:]
				setattr(cls, prop, property(getattr(cls, key), getattr(cls, "_set_" + prop, None)))


class SynthDriver(metaclass=_AutoProperties):
	name = ""
	description = ""
	supportedSettings = ()
	supportedCommands = frozenset()
	supportedNotifications = frozenset()

	@classmethod
	def VoiceSetting(cls):
		return DriverSetting("voice", "&Voice", availableInSettingsRing=True, displayName="Voice")

	@classmethod
	def VariantSetting(cls):
		return DriverSetting("variant", "V&ariant", availableInSettingsRing=True, displayName="Variant")

	@classmethod
	def RateSetting(cls, minStep=1):
		return NumericDriverSetting("rate", "&Rate", availableInSettingsRing=True, minStep=minStep)

	@classmethod
	def RateBoostSetting(cls):
		return BooleanDriverSetting("rateBoost", "Rate boos&t", availableInSettingsRing=True)

	@classmethod
	def VolumeSetting(cls, minStep=1):
		return NumericDriverSetting("volume", "V&olume", availableInSettingsRing=True, minStep=minStep, defaultVal=100)

	@classmethod
	def PitchSetting(cls, minStep=1):
		return NumericDriverSetting("pitch", "&Pitch", availableInSettingsRing=True, minStep=minStep)

	@classmethod
	def InflectionSetting(cls, minStep=1):
		return NumericDriverSetting("inflection", "&Inflection", availableInSettingsRing=True, minStep=minStep)

	@classmethod
	def check(cls):
		return False

	def __init__(self):
		pass

	def terminate(self):
		pass

	def isSupported(self, settingID):
		return any(s.id == settingID for s in self.supportedSettings)

	def _get_availableVoices(self):
		if not hasattr(self, "_availableVoices"):
			self._availableVoices = self._getAvailableVoices()
		return self._availableVoices

	def _get_availableVariants(self):
		if not hasattr(self, "_availableVariants"):
			self._availableVariants = self._getAvailableVariants()
		return self._availableVariants

	def _get_language(self):
		return self.availableVoices[self.voice].language

	def _get_availableLanguages(self):
		return {self.availableVoices[v].language for v in self.availableVoices}

	def initSettings(self):
		"""as NVDA does the first time a synthesizer is used: the driver's own values
		stay, and the voice is set once so that the driver can get ready"""
		for setting in self.supportedSettings:
			if not hasattr(self, setting.id):
				setattr(self, setting.id, setting.defaultVal)
		if self.isSupported("voice"):
			self.voice = self.voice

	def availableChoices(self, settingID):
		"""the choices of a list setting, found the way NVDA's settings panel finds them"""
		return getattr(self, "available%ss" % settingID.capitalize())


__all__ = ["SynthDriver", "VoiceInfo", "OrderedDict", "synthIndexReached", "synthDoneSpeaking"]
