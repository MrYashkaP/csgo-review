"""Check only local prerequisites; never attach to a process."""
import sys

def main():
    try:
        import struct
        from importlib.metadata import version
        if sys.version_info[:2] != (3, 12) or struct.calcsize('P') != 8:
            raise RuntimeError('Expected the bundled 64-bit Python 3.12 runtime')
        import pefile
        import capstone
        if version('pefile') != '2024.8.26' or version('capstone') != '5.0.7':
            raise RuntimeError('Dependency versions do not match the package')
        decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        if next(decoder.disasm(b'\x90', 0)).mnemonic != 'nop':
            raise RuntimeError('Capstone native library test failed')
        print('Local Python and loader dependencies are ready.')
        return 0
    except Exception as error:
        print('Prerequisite check: ' + str(error))
        return 1

if __name__ == '__main__':
    raise SystemExit(main())
