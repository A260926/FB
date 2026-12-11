"""Regression tests for truncated final segments and small-window reads.

A power cut can leave the final segment of a TDMS file partially written.
Previously reading a whole truncated file worked, but reading a time window
that fell inside the truncated segment could raise a broadcast error or
return the wrong number of values, because trimming was computed from the
expected chunk length rather than the number of values actually on disk.

These tests also check that reading a small window only touches the bytes
for the requested values, instead of reading a whole chunk from disk.
"""

import os

import numpy as np
import pytest

from nptdms import TdmsFile
from nptdms.test.util import (
    GeneratedFile, channel_metadata, segment_objects_metadata)


INT32 = 3


class CountingFile:
    """ Wraps a binary file and counts how many data bytes are read from disk
    """

    def __init__(self, file_obj):
        self._file = file_obj
        self.bytes_read = 0

    def read(self, size=-1):
        data = self._file.read(size)
        self.bytes_read += len(data)
        return data

    def readinto(self, buffer):
        count = self._file.readinto(buffer)
        self.bytes_read += count
        return count

    def seek(self, *args):
        return self._file.seek(*args)

    def tell(self):
        return self._file.tell()

    def close(self):
        return self._file.close()

    @property
    def name(self):
        return self._file.name


def _truncated_contiguous_file():
    """ Two channels, chunk size 4, with the third chunk truncated in the second channel
    """
    test_file = GeneratedFile()
    channel1 = np.arange(0, 10, dtype=np.int32)
    channel2 = np.arange(100, 108, dtype=np.int32)
    # Contiguous data is laid out channel by channel within each chunk:
    # chunk 0 and 1 hold four values per channel, the final chunk only has
    # the first two values of the first channel (8 bytes)
    data = b"".join([
        channel1[0:4].tobytes(), channel2[0:4].tobytes(),
        channel1[4:8].tobytes(), channel2[4:8].tobytes(),
        channel1[8:10].tobytes(),
    ])
    test_file.add_segment(
        ("kTocMetaData", "kTocRawData", "kTocNewObjList"),
        segment_objects_metadata(
            channel_metadata("/'group'/'channel1'", INT32, 4),
            channel_metadata("/'group'/'channel2'", INT32, 4),
        ),
        data,
        binary_data=True,
        data_size_override=3 * 32,
    )
    return test_file, channel1, channel2


def _truncated_interleaved_file():
    """ Two interleaved channels, chunk size 4, with the final chunk truncated
    """
    test_file = GeneratedFile()
    rows = 11
    values = np.arange(1, 2 * rows + 1, dtype=np.int32)
    channel1 = values[0::2].copy()
    channel2 = values[1::2].copy()
    test_file.add_segment(
        ("kTocMetaData", "kTocRawData", "kTocNewObjList", "kTocInterleavedData"),
        segment_objects_metadata(
            channel_metadata("/'group'/'channel1'", INT32, 4),
            channel_metadata("/'group'/'channel2'", INT32, 4),
        ),
        values.tobytes(),
        binary_data=True,
        data_size_override=3 * 32,
    )
    return test_file, channel1, channel2


@pytest.mark.parametrize(
    "file_builder,channel_names",
    [
        (_truncated_contiguous_file, ("channel1", "channel2")),
        (_truncated_interleaved_file, ("channel1", "channel2")),
    ],
)
def test_truncated_segment_window_reads(file_builder, channel_names):
    """ Every window of a truncated segment reads back exactly the written values
    """
    test_file, channel1, channel2 = file_builder()
    expected = {"channel1": channel1, "channel2": channel2}

    with test_file.get_tempfile() as temp_file:
        # Reading the whole file must give the same answer as windowed reads
        with TdmsFile.read(temp_file.file) as tdms_data:
            for name in channel_names:
                np.testing.assert_array_equal(tdms_data["group"][name].data, expected[name])

    with test_file.get_tempfile() as temp_file:
        with TdmsFile.open(temp_file.file) as tdms_file:
            for name in channel_names:
                channel = tdms_file["group"][name]
                want = expected[name]
                assert len(channel) == len(want)

                # Exhaustive offset/length windows, including windows that only
                # contain the partially written final chunk
                for offset in range(len(want) + 1):
                    for length in range(0, len(want) - offset + 1):
                        got = channel.read_data(offset, length)
                        np.testing.assert_array_equal(
                            got, want[offset:offset + length],
                            err_msg="%s offset=%d length=%d" % (name, offset, length))
                        np.testing.assert_array_equal(
                            channel[offset:offset + length], want[offset:offset + length])

                # Single value indexing, including every value in the truncated final chunk
                for index in range(len(want)):
                    assert channel[index] == want[index]
                assert channel[-1] == want[-1]

                # Streaming chunks must not lose or duplicate values
                streamed = np.concatenate([chunk[:] for chunk in channel.data_chunks()])
                np.testing.assert_array_equal(streamed, want)


def test_truncated_contiguous_segment_status():
    """ Channels after the truncation point report zero values in the final chunk
    """
    test_file, _, _ = _truncated_contiguous_file()
    with test_file.get_tempfile() as temp_file:
        with TdmsFile.open(temp_file.file) as tdms_file:
            status = tdms_file.file_status
            assert status.incomplete_final_segment
            assert status.channel_statuses["/'group'/'channel1'"].read_length == 2
            assert status.channel_statuses["/'group'/'channel2'"].read_length == 0


def _large_contiguous_file():
    points = 200000
    test_file = GeneratedFile()
    data = np.zeros(4 * points, dtype=np.int32)
    test_file.add_segment(
        ("kTocMetaData", "kTocRawData", "kTocNewObjList"),
        segment_objects_metadata(
            *[channel_metadata("/'group'/'channel%d'" % i, INT32, points) for i in range(4)]),
        data.tobytes(),
        binary_data=True,
    )
    return test_file, points


def _large_interleaved_file():
    points = 200000
    test_file = GeneratedFile()
    data = np.zeros(4 * points, dtype=np.int32)
    test_file.add_segment(
        ("kTocMetaData", "kTocRawData", "kTocNewObjList", "kTocInterleavedData"),
        segment_objects_metadata(
            *[channel_metadata("/'group'/'channel%d'" % i, INT32, points) for i in range(4)]),
        data.tobytes(),
        binary_data=True,
    )
    return test_file, points


@pytest.mark.parametrize(
    "file_builder,old_bytes_per_window,max_new_bytes_per_window",
    [
        # Old contiguous reads pulled a whole channel chunk: 200000 * 4 bytes.
        # New reads only pull the requested 100 int32 values (400 bytes).
        (_large_contiguous_file, 200000 * 4, 100 * 4),
        # Old interleaved reads pulled a whole chunk for all channels: 4 * 200000 * 4 bytes.
        # New reads only pull the requested 100 rows, each 16 bytes wide (1600 bytes).
        (_large_interleaved_file, 4 * 200000 * 4, 100 * 16),
    ],
)
def test_small_windows_only_read_requested_bytes(
        file_builder, old_bytes_per_window, max_new_bytes_per_window):
    """ A batch of small windows must read a fraction of the old whole-chunk cost
    """
    test_file, points = file_builder()
    window_size = 100
    num_windows = 50

    temp_file = test_file.get_tempfile(delete=False)
    try:
        temp_file.file.close()
        counting_file = CountingFile(open(temp_file.name, "rb"))
        try:
            with TdmsFile.open(counting_file) as tdms_file:
                counting_file.bytes_read = 0
                channel = tdms_file["group"]["channel0"]
                for window in range(num_windows):
                    offset = window * window_size
                    data = channel.read_data(offset, window_size)
                    assert len(data) == window_size
                new_bytes = counting_file.bytes_read
        finally:
            counting_file.close()
    finally:
        os.remove(temp_file.name)

    old_bytes = old_bytes_per_window * num_windows
    assert new_bytes <= 0.10 * old_bytes, (
        "read %d bytes for %d windows, old implementation read %d bytes"
        % (new_bytes, num_windows, old_bytes))
    # Each window should only pull the bytes of the rows it asks for,
    # apart from a small constant amount of per-window overhead
    overhead_per_window = 16
    assert new_bytes <= num_windows * (max_new_bytes_per_window + overhead_per_window)


def test_interleaved_window_skips_other_channels_bytes():
    """ Reading one interleaved channel must not read the columns of other channels
    """
    test_file, points = _large_interleaved_file()
    temp_file = test_file.get_tempfile(delete=False)
    try:
        temp_file.file.close()
        counting_file = CountingFile(open(temp_file.name, "rb"))
        try:
            with TdmsFile.open(counting_file) as tdms_file:
                counting_file.bytes_read = 0
                tdms_file["group"]["channel0"].read_data(1000, 100)
                bytes_read = counting_file.bytes_read
        finally:
            counting_file.close()
    finally:
        os.remove(temp_file.name)

    # Four int32 channels make rows of 16 bytes; only the 100 requested rows
    # should be read (1600 bytes), rather than the whole 3.2 MB chunk
    assert bytes_read <= 100 * 16 * 2
