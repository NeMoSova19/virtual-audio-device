# Security policy

Please report security issues through the repository's **Security → Report a
vulnerability** form when enabled. If the form is unavailable, contact the
repository owner privately using a contact method listed on their GitHub profile.
Include the affected commit, Windows and Qt versions, the affected component,
and enough information for the maintainer to reproduce the issue privately.
Remove credentials, device IDs, personal paths, and audio from attachments.

The supported development target is the current user-mode WASAPI application
on `main`. The Windows service and WaveRT prototype are experimental source
components. Kernel-mode validation requires a separately signed package and an
appropriate test environment.

The application analyzes the selected playback stream in memory. It writes sound
to disk only after the user starts a recording and chooses a destination.
