"""Experimental one-submission ImGui layout derivatives. See Recorder."""
from typing import NamedTuple

from .core import _LayoutTape


class Record(NamedTuple):
    kind: str
    window: int
    scope: int
    leaf: int | None
    values: tuple[float | None, ...]


class Recorder:
    """Record one layout inside an active ImGui window, before margin placement.

    Use seed(name, value) at the measurement site. Reuse the result at every
    intended use. After exit, records holds original values and forward(**weights)
    returns matching records of signed changes. A None component is unknown.
    """

    def __init__(self):
        self._tape = _LayoutTape(_Scalar)
        self._seeds = {}
        self.losses = self._tape.losses
        self.records = ()

    def __enter__(self):
        self._tape.start()
        return self

    def __exit__(self, *exc):
        self._tape.stop()
        self.records = self._tape.results(Record)

    def seed(self, name, value):
        """An independent direction, optionally added to a tracked expression."""
        if name in self._seeds:
            raise ValueError(f"Duplicate measurement {name!r}. Reuse the seeded value.")
        node = self._tape.seed()
        self._seeds[name] = node
        if isinstance(value, _Scalar):
            return value + _Scalar(self._tape, 0., node)
        return _Scalar(self._tape, float(value), node)

    def unknown(self, value):
        """Mark an opaque measurement explicitly at its source."""
        return _Scalar(self._tape, float(value), 1)

    def forward(self, **weights):
        """One directional pass over the tape. Omitted seeds have weight zero."""
        return self._tape.results(Record, [(self._seeds[k], v) for k, v in weights.items()])


class _Scalar:
    # Deliberately no float base. PyFloat_AsDouble would bypass __float__
    # and silently discard provenance at an unsupported binding.
    __slots__ = ("node", "tape", "value")

    def __init__(self, tape, value, node):
        self.tape = tape
        self.value = value
        self.node = node

    def _other(self, other):
        if isinstance(other, _Scalar):
            if self.tape is not other.tape:
                raise ValueError("Mixed layout recordings")
            return other.value, other.node
        return other, 0

    def _op(self, value, b, da, db):
        n = self.tape.combine(self.node, b, da, db)
        return _Scalar(self.tape, value, n) if n else value

    def __add__(self, other):
        v, n = self._other(other)
        return self._op(self.value + v, n, 1, 1)

    __radd__ = __add__

    def __sub__(self, other):
        v, n = self._other(other)
        return self._op(self.value - v, n, 1, -1)

    def __rsub__(self, other):
        return self._op(other - self.value, 0, -1, 0)

    def __mul__(self, other):
        v, n = self._other(other)
        return self._op(self.value * v, n, v, self.value)

    __rmul__ = __mul__

    def __truediv__(self, other):
        v, n = self._other(other)
        q = self.value / v
        return self._op(q, n, 1 / v, -q / v)

    def __rtruediv__(self, other):
        q = other / self.value
        return self._op(q, 0, -q / self.value, 0)

    def __neg__(self):
        return self._op(-self.value, 0, -1, 0)

    def __pos__(self):
        return self

    def __abs__(self):
        if self.value == 0:
            self.tape.lost(self.node, "abs at zero")
        return self if self.value >= 0 else -self

    def _compare(self, other):
        v, n = self._other(other)
        if self.value == v and self.node != n:
            self.tape.lost(self.tape.combine(self.node, n, 1, -1), "comparison tie")
        return v

    def __lt__(self, other):
        return self.value < self._compare(other)

    def __le__(self, other):
        return self.value <= self._compare(other)

    def __gt__(self, other):
        return self.value > self._compare(other)

    def __ge__(self, other):
        return self.value >= self._compare(other)

    def __eq__(self, other):
        return self.value == self._other(other)[0]

    def __bool__(self):
        return bool(self.value)

    def __float__(self):
        self.tape.lost(self.node, "float conversion or unsupported binding")
        return float(self.value)

    def __int__(self):
        self.tape.lost(self.node, "int conversion")
        return int(self.value)

    def __round__(self, ndigits=None):
        self.tape.lost(self.node, "round")
        return round(self.value, ndigits)

    def __repr__(self):
        return repr(self.value)

    def __format__(self, fmt):
        return format(self.value, fmt)
