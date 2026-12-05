"""Kills the SQL Server sessions that the on-device tests ask for.

A device can't KILL its own session, so the tests that need a dropped
connection write their @@SPID into tempdb.dbo.dv_kill, and this kills it.
Run it next to the test, as sa (password from ../secrets.yaml):

    python device/kill-helper.py [host] [seconds]

Needs python-tds (pip install python-tds).
"""
import pathlib
import re
import sys
import time

import pytds

host = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.1"
until = time.time() + (float(sys.argv[2]) if len(sys.argv) > 2 else 600)
secrets = pathlib.Path(__file__).resolve().parent.parent / "secrets.yaml"
password = next(m.group(1) for line in secrets.read_text(encoding="utf-8").splitlines()
                if (m := re.match(r'\s*sql_password:\s*"?(.*?)"?\s*$', line)))

with pytds.connect(host, database="tempdb", user="sa", password=password, autocommit=True) as conn:
    cur = conn.cursor()
    while time.time() < until:
        try:
            cur.execute("SELECT spid FROM dbo.dv_kill WHERE done = 0")
            for (spid,) in cur.fetchall():
                try:
                    cur.execute(f"KILL {int(spid)}")
                    print(f"{time.strftime('%H:%M:%S')} killed session {spid}", flush=True)
                except pytds.Error as e:
                    print(f"{time.strftime('%H:%M:%S')} KILL {spid}: {e}", flush=True)
                cur.execute("UPDATE dbo.dv_kill SET done = 1 WHERE spid = %s", (spid,))
        except pytds.Error:
            pass  # the table doesn't exist yet
        time.sleep(0.2)
