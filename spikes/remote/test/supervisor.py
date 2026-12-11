#!/usr/bin/env python3
"""Test harness (not part of the product): runs the ASan/UBSan remote-server inside the mithnah-qt docker image and lets the
Playwright container restart it over a tiny control HTTP API on 127.0.0.1.

  supervisor.py --repo <repo root> --port 8765 --ctl 9100 --log out/remote/server.log [--ping-ms N]

  GET  /status   -> {"running":bool,"starts":n}
  POST /restart  -> graceful SIGTERM stop (so LeakSanitizer runs), start again, returns once the port is listening
  POST /stop     -> graceful stop; the supervisor then exits
"""
import argparse, json, os, signal, socket, subprocess, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TOKEN = "t0k3n-0123456789abcdef-spike0c"   # test value, only used against the spike server
NAME = "mithnah-remote-srv"


class Server:
    def __init__(self, a):
        self.a, self.proc, self.starts, self.lock = a, None, 0, threading.Lock()

    def start(self):
        a = self.a
        subprocess.run(["docker", "rm", "-f", NAME], capture_output=True)
        cmd = ["docker", "run", "--rm", "--init", "--name", NAME, "--network", "host", "--cap-add", "SYS_PTRACE",
               "--user", "%d:%d" % (os.getuid(), os.getgid()),
               "-e", "MITHNAH_TOKEN=" + TOKEN,
               "-e", "ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=0:detect_stack_use_after_return=1",
               "-e", "UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1",
               "-v", a.repo + ":/src", "mithnah-qt", "/src/out/remote/build/remote-server",
               "--port", str(a.port), "--ping-ms", str(a.ping_ms), "--head-timeout-ms", str(a.head_timeout_ms),
               "--auth-timeout-ms", str(a.auth_timeout_ms), "--allow-host", "mithnah.local"]
        self.log = open(a.log, "ab", buffering=0)
        self.log.write(("\n=== start #%d %s ===\n" % (self.starts + 1, time.strftime("%H:%M:%S"))).encode())
        self.proc = subprocess.Popen(cmd, stdout=self.log, stderr=self.log)
        self.starts += 1
        deadline = time.time() + 30
        while time.time() < deadline:
            if self.proc.poll() is not None:
                raise RuntimeError("server exited during start, rc=%s" % self.proc.returncode)
            try:
                socket.create_connection(("127.0.0.1", a.port), timeout=0.3).close()
                return
            except OSError:
                time.sleep(0.1)
        raise RuntimeError("server did not listen in 30 s")

    def stop(self):
        if self.proc and self.proc.poll() is None:
            subprocess.run(["docker", "stop", "-t", "10", "-s", "SIGTERM", NAME], capture_output=True)
            try:
                self.proc.wait(timeout=15)
            except subprocess.TimeoutExpired:
                self.proc.kill()
        rc = self.proc.returncode if self.proc else None
        self.log.write(("=== stopped rc=%s ===\n" % rc).encode())
        return rc

    def running(self):
        return self.proc is not None and self.proc.poll() is None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--repo", required=True)
    p.add_argument("--port", type=int, default=8765)
    p.add_argument("--ctl", type=int, default=9100)
    p.add_argument("--log", required=True)
    p.add_argument("--ping-ms", type=int, default=1000)
    p.add_argument("--head-timeout-ms", type=int, default=3000)
    p.add_argument("--auth-timeout-ms", type=int, default=3000)
    a = p.parse_args()
    srv = Server(a)
    srv.start()
    done = threading.Event()

    class H(BaseHTTPRequestHandler):
        def log_message(self, *x):
            pass

        def _send(self, obj):
            b = json.dumps(obj).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)

        def do_GET(self):
            self._send({"running": srv.running(), "starts": srv.starts})

        def do_POST(self):
            with srv.lock:
                if self.path == "/restart":
                    rc = srv.stop()
                    srv.start()
                    self._send({"stopped_rc": rc, "starts": srv.starts})
                elif self.path == "/stop":
                    rc = srv.stop()
                    self._send({"stopped_rc": rc})
                    done.set()
                else:
                    self._send({"error": "unknown"})

    httpd = ThreadingHTTPServer(("127.0.0.1", a.ctl), H)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    print("SUPERVISOR READY token=%s" % TOKEN, flush=True)
    signal.signal(signal.SIGTERM, lambda *_: done.set())
    done.wait()
    if srv.running():
        srv.stop()
    httpd.shutdown()


if __name__ == "__main__":
    main()
