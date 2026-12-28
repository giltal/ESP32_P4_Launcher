# Game Data Recipes

Recipe is a standalone native PAPP2 tool for preparing game data on P4 Launcher.
It includes recipes for the supported game and emulator apps, explains which
files are required, and handles the formats described by each recipe: ZIP,
ISO9660, CUE/BIN, DOS floppy images, and direct downloads where a recipe has a
public source. It creates the destination folders and extracts or copies only
the files named by the selected recipe.

Open **Game Data Recipes** from Tools and select a game. If the original files
are already on the SD card, copy them to the incoming folder shown by the app.
Otherwise follow the recipe's instructions to prepare the files on a computer.
When the launcher exposes a USB CD-ROM filesystem at `/usb0`, Red Alert can read
MIX files directly from the inserted disc and copy them to their SD destinations.
The two base-game CDs are distinguished by their known `MAIN.MIX` sizes. The
Counterstrike and Aftermath actions copy their direct `MAIN.MIX` files; their
other expansion MIX files are inside RTPatch data and are obtained through the
existing patch/download recipe, not extracted from the RTP file by this feature.
An action appears only when the mounted disc contains a matching file.
Recipes with direct HTTPS sources add each URL and its exact SD destination to
the Internet Archive app's persistent download queue. The queue can continue
while browsing and resumes after the app or device restarts. After queued disc
archives finish, reopen the recipe and select the downloaded archive from its
incoming list to extract the game data. Directly downloadable MIX files are
written to their recipe destinations. The tool does not run host-only
conversion utilities such as `wartool`; it explains when those steps must be
done on a computer.

Game apps can open a specific recipe through the P4 Launcher PAPP2 handoff API:

```c
int result = papp_ui_open_app("tool.recipe", "recipe:redalert");
if (result == PAPP_E_NOT_FOUND)
    papp_ui_open_store("tool.recipe");
```

Replace `redalert` with the recipe's app ID. Recipe also has its own paged
selector for users who launch it directly from Tools. For compatibility with
existing callers, a full `/sd/roms/.../*.json` recipe path can still be passed
as the app argument.

When a built-in recipe is selected, it is saved to
`/sd/roms/pax/<app-id>.json`; extracted game files go to the recipe's declared
targets under `/sd/roms/`. The recipe catalog and app source are in this folder.
Build with `python3 community/recipe/build.py`; it uses the P4 Launcher's pinned
PAPP2 SDK and LVGL.

### Descent II registered CD (SOW)

In **Tools → Recipe Installer → Descent II**, select **Copy retail Descent II
archive from CD/DVD** to stage the original disc’s `D2DATA/DESCENT2.SOW` on
the SD card. Then select **descent2.sow**. If the archive is already staged,
open it directly from the recipe’s incoming list at
`/sd/roms/descent2/incoming/`. The installer reads the ten named HOG, HAM,
PIG and S11/S22 files into `/sd/roms/descent2/`. For a Vertigo disc choose
its separate copy action; it does not replace the registered game’s bitmap
and sound archives. The Descent 1 entry instead lists its two required files.

The extractor handles ordinary single-volume ARJ methods 0–4, not encrypted
or split archives. It only writes recipe-allowlisted outputs. It checks file
size and CRC before renaming a temporary file, accepts matching existing
outputs on retry, and stops rather than overwriting a mismatch. No original
game data is distributed. See `third_party/7zip-arj/NOTICE.md` for decoder
provenance and license. To exercise the actual installer selection and
extraction using generated data: `python3 community/recipe/tests/sow_test.py`.

### CD audio extraction

Open **Extract CD audio tracks** to export individual tracks, or use a port's mapped **Import CD audio tracks** action. [Source/build, output and verification](AUDIO.md), [component notices](audio-port/LICENSES.md).
