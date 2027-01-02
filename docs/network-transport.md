# Network transport sync

Use the standalone app with the same score, page, timing and local material on each device.
The group exchanges control messages. Every device renders its own audio.

1. Connect the devices to a trusted local network. In **MIDI + OSC settings** enable OSC and multicast and use the same group and port. Apply the settings.
2. On one device choose **File > Network transport sync > Lead multicast group**. On the other devices choose **Follow multicast group**. Wait for the follower status before pressing Play.
3. Use Play, Stop and seek on the leader. A local Stop on a follower also leaves sync. Choose **Off** to return to independent playback.

Use forward playback on a single page. Tempo, loop settings, page selection, transport direction and audio are local. Use one leader per group. These OSC messages have no authentication. Leave sync off on untrusted networks.

The leader repeats scheduled starts with 150 ms lead time. Followers estimate clock offset from the median of up to seven ping round trips. The first three samples establish the clock. The leader repeats current state every 250 ms, including the latest seek generation, so missed updates can recover. A late follower seeks to the estimated current position before starting. During playback the follower adjusts the rate by at most 25 ppm. If the leader disappears for 1.5 seconds the follower stops and disarms.

The app schedules transitions on its message thread. Timer resolution, Wi-Fi jitter and audio device latency affect actual onset. This is transport coordination, not sample-accurate speaker alignment.
