# Security checklist for the example

Use a separate test wallet and a disconnected actuator. The public test identity and token override are unsuitable for production. Review [the deployment guide](SECURITY_BEST_PRACTICES.md) and [migration](SECURITY_AND_MIGRATION.md).

## Before deployment

- Authenticate the release through an independent channel. From the extracted package root run `sha512sum -c SHA512SUMS` before building. The demo binaries have anonymized compiler paths and different hashes from the original build outputs.
- Replace both the shared test identity and test-mode library for production. Protect the host, libraries, boot policy, updates and signing keys. Run the host without administrator privileges.
- Restrict port 8080 to a trusted test network. Deploy HTTPS, secure cookies, origin checks and rate limits. Restrict emergency requests to the intended local interface. Check public label and NFT metadata exposure.
- Keep the SDK UUID server-side. Validate the session and route on each protected operation. Exclude PINs, session identifiers, raw challenges, device secrets and memory dumps from logs.
- Test reboot during lockout, a failed write, guest expiry, wallet transfer, loss of connectivity, concurrent tabs and revocation. Verify that emergency access never authorizes an admin route.
- Monitor protected audit counters and retain physical actuator outcomes separately. Do not retry PINs automatically.

## Reporting

Send a minimal reproduction privately to the maintainer through an established support channel. Include the platform, SDK version, relevant redacted status and expected behavior. Keep device images and credentials out of public issues.
