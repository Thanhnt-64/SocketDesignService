#!/usr/bin/env python3
"""Three real processes, real Driver V1, no test router or direct service links."""
import pathlib
import json
import os
import queue
import signal
import subprocess
import sys
import threading
import time

build = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'build').resolve()
children = []
log_dir = build / "integration-logs"

def start(name, *args):
    env = {**os.environ, 'IPC_LOG_DIR': str(log_dir), 'IPC_LOG_LEVEL': 'DEBUG', 'IPC_LOG_CONSOLE': '0'}
    p = subprocess.Popen([str(build / name), *map(str, args)], env=env, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True)
    p.lines, p.events = [], queue.Queue()
    def read():
        for line in p.stdout:
            p.lines.append(line.rstrip())
            p.events.put(line.rstrip())
    p.reader = threading.Thread(target=read, daemon=True)
    p.reader.start()
    children.append(p)
    return p

def wait_line(p, prefix, timeout=10):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            line = p.events.get(timeout=min(.2, max(.01, deadline-time.monotonic())))
            if line.startswith(prefix):
                return line
        except queue.Empty:
            if p.poll() is not None:
                break
    raise AssertionError(f'missing {prefix}: {p.lines}')

def finish(p, timeout=10):
    status = p.wait(timeout=timeout)
    p.reader.join(timeout=2)
    assert status == 0, (status, p.lines)

try:
    driver = start('driver', 0)
    port = int(wait_line(driver, 'READY driver ').split()[-1])
    provider = start('service_b', port)
    wait_line(provider, 'READY service_b ')
    client = start('service_a', port)
    wait_line(client, 'PASS service_a ')
    finish(client)
    print('PASS three-process API, reverse API, event -> Handler/Looper, unsubscribe')

    observer = start('service_a', port, '--linger', 'observer')
    wait_line(observer, 'SUBSCRIBED ')
    observer.kill()
    assert observer.wait(timeout=5) == -signal.SIGKILL, observer.lines
    deadline = time.monotonic() + 5
    while True:
        probe = start('service_a', port, '--count', 'probe')
        count = int(wait_line(probe, 'COUNT ').split()[-1])
        finish(probe)
        if count == 0:
            break
        assert time.monotonic() < deadline, 'Service B leaked subscriber after disconnect'
        time.sleep(.05)
    print('PASS SIGKILL subscriber -> Driver PeerDisconnected -> Service B cleanup')

    provider.send_signal(signal.SIGTERM)
    finish(provider)
    replacement = start('service_b', port)
    wait_line(replacement, 'READY service_b ')
    again = start('service_a', port, '--test', 'again')
    wait_line(again, 'PASS service_a ')
    finish(again)
    print('PASS provider restart with same name and fresh endpoint identity')
    replacement.send_signal(signal.SIGTERM)
    finish(replacement)
    driver.send_signal(signal.SIGTERM)
    finish(driver)
    print('PASS graceful service/Driver shutdown')
    for p in children:
        p.reader.join(timeout=2)
        assert not any('WARNING: ThreadSanitizer' in line or 'ERROR: AddressSanitizer' in line or 'runtime error:' in line for line in p.lines), p.lines
    records=[]
    for child in children:
        files=list(log_dir.glob(f'*-{child.pid}-*.jsonl*'))
        assert files, f'missing file logs for PID {child.pid}'
        for path in files:
            for raw in path.read_bytes().splitlines(keepends=True):
                if not raw.endswith(b'\n') and child.returncode == -signal.SIGKILL:
                    continue  # A killed writer may leave a partial last line.
                record=json.loads(raw)
                assert record['pid']==child.pid and record['class'] and record['function'] and record['line']>0
                assert record['timestamp'].endswith('Z') and record['tid']
                records.append(record)
    assert {record['module'] for record in records} == {'SocketTest'}
    expected={'Driver','Endpoint','Stub','TcpConnection','TcpListener','Looper','ServiceB'}
    classes={record['class'] for record in records}
    assert expected<=classes, expected-classes
    correlations={}
    for record in records:
        if record.get('request','0')!='0' and record.get('caller','0')!='0':
            key=(record['caller'],record['request'])
            correlations.setdefault(key,set()).add(record['service'])
    assert any({'driver','service_a','service_b'}<=services for services in correlations.values())
    stubs=[record for record in records if record['class']=='Stub' and 'caller' in record]
    assert stubs and all(record['destination']!='0' and record['service_id']!='0' for record in stubs)
    print(f'PASS file logging: {len(records)} valid JSONL records, all layers and cross-process caller/request correlation')

finally:
    for p in reversed(children):
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(timeout=5)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(timeout=5)
