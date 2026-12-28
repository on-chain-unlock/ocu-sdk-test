# Windows x64 TPM service

Use the broker shipped with the exact DLL build. Build Parent first. In an elevated 64-bit PowerShell at the example repository root, set the account to the standard user running Parent. If the elevated shell belongs to another account, change the account below.

```powershell
$account = "$env:USERDOMAIN\$env:USERNAME"
$parent = (Resolve-Path '.\build\Release\ocu_example.exe').Path
& '.\bin\windows\OCU-Service.ps1' -Action Install -Parent $parent -Account $account -Development
& '.\bin\windows\OCU-Service.ps1' -Action Status
```

Development is for trusted local testing outside Program Files only. Production requires a protected installation path, an approved script and administrator-controlled dependencies. Omit -Development and supply the installed Parent path. Start Parent as its registered standard user. Manual and Stopped is normal between requests. Repeat Install after replacing the broker or rebuilding or moving Parent. Validate the installed service digest against the trusted release.

Use an online administrator session to enable hardware protection and sign the policy. Verify that TPM is active. TPM enrollment can allocate persistent NV state. Before retiring a device, use the authorized OCU recovery procedure. Uninstall removes service registration and retains protected files and TPM data. Never clear the system TPM as routine cleanup.

```powershell
& '.\bin\windows\OCU-Service.ps1' -Action Uninstall
```
