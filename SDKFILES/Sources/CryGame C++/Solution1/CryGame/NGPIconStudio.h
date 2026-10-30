//////////////////////////////////////////////////////////////////////
// [NGP] Pickup icon studio: draws one model (static .cgf, or a .cga as a
// character in its rest pose) into a back-buffer rectangle with a fitted
// camera and studio lights, for the autotest suites "icons" /
// "icons_samples" / "vehicle_icons" / "mounted_icons"
// (Scripts/NGPlus/AutoTestIcons.lua).
// See Mods/FarCryNGPlus/specs/PICKUP_ICONS_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_ICON_STUDIO_H
#define NGP_ICON_STUDIO_H

struct ISystem;

#define NGP_STUDIO_LIGHTS 4

// Vertical field of view in degrees and the ambient colour of later draws.
void NGP_IconStudioSetup(float fFovDeg, float fAmbR, float fAmbG, float fAmbB);

// Light i (0..NGP_STUDIO_LIGHTS-1). Position in model radii from the model
// centre, in camera axes (x right, y forward = away from the camera, z up);
// fRadius in model radii, 0 turns the light off; the specular colour is the
// colour times fSpec. False for a bad index.
bool NGP_IconStudioSetLight(int i, float x, float y, float z, float r, float g, float b, float fRadius, float fSpec);

// Draws pszModel into the back-buffer pixel rectangle x, y, w, h on black
// (nBg 0) or white (nBg 1). fYaw: game yaw of the view direction (0 looks
// along -Y, 90 along +X); fElev: camera elevation in degrees (positive =
// from above); fZoom > 1 moves the camera closer than the fitted distance.
// False when the file does not exist or the rectangle leaves the back buffer.
bool NGP_IconStudioDraw(ISystem *pSystem, const char *pszModel, int x, int y, int w, int h, int nBg, float fYaw, float fElev, float fZoom);

// Releases every cached model.
void NGP_IconStudioRelease(ISystem *pSystem);

#endif // NGP_ICON_STUDIO_H
