"""Generates the shooter's music (docs/games/Shooter_Plan.html, Phase 8.2), synthesized here, no samples, the tunes original,
with the racing menu's effects chain the user liked (GenerateMenuMusic.py): a chorus on the pads (detuned copies), a
tremolo on the electric piano, a convolution reverb, low-pass filters and a tanh tape saturation.

    Outpost_Menu.ogg        the main menu: a dark, slow theme in D minor at 75 BPM, 32 bars (102.4 s). Intro (the piano,
                            the pad and the bass), A (the tune, a soft snare's march), B (higher, the low drums), A' (the
                            tune quieter, thinning out, back to the intro)
    Outpost_Calm.ogg        the mission's three layers: one piece in D minor at 96 BPM, 24 bars (60 s), the same length,
    Outpost_Tension.ogg     made to be played together from the same moment (MusicDirector.cs fades each in and out):
    Outpost_Combat.ogg        Calm     the stealth's bed: a dark chorus pad, the tremolo piano's sparse notes, a deep bass
                              Tension  someone noticed something: a muted pulsing ostinato, a heartbeat, ticking hats, a
                                       string's tremolo high above
                              Combat   the fight: drums with fills, a saturated bass, brass stabs, a lead line
                            Each layer on its own is quiet enough to sit under the game; Calm + Tension + Combat together
                            is the full piece.

Usage: python GenerateOutpostMusic.py [output folder] [--blender <blender.exe>] [--wav]
       (needs numpy; the default folder is the shooter project's Assets/Audio). The tracks are rendered as WAV, then
       Blender (its ffmpeg) encodes them as Ogg Vorbis (a tenth of the size; the engine's miniaudio has stb_vorbis);
       --wav keeps the WAV files instead. A loop's length is a whole number of 10 ms (Blender's mixdown works in frames,
       100 a second here): the tempos and bar counts are chosen for it.

Every track is rendered in a ring: note tails and the reverb wrap from the end back to the start, so it loops without a
seam. The result is the same on every run (fixed seeds).
"""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

RATE = 44100
BLENDER = r"C:\Program Files\Blender Foundation\Blender 5.2\blender.exe"

# The chords (voicings without the bass, which has the roots) and the bass's notes, D minor
CHORDS = {
    "Dm": [50, 53, 57, 62], "Bb": [50, 53, 58, 62], "Gm": [50, 55, 58, 62], "Asus": [50, 52, 57, 62],
    "A": [49, 52, 57, 61], "F": [48, 53, 57, 60], "C": [48, 52, 55, 60], "Dm/C": [48, 53, 57, 62],
}
ROOT = {"Dm": 38, "Bb": 34, "Gm": 31, "Asus": 33, "A": 33, "F": 41, "C": 36, "Dm/C": 36}


def hz(note):
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


def timeline(duration):
    return np.arange(int(duration * RATE)) / RATE


def spectral(signal, gain_of_hz):
    """A zero-phase filter on the ring: the spectrum times gain_of_hz(frequencies)."""
    spectrum = np.fft.rfft(signal)
    spectrum *= gain_of_hz(np.fft.rfftfreq(len(signal), 1.0 / RATE))
    return np.fft.irfft(spectrum, len(signal))


def unit(signal):
    rms = np.sqrt(np.mean(signal * signal))
    return signal / rms if rms > 0 else signal


class Track:
    """A loop's timing: beats to seconds, and sounds added on the ring (their tails wrap to the start)."""

    def __init__(self, bpm, bars, seed):
        self.beat = 60.0 / bpm
        self.bars = bars
        self.length = int(round(bars * 4 * self.beat * RATE))
        self.rng = np.random.default_rng(seed)

    def seconds(self, beats):
        return beats * self.beat

    def buffer(self):
        return np.zeros(self.length)

    def add(self, buffer, beat, signal, gain=1.0, jitter=0.0):
        start = int(round((self.seconds(beat) + jitter) * RATE))
        index = (np.arange(len(signal)) + start) % len(buffer)
        np.add.at(buffer, index, signal * gain)

    def human(self, spread=0.006):
        return float(self.rng.normal(0.0, spread))


# ------------------------------------------------------------------------------------------------------------- the voices

def pad(track, notes, beats, bright=1.0):
    """The chorus pad: each note three times, detuned a little (the chorus), soft harmonics, a slow swell."""
    duration = track.seconds(beats) + 1.5
    t = timeline(duration)
    tone = np.zeros(len(t))
    for note in notes:
        f = hz(note)
        for detune in (-0.004, 0.0, 0.004):
            phase = track.rng.uniform(0, 2 * np.pi, 3)
            for k, level in enumerate((1.0, 0.35 * bright, 0.12 * bright), start=1):
                tone += level * np.sin(2 * np.pi * f * (1.0 + detune) * k * t + phase[k - 1])
    envelope = np.minimum(t / 1.2, 1.0) * np.minimum((duration - t) / 1.5, 1.0)
    return tone * envelope


def piano(track, note, beats, velocity=1.0, tremolo=0.14):
    """The electric piano: an FM tone whose brightness fades fast, a tine's bell, the tremolo (5 Hz)."""
    duration = track.seconds(beats) + 0.8
    t = timeline(duration)
    f = hz(note)
    index = (0.6 + 1.4 * velocity) * np.exp(-t * 3.5)
    tone = np.sin(2 * np.pi * f * t + index * np.sin(2 * np.pi * f * t))
    tone += 0.10 * velocity * np.sin(2 * np.pi * f * 14.0 * t) * np.exp(-t * 40.0)
    tone *= 1.0 + tremolo * np.sin(2 * np.pi * 5.0 * t)
    held = track.seconds(beats)
    release = np.clip(1.0 - (t - held) / 0.6, 0.0, 1.0)
    return tone * np.minimum(t / 0.004, 1.0) * np.exp(-t * 0.9) * release * velocity


def lead(track, note, beats, velocity=1.0):
    """A breathy, mellow lead: a rounded sine, a slow start, a late vibrato, a little breath."""
    duration = track.seconds(beats) * 0.96 + 0.3
    t = timeline(duration)
    f = hz(note)
    depth = 0.0035 * np.clip((t - 0.35) / 0.4, 0.0, 1.0)
    phase = 2 * np.pi * np.cumsum(f * (1.0 + depth * np.sin(2 * np.pi * 4.8 * t))) / RATE
    tone = np.sin(phase) + 0.2 * np.sin(2 * phase) + 0.06 * np.sin(3 * phase)
    breath = spectral(track.rng.standard_normal(len(t)), lambda h: np.exp(-((h - f * 2) / 700.0) ** 2))
    tone += 0.06 * breath / np.max(np.abs(breath))
    return tone * np.minimum(t / 0.08, 1.0) * np.minimum((duration - t) / 0.28, 1.0) * velocity


def bass(track, note, beats, velocity=1.0, grit=0.0):
    """A round bass; grit: driven into the tape's saturation (the fight's)."""
    duration = track.seconds(beats) + 0.08
    t = timeline(duration)
    f = hz(note)
    tone = np.sin(2 * np.pi * f * t) + 0.25 * np.sin(4 * np.pi * f * t) * np.exp(-t * 5.0)
    if grit > 0.0:
        tone = np.tanh((1.0 + 3.0 * grit) * (tone + 0.3 * grit * np.sin(6 * np.pi * f * t))) / np.tanh(1.0 + 3.0 * grit)
    envelope = np.minimum(t / 0.01, 1.0) * np.minimum((duration - t) / 0.08, 1.0) * (0.75 + 0.25 * np.exp(-t * 3.0))
    return tone * envelope * velocity


def saw(track, note, beats, velocity=1.0, cutoff=1500.0, attack=0.01, decay_rate=0.0, voices=2):
    """A soft saw (its harmonics rolled off above cutoff), two voices detuned: the brass, the muted ostinato."""
    duration = track.seconds(beats) + 0.12
    t = timeline(duration)
    f = hz(note)
    tone = np.zeros(len(t))
    for v in range(voices):
        detune = 1.0 + (v - (voices - 1) / 2) * 0.006
        phase = track.rng.uniform(0, 2 * np.pi)
        for k in range(1, 24):
            if k * f > 9000.0:
                break
            tone += np.sin(2 * np.pi * f * detune * k * t + phase * k) / k * np.exp(-k * f / cutoff)
    envelope = np.minimum(t / attack, 1.0) * np.minimum((duration - t) / 0.12, 1.0) * np.exp(-t * decay_rate)
    return tone * envelope * velocity / voices


def string_tremolo(track, note, beats, velocity=1.0):
    """A high string's tremolo: a bowed tone (a little vibrato) shaken in loudness 8 times a second, a slow swell."""
    duration = track.seconds(beats) + 0.6
    t = timeline(duration)
    f = hz(note)
    phase = 2 * np.pi * np.cumsum(f * (1.0 + 0.003 * np.sin(2 * np.pi * 5.5 * t))) / RATE
    tone = np.sin(phase) + 0.35 * np.sin(2 * phase) + 0.15 * np.sin(3 * phase)
    shake = 0.55 + 0.45 * np.sin(2 * np.pi * 8.0 * t) ** 2
    return tone * shake * np.minimum(t / 1.0, 1.0) * np.minimum((duration - t) / 0.6, 1.0) * velocity


def kick(track, low=48.0):
    t = timeline(0.4)
    phase = 2 * np.pi * np.cumsum(low + 70.0 * np.exp(-t * 30.0)) / RATE
    return np.sin(phase) * np.exp(-t * 9.0)


def snare(track, tight=1.0):
    t = timeline(0.3)
    noise = spectral(track.rng.standard_normal(len(t)), lambda h: np.clip((h - 400.0) / 1200.0, 0.0, 1.0) * np.exp(-h / 6000.0))
    noise /= np.max(np.abs(noise))
    return 0.7 * noise * np.exp(-t * 14.0 * tight) + 0.45 * np.sin(2 * np.pi * 190.0 * t) * np.exp(-t * 22.0)


def hat(track, open_=False):
    t = timeline(0.25 if open_ else 0.07)
    noise = spectral(track.rng.standard_normal(len(t)), lambda h: np.clip((h - 5000.0) / 3000.0, 0.0, 1.0) * np.exp(-h / 14000.0))
    noise /= np.max(np.abs(noise))
    return noise * np.exp(-t * (14.0 if open_ else 70.0))


def tom(track, freq):
    """A low drum (the fills, the menu's timpani-like hits): a falling tone and a little skin."""
    t = timeline(0.6)
    phase = 2 * np.pi * np.cumsum(freq * (1.0 + 0.5 * np.exp(-t * 18.0))) / RATE
    skin = spectral(track.rng.standard_normal(len(t)), lambda h: np.exp(-((h - 900.0) / 600.0) ** 2))
    skin /= np.max(np.abs(skin))
    return np.sin(phase) * np.exp(-t * 6.0) + 0.15 * skin * np.exp(-t * 40.0)


def reverb(track, signal, length=2.8, decay=2.4):
    """A soft hall on the ring: the signal convolved with fading noise, wrapping at the end."""
    t = np.arange(int(length * RATE)) / RATE
    tail = track.rng.standard_normal(len(t)) * np.exp(-t * decay)
    tail[:int(0.02 * RATE)] = 0.0
    impulse = np.zeros(len(signal))
    impulse[:len(tail)] = tail
    wet = np.fft.irfft(np.fft.rfft(signal) * np.fft.rfft(impulse), len(signal))
    wet = spectral(wet, lambda h: np.clip(h / 250.0, 0.0, 1.0) * np.exp(-h / 3500.0))
    return unit(wet)


def warm(signal, corner=9000.0):
    """The low-pass that rounds off the top: warm, not bright."""
    return spectral(signal, lambda h: 1.0 / np.sqrt(1.0 + (h / corner) ** 4))


def tape(signal, drive):
    """The tape's saturation: tanh, its level kept."""
    return np.tanh(drive * signal) / drive


# ------------------------------------------------------------------------------------------------------------- the mission

MISSION = ["Dm", "Dm", "Bb", "Bb", "Gm", "Gm", "Asus", "A",
           "Dm", "F", "C", "Gm", "Bb", "Gm", "Asus", "A",
           "Dm", "Dm/C", "Bb", "Bb", "Gm", "Gm", "Asus", "A"]
# The fight's lead: (beat in the piece, note, beats)
COMBAT_LEAD = [
    (0, 74, 2), (2, 77, 1), (3, 76, 1), (4, 74, 2), (6, 69, 2),
    (8, 70, 1.5), (9.5, 72, 0.5), (10, 74, 2), (12, 72, 2), (14, 69, 2),
    (16, 67, 1.5), (17.5, 69, 0.5), (18, 70, 2), (20, 74, 2), (22, 70, 2),
    (24, 69, 3), (27, 73, 1), (28, 76, 4),
    (64, 74, 2), (66, 77, 1), (67, 79, 1), (68, 81, 2), (70, 77, 2),
    (72, 77, 1.5), (73.5, 76, 0.5), (74, 74, 2), (76, 72, 2), (78, 70, 2),
    (80, 70, 1.5), (81.5, 72, 0.5), (82, 74, 2), (84, 79, 2), (86, 77, 2),
    (88, 76, 3), (91, 73, 1), (92, 69, 4),
]


def mission_calm(track):
    pads, keys, low = track.buffer(), track.buffer(), track.buffer()
    bar = 0
    while bar < len(MISSION):  # (the pad held through each run of the same chord)
        run = 1
        while bar + run < len(MISSION) and MISSION[bar + run] == MISSION[bar]:
            run += 1
        track.add(pads, bar * 4, pad(track, CHORDS[MISSION[bar]], run * 4))
        bar += run
    for bar, chord in enumerate(MISSION):
        start = bar * 4
        # The bass: the root held, low
        track.add(low, start, bass(track, ROOT[chord], 3.6, 0.8), jitter=track.human())
        # The piano: a few chord tones, sparse, a different shape each bar (an arpeggio up, a pair, a single answer)
        notes = CHORDS[chord]
        shape = bar % 4
        if shape == 0:
            for i, (beat, n) in enumerate(((0, notes[1] + 12), (0.5, notes[2] + 12), (1, notes[3] + 12))):
                track.add(keys, start + beat, piano(track, n, 2.5 - beat, 0.55 - 0.05 * i), jitter=track.human())
        elif shape == 1:
            track.add(keys, start + 1.5, piano(track, notes[3] + 12, 1.5, 0.4), jitter=track.human())
        elif shape == 2:
            track.add(keys, start + 0.5, piano(track, notes[2] + 12, 1, 0.45), jitter=track.human())
            track.add(keys, start + 2, piano(track, notes[3] + 12, 2, 0.4), jitter=track.human())
        else:
            track.add(keys, start + 3, piano(track, notes[1] + 24, 1, 0.3), jitter=track.human())
    pads = spectral(pads, lambda h: np.exp(-h / 1100.0))
    wet = reverb(track, 0.8 * unit(keys) + 0.5 * unit(pads))
    return 0.55 * unit(keys) + 0.45 * unit(pads) + 0.45 * unit(low) + 0.45 * wet


def mission_tension(track):
    pulse, beat_, ticks, high = track.buffer(), track.buffer(), track.buffer(), track.buffer()
    accents = [1.0, 0.55, 0.75, 0.55, 0.9, 0.55, 0.75, 0.6]
    for bar, chord in enumerate(MISSION):
        start = bar * 4
        root = ROOT[chord] + 12
        for eighth in range(8):
            note = root + (7 if eighth == 7 and bar % 2 == 1 else 0)
            track.add(pulse, start + eighth * 0.5, saw(track, note, 0.38, accents[eighth], cutoff=700.0, decay_rate=6.0),
                      jitter=track.human(0.003))
        # The heartbeat: lub-dub at the bar's start
        track.add(beat_, start, kick(track, 44.0), 0.9)
        track.add(beat_, start + 0.4, kick(track, 44.0), 0.55)
        for sixteenth in range(16):
            level = 0.35 if sixteenth % 4 == 2 else 0.14
            track.add(ticks, start + sixteenth * 0.25, hat(track), level, jitter=track.human(0.002))
        if bar % 4 == 0:
            track.add(high, start, string_tremolo(track, CHORDS[chord][2] + 24, 15.5, 0.6))
    pulse = spectral(pulse, lambda h: np.exp(-h / 2500.0))
    ticks = spectral(ticks, lambda h: np.exp(-h / 9000.0))
    wet = reverb(track, 0.5 * unit(pulse) + 0.6 * unit(high))
    return 0.6 * unit(pulse) + 0.45 * unit(beat_) + 0.2 * unit(ticks) + 0.25 * unit(high) + 0.3 * wet


def mission_combat(track):
    kit, low, brass, line = track.buffer(), track.buffer(), track.buffer(), track.buffer()
    kick_sound, snare_sound, hat_sound = kick(track), snare(track), hat(track)
    for bar, chord in enumerate(MISSION):
        start = bar * 4
        fill = bar % 4 == 3
        for beat in ((0, 1.5, 2) if bar % 2 == 0 else (0, 1.5, 2, 3.5)):
            if not (fill and beat >= 3):
                track.add(kit, start + beat, kick_sound, 1.0, jitter=track.human(0.003))
        for beat in (1, 3):
            if not (fill and beat == 3):
                track.add(kit, start + beat, snare_sound, 0.85, jitter=track.human(0.003))
        for eighth in range(8):
            if not (fill and eighth >= 6):
                track.add(kit, start + eighth * 0.5, hat_sound, 0.35 if eighth % 2 == 0 else 0.22, jitter=track.human(0.002))
        if fill:
            for i, (beat, freq) in enumerate(((3, 150.0), (3.25, 130.0), (3.5, 110.0), (3.75, 90.0))):
                track.add(kit, start + beat, tom(track, freq), 0.8 + 0.05 * i)
        root = ROOT[chord]
        for eighth in range(8):
            note = root + (12 if eighth in (3, 7) else 0)
            track.add(low, start + eighth * 0.5, bass(track, note, 0.45, 0.9 if eighth % 2 == 0 else 0.7, grit=0.6),
                      jitter=track.human(0.003))
        for beat, beats, level in ((0, 0.7, 1.0), (2.5, 0.5, 0.75)):
            for note in CHORDS[chord]:
                track.add(brass, start + beat, saw(track, note + 12, beats, level, cutoff=2200.0, attack=0.03, decay_rate=1.5),
                          jitter=track.human(0.004))
    for beat, note, length in COMBAT_LEAD:
        track.add(line, beat, saw(track, note, length, 0.9, cutoff=1800.0, attack=0.05, voices=3), jitter=track.human())
    kit = spectral(kit, lambda h: np.exp(-h / 10000.0))
    wet = reverb(track, 0.6 * unit(brass) + 0.7 * unit(line) + 0.2 * unit(kit), length=2.0, decay=3.0)
    return 0.55 * unit(kit) + 0.5 * unit(low) + 0.4 * unit(brass) + 0.38 * unit(line) + 0.3 * wet


def mission():
    """The three layers, mixed as one piece and then split: one scale for all (the full piece at its level), each layer
    through the low-pass and the tape on its own (they are summed in the game)."""
    track = Track(96.0, 24, 1985)
    layers = {"Calm": mission_calm(track), "Tension": mission_tension(track), "Combat": mission_combat(track)}
    levels = {"Calm": 0.10, "Tension": 0.075, "Combat": 0.115}  # each layer's RMS alone (all three: a peak under 0.9)
    out = {}
    for name, layer in layers.items():
        layer = warm(layer - np.mean(layer))
        layer *= levels[name] / np.sqrt(np.mean(layer * layer))
        out[name] = tape(layer, 1.6)
    full = sum(out.values())
    print(f"Mission: each layer's peak {', '.join(f'{n} {np.max(np.abs(s)):.2f}' for n, s in out.items())}; "
          f"all three {np.max(np.abs(full)):.2f}, RMS {np.sqrt(np.mean(full * full)):.3f}")
    return {f"Outpost_{name}": signal for name, signal in out.items()}


# ------------------------------------------------------------------------------------------------------------- the menu

MENU_A = ["Dm", "Bb", "Gm", "A", "Dm", "Bb", "Gm", "A"]
MENU_B = ["Bb", "F", "Gm", "Dm", "Bb", "F", "Gm", "A"]
MENU = MENU_A + MENU_A + MENU_B + MENU_A
INTRO, SECTION_A, SECTION_B, SECTION_A2 = 0, 8, 16, 24
MENU_THEME = [
    (0.5, 69, 1.5), (2, 70, 0.5), (2.5, 69, 1.5), (4.5, 67, 1.5), (6, 65, 0.5), (6.5, 67, 1.5),
    (8.5, 65, 1.5), (10, 67, 0.5), (10.5, 69, 1), (11.5, 70, 0.5), (12, 69, 4),
    (16.5, 74, 2), (18.5, 72, 1), (19.5, 70, 0.5), (20, 69, 3),
    (24.5, 67, 1.5), (26, 65, 0.5), (26.5, 64, 1.5), (28, 65, 0.5), (28.5, 62, 3.5),
]
MENU_BRIDGE = [
    (0, 70, 2), (2, 72, 1), (3, 74, 1), (4, 72, 3), (7, 69, 1),
    (8, 70, 2), (10, 69, 1), (11, 67, 1), (12, 69, 4),
    (16, 74, 2), (18, 77, 2), (20, 76, 2), (22, 74, 1), (23, 72, 1),
    (24, 70, 2), (26, 69, 1), (27, 67, 1), (28, 69, 4),
]


def menu():
    track = Track(75.0, 32, 1944)
    pads, keys, low, tune, kit = (track.buffer() for _ in range(5))
    for bar, chord in enumerate(MENU):
        start = bar * 4
        track.add(pads, start, pad(track, CHORDS[chord], 4), 1.0 if SECTION_B <= bar < SECTION_A2 else 0.7)
        # The piano's chord on the one, rolled from the bottom, a softer touch on the and of two
        for hit, beats, velocity in ((0, 2.4, 0.8), (2.5, 1.4, 0.5)):
            jitter = track.human()
            for order, note in enumerate(CHORDS[chord]):
                track.add(keys, start + hit, piano(track, note, beats, velocity * (0.9 + 0.1 * order / 3)), jitter=jitter + order * 0.012)
        track.add(low, start, bass(track, ROOT[chord], 2.3), jitter=track.human())
        track.add(low, start + 2.5, bass(track, ROOT[chord], 1.2, 0.7), jitter=track.human())
        # A soft snare's march in A and A' (a roll into each fourth bar), low drums on the bars of B
        if SECTION_A <= bar < SECTION_B or bar >= SECTION_A2 and bar < len(MENU) - 2:
            for beat, level in ((0, 0.35), (1, 0.2), (1.75, 0.14), (2, 0.3), (3, 0.2)):
                track.add(kit, start + beat, snare(track, 1.6), level, jitter=track.human(0.004))
            if bar % 4 == 3:
                for i in range(6):
                    track.add(kit, start + 3 + i / 6, snare(track, 2.0), 0.08 + 0.03 * i)
        if SECTION_B <= bar < SECTION_A2:
            track.add(kit, start, tom(track, 70.0), 0.9)
            track.add(kit, start + 2.5, tom(track, 70.0), 0.5)
    for section, tune_notes, level in ((SECTION_A, MENU_THEME, 1.0), (SECTION_B, MENU_BRIDGE, 1.0), (SECTION_A2, MENU_THEME, 0.8)):
        for beat, note, length in tune_notes:
            track.add(tune, section * 4 + beat, lead(track, note, length, (1.0 if beat == int(beat) else 0.88) * level),
                      jitter=track.human())
    pads = spectral(pads, lambda h: np.exp(-h / 1400.0))
    kit = spectral(kit, lambda h: np.exp(-h / 7000.0))
    wet = reverb(track, 0.8 * unit(tune) + 0.8 * unit(keys) + 0.3 * unit(pads) + 0.15 * unit(kit))
    mix = 0.42 * unit(tune) + 0.6 * unit(keys) + 0.32 * unit(pads) + 0.5 * unit(low) + 0.25 * unit(kit) + 0.36 * wet
    mix = warm(mix - np.mean(mix))
    mix *= 0.14 / np.sqrt(np.mean(mix * mix))
    mix = tape(mix, 1.6)
    print(f"Menu: peak {np.max(np.abs(mix)):.2f}")
    return {"Outpost_Menu": mix}


# ------------------------------------------------------------------------------------------------------------- the files

def write_wav(path, signal):
    with wave.open(path, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(np.round(np.clip(signal, -1.0, 1.0) * 32767.0).astype("<i2").tobytes())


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
    bpy.ops.sound.mixdown(filepath=target, check_existing=False, container="OGG", codec="VORBIS", channels="MONO",
                          mixrate=44100, bitrate=112, format="S16")
    print("encoded", target)
"""


def main():
    argv = sys.argv[1:]
    keep_wav = "--wav" in argv
    blender = argv[argv.index("--blender") + 1] if "--blender" in argv else BLENDER
    positional = [a for i, a in enumerate(argv) if not a.startswith("--") and (i == 0 or argv[i - 1] != "--blender")]
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    folder = positional[0] if positional else os.path.join(root, "Projects", "Outpost", "Assets", "Audio")
    os.makedirs(folder, exist_ok=True)
    tracks = {**menu(), **mission()}
    if keep_wav:
        for name, signal in tracks.items():
            write_wav(os.path.join(folder, name + ".wav"), signal)
            print("wrote", name + ".wav", f"{len(signal) / RATE:.2f} s")
        return
    with tempfile.TemporaryDirectory() as temporary:
        pairs = []
        for name, signal in tracks.items():
            source = os.path.join(temporary, name + ".wav")
            write_wav(source, signal)
            pairs += [source, os.path.join(folder, name + ".ogg")]
        script = os.path.join(temporary, "encode.py")
        with open(script, "w", encoding="utf-8") as f:
            f.write(ENCODE)
        subprocess.run([blender, "--background", "--factory-startup", "--python", script, "--"] + pairs, check=True,
                       stdout=subprocess.DEVNULL)
    for name, signal in tracks.items():
        path = os.path.join(folder, name + ".ogg")
        print("wrote", path, f"{len(signal) / RATE:.2f} s, {os.path.getsize(path) // 1024} KB")


if __name__ == "__main__":
    main()
