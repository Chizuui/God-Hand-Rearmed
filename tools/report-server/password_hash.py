"""The dashboard password as the report server keeps it (worker.js passwordMatches): prints the ADMIN_PASSWORD secret.

    python -I tools/report-server/password_hash.py | npx wrangler secret put ADMIN_PASSWORD

Asks for the password (or reads one line from a pipe); the password itself is never printed or stored.
"""
import getpass
import hashlib
import os
import sys

ITERATIONS = 20000 # worker.js says why so few
password = getpass.getpass("Password: ") if sys.stdin.isatty() else sys.stdin.readline().rstrip("\r\n")
if len(password) < 8:
    raise SystemExit("At least 8 characters.")
salt = os.urandom(16)
print(f"pbkdf2${ITERATIONS}${salt.hex()}${hashlib.pbkdf2_hmac('sha256', password.encode(), salt, ITERATIONS).hex()}")
