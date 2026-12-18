// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerCalls.h"

#include "SvConstants.h"

namespace SvServerCalls
{
	FSvError Stamp(FSvError Error, const FString& OperationId, const TMap<FString, FString>& PathParams)
	{
		Error.OperationId = OperationId;
		if (const FSvOperationSpec* Op = SvFindOperation(OperationId))
		{
			Error.Method = Op->Method;
			FString Path, Ignored;
			if (FSvServerHttp::FillPath(Op->Path, PathParams, Path, Ignored)) Error.Path = Path;
		}
		return Error;
	}

	FSvError Refused(const FString& Message, const FString& OperationId, const TMap<FString, FString>& PathParams)
	{
		return Stamp(FSvError(0, SvErrorCodes::InvalidArgument, Message), OperationId, PathParams);
	}

	FSvError InvalidAnswer(const FSvHttpResponse& Answer, const FString& OperationId, const TMap<FString, FString>& PathParams, const TCHAR* Expected)
	{
		// The body is never quoted (it may be anything); the status and request id say which answer it was.
		FSvError E(Answer.Status, SvErrorCodes::InvalidResponse,
			FString::Printf(TEXT("The answer (HTTP %d) is not %s of the shape %s answers."), Answer.Status, Expected, *OperationId));
		E.RequestId = Answer.GetHeader(TEXT("x-request-id"));
		return Stamp(E, OperationId, PathParams);
	}

	FString Id(int64 Value)
	{
		return FString::Printf(TEXT("%lld"), (long long)Value);
	}
}
#endif
