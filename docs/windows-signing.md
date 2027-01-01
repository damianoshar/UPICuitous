# Windows release signing

Tag releases can sign the standalone executable and the x86-64 VST3 module.
Manual Windows builds stay unsigned. The existing release job computes
SHA256SUMS.txt from the final package.

## Setup

1. Create a protected GitHub environment named `windows-signing` with
   release-tag restrictions and required reviewers.
2. For an exportable Windows code-signing certificate, set environment secrets
   `WINDOWS_SIGNING_PFX_BASE64` and `WINDOWS_SIGNING_PASSWORD`. Set the
   environment variable `WINDOWS_SIGNING_CERT_SHA256` to the certificate's
   SHA-256 fingerprint. Keep the key and password out of the repository.
3. Set the repository variable `WINDOWS_SIGNING_ENABLED` to `true` when the
   environment is ready. Until then releases retain their existing unsigned
   behavior. Hardware-backed keys require a separate provider integration.
4. On an authorized release tag, review the signing job before approval.
   Check the executable and nested VST3 with `signtool verify /pa /tw` and
   compare the downloaded archive against the published checksum.

The signing runner receives only the build artifact. It checks the pinned
certificate, signs with SHA-256, requests an RFC 3161 timestamp, verifies both
files and repacks the bundle. When signing is enabled, any signing or
verification failure prevents publication.
