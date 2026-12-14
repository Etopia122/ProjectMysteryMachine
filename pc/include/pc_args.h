// The game's command line, as the launcher and RecompLauncher pass it.
#ifndef PC_ARGS_H
#define PC_ARGS_H

// Applies --mods <folder> and --save-dir <folder> to the environment. The
// launcher and recomplauncher.json pass these, so every start agrees on the
// mods folder and the save root.
void pc_apply_args(int argc, char** argv);

#endif // PC_ARGS_H
