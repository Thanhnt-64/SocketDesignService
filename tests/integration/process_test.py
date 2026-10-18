#!/usr/bin/env python3
"""Three real processes, real Driver V1, no test router or direct service links."""
import pathlib
import queue
import signal
import subprocess
import sys
import threading
import time

build = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else 'build').resolve()
children = []

def start(name, *args):
    p = subprocess.Popen([str(build / name), *map(str, args)], stdout=subprocess.PIPE,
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
finally:
    for p in reversed(children):
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(timeout=5)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait(timeout=5)
