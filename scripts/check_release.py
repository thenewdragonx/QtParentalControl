#!/usr/bin/env python3
"""Static release metadata and test inventory consistency (not an SDK build)."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
v=(root/'VERSION.txt').read_text().strip()
parts=tuple(map(int,v.split('.')))
assert len(parts)==3
for f in ['CMakeLists.txt','QtParentalControl.pro','app.manifest','windows.rc','server.cpp','client.cpp','android_server_main.cpp']:
    assert v in (root/f).read_text(),f
c=(root/'CMakeLists.txt').read_text()
code=parts[0]*10000+parts[1]*100+parts[2]
assert c.count(f'QT_ANDROID_VERSION_CODE {code}')==2
assert c.count('qt_import_plugins(${_qpc_android_target} EXCLUDE_BY_TYPE tls)')==1
assert c.index('set(_qpc_android_target parent_client)') < c.index('qt_import_plugins(${_qpc_android_target} EXCLUDE_BY_TYPE tls)')
assert 'QT_ANDROID_DEPLOYMENT_DEPENDENCIES' not in c
assert (root/'QtParentalControl.pro').read_text().count(f'ANDROID_VERSION_CODE = {code}')==2
assert (root/'windows.rc').read_text().count('VERSION '+','.join(map(str,(*parts,0))))==2
assert '/MANIFESTINPUT' not in c
assert '/MANIFEST:NO' not in c
assert 'target_sources(parent_server PRIVATE app.manifest)' in c
assert 'set_property(SOURCE windows.rc APPEND PROPERTY COMPILE_DEFINITIONS QPC_MANIFEST_FROM_CMAKE)' in c
qmake=(root/'QtParentalControl.pro').read_text()
assert '/MANIFESTINPUT' not in qmake and '/MANIFEST:NO' in qmake
assert 'CONFIG -= embed_manifest_exe' in qmake
assert '#ifndef QPC_MANIFEST_FROM_CMAKE\n1 24 "app.manifest"\n#endif' in (root/'windows.rc').read_text()
host=set(re.findall(r'add_test\(NAME (\w+) COMMAND',c))
portable=set(re.search(r'for test in ([\w ]+); do',(root/'scripts/test_portable.sh').read_text())[1].split())
assert portable and portable<=host
assert host-portable=={'async_worker','auth','service_integration','network','storage'}
assert all((root/'tests'/f'{name}.cpp').is_file() for name in host)
print(f'Version {v}, APK metadata {code}, {len(portable)} portable and {len(host)} host tests: OK')
