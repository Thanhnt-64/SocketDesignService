import contextlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest import mock
import urllib.error
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools import logview


def record(message='ready', service='driver', module='rpc', **extra):
    row = dict(timestamp='2026-11-24T03:00:00.123Z', level='INFO', service=service,
               module=module, message=message)
    row.update(extra)
    return row

def line(**kwargs):
    return json.dumps(record(**kwargs), ensure_ascii=False)+'\n'

class IndexTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.file = self.root/'driver.jsonl'
        self.index = logview.Index([self.root], tail_bytes=0)
    def tearDown(self):
        self.temp.cleanup()
    def test_fresh_view_filters_facets_export_and_new_appends(self):
        self.file.write_text(line(message='old', service='driver'))
        query = {'since': ['2026-11-24T04:00:00Z']}
        self.assertEqual(self.index.query(query)['total'], 0)
        with self.file.open('a') as stream:
            stream.write(line(message='new', service='service_b', timestamp='2026-11-24T04:00:01Z'))
        data = self.index.query(query)
        self.assertEqual(data['total'], 1)
        self.assertEqual(data['services'], {'service_b': 1})
        self.assertEqual([r['message'] for r in self.index.query(query, export=True)['records']], ['new'])
        self.assertEqual(self.index.query({})['total'], 2)
        self.assertEqual(len(self.file.read_text().splitlines()), 2)
        with self.assertRaises(ValueError):
            self.index.query({'since': ['invalid']})

    def test_filters_trace_and_unicode(self):
        rows=[record('đăng ký',caller='18446744073709551615',request='37'),
              record('connected','service_b','transport'), record('timeout',level='ERROR')]
        self.file.write_text(''.join(json.dumps(row,ensure_ascii=False)+'\n' for row in rows))
        data=self.index.query({'module':['rpc'],'service':['driver'],'q':['ĐĂNG'],'caller':['18446744073709551615'],'request':['37']})
        self.assertEqual(data['matched'],1)
        self.assertEqual(data['records'][0]['caller'],'18446744073709551615')
        self.assertEqual(self.index.query({'min_level':['WARN']})['matched'],1)
        self.assertEqual(self.index.query({'after':['2026-11-25']})['matched'],0)
    def test_partial_append_rotation_and_regrow(self):
        content=line(message='first')
        self.file.write_text(content[:30])
        self.assertEqual(self.index.query({})['total'],0)
        with self.file.open('a') as stream:stream.write(content[30:])
        first=self.index.query({});self.assertEqual(first['total'],1)
        self.file.rename(self.root/'driver.jsonl.1')
        self.file.write_text(line(message='second'))
        new=self.index.query({'cursor':[str(first['cursor'])]})
        self.assertEqual([row['message'] for row in new['records']],['second'])
        self.assertEqual(self.index.query({})['total'],2)
        # Same inode can be rewritten to an even larger size between scans.
        self.file.write_text(line(message='replacement '+('x'*500)))
        self.assertEqual(self.index.query({})['total'],3)
    def test_invalid_oversized_and_eviction(self):
        self.file.write_text('not json\n'+json.dumps({'timestamp':{},'message':'bad'})+'\n'+
                             'x'*(logview.MAX_LINE+10)+'\n'+line(message='ok1')+line(message='ok2'))
        index=logview.Index([self.root],capacity=1,tail_bytes=0)
        data=index.query({})
        self.assertEqual(data['total'],1)
        self.assertEqual(data['evicted'],1)
        self.assertEqual(data['invalid'],3)
        self.assertEqual(data['oversized'],1)
        self.assertTrue(index.query({'cursor':['1']})['records'])
    def test_cursor_pagination_does_not_skip_matching_rows(self):
        self.file.write_text(''.join(line(message=str(i)) for i in range(5)))
        self.index.query({})
        data=self.index.query({'cursor':['1'],'limit':['2']})
        self.assertEqual([r['message'] for r in data['records']],['1','2'])
        self.assertTrue(data['has_more'])
        more=self.index.query({'cursor':[str(data['cursor'])],'limit':['2']})
        self.assertEqual([r['message'] for r in more['records']],['3','4'])
    def test_accounted_byte_budget(self):
        self.file.write_text(''.join(line(message='row '+str(i)) for i in range(20)))
        index=logview.Index([self.root],capacity=100,tail_bytes=0,max_bytes=3000)
        data=index.query({})
        self.assertLessEqual(data['indexed_bytes'],3000)
        self.assertLess(data['total'],20)
        self.assertGreater(data['evicted'],0)
    def test_symlinks_not_followed(self):
        outside=self.root/'outside.txt';outside.write_text(line(message='private'))
        (self.root/'link.jsonl').symlink_to(outside)
        self.assertEqual(self.index.query({})['total'],0)
    def test_clear_catches_rotation_during_discovery(self):
        self.file.write_text(line(message='old'))
        original_open = logview.os.open
        rotated = False
        def rotate_then_open(name, flags):
            nonlocal rotated
            if not rotated:
                rotated = True
                self.file.rename(self.root/'driver.jsonl.1')
                self.file.write_text(line(message='new file'))
            return original_open(name, flags)
        with mock.patch.object(logview.os, 'open', side_effect=rotate_then_open):
            result = self.index.clear()
        self.assertEqual(result['errors'], [])
        self.assertEqual(result['cleared'], 2)
        self.assertEqual(self.file.read_bytes(), b'')
        self.assertEqual((self.root/'driver.jsonl.1').read_bytes(), b'')

    def test_clear_erases_all_files_and_restarts_index(self):
        for i in range(5):
            (self.root/f'old{i}.jsonl.1').write_text(line(message='archive'))
        self.file.write_text(line(message='active'))
        unrelated = self.root/'notes.txt'
        unrelated.write_text('keep')
        outside = self.root/'outside.txt'
        outside.write_text('private')
        (self.root/'symlink.jsonl').symlink_to(outside)
        index = logview.Index([self.root], max_files=1)
        old = index.query({})
        result = index.clear()
        self.assertEqual(result['cleared'], 6)
        self.assertEqual(result['errors'], [])
        self.assertEqual(outside.read_text(), 'private')
        self.assertEqual(unrelated.read_text(), 'keep')
        self.assertTrue(all(p.stat().st_size == 0 for p in self.root.glob('*.jsonl*') if not p.is_symlink()))
        self.assertEqual(index.query({})['total'], 0)
        self.assertEqual(logview.Index([self.root]).query({})['total'], 0)
        with self.file.open('a') as writer:
            writer.write(line(message='fresh'))
        new = index.query({'cursor': [str(old['cursor'])]})
        self.assertEqual([r['message'] for r in new['records']], ['fresh'])
        self.assertGreater(new['revision'], old['revision'])

    def test_optional_legacy_module_and_service_colors(self):
        row = record()
        del row['module']
        normalized = logview.normalize(row)
        self.assertEqual(normalized['module'], 'SocketTest')
        a = logview.terminal(record(module='rpc'), True)
        b = logview.terminal(record(module='transport'), True)
        self.assertEqual(a, b)  # Color and visible fields depend on service, not module.

    def test_terminal_escapes_controls_and_color_is_stable(self):
        row=record('bad\x1b[2J\ntext',module='rpc\x1b[31m')
        plain=logview.terminal(row,False)
        self.assertNotIn('\x1b',plain)
        self.assertNotIn('\n',plain)
        self.assertIn('\x1b[38;5;',logview.terminal(record(),True))
        self.assertEqual(logview.module_color('rpc'),logview.module_color('rpc'))
    def test_cli_json_and_service_module_search(self):
        self.file.write_text(line(message='needle',service='service_a')+line(message='other'))
        tool=Path(logview.__file__)
        result=subprocess.run([sys.executable,str(tool),'show',str(self.root),'--service','service_a','--module','rpc','-q','needle','--json'],check=True,text=True,capture_output=True)
        self.assertEqual([json.loads(row)['message'] for row in result.stdout.splitlines()],['needle'])

class HttpTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.root=Path(self.temp.name)
        (self.root/'sample.jsonl').write_text(line(message='<script>alert(1)</script>')+line(message='other',service='service_b'))
        self.server=logview.Server(('127.0.0.1',0),logview.Index([self.root],tail_bytes=0))
        self.thread=threading.Thread(target=self.server.serve_forever);self.thread.start()
        self.url=f'http://127.0.0.1:{self.server.server_port}'
    def tearDown(self):
        self.server.shutdown();self.thread.join();self.server.server_close();self.temp.cleanup()
    def get(self,path):
        return urllib.request.urlopen(self.url+path,timeout=3)
    def test_clear_requires_explicit_same_origin_post(self):
        path = self.root/'sample.jsonl'
        def post(headers):
            request = urllib.request.Request(self.url+'/api/clear', data=b'', headers=headers, method='POST')
            return urllib.request.urlopen(request, timeout=3)
        for headers in ({}, {'X-Trace-Studio':'1', 'Origin':'https://other.example'}):
            with self.assertRaises(urllib.error.HTTPError) as error:
                post(headers)
            self.assertEqual(error.exception.code, 403)
            self.assertGreater(path.stat().st_size, 0)
        result = json.load(post({'X-Trace-Studio':'1', 'Origin':self.url}))
        self.assertEqual(result['cleared'], 1)
        self.assertEqual(path.read_bytes(), b'')
        self.assertEqual(json.load(self.get('/api/records'))['total'], 0)

    def test_api_export_assets_and_invalid_parameters(self):
        data=json.load(self.get('/api/records?service=driver&module=rpc'))
        self.assertEqual(data['matched'],1)
        self.assertEqual(data['records'][0]['message'],'<script>alert(1)</script>')
        export=self.get('/api/export?service=service_b')
        self.assertIn('attachment',export.headers['Content-Disposition'])
        self.assertEqual(json.loads(export.read())['service'],'service_b')
        for path in ('/','/app.js','/style.css'):
            response=self.get(path)
            self.assertEqual(response.status,200)
            self.assertIn("script-src 'self'",response.headers['Content-Security-Policy'])
        for path in ('/api/records?level=WRONG','/api/records?after=bad','/api/records?cursor=-1'):
            with self.assertRaises(urllib.error.HTTPError) as error:self.get(path)
            self.assertEqual(error.exception.code,400)
        with self.assertRaises(urllib.error.HTTPError) as error:self.get('/../../etc/passwd')
        self.assertEqual(error.exception.code,404)

if __name__=='__main__':unittest.main()
