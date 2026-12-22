#!/usr/bin/env python3
"""SFS2 이미지 도구. 호스트(WSL/리눅스)에서 data.img 의 파일시스템을 다룬다. 구조는 커널의 fs.c 와 같다.

  python3 sfs.py IMAGE init                    새로 포맷 (모든 파일 삭제, /bin /home /tmp /etc 생성)
  python3 sfs.py IMAGE ls [PATH]               디렉터리 트리 출력
  python3 sfs.py IMAGE add FILE DEST [--mode 755]   호스트 파일을 이미지의 DEST 경로에 넣기 (상위 디렉터리 자동 생성)
  python3 sfs.py IMAGE mkdir PATH              디렉터리 만들기 (mkdir -p 처럼)
  python3 sfs.py IMAGE get PATH [OUT]          이미지의 파일 꺼내기 (OUT 없으면 화면에 출력)
  python3 sfs.py IMAGE rm PATH                 파일 또는 빈 디렉터리 삭제
  python3 sfs.py IMAGE convert                 예전 SFS1(평평한 형식) 이미지를 SFS2 로 변환

이미지가 완전히 비어 있으면(add/mkdir 시) 자동으로 포맷한다.
"""
import struct, sys, os, time, datetime

SECTOR = 512
MAGIC, MAGIC_OLD = 0x32534653, 0x31534653           # "SFS2", "SFS1"
INODES, INODE_SIZE, INODE_SECTORS = 256, 64, 32
DIRECT, DIRENT = 16, 32
S_DIR, S_REG = 0x4000, 0x8000
MAX_SECTORS, MAX_FILE, NAME_MAX = 65535, DIRECT * SECTOR, 29


def die(msg):
    raise SystemExit(f"sfs.py: {msg}")


class SFS:
    def __init__(self, path):
        self.path = path
        self.d = bytearray(open(path, 'rb').read())

    def save(self):
        open(self.path, 'wb').write(self.d)

    # ---------------- 레이아웃 ----------------
    def load(self):
        magic = struct.unpack_from('<I', self.d, 0)[0]
        if magic == MAGIC_OLD:
            die("예전 SFS1 형식입니다. 'convert' 로 변환하세요.")
        if magic != MAGIC:
            die("파일시스템이 없습니다(포맷 안 됨). 'init' 으로 만드세요.")
        (_, self.total, self.bstart, self.bsec, self.istart, _, self.dstart, _) = \
            struct.unpack_from('<8I', self.d, 0)
        self.bm = bytearray(self.d[self.bstart * SECTOR:(self.bstart + self.bsec) * SECTOR])
        self.it = bytearray(self.d[self.istart * SECTOR:(self.istart + INODE_SECTORS) * SECTOR])

    def format(self):
        total = min(len(self.d) // SECTOR, MAX_SECTORS)
        if total < 128:
            die("이미지가 너무 작습니다 (최소 128섹터).")
        self.total = total
        self.bsec = (total + SECTOR * 8 - 1) // (SECTOR * 8)
        self.bstart, self.istart = 1, 1 + self.bsec
        self.dstart = self.istart + INODE_SECTORS
        self.bm = bytearray(self.bsec * SECTOR)
        self.it = bytearray(INODE_SECTORS * SECTOR)
        for b in range(self.dstart):
            self._bit(b, 1)
        for b in range(total, self.bsec * SECTOR * 8):
            self._bit(b, 1)
        struct.pack_into('<8I', self.d, 0, MAGIC, total, self.bstart, self.bsec,
                         self.istart, INODE_SECTORS, self.dstart, INODES)
        root = self._alloc_block()
        self._put(1, dict(mode=S_DIR | 0o755, nlink=2, size=2 * DIRENT, blocks=[root]))
        self._write_block(root, self._pack_ents([(1, '.'), (1, '..')]))
        for name in ('bin', 'home', 'tmp', 'etc'):
            self.mkdir('/' + name)
        self.flush()

    def flush(self):
        self.d[self.bstart * SECTOR:(self.bstart + self.bsec) * SECTOR] = self.bm
        self.d[self.istart * SECTOR:(self.istart + INODE_SECTORS) * SECTOR] = self.it

    # ---------------- 비트맵/블록 ----------------
    def _get(self, b): return (self.bm[b >> 3] >> (b & 7)) & 1

    def _bit(self, b, v):
        if v:
            self.bm[b >> 3] |= 1 << (b & 7)
        else:
            self.bm[b >> 3] &= ~(1 << (b & 7)) & 0xFF

    def free_blocks(self):
        return sum(1 for b in range(self.dstart, self.total) if not self._get(b))

    def _alloc_block(self):
        for b in range(self.dstart, self.total):
            if not self._get(b):
                self._bit(b, 1)
                return b
        die("디스크 공간 부족")

    def _write_block(self, b, data):
        self.d[b * SECTOR:(b + 1) * SECTOR] = data.ljust(SECTOR, b'\0')

    def _read_block(self, b):
        return bytes(self.d[b * SECTOR:(b + 1) * SECTOR])

    # ---------------- inode ----------------
    def _get_ino(self, n):
        raw = self.it[n * INODE_SIZE:(n + 1) * INODE_SIZE]
        mode, nlink, uid, gid, size, mtime = struct.unpack_from('<HHHHII', raw, 0)
        blocks = list(struct.unpack_from('<16H', raw, 16))
        return dict(mode=mode, nlink=nlink, uid=uid, gid=gid, size=size, mtime=mtime, blocks=blocks)

    def _put(self, n, i):
        i.setdefault('uid', 0); i.setdefault('gid', 0); i.setdefault('mtime', int(time.time()))   # 새로 만들거나 바뀐 inode 는 지금 시각
        blocks = (i['blocks'] + [0] * DIRECT)[:DIRECT]
        raw = struct.pack('<HHHHII16H16s', i['mode'], i['nlink'], i['uid'], i['gid'],
                          i['size'], i['mtime'], *blocks, b'\0' * 16)
        assert len(raw) == INODE_SIZE
        self.it[n * INODE_SIZE:(n + 1) * INODE_SIZE] = raw

    def _alloc_ino(self):
        for n in range(2, INODES):
            if struct.unpack_from('<H', self.it, n * INODE_SIZE)[0] == 0:
                return n
        die("파일/디렉터리가 너무 많습니다 (inode 부족)")

    def _nblocks(self, size): return (size + SECTOR - 1) // SECTOR

    # ---------------- 디렉터리 ----------------
    @staticmethod
    def _pack_ents(items):
        return b''.join(struct.pack('<H30s', ino, name.encode()) for ino, name in items)

    def _dir_ents(self, d):
        """[(블록, 오프셋, ino, 이름)]"""
        i = self._get_ino(d)
        out = []
        for k in range(self._nblocks(i['size'])):
            blk = self._read_block(i['blocks'][k])
            n = min(SECTOR, i['size'] - k * SECTOR) // DIRENT
            for j in range(n):
                ino, name = struct.unpack_from('<H30s', blk, j * DIRENT)
                out.append((i['blocks'][k], j * DIRENT, ino, name.split(b'\0')[0].decode()))
        return out

    def lookup(self, d, name):
        for _, _, ino, nm in self._dir_ents(d):
            if ino and nm == name:
                return ino
        return 0

    def _dir_add(self, d, name, ino):
        for blk, off, e_ino, _ in self._dir_ents(d):
            if not e_ino:
                self.d[blk * SECTOR + off:blk * SECTOR + off + DIRENT] = struct.pack('<H30s', ino, name.encode())
                return
        i = self._get_ino(d)
        off = i['size'] % SECTOR
        if off == 0:
            nb = i['size'] // SECTOR
            if nb >= DIRECT:
                die("디렉터리가 가득 찼습니다")
            b = self._alloc_block()
            i['blocks'][nb] = b
            self._write_block(b, struct.pack('<H30s', ino, name.encode()))
        else:
            b = i['blocks'][i['size'] // SECTOR]
            self.d[b * SECTOR + off:b * SECTOR + off + DIRENT] = struct.pack('<H30s', ino, name.encode())
        i['size'] += DIRENT
        self._put(d, i)

    def _dir_remove(self, d, name):
        for blk, off, ino, nm in self._dir_ents(d):
            if ino and nm == name:
                self.d[blk * SECTOR + off:blk * SECTOR + off + DIRENT] = b'\0' * DIRENT
                return
        die(f"항목 없음: {name}")

    # ---------------- 경로 ----------------
    @staticmethod
    def _parts(path):
        parts = [p for p in path.split('/') if p]
        for p in parts:
            if len(p.encode()) > NAME_MAX or p in ('.', '..') or any(ord(c) <= 32 or ord(c) >= 127 for c in p):
                die(f"잘못된 이름: {p!r}")
        return parts

    def resolve(self, path):
        cur = 1
        for p in self._parts(path):
            if not (self._get_ino(cur)['mode'] & 0xF000) == S_DIR:
                die(f"디렉터리가 아님: {path}")
            cur = self.lookup(cur, p)
            if not cur:
                die(f"없음: {path}")
        return cur

    def mkdir(self, path):
        cur = 1
        for p in self._parts(path):
            nxt = self.lookup(cur, p)
            if not nxt:
                nxt = self._alloc_ino()
                b = self._alloc_block()
                self._put(nxt, dict(mode=S_DIR | 0o755, nlink=2, size=2 * DIRENT, blocks=[b]))
                self._write_block(b, self._pack_ents([(nxt, '.'), (cur, '..')]))
                self._dir_add(cur, p, nxt)
                par = self._get_ino(cur)
                par['nlink'] += 1
                self._put(cur, par)
            elif (self._get_ino(nxt)['mode'] & 0xF000) != S_DIR:
                die(f"파일이 이미 있습니다: {p}")
            cur = nxt
        return cur

    # ---------------- 파일 ----------------
    def add(self, path, data, mode=0o644):
        parts = self._parts(path)
        if not parts:
            die("파일 이름이 필요합니다")
        if len(data) > MAX_FILE:
            die(f"{path}: 파일이 너무 큽니다 ({len(data)} > {MAX_FILE} 바이트)")
        parent = self.mkdir('/'.join(parts[:-1])) if len(parts) > 1 else 1
        name = parts[-1]
        ino = self.lookup(parent, name)
        need = self._nblocks(len(data))
        old = []
        if ino:
            i = self._get_ino(ino)
            if (i['mode'] & 0xF000) == S_DIR:
                die(f"디렉터리입니다: {path}")
            old = i['blocks'][:self._nblocks(i['size'])]
        if self.free_blocks() + len(old) < need:
            die("디스크 공간 부족")
        for b in old:
            self._bit(b, 0)
        blocks = [self._alloc_block() for _ in range(need)]
        for k, b in enumerate(blocks):
            self._write_block(b, data[k * SECTOR:(k + 1) * SECTOR])
        created = not ino
        if created:
            ino = self._alloc_ino()
        self._put(ino, dict(mode=S_REG | mode, nlink=1, size=len(data), blocks=blocks))
        if created:
            self._dir_add(parent, name, ino)

    def read(self, path):
        i = self._get_ino(self.resolve(path))
        if (i['mode'] & 0xF000) == S_DIR:
            die(f"디렉터리입니다: {path}")
        out = b''.join(self._read_block(b) for b in i['blocks'][:self._nblocks(i['size'])])
        return out[:i['size']]

    def remove(self, path):
        parts = self._parts(path)
        if not parts:
            die("루트는 지울 수 없습니다")
        parent = self.resolve('/'.join(parts[:-1])) if len(parts) > 1 else 1
        ino = self.lookup(parent, parts[-1])
        if not ino:
            die(f"없음: {path}")
        i = self._get_ino(ino)
        if (i['mode'] & 0xF000) == S_DIR:
            if any(nm not in ('.', '..') and e for _, _, e, nm in self._dir_ents(ino)):
                die(f"디렉터리가 비어 있지 않습니다: {path}")
            p = self._get_ino(parent)
            p['nlink'] -= 1
            self._put(parent, p)
        for b in i['blocks'][:self._nblocks(i['size'])]:
            self._bit(b, 0)
        self._dir_remove(parent, parts[-1])
        self._put(ino, dict(mode=0, nlink=0, size=0, blocks=[0] * DIRECT))

    def walk(self, ino=1, path='/', depth=0):
        for _, _, e, nm in sorted(self._dir_ents(ino), key=lambda x: x[3]):
            if not e or nm in ('.', '..'):
                continue
            i = self._get_ino(e)
            isdir = (i['mode'] & 0xF000) == S_DIR
            full = path + nm + ('/' if isdir else '')
            yield ('d' if isdir else '-'), i['mode'] & 0o777, i['size'], i['mtime'], full
            if isdir:
                yield from self.walk(e, full, depth + 1)

    # ---------------- SFS1 -> SFS2 변환 ----------------
    def convert(self):
        old = bytes(self.d)
        magic, total, bstart, bsec, istart, dstart = struct.unpack_from('<6I', old, 0)
        if magic != MAGIC_OLD:
            die("SFS1 이미지가 아닙니다.")
        files = []
        for n in range(64):
            raw = old[istart * SECTOR + n * 64: istart * SECTOR + (n + 1) * 64]
            name = raw[:28].split(b'\0')[0].decode(errors='replace')
            if not name:
                continue
            size = struct.unpack_from('<I', raw, 28)[0]
            blocks = struct.unpack_from('<16H', raw, 32)
            data = b''.join(old[b * SECTOR:(b + 1) * SECTOR] for b in blocks[:(size + SECTOR - 1) // SECTOR])[:size]
            files.append((name, data))
        self.d[:] = bytearray(len(old))
        self.format()
        for name, data in files:
            prog = data[:4] == b'UPRG'                    # 실행 파일이면 /bin 으로
            self.add(('/bin/' if prog else '/home/') + name, data, 0o755 if prog else 0o644)
        self.flush()
        return files


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        sys.exit(1)
    img, cmd, rest = args[0], args[1], args[2:]
    fs = SFS(img)
    blank = not any(fs.d[:SECTOR])
    writes = cmd in ('init', 'add', 'mkdir', 'rm', 'convert')

    if cmd == 'init':
        fs.format()
    elif cmd == 'convert':
        files = fs.convert()
        print(f"{len(files)}개 파일 변환: 실행 파일은 /bin, 나머지는 /home 으로 옮겼습니다.")
    elif cmd in ('ls', 'add', 'mkdir', 'rm', 'get'):
        if cmd in ('add', 'mkdir') and struct.unpack_from('<I', fs.d, 0)[0] == MAGIC_OLD:
            files = fs.convert()                       # make install 이 예전 디스크를 만나면 자동으로 변환
            print(f"예전 SFS1 디스크를 SFS2 로 변환했습니다 ({len(files)}개 파일: 실행 파일은 /bin, 나머지는 /home)")
        if blank and cmd in ('add', 'mkdir'):
            fs.format()
        else:
            fs.load()
        if cmd == 'add':
            mode = 0o755 if '/bin/' in rest[1] else 0o644
            if '--mode' in rest:
                k = rest.index('--mode')
                mode = int(rest[k + 1], 8)
                del rest[k:k + 2]
            fs.add(rest[1], open(rest[0], 'rb').read(), mode)
        elif cmd == 'mkdir':
            fs.mkdir(rest[0])
        elif cmd == 'rm':
            fs.remove(rest[0])
        elif cmd == 'get':
            data = fs.read(rest[0])
            if len(rest) > 1:
                open(rest[1], 'wb').write(data)
            else:
                sys.stdout.buffer.write(data)
        else:
            start = fs.resolve(rest[0]) if rest else 1
            n = 0
            for kind, mode, size, mtime, full in fs.walk(start, (rest[0].rstrip('/') + '/') if rest else '/'):
                when = datetime.datetime.fromtimestamp(mtime, datetime.timezone.utc).strftime('%Y-%m-%d %H:%M') if mtime else '-' + ' ' * 15
                print(f"  {kind}{mode:03o} {size:>6}  {when}  {full}")
                n += 1
            print(f"{n} entries, {fs.free_blocks() // 2} KB free")
    else:
        print(__doc__)
        sys.exit(1)
    if writes:
        fs.flush()
        fs.save()


if __name__ == '__main__':
    main()
