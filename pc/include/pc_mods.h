// The game's view of the mods folder (pc/src/mods.cpp).
//
// Mods are folders (or .zip files, imported at start) in one mods folder.
// Enabled mods replace game files at the same path under data/, in folder
// order: later mods win. The save code asks pc_mods_active() to keep modded
// saves apart from the player's regular ones.
#ifndef PC_MODS_H
#define PC_MODS_H

#include <string>
#include <vector>

struct ModOverlayFile
{
    std::string key;   // lower-case path relative to the game data folder, '/' separated
    std::string path;  // host path
};

// Reads --mods / PC_MODS_DIR / [game] mods, imports .zip files found there,
// and lists the files of the enabled mods. Safe to call more than once.
void pc_mods_init();
bool pc_mods_active();
const std::vector<ModOverlayFile>& pc_mod_overlay();

#endif // PC_MODS_H
