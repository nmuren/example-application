"""Live acceleration chart for the desktop BLE client."""

from collections import deque
from time import monotonic

import matplotlib.pyplot as plt


class LiveChart:
    def __init__(self, window_minutes=10):
        self.started = monotonic()
        self.window_seconds = window_minutes * 60
        self.times = deque()
        self.samples = [deque() for _ in range(3)]
        self.figure, self.axes = plt.subplots()
        self.lines = [self.axes.plot([], [], label=axis)[0] for axis in "XYZ"]
        self.axes.set(xlabel="Elapsed time (s)", ylabel="Acceleration (mm/s²)")
        self.axes.legend()
        self.figure.tight_layout()
        plt.show(block=False)

    @property
    def is_open(self):
        return plt.fignum_exists(self.figure.number)

    def update(self, x, y, z):
        elapsed = monotonic() - self.started
        self.times.append(elapsed)
        for samples, value in zip(self.samples, (x, y, z)):
            samples.append(value)

        if self.window_seconds:
            while self.times[0] < elapsed - self.window_seconds:
                self.times.popleft()
                for samples in self.samples:
                    samples.popleft()

        for line, samples in zip(self.lines, self.samples):
            line.set_data(self.times, samples)

        self.axes.relim()
        self.axes.autoscale_view()
        self.figure.canvas.draw_idle()

    def process_events(self):
        self.figure.canvas.flush_events()

    def close(self):
        plt.close(self.figure)
