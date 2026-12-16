#ifndef PC_PS2_ISO_H
#define PC_PS2_ISO_H

// Reads cutscene (CSN) assets out of a PS2 game ISO at runtime, for the
// realtime cutscene player. The PS2 ISO is optional: when it is not present
// the game keeps its GameCube FMV fallback.

#ifdef __cplusplus
extern "C" {
#endif

// Loads the CSN asset with this ID from the ISO. On success returns 1 and
// stores a malloc'd buffer (caller frees) in *data and its size in *sizeOut.
// sourceOut receives a short "HIP - asset" description for logs.
int pc_ps2_load_csn(unsigned int assetID, void** data, unsigned int* sizeOut, char* sourceOut,
                    unsigned int sourceOutSize);

// Finds the CSN whose SoundLeft header string matches soundName (test hook).
int pc_ps2_find_csn_by_sound(const char* soundName, unsigned int* assetIDOut);

#ifdef __cplusplus
}
#endif

#endif
