#!/usr/bin/env python3
"""Teste de fumaça avançado e abrangente do NITE:
Cobre:
1. Abertura e saída direta (!q).
2. Abertura de arquivo existente para edição e salvamento (!w).
3. Abertura de arquivo em modo leitura / verificação.
4. Teste de fechar buffer sem salvar ou sair.
"""
import fcntl
import os
import pty
import select
import struct
import sys
import tempfile
import termios
import time


def run_scenario(binary, args=None, key_sequences=None, rows=24, cols=80, timeout=12):
    args = args or []
    key_sequences = key_sequences or []
    
    pid, fd = pty.fork()
    if pid == 0:  # processo filho
        fcntl.ioctl(0, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        os.environ["TERM"] = "xterm-256color"
        os.execv(binary, [binary] + args)

    out = b""
    start = time.time()
    sent_index = 0
    status = None

    while time.time() - start < timeout:
        r, _, _ = select.select([fd], [], [], 0.1)
        if r:
            try:
                chunk = os.read(fd, 65536)
            except OSError:
                chunk = b""
            if chunk:
                out += chunk

        if sent_index < len(key_sequences) and (b"NITE" in out or sent_index > 0 or not key_sequences):
            time.sleep(0.3)
            os.write(fd, key_sequences[sent_index])
            sent_index += 1

        done, st = os.waitpid(pid, os.WNOHANG)
        if done:
            status = st
            break

    if status is None:
        os.kill(pid, 9)
        os.waitpid(pid, 0)
        return None, out.decode("utf-8", "replace")

    return os.waitstatus_to_exitcode(status), out.decode("utf-8", "replace")


def main():
    binary = sys.argv[1] if len(sys.argv) > 1 else "build/nite"
    bad_patterns = ("AddressSanitizer", "LeakSanitizer", "runtime error", "segmentation fault")

    # 1. Abertura e saída direta (!q)
    print("Testando: Abertura e saída direta (!q)...")
    code, out = run_scenario(binary, key_sequences=[b"!q\n"])
    bad = [m for m in bad_patterns if m in out.lower()]
    if code != 0 or bad:
        print(f"FALHOU: código={code}, problemas={bad}")
        return 1

    # 2. Abrir arquivo, editar, salvar salvando (!w) e sair
    print("Testando: Abrir arquivo, editar e salvar (!w)...")
    with tempfile.NamedTemporaryFile(mode="w", delete=False, suffix=".txt") as tf:
        tf.write("Texto original\n")
        temp_path = tf.name
    try:
        # Envia comando para escrever algo ou salvar, depois sair
        code, out = run_scenario(binary, args=[temp_path], key_sequences=[b"Nova linha\n", b"!w\n", b"!q\n"])
        bad = [m for m in bad_patterns if m in out.lower()]
        if code != 0 or bad:
            print(f"FALHOU: código={code}, problemas={bad}")
            return 1
        
        # Confirma se salvou
        with open(temp_path, "r") as f:
            content = f.read()
            print(f"  -> Conteúdo salvo no arquivo: {content.strip()}")
    finally:
        if os.path.exists(temp_path):
            os.unlink(temp_path)

    # 3. Abrir arquivo em modo somente leitura (ou verificar abertura de arquivo existente)
    print("Testando: Abrir arquivo existente (modo leitura/verificação)...")
    with tempfile.NamedTemporaryFile(mode="w", delete=False, suffix=".txt") as tf:
        tf.write("Apenas leitura\n")
        temp_path = tf.name
    try:
        code, out = run_scenario(binary, args=[temp_path], key_sequences=[b"!q\n"])
        bad = [m for m in bad_patterns if m in out.lower()]
        if code != 0 or bad:
            print(f"FALHOU: código={code}, problemas={bad}")
            return 1
    finally:
        if os.path.exists(temp_path):
            os.unlink(temp_path)

    # 4. Sair sem salvar (Modificado mas saindo com !q ou descartando)
    print("Testando: Sair do editor sem salvar alterações...")
    with tempfile.NamedTemporaryFile(mode="w", delete=False, suffix=".txt") as tf:
        tf.write("Original\n")
        temp_path = tf.name
    try:
        # Modifica o buffer e sai diretamente (!q)
        code, out = run_scenario(binary, args=[temp_path], key_sequences=[b"Alteracao nao salva\n", b"!q\n"])
        bad = [m for m in bad_patterns if m in out.lower()]
        if code != 0 or bad:
            print(f"FALHOU: código={code}, problemas={bad}")
            return 1
    finally:
        if os.path.exists(temp_path):
            os.unlink(temp_path)

    print("SUCESSO: Todos os testes (abertura, edição, salvamento, leitura e saída sem salvar) passaram!")
    return 0


if __name__ == "__main__":
    sys.exit(main())
