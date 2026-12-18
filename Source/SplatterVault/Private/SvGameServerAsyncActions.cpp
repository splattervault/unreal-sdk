// Copyright (c) SplatterVault. Licensed under the MIT License.

#include "SvGameServerAsyncActions.h"

#include "SvPlayerToken.h"

USvVerifyPlayerTokenAsyncAction* USvVerifyPlayerTokenAsyncAction::VerifyPlayerToken(UObject* WorldContextObject, const FString& InBaseUrl, int32 InGameId, const FString& InToken)
{
	USvVerifyPlayerTokenAsyncAction* Action = NewObject<USvVerifyPlayerTokenAsyncAction>();
	Action->BaseUrl = InBaseUrl;
	Action->GameId = InGameId;
	Action->Token = InToken;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void USvVerifyPlayerTokenAsyncAction::Activate()
{
	TWeakObjectPtr<USvVerifyPlayerTokenAsyncAction> Weak(this);
	FSvPlayerTokenVerifier::Get(BaseUrl)->Verify(Token, FString::FromInt(GameId)).Next([Weak](const TSvResult<FSvPlayerTokenClaims>& R)
	{
		USvVerifyPlayerTokenAsyncAction* A = Weak.Get();
		if (!A) return;
		if (R.IsOk()) A->OnVerified.Broadcast(R.GetValue());
		else A->OnFailed.Broadcast(R.GetError());
		A->SetReadyToDestroy();
	});
}
