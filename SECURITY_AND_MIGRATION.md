# Security and migration

## Hardware backend comparison

| Backend | What to verify |
| --- | --- |
| Software | Protect local files and time. A restored disk snapshot may also restore retry state. |
| Windows TPM | Install the matching [broker](TPM.md). Verify active storage, metadata and policy protection separately. NV can survive reinstallation. |
| OP-TEE with REE FS | Install the [signed TA](OP-TEE.md). Check platform rollback support before relying on snapshot resistance. |
| OP-TEE with RPMB | Verify protected persistence across cold boots. QEMU file-backed RPMB can be restored by the host. |

## Migration

Sign in as the verified online owner. Stage the backend first. A switch clears the previous PIN on commit. Stage a replacement if needed and sign the policy once. Confirm the resulting backend and PIN availability after signing and after restart. A detected backend alone proves neither.

## Updates and recovery

Stop all writers. Preserve the complete Data directory, device assignment, service identity, TA identity and secure storage. Keep the hardware state paired with the original device. Never restore an old snapshot to undo a protected counter. Use compatible library and host builds. Register a rebuilt Windows host again.

If an enrolled backend becomes unavailable, inspect the service or TA installation, permissions and storage first. Avoid deleting individual files or clearing the TPM. Authorized recovery can erase the local whitelist and PIN. Follow the returned restart status, authenticate again and sign a fresh configuration. See [HTTP routes](HTTP_API.md).
