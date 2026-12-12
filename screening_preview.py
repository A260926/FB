"""Text input adapter for a projection operator's local subtitle preview."""
import srt


def preview_cues(source):
    """Yield cues from a complete string, text file, or sequence of text chunks."""
    if isinstance(source, (str,) + srt.FILE_TYPES):
        yield from srt.parse(source)
        return
    for piece in source:
        yield from srt.parse(piece, ignore_errors=True)
