// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerErrors.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	TSharedPtr<FJsonValue> ParseValue(const FString& Text)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		if (Trimmed.IsEmpty()) return nullptr;
		// FJsonSerializer reads an object or an array at the top level: wrap the text in an array to read any value.
		const FString Wrapped = TEXT("[") + Trimmed + TEXT("]");
		TArray<TSharedPtr<FJsonValue>> Values;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Wrapped);
		if (!FJsonSerializer::Deserialize(Reader, Values) || Values.Num() != 1 || !Values[0].IsValid()) return nullptr;
		return Values[0];
	}

	FString WriteValue(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid() || Value->IsNull()) return TEXT("null");
		TArray<TSharedPtr<FJsonValue>> One;
		One.Add(Value);
		FString Out;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(One, Writer);
		Writer->Close();
		if (Out.Len() >= 2 && Out[0] == TEXT('[') && Out[Out.Len() - 1] == TEXT(']')) return Out.Mid(1, Out.Len() - 2);
		return Out;
	}

	/** The field when it is present and not null. */
	TSharedPtr<FJsonValue> Field(const TSharedPtr<FJsonObject>& Body, const TCHAR* Name)
	{
		const TSharedPtr<FJsonValue> V = Body->TryGetField(Name);
		return V.IsValid() && !V->IsNull() ? V : nullptr;
	}

	bool StringField(const TSharedPtr<FJsonObject>& Body, const TCHAR* Name, FString& Out)
	{
		const TSharedPtr<FJsonValue> V = Body->TryGetField(Name);
		if (!V.IsValid() || V->Type != EJson::String) return false;
		Out = V->AsString();
		return true;
	}

	bool BoolField(const TSharedPtr<FJsonObject>& Body, const TCHAR* Name, bool& Out)
	{
		const TSharedPtr<FJsonValue> V = Body->TryGetField(Name);
		if (!V.IsValid() || V->Type != EJson::Boolean) return false;
		Out = V->AsBool();
		return true;
	}

	/** Unity's DefaultMessage: the code, else "HTTP <status>". */
	FString DefaultMessage(int32 Status, const FString& Code)
	{
		if (!Code.IsEmpty()) return Code;
		return Status > 0 ? FString::Printf(TEXT("HTTP %d"), Status) : FString(TEXT("Request failed."));
	}

	bool AllDigits(const FString& Text)
	{
		if (Text.IsEmpty()) return false;
		for (const TCHAR C : Text)
		{
			if (C < TEXT('0') || C > TEXT('9')) return false;
		}
		return true;
	}
}

namespace SvServerErrors
{
	bool IsJson(const FString& Text)
	{
		return ParseValue(Text).IsValid();
	}

	bool ParseRetryAfter(const FString& Header, const FDateTime& Now, double& OutSeconds)
	{
		const FString Text = Header.TrimStartAndEnd();
		if (Text.IsEmpty()) return false;
		if (AllDigits(Text))
		{
			// Whole seconds, any length (Node /^\d+$/, capped at a day): leading zeros dropped; more than 18 digits
			// cannot fit an int64 and is far beyond the cap anyway.
			int32 First = 0;
			while (First < Text.Len() - 1 && Text[First] == TEXT('0')) ++First;
			const FString Digits = Text.Mid(First);
			const int64 Seconds = Digits.Len() > 18 ? 86400 : FCString::Atoi64(*Digits);
			OutSeconds = (double)FMath::Min<int64>(Seconds, 86400);
			return true;
		}
		FDateTime At;
		if (FDateTime::ParseHttpDate(Text, At))
		{
			OutSeconds = FMath::Max(0.0, (At - Now).GetTotalSeconds());
			return true;
		}
		return false;
	}

	bool ParseRateLimitReset(const FString& Header, const FDateTime& Now, double& OutSeconds)
	{
		const FString Text = Header.TrimStartAndEnd();
		if (Text.Len() < 1 || Text.Len() > 12 || !AllDigits(Text)) return false;
		const int64 Reset = FCString::Atoi64(*Text);
		const double NowSeconds = (double)(Now - FDateTime(1970, 1, 1)).GetTicks() / (double)ETimespan::TicksPerSecond;
		OutSeconds = FMath::Clamp((double)Reset - NowSeconds, 0.0, 86400.0);
		return true;
	}

	FSvError FromAnswer(const FSvHttpResponse& Answer, const FDateTime& Now)
	{
		FString Code, Message, Details, Name, Errors, BuyUrl;
		TSharedPtr<FJsonObject> Body;
		{
			// An HTML error page from a proxy, for example, is never quoted into the message.
			const TSharedPtr<FJsonValue> Parsed = ParseValue(Answer.Body);
			if (Parsed.IsValid() && Parsed->Type == EJson::Object) Body = Parsed->AsObject();
		}
		if (Body.IsValid())
		{
			// Unity SvApiException.FromResponse.
			StringField(Body, TEXT("error"), Code);
			StringField(Body, TEXT("message"), Message);
			if (const TSharedPtr<FJsonValue> D = Field(Body, TEXT("details"))) Details = WriteValue(D);
			if (Code.IsEmpty())
			{
				StringField(Body, TEXT("name"), Name);
				if (const TSharedPtr<FJsonValue> E = Field(Body, TEXT("errors"))) Errors = WriteValue(E);
			}
			StringField(Body, TEXT("buyUrl"), BuyUrl);

			// Unity SvServerHttp.ErrorFromAnswer (Node readErrorBody).
			bool bSuccess = true;
			FString Sentence;
			if (BoolField(Body, TEXT("success"), bSuccess) && !bSuccess && StringField(Body, TEXT("error"), Sentence) && !Body->HasField(TEXT("message")))
			{
				// The API's per-address rate limiter (public routes such as POST /regions/nearest): a sentence, not a code.
				Code.Reset();
				Message = Sentence;
				Details.Reset();
			}
			else
			{
				bool bBanned = false;
				if (Code.IsEmpty() && BoolField(Body, TEXT("banned"), bBanned) && bBanned)
				{
					// The session and billing routes' platform ban: { banned, type, scopes, reason }.
					Code = SvErrorCodes::Banned;
					FString Reason;
					if (StringField(Body, TEXT("reason"), Reason)) Message = Reason;
					else if (!StringField(Body, TEXT("message"), Message)) Message.Reset();
					TSharedRef<FJsonObject> About = MakeShared<FJsonObject>();
					if (Body->HasField(TEXT("type"))) About->SetField(TEXT("type"), Body->TryGetField(TEXT("type")));
					if (Body->HasField(TEXT("scopes"))) About->SetField(TEXT("scopes"), Body->TryGetField(TEXT("scopes")));
					Details = WriteValue(MakeShared<FJsonValueObject>(About));
				}
			}
		}

		FSvError E(Answer.Status, Code, Message.IsEmpty() ? DefaultMessage(Answer.Status, Code) : Message);
		E.DetailsJson = Details;
		E.ErrorName = Name;
		E.ErrorsJson = Errors;
		E.BuyUrl = BuyUrl;
		E.RequestId = Answer.GetHeader(TEXT("x-request-id"));
		double Wait = 0;
		if (ParseRetryAfter(Answer.GetHeader(TEXT("Retry-After")), Now, Wait) ||
			// The per-address rate limiter sends X-RateLimit-Reset (epoch seconds) instead of Retry-After.
			(Answer.Status == 429 && ParseRateLimitReset(Answer.GetHeader(TEXT("X-RateLimit-Reset")), Now, Wait)))
		{
			E.HasRetryAfter = true;
			E.RetryAfterSeconds = (float)Wait;
		}
		return E;
	}

	FSvError NoAnswer(bool bTimeout, double TimeoutSeconds)
	{
		if (bTimeout)
		{
			return FSvError(0, SvErrorCodes::Timeout,
				FString::Printf(TEXT("No answer from SplatterVault within %lld ms."), (long long)FMath::RoundToDouble(TimeoutSeconds * 1000.0)));
		}
		return FSvError(0, SvErrorCodes::NetworkError, TEXT("No answer from SplatterVault (network error)."));
	}

	FSvError Redirect(const FSvHttpResponse& Answer)
	{
		FSvError E(Answer.Status, SvErrorCodes::RedirectNotFollowed,
			FString::Printf(TEXT("The API answered with a redirect (HTTP %d). The SDK never follows redirects (the API key must not travel to another address): check BaseUrl."),
				Answer.Status));
		TSharedRef<FJsonObject> About = MakeShared<FJsonObject>();
		const FString Location = Answer.GetHeader(TEXT("Location"));
		if (Location.IsEmpty()) About->SetField(TEXT("location"), MakeShared<FJsonValueNull>());
		else About->SetStringField(TEXT("location"), Location);
		E.DetailsJson = WriteValue(MakeShared<FJsonValueObject>(About));
		E.RequestId = Answer.GetHeader(TEXT("x-request-id"));
		return E;
	}

	FSvError InvalidResponse(const FSvHttpResponse& Answer)
	{
		FSvError E(Answer.Status, SvErrorCodes::InvalidResponse, FString::Printf(TEXT("The answer (HTTP %d) is not JSON."), Answer.Status));
		E.RequestId = Answer.GetHeader(TEXT("x-request-id"));
		return E;
	}

	FSvError OutcomeUnknownFrom(const FSvError& Conflict)
	{
		// Everything else stays as read (Node's error.with()): the answer's details, name, errors, buyUrl, request id.
		FSvError E = Conflict;
		E.Code = SvErrorCodes::OutcomeUnknown;
		E.Message = TEXT("The write may have been applied by an earlier send (a repeat of it was answered version_conflict). Read the data again.");
		E.OutcomeUnknown = true;
		return E;
	}
}
#endif
