"""Print the timestamp and serialization overhead of an example survey backup."""
from datetime import datetime, timezone
import sys
import tracemalloc

import gpxpy
from gpxpy.gpx import GPX, GPXTrack, GPXTrackPoint, GPXTrackSegment


def main() -> None:
    archive = gpxpy.parse(
        '<gpx version="1.1" creator="Survey"><trk><trkseg>'
        '<trkpt lat="0.000000010378123" lon="-0.0000000200000005">'
        '<time>2025-01-01T23:59:59.999999-03:30</time>'
        '</trkpt></trkseg></trk></gpx>'
    )
    source = archive.tracks[0].segments[0].points[0]
    backup = archive.clone()
    copied = backup.tracks[0].segments[0].points[0]
    assert source.time is not None and copied.time is not None
    print('source UTC:', source.time.astimezone(timezone.utc).isoformat())
    print('clone UTC:', copied.time.astimezone(timezone.utc).isoformat())
    print('coordinates on disk:', backup.to_xml().split('<trkpt ', 1)[1].split('>', 1)[0])

    trail = GPX()
    track = GPXTrack()
    trail.tracks.append(track)
    stamp = datetime(2025, 1, 1, 10, microsecond=190844, tzinfo=timezone.utc)
    for k in range(2):
        track.segments.append(GPXTrackSegment([
            GPXTrackPoint(latitude=.005 + (i + 3200 * k) * .0001,
                          longitude=-.021 + i * .00006,
                          elevation=7.56242323e-7, time=stamp)
            for i in range(3200)
        ]))
    tracemalloc.start()
    out = trail.to_xml()
    peak = tracemalloc.get_traced_memory()[1]
    tracemalloc.stop()
    print('result string bytes:', sys.getsizeof(out))
    print('encode Python peak bytes:', peak)


if __name__ == '__main__':
    main()
