# Changelog

All notable changes to the SplatterVault Unreal Engine plugin. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.5.0] - 2026-12-20

Built on Unreal Engine 5.6 (Win64 editor) with its unit tests passing, the player-areas tests included.

### Added

- `FSvPlayerAreaInfo::Vpn` (`vpn` on each `POST /regions/player-areas` entry, from `PlayerAreas` and `PlayerArea`): true
  when the address belongs to a network on SplatterVault's list of VPN providers, hosting and cloud networks and some Tor
  networks. It is a hint, not proof: some home and business connections on those networks answer true, false only means
  the network is not on the list or the address cannot be checked, and the list may change; do not block or kick a player
  on it alone. It is reported on its own, whatever `Located` says; a player on a VPN is placed by the VPN's exit, so their
  area may not be where they are. Send each player's own address, never a proxy's, relay's or load balancer's. False
  from an older API.

## [0.4.0] - 2026-12-19

Built and tested on Unreal Engine 5.6 (Win64 editor, 183 automation tests against the SDK mock) and the Server code
compiled for Linux with Unreal Engine 5.8.

### Added

- `Sessions().DeletePending(SessionId)` (`DELETE /subscriptions/sessions/{sessionId}`, `sessions.deletePending`),
  answering the new `FSvDeleteSessionResult` (`Message`, `Session`): deletes a session that has not started yet, status
  Pending or Scheduled, of any type (credit sessions included). `Stop` refuses such a session with 400 "Can only stop
  active sessions"; after this one the session ends Not Active and SplatterVault releases its server (nothing ran for a
  Scheduled session, for which `CancelSchedule` is the alternative). Fails with 400 "Can only delete pending or
  scheduled sessions" once the session is no longer Pending or Scheduled (read it: Active, stop it; Not Active, it
  already ended, for example an earlier delete whose answer was lost), 403 and 404. An organization key needs Stop own
  sessions (`org:stop_own_sessions`, its own sessions) or Stop sessions (`org:stop_sessions`). Never sent again by the
  SDK, like `Stop` (60 s timeout); the operation table now has 60 rows, matching the Node SDK.
- `FSvServerSizeInfo` gains `ListCreditsPerMinute` and `DiscountPercent` (with `HasListCreditsPerMinute` and
  `HasDiscountPercent`): for a server an organization pays for, the size's rate before the organization's discount on
  the game and that discount in percent; unset when no organization pays. `CreditsPerMinute` stays the rate the payer
  is billed (after the discount).

## [0.3.0] - 2026-12-18

Parity with the SplatterVault Node SDK 0.8.0 (and the Unity SDK 4.0.0-preview.9): game-server helpers, offline player
token checks and the organization-key studio API. The player module keeps its public C++ signatures, Blueprint nodes,
error codes and behaviour; every change to it is additive.

### Added

- **`SplatterVaultServer` module (UE 5.5+, `Server` and `Editor` targets only)**: the keyed client
  `FSplatterVaultServerClient` (`FSplatterVaultServerClient::Create(FSvServerClientOptions, FSvError&)`) with the 59 keyed
  operations of the Node SDK 0.8.0 operation table as typed calls with its retry rules: sessions (and subscription sessions),
  games, server pools, regions, billing, studio players (sign-in, import, erase, connect, player servers), studio data
  and the studio store, plus `WaitUntilReady`, `HistoryPages`, `ErasedPlayerPages`, `SvPoolClaimConflict` and
  `SvConnectionUrl`. The module is not built for Game or Client targets (`TargetAllowList` is `Server` and `Editor`).
  Below UE 5.5 the module compiles empty and its headers stop with a clear `#error`.
- The organization API key comes from the studio's own code (the sample reads `STUDIO_API_KEY`; never the command line, which the engine logs):
  never from `.ini` or packaged config, never in a log line, an error or `ToString`.
- Per-call options on every keyed call (`FSvRequestOptions`: timeout, retries, headers, `FSvCancelHandle`) and an
  `FSvIdempotentRequestOptions` for store changes (one Idempotency-Key kept across resends). New error codes
  `redirect_not_followed` and `aborted` (the keyed names for `redirect_refused` and `cancelled`, which stay as they
  are for the player client), `outcome_unknown` and `banned`; `FSvError` gains RequestId, BuyUrl, ErrorsJson,
  OperationId, Method and Path.
- **Game-server helpers** in the `SplatterVault` module (no key; Blueprint nodes under `SplatterVault|Server`):
  `FSvGameServer::ReadSessionEnvironment`, `ReportPlayerCount` (`SV_STATUS_FILE`), and `GetServerToken` (reads
  `SV_SERVER_TOKEN_FILE` first, then `SV_SERVER_TOKEN`; `USvGameServerLibrary::GetServerToken` for Blueprint). The
  platform switch for server identity tokens is off for now ("site switch off"): until it is on, the token is empty.
- **TLS helpers** (`FSvGameServerTls`: `TlsFiles`, `LoadTls`, `TryLoadTls`, and `FSvTlsWatcher`): file paths from
  `SV_TLS_CERT_FILE` / `SV_TLS_KEY_FILE`, Node's error codes, and a poll-based watcher for renewals. Unreal's stock
  `WebSocketNetDriver` has no TLS: a custom net driver or a TLS-terminating proxy has to use the files.
- **Offline player-token verification** (`FSvPlayerTokenVerifier`, Blueprint **Verify Player Token (SplatterVault)**,
  and `FSplatterVaultServerClient::VerifyPlayerToken`): Ed25519 against the API's public keys, Node's checks and error
  codes (`token_invalid`, `token_expired`, `keys_unavailable`), stale-if-error 300 s.
- **Linux and LinuxArm64** for the `SplatterVault` module: the game-server helpers and the token verifier. Player
  sign-in on Linux is not supported yet (its token storage is obfuscated only).
- The bundled API mock (`tools/sdk-mock`) is the Node SDK's copy (its studio API description has 93 path and
  method operations in all, more than the keyed client covers); a contract test checks the 59-row Unreal operation
  table against Node's table and against that description in both directions: the table must hold exactly the
  operations that list `orgApiKey` security plus the two public ones the SDK calls (`regions.nearest`,
  `regions.areas`), with matching method, path and public/keyed flag. A sample, `Docs/Samples/SvServerQuickStartSample.inl`, is
  compiled by `SplatterVault.Server.Unit.QuickStartSampleCompiles`.

### Changed

- Version 0.3.0; User-Agent `splattervault-unreal/0.3.0` (a caller's prefix and a space come before it).
- `FSvCancelHandle` is general: it cancels any call it is passed to, not only Sign in with SplatterVault.
- Redirects, stated plainly: the keyed client sends the key only over https to splattervault.com or a subdomain (a
  development switch allows another host or plain http) and refuses a redirected answer with `redirect_not_followed`
  (UE 5.5+). Unreal's HTTP stack follows redirects by itself and cannot be told not to, so the request, key
  included, may already have reached the redirect target before the SDK sees it. On UE 5.3-5.4 the player-side token
  verifier cannot detect a redirect at all.
- While a keyed client sends, `LogHttp` is clamped to at most `Log` for the whole process (Unreal prints non-
  `Authorization` headers, such as `X-API-Key`, at `Verbose`). The warning about it is logged once per sender, not once
  per process.

### Differences from the Unity SDK

Small deliberate or inherited differences (Unity preview.9 is followed otherwise); see the README for the list.

## [0.2.0] - 2026-12-08

Second preview: Sign in with SplatterVault, for Unreal Engine 5.3 and newer.

### Added

- **Sign in with SplatterVault** (device flow): `FSvAuth::SignInWithSplatterVault(OnCode, Cancellation)` asks the API
  for a code (`POST /player-auth/splattervault/activation`), hands the game an `FSvActivationCode` (`UserCode`,
  `VerificationUri`, `VerificationUriComplete`, `ExpiresIn`) to show, then polls
  (`POST /player-auth/splattervault/activation/poll`) until the player decides or the code runs out, by the polling
  rules shared with the Unity and Godot SDKs: the API's interval (5 s); after `slow_down` 5 s more from then on, or the
  longer interval the answer names; after no answer, 408, 429 or 5xx a wait that doubles with each failure in a row
  (10, 20, 40, then at most 60 s; never shorter than the interval, never sooner than Retry-After); and no poll that
  would land at the code's end (it could only be answered `slow_down`).
  The approved answer is taken like an email sign-in: method `splattervault` (`SvProviders::SplatterVault`), the
  refresh token saved with its player before the token is used, renewable, restored on the next launch. It ends with
  the API's `access_denied` or `expired_token`, `expired_token` (status 0) when the code ran out on the device,
  `cancelled` (new `FSvCancelHandle` and `SvErrorCodes::Cancelled`; at once, also while a poll is on its way), or
  `sign_in_changed` at once when another sign-in, a sign-out, an erase or a newer Sign in with SplatterVault starts
  meanwhile, also between two polls (an approval that arrives after that is signed out on the server). A session the API ends while the code is shown
  (a refused token) does not end the flow. The device code stays in memory only. The auth epoch moves when the approval is taken,
  not when the code is shown, so the player signed in meanwhile keeps renewing.
- Blueprint: **Sign In With SplatterVault (SplatterVault)** with an **On Code Ready** pin, and **Cancel Sign In** on its
  **Async Task** pin.
- `sign_in_paused` (`SvErrorCodes::SignInPaused`, 403): the API's answer to renewing a SplatterVault sign-in while the
  studio has Sign in with SplatterVault switched off. Not final: `Refresh` and `Restore` answer it and keep the refresh
  token, a request made before the token runs out still goes through with it, nobody is signed out and On Sign In
  Required does not fire; the same refresh token renews once it is switched back on. Only `refresh_invalid` ends a
  sign-in.
- The bundled API mock (0.3.0, the same files as the other SDKs'): the activation, poll and authorization-code (PKCE) routes with pending, slow_down,
  declined and expired answers, `/__mock/activation/approve|deny|expire`, `/__mock/authorize`,
  `/__mock/splattervault/disconnect`, `--activation-interval` / `--activation-ttl` (and `activationInterval` in
  `/__mock/config`; `providers.splattervault` false / true pauses and resumes renewals: 403 `sign_in_paused`, the
  sign-in kept); refresh tokens keep the method of the sign-in that made them; it answers as the API's code does (a declined code says so first, `slow_down` also for an approved code and without moving the poll clock, an approval that can no longer sign in is declined, the code exchange wants exactly the redirect URI the code was made for), and a disconnect, an unlink of `splattervault` or an erase end what the account gave the player. It also gains
  the region areas (`GET /regions/areas`) and player areas (`POST /regions/player-areas`) of the other SDKs' copies, and
  its `studio-api.json` is the API's generated description (both player areas and the Sign in with SplatterVault routes).

### Changed

- Refresh-token sign-ins are no longer email-only: a refresh keeps the method its new token names (email or
  splattervault), Restore renews either, and with nobody signed in a stored refresh token is trusted for the last
  sign-in of either method. Email and guest behaviour is unchanged.
- `Unlink` accepts `SvProviders::SplatterVault` (as the API does; it refuses only the player's last way in): the API
  ends every SplatterVault sign-in of the player, and when this device is signed in with it the SDK deletes its refresh
  token at once.
- `RemoveEmail` deletes the stored refresh token whatever the sign-in method (the API ends every refresh-token sign-in
  of the player when the email goes, SplatterVault ones included), while that player is still the one signed in: a
  player who signed in during the request keeps theirs.

## [0.1.0] - 2026-11-15 (preview)

First preview, for Unreal Engine 5.3 and newer.

### Added

- `USplatterVaultSubsystem` (game-instance subsystem) configured from Project Settings > Plugins > SplatterVault
  (Game Id or public Game Key, base URL override, timeouts, restore on startup, resume pending store changes) or from
  code, with Blueprint events for sign-in, sign-out, sign-in required, storage failures, restore and resumed changes.
- `FSplatterVaultClient` C++ API (`Auth()`, `Data()`, `Store()`) returning `TFuture<TSvResult<T>>`, and Blueprint
  async nodes for every call.
- Player sign-in: guest (device secret in secure storage, one guest per device even with concurrent callers), email
  code and password, Meta Quest (user id + nonce), Steam (Web API ticket), Xsolla, PlayFab, Supabase, studio-issued
  tokens; restore on the next launch; automatic single-flight renewal (refresh token, or the guest's device secret);
  re-authentication hook for platform sign-ins; link / unlink; email add / change / remove; password change; sign-out;
  account erase.
- Player data: read the player and readonly stores, all-or-nothing writes (set / delete / inc) with `ifVersion`
  conflicts, game data and public data with an ETag cache.
- Store: catalog (ETag cache per player), holdings, history paging, purchases with an expected price, consume by
  instance or SKU, Meta Quest purchase sync, Idempotency-Key on every change, a persisted pending-change queue that is
  resumed with the same key.
- Typed errors (`FSvError`: status, code, message, Retry-After, details) and a retry policy limited to safe requests
  (transient failures only: no answer, 408, 429, 500, 502, 503, 504; jittered exponential backoff; Retry-After
  honoured).
- Secure storage: Windows DPAPI, Android Keystore (Java helper added through UPL), obfuscated AES-256 + HMAC files
  elsewhere (documented); pluggable `ISvSecureStore`.
- Automation tests: unit tests (no network) and integration tests against the SplatterVault API mock.

### Changed (review round, before release)

- Player-data writes with `ifVersion` are sent again only after 408, 429 or 503 (or a renewed expired token); after
  no answer, 500, 502 or 504 the error has `OutcomeUnknown`, and so has a `version_conflict` after a resend.
- Store errors carry the change's `IdempotencyKey`; `idempotency_conflict` after a resend (the first send still
  applying) keeps the change pending.
- Pending store changes belong to their player: matched by key and player, checked right before each resumed send,
  never sent under another player's token (`player_changed`). Automatic resume after sign-in is off by default.
- 3xx answers are refused (`redirect_refused`) and never sent again; on UE 5.5+ an answer the HTTP stack got by
  following a redirect is refused too. `http://` only for loopback hosts unless `bAllowInsecureHttpForDevelopment`
  (renamed from `bAllowInsecureHttp`; ignored in Shipping builds).
- Numeric options are validated when the client is made (no silent clamping).
- Android: the Keystore-sealed files are excluded from Auto Backup and device transfer through the UPL.
- Tokens, keys and player ids are compared case-sensitively. Configuring the same game and API again keeps the client.
- A renewal, refresh or restore answered after a sign-out, an erase or another sign-in is never used
  (`sign_in_changed`; its new refresh token is signed out on the server); a new guest waits for a restore's guest
  sign-in.
- Two clients on one store: the stored refresh token is read again before each refresh; each Play In Editor window
  gets its own store, and `-SvStorageNamespace=<name>` separates game processes.
- Storage that exists but cannot be read (a damaged salt, sealed values without their salt) is `storage_unreadable`,
  never empty; storage that cannot be set up saves nothing (`SavedToDevice` false). Values are written atomically
  (temporary file, then one replace); a complete leftover temporary file is finished on the next read, and deletes
  remove it too.
- One send per (player, Idempotency-Key): the same change is joined, a different one is refused
  (`change_in_progress`), and a resume skips a change already being sent.
- An event handler may release the last reference to the client; `Shutdown` fails waiting renewals, guest sign-ins
  and retry delays with `client_shutdown` at once and keeps a refresh token that arrives afterwards.
- Pending store changes are read from storage once and then kept in memory. Blueprint `GetDataObjectInt` /
  `GetDataObjectString` match field names case-sensitively. The subsystem is not made on a dedicated server.
- The Fab platform allow-list names only the platforms the plugin was built for (Win64, Android).
- Every attempt of a renewal, the guest fallback, the "sign in again" path, an erase's cleanup and the refresh token
  answered by a password or email change belong to the sign-in they started under: a late 401 from before a sign-out
  never asks the game to sign in, and never renews a guest. Game sign-ins start a new sign-in before they send: a
  renewal or restore still in flight is not used, and an earlier game sign-in loses to a later one.
- Store-change errors carry `Pending` (the change is still kept: offer "Finish", never "Buy again"; Blueprint **Is
  Change Pending**) and the key, shutdown included. A different change under a kept key is refused without touching
  the kept one; the same change finishes it. Resume skips a change being sent.
- Secure storage writes each value through its own uniquely named temporary file; leftovers (old and new names) are
  recovered when newer than the value, and removed by deletes.
