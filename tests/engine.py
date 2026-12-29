"""Run each program natively and from a saved ZX image, both against one private server.
Both must print the same text."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import tempfile

from server import CLIENT, MODULE, server

SDK = MODULE.parents[1]
PROGRAMS = ['connection', 'queries', 'streams', 'objects']


def compare(name, settings):
    packages = [str(CLIENT / 'lib/pkgconfig'), *filter(None, [os.environ.get('PKG_CONFIG_PATH')])]
    env = dict(os.environ, ZIRAN_ROOT=str(SDK), PKG_CONFIG_PATH=os.pathsep.join(packages), **settings)
    with tempfile.TemporaryDirectory(prefix='libpq-c-') as tmp:
        work = Path(tmp).resolve()
        source, native, image = MODULE / 'tests' / (name + '.c'), work / 'native', work / 'program.zx'
        subprocess.run(['cc', '-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-discarded-qualifiers', source,
                        '-I', CLIENT / 'include', '-L', CLIENT / 'lib', f'-Wl,-rpath,{CLIENT / "lib"}', '-lpq',
                        '-o', native], check=True, timeout=60)
        subprocess.run([SDK / 'build/ziran-compile', 'build', source, '--target', 'zx', '-o', image], cwd=SDK,
                       env=env, check=True, stdout=subprocess.DEVNULL, timeout=60)
        texts = []
        for command in ([native], [SDK / 'ziran', 'run', image]):
            directory = work / f'files{len(texts)}'
            directory.mkdir()
            texts.append(subprocess.run(command, cwd=SDK, env=dict(env, PQ_TEST_DIR=str(directory)), check=True,
                                        capture_output=True, timeout=60).stdout)
        if texts[0] != texts[1]:
            raise SystemExit(f'{name}.c printed different text natively and on ZX')
        return f'PASS {name}.c prints the same {len(texts[0].splitlines())} lines natively and on ZX'


if __name__ == '__main__':
    with server() as settings, ThreadPoolExecutor(3) as pool:
        for line in pool.map(lambda name: compare(name, settings), PROGRAMS):
            print(line)
