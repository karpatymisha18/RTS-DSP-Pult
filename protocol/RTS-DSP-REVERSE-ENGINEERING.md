# RTS DSP protocol — verified findings from decompiled source

Primary reference: file `3` in the repository `karpatymisha18/OpenRTS-DTRE-Crossings` (Rec Studio 4 decompilation, Sep 23 2015). This is RTS DSP client code, not the OpenRTS source tree.

## Confirmed connection bootstrap

Function `L0044D904` creates the window class `RTS DSP Listener`, resolves the configured host, and defaults the port to TCP `800` when no port is supplied.

After TCP connect, the function constructs and sends an initial packet with these fields, in this order:

| Field | Evidence | Interpretation |
|---|---|---|
| Packet ID | 16-bit value `17664` | `0x4500` |
| Length | 32-bit value `nickname_utf16_bytes + 12` | Length field used by this initial packet |
| Protocol version | 16-bit value `101` | `101` |
| Nickname length | 16-bit value, max `15` | UTF-16 code units |
| Nickname | UTF-16 string plus terminator | Dispatcher name |

The decompiled code calls `WSAConnect` and then `WSASend` with the constructed initial packet. The source uses the Windows wide-character string functions for the nickname.

## Second login-stage packet

A separate network receive/dispatch path constructs packet ID `17920` (`0x4600`), writes protocol version `101`, then writes a UTF-16 nickname length and nickname, finalizes the packet, and sends it with `WSASend`.

This second packet is emitted only in a particular successful/expected receive-state branch. Do not send it immediately on TCP connect: the server response/state transition must be implemented first.

## Server rejection states observed

The client maps response codes `18177..18181` (`0x4701..0x4705`) to login/startup outcomes. The decompiled UI strings explicitly include:
- nickname busy;
- server will not accept new dispatchers;
- duplicate startup data;
- unexpected error / probably wrong engine version;
- incompatible RTS network protocol.

These strings are useful for displaying server-side errors, but the complete response payload schema and all state transitions still need to be reconstructed.

## Implementation safety boundary

- RTS DSP and OpenRTS remain separate protocol adapters, even where numeric packet IDs overlap.
- Do not infer the complete packet framing for all message types from the initial `0x4500` packet alone.
- Do not send dispatcher control commands until each command's packet layout, state preconditions, and server acknowledgement are confirmed from the decompiled source or packet traces.
- Preserve raw RX/TX bytes in a diagnostic log while protocol support is being validated.
