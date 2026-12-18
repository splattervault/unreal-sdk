// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/**
 * Ed25519 signature verification (RFC 8032 section 5.1.7) for the offline player-token verifier. It accepts exactly
 * what OpenSSL's ossl_ed25519_verify accepts (Node's crypto.verify): S must be below L (full comparison), A is decoded
 * as ref10 does (y mod p, no small-order check) and hashed as given, the equation is cofactorless and R is compared
 * as bytes. Public data only: nothing here is constant time.
 */
namespace SvEd25519
{
	/** True when Signature (R then S, 64 bytes) signs Message under PublicKey (32 bytes). Malformed input is false. */
	bool Verify(const uint8 Signature[64], const uint8* Message, int64 Len, const uint8 PublicKey[32]);

	/** True when the 32-byte little-endian number at S is below L (the group order). */
	bool IsCanonicalScalar(const uint8 S[32]);
}
