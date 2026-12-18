// Copyright (c) SplatterVault. Licensed under the MIT License.

// Tests for SHA-512 and the Ed25519 verifier: FIPS 180-4 vectors, RFC 8032 section 7.1, OpenSSL's verdicts on 270 edge
// cases (Fixtures/ed25519-openssl.json, made by Node's crypto.verify), and the S + L twin.

#include "Tests/SvTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SvCrypto.h"
#include "SvEd25519.h"

namespace
{
	TArray<uint8> FromHex(const FString& Hex)
	{
		TArray<uint8> Out;
		for (int32 i = 0; i + 1 < Hex.Len(); i += 2)
		{
			Out.Add(uint8(FParse::HexDigit(Hex[i]) * 16 + FParse::HexDigit(Hex[i + 1])));
		}
		return Out;
	}

	const TCHAR* const Test1024Message =
		TEXT("08b8b2b733424243760fe426a4b54908632110a66c2f6591eabd3345e3e4eb98fa6e264bf09efe12ee50f8f54e9f77b1e355f6c50544e23fb1433ddf73be84d8")
		TEXT("79de7c0046dc4996d9e773f4bc9efe5738829adb26c81b37c93a1b270b20329d658675fc6ea534e0810a4432826bf58c941efb65d57a338bbd2e26640f89ffbc")
		TEXT("1a858efcb8550ee3a5e1998bd177e93a7363c344fe6b199ee5d02e82d522c4feba15452f80288a821a579116ec6dad2b3b310da903401aa62100ab5d1a36553e")
		TEXT("06203b33890cc9b832f79ef80560ccb9a39ce767967ed628c6ad573cb116dbefefd75499da96bd68a8a97b928a8bbc103b6621fcde2beca1231d206be6cd9ec7")
		TEXT("aff6f6c94fcd7204ed3455c68c83f4a41da4af2b74ef5c53f1d8ac70bdcb7ed185ce81bd84359d44254d95629e9855a94a7c1958d1f8ada5d0532ed8a5aa3fb2")
		TEXT("d17ba70eb6248e594e1a2297acbbb39d502f1a8c6eb6f1ce22b3de1a1f40cc24554119a831a9aad6079cad88425de6bde1a9187ebb6092cf67bf2b13fd65f270")
		TEXT("88d78b7e883c8759d2c4f5c65adb7553878ad575f9fad878e80a0c9ba63bcbcc2732e69485bbc9c90bfbd62481d9089beccf80cfe2df16a2cf65bd92dd597b07")
		TEXT("07e0917af48bbb75fed413d238f5555a7a569d80c3414a8d0859dc65a46128bab27af87a71314f318c782b23ebfe808b82b0ce26401d2e22f04d83d1255dc51a")
		TEXT("ddd3b75a2b1ae0784504df543af8969be3ea7082ff7fc9888c144da2af58429ec96031dbcad3dad9af0dcbaaaf268cb8fcffead94f3c7ca495e056a9b47acdb7")
		TEXT("51fb73e666c6c655ade8297297d07ad1ba5e43f1bca32301651339e22904cc8c42f58c30c04aafdb038dda0847dd988dcda6f3bfd15c4b4c4525004aa06eeff8")
		TEXT("ca61783aacec57fb3d1f92b0fe2fd1a85f6724517b65e614ad6808d6f6ee34dff7310fdc82aebfd904b01e1dc54b2927094b2db68d6f903b68401adebf5a7e08")
		TEXT("d78ff4ef5d63653a65040cf9bfd4aca7984a74d37145986780fc0b16ac451649de6188a7dbdf191f64b5fc5e2ab47b57f7f7276cd419c17a3ca8e1b939ae49e4")
		TEXT("88acba6b965610b5480109c8b17b80e1b7b750dfc7598d5d5011fd2dcc5600a32ef5b52a1ecc820e308aa342721aac0943bf6686b64b2579376504ccc493d97e")
		TEXT("6aed3fb0f9cd71a43dd497f01f17c0e2cb3797aa2a2f256656168e6c496afc5fb93246f6b1116398a346f1a641f3b041e989f7914f90cc2c7fff357876e506b5")
		TEXT("0d334ba77c225bc307ba537152f3f1610e4eafe595f6d9d90d11faa933a15ef1369546868a7f3a45a96768d40fd9d03412c091c6315cf4fde7cb68606937380d")
		"b2eaaa707b4c4185c32eddcdd306705e4dc1ffc872eeee475a64dfac86aba41c0618983f8741c5ef68d3a101e8a3b8cac60c905c15fc910840b94c00a0b9d0";

	struct FRfcVector
	{
		const TCHAR* Name;
		const TCHAR* Key;
		const TCHAR* Msg;
		const TCHAR* Sig;
	};

	FString FixturePath(const TCHAR* Name)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SplatterVault"));
		return Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Source/SplatterVault/Private/Tests/Fixtures") / Name : FString();
	}

	bool Verify(const TArray<uint8>& Sig, const TArray<uint8>& Msg, const TArray<uint8>& Key)
	{
		if (Sig.Num() != 64 || Key.Num() != 32) return false;
		return SvEd25519::Verify(Sig.GetData(), Msg.GetData(), Msg.Num(), Key.GetData());
	}

	TArray<FRfcVector> Rfc8032()
	{
		return {
			{TEXT("TEST 1"), TEXT("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"), TEXT(""), TEXT("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b")},
			{TEXT("TEST 2"), TEXT("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c"), TEXT("72"), TEXT("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00")},
			{TEXT("TEST 3"), TEXT("fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025"), TEXT("af82"), TEXT("6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a")},
			{TEXT("TEST 1024"), TEXT("278117fc144c72340f67d0f2316e8386ceffbf2b2428c9c51fef7c597f1d426e"), Test1024Message, TEXT("0aab4c900501b3e24d7cdf4663326a3a87df5e4843b2cbdb67cbf6e460fec350aa5371b1508f9f4528ecea23c436d94b5e8fcd4f681e30a6ac00a9704a188a03")},
			{TEXT("TEST SHA(abc)"), TEXT("ec172b93ad5e563bf4932c70e1245034c35467ef2efd4d64ebf819683467e2bf"), TEXT("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"), TEXT("dc2a4459e7369633a52b1bf277839a00201009a3efbf3ecb69bea2186c26b58909351fc9ac90b3ecfdfbc7c66431e0303dca179c138ac17ad9bef1177331a704")},
		};
	}

	FString Sha512Hex(const uint8* Data, int64 Len)
	{
		uint8 Out[64];
		SvCrypto::Sha512(Data, Len, Out);
		return SvCrypto::Hex(TArray<uint8>(Out, 64));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvSha512VectorsTest, "SplatterVault.Unit.Crypto.Sha512Vectors", SV_TEST_FLAGS)
bool FSvSha512VectorsTest::RunTest(const FString& Parameters)
{
	const uint8 Abc[3] = {'a', 'b', 'c'};
	TestEqual(TEXT("abc"), Sha512Hex(Abc, 3), FString(TEXT("ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f")));
	// A negative length (a caller bug) hashes as the empty input instead of reading memory.
	TestEqual(TEXT("negative length is the empty input"), Sha512Hex(Abc, -1), Sha512Hex(nullptr, 0));
	TestEqual(TEXT("empty"), Sha512Hex(nullptr, 0), FString(TEXT("cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e")));
	TArray<uint8> Million;
	Million.Init('a', 1000000);
	TestEqual(TEXT("1,000,000 x a"), Sha512Hex(Million.GetData(), Million.Num()), FString(TEXT("e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973ebde0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b")));
	// FIPS 180-4 padding boundaries: lengths around the 112-byte mark and the 128-byte block.
	const TCHAR* const Edges[][2] = {
		{TEXT("111"), TEXT("9a2a120825c2319867758ec277924f6faa254968bf752046dacdd948d8ad299b10359fd04bfd7d3810b5fa1b16a294236138baff981cbb85248478053ac4d3dd")},
		{TEXT("112"), TEXT("a3722b515ef40c910f2419f6e0da8ca51d410114ce6272faae64045f9e9f630e7fa8dd5a3243c9860b899d148c3da4bc0f9e07454542604d030bb55531fe0d5b")},
		{TEXT("128"), TEXT("e2e22f8422b54b06e35c3ea30a383d1de7a8fbc27992923074103117020d8dd7024c3ecf7d6d1a15a6de5a75ff32fb486b9e8ced4c02ffe05822bf2cb734d0e0")},
	};
	for (const auto& E : Edges)
	{
		TArray<uint8> Data;
		Data.Init('x', FCString::Atoi(E[0]));
		TestEqual(FString::Printf(TEXT("%s x 'x'"), E[0]), Sha512Hex(Data.GetData(), Data.Num()), FString(E[1]));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvEd25519RfcTest, "SplatterVault.Unit.Ed25519.Rfc8032Vectors", SV_TEST_FLAGS)
bool FSvEd25519RfcTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("1023-byte message"), FromHex(Test1024Message).Num(), 1023);
	for (const FRfcVector& V : Rfc8032())
	{
		const TArray<uint8> Key = FromHex(V.Key), Msg = FromHex(V.Msg), Sig = FromHex(V.Sig);
		TestTrue(FString(V.Name), Verify(Sig, Msg, Key));
		// One flipped bit anywhere fails.
		for (int32 Bit = 0; Bit < 512; Bit += 37)
		{
			TArray<uint8> Bad = Sig;
			Bad[Bit >> 3] ^= uint8(1 << (Bit & 7));
			TestFalse(FString::Printf(TEXT("%s signature bit %d"), V.Name, Bit), Verify(Bad, Msg, Key));
		}
		for (int32 Bit = 0; Bit < 256; Bit += 29)
		{
			TArray<uint8> Bad = Key;
			Bad[Bit >> 3] ^= uint8(1 << (Bit & 7));
			TestFalse(FString::Printf(TEXT("%s key bit %d"), V.Name, Bit), Verify(Sig, Msg, Bad));
		}
		if (Msg.Num() > 0)
		{
			TArray<uint8> Bad = Msg;
			Bad.Last() ^= 1;
			TestFalse(FString::Printf(TEXT("%s changed message"), V.Name), Verify(Sig, Bad, Key));
		}
		TArray<uint8> Longer = Msg;
		Longer.Add(0);
		TestFalse(FString::Printf(TEXT("%s longer message"), V.Name), Verify(Sig, Longer, Key));
	}
	// The hash buffer is int32-sized: a length that cannot fit it is refused before anything is allocated.
	const FRfcVector Small = Rfc8032()[1];
	const TArray<uint8> SmallKey = FromHex(Small.Key), SmallMsg = FromHex(Small.Msg), SmallSig = FromHex(Small.Sig);
	TestFalse(TEXT("negative length"), SvEd25519::Verify(SmallSig.GetData(), SmallMsg.GetData(), -1, SmallKey.GetData()));
	TestFalse(TEXT("length MAX_int32 - 63"), SvEd25519::Verify(SmallSig.GetData(), SmallMsg.GetData(), int64(MAX_int32) - 63, SmallKey.GetData()));
	TestFalse(TEXT("length above int32"), SvEd25519::Verify(SmallSig.GetData(), SmallMsg.GetData(), int64(MAX_int32) + 1, SmallKey.GetData()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvEd25519OpenSslTest, "SplatterVault.Unit.Ed25519.OpenSslFixtures", SV_TEST_FLAGS)
bool FSvEd25519OpenSslTest::RunTest(const FString& Parameters)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *FixturePath(TEXT("ed25519-openssl.json"))))
	{
		AddError(TEXT("cannot read ed25519-openssl.json"));
		return false;
	}
	TArray<TSharedPtr<FJsonValue>> Cases;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Cases))
	{
		AddError(TEXT("ed25519-openssl.json is not a JSON array"));
		return false;
	}
	TestTrue(TEXT("270 cases"), Cases.Num() == 270);
	int32 Checked = 0, Accepted = 0;
	for (const TSharedPtr<FJsonValue>& Value : Cases)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Name = Case->GetStringField(TEXT("name"));
		const bool bExpected = Case->GetBoolField(TEXT("ok"));
		const bool bActual = Verify(FromHex(Case->GetStringField(TEXT("sig"))), FromHex(Case->GetStringField(TEXT("msg"))), FromHex(Case->GetStringField(TEXT("pk"))));
		TestEqual(Name, bActual, bExpected);
		++Checked;
		Accepted += bExpected ? 1 : 0;
	}
	AddInfo(FString::Printf(TEXT("checked %d OpenSSL cases (%d accepted)"), Checked, Accepted));
	TestEqual(TEXT("accepted cases"), Accepted, 52);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvEd25519SPlusLTest, "SplatterVault.Unit.Ed25519.RejectsSPlusL", SV_TEST_FLAGS)
bool FSvEd25519SPlusLTest::RunTest(const FString& Parameters)
{
	// L, little-endian. S + k*L signs the same thing in the group, but OpenSSL (Node) refuses any S >= L.
	const TArray<uint8> L = FromHex(TEXT("edd3f55c1a631258d69cf7a2def9de1400000000000000000000000000000010"));
	for (const FRfcVector& V : Rfc8032())
	{
		const TArray<uint8> Key = FromHex(V.Key), Msg = FromHex(V.Msg), Sig = FromHex(V.Sig);
		TestTrue(V.Name, Verify(Sig, Msg, Key));
		TArray<uint8> Twin = Sig;
		for (int32 K = 1; K <= 3; ++K)
		{
			int32 Carry = 0;
			for (int32 i = 0; i < 32; ++i)
			{
				const int32 Sum = Twin[32 + i] + L[i] + Carry;
				Twin[32 + i] = uint8(Sum);
				Carry = Sum >> 8;
			}
			if (K == 1) TestEqual(TEXT("S + L still passes ref10's top-3-bit test"), int32(Twin[63] & 0xe0), 0);
			TestFalse(FString::Printf(TEXT("%s S + %dL"), V.Name, K), Verify(Twin, Msg, Key));
		}
	}
	// The boundary itself.
	TArray<uint8> Edge = L;
	TestFalse(TEXT("S = L"), SvEd25519::IsCanonicalScalar(Edge.GetData()));
	Edge[0] -= 1;
	TestTrue(TEXT("S = L - 1"), SvEd25519::IsCanonicalScalar(Edge.GetData()));
	Edge = L;
	Edge[0] += 1;
	TestFalse(TEXT("S = L + 1"), SvEd25519::IsCanonicalScalar(Edge.GetData()));
	TArray<uint8> Zero;
	Zero.SetNumZeroed(32);
	TestTrue(TEXT("S = 0"), SvEd25519::IsCanonicalScalar(Zero.GetData()));
	TArray<uint8> Ones;
	Ones.Init(0xff, 32);
	TestFalse(TEXT("S = 2^256 - 1"), SvEd25519::IsCanonicalScalar(Ones.GetData()));
	return true;
}

#endif
