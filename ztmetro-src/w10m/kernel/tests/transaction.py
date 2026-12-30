"""transaction.py NAME LESS: a transaction in the registry's journal (kernel/src/registry.cpp) that makes the key
HKLM\\SOFTWARE\\Journal\\NAME, without its last LESS bytes, for printf."""
import struct
import sys

path = ("\\REGISTRY\\MACHINE\\SOFTWARE\\Journal\\" + sys.argv[1]).encode("utf-16le")
record = struct.pack("<3I", 1, 0, len(path)) + path + struct.pack("<2I", 0, 0)
whole = struct.pack("<5I", 10, len(record), 0, 0, 0) + record
print("".join("\\%03o" % b for b in whole[: len(whole) - int(sys.argv[2])]))
