"""Run the assignment query with SQLite and exact four-place revenue sums."""

import argparse
import csv
from decimal import Decimal
import pathlib
import sqlite3
import sys

arguments = argparse.ArgumentParser(description=__doc__)
arguments.add_argument('table_dir', type=pathlib.Path, help='Directory with DBGEN .tbl files')
data = arguments.parse_args().table_dir
con = sqlite3.connect(':memory:')
con.execute('PRAGMA temp_store = MEMORY')
con.executescript("""
CREATE TABLE customer(custkey INTEGER PRIMARY KEY, nationkey INTEGER);
CREATE TABLE orders(orderkey INTEGER PRIMARY KEY, custkey INTEGER, orderdate TEXT);
CREATE TABLE lineitem(orderkey INTEGER, suppkey INTEGER, price_cents INTEGER, discount_pct INTEGER);
CREATE TABLE supplier(suppkey INTEGER PRIMARY KEY, nationkey INTEGER);
CREATE TABLE nation(nationkey INTEGER PRIMARY KEY, name TEXT, regionkey INTEGER);
CREATE TABLE region(regionkey INTEGER PRIMARY KEY, name TEXT);
""")

def rows(table, indices, convert):
    with (data / (table + '.tbl')).open('rb') as source:
        for line in source:
            fields = line.rstrip(b'\r\n').split(b'|')
            yield tuple(parse(fields[i]) for i, parse in zip(indices, convert))

def hundredths(value):
    whole, fraction = value.split(b'.')
    if len(fraction) != 2:
        raise ValueError(value)
    return int(whole + fraction)

for table, indices, types in [
    ('customer', (0, 3), (int, int)),
    ('orders', (0, 1, 4), (int, int, bytes.decode)),
    ('supplier', (0, 3), (int, int)),
    ('nation', (0, 1, 2), (int, bytes.decode, int)),
    ('region', (0, 1), (int, bytes.decode)),
    ('lineitem', (0, 2, 5, 6), (int, int, hundredths, hundredths)),
]:
    sql = f"INSERT INTO {table} VALUES ({','.join('?' for _ in indices)})"
    loaded = con.executemany(sql, rows(table, indices, types)).rowcount
    print(f'{table} {loaded}', file=sys.stderr, flush=True)

query = """
SELECT n.name, SUM(l.price_cents * (100 - l.discount_pct)) AS revenue
FROM lineitem AS l
JOIN orders AS o ON o.orderkey = l.orderkey
JOIN customer AS c ON c.custkey = o.custkey
JOIN supplier AS s ON s.suppkey = l.suppkey AND s.nationkey = c.nationkey
JOIN nation AS n ON n.nationkey = s.nationkey
JOIN region AS r ON r.regionkey = n.regionkey
WHERE r.name = 'ASIA'
  AND o.orderdate >= '1994-01-01'
  AND o.orderdate < '1995-01-01'
GROUP BY n.name
ORDER BY revenue DESC, n.name ASC
"""
writer = csv.writer(sys.stdout, lineterminator='\n')
writer.writerow(('Nation', 'Revenue'))
for name, total in con.execute(query):
    writer.writerow((name, f'{Decimal(total).scaleb(-4):.4f}'))
