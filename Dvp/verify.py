"""Run one DVP session over Usbxch or serial."""
import argparse
import json
import math
import re
import socket
import subprocess
import time
import xml.etree.ElementTree as ET
from contextlib import closing, suppress
from datetime import datetime, timezone
from decimal import Decimal
from pathlib import Path

NUMBER = r"-?[0-9]+(?:\.[0-9]+)?"
TOKEN = r"[!-~]+"
RANGE = re.compile(rf"RANGE ({TOKEN}) ({NUMBER}) ({NUMBER}) ({TOKEN})(?: ({NUMBER}))?")


class UsbSil:
  def __init__(self, timeout):
    self.timeout = timeout
    deadline = time.monotonic() + timeout
    while True:
      try:
        self.socket = socket.create_connection(("127.0.0.1", 5001), timeout=timeout)
        break
      except ConnectionRefusedError as exc:
        if time.monotonic() >= deadline:
          raise TimeoutError("No Usbxch device on 127.0.0.1:5001. Start the procedure first.") from exc
        time.sleep(0.1)

  def read(self, size, timeout):
    self.socket.settimeout(timeout)
    data = self.socket.recv(size)
    if not data:
      raise OSError("DUT disconnected")
    return data

  def write(self, data):
    self.socket.settimeout(self.timeout)
    return self.socket.send(data)

  def close(self):
    self.socket.close()


class Serial:
  def __init__(self, port, baud, timeout):
    import serial

    self.port = serial.Serial(port, baud, write_timeout=timeout)

  def read(self, size, timeout):
    self.port.timeout = timeout
    return self.port.read(min(size, self.port.in_waiting or 1))

  def write(self, data):
    return self.port.write(data)

  def close(self):
    self.port.close()


class UsbBulk:
  def __init__(self, timeout):
    import usb.core
    import usb.util

    deadline = time.monotonic() + timeout
    while True:
      devices = list(usb.core.find(find_all=True, idVendor=0xffff, idProduct=2))
      if devices:
        break
      if time.monotonic() >= deadline:
        raise TimeoutError("Dvp USB device did not enumerate")
      time.sleep(0.1)
    if len(devices) != 1:
      raise ValueError("Connect exactly one Dvp USB device")
    self.device = devices[0]
    self.timeout_ms = max(1, int(timeout * 1000))
    self.dispose = usb.util.dispose_resources
    try:
      if self.device.product != "Dvp USB":
        raise ValueError("Unexpected USB product")
      self.device.set_configuration()
    except BaseException:
      self.close()
      raise

  def read(self, size, timeout):
    return bytes(self.device.read(0x81, size, timeout=max(1, int(timeout * 1000))))

  def write(self, data):
    return self.device.write(0x01, data, timeout=self.timeout_ms)

  def close(self):
    self.dispose(self.device)


def connect(args):
  if args.usb:
    return UsbBulk(args.timeout)
  return UsbSil(args.timeout) if args.host else Serial(args.port, args.baud, args.timeout)


class Protocol:
  def __init__(self, transport, log, timeout):
    self.transport = transport
    self.log = log
    self.timeout = timeout
    self.pending = bytearray()
    self.terminal = False

  def send(self, command):
    if command == "ABORT":
      self.terminal = True
    self.log("PC > " + command)
    data = (command + "\n").encode("ascii")
    while data:
      sent = self.transport.write(data)
      if not sent or sent > len(data) or sent < 0:
        raise OSError("Write failed")
      data = data[sent:]

  def receive(self):
    deadline = time.monotonic() + self.timeout
    line = bytearray()
    overflow = False
    while time.monotonic() < deadline:
      if not self.pending:
        self.pending.extend(self.transport.read(64, max(0, deadline - time.monotonic())))
        if not self.pending:
          raise TimeoutError("DUT response timed out")
      byte = self.pending.pop(0)
      if byte == 10:
        if overflow or not line or any(c < 32 or c > 126 for c in line):
          raise ValueError(f"Invalid or oversized frame {line!r}")
        text = line.decode("ascii")
        if text in ("END", "ABORTED") or text.startswith("ERROR "):
          self.terminal = True
        self.log("DUT > " + text)
        if text.startswith("ERROR "):
          raise ValueError(text)
        return text
      if len(line) == 63:
        overflow = True
      else:
        line.append(byte)
    raise TimeoutError("DUT response timed out")


def expectation(line):
  if re.fullmatch(r"EXPECT [!-~][ -~]*", line):
    return {"description": line[7:]}
  match = RANGE.fullmatch(line)
  if not match:
    raise ValueError(f"Invalid expectation {line!r}")
  name, low, high, unit, sample = match.groups()
  if Decimal(low) > Decimal(high):
    raise ValueError("Reversed range")
  return {"description": f"{name} {low}..{high} {unit}", "min": low, "max": high, "unit": unit, "sample": sample}


def prompt(item):
  hint = "measurement" if "min" in item else "y/n"
  while True:
    answer = input(f"{item['description']} [{hint}, s skip, q abort] > ").strip()
    if answer in ("s", "q") or (re.fullmatch(NUMBER, answer) if "min" in item else answer in ("y", "n")):
      return answer


def evaluate(item, observe):
  value = item.get("sample") or observe(item)
  if value == "q":
    raise KeyboardInterrupt
  if value == "s":
    item.update(status="skipped")
    return
  if "min" in item:
    if not re.fullmatch(NUMBER, value):
      raise ValueError("Invalid measurement")
    passed = Decimal(item["min"]) <= Decimal(value) <= Decimal(item["max"])
  else:
    if value not in ("y", "n"):
      raise ValueError("Invalid confirmation")
    passed = value == "y"
  item.update(measured=value, status="passed" if passed else "failed")


def run(protocol, report, observe=prompt):
  protocol.send("START")
  line = protocol.receive()
  if not re.fullmatch(rf"BEGIN {TOKEN}", line):
    raise ValueError(f"Expected BEGIN, received {line}")
  report["procedure"] = line[6:]
  results = report["results"]
  while True:
    line = protocol.receive()
    if line == "END" and results:
      report["completed"] = True
      return
    if line == "ABORTED":
      report["status"] = "incomplete"
      report["reason"] = "DUT aborted"
      return
    if not re.fullmatch(r"CASE [!-~][ -~]*", line):
      raise ValueError(f"Expected CASE or END, received {line}")
    case = line[5:]
    start = len(results)
    while (line := protocol.receive()) != "READY":
      if len(results) - start >= 64:
        raise ValueError("Too many expectations")
      results.append(dict(case=case, status="incomplete", **expectation(line)))
    if len(results) == start:
      raise ValueError("Empty case")
    try:
      for item in results[start:]:
        evaluate(item, observe)
        protocol.log(f"{item['status'].upper()} {item['description']} measured {item.get('measured', '-')}")
    except (KeyboardInterrupt, EOFError):
      protocol.send("ABORT")
      if protocol.receive() != "ABORTED":
        raise ValueError("Abort unconfirmed")
      report.update(status="incomplete", reason="Operator aborted")
      return
    protocol.send("STEP")


def save(directory, report):
  results = report["results"]
  failed = sum(item["status"] == "failed" for item in results)
  skipped = sum(item["status"] in ("skipped", "incomplete") for item in results)
  if report["completed"]:
    report["status"] = "failed" if failed else "skipped" if skipped else "passed"
  errors = int(not report["completed"])
  suite = ET.Element("testsuite", name=report.get("procedure", "Dvp"), tests=str(len(results) + errors),
                     failures=str(failed), skipped=str(skipped), errors=str(errors))
  for index, item in enumerate(results, 1):
    test = ET.SubElement(suite, "testcase", name=f"{index}. {item['case']}. {item['description']}")
    if item["status"] == "failed":
      ET.SubElement(test, "failure").text = f"Expected {item['description']}, measured {item['measured']}"
    elif item["status"] != "passed":
      ET.SubElement(test, "skipped", message=item["status"])
    if "measured" in item:
      ET.SubElement(test, "system-out").text = "Measured " + item["measured"]
  if errors:
    test = ET.SubElement(suite, "testcase", name="Session")
    ET.SubElement(test, "error", type=report["status"]).text = report["reason"]
  ET.indent(suite)
  ET.ElementTree(suite).write(directory / "verification.xml", encoding="utf-8", xml_declaration=True)
  (directory / "result.json").write_text(json.dumps(report, indent=2) + "\n")
  print(f"{report['status'].upper()}  {len(results)-failed-skipped} passed, {failed} failed, {skipped} skipped or incomplete")
  print("Report saved in", directory)
  return {"passed": 0, "failed": 1, "skipped": 1}.get(report["status"], 2)


def add_options(parser):
  endpoint = parser.add_mutually_exclusive_group(required=True)
  endpoint.add_argument("--usb", action="store_true", help="Use the Dvp Usbxch bulk interface")
  endpoint.add_argument("--port")
  endpoint.add_argument("--host", action="store_true", help="Connect to a running Usbxch simulator on 127.0.0.1:5001")
  parser.add_argument("--baud", type=int, default=115200)
  parser.add_argument("--timeout", type=float, default=5)
  parser.add_argument("--output", type=Path, help="New report directory")
  parser.add_argument("--firmware", help="Deployed firmware identity")
  parser.set_defaults(handler=session)


def session(args, observe=prompt):
  if not math.isfinite(args.timeout) or args.timeout <= 0:
    raise ValueError("Expected a positive finite timeout")
  now = datetime.now(timezone.utc)
  directory = args.output or Path(".fd/dvp") / now.strftime("%Y%m%dT%H%M%S.%fZ")
  directory.mkdir(parents=True)
  report = dict(timestamp=now.isoformat(), device="usbxch" if args.usb else args.port or "host", firmware=args.firmware,
                completed=False, results=[], status="error")
  try:
    report["revision"] = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=Path(__file__).parent, stderr=subprocess.DEVNULL, text=True).strip()
  except (OSError, subprocess.CalledProcessError):
    pass
  with (directory / "transcript.log").open("w", encoding="utf-8") as stream:
    def log(text):
      print(text)
      print(text, file=stream, flush=True)

    try:
      with closing(connect(args)) as transport:
        protocol = Protocol(transport, log, args.timeout)
        try:
          run(protocol, report, observe)
        except (KeyboardInterrupt, EOFError, OSError, ValueError, ImportError):
          if not protocol.terminal:
            with suppress(OSError):
              protocol.send("ABORT")
          raise
    except (KeyboardInterrupt, EOFError):
      report.update(status="incomplete", completed=False, reason="Operator interrupted session")
    except (OSError, ValueError, ImportError) as exc:
      report.update(status="error", completed=False, reason=str(exc))
    if "reason" in report:
      log(report["reason"])
  return save(directory, report)


def main(argv=None, observe=prompt):
  parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
  add_options(parser)
  try:
    return session(parser.parse_args(argv), observe)
  except (ValueError, OSError) as exc:
    parser.error(str(exc))


if __name__ == "__main__":
  raise SystemExit(main())
