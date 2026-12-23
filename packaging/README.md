# Packaging, signing and notarization

**These scripts are written but have never been run.** No Windows or Mac machine and no certificate was available. Expect to fix them on first use. Read each one before running it.

They hold no passwords, certificates or keys. You give a certificate's name or thumbprint when you run them; the secret itself stays in the system's own store.

## Before a release

1. Settle the name, company, codes and bundle ID (D101, D120) and the license (D104).
2. Build Release and run the tests on that system: `docs/BUILD_AND_TEST.md`.
3. Package, sign and (on Mac) notarize with the scripts here.
4. Test the installer on a clean machine.
5. Record evidence in `docs/release_evidence/` and run `tools/release_gate.py` until it reports no blockers.

While `cmake/Identity.cmake` still holds a development placeholder or a name containing "Moog", both scripts stop. `--development` / `-Development` lets you test them. The output is then unsigned and its name says so. **Do not share it.**

## Windows

Needs Inno Setup 6 (`ISCC.exe`) and, for signing, `signtool.exe` from the Windows SDK.

```powershell
packaging\windows\package.ps1 -BuildDir build -Version 1.0.0 `
    -CertificateThumbprint <thumbprint> -TimestampUrl <your authority's RFC 3161 URL>
```

## macOS

Needs Xcode command line tools, a "Developer ID Application" and a "Developer ID Installer" certificate in your keychain, and a stored notary profile (`xcrun notarytool store-credentials <name>`).

```sh
packaging/macos/package.sh --build-dir build --version 1.0.0 \
    --app-identity "Developer ID Application: …" \
    --installer-identity "Developer ID Installer: …" \
    --notary-profile <name>
```
