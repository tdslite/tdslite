#!/usr/bin/env python3
# ____________________________________________________
# Fault-injection tests: runs fault_client through a
# Toxiproxy proxy to SQL Server, under one network fault
# ("toxic") at a time, and checks that tdslite:
#
#  - never reports wrong data as a success ("wrong" lines),
#  - never crashes, and never hangs past its I/O timeout,
#  - reconnects and works fully once the fault is gone.
#
# Faults that only slow the connection down (latency,
# bandwidth, tiny TCP segments) must not fail any step.
#
# Usage: run_faults.py [--api URL] [--listen HOST:PORT]
#                      [--connect HOST:PORT] [--upstream HOST:PORT]
#                      [--quick] <fault_client> <sa password>
#
# --listen is where Toxiproxy listens, --connect where the
# client reaches it (default: --listen; they differ when
# Toxiproxy runs in a container), and --upstream where
# Toxiproxy reaches SQL Server.
#
# Toxiproxy must be running (toxiproxy-server), and SQL
# Server reachable from it at --upstream.
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

import argparse
import json
import subprocess
import sys
import time
import urllib.error
import urllib.request

PROXY = "tdslite-mssql"
IO_TIMEOUT_MS = 2000


class Toxiproxy:
    def __init__(self, api):
        self.api = api.rstrip("/")

    def call(self, method, path, body=None):
        data = None if body is None else json.dumps(body).encode()
        req = urllib.request.Request(self.api + path, data=data, method=method)
        req.add_header("Content-Type", "application/json")
        with urllib.request.urlopen(req, timeout=10) as r:
            raw = r.read()
            return json.loads(raw) if raw else None

    def reset_proxy(self, listen, upstream):
        try:
            self.call("DELETE", f"/proxies/{PROXY}")
        except urllib.error.HTTPError as e:
            if e.code != 404:
                raise
        self.call("POST", "/proxies", {"name": PROXY, "listen": listen, "upstream": upstream})

    def add(self, name, kind, stream, attributes):
        self.call(
            "POST",
            f"/proxies/{PROXY}/toxics",
            {"name": name, "type": kind, "stream": stream, "attributes": attributes},
        )

    def remove_all(self):
        for toxic in self.call("GET", f"/proxies/{PROXY}/toxics") or []:
            self.call("DELETE", f"/proxies/{PROXY}/toxics/{toxic['name']}")


class Scenario:
    def __init__(self, name, toxics, must_succeed):
        self.name = name
        # [(type, stream, attributes)]
        self.toxics = toxics
        # Only slows things down: every step must succeed
        self.must_succeed = must_succeed


def measure_sizes(toxiproxy, client, host, port, password):
    """How many bytes the workload sends in each direction, and how many of
    the server's belong to the login: binary searches for the smallest
    limit_data offset that leaves the workload (or its login) untouched."""

    def steps_under_cut(stream, n):
        scenario = Scenario("measure", [("limit_data", stream, {"bytes": n})], False)
        _, lines = run(scenario, toxiproxy, client, host, port, password)
        return [l.split() for l in lines if l.startswith("step")]

    def smallest(stream, hi, untouched):
        lo = 0
        while not untouched(steps_under_cut(stream, hi)):
            lo, hi = hi, hi * 2
        while hi - lo > 1:
            mid = (lo + hi) // 2
            if untouched(steps_under_cut(stream, mid)):
                hi = mid
            else:
                lo = mid
        return hi

    def all_ok(steps):
        # Phase 1's six steps, then phase 2's
        return len(steps) >= 6 and all(p[2] == "ok" for p in steps[:6])

    def login_ok(steps):
        return bool(steps) and steps[0][1] == "login" and steps[0][2] == "ok"

    return {
        "downstream": smallest("downstream", 65536, all_ok),
        "upstream": smallest("upstream", 1024, all_ok),
        "login": smallest("downstream", 1024, login_ok),
    }


def scenarios(quick, sizes):
    s = [Scenario("baseline", [], True)]
    s += [
        Scenario("latency", [("latency", "downstream", {"latency": 200, "jitter": 100})], True),
        Scenario("latency_up", [("latency", "upstream", {"latency": 200, "jitter": 100})], True),
        Scenario("bandwidth", [("bandwidth", "downstream", {"rate": 16})], True),
        Scenario(
            "slicer",
            [("slicer", "downstream", {"average_size": 1, "size_variation": 0, "delay": 0})],
            True,
        ),
        Scenario(
            "slicer_both",
            [
                ("slicer", "downstream", {"average_size": 7, "size_variation": 6, "delay": 1}),
                ("slicer", "upstream", {"average_size": 3, "size_variation": 2, "delay": 1}),
            ],
            True,
        ),
        Scenario("slow_close", [("slow_close", "downstream", {"delay": 1000})], True),
        # No data and no close: only the I/O timeout ends it
        Scenario("blackhole", [("timeout", "downstream", {"timeout": 0})], False),
        Scenario("blackhole_up", [("timeout", "upstream", {"timeout": 0})], False),
    ]
    # Reset (RST) the connection after a delay
    for ms in [0, 5, 20, 50, 100, 200] if quick else [0, 1, 2, 5, 10, 20, 35, 50, 75, 100, 150, 200, 300]:
        s.append(Scenario(f"reset_{ms}ms", [("reset_peer", "downstream", {"timeout": ms})], False))
    # Close the connection after N bytes, at offsets within what the workload
    # sends (sizes, measured by measure_sizes()). The server's side: every
    # offset through the login and the start of the first query, then
    # sampled through the rest. The client's side, which is small: every
    # offset (quick: every third).
    def sampled(start, end, count):
        step = max(1, (end - start) // count)
        return list(range(start, end, step))

    down_dense = sizes["login"] + 300
    if quick:
        down = sampled(0, down_dense, 80) + sampled(down_dense, sizes["downstream"], 150)
        up = sampled(0, sizes["upstream"], sizes["upstream"] // 3)
    else:
        down = list(range(0, down_dense)) + sampled(down_dense, sizes["downstream"], 800)
        up = list(range(0, sizes["upstream"]))
    for n in down:
        s.append(Scenario(f"cut_down_{n}", [("limit_data", "downstream", {"bytes": n})], False))
    for n in up:
        s.append(Scenario(f"cut_up_{n}", [("limit_data", "upstream", {"bytes": n})], False))
    # Tiny segments, then a cut: a cut inside a packet header or token
    slice_end = min(9000, sizes["downstream"])
    for n in sampled(1, slice_end, 5 if quick else 150):
        s.append(
            Scenario(
                f"slice_cut_{n}",
                [
                    ("slicer", "downstream", {"average_size": 3, "size_variation": 2, "delay": 0}),
                    ("limit_data", "downstream", {"bytes": n}),
                ],
                False,
            )
        )
    return s


def run(scenario, toxiproxy, client, host, port, password):
    """Runs one scenario. Returns a list of problems (empty: passed)."""
    toxiproxy.remove_all()
    for i, (kind, stream, attributes) in enumerate(scenario.toxics):
        toxiproxy.add(f"t{i}", kind, stream, attributes)

    proc = subprocess.Popen(
        [client, host, str(port), password, str(IO_TIMEOUT_MS)],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    problems = []
    lines = []
    # Each step may take up to the I/O timeout per read (twice for a
    # connect), plus the delays of the slow toxics
    phase_deadline = time.monotonic() + 7 * (IO_TIMEOUT_MS / 1000 + 3) + 30

    def read_line():
        line = proc.stdout.readline()
        if line:
            lines.append(line.rstrip("\n"))
        return line

    # Phase 1: under the fault
    while True:
        if time.monotonic() > phase_deadline:
            problems.append("phase 1 did not finish (hang?)")
            proc.kill()
            break
        line = read_line()
        if not line:
            problems.append(f"client exited during phase 1 (code {proc.wait()})")
            break
        if line.startswith("phase1 done"):
            break
        parts = line.split()
        if parts[:1] == ["step"]:
            name, outcome, ms = parts[1], parts[2], int(parts[-1])
            if outcome == "wrong":
                problems.append(f"wrong data reported as success: {line.strip()}")
            if scenario.must_succeed and outcome != "ok":
                problems.append(f"step failed under a non-destructive fault: {line.strip()}")
            # A read may wait for the timeout; a connect waits for the
            # connect, then for the login's reads
            limit = 2 * IO_TIMEOUT_MS + 2500 if name == "login" else IO_TIMEOUT_MS + 2500
            if not scenario.must_succeed and ms > limit:
                problems.append(f"step took {ms} ms, beyond the I/O timeout: {line.strip()}")

    if proc.poll() is None and not problems[-1:] == ["phase 1 did not finish (hang?)"]:
        # Phase 2: the fault removed, the same driver reconnects
        toxiproxy.remove_all()
        proc.stdin.write("go\n")
        proc.stdin.flush()
        try:
            out, _ = proc.communicate(timeout=60)
        except subprocess.TimeoutExpired:
            proc.kill()
            out, _ = proc.communicate()
            problems.append("phase 2 did not finish (hang?)")
        lines += out.splitlines()
        if not any(l.startswith("phase2 ok") for l in lines):
            problems.append("no full recovery after the fault was removed")
        if proc.returncode not in (0, None) and proc.returncode < 0:
            problems.append(f"client died with signal {-proc.returncode}")
    else:
        proc.wait()
    if proc.returncode is not None and proc.returncode < 0:
        problems.append(f"client died with signal {-proc.returncode}")
    for line in lines:
        if "ERROR: AddressSanitizer" in line or "runtime error:" in line:
            problems.append(f"sanitizer: {line.strip()}")
    return problems, lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client")
    parser.add_argument("password")
    parser.add_argument("--api", default="http://127.0.0.1:8474")
    parser.add_argument("--listen", default="127.0.0.1:21433")
    parser.add_argument("--connect", help="where the client connects (default: --listen)")
    parser.add_argument("--upstream", default="127.0.0.1:1433")
    parser.add_argument("--quick", action="store_true", help="fewer offsets and delays")
    parser.add_argument("--only", help="run only scenarios whose name starts with this")
    parser.add_argument("--verbose", action="store_true", help="print every client line")
    args = parser.parse_args()

    toxiproxy = Toxiproxy(args.api)
    toxiproxy.reset_proxy(args.listen, args.upstream)
    host, port = (args.connect or args.listen).rsplit(":", 1)

    failed = []
    # Where each fault struck: the first step that failed (or "none")
    struck = {}
    sizes = measure_sizes(toxiproxy, args.client, host, int(port), args.password)
    print(f"the workload sends {sizes['downstream']} bytes from the server "
          f"({sizes['login']} for the login) and {sizes['upstream']} from the client")
    all_scenarios = [
        s for s in scenarios(args.quick, sizes) if not args.only or s.name.startswith(args.only)
    ]
    start = time.monotonic()
    for i, scenario in enumerate(all_scenarios):
        problems, lines = run(scenario, toxiproxy, args.client, host, int(port), args.password)
        steps = " ".join(f"{l.split()[1]}:{l.split()[2]}" for l in lines if l.startswith("step"))
        if problems or args.verbose:
            print(f"[{i + 1}/{len(all_scenarios)}] {scenario.name}: "
                  f"{'FAIL' if problems else 'ok'}  {steps}")
            for p in problems:
                print(f"    {p}")
            if problems:
                for l in lines:
                    print(f"      | {l}")
        if problems:
            failed.append(scenario.name)
        first_fail = next(
            (l.split()[1] for l in lines if l.startswith("step") and l.split()[2] != "ok"), "none"
        )
        struck[first_fail] = struck.get(first_fail, 0) + 1
    toxiproxy.remove_all()
    print("first failed step: " + ", ".join(f"{k} {v}" for k, v in sorted(struck.items())))
    print(f"{len(all_scenarios) - len(failed)}/{len(all_scenarios)} scenarios passed "
          f"in {time.monotonic() - start:.0f} s")
    if failed:
        print("failed: " + " ".join(failed))
        sys.exit(1)


if __name__ == "__main__":
    main()
