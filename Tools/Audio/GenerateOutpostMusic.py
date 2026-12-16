"""Generates the shooter's music (docs/games/Shooter_Plan.html, Phase 8.2; the epic theme since 10.2), synthesized here,
no samples, the tune original, in the manner of Basil Poledouris (Conan: the theme in massive unison horns, a men's choir
chanting on the beat, thundering drums) meeting Howard Shore (the Rings: a 5/4 forge with anvils, the full choir with
sopranos, the tam-tam, the Picardy third). D minor, modal, the harmonic minor's A major; 80 BPM. With a convolution
reverb (a large hall), low-pass filters and a tanh tape saturation, as the racing menu's music the user liked.

    Outpost_Menu.ogg        the main menu: the whole piece, 136 beats (102 s).
                              Intro   4 bars   a deep open-fifth drone, the low men humming "oh", timpani rolls, a tam-tam
                              Call    8 bars   the theme in unison horns (octaves), drums on the downbeats, the men chanting
                              Forge   8 bars   5/4: the low strings' ostinato, anvils, brass stabs, the choir's chant, rising
                              Climax  8 bars   the theme in full: horns, trombones, trumpets in octaves, the full choir
                              End     4 bars   a held D major chord, the tam-tam, the last hit (and back to the intro)
    Outpost_Calm.ogg        the mission's three layers: one piece, 24 bars of 4/4 (72 s), the same length, made to be
    Outpost_Tension.ogg     played together from the same moment (MusicDirector.cs fades each in and out):
    Outpost_Combat.ogg        Calm     the stealth's bed: the open-fifth drone, the men humming the chords, the theme's
                                       first phrase on a distant horn, a soft timpani now and then
                              Tension  someone noticed something: the low strings' ostinato, a timpani heartbeat, the men's
                                       soft chant on the beat, a high soprano held above
                              Combat   the fight: the drums, anvils, the theme in brass octaves, trombone stabs, crashes
                            Each layer on its own is quiet enough to sit under the game; Calm + Tension + Combat together
                            is the full piece.

Usage: python GenerateOutpostMusic.py [output folder] [--blender <blender.exe>] [--wav]
       (needs numpy; the default folder is the shooter project's Assets/Audio). The tracks are rendered as WAV, then
       Blender (its ffmpeg) encodes them as Ogg Vorbis (a tenth of the size; the engine's miniaudio has stb_vorbis);
       --wav keeps the WAV files instead. A loop's length is a whole number of 10 ms (Blender's mixdown works in frames,
       100 a second here): at 80 BPM a beat is 0.75 s.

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
BPM = 80.0

# The chords: (the bass's root, the choir's and the brass's voicing)
CHORDS = {
    "Dm": (38, [50, 57, 62, 65]), "C": (36, [48, 55, 60, 64]), "Bb": (34, [50, 53, 58, 62]), "A": (33, [49, 52, 57, 61]),
    "F": (41, [48, 53, 57, 60]), "Gm": (31, [50, 55, 58, 62]), "D": (38, [50, 57, 62, 66]),
}
THEME_CHORDS = ["Dm", "C", "Bb", "A", "Dm", "F", "Gm", "Dm"]
# The theme: (beat within its 8 bars, note, beats)
THEME = [
    (0, 62, 2), (2, 69, 1), (3, 67, 0.5), (3.5, 65, 0.5),
    (4, 64, 3), (7, 60, 1),
    (8, 70, 2), (10, 69, 1), (11, 65, 1),
    (12, 64, 2), (14, 61, 2),
    (16, 62, 1.5), (17.5, 65, 0.5), (18, 69, 2),
    (20, 72, 2), (22, 69, 1), (23, 72, 1),
    (24, 74, 2), (26, 70, 1), (27, 67, 1),
    (28, 69, 1), (29, 65, 1), (30, 62, 2),
]
VOWELS = {
    "oh": ((420.0, 1.0, 90.0), (800.0, 0.55, 120.0), (2600.0, 0.10, 250.0)),
    "ah": ((780.0, 1.0, 140.0), (1180.0, 0.6, 170.0), (2800.0, 0.25, 300.0)),
}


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


def low_note(root):
    """A root in the octave from C2 up (the timpani's, the strings' ostinato)."""
    return root + 12 if root < 36 else root


class Track:
    """A loop's timing: beats to seconds, and sounds added on the ring (their tails wrap to the start)."""

    def __init__(self, beats, seed):
        self.beat = 60.0 / BPM
        self.length = int(round(beats * self.beat * RATE))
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

def choir(track, notes, beats, vowel="oh", attack=1.6, release=1.8, voices=2):
    """A choir section: each note a few voices a little apart, harmonics shaped by the vowel's formants, a vibrato."""
    duration = track.seconds(beats) + release
    t = timeline(duration)
    tone = np.zeros(len(t))
    for note in notes:
        f = hz(note)
        for v in range(voices):
            detune = (v - (voices - 1) / 2) * 0.006
            vib = 1.0 + detune + 0.004 * np.sin(2 * np.pi * (4.8 + 0.5 * v) * t + track.rng.uniform(0, 6.28))
            phase = 2 * np.pi * np.cumsum(f * vib) / RATE
            for k in range(1, 40):
                h = k * f
                if h > 4000.0:
                    break
                level = sum(a * np.exp(-((h - c) / w) ** 2) for c, a, w in VOWELS[vowel]) + 0.15 / k
                tone += level * np.sin(k * phase)
    breath = spectral(track.rng.standard_normal(len(t)), lambda h: np.exp(-((h - 1000.0) / 800.0) ** 2))
    tone += 0.015 * len(notes) * voices * breath / np.max(np.abs(breath))
    held = track.seconds(beats)
    envelope = np.minimum(t / attack, 1.0) ** 1.5 * np.clip(1.0 - (t - held) / release, 0.0, 1.0)
    return tone * envelope


def brass(track, note, beats, velocity=1.0, bright=1.0, sections=3):
    """A brass section: detuned saws, darker when soft, a bloom of brightness after the attack, a late vibrato."""
    duration = track.seconds(beats) + 0.3
    t = timeline(duration)
    f = hz(note)
    cutoff = (450.0 + 1500.0 * velocity * bright) * (0.55 + 0.45 * np.minimum(t / 0.3, 1.0))
    tone = np.zeros(len(t))
    for v in range(sections):
        detune = 1.0 + (v - (sections - 1) / 2) * 0.004
        vib = 1.0 + 0.0025 * np.clip((t - 0.5) / 0.6, 0, 1) * np.sin(2 * np.pi * 5.0 * t)
        phase = 2 * np.pi * np.cumsum(f * detune * vib) / RATE + track.rng.uniform(0, 6.28)
        for k in range(1, 30):
            if k * f > 8000.0:
                break
            tone += np.sin(k * phase) / k * np.exp(-k * f / cutoff)
    envelope = np.minimum(t / 0.06, 1.0) * np.minimum((duration - t) / 0.3, 1.0)
    return tone * envelope * velocity / sections


def strings(track, note, beats, velocity=1.0):
    """The low strings' short bowed note: three detuned saws, a quick fall."""
    duration = track.seconds(beats) + 0.12
    t = timeline(duration)
    f = hz(note)
    tone = np.zeros(len(t))
    for v in range(3):
        detune = 1.0 + (v - 1) * 0.006
        phase = track.rng.uniform(0, 2 * np.pi)
        for k in range(1, 24):
            if k * f > 9000.0:
                break
            tone += np.sin(2 * np.pi * f * detune * k * t + phase * k) / k * np.exp(-k * f / 1200.0)
    envelope = np.minimum(t / 0.008, 1.0) * np.minimum((duration - t) / 0.12, 1.0) * np.exp(-t * 5.0)
    return tone * envelope * velocity / 3


def bass(track, note, beats, velocity=1.0):
    """The drone's round bass."""
    duration = track.seconds(beats) + 0.08
    t = timeline(duration)
    f = hz(note)
    tone = np.sin(2 * np.pi * f * t) + 0.25 * np.sin(4 * np.pi * f * t) * np.exp(-t * 5.0)
    envelope = np.minimum(t / 0.01, 1.0) * np.minimum((duration - t) / 0.08, 1.0) * (0.75 + 0.25 * np.exp(-t * 3.0))
    return tone * envelope * velocity


def bass_drum(track, size=1.0):
    t = timeline(1.6)
    f0 = 46.0 / size
    phase = 2 * np.pi * np.cumsum(f0 * (1.0 + 0.9 * np.exp(-t * 22.0))) / RATE
    body = np.sin(phase) * np.exp(-t * 2.6) + 0.25 * np.sin(2.3 * phase) * np.exp(-t * 8.0)
    slap = spectral(track.rng.standard_normal(len(t)), lambda h: np.exp(-((h - 300.0) / 250.0) ** 2))
    return body + 0.4 * slap / np.max(np.abs(slap)) * np.exp(-t * 28.0)


def timpani(track, note, length=2.2):
    t = timeline(length)
    f = hz(note)
    body = sum(a * np.sin(2 * np.pi * f * r * t) * np.exp(-t * d)
               for r, a, d in ((1.0, 1.0, 1.4), (1.5, 0.5, 2.2), (1.98, 0.3, 2.8), (2.44, 0.15, 3.5)))
    skin = spectral(track.rng.standard_normal(len(t)), lambda h: np.exp(-((h - 600.0) / 500.0) ** 2))
    return body + 0.3 * skin / np.max(np.abs(skin)) * np.exp(-t * 25.0)


def timpani_roll(track, buffer, start, beats, note, low, high):
    hits = int(beats * 6)
    for i in range(hits):
        level = low + (high - low) * (i / hits) ** 1.5
        track.add(buffer, start + i / 6, timpani(track, note, 0.8), level * (0.85 + 0.15 * (i % 2)), jitter=track.human(0.004))


def snare(track, tight=1.0):
    t = timeline(0.3)
    noise = spectral(track.rng.standard_normal(len(t)), lambda h: np.clip((h - 400.0) / 1200.0, 0.0, 1.0) * np.exp(-h / 6000.0))
    noise /= np.max(np.abs(noise))
    return 0.7 * noise * np.exp(-t * 14.0 * tight) + 0.45 * np.sin(2 * np.pi * 190.0 * t) * np.exp(-t * 22.0)


def anvil(track):
    """An anvil's clang: inharmonic partials ringing, a hard click."""
    t = timeline(1.8)
    tone = sum(a * np.sin(2 * np.pi * 980.0 * r * t) * np.exp(-t * d) for r, a, d in
               ((1.0, 1.0, 3.0), (2.43, 0.7, 4.0), (3.87, 0.5, 5.5), (5.52, 0.35, 7.0), (7.19, 0.2, 9.0)))
    click = spectral(track.rng.standard_normal(len(t)), lambda h: np.clip((h - 2000.0) / 2000.0, 0, 1) * np.exp(-h / 12000.0))
    return tone + 0.6 * click / np.max(np.abs(click)) * np.exp(-t * 80.0)


def tamtam(track, length=7.0):
    """A tam-tam: a quick swell of low inharmonic shimmer and noise, a long fade."""
    t = timeline(length)
    tone = sum(a * np.sin(2 * np.pi * f * t + 0.3 * np.sin(2 * np.pi * 0.7 * t)) for f, a in
               ((88.0, 1.0), (131.0, 0.8), (197.0, 0.6), (263.0, 0.45), (341.0, 0.3), (433.0, 0.2)))
    noise = spectral(track.rng.standard_normal(len(t)), lambda h: np.exp(-((h - 900.0) / 900.0) ** 2))
    tone = tone / 3.0 + 0.8 * noise / np.max(np.abs(noise))
    return tone * np.minimum(t / 0.25, 1.0) * np.exp(-t * 0.6)


def crash(track):
    t = timeline(3.5)
    noise = spectral(track.rng.standard_normal(len(t)), lambda h: np.clip((h - 3000.0) / 3000.0, 0, 1) * np.exp(-h / 16000.0))
    return noise / np.max(np.abs(noise)) * np.exp(-t * 1.4) * np.minimum(t / 0.003, 1.0)


def reverb(track, signal, length=4.5, decay=1.35):
    """A large hall on the ring: the signal convolved with fading noise, wrapping at the end."""
    t = np.arange(int(length * RATE)) / RATE
    tail = track.rng.standard_normal(len(t)) * np.exp(-t * decay)
    tail[:int(0.02 * RATE)] = 0.0
    impulse = np.zeros(len(signal))
    impulse[:len(tail)] = tail
    wet = np.fft.irfft(np.fft.rfft(signal) * np.fft.rfft(impulse), len(signal))
    wet = spectral(wet, lambda h: np.clip(h / 250.0, 0.0, 1.0) * np.exp(-h / 3500.0))
    return unit(wet)


def warm(signal, corner=8000.0):
    """The low-pass that rounds off the top: warm, not bright."""
    return spectral(signal, lambda h: 1.0 / np.sqrt(1.0 + (h / corner) ** 4))


def tape(signal, drive):
    """The tape's saturation: tanh, its level kept."""
    return np.tanh(drive * signal) / drive


def theme_in_octaves(track, buffer, start, octaves, from_beat=0.0):
    """The theme from start, one brass line per (octave, level, brightness), the off-beats a little softer."""
    for beat, note, length in THEME:
        if beat < from_beat:
            continue
        v = 1.0 if beat == int(beat) else 0.85
        for octave, level, bright in octaves:
            track.add(buffer, start + beat, brass(track, note + octave, length, level * v, bright), jitter=track.human())


def chant(track, buffer, start, chord, hits, vowel):
    """The men's chant: the chord's root, fifth and octave low, short and on the beat; hits: (beat, beats, level)."""
    voicing = CHORDS[chord][1]
    notes = [voicing[0] - 12, voicing[0], voicing[2] - 12 if chord == "A" else voicing[1] - 12]
    for beat, length, level in hits:
        track.add(buffer, start + beat, choir(track, notes, length, vowel, attack=0.08, release=0.45, voices=3), level)


def string_ostinato(track, buffer, start, chord, level, sixteenths=True):
    """The low strings in 16ths (or 8ths) on the root, the octave and the fifth."""
    low = low_note(CHORDS[chord][0])
    steps, step = (16, 0.25) if sixteenths else (8, 0.5)
    for i in range(steps):
        q = i * 16 // steps
        note = low + (12 if q in (2, 6, 10, 14) else (7 if q in (4, 12) else 0))
        track.add(buffer, start + i * step, strings(track, note, step * 0.88, level * (1.0 if q % 4 == 0 else 0.55)),
                  jitter=track.human(0.002))


# ------------------------------------------------------------------------------------------------------------- the menu

INTRO, CALL, FORGE, CLIMAX, END, TOTAL = 0, 16, 48, 88, 120, 136  # in beats
FORGE_CHORDS = ["Dm", "Dm", "Bb", "Bb", "Gm", "Gm", "A", "A"]  # one per 5/4 bar


def menu():
    track = Track(TOTAL, 1982)
    b = {n: track.buffer() for n in ("choir", "chant", "drone", "strings", "drums", "metal", "horns", "brass", "high")}

    # Intro: the drone, the humming men, timpani rolls, the tam-tam
    track.add(b["drone"], INTRO, bass(track, 26, 16, 0.9))
    track.add(b["drone"], INTRO, bass(track, 38, 16, 0.5))
    track.add(b["choir"], INTRO, choir(track, [38, 45, 50], 15, "oh", attack=5.0, release=2.0), 0.8)
    track.add(b["metal"], INTRO, tamtam(track), 0.6)
    timpani_roll(track, b["drums"], INTRO + 4, 3.5, 38, 0.05, 0.45)
    track.add(b["drums"], INTRO + 7.5, timpani(track, 38), 0.7)
    timpani_roll(track, b["drums"], INTRO + 12, 4, 38, 0.05, 0.7)

    # Call: the theme in unison horns, drums on the downbeats, the men chanting
    for bar, chord in enumerate(THEME_CHORDS):
        start = CALL + bar * 4
        root = CHORDS[chord][0]
        track.add(b["drone"], start, bass(track, root, 3.8, 0.8))
        track.add(b["drums"], start, bass_drum(track), 1.0)
        track.add(b["drums"], start, timpani(track, low_note(root)), 0.9)
        track.add(b["drums"], start + 2, bass_drum(track, 1.1), 0.55)
        if bar % 2 == 1:
            track.add(b["drums"], start + 3.5, timpani(track, low_note(root)), 0.5)
        chant(track, b["chant"], start, chord, ((0, 1.6, 1.0), (2, 1.6, 0.75)), "oh")
    theme_in_octaves(track, b["horns"], CALL, ((-12, 0.9, 1.0), (0, 0.65, 1.0)))
    track.add(b["metal"], CALL, crash(track), 0.5)

    # Forge: 5/4 (3+3+2+2 eighths), the strings' ostinato, anvils, brass stabs, the chant
    accents = {0: 1.0, 3: 0.85, 6: 0.9, 8: 0.8}
    for bar, chord in enumerate(FORGE_CHORDS):
        start = FORGE + bar * 5
        root, voicing = CHORDS[chord]
        for eighth in range(10):
            note = low_note(root) + (12 if eighth in (2, 5) else (7 if eighth == 9 else 0))
            level = accents.get(eighth, 0.45) * (0.75 + 0.25 * bar / 7)
            track.add(b["strings"], start + eighth * 0.5, strings(track, note, 0.42, level), jitter=track.human(0.003))
        track.add(b["drone"], start, bass(track, root, 4.8, 0.7))
        for beat, level in ((0, 1.0), (1.5, 0.6), (3, 0.9), (4, 0.6)):
            track.add(b["drums"], start + beat, bass_drum(track, 1.0 if level > 0.7 else 1.2), level * 0.85, jitter=track.human(0.003))
        for beat, level in ((0, 0.9), (1.5, 0.5), (3, 0.8)):
            track.add(b["metal"], start + beat, anvil(track), level, jitter=track.human(0.003))
        for beat, length in ((0, 0.6), (3, 0.5)):
            for note in (voicing[0] - 12, voicing[1] - 12, voicing[0]):
                track.add(b["brass"], start + beat, brass(track, note, length, 0.85, bright=1.3), jitter=track.human(0.004))
        chant(track, b["chant"], start, chord, ((0, 1.2, 1.0), (1.5, 1.2, 0.7), (3, 0.8, 0.9), (4, 0.8, 0.7)), "ah")
        if bar >= 4:  # the horns' long notes above, rising, and the sopranos
            track.add(b["horns"], start, brass(track, voicing[2] + (0 if bar % 2 == 0 else 2) - 12 * (bar < 6), 4.8, 0.5 + 0.1 * (bar - 4)))
            track.add(b["high"], start, choir(track, [voicing[2] + 12], 4.8, "ah", attack=1.5, release=1.0), 0.3 + 0.15 * (bar - 4))
    timpani_roll(track, b["drums"], CLIMAX - 5, 5, 45, 0.1, 0.9)

    # Climax: the theme in full
    track.add(b["metal"], CLIMAX, tamtam(track), 0.8)
    for bar, chord in enumerate(THEME_CHORDS):
        start = CLIMAX + bar * 4
        root, voicing = CHORDS[chord]
        track.add(b["drone"], start, bass(track, root, 3.8, 0.9))
        track.add(b["choir"], start, choir(track, voicing, 4, "ah", attack=0.4, release=0.8), 1.0)
        track.add(b["high"], start, choir(track, [n + 12 for n in voicing[1:]], 4, "ah", attack=0.4, release=0.8), 0.8)
        string_ostinato(track, b["strings"], start, chord, 1.0)
        for beat, level in ((0, 1.0), (1, 0.5), (1.5, 0.6), (2, 0.9), (3, 0.55), (3.5, 0.7)):
            track.add(b["drums"], start + beat, bass_drum(track), level, jitter=track.human(0.003))
        track.add(b["drums"], start, timpani(track, low_note(root)), 1.0)
        for beat in (1, 3):
            track.add(b["drums"], start + beat, snare(track, 0.7), 0.4)
        if bar % 4 == 0:
            track.add(b["metal"], start, crash(track), 0.9)
        if bar % 2 == 0:
            track.add(b["metal"], start, anvil(track), 0.45)
    theme_in_octaves(track, b["brass"], CLIMAX, ((-24, 0.6, 0.8), (-12, 1.0, 1.2), (0, 0.85, 1.4)))
    for beat, note, length in THEME:  # the trumpets join an octave up for the second half
        if beat >= 16:
            v = 1.0 if beat == int(beat) else 0.85
            track.add(b["brass"], CLIMAX + beat, brass(track, note + 12, length, 0.55 * v, 1.6, sections=2), jitter=track.human())

    # End: D major held, the tam-tam, the last hit; its tails wrap into the intro's drone
    voicing = CHORDS["D"][1]
    track.add(b["drone"], END, bass(track, 26, 14, 0.9))
    track.add(b["drone"], END, bass(track, 38, 14, 0.6))
    track.add(b["choir"], END, choir(track, voicing, 12, "ah", attack=0.3, release=3.0), 1.0)
    track.add(b["high"], END, choir(track, [n + 12 for n in voicing[1:]], 12, "ah", attack=0.3, release=3.0), 0.8)
    for note, level in ((38, 0.6), (50, 1.0), (57, 0.8), (62, 0.8), (66, 0.7)):
        track.add(b["brass"], END, brass(track, note, 10, level, 1.2))
    track.add(b["metal"], END, tamtam(track, 9.0), 1.0)
    track.add(b["drums"], END, bass_drum(track), 1.0)
    track.add(b["drums"], END, timpani(track, 38, 3.0), 1.0)
    timpani_roll(track, b["drums"], END + 6, 6, 38, 0.05, 0.5)
    track.add(b["drums"], END + 12, timpani(track, 38, 3.0), 0.9)
    track.add(b["drums"], END + 12, bass_drum(track), 1.0)

    v = {k: unit(x) for k, x in b.items()}
    v["brass"] = tape(v["brass"] / 2.0, 1.8) * 2.0  # the blare
    v["choir"] = spectral(v["choir"], lambda h: np.exp(-h / 3200.0))
    v["chant"] = spectral(v["chant"], lambda h: np.exp(-h / 2600.0))
    v["strings"] = spectral(v["strings"], lambda h: np.exp(-h / 2800.0))
    v["metal"] = spectral(v["metal"], lambda h: np.exp(-h / 9000.0))
    wet = reverb(track, 1.0 * v["choir"] + 0.8 * v["chant"] + 0.8 * v["horns"] + 0.8 * v["brass"] + 0.8 * v["high"]
                 + 0.5 * v["strings"] + 0.6 * v["drums"] + 0.5 * v["metal"])
    mix = (0.40 * v["choir"] + 0.36 * v["chant"] + 0.38 * v["drone"] + 0.30 * v["strings"] + 0.66 * v["drums"]
           + 0.20 * v["metal"] + 0.50 * v["horns"] + 0.52 * v["brass"] + 0.20 * v["high"] + 0.55 * wet)
    beats = np.arange(len(mix)) / (track.beat * RATE)
    shape = np.interp(beats, [INTRO, CALL - 0.01, CALL, FORGE, CLIMAX - 0.01, CLIMAX, END, TOTAL],
                      [0.55, 0.75, 0.9, 0.8, 0.95, 1.0, 1.0, 0.6])
    mix = warm(mix - np.mean(mix)) * shape
    mix *= 0.14 / np.sqrt(np.mean(mix * mix))
    mix = tape(mix, 1.8)
    print(f"Menu: peak {np.max(np.abs(mix)):.2f}, RMS {np.sqrt(np.mean(mix * mix)):.3f}")
    return {"Outpost_Menu": mix}


# ------------------------------------------------------------------------------------------------------------- the mission

MISSION = THEME_CHORDS * 3  # 24 bars


def mission_calm(track):
    hum, low, horn, drums = (track.buffer() for _ in range(4))
    for bar, chord in enumerate(MISSION):
        start = bar * 4
        root, voicing = CHORDS[chord]
        track.add(low, start, bass(track, root, 3.9, 0.8))
        track.add(low, start, bass(track, root + 7 + (12 if root < 36 else 0), 3.9, 0.3))
        track.add(hum, start, choir(track, [voicing[0] - 12, voicing[1] - 12, voicing[0]], 4, "oh", attack=2.0, release=1.6), 1.0)
        if bar % 4 == 0:
            track.add(drums, start, timpani(track, low_note(root)), 0.6)
    for beat, note, length in THEME[:10]:  # the theme's first phrase, far off on a horn, in bars 8-11
        track.add(horn, 32 + beat, brass(track, note - 12, length, 0.45, 0.7, sections=2), jitter=track.human())
    hum = spectral(hum, lambda h: np.exp(-h / 2200.0))
    wet = reverb(track, 0.9 * unit(hum) + 0.9 * unit(horn) + 0.4 * unit(drums))
    return 0.5 * unit(hum) + 0.45 * unit(low) + 0.32 * unit(horn) + 0.25 * unit(drums) + 0.5 * wet


def mission_tension(track):
    pulse, beat_, voices, high = (track.buffer() for _ in range(4))
    for bar, chord in enumerate(MISSION):
        start = bar * 4
        root, voicing = CHORDS[chord]
        string_ostinato(track, pulse, start, chord, 0.8, sixteenths=False)
        track.add(beat_, start, timpani(track, low_note(root), 1.2), 0.9)  # the heartbeat: lub-dub at the bar's start
        track.add(beat_, start + 0.5, timpani(track, low_note(root), 1.0), 0.5)
        chant(track, voices, start, chord, ((0, 0.9, 0.8), (2, 0.9, 0.55)), "oh")
        if bar % 4 == 0:
            track.add(high, start, choir(track, [voicing[2] + 12], 15.5, "ah", attack=3.0, release=1.5), 1.0)
    pulse = spectral(pulse, lambda h: np.exp(-h / 2200.0))
    voices = spectral(voices, lambda h: np.exp(-h / 2400.0))
    wet = reverb(track, 0.5 * unit(pulse) + 0.7 * unit(voices) + 0.8 * unit(high))
    return 0.6 * unit(pulse) + 0.45 * unit(beat_) + 0.32 * unit(voices) + 0.22 * unit(high) + 0.35 * wet


def mission_combat(track):
    kit, metal, horns, stabs = (track.buffer() for _ in range(4))
    for bar, chord in enumerate(MISSION):
        start = bar * 4
        root, voicing = CHORDS[chord]
        for beat, level in ((0, 1.0), (1, 0.5), (1.5, 0.6), (2, 0.9), (3, 0.55), (3.5, 0.7)):
            track.add(kit, start + beat, bass_drum(track), level, jitter=track.human(0.003))
        track.add(kit, start, timpani(track, low_note(root)), 0.9)
        for beat in (1, 3):
            track.add(kit, start + beat, snare(track, 0.7), 0.45, jitter=track.human(0.003))
        if bar % 8 == 7:  # a roll into each statement of the theme
            for i in range(8):
                track.add(kit, start + 2 + i * 0.25, snare(track, 1.4), 0.25 + 0.06 * i)
        if bar % 8 == 0:
            track.add(metal, start, crash(track), 0.9)
        for beat, level in ((0, 0.8), (2.5, 0.5)):
            track.add(metal, start + beat, anvil(track), level, jitter=track.human(0.003))
        if 8 <= bar < 16:  # the middle: trombone stabs instead of the tune
            for beat, length, level in ((0, 0.6, 1.0), (1.5, 0.4, 0.7), (2.5, 0.6, 0.85)):
                for note in (voicing[0] - 12, voicing[1] - 12, voicing[0]):
                    track.add(stabs, start + beat, brass(track, note, length, level, bright=1.3), jitter=track.human(0.004))
    theme_in_octaves(track, horns, 0, ((-12, 1.0, 1.1), (0, 0.8, 1.3)))
    theme_in_octaves(track, horns, 64, ((-24, 0.5, 0.8), (-12, 1.0, 1.2), (0, 0.85, 1.4)))
    horns = tape(unit(horns) / 2.0, 1.8) * 2.0
    kit = spectral(kit, lambda h: np.exp(-h / 10000.0))
    metal = spectral(metal, lambda h: np.exp(-h / 9000.0))
    wet = reverb(track, 0.8 * unit(horns) + 0.7 * unit(stabs) + 0.4 * unit(kit) + 0.4 * unit(metal), length=3.5, decay=1.8)
    return 0.62 * unit(kit) + 0.2 * unit(metal) + 0.5 * unit(horns) + 0.42 * unit(stabs) + 0.4 * wet


def mission():
    """The three layers, mixed as one piece and then split: one scale for all (the full piece at its level), each layer
    through the low-pass and the tape on its own (they are summed in the game)."""
    track = Track(len(MISSION) * 4, 1985)
    layers = {"Calm": mission_calm(track), "Tension": mission_tension(track), "Combat": mission_combat(track)}
    # Each layer's RMS alone: the fight's mix (MusicDirector: Calm at 0.6, Tension and Combat full) peaks under 0.9,
    # all three full under 1 (the drums and the timpani of the layers land together)
    levels = {"Calm": 0.09, "Tension": 0.0525, "Combat": 0.075}
    out = {}
    for name, layer in layers.items():
        layer = warm(layer - np.mean(layer))
        layer *= levels[name] / np.sqrt(np.mean(layer * layer))
        out[name] = tape(layer, 1.6)
    full = sum(out.values())
    print(f"Mission: each layer's peak {', '.join(f'{n} {np.max(np.abs(s)):.2f}' for n, s in out.items())}; "
          f"all three {np.max(np.abs(full)):.2f}, RMS {np.sqrt(np.mean(full * full)):.3f}; "
          f"the fight's mix {np.max(np.abs(full - 0.4 * out['Calm'])):.2f}")
    return {f"Outpost_{name}": signal for name, signal in out.items()}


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
