// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "SvPlayerToken.h"
#include "SvTypes.h"
#include "SvGameServerAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSvPlayerTokenVerifiedPin, const FSvPlayerTokenClaims&, Claims);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSvPlayerTokenFailedPin, const FSvError&, Error);

/**
 * Checks a player's token on a game server, offline, with SplatterVault's public keys (no API key). On Verified
 * carries the token's claims (Claims.Sub is the player's id); On Failed carries an Error: token_invalid (not a
 * genuine token for this game), token_expired (the player signs in again) or keys_unavailable (try again shortly).
 * Act on Error.Code, never on Error.Message. Both pins fire on the game thread.
 */
UCLASS()
class SPLATTERVAULT_API USvVerifyPlayerTokenAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	/** The token's claims. */
	UPROPERTY(BlueprintAssignable)
	FSvPlayerTokenVerifiedPin OnVerified;

	/** The token was refused, or its keys could not be fetched. */
	UPROPERTY(BlueprintAssignable)
	FSvPlayerTokenFailedPin OnFailed;

	/**
	 * Verifies Token for Game Id. Base Url is the API (empty: https://splattervault.com/rest); the keys are fetched from
	 * it once and kept.
	 */
	UFUNCTION(BlueprintCallable, Category = "SplatterVault|Game Server", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Verify Player Token (SplatterVault)"))
	static USvVerifyPlayerTokenAsyncAction* VerifyPlayerToken(UObject* WorldContextObject, const FString& BaseUrl, int32 GameId, const FString& Token);

	virtual void Activate() override;

private:
	FString BaseUrl;
	int32 GameId = 0;
	FString Token;
};
