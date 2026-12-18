// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "SvResult.h"
#include "SvTypes.h"
#include "SvGameServerTls.generated.h"

/**
 * Where a game server finds its TLS certificate. For a game with Browser players (secure WebSockets) turned on,
 * SplatterVault gets each server a certificate for its IP address and starts the game with SV_TLS_CERT_FILE (the
 * certificate with its chain, PEM) and SV_TLS_KEY_FILE (its private key, PEM). Both are file paths: the engine's
 * WebSocket server takes paths, not text. SplatterVault renews the files in place every few days (atomically).
 */
USTRUCT(BlueprintType)
struct SPLATTERVAULT_API FSvTlsFiles
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "SplatterVault|Server")
	FString CertFile;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "SplatterVault|Server")
	FString KeyFile;
};

/** The certificate and key as loaded, with each file's modification time (UTC). KeyPem is secret: never log it. */
USTRUCT(BlueprintType)
struct SPLATTERVAULT_API FSvTlsMaterial
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString CertFile;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString KeyFile;

	/** The certificate file's text (the leaf first, then the chain). */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString CertPem;

	/** The private key file's text. Secret. */
	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FString KeyPem;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FDateTime CertModified;

	UPROPERTY(BlueprintReadOnly, Category = "SplatterVault|Server")
	FDateTime KeyModified;
};

/**
 * Loads a game server's TLS files. Error codes (FSvError::Code, Status 0, as in the Node and Unity SDKs):
 *  - tls_not_configured: SV_TLS_CERT_FILE or SV_TLS_KEY_FILE is not set.
 *  - tls_unreadable:     a file cannot be read.
 *  - tls_invalid:        not a certificate and a private key that belong together (PEM, unencrypted key, same key type,
 *                        same public key). A mismatched pair is read once more (a renewal may have landed between the
 *                        two reads) before it is refused. Messages never carry key text.
 */
struct SPLATTERVAULT_API FSvGameServerTls
{
	/** Reads a file's bytes; the default reads from disk (tests replace it to simulate a renewal between reads). */
	using FReadBytes = TFunction<bool(const FString& Path, TArray<uint8>& Out)>;

	/** The file paths from SV_TLS_CERT_FILE and SV_TLS_KEY_FILE; false when either is missing or blank. */
	static bool TlsFiles(FSvTlsFiles& Out);
	static bool TlsFiles(FSvTlsFiles& Out, const TFunction<FString(const TCHAR*)>& GetEnv);

	/** Loads the pair named by the environment (tls_not_configured when it names none). */
	static TSvResult<FSvTlsMaterial> LoadTls();
	static TSvResult<FSvTlsMaterial> LoadTls(const TFunction<FString(const TCHAR*)>& GetEnv);
	/** Loads the given files. */
	static TSvResult<FSvTlsMaterial> LoadTls(const FSvTlsFiles& Files, const FReadBytes& ReadBytes = FReadBytes());

	/** LoadTls from the environment as a plain bool; the error goes to OutError when given. */
	static bool TryLoadTls(FSvTlsMaterial& Out, FSvError* OutError = nullptr);
	static bool TryLoadTls(FSvTlsMaterial& Out, const FSvTlsFiles& Files, FSvError* OutError = nullptr);
};

/**
 * Watches the TLS files for a renewal. A ticker reads the files every PollSeconds (at least 0.1 s; they are tiny, and the
 * content is compared, so a renewal that keeps the old modification time and size is still seen); when the pair differs
 * from the one already seen and is a matching pair, it calls OnChange on the game thread with the new material. A half-renewed pair is not reported: it is tried again on
 * the next poll. The first load (Start) is silent: read it with GetCurrent(). Not thread safe: use it on the game thread.
 */
class SPLATTERVAULT_API FSvTlsWatcher
{
public:
	/** Watches the files the environment names. Start() does nothing when it names none. */
	FSvTlsWatcher(double PollSeconds, TFunction<void(const FSvTlsMaterial&)> OnChange);
	FSvTlsWatcher(double PollSeconds, TFunction<void(const FSvTlsMaterial&)> OnChange, const FSvTlsFiles& Files);
	~FSvTlsWatcher();

	FSvTlsWatcher(const FSvTlsWatcher&) = delete;
	FSvTlsWatcher& operator=(const FSvTlsWatcher&) = delete;

	/**
	 * Loads the pair once and starts polling; returns true when it is polling. Returns false, with no ticker and
	 * GetLastError() = tls_not_configured, when the watcher has no files (SV_TLS_* not set). Calling it again does nothing.
	 */
	bool Start();
	/** Stops polling; no callback after it. Safe to call twice. */
	void Stop();
	bool IsRunning() const { return TickerHandle.IsValid(); }

	/** One check now (what the ticker does). */
	void Poll();

	/** The pair last loaded successfully (empty paths and PEMs before the first success). */
	const FSvTlsMaterial& GetCurrent() const { return Current; }
	/** The error of the last load (empty Code when it succeeded). */
	const FSvError& GetLastError() const { return LastError; }

private:
	double PollSeconds;
	TFunction<void(const FSvTlsMaterial&)> OnChange;
	bool bHasFiles = false;
	FSvTlsFiles Files;
	FSvTlsMaterial Current;
	FSvError LastError;
	bool bRunning = false;
	FTSTicker::FDelegateHandle TickerHandle;
};
