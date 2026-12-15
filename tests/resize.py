#!/usr/bin/env python3
"""Teste de redimensionamento do NITE (só biblioteca padrão).

Abre o editor num pseudo-terminal, redimensiona várias vezes (incluindo
tamanhos minúsculos e rajadas, como ao arrastar a janela), digita texto e sai.
Falha se o processo morrer, travar, ou se o ncurses repintar a tela inteira a
cada tecla (sintoma do 'piscar': uso de wclear() no laço de desenho).

"""
import fcntl
import os
import pty
import re
import select
import struct
import sys
import termios
import time

CLEAR = re.compile(rb"\x1b\[(?:H\x1b\[2J|2J|H\x1b\[J)")


def setsize(fd, rows, cols):
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))


def pump(fd, secs):
    out, end = b"", time.time() + secs
    while time.time() < end:
        r, _, _ = select.select([fd], [], [], 0.05)
        if r:
            try:
                chunk = os.read(fd, 65536)
            except OSError:
                break
            if not chunk:
                break
            out += chunk
            end = max(end, time.time() + 0.1)
    return out


def main():
    binary = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "build/nite")
    pid, fd = pty.fork()
    if pid == 0:
        setsize(0, 24, 80)
        os.environ["TERM"] = "xterm-256color"
        os.environ.setdefault("LANG", "C.UTF-8")
        os.execv(binary, [binary])

    pump(fd, 0.6)
    os.write(fd, b"!n\r")
    pump(fd, 0.4)

    # digitação normal: nenhuma tecla pode repintar a tela inteira
    typed = b""
    for ch in b"abcdefghij":
        os.write(fd, bytes([ch]))
        typed += pump(fd, 0.08)
    clears = len(CLEAR.findall(typed))

    sizes = [(50, 200), (12, 40), (3, 10), (1, 1), (30, 60), (6, 12), (24, 80)]
    for rows, cols in sizes:
        setsize(fd, rows, cols)
        pump(fd, 0.2)
    for i in range(30):  # rajada, como arrastar a borda da janela
        setsize(fd, 10 + i, 40 + 3 * i)
    pump(fd, 0.5)
    setsize(fd, 24, 80)
    pump(fd, 0.3)

    os.write(fd, b"\x00")           # Ctrl+Space: modo comando
    pump(fd, 0.2)
    setsize(fd, 15, 50)             # resize com o prompt de comando ativo
    pump(fd, 0.3)
    os.write(fd, b"!q\r")
    pump(fd, 0.3)
    os.write(fd, b"n")              # descartar alterações
    pump(fd, 0.5)

    # Espera o processo terminar com prazo em tempo real. Quando o NITE fecha,
    # o pty também fecha e pump() retorna na hora; sem esta pausa o laço
    # esgotava as tentativas em microssegundos (falso "travou", principalmente
    # em builds mais lentos para encerrar, como o do AddressSanitizer).
    status = None
    deadline = time.time() + 10
    while time.time() < deadline:
        done, st = os.waitpid(pid, os.WNOHANG)
        if done:
            status = st
            break
        pump(fd, 0.1)
        time.sleep(0.05)
    if status is None:
        os.kill(pid, 9)
        os.waitpid(pid, 0)
        print("FALHOU: o NITE travou após os redimensionamentos.")
        return 1
    code = os.waitstatus_to_exitcode(status)
    if code != 0:
        print(f"FALHOU: código de saída {code}.")
        return 1
    if clears > 2:
        print(f"FALHOU: {clears} limpezas de tela completas em 10 teclas (a tela pisca).")
        return 1
    print("OK: redimensionamento sem travar e sem repintar a tela a cada tecla.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
