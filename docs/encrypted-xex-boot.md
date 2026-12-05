# Encrypted XEX boot

AllianceX360 extracts the encrypted 16-byte XEX2 ImageKey from
`security_info + 0x150`. For XEX2 Devkit images, it can derive an unwrap candidate for that field
automatically using the documented XEX2 Devkit wrapping key (AES-128-CBC with a zero IV,
16 zero bytes), then pass the candidate per-image key to the existing
AES-128-CBC payload pipeline.

The unwrap operation is deliberately limited to XEX2 Devkit images. It does
not attempt Retail key derivation and does not embed a console CPU/master key.
If Devkit unwrap is not applicable or fails, a caller may still provide an
already-unwrapped 128-bit per-image key through `ALLIANCE_XEX_IMAGE_KEY`
(exactly 32 hexadecimal characters). The value is read at launch, never
logged, and the temporary environment buffer is wiped after parsing.

PowerShell example for an authorized externally supplied image key:

```powershell
$env:ALLIANCE_XEX_IMAGE_KEY = "32_HEX_CHARACTERS_FROM_YOUR_AUTHORIZED_KEY_SOURCE"
.\AllianceX360.exe
```

The XEX2 Devkit unwrap key is used only to decrypt the 16-byte ImageKey field
with zero-IV AES-128-CBC. The resulting image/session key is then used by the
payload provider: AES-128-CBC with a zero IV for uncompressed and Normal/LZX
payload streams. For Basic compression, CBC state carries across data blocks;
zero-fill spans do not consume cipher state.

The loader preserves the XEX container offsets and then runs the existing
decompression, PE validation, and page-descriptor SHA-1 chain checks. A
successful key unwrap is not proof that the payload is valid: downstream
integrity checks still decide whether extraction succeeds.

This does not imply that every XEX variant or retail dashboard is supported.
The guest still requires kernel/XAM/XUI services and graphics/audio support
beyond the current partial runtime.
