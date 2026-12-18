#!/usr/bin/env python3
"""SFS1 이미지 도구. 호스트(WSL/리눅스)에서 data.img 의 파일시스템에 파일을 넣고 꺼낸다.
구조는 커널의 fs.c 와 같다.

  python3 sfs.py IMAGE init            새로 포맷 (모든 파일 삭제)
  python3 sfs.py IMAGE add FILE [NAME] 파일 추가/덮어쓰기 (이미지가 완전히 비어 있으면 자동 포맷)
  python3 sfs.py IMAGE ls              목록
  python3 sfs.py IMAGE get NAME [OUT]  파일 꺼내기 (OUT 없으면 화면에 출력)
  python3 sfs.py IMAGE rm NAME         삭제
"""
import struct, sys, os

SECTOR, MAGIC = 512, 0x31534653
INODE_SECTORS, INODE_SIZE, INODES, DIRECT, NAME_LEN = 8, 64, 64, 16, 28
MAX_SECTORS, MAX_FILE = 65535, 16 * 512


class SFS:
    def __init__(self, path):
        self.path = path
        self.d = bytearray(open(path, 'rb').read())
        self.total = min(len(self.d) // SECTOR, MAX_SECTORS)

    def save(self):
        open(self.path, 'wb').write(self.d)

    # --- 레이아웃 ---
    def load(self):
        magic, total, bstart, bsec, istart, dstart = struct.unpack_from('<6I', self.d, 0)
        if magic != MAGIC:
            raise SystemExit("파일시스템 없음 (포맷 안 됨). 'init' 또는 'add' 로 만드세요.")
        self.total, self.bstart, self.bsec, self.istart, self.dstart = total, bstart, bsec, istart, dstart

    def format(self):
        total = self.total
        if total < 64:
            raise SystemExit("이미지가 너무 작습니다 (최소 64섹터).")
        bsec = (total + SECTOR * 8 - 1) // (SECTOR * 8)
        self.bstart, self.bsec = 1, bsec
        self.istart = 1 + bsec
        self.dstart = self.istart + INODE_SECTORS
        self.d[0:SECTOR] = b'\0' * SECTOR
        struct.pack_into('<6I', self.d, 0, MAGIC, total, self.bstart, bsec, self.istart, self.dstart)
        self.bitmap = bytearray(bsec * SECTOR)
        for b in range(self.dstart):
            self._set(b, 1)
        for b in range(total, bsec * SECTOR * 8):
            self._set(b, 1)
        self.inodes = [(b'', 0, [0] * DIRECT)] * INODES
        self.flush()

    def read_meta(self):
        self.load()
        self.bitmap = bytearray(self.d[self.bstart * SECTOR:(self.bstart + self.bsec) * SECTOR])
        self.inodes = []
        base = self.istart * SECTOR
        for i in range(INODES):
            raw = self.d[base + i * INODE_SIZE: base + (i + 1) * INODE_SIZE]
            name = raw[:NAME_LEN].split(b'\0')[0]
            size = struct.unpack_from('<I', raw, NAME_LEN)[0]
            blocks = list(struct.unpack_from('<16H', raw, NAME_LEN + 4))
            self.inodes.append((name, size, blocks))

    def flush(self):
        self.d[self.bstart * SECTOR:(self.bstart + self.bsec) * SECTOR] = self.bitmap
        base = self.istart * SECTOR
        for i, (name, size, blocks) in enumerate(self.inodes):
            raw = name.ljust(NAME_LEN, b'\0') + struct.pack('<I16H', size, *blocks)
            assert len(raw) == INODE_SIZE
            self.d[base + i * INODE_SIZE: base + (i + 1) * INODE_SIZE] = raw

    # --- 비트맵 ---
    def _get(self, b): return (self.bitmap[b >> 3] >> (b & 7)) & 1
    def _set(self, b, v):
        if v: self.bitmap[b >> 3] |= 1 << (b & 7)
        else: self.bitmap[b >> 3] &= ~(1 << (b & 7)) & 0xFF

    def free_blocks(self):
        return sum(1 for b in range(self.dstart, self.total) if not self._get(b))

    # --- 파일 연산 ---
    def find(self, name):
        for i, (n, _, _) in enumerate(self.inodes):
            if n and n == name:
                return i
        return -1

    def add(self, name, data):
        nm = name.encode()
        if not (1 <= len(nm) <= 27) or any(c <= 32 or c >= 127 or c == 47 for c in nm):
            raise SystemExit(f"잘못된 파일 이름: {name!r}")
        if len(data) > MAX_FILE:
            raise SystemExit(f"{name}: 파일이 너무 큽니다 ({len(data)} > {MAX_FILE} 바이트)")
        idx = self.find(nm)
        need = (len(data) + SECTOR - 1) // SECTOR
        old = 0
        if idx >= 0:
            old = (self.inodes[idx][1] + SECTOR - 1) // SECTOR
        else:
            idx = next((i for i, (n, _, _) in enumerate(self.inodes) if not n), -1)
            if idx < 0:
                raise SystemExit("파일이 너무 많습니다 (최대 64개)")
        if self.free_blocks() + old < need:
            raise SystemExit("디스크 공간 부족")
        for b in self.inodes[idx][2][:old]:
            self._set(b, 0)
        nb = []
        for b in range(self.dstart, self.total):
            if len(nb) == need:
                break
            if not self._get(b):
                self._set(b, 1)
                nb.append(b)
        for i, b in enumerate(nb):
            chunk = data[i * SECTOR:(i + 1) * SECTOR].ljust(SECTOR, b'\0')
            self.d[b * SECTOR:(b + 1) * SECTOR] = chunk
        self.inodes[idx] = (nm, len(data), nb + [0] * (DIRECT - len(nb)))
        self.flush()

    def read(self, name):
        i = self.find(name.encode())
        if i < 0:
            raise SystemExit(f"파일 없음: {name}")
        _, size, blocks = self.inodes[i]
        out = b''.join(bytes(self.d[b * SECTOR:(b + 1) * SECTOR]) for b in blocks[:(size + SECTOR - 1) // SECTOR])
        return out[:size]

    def remove(self, name):
        i = self.find(name.encode())
        if i < 0:
            raise SystemExit(f"파일 없음: {name}")
        _, size, blocks = self.inodes[i]
        for b in blocks[:(size + SECTOR - 1) // SECTOR]:
            self._set(b, 0)
        self.inodes[i] = (b'', 0, [0] * DIRECT)
        self.flush()


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(1)
    img, cmd, args = sys.argv[1], sys.argv[2], sys.argv[3:]
    fs = SFS(img)
    blank = not any(fs.d[:SECTOR])

    if cmd == 'init':
        fs.format()
    elif cmd in ('add', 'rm', 'ls', 'get'):
        if blank and cmd == 'add':
            fs.format()                        # 새 이미지는 자동 포맷
        else:
            fs.read_meta()
        if cmd == 'add':
            path = args[0]
            fs.add(args[1] if len(args) > 1 else os.path.basename(path), open(path, 'rb').read())
        elif cmd == 'rm':
            fs.remove(args[0])
        elif cmd == 'get':
            data = fs.read(args[0])
            if len(args) > 1:
                open(args[1], 'wb').write(data)
            else:
                sys.stdout.buffer.write(data)
        else:
            for n, size, _ in fs.inodes:
                if n:
                    print(f"  {n.decode():<28}{size:>6}")
            print(f"{sum(1 for n, _, _ in fs.inodes if n)} file(s), {fs.free_blocks() // 2} KB free")
    else:
        print(__doc__)
        sys.exit(1)
    if cmd in ('init', 'add', 'rm'):
        fs.save()


if __name__ == '__main__':
    main()
