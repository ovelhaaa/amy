#!/usr/bin/env python3
"""
AMY Studio - Local HTTP Server with Cross-Origin Isolation
Enables SharedArrayBuffer and multithreaded WebAssembly / AudioWorklet execution.
Usage: python server.py [port]
"""

import sys
import os
from http.server import HTTPServer, SimpleHTTPRequestHandler

class AMYStudioRequestHandler(SimpleHTTPRequestHandler):
    extensions_map = {
        **SimpleHTTPRequestHandler.extensions_map,
        '.mjs': 'application/javascript; charset=utf-8',
        '.wasm': 'application/wasm',
    }

    def translate_path(self, req_path):
        clean = req_path.split('?', 1)[0]
        if clean.startswith('/docs/'):
            docs_root = os.path.abspath(os.path.join(os.path.dirname(__file__), '../../docs'))
            return os.path.join(docs_root, clean[len('/docs/'):].lstrip('/'))
        return super().translate_path(req_path)

    def end_headers(self):
        # Enable Cross-Origin Isolation for AudioWorklet & SharedArrayBuffer
        self.send_header('Access-Control-Allow-Origin', '*')
        self.send_header('Access-Control-Allow-Methods', 'GET, POST, OPTIONS')
        self.send_header('Access-Control-Allow-Headers', '*')
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        self.send_header('Cross-Origin-Opener-Policy', 'same-origin')
        super().end_headers()

    def do_OPTIONS(self):
        self.send_response(200)
        self.end_headers()

def run_server(port=8080):
    os.chdir(os.path.dirname(os.path.abspath(__file__)))
    server_address = ('', port)
    httpd = HTTPServer(server_address, AMYStudioRequestHandler)
    print(f"============================================================")
    print(f"   AMY Studio Synthesizer Host & ESP32 Manager running at:")
    print(f"   http://localhost:{port}/")
    print(f"============================================================")
    print("Press Ctrl+C to stop the server.")
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\nStopping server.")
        httpd.server_close()

if __name__ == '__main__':
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    run_server(port)
