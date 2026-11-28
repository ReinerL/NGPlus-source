//////////////////////////////////////////////////////////////////////
// [NGP] Flat tyres that turn (TYRES_SPEC.md "The look", CRYGAME_DLL_SPEC.md
// section 119).
//
// A punctured tyre is drawn by an object of its own in a spare slot of the
// vehicle: the wheel's model loaded with the geometry name "cloth"
// (make_flat_wheels.py), which the 3D engine never shares (a new object for
// every load, its vertices kept in system memory: the engine's cloth path).
// Every frame, after the entities' update and before the render, the slot
// takes the real wheel slot's position and angles (the physics turns the
// wheel, steers it and moves it on its spring there) and its vertices are
// moved to the flat tyre's shape along the ground's down under the wheel (the
// normal where it touches the terrain or a static object; the car's down
// without one) as seen from the turned wheel (NGPFlatTyreMath.h): the rim and
// the rubber turn, the flat patch lies on the ground. A wheel off the ground
// takes its round shape back. Lua hides the real wheel and says how flat the tyre is
// (Game:NGPFlatTyre, ScriptObjectGame.cpp).
//
// See Mods/FarCryNGPlus/specs/TYRES_SPEC.md and CRYGAME_DLL_SPEC.md.
//////////////////////////////////////////////////////////////////////

#ifndef NGP_FLAT_TYRE_H
#define NGP_FLAT_TYRE_H

struct ISystem;
struct SNGPFlatTyreParams;

// The flat tyre of the wheel in slot nRealSlot of vehicle nEntity, drawn by
// the object in slot nSlot, deflated by fShare (0..1) with the shape's
// numbers p. nSlot < 0 removes it: the slot lets go of the object, which is
// freed (nobody shares a "cloth" object). False, with *ppszError, when the
// vehicle or a slot is missing.
// nWheel: the wheel's index among the physics' wheels, for its ground contact
// (-1: always on the ground, squashed along the car's down); fGroundRate and
// fLoadRate (1/s): how fast the shape follows a new ground, and how fast it
// squashes on touching the ground and rounds off it.
bool NGP_FlatTyreSet(ISystem *pSystem, int nEntity, int nRealSlot, int nWheel, int nSlot, float fShare,
	const SNGPFlatTyreParams &p, float fGroundRate, float fLoadRate, const char **ppszError);

// Every frame, after the entities' update, before the render (CXGame::Update).
void NGP_FlatTyresFrame(ISystem *pSystem);

// Every flat tyre forgotten (a level unload; the objects belong to the vehicles).
void NGP_FlatTyresClear();

// The state of one flat tyre for the tests and the debug log: false when
// there is none. pszState: "ok" or why the last frame did nothing.
struct SNGPFlatTyreInfo
{
	float fShare;
	int nSlot;
	int nVerts, nInds;
	int nFormat;
	bool bNormals, bTangents;
	int nTaken;			// how many times the rest shape was read (a new object)
	int nUpdates;		// vertex updates sent to the renderer
	int nSkipped;		// frames with nothing moved
	float afDown[3];	// the last down in the wheel's space
	float fR0, fRim;	// the wheel's numbers (model units)
	int nBytes;			// bytes it holds that are known by size (buffers, indices, own arrays)
	float fLoad;		// 0 round (off the ground) .. 1 squashed
	bool bContact;		// the wheel touched something in the last frame
	bool bGround;		// a ray met the floor under it
	float afGroundN[3];	// that floor's normal (world)
	const char *pszState;
};
bool NGP_FlatTyreInfo(int nEntity, int nRealSlot, SNGPFlatTyreInfo &info);
void NGP_FlatTyreStats(int &nTyres, int &nUpdates);

#endif // NGP_FLAT_TYRE_H
