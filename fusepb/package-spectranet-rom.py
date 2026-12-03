"""Stage the Spectranet resources used by the macOS executable."""
import sys
from pathlib import Path

configuration, rom_path, output_path = sys.argv[1:]
base = Path(rom_path)
resources = Path(output_path)
resources.mkdir(parents=True, exist_ok=True)
rom = bytearray(base.read_bytes())

if configuration == "Development":
    fixture = base.parent / "vault-development"
    settings = (fixture / "spectranext-settings.bin").read_bytes()
    vault = (fixture / "vault.bin").read_bytes()
    signature = (fixture / "spxvault.sig").read_bytes()
    if (len(rom) != 32 * 4096 or rom[14*4096:14*4096+2] != b"\xaa\xd9"
            or settings[:2] != b"\xaa\xd9" or len(settings) > 4096
            or vault[:2] != b"\xaa\xda" or len(vault) != 4096 or len(signature) != 64):
        raise SystemExit("Invalid Development vault ROM inputs")
    previous = rom[16*4096:17*4096]
    if previous != b"\xff" * 4096 and previous != vault:
        raise SystemExit("Spectranet bank 16 already contains a different module")
    rom[14*4096:15*4096] = settings.ljust(4096, b"\xff")
    rom[16*4096:17*4096] = vault
    (resources / "spxvault.sig").write_bytes(signature)

(resources / "spectranet.rom").write_bytes(rom)
