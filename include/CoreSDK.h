/**
 * OCU CoreSDK 2.0.0 | Public API
 * Outgoing HTTPS uses libcurl and mbed TLS. Use Core_GetPublicStatus for
 * readiness, Core_StartWeb for separate session output and Core_CheckAccess
 * on protected requests. The emergency PIN requires a signed policy.
 * See README.md and SECURITY.md for storage and buffer lifetime rules.
 */
#pragma once
#define CORESDK_VERSION_STRING "2.0.0"

#include <stdint.h>
#include <stdbool.h>

// --- EXPORT MACRO ---
#if defined(_WIN32) || defined(__CYGWIN__)
  #ifdef CORE_SDK_EXPORTS 
    #define SDK_API __declspec(dllexport)
  #else
    #define SDK_API __declspec(dllimport)
  #endif
#else
  #if __GNUC__ >= 4
    #define SDK_API __attribute__((visibility("default")))
  #else
    #define SDK_API
  #endif
#endif

#if defined(__GNUC__) && !defined(_WIN32)
#pragma GCC visibility push(default)
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * SECTION 1 — PUBLIC TYPES
 * ========================================================================= */

/** Generic result. http_code follows HTTP semantics. */
typedef struct {
    int         http_code;
    const char* json_payload;
} CoreResult;

/**
 * Hardware configuration.
 * All callbacks are optional: NULL = default behavior.
 *   gpio_read   == NULL → DigitalRead always returns HIGH (1)
 *   gpio_write  == NULL → no-op with stderr log
 *   eeprom_read == NULL → use token_id_override from CoreStorageConfig
 */
typedef struct {
    int      (*gpio_read)(int pin);
    void     (*gpio_write)(int pin, int value);
    uint32_t (*eeprom_read)(uint8_t i2c_addr, uint8_t reg);
    const char* i2c_bus;       /* Default: "/dev/i2c-1" */
    uint8_t  eeprom_i2c_addr;  /* Default: 0x50         */
    uint8_t  eeprom_token_reg; /* Default: 0x00         */
} CoreHardwareConfig;

/**
 * Storage and System Configuration — injected via Core_ConfigureStorage().
 *
 * The fields are split into two distinct provisioning vectors:
 * 1. Firmware-Injected: Written into binary placeholders by inject_config.py before flashing.
 * 2. Runtime-Configured: Read from local files (test.cfg in DEV, config.txt in PROD) or passed via code.
 *
 * NULL or zero fields are ignored (Core keeps its current defaults).
 */
typedef struct {
    /* --- VECTOR 1: FIRMWARE INJECTION (via inject_config.py) --- */
    const char* serial_number;     /* Device unique serial number (immutable)         */
    const char* device_key;        /* OCU license / vault root encryption key         */
    const char* rpc_url;           /* Enjin Matrix RPC endpoint URL                   */
    uint32_t    collection_id;     /* NFT governance collection ID (0 = default)      */
    const char* default_pin;       /* Reserved for ABI compatibility; ignored. */

    /* --- VECTOR 2: RUNTIME CONFIG (test.cfg in DEV / config.txt in PROD or Code) --- */
    const char* vault_path;        /* Base directory for Data/ */
    const char* log_path;          /* Path to access log file (e.g. "access_log.txt") */
    uint32_t    log_max_bytes;     /* Log rotation threshold (0 = use default 10MB)   */
    int         log_keep_lines;    /* Lines to keep after rotation (0 = default 2000) */
    const char* ca_bundle_path;    /* HTTPS/TLS CA bundle (e.g. "certs/cacert.pem")   */
    uint32_t    token_id_override; /* Hardware Token ID override (0 = read from EEPROM)*/
} CoreStorageConfig;

typedef enum {
    CORE_ROLE_UNKNOWN = -1,  /* session absent, expired or not authenticated */
    CORE_ROLE_NONE    =  0,  /* active NONE session (persistent with redirect) */
    CORE_ROLE_GUEST   =  1,  /* NFT holder OR in the whitelist */
    CORE_ROLE_ADMIN   =  2,  /* NFT token owner only */
} CoreRole;


/* =========================================================================
 * SECTION 2 — LIFECYCLE
 * ========================================================================= */

/**
 * Core_Configure — sets hardware callbacks.
 * Call BEFORE Core_Init().
 * Pass NULL to use all defaults (test/simulation mode).
 */
void Core_Configure(const CoreHardwareConfig* hw);

/**
 * Core_ConfigureStorage — injects Storage configuration.
 * Call BEFORE Core_Init().
 *
 * Configuration priority order:
 *   1. Values injected by Python script into the binary (production)
 *   2. This function, if called explicitly
 *   3. "test.cfg" in working directory (development)
 *   4. "config.txt" in working directory (fallback)
 *   5. SDK hardcoded defaults
 *
 * NULL/zero fields do not overwrite values already set.
 */
void Core_ConfigureStorage(const CoreStorageConfig* cfg);

/**
 * Core_Init — full system initialization.
 *   - Resolves configuration (see priority order above)
 *   - Reads TokenID from EEPROM or override
 *   - Decrypts and loads whitelist (vault.enc + vault.checkpoint)
 *   - Initializes SessionManager
 * Returns false on critical error (check stderr).
 *
 * NOTE: the Data directory and its checkpoints are managed exclusively by the Core.
 *       Do not create or modify a plaintext whitelist.txt.
 */
bool Core_Init(void);

/** Core_Shutdown — flush log, cleanup. Call before terminating the process. */
void Core_Shutdown(void);

/**
 * Core_CleanExpired — removes expired sessions from RAM.
 * Call periodically (e.g. every 10 minutes) from the server maintenance loop.
 * Anonymous sessions (not yet authenticated): expire after 120s.
 * Authenticated sessions: expire after 60 minutes of inactivity.
 */
void Core_CleanExpired(void);


/* =========================================================================
 * SECTION 3 — ROUTE AND COMMAND REGISTRY
 * ========================================================================= */

/**
 * Core_RegisterRoute — registers a controlled access point.
 *
 * pid:          Unique identifier (e.g. "relay", "entrance").
 * role:         Minimum required role.
 * title:        Human-readable title (e.g. "MAIN GATE").
 * redirect_url: Post-auth redirect URL. NULL or "" = no redirect.
 * allow_open:   If true, this route can be toggled at runtime with
 *               Core_SetRouteOpen() (useful for physical relays, gates).
 *               Set false for routes that must never be open to everyone
 *               (cameras, control panels, etc.).
 *               Only affects GUEST routes — ADMIN routes are always
 *               protected and cannot be opened.
 * RESERVED: "whitelist" is used internally for signed whitelist commits. Do not register a route with this pid.
 *
 * Returns false if pid is empty or already registered.
 */
bool Core_RegisterRoute(const char* pid,
                        CoreRole    role,
                        const char* title,
                        const char* redirect_url,
                        bool        allow_open);

/**
 * Core_RegisterCommand — binds a route to the GPIO relay it should trigger.
 *
 * pid:         Route PID (must match a registered route).
 * relay_pin:   GPIO pin of the relay to pulse.
 * duration_ms: Pulse duration in milliseconds.
 *
 * The relay is fired automatically and internally by Core_Poll() and
 * Core_Emergency() when access is verified.
 * There is no public function to trigger hardware manually — by design.
 * The relay responds ONLY to a Core-verified access, never to an
 * arbitrary external call.
 */
void Core_RegisterCommand(const char* pid, int relay_pin, int duration_ms);

/**
 * Core_GetRoutes — exposes the registered route list to the server.
 *
 * Returns a JSON array with the information needed by the server to
 * generate HTML pages. Does NOT expose internals (action, hardware).
 *
 * JSON response:
 * {
 *   "routes": [
 *     {
 *       "pid":        "<pid>",
 *       "title":      "<title>",
 *       "redirect":   "<url>" | "NONE",
 *       "role":       "admin" | "guest" | "none",
 *       "is_admin":   bool,
 *       "allow_open": bool
 *     },
 *     ...
 *   ]
 * }
 *
 * Call after Core_Init() and after all routes are registered.
 */
CoreResult Core_GetRoutes(void);

/** Runtime route mode — used by Core_SetRouteMode(). */
typedef enum {
    CORE_ROUTE_NORMAL = 0,  /* Restores the route's default behavior.             */
    CORE_ROUTE_OPEN   = 1,  /* GUEST → NONE: anyone who signs enters (trace only) */
    CORE_ROUTE_LOCKED = 2,  /* GUEST → ADMIN: only NFT owner can enter            */
} CoreRouteMode;

/**
 * Core_SetRouteMode — stages a runtime authorization override for a route.
 *
 * The override is stored in RAM and becomes effective only after a successful
 * Sign & Save operation. Registered route definitions are never modified.
 *
 * Only routes registered as GUEST with allow_open=true are intended to be
 * configurable. Routes whose default role is ADMIN are never configurable.
 *
 * IMPORTANT:
 * The allow_open flag is part of the Guest route model and SHALL NOT be
 * enabled for routes whose default role is not GUEST (e.g. OPEN/NONE or
 * future custom roles). The override mechanism assumes GUEST as the default
 * authorization state and using allow_open on other route types may result
 * in undefined authorization behavior.
 *
 * uuid:        Administrator session UUID.
 * pid:         Route PID.
 * mode:        CORE_ROUTE_NORMAL -> removes any override and restores the
 *                                  route's default behavior.
 *              CORE_ROUTE_OPEN   -> Guest route becomes OPEN
 *                                  (any authenticated wallet is accepted
 *                                  and the address is logged).
 *              CORE_ROUTE_LOCKED -> Guest route becomes ADMIN
 *                                  (administrator only).
 * valid_until: Unix timestamp for automatic override expiration
 *              (0 = no expiration). When expired, the override is removed.
 *
 * JSON:
 *   { "status": "staged" | "forbidden" | "not_found" |
 *                "not_applicable" | "open_not_allowed" }
 *
 *   not_applicable   -> the route is natively ADMIN and cannot be overridden.
 *   open_not_allowed -> the route is not configurable.
 */
CoreResult Core_SetRouteMode(const char* uuid,
                              const char* pid,
                              CoreRouteMode mode,
                              int64_t     valid_until);


/* =========================================================================
 * SECTION 4 — AUTHENTICATION FLOW
 * ========================================================================= */

/**
 * Core_Start — begins an authentication session.
 *
 * pid:         PID of the requested route.
 * cookie_uuid: Internal session UUID. Pass "" for a new session.
 *
 * JSON response:
 * {
 *   "status":       "online" | "offline" | "eeprom_missing" | "proof_unavailable_or_block_not_new",
 *   "sid":          "<session_id>",   ← CANONICAL PAYLOAD for NFC/QR/DeepLink
 *   "nonce":        "<nonce>",        ← sid alias, used internally
 *   "admin_locked": true | false,
 *   "session_uuid": "<uuid>"          ← keep on the server
 * }
 *
 * THE SID IS THE UNIVERSAL PAYLOAD:
 *   The server uses the SID to build the presentation payload for any
 *   channel (QR, NFC, DeepLink) without depending on the Core for media
 *   generation. Examples:
 *     QR  → generate PNG from SID with any library
 *     NFC → write SID as NDEF text record
 */
CoreResult Core_Start(const char* pid, const char* cookie_uuid);

/**
 * Core_GetSessionPayload — retrieves SID and nonce of an active session.
 *
 * nonce: nonce received from Core_Start (frontend query parameter).
 *
 * JSON response:
 * {
 *   "status": "ok" | "expired",
 *   "sid":    "<session_id>",   ← payload for NFC/QR/DeepLink
 *   "nonce":  "<nonce>"
 * }
 *
 * Use to regenerate the payload on demand (e.g. expired QR refresh,
 * new NFC write, etc.) without restarting the session.
 */
CoreResult Core_GetSessionPayload(const char* nonce);

/**
 * Core_Poll — session status polling.
 *
 * pid:   Route PID.
 * nonce: Nonce received from Core_Start.
 *
 * Only "verified" grants access. Treat pending states as unauthenticated.
 * Read role and optional target_url on success. Use Core_GetAddress for a
 * persistent session. Do not rely on an address field in the poll payload.
 */
CoreResult Core_Poll(const char* pid, const char* nonce);

/**
 * Core_Emergency — offline access via local PIN.
 * Available ONLY when the gateway server is unreachable.
 *
 * Requires a GUEST route and an active signed PIN. Successful verification
 * runs the configured action. invalid_pin (401), pin_locked (429, remaining
 * in seconds), conflict (409) and pin_storage_error (500/507) deny access.
 */
CoreResult Core_Emergency(const char* nonce, const char* pin, const char* pid);

/** Core_Logout — invalidates the session associated with the internal UUID. */
void Core_Logout(const char* uuid);


/* =========================================================================
 * SECTION 5 — ADMINISTRATION (requires active ADMIN session)
 * ========================================================================= */

/** Current whitelist. JSON: { "status":"ok"|"forbidden", "list":[...] } */
CoreResult Core_Admin_GetWhitelist(const char* uuid);

/** Pending list (last 10 unauthorized access attempts). */
CoreResult Core_Admin_GetPending(const char* uuid);

/**
 * Promotes an address from the pending list to the whitelist.
 * Immediately written to disk (encrypted vault).
 * JSON: { "status": "ok" | "forbidden" | "not_found" }
 */
CoreResult Core_Admin_ApproveAddress(const char* uuid, const char* address, const char* name = nullptr);

/**
 * Core_Admin_AddAddress — adds an address directly to the whitelist,
 * bypassing the pending list (manual injection from the admin panel).
 *
 * uuid:       internal administrator session UUID.
 * address:    address to add (must start with "ef", min 20 chars).
 * name:       display name, max 20 chars. NULL = no name.
 * valid_from: Unix timestamp start of validity. 0 = no limit.
 * valid_to:   Unix timestamp end of validity.   0 = no limit.
 * schedule:   JSON array of recurring slots, e.g.:
 *               [{"days":[1,3,5],"from":"08:00","to":"18:00"}]
 *             NULL or "" = no time constraint.
 *             days: 0=Sun, 1=Mon, ..., 6=Sat.
 *             All three parameters are independent.
 *
 * JSON: { "status": "ok" | "forbidden" | "already_present" | "invalid_address" }
 */
CoreResult Core_Admin_AddAddress(const char* uuid,
                                  const char* address,
                                  const char* name,
                                  int64_t     valid_from,
                                  int64_t     valid_to,
                                  const char* schedule_json);

/**
 * Core_Admin_GetDeviceLabel — returns the device label.
 * No auth required.
 * JSON: { "status": "ok", "label": "<label>" }
 *       label is "" if not yet set.
 */
CoreResult Core_Admin_GetDeviceLabel(void);

/**
 * Core_Admin_SetDeviceLabel — sets the device label (max 20 chars).
 * Requires active ADMIN session.
 * JSON: { "status": "ok" | "forbidden" }
 */
CoreResult Core_Admin_SetDeviceLabel(const char* uuid, const char* label);

/**
 * Core_Admin_GetNftInfo — checks whether the configured token exists on-chain.
 *
 * No ADMIN session required: useful during initial provisioning when
 * the token has not yet been minted and no admin exists yet.
 *
 * Logic:
 *   1. Checks token existence via MultiTokens::Tokens (state_getStorage)
 *   2. If found, looks up the owner via state_getKeys on
 *      MultiTokens::TokenAccounts[collection][token]
 *
 * JSON response:
 * {
 *   "status":        "ok" | "eeprom_missing" | "rpc_error",
 *   "token_id":      uint32,
 *   "collection_id": uint32,
 *   "minted":        bool,
 *   "owner_address": "<ss58>"   (only if minted == true)
 * }
 */
CoreResult Core_Admin_GetNftInfo(void);

/**
 * Removes an address from the whitelist.
 * Invalidates the address's active sessions. Immediately written to disk.
 * JSON: { "status": "ok" | "forbidden" | "not_found" | "cannot_remove_self" }
 */
CoreResult Core_Admin_RemoveAddress(const char* uuid, const char* address);

/**
 * Stages the emergency PIN (minimum 4 characters).
 * An opaque backend reference is included in the next signed whitelist; the PIN is not active
 * until Core_Admin_SaveWhitelist and its wallet signature succeed.
 * JSON: { "status": "staged" | "forbidden" | "pin_too_short" }
 */
CoreResult Core_Admin_UpdatePin(const char* uuid, const char* new_pin);

/** Stage an online owner-authorized backend change. Confirm through the
 * existing signed whitelist commit, or cancel with Core_Admin_DiscardChanges.
 * Enable requires a new PIN. Disable clears it unless a new one is staged. */
CoreResult Core_Admin_EnableHardwareSecurity(const char* uuid);
CoreResult Core_Admin_DisableHardwareSecurity(const char* uuid);
// Destructive orphan recovery. Verified online owner only. Check returned restart status.
CoreResult Core_Admin_RecoverHardwareSecurity(const char* uuid);
// Legacy Windows-only entry point.
CoreResult Core_Admin_RecoverTPM(const char* uuid);

/**
 * Core_Admin_GetSecurityStatus — system security overview.
 * Selected fields only. See HTTP_API.md for backend and recovery details.
 * audit_write_error (bool) and audit_write_failures (integer) report local audit failures.
 *
 * JSON response:
 * {
 *   "status":               "ok" | "forbidden",
 *   "is_custom_pin":        bool,    — true if a signed emergency PIN is active
 *   "server_online":        bool,    — gateway reachability
 *   "token_id":             uint32,  — current NFT token ID (0 = EEPROM missing)
 *   "collection_id":        uint32,  — configured collection
 *   "serial_number":        string,  — device serial
 *   "failed_pin_attempts":  int,     — persistent failed attempts
 *   "pin_lockout_remaining": int,    — seconds left
 *   "admin_ownership_lost": bool     — the wallet that signed the whitelist
 *                                      has changed or could not be verified at commit. If true and
 *                                      the admin did not transfer the token,
 *                                      the device may have been compromised.
 * }
 */
CoreResult Core_Admin_GetSecurityStatus(const char* uuid);

/**
 * Core_Admin_SaveWhitelist — starts a signing session (ocu:10) for the
 * provisional whitelist. The admin wallet must scan the QR and sign with
 * sr25519 to activate the changes. Poll /api/hw/status with the returned
 * nonce to track progress. On success the provisional list becomes active
 * and is persisted in the encrypted vault.
 *
 * pid: route PID used for the signing poll (typically "whitelist").
 *
 * JSON response:
 * {
 *   "status":       "online" | "offline" | "eeprom_missing" | "proof_unavailable_or_block_not_new",
 *   "sid":          "<ocu:10...>",
 *   "nonce":        "<geometric_nonce>"
 * }
 */
CoreResult Core_Admin_SaveWhitelist(const char* uuid, const char* pid);

/**
 * Core_Admin_IsWhitelistDirty — checks whether the provisional whitelist
 * differs from the active (signed) version. Used by the frontend to show
 * the "Sign & Save" / "Discard" buttons.
 *
 * JSON response:
 * {
 *   "dirty": bool   — true if there are unsaved changes
 * }
 */
CoreResult Core_Admin_IsWhitelistDirty(const char* uuid);

/**
 * Core_Admin_DiscardChanges — reverts the provisional whitelist to the
 * last signed and activated version. Undoes all staged add/remove/route
 * changes that have not yet been signed.
 *
 * JSON response:
 * {
 *   "status": "ok" | "forbidden"
 * }
 */
CoreResult Core_Admin_DiscardChanges(const char* uuid);

/**
 * Last N lines of the access log. 0 = all lines.
 * JSON: { "status": "ok" | "forbidden", "lines": ["...", ...] }
 */
CoreResult Core_Admin_GetLogs(const char* uuid, int max_lines);

/**
 * Reboots the system (responds before rebooting, async 500ms delay).
 * JSON: { "status": "ok" | "forbidden" }
 */
CoreResult Core_Admin_Reboot(const char* uuid);


/* =========================================================================
 * SECTION 6 — SESSION AUTHORIZATION (for server SecureApi)
 * ========================================================================= */

/**
 * Core_GetRole — returns the role associated with a internal UUID.
 *
 * uuid: internal SDK session UUID.
 *
 * Returns:
 *   CORE_ROLE_ADMIN  → active and valid admin session
 *   CORE_ROLE_GUEST  → active and valid guest session
 *   CORE_ROLE_NONE   → active open-route session
 *   CORE_ROLE_UNKNOWN → session absent, expired or not authenticated
 *
 * Typical use in SecureApi (protected route wrapper):
 *   CoreRole role = Core_GetRole(uuid);
 *   if (role < required_role) { res.status = 403; return; }
 *
 * Replaces direct access to sessionMgr.resolveRoleFromUUID(),
 * removing any server dependency on Core internals.
 */
CoreRole Core_GetRole(const char* uuid);

/**
 * Core_CheckAccess — checks whether a UUID has access to a route.
 *
 * uuid: internal SDK session UUID.
 * pid:  PID of the route to check.
 *
 * Returns true if the session role satisfies the route requirement:
 *   ADMIN required → ADMIN sessions only
 *   GUEST required → GUEST or ADMIN sessions
 *   NONE  required → requires a recognized session
 *
 * More compact alternative to Core_GetRole() for binary checks.
 * Returns false if the session does not exist or the route is not registered.
 */
bool Core_CheckAccess(const char* uuid, const char* pid);

/**
 * Core_GetAddress — returns the wallet address associated with a UUID session.
 * Returns empty string if the session does not exist or is not authenticated.
 */
const char* Core_GetAddress(const char* uuid);

/* =========================================================================
 * SECTION 7 — DIAGNOSTICS
 * ========================================================================= */

/** SDK version string (static, "2.0.0"). */
const char* Core_GetVersion(void);

/** true if the OCU gateway is reachable. */
bool Core_IsServerOnline(void);

/** Token ID from EEPROM or override. 0 = not configured. */
uint32_t Core_GetTokenID(void);
/**
 * Core_GetOwnershipStatus — public endpoint, no authentication required.
 * Returns whether the admin wallet that signed the active whitelist
 * still owns the NFT. Intended for display on the login page.
 *
 * JSON response:
 * {
 *   "admin_ownership_lost": bool
 * }
 */
CoreResult Core_GetOwnershipStatus(void);
/* Same public JSON as Core_GetOwnershipStatus. Copy before the next
 * call to either function on this thread. See README.md. */
CoreResult Core_GetPublicStatus(void);
#define CORE_COOKIE_BYTES 128u
/* Separate output. Use a distinct writable buffer and erase after mapping the internal UUID. */
CoreResult Core_StartWeb(const char* pid,const char* uuid,char* cookieOut,uint32_t capacity);
/* Wipe all result buffers owned by this thread. Invalidates json_payload
 * and Core_GetAddress pointers on this thread. Call after copying results. */
void Core_ClearThreadBuffers(void);
/**
 * Call from the main loop every ~100ms.
 * Requires reset_gpio and a hardware gpio_read callback. Handles the physical factory reset button (≥10s hold = reset + reboot).
 */
void Core_HandleHardwareReset(void);
#ifdef __cplusplus
} /* extern "C" */
#endif
#if defined(__GNUC__) && !defined(_WIN32)
#pragma GCC visibility pop
#endif
