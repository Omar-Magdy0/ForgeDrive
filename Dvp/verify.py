"""Read one G1 response at a time from an ASCII byte stream."""

import argparse
import re
import socket
from decimal import Decimal


NUMBER = r"[+-]?[0-9]+(?:[eE][+-]?[0-9]+)?"


def number(value):
  if not re.fullmatch(NUMBER, value):
    raise ValueError(f"Invalid number: {value}")
  return Decimal(value)


def accepts(expected, observed, tolerance):
  if expected.startswith(">="):
    return number(observed) >= number(expected[2:])
  if re.fullmatch(NUMBER, expected):
    return abs(number(observed) - number(expected)) <= tolerance
  return observed == expected


def read_line(stream):
  raw = stream.readline(65)
  if len(raw) > 64 or not raw.endswith(b"\n"):
    raise ValueError("Incomplete or oversized reply")
  reply = raw.decode("ascii").rstrip("\r\n")
  if reply.startswith("ERR "):
    raise ValueError(reply)
  return reply


def read_count(stream):
  reply = read_line(stream)
  if not re.fullmatch(r"N[1-9][0-9]*", reply) or int(reply[1:]) >= 2**32 - 1:
    raise ValueError(f"Invalid test count: {reply}")
  return int(reply[1:])


def read_step(stream, test_idx, measure, test_count):
  header = read_line(stream)
  if header == "END":
    if test_idx != test_count + 1:
      raise ValueError("Incomplete procedure: early END")
    return None
  if not 1 <= test_idx <= test_count:
    raise ValueError(f"Expected END: {header}")
  tag, _, test = header.partition(" ")
  if tag != f"T{test_idx}" or not test:
    raise ValueError(f"Unexpected test: {header}")

  expectations = {}
  observations = {}
  while (reply := read_line(stream)) != "EEND":
    tag, _, value = reply.partition(" ")
    if not value.strip():
      raise ValueError(f"Missing value: {reply}")
    if tag == f"E{len(expectations) + 1}":
      name, _, expected = value.partition(" ")
      if not name or not expected.strip():
        raise ValueError(f"Invalid expectation: {reply}")
      tolerance = Decimal(0)
      nominal, separator, suffix = expected.partition(" ")
      if separator and re.fullmatch(NUMBER, nominal):
        if not suffix.startswith("T"):
          raise ValueError(f"Invalid tolerance: {reply}")
        tolerance = abs(number(suffix[1:]))
        expected = nominal
      expectations[len(expectations) + 1] = name, expected, tolerance
    else:
      raise ValueError(f"Unexpected declaration: {reply}")

  while (reply := read_line(stream)) != "REND":
    tag, _, value = reply.partition(" ")
    if not re.fullmatch(r"R[1-9][0-9]*", tag) or not value.strip():
      raise ValueError(f"Unexpected report: {reply}")
    idx = int(tag[1:])
    if idx not in expectations or idx in observations:
      raise ValueError(f"Invalid observation index: {tag}")
    observations[idx] = value

  results = {}
  for idx, (name, expected, tolerance) in expectations.items():
    observed = observations.get(idx)
    if observed is None:
      observed = measure(test, idx, name, expected)
    if not observed or not observed.strip():
      raise ValueError(f"Missing observation for {test} E{idx}")
    results[idx] = name, expected, observed, accepts(expected, observed, tolerance)
  return test, results


def manual(test, idx, name, expected):
  return input(f"{test} E{idx} {name} ({expected}): ").strip()


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("--port", type=int, default=5001)
  args = parser.parse_args()
  passed = True
  idx = 1
  with socket.create_connection(("127.0.0.1", args.port), timeout=3) as client:
    with client.makefile("rb") as stream:
      client.sendall(b"G3\n")
      count = read_count(stream)
      while True:
        client.sendall(b"G1\n")
        step = read_step(stream, idx, manual, count)
        if step is None:
          return 0 if passed else 1
        test, results = step
        for index, (name, expected, observed, ok) in results.items():
          print(test, index, name, expected, observed, "PASS" if ok else "FAIL")
          passed &= ok
        idx += 1


if __name__ == "__main__":
  raise SystemExit(main())
