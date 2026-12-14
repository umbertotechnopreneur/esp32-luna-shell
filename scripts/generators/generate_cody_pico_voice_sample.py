"""Render Cody's English PicoTTS greeting using the shared native synthesis loop."""

from array import array
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
from uuid import uuid4
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from scripts.common.cody_native_checks import resolve_compiler, run_stage

MODULE = ROOT / 'cody-device/components/LUNASHELL_tts/src'
COMPONENT = ROOT / 'artifacts/managed_components/jmattsson__picotts'
SOURCE = COMPONENT / 'pico/lib'
LANGUAGE = COMPONENT / 'pico/lang'
PINNED_COMPONENT_HASH = 'b01dfcd5a921d6ed2bc14640618cebc43cafdd0df9985902bc792fc998715058'
SAMPLE_RATE = 16000


# Compiles and runs the host greeting. Raises on dependency, compiler, or invalid PCM output.
def main():
    if (COMPONENT / '.component_hash').read_text(encoding='ascii').strip() != PINNED_COMPONENT_HASH:
        raise RuntimeError('The installed PicoTTS package does not match the reviewed 1.1.4 pin')
    if sys.byteorder != 'little':
        raise RuntimeError('PicoTTS sample generation requires a little-endian host')

    compiler = resolve_compiler('clang++')
    output = ROOT / 'artifacts/audio/pico-say-hello' / uuid4().hex
    output.mkdir(parents=True, exist_ok=False)
    sources = sorted(SOURCE.glob('*.c'))
    if not sources or not (SOURCE / 'picoapi.c').is_file():
        raise RuntimeError('PicoTTS C sources are missing from the reviewed component')

    # source: One unmodified C source from the reviewed PicoTTS package.
    # Returns the compiled host object or raises the original compiler error.
    def compile_source(source):
        target = output / f'{source.stem}.o'
        run_stage([compiler, '-x', 'c', '-std=c11', '-O2', '-I', str(SOURCE), '-c', str(source), '-o', str(target)],
                  output, source.stem)
        return target

    with ThreadPoolExecutor(max_workers=8) as jobs:
        objects = list(jobs.map(compile_source, sources))
    executable = output / ('pico-say-hello.exe' if sys.platform == 'win32' else 'pico-say-hello')
    run_stage([compiler, '-std=c++20', '-O2', '-I', str(SOURCE), '-I', str(MODULE),
               str(Path(__file__).with_name('cody_pico_voice_sample.cpp')),
               str(MODULE / 'native_pico_synth.cpp'), *map(str, objects), '-o', str(executable)],
              output, 'link')

    result = subprocess.run([str(executable), str(LANGUAGE / 'en-GB_ta.bin'), str(LANGUAGE / 'en-GB_kh0_sg.bin')],
                            capture_output=True, timeout=30, check=False)
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors='replace').strip() or 'PicoTTS synthesis failed')
    pcm = array('h')
    pcm.frombytes(result.stdout)
    if not SAMPLE_RATE <= len(pcm) <= 15*SAMPLE_RATE or len(set(pcm)) < 32:
        raise RuntimeError('PicoTTS did not produce a meaningful 16 kHz greeting')
    destination = output / 'say-hello-en-gb.wav'
    with wave.open(str(destination), 'wb') as greeting:
        greeting.setparams((1, 2, SAMPLE_RATE, len(pcm), 'NONE', 'not compressed'))
        greeting.writeframes(result.stdout)
    print(f'{destination} ({len(pcm) / SAMPLE_RATE:.2f} s, peak {max(abs(sample) for sample in pcm)})')


if __name__ == '__main__':
    main()
