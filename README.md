# Dungeon Runners Launcher

[![Windows Installer](.github/windows-installer.svg)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/DungeonRunnersLauncher.exe)
[![Mac Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=apple&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/Dungeon-Runners-Launcher-Mac.dmg)
[![Linux DEB Installer](https://img.shields.io/badge/%E2%80%8B-DEB_Installer-2563EB?style=for-the-badge&logo=linux&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/Dungeon-Runners-Launcher-Linux.deb)
[![Linux RPM Installer](https://img.shields.io/badge/%E2%80%8B-RPM_Installer-2563EB?style=for-the-badge&logo=linux&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/Dungeon-Runners-Launcher-Linux.rpm)
[![Steam Deck Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=steamdeck&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/Dungeon-Runners-Launcher-SteamDeck.run)
[![Android Installer](https://img.shields.io/badge/%E2%80%8B-Installer-2563EB?style=for-the-badge&logo=android&logoColor=white)](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/DungeonRunners-Android.apk)

`Install` · `Update` · `Repair` · `Play`. Verified downloads, signed manifests and preserved settings.

Desktop [Addons](https://github.com/MaxmilianBaron/Dungeon-Runners-Addons): `Install` / `Uninstall`; settings in `ESC → Addons`.

Launch additional clients with `Play`. The launcher reopens after its updates.

On Windows and Linux, select **Game monitor** to choose where the game opens. The launcher remembers the selection and fits the game window to that monitor. Selecting a monitor uses windowed mode; **Use game settings** keeps the game's own display settings. Linux monitor placement uses Wine with X11/XWayland.

On Windows ARM64, **Graphics** offers **Auto**, **Standard** and **dgVoodoo**. Auto selects dgVoodoo, which detects the graphics adapter and output API. Other Windows PCs use Standard automatically and do not show this menu. Updates restore Standard on those PCs if dgVoodoo was selected in an earlier launcher version. Existing graphics settings and Addons are preserved.

Launcher links: `Website` · `Armory` · `Leaderboard` · `Discord` · `Desync Report`.

`Windows`: [AardvarkLauncher](src/Client.Windows), a native installer and launcher with Addons support. It uses [AardvarkManifest](src/AardvarkManifest) for JSON.

`macOS`: `Intel` / `Apple Silicon`, `Wine`.

`Linux`: `x64` / `ARM64`, `Wine`; no `FUSE` required.

Open the `DEB` installer on Ubuntu, Debian, Mint or Pop!_OS, or the `RPM` installer on Fedora or openSUSE, with your software installer. After installation, open **Dungeon Runners Launcher** from the applications menu. Permissions and launcher entries are installed automatically; no terminal commands are needed. ARM64: [DEB](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/Dungeon-Runners-Launcher-Linux-arm64.deb) · [RPM](https://github.com/MaxmilianBaron/Dungeon-Runners-Launcher/releases/latest/download/Dungeon-Runners-Launcher-Linux-arm64.rpm).

`Steam Deck`: `Desktop Mode`, `Proton`; use the `Steam Input Gamepad` template.

`Android 9+` uses a universal `APK` with touch controls. Desktop addons are unsupported.

`More > Assist` opens Combat Assist for the current session. Choose health or mana potions and skill slots `1`–`8`. Enable `L slot` or `R slot` to use the side actions between skills. With both enabled, the side actions alternate. Tap `Stop` or touch the game view to resume manual control.

[MIT](LICENSE) · [Notices](NOTICE.txt)

---

<div align="center">

[![Dungeon Runners Community — Discord](https://img.shields.io/badge/Dungeon_Runners_Community-5865F2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/RFpRET5ry)

</div>
