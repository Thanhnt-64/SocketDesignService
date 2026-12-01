"""Clear files held open by the real C++ logger, including after rotation."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools.logview import Index

with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    env = {k: v for k, v in os.environ.items() if not k.startswith('IPC_LOG_')}
    process = subprocess.Popen([str(Path(sys.argv[1]).resolve()), 'clear', directory],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, env=env)
    try:
        index = Index([root], tail_bytes=0)
        for round_number in range(3):
            assert process.stdout.readline().strip() == f'READY {round_number}'
            files = list(root.glob('*.jsonl*'))
            assert len(files) > 1, 'rotation not exercised'
            records = [json.loads(line) for path in files for line in path.read_text().splitlines()]
            assert records and all(r['message'].startswith(f'round={round_number} ') for r in records)
            assert max(path.stat().st_size for path in files) <= 2048
            assert index.query({})['total'] > 0
            result = index.clear()
            assert not result['errors'], result
            assert all(path.read_bytes() == b'' for path in files)
            assert index.query({})['total'] == 0
            assert Index([root], tail_bytes=0).query({})['total'] == 0
            process.stdin.write('continue\n')
            process.stdin.flush()
        assert process.wait(timeout=10) == 0, process.stderr.read()
        print('PASS permanent clear: real logger remains writable across repeated clear/rotation')
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
