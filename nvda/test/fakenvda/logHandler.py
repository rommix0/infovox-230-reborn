"""log: errors and warnings are kept so that a test can fail on them"""
import traceback


class _Log:
	def __init__(self):
		self.errors = []
		self.warnings = []

	def _add(self, where, msg, exc_info):
		if exc_info:
			msg += "\n" + traceback.format_exc()
		where.append(msg)
		print("LOG", msg)

	def error(self, msg, exc_info=False):
		self._add(self.errors, msg, exc_info)

	def warning(self, msg, exc_info=False):
		self._add(self.warnings, msg, exc_info)

	def debugWarning(self, msg, exc_info=False):
		self._add(self.warnings, msg, exc_info)

	def debug(self, msg, exc_info=False):
		pass

	def info(self, msg, exc_info=False):
		pass


log = _Log()
