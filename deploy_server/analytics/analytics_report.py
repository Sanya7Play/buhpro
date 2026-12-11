#!/usr/bin/env python3
"""Read-only, local administrator export. Python 3.9+, standard library only."""
import argparse
import csv
import datetime as dt
import json
import pathlib
import sqlite3

ACTIVE = ("app_opened", "app_active", "screen_viewed", "document_opened",
          "forum_topic_created", "forum_reply_created", "support_submitted")
PRODUCTIVE = ("document_opened", "forum_topic_created", "forum_reply_created")
FIELDS = ["cohort_type", "cohort_date", "client_version", "users", "as_of_utc_exclusive"]
for horizon in (1, 7, 30):
    FIELDS += [f"eligible_d{horizon}", f"active_d{horizon}", f"retention_d{horizon}", f"provisional_d{horizon}"]
FIELDS += ["eligible_activation_7d", "activated_7d", "activation_7d", "provisional_activation_7d"]


def report(db, mode, as_of, horizons=(1, 7, 30)):
    """as_of is an exclusive UTC date: incomplete current days are never zeros."""
    horizons = tuple(horizons)
    if not horizons or any(type(d) is not int or not 0 <= d <= 30 for d in horizons) or len(set(horizons)) != len(horizons):
        raise ValueError("Horizons must be distinct integers D0..D30")
    cutoff = int(dt.datetime.combine(as_of, dt.time(), dt.timezone.utc).timestamp())
    meta = dict(db.execute("SELECT key,value FROM analytics_meta"))
    if meta.get("schema_version") != "1":
        raise ValueError("Unsupported analytics schema")
    started = int(meta["collection_started_at"])
    if cutoff <= started:
        raise ValueError("as-of must be after collection started")
    # Registration includes every new account, including accounts which never log in.
    # Version exposure allows one membership per user AND version; membership is fixed.
    if mode == "registration":
        anchors = """SELECT user_id, CAST(strftime('%s',created_at) AS INTEGER)/86400 AS day,
                     '' AS version FROM auth_accounts
                     WHERE CAST(strftime('%s',created_at) AS INTEGER)>=:started
                       AND CAST(strftime('%s',created_at) AS INTEGER)<:cutoff"""
    elif mode == "version_exposure":
        anchors = """SELECT user_id,MIN(occurred_at)/86400 AS day,client_version AS version
                     FROM analytics_events WHERE source='client' AND occurred_at>=:started
                     AND occurred_at<:cutoff AND received_at<:cutoff
                     GROUP BY user_id,client_version"""
    else:
        raise ValueError("Unknown cohort mode")
    active_sql = ",".join("'" + s + "'" for s in ACTIVE)
    productive_sql = ",".join("'" + s + "'" for s in PRODUCTIVE)
    day_counts = ",".join(f"MAX(CASE WHEN e.occurred_at/86400=a.day+{d} THEN 1 ELSE 0 END) AS d{d}" for d in horizons)
    day_sums = ",".join(f"SUM(d{d})" for d in horizons)
    sql = f"""WITH anchors AS ({anchors}), per_user AS (
        SELECT a.user_id,a.day,a.version,
          {day_counts},
          MAX(CASE WHEN e.occurred_at/86400 BETWEEN a.day AND a.day+6
                    AND e.event_name IN ({productive_sql}) THEN 1 ELSE 0 END) AS activated
        FROM anchors a LEFT JOIN analytics_events e ON e.user_id=a.user_id
          AND e.occurred_at>=a.day*86400 AND e.occurred_at<(a.day+31)*86400
          AND e.occurred_at<:cutoff AND e.received_at<:cutoff
          AND e.event_name IN ({active_sql})
        GROUP BY a.user_id,a.day,a.version)
        SELECT day,version,COUNT(*),{day_sums},SUM(activated)
        FROM per_user GROUP BY day,version ORDER BY day,version"""
    rows = []
    cutoff_day = cutoff // 86400
    for values in db.execute(sql, {"started": started, "cutoff": cutoff}):
        day, version, size = values[:3]
        counts, activated = values[3:-1], values[-1]
        row = {"cohort_type": mode, "cohort_date": dt.datetime.fromtimestamp(day * 86400, dt.timezone.utc).date().isoformat(),
               "client_version": version, "users": size, "as_of_utc_exclusive": as_of.isoformat()}
        for horizon, count in zip(horizons, counts):
            mature = day + horizon < cutoff_day
            row.update({f"eligible_d{horizon}": size if mature else 0,
                        f"active_d{horizon}": count if mature else "",
                        f"retention_d{horizon}": round(count / size, 6) if mature else "",
                        f"provisional_d{horizon}": int(day + horizon + 8 > cutoff_day) if mature else ""})
        mature = day + 6 < cutoff_day
        row.update(eligible_activation_7d=size if mature else 0,
                   activated_7d=activated if mature else "",
                   activation_7d=round(activated / size, 6) if mature else "",
                   provisional_activation_7d=int(day + 14 > cutoff_day) if mature else "")
        rows.append(row)
    excluded = db.execute("SELECT COUNT(*) FROM auth_accounts WHERE CAST(strftime('%s',created_at) AS INTEGER)<?", (started,)).fetchone()[0]
    return rows, {"schema_version": 1, "mode": mode, "collection_started_at_utc":
                  dt.datetime.fromtimestamp(started, dt.timezone.utc).isoformat(),
                  "as_of_utc_exclusive": as_of.isoformat(), "pre_collection_accounts": excluded,
                  "max_client_delay_days": 7, "activity_events": ACTIVE,
                  "activation_events": PRODUCTIVE, "activation_window": "calendar days D0 through D6 UTC",
                  "retention": "exact calendar day UTC; unique users; fractions 0..1",
                  "version_retention": "any active version after first exposure; users can belong to multiple versions"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", required=True, type=pathlib.Path)
    parser.add_argument("--output", required=True, type=pathlib.Path, help="cohort CSV; metadata saved beside it as .json")
    parser.add_argument("--cohort", choices=("registration", "version_exposure"), default="registration")
    parser.add_argument("--as-of", type=dt.date.fromisoformat, default=dt.datetime.now(dt.timezone.utc).date(),
                        help="exclusive UTC date, YYYY-MM-DD; defaults to today")
    parser.add_argument("--events-output", type=pathlib.Path, help="optional raw CSV, internal account IDs only")
    args = parser.parse_args()
    if args.as_of > dt.datetime.now(dt.timezone.utc).date():
        parser.error("as-of cannot be in the future")
    paths=[args.db.resolve(),args.output.resolve(),args.output.with_suffix('.json').resolve()]
    if args.events_output:paths.append(args.events_output.resolve())
    if len(set(paths)) != len(paths):parser.error("database and output paths must be different")
    # mode=ro refuses to create a missing database. A transaction gives a consistent WAL snapshot.
    try:
        with sqlite3.connect(args.db.resolve().as_uri() + "?mode=ro", uri=True, timeout=5) as db:
            db.execute("PRAGMA query_only=ON"); db.execute("BEGIN")
            rows, meta = report(db, args.cohort, args.as_of)
            args.output.parent.mkdir(parents=True, exist_ok=True)
            fields = FIELDS
            with args.output.open("w", encoding="utf-8-sig", newline="") as file:
                writer=csv.DictWriter(file, fieldnames=fields);writer.writeheader();writer.writerows(rows)
            args.output.with_suffix(".json").write_text(json.dumps(meta, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
            if args.events_output:
                cutoff=int(dt.datetime.combine(args.as_of,dt.time(),dt.timezone.utc).timestamp())
                cursor=db.execute("SELECT user_id,event_id,event_name,occurred_at,received_at,source,client_version,session_id,screen FROM analytics_events WHERE occurred_at<? AND received_at<? ORDER BY occurred_at,user_id,event_id", (cutoff,cutoff))
                args.events_output.parent.mkdir(parents=True,exist_ok=True)
                with args.events_output.open("w",encoding="utf-8-sig",newline="") as file:
                    writer=csv.writer(file);writer.writerow([c[0] for c in cursor.description]);writer.writerows(cursor)
        print(f"Exported {len(rows)} cohorts to {args.output}")
    except (sqlite3.Error, ValueError, OSError) as exc:
        parser.exit(1, f"Export failed: {exc}\n")


if __name__ == "__main__":
    main()
