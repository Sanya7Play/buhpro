import concurrent.futures
import importlib.util
import pathlib
import sqlite3
import tempfile
import time
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("subscriptions", ROOT / "tools/subscriptions.py")
subscriptions = importlib.util.module_from_spec(spec)
spec.loader.exec_module(subscriptions)


class SubscriptionDatabaseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.db = pathlib.Path(self.temp.name) / "test.sqlite"
        self.until = int(time.time()) + 3600
        with sqlite3.connect(self.db) as db:
            db.execute("CREATE TABLE auth_accounts(user_id TEXT PRIMARY KEY,email TEXT UNIQUE)")
            db.executemany("INSERT INTO auth_accounts VALUES(?,?)", [("a", "a@example.com"), ("b", "b@example.com")])
            db.executescript((ROOT / "migrations/subscriptions/001_subscriptions.sql").read_text())

    def test_migration_does_not_grant_existing_accounts(self):
        self.assertFalse(subscriptions.status(self.db, "a")["active"])

    def test_grant_and_duplicate_delivery(self):
        self.assertTrue(subscriptions.grant_access(self.db,"a",self.until,"payment:1")["applied"])
        self.assertFalse(subscriptions.grant_access(self.db,"a",self.until,"payment:1")["applied"])
        self.assertTrue(subscriptions.status(self.db,"a")["active"])
        self.assertFalse(subscriptions.status(self.db,"b")["active"])

    def test_event_collision_is_not_reused(self):
        subscriptions.grant_access(self.db,"a",self.until,"payment:1")
        for user, until in [("b",self.until),("a",self.until+1)]:
            with self.assertRaises(ValueError): subscriptions.grant_access(self.db,user,until,"payment:1")

    def test_out_of_order_grants_do_not_shorten_access(self):
        subscriptions.grant_access(self.db,"a",self.until+500,"payment:2")
        subscriptions.grant_access(self.db,"a",self.until,"payment:1")
        self.assertEqual(subscriptions.status(self.db,"a")["expires_at"],self.until+500)

    def test_revoke_requires_explicit_reactivation(self):
        subscriptions.grant_access(self.db,"a",self.until,"payment:1")
        subscriptions.revoke_access(self.db,"a","refund:1")
        self.assertFalse(subscriptions.status(self.db,"a")["active"])
        self.assertFalse(subscriptions.grant_access(self.db,"a",self.until,"payment:1")["applied"])
        with self.assertRaises(ValueError): subscriptions.grant_access(self.db,"a",self.until,"payment:2")
        subscriptions.grant_access(self.db,"a",self.until,"payment:2",reactivate=True)
        self.assertTrue(subscriptions.status(self.db,"a")["active"])

    def test_expired_and_future_periods(self):
        with self.assertRaises(ValueError): subscriptions.grant_access(self.db,"a",int(time.time())-1,"old")
        subscriptions.grant_access(self.db,"a",self.until,"future",starts_at=self.until-100)
        self.assertFalse(subscriptions.status(self.db,"a")["active"])

    def test_trial_only_once_and_can_upgrade(self):
        subscriptions.grant_access(self.db,"a",self.until,"trial:1",status="trialing")
        with self.assertRaises(ValueError): subscriptions.grant_access(self.db,"a",self.until+100,"trial:2",status="trialing")
        subscriptions.grant_access(self.db,"a",self.until+500,"payment:1")
        self.assertEqual(subscriptions.status(self.db,"a")["status"],"active")

    def test_unknown_user_and_database_are_not_created(self):
        with self.assertRaises(ValueError): subscriptions.grant_access(self.db,"missing",self.until,"payment:1")
        missing=pathlib.Path(self.temp.name)/"missing.sqlite"
        with self.assertRaises(FileNotFoundError): subscriptions.status(missing,"a")
        self.assertFalse(missing.exists())

    def test_concurrent_duplicate_deliveries_apply_once(self):
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as executor:
            outcomes=list(executor.map(lambda _: subscriptions.grant_access(self.db,"a",self.until,"payment:1"),range(4)))
        self.assertEqual(sum(result["applied"] for result in outcomes),1)

    def test_expiry_boundary_and_revoked_tombstone(self):
        subscriptions.grant_access(self.db,"a",self.until,"payment:1")
        with sqlite3.connect(self.db) as db:
            db.execute("UPDATE auth_subscriptions SET starts_at=0,expires_at=? WHERE user_id='a'",(int(time.time()),))
        self.assertFalse(subscriptions.status(self.db,"a")["active"])
        subscriptions.revoke_access(self.db,"b","refund-before-payment")
        with self.assertRaises(ValueError): subscriptions.grant_access(self.db,"b",self.until,"late-payment")

    def test_timezone_is_mandatory(self):
        with self.assertRaises(ValueError): subscriptions.epoch("2026-12-01T00:00:00")
        self.assertEqual(subscriptions.epoch("2026-12-01T03:00:00+03:00"),subscriptions.epoch("2026-12-01T00:00:00Z"))


if __name__ == "__main__":
    unittest.main()
