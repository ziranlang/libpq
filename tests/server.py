"""A private PostgreSQL 17.4 server in a temporary folder, for the tests of this module.

It listens on a socket in that folder and on one local port, trusts the role tester,
asks the role locked for a password and the role certified for a certificate. A private
Kerberos service has a ticket for the role tester, who needs one on that port.
"""
from contextlib import contextmanager
import ctypes
import os
from pathlib import Path
import signal
import socket
import subprocess
from tempfile import TemporaryDirectory
import time

MODULE = Path(__file__).resolve().parents[1]
CLIENT = MODULE / 'build/linux'
SERVER = MODULE / 'build/server'
BIN = SERVER / 'usr/lib/postgresql/17/bin'
LIBRARIES = SERVER / 'usr/lib/x86_64-linux-gnu'
ROLES = '''CREATE ROLE locked LOGIN PASSWORD 'correct horse';
CREATE ROLE certified LOGIN;
'''
ACCESS = '''local all locked scram-sha-256
local all all trust
host all tester 127.0.0.1/32 gss include_realm=0
hostssl all certified 127.0.0.1/32 cert
hostssl all locked 127.0.0.1/32 scram-sha-256
host all all 127.0.0.1/32 trust
'''
KEY_PASSWORD = 'open sesame'
REALM = 'TEST.LOCAL'
KERBEROS = """[libdefaults]
default_realm = {realm}
dns_lookup_kdc = false
dns_lookup_realm = false
dns_canonicalize_hostname = false
rdns = false
qualify_shortname = ""
[domain_realm]
localhost = {realm}
[realms]
{realm} = {{
  kdc = 127.0.0.1:{port}
}}
[dbmodules]
db_module_dir = {plugins}
"""
KERBEROS_SERVICE = """[kdcdefaults]
kdc_listen = 127.0.0.1:{port}
kdc_tcp_listen = 127.0.0.1:{port}
[realms]
{realm} = {{
  database_name = {folder}/principals
  key_stash_file = {folder}/stash
}}
[logging]
kdc = FILE:{folder}/kdc.log
"""


def free_port():
    with socket.socket() as probe:
        probe.bind(('127.0.0.1', 0))
        return probe.getsockname()[1]


def certificates(folder, run):
    """A test authority with one certificate for the server and one for a client."""
    def request(name, subject, *key):
        run('openssl', 'req', '-new', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:prime256v1', *key,
            '-subj', '/CN=' + subject, '-keyout', folder / (name + '.key'), '-out', folder / (name + '.csr'))

    def sign(name, extension):
        (folder / 'extension').write_text(extension)
        run('openssl', 'x509', '-req', '-in', folder / (name + '.csr'), '-CA', folder / 'ca.crt', '-CAkey',
            folder / 'ca.key', '-CAcreateserial', '-days', '2', '-extfile', folder / 'extension', '-out',
            folder / (name + '.crt'))
    run('openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:prime256v1', '-nodes', '-days',
        '2', '-subj', '/CN=Test authority', '-keyout', folder / 'ca.key', '-out', folder / 'ca.crt')
    request('server', 'localhost', '-nodes')
    sign('server', 'subjectAltName=DNS:localhost,IP:127.0.0.1')
    request('client', 'certified', '-passout', 'pass:' + KEY_PASSWORD)
    sign('client', 'basicConstraints=CA:FALSE')
    for key in folder.glob('*.key'):
        key.chmod(0o600)


def kerberos(folder, run, start):
    """Principals for the server and for the role tester, and the service that knows them."""
    names = dict(realm=REALM, port=free_port(), folder=folder, plugins=LIBRARIES / 'krb5/plugins/kdb')
    (folder / 'krb5.conf').write_text(KERBEROS.format(**names))
    (folder / 'kdc.conf').write_text(KERBEROS_SERVICE.format(**names))
    tools = SERVER / 'usr/sbin'
    run(tools / 'kdb5_util', '-r', REALM, 'create', '-s', '-P', 'only for tests')
    for name, table in (('postgres/localhost', 'server'), ('tester', 'client')):
        run(tools / 'kadmin.local', '-q', 'addprinc -randkey ' + name)
        run(tools / 'kadmin.local', '-q', f'ktadd -k {folder}/{table}.keytab {name}')
    start('kdc', 'commencing operation', tools / 'krb5kdc', '-n')


@contextmanager
def server():
    """Start the server and yield the environment that the test programs read."""
    if not (BIN / 'postgres').is_file() or not (CLIENT / 'lib/libpq.so').exists():
        raise SystemExit('Get libpq and its test server with python3 -B modules/libpq/build-linux.py --server')
    libraries = [LIBRARIES, CLIENT / 'lib']
    env = {name: value for name, value in os.environ.items() if not name.startswith('PG')}
    own = dict(env, LD_LIBRARY_PATH=os.pathsep.join(map(str, libraries)), LC_ALL='C', TZ='UTC')

    def run(*command, **options):
        done = subprocess.run(command, env=own, capture_output=True, timeout=60, **options)
        if done.returncode:
            raise RuntimeError(f'{Path(command[0]).name} failed: {done.stderr[-1000:]!r}')
    parent = os.getpid()
    processes = []

    def end_with_parent():
        ctypes.CDLL(None).prctl(1, signal.SIGINT)
        if os.getppid() != parent:
            os._exit(1)

    def start(name, ready, *command):
        """Run a server until the end, and wait until its log has the text READY."""
        path = folder / (name + '.log')
        with path.open('ab') as log:
            process = subprocess.Popen(command, env=own, stdin=subprocess.DEVNULL, stdout=log, stderr=log,
                                       preexec_fn=end_with_parent)
        processes.append(process)
        for _ in range(600):
            if ready.encode() in path.read_bytes():
                return
            if process.poll() is not None:
                break
            time.sleep(0.02)
        raise RuntimeError(f'{name} did not start: {path.read_bytes()[-1000:]!r}')
    # The path of a socket is short, so do not resolve links in the temporary folder.
    with TemporaryDirectory(prefix='pg-') as tmp:
        folder = Path(tmp)
        data = folder / 'data'
        own.update(KRB5_CONFIG=str(folder / 'krb5.conf'), KRB5_KDC_PROFILE=str(folder / 'kdc.conf'))
        try:
            certificates(folder, run)
            kerberos(folder, run, start)
            run(BIN / 'initdb', '-D', data, '-U', 'tester', '-A', 'trust', '-E', 'UTF8', '--locale=C', '--no-sync',
                '--no-instructions')
            run(BIN / 'postgres', '--single', '-D', data, 'postgres', input=ROLES.encode())
            (data / 'pg_hba.conf').write_text(ACCESS)
            port = free_port()
            settings = dict(listen_addresses='127.0.0.1', port=port, unix_socket_directories=folder, fsync='off',
                            shared_buffers='16MB', autovacuum='off', jit='off', timezone='UTC', ssl='on',
                            ssl_cert_file=folder / 'server.crt', ssl_key_file=folder / 'server.key',
                            ssl_ca_file=folder / 'ca.crt', krb_server_keyfile=folder / 'server.keytab')
            start('postgres', 'ready to accept', BIN / 'postgres', '-D', data,
                  *(f'--{name}={value}' for name, value in settings.items()))
            network = f'host=localhost hostaddr=127.0.0.1 port={port} dbname=postgres'
            yield dict(PQ_TEST=f'host={folder} port={port} user=tester dbname=postgres',
                       PQ_TEST_SSL=f'{network} gssencmode=disable sslmode=verify-full '
                                   f'sslrootcert={folder}/ca.crt',
                       PQ_TEST_GSS=f'{network} user=tester',
                       PQ_TEST_KEYS=str(folder), PGPASSFILE=str(folder / 'none'), PGSYSCONFDIR=str(folder),
                       PGSERVICEFILE=str(folder / 'none'), KRB5_CONFIG=own['KRB5_CONFIG'],
                       KRB5_CLIENT_KTNAME=str(folder / 'client.keytab'), KRB5CCNAME=str(folder / 'tickets'))
        finally:
            for process in reversed(processes):
                process.send_signal(signal.SIGINT)
                try:
                    process.wait(10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
