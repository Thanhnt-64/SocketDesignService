#!/usr/bin/env python3
"""Trace Studio: dependency-free, JSONL viewer and terminal filter."""
import argparse
from collections import Counter, deque
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import stat as stat_module
from pathlib import Path
import re
import sys
import threading
import time
from urllib.parse import parse_qs, urlsplit

LEVELS = {'TRACE': 0, 'DEBUG': 1, 'INFO': 2, 'WARN': 3, 'ERROR': 4}
ASSETS = Path(__file__).with_suffix('')
LOG_NAME = re.compile(r'.*\.(?:jsonl|ndjson|log)(?:\.\d+)?$')
MAX_LINE = 128 * 1024

def date(value):
    parsed = datetime.fromisoformat(value.replace('Z', '+00:00'))
    if parsed.tzinfo is None:
        parsed = parsed.replace(tzinfo=timezone.utc)
    return parsed.astimezone(timezone.utc)

def normalize(row):
    if not isinstance(row, dict) or not isinstance(row.get('message'), str):
        raise ValueError('record must have a message')
    if not isinstance(row.get('timestamp'), str):
        raise ValueError('timestamp must be a string')
    json.dumps(row, allow_nan=False)
    when = date(row['timestamp'])
    level = str(row['level']).upper()
    if level not in LEVELS or not row.get('service') :
        raise ValueError('missing log fields')
    out = {key: value for key, value in row.items() if not key.startswith('_')}
    out.update(timestamp=when.isoformat(timespec='milliseconds').replace('+00:00', 'Z'), level=level,
               service=str(row['service']), module=str(row.get('module', 'SocketTest')))
    for key in ('caller', 'request', 'source', 'destination', 'service_id', 'operation', 'tid', 'class', 'component', 'function', 'file'):
        if key in out:
            out[key] = str(out[key])
    for key in ('line', 'pid'):
        if key in out and not isinstance(out[key], (str, int)):
            out[key] = str(out[key])
    out['_time'] = when.timestamp()
    micros = row.get('time_us')
    if isinstance(micros, int) and abs(micros) < 2**53 and abs(micros/1e6-out['_time']) < 1:
        out['_time'] = micros/1e6
    out['_search'] = ' '.join(str(value) for key, value in out.items() if not key.startswith('_')).casefold()
    return out

def public(row):
    return {key: value for key, value in row.items() if not key.startswith('_') or key in ('_id', '_file', '_offset')}

def matching(row, query):
    for arg, field in (('service', 'service'), ('module', 'module'), ('level', 'level')):
        values = query.get(arg, [])
        if values and row[field] not in values:
            return False
    if query.get('min_level') and LEVELS[row['level']] < LEVELS[query['min_level'][0]]:
        return False
    if query.get('q') and query['q'][0].casefold() not in row['_search']:
        return False
    for field in ('caller', 'request', 'pid', 'tid'):
        if query.get(field) and str(row.get(field, '')) != query[field][0]:
            return False
    if query.get('after') and row['_time'] < date(query['after'][0]).timestamp():
        return False
    if query.get('before') and row['_time'] > date(query['before'][0]).timestamp():
        return False
    return True

def validate_query(query):
    for level in query.get('level', []) + query.get('min_level', []):
        if level not in LEVELS:
            raise ValueError('unknown level')
    for field in ('after', 'before', 'since'):
        if query.get(field):
            date(query[field][0])
    for field in ('limit', 'cursor'):
        if query.get(field) and not re.fullmatch(r'\d{1,18}', query[field][0]):
            raise ValueError('invalid ' + field)
    if len(query.get('q', [''])[0]) > 1024:
        raise ValueError('search is limited to 1024 characters')

class Index:
    def __init__(self, paths, capacity=50000, tail_bytes=2*1024*1024, max_files=256, max_bytes=64*1024*1024):
        self.paths = [Path(p).resolve() for p in paths]
        self.capacity = capacity
        self.tail_bytes = tail_bytes
        self.max_files = max_files
        self.max_bytes = max_bytes
        self.bytes = 0
        self.rows = deque(maxlen=capacity)
        self.states = {}
        self.sequence = self.invalid = self.evicted = self.oversized = 0
        self.tail_skipped = 0
        self.skipped_files = 0
        self.lock = threading.RLock()
        self.catching_up = False
        self.next_file = 0
        self.files = []
        self.revision = 0

    def discover(self, unlimited=False):
        paths = []
        for root in self.paths:
            if root.is_dir():
                paths.extend(p for p in root.iterdir() if not p.is_symlink() and p.is_file() and LOG_NAME.fullmatch(p.name))
            elif root.is_file() and not root.is_symlink():
                paths.append(root)
        files = []
        for path in set(paths):
            try:
                stat = path.stat()
                files.append((stat.st_mtime_ns, str(path), stat))
            except OSError:
                pass
        files.sort()
        self.skipped_files = max(0, len(files)-self.max_files)
        return files if unlimited else files[-self.max_files:]

    def clear(self):
        """Erase contents in place so running append writers retain their file handles.

        Clear every recognized log, including files outside the indexing window.
        Never follow symlinks or touch unrelated files.
        """
        with self.lock:
            erased, failures = set(), {}
            # Rediscover after each pass to catch files renamed by a rotating writer.
            for _ in range(3):
                pending = [(name, info) for _, name, info in self.discover(unlimited=True)
                           if (info.st_dev, info.st_ino) not in erased]
                if not pending:
                    break
                for name, expected in pending:
                    key = (expected.st_dev, expected.st_ino)
                    try:
                        fd = os.open(name, os.O_WRONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
                        try:
                            opened = os.fstat(fd)
                            if not stat_module.S_ISREG(opened.st_mode) or (
                                opened.st_dev, opened.st_ino) != key:
                                raise OSError('File changed during clear; retry')
                            os.ftruncate(fd, 0)
                            erased.add(key)
                        finally:
                            os.close(fd)
                    except OSError as error:
                        failures[key] = str(error)
            errors = [dict(file=Path(name).name,
                           error=failures.get((info.st_dev, info.st_ino),
                                              'File changed during clear; retry'))
                      for _, name, info in self.discover(unlimited=True)
                      if (info.st_dev, info.st_ino) not in erased]
            self.rows.clear()
            self.states.clear()
            self.bytes = self.invalid = self.evicted = self.oversized = 0
            self.tail_skipped = self.skipped_files = self.next_file = 0
            self.catching_up = False
            self.files = []
            self.revision += 1
            return dict(cleared=len(erased), errors=errors, revision=self.revision)

    def scan(self):
        """Bound each pass to 8 MiB; use inode identities across rename/rotation."""
        with self.lock:
            discovered = self.discover()
            self.files = [Path(path).name for _, path, _ in discovered]
            alive = {(stat.st_dev, stat.st_ino) for _, _, stat in discovered}
            self.states = {key: value for key, value in self.states.items() if key in alive}
            self.catching_up = False
            budget = 8*1024*1024
            if not discovered:
                return False
            start = self.next_file % len(discovered)
            ordered = discovered[start:] + discovered[:start]
            visited = 0
            for _, name, stat in ordered:
                if budget <= 0:
                    self.catching_up = True
                    break
                visited += 1
                key = (stat.st_dev, stat.st_ino)
                state = self.states.get(key)
                try:
                    with open(name, 'rb') as stream:
                        # Identity + prefix detect rename, inode reuse and copy/truncate/regrow.
                        opened = __import__('os').fstat(stream.fileno())
                        if (opened.st_dev, opened.st_ino) != key:
                            continue
                        prefix = stream.read(1024)
                        if (state is None or opened.st_size < state['position'] or
                            not prefix.startswith(state.get('signature', b''))):
                            start_at = max(0, opened.st_size-self.tail_bytes) if self.tail_bytes else 0
                            self.tail_skipped += start_at
                            state = dict(position=start_at, buffer=b'', discard=start_at > 0, start=start_at)
                            self.states[key] = state
                        state['signature'] = prefix
                        amount = min(budget, 1024*1024, max(0, opened.st_size-state['position']))
                        if not amount:
                            continue
                        stream.seek(state['position'])
                        data = stream.read(amount)
                except OSError:
                    continue
                budget -= len(data)
                state['position'] += len(data)
                block = state['buffer'] + data
                offset = state['start']
                parts = block.split(b'\n')
                for line in parts[:-1]:
                    size = len(line)+1
                    if state['discard']:
                        state['discard'] = False
                    elif len(line) > MAX_LINE:
                        self.invalid += 1
                        self.oversized += 1
                    elif line.strip():
                        try:
                            row = normalize(json.loads(line))
                            self.sequence += 1
                            row.update(_id=self.sequence, _file=Path(name).name, _offset=offset)
                            row['_weight'] = len(line)+1024  # encoded text + estimated metadata/search overhead
                            while self.rows and (len(self.rows) >= self.capacity or self.bytes+row['_weight'] > self.max_bytes):
                                self.bytes -= self.rows.popleft()['_weight']
                                self.evicted += 1
                            if row['_weight'] <= self.max_bytes:
                                self.rows.append(row)
                                self.bytes += row['_weight']
                            else:
                                self.evicted += 1
                        except (ValueError, KeyError, TypeError, OverflowError, UnicodeError, RecursionError):
                            self.invalid += 1
                    offset += size
                remainder = parts[-1]
                if len(remainder) > MAX_LINE:
                    if not state['discard']:
                        self.invalid += 1
                        self.oversized += 1
                    state['discard'] = True
                    offset += len(remainder)
                    remainder = b''
                state['buffer'] = remainder
                state['start'] = offset
                if state['position'] < stat.st_size:
                    self.catching_up = True
            self.next_file = (start+visited) % len(discovered)
            return self.catching_up

    def query(self, query, export=False):
        validate_query(query)
        with self.lock:
            self.scan()
            snapshot = list(self.rows)
            if query.get('since'):
                boundary = date(query['since'][0]).timestamp()
                snapshot = [row for row in snapshot if row['_time'] >= boundary]
            selected = [row for row in snapshot if matching(row, query)]
            limit = min(5000, max(1, int(query.get('limit', ['500'])[0])))
            cursor = int(query.get('cursor', ['0'])[0])
            more = False
            if export:
                records = sorted(selected, key=lambda r: (r['_time'], r['_id']))
                next_cursor = self.sequence
            elif cursor:
                fresh = [row for row in selected if row['_id'] > cursor]
                records = fresh[:limit]
                more = len(fresh) > limit
                next_cursor = records[-1]['_id'] if more else self.sequence
            else:
                records = sorted(selected, key=lambda r: (r['_time'], r['_id']))[-limit:]
                next_cursor = self.sequence
            services = Counter(row['service'] for row in snapshot)
            modules = Counter(row['module'] for row in snapshot)
            levels = Counter(row['level'] for row in snapshot)
            oldest = snapshot[0]['_id'] if snapshot else self.sequence
            return dict(revision=self.revision, records=[public(row) for row in records], cursor=next_cursor, has_more=more,
                        now=datetime.now(timezone.utc).isoformat(), total=len(snapshot), indexed_bytes=self.bytes, matched=len(selected), services=dict(sorted(services.items())),
                        modules=dict(sorted(modules.items())), levels=dict(levels), files=self.files,
                        invalid=self.invalid, evicted=self.evicted, oversized=self.oversized,
                        skipped_files=self.skipped_files, tail_skipped_bytes=self.tail_skipped, catching_up=self.catching_up,
                        gap=bool(cursor and cursor < oldest-1), root=', '.join(map(str, self.paths)))

class Server(ThreadingHTTPServer):
    daemon_threads = True
    def __init__(self, address, index):
        self.index = index
        super().__init__(address, Handler)

class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, code, body, content_type, headers=None):
        self.send_response(code)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Content-Security-Policy', "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; connect-src 'self'; img-src 'self' data:; base-uri 'none'; frame-ancestors 'none'")
        for key, value in (headers or {}).items():
            self.send_header(key, value)
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def do_POST(self):
        if self.path != '/api/clear':
            self.reply(404, b'Not found', 'text/plain')
            return
        # A custom same-origin request prevents cross-site form submissions from deleting logs.
        origin = self.headers.get('Origin')
        if (self.headers.get('X-Trace-Studio') != '1' or
            origin and urlsplit(origin).netloc != self.headers.get('Host')):
            self.reply(403, b'{"error":"Same-origin Trace Studio request required"}', 'application/json')
            return
        try:
            data = self.server.index.clear()
        except OSError:
            self.reply(500, b'{"error":"Cannot clear log directory"}', 'application/json')
            return
        self.reply(200 if not data['errors'] else 500,
                   json.dumps(data).encode(), 'application/json')

    def do_GET(self):
        parsed = urlsplit(self.path)
        try:
            if parsed.path == '/api/health':
                self.reply(200, b'{"ok":true}', 'application/json')
            elif parsed.path in ('/api/records', '/api/export'):
                query = parse_qs(parsed.query, max_num_fields=128)
                exported = parsed.path == '/api/export'
                data = self.server.index.query(query, export=exported)
                if exported:
                    body = ''.join(json.dumps(row, ensure_ascii=True)+'\n' for row in data['records']).encode()
                    self.reply(200, body, 'application/x-ndjson; charset=utf-8', {'Content-Disposition': 'attachment; filename="filtered-logs.jsonl"'})
                else:
                    self.reply(200, json.dumps(data, ensure_ascii=True).encode(), 'application/json; charset=utf-8')
            elif parsed.path in ('/', '/app.js', '/style.css'):
                name, kind = {'/': ('index.html', 'text/html'), '/app.js': ('app.js', 'text/javascript'), '/style.css': ('style.css', 'text/css')}[parsed.path]
                self.reply(200, (ASSETS/name).read_bytes(), kind+'; charset=utf-8')
            else:
                self.reply(404, b'Not found', 'text/plain')
        except (ValueError, KeyError, TypeError, OverflowError) as error:
            self.reply(400, json.dumps({'error': str(error)}).encode(), 'application/json')
        except OSError:
            self.reply(500, b'{"error":"Log file unavailable"}', 'application/json')

def module_color(module):
    value = 2166136261
    for byte in module.encode():
        value = ((value ^ byte)*16777619) & 0xffffffff
    return [75, 114, 213, 221, 81, 208, 141, 203][value % 8]

def terminal(row, color):
    line = (f"{row['timestamp']} {row['level']:5} {row['service']} "
            f"{row.get('class', row.get('component', ''))} {row.get('function', '')}:{row.get('line', '')} "
            f"pid={row.get('pid', '')} tid={row.get('tid', '')}")
    if 'request' in row:
        line += f" caller={row.get('caller', '')} req={row['request']}"
    # Do not allow imported messages to inject terminal escape sequences/newlines.
    message = str(row['message']).replace('\x1b', '\\x1b').replace('\r', '\\r').replace('\n', '\\n')
    line += ' ' + message
    line = ''.join(c if ord(c) >= 32 and ord(c) != 127 else f'\\x{ord(c):02x}' for c in line)
    line = line.encode('utf-8', 'backslashreplace').decode('utf-8')
    return f'\x1b[38;5;{module_color(row["service"])}m{line}\x1b[0m' if color else line

def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    serve = sub.add_parser('serve', help='open the local web viewer')
    serve.add_argument('directory', nargs='?', default='logs')
    serve.add_argument('--host', default='127.0.0.1')
    serve.add_argument('--port', type=int, default=8765)
    serve.add_argument('--max-records', type=int, default=50000)
    serve.add_argument('--max-files', type=int, default=256)
    serve.add_argument('--tail-bytes', type=int, default=2*1024*1024, help='initial bytes per file; 0 reads from start')
    show = sub.add_parser('show', help='filter files/directories in the terminal')
    show.add_argument('paths', nargs='+')
    for key in ('service', 'module', 'level'):
        show.add_argument('--'+key, action='append', default=[])
    show.add_argument('--min-level', choices=LEVELS)
    show.add_argument('-q', '--search', default='')
    for key in ('caller', 'request', 'after', 'before', 'pid', 'tid'):
        show.add_argument('--'+key)
    show.add_argument('--limit', type=int, default=500)
    show.add_argument('--max-records', type=int, default=100000)
    show.add_argument('--max-files', type=int, default=256)
    show.add_argument('--json', action='store_true', help='export matching records as JSONL')
    show.add_argument('--color', choices=('auto', 'always', 'never'), default='auto')
    show.add_argument('-f', '--follow', action='store_true')
    for command in (serve, show):
        command.add_argument('--max-index-mib', type=int, default=64)
    args = parser.parse_args(argv)
    if not 1 <= args.max_index_mib <= 1024:
        parser.error('--max-index-mib must be 1..1024')
    if not 1 <= args.max_records <= 500000:
        parser.error('--max-records must be 1..500000')
    if args.command == 'serve':
        if not 1 <= args.max_files <= 4096 or not 0 <= args.tail_bytes <= 64*1024*1024:
            parser.error('invalid --max-files or --tail-bytes')
        server = Server((args.host, args.port), Index([args.directory], args.max_records, tail_bytes=args.tail_bytes, max_files=args.max_files, max_bytes=args.max_index_mib*1024*1024))
        print(f'Trace Studio: http://{args.host}:{server.server_port}  logs={Path(args.directory).resolve()}', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            server.server_close()
        return 0
    query = {key: getattr(args, key) for key in ('service', 'module', 'level')}
    query.update(q=[args.search], limit=[str(args.limit)])
    for key in ('min_level', 'caller', 'request', 'after', 'before', 'pid', 'tid'):
        if getattr(args, key):
            query[key] = [getattr(args, key)]
    try:
        validate_query(query)
    except ValueError as error:
        parser.error(str(error))
    if not 1 <= args.max_files <= 4096:
        parser.error('--max-files must be 1..4096')
    index = Index(args.paths, args.max_records, tail_bytes=0, max_files=args.max_files, max_bytes=args.max_index_mib*1024*1024)
    for _ in range(1024):
        if not index.scan():
            break
    use_color = args.color == 'always' or args.color == 'auto' and sys.stdout.isatty()
    try:
        while True:
            result = index.query(query, export=args.json and not args.follow)
            for row in result['records']:
                print(json.dumps(row, ensure_ascii=True) if args.json else terminal(row, use_color), flush=True)
            if not args.follow:
                if result['invalid']:
                    print(f"Skipped {result['invalid']} incomplete/invalid records", file=sys.stderr)
                if result['evicted']:
                    print(f"Window limit: {result['evicted']} older records evicted; increase --max-records", file=sys.stderr)
                if result['skipped_files']:
                    print(f"File limit: {result['skipped_files']} older files excluded; increase --max-files", file=sys.stderr)
                if result['catching_up']:
                    print('More file data remains beyond this scan budget', file=sys.stderr)
                break
            query['cursor'] = [str(result['cursor'])]
            if not result['has_more']:
                time.sleep(.5)
    except KeyboardInterrupt:
        pass
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
