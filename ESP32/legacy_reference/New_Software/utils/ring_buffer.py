"""Bounded byte storage used to resynchronize the existing USB frame stream."""


class RingBuffer:
    """Keep the most recent capacity bytes; reads do not consume data."""

    def __init__(self, capacity):
        if not isinstance(capacity, int) or capacity <= 0:
            raise ValueError("Ring-buffer capacity must be a positive integer")
        self.capacity = capacity
        self.buffer = bytearray(capacity)
        self.head = 0
        self.tail = 0
        self.size = 0

    def extend(self, data):
        data_len = len(data)
        if data_len >= self.capacity:
            self.buffer[:] = data[-self.capacity :]
            self.head = 0
            self.tail = 0
            self.size = self.capacity
            return
        # Dropping the oldest bytes must advance the read head as well as size.
        overflow = max(0, self.size + data_len - self.capacity)
        self.head = (self.head + overflow) % self.capacity
        first_part = min(data_len, self.capacity - self.tail)
        self.buffer[self.tail : self.tail + first_part] = data[:first_part]
        if first_part < data_len:
            self.buffer[: data_len - first_part] = data[first_part:]
        self.tail = (self.tail + data_len) % self.capacity
        self.size = min(self.size + data_len, self.capacity)

    def get_bytes(self, length):
        if not isinstance(length, int) or length < 0:
            raise ValueError("Read length must be a nonnegative integer")
        if length > self.size:
            return None
        first_part = min(length, self.capacity - self.head)
        return bytes(self.buffer[self.head : self.head + first_part]) + bytes(
            self.buffer[: length - first_part]
        )

    def consume(self, length):
        if not isinstance(length, int) or not 0 <= length <= self.size:
            raise ValueError("Consume length must be within the buffered data")
        self.head = (self.head + length) % self.capacity
        self.size -= length

    def find(self, pattern):
        # head == tail can mean either full or empty; size disambiguates them.
        return self.get_bytes(self.size).find(pattern)

    def __len__(self):
        return self.size
