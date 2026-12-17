"""Generates the shooter's game sounds besides the weapons' (docs/games/Shooter_Plan.html, Phase 3.1: health, pickups and
the hazards; Phase 3.2: the objectives; Phase 4.1: the doors' locked rattle; Phase 4.2: the ladder), synthesized here, no recordings, with GenerateWeaponSounds.py's tools:

    Pickup_Health.wav           a health pack taken: the case's two plastic latches snapping open, a short rustle
    Pickup_Armor.wav            a vest taken: a velcro strap torn open and pressed shut, the buckle's click
    Pickup_Ammo.wav             an ammo box taken: the steel lid's clank and its ring, rounds and magazines rattling
    Electric_Spark_1.wav .. _3  a live wire sparking: a burst of sharp crackles with a buzzing zap under them
    Electric_Hum.wav            the electric floor's hum (looped by its AudioSource): the mains' 50 Hz and its harmonics,
                                a transformer's buzz, faint crackle; whole cycles, so the loop has no seam
    Player_Hurt.wav             the player hit: a body's dull thump and a short breathy grunt
    Player_Death.wav            the player dying: a longer grunt falling away, the body and its gear hitting the ground
    Objective_Complete.wav      Phase 3.2, an objective done: a radio's squelch, then two soft rising tones through the
                                radio's narrow band (a field radio's confirmation, not a fanfare)
    (Door_Open.wav and Door_Close.wav are recordings since 2026-12-07, not written here: Projects/Outpost/Licenses.md.
    door_open() and door_close() stay, the synthesized pair of Phase 4.1: write them by hand to hear them again.)
    Door_Locked.wav             a locked door tried: the handle pressed down twice, its latch knocking on the bolt, the
                                leaf rattling a little in the frame (nothing gives)
    Ladder_Step_1.wav .. _4     Phase 4.2, a hand and a foot moving up to their rungs (remade 2026-11-29 twice, the
                                user: "very bad", then no note "inside a tube", a simpler swoosh): the sleeves' and the
                                trousers' swoosh, a faint muffled tap where they land; nothing tuned
    Alarm_Siren.wav             Phase 5.3, the outpost's alarm (looped by its AudioSource); 5.4, the user's reference: a
                                facility's whoop, an octave up each second, a horn's harmonics softened, a hall's echoes;
                                whole cycles, no seam
    Radio_Call.wav              a guard calling the others on its radio: the key's click, the squelch, a short burst of
                                garbled speech through the radio's narrow band, the key let go
    Radio_Alarm.wav             a guard raising the alarm on its radio: the call, longer and hurried, three sharp beeps
    Generator_Hum.wav           Phase 7.2.2, the base's generator running (looped by its AudioSource): a diesel's
                                firing pulses at 1500 rpm, the alternator's hum and whine, the room's rattle; whole
                                cycles in its 2 s, no seam
    Power_Down.wav              the generator sabotaged: the breaker's heavy clack, a relay dropping out, the engine and
                                the alternator running down (falling pitch, fading), a last shudder as it stops
    Card_Accept.wav             Phase 7.2.4, the keycard on the server room's reader: two short rising beeps from its
                                little speaker, the door's lock bolt drawn back by its solenoid (a firm clack)
    Card_Denied.wav             the reader tried without the card: a low double buzz from its speaker
    Wind_Loop.wav               Phase 8.2, the wind over the base (looped by Ambience.cs): a soft rush with slow gusts,
                                a faint whistle in the strongest; shaped on the ring, no seam
    Bird_1.wav .. _4            Phase 8.2, small birds in the valley: a two-note whistle, a trill, a warble, a chip-chip
    Explosion.wav               Phase 10.2, a demolition charge going off, heard from a distance (the night's getaway):
                                a dull crack (the air took its highs), a deep boom falling in pitch, the rumble rolling
                                on, its echoes off the valley's cliffs, debris coming down
    Crickets_Loop.wav           Phase 10.2, the night (looped by Ambience.cs by night): seven field crickets in the
                                grass, each its own pitch and pace, a tree cricket's faint trill; no seam
    Owl_1.wav, Owl_2.wav        an owl far off in the woods: a long hoot and a quavering one; two low hoots
    Far_Hum.wav                 the base's power across the yard by night (until the breaker is cut): the generator's
                                beat and the floodlights' mains buzz far off, only their lows; whole cycles, no seam
    Glass_Break.wav             Phase 11.1, a floodlight's head shot out: the bulb's pop, an electric fizz, the lens's
                                glass breaking, its shards landing below a moment later

Usage: python GenerateGameSounds.py [output folder]   (needs numpy; the default is the shooter project's Assets/Audio)

Mono, 16-bit, 44.1 kHz. The same on every run (each sound has its own seed).
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from GenerateWeaponSounds import (RATE, biquad, click, decay, fade_out, mix, noise, normalize, samples, save,  # noqa: E402
                                  saturate, scrape, t_of)


def snap(rng, freq, seconds=0.02):
    """A plastic snap: a click lower and drier than metal's, with a tick of noise ahead of it"""
    tick = biquad(noise(rng, 0.004), "high", 3000.0) * decay(samples(0.004), 0.001)
    body = click(rng, freq, seconds, 2.5)
    return mix(seconds + 0.004, (0.0, tick, 0.4), (0.002, body, 1.0))


def rustle(rng, seconds, low=300.0, high=3500.0):
    """Cloth or a bag moving: band-limited noise, swelling and fading, with a slow uneven grain"""
    n = samples(seconds)
    shape = np.sin(np.linspace(0.0, math.pi, n)) ** 1.5
    grain = 0.6 + 0.4 * biquad(rng.standard_normal(n), "low", 25.0) * 8.0
    return biquad(biquad(noise(rng, seconds), "high", low), "low", high) * shape * np.clip(grain, 0.2, 1.4)


def pickup_health():
    rng = np.random.default_rng(600)
    out = mix(0.45,
              (0.0, snap(rng, 1900.0), 1.0),
              (0.09, snap(rng, 1700.0), 0.9),
              (0.12, rustle(rng, 0.25, 500.0, 4000.0), 0.35))
    return fade_out(normalize(out, 0.55), 0.03)


def velcro(rng, seconds):
    """Hooks tearing from loops: a dense run of tiny crackles, rough, bright"""
    n = samples(seconds)
    crackles = (rng.random(n) < 0.06).astype(float) * rng.standard_normal(n) * 3.0
    hiss = noise(rng, seconds) * 0.5
    body = biquad(biquad(crackles + hiss, "high", 900.0), "low", 7000.0)
    shape = np.minimum(1.0, np.linspace(0.0, 1.0, n) * 8.0) * np.linspace(1.0, 0.6, n)
    return body * shape


def pickup_armor():
    rng = np.random.default_rng(610)
    press = biquad(noise(rng, 0.06), "low", 1200.0) * decay(samples(0.06), 0.02)
    out = mix(0.6,
              (0.0, velcro(rng, 0.22), 1.0),
              (0.18, rustle(rng, 0.2, 200.0, 2500.0), 0.5),
              (0.36, press, 0.6),
              (0.44, click(rng, 2600.0, 0.012, 5.0), 0.8))
    return fade_out(normalize(out, 0.55), 0.03)


def clank(rng, base, seconds=0.35):
    """A steel box's lid: a knock and its ring (a few partials not in tune, each dying at its own rate)"""
    t = t_of(seconds)
    ring = np.zeros(len(t))
    for ratio, gain, tau in ((1.0, 1.0, 0.09), (2.31, 0.6, 0.06), (3.87, 0.35, 0.04), (5.4, 0.2, 0.025)):
        ring += gain * np.sin(2 * np.pi * base * ratio * t + rng.random() * 6.0) * np.exp(-t / tau)
    knock = biquad(noise(rng, 0.02), "low", 1500.0) * decay(samples(0.02), 0.005)
    return mix(seconds, (0.0, knock, 1.0), (0.0, ring, 0.35))


def pickup_ammo():
    rng = np.random.default_rng(620)
    rattle = [(0.08 + 0.035 * k + 0.01 * rng.random(), click(rng, 2800.0 + 450.0 * rng.random(), 0.01, 6.0), 0.55 - 0.06 * k)
              for k in range(6)]
    out = mix(0.55, (0.0, clank(rng, 520.0), 1.0), *rattle, (0.3, clank(rng, 610.0, 0.2), 0.45))
    return fade_out(normalize(saturate(out, 1.3), 0.55), 0.03)


def electric_spark(variant):
    rng = np.random.default_rng(700 + variant)
    length = 0.28 + 0.06 * variant
    n = samples(length)
    out = np.zeros(n)
    # Sharp crackles, thick at the start and thinning
    count = 14 + 4 * variant
    for k in range(count):
        at = (rng.random() ** 1.8) * (length - 0.02)
        size = 0.0015 + 0.004 * rng.random()
        pop = noise(rng, size) * decay(samples(size), size / 3.0, attack=0.0001)
        i = int(at * RATE)
        out[i:i + len(pop)] += pop * (0.4 + rng.random()) * (1.0 - 0.6 * at / length)
    out = biquad(out, "high", 1200.0)
    # The zap under them: the mains' harmonics buzzing, hard-clipped, dying out
    t = t_of(length)
    zap = np.sign(np.sin(2 * np.pi * 100.0 * t)) * 0.5 + np.sin(2 * np.pi * 300.0 * t) * 0.5
    zap = biquad(zap, "band", 1800.0 + 400.0 * variant, 1.2) * np.exp(-t / (0.05 + 0.02 * variant))
    hiss = biquad(noise(rng, length), "high", 4000.0) * np.exp(-t / 0.06)
    out = out + zap * 0.6 + hiss * 0.25
    return fade_out(normalize(saturate(out, 2.0), 0.7), 0.02)


def electric_hum():
    rng = np.random.default_rng(710)
    length = 2.0  # whole cycles of 50 Hz and the slow wobble: the loop has no seam
    t = t_of(length)
    hum = (0.5 * np.sin(2 * np.pi * 50.0 * t) + 1.0 * np.sin(2 * np.pi * 100.0 * t) + 0.45 * np.sin(2 * np.pi * 200.0 * t)
           + 0.25 * np.sin(2 * np.pi * 300.0 * t) + 0.12 * np.sin(2 * np.pi * 400.0 * t))
    buzz = np.clip(np.sin(2 * np.pi * 100.0 * t) * 3.0, -1.0, 1.0)  # the transformer's laminations
    buzz = buzz - np.mean(buzz)
    wobble = 1.0 + 0.15 * np.sin(2 * np.pi * 1.5 * t)  # 3 wobbles in the 2 s
    # Faint crackle (a loop of noise: its end meets its start as any noise does)
    crackle = (rng.random(len(t)) < 0.002).astype(float) * rng.standard_normal(len(t))
    crackle = np.convolve(crackle, np.exp(-np.arange(40) / 8.0), mode="same")
    out = (hum * 0.6 + buzz * 0.18) * wobble + crackle * 0.15
    # (no fade: it loops; the peak kept low, the AudioSource sets the level)
    return normalize(out, 0.5)


def grunt(rng, seconds, pitch_from, pitch_to, breath=0.5):
    """A short voiced grunt: a pulse train gliding down in pitch through the "uh" vowel's formants, with breath on it"""
    t = t_of(seconds)
    f0 = pitch_from + (pitch_to - pitch_from) * (t / seconds) ** 0.7
    f0 = f0 * (1.0 + 0.02 * np.sin(2 * np.pi * 7.0 * t))  # a little unsteady
    phase = np.cumsum(f0) / RATE
    pulses = (phase % 1.0) * 2.0 - 1.0  # a sawtooth: rich in harmonics, as a glottis's pulses
    voiced = np.zeros(len(t))
    for f, q, g in ((640.0, 5.0, 1.0), (1150.0, 6.0, 0.6), (2450.0, 8.0, 0.25)):
        voiced += biquad(pulses, "band", f, q) * g
    air = biquad(biquad(noise(rng, seconds), "band", 1200.0, 0.9), "high", 400.0)
    env = np.minimum(1.0, t / 0.015) * np.exp(-np.maximum(0.0, t - 0.03) / (seconds * 0.35))
    return (voiced * (1.0 - breath) + air * breath * 0.6) * env


def thump(rng, seconds=0.12, freq=70.0):
    """A body hit: a low knock falling in pitch, a muffled slap"""
    t = t_of(seconds)
    f = freq + 50.0 * np.exp(-t / 0.015)
    body = np.sin(2 * np.pi * np.cumsum(f) / RATE) * decay(len(t), 0.035, attack=0.001)
    slap = biquad(noise(rng, 0.03), "low", 800.0) * decay(samples(0.03), 0.008)
    return mix(seconds, (0.0, body, 1.0), (0.0, slap, 0.6))


def player_hurt():
    rng = np.random.default_rng(800)
    out = mix(0.35, (0.0, thump(rng), 0.9), (0.02, grunt(rng, 0.22, 150.0, 115.0, breath=0.45), 0.8))
    return fade_out(normalize(saturate(out, 1.3), 0.7), 0.03)


def player_death():
    rng = np.random.default_rng(810)
    gear = [(0.62 + 0.03 * k + 0.01 * rng.random(), click(rng, 2200.0 + 600.0 * rng.random(), 0.012, 5.0), 0.35)
            for k in range(4)]
    out = mix(1.2,
              (0.0, thump(rng), 0.8),
              (0.02, grunt(rng, 0.55, 140.0, 85.0, breath=0.5), 0.9),
              (0.55, thump(rng, 0.2, 55.0), 1.0),          # the body on the ground
              (0.6, rustle(rng, 0.3, 150.0, 2000.0), 0.4),
              (0.78, thump(rng, 0.15, 65.0), 0.5),         # an arm, the head
              *gear)
    return fade_out(normalize(saturate(out, 1.3), 0.75), 0.05)


def radio_tone(freq, seconds):
    """A soft tone: a sine with a little of its third (a hollow, square-ish edge), a quick swell and a smooth fade"""
    t = t_of(seconds)
    tone = np.sin(2.0 * math.pi * freq * t) + 0.18 * np.sin(2.0 * math.pi * 3.0 * freq * t)
    n = len(t)
    attack = min(n, samples(0.012))
    shape = np.ones(n)
    shape[:attack] = np.linspace(0.0, 1.0, attack)
    shape *= np.exp(-t / (seconds * 0.6))
    return tone * shape


def objective_complete():
    rng = np.random.default_rng(900)
    squelch = biquad(biquad(noise(rng, 0.07), "high", 500.0), "low", 3200.0) * decay(samples(0.07), 0.02)
    out = mix(0.75,
              (0.0, click(rng, 1800.0, 0.01, 3.0), 0.5),     # the key
              (0.005, squelch, 0.35),
              (0.09, radio_tone(784.0, 0.22), 0.8),           # G5
              (0.27, radio_tone(1175.0, 0.42), 0.8),          # D6, a fifth up
              (0.68, click(rng, 1500.0, 0.01, 3.0), 0.3))     # the key let go
    # The radio's narrow band and a little grit
    out = biquad(biquad(out, "high", 350.0), "low", 3800.0)
    out += biquad(noise(rng, 0.75), "band", 2500.0, 0.8) * 0.012
    return fade_out(normalize(saturate(out, 1.4), 0.6), 0.02)


def latch(rng, seconds=0.05):
    """A door's latch: a steel tongue sliding against its spring, a dry metal tick at each end"""
    slide = biquad(biquad(noise(rng, seconds), "band", 3200.0, 1.5), "high", 1500.0) * np.sin(np.linspace(0.0, math.pi, samples(seconds)))
    return mix(seconds + 0.02, (0.0, click(rng, 3400.0, 0.008, 6.0), 0.6), (0.004, slide, 0.25),
               (seconds, click(rng, 2900.0, 0.01, 6.0), 0.8))


def creak(rng, seconds, pitch_from, pitch_to):
    """A hinge's creak: stick-slip, a train of tiny pulses whose rate wanders, through a wooden body's resonances"""
    t = t_of(seconds)
    rate = pitch_from + (pitch_to - pitch_from) * (t / seconds) + 12.0 * biquad(rng.standard_normal(len(t)), "low", 18.0) * 6.0
    phase = np.cumsum(np.maximum(rate, 40.0)) / RATE
    pulses = np.maximum(0.0, np.sin(2 * np.pi * phase)) ** 8
    body = np.zeros(len(t))
    for f, q, g in ((900.0, 6.0, 1.0), (1650.0, 7.0, 0.7), (2600.0, 8.0, 0.35)):
        body += biquad(pulses, "band", f, q) * g
    return body * np.sin(np.linspace(0.0, math.pi, len(t))) ** 0.8


def swish(rng, seconds):
    """A leaf pushing the air: soft low noise, swelling and fading"""
    return biquad(biquad(noise(rng, seconds), "low", 600.0), "high", 80.0) * np.sin(np.linspace(0.0, math.pi, samples(seconds))) ** 2


def door_thud(rng, seconds=0.3):
    """A wooden leaf hitting its frame: a hollow low knock (the panel's modes ringing briefly) and a slap"""
    t = t_of(seconds)
    ring = np.zeros(len(t))
    for freq, gain, tau in ((95.0, 1.0, 0.07), (180.0, 0.7, 0.05), (310.0, 0.4, 0.035), (520.0, 0.25, 0.02)):
        ring += gain * np.sin(2 * np.pi * freq * t + rng.random() * 6.0) * np.exp(-t / tau)
    slap = biquad(noise(rng, 0.03), "low", 1800.0) * decay(samples(0.03), 0.006)
    return mix(seconds, (0.0, ring, 1.0), (0.0, slap, 0.7))


def modes(rng, seconds, partials, strike):
    """A struck solid's ringing: partials (frequency, gain, decay seconds), each its own phase; strike: the excitation's
    samples (convolved: a soft strike rings the low partials, a hard one the high)"""
    t = t_of(seconds)
    ring = np.zeros(len(t))
    for freq, gain, tau in partials:
        ring += gain * np.sin(2 * np.pi * freq * t + rng.random() * 6.28) * np.exp(-t / tau)
    return np.convolve(ring, strike)[:len(t)]


def soft_strike(rng, contact):
    """A soft body meeting a hard one (a rubber sole, a fingertip): a half-sine pulse of the contact's length (its spectrum
    falls off above about 1 / contact), a little noise on it"""
    n = max(2, samples(contact))
    pulse = np.sin(np.linspace(0.0, math.pi, n)) * (1.0 + 0.15 * rng.standard_normal(n))
    return pulse / n


def lever(rng, up):
    """A door's lever handle turned (or springing back: up): the lever's rattle in its rose, its spring's short ring, the
    spindle's tick at the end of its turn"""
    seconds = 0.09
    rattle = biquad(biquad(noise(rng, seconds), "band", 1800.0 if up else 1400.0, 1.2), "high", 600.0)
    rattle *= np.sin(np.linspace(0.0, math.pi, samples(seconds))) ** 2 * (0.5 + 0.5 * np.abs(biquad(noise(rng, seconds), "low", 120.0)) * 6.0)
    spring = modes(rng, 0.12, ((2350.0, 1.0, 0.025), (3900.0, 0.5, 0.015)), soft_strike(rng, 0.0008))
    tick = click(rng, 2600.0 if up else 3000.0, 0.008, 3.0)
    return mix(0.16, (0.0, rattle, 0.25), (seconds - 0.01, tick, 0.7), (seconds - 0.01, spring, 0.35))


def leaf_unseat(rng):
    """The leaf leaving its frame's stop: a small, soft wooden knock and the faint rub of the stop's edge"""
    knock = modes(rng, 0.12, ((140.0, 1.0, 0.03), (260.0, 0.6, 0.022), (430.0, 0.3, 0.015)), soft_strike(rng, 0.004))
    rub = biquad(biquad(noise(rng, 0.06), "band", 900.0, 0.8), "low", 2500.0) * np.sin(np.linspace(0.0, math.pi, samples(0.06)))
    return mix(0.14, (0.0, knock, 1.0), (0.01, rub, 0.08))


def hinge_creak(rng, seconds, rate_from, rate_to):
    """A hinge's creak: stick-slip, a train of grabs at uneven intervals (each interval jittered, the rate sliding and
    wavering as the leaf swings), every grab ringing the hinge's pin and the leaf's panel (a few narrow resonances), loud
    and soft by the friction's roughness; it starts and ends softly"""
    n = samples(seconds)
    out = np.zeros(n)
    impulse_ring = modes(rng, 0.02, ((1150.0, 1.0, 0.004), (2300.0, 0.55, 0.003), (3400.0, 0.3, 0.002)), np.array([1.0]))
    panel = modes(rng, 0.03, ((480.0, 1.0, 0.008), (760.0, 0.6, 0.006)), np.array([1.0]))
    t = 0.0
    wobble = rng.random() * 6.28
    while t < seconds:
        u = t / seconds
        rate = rate_from + (rate_to - rate_from) * u + 35.0 * math.sin(2 * math.pi * 3.1 * t + wobble)
        i = int(t * RATE)
        envelope = math.sin(math.pi * min(1.0, u)) ** 0.6
        grab = envelope * (0.55 + 0.45 * rng.random())
        for ring, gain in ((impulse_ring, 1.0), (panel, 0.5)):
            m = min(len(ring), n - i)
            out[i:i + m] += ring[:m] * grab * gain
        t += (1.0 / max(rate, 60.0)) * (0.75 + 0.5 * rng.random())
    return biquad(out, "high", 300.0)


def latch_clack(rng, bright):
    """A latch bolt reaching the end of its travel in the mortise: two hard ticks a few milliseconds apart (the bolt, then
    its spring's follower), each ringing the steel's partials and the leaf's wood around the lock (lower, damped);
    bright: the bolt snapping into the strike plate (higher, harder) rather than drawn back"""
    hit = soft_strike(rng, 0.0004 if bright else 0.0007)
    steel = ((2100.0, 1.0, 0.018), (3450.0, 0.7, 0.012), (5200.0, 0.4, 0.008)) if bright else \
            ((1650.0, 1.0, 0.016), (2750.0, 0.6, 0.011), (4300.0, 0.3, 0.007))
    wood = ((230.0, 1.0, 0.03), (410.0, 0.7, 0.022), (690.0, 0.4, 0.015))
    parts = []
    for k, (at, gain) in enumerate(((0.0, 1.0), (0.007 + 0.003 * rng.random(), 0.55))):
        ring = normalize(modes(rng, 0.08, steel, hit), 1.0)
        body = normalize(modes(rng, 0.1, wood, soft_strike(rng, 0.002)), 1.0)
        snap = biquad(noise(rng, 0.004), "high", 2500.0) * decay(samples(0.004), 0.0008)
        parts += [(at, ring, 0.8 * gain), (at, body, 0.5 * gain), (at, normalize(snap, 1.0), 0.35 * gain)]
    return mix(0.12, *parts)


def door_open():
    rng = np.random.default_rng(1002)
    unit = lambda x: normalize(x, 1.0)
    out = mix(0.9,
              (0.0, unit(lever(rng, up=False)), 0.35),        # the lever down
              (0.05, unit(latch_clack(rng, bright=False)), 1.0),  # the bolt drawn back: the firm clack
              (0.11, unit(leaf_unseat(rng)), 0.4),            # the leaf off its stop
              (0.12, unit(swish(rng, 0.6)), 0.3),             # the leaf's air
              (0.42, unit(lever(rng, up=True)), 0.25))        # the lever let go
    return fade_out(biquad(normalize(out, 0.6), "high", 60.0), 0.06)


def door_close():
    rng = np.random.default_rng(1011)
    unit = lambda x: normalize(x, 1.0)
    # The leaf against its stop: its low modes struck hard (a solid core leaf), a short slap of the edge
    thud = modes(rng, 0.25, ((88.0, 1.0, 0.06), (150.0, 0.8, 0.045), (240.0, 0.55, 0.03), (390.0, 0.3, 0.02)),
                 soft_strike(rng, 0.003))
    slap = biquad(biquad(noise(rng, 0.02), "low", 2500.0), "high", 200.0) * decay(samples(0.02), 0.004)
    rattle = biquad(biquad(noise(rng, 0.08), "band", 1400.0, 1.0), "high", 500.0) * decay(samples(0.08), 0.02)
    out = mix(0.75,
              (0.0, unit(swish(rng, 0.3)), 0.3),
              (0.24, unit(thud), 1.0),
              (0.24, unit(slap), 0.35),
              (0.247, unit(latch_clack(rng, bright=True)), 0.75),  # the bolt snapping into the strike
              (0.27, unit(rattle), 0.06))                         # the frame and the bolt settling
    return fade_out(biquad(normalize(saturate(out, 1.2), 0.65), "high", 45.0), 0.05)


def door_open_creaky():
    """(The first remake's door: the lever, the latch, a hinge's uneven creak. Kept for a door that should creak)"""
    rng = np.random.default_rng(1001)
    out = mix(0.95,
              (0.0, lever(rng, up=False), 0.8),               # the lever down
              (0.06, latch(rng, 0.04), 0.55),                # the latch drawn back
              (0.13, leaf_unseat(rng), 0.7),                 # the leaf off its stop
              (0.18, hinge_creak(rng, 0.32, 210.0, 150.0), 0.09),  # (faint: louder, the creak was all of it)
              (0.16, swish(rng, 0.6), 0.55),                 # the leaf's air
              (0.5, lever(rng, up=True), 0.45))              # the lever let go: its spring brings it up
    return fade_out(normalize(out, 0.55), 0.06)


def door_locked():
    rng = np.random.default_rng(1020)
    parts = []
    for k, at in enumerate((0.0, 0.32)):
        parts.append((at, click(rng, 2300.0 + 200.0 * k, 0.012, 5.0), 0.7))     # the handle down
        parts.append((at + 0.05, door_thud(rng, 0.12), 0.35))                   # the latch on the bolt, the leaf a little
        parts.append((at + 0.055, click(rng, 1900.0, 0.015, 4.0), 0.6))
        parts.append((at + 0.16, click(rng, 2600.0, 0.01, 6.0), 0.35))          # the handle back up
    out = mix(0.6, *parts)
    return fade_out(normalize(saturate(out, 1.2), 0.6), 0.04)


def ladder_step(variant):
    """A hand and a foot moving up to their rungs (the user, 2026-11-29: no note "inside a tube", a simpler swoosh): the
    sleeve's and the trouser leg's swoosh through the air as the limbs move (noise, its brightness swelling with the
    move's speed and falling again), a faint muffled tap where they land; nothing tuned"""
    rng = np.random.default_rng(4400 + variant)
    seconds = 0.22 + 0.02 * variant
    n = samples(seconds)
    u = np.linspace(0.0, 1.0, n)
    # The swoosh: two bands of noise (the cloth's rustle, the air), crossfaded from dark to brighter and back with the
    # move's speed (a minimum-jerk move: fastest in its middle)
    speed = (u * (1.0 - u)) ** 2 * 16.0
    dark = biquad(biquad(noise(rng, seconds), "low", 900.0), "high", 150.0)
    bright = biquad(biquad(noise(rng, seconds), "band", 1300.0 + 150.0 * variant, 0.7), "low", 4000.0)
    swoosh = (dark * (1.0 - 0.5 * speed) + bright * 0.35 * speed) * speed
    # The landing: a soft unpitched tap (low-passed noise, a few milliseconds) at the move's end
    tap = biquad(biquad(noise(rng, 0.03), "low", 500.0), "high", 90.0) * decay(samples(0.03), 0.006, attack=0.002)
    unit = lambda x: normalize(x, 1.0)
    out = mix(seconds + 0.05, (0.0, unit(swoosh), 1.0), (seconds * 0.9, unit(tap), 0.25))
    return fade_out(normalize(out, 0.45), 0.04)


def lift_motor():
    """A lift's motor while it moves (loops: whole cycles in its 2 s): the electric motor's low drone, the gears' mesh
    above it, a little rumble of the platform in its guides"""
    rng = np.random.default_rng(910)
    length = 2.0
    t = t_of(length)
    drone = 0.8 * np.sin(2 * np.pi * 47.0 * t) + 0.5 * np.sin(2 * np.pi * 94.0 * t) + 0.2 * np.sin(2 * np.pi * 141.0 * t)
    mesh = 0.25 * np.sin(2 * np.pi * 282.0 * t) * (1.0 + 0.3 * np.sin(2 * np.pi * 7.0 * t))
    rumble = biquad(biquad(noise(rng, length), "low", 220.0), "high", 40.0)
    rumble = rumble / (np.max(np.abs(rumble)) + 1e-9)
    out = drone * 0.5 + mesh * 0.4 + rumble * 0.35
    return normalize(out, 0.5)


def lift_clunk(rng, seconds, bright):
    """The lift's brake: released (bright: a relay's click before it) or set at a stop, a heavy steel clunk"""
    thud = modes(rng, seconds, ((70.0, 1.0, 0.08), (130.0, 0.7, 0.05), (210.0, 0.4, 0.03)), soft_strike(rng, 0.004))
    clank = modes(rng, seconds, ((620.0, 1.0, 0.04), (1180.0, 0.5, 0.025), (1900.0, 0.25, 0.015)), soft_strike(rng, 0.0015))
    unit = lambda x: normalize(x, 1.0)
    parts = [(0.03, unit(thud), 1.0), (0.03, unit(clank), 0.45)]
    if bright:
        click = biquad(noise(rng, 0.01), "high", 3000.0) * decay(samples(0.01), 0.002)
        parts.insert(0, (0.0, unit(click), 0.3))
    return fade_out(biquad(normalize(mix(seconds, *parts), 0.6), "high", 35.0), 0.05)


def alarm_siren():
    """A facility's alarm (the user's reference, 2026-12-02: mixkit's "facility alarm"), its whoop: each second the pitch
    rises an octave, 390 to 780 Hz, and drops back; a horn's harmonics (the second as strong as the first), a low-pass
    softening the top (not too loud: it sounds a long time), a hall's echoes. Loops: 4 whoops in its 4 s, each one whole
    periods; the echoes filtered over two passes, the second kept (the loop's start hears its end)"""
    rng = np.random.default_rng(920)
    whoop, count = 1.0, 4
    length = whoop * count
    t = t_of(length)
    u = np.mod(t, whoop) / whoop                                # (0 -> 1 in each whoop)
    freq = 390.0 * 2.0 ** u
    phase = 2.0 * math.pi * np.cumsum(freq) / RATE
    phase *= round(phase[-1] / (2.0 * math.pi)) * 2.0 * math.pi / phase[-1]  # (whole periods: the loop has no seam)
    horn = sum(np.sin(k * phase) * g for k, g in ((1, 1.0), (2, 0.8), (3, 0.5), (4, 0.35), (5, 0.18), (6, 0.1)))
    # Each whoop's start and end eased (8 ms): the drop back down without a click
    edge = np.clip(np.minimum(u, 1.0 - u) * whoop / 0.008, 0.0, 1.0)
    horn *= 0.35 + 0.65 * edge
    n = len(horn)
    looped = lambda x: x[n:]
    horn = looped(biquad(biquad(np.tile(horn, 2), "high", 250.0), "low", 3200.0))
    out = saturate(normalize(horn, 1.0), 1.3)
    hall = sum(np.roll(out, samples(d)) * g for d, g in ((0.083, 0.35), (0.161, 0.25), (0.277, 0.16), (0.43, 0.09)))
    hall = looped(biquad(np.tile(hall, 2), "low", 1800.0))
    hiss = looped(biquad(np.tile(noise(rng, length), 2), "band", 1500.0, 0.7))
    return normalize(out + hall + 0.008 * hiss, 0.45)


def garble(rng, seconds, hurried):
    """Speech through a radio, words not made out: noise in a voice's formant bands, its loudness in syllables"""
    t = t_of(seconds)
    rate = 7.5 if hurried else 5.5
    syllables = np.clip(np.sin(2.0 * math.pi * rate * t + 1.3 * np.sin(2.0 * math.pi * 1.7 * t)), 0.0, 1.0) ** 0.7
    voice = sum(biquad(noise(rng, seconds), "band", f, 4.0) * g for f, g in ((650.0, 1.0), (1150.0, 0.7), (2400.0, 0.35)))
    buzz = np.sign(np.sin(2.0 * math.pi * 135.0 * t)) * 0.25    # (a voice's pitch, under the noise)
    return (voice + biquad(buzz, "band", 900.0, 1.5)) * syllables


def radio_call(alarm):
    rng = np.random.default_rng(930 if alarm else 931)
    seconds = 1.4 if alarm else 0.75
    squelch = biquad(biquad(noise(rng, 0.07), "high", 500.0), "low", 3200.0) * decay(samples(0.07), 0.02)
    voice = garble(rng, seconds - 0.25, alarm)
    parts = [(0.0, click(rng, 1800.0, 0.01, 3.0), 0.5), (0.005, squelch, 0.35), (0.09, normalize(voice, 1.0), 0.7)]
    if alarm:
        parts += [(seconds - 0.05 + 0.12 * i, radio_tone(1250.0, 0.08), 0.8) for i in range(3)]
        seconds += 0.4
    parts.append((seconds - 0.03, click(rng, 1500.0, 0.01, 3.0), 0.3))
    out = mix(seconds + 0.05, *parts)
    out = biquad(biquad(out, "high", 350.0), "low", 3600.0)
    out += biquad(noise(rng, seconds + 0.05), "band", 2500.0, 0.8) * 0.015
    return fade_out(normalize(saturate(out, 1.6), 0.6), 0.02)


def periodic_rumble(rng, length, low, high, step):
    """Noise that loops: sines every step Hz (whole cycles in length) from low to high, random phases, falling 1/f"""
    t = t_of(length)
    out = np.zeros(len(t))
    for f in np.arange(low, high, step):
        out += np.sin(2 * np.pi * f * t + rng.uniform(0.0, 2 * np.pi)) / f
    return out / (np.max(np.abs(out)) + 1e-9)


def generator_hum():
    rng = np.random.default_rng(940)
    length = 2.0
    t = t_of(length)
    # The diesel: 4 cylinders at 1500 rpm, a firing pulse 50 times a second, uneven a little, under the crank's 25 Hz
    firing = np.zeros(len(t))
    for k, (f, a) in enumerate(((25.0, 0.7), (50.0, 1.0), (75.0, 0.35), (100.0, 0.5), (150.0, 0.25), (200.0, 0.15))):
        firing += a * np.sin(2 * np.pi * f * t + 0.7 * k)
    firing = np.tanh(firing * 1.4)  # (the pulses' hard edges)
    # The alternator: the mains' 50 Hz and its harmonics, a faint whine of its fan
    hum = 0.5 * np.sin(2 * np.pi * 100.0 * t) + 0.25 * np.sin(2 * np.pi * 150.0 * t) + 0.12 * np.sin(2 * np.pi * 300.0 * t)
    whine = 0.05 * np.sin(2 * np.pi * 1250.0 * t)
    rattle = periodic_rumble(rng, length, 40.0, 900.0, 0.5)
    sway = 1.0 + 0.06 * np.sin(2 * np.pi * 0.5 * t)  # (one slow swell in the 2 s)
    out = (firing * 0.55 + hum * 0.35 + whine + rattle * 0.3) * sway
    return normalize(out, 0.5)


def power_down():
    rng = np.random.default_rng(941)
    length = 3.4
    t = t_of(length)
    # The engine running down: its frequencies glide from full speed to nothing over 2.6 s, fading as they go
    spin = np.clip(1.0 - t / 2.6, 0.0, 1.0) ** 1.6
    phase = 2 * np.pi * np.cumsum(spin) / RATE
    engine = np.zeros(len(t))
    for k, (f, a) in enumerate(((25.0, 0.7), (50.0, 1.0), (75.0, 0.35), (100.0, 0.5), (150.0, 0.25))):
        engine += a * np.sin(f * phase + 0.7 * k)
    engine = np.tanh(engine * 1.4) * spin ** 0.5
    hum = (0.5 * np.sin(100.0 * phase) + 0.25 * np.sin(150.0 * phase)) * np.clip(1.0 - t / 0.5, 0.0, 1.0)  # (the load gone first)
    rattle = biquad(biquad(noise(rng, length), "low", 900.0), "high", 40.0)
    rattle = rattle / (np.max(np.abs(rattle)) + 1e-9) * spin
    # The breaker: a heavy clack (a big contact thrown), its ring; a relay dropping out after it; the last shudder
    clack = lift_clunk(rng, 0.45, True)
    relay = click(rng, 2400.0, 0.02, 3.0)
    shudder = modes(rng, 0.5, ((32.0, 1.0, 0.12), (61.0, 0.6, 0.08)), soft_strike(rng, 0.02))
    unit = lambda x: normalize(x, 1.0)
    out = mix(length, (0.0, engine * 0.5 + hum * 0.3 + rattle * 0.25, 1.0), (0.0, unit(clack), 0.9),
              (0.18, unit(relay), 0.35), (2.45, unit(shudder), 0.5))
    return fade_out(normalize(out, 0.7), 0.3)


def beep(freq, seconds):
    """A small speaker's beep: a square-ish tone (a sine and its odd harmonics), a hard start and a quick stop"""
    t = t_of(seconds)
    tone = sum(np.sin(2.0 * math.pi * freq * k * t) / k for k in (1, 3, 5))
    shape = np.ones(len(t))
    edge = min(len(t), samples(0.003))
    shape[:edge] = np.linspace(0.0, 1.0, edge)
    shape[len(t) - edge:] = np.linspace(1.0, 0.0, edge)
    return tone * shape


def card_accept():
    rng = np.random.default_rng(960)
    solenoid = mix(0.25, (0.0, click(rng, 1700.0, 0.015, 4.0), 0.8), (0.004, door_thud(rng, 0.15), 0.5),
                   (0.006, click(rng, 2600.0, 0.012, 6.0), 0.5))
    out = mix(0.6, (0.0, beep(1600.0, 0.07), 0.45), (0.1, beep(2400.0, 0.1), 0.45), (0.24, normalize(solenoid, 1.0), 0.9))
    # The speaker's tinny band
    out = biquad(biquad(out, "high", 400.0), "low", 6000.0)
    return fade_out(normalize(out, 0.6), 0.03)


def card_denied():
    out = mix(0.45, (0.0, beep(220.0, 0.14), 1.0), (0.2, beep(220.0, 0.2), 1.0))
    out = biquad(biquad(out, "high", 300.0), "low", 4000.0)
    return fade_out(normalize(saturate(out, 1.5), 0.55), 0.02)


def ring_band(rng, n, low, high):
    """Noise filtered on the ring (its spectrum shaped, so it loops without a seam): between low and high Hz, soft edges"""
    spectrum = np.fft.rfft(rng.standard_normal(n))
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    spectrum *= (f / low) ** 2 / (1.0 + (f / low) ** 2) / (1.0 + (f / high) ** 2)
    out = np.fft.irfft(spectrum, n)
    return out / np.max(np.abs(out))


def wind_loop():
    """Phase 8.2, the wind over the base (looped by Ambience.cs): a soft rush, gusts rising and falling (slow waves with
    whole cycles in the loop: no seam), a faint whistle in the strongest gusts"""
    # (the user, 2026-12-11, of the first one: "what is the swoosh sound?": a low rush whose gusts came every 1.5 s. Now
    # airier, the gusts slow and shallow: the quickest every 6 s, the deepest every 15 s)
    rng = np.random.default_rng(970)
    seconds = 30.0
    n = samples(seconds)
    t = np.arange(n) / RATE
    # (the user, 2026-12-16: "the rustling noise is too loud": the hiss above 1 kHz taken down, the rush lower; quieter in
    # Ambience.cs too)
    air = 0.6 * ring_band(rng, n, 150.0, 900.0) + 0.4 * ring_band(rng, n, 60.0, 400.0)
    whistle = ring_band(rng, n, 650.0, 900.0) - ring_band(rng, n, 1200.0, 1400.0) * 0.3
    phases = rng.uniform(0.0, 2.0 * math.pi, 3)
    gust = (0.7 + 0.14 * np.sin(2.0 * math.pi * 2.0 * t / seconds + phases[0])
            + 0.08 * np.sin(2.0 * math.pi * 3.0 * t / seconds + phases[1])
            + 0.04 * np.sin(2.0 * math.pi * 5.0 * t / seconds + phases[2]))
    out = air * gust + 0.12 * whistle * np.clip(gust - 0.8, 0.0, None) * 5.0
    return normalize(out, 0.5)


def bird_call(variant):
    """Phase 8.2, a small bird in the valley (Ambience.cs plays them now and then, somewhere around the player outside):
    1 a two-note whistle, 2 a trill, 3 a warble, 4 "chip chip chip"""
    rng = np.random.default_rng(980 + variant)

    def whistle(f_from, f_to, seconds, wobble=0.0, rate=0.0):
        t = t_of(seconds)
        f = f_from + (f_to - f_from) * t / seconds + wobble * np.sin(2.0 * math.pi * rate * t)
        phase = 2.0 * math.pi * np.cumsum(f) / RATE
        tone = np.sin(phase) + 0.12 * np.sin(2.0 * phase)
        shape = np.sin(np.linspace(0.0, math.pi, len(t))) ** 0.6
        return tone * shape

    if variant == 1:
        out = mix(0.75, (0.0, whistle(4300.0, 4100.0, 0.26), 1.0), (0.36, whistle(3650.0, 3500.0, 0.32), 0.85))
    elif variant == 2:
        parts = [(i * 0.06, whistle(5600.0, 4200.0, 0.04), 0.7 + 0.3 * rng.random()) for i in range(9)]
        out = mix(0.65, *parts)
    elif variant == 3:
        out = whistle(3300.0, 3900.0, 0.7, wobble=550.0, rate=21.0)
    else:
        parts = [(i * 0.17, whistle(3800.0, 5200.0, 0.05), 1.0 - 0.15 * i) for i in range(3)]
        out = mix(0.6, *parts)
    return fade_out(normalize(out, 0.5), 0.02)


def explosion():
    rng = np.random.default_rng(1020)
    length = 5.0
    t = t_of(length)
    # The crack: a burst of noise, its highs gone with the distance
    crack = biquad(biquad(noise(rng, 0.25), "low", 1400.0), "high", 60.0) * decay(samples(0.25), 0.05, attack=0.002)
    # The boom: a low sine falling from 70 to 28 Hz, a second of it, with a body of low noise
    f = 28.0 + 42.0 * np.exp(-t / 0.25)
    boom = np.sin(2 * np.pi * np.cumsum(f) / RATE) * decay(len(t), 0.9, attack=0.004)
    body = biquad(noise(rng, length), "low", 180.0)
    body = body / (np.max(np.abs(body)) + 1e-9) * decay(len(t), 1.2, attack=0.01)
    # The rumble rolling on: lower noise, swelling a little after the boom and dying away
    roll = biquad(biquad(noise(rng, length), "low", 90.0), "high", 20.0)
    roll = roll / (np.max(np.abs(roll)) + 1e-9) * np.clip(t / 0.3, 0.0, 1.0) * np.exp(-t / 1.6)
    first = mix(length, (0.0, crack, 0.8), (0.0, saturate(boom * 1.6, 1.0), 1.0), (0.0, body, 0.6), (0.05, roll, 0.7))
    # The cliffs' echoes: the first sound again, later, darker and quieter
    echoes = np.zeros(len(t))
    for delay, gain, cut in ((0.42, 0.35, 500.0), (0.9, 0.22, 350.0), (1.55, 0.14, 250.0)):
        n = samples(delay)
        echoes[n:] += gain * biquad(first, "low", cut)[:len(t) - n]
    # Debris coming down: a patter of small dull knocks over a second and a half
    debris = np.zeros(len(t))
    for _ in range(40):
        at = samples(rng.uniform(0.6, 2.2))
        knock = biquad(noise(rng, 0.04), "low", rng.uniform(600.0, 1500.0)) * decay(samples(0.04), 0.01)
        debris[at:at + len(knock)] += knock * rng.uniform(0.2, 1.0) * np.exp(-(at / RATE - 0.6) / 1.0)
    out = first + echoes + 0.12 * debris
    return fade_out(normalize(out, 0.9), 0.6)


def on_ring(out, at, sound):
    """Adds a sound to a loop at a sample, what runs past its end wrapping round to its start (no seam)"""
    n = len(out)
    for i in range(0, len(sound), n):
        part = sound[i:i + n]
        end = at + len(part)
        if end <= n:
            out[at:end] += part
        else:
            out[at:] += part[:n - at]
            out[:end - n] += part[n - at:]


def crickets_loop():
    """Phase 10.2, the night (looped by Ambience.cs by night): field crickets in the grass round the base, each its own
    pitch and pace, chirps of three or four pulses; a faint tree cricket's trill under them; a chirp every 0.8 to 1.5 s, pauses; placed on the ring, no seam"""
    rng = np.random.default_rng(1030)
    seconds = 20.0
    n = samples(seconds)
    out = np.zeros(n)

    def chirp(freq, pulses):
        # (each pulse a wing's stroke: 14 ms of the carrier, rising and falling; 32 ms apart)
        pulse_t = t_of(0.014)
        pulse = np.sin(2.0 * math.pi * freq * pulse_t) * np.sin(np.linspace(0.0, math.pi, len(pulse_t))) ** 2
        return mix(0.032 * pulses, *[(0.032 * i, pulse, 1.0 - 0.08 * i) for i in range(pulses)])

    # Seven crickets (the user, 2026-12-17: chirping half as often; were every 0.38 to 0.75 s): near ones louder, the far ones softer and duller (their highs lost on the way)
    for voice in range(7):
        freq = rng.uniform(4200.0, 5200.0)
        period = rng.uniform(0.76, 1.5)
        level = rng.uniform(0.25, 1.0)
        pulses = int(rng.integers(3, 5))
        track = np.zeros(n)
        at = rng.uniform(0.0, period)
        while at < seconds:
            on_ring(track, int(at * RATE), chirp(freq * rng.uniform(0.995, 1.005), pulses) * rng.uniform(0.8, 1.0))
            at += period * rng.uniform(0.9, 1.1)
            # (a cricket stops now and then and starts again)
            if rng.random() < 0.04:
                at += rng.uniform(1.0, 3.0)
        if level < 0.5:
            track = biquad(track, "low", 6000.0)
        out += track * level
    # The tree cricket: a steady trill near 2.9 kHz, pulsed 45 times a second, swelling slowly (whole cycles in the loop)
    t = np.arange(n) / RATE
    trill = np.sin(2.0 * math.pi * 2900.0 * t) * (0.5 + 0.5 * np.sin(2.0 * math.pi * 45.0 * t)) ** 3
    trill *= 0.55 + 0.45 * np.sin(2.0 * math.pi * 2.0 * t / seconds + 1.3)
    out += 0.12 * trill
    return normalize(out, 0.5)


def owl_call(variant):
    """Phase 10.2, an owl in the woods by night (Ambience.cs plays them now and then, far off, as the birds by day):
    1 a long hoot, a pause, then a quavering one (a tawny owl's); 2 two low hoots (a bigger owl's)"""
    rng = np.random.default_rng(1040 + variant)

    def hoot(f_from, f_to, seconds, quaver=0.0):
        t = t_of(seconds)
        f = f_from + (f_to - f_from) * (t / seconds) ** 1.5
        phase = 2.0 * math.pi * np.cumsum(f) / RATE
        tone = np.sin(phase) + 0.18 * np.sin(2.0 * phase) + 0.05 * np.sin(3.0 * phase)
        # (the breath: noise in a narrow band round the tone)
        breath = biquad(biquad(noise(rng, seconds), "high", f_from * 0.8), "low", f_from * 1.6)
        breath = breath / (np.max(np.abs(breath)) + 1e-9)
        shape = np.clip(t / 0.04, 0.0, 1.0) * np.clip((seconds - t) / (seconds * 0.45), 0.0, 1.0) ** 1.4
        if quaver:
            shape *= 0.7 + 0.3 * np.sin(2.0 * math.pi * quaver * t)
        return (tone + 0.12 * breath) * shape

    if variant == 1:
        out = mix(2.6, (0.0, hoot(400.0, 385.0, 0.75), 1.0), (1.35, hoot(390.0, 360.0, 1.1, quaver=11.0), 0.85))
    else:
        out = mix(1.3, (0.0, hoot(310.0, 290.0, 0.45), 1.0), (0.62, hoot(300.0, 275.0, 0.55), 0.9))
    # (far off in the woods: its highs taken, a little of the valley's echo)
    out = biquad(out, "low", 1800.0)
    echo = np.zeros(len(out) + samples(0.35))
    echo[:len(out)] += out
    echo[samples(0.35):] += 0.18 * biquad(out, "low", 900.0)
    return fade_out(normalize(echo, 0.5), 0.05)


def far_hum():
    """Phase 10.2, the base's power heard across the yard by night (looped by Ambience.cs until the breaker is cut): the
    generator's beat and the floodlights' mains buzz far off, only their lows left; whole cycles in its 4 s, no seam"""
    rng = np.random.default_rng(1050)
    length = 4.0
    t = t_of(length)
    engine = np.zeros(len(t))
    for k, (f, a) in enumerate(((25.0, 0.6), (50.0, 1.0), (75.0, 0.3), (100.0, 0.45))):
        engine += a * np.sin(2 * np.pi * f * t + 0.9 * k)
    engine = np.tanh(engine * 1.2)
    buzz = 0.4 * np.sin(2 * np.pi * 100.0 * t) + 0.2 * np.sin(2 * np.pi * 200.0 * t) + 0.08 * np.sin(2 * np.pi * 300.0 * t)
    air = periodic_rumble(rng, length, 30.0, 400.0, 0.25)
    sway = 1.0 + 0.1 * np.sin(2 * np.pi * 0.25 * t) + 0.05 * np.sin(2 * np.pi * 0.75 * t + 1.0)
    out = (engine * 0.6 + buzz * 0.3 + air * 0.35) * sway
    # (the distance: the highs gone; a low-pass run twice round the loop so its start is settled too)
    twice = biquad(np.concatenate([out, out]), "low", 260.0)
    return normalize(twice[len(out):], 0.5)


def glass_break():
    """Phase 11.1, a floodlight's head shot out: the bulb's pop (a hollow burst), a short electric fizz, the lens's glass
    breaking and its shards falling and tinkling on the ground below a moment later"""
    rng = np.random.default_rng(1060)
    length = 1.6
    pop = biquad(biquad(noise(rng, 0.06), "low", 2500.0), "high", 200.0) * decay(samples(0.06), 0.012, attack=0.001)
    thump = modes(rng, 0.2, ((140.0, 1.0, 0.05), (310.0, 0.5, 0.03)), soft_strike(rng, 0.004))
    t = t_of(0.18)
    fizz = biquad(noise(rng, 0.18), "high", 3000.0) * (0.5 + 0.5 * np.sign(np.sin(2 * np.pi * 100.0 * t))) * np.exp(-t / 0.06)

    def shard(freq, seconds):
        # (a piece of glass ringing: two inharmonic partials, a sharp start, a quick decay)
        s = t_of(seconds)
        ring = np.sin(2 * np.pi * freq * s) + 0.5 * np.sin(2 * np.pi * freq * 1.73 * s + 1.0)
        return ring * np.exp(-s / (seconds * 0.25)) * np.clip(s / 0.0005, 0.0, 1.0)

    out = mix(length, (0.0, normalize(pop, 1.0), 1.0), (0.0, normalize(thump, 1.0), 0.6), (0.01, normalize(fizz, 1.0), 0.35))
    # The glass at the break: a bright burst of shards at once
    for _ in range(18):
        at = samples(rng.uniform(0.0, 0.05))
        piece = shard(rng.uniform(3500.0, 9000.0), rng.uniform(0.03, 0.09)) * rng.uniform(0.15, 0.4)
        out[at:at + len(piece)] += piece[:len(out) - at]
    # Then the shards landing below (9 m down: about 1.3 s; spread out, softer, duller)
    for _ in range(30):
        at = samples(rng.uniform(1.1, 1.5))
        piece = biquad(shard(rng.uniform(2500.0, 7000.0), rng.uniform(0.02, 0.06)), "low", 6000.0) * rng.uniform(0.05, 0.2)
        out[at:at + len(piece)] += piece[:len(out) - at]
    return fade_out(normalize(out, 0.8), 0.05)


def main():
    root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    folder = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "Projects", "Outpost", "Assets", "Audio")
    os.makedirs(folder, exist_ok=True)
    save(folder, "Pickup_Health.wav", pickup_health())
    save(folder, "Pickup_Armor.wav", pickup_armor())
    save(folder, "Pickup_Ammo.wav", pickup_ammo())
    for variant in (1, 2, 3):
        save(folder, f"Electric_Spark_{variant}.wav", electric_spark(variant))
    save(folder, "Electric_Hum.wav", electric_hum())
    save(folder, "Player_Hurt.wav", player_hurt())
    save(folder, "Player_Death.wav", player_death())
    save(folder, "Objective_Complete.wav", objective_complete())
    save(folder, "Door_Locked.wav", door_locked())
    for variant in (1, 2, 3, 4):
        save(folder, f"Ladder_Step_{variant}.wav", ladder_step(variant))
    save(folder, "Lift_Motor.wav", lift_motor())
    save(folder, "Lift_Start.wav", lift_clunk(np.random.default_rng(911), 0.4, True))
    save(folder, "Lift_Stop.wav", lift_clunk(np.random.default_rng(912), 0.5, False))
    save(folder, "Alarm_Siren.wav", alarm_siren())
    save(folder, "Radio_Call.wav", radio_call(False))
    save(folder, "Radio_Alarm.wav", radio_call(True))
    save(folder, "Generator_Hum.wav", generator_hum())
    save(folder, "Power_Down.wav", power_down())
    save(folder, "Card_Accept.wav", card_accept())
    save(folder, "Card_Denied.wav", card_denied())
    save(folder, "Wind_Loop.wav", wind_loop())
    for variant in (1, 2, 3, 4):
        save(folder, f"Bird_{variant}.wav", bird_call(variant))
    save(folder, "Explosion.wav", explosion())
    save(folder, "Crickets_Loop.wav", crickets_loop())
    for variant in (1, 2):
        save(folder, f"Owl_{variant}.wav", owl_call(variant))
    save(folder, "Far_Hum.wav", far_hum())
    save(folder, "Glass_Break.wav", glass_break())


if __name__ == "__main__":
    main()
