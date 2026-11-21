"""
VideoCapture: Thread-safe, queue-backed OpenCV video capture.

Supports webcam (int source), video file, and RTSP streams.
"""

from __future__ import annotations

import logging
import queue
import threading
import time
from dataclasses import dataclass, field
from typing import Optional, Union

import cv2
import numpy as np

logger = logging.getLogger(__name__)


@dataclass
class FramePacket:
    """A single captured and pre-processed video frame."""

    frame_id: int
    capture_timestamp: float  # time.monotonic()
    image: np.ndarray          # RGB, HxWx3 uint8
    source_id: str


class VideoCapture:
    """
    Thread-safe video capture using OpenCV.

    Parameters
    ----------
    source:
        Integer for webcam index, or string path / RTSP URL.
    width, height:
        Requested capture resolution (may not be honoured by all backends).
    fps:
        Requested frame-rate (may not be honoured by all backends).
    queue_maxsize:
        Maximum number of frames buffered in the internal queue.
    source_id:
        Human-readable identifier attached to every FramePacket.
    reconnect_attempts:
        How many times to retry opening a failed capture before giving up.
    reconnect_delay_s:
        Seconds to wait between reconnection attempts.
    """

    def __init__(
        self,
        source: Union[int, str],
        width: int = 1280,
        height: int = 720,
        fps: int = 30,
        queue_maxsize: int = 8,
        source_id: str = "default",
        reconnect_attempts: int = 3,
        reconnect_delay_s: float = 2.0,
    ) -> None:
        self._source = source
        self._width = width
        self._height = height
        self._fps = fps
        self._queue_maxsize = queue_maxsize
        self._source_id = source_id
        self._reconnect_attempts = reconnect_attempts
        self._reconnect_delay_s = reconnect_delay_s

        self._frame_queue: queue.Queue[Optional[FramePacket]] = queue.Queue(
            maxsize=queue_maxsize
        )
        self._stop_event = threading.Event()
        self._thread: Optional[threading.Thread] = None
        self._frame_id: int = 0
        self._cap: Optional[cv2.VideoCapture] = None
        self._lock = threading.Lock()

    # ------------------------------------------------------------------
    # Private helpers
    # ------------------------------------------------------------------

    def _open_capture(self) -> Optional[cv2.VideoCapture]:
        """Open (or re-open) a cv2.VideoCapture and apply settings."""
        source = self._source
        logger.info("Opening capture source: %s", source)
        cap = cv2.VideoCapture(source)
        if not cap.isOpened():
            logger.error("Cannot open capture source: %s", source)
            cap.release()
            return None
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, self._width)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, self._height)
        cap.set(cv2.CAP_PROP_FPS, self._fps)
        logger.info(
            "Capture opened — actual res=%dx%d fps=%.1f",
            int(cap.get(cv2.CAP_PROP_FRAME_WIDTH)),
            int(cap.get(cv2.CAP_PROP_FRAME_HEIGHT)),
            cap.get(cv2.CAP_PROP_FPS),
        )
        return cap

    def _enqueue(self, packet: FramePacket) -> None:
        """Put a packet on the queue; drop the oldest frame if full."""
        if self._frame_queue.full():
            try:
                self._frame_queue.get_nowait()
                logger.debug("Queue full — dropped oldest frame")
            except queue.Empty:
                pass
        try:
            self._frame_queue.put_nowait(packet)
        except queue.Full:
            logger.debug("Queue still full after drop — packet skipped")

    def _reader_loop(self) -> None:
        """Background daemon thread: read frames and push to queue."""
        cap = self._open_capture()
        attempts_left = self._reconnect_attempts

        while not self._stop_event.is_set():
            if cap is None or not cap.isOpened():
                # Attempt reconnection
                if attempts_left <= 0:
                    logger.error(
                        "All %d reconnection attempts exhausted for source: %s",
                        self._reconnect_attempts,
                        self._source,
                    )
                    # Signal consumers by pushing None sentinel
                    self._enqueue_sentinel()
                    break
                logger.warning(
                    "Source disconnected — reconnect attempt %d/%d in %.1fs",
                    self._reconnect_attempts - attempts_left + 1,
                    self._reconnect_attempts,
                    self._reconnect_delay_s,
                )
                time.sleep(self._reconnect_delay_s)
                cap = self._open_capture()
                attempts_left -= 1
                continue

            ret, frame_bgr = cap.read()
            if not ret:
                if isinstance(self._source, str):
                    # End-of-file for a video file → stop cleanly
                    logger.info("End of file reached for source: %s", self._source)
                    self._enqueue_sentinel()
                    break
                else:
                    # Camera dropped frame — try reconnect
                    logger.warning("Frame read failed — attempting reconnect")
                    cap.release()
                    cap = None
                    continue

            # Reset reconnect counter on successful read
            attempts_left = self._reconnect_attempts

            ts = time.monotonic()
            with self._lock:
                fid = self._frame_id
                self._frame_id += 1

            # BGR → RGB
            frame_rgb = cv2.cvtColor(frame_bgr, cv2.COLOR_BGR2RGB)

            packet = FramePacket(
                frame_id=fid,
                capture_timestamp=ts,
                image=frame_rgb,
                source_id=self._source_id,
            )
            self._enqueue(packet)

        if cap is not None:
            cap.release()
            logger.info("Capture released for source: %s", self._source)

    def _enqueue_sentinel(self) -> None:
        """Push None so that read() callers know the stream ended."""
        try:
            self._frame_queue.put(None, timeout=2.0)
        except queue.Full:
            pass

    # ------------------------------------------------------------------
    # Public interface
    # ------------------------------------------------------------------

    def start(self) -> "VideoCapture":
        """Start the background reader thread."""
        if self._thread is not None and self._thread.is_alive():
            logger.warning("VideoCapture already running — ignoring start()")
            return self
        self._stop_event.clear()
        self._thread = threading.Thread(
            target=self._reader_loop, name="video-capture-reader", daemon=True
        )
        self._thread.start()
        logger.info("VideoCapture reader thread started (source=%s)", self._source)
        return self

    def stop(self) -> None:
        """Signal the reader thread to stop and wait for it to exit."""
        self._stop_event.set()
        if self._thread is not None:
            self._thread.join(timeout=5.0)
            if self._thread.is_alive():
                logger.warning("Reader thread did not exit within timeout")
            self._thread = None
        logger.info("VideoCapture stopped (source=%s)", self._source)

    def read(self, timeout: float = 2.0) -> Optional[FramePacket]:
        """
        Return the next FramePacket from the queue.

        Returns None if the stream ended or the timeout elapsed.
        """
        try:
            return self._frame_queue.get(timeout=timeout)
        except queue.Empty:
            return None

    def is_alive(self) -> bool:
        """True while the reader thread is running."""
        return self._thread is not None and self._thread.is_alive()

    @property
    def source_id(self) -> str:
        return self._source_id

    @property
    def frame_id(self) -> int:
        with self._lock:
            return self._frame_id

    # ------------------------------------------------------------------
    # Context manager
    # ------------------------------------------------------------------

    def __enter__(self) -> "VideoCapture":
        return self.start()

    def __exit__(self, *_: object) -> None:
        self.stop()
