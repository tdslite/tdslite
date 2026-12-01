#!/usr/bin/env bash
# _______________________________________________________
# Creates a throwaway test CA and a SQL Server certificate signed by it,
# for the TLS (TDS 8.0 strict mode) integration tests. Nothing created here
# is meant to be committed or used outside of tests.
#
# Usage: make-test-certs.sh <output-dir> [server host name or IPv4 address...]
#
# Output:
#   ca.pem             the CA certificate; give it to the tests with
#                      TDSL_TLS_TEST_CA_FILE
#   ca.key             the CA's private key (only needed to sign more)
#   other-ca.pem       an unrelated CA, which did not sign anything here
#   mssql.pem          the server certificate, valid for the given host
#   mssql.key          names and addresses (default: localhost), and
#                      127.0.0.1
#   mssql.conf         SQL Server configuration that uses them, for
#                      /var/opt/mssql/mssql.conf in the container
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

set -euo pipefail

out="${1:?usage: $0 <output-dir> [server host name...]}"
shift
hosts=("${@:-localhost}")

mkdir -p "$out"
cd "$out"

san=""
for h in "${hosts[@]}"; do
    if [[ "$h" =~ ^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
        san="${san:+$san,}IP:$h"
    else
        san="${san:+$san,}DNS:$h"
    fi
done
san="$san,IP:127.0.0.1"

openssl req -x509 -nodes -newkey rsa:2048 -days 30 -sha256 \
    -keyout ca.key -out ca.pem -subj "/CN=tdslite test CA" \
    -addext "basicConstraints=critical,CA:true" \
    -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null

# A second, unrelated CA, for testing that a certificate from a CA that
# isn't trusted is rejected
openssl req -x509 -nodes -newkey rsa:2048 -days 30 -sha256 \
    -keyout other-ca.key -out other-ca.pem -subj "/CN=tdslite unrelated test CA" \
    -addext "basicConstraints=critical,CA:true" \
    -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
rm -f other-ca.key

openssl req -nodes -newkey rsa:2048 -keyout mssql.key -out mssql.csr \
    -subj "/CN=${hosts[0]}" 2>/dev/null

cat >mssql.ext <<EOF
basicConstraints=CA:false
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=$san
EOF

openssl x509 -req -in mssql.csr -CA ca.pem -CAkey ca.key -CAcreateserial \
    -days 30 -sha256 -extfile mssql.ext -out mssql.pem 2>/dev/null
rm -f mssql.csr mssql.ext ca.srl

# Strict mode needs a configured certificate: SQL Server's self-generated
# one is refused (error 17821). Encryption stays optional, so plaintext
# connections keep working too.
cat >mssql.conf <<EOF
[network]
tlscert = /var/opt/mssql/tls/mssql.pem
tlskey = /var/opt/mssql/tls/mssql.key
forceencryption = 0
EOF

openssl verify -CAfile ca.pem mssql.pem >/dev/null
echo "Test certificates for ${hosts[*]} and 127.0.0.1 in $out"
