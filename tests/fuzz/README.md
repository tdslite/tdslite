# Fuzz targets

libFuzzer targets that feed tdslite arbitrary server responses, through a
network backend that reads them from the fuzzer's input (`fuzz_net.hpp`):

| Target       | Input after the option byte                                  |
| ------------ | ------------------------------------------------------------ |
| `fuzz_login` | the login response, then a query's                           |
| `fuzz_query` | the responses to up to three queries or RPCs, after a canned login |

The first input byte selects options: bit 0 a strict (TDS 8.0) connection,
which uses the TDS 7.2 framing after the login; bit 1 a 512-byte network
buffer; for `fuzz_query`, bits 2-3 the kind of requests (SQL batches, RPCs,
or both in turn).

The fuzzer is coverage-guided. It starts from `corpus/`, responses recorded
from a real SQL Server, and uses `tds.dict`, the protocol's token and type
bytes.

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
name. Check the result before committing it. A crash the fuzzer finds and
that is fixed goes into `corpus/` too, so the fix stays tested.
