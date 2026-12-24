# minisign

Red verifies the exact bytes of a release’s checksum file before using it.
Use a pinned public key (the second line of the trusted `.pub` file).
Parsing alone authenticates nothing. Use the checksums and trusted comment
only after `Key.verify` succeeds.

```blood
pub fn verify_release(
    pinned_key: str,
    checksums: [u8],
    minisig: str
) -> str needs { minisign.Monocypher } fails { minisign.Error } {
    let key = minisign.Key.from_base64(pinned_key)?
    let signature = minisign.Signature.parse(minisig)?
    key.verify(checksums, signature)?
    signature.trusted_comment
}
```

Grant the dependency `allow_ffi: true` and wrap the call in
`provide { minisign.Monocypher } { ... }` in the entry point or test.

Only prehashed (`ED`) signatures are accepted. Monocypher verifies Ed25519
with SHA-512 twice, first over the 64-byte BLAKE2b digest, then over the
64-byte data signature followed by the UTF-8 bytes after `trusted comment: `.
The first line and any lines beyond the fourth are unauthenticated and ignored.

In [the C bindings](monocypher.blood), Blood passes each message and digest
slice as a pointer and its actual length. The digest buffer is always 64 bytes.
Only the Ed25519 signature and public key omit the length. The private wrapper
requires fixed arrays of 64 and 32 bytes respectively, matching the C header.
All buffers remain borrowed for the duration of the synchronous calls.

The format and errors come from Frank Denis’s
[minisign-verify 0.3.0](../../third_party/minisign-verify/) under the
[MIT license](LICENSE). The unchanged [Monocypher 4.0.2](vendor/VERSION)
sources are available under [BSD-2-Clause or CC0](vendor/LICENCE.md).
The binding tests use [RFC 8032 §7.1, test 1](https://www.rfc-editor.org/rfc/rfc8032#section-7.1)
and [RFC 7693, Appendix A](https://www.rfc-editor.org/rfc/rfc7693#appendix-A).
