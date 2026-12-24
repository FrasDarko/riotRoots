"""Exercise the status API in memory without a listening socket or the user's build logs."""
from io import BytesIO
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import monitor


class Client:
    def __init__(self, path, key, origin):
        headers = f'Host: 127.0.0.1:8792\r\nAuthorization: Bearer {key}\r\nOrigin: {origin}\r\n'
        self.request = BytesIO(f'GET {path} HTTP/1.0\r\n{headers}\r\n'.encode())
        self.response = BytesIO()

    def makefile(self, *args):
        return self.request

    def sendall(self, data):
        self.response.write(data)


class MonitorTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / 'build/atlas'
        self.args = SimpleNamespace(phase=10, state='running', note='Testing', track=['tests'], runtime=False)
        self.origin = 'http://127.0.0.1:8792'
        overrides = patch.multiple(monitor, create=True, root=self.root, status=self.root/'progress.json',
                                   host='127.0.0.1:8792', origin=self.origin, bearer=b'Bearer test',
                                   page=b'ATLAS', args=self.args)
        overrides.start()
        self.addCleanup(overrides.stop)
        monitor.update(self.args)

    def get(self, path='/status', key='test', origin=None, status=200):
        client = Client(path, key, origin or self.origin)
        monitor.Handler(client, ('127.0.0.1', 12345), None)
        headers, body = client.response.getvalue().split(b'\r\n\r\n', 1)
        self.assertIn(f' {status} '.encode(), headers.splitlines()[0])
        return body

    def test_authentication(self):
        self.assertEqual(self.get('/', key=''), b'ATLAS')
        self.get(key='bad', status=403)
        self.get(origin='https://invalid.example', status=403)
        self.get('/tests.log', status=404)
        self.get('/../CMakeLists.txt', status=404)
        self.assertIsNone(monitor.counter('../outside'))

    def test_only_counters(self):
        (self.root/'tests.log').write_text('private line\n[4/9] Linking executable /workspace/private/game\n'
                                           'Build exit code 1\n')
        body = self.get()
        self.assertNotIn(b'private', body)
        item, = json.loads(body)['tracks']
        self.assertEqual((item['label'], item['done'], item['total']), ('game', 4, 9))
        self.assertTrue(item['finished'] and item['error'])

    def test_runtime_requires_opt_in(self):
        folder = self.root.parents[1] / 'atlas-captures'
        folder.mkdir()
        (folder/'live.json').write_text(json.dumps(dict(world=1, frame=3, tick=4, work_ms=1.5,
                                                         draws=5, active=2, dropped=0, private='hidden')))
        self.assertNotIn('runtime', json.loads(self.get()))
        self.args.runtime = True
        live = json.loads(self.get())['runtime']
        self.assertEqual(live['active'], 2)
        self.assertNotIn('private', live)


if __name__ == '__main__':
    unittest.main()
