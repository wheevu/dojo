"""An isolated real app, with only its expensive model subprocess replaced.

The fixture copies content, never the user's session history.
Used by the HTTP suite and the browser suite so both exercise the same boundary.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import tempfile
import time
import urllib.request

REPO = Path(__file__).resolve().parents[2]
APP = REPO / 'build/NeetCodeReviewer.app/Contents/MacOS/NeetCodeReviewer'
TEMP_HOME = Path('/private/var/folders/9y/7rq1m85530g4lqfvfhckm0880000gn/T/opencode')


class Workspace:
    def __init__(self):
        self.temp = tempfile.TemporaryDirectory(prefix='dojo-workspace-', dir=TEMP_HOME if TEMP_HOME.exists() else None)
        self.root = Path(self.temp.name)
        self.process = None
        self.url = ''
        self.log = None
        self._seed()

    def _seed(self):
        shutil.copytree(REPO / 'web', self.root / 'web')
        shutil.copytree(REPO / 'practice', self.root / 'practice')
        # Never inherit any real attempts or results, including append-only logs.
        (self.root / 'practice/review-log.md').write_text('# Review log\n\n')
        (self.root / 'Review sessions').mkdir()
        (self.root / 'Data Structures & Algorithms').mkdir()
        (self.root / 'leetcode_questions.json').write_text('[]')
        (self.root / 'neetcode-150-list.json').write_text(json.dumps({
            'Arrays & Hashing': {'Two Sum': {
                'difficulty': 'Easy',
                'nurl': 'https://neetcode.io/problems/two-integer-sum',
                'url': 'https://leetcode.com/problems/two-sum',
            }}
        }))
        shutil.copytree(REPO / 'judge/problems', self.root / 'judge/problems')
        source = self.root / 'Data Structures & Algorithms/two-integer-sum'
        source.mkdir()
        (source / 'submission-1.cpp').write_text('class Solution {};\n')
        stub = self.root / 'coach-stub.py'
        stub.write_text('''#!/usr/bin/env python3
import json, sys, time
prompt = sys.argv[-1]
if '__slow__' in prompt:
    time.sleep(4)
if '__fail__' in prompt:
    print('Deliberate fixture failure', file=sys.stderr)
    sys.exit(1)
text = 'RAII ties cleanup to object lifetime. `std::unique_ptr` releases memory when it leaves scope.'
if '__hostile__' in prompt:
    text = '<img src=x onerror="window.__unsafe=1"> **Safe text** `int`\\n```cpp\\nint value = 1;\\n```'
print(json.dumps({'type':'text','sessionID':'ses_fixture','part':{'type':'text','text':text}}))
''')
        stub.chmod(0o755)

    @property
    def exercises(self):
        data = json.loads((self.root / 'practice/exercises.json').read_text())
        return {e['id']: e for e in data['exercises']}

    def start(self):
        if not APP.exists():
            raise RuntimeError('Build the app first: cmake -S . -B build && cmake --build build -j 8')
        state_file = self.root / 'Review sessions/.server.json'
        if state_file.exists():
            state_file.unlink()
        env = dict(os.environ, QT_QPA_PLATFORM='offscreen',
                   DOJO_OPENCODE_BIN=str(self.root / 'coach-stub.py'),
                   DOJO_ASSISTANT_TIMEOUT_MS='10000', DOJO_ASSISTANT_MODEL='fixture')
        judge = REPO / 'build/judge/judge'
        if not judge.exists():
            judge = REPO / 'judge/build/judge'
        env['DOJO_JUDGE_BIN'] = str(getattr(self, 'judge_bin', judge))
        self.log = (self.root / 'app.log').open('ab')
        self.process = subprocess.Popen([str(APP)], cwd=self.root, env=env, stdout=self.log, stderr=self.log)
        deadline = time.monotonic() + 12
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                raise RuntimeError((self.root / 'app.log').read_text())
            try:
                state = json.loads(state_file.read_text())
                self.url = state['url'].rstrip('/')
                if self.request('/api/ring/status').get('ok'):
                    return self
            except (OSError, ValueError, KeyError):
                pass
            time.sleep(.03)
        raise RuntimeError('Isolated app did not start: ' + (self.root / 'app.log').read_text())

    def stop(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=8)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=3)
        if self.log:
            self.log.close()
            self.log = None

    def close(self):
        self.stop()
        self.temp.cleanup()

    def request(self, path, data=None, timeout=15):
        request = urllib.request.Request(self.url + path,
            data=None if data is None else json.dumps(data).encode(),
            headers={'Content-Type': 'application/json'})
        with urllib.request.urlopen(request, timeout=timeout) as response:
            return json.load(response)

    def finish_job(self, response, timeout=40):
        if not response.get('jobId'):
            return response
        job_id = response['jobId']
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            result = self.request('/api/assistant/job')
            if result.get('jobId') == job_id and result.get('state') != 'running':
                return result
            time.sleep(.04)
        raise AssertionError('Job never finished: ' + str(self.request('/api/assistant/job')))


if __name__ == '__main__':
    fixture = Workspace()

    def exit_owned(*_):
        raise SystemExit(0)

    signal.signal(signal.SIGTERM, exit_owned)
    signal.signal(signal.SIGINT, exit_owned)
    try:
        fixture.start()
        print(json.dumps({'url': fixture.url, 'root': str(fixture.root)}), flush=True)
        while True:
            signal.pause()
    finally:
        fixture.close()
