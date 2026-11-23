"""Serve a local video with boxes from a completed Traffic CV clip review."""

import argparse
import csv
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import re
import webbrowser


def load_review(review):
    summary = json.loads((review / 'summary.json').read_text(encoding='utf-8'))
    with (review / 'frames.csv').open(encoding='utf-8', newline='') as handle:
        frames = {row['source_frame']: [float(row['time_s']), []] for row in csv.DictReader(handle)}
    with (review / 'tracks.csv').open(encoding='utf-8', newline='') as handle:
        for row in csv.DictReader(handle):
            coords = [float(row[key]) for key in ('x1', 'y1', 'x2', 'y2')]
            frames[row['source_frame']][1].append([row['track_id'], row['voted_class'], coords])
    return {'summary': summary, 'frames': sorted(frames.values())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('video', type=Path, help='The same local MP4 used by review_clip.py')
    parser.add_argument('review', type=Path, help='Directory produced by review_clip.py')
    parser.add_argument('--port', type=int, default=8767)
    parser.add_argument('--open', action='store_true')
    args = parser.parse_args()
    if not args.video.is_file():
        parser.error('The local MP4 file is missing.')
    data = load_review(args.review)
    from hashlib import file_digest

    with args.video.open('rb') as media:
        if file_digest(media, 'sha256').hexdigest() != data['summary']['file_sha256']:
            parser.error('The MP4 does not match the video used to generate these detections.')
    encoded = json.dumps(data, separators=(',', ':')).encode()
    page = Path(__file__).with_name('replay.html').read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def send_asset(self, payload, mime, head):
            self.send_response(200)
            self.send_header('Content-Type', mime)
            self.send_header('Content-Length', str(len(payload)))
            self.end_headers()
            if not head:
                self.wfile.write(payload)

        def send_video(self, head):
            size = args.video.stat().st_size
            first, last, status = 0, size - 1, 200
            request_range = self.headers.get('Range')
            if request_range:
                match = re.fullmatch(r'bytes=(\d*)-(\d*)', request_range)
                if match and (match[1] or match[2]):
                    first = int(match[1]) if match[1] else max(0, size - int(match[2]))
                    last = min(last, int(match[2])) if match[1] and match[2] else last
                if not match or not (match[1] or match[2]) or not 0 <= first <= last:
                    self.send_response(416)
                    self.send_header('Content-Range', f'bytes */{size}')
                    self.end_headers()
                    return
                status = 206
            count = last - first + 1
            self.send_response(status)
            self.send_header('Content-Type', 'video/mp4')
            self.send_header('Accept-Ranges', 'bytes')
            self.send_header('Content-Length', str(count))
            if status == 206:
                self.send_header('Content-Range', f'bytes {first}-{last}/{size}')
            self.end_headers()
            if not head:
                with args.video.open('rb') as handle:
                    handle.seek(first)
                    while count > 0:
                        chunk = handle.read(min(count, 1024 * 1024))
                        if not chunk:
                            break
                        self.wfile.write(chunk)
                        count -= len(chunk)

        def route(self, head=False):
            try:
                if self.path == '/':
                    self.send_asset(page, 'text/html; charset=utf-8', head)
                elif self.path == '/review.json':
                    self.send_asset(encoded, 'application/json', head)
                elif self.path == '/clip.mp4':
                    self.send_video(head)
                else:
                    self.send_error(404)
            except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
                pass

        def do_GET(self):
            self.route()

        def do_HEAD(self):
            self.route(head=True)

    with ThreadingHTTPServer(('127.0.0.1', args.port), Handler) as http:
        url = f'http://127.0.0.1:{args.port}/'
        print(url, flush=True)
        if args.open:
            webbrowser.open(url)
        try:
            http.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == '__main__':
    main()
