import json
import struct
import subprocess
import time
from datetime import datetime, timedelta
from pathlib import Path

root = Path(__file__).resolve().parent.parent
app = json.loads((root / 'build' / 'appinfo.json').read_text())
keys = app['appKeys']
data = json.loads((root / 'tools' / 'shots.json').read_text())
out = root / 'screenshots'
gif_frames_dir = root / 'build' / 'gif'
out.mkdir(exist_ok=True)
gif_frames_dir.mkdir(parents=True, exist_ok=True)


def pebble(*args):
    subprocess.run(['pebble', *args, '--emulator', 'emery'], cwd=root, check=True, stdout=subprocess.DEVNULL)


def timestamp(clock, day=0):
    hour, minute = map(int, clock.split(':'))
    today = datetime.now().replace(hour=hour, minute=minute, second=0, microsecond=0)
    return int((today + timedelta(days=day)).timestamp())


def restart():
    subprocess.run(['pebble', 'kill'], stdout=subprocess.DEVNULL)
    pebble('install')
    time.sleep(10)


def send(scene):
    events = bytes([len(scene['events'])])
    for event in scene['events']:
        name = event['name'].encode()
        day = event.get('day', 0)
        events += struct.pack('<iiBB', timestamp(event['start'], day), timestamp(event['end'], day),
                              event.get('all_day', False), len(name)) + name
    pebble('send-app-message', '--app-uuid', app['uuid'],
           '--string', f"{keys['TEMP']}={scene['temperature']}", f"{keys['PLACE']}={scene['airport']}",
           f"{keys['TZ']}={scene['timezone']}",
           '--int', f"{keys['COND']}={scene['condition']}", f"{keys['RISE']}={timestamp(scene['sunrise'])}",
           f"{keys['SET']}={timestamp(scene['sunset'])}", f"{keys['THEME']}={int(scene.get('light', False))}",
           '--bytes', f"{keys['EVENTS']}={events.hex()}")


def shot(clock, steps, battery, charging, path):
    pebble('emu-battery', '--percent', str(battery), *(['--charging'] if charging else []))
    pebble('emu-steps', str(steps))
    pebble('emu-set-time', clock + ':00')
    time.sleep(2)
    pebble('screenshot', '--no-open', '--no-correction', str(path))
    print(path)


gif = data['gif']
restart()
send(gif)
frames = []
for frame in range(gif['frames']):
    minutes = frame * gif['step_minutes']
    awake_share = min(max(minutes - 6 * 60, 0), 16 * 60) / (16 * 60)
    first_battery, last_battery = gif['battery']
    frames.append(gif_frames_dir / f'{frame:02d}.png')
    shot(f'{minutes // 60:02d}:{minutes % 60:02d}', round(gif['steps'] * awake_share),
         round(first_battery + (last_battery - first_battery) * frame / (gif['frames'] - 1)), False, frames[-1])
subprocess.run(['magick', '-delay', str(gif['delay_ms'] // 10), '-loop', '0', *map(str, frames),
                str(out / 'emery_0.gif')], check=True)
print(out / 'emery_0.gif')

restart()
for number, scene in enumerate(data['shots'], 1):
    send(scene)
    shot(scene['time'], scene['steps'], scene['battery'], scene.get('charging'), out / f'emery_{number}.png')
