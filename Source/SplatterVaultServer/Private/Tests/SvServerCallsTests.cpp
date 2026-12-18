// Copyright (c) SplatterVault. Licensed under the MIT License.

// The shared pieces every keyed-client area uses: the answer reader's Json.NET coercions (and what stays refused), and
// the send helpers (no-content answers, the Idempotency-Key of store changes).

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerCalls.h"
#include "SvServerSessionJson.h"
#include "Tests/SvServerTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "SvConstants.h"

namespace
{
	using SvServerJson::FObjectReader;

	/** Reads Json's root object with Read: whether every field was usable. */
	bool Reads(const TCHAR* Json, TFunctionRef<void(FObjectReader&)> Read)
	{
		FSvRawJson R;
		if (!R.Parse(Json)) return false;
		FObjectReader O(R, R.Root());
		Read(O);
		return O.Ok();
	}

	struct FHttpRig
	{
		TSharedRef<SvServerTest::FFakeTransport> Transport = MakeShared<SvServerTest::FFakeTransport>();
		TSharedPtr<FSvServerHttp> Http;

		FHttpRig()
		{
			FSvServerClientOptions Options;
			Options.ApiKey = TEXT("sv_org_SECRET_9f8e7d6c5b4a");
			Options.Transport = Transport;
			Options.Delay = [](double, TFunction<void()> Then) { Then(); };
			Options.Retry.Random = []() { return 1.0; };
			Http = MakeShared<FSvServerHttp>(Options);
		}

		void Answer(int32 Status, const FString& Body)
		{
			Transport->Handler = [Status, Body](const FSvHttpRequest&) { return FSvHttpResponse::Make(Status, Body); };
		}

		FString LastHeader(const TCHAR* Name) const
		{
			if (Transport->Requests.Num() == 0) return TEXT("<no request>");
			const FString* V = Transport->Requests.Last().Headers.Find(Name);
			return V ? *V : FString(TEXT("<none>"));
		}
	};

	FSvServerCall StoreCall(const TCHAR* Op)
	{
		FSvServerCall C;
		C.OperationId = Op;
		C.PathParams.Add(TEXT("player"), TEXT("8f14e45f-ceea-467f-a8f1-2a0e3f5b1c9d"));
		C.BodyJson = TEXT("{\"currency\":\"GOLD\",\"amount\":5}");
		return C;
	}

	bool IsHex32(const FString& S)
	{
		if (S.Len() != 32) return false;
		for (const TCHAR C : S)
		{
			if (!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'f'))) return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerJsonCoercionsTest, "SplatterVault.Server.Unit.Json.Coercions", SV_SERVER_TEST_FLAGS)
bool FSvServerJsonCoercionsTest::RunTest(const FString& Parameters)
{
	int64 I = 0, N = 0, Z = 0, Big = 0, Plain = 0;
	int32 I32 = 0;
	double D = 0, Dn = 0;
	FString S1, S2, S3, S4;
	bool B1 = false, B2 = true, B3 = false, bHasB = false;
	TArray<int64> Ints;
	TArray<FString> Strings;
	const bool bOk = Reads(TEXT("{\"i\":\"42\",\"n\":\" -7 \",\"z\":\"007\",\"big\":\"9007199254740991\",\"plain\":12,\"i32\":\"2147483647\",")
		TEXT("\"d\":\"1.5\",\"dn\":2.5,\"s1\":42,\"s2\":true,\"s3\":1.5,\"s4\":\"x\",\"b1\":\"true\",\"b2\":\"FALSE\",\"b3\":true,")
		TEXT("\"ints\":[\"1\",2],\"strings\":[1,\"a\",false]}"),
		[&](FObjectReader& O)
		{
			O.Int64(TEXT("i"), I);
			O.Int64(TEXT("n"), N);
			O.Int64(TEXT("z"), Z);
			O.Int64(TEXT("big"), Big);
			O.Int64(TEXT("plain"), Plain);
			O.Int32(TEXT("i32"), I32);
			O.Double(TEXT("d"), D);
			O.Double(TEXT("dn"), Dn);
			O.String(TEXT("s1"), S1);
			O.String(TEXT("s2"), S2);
			O.String(TEXT("s3"), S3);
			O.String(TEXT("s4"), S4);
			O.Bool(TEXT("b1"), B1);
			O.Bool(TEXT("b2"), bHasB, B2);
			O.Bool(TEXT("b3"), B3);
			O.Int64Array(TEXT("ints"), Ints);
			O.StringArray(TEXT("strings"), Strings);
		});
	TestTrue(TEXT("every coercion read"), bOk);
	TestEqual(TEXT("\"42\" -> 42"), I, (int64)42);
	TestEqual(TEXT("\" -7 \" -> -7"), N, (int64)-7);
	TestEqual(TEXT("\"007\" -> 7"), Z, (int64)7);
	TestEqual(TEXT("\"2^53 - 1\" exact"), Big, (int64)9007199254740991LL);
	TestEqual(TEXT("a number stays a number"), Plain, (int64)12);
	TestEqual(TEXT("\"2147483647\" -> int32 max"), I32, (int32)2147483647);
	TestEqual(TEXT("\"1.5\" -> 1.5"), D, 1.5);
	TestEqual(TEXT("2.5"), Dn, 2.5);
	TestEqual(TEXT("42 -> \"42\""), S1, FString(TEXT("42")));
	TestEqual(TEXT("true -> \"true\""), S2, FString(TEXT("true")));
	TestEqual(TEXT("1.5 -> \"1.5\""), S3, FString(TEXT("1.5")));
	TestEqual(TEXT("a string stays a string"), S4, FString(TEXT("x")));
	TestTrue(TEXT("\"true\" -> true"), B1);
	TestTrue(TEXT("\"FALSE\" -> false, present"), bHasB && !B2);
	TestTrue(TEXT("a bool stays a bool"), B3);
	TestTrue(TEXT("[\"1\",2] -> [1,2]"), Ints.Num() == 2 && Ints[0] == 1 && Ints[1] == 2);
	TestTrue(TEXT("[1,\"a\",false] -> [\"1\",\"a\",\"false\"]"), Strings.Num() == 3 && Strings[0] == TEXT("1") && Strings[2] == TEXT("false"));

	// Through a model: the same coercions (an id and a port sent as text, a code sent as a number).
	FSvServerSession S;
	TestTrue(TEXT("model reads coerced fields"), SvServerJson::ReadText(
		FString(TEXT("{\"id\":\"4211\",\"status\":\"Active\",\"slavePort\":\"8100\",\"code\":1234,\"ready\":\"true\"}")), S));
	TestTrue(TEXT("model values"), S.Id == 4211 && S.HasSlavePort && S.SlavePort == 8100 && S.Code == TEXT("1234") && S.IsReady());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerJsonStaysStrictTest, "SplatterVault.Server.Unit.Json.StaysStrict", SV_SERVER_TEST_FLAGS)
bool FSvServerJsonStaysStrictTest::RunTest(const FString& Parameters)
{
	// What Json.NET would not convert either: an object or array for a scalar, a fraction or exponent for an integer,
	// text that is not a number or a bool, values out of range.
	const TCHAR* Int64Refused[] = {
		TEXT("1.5"), TEXT("\"1.5\""), TEXT("\"1e3\""), TEXT("\"abc\""), TEXT("\"\""), TEXT("\"-\""), TEXT("\"+5\""), TEXT("{}"), TEXT("[]"),
		TEXT("true"), TEXT("\"9007199254740992\""), TEXT("9007199254740992"), TEXT("\"-9007199254740992\""),
	};
	for (const TCHAR* V : Int64Refused)
	{
		const FString Json = FString::Printf(TEXT("{\"v\":%s}"), V);
		int64 Out = 0;
		TestFalse(FString::Printf(TEXT("int64 refuses %s"), V), Reads(*Json, [&](FObjectReader& O) { O.Int64(TEXT("v"), Out); }));
		TestEqual(FString::Printf(TEXT("int64 %s leaves 0"), V), Out, (int64)0);
	}
	const TCHAR* Int32Refused[] = {TEXT("2147483648"), TEXT("\"2147483648\""), TEXT("\"-2147483649\"")};
	for (const TCHAR* V : Int32Refused)
	{
		const FString Json = FString::Printf(TEXT("{\"v\":%s}"), V);
		int32 Out = 0;
		TestFalse(FString::Printf(TEXT("int32 refuses %s"), V), Reads(*Json, [&](FObjectReader& O) { O.Int32(TEXT("v"), Out); }));
	}
	const TCHAR* DoubleRefused[] = {TEXT("\"abc\""), TEXT("\"\""), TEXT("{}"), TEXT("[1]"), TEXT("true")};
	for (const TCHAR* V : DoubleRefused)
	{
		const FString Json = FString::Printf(TEXT("{\"v\":%s}"), V);
		double Out = 0;
		TestFalse(FString::Printf(TEXT("double refuses %s"), V), Reads(*Json, [&](FObjectReader& O) { O.Double(TEXT("v"), Out); }));
	}
	const TCHAR* StringRefused[] = {TEXT("{}"), TEXT("[\"a\"]")};
	for (const TCHAR* V : StringRefused)
	{
		const FString Json = FString::Printf(TEXT("{\"v\":%s}"), V);
		FString Out;
		TestFalse(FString::Printf(TEXT("string refuses %s"), V), Reads(*Json, [&](FObjectReader& O) { O.String(TEXT("v"), Out); }));
	}
	const TCHAR* BoolRefused[] = {TEXT("\"yes\""), TEXT("1"), TEXT("\"1\""), TEXT("{}"), TEXT("[]")};
	for (const TCHAR* V : BoolRefused)
	{
		const FString Json = FString::Printf(TEXT("{\"v\":%s}"), V);
		bool Out = false;
		TestFalse(FString::Printf(TEXT("bool refuses %s"), V), Reads(*Json, [&](FObjectReader& O) { O.Bool(TEXT("v"), Out); }));
	}
	TArray<int64> Ints;
	TestFalse(TEXT("int64 array refuses a fraction element"), Reads(TEXT("{\"v\":[1,2.5]}"), [&](FObjectReader& O) { O.Int64Array(TEXT("v"), Ints); }));
	TArray<FString> Strings;
	TestFalse(TEXT("string array refuses an object element"), Reads(TEXT("{\"v\":[\"a\",{}]}"), [&](FObjectReader& O) { O.StringArray(TEXT("v"), Strings); }));
	TestFalse(TEXT("an array field refuses a string"), Reads(TEXT("{\"v\":\"a\"}"), [&](FObjectReader& O) { O.StringArray(TEXT("v"), Strings); }));

	FSvServerSession S;
	TestFalse(TEXT("model: an object where a string belongs"), SvServerJson::ReadText(FString(TEXT("{\"id\":1,\"status\":{}}")), S));
	TestFalse(TEXT("model: a string where an object belongs"), SvServerJson::ReadText(FString(TEXT("{\"id\":1,\"connection\":\"x\"}")), S));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerCallsSendNoContentTest, "SplatterVault.Server.Unit.Calls.SendNoContent", SV_SERVER_TEST_FLAGS)
bool FSvServerCallsSendNoContentTest::RunTest(const FString& Parameters)
{
	FHttpRig Rig;
	FSvServerCall C;
	C.OperationId = TEXT("studioData.clearPlayerData");
	C.PathParams.Add(TEXT("gameId"), TEXT("62"));
	C.PathParams.Add(TEXT("playerId"), TEXT("p1"));

	Rig.Answer(204, FString());
	TSvFuture<FSvVoid> NoContent = SvServerCalls::SendNoContent(Rig.Http.ToSharedRef(), C, FSvRequestOptions());
	TestTrue(TEXT("204: success"), NoContent.IsReady() && NoContent.Get().IsOk());
	TestEqual(TEXT("DELETE"), Rig.Transport->Requests.Last().Method, FString(TEXT("DELETE")));

	Rig.Answer(200, TEXT("{\"deleted\":3}"));
	TSvFuture<FSvVoid> Ignored = SvServerCalls::SendNoContent(Rig.Http.ToSharedRef(), C, FSvRequestOptions());
	TestTrue(TEXT("200 with a body: success, body ignored"), Ignored.IsReady() && Ignored.Get().IsOk());

	Rig.Answer(404, TEXT("{\"error\":\"not_found\",\"message\":\"no\"}"));
	TSvFuture<FSvVoid> Missing = SvServerCalls::SendNoContent(Rig.Http.ToSharedRef(), C, FSvRequestOptions());
	TestTrue(TEXT("404: the error"), Missing.IsReady() && Missing.Get().IsError() && Missing.Get().GetError().Is(TEXT("not_found")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSvServerCallsIdempotencyKeyTest, "SplatterVault.Server.Unit.Calls.IdempotencyKey", SV_SERVER_TEST_FLAGS)
bool FSvServerCallsIdempotencyKeyTest::RunTest(const FString& Parameters)
{
	FHttpRig Rig;
	Rig.Answer(200, TEXT("{\"id\":1,\"status\":\"Active\"}"));
	const TSharedRef<FSvServerHttp> Http = Rig.Http.ToSharedRef();

	// The caller's key reaches the sender (SendObject, SendArray, SendNoContent).
	FSvIdempotentRequestOptions Keyed;
	Keyed.IdempotencyKey = TEXT("order-1234");
	TSvFuture<FSvServerSession> Obj = SvServerCalls::SendObject<FSvServerSession>(Http, StoreCall(TEXT("store.studio.grant")), Keyed);
	TestTrue(TEXT("object answered"), Obj.IsReady() && Obj.Get().IsOk());
	TestEqual(TEXT("SendObject: the caller's key"), Rig.LastHeader(TEXT("Idempotency-Key")), FString(TEXT("order-1234")));

	Rig.Answer(200, TEXT("[]"));
	Keyed.IdempotencyKey = TEXT("order-5678");
	TSvFuture<TArray<FSvServerSession>> Arr = SvServerCalls::SendArray<FSvServerSession>(Http, StoreCall(TEXT("store.studio.consume")), Keyed);
	TestTrue(TEXT("array answered"), Arr.IsReady() && Arr.Get().IsOk());
	TestEqual(TEXT("SendArray: the caller's key"), Rig.LastHeader(TEXT("Idempotency-Key")), FString(TEXT("order-5678")));

	Rig.Answer(204, FString());
	Keyed.IdempotencyKey = TEXT("order-9");
	TSvFuture<FSvVoid> Void = SvServerCalls::SendNoContent(Http, StoreCall(TEXT("store.studio.reverse")), Keyed);
	TestTrue(TEXT("no content answered"), Void.IsReady() && Void.Get().IsOk());
	TestEqual(TEXT("SendNoContent: the caller's key"), Rig.LastHeader(TEXT("Idempotency-Key")), FString(TEXT("order-9")));

	// No key given: the sender makes one (32 hex) for the store change.
	Rig.Answer(200, TEXT("{\"id\":1}"));
	TSvFuture<FSvServerSession> Made = SvServerCalls::SendObject<FSvServerSession>(Http, StoreCall(TEXT("store.studio.grant")), FSvIdempotentRequestOptions());
	Made.Get();
	TestTrue(TEXT("a made key"), IsHex32(Rig.LastHeader(TEXT("Idempotency-Key"))));

	// A key on an operation that takes none is refused before anything is sent.
	const int32 Before = Rig.Transport->Requests.Num();
	FSvServerCall Get;
	Get.OperationId = TEXT("sessions.get");
	Get.PathParams.Add(TEXT("id"), TEXT("1"));
	Keyed.IdempotencyKey = TEXT("k");
	TSvFuture<FSvServerSession> Refused = SvServerCalls::SendObject<FSvServerSession>(Http, Get, Keyed);
	TestTrue(TEXT("refused"), Refused.IsReady() && Refused.Get().GetError().Is(SvErrorCodes::InvalidArgument));
	TestEqual(TEXT("nothing sent"), Rig.Transport->Requests.Num(), Before);
	return true;
}

#endif
#endif
