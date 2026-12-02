#!/usr/bin/env python3
"""Read-only build audit for MeshCore Watch Ultra V2 4.6.7e.

Run after a clean, successful ordinary ESP-IDF build. Checks generated CMake
metadata and the unstripped application ELF; never flashes or modifies data.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

FLAGS = (
    'MESHCORE_HARDWARE_VERIFICATION', 'MESHCORE_VERIFY_LIVE_SYNC',
    'MESHCORE_VERIFY_STORAGE_WRITES', 'MESHCORE_VERIFY_BLE_RESTART',
)
FALSE_VALUES = {'', '0', 'OFF', 'FALSE', 'NO', 'N', 'IGNORE', 'NOTFOUND'}
FIXTURE_DEFINITION = re.compile(r'(?:-D|/D)\s*[\"\']?(MESHCORE_(?:HARDWARE_VERIFICATION|VERIFY_[A-Za-z0-9_]+))\b')
REQUIRED_SOURCES = (
    'main/main.cpp', 'core/EventBus/EventBus.cpp',
    'meshcore/meshcore/MeshCoreTask.cpp', 'meshcore/meshcore/MeshCoreCommands.cpp',
    'meshcore/MeshCoreEngine/EngineMessaging.cpp',
    'meshcore/MeshCoreCompanion/CompanionIdentity.cpp',
    'meshcore/MeshCoreStorage/MeshCoreStorage.cpp',
)
FIXTURE_SYMBOL = re.compile(
    r'watch_verification::|(?:meshcore|events)::verification::|'
    r'NativeEngine::inject_live_sync_test|(?:meshcore::owner::owner_probe|startup_probe)|'
    r'\b(?:run_integration_verification|run_live_integration_verification|run_stability_verification)\b'
)
FIXTURE_MARKERS = (
    b'EVENTBUS_TEST\0', b'INTEGRATION_TEST\0', b'LIVE_INTEGRATION_TEST\0',
    b'STABILITY_TEST\0', b'LIVE_SYNC_TEST\0', b'STORAGE_TEST\0',
    b'PROTOCOL_TEST\0', b'ADVERT_TEST\0', b'MESSAGE_TEST\0',
    b'INBOX_TEST\0', b'SYNC_TEST\0', b'ADVANCED_TEST\0', b'SCOPE_TEST\0',
    b'DATA_TEST\0', b'CLI_TEST\0', b'LOCAL_TEST\0', b'RESET_TEST\0',
    b'BLE_TEST\0', b'ENGINE_TEST\0', b'MC465-Test: ',
)


def read_cache(path):
    out = {}
    for line in path.read_text(encoding='utf-8-sig').splitlines():
        if line.startswith(('#', '//')):
            continue
        match = re.match(r'^([^:=]+):[^=]+=(.*)$', line)
        if match:
            out[match[1]] = match[2]
    return out


def normalized(value):
    return str(value).replace('\\', '/').rstrip('/')


def suffix(path, expected):
    return path == expected or path.endswith('/' + expected)


def command_text(entry):
    # CMake normally supplies command, but accept the arguments form too.
    if isinstance(entry.get('arguments'), list):
        raw = ' '.join(str(x) for x in entry['arguments'])
        response_paths = [str(x)[1:] for x in entry['arguments'] if str(x).startswith('@')]
    elif isinstance(entry.get('command'), str):
        raw = entry['command']
        response_paths = [next(x for x in m.groups() if x is not None)
                          for m in re.finditer(r'@(?:"([^\"]+)"|\'([^\']+)\'|([^\s\"]+))', raw)]
    else:
        raise ValueError('compile command has neither command nor arguments')
    for name in response_paths:
        path = Path(name.strip('"\''))
        if not path.is_absolute():
            path = Path(entry['directory']) / path
        content = path.read_text(encoding='utf-8-sig')
        # Fail closed rather than silently ignoring nested response files.
        if re.search(r'(?:^|\s)@', content):
            raise ValueError(f'nested response file requires manual review: {path}')
        raw += '\n' + content
    return raw


def audit(build, nm_override=None):
    cache = read_cache(build / 'CMakeCache.txt')
    for flag in FLAGS:
        if flag not in cache or cache[flag].upper() not in FALSE_VALUES:
            raise ValueError(f'{flag} must be explicitly OFF; actual {cache.get(flag, "missing")}')
    obsolete = cache.get('MESHCORE_VERIFY_PROTOCOL_V14', 'OFF')
    if obsolete.upper() not in FALSE_VALUES:
        raise ValueError('obsolete protocol-v14 opt-in remains enabled')
    if cache.get('MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS') != '1800':
        raise ValueError('production storage interval must be explicitly 1800 seconds')
    print('PASS: CMake verification flags OFF; storage interval 1800 s')

    db = json.loads((build / 'compile_commands.json').read_text(encoding='utf-8-sig'))
    if not isinstance(db, list) or not db:
        raise ValueError('empty or invalid compilation database')
    files = []
    for entry in db:
        path = normalized(entry['file'])
        files.append(path)
        if ('/main/verification/' in '/' + path or suffix(path, 'HardwareVerification.cpp')
                or '/tests/host/' in '/' + path):
            raise ValueError(f'fixture translation unit selected: {path}')
        bad = FIXTURE_DEFINITION.search(command_text(entry))
        if bad:
            raise ValueError(f'fixture macro defined (even =0): {bad.group(1)} in {path}')
    for expected in REQUIRED_SOURCES:
        count = sum(suffix(path, expected) for path in files)
        if count != 1:
            raise ValueError(f'expected exactly one compile entry for {expected}, found {count}')
    print(f'PASS: ordinary source selection and no fixture macros ({len(files)} compile entries)')

    elf = build / 'meshcoreWatchUltraV2.elf'
    if not elf.is_file() or elf.stat().st_size == 0:
        raise ValueError(f'linked application ELF missing: {elf}')
    nm = nm_override or cache.get('CMAKE_NM')
    if not nm or nm.endswith('-NOTFOUND'):
        compiler = cache.get('CMAKE_CXX_COMPILER', '')
        base = Path(compiler).name
        candidate = re.sub(r'(?:g\+\+|gcc|c\+\+)(\.exe)?$', r'nm\1', base)
        if candidate != base:
            near = Path(compiler).with_name(candidate)
            nm = str(near) if near.is_file() else shutil.which(candidate)
    if not nm:
        raise ValueError('toolchain nm unavailable; supply --nm with the ESP-IDF toolchain nm path')
    result = subprocess.run([nm, '-C', '--defined-only', str(elf)], check=True,
                            capture_output=True, text=True, encoding='utf-8', errors='replace')
    symbols = result.stdout.splitlines()
    if sum(bool(re.search(r'\b[TtWw]\s+app_main$', line)) for line in symbols) != 1:
        raise ValueError('expected one defined app_main in the unstripped ELF')
    for line in symbols:
        if FIXTURE_SYMBOL.search(line):
            raise ValueError(f'fixture symbol linked: {line.strip()}')
    image = elf.read_bytes()
    for marker in FIXTURE_MARKERS:
        if marker in image:
            raise ValueError(f'fixture log/message marker in ELF: {marker.rstrip(bytes([0])).decode()}')
    print(f'PASS: one app_main; no known verification symbols or log/message markers ({elf.name})')
    print('PRODUCTION_BUILD_AUDIT: PASS (build artifacts only; hardware startup still required)')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, default=Path('build'))
    parser.add_argument('--nm', help='override the toolchain nm executable path')
    args = parser.parse_args()
    try:
        audit(args.build_dir.resolve(), args.nm)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print(f'PRODUCTION_BUILD_AUDIT: FAIL: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
