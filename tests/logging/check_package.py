import json, os, pathlib, shutil, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[2]
cmake=os.environ.get('CMAKE', 'cmake')
def run(*args, **kw): subprocess.run(args,check=True,stdout=subprocess.DEVNULL,**kw)
with tempfile.TemporaryDirectory(prefix='ipclog-package-') as directory:
    tmp=pathlib.Path(directory)
    # Copy only the library. Neither framework nor repository headers are available.
    shutil.copytree(root/'framework/logging',tmp/'logging')
    for shared in ('OFF','ON'):
        build=tmp/('build-'+shared); prefix=tmp/('install-'+shared)
        run(cmake,'-S',str(tmp/'logging'),'-B',str(build),'-DBUILD_SHARED_LIBS='+shared,'-DCMAKE_INSTALL_PREFIX='+str(prefix))
        run(cmake,'--build',str(build),'-j2'); run(cmake,'--install',str(build))
        relocated=tmp/('relocated-'+shared); prefix.rename(relocated)
        consumer=tmp/('consumer-'+shared)
        run(cmake,'-S',str(tmp/'logging/examples/consumer'),'-B',str(consumer),'-DCMAKE_PREFIX_PATH='+str(relocated))
        run(cmake,'--build',str(consumer),'-j2')
        env=dict(os.environ,IPC_LOG_DIR=str(tmp/('logs-'+shared)),IPC_LOG_LEVEL='INFO',IPC_LOG_CONSOLE='0')
        run(str(consumer/'log_consumer'),env=env)
        records=[json.loads(line) for f in pathlib.Path(env['IPC_LOG_DIR']).glob('*.jsonl') for line in f.read_text().splitlines()]
        assert len(records)==1 and records[0]['service']=='external_app' and records[0]['module']=='SocketTest' and records[0]['class']=='Resolver',records
        print('PASS standalone relocated install + external consumer: shared='+shared)
    app=tmp/'source-app'; app.mkdir()
    (app/'CMakeLists.txt').write_text('cmake_minimum_required(VERSION 3.16)\nproject(App LANGUAGES CXX)\nadd_subdirectory(../logging logging)\nadd_executable(app ../logging/examples/consumer/main.cpp)\ntarget_link_libraries(app PRIVATE IpcLog::Logging)\n')
    run(cmake,'-S',str(app),'-B',str(tmp/'source-build'))
    run(cmake,'--build',str(tmp/'source-build'),'-j2')
    print('PASS add_subdirectory consumer')
