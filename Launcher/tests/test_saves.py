"""Tests of dw5_saves.py. Reads the original game and the Xtreme Legends disc of this PC (names only); every save is a copy in a folder of
its own.     python tests\\test_saves.py PC_SAVE_TO_COPY     (one of the backups, never the save that is played)"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'tools'))
sys.dont_write_bytecode = True
os.environ['DW5_TEST_RUNNING'] = '0'
import dw5_common as c      # noqa: E402
import dw5_saves            # noqa: E402
XL = os.path.join(ROOT, 'Dynasty Warriors 5 - Xtreme Legends (USA).iso')
SAMPLE = sys.argv.pop(1)
read = lambda p: open(p, 'rb').read()


def us_save(pc, kos=None):
    """A US save with the PC save's own records, and one officer with more KOs."""
    sys.path.insert(0, dw5_saves.PIPELINE)
    os.environ.update(DW5_GAME=ROOT, DW5_XL_ISO=XL)
    import ps2save as s
    x = bytearray(s.XL_SIZE)
    for name in ('counts', 'officers', 'items', 'stages', 'musou', 'challenge', 'destiny'):
        for i in range(s.AT[name][4]):
            x[s.xl_at(name, i)] = pc[s.pc_at(name, i)]
    for i in range(s.RUNS_XL):
        x[s.AT['runs'][0] + 0x70 * i] = s.FREE_RUN
    if kos:
        struct.pack_into('<I', x, s.AT['officers'][0] + 0x54, kos)
    struct.pack_into('<I', x, 0, sum(x[4:]) & 0xFFFFFFFF)
    return bytes(x)


class Saves(unittest.TestCase):
    def setUp(self):
        self.room = tempfile.mkdtemp(prefix='saves_')
        self.pc = os.path.join(self.room, 'Savedata', 'save.dat')
        os.makedirs(os.path.dirname(self.pc))
        shutil.copyfile(SAMPLE, self.pc)
        self.old = read(self.pc)
        self.us = os.path.join(self.room, 'BASLUS-21299')
        with open(self.us, 'wb') as h:
            h.write(us_save(self.old, 98765))

    def tearDown(self):
        shutil.rmtree(self.room)

    def run_(self, what, *more):
        return dw5_saves.main([what, *more, '--pc', self.pc, '--game', ROOT, '--xl', XL])

    def test_preview_import_restore(self):
        r = self.run_('preview', self.us)
        self.assertEqual(read(self.pc), self.old)
        self.assertFalse(os.path.exists(dw5_saves.backups(self.pc)))
        self.assertTrue(any('98765' in t for _, t in r['changes']), r)
        i = self.run_('import', self.us, '--expect', r['expect'])
        self.assertEqual([b['why'] for b in i['backups']], ['import'])
        self.assertEqual(read(os.path.join(dw5_saves.backups(self.pc), i['kept'])), self.old)
        new = read(self.pc)
        self.assertEqual(len(new), len(self.old))
        self.assertNotEqual(new, self.old)
        again = self.run_('import', self.us)
        self.assertEqual((again['changes'], again['kept'], len(again['backups'])), ([], '', 1))
        b = self.run_('restore', i['kept'])
        self.assertEqual(read(self.pc), self.old)
        self.assertEqual(len(b['backups']), 2)
        self.assertEqual(read(os.path.join(dw5_saves.backups(self.pc), b['kept'])), new)

    def test_changed_since(self):
        r = self.run_('preview', self.us)
        with open(self.pc, 'r+b') as h:
            h.seek(0xEC + 0x54)
            h.write(b'\1')
        now = read(self.pc)
        with self.assertRaisesRegex(c.UserError, 'changed since'):
            self.run_('import', self.us, '--expect', r['expect'])
        self.assertEqual(read(self.pc), now)

    def test_bad_sources(self):
        for d in (b'', b'x' * 5000, b'Sony PS2 Memory Card Format ' + bytes(600), b'Sony PS2 Memory Card Format 1.2.0.0' + os.urandom(9000),
                  bytes((0x27, 0x84)) + bytes(3000)):
            p = os.path.join(self.room, 'bad')
            with open(p, 'wb') as h:
                h.write(d)
            with self.assertRaises(c.UserError):
                self.run_('import', p)
        with self.assertRaises(c.UserError):
            self.run_('import', os.path.join(self.room, 'none'))
        self.assertEqual(read(self.pc), self.old)
        self.assertFalse(os.path.exists(dw5_saves.backups(self.pc)))

    def test_running(self):
        os.environ['DW5_TEST_RUNNING'] = '1'
        try:
            with self.assertRaisesRegex(c.UserError, 'running'):
                self.run_('import', self.us)
        finally:
            os.environ['DW5_TEST_RUNNING'] = '0'
        self.assertEqual(read(self.pc), self.old)

    def test_restore_names(self):
        b = self.run_('backup')['kept']
        for n in ('../Savedata/save.dat', '..\\Savedata\\save.dat', 'x.dat', self.pc):
            with self.assertRaisesRegex(c.UserError, 'not one of the backups'):
                self.run_('restore', n)
        with open(os.path.join(dw5_saves.backups(self.pc), b), 'wb') as h:
            h.write(b'short')
        with self.assertRaisesRegex(c.UserError, 'damaged'):
            self.run_('restore', b)
        self.assertEqual(read(self.pc), self.old)

    def test_no_save_yet(self):
        os.remove(self.pc)
        self.assertFalse(self.run_('status')['exists'])
        with self.assertRaisesRegex(c.UserError, 'Start the game once'):
            self.run_('preview', self.us)

    def test_two_backups_in_a_second(self):
        self.assertEqual(len({self.run_('backup')['kept'] for _ in range(3)}), 3)


unittest.main()
