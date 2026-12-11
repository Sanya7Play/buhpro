#!/usr/bin/env python3
"""Local subscription administration / importable website-backend helper.

This is not an HTTP endpoint. Call only after verifying a payment on the server.
The database must already have been initialized by the application server.
"""
import argparse
import contextlib
import datetime as dt
import json
import pathlib
import sqlite3
import time


@contextlib.contextmanager
def connection(database):
    path = pathlib.Path(database).resolve(strict=True)
    db = sqlite3.connect(path.as_uri() + "?mode=rw", uri=True, timeout=5)
    db.row_factory = sqlite3.Row
    db.execute("PRAGMA foreign_keys=ON")
    try:
        yield db
    finally:
        db.close()


def epoch(value):
    """Read an explicit UTC offset or a Unix timestamp. Never guess local time."""
    try:
        result = int(value)
    except ValueError:
        date = dt.datetime.fromisoformat(value.replace("Z", "+00:00"))
        if date.tzinfo is None:
            raise ValueError("Specify a timezone, e.g. 2026-12-01T00:00:00Z")
        result = int(date.timestamp())
    if not 0 <= result <= 253402300799:
        raise ValueError("Timestamp is outside the supported range")
    return result


def status(database, user_id):
    with connection(database) as db:
        if not db.execute("SELECT 1 FROM auth_accounts WHERE user_id=?", (user_id,)).fetchone():
            raise ValueError("Unknown account user_id")
        row = db.execute("SELECT * FROM auth_subscriptions WHERE user_id=?", (user_id,)).fetchone()
        now = int(time.time())
        result = dict(row) if row else {"user_id": user_id, "status": "none"}
        result["active"] = bool(row and row["status"] in ("active", "trialing")
                                and row["starts_at"] <= now < row["expires_at"])
        result["server_time"] = now
        return result


def _change(database, user_id, event_id, action, payload):
    if not isinstance(event_id, str) or not 1 <= len(event_id) <= 200:
        raise ValueError("A stable, unique event_id of 1-200 characters is required")
    encoded = json.dumps(payload, sort_keys=True, separators=(",", ":"))
    with connection(database) as db, db:
        db.execute("BEGIN IMMEDIATE")
        if not db.execute("SELECT 1 FROM auth_accounts WHERE user_id=?", (user_id,)).fetchone():
            raise ValueError("Unknown account user_id")
        previous = db.execute("SELECT user_id,action,payload FROM auth_subscription_events WHERE event_id=?",
                              (event_id,)).fetchone()
        if previous:
            if tuple(previous) != (user_id, action, encoded):
                raise ValueError("event_id already used for different data")
            return {"applied": False, "event_id": event_id}
        now = int(time.time())
        row = db.execute("SELECT * FROM auth_subscriptions WHERE user_id=?", (user_id,)).fetchone()
        if action == "grant":
            starts = payload["starts_at"] if payload["starts_at"] is not None else now
            expires, state = payload["expires_at"], payload["status"]
            if expires <= max(now, starts):
                raise ValueError("Expiry must be later than the start and the current server time")
            if row and row["status"] == "revoked" and not payload["reactivate"]:
                raise ValueError("Access was revoked; an explicit reactivate decision is required")
            if state == "trialing" and db.execute(
                "SELECT 1 FROM auth_subscription_events WHERE user_id=? AND action='grant' LIMIT 1", (user_id,)
            ).fetchone():
                raise ValueError("Trial is only available before the first grant")
            if row and row["status"] != "revoked" and row["expires_at"] > now:
                if max(starts, row["starts_at"]) > min(expires, row["expires_at"]):
                    raise ValueError("Disjoint subscription periods cannot be merged")
                # Late/duplicated payment notifications cannot shorten paid access.
                starts = min(starts, row["starts_at"])
                expires = max(expires, row["expires_at"])
                if row["status"] == "active":
                    state = "active"
        else:
            starts = row["starts_at"] if row else 0
            expires = row["expires_at"] if row else 1
            state = "revoked"
        db.execute("""INSERT INTO auth_subscriptions(user_id,status,starts_at,expires_at,updated_at)
                      VALUES(?,?,?,?,?) ON CONFLICT(user_id) DO UPDATE SET
                      status=excluded.status, starts_at=excluded.starts_at,
                      expires_at=excluded.expires_at, updated_at=excluded.updated_at""",
                   (user_id, state, starts, expires, now))
        db.execute("INSERT INTO auth_subscription_events(event_id,user_id,action,payload,created_at) VALUES(?,?,?,?,?)",
                   (event_id, user_id, action, encoded, now))
        return {"applied": True, "event_id": event_id}


def grant_access(database, user_id, expires_at, event_id, *, status="active", starts_at=None, reactivate=False):
    if status not in ("active", "trialing"):
        raise ValueError("status must be active or trialing")
    for value in (expires_at, starts_at):
        if value is not None and (type(value) is not int or not 0 <= value <= 253402300799):
            raise ValueError("Times must be integer Unix UTC seconds")
    if expires_at is None or type(reactivate) is not bool:
        raise ValueError("expires_at and a boolean reactivate are required")
    return _change(database, user_id, event_id, "grant", {
        "expires_at": expires_at, "starts_at": starts_at, "status": status, "reactivate": reactivate})


def revoke_access(database, user_id, event_id, *, reason=""):
    if not isinstance(reason, str) or len(reason) > 500:
        raise ValueError("reason must be at most 500 characters")
    return _change(database, user_id, event_id, "revoke", {"reason": reason})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", required=True, help="Existing shared forum.sqlite, never a copy")
    identity = parser.add_mutually_exclusive_group(required=True)
    identity.add_argument("--user-id")
    identity.add_argument("--email")
    actions = parser.add_subparsers(dest="action", required=True)
    actions.add_parser("status")
    grant = actions.add_parser("grant")
    grant.add_argument("--until", type=epoch, required=True)
    grant.add_argument("--starts-at", type=epoch)
    grant.add_argument("--status", choices=("active", "trialing"), default="active")
    grant.add_argument("--reactivate", action="store_true")
    grant.add_argument("--event-id", required=True)
    revoke = actions.add_parser("revoke")
    revoke.add_argument("--event-id", required=True)
    revoke.add_argument("--reason", default="")
    args = parser.parse_args()
    try:
        user_id = args.user_id
        if args.email:
            with connection(args.db) as db:
                row = db.execute("SELECT user_id FROM auth_accounts WHERE email=?",
                                 (args.email.strip().lower(),)).fetchone()
                if not row:
                    raise ValueError("Unknown email")
                user_id = row[0]
        if args.action == "grant":
            result = grant_access(args.db, user_id, args.until, args.event_id, status=args.status,
                                  starts_at=args.starts_at, reactivate=args.reactivate)
        elif args.action == "revoke":
            result = revoke_access(args.db, user_id, args.event_id, reason=args.reason)
        else:
            result = {}
        result["subscription"] = status(args.db, user_id)
        print(json.dumps(result, ensure_ascii=False, indent=2))
    except (sqlite3.Error, OSError, ValueError) as error:
        parser.exit(1, f"Subscription update failed: {error}\n")


if __name__ == "__main__":
    main()
