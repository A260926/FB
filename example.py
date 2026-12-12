from io import BytesIO
import tracemalloc

from gdsii.elements import Path
from gdsii.library import Library
from gdsii.structure import Structure


class Sink:
    def write(self, data):
        return len(data)


library = Library(600, b"test", 1e-9, 1e-3)
library.append(Structure(b"mark"))
library[0].append(Path(2, 0, [(i, (i % 17) - 15) for i in range(2137)]))
library.format, library.masks = 1, [b"2 7 ; 0"]
tracemalloc.start()
library.save(Sink())
print("temporary_bytes=", tracemalloc.get_traced_memory()[1], sep="")
tracemalloc.stop()
stream = BytesIO()
library.save(stream)
stream.seek(0)
try:
    restored = Library.load(stream)
    print("masks=", restored.masks, sep="")
except Exception as error:
    print("load_error=", type(error).__name__, sep="")
