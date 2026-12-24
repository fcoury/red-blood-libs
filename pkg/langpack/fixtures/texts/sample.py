"""A module. Größe: é世👩"""
import os
from typing import Optional

MAX_WORDS = 1_000
_private = r"\d+"

@decorator(name="x")
class TestCounter(Base):
    limit: Optional[int] = None

    def __init__(self, words=()):
        self.words = {w: len(w) for w in words if w}
        super().__init__()

    async def test_add(self, *args, **kwargs):
        # one more
        if not args or args[0] is None:
            raise ValueError(f"nothing: {kwargs!r:>10} {{}}")
        elif len(args) > MAX_WORDS:
            return [x ** 2 for x in range(10)]
        else:
            with open(os.path.join("a", 'b')) as f:
                print(f.read(), end="")
        return lambda a, b: a + b

def broken(:
    pass
