#!/usr/bin/env python3
"""Optional UI QA: needs Playwright and installed Chromium; tool itself needs neither."""
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
from datetime import datetime, timedelta, timezone

sys.path.insert(0,str(Path(__file__).resolve().parents[2]))
from tools.logview import Index, Server
from playwright.sync_api import sync_playwright, expect


def row(service,module,message,request=None):
    out=dict(timestamp='2026-11-24T03:00:00.123Z',level='INFO',service=service,module=module,
             component='Endpoint',**{'class':'Endpoint'},function='receive',file='Endpoint.cpp',line=123,
             pid=42,tid='43',message=message)
    if request is not None:out.update(caller='2',request=request,source='2',destination='3')
    return out

with tempfile.TemporaryDirectory() as directory:
    root=Path(directory)
    (root/'artifacts').mkdir()
    records=[row('driver','driver','Forward request','37'),row('service_a','rpc','needle sent','37'),
             row('service_b','rpc','needle received','37'),row('service_b','subscription','Subscribed token=1'),
             row('service_b','transport','Frame received'),row('service_a','runtime','Event delivered'),
             row('driver','registry','Name registered'),row('service_b','service','Service running'),
             row('service_a','app','<img src=x onerror="window.injected=true">')]
    log=root/'session.jsonl'
    log.write_text(''.join(json.dumps(r)+'\n' for r in records))
    server=Server(('127.0.0.1',0),Index([root],tail_bytes=0))
    thread=threading.Thread(target=server.serve_forever);thread.start()
    try:
        with sync_playwright() as p:
            browser=p.chromium.launch(headless=True,executable_path='/usr/bin/chromium',args=['--no-sandbox'])
            page=browser.new_page(viewport={'width':1440,'height':960},timezone_id='Asia/Ho_Chi_Minh')
            errors=[];page.on('pageerror',lambda e:errors.append(str(e)))
            page.goto(f'http://127.0.0.1:{server.server_port}')
            expect(page.locator('#rows tr')).to_have_count(9)
            expect(page.locator('thead th')).to_have_count(8)
            assert page.locator('#modules').count() == 0
            expect(page.locator('#rows tr').first.locator('td')).to_have_count(8)
            assert page.locator('#rows tr').first.bounding_box()['height'] <= 30
            assert page.locator('#rows tr').nth(2).locator('td').nth(3).inner_text() == 'service_b'
            assert page.locator('#rows img').count()==0 and not page.evaluate('window.injected||false')
            swatches=page.locator('#services input[type=color]').evaluate_all('(nodes)=>nodes.map(n=>n.value)')
            assert len(set(swatches))==len(swatches),'default service colors must be distinct'
            page.get_by_role('checkbox',name='Filter service service_b',exact=True).check()
            expect(page.locator('#rows tr')).to_have_count(4)
            page.locator('#search').fill('needle')
            expect(page.locator('#rows tr')).to_have_count(1)
            page.get_by_role('checkbox',name='Filter service service_b',exact=True).uncheck()
            page.get_by_role('checkbox',name='Filter service service_a',exact=True).check()
            expect(page.locator('#rows tr')).to_have_count(1)
            page.locator('#rows .trace-link').click()
            expect(page.locator('#rows tr')).to_have_count(3)
            assert page.locator('#caller').input_value()=='2' and page.locator('#request').input_value()=='37'
            page.locator('#rows tr').first.click()
            assert page.locator('#inspector').is_visible()
            assert 'Endpoint.cpp:123' in page.locator('#detail-fields').inner_text()
            table_box = page.locator('#table-wrap').bounding_box()
            detail_box = page.locator('#inspector').bounding_box()
            assert detail_box['y'] >= table_box['y'] + table_box['height'] - 1
            if os.environ.get('TRACE_STUDIO_SCREENSHOT'):
                page.screenshot(path=os.environ['TRACE_STUDIO_SCREENSHOT'])

            with page.expect_download() as download:page.locator('#export-btn').click()
            exported=download.value;exported.save_as(root/'artifacts'/'export.jsonl')
            assert len([json.loads(line) for line in (root/'artifacts'/'export.jsonl').read_text().splitlines()])==3
            page.keyboard.press('Escape');assert page.locator('#inspector').is_hidden()
            page.locator('#reset').click()
            expect(page.locator('#rows tr')).to_have_count(9)
            swatch=page.get_by_label('Color for service_b',exact=True)
            swatch.evaluate("el=>{el.value='#ff6677';el.dispatchEvent(new Event('input',{bubbles:true}));}")
            page.reload();expect(page.locator('#rows tr')).to_have_count(9)
            assert page.get_by_label('Color for service_b',exact=True).input_value()=='#ff6677'
            assert not page.get_by_role('checkbox',name='Filter service service_b',exact=True).is_checked()
            page.locator('#live-btn').click()
            with log.open('a') as stream:stream.write(json.dumps(row('service_a','rpc','live appended'))+'\n')
            page.wait_for_timeout(1200)
            assert page.locator('#rows tr').count()==9
            page.locator('#live-btn').click()
            expect(page.locator('#rows tr')).to_have_count(10)
            log.rename(root/'session.jsonl.1')
            log.write_text(json.dumps(row('service_a','rpc','rotation appended'))+'\n')
            expect(page.locator('#rows tr')).to_have_count(11)
            ids=page.locator('#rows tr').evaluate_all('(rows)=>rows.map(row=>row.dataset.id)')
            assert len(ids)==len(set(ids))
            imported=root/'artifacts'/'local.jsonl'
            bootstrap=row('local','runtime','other imported','1');bootstrap['caller']='0'
            del bootstrap['module']
            imported.write_text(json.dumps(row('local','rpc','imported needle','18446744073709551615'))+'\n'+json.dumps(bootstrap)+'\n')
            page.locator('#file-input').set_input_files(str(imported))
            expect(page.locator('#source-title')).to_have_text('Imported files')
            assert page.locator('#clear-btn').is_disabled()
            assert page.locator('#rows tr').count()==2
            assert page.locator('#rows .trace-link').count()==1
            page.locator('#rows tr').nth(1).click()
            assert page.locator('#trace-btn').is_disabled()
            page.locator('#close-detail').click()
            page.locator('#search').fill('imported needle')
            expect(page.locator('#rows tr')).to_have_count(1)
            assert '18446744073709551615' in page.locator('#rows').inner_text()
            page.locator('#return-live').click()
            expect(page.locator('#source-title')).to_have_text('Local log directory')
            expect(page.locator('#rows tr')).to_have_count(11)
            page.locator('#clear-btn').click()
            expect(page.locator('#rows tr')).to_have_count(0)
            page.locator('#reset').click()
            expect(page.locator('#rows tr')).to_have_count(0)
            assert log.read_bytes() == b''
            assert (root/'session.jsonl.1').read_bytes() == b''
            page.reload()
            expect(page.locator('#rows tr')).to_have_count(0)
            fresh = row('service_b', 'rpc', 'new test run')
            fresh['timestamp'] = datetime.now(timezone.utc).isoformat()
            with log.open('a') as stream:
                stream.write(json.dumps(fresh)+'\n')
            expect(page.locator('#rows tr')).to_have_count(1)
            assert 'new test run' in page.locator('#rows').inner_text()
            with page.expect_download() as download:
                page.locator('#export-btn').click()
            download.value.save_as(root/'artifacts'/'fresh.jsonl')
            assert len((root/'artifacts'/'fresh.jsonl').read_text().splitlines()) == 1
            page.reload()
            expect(page.locator('#rows tr')).to_have_count(1)
            page.set_viewport_size({'width':390,'height':844})
            page.wait_for_timeout(200)
            assert page.evaluate('document.documentElement.scrollWidth <= innerWidth+1'),'mobile page overflow'
            assert not errors,errors
            browser.close()
        print('PASS browser: service search, trace, export, colors, live/rotation, local import, XSS and mobile layout')
    finally:
        server.shutdown();thread.join();server.server_close()
