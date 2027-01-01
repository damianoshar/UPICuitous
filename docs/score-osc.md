# Score OSC v1

In the standalone score workspace, enable **File > Send score OSC to localhost:9001**.
This opt-in setting lasts until you switch it off or quit. The destination is
UDP 127.0.0.1 port 9001. It is independent of the incoming scrub controls.

Each OSC bundle is a full snapshot of the active score at 100 Hz during
playback. Schedule it by its NTP time tag. The sender allows 5 ms for local
delivery and spaces snapshots from the same audio callback 10 ms apart.
Use the address and timing constants in `Source/ScoreControl.h`.

| Address | OSC argument types | Fields in order |
| --- | --- | --- |
| `/upic/v1/transport` | `iiiff` | sequence, playing (0 or 1), zero-based page, score seconds, nominal page BPM |
| `/upic/v1/arc` | `ifif` | arc ID, target Hz, gate (0 or 1), envelope level (0 to 1) |

The receiver should use its live input for excitation and apply the target
Hz directly. Disable input pitch tracking and any second score transposition.
The envelope includes the amplitude table and tremolo, before mix gain,
pressure and edge fades. A sample or live arc can control external sound
even without local material.

Apply the transport first, release previous voices on page changes, then
process arc messages in order. Disappearing arcs get a final gate zero.
Release any voice absent from the active set, even if a datagram was lost.
Ignore stale sequence numbers within a session. On stop, cancel scheduled
events and release all notes immediately. After 150 ms without packets,
do the same and forget the sequence number so a new session can start.

The sender reports up to 128 simultaneous arcs in page order. It drops
updates if the bounded queue fills. The next snapshot restores state.
This wire carries control data only. The companion synth must implement
the receiving side.
