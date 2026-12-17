#ifndef PC_XBOX_ISO_H
#define PC_XBOX_ISO_H

// Reads H001's material map and world material names. The launcher extracts
// them from an Xbox game ISO into <data>/xbox/h001.bsp and h001.mapr, which are
// used first; an Xbox ISO still works directly when those files are absent.
// The Xbox H001 HIP has the filled-in material map that the GameCube disc
// dropped; the PC port uses it for the Creeper window (and any other surface
// the map restores). Without either, the Creeper window keeps its static
// surface.

#ifdef __cplusplus
extern "C" {
#endif

// Maps GameCube world materials to Xbox SURF asset ids. gcNames[i] is the
// texture name of GameCube world material i; outSurfaces[i] receives the SURF
// asset id for that material, or 0 when the Xbox map does not cover it.
// Returns 1 when the extracted data or the Xbox ISO and its H001 data were
// read, otherwise 0.
int pc_xbox_h001_map_surfaces(const char* const* gcNames, unsigned int gcCount,
                              unsigned int* outSurfaces);

#ifdef __cplusplus
}
#endif

#endif
