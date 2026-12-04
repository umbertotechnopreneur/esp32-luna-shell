"""Streaming conversion between Cody PCM16LE and the Realtime PCM sample rate."""

from array import array
from math import cos, gcd, pi, sin
import sys


class PcmRateConverter:
    """Causal, windowed-sinc rational resampler; state belongs to one audio stream."""

    # source_rate: Input sample rate in Hz.
    # target_rate: Output sample rate in Hz.
    # Exceptions: ValueError for rates outside the two Cody conversation formats.
    def __init__(self, source_rate, target_rate):
        if {source_rate, target_rate} != {16000, 24000}:
            raise ValueError("Expected Cody and Realtime PCM rates")
        divisor = gcd(source_rate, target_rate)
        self.step = source_rate // divisor
        self.phases = target_rate // divisor
        self.offset = 0
        self.history = [0] * 24
        self.filters = []
        cutoff = 0.94 * min(1, target_rate / source_rate)
        for phase in range(self.phases):
            taps = []
            for index in range(25):
                x = index - 12 - phase / self.phases
                sinc = cutoff if abs(x) < 1e-9 else sin(pi * cutoff * x) / (pi * x)
                window = 0.5 - 0.5 * cos(2 * pi * index / 24)
                taps.append(sinc * window)
            total = sum(taps)
            self.filters.append([value / total for value in taps])

    # pcm: Ordered mono PCM16 little-endian samples on complete sample boundaries.
    # Exceptions: ValueError when a chunk ends in a partial sample.
    def convert(self, pcm):
        samples = array("h")
        samples.frombytes(pcm)
        if sys.byteorder != "little":
            samples.byteswap()
        buffered = self.history + samples.tolist()
        limit = len(samples) * self.phases
        output = array("h")
        offset = self.offset
        while offset < limit:
            start, phase = divmod(offset, self.phases)
            level = sum(value * weight for value, weight in
                        zip(buffered[start:start + 25], self.filters[phase]))
            output.append(max(-32768, min(32767, round(level))))
            offset += self.step
        self.offset = offset - limit
        self.history = buffered[-24:]
        if sys.byteorder != "little":
            output.byteswap()
        return output.tobytes()
