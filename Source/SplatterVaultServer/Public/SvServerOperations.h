// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "SplatterVaultServerModule.h"

#include "CoreMinimal.h"

/** How the SDK may resend a request after an answer that leaves its outcome unknown. */
enum class ESvServerRetry : uint8
{
	/** A read, or a write the API documents as harmless to repeat: resent like any read. */
	Safe,
	/** Never resent: after an unknown outcome the error says so. */
	Never,
	/** A data write: resent only when every op carries an ifVersion condition. */
	IfVersion,
	/** A store change: resent only with the same Idempotency-Key on every attempt. */
	IdempotencyKey
};

/** One operation of the Studio API (a row of the Node SDK's operations table). */
struct FSvOperationSpec
{
	/** The operationId in the API description, such as sessions.createCredit. */
	const TCHAR* Id;
	/** The HTTP method. */
	const TCHAR* Method;
	/** The path below the base URL, with {name} placeholders, exactly as the API description writes it. */
	const TCHAR* Path;
	ESvServerRetry Retry;
	/** Seconds one send may take for this operation (60 slow, 120 import); 0 uses the client's default. The client's default wins when longer. */
	double TimeoutSeconds;
	/** Only reads: a GET, or a POST that never changes anything (its outcome is never unknown). */
	bool bRead;
	/** A public route (security: [] in the description): sent WITHOUT the API key. */
	bool bPublic;
	/** A public route that answers more to a caller with the key (GET /regions/areas): sent without the key unless the call asks for it. */
	bool bKeyOptional;
};

/** Every operation of the Studio API this SDK calls (59), in the Node SDK's order. */
SPLATTERVAULTSERVER_API TConstArrayView<FSvOperationSpec> SvServerOperations();

/** The operation with this id, or null. */
SPLATTERVAULTSERVER_API const FSvOperationSpec* SvFindOperation(const FString& Id);
