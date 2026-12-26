"""Local-only HTTP server for the Tsukuba course editor."""
import argparse
import errno
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import subprocess
import sys
import threading
import webbrowser

ROOT = Path(__file__).resolve().parents[1]
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))
from CourseEditor.adjustments import DEFAULT_FILE, validate_editor

TOKEN = secrets.token_urlsafe(32)
LOCK = threading.Lock()
PROCESS = None
PROCESS_MODE = 'preview'
LOG = ROOT/'.codex-debug'/'course-preview'/'generation.log'
SNAPSHOT = LOG.with_name('generation-adjustments.json')
STATIC = {'/': ('index.html', 'text/html; charset=utf-8'),
          '/bezier-paths.js': ('bezier-paths.js', 'text/javascript; charset=utf-8'),
          '/app.js': ('app.js', 'text/javascript; charset=utf-8'),
          '/style.css': ('style.css', 'text/css; charset=utf-8'),
          '/baseline.json': ('baseline.json', 'application/json; charset=utf-8')}


def read_state():
    data = DEFAULT_FILE.read_bytes() if DEFAULT_FILE.exists() else b'{"version":1,"controls":[]}'
    return validate_routes(json.loads(data)), hashlib.sha256(data).hexdigest()


BASELINE = json.loads((HERE/'baseline.json').read_text(encoding='utf8'))
ROUTES = {key:value['length'] for key,value in BASELINE['routes'].items()}


def validate_routes(document):
    return validate_editor(document,BASELINE['rangeCatalog'],ROUTES)


def atomic_write(path, data):
    tmp = path.with_suffix(path.suffix+'.tmp')
    tmp.write_bytes(data)
    os.replace(tmp, path)


class Handler(BaseHTTPRequestHandler):
    def reply(self, status, data, mime='application/json; charset=utf-8'):
        if not isinstance(data, bytes):
            data = json.dumps(data, ensure_ascii=False).encode('utf8')
        self.send_response(status)
        self.send_header('Content-Type', mime)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.end_headers()
        self.wfile.write(data)

    def allowed_host(self):
        host = self.headers.get('Host', '').split(':')[0]
        return host in ('127.0.0.1', 'localhost')

    def do_GET(self):
        if not self.allowed_host():
            return self.reply(403, {'error':'Invalid host'})
        path = self.path.split('?',1)[0]
        if path in STATIC:
            filename, mime = STATIC[path]
            return self.reply(200, (HERE/filename).read_bytes(), mime)
        if path == '/aerial.jpg':
            image = self.server.aerial
            if not image.is_file():
                return self.reply(404, {'error':'航空写真が見つかりません'})
            return self.reply(200, image.read_bytes(), 'image/jpeg')
        if path == '/api/state':
            with LOCK:
                doc, revision = read_state()
                status = PROCESS.poll() if PROCESS is not None else None
                return self.reply(200, {'document':doc, 'revision':revision, 'token':TOKEN,
                  'editorProtocol':5,
                  'aerialAvailable':self.server.aerial.is_file(),
                  'generationMode':PROCESS_MODE,
                  'generation':('idle' if PROCESS is None else 'running' if status is None else
                                'done' if status == 0 else 'failed')})
        if path == '/api/generation':
            with LOCK:
                status = PROCESS.poll() if PROCESS is not None else None
                log = LOG.read_text(encoding='utf8', errors='replace')[-6000:] if LOG.exists() else ''
                return self.reply(200, {'status':'idle' if PROCESS is None else 'running' if status is None
                                       else 'done' if status == 0 else 'failed', 'log':log,
                                       'mode':PROCESS_MODE})
        self.reply(404, {'error':'Not found'})

    def do_POST(self):
        global PROCESS, PROCESS_MODE
        if not self.allowed_host() or self.headers.get('X-Editor-Token') != TOKEN:
            return self.reply(403, {'error':'Invalid token'})
        try:
            length = int(self.headers.get('Content-Length','0'))
            if not 0 < length <= 2_000_000:
                raise ValueError('Invalid request size')
            body = json.loads(self.rfile.read(length))
            with LOCK:
                if self.path == '/api/edits':
                    _, revision = read_state()
                    if body.get('revision') != revision:
                        return self.reply(409, {'error':'別の画面で保存されています。再読み込みしてください'})
                    doc = validate_routes(body.get('document'))
                    atomic_write(DEFAULT_FILE, (json.dumps(doc, ensure_ascii=False, indent=2)+'\n').encode('utf8'))
                    return self.reply(200, {'revision':read_state()[1], 'document':doc})
                if self.path in ('/api/generate','/api/apply'):
                    if PROCESS is not None and PROCESS.poll() is None:
                        return self.reply(409, {'error':'生成中です'})
                    doc, revision = read_state()
                    if body.get('revision') != revision:
                        return self.reply(409, {'error':'保存後に生成してください'})
                    LOG.parent.mkdir(parents=True, exist_ok=True)
                    snapshot = SNAPSHOT.with_name(f'{SNAPSHOT.stem}-{secrets.token_hex(8)}{SNAPSHOT.suffix}')
                    atomic_write(snapshot, json.dumps(doc).encode('utf8'))
                    mode = 'apply' if self.path == '/api/apply' else 'preview'
                    command = [sys.executable, str(HERE/'generate.py'), '--snapshot', str(snapshot)]
                    if mode == 'apply':
                        command.append('--apply')
                    with LOG.open('wb') as stream:
                        PROCESS = subprocess.Popen(command, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT,
                            creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
                    PROCESS_MODE = mode
                    return self.reply(202, {'status':'running','mode':mode})
            self.reply(404, {'error':'Not found'})
        except (ValueError, TypeError, OSError) as exc:
            self.reply(400, {'error':str(exc)})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int, default=8765)
    parser.add_argument('--aerial', type=Path)
    parser.add_argument('--open', action='store_true', help='Open the editor in a browser')
    args = parser.parse_args()
    registration = json.loads((HERE/'registration.json').read_text(encoding='utf8'))
    image = args.aerial.resolve() if args.aerial else ROOT/registration['aerial']
    try:
        server = ThreadingHTTPServer(('127.0.0.1', args.port), Handler)
    except OSError as exc:
        if args.port != 8765 or exc.errno not in (errno.EADDRINUSE, errno.EACCES) and getattr(exc,'winerror',None) not in (10048,10013):
            raise
        server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        print(f'Port {args.port} unavailable; using port {server.server_port}.', flush=True)
    server.aerial = image
    url = f'http://127.0.0.1:{server.server_port}/'
    print(f'Course editor: {url}\nStop with Ctrl+C.', flush=True)
    if not image.is_file():
        print('航空写真を表示するには --aerial <JPEG> を指定してください。', flush=True)
    if args.open:
        try:
            webbrowser.open(url)
        except (OSError, webbrowser.Error):
            print('ブラウザを開けませんでした。上の URL を開いてください。', flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == '__main__':
    main()
