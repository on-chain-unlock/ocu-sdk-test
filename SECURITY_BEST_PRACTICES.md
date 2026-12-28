# OCU CoreSDK 2.0.0 — Security Best Practices for Integrators

OCU CoreSDK 2.0.0 is supplied as a precompiled, obfuscated Linux ARM64 shared library. Install the supplied library unchanged and use the matching public header in your host application.

The examples use a host executable named `ocu_core`, a separate HTTPS proxy, a protected application directory at `/opt/ocu` and persistent storage under `/data/ocu/`. Adapt these paths and hardware permissions to your board.

See the [SDK reference](README.md), [security and migration notes](SECURITY_AND_MIGRATION.md) and [release checklist](SECURITY.md).

---

## 1. User Isolation and Privilege Separation

CoreSDK is a shared library. The process loading it shares its memory and privileges. Run the SDK host under a dedicated unprivileged account. For process isolation, run the web-facing proxy under a different account and keep all SDK calls in the protected host.

| Component | Account | Access |
| --- | --- | --- |
| HTTPS proxy | `web` | Public HTTPS and the intended backend endpoint |
| SDK host | `ocu` | Selected hardware interfaces, private state and required outbound HTTPS |
| Installer | Privileged deployment account | Replace authenticated binaries and configuration while the service is stopped |

The host must authenticate every protected operation. A compromised proxy can still submit requests or capture credentials that pass through it.

### Setup

```bash
# Fresh installation. Reuse an existing dedicated account on upgrades.
sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin --home-dir /opt/ocu ocu
sudo install -d -o root -g ocu -m 0750 /opt/ocu
sudo install -d -o ocu -g ocu -m 0700 /data/ocu
# Install the verified host, library and configuration as root.
# Grant group ocu read/execute for the host and read access to required files.
# Grant only the device nodes needed by the selected hardware backend.
```

### Why this matters

The service account needs write permission for state and logs. Keep the executable, library, CA bundle, configuration, parent directories and loader search path under installer control. Verify that the proxy account cannot open the hardware, state files or personalized library. Bind the backend listener in the host application. CoreStorageConfig has no listener address or port fields.

### Kernel-level ptrace hardening

On kernels with Yama, evaluate these system-wide settings against your diagnostics and recovery policy. Apply only after testing on the target image.

```ini
# /etc/sysctl.d/99-ocu.conf
kernel.yama.ptrace_scope = 2
kernel.dmesg_restrict = 1
kernel.kptr_restrict = 2
```

```bash
sudo sysctl -p /etc/sysctl.d/99-ocu.conf
```

Yama mode 2 restricts tracing to processes with CAP_SYS_PTRACE. Check startup and recovery on the target device. Keep debugging privileges out of the service account.

### Seccomp syscall filtering

Start with a service that can persist state. The sample assumes the protected executable and all required hardware permissions have been installed. Replace the executable name with the actual host. Set the storage paths in section 7 before starting it.

```ini
# /etc/systemd/system/ocu-core.service
[Unit]
Description=OCU CoreSDK host
RequiresMountsFor=/opt/ocu /data/ocu
After=network.target

[Service]
Type=simple
User=ocu
Group=ocu
WorkingDirectory=/opt/ocu
ExecStart=/opt/ocu/ocu_core
UMask=0077
NoNewPrivileges=yes
PrivateTmp=yes
ProtectSystem=strict
ProtectHome=yes
ReadWritePaths=/data/ocu
LimitCORE=0
Restart=on-failure
RestartSec=5s

[Install]
WantedBy=multi-user.target
```

`ProtectSystem=strict` needs the writable state directory above. Verify that the intended persistent volume is mounted before initialization. For a separate data partition, add an appropriate mount check to avoid silently writing to the underlying root filesystem.

Add a tested syscall filter in a service drop-in. Examine groups with `systemd-analyze syscall-filter`. A filter that kills the process on `ptrace` can terminate the SDK during initialization. In staging, test a deny rule with an explicit error return before enforcing a stricter policy.

```ini
[Service]
SystemCallFilter=~@debug
SystemCallErrorNumber=EPERM
```

Verify startup, thread creation, DNS, TLS, proof refresh, file replacement, GPIO, EEPROM and optional TEE access under the final policy. Check the device's crash collector as well. A piped core handler can still receive dumps despite a zero core size limit.

---

## 2. CoreSDK Binary Integrity Verification

### Before installation

Obtain the library and matching public header from the authorized distribution channel. Verify the package signature or check the library against a digest received through an authenticated channel. A checksum generated from the downloaded file alone cannot establish its origin.

If your package includes a verified SHA-256 manifest, run the check from the directory containing the files named in it. The example uses an illustrative manifest name.

```bash
sha256sum --check libcoresdk.so.2.0.0.sha256
```

Stop installation on any mismatch. Request a replacement package from the supplier. Keep the original file and its library links intact.

### At startup

For a directly linked host, authenticate the installed files before launching the process. For dynamic loading, use the protected installation path. Keep application directories, loader search paths and library symlinks under installer control.

After loading, check that `Core_GetVersion()` returns `2.0.0`. This identifies the loaded release. Package authentication establishes its origin.

### After an update

Use the verification material for the new release. Preserve the complete storage directory and follow the [upgrade procedure](SECURITY_AND_MIGRATION.md#migration).

---

## 3. EEPROM Physical Security

The EEPROM supplies the token ID. Protect its integrity and the wiring that delivers it. A replaced ID can disrupt access and make the existing encrypted state unreadable. A wallet transfer normally retains the same token ID.

### Recommendations

**Tamper-evident enclosure.** Mount the EEPROM on the main board inside a sealed enclosure. Use tamper-evident screws or adhesive seals that show visible damage when opened.

**Keyed access slot.** If service replacement is required, restrict it to authorized technicians. Keep the EEPROM header inside the enclosure.

**I2C bus isolation.** The EEPROM I2C bus should not be shared with other peripherals. If the board exposes I2C headers for expansion, use a separate bus for the EEPROM or add a hardware write-protect jumper.

**Write protection.** Check the EEPROM datasheet for write-protect polarity, protected range and supply voltage. Where supported, assert WP after provisioning. Verify the configured bus, address and register on the production board.

**Fault handling.** Test removal, read failure and reinsertion with a safe relay load. A missing EEPROM alone cannot authorize an emergency action. Require the active signed policy and all ordinary emergency checks.

## 4. GPIO Isolation

GPIO pins that control physical relays (door locks, gates) are the final link in the access chain. If an attacker can toggle GPIO directly, all cryptographic verification is bypassed.

### Restrict GPIO access to the ocu user

CoreSDK's native Linux GPIO implementation uses legacy sysfs. A udev rule for `/dev/gpiochipN` controls the character device only. Choose one supported path.

- **Native sysfs.** Use a privileged setup step to export the required lines, establish safe relay levels and grant only the needed line attributes. Verify the SDK can set direction and read or write values. Keep global export and unexport privileges restricted.
- **Character-device callbacks.** Supply GPIO callbacks through `Core_Configure`. Restrict access to the board's actual GPIO chip and check which other lines that grants access to. The following example assumes a dedicated chip.

```text
# /etc/udev/rules.d/99-ocu-gpio.rules
SUBSYSTEM=="gpio", KERNEL=="gpiochip0", OWNER="ocu", MODE="0600"
```

### Disable unused GPIO exports

Inventory exposed lines and verify their state before changing permissions. Never unexport a live relay line as part of a general cleanup procedure. Test denied access from the proxy account and verify the electrical state during startup, shutdown and process failure.

### Hardware-level isolation

Choose a relay driver with the required isolation, default state and transient protection. Verify behavior during brownouts and resets. Electrical isolation alone cannot prevent unauthorized GPIO commands.

---

## 5. SSH Hardening

Keep a working recovery channel. Install and test the deployment key in a second session before disabling password access. Validate the final configuration with `sshd -t` and inspect effective settings with `sshd -T`.

### Disable password authentication

```bash
# /etc/ssh/sshd_config
PasswordAuthentication no
KbdInteractiveAuthentication no
AuthenticationMethods publickey
PermitRootLogin no
AllowUsers deployer
MaxAuthTries 3
LoginGraceTime 30
```

### Use key-based authentication only

```bash
# On the deployment machine
ssh-keygen -t ed25519 -f ~/.ssh/ocu_deploy

# Copy to device
ssh-copy-id -i ~/.ssh/ocu_deploy.pub deployer@device

# Verify, then disable password auth
```

### Restrict SSH to a management network

```bash
# /etc/ssh/sshd_config
ListenAddress 192.168.1.1
Port 2222
```

### Fail2ban

```bash
sudo apt install fail2ban

# /etc/fail2ban/jail.local
[sshd]
enabled = true
port = 2222
maxretry = 3
bantime = 3600
findtime = 600
```

### Consider disabling SSH entirely in production

If the device does not require remote access after deployment, disable SSH completely:

```bash
sudo systemctl disable ssh
sudo systemctl stop ssh
```

Use an access-controlled recovery console. Confirm the local service and socket names and test recovery before disabling SSH.

---

## 6. Network Hardening

### Firewall

Review the existing firewall and apply changes atomically from a recovery-capable session. Preserve management access, loopback and established traffic before enabling default-deny input. Apply the same policy to IPv4 and IPv6, including the control traffic required for IPv6.

| Traffic | Policy |
| --- | --- |
| Inbound HTTPS | Allow the frontend only, normally TCP 443 |
| Management SSH | Restrict to the approved management interface and subnet, if enabled |
| Backend listener | Keep it off external interfaces |
| Outbound HTTPS | Allow OCU gateway, Matrixchain, Relaychain and approved update endpoints |
| Infrastructure | Allow the configured DNS and time services and required network control traffic |

Test cold boot, certificate renewal and synchronization after changing egress rules. Persist the tested rules with the platform firewall manager.

### Backend listener and browser sessions

Configure the host to listen on loopback behind the HTTPS proxy or use a permission-restricted Unix socket when supported. Loopback alone does not authenticate local callers. Restrict backend access and trust forwarded headers only from the configured proxy.

Use `Core_StartWeb` to receive the SDK UUID separately. Map a random opaque browser token to that UUID on the server. Use Secure, HttpOnly and an appropriate SameSite setting. Protect state-changing requests against CSRF and exclude cookies, PINs, nonces and authorization headers from logs.

Reuse a browser mapping across tabs, with a separate PID and nonce per flow. Keep browser profiles independent. Check `Core_CheckAccess` on every protected request. Invalidate host mappings on logout or revocation. A shared library cannot clear an HTTP framework's copies of these values.

### Disable unnecessary services

```bash
# List running services
systemctl list-units --type=service --state=running

# Disable anything not needed (common on embedded images)
# Review dependencies before disabling any individual unit.
```

---

## 7. Filesystem Hardening

### Read-only firmware partition

Use a verified read-only application image and a separate writable data volume. These example mount points match the service above. Replace device identifiers with the actual partition identifiers and test recovery before deployment.

```text
UUID=<firmware-uuid> /opt/ocu ext4 ro,noatime,nodev,nosuid 0 2
UUID=<data-uuid>     /data    ext4 rw,noatime,nodev,nosuid,noexec 0 2
```

`noexec` restricts direct execution. Keep interpreters, libraries, configuration and startup scripts away from untrusted writable paths.

### Restrict vault and log permissions

Set the paths through the public SDK API before initialization. Keep matching settings in the effective configuration files.

```cpp
CoreStorageConfig cfg{};
cfg.vault_path = "/data/ocu/";
cfg.log_path = "/data/ocu/access_log.txt";
cfg.ca_bundle_path = "/opt/ocu/certs/cacert.pem";
Core_ConfigureStorage(&cfg);
```

The SDK creates `/data/ocu/Data/` below the base directory. Keep a single writer and a private parent directory. Let the SDK manage file modes and atomic replacements. Avoid broad recursive permission changes. Reserve space for current files, replacement files, checkpoints and log rotation.

### Log integrity

The SDK rotates its log. An append-only attribute can block rotation. Keep the local log private and forward redacted events to a separately controlled collector using authenticated transport if required. Configure a file input for the actual log path. A syslog program-name filter alone cannot collect a file.

Test rotation and collector outages. Verify that disk exhaustion is reported and the service can still save checkpoints after space is restored.

### Memory locking

Consider memory locking after measuring the maximum working set during bootstrap and proof refresh. Set an appropriate service memory-lock limit and test allocation failure. The following example assumes locking is mandatory for this deployment.

```cpp
// In the host application, before Core_Init()
#include <sys/mman.h>

if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0) {
    return EXIT_FAILURE;
}
```

A successful lock reduces swap exposure. Future allocations and new threads may fail when the limit is exhausted. Evaluate encrypted swap, hibernation, kernel dumps and the crash collector separately.

Copy only required SDK results and call `Core_ClearThreadBuffers()` on the same thread. Explicitly wipe host buffers on every exit. Secure strings, masked PIN state and scoped wiping reduce exposure while active cookies and framework copies can still exist in RAM.

---

## 8. Automatic Updates and Recovery

### Signed firmware updates

Use the approved updater for your device. Verify the release signature, device compatibility and intended version before applying an update. Stop the host and preserve the complete state directory. Keep an authorized recovery procedure available.

After restart, verify the loaded library version, synchronization status and active policy. Restoring an old disk image can also restore old PIN counters and ownership state. See [updates and recovery](SECURITY_AND_MIGRATION.md#updates-and-recovery).

### Watchdog

The service in section 1 restarts after failures. Enable a systemd service watchdog only after the host implements regular `sd_notify` heartbeats with `WATCHDOG=1`. The host must demonstrate actual progress, including during a long initial synchronization. Measure the longest healthy interval under network retries and storage pressure before choosing the timeout.

A hardware watchdog requires separate board and operating-system configuration. Test process failure, a stalled worker and loss of power independently. Verify that restarting the host leaves the relay safe and preserves failed PIN attempts.

---

## 9. TrustZone and OP-TEE Integration

ARM64 production controllers should provide TrustZone with a supported OP-TEE runtime, a protected timer, libteec and a manufacturer-signed matching OCU TA. RPMB is preferred where available; REE FS is a supported storage fallback without equivalent rollback protection. See [TA integration](TA/README.md).

- Bind the TA and normal-world software to the platform's verified boot and authenticated update chain. Preserve the service UID across updates.
- Enroll with the verified online owner and a signed policy. The PIN is optional. Verify the active backend and storage through `Core_Admin_GetSecurityStatus`, not merely the hardware detection flag.
- Treat missing hardware, invalid records and identity mismatches as recovery conditions. Do not silently downgrade an enrolled PIN to software or clear the whole secure-storage partition.
- Protect the normal-world process, EEPROM, actuator and parent application even when the TA is active. The TA does not independently verify wallet signatures or control every actuator.
- Use the reference parent for browser-token mapping, concurrent flows and security status presentation.

For Windows integrations use the matching TPM broker under the restricted service model described in [Security and migration](SECURITY_AND_MIGRATION.md).

## 10. Secure Boot

Authenticate each stage from the board's immutable trust anchor through the bootloader, kernel, device tree and initial filesystem. Include the SDK host, library, configuration and update keys in a verified image or authenticated manifest. A read-only filesystem alone cannot authenticate its contents.

Follow the board manufacturer's key-enrollment and recovery procedure. Validate the recovery image and rollback policy before irreversible provisioning. Review alternate boot paths, debug ports, writable boot arguments and peripheral firmware. Continue enforcing service isolation and hardware permissions after boot.

---

## 11. Ownership Verification and Offline Recovery

The SDK handles ownership verification and outgoing HTTPS. The host provides the incoming HTTP service. Before the device enters service, verify connectivity, first synchronization and recovery after a restart.

- Supply a current CA bundle and verify the clock. Test manufacturer-signed Matrix RPC pin initialization and renewal on mismatch. The relay uses separate CA and hostname verification. Its endpoint must serve the historical data required for bootstrap.
- Read `Core_GetPublicStatus()`. While `sync_in_progress` is true, show progress and keep admin login unavailable. The reported `server_online` can be true during sync. Use SDK authorization for every decision.
- Check normal restart with a valid checkpoint. Expect incremental synchronization. Normal evidence refresh starts about 30 minutes before the 48-hour limit. A quick check at login or during eligible active-session or signed OPEN-route verification can trigger earlier refresh.
- A negative quick check alone cannot establish ownership loss. Keep pending sessions unauthenticated. Confirmed loss revokes admin authority. Guest recovery requires a verified historical policy. The historical signer can qualify as a guest under the verified continuity rules; never grant administrative access from historical evidence.

## 12. Persistent PIN and Storage Tests

1. Configure the emergency PIN by staging it and signing the whitelist. Confirm `whitelist_saved`. Test that offline guest access fails when the PIN is unset and that an ADMIN route cannot be opened with it.
2. On a safe test rig, enter two incorrect PINs and restart the host. A third failure should return HTTP 429 with `pin_locked` and about 300 seconds remaining. Restart again and verify the remaining time. Waiting preserves the count. The next failure after expiry should start a ten-minute lock.
3. Check `failed_pin_attempts` and `pin_lockout_remaining` through the authenticated admin status API. A new successful admin login itself requests a reset, so avoid logging in again midway through a lockout test.
4. Simulate an unwritable checkpoint on disposable storage. A failed reservation or reset must deny PIN access before the relay action. Inspect `pin_storage`, `proof_storage`, `whitelist_storage`, `disk_full` and `storage_error`. Correct the storage issue and verify recovery.
5. Protect the system clock and use the manufacturer’s authenticated time synchronization API when online. Preserve the active hardware binding on OTA. Software and REE FS lack independent rollback protection; TPM NV and RPMB can reject incompatible restored policy state. Never delete individual checkpoint or shared proof files to clear an error.

---

## Platform references

- [systemd service watchdog](https://www.freedesktop.org/software/systemd/man/latest/systemd.service.html)
- [systemd filesystem and syscall restrictions](https://www.freedesktop.org/software/systemd/man/latest/systemd.exec.html)
- [Linux Yama tracing restrictions](https://docs.kernel.org/admin-guide/LSM/Yama.html)
- [Linux GPIO sysfs interface](https://docs.kernel.org/userspace-api/gpio/sysfs.html)

---

## Summary Checklist

| # | Practice | Priority |
|---|----------|----------|
| 1 | Dedicated `ocu` user with exclusive GPIO/I2C access | **Critical** |
| 2 | Host listener isolated behind the HTTPS proxy | **Critical** |
| 3 | `kernel.yama.ptrace_scope = 2` — restrict tracing on supported kernels | **Critical** |
| 4 | Test syscall filtering with the SDK startup probe | **Critical** |
| 5 | Authenticate release manifest before loading the SDK | High |
| 6 | EEPROM write-protected and physically secured | High |
| 7 | Restrict GPIO for the chosen backend | **Critical** |
| 8 | SSH disabled or key-only on management interface | **Critical** |
| 9 | Restrict inbound services and verify required outbound connectivity | High |
| 10 | Firmware partition mounted read-only | High |
| 11 | Data partition mounted with `noexec` | Medium |
| 12 | Set `CoreStorageConfig.log_path` and restrict log access | High |
| 13 | Log rotation works under final filesystem permissions | Medium |
| 14 | Authenticated remote forwarding of redacted events | Medium |
| 15 | Review memory locking, swap, dumps and host buffer cleanup | High |
| 16 | Restart behavior and watchdog heartbeats tested | Medium |
| 17 | Signed OTA updates | **Critical** |
| 18 | Unnecessary services disabled | Medium |
| 19 | OP-TEE, protected timer and signed TA on ARM64 production controllers; RPMB when available | High |
| 20 | Secure Boot with signed kernel and firmware | High |
| 21 | Manufacturer-provided authenticated time synchronization when online | High |
| 22 | Use the reference parent for browser sessions, concurrent tabs and revocation | High |

---

*This document is intended for integrators deploying OCU CoreSDK on embedded Linux targets. It does not cover Windows development environments. For questions or enterprise-specific hardening requirements, contact the OCU team. See the [Integrator Reference — Access protocol and security integration](OCU_CoreSDK_2.0.0_Integrator_Reference_Security.pdf) for the complete API, logger and security controls reference.*
