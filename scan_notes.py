import numpy as np
from spectrum import music, pmusic

ticks = np.arange(89)
tones = np.exp(2j*np.pi*.168*ticks) + .47*np.exp(-2j*np.pi*.27*ticks)
tones += .032*(np.sin(.127*ticks*ticks) + 1j*np.cos(.255*ticks*ticks))
for bins in (120, 121):
    estimate, values = music(tones, 12, NSIG=2, NFFT=bins)
    frequencies = np.fft.fftshift(np.fft.fftfreq(bins))
    print(f"spectral_bins={bins} returned={len(estimate)} peak={frequencies[np.argmax(estimate)]:.6f}")
    fit = pmusic(tones.real, 12, NSIG=4, NFFT=bins)()
    print(f"real_track={fit.frequencies()[np.argmax(fit.psd)]:.6f}")
