from dataclasses import dataclass


@dataclass(frozen=True)
class Field:
  kind: type
  meaning: str
  minimum: int | None = None
  maximum: int | None = None
  default: object = None
