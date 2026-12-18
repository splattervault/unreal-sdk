// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SplatterVaultServerClient.h"

#include "SvConstants.h"
#include "SvServerHttp.h"

TSharedPtr<FSplatterVaultServerClient> FSplatterVaultServerClient::Create(const FSvServerClientOptions& Options, FSvError& OutError)
{
	OutError = FSvError();
	FString Why;
	if (!FSvServerClientOptions::Validate(Options, Why))
	{
		OutError = FSvError(0, SvErrorCodes::NotConfigured, Why);
		return nullptr;
	}
	return MakeShareable(new FSplatterVaultServerClient(Options));
}

FSplatterVaultServerClient::FSplatterVaultServerClient(const FSvServerClientOptions& Options)
	: Http(MakeShared<FSvServerHttp>(Options))
	, BaseUrl(FSvServerClientOptions::NormalizedBaseUrl(Options))
	, Transport(Options.Transport)
	, SessionsApi(Http)
	, GamesApi(Http)
	, PoolsApi(Http)
	, RegionsApi(Http)
	, BillingApi(Http)
	, PlayersApi(Http)
	, PlayerDataApi(Http)
	, StoreApi(Http)
{
}

FSplatterVaultServerClient::~FSplatterVaultServerClient()
{
	Http->Kill();
}

TSvFuture<FSvPlayerTokenClaims> FSplatterVaultServerClient::VerifyPlayerToken(const FString& Token, const FString& GameId)
{
	return FSvPlayerTokenVerifier::Get(BaseUrl, Transport)->Verify(Token, GameId);
}

FString FSplatterVaultServerClient::ToString() const
{
	return Http->ToString();
}
#endif
