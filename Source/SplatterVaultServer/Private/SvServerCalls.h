// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "SvResult.h"
#include "SvServerHttp.h"
#include "SvServerJson.h"

/**
 * How the keyed client's calls turn a sender answer into a TSvFuture<T>: every sub-object (Sessions, Games, ServerPools,
 * and those of Tasks 10-13) builds an FSvServerCall and hands it here with the model to read.
 */
namespace SvServerCalls
{
	/**
	 * Fulfils a TPromise exactly once (the server module's copy of the player pipeline's TSvPromiseBox, whose header is
	 * private there). When the last holder goes away unanswered, the future completes with client_shutdown.
	 */
	template <typename T>
	class TPromiseBox
	{
	public:
		TPromiseBox() = default;
		TPromiseBox(const TPromiseBox&) = delete;
		TPromiseBox& operator=(const TPromiseBox&) = delete;

		~TPromiseBox()
		{
			if (!bSet)
			{
				bSet = true;
				Promise.SetValue(TSvResult<T>::Fail(FSvError(0, SvErrorCodes::Shutdown, TEXT("The SplatterVault client was shut down before an answer arrived."))));
			}
		}

		TSvFuture<T> GetFuture() { return Promise.GetFuture(); }

		void Set(const TSvResult<T>& Result)
		{
			if (bSet) return;
			bSet = true;
			Promise.SetValue(Result);
		}

		bool IsSet() const { return bSet; }

	private:
		TPromise<TSvResult<T>> Promise;
		bool bSet = false;
	};

	/** An already-failed future. */
	template <typename T>
	TSvFuture<T> Failed(const FSvError& Error)
	{
		TPromise<TSvResult<T>> P;
		TSvFuture<T> F = P.GetFuture();
		P.SetValue(TSvResult<T>::Fail(Error));
		return F;
	}

	/** Error carries the operation's id, method and path (filled from PathParams; no query, never the key). */
	FSvError Stamp(FSvError Error, const FString& OperationId, const TMap<FString, FString>& PathParams);

	/** An invalid_argument refused before anything was sent, stamped with the operation. */
	FSvError Refused(const FString& Message, const FString& OperationId, const TMap<FString, FString>& PathParams = TMap<FString, FString>());

	/** A 2xx answer the model could not read: invalid_response with the answer's status and request id. */
	FSvError InvalidAnswer(const FSvHttpResponse& Answer, const FString& OperationId, const TMap<FString, FString>& PathParams, const TCHAR* Expected);

	/** An id as a path value (decimal). */
	FString Id(int64 Value);

	/**
	 * Sends Call and reads its 2xx answer with Read (false: invalid_response). Errors of the sender come back as they
	 * are. IdempotencyKey: only for an IdempotencyKey operation (a store change), the caller's key or empty for one the
	 * sender makes; any other operation must pass empty (the sender refuses it: invalid_argument). The future completes
	 * on the game thread, possibly before this returns.
	 */
	template <typename T>
	TSvFuture<T> Send(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvRequestOptions& Options,
		TFunction<bool(const FString& Body, T& Out)> Read, const TCHAR* Expected, const FString& IdempotencyKey = FString())
	{
		TSharedRef<TPromiseBox<T>> Box = MakeShared<TPromiseBox<T>>();
		TSvFuture<T> Future = Box->GetFuture();
		const FString OperationId = Call.OperationId;
		const TMap<FString, FString> PathParams = Call.PathParams;
		Http->Send(Call, Options, IdempotencyKey, [Box, Read = MoveTemp(Read), OperationId, PathParams, Expected](const TSvResult<FSvHttpResponse>& R)
		{
			if (R.IsError())
			{
				Box->Set(TSvResult<T>::Fail(R.GetError()));
				return;
			}
			T Value;
			if (!Read(R.GetValue().Body, Value))
			{
				Box->Set(TSvResult<T>::Fail(InvalidAnswer(R.GetValue(), OperationId, PathParams, Expected)));
				return;
			}
			Box->Set(TSvResult<T>::Ok(MoveTemp(Value)));
		});
		return Future;
	}

	/** Send whose answer is one object read into T (no content is invalid_response). */
	template <typename T>
	TSvFuture<T> SendObject(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvRequestOptions& Options)
	{
		return Send<T>(Http, Call, Options, [](const FString& Body, T& Out) { return SvServerJson::ReadText(Body, Out); }, TEXT("an object"));
	}

	/** SendObject for a store change: Options.IdempotencyKey (empty: one made for the call and kept for every resend). */
	template <typename T>
	TSvFuture<T> SendObject(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvIdempotentRequestOptions& Options)
	{
		return Send<T>(Http, Call, Options, [](const FString& Body, T& Out) { return SvServerJson::ReadText(Body, Out); }, TEXT("an object"),
			Options.IdempotencyKey);
	}

	/** Send whose answer is an array of T (no content reads as an empty array, as Unity). */
	template <typename T>
	TSvFuture<TArray<T>> SendArray(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvRequestOptions& Options)
	{
		return Send<TArray<T>>(Http, Call, Options, [](const FString& Body, TArray<T>& Out) { return SvServerJson::ReadArrayText(Body, Out); }, TEXT("an array"));
	}

	/** SendArray for a store change (see the SendObject overload). */
	template <typename T>
	TSvFuture<TArray<T>> SendArray(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvIdempotentRequestOptions& Options)
	{
		return Send<TArray<T>>(Http, Call, Options, [](const FString& Body, TArray<T>& Out) { return SvServerJson::ReadArrayText(Body, Out); }, TEXT("an array"),
			Options.IdempotencyKey);
	}

	/** Send for an operation that answers nothing to read: any 2xx (204, an empty body, or a body that is ignored) is success. */
	inline TSvFuture<FSvVoid> SendNoContent(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvRequestOptions& Options)
	{
		return Send<FSvVoid>(Http, Call, Options, [](const FString&, FSvVoid&) { return true; }, TEXT("anything"));
	}

	/** SendNoContent for a store change (see the SendObject overload). */
	inline TSvFuture<FSvVoid> SendNoContent(const TSharedRef<FSvServerHttp>& Http, const FSvServerCall& Call, const FSvIdempotentRequestOptions& Options)
	{
		return Send<FSvVoid>(Http, Call, Options, [](const FString&, FSvVoid&) { return true; }, TEXT("anything"), Options.IdempotencyKey);
	}

	/** A call of OperationId with one path value. */
	inline FSvServerCall At(const TCHAR* OperationId, const TCHAR* Name, const FString& Value, const FString& BodyJson = FString())
	{
		FSvServerCall C;
		C.OperationId = OperationId;
		C.PathParams.Add(Name, Value);
		C.BodyJson = BodyJson;
		return C;
	}
}
