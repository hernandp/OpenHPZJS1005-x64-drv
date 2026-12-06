# Have Disk release plan

The end-user deliverable is the signed mini ZIP, its matching source ZIP and SHA-256 checksums. The tester channel uses explicit local trust. An ordinary public release requires a publicly trusted signature.

1. **Validate the exact tester ZIP.** Record its digest, signer, source commit and Windows build. Rehearse installation through the INF in an isolated VM, check file output and account for removal leftovers. Repeat acceptance when the payload or signing identity changes. [VM procedure](VM_TESTING.md)
2. **Verify physical printing on the release candidate.** For 0.9.1, repeat a one-sheet US Letter measurement and an A4 control through the exact signed candidate. Record print placement, ejection, queue clearance and printer completion. Use the existing A4 printing and recovery matrix for broader driver changes. [Physical and recovery matrix](RELEASE_ACCEPTANCE.md)
3. **Define publication scope.** Record the Windows builds, paper sizes and applications covered by the tests. The signed 0.9.1 candidate passed matching-stock Letter and A4 physical checks and file-output checks on Windows 10 22H2 and Windows 11 25H2. [Test status](TEST_STATUS.md)
4. **Publish only after review.** For a tester build, distribute the certificate identity independently and explain removal and expiry. For ordinary users, obtain trusted signing, verify the complete catalog on a clean machine and repeat installation without adding tester trust. Review the guide, license, matching source and checksums for the exact ZIP before tagging a release.
