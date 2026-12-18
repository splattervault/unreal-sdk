// Copyright (c) SplatterVault. Licensed under the MIT License.

// Node's gameServer/tls.ts as Unity preview.9's GameServerTls / GameServerTlsWatcher carry it. Unity wins where they
// differ: the certificate and key must be the same key type with the same public key (parsed from DER, no crypto), a
// mismatched pair is read once more, and a key with no embedded public part is returned unchecked when two reads agree.

#include "SvGameServerTls.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"

namespace
{
	const TCHAR* const CertEnv = TEXT("SV_TLS_CERT_FILE");
	const TCHAR* const KeyEnv = TEXT("SV_TLS_KEY_FILE");

	FString ProcessEnv(const TCHAR* Name)
	{
		return FPlatformMisc::GetEnvironmentVariable(Name);
	}

	FString EnvText(const TFunction<FString(const TCHAR*)>& GetEnv, const TCHAR* Name)
	{
		const FString V = GetEnv ? GetEnv(Name) : FString();
		return V.TrimStartAndEnd().IsEmpty() ? FString() : V;
	}

	FSvError Fail(const TCHAR* Code, const FString& Message)
	{
		FSvError E;
		E.Status = 0;
		E.Code = Code;
		E.Message = Message;
		return E;
	}

	// ---- PEM ----

	struct FPem
	{
		FString Label;
		TArray<uint8> Der;
		bool bValid = true;
	};

	bool IsLabelChar(TCHAR C)
	{
		return (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9') || C == ' ';
	}

	TArray<FPem> PemBlocks(const FString& Text, const TCHAR* OnlyLabel)
	{
		TArray<FPem> Out;
		const FString Begin = TEXT("-----BEGIN ");
		int32 From = 0;
		while (true)
		{
			const int32 B = Text.Find(Begin, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
			if (B == INDEX_NONE) break;
			const int32 LabelStart = B + Begin.Len();
			int32 LabelEnd = LabelStart;
			while (LabelEnd < Text.Len() && IsLabelChar(Text[LabelEnd])) ++LabelEnd;
			if (LabelEnd == LabelStart || Text.Mid(LabelEnd, 5) != TEXT("-----"))
			{
				From = B + 1;
				continue;
			}
			const FString Label = Text.Mid(LabelStart, LabelEnd - LabelStart);
			const FString End = TEXT("-----END ") + Label + TEXT("-----");
			const int32 BodyStart = LabelEnd + 5;
			const int32 E = Text.Find(End, ESearchCase::CaseSensitive, ESearchDir::FromStart, BodyStart);
			if (E == INDEX_NONE)
			{
				From = B + 1;
				continue;
			}
			From = E + End.Len();
			if (OnlyLabel && Label != OnlyLabel) continue;
			FString B64;
			for (int32 i = BodyStart; i < E; ++i)
			{
				const TCHAR C = Text[i];
				if (C != ' ' && C != '\t' && C != '\r' && C != '\n') B64.AppendChar(C);
			}
			FPem P;
			P.Label = Label;
			P.bValid = FBase64::Decode(B64, P.Der);
			Out.Add(MoveTemp(P));
		}
		return Out;
	}

	// ---- DER reader ----

	struct FDerItem
	{
		int32 Tag = 0;
		TArray<uint8> Value;
	};

	/** A cursor over a DER byte range; every read can fail (bOk false), after which all reads fail. */
	class FDer
	{
	public:
		explicit FDer(const TArray<uint8>& InData) : Data(InData) {}

		bool HasMore() const { return bOk && Pos < Data.Num(); }
		int32 PeekTag() const { return Pos < Data.Num() ? Data[Pos] : -1; }
		bool Ok() const { return bOk; }

		FDerItem Next()
		{
			FDerItem Item;
			if (!bOk || Pos >= Data.Num()) { bOk = false; return Item; }
			const int32 Tag = Data[Pos++];
			if ((Tag & 0x1F) == 0x1F || Pos >= Data.Num()) { bOk = false; return Item; }
			int32 Len = Data[Pos++];
			if (Len >= 0x80)
			{
				const int32 N = Len & 0x7F;
				if (N == 0 || N > 3 || Pos + N > Data.Num()) { bOk = false; return Item; }
				Len = 0;
				for (int32 i = 0; i < N; ++i) Len = (Len << 8) | Data[Pos++];
			}
			if (Len < 0 || Pos + Len > Data.Num()) { bOk = false; return Item; }
			Item.Tag = Tag;
			Item.Value.Append(Data.GetData() + Pos, Len);
			Pos += Len;
			return Item;
		}

		/** The next item, which must have this tag. */
		FDerItem Expect(int32 Tag)
		{
			FDerItem Item = Next();
			if (bOk && Item.Tag != Tag) bOk = false;
			return Item;
		}

	private:
		const TArray<uint8>& Data;
		int32 Pos = 0;
		bool bOk = true;
	};

	TArray<uint8> Slice(const TArray<uint8>& Src, int32 Start)
	{
		TArray<uint8> R;
		if (Start < Src.Num()) R.Append(Src.GetData() + Start, Src.Num() - Start);
		return R;
	}

	TArray<uint8> TrimZeros(const TArray<uint8>& V)
	{
		int32 I = 0;
		while (I < V.Num() - 1 && V[I] == 0) ++I;
		return Slice(V, I);
	}

	FString OidString(const TArray<uint8>& V)
	{
		if (V.Num() == 0) return FString();
		FString S = FString::Printf(TEXT("%d.%d"), V[0] / 40, V[0] % 40);
		uint64 Acc = 0;
		for (int32 i = 1; i < V.Num(); ++i)
		{
			Acc = (Acc << 7) | (V[i] & 0x7F);
			if ((V[i] & 0x80) == 0) { S += FString::Printf(TEXT(".%llu"), Acc); Acc = 0; }
		}
		return S;
	}

	const TCHAR* const OidEc = TEXT("1.2.840.10045.2.1");
	const TCHAR* const OidRsa = TEXT("1.2.840.113549.1.1.1");

	enum class EKeyKind { Ec, Rsa };

	struct FPublicPart
	{
		EKeyKind Kind = EKeyKind::Ec;
		bool bHasPublic = false;
		TArray<uint8> Public; // EC: the point; RSA: the modulus without leading zeros
	};

	/** The public key of a certificate. False when the DER is malformed or the key type unsupported. */
	bool ParseCertificateKey(const TArray<uint8>& CertDer, FPublicPart& Out, FString& Why)
	{
		FDer Root(CertDer);
		const FDerItem Cert = Root.Expect(0x30);
		FDer CertBody(Cert.Value);
		const FDerItem Tbs = CertBody.Expect(0x30);
		FDer Body(Tbs.Value);
		if (Body.PeekTag() == 0xA0) Body.Next();   // version
		for (int32 i = 0; i < 5; ++i) Body.Next(); // serial, signature, issuer, validity, subject
		const FDerItem SpkiItem = Body.Expect(0x30);
		if (!Root.Ok() || !CertBody.Ok() || !Body.Ok()) { Why = TEXT("malformed DER"); return false; }
		FDer Spki(SpkiItem.Value);
		const FDerItem AlgItem = Spki.Expect(0x30);
		FDer Alg(AlgItem.Value);
		const FString Oid = OidString(Alg.Expect(0x06).Value);
		const FDerItem Bits = Spki.Expect(0x03);
		if (!Spki.Ok() || !Alg.Ok() || Bits.Value.Num() < 1) { Why = TEXT("malformed DER"); return false; }
		const TArray<uint8> Key = Slice(Bits.Value, 1);
		if (Oid == OidEc)
		{
			Out.Kind = EKeyKind::Ec;
			Out.bHasPublic = true;
			Out.Public = Key;
			return true;
		}
		if (Oid == OidRsa)
		{
			FDer RsaRoot(Key);
			const FDerItem Rsa = RsaRoot.Expect(0x30);
			FDer RsaBody(Rsa.Value);
			const FDerItem Modulus = RsaBody.Expect(0x02);
			if (!RsaRoot.Ok() || !RsaBody.Ok()) { Why = TEXT("malformed DER"); return false; }
			Out.Kind = EKeyKind::Rsa;
			Out.bHasPublic = true;
			Out.Public = TrimZeros(Modulus.Value);
			return true;
		}
		Why = TEXT("unsupported certificate key type ") + Oid;
		return false;
	}

	// ECPrivateKey ::= SEQUENCE { version, privateKey OCTET STRING, [0] parameters, [1] BIT STRING publicKey }
	bool ParseEcPrivateKey(const TArray<uint8>& Der, FPublicPart& Out, FString& Why)
	{
		FDer Root(Der);
		const FDerItem Seq = Root.Expect(0x30);
		FDer Body(Seq.Value);
		Body.Expect(0x02);
		Body.Expect(0x04);
		Out.Kind = EKeyKind::Ec;
		while (Body.HasMore())
		{
			const FDerItem Item = Body.Next();
			if (!Body.Ok() || Item.Tag != 0xA1) continue;
			FDer Inner(Item.Value);
			const FDerItem Bits = Inner.Expect(0x03);
			if (Inner.Ok() && Bits.Value.Num() > 1)
			{
				Out.bHasPublic = true;
				Out.Public = Slice(Bits.Value, 1);
			}
		}
		if (!Root.Ok() || !Body.Ok()) { Why = TEXT("malformed DER"); return false; }
		return true;
	}

	// RSAPrivateKey ::= SEQUENCE { version, modulus, publicExponent, ... }
	bool ParseRsaPrivateKey(const TArray<uint8>& Der, FPublicPart& Out, FString& Why)
	{
		FDer Root(Der);
		const FDerItem Seq = Root.Expect(0x30);
		FDer Body(Seq.Value);
		Body.Expect(0x02);
		const FDerItem Modulus = Body.Expect(0x02);
		if (!Root.Ok() || !Body.Ok()) { Why = TEXT("malformed DER"); return false; }
		Out.Kind = EKeyKind::Rsa;
		Out.bHasPublic = true;
		Out.Public = TrimZeros(Modulus.Value);
		return true;
	}

	bool ParsePrivateKey(const FPem& Key, FPublicPart& Out, FString& Why)
	{
		if (Key.Label == TEXT("EC PRIVATE KEY")) return ParseEcPrivateKey(Key.Der, Out, Why);
		if (Key.Label == TEXT("RSA PRIVATE KEY")) return ParseRsaPrivateKey(Key.Der, Out, Why);
		// PKCS#8: SEQUENCE { INTEGER version, SEQUENCE { OID algorithm, parameters }, OCTET STRING privateKey }
		FDer Root(Key.Der);
		const FDerItem Seq = Root.Expect(0x30);
		FDer Info(Seq.Value);
		Info.Expect(0x02);
		const FDerItem AlgSeq = Info.Expect(0x30);
		FDer Alg(AlgSeq.Value);
		const FString Oid = OidString(Alg.Expect(0x06).Value);
		const FDerItem Inner = Info.Expect(0x04);
		if (!Root.Ok() || !Info.Ok() || !Alg.Ok()) { Why = TEXT("malformed DER"); return false; }
		if (Oid == OidEc) return ParseEcPrivateKey(Inner.Value, Out, Why);
		if (Oid == OidRsa) return ParseRsaPrivateKey(Inner.Value, Out, Why);
		Why = TEXT("unsupported private key type ") + Oid;
		return false;
	}

	// ---- load ----

	struct FRead
	{
		TArray<uint8> Cert;
		TArray<uint8> Key;
		FDateTime CertModified;
		FDateTime KeyModified;
		bool SameAs(const FRead& O) const { return Cert == O.Cert && Key == O.Key; }
	};

	enum class EVerdict { Match, Mismatch, Unverified };

	struct FCheck
	{
		EVerdict Result = EVerdict::Mismatch;
		FSvTlsMaterial Material;
		FSvError Error;
	};

	FString BytesToString(const TArray<uint8>& Bytes)
	{
		const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()), Bytes.Num());
		return FString(Conv.Length(), Conv.Get());
	}

	/** Reads a whole file without the engine logging a warning for a missing one. */
	bool ReadSilently(const FString& Path, TArray<uint8>& Out)
	{
		const TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
		if (!Reader) return false;
		const int64 Size = Reader->TotalSize();
		if (Size < 0 || Size > 16 * 1024 * 1024) return false;
		Out.SetNumUninitialized(static_cast<int32>(Size));
		if (Size > 0) Reader->Serialize(Out.GetData(), Size);
		return !Reader->IsError();
	}

	bool ReadOne(const FString& Path, const TCHAR* What, const TCHAR* EnvName, const FSvGameServerTls::FReadBytes& ReadBytes, TArray<uint8>& Out, FSvError& Error)
	{
		const bool bOk = ReadBytes ? ReadBytes(Path, Out) : ReadSilently(Path, Out);
		if (!bOk)
		{
			Error = Fail(TEXT("tls_unreadable"), FString::Printf(TEXT("cannot read the TLS %s %s (%s)"), What, *Path, EnvName));
		}
		return bOk;
	}

	bool ReadBoth(const FSvTlsFiles& Files, const FSvGameServerTls::FReadBytes& ReadBytes, FRead& Out, FSvError& Error)
	{
		// The modification times are taken first: a renewal during the read then shows up as a later change.
		Out.CertModified = IFileManager::Get().GetTimeStamp(*Files.CertFile);
		Out.KeyModified = IFileManager::Get().GetTimeStamp(*Files.KeyFile);
		return ReadOne(Files.CertFile, TEXT("certificate"), CertEnv, ReadBytes, Out.Cert, Error)
			&& ReadOne(Files.KeyFile, TEXT("private key"), KeyEnv, ReadBytes, Out.Key, Error);
	}

	FCheck Invalid(const FSvTlsFiles& Files, const FString& Why)
	{
		FCheck C;
		C.Result = EVerdict::Mismatch;
		C.Error = Fail(TEXT("tls_invalid"), Files.CertFile + TEXT(" and ") + Files.KeyFile + TEXT(" are not a certificate and its private key: ") + Why);
		return C;
	}

	FCheck Verify(const FRead& Read, const FSvTlsFiles& Files)
	{
		const FString CertPem = BytesToString(Read.Cert);
		const FString KeyPem = BytesToString(Read.Key);

		const TArray<FPem> Certs = PemBlocks(CertPem, TEXT("CERTIFICATE"));
		if (Certs.Num() == 0) return Invalid(Files, TEXT("no certificate (PEM CERTIFICATE block) in the certificate file"));
		if (!Certs[0].bValid) return Invalid(Files, TEXT("the certificate is not valid base64"));

		const FPem* Key = nullptr;
		const TArray<FPem> KeyBlocks = PemBlocks(KeyPem, nullptr);
		for (const FPem& P : KeyBlocks)
		{
			if (P.Label == TEXT("PRIVATE KEY") || P.Label == TEXT("EC PRIVATE KEY") || P.Label == TEXT("RSA PRIVATE KEY")) { Key = &P; break; }
			if (P.Label == TEXT("ENCRYPTED PRIVATE KEY")) return Invalid(Files, TEXT("the private key is encrypted; SplatterVault's keys are not"));
		}
		if (!Key) return Invalid(Files, TEXT("no unencrypted private key (PEM PRIVATE KEY block) in the key file"));
		if (!Key->bValid) return Invalid(Files, TEXT("the private key is not valid base64"));

		FString Why;
		FPublicPart CertKey;
		if (!ParseCertificateKey(Certs[0].Der, CertKey, Why)) return Invalid(Files, Why);
		FPublicPart PrivKey;
		if (!ParsePrivateKey(*Key, PrivKey, Why)) return Invalid(Files, Why);
		if (CertKey.Kind != PrivKey.Kind) return Invalid(Files, TEXT("the key type of the certificate and of the private key differ"));

		FCheck C;
		C.Material.CertFile = Files.CertFile;
		C.Material.KeyFile = Files.KeyFile;
		C.Material.CertPem = CertPem;
		C.Material.KeyPem = KeyPem;
		C.Material.CertModified = Read.CertModified;
		C.Material.KeyModified = Read.KeyModified;
		if (!PrivKey.bHasPublic)
		{
			C.Result = EVerdict::Unverified;
			return C;
		}
		if (CertKey.Public != PrivKey.Public) return Invalid(Files, TEXT("the private key does not belong to the certificate"));
		C.Result = EVerdict::Match;
		return C;
	}

	FSvError NotConfigured(const FString& Cert, const FString& Key)
	{
		const bool NoCert = Cert.IsEmpty(), NoKey = Key.IsEmpty();
		const FString Missing = NoCert && NoKey ? FString(TEXT("SV_TLS_CERT_FILE and SV_TLS_KEY_FILE are")) : (NoCert ? FString(TEXT("SV_TLS_CERT_FILE is")) : FString(TEXT("SV_TLS_KEY_FILE is")));
		return Fail(TEXT("tls_not_configured"), Missing + TEXT(" not set: this server has no TLS certificate. SplatterVault sets SV_TLS_CERT_FILE and SV_TLS_KEY_FILE for a game with Browser players (secure WebSockets) turned on, once the server's certificate is issued. Outside SplatterVault, pass your own certificate files or serve plain ws:// (check TlsFiles first)."));
	}
}

bool FSvGameServerTls::TlsFiles(FSvTlsFiles& Out)
{
	return TlsFiles(Out, ProcessEnv);
}

bool FSvGameServerTls::TlsFiles(FSvTlsFiles& Out, const TFunction<FString(const TCHAR*)>& GetEnv)
{
	const FString Cert = EnvText(GetEnv, CertEnv);
	const FString Key = EnvText(GetEnv, KeyEnv);
	if (Cert.IsEmpty() || Key.IsEmpty()) return false;
	Out.CertFile = Cert;
	Out.KeyFile = Key;
	return true;
}

TSvResult<FSvTlsMaterial> FSvGameServerTls::LoadTls()
{
	return LoadTls(ProcessEnv);
}

TSvResult<FSvTlsMaterial> FSvGameServerTls::LoadTls(const TFunction<FString(const TCHAR*)>& GetEnv)
{
	FSvTlsFiles Files;
	if (!TlsFiles(Files, GetEnv))
	{
		return TSvResult<FSvTlsMaterial>::Fail(NotConfigured(EnvText(GetEnv, CertEnv), EnvText(GetEnv, KeyEnv)));
	}
	return LoadTls(Files);
}

TSvResult<FSvTlsMaterial> FSvGameServerTls::LoadTls(const FSvTlsFiles& Files, const FReadBytes& ReadBytes)
{
	FSvError Error;
	FRead First;
	if (!ReadBoth(Files, ReadBytes, First, Error)) return TSvResult<FSvTlsMaterial>::Fail(Error);
	FCheck Outcome = Verify(First, Files);
	if (Outcome.Result == EVerdict::Match) return TSvResult<FSvTlsMaterial>::Ok(MoveTemp(Outcome.Material));

	// The two reads may have met a renewal between them (the old certificate, the new key): read both once more.
	FRead Second;
	if (!ReadBoth(Files, ReadBytes, Second, Error)) return TSvResult<FSvTlsMaterial>::Fail(Error);
	FCheck Again = Verify(Second, Files);
	if (Again.Result == EVerdict::Match) return TSvResult<FSvTlsMaterial>::Ok(MoveTemp(Again.Material));
	if (Again.Result == EVerdict::Unverified)
	{
		if (Outcome.Result == EVerdict::Unverified && First.SameAs(Second)) return TSvResult<FSvTlsMaterial>::Ok(MoveTemp(Again.Material));
		return TSvResult<FSvTlsMaterial>::Fail(Fail(TEXT("tls_invalid"), Files.CertFile + TEXT(" and ") + Files.KeyFile + TEXT(" changed while they were read, and the key holds no public part to check against the certificate.")));
	}
	return TSvResult<FSvTlsMaterial>::Fail(Again.Error);
}

bool FSvGameServerTls::TryLoadTls(FSvTlsMaterial& Out, FSvError* OutError)
{
	const TSvResult<FSvTlsMaterial> R = LoadTls();
	if (R.IsOk()) { Out = R.GetValue(); return true; }
	if (OutError) *OutError = R.GetError();
	return false;
}

bool FSvGameServerTls::TryLoadTls(FSvTlsMaterial& Out, const FSvTlsFiles& Files, FSvError* OutError)
{
	const TSvResult<FSvTlsMaterial> R = LoadTls(Files);
	if (R.IsOk()) { Out = R.GetValue(); return true; }
	if (OutError) *OutError = R.GetError();
	return false;
}

// ---- watcher ----

FSvTlsWatcher::FSvTlsWatcher(double InPollSeconds, TFunction<void(const FSvTlsMaterial&)> InOnChange)
	: PollSeconds(FMath::Max(0.1, InPollSeconds)), OnChange(MoveTemp(InOnChange))
{
	bHasFiles = FSvGameServerTls::TlsFiles(Files);
}

FSvTlsWatcher::FSvTlsWatcher(double InPollSeconds, TFunction<void(const FSvTlsMaterial&)> InOnChange, const FSvTlsFiles& InFiles)
	: PollSeconds(FMath::Max(0.1, InPollSeconds)), OnChange(MoveTemp(InOnChange)), bHasFiles(true), Files(InFiles)
{
}

FSvTlsWatcher::~FSvTlsWatcher()
{
	Stop();
}

bool FSvTlsWatcher::Start()
{
	if (bRunning) return true;
	if (!bHasFiles)
	{
		LastError = Fail(TEXT("tls_not_configured"), TEXT("SV_TLS_CERT_FILE and SV_TLS_KEY_FILE are not set: this server has no TLS certificate."));
		return false;
	}
	bRunning = true;
	const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(Files);
	if (R.IsOk())
	{
		Current = R.GetValue();
		LastError = FSvError();
	}
	else
	{
		LastError = R.GetError();
	}
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float)
	{
		Poll();
		return true;
	}), static_cast<float>(PollSeconds));
	return true;
}

void FSvTlsWatcher::Stop()
{
	bRunning = false;
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
}

void FSvTlsWatcher::Poll()
{
	if (!bRunning || !bHasFiles) return;
	// The files are tiny: read them every poll and compare the content. A renewal that keeps the old modification time
	// and size (cp -p, rsync -t, coarse timestamps) is still seen.
	const TSvResult<FSvTlsMaterial> R = FSvGameServerTls::LoadTls(Files);
	if (R.IsError())
	{
		// Keep the old pair, try again on the next poll (a renewal may be half written).
		LastError = R.GetError();
		return;
	}
	LastError = FSvError();
	if (!Current.CertPem.IsEmpty() && Current.CertPem == R.GetValue().CertPem && Current.KeyPem == R.GetValue().KeyPem)
	{
		Current.CertModified = R.GetValue().CertModified;
		Current.KeyModified = R.GetValue().KeyModified;
		return;
	}
	Current = R.GetValue();
	if (OnChange) OnChange(Current);
}
