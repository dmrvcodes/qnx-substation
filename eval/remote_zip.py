#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Read a large HTTP ZIP using byte ranges, without downloading unrelated episodes."""

from __future__ import annotations

import io
import urllib.request
from collections import OrderedDict


class RemoteRangeFile(io.RawIOBase):
    def __init__(self, url: str, block_size: int = 1 << 20, cache_blocks: int = 8):
        self.url = url
        self.block_size = block_size
        self.cache_blocks = cache_blocks
        self.position = 0
        self.cache: OrderedDict[int, bytes] = OrderedDict()
        with urllib.request.urlopen(urllib.request.Request(url, method="HEAD"), timeout=30) as reply:
            self.size = int(reply.headers["Content-Length"])

    def readable(self) -> bool:
        return True

    def seekable(self) -> bool:
        return True

    def tell(self) -> int:
        return self.position

    def seek(self, offset: int, whence: int = io.SEEK_SET) -> int:
        base = {io.SEEK_SET: 0, io.SEEK_CUR: self.position, io.SEEK_END: self.size}[whence]
        self.position = max(0, base + offset)
        return self.position

    def _block(self, index: int) -> bytes:
        if index in self.cache:
            self.cache.move_to_end(index)
            return self.cache[index]
        start = index * self.block_size
        end = min(self.size - 1, start + self.block_size - 1)
        request = urllib.request.Request(self.url, headers={"Range": f"bytes={start}-{end}"})
        with urllib.request.urlopen(request, timeout=60) as reply:
            if reply.status != 206:
                raise OSError(f"HTTP server did not honor byte range: {reply.status}")
            data = reply.read()
        if len(data) != end - start + 1:
            raise OSError(f"short byte-range read at {start}: {len(data)} bytes")
        self.cache[index] = data
        if len(self.cache) > self.cache_blocks:
            self.cache.popitem(last=False)
        return data

    def read(self, size: int = -1) -> bytes:
        if size < 0:
            size = self.size - self.position
        target = min(self.size, self.position + size)
        chunks: list[bytes] = []
        while self.position < target:
            block_index, within = divmod(self.position, self.block_size)
            block = self._block(block_index)
            take = min(target - self.position, len(block) - within)
            chunks.append(block[within : within + take])
            self.position += take
        return b"".join(chunks)
