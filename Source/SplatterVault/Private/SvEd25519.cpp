// Copyright (c) SplatterVault. Licensed under the MIT License.

// Ed25519 verification for the player-token verifier, ported from the Unity SDK's Runtime/Tokens (Ed25519Field.cs,
// Ed25519Group.cs, Ed25519Verify.cs), which follow ref10 (the public-domain Ed25519 reference code in SUPERCOP by
// Daniel J. Bernstein, Niels Duif, Tanja Lange, Peter Schwabe and Bo-Yin Yang). Public domain terms.
//
// What it accepts is OpenSSL's ossl_ed25519_verify, which Node's crypto.verify uses:
//   - S must be below L = 2^252 + 27742317777372353535851937790883648493 (full comparison; ref10 only tests the top 3 bits).
//   - A is decoded as ref10 does (y mod p, no canonical or small-order check) and hashed as the bytes given.
//   - The equation is cofactorless: R must be exactly the encoding of [S]B - [k]A, compared as bytes.
//
// Signed arithmetic is written without left shifts of negative values and without signed overflow: every product
// fits int64 by ref10's bounds, and shifts of negative numbers are multiplications.

#include "SvEd25519.h"

#include "SvCrypto.h"

namespace
{
	/** x * 2^N for a signed x (no left shift of a negative value). */
	template <int N>
	FORCEINLINE int64 Shl(int64 X)
	{
		return X * (int64(1) << N);
	}

	/** An element of GF(2^255 - 19): sum X[i] * 2^(26, 51, 77, ...), even limbs 26 bits, odd limbs 25 bits, signed, not reduced. */
	struct FFe
	{
		int32 X[10];
	};

	const int32 Widths[10] = {26, 25, 26, 25, 26, 25, 26, 25, 26, 25};

	FFe FeSmall(int32 Value)
	{
		FFe R = {};
		R.X[0] = Value;
		return R;
	}

	/** Bits start..start+count-1 (count at most 26, start + count at most 255) of the number at S. */
	int32 BitsOf(const uint8* S, int32 Start, int32 Count)
	{
		int64 V = 0;
		const int32 First = Start >> 3;
		for (int32 i = 0; i < 5 && First + i < 32; ++i)
		{
			V |= int64(S[First + i]) << (8 * i);
		}
		V >>= (Start & 7);
		return int32(V & ((int64(1) << Count) - 1));
	}

	/** The 255-bit little-endian number at S (top bit ignored). A value of p or more is kept as is. */
	FFe FeFromBytes(const uint8* S)
	{
		FFe R;
		int32 Start = 0;
		for (int32 i = 0; i < 10; ++i)
		{
			R.X[i] = BitsOf(S, Start, Widths[i]);
			Start += Widths[i];
		}
		return R;
	}

	/** The canonical encoding (value reduced below p), 32 bytes little-endian, top bit 0. */
	void FeToBytes(const FFe& H, uint8* S)
	{
		int64 T[10];
		for (int32 i = 0; i < 10; ++i) T[i] = H.X[i];
		// Carry (floor) until every limb is within [0, 2^width); c9 * 2^255 = c9 * 19 mod p goes back into limb 0.
		int64 C9;
		do
		{
			for (int32 i = 0; i < 9; ++i)
			{
				const int64 C = T[i] >> Widths[i];
				T[i] -= C * (int64(1) << Widths[i]);
				T[i + 1] += C;
			}
			C9 = T[9] >> 25;
			T[9] -= C9 * (int64(1) << 25);
			T[0] += 19 * C9;
		} while (C9 != 0);
		// T >= p exactly when T + 19 >= 2^255: then T - p = (T + 19) mod 2^255.
		int64 U[10];
		for (int32 i = 0; i < 10; ++i) U[i] = T[i];
		U[0] += 19;
		for (int32 i = 0; i < 9; ++i)
		{
			const int64 C = U[i] >> Widths[i];
			U[i] -= C * (int64(1) << Widths[i]);
			U[i + 1] += C;
		}
		const int64 Over = U[9] >> 25;
		U[9] -= Over * (int64(1) << 25);
		const int64* R = Over != 0 ? U : T;

		uint64 Acc = 0;
		int32 AccBits = 0;
		int32 O = 0;
		for (int32 i = 0; i < 10; ++i)
		{
			Acc |= uint64(R[i]) << AccBits;
			AccBits += Widths[i];
			while (AccBits >= 8)
			{
				S[O++] = uint8(Acc);
				Acc >>= 8;
				AccBits -= 8;
			}
		}
		S[O] = uint8(Acc); // the last 7 bits (255 = 31 * 8 + 7)
	}

	FFe FeCanonical(const FFe& F)
	{
		uint8 S[32];
		FeToBytes(F, S);
		return FeFromBytes(S);
	}

	FFe FeAdd(const FFe& F, const FFe& G)
	{
		FFe R;
		for (int32 i = 0; i < 10; ++i) R.X[i] = F.X[i] + G.X[i];
		return R;
	}

	FFe FeSub(const FFe& F, const FFe& G)
	{
		FFe R;
		for (int32 i = 0; i < 10; ++i) R.X[i] = F.X[i] - G.X[i];
		return R;
	}

	FFe FeNeg(const FFe& F)
	{
		FFe R;
		for (int32 i = 0; i < 10; ++i) R.X[i] = -F.X[i];
		return R;
	}

	/** f * g (times 2 when Doubled). Limbs may alias the output: inputs are read into locals first. */
	FFe FeMulCore(const FFe& F, const FFe& G, bool Doubled)
	{
		const int64 f0 = F.X[0], f1 = F.X[1], f2 = F.X[2], f3 = F.X[3], f4 = F.X[4], f5 = F.X[5], f6 = F.X[6], f7 = F.X[7], f8 = F.X[8], f9 = F.X[9];
		const int64 g0 = G.X[0], g1 = G.X[1], g2 = G.X[2], g3 = G.X[3], g4 = G.X[4], g5 = G.X[5], g6 = G.X[6], g7 = G.X[7], g8 = G.X[8], g9 = G.X[9];

		int64 h0 = f0 * g0 + 38 * f1 * g9 + 19 * f2 * g8 + 38 * f3 * g7 + 19 * f4 * g6 + 38 * f5 * g5 + 19 * f6 * g4 + 38 * f7 * g3 + 19 * f8 * g2 + 38 * f9 * g1;
		int64 h1 = f0 * g1 + f1 * g0 + 19 * f2 * g9 + 19 * f3 * g8 + 19 * f4 * g7 + 19 * f5 * g6 + 19 * f6 * g5 + 19 * f7 * g4 + 19 * f8 * g3 + 19 * f9 * g2;
		int64 h2 = f0 * g2 + 2 * f1 * g1 + f2 * g0 + 38 * f3 * g9 + 19 * f4 * g8 + 38 * f5 * g7 + 19 * f6 * g6 + 38 * f7 * g5 + 19 * f8 * g4 + 38 * f9 * g3;
		int64 h3 = f0 * g3 + f1 * g2 + f2 * g1 + f3 * g0 + 19 * f4 * g9 + 19 * f5 * g8 + 19 * f6 * g7 + 19 * f7 * g6 + 19 * f8 * g5 + 19 * f9 * g4;
		int64 h4 = f0 * g4 + 2 * f1 * g3 + f2 * g2 + 2 * f3 * g1 + f4 * g0 + 38 * f5 * g9 + 19 * f6 * g8 + 38 * f7 * g7 + 19 * f8 * g6 + 38 * f9 * g5;
		int64 h5 = f0 * g5 + f1 * g4 + f2 * g3 + f3 * g2 + f4 * g1 + f5 * g0 + 19 * f6 * g9 + 19 * f7 * g8 + 19 * f8 * g7 + 19 * f9 * g6;
		int64 h6 = f0 * g6 + 2 * f1 * g5 + f2 * g4 + 2 * f3 * g3 + f4 * g2 + 2 * f5 * g1 + f6 * g0 + 38 * f7 * g9 + 19 * f8 * g8 + 38 * f9 * g7;
		int64 h7 = f0 * g7 + f1 * g6 + f2 * g5 + f3 * g4 + f4 * g3 + f5 * g2 + f6 * g1 + f7 * g0 + 19 * f8 * g9 + 19 * f9 * g8;
		int64 h8 = f0 * g8 + 2 * f1 * g7 + f2 * g6 + 2 * f3 * g5 + f4 * g4 + 2 * f5 * g3 + f6 * g2 + 2 * f7 * g1 + f8 * g0 + 38 * f9 * g9;
		int64 h9 = f0 * g9 + f1 * g8 + f2 * g7 + f3 * g6 + f4 * g5 + f5 * g4 + f6 * g3 + f7 * g2 + f8 * g1 + f9 * g0;

		if (Doubled)
		{
			h0 += h0;
			h1 += h1;
			h2 += h2;
			h3 += h3;
			h4 += h4;
			h5 += h5;
			h6 += h6;
			h7 += h7;
			h8 += h8;
			h9 += h9;
		}

		// ref10's carry order (rounded: limbs end up signed).
		const int64 B25 = int64(1) << 25, B24 = int64(1) << 24;
		int64 carry0 = (h0 + B25) >> 26; h1 += carry0; h0 -= Shl<26>(carry0);
		int64 carry4 = (h4 + B25) >> 26; h5 += carry4; h4 -= Shl<26>(carry4);
		int64 carry1 = (h1 + B24) >> 25; h2 += carry1; h1 -= Shl<25>(carry1);
		int64 carry5 = (h5 + B24) >> 25; h6 += carry5; h5 -= Shl<25>(carry5);
		int64 carry2 = (h2 + B25) >> 26; h3 += carry2; h2 -= Shl<26>(carry2);
		int64 carry6 = (h6 + B25) >> 26; h7 += carry6; h6 -= Shl<26>(carry6);
		int64 carry3 = (h3 + B24) >> 25; h4 += carry3; h3 -= Shl<25>(carry3);
		int64 carry7 = (h7 + B24) >> 25; h8 += carry7; h7 -= Shl<25>(carry7);
		carry4 = (h4 + B25) >> 26; h5 += carry4; h4 -= Shl<26>(carry4);
		int64 carry8 = (h8 + B25) >> 26; h9 += carry8; h8 -= Shl<26>(carry8);
		int64 carry9 = (h9 + B24) >> 25; h0 += carry9 * 19; h9 -= Shl<25>(carry9);
		carry0 = (h0 + B25) >> 26; h1 += carry0; h0 -= Shl<26>(carry0);

		FFe R;
		R.X[0] = int32(h0); R.X[1] = int32(h1); R.X[2] = int32(h2); R.X[3] = int32(h3); R.X[4] = int32(h4);
		R.X[5] = int32(h5); R.X[6] = int32(h6); R.X[7] = int32(h7); R.X[8] = int32(h8); R.X[9] = int32(h9);
		return R;
	}

	FFe FeMul(const FFe& F, const FFe& G) { return FeMulCore(F, G, false); }
	FFe FeSq(const FFe& F) { return FeMulCore(F, F, false); }
	FFe FeSq2(const FFe& F) { return FeMulCore(F, F, true); }

	FFe FeSqTimes(FFe F, int32 Times)
	{
		for (int32 i = 0; i < Times; ++i) F = FeSq(F);
		return F;
	}

	/** z^(p-2) = 1/z (0 for 0). ref10's chain. */
	FFe FeInvert(const FFe& Z)
	{
		FFe t0 = FeSq(Z);
		FFe t1 = FeSqTimes(t0, 2);
		t1 = FeMul(Z, t1);
		t0 = FeMul(t0, t1);
		FFe t2 = FeSq(t0);
		t1 = FeMul(t1, t2);
		t2 = FeSqTimes(t1, 5);
		t1 = FeMul(t2, t1);
		t2 = FeSqTimes(t1, 10);
		t2 = FeMul(t2, t1);
		FFe t3 = FeSqTimes(t2, 20);
		t2 = FeMul(t3, t2);
		t2 = FeSqTimes(t2, 10);
		t1 = FeMul(t2, t1);
		t2 = FeSqTimes(t1, 50);
		t2 = FeMul(t2, t1);
		t3 = FeSqTimes(t2, 100);
		t2 = FeMul(t3, t2);
		t2 = FeSqTimes(t2, 50);
		t1 = FeMul(t2, t1);
		t1 = FeSqTimes(t1, 5);
		return FeMul(t1, t0);
	}

	/** z^((p-5)/8) = z^(2^252 - 3), for square roots. ref10's chain. */
	FFe FePow22523(const FFe& Z)
	{
		FFe t0 = FeSq(Z);
		FFe t1 = FeSqTimes(t0, 2);
		t1 = FeMul(Z, t1);
		t0 = FeMul(t0, t1);
		t0 = FeSq(t0);
		t0 = FeMul(t1, t0);
		t1 = FeSqTimes(t0, 5);
		t0 = FeMul(t1, t0);
		t1 = FeSqTimes(t0, 10);
		t1 = FeMul(t1, t0);
		FFe t2 = FeSqTimes(t1, 20);
		t1 = FeMul(t2, t1);
		t1 = FeSqTimes(t1, 10);
		t0 = FeMul(t1, t0);
		t1 = FeSqTimes(t0, 50);
		t1 = FeMul(t1, t0);
		t2 = FeSqTimes(t1, 100);
		t1 = FeMul(t2, t1);
		t1 = FeSqTimes(t1, 50);
		t0 = FeMul(t1, t0);
		t0 = FeSqTimes(t0, 2);
		return FeMul(t0, Z);
	}

	/** True when the canonical value is odd (ref10's "negative"). */
	bool FeIsNegative(const FFe& F)
	{
		uint8 S[32];
		FeToBytes(F, S);
		return (S[0] & 1) != 0;
	}

	bool FeIsNonZero(const FFe& F)
	{
		uint8 S[32];
		FeToBytes(F, S);
		int32 Any = 0;
		for (int32 i = 0; i < 32; ++i) Any |= S[i];
		return Any != 0;
	}

	/** d = -121665/121666, sqrt(-1), 2d. */
	struct FConstants
	{
		FFe D, D2, SqrtM1;
		FConstants()
		{
			static const uint8 DBytes[32] = {
				0xa3, 0x78, 0x59, 0x13, 0xca, 0x4d, 0xeb, 0x75, 0xab, 0xd8, 0x41, 0x41, 0x4d, 0x0a, 0x70, 0x00,
				0x98, 0xe8, 0x79, 0x77, 0x79, 0x40, 0xc7, 0x8c, 0x73, 0xfe, 0x6f, 0x2b, 0xee, 0x6c, 0x03, 0x52};
			static const uint8 SqrtBytes[32] = {
				0xb0, 0xa0, 0x0e, 0x4a, 0x27, 0x1b, 0xee, 0xc4, 0x78, 0xe4, 0x2f, 0xad, 0x06, 0x18, 0x43, 0x2f,
				0xa7, 0xd7, 0xfb, 0x3d, 0x99, 0x00, 0x4d, 0x2b, 0x0b, 0xdf, 0xc1, 0x4f, 0x80, 0x24, 0x83, 0x2b};
			D = FeFromBytes(DBytes);
			D2 = FeCanonical(FeAdd(D, D));
			SqrtM1 = FeFromBytes(SqrtBytes);
		}
	};

	const FConstants& Constants()
	{
		static const FConstants C;
		return C;
	}

	// ---- Group ----

	struct FGeP2 { FFe X, Y, Z; };
	struct FGeP3 { FFe X, Y, Z, T; };
	struct FGeP1P1 { FFe X, Y, Z, T; };
	struct FGeCached { FFe YplusX, YminusX, Z, T2d; };

	FGeP2 P2Zero()
	{
		return {FeSmall(0), FeSmall(1), FeSmall(1)};
	}

	FGeP2 P3ToP2(const FGeP3& P) { return {P.X, P.Y, P.Z}; }

	FGeCached P3ToCached(const FGeP3& P)
	{
		return {FeAdd(P.Y, P.X), FeSub(P.Y, P.X), P.Z, FeMul(P.T, Constants().D2)};
	}

	FGeP2 P1P1ToP2(const FGeP1P1& P)
	{
		return {FeMul(P.X, P.T), FeMul(P.Y, P.Z), FeMul(P.Z, P.T)};
	}

	FGeP3 P1P1ToP3(const FGeP1P1& P)
	{
		return {FeMul(P.X, P.T), FeMul(P.Y, P.Z), FeMul(P.Z, P.T), FeMul(P.X, P.Y)};
	}

	/** 2p (ref10 ge_p2_dbl). */
	FGeP1P1 P2Dbl(const FGeP2& P)
	{
		FFe rx = FeSq(P.X);
		FFe rz = FeSq(P.Y);
		FFe rt = FeSq2(P.Z);
		FFe ry = FeAdd(P.X, P.Y);
		const FFe t0 = FeSq(ry);
		ry = FeAdd(rz, rx);
		rz = FeSub(rz, rx);
		rx = FeSub(t0, ry);
		rt = FeSub(rt, rz);
		return {rx, ry, rz, rt};
	}

	/** p + q (ref10 ge_add). */
	FGeP1P1 GeAdd(const FGeP3& P, const FGeCached& Q)
	{
		FFe rx = FeAdd(P.Y, P.X);
		FFe ry = FeSub(P.Y, P.X);
		FFe rz = FeMul(rx, Q.YplusX);
		ry = FeMul(ry, Q.YminusX);
		FFe rt = FeMul(Q.T2d, P.T);
		rx = FeMul(P.Z, Q.Z);
		const FFe t0 = FeAdd(rx, rx);
		rx = FeSub(rz, ry);
		ry = FeAdd(rz, ry);
		rz = FeAdd(t0, rt);
		rt = FeSub(t0, rt);
		return {rx, ry, rz, rt};
	}

	/** p - q (ref10 ge_sub). */
	FGeP1P1 GeSub(const FGeP3& P, const FGeCached& Q)
	{
		FFe rx = FeAdd(P.Y, P.X);
		FFe ry = FeSub(P.Y, P.X);
		FFe rz = FeMul(rx, Q.YminusX);
		ry = FeMul(ry, Q.YplusX);
		FFe rt = FeMul(Q.T2d, P.T);
		rx = FeMul(P.Z, Q.Z);
		const FFe t0 = FeAdd(rx, rx);
		rx = FeSub(rz, ry);
		ry = FeAdd(rz, ry);
		rz = FeSub(t0, rt);
		rt = FeAdd(t0, rt);
		return {rx, ry, rz, rt};
	}

	/**
	 * Decodes the point at S and answers its NEGATION (-A), as ref10's ge_frombytes_negate_vartime does: y is the low
	 * 255 bits mod p (a non-canonical y >= p is accepted); x from x^2 = (y^2 - 1) / (d y^2 + 1); false when there is
	 * no root. When x = 0 the sign bit is not checked. No small-order check.
	 */
	bool GeFromBytesNegateVartime(const uint8* S, FGeP3& H)
	{
		const FConstants& C = Constants();
		const FFe y = FeFromBytes(S);
		const FFe z = FeSmall(1);
		FFe u = FeSq(y);
		FFe v = FeMul(u, C.D);
		u = FeSub(u, z); // u = y^2 - 1
		v = FeAdd(v, z); // v = d y^2 + 1

		FFe v3 = FeSq(v);
		v3 = FeMul(v3, v); // v^3
		FFe x = FeSq(v3);
		x = FeMul(x, v);
		x = FeMul(x, u); // u v^7
		x = FePow22523(x);
		x = FeMul(x, v3);
		x = FeMul(x, u); // u v^3 (u v^7)^((p-5)/8)

		FFe vxx = FeSq(x);
		vxx = FeMul(vxx, v);
		FFe check = FeSub(vxx, u); // v x^2 - u
		if (FeIsNonZero(check))
		{
			check = FeAdd(vxx, u); // v x^2 + u
			if (FeIsNonZero(check)) return false;
			x = FeMul(x, C.SqrtM1);
		}

		const int32 SignBit = (S[31] >> 7) & 1;
		if ((FeIsNegative(x) ? 1 : 0) == SignBit) x = FeNeg(x);

		H = {x, y, z, FeMul(x, y)};
		return true;
	}

	/** The 32-byte encoding: y canonical, the top bit the parity of x (ref10 ge_tobytes). */
	void GeToBytes(const FGeP2& H, uint8* S)
	{
		const FFe Recip = FeInvert(H.Z);
		const FFe x = FeMul(H.X, Recip);
		const FFe y = FeMul(H.Y, Recip);
		FeToBytes(y, S);
		if (FeIsNegative(x)) S[31] ^= 0x80;
	}

	/** The 256-bit little-endian scalar as signed digits in {0, +-1, +-3, ..., +-15} (ref10's slide). */
	void Slide(const uint8* A, int8* R)
	{
		for (int32 i = 0; i < 256; ++i) R[i] = int8(1 & (A[i >> 3] >> (i & 7)));
		for (int32 i = 0; i < 256; ++i)
		{
			if (R[i] == 0) continue;
			for (int32 b = 1; b <= 6 && i + b < 256; ++b)
			{
				if (R[i + b] == 0) continue;
				const int32 Shifted = int32(R[i + b]) * (1 << b);
				if (R[i] + Shifted <= 15)
				{
					R[i] = int8(R[i] + Shifted);
					R[i + b] = 0;
				}
				else if (R[i] - Shifted >= -15)
				{
					R[i] = int8(R[i] - Shifted);
					for (int32 k = i + b; k < 256; ++k)
					{
						if (R[k] == 0)
						{
							R[k] = 1;
							break;
						}
						R[k] = 0;
					}
				}
				else
				{
					break;
				}
			}
		}
	}

	/** A, 3A, 5A, ..., 15A, ready to add. */
	void OddMultiples(const FGeP3& A, FGeCached Out[8])
	{
		Out[0] = P3ToCached(A);
		const FGeP3 A2 = P1P1ToP3(P2Dbl(P3ToP2(A)));
		for (int32 i = 1; i < 8; ++i)
		{
			Out[i] = P3ToCached(P1P1ToP3(GeAdd(A2, Out[i - 1])));
		}
	}

	struct FBaseTable
	{
		FGeCached Multiples[8];
		FBaseTable()
		{
			// B's encoding: y = 4/5, x even.
			uint8 Encoded[32];
			Encoded[0] = 0x58;
			for (int32 i = 1; i < 32; ++i) Encoded[i] = 0x66;
			FGeP3 NegB;
			const bool bOk = GeFromBytesNegateVartime(Encoded, NegB);
			check(bOk);
			const FGeP3 B = {FeNeg(NegB.X), NegB.Y, NegB.Z, FeNeg(NegB.T)};
			OddMultiples(B, Multiples);
		}
	};

	const FBaseTable& BaseTable()
	{
		static const FBaseTable T;
		return T;
	}

	/** [a]A + [b]B, B the base point, a and b 32-byte little-endian scalars (ref10 ge_double_scalarmult_vartime). */
	FGeP2 DoubleScalarMultVartime(const uint8* A, const FGeP3& BigA, const uint8* B)
	{
		int8 ASlide[256], BSlide[256];
		Slide(A, ASlide);
		Slide(B, BSlide);
		FGeCached AI[8];
		OddMultiples(BigA, AI);
		const FGeCached* BI = BaseTable().Multiples;

		FGeP2 R = P2Zero();
		int32 i = 255;
		while (i >= 0 && ASlide[i] == 0 && BSlide[i] == 0) --i;
		for (; i >= 0; --i)
		{
			FGeP1P1 T = P2Dbl(R);
			if (ASlide[i] > 0)
			{
				T = GeAdd(P1P1ToP3(T), AI[ASlide[i] / 2]);
			}
			else if (ASlide[i] < 0)
			{
				T = GeSub(P1P1ToP3(T), AI[(-ASlide[i]) / 2]);
			}
			if (BSlide[i] > 0)
			{
				T = GeAdd(P1P1ToP3(T), BI[BSlide[i] / 2]);
			}
			else if (BSlide[i] < 0)
			{
				T = GeSub(P1P1ToP3(T), BI[(-BSlide[i]) / 2]);
			}
			R = P1P1ToP2(T);
		}
		return R;
	}

	/** L, the order of the base point, little-endian. */
	const uint8 GroupOrder[32] = {
		0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7, 0xa2, 0xde, 0xf9, 0xde, 0x14,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};

	/** x mod L for a 64-byte little-endian x, as 32 bytes little-endian. Bit by bit from the top: r = 2r + bit, minus L when r reaches L. */
	void ReduceModL(const uint8 X[64], uint8 Out[32])
	{
		uint32 R[8] = {};
		uint32 L[8];
		for (int32 w = 0; w < 8; ++w)
		{
			L[w] = uint32(GroupOrder[4 * w]) | (uint32(GroupOrder[4 * w + 1]) << 8) | (uint32(GroupOrder[4 * w + 2]) << 16) | (uint32(GroupOrder[4 * w + 3]) << 24);
		}
		for (int32 Bit = 511; Bit >= 0; --Bit)
		{
			uint32 Carry = uint32((X[Bit >> 3] >> (Bit & 7)) & 1);
			for (int32 w = 0; w < 8; ++w)
			{
				const uint32 Next = R[w] >> 31;
				R[w] = (R[w] << 1) | Carry;
				Carry = Next;
			}
			bool bGeq = true;
			for (int32 w = 7; w >= 0; --w)
			{
				if (R[w] != L[w])
				{
					bGeq = R[w] > L[w];
					break;
				}
			}
			if (bGeq)
			{
				int64 Borrow = 0;
				for (int32 w = 0; w < 8; ++w)
				{
					const int64 D = int64(R[w]) - int64(L[w]) - Borrow;
					Borrow = D < 0 ? 1 : 0;
					R[w] = uint32(uint64(D + Borrow * (int64(1) << 32)));
				}
			}
		}
		for (int32 w = 0; w < 8; ++w)
		{
			Out[4 * w] = uint8(R[w]);
			Out[4 * w + 1] = uint8(R[w] >> 8);
			Out[4 * w + 2] = uint8(R[w] >> 16);
			Out[4 * w + 3] = uint8(R[w] >> 24);
		}
	}
}

namespace SvEd25519
{
	bool IsCanonicalScalar(const uint8 S[32])
	{
		for (int32 i = 31; i >= 0; --i)
		{
			if (S[i] < GroupOrder[i]) return true;
			if (S[i] > GroupOrder[i]) return false;
		}
		return false; // equal to L
	}

	bool Verify(const uint8 Signature[64], const uint8* Message, int64 Len, const uint8 PublicKey[32])
	{
		// The hash buffer (64 + Len bytes) is int32-sized.
		if (Signature == nullptr || PublicKey == nullptr || Len < 0 || Len > int64(MAX_int32) - 64 || (Message == nullptr && Len != 0)) return false;

		// 0 <= S < L (OpenSSL); this also covers ref10's (sig[63] & 224) == 0.
		if (!IsCanonicalScalar(Signature + 32)) return false;

		FGeP3 NegA;
		if (!GeFromBytesNegateVartime(PublicKey, NegA)) return false;

		// k = SHA-512(R || A || M) mod L.
		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(64 + Len);
		FMemory::Memcpy(Buffer.GetData(), Signature, 32);
		FMemory::Memcpy(Buffer.GetData() + 32, PublicKey, 32);
		if (Len > 0) FMemory::Memcpy(Buffer.GetData() + 64, Message, Len);
		uint8 Hram[64];
		SvCrypto::Sha512(Buffer.GetData(), Buffer.Num(), Hram);
		uint8 K[32];
		ReduceModL(Hram, K);

		// [k](-A) + [S]B must encode to R.
		uint8 Check[32];
		GeToBytes(DoubleScalarMultVartime(K, NegA, Signature + 32), Check);
		int32 Diff = 0;
		for (int32 i = 0; i < 32; ++i) Diff |= Check[i] ^ Signature[i];
		return Diff == 0;
	}
}
