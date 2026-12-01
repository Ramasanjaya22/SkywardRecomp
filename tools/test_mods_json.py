"""JSON reader (runtime/mods/mods_json.h): flattened paths for the GameBanana response shape, plain parse errors."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
exe_name = 'mods_json_probe.exe' if os.name == 'nt' else 'mods_json_probe'


def main():
    with tempfile.TemporaryDirectory(prefix='mods-json-') as tmp:
        work = Path(tmp)
        exe = work / exe_name
        subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-Iruntime',
                        'tools/test_mods_json.c', 'runtime/mods/mods_json.c', '-o', str(exe)],
                       cwd=root, check=True)
        fixture = work / 'list.json'
        fixture.write_text('[["Mod",741857],["Mod",731272]]')
        detail = work / 'mod.json'
        detail.write_text('{"name":"Caf\\u00e9 \\u00fcber","Files().aFiles()":{"823988":'
                          '{"_idRow":"823988","_sFile":"atmosphere_b1e0d.zip",'
                          '"_sDownloadUrl":"https:\\/\\/gamebanana.com\\/dl\\/823988",'
                          '"_tsDateAdded":1656821584}}}')
        v11 = work / 'v11.json'
        v11.write_text('{"_aMetadata":{"_nRecordCount":34},"_aRecords":['
                       '{"_idRow":700302,"_sName":"Skyward Sword HD Texture pack"}]}')
        def run_exe(path, key):
            p = subprocess.run([str(exe), str(path), key], capture_output=True, timeout=20)
            assert p.returncode == 0, p.stdout.decode('utf-8', 'replace')
            return p.stdout.decode('utf-8').strip()
        assert run_exe(fixture, '[1][1]') == '731272'
        assert run_exe(fixture, '[0][0]') == 'Mod'
        assert run_exe(detail, 'name') == 'Café über'
        assert run_exe(detail, 'Files().aFiles()/823988/_sFile') == 'atmosphere_b1e0d.zip'
        assert run_exe(detail, 'Files().aFiles()/823988/_sDownloadUrl') == 'https://gamebanana.com/dl/823988'
        assert run_exe(detail, 'missing') == 'MISSING'
        assert run_exe(v11, '_aRecords[0]/_idRow') == '700302'
        assert run_exe(v11, '_aRecords[0]/_sName') == 'Skyward Sword HD Texture pack'
        broken = work / 'bad.json'
        broken.write_text('{"name":')
        p = subprocess.run([str(exe), str(broken), 'name'], capture_output=True, timeout=20)
        assert p.returncode == 1 and p.stdout.startswith(b'ERR '), p.stdout
    print('mods json: paths, escapes, lookups and plain parse errors all work')


if __name__ == '__main__':
    main()
