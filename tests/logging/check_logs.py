import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

binary=Path(sys.argv[1]).resolve()
for mode in ('normal','rotate','pressure','disabled','encoding','off','metadata'):
    with tempfile.TemporaryDirectory() as directory:
        env={k:v for k,v in os.environ.items() if not k.startswith('IPC_LOG_')}
        result=subprocess.run([str(binary),mode,directory],capture_output=True,text=True,env=env,timeout=20,check=True)
        written,dropped=map(int,result.stdout.split())
        files=list(Path(directory).glob('*.jsonl*'))
        records=[json.loads(line) for p in files for line in p.read_text().splitlines()]
        if mode=='off':
            assert not records and not files and written==0 and dropped==0
            print('PASS logger off: no file or writer output')
            continue
        assert records,mode
        for row in records:
            assert row['timestamp'].endswith('Z') and (mode=='metadata' or row['class']=='Worker' or row['class']=='Logger')
            assert '\x1b' not in row['message']
            assert isinstance(row['line'],int) and row['pid']>0 and row['tid']
        submitted=[r for r in records if r['seq']]
        if mode=='metadata':
            assert len(records)==3 and written==3 and dropped==0
            assert [(r['service'], r['class']) for r in records] == [
                ('test_metadata', 'Worker'), ('custom_service', 'CustomClass'), ('test_metadata', 'Unknown')]
            assert all(r['module']=='SocketTest' and r['function'] and r['line']>0 for r in records)
            assert records[1]['caller']=='2' and records[1]['request']=='37'
            assert records[0]['message']=='Process default 7' and records[1]['message']=='Custom metadata 42'
        elif mode=='normal':
            assert len(submitted)==800 and written==800 and dropped==0
            assert len({r['tid'] for r in submitted})==4
            assert {int(r['request']) for r in submitted}==set(range(1,801))
            assert all(r['caller']=='18446744073709551615' for r in submitted)
            assert all('tiếng Việt' in r['message'] and '\n' in r['message'] for r in submitted)
        elif mode=='rotate':
            assert len(files)<=3 and len(files)>1
            assert max(r['seq'] for r in submitted)==60
            assert all(p.stat().st_size<=2048 for p in files)
        elif mode=='pressure':
            assert len(submitted)+dropped==8000
            if dropped: assert any(r['class']=='Logger' and r['level']=='WARN' for r in records)
        elif mode=='encoding':
            assert len(records)==2 and 'tiếng Việt' in records[0]['message'] and '\ufffd' in records[0]['message']
            assert records[1]['message'].endswith('[truncated]') and '\ufffd' in records[1]['message']
        else:
            assert len(records)==1 and records[0]['level']=='ERROR'
        print(f'PASS logger {mode}: {len(records)} retained records, {dropped} dropped')
