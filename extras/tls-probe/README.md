# TDS 8.0 (strict mode) probes

Small Python scripts that ask a SQL Server how it handles TDS 8.0 "strict" connections (TLS from the first byte), and what changes for a client that logs in as TDS 7.1, as tdslite does. They answered the questions behind tdslite's TLS support. Run them again when a new SQL Server version comes out, or when something looks different.

Standard library only (`tds8_probe.py` also uses the `openssl` command line tool for the TLS details). Every script takes the same arguments:

```
<script>.py [host] [port]     (default: localhost 1433)
  TDS_PASSWORD  sa password
  TDS_CA_FILE   CA certificate to verify the server with (optional)
```

The server needs a TLS certificate for strict mode (see the TLS section of the top-level README). `tests/integration/tls/make-test-certs.sh` creates a test CA and a certificate signed by it.

| Script | Question | Finding (SQL Server 2025) |
|---|---|---|
| `tds8_probe.py` | Does a strict login need ALPN, or PRELOGIN inside TLS? Which LOGIN7 versions work? TLS versions, cipher, max fragment length? | Logins work with or without ALPN and PRELOGIN, with every LOGIN7 version. |
| `login_versions.py` | Per LOGIN7 version, plaintext vs strict: what does the server negotiate, and which framing does it want afterwards? | A strict connection is protocol 8.0 whatever the login asks for. After the login it needs the TDS 7.2+ framing (ALL_HEADERS, 8-byte DONE row counts), even with a 7.1 login. The login response itself has a 7.1 DONE. |
| `response_formats.py` | Apart from the framing, which formats does a strict connection with a 7.1 login get? | The 7.1 formats: `(max)` types as text/ntext/image, no NBCROW, 2-byte error line numbers, no transaction ENVCHANGEs, the 7.1 RETURNVALUE layout. |
| `tls_records.py` | Can a TDS packet be split over several TLS records? | No: the server closes the connection. A TDS packet must go out in one record. |
| `transactions.py` | Do explicit transactions work with a 7.1 login? | Only within one batch or procedure. A transaction left open makes every later request fail with error 3989, since the server doesn't send a 7.1 client the transaction descriptor. |
