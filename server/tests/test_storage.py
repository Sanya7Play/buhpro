"""python tests/test_storage.py [/absolute/path/to/server]"""
import importlib.util
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

SPEC = importlib.util.spec_from_file_location("migrate_storage", Path(__file__).resolve().parents[1] / "tools/migrate_storage.py")
migration = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(migration)
BINARY = str(Path(sys.argv.pop(1)).resolve()) if len(sys.argv) > 1 and not sys.argv[1].startswith("-") else None


class MigrationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.old = self.root / "old-install"
        self.docs = self.old / "server_data"
        (self.docs / "dictionaries").mkdir(parents=True)
        for item in ("manifest.json", "documents.json", "dictionaries/dictionaries.json"):
            (self.docs / item).write_bytes(b'{"items": []}')
        self.keys = self.old / "keys"
        self.keys.mkdir()
        (self.keys / "key.pem").write_bytes(b"test private key - preserve bytes")
        self.db = self.old / "forum.sqlite"
        self.sql = sqlite3.connect(self.db)
        self.addCleanup(self.sql.close)
        self.sql.execute("PRAGMA journal_mode=WAL")
        self.sql.execute("PRAGMA wal_autocheckpoint=0")
        self.sql.execute("CREATE TABLE records(value TEXT)")
        self.sql.execute("INSERT INTO records VALUES('committed in WAL')")
        self.sql.commit()
        self.dest = self.root / "external storage" / "server"

    def run_migration(self, **kwargs):
        return migration.migrate(self.docs, self.db, self.keys, self.dest, **kwargs)

    def test_backup_includes_wal_and_preserves_sources(self):
        # SQLite updates reader locks in -shm even for a read-only connection.
        before = {p: p.read_bytes() for p in self.old.rglob("*") if p.is_file() and not p.name.endswith("-shm")}
        self.run_migration()
        with sqlite3.connect(self.dest / "forum/forum.sqlite") as sql:
            self.assertEqual(sql.execute("SELECT value FROM records").fetchall(), [("committed in WAL",)])
        for path, data in before.items():
            self.assertEqual(path.read_bytes(), data)
        self.assertEqual((self.dest / "keys/key.pem").read_bytes(), (self.keys / "key.pem").read_bytes())
        self.assertEqual((self.dest / "documents/documents.json").read_bytes(), (self.docs / "documents.json").read_bytes())

    def test_dry_run_does_not_create_destination(self):
        self.assertTrue(self.run_migration(dry_run=True)["dry_run"])
        self.assertFalse(self.dest.parent.exists())

    def test_reject_existing_destination(self):
        self.dest.mkdir(parents=True)
        (self.dest / "sentinel").write_text("keep")
        with self.assertRaises(ValueError): self.run_migration()
        self.assertEqual((self.dest / "sentinel").read_text(), "keep")

    def test_reject_relative_or_nested_destination(self):
        for dest in (Path("relative"), self.docs / "nested", self.old / "nested"):
            self.dest = dest
            with self.assertRaises(ValueError): self.run_migration()

    def test_reject_source_link(self):
        try: (self.docs / "link").symlink_to(self.keys, target_is_directory=True)
        except OSError: self.skipTest("Symlinks unavailable")
        with self.assertRaises(ValueError): self.run_migration()

    def test_failed_backup_removes_partial_output(self):
        self.sql.close()
        self.db.write_bytes(b"not a database")
        with self.assertRaises(sqlite3.DatabaseError): self.run_migration()
        self.assertFalse(self.dest.exists())
        self.assertEqual(list(self.dest.parent.glob(".prospace-migration-*")), [])

    def test_destination_appearing_during_copy_is_preserved(self):
        backup = migration.backup_database
        def competing_destination(source, target):
            backup(source, target)
            self.dest.mkdir()
            (self.dest / "sentinel").write_text("keep")
        with patch.object(migration, "backup_database", competing_destination):
            with self.assertRaises(FileExistsError): self.run_migration()
        self.assertEqual((self.dest / "sentinel").read_text(), "keep")

    def test_optional_reports_are_copied(self):
        reports = self.old / "reports"
        reports.mkdir()
        (reports / "report.pdf").write_bytes(b"test report")
        self.run_migration(reports=reports)
        self.assertEqual((self.dest / "reports/report.pdf").read_bytes(), b"test report")


@unittest.skipUnless(BINARY, "Pass a compiled server binary to test path resolution")
class ServerPathTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("DOCUMENT_SERVER_") and k != "ANALYTICS_REPORT_DIR"}

    def paths(self, cwd, **env):
        return subprocess.run([BINARY, "--print-storage-paths"], cwd=cwd, env=dict(self.env, **env), capture_output=True, text=True, timeout=10)

    def test_defaults_do_not_depend_on_working_directory(self):
        other = self.root / "unrelated"; other.mkdir()
        first = self.paths(self.root); second = self.paths(other)
        self.assertEqual(first.returncode, 0, first.stderr)
        self.assertEqual(first.stdout, second.stdout)
        self.assertTrue(all(Path(value).is_absolute() for value in json.loads(first.stdout).values()))

    def test_custom_root_and_individual_database_override(self):
        root = self.root / "persistent data"
        db = self.root / "shared.sqlite"
        result = self.paths(self.root, DOCUMENT_SERVER_STORAGE_ROOT=str(root), DOCUMENT_SERVER_FORUM_DB_PATH=str(db))
        self.assertEqual(result.returncode, 0, result.stderr)
        paths = json.loads(result.stdout)
        self.assertEqual(Path(paths["documents"]), root / "documents")
        self.assertEqual(Path(paths["forumDatabase"]), db)
        self.assertFalse(root.exists())

    def test_reject_relative_empty_and_application_paths(self):
        for name in ("DOCUMENT_SERVER_STORAGE_ROOT", "DOCUMENT_SERVER_DATA_ROOT", "DOCUMENT_SERVER_FORUM_DB_PATH", "DOCUMENT_SERVER_KEYS_ROOT", "ANALYTICS_REPORT_DIR"):
            for value in ("", "relative/data", str(Path(BINARY).parent / "data")):
                result = self.paths(self.root, **{name: value})
                self.assertNotEqual(result.returncode, 0, (name, value))

    def test_symlink_to_application_is_rejected(self):
        link = self.root / "linked-app"
        try: link.symlink_to(Path(BINARY).parent, target_is_directory=True)
        except OSError: self.skipTest("Symlinks unavailable")
        self.assertNotEqual(self.paths(self.root, DOCUMENT_SERVER_STORAGE_ROOT=str(link / "data")).returncode, 0)


if __name__ == "__main__": unittest.main()
