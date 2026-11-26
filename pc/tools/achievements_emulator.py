"""Stands in for RecompLauncher's achievements while its alpha is closed.

The game only names what happened: it sends a code event over a named pipe and
the launcher maps the name to an achievement, shows the unlock and stores it.
This opens that pipe itself, maps the names with the list in
pc/docs/achievements.json, prints a line for each unlock and keeps them in
build/pc/achievements/unlocks.json, so an achievement unlocks once. A loaded
save or a cheat marks the unlocks after it casual, as the launcher does. The
latest unlock also shows in a small always-on-top window, since the game is
usually fullscreen and the console is behind it.

    python pc/tools/achievements_emulator.py           # play, unlocks shown
    python pc/tools/achievements_emulator.py --status  # progress, no launch
    python pc/tools/achievements_emulator.py --check   # list against the code
    python pc/tools/achievements_emulator.py --reset   # forget, no launch

It starts scooby.exe itself; switches already in the environment (PC_SCENE,
PC_BOSSKILL, ...) are passed on, so a run can also exercise one row.
"""
import json
import os
import re
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / 'build' / 'pc'

LIST = ROOT / 'pc' / 'docs' / 'achievements.json'
PROGRESS = BUILD / 'achievements' / 'unlocks.json'

# Where the code names an event: an argument to pc_achievements_event, a row of
# a watcher's milestone table, or a boss name the helper returns.
EVENT_CALL = re.compile(r'pc_achievements_event\(\s*"([a-z0-9_]+)"\s*\)')
MILESTONE = re.compile(r'\{\s*\d+\s*,\s*"([a-z0-9_]+)"\s*,\s*(?:true|false)\s*\}')
BOSS_NAME = re.compile(r'return\s+"(beat_[a-z0-9_]+)"\s*;')


def read(path):
    return path.read_text(encoding='utf-8', errors='replace')


def code_events():
    """Every event the game can fire, read from the code that fires it."""
    names = set()
    for folder in (ROOT / 'pc' / 'src', ROOT / 'src' / 'Game'):
        for path in sorted(folder.glob('*.cpp')):
            names.update(EVENT_CALL.findall(read(path)))
    # These two do not pass a literal at the call: the watchers point at a table
    # row and the bosses' names come back from pc_boss_event.
    names.update(MILESTONE.findall(read(ROOT / 'pc' / 'src' / 'achievements.cpp')))
    names.update(BOSS_NAME.findall(read(ROOT / 'src' / 'Game' / 'zEntVillain.cpp')))
    return names


def check():
    """The hosted list and the code must name the same events, both ways.

    A listed event nothing fires is a row that can never unlock; a fired event
    the list does not have is a name the launcher ignores.
    """
    listed = {a['event']: a['title'] for a in load_list()}
    fired = code_events()
    for event in sorted(set(listed) - fired):
        print('listed but nothing fires it: %s (%s)' % (event, listed[event]))
    for event in sorted(fired - set(listed)):
        print('fired but not in the list: %s' % event)
    print('%d listed, %d in the code' % (len(listed), len(fired)))
    return set(listed) == fired


def load_list():
    """The list RecompLauncher would host: the file in pc/docs."""
    try:
        return json.loads(read(LIST))['achievements']
    except (OSError, ValueError, KeyError) as error:
        raise SystemExit('%s: %s' % (LIST, error))


def load_progress():
    try:
        return json.loads(PROGRESS.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def save_progress(progress):
    PROGRESS.parent.mkdir(parents=True, exist_ok=True)
    PROGRESS.write_text(json.dumps(progress, indent=2, sort_keys=True) + '\n', encoding='utf-8')


def play(exe, session):
    """Start the game as the launcher would: normal settings, one extra variable."""
    env = dict(os.environ, RL_SESSION=session)
    return subprocess.Popen([str(exe)], cwd=str(ROOT), env=env)


def new_messages(launcher, seen):
    with launcher._lock:
        messages = launcher.messages[seen:]
        return messages, len(launcher.messages)


class Toast:
    """The launcher's unlock toast, locally: an always-on-top window (tkinter).

    It lives on the same thread as the message loop, so `pump` runs with it and
    the window stays answerable; without tkinter the console line is all there
    is.
    """

    def __init__(self):
        self.root = None
        self.until = 0.0
        try:
            import tkinter as tk
        except ImportError:
            print('note: no tkinter, so unlocks stay in this window')
            return
        root = tk.Tk()
        root.withdraw()
        root.overrideredirect(True)
        root.attributes('-topmost', True)
        try:
            root.attributes('-alpha', 0.95)
        except tk.TclError:
            pass
        frame = tk.Frame(root, bg='#1b1b1b', padx=14, pady=10,
                         highlightthickness=1, highlightbackground='#444444')
        frame.pack()
        self.title = tk.Label(frame, text='', anchor='w', justify='left',
                              font=('Segoe UI', 11, 'bold'), fg='#ffffff', bg='#1b1b1b')
        self.title.pack(anchor='w')
        self.detail = tk.Label(frame, text='', anchor='w', justify='left',
                               font=('Segoe UI', 9), fg='#b5b5b5', bg='#1b1b1b')
        self.detail.pack(anchor='w')
        self.root = root

    def show(self, title, detail, seconds=3.0):
        if not self.root:
            return
        self.title.config(text=title)
        self.detail.config(text=detail)
        self.root.update_idletasks()
        w, h = self.root.winfo_reqwidth(), self.root.winfo_reqheight()
        self.root.geometry('+%d+%d' % (self.root.winfo_screenwidth() - w - 36,
                                     self.root.winfo_screenheight() - h - 72))
        self.root.deiconify()
        self.until = time.time() + seconds

    def pump(self):
        if not self.root:
            return
        if self.until and time.time() >= self.until:
            self.root.withdraw()
            self.until = 0.0
        self.root.update()

    def close(self):
        if self.root:
            self.root.destroy()
            self.root = None


def report(achievements, progress, total):
    """Print the list with the unlocked rows starred; return their points."""
    by_event = {a['event']: a for a in achievements}
    unlocked = [e for e in progress if e in by_event]
    points = sum(by_event[e]['points'] for e in unlocked)
    print('%d achievements, %d points, %d unlocked (%d points)'
          % (len(achievements), total, len(unlocked), points))
    for a in achievements:
        print('  %s %2d  %-22s %2d  %s'
              % ('*' if a['event'] in progress else ' ', a['id'], a['title'], a['points'], a['event']))
    print()
    return points


def main():
    args = sys.argv[1:]
    if '--check' in args:
        raise SystemExit(0 if check() else 1)

    achievements = load_list()
    total = sum(a['points'] for a in achievements)
    if '--reset' in args:
        PROGRESS.unlink(missing_ok=True)
        print('progress forgotten')
    progress = load_progress()
    points = report(achievements, progress, total)
    by_event = {a['event']: a for a in achievements}
    if '--status' in args or '--reset' in args:
        return

    # The pipe is Windows-only, so only a run needs it: --check works anywhere.
    from fake_launcher import Launcher, executable, stop

    exe = executable()
    launcher = Launcher(verbose=False)
    print('starting %s; Ctrl+C stops the game' % exe.name)
    proc = play(exe, launcher.name)
    toast = Toast()
    casual = None
    seen = 0
    try:
        while proc.poll() is None:
            time.sleep(0.2)
            toast.pump()
            messages, seen = new_messages(launcher, seen)
            for m in messages:
                kind = m.get('t')
                if kind == 'hello':
                    info = ', '.join('%s %s' % (k, m[k]) for k in ('game', 'version') if m.get(k))
                    print('  -- game connected (sdk %s%s)' % (m.get('sdk'), ', ' + info if info else ''))
                elif kind == 'casual':
                    casual = m.get('reason') or 'cheat'
                    print('  -- ranked off: %s; unlocks from here are casual' % casual)
                elif kind == 'save_loaded':
                    casual = 'save_loaded'
                    print('  -- save loaded; unlocks from here are casual')
                elif kind == 'event':
                    name = m.get('name')
                    a = by_event.get(name)
                    if not a:
                        print('  -- event %r is not in the list' % name)
                    elif name not in progress:
                        progress[name] = {'at': datetime.now().isoformat(timespec='seconds'),
                                          'casual': casual}
                        save_progress(progress)
                        points += a['points']
                        print('  * %s  +%d  (%d/%d)'
                              % (a['title'], a['points'], points, total))
                        toast.show(a['title'], '+%d points  ·  %d/%d'
                                   % (a['points'], points, total))
    except KeyboardInterrupt:
        pass
    finally:
        stop(proc)
        launcher.close()
        toast.close()

    unlocked = [a for a in achievements if a['event'] in progress]
    print('\n%d/%d unlocked, %d/%d points' % (len(unlocked), len(achievements), points, total))
    left = [a['title'] for a in achievements if a['event'] not in progress]
    if left:
        print('left: %s' % ', '.join(left))


if __name__ == '__main__':
    main()
