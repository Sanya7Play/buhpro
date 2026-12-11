#!/usr/bin/env python3
"""Copy an existing installation into an external server data root.

Stop the server before copying. Sources are never changed or deleted.
The SQLite backup API includes committed transactions still in a WAL file.
No third-party Python packages are needed.
"""
import argparse
from contextlib import closing
import json
import os
from pathlib import Path
import shutil
import sqlite3
import tempfile
import time


def absolute_path(value):
    path = Path(value).expanduser()
    if not path.is_absolute():
        raise ValueError(f"An absolute path is required: {value}")
    return path


def checked_tree(value):
    path = absolute_path(value)
    if not path.is_dir() or path.is_symlink():
        raise ValueError(f"Source must be an existing directory, not a symlink: {path}")
    for item in path.rglob("*"):
        if item.is_symlink() or not (item.is_file() or item.is_dir()):
            raise ValueError(f"Unsupported link or special file: {item}")
    return path.resolve()


def plan(documents, database, keys, destination, reports=None):
    documents, keys = checked_tree(documents), checked_tree(keys)
    for marker in ("manifest.json", "documents.json", "dictionaries/dictionaries.json"):
        if not (documents / marker).is_file():
            raise ValueError(f"Document dataset is missing {marker}: {documents}")
    database = absolute_path(database)
    if not database.is_file() or database.is_symlink():
        raise ValueError(f"SQLite database does not exist or is a symlink: {database}")
    database = database.resolve()
    destination = absolute_path(destination)
    if destination.exists() or destination.is_symlink():
        raise ValueError(f"Destination already exists; nothing will be overwritten: {destination}")
    destination = destination.resolve()
    report_source = checked_tree(reports) if reports else None
    for source in (documents, keys, database.parent, report_source):
        if source and (destination == source or source in destination.parents):
            raise ValueError(f"Destination cannot be inside a source directory: {source}")
    return dict(documents=documents, database=database, keys=keys,
                destination=destination, reports=report_source)


def backup_database(source, target):
    started = time.monotonic()

    def progress(_status, _remaining, _total):
        if time.monotonic() - started > 60:
            raise TimeoutError("SQLite backup timed out; stop the server and retry")

    with closing(sqlite3.connect(source.as_uri() + "?mode=ro", uri=True, timeout=5)) as old:
        with closing(sqlite3.connect(target, timeout=5)) as new:
            old.backup(new, pages=256, progress=progress)
            result = new.execute("PRAGMA integrity_check").fetchall()
            if result != [("ok",)]:
                raise ValueError(f"SQLite integrity check failed: {result}")
    os.chmod(target, 0o600)


def migrate(documents, database, keys, destination, reports=None, dry_run=False):
    paths = plan(documents, database, keys, destination, reports)
    result = {name: str(path) if path else None for name, path in paths.items()}
    if dry_run:
        return dict(result, dry_run=True)
    destination = paths["destination"]
    destination.parent.mkdir(parents=True, exist_ok=True)
    # Prepare everything in the destination filesystem, before reserving the root.
    stage = Path(tempfile.mkdtemp(prefix=".prospace-migration-", dir=destination.parent))
    reserved = False
    try:
        shutil.copytree(paths["documents"], stage / "documents")
        shutil.copytree(paths["keys"], stage / "keys")
        os.chmod(stage / "keys", 0o700)
        for key in (stage / "keys").rglob("*"):
            if key.is_file():
                os.chmod(key, 0o600)
        (stage / "forum").mkdir(mode=0o700)
        backup_database(paths["database"], stage / "forum" / "forum.sqlite")
        if paths["reports"]:
            shutil.copytree(paths["reports"], stage / "reports")
        else:
            (stage / "reports").mkdir(mode=0o700)
        # Exclusive mkdir also protects against a destination appearing mid-copy.
        destination.mkdir(mode=0o700)
        reserved = True
        for child in stage.iterdir():
            child.rename(destination / child.name)
    except BaseException:
        if reserved:
            shutil.rmtree(destination)
        raise
    finally:
        shutil.rmtree(stage)
    return dict(result, dry_run=False, forum_database=str(destination / "forum/forum.sqlite"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("documents", "database", "keys", "destination"):
        parser.add_argument("--" + name, required=True, help="Absolute path")
    parser.add_argument("--reports", help="Optional absolute directory of existing reports")
    parser.add_argument("--dry-run", action="store_true", help="Validate and print paths without copying")
    args = parser.parse_args()
    try:
        print(json.dumps(migrate(**vars(args)), ensure_ascii=False, indent=2))
    except (OSError, ValueError, sqlite3.Error, TimeoutError) as error:
        parser.exit(1, f"Migration failed: {error}\n")


if __name__ == "__main__":
    main()
