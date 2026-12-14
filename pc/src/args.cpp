// The game's command line, as the launcher and RecompLauncher pass it.
#include "pc_args.h"

#include <cstdlib>
#include <cstring>

void pc_apply_args(int argc, char** argv)
{
    for (int i = 1; i < argc; i++)
    {
        if (!strcmp(argv[i], "--mods") && i + 1 < argc)
        {
            _putenv_s("PC_MODS_DIR", argv[++i]);
        }
        else if (!strcmp(argv[i], "--save-dir") && i + 1 < argc)
        {
            _putenv_s("PC_SAVE_DIR", argv[++i]);
        }
    }
}
