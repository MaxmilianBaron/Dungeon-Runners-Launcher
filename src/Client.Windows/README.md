# AardvarkLauncher

Native Windows frontend and installer for Dungeon Runners. Built in C++17 with
Win32 and GDI+, with antialiased Source Serif 4 text and bold button labels.
Handles installation, game launch, game and addon updates,
repair, and verified launcher replacement from a single executable.

Build with `Build/Package-Launcher.ps1 -Platform Windows` from the repository
root. The package embeds its assets and notices. Use `--preview-ui <directory>`
to render previews and `--licenses <file>` to export the notices.

The source is MIT licensed. Game artwork and runtime dependencies are covered
by their respective notices in `NOTICE.txt`.
The two Windows font files are from the [Source Serif 4.005R desktop release](https://github.com/adobe-fonts/source-serif/releases/tag/4.005R).
