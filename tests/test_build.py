#!/usr/bin/env python3
"""Exercise timestamp-based builds and staged installs in an isolated tree."""
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import time

root = pathlib.Path(__file__).resolve().parents[1]
# These are independent builds, not recursive jobs sharing the parent's jobserver.
env = os.environ.copy()
for key in ('MAKEFLAGS', 'MFLAGS', 'GNUMAKEFLAGS', 'MAKEOVERRIDES', 'MAKELEVEL'):
    env.pop(key, None)

with tempfile.TemporaryDirectory() as td:
    work = pathlib.Path(td) / 'source'
    work.mkdir()
    for name in ('src', 'include', 'man'):
        shutil.copytree(root / name, work / name)
    shutil.copy2(root / 'Makefile', work / 'Makefile')

    def make(*args):
        result = subprocess.run(['make', *args], cwd=work, env=env,
                                capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError(result.stdout + result.stderr)
        assert 'jobserver unavailable' not in result.stderr, result.stderr

    exe = work / 'pgn-diagram'

    def version(path=exe):
        return subprocess.check_output([str(path), '--version'], text=True).strip()

    def unchanged(*args):
        before = exe.stat().st_mtime_ns
        make(*args)
        assert exe.stat().st_mtime_ns == before, 'unexpected rebuild'

    def age_executable():
        # Avoid sleeps and clock-resolution assumptions: make the executable
        # visibly older than its inputs, without dating anything in the future.
        past = time.time() - 172800
        os.utime(exe, (past, past))
        return exe.stat().st_mtime_ns

    make()
    original_version = version()
    unchanged()
    source = work / 'src/main.cpp'
    original = source.read_bytes()
    changed, n = re.subn(rb'VERSION\s*=\s*"[^"]+"', b'VERSION = "0.0.0-test"', original)
    assert n == 1 and changed != original
    before = age_executable()
    source.write_bytes(changed)
    make()
    assert exe.stat().st_mtime_ns != before and version() == 'pgn-diagram 0.0.0-test'
    unchanged()

    # An archive can restore older input timestamps. Ordinary make is not
    # content-aware; use the documented -B option in this situation.
    older = exe.stat().st_mtime - 86400
    source.write_bytes(original)
    os.utime(source, (older, older))
    unchanged()
    assert version() == 'pgn-diagram 0.0.0-test'
    make('-B')
    assert version() == original_version
    unchanged()

    # Confirm that header changes participate in dependency tracking.
    header = work / 'include/pgn_eco/chess.h'
    before = age_executable()
    # Make the header newer than the binary, all other dependencies older.
    for path in [work / 'Makefile', *work.glob('src/*'), *work.glob('include/pgn_eco/*.h')]:
        if path.is_file():
            os.utime(path, ns=(before - 1000000000, before - 1000000000))
    os.utime(header, None)
    make()
    assert exe.stat().st_mtime_ns != before and version() == original_version
    unchanged()

    # Flag changes also require an explicit rebuild; no build signature.
    unchanged('CXXFLAGS=-O0')
    make('-B', 'CXXFLAGS=-O0')
    assert version() == original_version
    unchanged('CXXFLAGS=-O0')

    stage = pathlib.Path(td) / 'stage'
    before = exe.stat().st_mtime_ns
    make('install', 'DESTDIR='+str(stage), 'PREFIX=/opt/pgn-test', 'CXXFLAGS=-O0')
    assert exe.stat().st_mtime_ns == before
    installed = stage / 'opt/pgn-test/bin/pgn-diagram'
    man = stage / 'opt/pgn-test/share/man/man1/pgn-diagram.1'
    assert version(installed) == original_version
    assert installed.stat().st_mode & 0o777 == 0o755
    assert man.read_bytes() == (root / 'man/pgn-diagram.1').read_bytes()
    assert man.stat().st_mode & 0o777 == 0o644
    # Also remove the harmless signature left by an older release.
    (work / '.build-signature').touch()
    make('clean')
    assert not exe.exists() and not (work / '.build-signature').exists()
print('PASS: unchanged build, source/header updates, forced archive/flag rebuilds, staged install, clean')
