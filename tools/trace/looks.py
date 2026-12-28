#!/usr/bin/env python3
"""Draws the same moments of races on all kinds of track and compares them with those of an older build: looks.py FLATOUT GAME OUT [NAME..] [VARIABLE=VALUE..]

FLATOUT is the port, GAME the folder with the archives (not written to), OUT a folder for the results. NAME picks some of SCENES or of LOOKS.
Every scene is drawn in each look: "gl" and "vulkan" with the best options of port/src/Options.cpp and antialiasing, "original" with those of the original.
OUT/new gets the pictures, OUT/sheet-LOOK.jpg shows all of a look. Printed are the times of the card (FLATOUT_STATS, the middle one of 100 pictures), what differs from OUT/old, and what differs
between OpenGL and Vulkan. --keep at the end makes the new pictures the old ones, for the next commit. Variables go to the port, such as FLATOUT_GLOW=0.
SIZE=1920x1080 is the size of the pictures, SAVEGAME a folder with device.cfg and a player (standard: reference/traces/Savegame). Needs numpy and Pillow."""
import concurrent.futures
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
# Track, car, keys, steps, pictures (frames after the start), players
SCENES = {
    'forest': (1, 0, 'input.txt', 1000, (98, 160, 240), 1),
    'pit': (4, 4, 'input.txt', 1000, (98, 240), 1),
    'racing': (9, 2, 'input.txt', 1000, (98, 240), 1),
    'town': (12, 0, 'input.txt', 1000, (98, 240), 1),
    'winter': (14, 0, 'input.txt', 1000, (98, 160, 240), 1),
    'arena': (25, 2, 'input.txt', 1000, (98, 240), 1),
    'derby': (22, 0, 'derby.txt', 1700, (98, 300, 400), 1),
    'stunt': (19, 0, 'stunt.txt', 1000, (98, 160, 240), 1),
    'split': (14, 0, 'input.txt', 1000, (98, 240), 2),
}
LOOKS = ('original', 'gl', 'vulkan')
NOT_LOOKS = ('limit', 'vsync', 'renderer', 'smooth')
# With the same places in memory at every start fewer pictures differ by chance: a bush in stunt240 has two versions, why is not known
FIXED = ['setarch', '-R'] if shutil.which('setarch') else []
SPLIT = '''GameFlow.SetNumSplitScreenPlayers(2)
GameFlow.SetGameMode("SPLITSCREEN")'''


def best_options():
    text = (ROOT / 'port/src/Options.cpp').read_text('latin-1')
    options = re.findall(r'^\t\{ "([a-z]+)", "[^"]*", (-?[\d.]+)f?, -?[\d.]+f?, (-?[\d.]+)f?,', text, re.M)
    assert len(options) > 10, 'the list in Options.cpp looks different now'
    return {'FLATOUT_' + name.upper(): best for name, _, best in options if name not in NOT_LOOKS} | {'FLATOUT_SCALE': '1'}		# not automatic, as that follows the time


def draw(binary, game, savegame, out, scene, look, size, variables):
    track, car, keys, steps, shots, players = SCENES[scene]
    with tempfile.TemporaryDirectory() as folder:
        work = pathlib.Path(folder)
        data = work / 'game'
        data.mkdir()
        for file in game.iterdir():
            if file.name != 'Savegame':
                (data / file.name).symlink_to(file)
        shutil.copytree(savegame, data / 'Savegame', copy_function=shutil.copyfile)
        config = data / 'Savegame/device.cfg'
        content = bytearray(config.read_bytes())
        struct.pack_into('<ii', content, 0x78, *size)		# DeviceConfig in include/Setup.h
        struct.pack_into('<i', content, 0x88, 0 if look == 'original' else 8)
        config.write_bytes(content)
        script = (HERE / 'race.lua').read_text()
        if players > 1:
            assert script.count('GameFlow.SetGameMode("SINGLEPLAYER")') == 1
            script = script.replace('GameFlow.SetGameMode("SINGLEPLAYER")', SPLIT)
        (work / 'race.lua').write_text(f'TRACE_CAR = {car} TRACE_TRACK = {track}\n{script}')
        environment = dict(os.environ, SDL_VIDEODRIVER='offscreen', FO_PICTURE='1', FO_SHOTS=' '.join(map(str, shots)), FO_SHOTNAME=f'{work}/shot', FO_SCRIPT=f'{work}/race.lua',
                           FO_INPUT=str(HERE / keys), FO_FRAMETIME='40', FO_STEPS=str(steps), FLATOUT_STATS='1', FLATOUT_RENDERER='1' if look == 'vulkan' else '0')
        if look != 'original':
            environment.update(best_options())
        environment.update(variables)
        try:
            log = subprocess.run([*FIXED, binary, '--data', data], env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=150).stdout.decode('latin-1')
        except subprocess.TimeoutExpired as error:
            log = (error.stdout or b'').decode('latin-1') + '\ntoo slow, stopped'
        (out / f'{scene}-{look}.log').write_text(log)
        made = 0
        for shot in shots:
            if (work / f'shot{shot}.bmp').exists():
                Image.open(work / f'shot{shot}.bmp').convert('RGB').save(out / f'{scene}{shot}-{look}.png', compress_level=1)
                made += 1
        times = re.findall(r'^card, ms: (.*)', log, re.M)
        said = 'drawn' if look == 'original' else times[-1] if times else 'no times'
        print(f'{scene:8} {look:8} {said}' + ('' if made == len(shots) else f'   ONLY {made} OF {len(shots)} PICTURES, see the log'), flush=True)
        return made == len(shots)


def compare(a, b):
    if not a.exists():
        return 'new'
    first, second = (np.asarray(Image.open(file)).astype(int) for file in (a, b))
    if first.shape != second.shape:
        return 'other size'
    worst = abs(first - second).max(2)
    if not worst.any():
        return None
    return f'{(worst > 0).sum()} pixels differ, {(worst > 16).sum()} by more than 16, most {worst.max()}, brighter by {(second - first).mean():.2f}'


def make_sheet(files, name):
    width, columns = 640, 3
    pictures = [(file, Image.open(file)) for file in files]
    height = max(picture.height * width // picture.width for _, picture in pictures)
    sheet = Image.new('RGB', (width * min(columns, len(pictures)), height * ((len(pictures) + columns - 1) // columns)))
    for i, (file, picture) in enumerate(pictures):
        place = (i % columns * width, i // columns * height)
        sheet.paste(picture.resize((width, height), Image.LANCZOS), place)
        ImageDraw.Draw(sheet).text((place[0] + 4, place[1] + height - 14), file.stem, fill='white', stroke_width=1, stroke_fill='black')
    sheet.save(name, quality=90)


def main():
    names = [word for word in sys.argv[1:] if '=' not in word and word != '--keep']
    variables = dict(word.split('=', 1) for word in sys.argv[1:] if '=' in word)
    if len(names) < 3 or set(names[3:]) - set(SCENES) - set(LOOKS):
        sys.exit(__doc__)
    size = tuple(map(int, variables.pop('SIZE', '1920x1080').split('x')))
    savegame = pathlib.Path(variables.pop('SAVEGAME', ROOT / 'reference/traces/Savegame'))
    binary, game, out = pathlib.Path(names[0]).resolve(), pathlib.Path(names[1]).resolve(), pathlib.Path(names[2]).resolve()
    new, old = out / 'new', out / 'old'
    shutil.rmtree(new, ignore_errors=True)
    new.mkdir(parents=True)
    scenes = [name for name in SCENES if name in names[3:]] or list(SCENES)
    looks = [name for name in LOOKS if name in names[3:]] or list(LOOKS)
    print(f'card, milliseconds for a picture of {size[0]}x{size[1]}:')
    def run(job):
        return draw(binary, game, savegame, new, *job, size, variables)

    # The time of the original look does not matter. The others one after the other, or they would measure each other
    jobs = [(scene, look) for scene in scenes for look in looks]
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        good = all(list(pool.map(run, [job for job in jobs if job[1] == 'original'])))
    good = all([run(job) for job in jobs if job[1] != 'original']) and good
    print('against the old ones:' if old.exists() else 'no old ones to compare with')
    for look in looks:
        files = [new / f'{scene}{shot}-{look}.png' for scene in scenes for shot in SCENES[scene][4]]
        files = [file for file in files if file.exists()]
        if files:
            make_sheet(files, out / f'sheet-{look}.jpg')
        said = [(file.stem, compare(old / file.name, file)) for file in files] if old.exists() else []
        for name, text in said:
            if text:
                print(f'  {name}: {text}')
        if said:
            print(f'  {look}: {sum(text is None for _, text in said)} of {len(said)} equal')
    if 'gl' in looks and 'vulkan' in looks:
        print('Vulkan against OpenGL:')
        for file in sorted(new.glob('*-gl.png')):
            other = new / file.name.replace('-gl', '-vulkan')
            if other.exists():
                print(f'  {file.stem[:-3]}: {compare(file, other) or "equal"}')
    if '--keep' in sys.argv and good:
        old.mkdir(exist_ok=True)
        for file in new.iterdir():
            shutil.copyfile(file, old / file.name)
    sys.exit(not good)


if __name__ == '__main__':
    main()
