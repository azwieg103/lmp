"""Run inside the disposable EL10 build container after RPM installation."""
import multiprocessing
import os
from pathlib import Path
import pwd
import runpy
import socket
import subprocess
import time

root = Path('/var/log/lmp')
serve = runpy.run_path('/usr/libexec/lmp-log')['serve']
rx, tx = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
rx.setsockopt(socket.SOL_SOCKET, socket.SO_PASSCRED, 1)
worker = multiprocessing.Process(target=serve, args=(rx, str(root)), daemon=True)
worker.start()


def send(uid):
    os.setuid(uid)
    tx.send(b'WARN test rotation')


def exercise():
    users = [0, pwd.getpwnam('nobody').pw_uid]
    jobs = [multiprocessing.Process(target=send, args=(uid,)) for uid in users]
    for job in jobs:
        job.start()
    for job in jobs:
        job.join()
        assert job.exitcode == 0
    for uid in users:
        path = root / 'users' / (pwd.getpwuid(uid).pw_name + '.log')
        for _ in range(100):
            if path.exists() and f'uid={uid} ' in path.read_text():
                break
            time.sleep(0.02)
        assert f'uid={uid} ' in path.read_text()
        assert path.stat().st_uid == 0 and path.stat().st_mode & 0o777 == 0o600
    assert (root / 'main.log').is_file()


try:
    exercise()
    subprocess.run(['logrotate', '-s', '/tmp/lmp-rotate.state', '-f', '/etc/logrotate.d/lmp'], check=True)
    assert (root / 'main.log.1').exists()
    exercise()
    victim = root / "sentinel"
    victim.write_text("untouched")
    path = root / "users/root.log"
    path.unlink()
    path.symlink_to(victim)
    tx.send(b"WARN symlink")
    tx.send(b"WARN barrier")
    for _ in range(100):
        if "barrier" in (root / "main.log").read_text():
            break
        time.sleep(0.02)
    assert "barrier" in (root / "main.log").read_text() and victim.read_text() == "untouched"
    path.unlink()
    print("PASS concurrent credentials, permissions, rotation, reopen and symlink refusal")
finally:
    worker.terminate()
    worker.join()
