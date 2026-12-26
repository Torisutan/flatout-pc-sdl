#!/usr/bin/env python3
"""Measures how the sound library of the original behaves: soundprobe.py GAME PREFIX FOLDER

Calls FMOD inside the original with test tones (FO_CALLS of trace.cpp), records what Wine plays into a file and prints the levels. GAME and
PREFIX as for record.sh. Writes into FOLDER. Needs numpy."""
import array
import math
import os
import pathlib
import re
import struct
import subprocess
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
ADDRESSES = {name: int(address, 16) for name, address in
             re.findall(r'(F(?:SOUND|MUSIC)_\w+)\(.*// 0x([0-9a-f]{8})', (HERE / '../../include/FMOD.h').read_text())}
ADDRESSES['CloseMusic'] = 0x4113f0
RATE = 44100
FREE = 0xffffffff
LOOP, FLAT = 2, 0x2000


class Script:
    def __init__(self):
        self.lines, self.data, self.names = [], bytearray(), []

    def add(self, data):
        offset = len(self.data)
        self.data += data + bytes(-len(data) % 16)
        return f'#{offset:x}'

    def vector(self, *values):
        return self.add(struct.pack(f'<{len(values)}f', *values))

    def call(self, name, *arguments):
        words = [a if isinstance(a, str) else f'{struct.unpack("<I", struct.pack("<f", a))[0]:x}' if isinstance(a, float) else f'{a & 0xffffffff:x}'
                 for a in arguments]
        self.lines.append(' '.join([f'{ADDRESSES[name]:x}'] + words))
        return f'${len(self.lines) - 1:x}'

    def wait(self, time):
        self.lines.append(f'0 {time:x}')

    def sample(self, samples, mode, rate=RATE):
        data = array.array('h', samples).tobytes()
        wav = struct.pack('<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + len(data), b'WAVE', b'fmt ', 16, 1, 1, rate, rate * 2, 2, 16, b'data', len(data)) + data
        return self.call('FSOUND_Sample_Load', -2, self.add(wav), mode | 0x8000, 0, len(wav))

    def tone(self, name, sample, setup, time=200):
        """Plays a sample alone, with silence behind it"""
        channel = self.call('FSOUND_PlaySoundEx', FREE, sample, 0, 1)
        setup(channel)
        self.call('FSOUND_Update')
        self.call('FSOUND_SetPaused', channel, 0)
        self.wait(time)
        self.call('FSOUND_StopSound', channel)
        self.wait(120)
        self.names.append(name)

    def run(self, game, prefix, folder):
        folder.mkdir(parents=True, exist_ok=True)
        (folder / 'calls.txt').write_text('\n'.join(self.lines) + '\n')
        (folder / 'data.bin').write_bytes(self.data)
        (folder / 'empty.lua').write_text('return "probe"\n')
        wav = folder / 'out.raw'
        wav.unlink(missing_ok=True)
        (folder / 'asound.conf').write_text(f'pcm.!default {{ type file slave.pcm {{ type null }} file "{wav}" format "raw" }}\nctl.!default {{ type null }}\n')
        environment = dict(os.environ, WINEPREFIX=str(prefix), WINEDLLOVERRIDES='winemenubuilder.exe=d;mscoree=;mshtml=;dinput8=n,b', WINEDEBUG='-all',
                           ALSA_CONFIG_PATH=str(folder / 'asound.conf'), PULSE_SERVER='none', DISPLAY=':76', FO_SCRIPT=f'Z:{folder}/empty.lua',
                           FO_LOG=f'Z:{folder}/log.txt', FO_TRACE=f'Z:{folder}/trace.bin', FO_CALLS=f'Z:{folder}/calls.txt', FO_CALLS_DATA=f'Z:{folder}/data.bin')
        environment.pop('WAYLAND_DISPLAY', None)
        screen = subprocess.Popen(['Xvfb', ':76', '-screen', '0', '1280x1024x24'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            subprocess.run(['timeout', '-k', '2', '100', 'wine', 'flatout.exe'], cwd=game, env=environment, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run(['wineserver', '-k'], env=environment)
        finally:
            screen.kill()
        log = (folder / 'log.txt').read_text(errors='replace')
        return [int(value, 16) for _, value in re.findall(r'^(\d+) ([0-9a-f]+)\r?$', log, re.M)], wav


def main():
    game, prefix, folder = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]).resolve()
    script = Script()
    call, tone = script.call, script.tone
    call('CloseMusic')
    script.wait(1200)
    sine = [round(10000 * math.sin(2 * math.pi * i / 44)) for i in range(4400)]
    flat, deep = script.sample(sine, LOOP | FLAT), script.sample(sine, LOOP)
    call('FSOUND_SetSFXMasterVolume', 255)
    call('FSOUND_3D_Listener_SetAttributes', script.vector(0, 0, 0), 0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0)
    call('FSOUND_Sample_SetMinMaxDistance', deep, 10.0, 1e9)

    def place(x, y, z, speed=0.0):
        return lambda channel: call('FSOUND_3D_SetAttributes', channel, script.vector(x, y, z), script.vector(0, 0, speed))
    for volume in (255, 192, 128, 64, 16):
        tone(f'volume {volume}', flat, lambda channel: call('FSOUND_SetVolume', channel, volume), 120)
    for distance in (5, 10, 15, 20, 40, 80, 200):
        tone(f'distance {distance}', deep, place(0, 0, distance), 120)
    for angle in range(0, 360, 15):
        tone(f'angle {angle}', deep, place(10 * math.sin(math.radians(angle)), 0, 10 * math.cos(math.radians(angle))), 120)
    for speed in (-34.0, 34.0, 100.0):
        tone(f'speed {speed:.0f}', deep, place(0, 0, 5, speed), 400)
    results, raw = script.run(game, prefix, folder)
    if len(results) != len(script.lines):
        sys.exit(f'only {len(results)} of {len(script.lines)} calls were made, see {folder}/log.txt')
    sound = np.fromfile(raw, dtype=np.float32).reshape(-1, 2).astype(float)		# what Wine plays: 48 kHz
    loud = np.flatnonzero(abs(sound).max(1) > 3e-6)
    gaps = np.flatnonzero(np.diff(loud) > 2000)
    pieces = [(a, b + 1) for a, b in zip(np.r_[loud[0], loud[gaps + 1]], np.r_[loud[gaps], loud[-1]]) if b - a > 3000][-len(script.names):]
    print('gain of 256 on the left and on the right, frequency (the tone has 1002 Hz)')
    for name, (first, last) in zip(script.names, pieces):
        part = sound[first + 1500:last - 1500]
        blocks = part[:len(part) // 480 * 480].reshape(-1, 480, 2)		# the median leaves out gaps of the recording
        gain = np.median(np.sqrt(2 * (blocks ** 2).mean(1)), axis=0) * 32768 / 10000 * 256
        spectrum = abs(np.fft.rfft(part.sum(1) * np.hanning(len(part)), 1 << 18))
        print(f'{name:14} {gain[0]:6.1f} {gain[1]:6.1f} {spectrum.argmax() * 48000 / (1 << 18):7.0f}')


if __name__ == '__main__':
    main()
