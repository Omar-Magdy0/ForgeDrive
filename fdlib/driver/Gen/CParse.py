import re
from pathlib import Path


IDENT = r"[A-Za-z_]\w*"


def StripComments(src):
  """Remove C comments while preserving strings and newlines."""
  out = []
  i = 0
  st = "code"

  while i < len(src):
    c = src[i]
    n = src[i + 1] if i + 1 < len(src) else ""

    if st == "code":
      if c == "/" and n == "*":
        out.extend("  ")
        i += 2
        st = "block"
        continue
      if c == "/" and n == "/":
        out.extend("  ")
        i += 2
        st = "line"
        continue
      if c == '"':
        st = "string"
      elif c == "'":
        st = "char"
      out.append(c)

    elif st == "block":
      if c == "*" and n == "/":
        out.extend("  ")
        i += 2
        st = "code"
        continue
      out.append("\n" if c == "\n" else " ")

    elif st == "line":
      if c == "\n":
        out.append("\n")
        st = "code"
      else:
        out.append(" ")

    else:  # string or character literal
      out.append(c)
      if c == "\\" and i + 1 < len(src):
        i += 1
        out.append(src[i])
      elif (st == "string" and c == '"') or (st == "char" and c == "'"):
        st = "code"

    i += 1

  return "".join(out)


def FindMatchingBrace(src, start):
  """Return the index of the matching closing brace."""
  depth = 0
  for i in range(start, len(src)):
    if src[i] == "{":
      depth += 1
    elif src[i] == "}":
      depth -= 1
      if depth == 0:
        return i
  return -1


def ExtractMacros(src):
  macros = {}

  # Join backslash-continued preprocessor lines first.
  src = re.sub(r"\\\r?\n", " ", src)

  for line in src.splitlines():
    m = re.match(r"^\s*#\s*define\s+(" + IDENT + r")(\([^\n]*?\))?[ \t]*(.*)$", line)
    if m:
      name, params, val = m.groups()
      key = name + params if params else name
      macros[key] = val.strip()

  return macros


def ExtractTypedefs(src):
  structs = {}
  enums = {}

  # Deliberately supports typedef struct/enum declarations,
  # including anonymous typedefs and optional struct/enum tags.
  pattern = re.compile(r"\btypedef\s+(struct|enum)\b")

  pos = 0
  while m := pattern.search(src, pos):
    kind = m.group(1)
    brace = src.find("{", m.end())

    # No body, or another declaration appeared first.
    semi = src.find(";", m.end())
    if brace < 0 or (semi >= 0 and semi < brace):
      pos = m.end()
      continue

    end = FindMatchingBrace(src, brace)
    if end < 0:
      break

    # The typedef alias follows the closing brace.
    aliasMatch = re.match(r"\s*(" + IDENT + r")\s*;", src[end + 1 :])
    if not aliasMatch:
      pos = end + 1
      continue

    alias = aliasMatch.group(1)
    body = src[brace + 1 : end]

    if kind == "struct":
      members = []
      for declaration in body.split(";"):
        declaration = declaration.strip()
        if not declaration:
          continue

        # Take the last identifier before an optional
        # array suffix or bit-field width.
        declaration = re.sub(r"\[[^\]]*\]", " ", declaration)
        declaration = re.sub(r":\s*\d+\s*$", "", declaration)
        names = re.findall(IDENT, declaration)
        if names:
          members.append(names[-1])

      structs[alias] = members

    else:
      members = []
      for item in body.split(","):
        item = item.strip()
        em = re.match(r"(" + IDENT + r")\b", item)
        if em:
          members.append(em.group(1))

      enums[alias] = members

    pos = end + 1 + aliasMatch.end()

  return structs, enums


def ParseHdr(fileName):
  src = Path(fileName).read_text(encoding="utf-8")
  src = StripComments(src)

  structs, enums = ExtractTypedefs(src)

  return {"macros": ExtractMacros(src), "structs": structs, "enums": enums}
