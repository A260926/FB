"""Print observations from a small source catalog and a larger mask export."""
from pathlib import Path
from tempfile import TemporaryDirectory
import tracemalloc

from regions import CirclePixelRegion, PixCoord, Regions


def main():
    catalog = Regions.parse(
        'global include=0 text={000021}\nimage\ncircle(12,21,3)\n',
        format='ds9',
    )
    decoded = catalog[0]
    print(f'catalog include={decoded.meta["include"]} label={decoded.meta["text"]!r}')
    first = CirclePixelRegion(PixCoord(2.25, 20.75), 2.5, meta={'include': 0})
    one = Regions.parse(first.serialize(format='ds9'), format='ds9')[0]
    print(f'exclusion after reopen: {one.meta["include"]}')
    layers = Regions([
        CirclePixelRegion(PixCoord(i + 0.25, 21.25), 2.5,
                          meta={'text': f'SRC-{i:05d}', 'include': i % 2},
                          visual={'edgecolor': 'cyan', 'facecolor': 'cyan', 'linewidth': 3})
        for i in range(4800)
    ])
    with TemporaryDirectory() as directory:
        path = Path(directory) / 'detector.reg'
        tracemalloc.start()
        layers.write(path, format='ds9')
        print('write temporary allocation peak:', tracemalloc.get_traced_memory()[1])
        tracemalloc.stop()


if __name__ == '__main__':
    main()
