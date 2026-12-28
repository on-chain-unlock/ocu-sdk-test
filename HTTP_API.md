# CoreSDK 2.0.0 example HTTP API

These handlers belong to [Routes.hpp](example/Routes.hpp). See the [native API](README.md#lifecycle) and [Integrator Reference](OCU_CoreSDK_2.0.0_Integrator_Reference_Security.pdf). Preserve cookies within the initiating browser. Check both HTTP status and JSON status.

## Public and session routes

| Method | Route | Purpose |
| --- | --- | --- |
| GET | /api/status | Public SDK snapshot. Readiness is distinct from authorization. |
| GET | /api/ownership | Compatibility alias for the public snapshot. |
| GET | /api/admin/device/label | Public label read. |
| GET | /api/admin/nft/info | Public token metadata, potentially including owner address. |
| GET | `/api/hw/start/<pid>` | Create a browser challenge for a registered PID using Core_StartWeb. |
| GET | /api/hw/sid?n= | Retrieve the presentation by nonce. Keep the nonce private. |
| GET | /api/hw/qr?n= | Render the QR for that nonce. |
| GET | /api/hw/status?pid=&n= | Poll with the initiating browser, PID and nonce. A successful action may already have executed. |
| POST | /api/hw/emergency-unlock | Send pid and pin as JSON strings plus nonce in JSON or n in the query. Use 4–8 decimal digits. Respect 429 remaining. |
| POST | /api/logout | End the mapped session and clear browser state. |

During a Relaychain timeout, check guest_during_sync before offering a guest QR. A valid loaded policy can allow eligible guests and its qualifying signer as guest. A retry alone enables neither admin nor PIN access. Without a signed policy there is no delegated guest or emergency access. While offline, suspend wallet polling and continue observing status. Only offer PIN entry on user request for eligible guest routes. The SDK worker handles reconnection.

## Administrator routes

| Method | Route | Purpose |
| --- | --- | --- |
| GET | /api/admin/whitelist/pending | Pending requests. |
| GET | /api/admin/whitelist/active | May return provisional entries when dirty. |
| POST | /api/admin/whitelist/add | If any of `valid_from`, `valid_to` or `schedule` is present, stage the address directly with its constraints. Otherwise reject an already listed address (409), try pending approval and use direct add only on 404. |
| POST | /api/admin/whitelist/remove | Stage removal by address. |
| POST | /api/admin/whitelist/save | Start signing. Poll with PID whitelist and the returned nonce. |
| GET | /api/admin/whitelist/dirty | Check for pending edits. |
| POST | /api/admin/whitelist/discard | Discard provisional edits. |
| GET | /api/admin/security/status | Read protected state and audit health. |
| POST | /api/admin/security/update-pin | Stage a PIN string and sign to commit. |
| POST | /api/admin/security/hardware/enable | Stage hardware protection. Sign to commit. |
| POST | /api/admin/security/hardware/disable | Stage software protection. Sign to commit. |
| POST | /api/admin/security/hardware/recover | Destructive recovery. Check returned restart requirement. |
| GET | /api/admin/logs?n= | Last N lines, default 100. |
| POST | /api/admin/reboot | Request reboot, subject to OS permissions. |
| POST | /api/admin/route/mode | Stage pid, mode and valid_until. Use 0 normal, 1 open or 2 locked. Sign to commit. |
| GET | /api/admin/routes | Registered routes and modes. |
| POST | /api/admin/device/label | Set label, maximum 20 bytes. |

**Delegation limits.** A pending request supplies an address. The administrator chooses the access rules before signing. The HTTP handler calls `Core_Admin_AddAddress` directly for explicit policy fields, even for a pending address. The native `Core_Admin_ApproveAddress` accepts no time constraints. Supply nonnegative integer timestamps and an array for `schedule` when present. Invalid field types return 400. The list response omits recurring schedules. Keep the intended schedule available for review before signing.

All three hardware requests require online owner authorization and the header `X-OCU-Action: security`. If present, Sec-Fetch-Site must be same-origin. Recovery additionally requires `X-OCU-Confirm: RESET-OCU`. Never invoke recovery automatically.

## Protected status

Read hardware_available and hardware_backend for detection, security_backend and secure_storage for the active selection, and recovery_storage for recovery. The legacy tee_active flag can include TPM. Read whitelist_rollback_protection separately from hardware_rollback_protection, which is specific to RPMB here.

Monitor audit_write_error and audit_write_failures for process-local log failures. PIN_LOCKOUT_STARTED marks a new lockout. Use pin_lockout_remaining for the countdown. A successful emergency check logs LOCAL_USER / SUCCESS / EMERGENCY_PIN.
