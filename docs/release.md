# Release boundary

Package `com.issisx.theiadot`. The first signed installation is 0.1.0 (versionCode 1). Do not change its signer or package identity. Increment versionCode for each subsequent update.

The verified release certificate SHA-256 is `2e595453085a0c4f9338606f67be265dc64f64513b733285d8aa250d43b6b1f6`. The private key and password are retained in the owner's private storage, never in this repository or build logs. Recover and verify rather than creating a replacement key. The public fingerprint is not a credential.

Build the unsigned arm64 APK with the existing verification workflow. Only after all checks pass, use `tools/sign-apk.sh` with the original key, its password file, and Android build-tools. The script refuses a mismatched certificate and verifies signature and alignment. Sign one installer per release, then test on the physical Fold. CPU Vulkan execution is not physical-device performance proof. The first APK is a small-particle prototype; the 250k solver and full simulator are still in development.
