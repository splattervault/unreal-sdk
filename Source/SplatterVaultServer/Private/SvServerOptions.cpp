// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerOptions.h"

namespace
{
	constexpr double GMaxSeconds = 2147483.647; // 2^31 - 1 ms, Unity's and Node's longest timer
	constexpr int32 GMaxAttempts = 21;          // Node: maxRetries 0..20

	bool IsFiniteInRange(double V, double Min, double Max)
	{
		return FMath::IsFinite(V) && V >= Min && V <= Max;
	}

	bool IsLoopbackHost(const FString& LowerHost)
	{
		return LowerHost == TEXT("localhost") || LowerHost == TEXT("127.0.0.1") || LowerHost == TEXT("[::1]");
	}

	bool IsSvHost(const FString& LowerHost)
	{
		static const FString Root = TEXT("splattervault.com");
		return LowerHost == Root || (LowerHost.Len() > Root.Len() + 1 && LowerHost.EndsWith(TEXT(".") + Root));
	}

	bool IsDigits(const FString& S, int32 MaxLen)
	{
		if (S.IsEmpty() || S.Len() > MaxLen) return false;
		for (TCHAR C : S)
		{
			if (C < '0' || C > '9') return false;
		}
		return true;
	}

	/** A well-formed host (or a [bracketed] IPv6 literal): the characters of a name only, so nothing hides in it. */
	bool IsPlainHost(const FString& Host)
	{
		if (Host.IsEmpty()) return false;
		if (Host[0] == '[')
		{
			if (Host.Len() < 3 || Host[Host.Len() - 1] != ']') return false;
			for (int32 I = 1; I < Host.Len() - 1; ++I)
			{
				const TCHAR C = Host[I];
				if (!(FChar::IsHexDigit(C) || C == ':' || C == '.')) return false;
			}
			return true;
		}
		if (Host[0] == '.' || Host[Host.Len() - 1] == '.') return false;
		for (TCHAR C : Host)
		{
			if (!(FChar::IsAlnum(C) && C < 0x80) && C != '-' && C != '.') return false;
		}
		return true;
	}

	/** Splits BaseUrl; false with Err set when it is malformed. Err never repeats the address. */
	bool ParseBaseUrl(const FString& In, bool& bOutHttps, FString& OutLowerHost, FString& Err)
	{
		const FString Url = In.TrimStartAndEnd();
		if (Url.IsEmpty())
		{
			Err = TEXT("BaseUrl is required.");
			return false;
		}
		for (TCHAR C : Url)
		{
			if (C <= 0x20 || C > 0x7E || C == '\\')
			{
				Err = TEXT("BaseUrl must be a plain URL: no spaces, backslashes, control or non-ASCII characters.");
				return false;
			}
		}
		if (Url.Contains(TEXT("?")) || Url.Contains(TEXT("#")))
		{
			Err = TEXT("BaseUrl must not have a query or a fragment.");
			return false;
		}
		FString Rest;
		if (Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			bOutHttps = true;
			Rest = Url.Mid(8);
		}
		else if (Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
		{
			bOutHttps = false;
			Rest = Url.Mid(7);
		}
		else
		{
			Err = TEXT("BaseUrl must be an absolute https URL.");
			return false;
		}
		int32 Slash = INDEX_NONE;
		FString Authority = Rest;
		if (Rest.FindChar('/', Slash)) Authority = Rest.Left(Slash);
		if (Authority.Contains(TEXT("@")))
		{
			Err = TEXT("BaseUrl must not hold a user name or password.");
			return false;
		}
		FString Host;
		if (Authority.StartsWith(TEXT("[")))
		{
			int32 Close = INDEX_NONE;
			if (!Authority.FindChar(']', Close))
			{
				Err = TEXT("BaseUrl has a malformed host.");
				return false;
			}
			Host = Authority.Left(Close + 1);
			const FString After = Authority.Mid(Close + 1);
			if (!After.IsEmpty() && !(After[0] == ':' && IsDigits(After.Mid(1), 5)))
			{
				Err = TEXT("BaseUrl has a malformed host or port.");
				return false;
			}
		}
		else
		{
			int32 Colon = INDEX_NONE;
			Host = Authority;
			if (Authority.FindChar(':', Colon))
			{
				Host = Authority.Left(Colon);
				if (!IsDigits(Authority.Mid(Colon + 1), 5))
				{
					Err = TEXT("BaseUrl has a malformed port.");
					return false;
				}
			}
		}
		if (!IsPlainHost(Host))
		{
			Err = TEXT("BaseUrl has a malformed host.");
			return false;
		}
		OutLowerHost = Host.ToLower();
		return true;
	}
}

FSvRetryPolicy FSvServerClientOptions::NodeRetryPolicy()
{
	FSvRetryPolicy P;
	P.MaxAttempts = 3;
	P.BaseDelaySeconds = 0.5;
	P.MaxBackoffSeconds = 8.0;
	P.MaxRetryAfterSeconds = 10.0;
	P.Jitter = 1.0;
	return P;
}

FString FSvServerClientOptions::NormalizedBaseUrl(const FSvServerClientOptions& Options)
{
	FString Url = Options.BaseUrl.TrimStartAndEnd();
	while (Url.EndsWith(TEXT("/"))) Url.LeftChopInline(1);
	return Url;
}

bool FSvServerClientOptions::Validate(const FSvServerClientOptions& Options, FString& OutError)
{
	// Messages are fixed text: they never carry the key or the address.
	const FString& Key = Options.ApiKey;
	if (Key.IsEmpty())
	{
		OutError = TEXT("The API key is required.");
		return false;
	}
	if (Key.Len() > 512)
	{
		OutError = TEXT("The API key is too long (at most 512 characters).");
		return false;
	}
	for (TCHAR C : Key)
	{
		if (C < 0x21 || C > 0x7E)
		{
			OutError = TEXT("The API key must be visible ASCII text: no spaces, line breaks, tabs, control or non-ASCII characters (check for a stray character pasted with it).");
			return false;
		}
	}

	bool bHttps = true;
	FString LowerHost;
	if (!ParseBaseUrl(Options.BaseUrl, bHttps, LowerHost, OutError)) return false;
	const bool bLoopback = IsLoopbackHost(LowerHost);
	if (!bHttps && !bLoopback && !Options.bAllowInsecureHttpForDevelopment)
	{
		OutError = TEXT("BaseUrl must use https: plain http is allowed only for localhost, 127.0.0.1 and [::1], or with bAllowInsecureHttpForDevelopment for a development server you trust.");
		return false;
	}
	if (!IsSvHost(LowerHost) && !Options.bAllowAnyHostForDevelopment)
	{
		OutError = TEXT("BaseUrl must be on splattervault.com (or a subdomain): the API key is sent there. Set bAllowAnyHostForDevelopment for a development server you trust.");
		return false;
	}

	if (!IsFiniteInRange(Options.TimeoutSeconds, 0.001, GMaxSeconds))
	{
		OutError = TEXT("TimeoutSeconds must be a finite number above 0 and at most 2147483.647.");
		return false;
	}
	const FSvRetryPolicy& R = Options.Retry;
	if (R.MaxAttempts < 1 || R.MaxAttempts > GMaxAttempts)
	{
		OutError = TEXT("Retry.MaxAttempts must be from 1 to 21.");
		return false;
	}
	if (!IsFiniteInRange(R.BaseDelaySeconds, 0, GMaxSeconds) || !IsFiniteInRange(R.MaxBackoffSeconds, 0, GMaxSeconds) ||
		!IsFiniteInRange(R.MaxRetryAfterSeconds, 0, GMaxSeconds))
	{
		OutError = TEXT("The Retry delays must be finite numbers from 0 to 2147483.647 seconds.");
		return false;
	}
	if (!IsFiniteInRange(R.Jitter, 0, 1))
	{
		OutError = TEXT("Retry.Jitter must be a finite number from 0 to 1.");
		return false;
	}
	for (TCHAR C : Options.UserAgentPrefix)
	{
		if (C < 0x20 || C > 0x7E)
		{
			OutError = TEXT("UserAgentPrefix must be printable ASCII text.");
			return false;
		}
	}
	OutError.Reset();
	return true;
}
#endif
