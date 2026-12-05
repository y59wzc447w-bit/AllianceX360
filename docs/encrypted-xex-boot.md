# Encrypted XEX boot

AllianceX360 accepts an externally supplied, already-unwrapped 128-bit XEX
image/session key through the `ALLIANCE_XEX_IMAGE_KEY` environment variable.

The value must contain exactly 32 hexadecimal characters. It is read at launch,
never printed in diagnostics, and the temporary environment buffer is wiped
after parsing.

PowerShell example:

```powershell
$env:ALLIANCE_XEX_IMAGE_KEY = "32_HEX_CHARACTERS_FROM_YOUR_AUTHORIZED_KEY_SOURCE"
.\AllianceX360.exe
```

**Important:** this is the per-image AES key after it has already been unwrapped.
It is not the encrypted 16-byte key stored in XEX security info, and it is not a
console CPU/master key. AllianceX360 does not derive or embed console master
keys. If the variable is missing or invalid, encrypted XEX extraction fails
closed and the dashboard reports the missing provider.

The built-in provider implements AES-128-CBC with a zero IV for uncompressed and
Normal/LZX payload streams. For Basic compression it decrypts each data block
while carrying CBC state across blocks; zero-fill spans do not consume cipher
state. It preserves the XEX container offsets and then runs the existing
decompression, PE validation, and page-descriptor SHA-1 chain checks.

This does not imply that every XEX variant or retail dashboard is supported.
The supplied key must be valid for the selected image, and the guest still
requires kernel/XAM/XUI services and graphics/audio support beyond the current
partial runtime.
