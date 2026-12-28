"""Select the same executable as the launcher's SDK (PATH, then installed ESP tools)."""
from pathlib import Path
import sys
ROOT = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(ROOT / "papp-sdk/tools"))
from papp_build import find_tool

if __name__ == "__main__":
    print(find_tool("riscv32-esp-elf-" + sys.argv[1]))
