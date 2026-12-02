# Fuzz targets

libFuzzer targets for tdslite. A network backend (`fuzz_net.hpp`) serves the
fuzzer's input as what the server sends, and drops what tdslite sends.

| Target         | Input after the two option bytes                                   |
| -------------- | ------------------------------------------------------------------ |
| `fuzz_login`   | the login response, then a query's                                 |
| `fuzz_query`   | the responses to up to three queries or RPCs, after a canned login |
| `fuzz_request` | the login parameters, command and RPC parameter bindings, then the server's response |

The first option byte: bit 0 a strict (TDS 8.0) connection, which uses the
TDS 7.2 framing after the login; bit 1 a 512-byte network buffer; then
per target, see its source. The second: bit 0 reads the column names, and
bits 1-7, if not zero, make allocations fail after (n - 1) of them.

The row callback reads every field, and converts each with every typed
accessor (`sql_decimal`, `sql_money`, `sql_datetime`, ...), whatever the
column's type.

The fuzzer is coverage-guided. It starts from `corpus/` (responses recorded
from a real SQL Server, and requests for `fuzz_request`) and uses `tds.dict`,
the protocol's token and type bytes.

## Running

```sh
CXX=clang++ tests/fuzz/build.sh build-fuzz
cd build-fuzz
./fuzz_query -dict=fuzz_query.dict corpus_query ../tests/fuzz/corpus/fuzz_query
```

`build.sh` builds with AddressSanitizer and UndefinedBehaviorSanitizer. To
reproduce a crash, run the target with the crashing file as its argument.

In CI, [ClusterFuzzLite](https://google.github.io/clusterfuzzlite/) runs the
targets (`.clusterfuzzlite/`): for five minutes on pull requests that touch
the library, and for an hour twice a week on `main`.

## Recording the seeds

`record/` records `corpus/` from a SQL Server, through a proxy that saves
each response:

```sh
g++ -std=c++11 -Isrc tests/fuzz/record/seed_client.cpp -o seed_client
python3 tests/fuzz/record/record_seeds.py --scrub "$(hostname)" \
    ./seed_client '<sa password>' tests/fuzz/corpus
```

Responses name the server, often after its machine: `--scrub` replaces the
name. Check the result before committing it. The `fuzz_request` seeds are
made, not recorded: `python3 tests/fuzz/record/make_request_seeds.py
tests/fuzz/corpus`. A crash the fuzzer finds and
that is fixed goes into `corpus/` too, so the fix stays tested.
