"""Cuts the recordings named in assets/city/sound/CREDITS.md down to the small files the city view plays.

    pip install av numpy scipy soundfile
    python prepare.py <folder with the original recordings> ../../assets/city/sound [name ...]

Everything becomes one channel, because the game decides where a sound comes from.
"""
import os
import sys

import av
import numpy as np
import soundfile
from scipy.signal import butter, fftconvolve, resample_poly, sosfilt

RATE = 32000
GOES_ON, ONCE = 'goes on', 'once'

# name: original, from second, to second, kind, then what makes it sit further away: (highest tone, echo from 0 to 1)
CUTS = {
    'market': ('Le marche daligre.ogg', 10, 56, GOES_ON, (3000, .35)),
    'birds': ('Birdsong mild sunny day.ogg', 1, 34, GOES_ON, (12000, 0)),
    'waves': ('WWS Smallwaves.ogg', 3, 38, GOES_ON, (9000, 0)),
    'looms': ('WWS Loom.ogg', 30, 55, GOES_ON, (7000, .15)),
    'engines': ('WWS HathornDaveytripleexpansionengine.ogg', 17, 47, GOES_ON, (5000, .1)),
    'hammers': ('WWS SpringHammer.ogg', 4.5, 28.5, GOES_ON, (6000, .15)),
    'saws': ('WWS Horizontalgangsaw.ogg', 41, 64, GOES_ON, (7000, .1)),
    'fire': ('Dry grass burning in open fireplace.ogg', 1, 24, GOES_ON, (10000, 0)),
    'bells': ('Churchbells.ogg', 0, 46, ONCE, (5000, .35)),
    'call': ('The Adhan - Muslim Call to Prayer - Aaqib Azeez.mp3', .4, 85, ONCE, (4000, .5)),
    'gong': ('Gong or bell vibrant.ogg', 0, 13, ONCE, (5000, .3)),
    'handbell': ('Striking a bell 15cm large.ogg', 15.3, 24, ONCE, (8000, .3)),
    'cart_1': ('yell-YELLhorsebackriders20150616T06.mp3', 1, 25, ONCE, (9000, 0)),
    'cart_2': ('WWS Horseshoesonstonepavedstreet.ogg', 26, 47, ONCE, (9000, 0)),
    'gulls_1': ('Gulls above the street at dawn.ogg', 3.4, 13, ONCE, (9000, .15)),
    'gulls_2': ('Gulls above the street at dawn.ogg', 20.5, 34, ONCE, (9000, .15)),
    'ship_bell': ('WWS IcebreakerKunashipsbell.ogg', 0, 7, ONCE, (8000, .2)),
    # on Commons this is WWS Steamwhistle.ogg, and Windows cannot keep that next to the locomotive's WWS SteamWhistle.ogg
    'ship_whistle': ('WWS Steamwhistle of the Nixe.ogg', 1, 6.8, ONCE, (4000, .5)),
    'train': ('WWS SteamWhistle.ogg', .6, 7.2, ONCE, (4000, .5)),
    'cannon': ('nri-cannon.mp3', 0, 2.7, ONCE, (1800, .7)),
    'muskets': ('nri-battlesounds.mp3', 0, 5.2, ONCE, (3000, .5)),
    'cheer': ('WWS FootballAustriavs.Sweden.ogg', 196, 207, ONCE, (5000, .2)),
}


def read(path):
    with av.open(path) as box:
        stream = box.streams.audio[0]
        same = av.AudioResampler(format='fltp', layout=stream.codec_context.layout, rate=stream.codec_context.sample_rate)
        bits = [g.to_ndarray() for f in box.decode(stream) for g in same.resample(f)]
        return np.concatenate(bits, 1).mean(0), stream.codec_context.sample_rate


def band(x, low, high):
    x = sosfilt(butter(2, low, 'high', fs=RATE, output='sos'), x)
    return sosfilt(butter(2, min(high, RATE * .48), 'low', fs=RATE, output='sos'), x)


def echo(x, much, seconds=2.2):
    """Houses and hills around the sound: noise that dies away, and duller than the sound itself."""
    n = int(seconds * RATE)
    tail = np.random.default_rng(1).standard_normal(n) * np.exp(-np.arange(n) / RATE * 3.2)
    tail[:int(.02 * RATE)] = 0
    tail = sosfilt(butter(1, 1800, 'low', fs=RATE, output='sos'), tail)
    wet = fftconvolve(np.concatenate([x, np.zeros(n)]), tail)[:len(x) + n]
    wet *= np.sqrt((x ** 2).mean()) / (np.sqrt((wet ** 2).mean()) + 1e-9)
    return np.concatenate([x, np.zeros(n)]) * (1 - much * .6) + wet * much


def wind(seconds=28):
    """Nobody's recording: noise that swells and sinks."""
    n = seconds * RATE
    dice = np.random.default_rng(7)
    noise = dice.standard_normal(n)
    t = np.arange(n) / n * 2 * np.pi
    out = np.zeros(n)
    for k, (low, high) in enumerate([(90, 260), (240, 620), (600, 1300)]):
        swell = sum(np.sin(t * m + dice.uniform(0, 6.28)) / m ** .5 for m in range(1, 8))
        swell = np.exp(.5 * swell / np.abs(swell).max() * (1.5 + k))
        out += band(noise, low, high) * swell * (1, .8, .35)[k]
    return out


def level(x, kind, loud=.17):
    if kind == GOES_ON:  # as loud as each other, and no single knock much louder than the rest
        x = x / np.sqrt((x ** 2).mean()) * loud
    else:
        x = x / np.abs(x).max() * 1.2
    return np.where(np.abs(x) > .5, np.sign(x) * (.5 + .4 * np.tanh((np.abs(x) - .5) / .4)), x)


def make(source, name):
    if name == 'wind':
        return level(wind(), GOES_ON)
    file, start, stop, kind, (high, much) = CUTS[name]
    x, rate = read(os.path.join(source, file))
    x = x[int(start * rate):int(stop * rate)]
    x = resample_poly(x, RATE, rate) if rate != RATE else x
    if name == 'market':  # four times the crowd, so that no single voice can be followed
        x = sum(np.roll(x, len(x) * k // 4) for k in range(4))
    x = band(x, 150 if name == 'fire' else 45, high)
    if much:
        whole = len(x)
        x = echo(x, much)
        if kind == GOES_ON:
            x = x[:whole]
    if kind == ONCE:
        a, b = int(.02 * RATE), int(min(3, len(x) / RATE / 4) * RATE)
        x[:a] *= np.linspace(0, 1, a)
        x[-b:] *= np.linspace(1, 0, b) ** 2
    return level(x, kind, .05) if name == 'fire' else level(x, kind)  # a fire is its crackles, so those may stand out


if __name__ == '__main__':
    source, target, *names = sys.argv[1:]
    os.makedirs(target, exist_ok=True)
    for name in names or [*CUTS, 'wind']:
        x = make(source, name)
        out = os.path.join(target, name + '.mp3')
        soundfile.write(out, x.astype('f4'), RATE, format='MP3', subtype='MPEG_LAYER_III', bitrate_mode='CONSTANT', compression_level=.9)
        print(f'{name:13} {len(x) / RATE:5.1f} s {os.path.getsize(out) // 1024:4} KB')
