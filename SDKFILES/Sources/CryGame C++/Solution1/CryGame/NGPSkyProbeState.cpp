//////////////////////////////////////////////////////////////////////
// [NGP] Sky probe: the D3D9 device state at the sky's draw (NGPSkyProbe.cpp).
// Plain d3d9.h (no stdafx), as NGPScreenCapture.cpp.
//////////////////////////////////////////////////////////////////////

#include <windows.h>
#include <stdio.h>
#include <math.h>
#include <d3d9.h>

// Writes the render target, viewport, scissor, colour writes and the view
// space position of the world origin of the current transforms into psz.
// Returns a mask of what is not as a frame's main pass draws:
// 1 render target is not the back buffer, 2 viewport not the full target,
// 4 scissor on and smaller than the target, 8 colour writes not RGBA,
// 16 the world origin is farther than 1 unit from the camera (the sky box
// sits at the camera), 32 the state could not be read.
int NGP_SkyProbeDeviceState(void *pDev, char *psz, int nSize)
{
	IDirect3DDevice9 *d = (IDirect3DDevice9 *)pDev;
	psz[0] = 0;
	if (!d)
		return 32;
	int nMask = 0;
	IDirect3DSurface9 *pRT = NULL, *pBB = NULL;
	D3DSURFACE_DESC rd;
	memset(&rd, 0, sizeof(rd));
	if (FAILED(d->GetRenderTarget(0, &pRT)) || !pRT)
		return 32;
	pRT->GetDesc(&rd);
	if (SUCCEEDED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &pBB)) && pBB)
	{
		if (pBB != pRT)
			nMask |= 1;
		pBB->Release();
	}
	pRT->Release();
	D3DVIEWPORT9 vp;
	d->GetViewport(&vp);
	if (vp.X != 0 || vp.Y != 0 || vp.Width != rd.Width || vp.Height != rd.Height)
		nMask |= 2;
	DWORD nScissor = 0, nCw = 0;
	d->GetRenderState(D3DRS_SCISSORTESTENABLE, &nScissor);
	RECT rc = { 0, 0, 0, 0 };
	if (nScissor)
	{
		d->GetScissorRect(&rc);
		if (rc.left > 0 || rc.top > 0 || rc.right < (LONG)rd.Width || rc.bottom < (LONG)rd.Height)
			nMask |= 4;
	}
	d->GetRenderState(D3DRS_COLORWRITEENABLE, &nCw);
	if ((nCw & 0x7) != 0x7)
		nMask |= 8;
	D3DMATRIX w, v;
	d->GetTransform(D3DTS_WORLD, &w);
	d->GetTransform(D3DTS_VIEW, &v);
	// the world origin (w row 4) through the view matrix
	float x = w._41 * v._11 + w._42 * v._21 + w._43 * v._31 + v._41;
	float y = w._41 * v._12 + w._42 * v._22 + w._43 * v._32 + v._42;
	float z = w._41 * v._13 + w._42 * v._23 + w._43 * v._33 + v._43;
	float fDist = (float)sqrt(x * x + y * y + z * z);
	if (fDist > 1.0f)
		nMask |= 16;
	_snprintf(psz, nSize, "rt %ux%u%s, viewport %u,%u %ux%u, scissor %s %d,%d-%d,%d, colour writes 0x%X, origin %.1f from the camera",
		rd.Width, rd.Height, (nMask & 1) ? " (not the back buffer)" : "", vp.X, vp.Y, vp.Width, vp.Height,
		nScissor ? "on" : "off", rc.left, rc.top, rc.right, rc.bottom, nCw, fDist);
	psz[nSize - 1] = 0;
	return nMask;
}
