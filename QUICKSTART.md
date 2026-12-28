# OCU CoreSDK 2.0.0 — Quick Start

Run the reference application on Windows x64 or Linux ARM64 and authenticate with an Enjin Matrixchain NFT. Allow additional time for the first blockchain synchronization.

## 1. Requirements

- CoreSDK 2.0.0 binary, matching public header and reference application.
- CMake and a C++17 compiler (MSVC on Windows or an ARM64 toolchain on Linux).
- An Enjin Matrixchain NFT and the OCU KeyStore wallet.
- Internet access for the initial synchronization.

## 2. Configure the example

Clone the project:

```bash
git clone https://github.com/on-chain-unlock/ocu-sdk-test.git
cd ocu-sdk-test
```

This demo uses test-mode builds on both Windows x64 and Linux ARM64. Release selects compiler optimization. The demo binaries remain in test mode. Never deploy them to a live controller. See [Windows service](TPM.md) and [ARM64 trusted application](OP-TEE.md).

Copy `test.cfg.example` to `test.cfg` and edit the two IDs before configuring CMake. The public demo identity is already embedded. Never enter production credentials.

The default build copies the configuration from the repository root to the executable directory.

```ini
rpc_url=https://rpc.matrix.blockchain.enjin.io
collection_id=3333
token_id_override=333
log_path=access_log.txt
ca_bundle_path=certs/cacert.pem
```

Replace the collection and token IDs with your NFT's values. On real production hardware, the Token ID comes from the EEPROM.

There is no default emergency PIN in 2.0.0.

## 3. Build and launch

The server listens on all IPv4 interfaces on TCP port 8080. Use a private test network and firewall. HTTP is for isolated testing only.

From the repository root:

### Windows x64 (PowerShell)

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
cd build\Release
.\ocu_example.exe
```

### Linux ARM64 (Bash, on the target)

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
cd build
./ocu_example
```

The default CMake build copies the Linux runtime as `libcoresdk.so.2` beside the executable. Check that the application reports SDK version 2.0.0. Do not mix incompatible versions of the public header and binary.

## 4. Wait for synchronization

Open [http://localhost:8080/accesses](http://localhost:8080/accesses).

The first startup verifies GRANDPA finality and Matrixchain ownership evidence. It may take several minutes or longer, depending on the network and available historical RPC data. **Keep the application running and wait until synchronization completes before attempting administrator authentication.**

Check the login screen or [http://localhost:8080/api/status](http://localhost:8080/api/status):

- `sync_in_progress: true` — synchronization is running.
- `sync_retry: true` — the SDK will retry; check connectivity if it persists.
- `in_sync: true` and `server_online: true` — the normal online login path is ready, subject to SDK authorization.

The SDK saves verified progress under the configured `Data/` directory. Subsequent startups normally reuse compatible checkpoints. Do not delete these files to force a retry. Being online does not necessarily mean synchronization has completed.

## 5. Sign in and configure access

Sign in on the Access Control page using the wallet that owns the configured NFT.

- Add delegated wallets and optional access schedules.
- Configure permitted route overrides.
- Select **Sign & Save**, scan the signing QR code and approve the policy with the owner wallet. If enabling hardware protection or setting a PIN during first commissioning, stage those changes first (steps 6 and 7) so one signature commits the entire policy.

After successful signing, open [http://localhost:8080/relay](http://localhost:8080/relay) and authenticate with an eligible wallet. The SDK verifies the signature and the route authorization before executing the configured action.

## 6. Enable hardware security (optional for the example)

CoreSDK initially uses software protection. Hardware integrity protection and the emergency PIN are separate features.

Prepare the platform before attempting activation:

- **Windows TPM 2.0:** install the matching OCU TPM service using the supplied `OCU-Service.ps1` and `OCU_TPM_Service.exe`, registering the actual `ocu_example.exe` path and the standard account that runs it. Installation requires administrative privileges; run the example itself without elevation. A manual service may remain stopped until needed.
- **Linux OP-TEE:** the manufacturer must provide a working OP-TEE runtime, libteec, a protected timer and the matching signed OCU Trusted Application (TA). RPMB is preferred when supported; REE FS is a fallback without independent hardware rollback protection. See the CoreSDK integration documentation for TA deployment.

Then, from the running example:

1. Wait until synchronization completes and sign in as the NFT owner on `/accesses`.
2. Open **Device security** using the shield icon.
3. Select **Enable TPM 2.0** or **Enable OP-TEE**, depending on the detected backend.
4. Optionally select **Set new PIN**. A PIN is **not required** to activate hardware integrity protection.
5. Select **Sign & Save** and authorize the pending policy with the owner wallet.
6. Reopen Device security after the successful commit. Confirm the active backend, storage type and whitelist rollback protection.

If hardware is unavailable, the example can remain in software mode. An already-enrolled hardware backend that becomes unavailable must be recovered through the authorized recovery flow; it does not silently enable a software PIN.

## 7. Configure and test emergency access

To use an emergency PIN, open Device security, set a PIN and sign the policy. Without a configured and committed PIN, emergency access is unavailable.

On an isolated test controller, disconnect the network and request access from `/relay`. The PIN screen is shown only when emergency access is eligible. Wrong attempts are persistently counted; the SDK returns the remaining lockout time when applicable. Native ADMIN routes cannot be authorized by the emergency PIN.

## 8. Production integration

The sample relay registration is in `example/main_with_sdk.cpp`. Adapt the GPIO callback, pin and pulse duration to your hardware and test on an isolated load.

Use the supplied production binary and manufacturer-approved configuration injector to personalize the device identity. Do not inject a default PIN or use test overrides in production. Preserve the verified `Data/` directory on approved updates.

Use the precompiled SDK, the matching header, the signed TA or TPM service where required, and the manufacturer-controlled secure boot and OTA chain. Restrict physical access to the EEPROM and direct actuator connections. Run the application with least privilege; expose it through a properly secured HTTPS interface.

The reference HTTP listener is for local development. Do not expose it directly to the Internet.

See [README.md](README.md), [SECURITY_BEST_PRACTICES.md](SECURITY_BEST_PRACTICES.md) and the CoreSDK 2.0.0 Integrator Reference for API contracts, security controls and recovery procedures.
