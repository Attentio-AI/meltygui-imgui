import threading
import time

import pytest


@pytest.fixture
def beside():
    """`beside(call)` runs `call()` on a thread while this thread runs Python. Returns its result, how
    long it took and the times this thread ran at (every 0.2 ms), in seconds from just before the call."""

    def run(call):
        out, done = {}, threading.Event()

        def work():
            out['start'] = time.perf_counter()
            try:
                out['result'] = call()
            except BaseException as error:
                out['error'] = error
            out['took'] = time.perf_counter() - out['start']
            done.set()

        ran = [0.0]
        threading.Thread(target=work).start()
        while not done.is_set():
            now = time.perf_counter()
            if now - ran[-1] >= 2e-4:
                ran.append(now)
        if 'error' in out:
            raise out['error']
        return out['result'], out['took'], [at - out['start'] for at in ran[1:]]

    return run
