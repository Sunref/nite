#!/usr/bin/env python3
"""Teste de fumaça do NITE: abre o editor num pseudo-terminal, envia o
comando de sair (!q) e verifica o código de saída.

Uso: python3 tests/smoke.py build/nite
Quando o binário é compilado com AddressSanitizer/UBSan, qualquer erro de
memória ou comportamento indefinido faz o processo terminar com código != 0.
"""
import fcntl
import os
import pty
import select
import struct
import sys
import termios
import time


def run(binary, keys, rows=24, cols=80, timeout=15):
    pid, fd = pty.fork()
    if pid == 0:  # processo filho: terminal com tamanho definido
        fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        os.environ["TERM"] = "xterm-256color"
        os.execv(binary, [binary])

    out = b""
    start = time.time()
    sent = False
    status = None
    while time.time() - start < timeout:
        r, _, _ = select.select([fd], [], [], 0.2)
        if r:
            try:
                chunk = os.read(fd, 65536)
            except OSError:
                chunk = b""
            if chunk:
                out += chunk
        if not sent and b"NITE" in out:   # tela inicial desenhada
            for k in keys:
                os.write(fd, k)
                time.sleep(0.15)
            sent = True
        done, st = os.waitpid(pid, os.WNOHANG)
        if done:
            status = st
            break
    if status is None:  # travou: encerra e falha
        os.kill(pid, 9)
        os.waitpid(pid, 0)
        return None, out.decode("utf-8", "replace")
    return os.waitstatus_to_exitcode(status), out.decode("utf-8", "replace")


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else "build/nite"
    code, out = run(binary, [b"!q", b"\r"])
    bad = [m for m in ("AddressSanitizer", "LeakSanitizer", "runtime error") if m in out]
    if code != 0 or bad:
        print(f"FALHOU: código de saída={code}, achados={bad}")
        print(out[-2000:])
        return 1
    print("OK: o NITE abriu e saiu normalmente (código 0).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
