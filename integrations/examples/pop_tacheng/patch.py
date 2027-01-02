"""CLI entrypoint for the Prophesy of Pendor + TaCheng thin patch adapter."""

from __future__ import annotations

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
INTEGRATIONS_DIR = os.path.abspath(os.path.join(HERE, "..", ".."))
if INTEGRATIONS_DIR not in sys.path:
    sys.path.insert(0, INTEGRATIONS_DIR)
if HERE not in sys.path:
    sys.path.insert(0, HERE)

from adapter import PopTachengAdapter  # noqa: E402
from patcher_core.runner import run_cli  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    return run_cli(PopTachengAdapter(), argv)


if __name__ == "__main__":
    raise SystemExit(main())
