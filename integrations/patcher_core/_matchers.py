"""Strict fingerprint matchers for Warband module files (fail closed on count != 1)."""

from __future__ import annotations

from typing import TYPE_CHECKING, Callable, List, Sequence, Tuple, TypeVar

from ._opcodes import FingerprintError, Op, TAG_LOCAL, decode_tag

if TYPE_CHECKING:
    from ._files import (
        ConversationFile,
        DialogEntry,
        MenuEntry,
        MenuOption,
        SimpleTriggersFile,
        TriggersFile,
    )

T = TypeVar("T")


def _summarize_candidates(matches: Sequence[T], limit: int = 5) -> str:
    shown = [repr(m)[:160] for m in matches[:limit]]
    if len(matches) > limit:
        shown.append(f"... (+{len(matches) - limit} more)")
    return "; ".join(shown)


def find_unique(items: Sequence[T], predicate: Callable[[T], bool], label: str) -> T:
    """Return the single element matching `predicate`; raise `FingerprintError` if count != 1."""
    matches = [item for item in items if predicate(item)]
    if len(matches) != 1:
        detail = _summarize_candidates(matches) if matches else "(no matches)"
        raise FingerprintError(
            f"Fingerprint '{label}' expected exactly 1 match, got {len(matches)}: {detail}"
        )
    return matches[0]


def find_unique_trigger(
    triggers: "TriggersFile",
    predicate: Callable[[int, str, List[Op], List[Op]], bool],
    label: str,
) -> Tuple[int, str, List[Op], List[Op]]:
    """Locate exactly one entry in `triggers.txt` matching `predicate(idx, timing, cond, cons)`."""
    entries = [(i, *triggers.get(i)) for i in range(triggers.count())]
    return find_unique(entries, lambda e: predicate(e[0], e[1], e[2], e[3]), f"trigger:{label}")


def find_unique_simple_trigger(
    simple_triggers: "SimpleTriggersFile",
    predicate: Callable[[int, str, List[Op]], bool],
    label: str,
) -> Tuple[int, str, List[Op]]:
    """Locate exactly one entry in `simple_triggers.txt` matching `predicate(idx, interval, ops)`."""
    entries = [(i, *simple_triggers.get(i)) for i in range(simple_triggers.count())]
    return find_unique(entries, lambda e: predicate(e[0], e[1], e[2]), f"simple_trigger:{label}")


def find_unique_menu_option(
    menu: "MenuEntry",
    predicate: Callable[["MenuOption"], bool],
    label: str,
) -> Tuple[int, "MenuOption"]:
    """Locate exactly one option inside `menu` matching `predicate(option)`."""
    entries = list(enumerate(menu.options))
    return find_unique(entries, lambda e: predicate(e[1]), f"menu_option:{menu.name}:{label}")


def find_unique_dialog(
    dialogs: "ConversationFile",
    predicate: Callable[["DialogEntry"], bool],
    label: str,
) -> "DialogEntry":
    """Locate exactly one dialog entry in `conversation.txt` matching `predicate(entry)`."""
    entries = [dialogs.get(i) for i in range(dialogs.count())]
    return find_unique(entries, predicate, f"dialog:{label}")


def find_unique_op_index(
    ops: Sequence[Op],
    predicate: Callable[[int, Op], bool],
    label: str,
) -> int:
    """Locate the unique statement index matching `predicate(idx, op)` inside `ops`."""
    indexed = list(enumerate(ops))
    idx, _ = find_unique(indexed, lambda e: predicate(e[0], e[1]), f"op_index:{label}")
    return idx


def extract_unique_local(
    ops: Sequence[Op],
    predicate: Callable[[Op], bool],
    label: str,
    *,
    arg_index: int = 0,
) -> int:
    """Extract a local variable operand `l(N)` from the unique matching op, immune to slot shifts."""
    stmt = find_unique(list(ops), predicate, f"local:{label}")
    if arg_index < 0 or arg_index >= len(stmt) - 1:
        raise FingerprintError(
            f"Fingerprint 'local:{label}' op {stmt} has no operand at arg_index={arg_index}"
        )
    operand = stmt[1 + arg_index]
    tg, _ = decode_tag(operand)
    if tg != TAG_LOCAL:
        raise FingerprintError(
            f"Fingerprint 'local:{label}' operand {operand} at arg_index={arg_index} is not a local variable (tag={tg})"
        )
    return operand
