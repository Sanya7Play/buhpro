#!/usr/bin/env python3
"""Daily cohort PDF worker. Invoked asynchronously by the Qt server."""
import argparse
import contextlib
import datetime as dt
import hashlib
import json
import os
import pathlib
import sqlite3
import tempfile

from analytics_report import ACTIVE, report

FORMAT_VERSION = 1
COHORT_LIMIT = 60


@contextlib.contextmanager
def output_lock(directory):
    """OS advisory lock: released on process exit, including forced termination."""
    directory.mkdir(parents=True, exist_ok=True)
    with (directory / ".daily-report.lock").open("a+b") as stream:
        stream.seek(0, 2)
        if stream.tell() == 0:
            stream.write(b"0"); stream.flush()
        stream.seek(0)
        if os.name == "nt":
            import msvcrt
            try:
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError as exc:
                raise BlockingIOError("Another PDF worker is running") from exc
        else:
            import fcntl
            fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        try:
            yield
        finally:
            stream.seek(0)
            if os.name == "nt":
                msvcrt.locking(stream.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(stream, fcntl.LOCK_UN)


def paths(directory, day):
    base = directory / ("cohort-" + day.isoformat())
    return base.with_suffix(".pdf"), base.with_suffix(".json")


def complete(directory, day):
    pdf, marker = paths(directory, day)
    try:
        data = json.loads(marker.read_text(encoding="utf-8"))
        return (data["format_version"] == FORMAT_VERSION and data["as_of"] == day.isoformat()
                and pdf.stat().st_size == data["bytes"] and data["bytes"] > 1000
                and hashlib.sha256(pdf.read_bytes()).hexdigest() == data["sha256"])
    except (OSError, ValueError, KeyError, TypeError):
        return False


def load_snapshot(database, day):
    with contextlib.closing(sqlite3.connect(database.resolve().as_uri() + "?mode=ro", uri=True, timeout=5)) as db:
        db.execute("PRAGMA query_only=ON"); db.execute("BEGIN")
        registration, meta = report(db, "registration", day, horizons=range(31))
        versions, _ = report(db, "version_exposure", day, horizons=range(31))
        cutoff = int(dt.datetime.combine(day, dt.time(), dt.timezone.utc).timestamp())
        names = ",".join("?" for _ in ACTIVE)
        active = db.execute(f"SELECT COUNT(DISTINCT user_id) FROM analytics_events WHERE occurred_at>=? AND occurred_at<? AND received_at<? AND event_name IN ({names})", (cutoff-86400, cutoff, cutoff, *ACTIVE)).fetchone()[0]
    return registration[-COHORT_LIMIT:], versions[-COHORT_LIMIT:], dict(meta, active_yesterday=active)


def render_pdf(destination, day, registration, versions, meta, demo=False):
    # Import inside the worker: a missing dependency never prevents the HTTPS server from starting.
    from reportlab.pdfgen import canvas
    from reportlab.pdfbase import pdfmetrics
    from reportlab.pdfbase.ttfonts import TTFont
    from reportlab.lib.colors import HexColor, Color, white
    from reportlab.lib.pagesizes import A4, landscape
    fonts = pathlib.Path(__file__).resolve().parent / "report_fonts"
    for name, file in (("Inter", "Inter-Regular.ttf"), ("InterBold", "Inter-SemiBold.ttf")):
        pdfmetrics.registerFont(TTFont(name, str(fonts / file)))
    width, height = landscape(A4)
    c = canvas.Canvas(str(destination), pagesize=(width,height), pageCompression=1)
    c.setTitle("Когортный отчёт | " + day.isoformat())
    c.setAuthor("Сервер приложения")
    purple = HexColor("#7254BF"); ink = HexColor("#222333"); muted = HexColor("#687080")
    pages = []
    for i in range(0, max(1,len(registration)), 13):
        pages.append(("Когорты регистрации", registration[i:i+13], "Все регистрации после начала сбора, включая пользователей без входа."))
    groups = {}
    for row in versions:
        groups.setdefault(row["client_version"], []).append(row)
    for version, rows in sorted(groups.items()):
        for i in range(0,len(rows),13):
            pages.append(("Первое использование версии " + version, rows[i:i+13], "Возврат на любой версии. Один пользователь может входить в несколько версий."))
    if not groups:
        pages.append(("Когорты версий", [], "После обновления клиента здесь появятся данные о первом использовании версий."))

    def text(x,y,value,size=9,color=ink,bold=False,align="left"):
        c.setFont("InterBold" if bold else "Inter",size); c.setFillColor(color)
        getattr(c,{"left":"drawString","right":"drawRightString","center":"drawCentredString"}[align])(x,y,str(value))

    def heat(value):
        base=(.96,.95,.99); end=(.38,.24,.68)
        return Color(*(base[i]+(end[i]-base[i])*value for i in range(3)))

    def retention(horizon):
        eligible=sum(r[f"eligible_d{horizon}"] for r in registration)
        active=sum(r[f"active_d{horizon}"] for r in registration if r[f"eligible_d{horizon}"])
        return f"{active/eligible:.1%}".replace(".",",") if eligible else "-"

    for number,(title,rows,description) in enumerate(pages,1):
        c.setFillColor(HexColor("#F7F8FB")); c.rect(0,0,width,height,fill=1,stroke=0)
        c.setFillColor(purple); c.rect(36,height-40,28,3,fill=1,stroke=0)
        text(75,height-40,"АНАЛИТИКА ПРИЛОЖЕНИЯ",9,purple,True)
        text(width-36,height-40,"ДЕМО / СИНТЕТИЧЕСКИЕ ДАННЫЕ" if demo else "ЕЖЕДНЕВНЫЙ ОТЧЁТ",8,muted,align="right")
        text(36,height-78,"Когортное удержание",25,ink,True)
        text(36,height-99,f"Срез на {day.isoformat()}, 00:00 UTC  |  Последний полный день: {(day-dt.timedelta(days=1)).isoformat()}",10,muted)
        cards=[("Активны за последний день",str(meta["active_yesterday"])),("Удержание D1",retention(1)),("Удержание D7",retention(7)),("Удержание D30",retention(30))]
        card_w=(width-72-30)/4
        for i,(label,value) in enumerate(cards):
            x=36+i*(card_w+10)
            c.setFillColor(white);c.roundRect(x,height-176,card_w,59,9,fill=1,stroke=0)
            text(x+12,height-136,label,8,muted)
            text(x+12,height-163,value,21,purple,True)
        text(36,height-191,"D1/D7/D30: взвешенные доли среди зрелых когорт регистрации, включённых в отчёт.",8,muted)
        text(36,height-219,title,13,ink,True)
        text(36,height-237,description,8,muted)
        top=height-262; left=146; cell_w=(width-36-left)/31; row_h=16
        text(36,top+8,"Дата когорты",8,muted,True)
        text(134,top+8,"N",8,muted,True,align="right")
        for d in range(31):text(left+(d+.5)*cell_w,top+8,f"D{d}",7,muted,align="center")
        if not rows:
            c.setFillColor(white);c.roundRect(36,top-128,width-72,116,8,fill=1,stroke=0)
            text(width/2,top-56,"Пока нет когорт для этого раздела",15,ink,True,align="center")
            text(width/2,top-80,"Отчёт создан. Данные появятся после регистрации или активности пользователей.",9,muted,align="center")
        for i,row in enumerate(rows):
            y=top-(i+1)*row_h
            text(36,y+4,row["cohort_date"],8)
            text(134,y+4,row["users"],8,muted,align="right")
            for d in range(31):
                value=row[f"retention_d{d}"];x=left+d*cell_w
                c.setFillColor(HexColor("#E8EBF0") if value=="" else heat(value))
                c.rect(x+.5,y+.5,cell_w-1,row_h-1,fill=1,stroke=0)
                text(x+cell_w/2,y+4,"-" if value=="" else str(round(value*100)),7,muted if value=="" else (white if value>=.55 else ink),align="center")
                if value!="" and row[f"provisional_d{d}"]:
                    c.setFillColor(HexColor("#DB9B32"));c.circle(x+cell_w-2.5,y+row_h-2.5,1.15,fill=1,stroke=0)
        y=94
        text(36,y+18,"Удержание, %",8,muted,True)
        for i,value in enumerate((0,.25,.5,.75,1)):
            x=36+i*43;c.setFillColor(heat(value));c.rect(x,y-1,12,10,fill=1,stroke=0)
            text(x+16,y,round(value*100),7,muted)
        text(272,y,"-  День ещё не завершён",8,muted)
        c.setFillColor(HexColor("#DB9B32"));c.circle(469,y+3,2,fill=1,stroke=0)
        text(478,y,"Возможна поздняя доставка (до 7 суток)",8,muted)
        text(36,73,"N = уникальные аккаунты. Dn = активность именно в день n после дня когорты; повторные события не увеличивают N.",8,muted)
        text(36,59,f"Показаны последние {COHORT_LIMIT} когорт каждого типа. До начала сбора: {meta['pre_collection_accounts']} аккаунтов (исключены из регистрации).",8,muted)
        text(36,32,"Начало сбора: "+meta["collection_started_at_utc"][:10]+"  |  Данные и границы суток: UTC",7,muted)
        text(width-36,32,f"{number} / {len(pages)}",8,muted,align="right")
        c.showPage()
    c.save()


def publish(database, directory, day):
    registration, versions, meta = load_snapshot(database, day)
    pdf, marker = paths(directory, day)
    # No successful marker until the PDF is fully written and atomically published.
    handle, name = tempfile.mkstemp(prefix=".cohort-",suffix=".pdf.tmp",dir=directory)
    os.close(handle); temporary=pathlib.Path(name)
    marker_tmp=None
    try:
        render_pdf(temporary,day,registration,versions,meta)
        data=temporary.read_bytes()
        if not data.startswith(b"%PDF-") or b"%%EOF" not in data[-1024:]:
            raise ValueError("Incomplete PDF output")
        with temporary.open("r+b") as stream:os.fsync(stream.fileno())
        record={"format_version":FORMAT_VERSION,"as_of":day.isoformat(),"bytes":len(data),
                "sha256":hashlib.sha256(data).hexdigest(),"generated_at":dt.datetime.now(dt.timezone.utc).isoformat(),
                "cohort_limit":COHORT_LIMIT,"metadata":meta}
        handle,name=tempfile.mkstemp(prefix=".cohort-",suffix=".json.tmp",dir=directory)
        marker_tmp=pathlib.Path(name)
        with os.fdopen(handle,"w",encoding="utf-8") as stream:
            json.dump(record,stream,ensure_ascii=False,indent=2);stream.write("\n");stream.flush();os.fsync(stream.fileno())
        os.replace(temporary,pdf);os.replace(marker_tmp,marker)
    finally:
        temporary.unlink(missing_ok=True)
        if marker_tmp:marker_tmp.unlink(missing_ok=True)
    return pdf


def daily(database, directory, through):
    if through>dt.datetime.now(dt.timezone.utc).date():raise ValueError("Future cutoff is not allowed")
    with output_lock(directory):
        # A killed worker may leave temporary files; no live worker can own them under this lock.
        for temporary in directory.glob(".cohort-*.tmp"):temporary.unlink(missing_ok=True)
        with contextlib.closing(sqlite3.connect(database.resolve().as_uri()+"?mode=ro",uri=True,timeout=5)) as db:
            row=db.execute("SELECT value FROM analytics_meta WHERE key='collection_started_at'").fetchone()
            if not row:raise ValueError("Analytics collection has not been initialized")
            first=dt.datetime.fromtimestamp(int(row[0]),dt.timezone.utc).date()+dt.timedelta(days=1)
        missing=[]
        day=first
        while day<=through:
            if not complete(directory,day):missing.append(day)
            day+=dt.timedelta(days=1)
        if not missing:return {"status":"up_to_date","complete_through":through.isoformat()}
        day=missing[0];publish(database,directory,day)
        return {"status":"created","as_of":day.isoformat(),"remaining":len(missing)-1,
                "complete_through":through.isoformat() if len(missing)==1 else ""}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db",required=True,type=pathlib.Path)
    parser.add_argument("--output-dir",required=True,type=pathlib.Path)
    parser.add_argument("--through",required=True,type=dt.date.fromisoformat,help="Generate oldest missing daily report, up to this exclusive UTC cutoff")
    args=parser.parse_args()
    try:
        print(json.dumps(daily(args.db,args.output_dir,args.through)))
    except BlockingIOError:
        print(json.dumps({"status":"busy","complete_through":""}))
    except Exception as exc:
        parser.exit(1,f"Daily cohort PDF failed: {exc}\n")


if __name__=="__main__":main()
