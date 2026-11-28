//////////////////////////////////////////////////////////////////////
// [NGP] Inflate (RFC 1951) and the gzip wrapper (RFC 1952), header only.
//
// Two users: the language detector reads string tables a zip tool
// compressed (NGP_Inflate, the whole entry), and the save list reads the
// header at the start of each savegame (NGP_GzipPrefix: only the first
// bytes of the file, CRYGAME_DLL_SPEC.md section 115). Header only, so a
// desktop driver builds it with the 2003 toolkit
// (Mods/FarCryNGPlus/tools/tests/ngp_inflate_test.cpp).
//////////////////////////////////////////////////////////////////////

#ifndef NGP_INFLATE_H
#define NGP_INFLATE_H

#include <string>

struct SNGPInflate
{
	const unsigned char *pIn;
	unsigned nIn;
	unsigned nInPos;
	unsigned nBitBuf;
	unsigned nBitCnt;
	std::string *pOut;
	unsigned nMaxOut;
	bool bError;
	bool bPrefix;		// stop once nMaxOut bytes are out (NGP_InflatePrefix)
	bool bDone;			// the prefix is complete
	bool bInputEnd;		// the input ended before the stream did
};

struct SNGPHuffman
{
	short aCount[16];		// codes per length
	short aSymbol[288];		// symbols ordered by code
};

static unsigned NGP_InflateBits(SNGPInflate &s, unsigned nNeed)
{
	unsigned val = s.nBitBuf;
	while (s.nBitCnt < nNeed)
	{
		if (s.nInPos >= s.nIn)
		{
			s.bError = true;
			s.bInputEnd = true;
			return 0;
		}
		val |= (unsigned)s.pIn[s.nInPos++] << s.nBitCnt;
		s.nBitCnt += 8;
	}
	s.nBitBuf = val >> nNeed;
	s.nBitCnt -= nNeed;
	return val & ((1u << nNeed) - 1);
}

// 0: complete code; > 0: incomplete; < 0: over-subscribed.
static int NGP_HuffBuild(SNGPHuffman &h, const short *pLengths, int n)
{
	int len;
	for (len = 0; len < 16; len++)
		h.aCount[len] = 0;
	for (int sym = 0; sym < n; sym++)
		h.aCount[pLengths[sym]]++;
	if (h.aCount[0] == n)
		return 0;
	int nLeft = 1;
	for (len = 1; len < 16; len++)
	{
		nLeft <<= 1;
		nLeft -= h.aCount[len];
		if (nLeft < 0)
			return nLeft;
	}
	short aOffs[16];
	aOffs[1] = 0;
	for (len = 1; len < 15; len++)
		aOffs[len + 1] = (short)(aOffs[len] + h.aCount[len]);
	for (int sym2 = 0; sym2 < n; sym2++)
		if (pLengths[sym2] != 0)
			h.aSymbol[aOffs[pLengths[sym2]]++] = (short)sym2;
	return nLeft;
}

static int NGP_HuffDecode(SNGPInflate &s, const SNGPHuffman &h)
{
	int code = 0;
	int first = 0;
	int index = 0;
	for (int len = 1; len < 16; len++)
	{
		code |= (int)NGP_InflateBits(s, 1);
		if (s.bError)
			return -1;
		int count = h.aCount[len];
		if (code - count < first)
			return h.aSymbol[index + (code - first)];
		index += count;
		first += count;
		first <<= 1;
		code <<= 1;
	}
	return -1;
}

static const short s_aLenBase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const short s_aLenExtra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const short s_aDistBase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const short s_aDistExtra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static bool NGP_InflateCodes(SNGPInflate &s, const SNGPHuffman &lencode, const SNGPHuffman &distcode)
{
	std::string &out = *s.pOut;
	for (;;)
	{
		int sym = NGP_HuffDecode(s, lencode);
		if (sym < 0)
			return false;
		if (sym < 256)
		{
			if (out.size() >= s.nMaxOut)
				return false;
			out += (char)sym;
			if (s.bPrefix && out.size() >= s.nMaxOut)
			{
				s.bDone = true;
				return true;
			}
			continue;
		}
		if (sym == 256)
			return true;
		sym -= 257;
		if (sym >= 29)
			return false;
		unsigned nLen = s_aLenBase[sym] + NGP_InflateBits(s, s_aLenExtra[sym]);
		int dsym = NGP_HuffDecode(s, distcode);
		if (dsym < 0 || dsym >= 30)
			return false;
		unsigned nDist = s_aDistBase[dsym] + NGP_InflateBits(s, s_aDistExtra[dsym]);
		if (s.bError || nDist > out.size())
			return false;
		bool bLast = false;
		if (out.size() + nLen > s.nMaxOut)
		{
			// the prefix ends inside this match: copy up to its end
			if (!s.bPrefix)
				return false;
			nLen = s.nMaxOut - (unsigned)out.size();
			bLast = true;
		}
		size_t nFrom = out.size() - nDist;
		for (unsigned k = 0; k < nLen; k++)
		{
			char c = out[nFrom + k];
			out += c;
		}
		if (bLast || (s.bPrefix && out.size() >= s.nMaxOut))
		{
			s.bDone = true;
			return true;
		}
	}
}

static bool NGP_InflateStored(SNGPInflate &s)
{
	s.nBitBuf = 0;	// the rest of the current byte
	s.nBitCnt = 0;
	if (s.nInPos + 4 > s.nIn)
	{
		s.bInputEnd = true;
		return false;
	}
	unsigned nLen = s.pIn[s.nInPos] | (s.pIn[s.nInPos + 1] << 8);
	unsigned nNotLen = s.pIn[s.nInPos + 2] | (s.pIn[s.nInPos + 3] << 8);
	s.nInPos += 4;
	if (nLen != (~nNotLen & 0xFFFF))
		return false;
	bool bLast = false;
	if (s.pOut->size() + nLen > s.nMaxOut)
	{
		if (!s.bPrefix)
			return false;
		nLen = s.nMaxOut - (unsigned)s.pOut->size();
		bLast = true;
	}
	if (s.nInPos + nLen > s.nIn)
	{
		s.bInputEnd = true;
		return false;
	}
	s.pOut->append((const char *)s.pIn + s.nInPos, nLen);
	s.nInPos += nLen;
	if (bLast || (s.bPrefix && s.pOut->size() >= s.nMaxOut))
		s.bDone = true;
	return true;
}

static bool NGP_InflateFixed(SNGPInflate &s)
{
	short aLengths[288];
	int i;
	for (i = 0; i < 144; i++) aLengths[i] = 8;
	for (; i < 256; i++) aLengths[i] = 9;
	for (; i < 280; i++) aLengths[i] = 7;
	for (; i < 288; i++) aLengths[i] = 8;
	SNGPHuffman lencode, distcode;
	NGP_HuffBuild(lencode, aLengths, 288);
	for (i = 0; i < 30; i++) aLengths[i] = 5;
	NGP_HuffBuild(distcode, aLengths, 30);
	return NGP_InflateCodes(s, lencode, distcode);
}

static bool NGP_InflateDynamic(SNGPInflate &s)
{
	static const short s_aOrder[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	short aLengths[320];
	int nLen = (int)NGP_InflateBits(s, 5) + 257;
	int nDist = (int)NGP_InflateBits(s, 5) + 1;
	int nCode = (int)NGP_InflateBits(s, 4) + 4;
	if (s.bError || nLen > 286 || nDist > 30)
		return false;
	int i;
	for (i = 0; i < nCode; i++)
		aLengths[s_aOrder[i]] = (short)NGP_InflateBits(s, 3);
	for (; i < 19; i++)
		aLengths[s_aOrder[i]] = 0;
	SNGPHuffman lencode, distcode;
	if (s.bError || NGP_HuffBuild(lencode, aLengths, 19) != 0)
		return false;
	int idx = 0;
	while (idx < nLen + nDist)
	{
		int sym = NGP_HuffDecode(s, lencode);
		if (sym < 0)
			return false;
		if (sym < 16)
		{
			aLengths[idx++] = (short)sym;
			continue;
		}
		short nRepLen = 0;
		int nRep;
		if (sym == 16)
		{
			if (idx == 0)
				return false;
			nRepLen = aLengths[idx - 1];
			nRep = 3 + (int)NGP_InflateBits(s, 2);
		}
		else if (sym == 17)
			nRep = 3 + (int)NGP_InflateBits(s, 3);
		else
			nRep = 11 + (int)NGP_InflateBits(s, 7);
		if (s.bError || idx + nRep > nLen + nDist)
			return false;
		while (nRep-- > 0)
			aLengths[idx++] = nRepLen;
	}
	if (aLengths[256] == 0)
		return false;
	int err = NGP_HuffBuild(lencode, aLengths, nLen);
	if (err < 0 || (err > 0 && nLen - lencode.aCount[0] != 1))
		return false;
	err = NGP_HuffBuild(distcode, aLengths + nLen, nDist);
	if (err < 0 || (err > 0 && nDist - distcode.aCount[0] != 1))
		return false;
	return NGP_InflateCodes(s, lencode, distcode);
}

static void NGP_InflateInit(SNGPInflate &s, const unsigned char *pIn, unsigned nIn, std::string &out, unsigned nMaxOut, bool bPrefix)
{
	s.pIn = pIn;
	s.nIn = nIn;
	s.nInPos = 0;
	s.nBitBuf = 0;
	s.nBitCnt = 0;
	s.pOut = &out;
	s.nMaxOut = nMaxOut;
	s.bError = false;
	s.bPrefix = bPrefix;
	s.bDone = false;
	s.bInputEnd = false;
}

// The blocks up to the last one (or, in prefix mode, up to nMaxOut bytes).
static bool NGP_InflateBlocks(SNGPInflate &s)
{
	unsigned nLast;
	do
	{
		nLast = NGP_InflateBits(s, 1);
		unsigned nType = NGP_InflateBits(s, 2);
		if (s.bError)
			return false;
		bool bOk;
		if (nType == 0)
			bOk = NGP_InflateStored(s);
		else if (nType == 1)
			bOk = NGP_InflateFixed(s);
		else if (nType == 2)
			bOk = NGP_InflateDynamic(s);
		else
			bOk = false;
		if (!bOk || s.bError)
			return false;
		if (s.bDone)
			return true;
	} while (!nLast);
	return true;
}

// A whole raw deflate stream that inflates to exactly nSize bytes.
static bool NGP_Inflate(const std::string &in, unsigned nSize, std::string &out)
{
	out.clear();
	out.reserve(nSize);
	SNGPInflate s;
	NGP_InflateInit(s, (const unsigned char *)in.data(), (unsigned)in.size(), out, nSize, false);
	if (!NGP_InflateBlocks(s))
		return false;
	return out.size() == nSize;
}

// The first nWant bytes of the raw deflate stream pIn[0..nIn), or all of
// it when the stream is shorter. 1: out holds them; 0: the input ended
// first (more of the file is needed); -1: not a deflate stream.
static int NGP_InflatePrefix(const unsigned char *pIn, unsigned nIn, unsigned nWant, std::string &out)
{
	out.clear();
	if (nWant == 0)
		return 1;
	out.reserve(nWant);
	SNGPInflate s;
	NGP_InflateInit(s, pIn, nIn, out, nWant, true);
	if (NGP_InflateBlocks(s))
		return 1;
	if (s.bInputEnd)
		return 0;
	return -1;
}

// Where the deflate data of a gzip member starts in its first nIn bytes
// (RFC 1952: magic, method 8, flags, then the optional extra field, name,
// comment and header CRC). > 0: the offset; 0: the header runs past nIn;
// -1: no gzip file.
static int NGP_GzipDataOffset(const unsigned char *p, unsigned nIn)
{
	if (nIn < 10)
		return (nIn >= 1 && p[0] != 0x1F) || (nIn >= 2 && p[1] != 0x8B) ? -1 : 0;
	if (p[0] != 0x1F || p[1] != 0x8B || p[2] != 8)
		return -1;
	unsigned char flg = p[3];
	if (flg & 0xE0)
		return -1;
	unsigned pos = 10;
	if (flg & 4)
	{
		if (pos + 2 > nIn)
			return 0;
		pos += 2 + (p[pos] | (p[pos + 1] << 8));
		if (pos > nIn)
			return 0;
	}
	for (unsigned bit = 8; bit <= 16; bit <<= 1)	// the name, then the comment: zero-terminated
	{
		if (!(flg & bit))
			continue;
		while (pos < nIn && p[pos])
			pos++;
		if (pos >= nIn)
			return 0;
		pos++;
	}
	if (flg & 2)
	{
		pos += 2;
		if (pos > nIn)
			return 0;
	}
	return (int)pos;
}

// The first nWant bytes a gzip file holds, from its first nIn bytes:
// 1 (out holds them, or the whole content when it is shorter), 0 (more of
// the file is needed) or -1 (no gzip file, or broken).
static int NGP_GzipPrefix(const unsigned char *p, unsigned nIn, unsigned nWant, std::string &out)
{
	out.clear();
	int off = NGP_GzipDataOffset(p, nIn);
	if (off <= 0)
		return off;
	return NGP_InflatePrefix(p + off, nIn - (unsigned)off, nWant, out);
}

#endif // NGP_INFLATE_H
