"""Check the two AMD64 object layouts used by MinGW static SDKs."""
import struct
import unittest

from static_support import externals, import_thunk, sections


def import_object(big):
    start = 56 if big else 20
    # Two sections, one RIP-relative relocation and one external symbol.
    data = start + 2 * 40
    symbols = data + 6 + 10
    if big:
        header = struct.pack('<HHHHL16s16xLLL', 0, 0xffff, 2, 0x8664, 0,
                             bytes.fromhex('c7a1bad1eebaa94baf20faf66aa4dcb8'), 2, symbols, 1)
    else:
        header = struct.pack('<HHLLLHH', 0x8664, 2, 0, symbols, 1, 0, 0)
    text = struct.pack('<8sLLLLLLHHL', b'.text', 0, 0, 6, data, data + 6, 0, 1, 0, 0x20000000)
    slot = struct.pack('<8s32x', b'.idata$5')
    relocation = struct.pack('<LLH', 2, 0, 4)
    symbol = struct.pack('<8sLlHBB' if big else '<8sLhHBB', b'__imp_f', 0, 2, 0, 2, 0)
    return header + text + slot + b'\xff\x25\0\0\0\0' + relocation + symbol + struct.pack('<L', 4)


class StaticCoffTest(unittest.TestCase):
    def test_object_layouts(self):
        for big in (False, True):
            with self.subTest(big=big):
                body = import_object(big)
                self.assertEqual([name for name, _ in sections(body)], ['.text', '.idata$5'])
                self.assertEqual(externals(body), [('__imp_f', 2, 0)])
                self.assertEqual(import_thunk(body)['kind'], 'function')
                with self.assertRaises(RuntimeError):
                    sections(body[:-5])

    def test_reject_short_import_and_unknown_class(self):
        for body in (b'\0\0\xff\xff' + bytes(16), b'\0\0\xff\xff\x02\0' + bytes(70)):
            with self.assertRaisesRegex(RuntimeError, 'Short import'):
                sections(body)


if __name__ == '__main__':
    unittest.main()
