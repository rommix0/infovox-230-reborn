# The owner's OneDrive folder is never synced

The owner, Josh Kennedy, keeps his projects in `C:\Users\joshk\OneDrive\dev` (the
speech engines in `C:\Users\joshk\OneDrive\dev\sapivoice`). The folder's name says
OneDrive, but it is a plain local folder. Nothing in it is ever synced to the cloud:
OneDrive is disabled on all of the owner's personal computers. The owner said so on
2026-12-15 and asked that every agent always know it.

What this means for an agent:

- Nothing in this folder is backed up by OneDrive. GitHub is the only copy outside
  the PC, so commit and push finished work in the same session.
- Never tell the owner that a file is in the cloud, synced, or safe in OneDrive.
- Do not pause, start, configure or check OneDrive, and do not wait for a sync.
- Large working files, builds and downloaded tools in this folder cost no upload and
  no cloud space.
- A locked file or a failed write in this folder is not caused by OneDrive sync.
  Look for the real cause: another program holding the file, antivirus, or the Claude
  desktop app's private copy of some folders.
- Older rules that say to build outside this folder still stand where they are
  written, unless the owner changes them.

The same file is in each of the owner's speech-engine repositories on GitHub
(`joshknnd1982`): `echogppc-android`, `infovox-230-reborn`, `keynote-gold-c89`,
`sbtalker-c89` and `tts-tester-android`. Change all copies together.
