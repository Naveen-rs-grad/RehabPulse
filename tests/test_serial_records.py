import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from serial_records import parse_record


class SerialRecordsTest(unittest.TestCase):
    def test_signed_load_and_unavailable(self):
        row = parse_record("LOAD,123,4,2,998136,5000.000,OK\r\n")
        self.assertEqual(row["grams"], 5000)
        self.assertEqual(row["node"], "LC01")
        self.assertTrue(row["valid"])
        self.assertEqual(parse_record("LOAD,1,2,3,-123,-2.50,OK")["grams"], -2.5)
        row = parse_record("LOAD,1,2,3,-123,NA,TARE_REQUIRED")
        self.assertIsNone(row["grams"])
        self.assertFalse(row["valid"])

    def test_other_nodes_and_replies(self):
        self.assertEqual(parse_record("PONG,STM32")["node"], "STM32")
        self.assertEqual(parse_record("PONG,BR01,2,500")["id"], 2)
        self.assertEqual(parse_record("ERROR,STM32,8,READ,TIMEOUT")["code"], "TIMEOUT")
        self.assertEqual(parse_record("ZERO,LC01,3,1000000,-0.3728,124,1")["factor"], -0.3728)
        row = parse_record("KNEE,500,9,3,10.0,60.0,15.0,OK")
        self.assertEqual(row["knee_deg"], 15)
        self.assertFalse(parse_record("KNEE,500,9,3,10,60,NA,ZERO_REQUIRED")["valid"])
        self.assertEqual(parse_record("OK,STREAM,BOTH")["state"], "BOTH")
        self.assertIsNone(parse_record("CMD,READ [LOAD|KNEE]"))

    def test_reject_malformed_values(self):
        for line in (
            "LOAD,1,2,3,0,nan,OK", "LOAD,1,2,3,0,NA,OK",
            "LOAD,1,2,3,0,5,TARE_REQUIRED", "LOAD,1,2,3,8388608,0,OK",
            "LOAD,-1,2,3,0,0,OK", "LOAD,1,2,3,0,0,OK,extra",
            "KNEE,1,2,3,0,0,190,OK", "KNEE,1,2,3,0,0,NA,OK",
            "ZERO,LC01,3,1000000,inf,124,1", "PONG,UNKNOWN,1,2",
        ):
            with self.subTest(line=line), self.assertRaises(ValueError):
                parse_record(line)


if __name__ == "__main__":
    unittest.main()
