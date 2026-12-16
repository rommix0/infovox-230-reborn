"""the signatures of NVDA 2026.3"""


class DriverSetting:
	def __init__(
		self,
		id,
		displayNameWithAccelerator,
		availableInSettingsRing=False,
		defaultVal=None,
		displayName=None,
		useConfig=True,
	):
		self.id = id
		self.displayNameWithAccelerator = displayNameWithAccelerator
		self.displayName = displayName or displayNameWithAccelerator.replace("&", "")
		self.availableInSettingsRing = availableInSettingsRing
		self.defaultVal = defaultVal
		self.useConfig = useConfig


class NumericDriverSetting(DriverSetting):
	def __init__(
		self,
		id,
		displayNameWithAccelerator,
		availableInSettingsRing=False,
		defaultVal=50,
		minVal=0,
		maxVal=100,
		minStep=1,
		normalStep=5,
		largeStep=10,
		displayName=None,
		useConfig=True,
	):
		super().__init__(id, displayNameWithAccelerator, availableInSettingsRing, defaultVal, displayName, useConfig)
		self.minVal = minVal
		self.maxVal = max(maxVal, defaultVal)


class BooleanDriverSetting(DriverSetting):
	def __init__(
		self,
		id,
		displayNameWithAccelerator,
		availableInSettingsRing=False,
		displayName=None,
		defaultVal=False,
		useConfig=True,
	):
		super().__init__(id, displayNameWithAccelerator, availableInSettingsRing, defaultVal, displayName, useConfig)
