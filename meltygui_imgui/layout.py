"""Experimental one-submission ImGui layout derivatives. See Recorder."""
from numbers import Real
from typing import NamedTuple

from .core import _LayoutTape


class Record(NamedTuple):
    kind: str
    window: int
    scope: int
    leaf: int | None
    values: tuple[float | None, ...]


class _Point:
    """A configuration of a single submission. It owns no ImGui state."""

    def __init__(self, recorder, changes):
        self._recorder = recorder
        self._changes = changes

    @property
    def records(self):
        return self._recorder._tape.results(Record, None, self._changes)

    def boundaries(self, edges=None, /, **weights):
        """Map (kind, local node) to (left minus right, directional change).

        Optionally restrict to paths to (record, component) pairs. With no
        restriction include guards even if the branch submitted no items.
        """
        return self._recorder._tape.boundaries(edges, self._changes, self._recorder._direction(weights))

    def _value(self, scalar, *, strict=False):
        if scalar.tape is not self._recorder._tape:
            raise ValueError("Measurement belongs to another submission")
        return scalar.tape.predicted(scalar.node, scalar.value, self._changes, strict)

    def _known_value(self, scalar):
        """Verification needs to distinguish a stationary edge from a lost measurement."""
        return self._value(scalar, strict=True)

    def forward(self, **weights):
        return self._recorder._tape.results(Record, self._recorder._direction(weights), self._changes)


class Recorder:
    """Record one layout inside an active ImGui window, before margin placement.

    Use seed(name, value) at the measurement site. Reuse the result at every
    intended use. After exit, records holds original values and forward(**weights)
    returns matching records of signed changes. A None component is unknown.
    """

    def __init__(self):
        self._tape = _LayoutTape(_Scalar)
        self._seeds = {}
        self._base = {}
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
        self._base[name] = value.value if isinstance(value, _Scalar) else float(value)
        if isinstance(value, _Scalar):
            return value + _Scalar(self._tape, 0, node)
        return _Scalar(self._tape, value if type(value) is int else self._base[name], node)

    def maximum(self, a, b):
        """Keep both operands even when the smaller one has no influence yet."""
        if not isinstance(a, _Scalar):
            if not isinstance(b, _Scalar):
                return max(a, b)
            a, b = b, a
        if a.tape is not self._tape:
            raise ValueError("Mixed layout recordings")
        return a._maximum(b)

    def minimum(self, a, b):
        return -self.maximum(-a, -b)

    def _direction(self, weights):
        return [(self._seeds[k], v) for k, v in weights.items()]

    def _changes(self, values):
        return [(self._seeds[k], float(v) - self._base[k]) for k, v in values.items()
                if v != self._base[k]]

    def at(self, **values):
        """Replay with absolute seed values. Omitted inputs keep their recorded value."""
        return _Point(self, self._changes(values))

    def sweep(self, points, measures, directions=None):
        """Sparse signed changes of differences across configurations.

        Each measure names (start, end). Use (record index, component) for
        an edge or None for a fixed reference, e.g. (None, (i, 2)) for right.
        Directions default to one positive unit per seed. Absent curves are zero
        at every probed point. Unknowns survive as None.
        """
        if directions is None:
            directions = {k: {k: 1} for k in self._seeds}
        return self._tape.sweep([self._changes(p) for p in points], measures,
                                {k: self._direction(d) for k, d in directions.items()})

    def unknown(self, value):
        """Mark an opaque measurement explicitly at its source."""
        return _Scalar(self._tape, float(value), 1)

    def forward(self, **weights):
        """One directional pass over the tape. Omitted seeds have weight zero."""
        return self._tape.results(Record, self._direction(weights))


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
        if not n:
            return self._op(self.value * v, 0, v, 0)
        node = self.tape.arithmetic(self.node, n, self.value, v, False)
        return _Scalar(self.tape, self.value * v, node)

    __rmul__ = __mul__

    def __truediv__(self, other):
        v, n = self._other(other)
        q = self.value / v
        if not n:
            return self._op(q, 0, 1 / v, 0)
        node = self.tape.arithmetic(self.node, n, self.value, v, True)
        return _Scalar(self.tape, q, node)

    def __rtruediv__(self, other):
        q = other / self.value
        node = self.tape.arithmetic(0, self.node, other, self.value, True)
        return _Scalar(self.tape, q, node)

    def __neg__(self):
        return self._op(-self.value, 0, -1, 0)

    def __pos__(self):
        return self

    def _maximum(self, other):
        v, n = self._other(other)
        node = self.tape.maximum(self.node, n, self.value, v)
        return _Scalar(self.tape, max(self.value, v), node)

    def __abs__(self):
        return self._maximum(-self)

    def _compare(self, other):
        v, n = self._other(other)
        if isinstance(v, Real):
            self.tape.condition(self.node, n, self.value, v)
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
        return self.value == self._compare(other)

    def __bool__(self):
        self._compare(0)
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

    def _formatting(self):
        try:
            self.tape.lost(self.node, "text formatting")
        except RuntimeError:
            # Debuggers can still display a measurement after its recording ends.
            pass

    def __repr__(self):
        self._formatting()
        return repr(self.value)

    def __format__(self, fmt):
        self._formatting()
        return format(self.value, fmt)
