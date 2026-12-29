"""Place Ziran's Linux libpq dependency under this module's build directory.

The packages are Debian's builds of PostgreSQL 17.4. With --server the script also adds
the PostgreSQL server that the tests start. PACKAGES can hold downloaded files.
"""
import argparse
from hashlib import sha256
from io import BytesIO
import os
from pathlib import Path
import platform
import shlex
import shutil
import sys
import tarfile
from tempfile import TemporaryDirectory
from urllib.request import urlopen

ROOT = Path(__file__).resolve().parent
PREFIX = ROOT / 'build/linux'
SERVER = ROOT / 'build/server'
VERSION = '17.4'
SNAPSHOT = 'https://snapshot.debian.org/file/'
# The address of each package is the SHA-1 of its contents. SHA-256 is what we check.
CLIENT = {
    'libpq5': ('0726bf5a6f5e8dd62b6ef72022e6d709d5dc7deb',
               'bba48fffabb5155a0d9ac3fa7182b7391220a4f6b01cccd9346974fc2d243d9b'),
    'libpq-dev': ('5f23590be199f37efd6f033d4ba38058b9d6d79e',
                  'ae43152570e28d21d0c3421bcf8b5b88ffaffe3f50562ba83e7b41e679dc3501'),
}
TEST = {
    'postgresql-17': ('efaaf7d319bd348998d53177b655bb2a0b66faf3',
                      'e19c1576494a011aba77c7c79d462fe21d37281b376a7fd49dfd6132015792d2'),
    'libicu72': ('e2fca06c73417bc2975189df230d80f990254e46',
                 'e239c1c9f52bee0ff627f291552d63691b765ec7c5cdf6de7c7ae4dec0275857'),
    # A Kerberos service, version 1.21.3, for the tests of GSSAPI.
    'krb5-kdc': ('09b23188855123bb04420c51af1a3272b30a48a6',
                 'e6a06f60f4a129aa0f984294dd61e98eeac1fcd886e16b10e8e515d9f535e26c'),
    'krb5-admin-server': ('358b839f2c0ac9ec2b0bc02a2a9bbd0434517e43',
                          'fb27b24c7c071b6e3ea101e8b9d8ae132d7aa3e1a71d2e1f754ac6298bdbb17f'),
    'libkadm5srv-mit12': ('cf2f325770785e5ba9411542390d49ae7c133a13',
                          '0729e9219ea8d4b5ff8326aaa57093bfe501b24da613c2745d9baac8b2e7cc54'),
    'libkadm5clnt-mit12': ('1c762d05fc3e44a97921d2ed332cd6cade7a0d1e',
                           '3a542d986b0a5eae3776e0803d1254dd359a2bbec5763ea61c721b4b9be1cead'),
    'libkdb5-10t64': ('0bced4acb6a1c71cafd8bd3e08785e46464d1169',
                      'eba3bb97e4aaba701872ad92f0bd327695ef52cd38a7ad1bbb4da62199c05a76'),
    'libgssrpc4t64': ('167ec05553c40ea4c2437ad238e8b789b33d1822',
                      '5db765f58c141aa06b771a3a29f89b463c203f851744a65d0c44be7311e4c614'),
    'libverto1t64': ('df3e0ce00b97d671998af414078c609f4fd67993',
                     'c14d530e86086a710d6d20097feb503ff9f166c41bd2626eff8ff03d81b2d0f3'),
    'libverto-libev1t64': ('38115208ca7dc42e0f9d1d37201362fb9d1073e6',
                           '9ba8f30f5df66bd32c3179e1c97cfc6a9dc8ae01aa53354c10471dad978463b4'),
    'libev4t64': ('46f79c11acd803273d7e2795e34fcb9bf349e56b',
                  '29cd370774e5fa88b974f6cf165fffa3f742d697159d50cf223606826211d980'),
}
LIBRARIES = 'usr/lib/x86_64-linux-gnu'
HEADERS = 'usr/include/postgresql'
PKG_CONFIG = f'''prefix=${{pcfiledir}}/../..
Name: libpq
Description: PostgreSQL client library for Ziran on Linux
Version: {VERSION}
Cflags: -I${{prefix}}/include
Libs: -L${{prefix}}/lib -Wl,-rpath,${{prefix}}/lib -lpq
'''


def contents(package):
    """The files of a Debian package, which is an ar archive."""
    data, at = package.read_bytes(), 8
    if data[:8] != b'!<arch>\n':
        raise SystemExit(f'{package} is not a Debian package')
    while at < len(data):
        name, size = data[at:at + 16].decode().strip().rstrip('/'), int(data[at + 48:at + 58])
        if name.startswith('data.tar'):
            return tarfile.open(fileobj=BytesIO(data[at + 60:at + 60 + size]))
        at += 60 + size + size % 2
    raise SystemExit(f'{package} has no files')


def unpack(packages, given, work):
    for name, (address, digest) in packages.items():
        package = given / (name + '.deb') if given else work / (name + '.deb')
        if not given:
            with urlopen(SNAPSHOT + address, timeout=60) as response, package.open('wb') as out:
                for chunk in iter(lambda: response.read(1024 * 1024), b''):
                    if out.tell() + len(chunk) > 64 * 1024 * 1024:
                        raise SystemExit(f'{name} is too large')
                    out.write(chunk)
        if sha256(package.read_bytes()).hexdigest() != digest:
            raise SystemExit(f'Unexpected digest of {name}')
        with contents(package) as files:
            files.extractall(work / 'root', filter='data')
    return work / 'root'


def publish(source, dest):
    """Replace DEST with the finished folder SOURCE."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    partial = dest.with_name(f'{dest.name}.{os.getpid()}')
    old = dest.with_name(f'{dest.name}.{os.getpid()}.old')
    try:
        shutil.copytree(source, partial, symlinks=True)
        if dest.exists():
            dest.rename(old)
        partial.rename(dest)
    finally:
        shutil.rmtree(partial, ignore_errors=True)
        shutil.rmtree(old, ignore_errors=True)


def build(server=False, given=None):
    if sys.platform != 'linux' or platform.machine() != 'x86_64':
        raise SystemExit('These packages are for Linux on x86-64')
    with TemporaryDirectory(prefix='libpq-linux-') as tmp:
        root = unpack(CLIENT, given, Path(tmp))
        out = Path(tmp) / 'linux'
        shutil.copytree(root / HEADERS, out / 'include', ignore=shutil.ignore_patterns('internal', 'server'))
        (out / 'lib/pkgconfig').mkdir(parents=True)
        library = next((root / LIBRARIES).glob('libpq.so.5.*'))
        shutil.copy2(library, out / 'lib' / library.name)
        for name in ('libpq.so.5', 'libpq.so'):
            (out / 'lib' / name).symlink_to(library.name)
        (out / 'lib/pkgconfig/libpq.pc').write_text(PKG_CONFIG)
        publish(out, PREFIX)
    if server:
        with TemporaryDirectory(prefix='postgresql-linux-') as tmp:
            publish(unpack(TEST, given, Path(tmp)), SERVER)
    print('PKG_CONFIG_PATH=' + shlex.quote(str(PREFIX / 'lib/pkgconfig')))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server', action='store_true', help='also get the server that the tests start')
    parser.add_argument('packages', nargs='?', type=Path, help='folder with the downloaded packages')
    args = parser.parse_args()
    build(args.server, args.packages)
