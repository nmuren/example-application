"""Live acceleration chart for the desktop BLE client."""

from collections import deque
from time import monotonic

import matplotlib.pyplot as plt


class LiveChart:
    def __init__(self):
        self.started = monotonic()
        self.times = deque(maxlen=60)
        self.samples = [deque(maxlen=60) for _ in range(3)]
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
        self.times.append(monotonic() - self.started)
        for line, samples, value in zip(self.lines, self.samples, (x, y, z)):
            samples.append(value)
            line.set_data(self.times, samples)

        self.axes.relim()
        self.axes.autoscale_view()
        self.figure.canvas.draw_idle()

    def process_events(self):
        self.figure.canvas.flush_events()

    def close(self):
        plt.close(self.figure)
