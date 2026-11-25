"""Prepare the local ESP-IDF spoken WAV for flash: mono PCM16/16k, peak -6dBFS.

Only the AUDIO ASSET is reused from the DAC example, not its ESP32/S2 driver.
Usage: python prepare_voice.py INPUT.wav OUTPUT.wav
"""
import hashlib
import math
import struct
import sys
import wave
from pathlib import Path

source, destination = map(Path, sys.argv[1:3])
with wave.open(str(source), "rb") as wav:
    assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (1, 2, 48000)
    raw = wav.readframes(wav.getnframes())
samples = list(struct.unpack("<" + "h" * (len(raw) // 2), raw))
mean = sum(samples) / len(samples)
samples = [x - mean for x in samples]
# Low-pass before 3:1 decimation; 63-tap windowed sinc, cutoff7kHz (<8k Nyquist).
taps = []
for k in range(-31, 32):
    sinc = 2 * 7000 / 48000 if k == 0 else math.sin(2 * math.pi * 7000 / 48000 * k) / (math.pi * k)
    taps.append(sinc * (0.54 + 0.46 * math.cos(math.pi * k / 31)))
taps = [x / sum(taps) for x in taps]
filtered = [sum(samples[j] * taps[k + 31] for k in range(-31, 32)
                if 0 <= (j := i + k) < len(samples)) for i in range(0, len(samples), 3)]
gain = 16384 / max(abs(x) for x in filtered)
pcm = [max(-16384, min(16384, round(x * gain))) for x in filtered]
payload = struct.pack("<" + "h" * len(pcm), *pcm)
destination.parent.mkdir(parents=True, exist_ok=True)
with wave.open(str(destination), "wb") as wav:
    wav.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
    wav.writeframes(payload)
rms = math.sqrt(sum(x * x for x in pcm) / len(pcm))
print(f"frames={len(pcm)} seconds={len(pcm)/16000:.3f} peak={max(map(abs,pcm))} rms_dbfs={20*math.log10(rms/32768):.2f}")
print("source_sha256=" + hashlib.sha256(source.read_bytes()).hexdigest())
print("output_sha256=" + hashlib.sha256(destination.read_bytes()).hexdigest())
