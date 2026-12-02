# Fault-injection tests

tdslite against a real SQL Server, through [Toxiproxy](https://github.com/Shopify/toxiproxy),
which injects one network fault at a time. `fault_client.cpp` runs a fixed
workload: a login, a 500-row query that spans many packets, an RPC, a query
that fails with an error, a PRINT, and the 500 rows again. It checks every
result. `run_faults.py` drives Toxiproxy and checks that, under each fault:

- tdslite never reports wrong or partial data as a success,
- it never crashes, and never hangs past its I/O timeout (2 s here),
- once the fault is gone, the same driver reconnects and the workload
  succeeds in full.

Faults that only slow the connection down must not fail any step:

- latency with jitter, in each direction
- a bandwidth of 16 KB/s
- TCP segments split down to single bytes
- a slow close

Destructive faults must fail cleanly:

- the connection closed after N bytes. From the server: every offset through
  the login and the start of the first query, then sampled through the rest.
  From the client, whose requests are small: every offset. The runner first
  measures how many bytes the workload sends each way (about 76 KB and 1.4 KB),
  so every cut lands inside the traffic
- the same, with tiny segments, so the cut lands inside headers and tokens
- a reset (RST) after a delay
- a black hole: no more data, and no close

## Running

With SQL Server on `127.0.0.1:1433` and `toxiproxy-server` running (its API on
`127.0.0.1:8474` by default):

```sh
clang++ -std=c++11 -g -O1 -fsanitize=address,undefined -Isrc \
    tests/fault/fault_client.cpp -o fault_client
python3 tests/fault/run_faults.py ./fault_client '<sa password>' --quick
```

`--quick` runs about 740 scenarios in 2 minutes; without it, about 3,100.
`--only <prefix>` runs some of them, and `--verbose` prints each one's steps.
CI runs the quick set on pull requests and the full set weekly
(`.github/workflows/fault-injection.yml`).
