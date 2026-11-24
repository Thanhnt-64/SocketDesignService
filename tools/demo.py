#!/usr/bin/env python3
"""Run Driver, A/B and Trace Studio together; Ctrl+C stops owned processes."""
import argparse
import os
from pathlib import Path
import queue
import signal
import subprocess
import sys
import threading
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', default='build')
    parser.add_argument('--log-dir', default='logs')
    parser.add_argument('--port', type=int, default=8765, help='Trace Studio port')
    args = parser.parse_args()
    build = Path(args.build_dir).resolve()
    logs = Path(args.log_dir).resolve()
    for name in ('driver', 'service_a', 'service_b'):
        if not (build / name).is_file():
            parser.error(f'Missing {build / name}; build with make driver services first')
    logs.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, IPC_LOG_DIR=str(logs),
               IPC_LOG_LEVEL=os.environ.get('IPC_LOG_LEVEL', 'DEBUG'), IPC_LOG_CONSOLE='0')
    children = []

    def start(label, command):
        process = subprocess.Popen(command, env=env, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True, start_new_session=True)
        children.append(process)
        events = queue.Queue()

        def read():
            for line in process.stdout:
                print(f'[{label}] {line.rstrip()}', flush=True)
                events.put(line.rstrip())
            events.put(None)
        threading.Thread(target=read, daemon=True).start()
        return process, events

    def ready(child, prefix):
        process, events = child
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            try:
                line = events.get(timeout=.2)
            except queue.Empty:
                continue
            if line is None:
                raise RuntimeError(f'Process {process.args[0]} exited before {prefix}')
            if line.startswith(prefix):
                return line
        raise RuntimeError(f'Timed out waiting for {prefix}')

    def stop_signal(signum, frame):
        raise KeyboardInterrupt

    previous = signal.signal(signal.SIGTERM, stop_signal)
    try:
        viewer = start('logview', [sys.executable, str(Path(__file__).with_name('logview.py')),
                                  'serve', str(logs), '--port', str(args.port)])
        ready(viewer, 'Trace Studio:')
        driver = start('driver', [str(build / 'driver'), '0'])
        port = ready(driver, 'READY driver ').split()[-1]
        provider = start('service_b', [str(build / 'service_b'), port])
        ready(provider, 'READY service_b ')
        client = start('service_a', [str(build / 'service_a'), port, '--linger', 'observer'])
        ready(client, 'SUBSCRIBED ')
        print(f'Open http://localhost:{args.port} | logs: {logs} | Ctrl+C to stop all', flush=True)
        while True:
            for process in children:
                if process.poll() is not None:
                    raise RuntimeError(f'{process.args[0]} exited with {process.returncode}')
            time.sleep(.2)
    except KeyboardInterrupt:
        return 0
    except (OSError, RuntimeError) as error:
        print(f'demo: {error}', file=sys.stderr)
        return 1
    finally:
        for process in reversed(children):
            if process.poll() is None:
                process.terminate()
        for process in reversed(children):
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        signal.signal(signal.SIGTERM, previous)


if __name__ == '__main__':
    sys.exit(main())
