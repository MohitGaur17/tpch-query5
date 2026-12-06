"""Exercise the Query 5 CLI against a small DBGEN-style fixture on Linux."""

import resource
import signal
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path


if len(sys.argv) < 2:
    sys.exit(f"Usage: {sys.argv[0]} PATH_TO_TPCH_QUERY5")
BINARY = Path(sys.argv.pop(1)).resolve()
EXPECTED = "Nation,Revenue\nNATION2,190.0000\nNATION1,94.0000\n"
TABLES = {
    "region": "1|EUROPE|\n2|ASIA|\n",
    "nation": "1|NATION1|2|\n2|NATION2|2|\n3|NATION3|1|\n",
    "customer": "1|name|address|1|\n2|name|address|2|\n3|name|address|3|\n",
    "supplier": "10|name|address|1|\n20|name|address|2|\n30|name|address|3|\n",
    "orders": (
        "100|1|F|1000|1994-01-01|\n"
        "101|2|F|1000|1994-07-01|\n"
        "102|1|F|1000|1995-01-01|\n"
        "103|1|F|1000|1993-12-31|\n"
        "104|3|F|1000|1994-07-01|\n"
    ),
    "lineitem": (
        "100|1|10|1|1|100.00|0.06|\n"
        "100|1|20|2|1|50.00|0.10|\n"
        "101|1|20|1|1|200.00|0.05|\n"
        "102|1|10|1|1|500.00|0.00|\n"
        "103|1|10|1|1|300.00|0.00|\n"
        "104|1|30|1|1|100.00|0.00|\n"
    ),
}


def limit_result_size():
    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (1, 1))


class Query5CLI(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.directory = Path(work.name)
        self.result = self.directory / "result.csv"
        for name, contents in TABLES.items():
            (self.directory / f"{name}.tbl").write_text(contents)

    def invoke(self, *, threads=4, region="ASIA", start="1994-01-01", limit=None):
        return subprocess.run(
            [
                str(BINARY), "--r_name", region, "--start_date", start,
                "--end_date", "1995-01-01", "--threads", str(threads),
                "--table_path", str(self.directory), "--result_path", str(self.result),
            ],
            capture_output=True, text=True, preexec_fn=limit,
        )

    def test_joins_date_boundaries_and_thread_counts(self):
        for threads in (1, 4):
            with self.subTest(threads=threads):
                run = self.invoke(threads=threads)
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertEqual(self.result.read_text(), EXPECTED)

    def test_parallel_ranges_split_long_rows_and_keep_final_row(self):
        for table in ("orders", "lineitem"):
            rows = TABLES[table].splitlines()
            contents = ("x" * 70000 + "|\n\n").join(rows) + "x" * 70000 + "|"
            (self.directory / f"{table}.tbl").write_text(contents)
        for threads in (1, 4):
            with self.subTest(threads=threads):
                run = self.invoke(threads=threads)
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertEqual(self.result.read_text(), EXPECTED)

    def test_invalid_record_in_later_parallel_range(self):
        lineitem = self.directory / "lineitem.tbl"
        rows = TABLES["lineitem"].splitlines()
        rows[-1] = rows[-1].replace("100.00", "nan")
        lineitem.write_text(("x" * 70000 + "|\n").join(rows))
        run = self.invoke()
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("Invalid data in byte", run.stderr)
        self.assertFalse(self.result.exists())

    def test_empty_result(self):
        run = self.invoke(region="UNKNOWN")
        self.assertEqual(run.returncode, 0, run.stderr)
        self.assertEqual(self.result.read_text(), "Nation,Revenue\n")

    def test_invalid_cli_date(self):
        run = self.invoke(start="1994-02-30")
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("Invalid date range", run.stderr)

    def test_invalid_order_date(self):
        orders = self.directory / "orders.tbl"
        orders.write_text(orders.read_text().replace("1994-07-01", "1994-02-29"))
        run = self.invoke()
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("row 2 of orders.tbl", run.stderr)

    def test_bad_price(self):
        lineitem = self.directory / "lineitem.tbl"
        for value in ("abc", "nan", "inf", "100.00\x00junk"):
            with self.subTest(value=value):
                lineitem.write_text(TABLES["lineitem"].replace("100.00", value, 1))
                run = self.invoke()
                self.assertNotEqual(run.returncode, 0)
                self.assertIn("row 1 of lineitem.tbl", run.stderr)

    def test_missing_table(self):
        (self.directory / "supplier.tbl").unlink()
        run = self.invoke()
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("Cannot open", run.stderr)

    def test_result_close_failure(self):
        run = self.invoke(limit=limit_result_size)
        self.assertNotEqual(run.returncode, 0)
        self.assertIn("Error while writing result file", run.stderr)


if __name__ == "__main__":
    unittest.main()
