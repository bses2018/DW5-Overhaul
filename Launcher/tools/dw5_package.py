"""What somebody else made, as a folder or a zip: a list of files whose names are safe to use, or a refusal. Nothing is written here."""
import os
import re
import struct
import zipfile

import dw5_common as c

HD_NAME = re.compile(r'([0-9a-f]{8})_([1-9][0-9]{0,3})x([1-9][0-9]{0,3})\.dds')
MAX_FILE, MAX_FILES = 96 << 20, 40000
RESERVED = re.compile(r'(con|prn|aux|nul|com[0-9]|lpt[0-9])(\..*)?', re.I)


def bad_path(name):
    """Whether a name inside an archive could lead anywhere but into the folder it is unpacked to."""
    if not name or name.startswith('/') or '\\' in name or ':' in name or any(ord(x) < 32 for x in name) or re.search(r'[<>"|?*]', name):
        return True
    return any(p in ('', '.', '..') or p != p.rstrip(' .') or RESERVED.fullmatch(p) for p in name.rstrip('/').split('/'))


class Package:
    """files: name with / -> size. read(name) gives the bytes. A single folder around everything is left out of the names."""

    def __init__(self, path):
        self.path, self.zip, self.files, self._real = path, None, {}, {}
        if os.path.isdir(path):
            for base, dirs, files in os.walk(path):
                dirs[:] = [d for d in dirs if not os.path.islink(os.path.join(base, d)) and not os.path.isjunction(os.path.join(base, d))]
                for f in files:
                    p = os.path.join(base, f)
                    if not os.path.islink(p):
                        self._add(os.path.relpath(p, path).replace(os.sep, '/'), os.path.getsize(p), p)
        elif os.path.isfile(path):
            try:
                self.zip = zipfile.ZipFile(path)
                infos = self.zip.infolist()
            except (zipfile.BadZipFile, NotImplementedError, ValueError, struct.error) as e:
                raise c.UserError('This is not a zip file, or it is damaged. Unpack other archives (7z, rar) first and choose the folder.') from e
            seen = set()
            for i in infos:
                if bad_path(i.orig_filename) or bad_path(i.filename):
                    raise c.UserError('This zip is refused: the name "%s" in it could lead outside its folder.' % i.orig_filename[:80].encode('ascii', 'replace').decode())
                if i.flag_bits & 1:
                    raise c.UserError('This zip is locked with a password.')
                if (i.external_attr >> 16) & 0o170000 == 0o120000:
                    raise c.UserError('This zip is refused: "%s" in it is a link to another place.' % i.filename[:80])
                if i.filename.lower() in seen:
                    raise c.UserError('This zip is refused: "%s" is in it twice.' % i.filename[:80])
                seen.add(i.filename.lower())
                if not i.is_dir():
                    self._add(i.filename, i.file_size, i)
        else:
            raise c.UserError('There is no such file or folder.')
        tops = {n.split('/')[0] for n in self.files}
        if len(tops) == 1 and all('/' in n for n in self.files) and tops & {'hd', 'entries'} == set() and 'hd_empires' not in {t.lower() for t in tops}:
            k = len(next(iter(tops))) + 1
            self.files = {n[k:]: s for n, s in self.files.items()}
            self._real = {n[k:]: r for n, r in self._real.items()}

    def _add(self, name, size, real):
        if len(self.files) >= MAX_FILES:
            raise c.UserError('There are more than %d files in it; this is not made for the game.' % MAX_FILES)
        self.files[name], self._real[name] = size, real

    def real_file(self, name):
        """The file on the disk, for a folder."""
        return None if self.zip else self._real[name]

    def read(self, name, limit=MAX_FILE):
        size = self.files[name]
        if size > limit:
            raise c.UserError('"%s" is too large (%s).' % (name, c.size_text(size)))
        try:
            with (self.zip.open(self._real[name]) if self.zip else open(self._real[name], 'rb')) as h:
                d = h.read(size + 1)
        except (zipfile.BadZipFile, NotImplementedError, EOFError, RuntimeError) as e:
            raise c.UserError('"%s" cannot be unpacked: the zip is damaged.' % name) from e
        except Exception as e:
            if type(e).__module__ in ('zlib', 'lzma', '_lzma'):
                raise c.UserError('"%s" cannot be unpacked: the zip is damaged.' % name) from e
            raise
        if len(d) != size:
            raise c.UserError('"%s" has another size than the zip says.' % name)
        return d

    def head(self, name, n):
        try:
            with (self.zip.open(self._real[name]) if self.zip else open(self._real[name], 'rb')) as h:
                return h.read(n)
        except (OSError, zipfile.BadZipFile, NotImplementedError, EOFError, RuntimeError, ValueError):
            return b''
        except Exception:       # zlib.error and the like
            return b''

    def close(self):
        if self.zip:
            self.zip.close()


def dds_problem(name, head, size, empires=False):
    """None when this is a picture that the DLL reads (hd_textures.cpp): DXT1 or DXT5, up to 8192, all its levels there.
    Empires (dw5_hd.cpp) reads the same, but only whole blocks."""
    m = HD_NAME.fullmatch(name.lower())
    if not m:
        return 'the name is not <8 hex digits>_<width>x<height>.dds'
    if int(m[2]) > 4096 or int(m[3]) > 4096:
        return 'the size in the name is over 4096'
    if len(head) < 128 or head[:4] != b'DDS ' or struct.unpack_from('<I', head, 4)[0] != 124:
        return 'it is not a DDS picture'
    block = {b'DXT1': 8, b'DXT5': 16}.get(head[84:88])
    if not block:
        return 'it is neither DXT1 (BC1) nor DXT5 (BC3)'
    h, w = struct.unpack_from('<2I', head, 12)
    levels = min(max(struct.unpack_from('<I', head, 28)[0], 1), 14)
    if not 1 <= w <= 8192 or not 1 <= h <= 8192:
        return 'its size is not between 1 and 8192'
    if empires and (w % 4 or h % 4):
        return 'its size is not a multiple of 4'
    need = 128
    for k in range(levels):
        need += max(1, ((w >> k) + 3) // 4) * max(1, ((h >> k) + 3) // 4) * block
    if size < need:
        return 'it is cut off'
    return None


def manifest(package, name):
    """The small description file of a pack or mod: texts only, cut to what the launcher can show."""
    import json
    if name not in package.files:
        return {}
    try:
        d = json.loads(package.read(name, 1 << 20).decode('utf-8-sig'))
    except (ValueError, RecursionError) as e:
        raise c.UserError('%s cannot be read: %s' % (name, str(e)[:120])) from e
    if not isinstance(d, dict):
        raise c.UserError('%s has no { } around it.' % name)
    out = {}
    for k in ('format', 'game', 'name', 'version', 'author', 'description', 'scale'):
        v = d.get(k)
        if isinstance(v, (str, int, float)) and not isinstance(v, bool):
            out[k] = ' '.join(str(v).split())[:400]
    return out
