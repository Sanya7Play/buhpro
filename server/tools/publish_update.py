#!/usr/bin/env python3
"""Publish an immutable package and atomically select it as the platform's latest release."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile
from datetime import datetime, timezone

MAX_SIZE = 1024 ** 3
PLATFORMS = {'windows-x64', 'windows-x86', 'windows-arm64', 'linux-x64', 'linux-arm64', 'macos-x64', 'macos-arm64'}


def version(value):
    if not isinstance(value, str) or not re.fullmatch(r'(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})\.(0|[1-9][0-9]{0,4})', value):
        raise ValueError('Version must be major.minor.patch, without leading zeroes or suffixes')
    parts = tuple(map(int, value.split('.')))
    if max(parts) > 65535:
        raise ValueError('Version components must be at most 65535')
    return parts


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            result.update(chunk)
    return result.hexdigest()


def publish(root, source, release_version, platform, notes=''):
    root, source = Path(root), Path(source)
    if not root.is_absolute() or not source.is_absolute():
        raise ValueError('Both --root and --file must be absolute paths')
    if not source.is_file() or source.is_symlink():
        raise ValueError('Package must be a regular file, not a symlink')
    current_version = version(release_version)
    if platform not in PLATFORMS or len(notes.encode('utf-16-le')) // 2 > 16000:
        raise ValueError('Unsupported platform or release notes longer than 16000 characters')
    extension = next((ext for ext in ['.tar.gz', '.AppImage', '.zip', '.dmg', '.exe'] if source.name.endswith(ext)), None)
    if extension is None or (extension == '.exe' and not platform.startswith('windows-')):
        raise ValueError('Use a ZIP/TAR.GZ/DMG/AppImage archive or a Windows EXE installer')
    if extension == '.exe':
        with source.open('rb') as stream:
            if stream.read(2) != b'MZ':
                raise ValueError('The installer is not a Windows executable')
    size = source.stat().st_size
    if not 0 < size <= MAX_SIZE:
        raise ValueError('Package size must be between 1 byte and 1 GiB')
    root.mkdir(parents=True, exist_ok=True)
    root = root.resolve()
    lock_path = root / 'publish.lock'
    lock = os.open(lock_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    temporary = None
    try:
        os.close(lock)
        catalog_path = root / 'releases.json'
        if catalog_path.is_symlink():
            raise ValueError('Catalog must not be a symlink')
        catalog = json.loads(catalog_path.read_text('utf-8')) if catalog_path.exists() else {'schemaVersion': 1, 'releases': {}}
        if catalog.get('schemaVersion') != 1 or not isinstance(catalog.get('releases'), dict):
            raise ValueError('Invalid existing catalog')
        sha = digest(source)
        old = catalog['releases'].get(platform)
        if old:
            previous = version(old['version'])
            if current_version < previous:
                raise ValueError('Refusing to downgrade the published version')
            if current_version == previous and old.get('sha256') != sha:
                raise ValueError('A version cannot be replaced with different bytes; increment the version')
        kind = 'installer' if extension == '.exe' else 'archive'
        filename = f"ProSpace-{'Setup-' if kind == 'installer' else ''}{release_version}-{platform}{extension}"
        directory = root / 'packages' / sha
        directory.mkdir(parents=True, exist_ok=True)
        if root not in directory.resolve().parents:
            raise ValueError('Package directory escapes update root')
        target = directory / filename
        if target.is_symlink():
            raise ValueError('Package must not be a symlink')
        if target.exists():
            if target.stat().st_size != size or digest(target) != sha:
                raise ValueError('Existing immutable package has been modified')
        else:
            with tempfile.NamedTemporaryFile(dir=directory, prefix='.package-', delete=False) as output:
                temporary = Path(output.name)
                copied = hashlib.sha256()
                total = 0
                with source.open('rb') as stream:
                    for chunk in iter(lambda: stream.read(1024 * 1024), b''):
                        output.write(chunk); copied.update(chunk); total += len(chunk)
                output.flush(); os.fsync(output.fileno())
            if copied.hexdigest() != sha or total != size:
                raise ValueError('Source package changed during publication')
            temporary.chmod(0o644)
            os.replace(temporary, target); temporary = None
        release = {'version': release_version, 'platform': platform, 'notes': notes,
                   'publishedAt': datetime.now(timezone.utc).isoformat(timespec='seconds'),
                   'fileName': filename, 'sha256': sha, 'size': size, 'kind': kind}
        catalog['releases'][platform] = release
        encoded = (json.dumps(catalog, ensure_ascii=False, indent=2) + '\n').encode('utf-8')
        if len(encoded) > 256 * 1024:
            raise ValueError('Catalog is too large')
        with tempfile.NamedTemporaryFile(dir=root, prefix='.catalog-', delete=False) as output:
            temporary = Path(output.name)
            output.write(encoded); output.flush(); os.fsync(output.fileno())
        temporary.chmod(0o644)
        os.replace(temporary, catalog_path); temporary = None
        return release
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
        lock_path.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--file', required=True, type=Path)
    parser.add_argument('--version', required=True)
    parser.add_argument('--platform', required=True, choices=sorted(PLATFORMS))
    parser.add_argument('--notes-file', type=Path)
    args = parser.parse_args()
    try:
        notes = args.notes_file.read_text('utf-8') if args.notes_file else ''
        print(json.dumps(publish(args.root, args.file, args.version, args.platform, notes), ensure_ascii=False, indent=2))
    except (OSError, ValueError, KeyError, TypeError) as error:
        parser.exit(1, f'Publication failed: {error}\n')


if __name__ == '__main__':
    main()
