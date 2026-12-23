"""Verify the USB procedure, using the standard verifier CLI."""
import sys
from pathlib import Path

if __name__ == "__main__":
  sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import verify


def observe(item):
  if item["description"] != "Received exact 64-byte frame":
    raise ValueError("Unexpected USB observation")
  return "y" if item["case"] == "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuv" else "n"


def main(argv):
  return verify.main(argv, observe=observe)


if __name__ == "__main__":
  raise SystemExit(main(sys.argv[1:]))
