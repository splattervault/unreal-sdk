// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS && SV_SERVER_ENGINE_SUPPORTED

#include "Misc/AutomationTest.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "SvHttp.h"

/** Every SplatterVaultServer test: editor and game contexts, product filter. */
#define SV_SERVER_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

namespace SvServerTest
{
	/**
	 * A transport that answers from a handler (synchronously, or later with Pump), and records every request. A copy
	 * of the player module's SvTest::FFakeTransport (its test header is not visible here), plus cancel handling like
	 * FSvUnrealHttpTransport: a request whose Cancel handle is already cancelled completes inside Send, and a queued
	 * one completes (bCancelled) when its handle is cancelled.
	 */
	class FFakeTransport : public ISvHttpTransport
	{
	public:
		TFunction<FSvHttpResponse(const FSvHttpRequest&)> Handler;
		TArray<FSvHttpRequest> Requests;
		/** Answer later (Pump) instead of inside Send: the way a real HTTP stack answers. */
		bool bDeferred = false;
		/** Requests cancelled through their Cancel handle (the transport saw it). */
		int32 CancelledSends = 0;

		virtual void Send(const FSvHttpRequest& Request, TFunction<void(const FSvHttpResponse&)> OnComplete) override
		{
			Requests.Add(Request);
			if (Request.Cancel.IsValid() && Request.Cancel->IsCancelled())
			{
				++CancelledSends;
				OnComplete(Cancelled());
				return;
			}
			const FSvHttpResponse Response = Handler ? Handler(Request) : FSvHttpResponse::Failed(ESvTransportFailure::Network);
			if (bDeferred)
			{
				TSharedRef<FQueued> Q = MakeShared<FQueued>();
				Q->Response = Response;
				Q->OnComplete = MoveTemp(OnComplete);
				Q->Url = Request.Url;
				Queue.Add(Q);
				if (Request.Cancel.IsValid())
				{
					TWeakPtr<FQueued> Weak = Q;
					Request.Cancel->OnCancel([this, Weak]()
					{
						const TSharedPtr<FQueued> Live = Weak.Pin();
						if (!Live.IsValid() || !Live->OnComplete) return;
						++CancelledSends;
						TFunction<void(const FSvHttpResponse&)> Run = MoveTemp(Live->OnComplete);
						Live->OnComplete = nullptr;
						Queue.Remove(Live.ToSharedRef());
						Run(Cancelled());
					});
				}
				return;
			}
			OnComplete(Response);
		}

		/** Answers the queued requests (and those they cause) until none is left. */
		int32 Pump()
		{
			int32 N = 0;
			while (Queue.Num() > 0)
			{
				TSharedRef<FQueued> Next = Queue[0];
				Queue.RemoveAt(0);
				TFunction<void(const FSvHttpResponse&)> Run = MoveTemp(Next->OnComplete);
				Next->OnComplete = nullptr;
				if (Run) Run(Next->Response);
				++N;
			}
			return N;
		}

		/** Holds the queued answers' callbacks without answering (a late answer later): returns them to run by hand. */
		TArray<TFunction<void()>> TakeQueued()
		{
			TArray<TFunction<void()>> Out;
			for (const TSharedRef<FQueued>& Q : Queue)
			{
				TFunction<void(const FSvHttpResponse&)> Run = MoveTemp(Q->OnComplete);
				Q->OnComplete = nullptr;
				const FSvHttpResponse R = Q->Response;
				Out.Add([Run, R]() { if (Run) Run(R); });
			}
			Queue.Reset();
			return Out;
		}

		int32 Queued() const { return Queue.Num(); }

		static FSvHttpResponse Cancelled()
		{
			FSvHttpResponse R = FSvHttpResponse::Failed(ESvTransportFailure::Network);
			R.bCancelled = true;
			return R;
		}

	private:
		struct FQueued
		{
			FSvHttpResponse Response;
			TFunction<void(const FSvHttpResponse&)> OnComplete;
			FString Url;
		};
		TArray<TSharedRef<FQueued>> Queue;
	};

	/**
	 * Test timers for FSvServerClientOptions::Delay: every wait is recorded. bInstant runs it at once (retry tests);
	 * otherwise it is queued until Run / RunAll (timeouts, cancel and shutdown tests).
	 */
	struct FFakeTimers
	{
		bool bInstant = true;
		TArray<double> Waits;
		TArray<TPair<double, TFunction<void()>>> Pending;

		TFunction<void(double, TFunction<void()>)> Delay()
		{
			return [this](double Seconds, TFunction<void()> Then)
			{
				Waits.Add(Seconds);
				if (bInstant)
				{
					Then();
					return;
				}
				Pending.Add(TPair<double, TFunction<void()>>(Seconds, MoveTemp(Then)));
			};
		}

		/** Runs the queued waits (and those they add) until none is left. */
		int32 RunAll()
		{
			int32 N = 0;
			while (Pending.Num() > 0)
			{
				TFunction<void()> Then = MoveTemp(Pending[0].Value);
				Pending.RemoveAt(0);
				if (Then) Then();
				++N;
			}
			return N;
		}

		/** Runs the first queued wait of exactly Seconds. */
		bool RunWait(double Seconds)
		{
			for (int32 I = 0; I < Pending.Num(); ++I)
			{
				if (FMath::IsNearlyEqual(Pending[I].Key, Seconds, 1e-6))
				{
					TFunction<void()> Then = MoveTemp(Pending[I].Value);
					Pending.RemoveAt(I);
					if (Then) Then();
					return true;
				}
			}
			return false;
		}
	};

	/** Captures every log line while it lives (added to GLog). */
	class FLogCapture : public FOutputDevice
	{
	public:
		TArray<FString> Lines;

		FLogCapture() { GLog->AddOutputDevice(this); }
		virtual ~FLogCapture() override { GLog->RemoveOutputDevice(this); }

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			FScopeLock Lock(&Mutex);
			Lines.Add(FString::Printf(TEXT("%s: %s"), *Category.ToString(), V));
		}

		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

		bool AnyContains(const FString& Needle)
		{
			FScopeLock Lock(&Mutex);
			for (const FString& L : Lines)
			{
				if (L.Contains(Needle, ESearchCase::CaseSensitive)) return true;
			}
			return false;
		}

	private:
		FCriticalSection Mutex;
	};
}

#endif
