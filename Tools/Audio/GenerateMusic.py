"""Generates the sample project's music: three pieces for Coin Collector, one family. They share a theme (its first notes
open every tune), the instruments and the effects; the tempo, the groove and the mood differ. Everything is synthesized
here, with no samples, and the tunes are original.

    Music_Menu.ogg      the main menu and the end: a beach in the evening. A slow bossa in F major, 80 BPM (96 s): a nylon
                        guitar's chords, an electric piano, a soft lead, shaker and rim
    Music_Level1.ogg    the first level, a large quiet room to look around in: a mellow, swung groove, 96 BPM (80 s); the
                        guitar has the tune, the piano answers, the lead comes in for the middle part
    Music_Level2.ogg    the second level, platforms over the sea: D minor turning to F major, 75 BPM (102.4 s); the guitar
                        runs in broken chords like water, the lead sings long notes above

Made to sit under a game: the tunes leave gaps, nothing is loud or bright, no piece demands attention. The sound is the
racing menu's (GenerateMenuMusic.py), which the user liked, in stereo: chorus (the pad's detuned copies, spread to the
sides), tremolo (the piano, moving from side to side), an echo on the tunes, a hall by convolution, low-pass filters, and
tape saturation (tanh).

Usage: python GenerateMusic.py [output folder] [--blender <blender.exe>] [--wav]
       (needs numpy; the default folder is the sample project's Assets/Audio). The pieces are rendered as WAV, then Blender
       (its ffmpeg) encodes them as Ogg Vorbis (a tenth of the size); --wav keeps the WAV files instead. A piece's length is a
       whole number of 10 ms, as Blender's mixdown needs it.

Each piece is rendered in a ring: note tails, echoes and the reverb wrap from the end back to the start, so it loops without
a seam. The result is the same on every run (fixed seeds).
"""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

RATE = 44100
BLENDER = r'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe'

# A chord: the bass's note, and the voicing the guitar, the piano and the pad play (no roots: the bass has them)
CHORDS = {
    'Fmaj9':  (41, [57, 60, 64, 67]),
    'Gm9':    (43, [58, 62, 65, 69]),
    'C13sus': (36, [58, 62, 65, 69]),
    'C9':     (36, [58, 62, 64, 67]),
    'Cadd9':  (36, [55, 60, 62, 67]),
    'Am7':    (45, [55, 60, 64, 67]),
    'Dm9':    (38, [53, 57, 60, 64]),
    'Bbmaj9': (34, [57, 60, 62, 65]),
    'Bbm6':   (34, [55, 58, 61, 65]),
}
SCALE = [55, 57, 58, 60, 62, 64, 65, 67, 69, 70, 72, 74, 76, 77, 79, 81, 82, 84]  # F major


def hz(note):
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def timeline(duration):
    return np.arange(int(duration * RATE)) / RATE


def spectral(signal, gain_of_hz):
    """A zero-phase filter on the ring: multiplies the spectrum by gain_of_hz(frequencies)."""
    spectrum = np.fft.rfft(signal)
    spectrum *= gain_of_hz(np.fft.rfftfreq(signal.shape[-1], 1.0 / RATE))
    return np.fft.irfft(spectrum, signal.shape[-1])


def unit(signal):
    """Scales to an RMS of 1, so a mix reads as relative loudness."""
    return signal / np.sqrt(np.mean(signal * signal))


def shaped_noise(rng, count, gain_of_hz):
    noise = spectral(rng.standard_normal(count), gain_of_hz)
    return noise / np.max(np.abs(noise))


class Track:
    """A piece: its tempo, its chords (one a bar), and stereo sounds added on the ring."""

    def __init__(self, bpm, song, swing, seed):
        self.beat = 60.0 / bpm
        self.song = song
        self.swing = swing                                 # where the off-beat eighth falls in a beat (0.5: straight)
        self.length = int(round(len(song) * 4 * self.beat * RATE))
        self.rng = np.random.default_rng(seed)

    def buffer(self):
        return np.zeros((2, self.length))

    def human(self, spread=0.005):
        """A player's timing, in seconds."""
        return float(self.rng.normal(0.0, spread))

    def swung(self, beat):
        whole = np.floor(beat)
        return whole + self.swing if abs(beat - whole - 0.5) < 1e-6 else beat

    def add(self, buffer, beat, sound, gain=1.0, pan=0.0, jitter=0.0):
        """Adds a sound (mono, or stereo as two rows) at a beat; pan: -1 left, 1 right. Its tail wraps at the end."""
        angle = (pan + 1.0) * np.pi / 4.0
        sides = (np.cos(angle) * np.sqrt(2.0) * gain, np.sin(angle) * np.sqrt(2.0) * gain)
        start = int(round((beat * self.beat + jitter) * RATE)) % self.length
        for side in range(2):
            source = (sound if sound.ndim == 1 else sound[side]) * sides[side]
            at = start
            while len(source) > 0:
                count = min(len(source), self.length - at)
                buffer[side, at:at + count] += source[:count]
                source, at = source[count:], 0

    # ---- The instruments: note numbers and lengths in beats

    def piano(self, note, beats, velocity=1.0):
        """An electric piano: a soft FM tone whose brightness fades fast, the tine's small bell on top, and a tremolo that
        moves it slowly from side to side."""
        held = beats * self.beat
        t = timeline(held + 0.6)
        f = hz(note)
        index = (0.5 + 1.2 * velocity) * np.exp(-t * 3.5)
        tone = np.sin(2 * np.pi * f * t + index * np.sin(2 * np.pi * f * t))
        tone += 0.08 * velocity * np.sin(2 * np.pi * f * 14.0 * t) * np.exp(-t * 40.0) * (f * 14.0 < 12000.0)
        release = np.clip(1.0 - (t - held) / 0.45, 0.0, 1.0)
        tone *= np.minimum(t / 0.004, 1.0) * np.exp(-t * 1.1) * release * velocity
        tremolo = 0.16 * np.sin(2 * np.pi * 3.6 * t)
        return np.stack([tone * (1.0 + tremolo), tone * (1.0 - tremolo)])

    def guitar(self, note, beats, velocity=1.0):
        """A nylon string: harmonics that fade faster the higher they are, softer where the finger plucks, and its touch."""
        held = beats * self.beat
        t = timeline(min(held + 0.3, 3.0))
        f = hz(note)
        tone = np.zeros(len(t))
        for k in range(1, 15):
            hertz = k * f * np.sqrt(1.0 + 0.00006 * k * k)
            if hertz > 9000.0:
                break
            level = abs(np.sin(np.pi * k * 0.21)) / k ** 1.15 * (0.80 + 0.12 * velocity) ** (k - 1)
            decay = (1.5 + 0.55 * k ** 1.2) * (f / 220.0) ** 0.45
            tone += level * np.sin(2 * np.pi * hertz * t + 0.4 * k) * np.exp(-t * decay)
        touch = shaped_noise(self.rng, int(0.03 * RATE), lambda h: np.exp(-((h - 1400.0) / 900.0) ** 2))
        tone[:len(touch)] += 0.05 * touch * np.exp(-timeline(0.03)[:len(touch)] * 160.0)
        release = np.clip(1.0 - (t - held) / 0.28, 0.0, 1.0)
        return tone * np.minimum(t / 0.0025, 1.0) * release * velocity

    def lead(self, note, beats, velocity=1.0):
        """A mellow, breathy lead: a rounded sine with a slow start and a late vibrato."""
        duration = beats * self.beat * 0.96 + 0.3
        t = timeline(duration)
        f = hz(note)
        depth = 0.003 * np.clip((t - 0.35) / 0.4, 0.0, 1.0)
        phase = 2 * np.pi * np.cumsum(f * (1.0 + depth * np.sin(2 * np.pi * 4.8 * t))) / RATE
        tone = np.sin(phase) + 0.18 * np.sin(2 * phase) + 0.05 * np.sin(3 * phase)
        tone += 0.05 * shaped_noise(self.rng, len(t), lambda h: np.exp(-((h - f * 2) / 700.0) ** 2))
        return tone * np.minimum(t / 0.07, 1.0) * np.minimum((duration - t) / 0.28, 1.0) * velocity

    def pad(self, notes, beats):
        """A warm pad: each note three times, slightly detuned, the copies to the left, the middle and the right (chorus)."""
        duration = beats * self.beat + 1.2
        t = timeline(duration)
        out = np.zeros((2, len(t)))
        for note in notes:
            for detune, left, right in ((-0.003, 1.0, 0.25), (0.0, 0.7, 0.7), (0.003, 0.25, 1.0)):
                f = hz(note) * (1.0 + detune)
                phase = self.rng.uniform(0, 2 * np.pi, 3)
                tone = sum(level * np.sin(2 * np.pi * f * k * t + phase[k - 1]) for k, level in ((1, 1.0), (2, 0.3), (3, 0.1)))
                out[0] += left * tone
                out[1] += right * tone
        return out * np.minimum(t / 1.0, 1.0) * np.minimum((duration - t) / 1.2, 1.0)

    def bass(self, note, beats, velocity=1.0):
        duration = beats * self.beat + 0.08
        t = timeline(duration)
        f = hz(note)
        tone = np.sin(2 * np.pi * f * t) + 0.24 * np.sin(4 * np.pi * f * t) * np.exp(-t * 5.0)
        return tone * np.minimum(t / 0.012, 1.0) * np.minimum((duration - t) / 0.08, 1.0) * (0.75 + 0.25 * np.exp(-t * 3.0)) * velocity

    def kick(self):
        t = timeline(0.35)
        phase = 2 * np.pi * np.cumsum(48.0 + 60.0 * np.exp(-t * 30.0)) / RATE
        return np.sin(phase) * np.exp(-t * 11.0)

    def brush(self):
        """A soft, dark snare: brushed noise and a little body."""
        t = timeline(0.25)
        noise = shaped_noise(self.rng, len(t), lambda h: np.clip((h - 600.0) / 1200.0, 0.0, 1.0) * np.exp(-h / 4500.0))
        return 0.6 * noise * np.exp(-t * 16.0) + 0.35 * np.sin(2 * np.pi * 180.0 * t) * np.exp(-t * 28.0)

    def rim(self):
        """A stick on the rim: a short wooden knock."""
        t = timeline(0.09)
        return (np.sin(2 * np.pi * 820.0 * t) + 0.5 * np.sin(2 * np.pi * 1330.0 * t)) * np.exp(-t * 75.0) * np.minimum(t / 0.001, 1.0)

    def shaker(self, length=0.09):
        t = timeline(length)
        noise = shaped_noise(self.rng, len(t), lambda h: np.clip((h - 3500.0) / 2500.0, 0.0, 1.0) * np.exp(-h / 9000.0))
        return noise * np.minimum(t / (0.35 * length), 1.0) * np.exp(-t * 3.0 / length)

    # ---- The parts

    def tune(self, buffer, instrument, bar, notes, velocity=1.0, pan=0.0, octave=0, second=None):
        """A tune (beat, note, beats) from a bar on; second: a buffer for a second voice, a third under it where that suits
        the chord."""
        for beat, note, beats in notes:
            level = velocity * (1.0 if beat == int(beat) else 0.88)
            jitter = self.human()
            at = bar * 4 + self.swung(beat)
            self.add(buffer, at, instrument(note + octave, beats, level), pan=pan, jitter=jitter)
            below = self.third_below(note, self.song[(bar + int(beat // 4)) % len(self.song)]) if second is not None else None
            if below is not None:
                self.add(second, at, instrument(below + octave, beats, 0.6 * level), pan=-pan, jitter=jitter + 0.01)

    @staticmethod
    def third_below(note, chord):
        """The note two steps under it on the scale; none where it would rub against the chord (a semitone from its notes)."""
        if note not in SCALE or SCALE.index(note) < 2:
            return None
        below = SCALE[SCALE.index(note) - 2]
        root, voicing = CHORDS[chord]
        tones = {n % 12 for n in voicing} | {root % 12}
        return below if below % 12 in tones or not any((below - tone) % 12 in (1, 11) for tone in tones) else None

    def echo(self, buffer, beats, level):
        """An echo on the ring that goes from side to side."""
        delay = int(round(beats * self.beat * RATE))
        out = buffer.copy()
        for repeat in (1, 2, 3):
            source = buffer[::-1] if repeat % 2 else buffer
            out += level ** repeat * spectral(np.roll(source, repeat * delay, axis=1), lambda h: np.exp(-h / 3000.0))
        return out

    def hall(self, buffer, decay=2.6):
        """A soft hall: the sound convolved with fading noise, another for each side, wrapping at the end."""
        t = timeline(2.6)
        out = np.zeros_like(buffer)
        for side in range(2):
            impulse = np.zeros(self.length)
            tail = self.rng.standard_normal(len(t)) * np.exp(-t * decay)
            tail[:int(0.02 * RATE)] = 0.0
            impulse[:len(tail)] = tail
            source = 0.7 * buffer[side] + 0.3 * buffer[1 - side]
            out[side] = np.fft.irfft(np.fft.rfft(source) * np.fft.rfft(impulse), self.length)
        return unit(spectral(out, lambda h: np.clip(h / 300.0, 0.0, 1.0) * np.exp(-h / 3500.0)))

    def master(self, mix, rms):
        """Rounds off the top (warm, not bright), tape saturation, the loudness."""
        mix = spectral(mix, lambda h: np.clip(h / 35.0, 0.0, 1.0) / np.sqrt(1.0 + (h / 8500.0) ** 4))
        mix = np.tanh(0.36 * mix)
        mix -= np.mean(mix, axis=1, keepdims=True)
        return mix * rms / np.sqrt(np.mean(mix * mix))


def body(buffer):
    """The guitar's wooden body: a little more around 110 and 230 Hz, and no edge."""
    return spectral(buffer, lambda h: (1.0 + 0.5 * np.exp(-((h - 110.0) / 40.0) ** 2) + 0.4 * np.exp(-((h - 230.0) / 70.0) ** 2)) * np.exp(-h / 6000.0))


# ------------------------------------------------------------------------------------------------------- the main menu

def menu():
    a = ['Fmaj9', 'Fmaj9', 'Gm9', 'C13sus', 'Am7', 'Dm9', 'Gm9', 'C13sus']
    b = ['Bbmaj9', 'Am7', 'Gm9', 'Fmaj9', 'Bbmaj9', 'Bbm6', 'Am7', 'C13sus']
    # Intro (the chords alone), A, B, A again and quieter
    track = Track(80.0, a + a + b + a, 0.5, 1985)
    theme = [
        (0.5, 72, 1), (1.5, 74, .5), (2, 76, 2),
        (4.5, 79, 1), (5.5, 76, .5), (6, 72, 2),
        (8.5, 74, 1), (9.5, 77, .5), (10, 81, 1.5), (11.5, 79, .5),
        (12, 77, 1), (13, 74, 3),
        (16.5, 76, 1), (17.5, 79, .5), (18, 81, 1.5), (19.5, 79, .5),
        (20, 77, 1), (21, 76, 1), (22, 69, 2),
        (24.5, 70, 1), (25.5, 74, .5), (26, 77, 1.5), (27.5, 76, .5),
        (28, 74, 1.5), (29.5, 72, .5), (30, 69, 2),
    ]
    bridge = [
        (0, 74, 2), (2, 77, 1), (3, 81, 1),
        (4, 79, 3), (7, 76, 1),
        (8, 77, 1.5), (9.5, 74, .5), (10, 70, 2),
        (12, 69, 1), (13, 72, 1), (14, 76, 2),
        (16, 74, 1), (17, 77, 1), (18, 81, 2),
        (20, 79, 2), (22, 77, 1), (23, 73, 1),
        (24, 72, 2), (26, 76, 1), (27, 79, 1),
        (28, 81, 1.5), (29.5, 79, .5), (30, 74, 2),
    ]
    lead, second = track.buffer(), track.buffer()
    track.tune(lead, track.lead, 8, theme, pan=0.08)
    track.tune(lead, track.lead, 16, bridge, pan=0.08, second=second)
    track.tune(lead, track.lead, 24, theme, 0.8, pan=0.08)

    guitar, keys, pads, low, kit = (track.buffer() for _ in range(5))
    kick, rim, shaker = track.kick(), track.rim(), track.shaker()
    for bar, chord in enumerate(track.song):
        start = bar * 4
        root, voicing = CHORDS[chord]
        intro, bridge_part, ending = bar < 8, 16 <= bar < 24, bar >= 30
        # The guitar's bossa, two bars long: the chord ahead of and behind the beat, rolled a little by the fingers
        for hit, beats, level in (((0, 1.4, 1.0), (1.5, 1.4, 0.75), (3, 1.3, 0.85)) if bar % 2 == 0 else ((0.5, 1.4, 0.85), (2, 1.4, 0.9), (3.5, 0.5, 0.6))):
            jitter = track.human()
            for order, note in enumerate(voicing):
                track.add(guitar, start + hit, track.guitar(note, beats, level * (0.85 + 0.05 * order)), pan=0.32, jitter=jitter + order * 0.009)
        # The piano: one long chord a bar, and a small answer on top at the end of every other bar
        jitter = track.human()
        for order, note in enumerate(voicing):
            track.add(keys, start, track.piano(note, 3.2, 0.7), pan=-0.22, jitter=jitter + order * 0.014)
        if bar % 4 == 3:
            for step, note in ((3, voicing[2] + 12), (3.5, voicing[3] + 12)):
                track.add(keys, start + step, track.piano(note, 0.8, 0.4), pan=-0.22, jitter=track.human())
        track.add(pads, start, track.pad(voicing, 4), 1.0 if bridge_part else 0.7)
        # Root and fifth, as a bossa's bass walks
        fifth = root + 7 if root < 41 else root - 5
        track.add(low, start, track.bass(root, 1.45), jitter=track.human())
        track.add(low, start + 1.5, track.bass(fifth, 0.45, 0.7), jitter=track.human())
        track.add(low, start + 2, track.bass(fifth, 1.4, 0.9), jitter=track.human())
        track.add(low, start + 3.5, track.bass(root, 0.45, 0.65), jitter=track.human())
        if bar >= 4 and not ending:
            for sixteenth in range(16):
                level = 0.30 if sixteenth % 4 == 2 else 0.20 if sixteenth % 2 == 0 else 0.11
                track.add(kit, start + sixteenth * 0.25, shaker, level, pan=-0.35, jitter=track.human(0.004))
        if not intro and not ending:
            track.add(kit, start, kick, 0.8, jitter=track.human())
            track.add(kit, start + 2, kick, 0.6, jitter=track.human())
            for hit in ((0, 1.5, 3) if bar % 2 == 0 else (1, 2.5)):       # the clave
                track.add(kit, start + hit, rim, 0.20, pan=0.4, jitter=track.human())

    lead = track.echo(lead + second, 0.75, 0.24)
    guitar, keys, pads = unit(body(guitar)), unit(keys), unit(spectral(pads, lambda h: np.exp(-h / 1500.0)))
    lead, low, kit = unit(lead), unit(low), unit(spectral(kit, lambda h: np.exp(-h / 8000.0)))
    wet = track.hall(0.8 * lead + 0.5 * guitar + 0.7 * keys + 0.3 * pads + 0.08 * kit)
    return track, track.master(0.44 * lead + 0.46 * guitar + 0.44 * keys + 0.32 * pads + 0.50 * low + 0.20 * kit + 0.36 * wet, 0.13)


# ---------------------------------------------------------------------------------------------------------- the levels

def level1():
    a = ['Gm9', 'C9', 'Fmaj9', 'Bbmaj9', 'Gm9', 'C9', 'Am7', 'Dm9']
    b = ['Bbmaj9', 'Am7', 'Gm9', 'C13sus', 'Bbmaj9', 'Am7', 'Dm9', 'C13sus']
    # Intro, A, B, A with a second voice
    track = Track(96.0, a + a + b + a, 0.59, 1991)
    theme = [
        (0.5, 72, .5), (1, 74, .5), (1.5, 77, 1), (3, 74, 1),
        (4, 76, 1.5), (5.5, 74, .5), (6, 72, 1.5),
        (8.5, 72, .5), (9, 74, .5), (9.5, 76, 1), (11, 79, .5), (11.5, 76, .5),
        (12, 74, 2.5),
        (16.5, 81, .5), (17, 79, .5), (17.5, 77, 1), (19, 74, 1),
        (20, 76, 1.5), (21.5, 79, .5), (22, 74, 1.5),
        (24.5, 72, .5), (25, 76, .5), (25.5, 79, 1), (27, 76, .5), (27.5, 72, .5),
        (28, 69, 2.5),
    ]
    middle = [
        (0, 77, 3), (3, 74, 1),
        (4, 76, 3), (7, 72, 1),
        (8, 74, 1.5), (9.5, 77, .5), (10, 81, 2),
        (12, 79, 2), (14, 77, 1), (15, 74, 1),
        (16, 77, 2), (18, 81, 1), (19, 77, 1),
        (20, 79, 3), (23, 76, 1),
        (24, 77, 2), (26, 76, 1), (27, 74, 1),
        (28, 72, 1), (29, 74, 2.5),
    ]
    solo, second, lead = track.buffer(), track.buffer(), track.buffer()
    track.tune(solo, track.guitar, 8, theme, pan=0.15)
    track.tune(solo, track.guitar, 24, theme, 0.95, pan=0.15, second=second)
    track.tune(lead, track.lead, 16, middle, pan=-0.05)

    keys, pads, low, kit = (track.buffer() for _ in range(4))
    kick, brush, shaker = track.kick(), track.brush(), track.shaker(0.07)
    for bar, chord in enumerate(track.song):
        start = bar * 4
        root, voicing = CHORDS[chord]
        intro, middle_part, ending = bar < 8, 16 <= bar < 24, bar == 31
        for hit, beats, level in ((0, 1.2, 0.85), (1.5, 0.5, 0.5), (2.5, 1.2, 0.6)):
            jitter = track.human()
            for order, note in enumerate(voicing):
                track.add(keys, start + track.swung(hit), track.piano(note, beats, level * (0.9 + 0.03 * order)), pan=-0.2, jitter=jitter + order * 0.010)
        if intro and bar % 2 == 1:
            # The theme's first notes, asked quietly before the tune starts
            for step, note in ((2.5, 72), (3, 74), (3.5, 76)):
                track.add(solo, start + track.swung(step), track.guitar(note, 0.6, 0.45), pan=0.15, jitter=track.human())
        track.add(pads, start, track.pad(voicing, 4), 1.0 if middle_part else 0.55)
        fifth = root + 7 if root < 41 else root - 5
        for hit, note, beats, level in ((0, root, 1.3, 1.0), (1.5, root, 0.4, 0.6), (2.5, fifth, 0.8, 0.8), (3.5, root + 12 if root < 41 else root, 0.4, 0.55)):
            track.add(low, start + track.swung(hit), track.bass(note, beats, level), jitter=track.human())
        if bar >= 2:
            for eighth in range(8):
                level = (0.26 if eighth % 2 == 0 else 0.17) * (0.7 if intro else 1.0)
                track.add(kit, start + track.swung(eighth * 0.5), shaker, level, pan=0.3, jitter=track.human(0.004))
        if bar >= 4 and not ending:
            track.add(kit, start, kick, jitter=track.human())
            track.add(kit, start + track.swung(2.5), kick, 0.7, jitter=track.human())
            if not intro:
                track.add(kit, start + 1, brush, 0.5, pan=0.05, jitter=track.human())
                track.add(kit, start + 3, brush, 0.5, pan=0.05, jitter=track.human())

    solo = track.echo(spectral(body(solo + second), lambda h: np.exp(-h / 1800.0)), 0.75, 0.22)  # (a tune: softer than the chords)
    lead = track.echo(lead, 0.75, 0.24)
    solo, lead, keys = unit(solo), unit(lead), unit(keys)
    pads, low, kit = unit(spectral(pads, lambda h: np.exp(-h / 1500.0))), unit(low), unit(spectral(kit, lambda h: np.exp(-h / 7500.0)))
    wet = track.hall(0.7 * solo + 0.5 * lead + 0.6 * keys + 0.3 * pads + 0.08 * kit)
    return track, track.master(0.46 * solo + 0.26 * lead + 0.52 * keys + 0.32 * pads + 0.52 * low + 0.24 * kit + 0.30 * wet, 0.12)


def level2():
    a = ['Dm9', 'Bbmaj9', 'Fmaj9', 'Cadd9', 'Dm9', 'Bbmaj9', 'Gm9', 'C13sus']
    b = ['Bbmaj9', 'Cadd9', 'Am7', 'Dm9', 'Bbmaj9', 'Cadd9', 'Fmaj9', 'Am7']
    # Intro, A, B, A thinning out
    track = Track(75.0, a + a + b + a, 0.5, 2004)
    theme = [
        (0.5, 69, 1), (1.5, 72, .5), (2, 76, 2),
        (4.5, 77, 1), (5.5, 76, .5), (6, 74, 2),
        (8.5, 72, 1), (9.5, 76, .5), (10, 79, 1.5), (11.5, 81, .5),
        (12, 79, 1.5), (13.5, 76, .5), (14, 74, 2),
        (16.5, 81, 1), (17.5, 79, .5), (18, 77, 2),
        (20, 74, 1), (21, 77, 1), (22, 81, 2),
        (24.5, 79, 1), (25.5, 77, .5), (26, 74, 1.5), (27.5, 70, .5),
        (28, 72, 1), (29, 74, 3),
    ]
    middle = [
        (0, 74, 2), (2, 77, 1), (3, 81, 1),
        (4, 79, 3), (7, 76, 1),
        (8, 72, 1), (9, 76, 1), (10, 79, 2),
        (12, 77, 1.5), (13.5, 76, .5), (14, 69, 2),
        (16, 74, 1), (17, 77, 1), (18, 81, 2),
        (20, 79, 1), (21, 84, 2), (23, 79, 1),
        (24, 81, 2), (26, 79, 1), (27, 76, 1),
        (28, 76, 3),
    ]
    lead, second = track.buffer(), track.buffer()
    track.tune(lead, track.lead, 8, theme, pan=0.05)
    track.tune(lead, track.lead, 16, middle, pan=0.05, second=second)
    track.tune(lead, track.lead, 24, theme, 0.82, pan=0.05)

    guitar, keys, pads, low, kit = (track.buffer() for _ in range(5))
    kick, rim, shaker = track.kick(), track.rim(), track.shaker(0.08)
    for bar, chord in enumerate(track.song):
        start = bar * 4
        root, voicing = CHORDS[chord]
        intro, ending = bar < 8, bar >= 30
        # The water: broken chords in sixteenths, up and back, a little louder in the middle of each wave
        run = [voicing[0], voicing[1], voicing[2], voicing[3], voicing[1] + 12, voicing[3], voicing[2], voicing[1]]
        for sixteenth in range(16):
            level = (0.62 + 0.26 * np.sin(np.pi * (sixteenth % 8) / 8.0)) * (1.0 if sixteenth % 8 == 0 else 0.86)
            track.add(guitar, start + sixteenth * 0.25, track.guitar(run[sixteenth % 8], 1.1, level), pan=0.30 * np.sin(np.pi * sixteenth / 8.0), jitter=track.human(0.004))
        jitter = track.human()
        for order, note in enumerate(voicing):
            track.add(keys, start, track.piano(note, 3.4, 0.6), pan=-0.25, jitter=jitter + order * 0.018)
        track.add(pads, start, track.pad(voicing, 4), 0.8 if intro else 1.0)
        fifth = root + 7 if root < 41 else root - 5
        track.add(low, start, track.bass(root, 2.4), jitter=track.human())
        track.add(low, start + 2.5, track.bass(fifth, 0.9, 0.7), jitter=track.human())
        track.add(low, start + 3.5, track.bass(root, 0.45, 0.55), jitter=track.human())
        if bar >= 4 and not ending:
            for sixteenth in range(16):
                level = 0.26 if sixteenth % 4 == 0 else 0.17 if sixteenth % 2 == 0 else 0.10
                track.add(kit, start + sixteenth * 0.25, shaker, level, pan=0.35, jitter=track.human(0.004))
        if not intro and not ending:
            track.add(kit, start, kick, 0.9, jitter=track.human())
            track.add(kit, start + 2.5, kick, 0.6, jitter=track.human())
            track.add(kit, start + 1, rim, 0.20, pan=-0.3, jitter=track.human())
            track.add(kit, start + 3, rim, 0.24, pan=-0.3, jitter=track.human())

    lead = track.echo(lead + second, 0.75, 0.30)
    guitar, keys, pads = unit(body(guitar)), unit(keys), unit(spectral(pads, lambda h: np.exp(-h / 1400.0)))
    lead, low, kit = unit(lead), unit(low), unit(spectral(kit, lambda h: np.exp(-h / 8000.0)))
    wet = track.hall(0.8 * lead + 0.6 * guitar + 0.5 * keys + 0.35 * pads + 0.08 * kit, 2.2)
    return track, track.master(0.42 * lead + 0.50 * guitar + 0.30 * keys + 0.40 * pads + 0.50 * low + 0.18 * kit + 0.42 * wet, 0.12)


# ------------------------------------------------------------------------------------------------------------ the files

def write_wav(path, signal):
    with wave.open(path, 'wb') as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(np.round(np.clip(signal.T, -1.0, 1.0) * 32767.0).astype('<i2').tobytes())


ENCODE = """
import bpy, sys
args = sys.argv[sys.argv.index("--") + 1:]
for source, target in zip(args[0::2], args[1::2]):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps, scene.render.fps_base = 100, 1.0
    editor = scene.sequence_editor_create()
    strips = editor.strips if hasattr(editor, "strips") else editor.sequences
    strip = strips.new_sound("music", source, 1, 1)
    scene.frame_start, scene.frame_end = 1, strip.frame_final_end - 1
    bpy.ops.sound.mixdown(filepath=target, check_existing=False, container="OGG", codec="VORBIS", channels="STEREO",
                          mixrate=44100, bitrate=160, format="S16")
"""


def main():
    argv = sys.argv[1:]
    blender = argv[argv.index('--blender') + 1] if '--blender' in argv else BLENDER
    positional = [a for i, a in enumerate(argv) if not a.startswith('--') and (i == 0 or argv[i - 1] != '--blender')]
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    folder = positional[0] if positional else os.path.join(root, 'Projects', 'Sample', 'Assets', 'Audio')
    os.makedirs(folder, exist_ok=True)
    pieces = {}
    for name, make in (('Music_Menu', menu), ('Music_Level1', level1), ('Music_Level2', level2)):
        track, pieces[name] = make()
        print(f'{name}: {track.length / RATE:.2f} s, peak {np.max(np.abs(pieces[name])):.2f}')
    if '--wav' in argv:
        for name, signal in pieces.items():
            write_wav(os.path.join(folder, name + '.wav'), signal)
        return
    with tempfile.TemporaryDirectory() as temporary:
        pairs = []
        for name, signal in pieces.items():
            source = os.path.join(temporary, name + '.wav')
            write_wav(source, signal)
            pairs += [source, os.path.join(folder, name + '.ogg')]
        script = os.path.join(temporary, 'encode.py')
        with open(script, 'w', encoding='utf-8') as f:
            f.write(ENCODE)
        subprocess.run([blender, '--background', '--factory-startup', '--python', script, '--'] + pairs, check=True, stdout=subprocess.DEVNULL)
    for name in pieces:
        path = os.path.join(folder, name + '.ogg')
        print('wrote', path, os.path.getsize(path) // 1024, 'KB')


if __name__ == '__main__':
    main()
