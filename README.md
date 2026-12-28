# OCU CoreSDK — On-Chain-Unlock
**2.0.0** — Blockchain-based physical access control

The Linux ARM64 and Windows x64 packages supply precompiled, obfuscated libraries. Use the supplied library with the matching public header. Read the [Integrator Reference — Access protocol and security integration](OCU_CoreSDK_2.0.0_Integrator_Reference_Security.pdf) for the complete protocol, native and reference HTTP API contracts, status fields, logger event reference and implemented security controls. Start with [installation](#installation-and-upgrade), [host initialization](#lifecycle) and the [integration checklist](SECURITY.md).

## Run the example

[Quick start](QUICKSTART.md) · [HTTP routes](HTTP_API.md) · [Windows TPM](TPM.md) · [Linux OP-TEE](OP-TEE.md) · [Security](SECURITY.md) · [Access protocol](OCU_Access_Protocol_2.0.0.pdf) · [White paper](OCU-WhitePaper-en_2.0.0.pdf)

Verify the distribution before building. From the repository root, run `sha512sum -c SHA512SUMS` in Linux or WSL. Verify the origin of the manifest separately. The example build links the versioned ARM64 library and copies it beside the executable as `libcoresdk.so.2`.

Both bundled libraries use **test mode**, including when the example is built in Release. Copy `test.cfg.example` to `test.cfg` and set your test NFT identifiers. Use an isolated network and a disconnected test load. The example listens on all IPv4 interfaces on port 8080. The relay example can drive GPIO 18. Keep the public demo identity away from live controllers.

The manufacturer injector is optional and requires a compatible, clean binary. The demo needs no injection. Never commit personalized binaries or private configuration. XOR obscures stored strings and provides no secrecy.

## Changelog

### 2.0.0

- **Network and TLS.** The SDK now uses libcurl with mbed TLS for outgoing HTTPS. The reference HTTP host still uses cpp-httplib. Matrix RPC certificate renewal uses a manufacturer-signed check at boot and on mismatch.
- **Ownership.** The device verifies Enjin relay finality and Matrixchain ownership proofs locally. It resumes from verified checkpoints, checks ownership at login and periodically while eligible sessions or signed OPEN routes are active, and refreshes evidence within a 48-hour window or sooner on disagreement.
- **Signed policy.** The wallet signature binds the whitelist, route locks, device and NFT identity, administrator, revision, minimum ownership block and PIN reference. Proofs can refresh independently. Verified ownership loss removes admin privileges while allowing recovery under a valid historical policy.
- **Authorization.** Protected requests recheck the signed policy and applicable delegation or admin evidence. Expired delegations invalidate affected sessions. Security events revoke active sessions.
- **Emergency PIN.** No default PIN. The signed PIN configuration takes effect after a successful whitelist commit. Failed attempts and lockout time survive restarts. A failed checkpoint write denies emergency access.
- **Memory and web sessions.** Secure strings, masked PIN state, scoped wiping, `Core_StartWeb` and `Core_ClearThreadBuffers` reduce sensitive copies. `Core_GetPublicStatus` reports sync, connectivity, ownership, PIN availability and storage health.
- **Hardware-backed integrity.** Optional signed activation of Windows TPM 2.0 or Linux OP-TEE protects committed policy state independently of whether a PIN is configured. TPM NV and OP-TEE RPMB add rollback protection; OP-TEE REE FS and software have no equivalent independent rollback anchor. Hardware recovery, protected identity metadata and EEPROM replacement are handled through the SDK.
- **Upgrade.** Back up the entire storage directory. Keep the existing device identity. A compatible signed policy retains its PIN. Incompatible archives require a new signed policy. Linux hosts must relink against `libcoresdk.so.2`.

See the [security and migration notes](SECURITY_AND_MIGRATION.md) for deployment details. Entries below describe the releases in which features first appeared.

### v1.3.6
- **Security:** Upgraded emergency PIN verification with `mbedTLS`, 5000-iteration key stretching, Serial Number salting, and RAM auto-zeroization.
- **Configuration.** Consolidated storage paths and log rotation settings.
- **Fix:** Resolved frontend routing issue where overwritten routes reverted to defaults upon device reboot.
- **BREAKING CHANGE:** Existing emergency PINs must be regenerated to support the new 5000-iteration salted hash mechanism.

### v1.3.5
- **Optimization**: reduced logging frequency for specific security events to prevent log file bloat

### v1.3.4
- **Fix**: rpc offline state handling and minor fixes

### v1.3.3
- **Security improvements**: general hardening of the core security architecture

### v1.3.2
- **Thread & buffer optimization**: internal thread management and memory buffers enhanced for maximum stability under heavy load

### v1.3.1
- **RPC cert cross-check**: server-signed cert hash (ECDSA P-256) verified against direct RPC connection at every session start
- **CryptoMaze**: anti-debug custom on sr25519 signature verification
- **Auto-recovery**: device resolves cert changes without reboot via poll probe
- `Core_GetOwnershipStatus`: public endpoint for admin ownership flag on login page
- `Security codes updated`: S21 = cross-check failed, S22 = signature invalid
- `Core_RegisterRoute`: rejects reserved pid "whitelist"
- **BREAKING**: RPC URL must be `https://rpc.matrix.blockchain.enjin.io` — custom RPC endpoints are no longer supported (cert cross-check requirement)

### v1.3.0
- **Signed whitelist**: all changes (add, remove, route locks) are staged in a provisional copy and activated only after the admin signs the geometric nonce with their wallet (sr25519)
- `Core_Admin_SaveWhitelist`: starts the `ocu:10` signing session for the provisional whitelist
- `Core_Admin_IsWhitelistDirty`: returns whether the provisional list differs from the active one
- `Core_Admin_DiscardChanges`: reverts the provisional whitelist to the last signed version
- **SecureEnclave v1**: `mprotect`-protected memory pages with shadow verification
- **TLS certificate pinning**: TOFU pinning on the RPC endpoint at boot; mismatch triggers a security alert
- **RPC response verification**: `state_queryStorageAt` cross-checks CID/TID from the blockchain response against enclave-protected values to prevent storage key substitution attacks
- Added protection for configuration strings in distributed binaries.
- **Security event logging**: coded alerts for debugger detection (S1), timing anomalies (S2), code modification (S3-S4), memory tampering (S11-S14), RPC MITM (S20-S22), TLS certificate mismatch (S30-S31)
- **Vault V3**: a single `vault.enc` stores admin address, NFT token ID, PIN hash, signed whitelist blob, geometric nonce, and whitelist signature, all protected by AES-256-GCM with random IV
- `admin_ownership_lost` flag in security status — warns if the signing admin no longer owns the NFT
- `Core_Poll` and route handlers: 200 instead of 401 for expired sessions (frontend compatibility)
- Frontend: Sign & Save / Discard buttons in header bar; ownership warning alert

### v1.2.3
- `StartSession`: EEPROM check (`tokenId == 0`) moved before the server call — returns `eeprom_missing` + emergency flag without contacting the gateway
- `PollSession`: EEPROM check now takes priority over server status, so a missing EEPROM is detected even when the server is online

### v1.2.2
- `Core_Poll`: log labels `ADMIN`/`GUEST` instead of `ADMIN_NFT`/`GUEST_NFT`
- `Core_Poll`: rejection events logged — `invalid_signature`, `nft_rejected`, `guest_blocked_no_list`
- `ValidateAccess`: whitelisted addresses are no longer added to pending on ADMIN route rejection
- `getAuthorizedSession`: log role reflects actual user role (`actualRole`), not the minimum required by the route

### v1.2.1
- `Core_Emergency`: emergency PIN now activates when EEPROM is missing (`token_id == 0`), regardless of server reachability
- NONE route: real role now detected (ADMIN/GUEST/NONE) — unknown addresses are added to the pending list only
- `Core_GetAddress`: new — returns wallet address associated with a UUID session

### v1.2.0
- `WhitelistEntry`: name, `valid_from` / `valid_to`, recurring schedule
- NONE route: open access with wallet trace logging
- `Core_RegisterRoute`: `allow_open` flag for runtime GUEST→NONE toggle
- `Core_SetRouteMode`: timed open/lock with automatic revert
- `Core_Admin_GetNftInfo`: token existence + owner lookup (no auth required)
- `Core_Admin_GetDeviceLabel` / `SetDeviceLabel`: persistent device name
- SID label encodes `deviceLabel|routeTitle` for wallet display
- AES vault: random IV per write
- Emergency PIN lockout capped at 240 min; reset by correct PIN or ADMIN auth

---

## Scope

OCU CoreSDK is designed for **residential, SMB, and small-to-medium installations**. The standard $5/device license covers deployments where scale and criticality do not require enterprise-grade certification.

**Standard license covers:**

- Homes, apartments, small offices, co-working spaces
- Boutique hospitality (under 50 access points)
- Single ATMs or isolated banking terminals (non-networked)
- Individual safes and storage units in residential or SMB contexts
- Single-site CCTV and surveillance
- Luxury automotive (individual vehicles)

**Enterprise license required when:**

- Scale: 50+ access points or 200+ devices
- Criticality: bank vaults, ATM networks, critical infrastructure
- Certification: FIPS 140-2, PCI-DSS, ISO 27001 or equivalent required
- Architecture: SaaS platforms or multi-tenant deployments built on the SDK

The trigger is **scale + criticality + certification** — not the industry sector. A single ATM in a small branch qualifies for standard licensing. A national ATM network requires Enterprise.

Architectural choices that reflect the standard scope:

- Generic emergency PIN instead of per-user HSM
- Public Enjin RPC endpoint instead of self-hosted node
- Single `.so` / `.dll` instead of microservice architecture
- SQLite-free — encrypted flat files only

---

## Overview

OCU is an embedded access control system. Wallet signatures identify callers, NFT ownership on **Enjin Matrixchain** establishes administrator authority, and a signed whitelist delegates guest access.

**Stack**

- **CoreSDK** provides the public C API, wallet verification, ownership checks and signed access policy.
- **Host application** registers routes and hardware callbacks. The reference HTTP server uses cpp-httplib.
- **Wallet** signs login requests and policy changes.

---

## Authentication Model

1. The wallet signs the session nonce. The host polls with the original PID and nonce.
2. CoreSDK verifies the sr25519 signature, then checks the route requirement. An admin must establish ownership. A delegated guest must satisfy the active signed policy and time constraints.
3. On success, the SDK runs the registered hardware action, if any. Subsequent protected requests must call `Core_CheckAccess` again.

Three access roles are available.

| Role | Who enters | Whitelist required |
|------|------------|-------------------|
| `ADMIN` | NFT token owner only | No |
| `GUEST` | Valid delegated wallets or an authorized administrator. Offline emergency access has separate conditions. | Yes for delegated guests and the signed PIN |
| `NONE` | Anyone with a wallet | No — trace only |

A **NONE** route accepts a verified wallet for public access. It only triggers hardware when an action is bound. Never bind a relay to a provisioning or identity-only route.

---

## SID Payload Format

The SID is the universal authentication payload — the same bytes go into QR, NFC (NDEF), or BLE.

### Standard sessions (00–04)

```text
ocu:<type:2 hex><nonce:22 characters><label:hex-encoded UTF-8>

00 = GUEST  non-persistent
01 = GUEST  persistent (redirect)
02 = ADMIN  non-persistent
03 = ADMIN  persistent (redirect)
04 = NONE   (trace only)
```

The wallet parses the standard payload as follows.

- `substring(4,6)` for the type
- `substring(6,28)` for the nonce
- `substring(28)` decoded from hexadecimal to UTF-8 and split on `|` for device label and route title

The 10 timestamp digits are `(milliseconds / 100) % 10^10` — tenths of a second, modulo-wrapped to 10 digits. The wallet uses this value to compute the session countdown without any server communication. The modulo wraps every ~31 years.

### Whitelist signature session (10)

Used when the admin commits whitelist changes.

```text
ocu:10OCU_<serialized byte length:8 hex><SHA-256 digest:64 hex>
```

The eight digits encode the byte length of the canonical serialization. The number of whitelist entries alone cannot determine this length.

The signed policy binds entries, route locks, the device and NFT identity, administrator, minimum ownership block, revision and PIN reference. The wallet signs the nonce. The SDK rejects a changed policy or a different signer at commit.

The latest proof bytes and state root can change without altering this policy. The SDK verifies ownership evidence separately against the signed identity and block floor.

---

## Vault and policy storage

The SDK manages the following files. Back them up together while the host is stopped. Use the public API to change the policy.

| File under `Data/` | Purpose |
| --- | --- |
| `vault.enc` | Encrypted policy with administrator signature, whitelist, route locks and PIN reference |
| `vault.checkpoint` | Authenticated policy digest, block floor, revision, owner, revocation state and PIN attempt state |
| `vault.pending` | Staged ciphertext during a commit or interrupted promotion |
| `ownership.enc`, `ownership.checkpoint` | Independently refreshed ownership evidence and its checkpoint |
| `policy-ownership-0.enc`, `policy-ownership-1.enc` | Alternating historical evidence for policy recovery, when present |

Keep the entire directory together, including shared proof data, pending files and synchronization state.

### Encrypted policy

The vault protects the signed whitelist, schedules, route settings and PIN reference with authenticated encryption. Keep the complete storage directory private. Editing individual files can make the policy unavailable.

### Activating changes

Changes remain pending until the administrator signs them. Use `Core_Admin_IsWhitelistDirty` to check for pending changes and `Core_Admin_DiscardChanges` to revert them.

Before activation, the SDK verifies the signature and ownership, requires a higher revision and rejects a lower ownership block. The same finalized block can support a later revision.

The SDK saves historical evidence, writes `vault.pending`, commits its digest in `vault.checkpoint`, then promotes the pending file. After interruption, only a matching authenticated policy can be accepted. A failed storage check can prevent the update. Keep the complete directory available for recovery.

### Device label

The SDK stores the human-readable label separately in plaintext. Use a trailing directory separator in `vault_path` to place this file in the storage base directory.

```text
device_label.txt
```

It contains the human-readable device name, up to 20 characters.

---

## Lifecycle

```cpp
Core_Configure(&hw);          // GPIO, EEPROM callbacks
Core_ConfigureStorage(&cfg);   // serial, key, RPC URL, paths
if (!Core_Init()) return EXIT_FAILURE;  // stop on initialization failure

Core_RegisterRoute("relay",    CORE_ROLE_GUEST, "DOOR-1",         nullptr, true);
Core_RegisterCommand("relay",   18, 2000);  // GPIO 18, 2s pulse
Core_RegisterRoute("accesses", CORE_ROLE_ADMIN, "ACCESS CONTROL", "/accesscontrol", false);
Core_RegisterRoute("admin",    CORE_ROLE_ADMIN, "ADMIN PANEL",    "/setting",        false);

// Check registration results before serving requests.
// Core_Init() can return while the ownership worker is still syncing.
// Serve requests, call Core_CleanExpired() periodically, then stop the host.

Core_Shutdown();
```

---

## API Reference

The names below are native C API exports. The [Integrator Reference](OCU_CoreSDK_2.0.0_Integrator_Reference_Security.pdf) specifies result envelopes and the separate reference parent HTTP routes. A native HTTP-like code does not establish that the parent exposes an identical URL or response.

### Lifecycle

| Function | Description |
|----------|-------------|
| `Core_Configure(hw)` | Set GPIO/EEPROM callbacks before initialization. Keep callbacks and the configuration alive. |
| `Core_ConfigureStorage(cfg)` | Set runtime paths and options. `NULL` fields are ignored |
| `Core_Init()` | Load signed vault and initialize session manager |
| `Core_Shutdown()` | Flush log, cleanup |
| `Core_CleanExpired()` | Explicit maintenance of expired sessions. The SDK also runs its own cleanup. |

### Route registry

| Function | Description |
|----------|-------------|
| `Core_RegisterRoute(pid, role, title, redirect, allow_open)` | Register an access point |
| `Core_RegisterCommand(pid, pin, ms)` | Bind GPIO relay to a route |
| `Core_GetRoutes()` | List all registered routes (for admin panel) |
| `Core_SetRouteMode(uuid, pid, mode, valid_until)` | Stage NORMAL, OPEN or LOCKED on an eligible GUEST route. Sign and commit to activate it. |

### Auth flow

| Function | Description |
|----------|-------------|
| `Core_Start(pid, cookie_uuid)` | Begin a session. Keep the returned `session_uuid` on the server. |
| `Core_StartWeb(pid, uuid, cookieOut, capacity)` | Receive the internal UUID separately from JSON using a writable `CORE_COOKIE_BYTES` (128-byte minimum) buffer; 400 invalid_buffer. Keep UUID server-side and wipe the temporary buffer. |
| `Core_ClearThreadBuffers()` | Wipe SDK result buffers on the calling thread after copying required fields. |
| `Core_GetSessionPayload(nonce)` | Retrieve SID and nonce for the existing flow; 200 ok, 400 invalid_nonce or 404 expired. Restrict access to the pending context. |
| `Core_Poll(pid, nonce)` | Continue authentication or confirm a signed policy commit. The SDK runs any registered action on successful access. Read the role from the result. For a persistent wallet session, use Core_GetAddress with the internal UUID. |
| `Core_Emergency(nonce, pin, pid)` | Guest access in eligible offline or recovery conditions. Requires a valid nonce and a PIN committed in the signed policy. |
| `Core_Logout(uuid)` | Invalidate session |

### Administration (requires ADMIN session unless marked public)

| Function | Description |
|----------|-------------|
| `Core_Admin_GetWhitelist(uuid)` | Active or provisional entries (address, valid_from, valid_to, name). Current native response does not serialize recurring schedules. |
| `Core_Admin_GetPending(uuid)` | Pending applicant addresses (up to 10); not an audit trail or an authorization list. |
| `Core_Admin_ApproveAddress(uuid, addr, name)` | Promote pending → whitelist (provisional) |
| `Core_Admin_AddAddress(uuid, addr, name, valid_from, valid_to, schedule_json)` | Stage a new delegated address |
| `Core_Admin_RemoveAddress(uuid, addr)` | Revoke access (provisional) |
| `Core_Admin_SaveWhitelist(uuid, pid)` | Start `ocu:10`. Complete wallet signing and poll until `whitelist_saved`. |
| `Core_Admin_IsWhitelistDirty(uuid)` | Returns `{ dirty: true/false }` — provisional ≠ active? |
| `Core_Admin_DiscardChanges(uuid)` | Revert provisional to last signed version |
| `Core_Admin_UpdatePin(uuid, pin)` | Stage emergency PIN (4–128 bytes native; reference UI restricts 4–8 decimal digits). 200 staged; 400 pin_too_short/pin_too_long; 403 forbidden/pin_backend_unavailable. Sign to activate. |
| `Core_Admin_GetSecurityStatus(uuid)` | Protected status: PIN timer, detected/active hardware, secure storage, rollback protection, identity and recovery. |
| `Core_Admin_EnableHardwareSecurity(uuid)` | Stage hardware integrity protection; optional PIN. 200 staged with signature_required=true; 403 forbidden, 409 transition/backend/ownership conflict, 500 backend_error. Sign to activate. |
| `Core_Admin_DisableHardwareSecurity(uuid)` | Same staging response contract; sign the switch to software. Existing hardware PIN is cleared unless a fresh replacement PIN is staged. |
| `Core_Admin_RecoverHardwareSecurity(uuid)` | Authorized online recovery of a recognized hardware binding; destructive to local access policy. 200 recovered/restart_required; 403 forbidden; 409 recovery conflict; 500 backend_error. Inspect status and re-enroll. |
| `Core_Admin_RecoverTPM(uuid)` | Windows compatibility alias for hardware recovery; 409 tpm_unavailable on other platforms. |
| `Core_Admin_GetLogs(uuid, n)` | Last N access log lines |
| `Core_Admin_Reboot(uuid)` | Async reboot (500 ms delay) |
| `Core_Admin_GetNftInfo()` | Public native informational lookup of token and owner; 200 eeprom_missing if no live token, 503 rpc_error on RPC exception. Not proof of ownership or permission to enroll. |
| `Core_Admin_GetDeviceLabel()` | Get device label (no auth required) |
| `Core_Admin_SetDeviceLabel(uuid, label)` | Set device label (max 20 bytes) |

### Authorization

| Function | Description |
|----------|-------------|
| `Core_GetRole(uuid)` | Returns `CORE_ROLE_ADMIN`, `CORE_ROLE_GUEST`, `CORE_ROLE_NONE` or `CORE_ROLE_UNKNOWN` for absent or invalid sessions. |
| `Core_CheckAccess(uuid, pid)` | Revalidate the session and check the route requirement on each protected request. |
| `Core_GetAddress(uuid)` | Returns wallet address associated with a UUID session |

### Diagnostics

| Function | Description |
|----------|-------------|
| `Core_GetVersion()` | SDK version string |
| `Core_IsServerOnline()` | Reported connectivity, including active synchronization |
| `Core_GetPublicStatus()` | Public readiness, ownership, PIN and storage information |
| `Core_GetOwnershipStatus()` | Compatibility entry point for the same public JSON |
| `Core_GetTokenID()` | Token ID from EEPROM or override |
| `Core_HandleHardwareReset()` | Call every ~100 ms, handles ≥10 s physical reset |

#### Public status

| Fields | Interpretation |
| --- | --- |
| `login_state`, `server_online`, `sync_in_progress`, `in_sync`, `loading`, `sync_retry` | Show progress during synchronization. Keep admin login disabled until ready. Active sync reports online. |
| `ownership_verified`, `nft_owner_changed`, `ownership_absent`, `admin_ownership_lost` | Distinguish an unresolved check from verified loss. Warn the owner when loss is confirmed. |
| `guest_during_sync` | Guest continuity hint; only the SDK can authorize an eligible request. |
| `ownership_emergency` | Ownership verification emergency, distinct from an ordinary synchronization retry. |
| `eeprom_recovery`, `eeprom_reconfiguring`, `eeprom_error` | Missing/unreadable chip, replacement in progress or identity transition fault. |
| `pin_set` | Usable PIN configured; does not establish that it is unlocked or that the route permits it. |
| `disk_full`, `storage_error`, `pin_storage`, `whitelist_storage`, `proof_storage` | Per-target results are `ok`, `full` or `io_error`. Check free space and permissions before retrying. |
| `whitelist_update_blocked`, `proof_update_blocked` | Identify which update could not be stored. |

The protected security endpoint also reports `audit_write_error` and `audit_write_failures`. See [HTTP routes](HTTP_API.md). These public fields guide the UI. Authorization remains an SDK decision.

---

## Emergency Mode

Emergency access requires an eligible offline or degraded ownership/EEPROM recovery context, a valid session nonce for the requested PID, a currently eligible GUEST route and an active verified policy with a signed PIN. An EEPROM fault alone grants no access. ADMIN routes remain unavailable through this path.

Stage a PIN using `Core_Admin_UpdatePin`, then save and sign the whitelist. The native API accepts 4–128 bytes; the reference parent UI uses 4–8 decimal digits. An unset PIN disables offline guest access. The legacy `default_pin` field is ignored.

| Core_Emergency result | Meaning |
| --- | --- |
| 200 `verified` | The SDK completed the emergency check and ran the configured action, if any. |
| 401 `invalid_pin` | The attempt failed and was recorded. |
| 403 `emergency_not_allowed` | The route or PIN configuration is ineligible. |
| 401 `expired`, `session_not_found`, `session_revoked`, `security_error`, `ownership_refresh_required`, `pin_not_configured` or `emergency_not_allowed` | Request a fresh eligible session or resolve the underlying policy/backend fault. A generic 401 is not necessarily a wrong PIN. |
| 404 `not_found` | PID is not registered. |
| 409 `conflict` | Effective online access conflicts with emergency mode. |
| 429 `pin_locked` or `locked` | Wait for the SDK-provided `remaining` seconds. |
| 500 or 507 `pin_storage_error` | The checkpoint could not be safely updated. Check storage before retrying. |

### PIN lockout

Lockout progression after 3 failed attempts:

| Attempt | Wait |
|---------|------|
| 3 | 5 min |
| 4 | 10 min |
| 5 | 20 min |
| 6 | 40 min |
| 7 | 80 min |
| 8 | 160 min |
| 9+ | **240 min** (cap) |

The SDK persists attempt accounting before granting access; a crash can consume an attempt. Restart preserves the count. Waiting releases the lock while retaining the progression. A backend reload can restart a pending interval; OP-TEE REE FS adds a five-minute cold hold. Display the returned remaining seconds rather than calculating an independent timeout.

A correct PIN must persist the reset before access. A successful admin login also requests a reset. If that write fails, the previous count remains. Monitor `PIN_RESET_WRITE_FAILED`.

The software PIN path uses a salted, stretched verifier. Hardware-backed PIN verification uses the selected backend; OP-TEE compares the PIN inside the TA and does not export its verifier. Choose a long unpredictable PIN. Do not treat software storage as equivalent to hardware protection.

---

## Hardware integrity protection

New deployments begin in software mode. Hardware detection is not activation. Use the protected status API to identify the detected backend and active storage.

| Backend | Policy integrity and PIN state | Independent rollback protection |
| --- | --- | --- |
| Software | Authenticated local state and software PIN verification | No |
| TPM 2.0 (Windows) | Local broker, NV epoch and optional PIN_FAIL slots; optional NV identity metadata | NV policy generation protection |
| OP-TEE + RPMB (Linux) | Signed TA, protected PIN comparison, timer and RPMB record | RPMB |
| OP-TEE + REE FS (Linux) | Signed TA with filesystem-backed protected storage | No RPMB-equivalent rollback protection |

1. Log in online as the verified owner. Stage hardware activation using the admin API.
2. Optionally stage a new PIN; hardware integrity does not require one. Sign and commit once.
3. Confirm `whitelist_saved` and inspect the protected status, including `hardware_enabled`, `security_backend`, `secure_storage` and `whitelist_rollback_protection`.
4. To disable hardware, stage and sign the transition. A replacement PIN must be entered to enable emergency access in software again. Never silently fall back from an enrolled unavailable hardware backend to a software PIN.

Use the reference parent for the UI, the PDF for the full protected status and recovery contract, and [TA integration](TA/README.md) for manufacturer requirements.

---

## Whitelist Entry Schema

```json
{
  "address": "efXxxx...xxxYYYY",
  "name": "Mario Rossi",
  "valid_from": 1700000000,
  "valid_to": 1800000000,
  "schedule": [
    { "days": [1,2,3,4,5], "from": "08:00", "to": "18:00" }
  ]
}
```

All fields except `address` are optional and independent.

- `valid_from` / `valid_to` are Unix timestamps (`0` = no limit)
- `days`: `0 = Sun` … `6 = Sat`

Route locks are stored inside the signed whitelist blob as entries shaped like:

```json
{
  "pid": "relay",
  "mode": 2,
  "valid_until": 0
}
```

---

## Filesystem Layout

Keep the application on firmware flash and the state on persistent writable storage. A volatile filesystem loses the lockout state and verified checkpoints at power loss. For `vault_path=/data/`, the SDK creates `/data/Data/` and migrates recognized legacy files when possible.

| Example path | Contents |
| --- | --- |
| `/firmware/libcoresdk.so.2.0.0` | Linux shared library |
| `/firmware/certs/cacert.pem` | Trusted CA bundle |
| `/data/Data/` | Vault, ownership evidence, shared proof data, pending files and checkpoints |
| `/data/access_log.txt` | Separately configured rotating log |
| `/data/device_label.txt` | Device label for the example base path |

### Why separate them

- Whitelist and proof growth require space for both the current files and temporary replacements. Use the update status fields to detect blocked writes.
- Keep one writer per storage directory. Stop the host and back up the entire directory before an upgrade.
- Log rotation is independent of policy storage. Use the supported physical reset procedure when decommissioning a device.

### Storage configuration in the host application

```cpp
CoreStorageConfig cfg = {};
cfg.log_path       = "/data/access_log.txt";
cfg.vault_path     = "/data/";  // base directory, SDK appends Data/
cfg.ca_bundle_path = "/firmware/certs/cacert.pem";
Core_ConfigureStorage(&cfg);
```

---

## Implemented security protections

| Area | Controls |
| --- | --- |
| Authentication | sr25519 wallet verification, PID and session binding, challenge expiry and single-operation handling |
| Chain verification | GRANDPA finality and authority transitions, authenticated Matrixchain state, local ownership proof verification, incremental checkpoints and live-check-triggered refresh |
| Authorization | Signed whitelist, delegation schedules, signed route overrides, per-request checks and revocation |
| Persistent state | Authenticated encryption, signed policy commitment, revision and block floors, historical ownership witness and interrupted-commit recovery |
| Emergency access | No default PIN, route-specific eligibility, persistent progressive lockout, owner-authorized reset and storage failure handling |
| Hardware integrity | Signed activation, TPM NV policy anchor or OP-TEE protected record, optional PIN, RPMB replay protection when active, enrolled-backend consistency checks |
| Runtime integrity and memory | Anti-debug and runtime integrity checks, security-event session revocation, secure buffers, masked state and scoped wiping |
| Secure communication | libcurl with mbed TLS, certificate-chain and hostname validation, manufacturer-signed Matrix RPC pin checks |
| Web sessions and operations | Separate opaque browser token mapping in the reference parent, result-buffer cleanup, rotating security logs, public readiness and protected diagnostics |

The PDF gives the detailed inventory and limitations. The [backend comparison and validation notes](SECURITY_AND_MIGRATION.md#hardware-backend-comparison) distinguish protected storage from replay resistance. These controls are not a certification; hardware-specific guarantees depend on the platform and selected backend. Secure boot, authenticated OTA, physical enclosure and actuator protection remain manufacturer responsibilities.

## Security Notes

- **File protection.** Restrict access to the supplied library, configuration, state and backups. Obfuscation does not replace filesystem permissions.
- **Wallet verification.** The SDK verifies sr25519 signatures. A standard nonce combines `OCU_`, eight random hexadecimal digits and ten timestamp digits. Pending QR sessions expire after 120 seconds.
- **Signed whitelist.** Entry, schedule, lock and PIN changes take effect after wallet approval. Only GUEST routes registered with `allow_open=true` should accept overrides. Validate access on each request. Clear the host session after an SDK revocation.
- **Ownership.** Ownership verification binds the collection, token and address to authenticated Matrixchain state. The live check can trigger evidence refresh. A negative quick check alone cannot establish loss.
- **TLS.** The SDK checks the CA chain and hostname. It obtains signed Matrix RPC pin information from OCU at startup and requests renewed verification on mismatch. The relay uses a separate endpoint.
- **Memory.** Secure strings, protected buffers, masked PIN state, protected pages and explicit wiping limit exposure. Host copies and memory dumps require separate protection. TrustZone requires a compatible platform and provisioned trusted application; Windows TPM protection requires the matching local broker.
- **Security logging.** Integrity events can revoke all sessions. A delegation that expires invalidates the associated guest sessions. A network outage alone does not establish tampering.
- **EEPROM.** A missing token prevents normal ownership verification. A missing chip (zero or an invalid read) pauses identity-dependent ownership synchronization and revokes active sessions. An eligible emergency path can use the previous valid signed policy. The worker checks identity before collection and again before committing evidence; it retains compatible verified progress and revalidates connectivity when the chip returns. A stable replacement retires the old assignment and requires online commissioning. Physically protect the chip.

---

## Multi-Zone Offline Access (integrator pattern)

The signed emergency PIN is device-wide. For room-level restrictions, combine a successful emergency check with a local factor authorized for the requested zone. Register the authentication route without an SDK hardware command. This keeps the relay under the integrator's control until both checks succeed.

```cpp
// Register once at startup. Do not bind a relay to this route.
Core_RegisterRoute("auth", CORE_ROLE_GUEST, "AUTH", nullptr, false);

// In the offline request handler, use the nonce issued for this route.
// The host supplies the zone check, JSON parsing and relay functions.
if (verify_local_factor_for_zone(zone, request)) {
    CoreResult result = Core_Emergency(nonce, pin, "auth");
    const bool allowed = result.http_code == 200 &&
                         json_status_equals(result.json_payload, "verified");
    Core_ClearThreadBuffers();
    if (allowed) integrator_fire_relay(zone);
}
```

Bind both checks to the same request and zone. Consume a successful authorization once. Clear the host PIN buffer on every exit. For online wallet access, use the wallet login flow instead. A shared emergency PIN cannot identify an individual wallet.

The room PIN or secondary factor distribution is entirely the integrator's responsibility — the Core has no knowledge of it.

> **Wallet security and additional layers**
>
> OCU KeyStore (the wallet) employs Argon2id key derivation and libsodium encryption to protect private keys. Extracting them from a correctly configured smartphone is non-trivial under normal conditions. However, if the smartphone running the wallet is compromised by malicious software, the following risks apply regardless of the wallet's own protections:
>
> - **During signing** — malware with sufficient privileges could intercept the private key in memory at the moment of use
> - **During seed phrase backup** — the mnemonic is necessarily available in memory when displayed; malware with sufficient privileges could access it at this moment
>
> A compromised smartphone may therefore expose the private key itself, enabling an attacker to sign from any device silently and indefinitely. Smartphone hygiene is a critical component of the overall security posture, not an optional consideration.
>
> A local factor on the controller can limit the impact of a compromised phone. Require it before starting the SDK flow and bind its result to that request. A dedicated, maintained phone can further reduce exposure. The controller and its relay path still need independent protection.

---

## Configuration

### Installation and upgrade

1. Obtain the platform library and matching `CoreSDK.h` from the authorized distributor. Verify the package before installing it.
2. Install the supplied library and its links in a protected directory. Link your host against the supplied library. On Windows, deploy the matching TPM service if hardware protection is required. On Linux, deploy the matching signed TA and libteec according to [TA integration](TA/README.md). For a host previously linked to an earlier major release, update the host linkage to `libcoresdk.so.2`.
3. Give the service account access to the required hardware, CA bundle and writable storage. Keep the library and configuration under installer control.
4. Set the [storage paths](#storage-configuration-in-the-host-application) before `Core_Init()`. Confirm `Core_GetVersion()` returns `2.0.0`. Wait for readiness through `Core_GetPublicStatus()` before enabling administrator login.

For an existing installation, stop the host and back up the full storage directory before replacing the library. Preserve the device identity and storage base path. See [migration and recovery](SECURITY_AND_MIGRATION.md#migration).

### Runtime settings

| Setting | Purpose |
| --- | --- |
| `vault_path` | Persistent base directory. The SDK creates the `Data/` subdirectory. |
| `log_path` | Access log location writable by the service account. |
| `log_max_bytes`, `log_keep_lines` | Log rotation threshold and retained lines. |
| `ca_bundle_path` | Readable path to the approved CA certificates. |

Use the device identity and network settings assigned to your installation. Contact the supplier if these need to change.

---

## Trust model and architecture

CoreSDK starts from the configured Enjin genesis trust anchor or an authenticated verified checkpoint. It checks GRANDPA authority transitions and relay finality, verifies the Matrixchain head against relay state and checks the token account proof against the resulting Matrixchain state root. The RPC supplies evidence. The SDK decides whether that evidence matches the device and wallet.

The OCU gateway relays wallet messages, handles licensing and supplies manufacturer-signed Matrix RPC certificate information. Its availability affects online access. The host controls the actual relay wiring, cookie handling and enforcement of protected routes.

See the [security and migration notes](SECURITY_AND_MIGRATION.md) for recovery requirements and offline limits.

### What this means in practice

- The first bootstrap can take time. Later synchronizations reuse verified state when available.
- Online ownership checks run at login. The periodic check runs approximately every 55 minutes while an eligible administrator or authenticated delegated guest session is active, or while an administrator-signed OPEN route remains active. Emergency PIN sessions and ordinary public NONE routes do not by themselves trigger the periodic quick check. The normal proof window is 48 hours. Refresh is scheduled 30 minutes early. Conflicting results or invalid data can trigger an earlier refresh.
- A verified transfer removes the old owner’s administrative authority. A valid historical ownership witness can preserve signed guest and emergency access, including guest continuity for the historical policy signer on an eligible GUEST route. During sync, the checkpoint signer can qualify as a guest; an explicit delegation in that path must satisfy its schedule.
- Offline verification establishes a historical state. A disconnected device cannot immediately observe an NFT transfer. Protect the device clock, firmware, local storage and update channel.

### Comparison with traditional access control systems

| Property | Server-managed example | OCU CoreSDK 2.0.0 |
| --- | --- | --- |
| Administrator authority | Account database | Wallet signature and verified NFT ownership |
| Delegation | Server access rules | Locally verified signed policy |
| Offline access | Installation-specific fallback | Eligible guest route with an active signed PIN |
| Revocation | Database update and propagation | Verified ownership change or newly signed guest policy |
| Audit trail | Installation-specific | On-chain ownership events and separate device access logs |
| Operational dependencies | Server, controller and host | Chain verification, gateway availability, controller, clock and host |

---

## Provisioning Guide

### 1. Prepare the device

Install the supplied library and check the device assignment against the delivery record. Verify the expected token using `Core_GetTokenID()`. Resolve a missing or unexpected token with the supplier before enrollment.

### 2. Check readiness

Confirm that the device clock, CA bundle and storage are available. Monitor `Core_GetPublicStatus()` during initial synchronization. A missing policy alone does not establish that a device is available for enrollment.

### 3. Enroll the owner

The customer installs the OCU Wallet app and generates or imports a wallet. In the example below, the host exposes a temporary claim flow. Verify the new owner with a separate ADMIN login, then sign the initial policy. The host must disable the claim flow after provisioning.

### Optional host-managed enrollment

Use this pattern only if your installation includes an authorized enrollment service. Devices with an assigned owner can proceed directly to administrator login.

A NONE route proves control of a signing wallet. It cannot prove entitlement to claim a device. Require an authenticated enrollment state and a one-time claim authorization tied to the device and customer.

1. Initialize the SDK successfully. Only an explicitly unclaimed device may expose the temporary claim endpoint. A missing vault or a failed boot is insufficient.
2. Start a persistent NONE session without a hardware action. After a verified poll, copy the wallet address with `Core_GetAddress(uuid)`. Reject empty results. Clear thread buffers after copying.
3. Send the authenticated provisioning request with serial, collection, token and the verified wallet address. Enforce single-use claims and handle duplicate requests safely.
4. Use `Core_Admin_GetNftInfo()` for progress only. Confirm the new owner through a fresh ADMIN login and a signed policy commit. Disable the host's claim endpoint and invalidate its temporary session.

#### Handling an enrollment response

The enrollment service determines which claim operations are permitted. Map the following examples to its documented response codes.

- **HTTP 409/403.** Stop the claim, clear the temporary session and request authorized recovery.
- **HTTP 200/201.** Wait for verified ownership and complete the administrator flow. The SDK writes the policy after a successful signature commit.
- **Timeout or unknown state.** Keep access disabled and reconcile with the provisioning service before retrying.

#### Host integration example

```cpp
// Host-provided enrollment and error handling are illustrative.
if (!Core_Init()) return EXIT_FAILURE;
if (manufacturer_enrollment_authorized()) {
    if (!Core_RegisterRoute("claim", CORE_ROLE_NONE, "CLAIM DEVICE",
                            "/claim/complete", false)) {
        Core_Shutdown();
        return EXIT_FAILURE;
    }
    // Never bind a relay to this route. Check enrollment on every request.
    // After a verified poll, resolve the persistent UUID on the server.
    // Close the endpoint and invalidate the claim session on completion.
}
```

---

## Resources

See the [Linux ARM64 hardening guide](SECURITY_BEST_PRACTICES.md), [technical security notes](SECURITY_AND_MIGRATION.md), [release checklist](SECURITY.md) and [third-party notices](THIRD_PARTY_NOTICES.txt).

| Resource | URL |
|----------|-----|
| Enjin Docs | `https://docs.enjin.io` |
| Matrixchain overview | `https://docs.enjin.io/enjin-blockchain/enjin-matrixchain` |
| MultiToken pallet | `https://docs.enjin.io/docs/multitoken-pallet` |
| Minting guide | `https://docs.enjin.io/docs/minting-a-token` |
| FuelTank guide | `https://docs.enjin.io/guides/platform/managing-users/using-fuel-tanks` |
| FuelTank pallet | `https://docs.enjin.io/enjin-blockchain/enjin-matrixchain/fuel-tank-pallet` |
| Console explorer | `https://console.enjin.io` |
| RPC endpoint (firmware) | `https://rpc.matrix.blockchain.enjin.io` |
| RPC endpoint (wallet) | `wss://rpc.matrix.blockchain.enjin.io` |
| Canary testnet faucet | `https://docs.enjin.io/getting-started/using-enjin-coin` |

---

## Audit Trail

Ownership changes and local access decisions have separate audit trails.

### On-chain audit trail (ownership)

Enjin Matrixchain records NFT mint and transfer events. These establish ownership history. The signed guest policy, PIN attempts and physical access events stay outside that history.

### Local access log (owner-controlled)

The device records authorization decisions under the owner’s retention policy. Restrict access to logs and backups. An authorization event alone cannot establish that a door physically opened or a person entered.

### Access log format

```text
[2026-05-16 12:34:56] PID: relay | Addr: efXxxx...xxYYYY | Status: SUCCESS | TYPE: ADMIN
[2026-05-16 12:35:10] PID: relay | Addr: efXxxx...xxZZZZ | Status: SUCCESS | TYPE: GUEST
[2026-05-16 12:36:00] PID: relay | Addr: efXxxx...xxWWWW | Status: SUCCESS | TYPE: NONE_ACCESS
[2026-05-16 12:40:00] PID: relay | Addr: LOCAL_USER | Status: SUCCESS | TYPE: EMERGENCY_PIN
```

Access types include `ADMIN`, `GUEST`, `NONE_ACCESS` and `EMERGENCY_PIN`. Operational events also cover synchronization, policy commits, runtime integrity, hardware enrollment/recovery, identity changes and storage failures. `GRANDPA_IDENTITY_UNAVAILABLE` and `GRANDPA_IDENTITY_RESTORED` report identity-dependent worker suspension and resumption; neither is an authorization result. The PDF contains the full logger reference and response guidance. Security codes and native/API status strings are distinct; interpret Status and TYPE together.
