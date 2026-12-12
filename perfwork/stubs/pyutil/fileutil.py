"""Tiny pyutil.fileutil stand-in providing NamedTemporaryDirectory."""
import os
import shutil
import tempfile


class NamedTemporaryDirectory:
    def __init__(self, cleanup=True):
        self.cleanup = cleanup
        self.name = tempfile.mkdtemp()

    def file(self, name, mode="w+b"):
        return open(os.path.join(self.name, name), mode)

    def register_file(self, f):
        pass

    def shutdown(self):
        if self.cleanup:
            shutil.rmtree(self.name, ignore_errors=True)
