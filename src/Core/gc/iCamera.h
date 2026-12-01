#ifndef ICAMERA_H
#define ICAMERA_H

#include "rwtypes.h"

enum RwFogType
{
    rwFOGTYPENAFOGTYPE = 0,
    rwFOGTYPELINEAR = 1,
    rwFOGTYPEEXPONENTIAL = 2,
    rwFOGTYPEEXPONENTIAL2 = 3,
};

class iFogParams
{
public:
    RwFogType type;
    float start;
    float stop;
    float density;
    RwRGBA fogcolor;
    RwRGBA bgcolor;
    unsigned char* table;
};

void iCameraSetFogParams(iFogParams* fp, float time);

#ifdef PC_PORT
// The player's graphics.draw_distance (1-8): the far plane and fog are scaled
// by it, and distance-culled effects never stop inside that range.
float pc_draw_distance();
#endif

#endif
